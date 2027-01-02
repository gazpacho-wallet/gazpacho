#!/usr/bin/env python3
"""Slice 3, piece S3-3 on a real Bitcoin Core regtest node: the member's close
request (spec/exit.md CH-21, 4.4, 6.1, U-4; docs/SLICE-3-PLAN.md S3-R2,
S3-R4, S3-T4, S3-T4b, S3-T7, and the hostile answers).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. THE KEYS ARE TEST KEYS.

The T1-4 design-2 tree of answer_regtest.py (funding 804,835 at 0.1 sat/vB,
built and signed by tests/regtest/force_regtest with the test keys). The
member runs its request core (core/exit/exit_request.h) at every tip with its
two closing entries kept in a file (force_regtest member), so a restart reads
only what was saved; the host runs H-4 (force_regtest host) when it is up.
Balances stay at or below UNPROTECTED_MAX (b = 1,000 on a 100,000-sat
channel) until the balance gate closes (plan section 6).

  unanswered  S3-T4, branch (b): the request is saved and sent at T_sent, the
              host receives it and is then stopped. close_unanswered is not
              raised at T_sent + 144 + M_lag + M_safe and is raised one block
              later, naming 1,000 (leave now) and the distribution
              transaction's amount for member 1 (wait: nothing is published);
              nothing is published before the choice. The person waits: at
              tip E the distribution transaction (held txid) is broadcast and
              confirms, paying member 1 exactly its held amount at its payout
              script; the request ends as a payout.
  hostile     S3-T4, branch (a), with the host's wrong answers: the host
              publishes member 1's held path, then answers with a commitment
              one sat short, one to another key, one at another fee: no node
              takes any of them, the member's core refuses each as an answer,
              and the request stays open. At the due date + 1 the offer names
              1,000 and the channel payout's amount (the path is published);
              the person leaves now: member 1's own commitment confirms with
              to_local exactly 1,000; the request ends as its own commitment.
  unreachable S3-T4b: saved at T_req while the host is unreachable for 200
              blocks (every send not live, nothing saved for T_sent); sent at
              T_sent = T_req + 200; never raised before T_sent + 152 (also not
              at T_req + 153); the host answers from that receipt and its
              co-signed commitment confirms by T_recv + 144: the member's core
              classifies it answered (refused while in the mempool only), and
              member 1's output is exactly 1,000 at its receive script.
  nearend     S3-T4b's second run: sent at E - 180, the host stopped; raised at
              E - 27 (T_dl + n*A >= E) offering waiting only; at tip E the
              distribution transaction pays member 1 its held amount.
  kills       S3-T7: K-M1 (the pre-freeze waits, then a kill before the save:
              no request, the channel works), K-M2 (killed after request_saved:
              T_req kept; T_sent saved at the next connection), K-M3 (killed
              after request_delivered, before the bytes left: T_sent kept, the
              request resent); the host receives the resend and answers;
              amounts as S3-T1.

usage: request_regtest.py FORCE_REGTEST WORKDIR [MODE...]
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from force_regtest import Node, run, kv, sats, accept, conf_height  # noqa: E402
import answer_regtest  # noqa: E402
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

WALLET = "gz-request"
B = 3
CAB = 144          # CLOSE_ANSWER_BLOCKS (exit.md 4.3)
M_LAG, M_SAFE, A = 2, 6, 6
BAL = 1000
SPEND_HOST, SPEND_OWN, SPEND_PAYOUT = 1, 2, 3


def build(node, tool, tag):
    answer_regtest.WALLET = WALLET
    f = answer_regtest.build(node, tool, BAL, tag)
    text = run([tool, "build", f["ftxid"], str(f["vout"]), str(f["amount"]), str(f["E"]), f"bal={BAL}"])
    f["bad"] = {}
    for line in text.splitlines():
        w = line.split()
        if w and w[0] == "own":
            f["own"] = kv(w[1:])
        elif w and w[0] == "bad":
            f["bad"][w[1]] = kv(w[2:])
    assert int(f["own"]["to_local"]) == BAL, f["own"]
    assert sorted(f["bad"]) == ["amount", "fee", "script"], f["bad"]
    dist = next(q for q in f["payouts"] if q["node"] == "-1")
    f["dist"] = dist
    f["dist_m1"] = next(a for m, a, _ in dist["pays"] if m == 0)
    f["chan_m1"] = next(a for m, a, _ in f["chan"]["pays"] if m == 0)
    return f


def member(tool, f, rec, tip, *args, kill=None):
    cmd = [tool, "member", rec, str(f["E"]), str(tip)] + [str(a) for a in args]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if kill and r.returncode == 3:
        return None
    if r.returncode != 0:
        sys.exit(f"{' '.join(cmd)} failed ({r.returncode}): {r.stderr.strip()}")
    out = {}
    for line in r.stdout.splitlines():
        w = line.split()
        if w[0] == "state":
            out["state"] = {k: int(v) for k, v in kv(w[1:]).items()}
        elif w[0] in ("ask", "send", "end"):
            out[w[0]] = w[1]
            out.update({k: int(v) for k, v in kv(w[2:]).items()})
        elif w[0] == "offer":
            out["offer"] = {k: int(v) for k, v in kv(w[1:]).items()}
    return out


def view(tool, f, rec, tip, inside, wait, n):
    return member(tool, f, rec, tip, "view", 1 if inside else 0, BAL, wait, n)["offer"]


def host_once(tool, f, plan, tip, ask, flags="0000"):
    return answer_regtest.host(tool, f, plan, tip, flags, ask)


def mine(node, f, n=1):
    mine_blocks(node.rpc, n, f["addr"])


def chain_member_out(node, txid, vout):
    tx = node.rpc("getrawtransaction", txid, True)
    o = tx["vout"][int(vout)]
    return sats(o["value"]), o["scriptPubKey"]["hex"]


def nothing_published(node, f):
    held = [f["nodes"][i]["txid"] for i in f["path"]] + [f["commit"]["txid"], f["own"]["txid"], f["dist"]["txid"]]
    assert node.rpc("getrawmempool") == [], node.rpc("getrawmempool")
    assert all(conf_height(node, t) is None for t in held)


def pay_at_end(node, tool, f, rec, tag):
    """At tip E the distribution transaction (held txid) is broadcast and confirms; member 1 is paid exactly its
    held amount at its payout script; the request ends as a payout."""
    E = f["E"]
    while node.rpc("getblockcount") < E:
        mine(node, f)
    dist = f["dist"]
    assert node.rpc("sendrawtransaction", dist["tx"]) == dist["txid"]
    mine(node, f)
    h = conf_height(node, dist["txid"])
    assert h == E + 1, (h, E)
    tx = node.rpc("getrawtransaction", dist["txid"], True)
    script = next(s for m, _, s in dist["pays"] if m == 0)
    got = [sats(o["value"]) for o in tx["vout"] if o["scriptPubKey"]["hex"] == script]
    assert got == [f["dist_m1"]], (got, f["dist_m1"])
    e = member(tool, f, rec, node.rpc("getblockcount"), "spend", SPEND_PAYOUT, 1, 0, 0, 0, 0, 0, 0, 0)
    assert e["end"] == "payout", e
    print(f"[{tag}] at tip E = {E} the distribution transaction {dist['txid'][:16]}.. (held txid) confirmed in "
          f"block {h}, paying member 1 exactly {f['dist_m1']} at its payout script; the request ended as a payout")


def ask_and_send(tool, f, rec, tip):
    a = member(tool, f, rec, tip, "ask", 0, 1, 0, 0, "-")
    assert a["ask"] == "save" and a["t_req"] == tip and a["may_update"] == 0, a
    s = member(tool, f, rec, tip, "send", 1, "-")
    assert s["send"] == "save_first" and s["t_sent"] == tip, s
    return tip


def watch_until(node, tool, f, rec, t_sent, stop_at, inside_fn, wait_fn, n_fn):
    """Each tip up to stop_at: close_unanswered not raised through the due date, raised from due + 1; returns the
    first offer raised and its tip."""
    due = t_sent + CAB + M_LAG + M_SAFE
    first = None
    while True:
        tip = node.rpc("getblockcount")
        o = view(tool, f, rec, tip, inside_fn(), wait_fn(), n_fn())
        assert o["due"] == due, (o, due)
        if tip <= due:
            assert o["raised"] == 0, (tip, o)
        else:
            assert o["raised"] == 1, (tip, o)
            if first is None:
                first = (tip, o)
        if tip >= stop_at:
            return first
        mine(node, f)


def scenario_unanswered(node, tool, work, tag):
    f = build(node, tool, tag)
    rec, plan = os.path.join(work, tag + ".closing"), os.path.join(work, tag + ".force_plan")
    t_sent = ask_and_send(tool, f, rec, f["tip0"] + 2)
    h = host_once(tool, f, plan, t_sent, True)
    assert h["request"] == "save" and h["answer"]["t_recv"] == t_sent, h   # received; then the host is stopped
    due = t_sent + CAB + M_LAG + M_SAFE
    first = watch_until(node, tool, f, rec, t_sent, due + 1, lambda: True, lambda: f["dist_m1"], lambda: 5)
    tip, o = first
    assert tip == due + 1 and o["leave_now"] == 1 and o["leave"] == BAL and o["wait"] == 1, o
    assert o["wait_value"] == f["dist_m1"], (o, f["dist_m1"])
    nothing_published(node, f)
    print(f"[{tag}] T_sent {t_sent}; host received it at {t_sent} and stopped; close_unanswered not raised at "
          f"due {due}, raised at {tip}: leave now {o['leave']}, wait {o['wait_value']} (the distribution transaction); "
          f"nothing published")
    pay_at_end(node, tool, f, rec, tag)


def scenario_hostile(node, tool, work, tag):
    f = build(node, tool, tag)
    rec, plan = os.path.join(work, tag + ".closing"), os.path.join(work, tag + ".force_plan")
    t_sent = ask_and_send(tool, f, rec, f["tip0"] + 2)
    h = host_once(tool, f, plan, t_sent, True)
    assert h["request"] == "save", h
    # the host publishes member 1's held path, one level per block
    for i in f["path"]:
        nd = f["nodes"][i]
        assert node.rpc("sendrawtransaction", nd["tx"]) == nd["txid"]
        mine(node, f)
    leaf = f["nodes"][f["path"][-1]]["txid"]
    assert conf_height(node, leaf) is not None and node.rpc("gettxout", leaf, 0, True) is not None
    fee = int(f["commit"]["fee"])
    refused = []
    for kind, bad in sorted(f["bad"].items()):
        r = accept(node, bad["tx"])
        assert not r["allowed"] and "script-verify" in r.get("reject-reason", ""), (kind, r)
        try:
            node.rpc("sendrawtransaction", bad["tx"])
            sys.exit(f"[{tag}] the node took the wrong answer {kind}")
        except RuntimeError:
            pass
        e = member(tool, f, rec, node.rpc("getblockcount"), "spend", SPEND_HOST, 0, 0, 0, bad["member_value"],
                   bad["member_script_ok"], bad["fee"], BAL, fee)
        assert e["end"] == "refused", (kind, e)
        refused.append(f"{kind} (member {bad['member_value']}, script ok {bad['member_script_ok']}, fee {bad['fee']})")
    assert node.rpc("gettxout", leaf, 0, True) is not None       # the channel output is untouched
    due = t_sent + CAB + M_LAG + M_SAFE
    inside = lambda: node.rpc("gettxout", leaf, 0, True) is not None   # noqa: E731
    tip, o = watch_until(node, tool, f, rec, t_sent, due + 1, inside, lambda: f["chan_m1"], lambda: 1)
    assert tip == due + 1 and o["leave_now"] == 1 and o["leave"] == BAL and o["wait_value"] == f["chan_m1"], o
    assert node.rpc("getrawmempool") == [] and conf_height(node, f["own"]["txid"]) is None   # nothing automatic
    # the person leaves now: member 1's own commitment
    own = f["own"]
    assert node.rpc("sendrawtransaction", own["tx"]) == own["txid"]
    mine(node, f)
    ch = conf_height(node, own["txid"])
    assert ch is not None
    v, _ = chain_member_out(node, own["txid"], own["to_local_vout"])
    assert v == BAL, v
    ctx = node.rpc("getrawtransaction", own["txid"], True)
    assert ctx["vin"][0]["txid"] == leaf and ctx["vin"][0]["vout"] == 0
    e = member(tool, f, rec, node.rpc("getblockcount"), "spend", SPEND_OWN, 1, 0, 0, 0, 0, 0, 0, 0)
    assert e["end"] == "own", e
    o2 = view(tool, f, rec, node.rpc("getblockcount"), False, f["chan_m1"], 0)
    assert o2["raised"] == 0, o2
    print(f"[{tag}] the host published the held path and answered wrong: {'; '.join(refused)}: no node took any, "
          f"the member's core refused each, the channel output stayed unspent")
    print(f"[{tag}] raised at {tip} = due + 1: leave now {o['leave']}, wait {o['wait_value']} (the channel payout); "
          f"left now: own commitment {own['txid'][:16]}.. confirmed at {ch}, to_local exactly {v} "
          f"(delay {own['delay']}); the request ended as its own commitment")


def force_loop(node, tool, f, plan, rec, t_recv, t_sent, ask_tips):
    """The host runs H-4 at every tip from t_recv (asked at ask_tips) and broadcasts the held path then the
    co-signed commitment; the member watches (never raised) and classifies the commitment. Returns its height."""
    queue = [(f["nodes"][i]["txid"], f["nodes"][i]["tx"]) for i in f["path"]] + [(f["commit"]["txid"], f["commit"]["tx"])]
    sent, forcing = [], False
    commit = f["commit"]
    fee = int(commit["fee"])
    mempool_seen = False
    while True:
        tip = node.rpc("getblockcount")
        assert tip <= t_recv + CAB, tip
        o = view(tool, f, rec, tip, conf_height(node, commit["txid"]) is None, f["dist_m1"], 5)
        assert o["raised"] == 0 and o["due"] == t_sent + CAB + M_LAG + M_SAFE, (tip, o)
        out = host_once(tool, f, plan, tip, tip in ask_tips, f"{1 if forcing else 0}000")
        if tip in ask_tips:
            assert out["request"] in ("save", "held"), out
        if "FORCE" in out["acts"]:
            forcing = True
            assert tip == t_recv, (tip, t_recv)
        if forcing and queue and (not sent or conf_height(node, sent[-1]) is not None):
            txid, tx = queue.pop(0)
            assert node.rpc("sendrawtransaction", tx) == txid
            sent.append(txid)
            if txid == commit["txid"]:
                e = member(tool, f, rec, tip, "spend", SPEND_HOST, 0, 0, 1, int(commit["member_value"]), 1, fee, BAL, fee)
                assert e["end"] == "open", e                           # classified at one confirmation
                mempool_seen = True
        ch = conf_height(node, commit["txid"])
        if ch is not None:
            break
        mine(node, f)
    assert mempool_seen
    mv, ms = chain_member_out(node, commit["txid"], commit["member_vout"])
    assert mv == BAL and ms == commit["member_script"], (mv, ms)
    e = member(tool, f, rec, node.rpc("getblockcount"), "spend", SPEND_HOST, 1, 0, 1, mv, 1, fee, BAL, fee)
    assert e["end"] == "answered", e
    assert ch <= t_recv + CAB
    return ch, sent


def scenario_unreachable(node, tool, work, tag):
    f = build(node, tool, tag)
    rec, plan = os.path.join(work, tag + ".closing"), os.path.join(work, tag + ".force_plan")
    t_req = f["tip0"] + 2
    while node.rpc("getblockcount") < t_req:
        mine(node, f)
    a = member(tool, f, rec, t_req, "ask", 0, 1, 0, 0, "-")
    assert a["ask"] == "save" and a["t_req"] == t_req, a
    host_once(tool, f, plan, t_req, False)                         # the host's plan, before it is unreachable
    while True:
        tip = node.rpc("getblockcount")
        if tip == t_req + 200:
            break
        s = member(tool, f, rec, tip, "send", 0, "-")
        assert s["send"] == "not_live" and s["state"]["delivered"] == 0, s
        o = view(tool, f, rec, tip, True, f["dist_m1"], 5)
        assert o["due"] == -1 and o["raised"] == 0, (tip, o)
        mine(node, f)
    t_sent = t_req + 200
    s = member(tool, f, rec, t_sent, "send", 1, "-")
    assert s["send"] == "save_first" and s["t_sent"] == t_sent, s
    o = view(tool, f, rec, t_sent, True, f["dist_m1"], 5)
    assert o["due"] == t_sent + 152 and o["raised"] == 0 and t_req + 153 < o["due"], o
    ch, sent = force_loop(node, tool, f, plan, rec, t_sent, t_sent, {t_sent})
    print(f"[{tag}] saved at T_req {t_req}, host unreachable for 200 blocks (no T_sent saved, no due date); sent at "
          f"T_sent {t_sent}, due {t_sent + 152}; the host answered from T_recv {t_sent}: path and commitment "
          f"{f['commit']['txid'][:16]}.. confirmed at {ch} <= T_recv + 144; never raised; refused in the mempool, "
          f"answered at one confirmation; member 1 got exactly {BAL} at its receive script")


def scenario_nearend(node, tool, work, tag):
    f = build(node, tool, tag)
    rec = os.path.join(work, tag + ".closing")
    E = f["E"]
    t_req = E - 300
    while node.rpc("getblockcount") < t_req:
        mine(node, f)
    a = member(tool, f, rec, t_req, "ask", 0, 1, 0, 0, "-")
    assert a["ask"] == "save" and a["ask_by"] == E - 42, a
    while node.rpc("getblockcount") < E - 180:
        mine(node, f)
    s = member(tool, f, rec, E - 180, "send", 1, "-")
    assert s["send"] == "save_first", s
    tip, o = watch_until(node, tool, f, rec, E - 180, E - 27, lambda: True, lambda: f["dist_m1"], lambda: 5)
    assert tip == E - 27 and o["leave_now"] == 0 and o["wait"] == 1 and o["wait_value"] == f["dist_m1"], o
    nothing_published(node, f)
    print(f"[{tag}] sent at E - 180 = {E - 180}, the host stopped: raised at E - 27 = {tip} (T_dl + n*A >= E): "
          f"waiting only, {o['wait_value']}")
    pay_at_end(node, tool, f, rec, tag)


def scenario_kills(node, tool, work, tag):
    f = build(node, tool, tag)
    rec, plan = os.path.join(work, tag + ".closing"), os.path.join(work, tag + ".force_plan")
    t1 = f["tip0"] + 2
    while node.rpc("getblockcount") < t1:
        mine(node, f)
    host_once(tool, f, plan, t1, False)
    # K-M1: the pre-freeze waits (a payment in flight), then the wallet dies before the save
    a = member(tool, f, rec, t1, "ask", 0, 1, 1, 10, "-")
    assert a["ask"] == "wait" and a["may_update"] == 0 and not os.path.exists(rec), a
    a = member(tool, f, rec, t1, "ask", 0, 1, 0, 20, "before_save", kill=True)
    assert a is None and not os.path.exists(rec)
    st = member(tool, f, rec, t1, "send", 1, "-")
    assert st["send"] == "none" and st["state"]["saved"] == 0 and st["state"]["may_update"] == 1, st   # works again
    # K-M2: request_saved on disk, killed before request_delivered
    assert member(tool, f, rec, t1, "ask", 0, 1, 0, 0, "after_save", kill=True) is None and os.path.exists(rec)
    mine(node, f)
    t2 = node.rpc("getblockcount")
    a = member(tool, f, rec, t2, "ask", 0, 1, 0, 0, "-")
    assert a["ask"] == "held" and a["t_req"] == t1 and a["state"]["delivered"] == 0, a
    assert a["state"]["close_check"] == 138 and a["state"]["may_update"] == 0, a
    # K-M3: request_delivered on disk, killed before the bytes left
    mine(node, f)
    t3 = node.rpc("getblockcount")
    assert member(tool, f, rec, t3, "send", 1, "after_delivered", kill=True) is None
    mine(node, f)
    t4 = node.rpc("getblockcount")
    s = member(tool, f, rec, t4, "send", 1, "-")
    assert s["send"] == "now" and s["t_sent"] == t3 and s["state"]["t_req"] == t1, s   # T_sent kept, resent
    ch, sent = force_loop(node, tool, f, plan, rec, t4, t3, {t4})
    print(f"[{tag}] K-M1 at {t1}: no request, the channel works; K-M2: T_req {t1} kept after the restart; K-M3: "
          f"T_sent {t3} saved, the bytes lost, resent at {t4} with T_sent unchanged; the host received it at {t4} "
          f"and its commitment confirmed at {ch}; member 1 got exactly {BAL}")


SCENARIOS = {"unanswered": scenario_unanswered, "hostile": scenario_hostile, "unreachable": scenario_unreachable,
             "nearend": scenario_nearend, "kills": scenario_kills}


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    tool, work = sys.argv[1], sys.argv[2]
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    modes = sys.argv[3:] or list(SCENARIOS)
    for mode in modes:
        node = Node(bindir, os.path.join(work, mode))
        try:
            node.rpc("createwallet", WALLET)
            addr = node.rpc("getnewaddress", wallet=WALLET)
            mine_blocks(node.rpc, 101, addr)
            SCENARIOS[mode](node, tool, work, mode)
        finally:
            node.stop()
    print("PASS: S3-3, the member's close request: close_unanswered exactly past T_sent + 152 and an offer only; "
          "the host's wrong answers refused and the member left by force with exactly its balance; T_sent from the "
          "first live send; kill points K-M1 to K-M3; paid exactly at E or by the answer")
    return 0


if __name__ == "__main__":
    sys.exit(main())
