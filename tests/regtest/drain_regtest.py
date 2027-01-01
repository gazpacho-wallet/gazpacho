#!/usr/bin/env python3
"""Slice 3, piece S3-5 on a real Bitcoin Core regtest node: a drained member
(spec/exit.md 6.1, 6.4; docs/SLICE-3-PLAN.md S3-R6, S3-T9).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. THE KEYS ARE TEST KEYS.

The T1-4 design-2 tree of answer_regtest.py (funding 804,835 at 0.1 sat/vB,
built and signed by tests/regtest/force_regtest with the test keys), with
member 1 drained: it paid its whole balance to another member in the host, so
its balance is 0 on both commitments and nothing is in flight (build bal=0:
the host's co-signed commitment has no main output for it). At every tip the
member's drained-state core (core/exit/exit_drain.h, force_regtest drain) is
run with the chain's view; it must show member 1 drained, no watch_by, the
watcher kept for the payouts at E, the penalty data still written, the payout
at E NOT OWED with the amount of the payout that applies to the path's
current state (read from the held payouts), and no secret released.

  stopped  S3-T9, the host stopped, nothing published: the member's core
           shows the distribution transaction's amount, not owed, and offers
           no close request (no stake); at tip E the distribution transaction
           (held txid) confirms in block E + 1 and pays member 1 exactly its
           held amount at its payout script; then no duty is left.
  leaf     S3-T9's variant: the host publishes member 1's path down to the
           leaf transaction, one level per block, then stops: the amount shown
           follows each level's payout (the tree payouts, then the channel
           payout, 100,000) at the tip its level confirms; at tip E the channel
           payout (held txid) pays member 1 exactly 100,000.
  forced   S3-T9's second run, the host up: a close request sent by a test
           switch is deferred by the host (nothing at stake on its records) to
           host_spare_by(m1); the host forces member 1 from host_spare_by, not
           one block earlier, publishing the path and its commitment: member 1
           receives nothing (no output pays it: owed 0), its held payouts are
           refused (input spent), and no duty is left.

usage: drain_regtest.py FORCE_REGTEST WORKDIR [MODE...]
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

WALLET = "gz-drain"
INTERVAL = 121       # W - B - A - M on signet
B = 3                # the burial depth on signet (exit.md 4.3)
CHANNEL = 100000
# The T1-4 tree this driver builds (funding 804,835, spare rule 0; docs/SLICE-3-PLAN.md section 5's second table,
# fix round 1 of #399, rev399a M-2): what member 1 is paid at E by how far its path is published, fixed figures
# rather than the tool's own held amounts (rev399b L2)
DIST_M1 = 201143
PATH_M1 = [201143, 201016, 200763, 200510, CHANNEL]
COMMIT = {"channel": 100253, "fee": 13, "host_value": 100000}


def build(node, tool, tag):
    answer_regtest.WALLET = WALLET
    f = answer_regtest.build(node, tool, 0, tag)
    c = f["commit"]
    assert int(c["balance"]) == 0 and int(c["member_vout"]) == -1 and int(c["member_value"]) == 0, c
    f["dist"] = next(q for q in f["payouts"] if q["node"] == "-1")
    f["dist_m1"] = next(a for m, a, _ in f["dist"]["pays"] if m == 0)
    f["chan_m1"] = next(a for m, a, _ in f["chan"]["pays"] if m == 0)
    f["m1_payout_script"] = next(s for m, _, s in f["dist"]["pays"] if m == 0)
    assert f["chan_m1"] == CHANNEL, f["chan_m1"]
    assert f["dist_m1"] == DIST_M1, f["dist_m1"]
    assert {k: int(c[k]) for k in COMMIT} == COMMIT, c
    return f


def applies(f, published):
    """The payout that applies when the first `published` levels of member 1's path are confirmed: the
    distribution transaction, else the payout of the deepest confirmed level's output on member 1's path."""
    if published == 0:
        return f["dist"]
    i = f["path"][published - 1]
    if published == len(f["path"]):
        return f["chan"]
    return next(q for q in f["payouts"] if int(q["node"]) == i and int(q["first"]) <= 0 < int(q["first"]) + int(q["count"]))


def m1_amount(q):
    return next(a for m, a, _ in q["pays"] if m == 0)


def duty(tool, tip, payout, spend="none", depth=0, armed=1):
    """member 1 drained: 0 msat on both commitments, nothing in flight, no update under way, no tower; SPEND what
    spent the channel output, DEPTH its confirmations"""
    w = run([tool, "drain", str(tip), "0", "0", "0", "0", "0", "0", spend, str(depth), str(payout), str(armed)]).split()
    assert w[0] == "duty", w
    d = kv(w[1:])
    return {k: (v if k == "credit" else int(v)) for k, v in d.items()}


def ended_when_buried(node, f, tool, height, spend, tag):
    """the channel output spent at HEIGHT by a payout or a current commitment: never credited; the payout watch and
    the copies stay until the spend is buried (B), then nothing is left"""
    while True:
        tip = node.rpc("getblockcount")
        depth = tip - height + 1
        d = duty(tool, tip, 0, spend, depth)
        assert d["closed"] == 1 and d["may_credit"] == 0 and d["credit"] == "closed" and d["breach"] == 0, d
        if depth >= B:
            assert d["penalty_duty"] == 0 and d["payout_watch"] == 0 and d["keep"] == 0 and d["watch_by"] == 0, d
            return depth
        assert d["payout_watch"] == 1 and d["keep"] == 1, (depth, d)   # may still be undone: keep watching
        mine(node, f)


def drained_at(tool, tip, payout):
    d = duty(tool, tip, payout)
    assert d == {"drained": 1, "penalty_duty": 0, "watch_by": 0, "payout_watch": 1, "keep": 1, "not_owed": 1,
                 "payout": payout, "closed": 0, "breach": 0, "escalate": 0, "towers": 0, "may_credit": 0,
                 "credit": "no_duty"}, (tip, d)
    return d


def mine(node, f, n=1):
    mine_blocks(node.rpc, n, f["addr"])


def pays_m1(node, txid, script):
    tx = node.rpc("getrawtransaction", txid, True)
    return [sats(o["value"]) for o in tx["vout"] if o["scriptPubKey"]["hex"] == script]


def no_request(tool, f, work, tag, tip):
    """S3-R3: a drained member's person is not offered a close request: nothing saved"""
    rec = os.path.join(work, tag + ".closing")
    r = subprocess.run([tool, "member", rec, str(f["E"]), str(tip), "ask", "0", "0", "0", "0", "-"],
                       capture_output=True, text=True)
    assert r.returncode == 0 and "ask no_stake" in r.stdout and not os.path.exists(rec), r.stdout


def pay_at_end(node, tool, f, q, tag):
    E = f["E"]
    while node.rpc("getblockcount") < E:
        drained_at(tool, node.rpc("getblockcount"), m1_amount(q))
        mine(node, f)
    assert node.rpc("sendrawtransaction", q["tx"]) == q["txid"]
    mine(node, f)
    h = conf_height(node, q["txid"])
    assert h == E + 1, (h, E)
    script = next(s for m, _, s in q["pays"] if m == 0)
    got = pays_m1(node, q["txid"], script)
    assert got == [m1_amount(q)], (got, m1_amount(q))
    depth = ended_when_buried(node, f, tool, h, "payout", tag)
    print(f"[{tag}] at tip E = {E} the {'distribution transaction' if q['node'] == '-1' else 'channel payout'} "
          f"{q['txid'][:16]}.. (held txid) confirmed in block {h}, paying member 1 exactly {got[0]} at its payout "
          f"script (shown not owed); the payouts watched until it was buried at depth {depth}, then no duty is left")
    return got[0]


def scenario_stopped(node, tool, work, tag):
    f = build(node, tool, tag)
    tip = node.rpc("getblockcount")
    d = drained_at(tool, tip, f["dist_m1"])
    no_request(tool, f, work, tag, tip)
    print(f"[{tag}] member 1 drained (b = 0 on both commitments, nothing in flight): watch_by none, payouts watched, "
          f"penalty data kept, the payout at E shown not owed: {d['payout']} (the distribution transaction); no close "
          f"request offered; the host stopped")
    got = pay_at_end(node, tool, f, f["dist"], tag)
    assert got == f["dist_m1"] == DIST_M1


def scenario_leaf(node, tool, work, tag):
    f = build(node, tool, tag)
    shown = [drained_at(tool, node.rpc("getblockcount"), m1_amount(applies(f, 0)))["payout"]]
    for k, i in enumerate(f["path"]):
        nd = f["nodes"][i]
        assert node.rpc("sendrawtransaction", nd["tx"]) == nd["txid"]
        # in the mempool only: the amount is still the level above's
        drained_at(tool, node.rpc("getblockcount"), m1_amount(applies(f, k)))
        mine(node, f)
        assert conf_height(node, nd["txid"]) == node.rpc("getblockcount")
        shown.append(drained_at(tool, node.rpc("getblockcount"), m1_amount(applies(f, k + 1)))["payout"])
    leaf = f["nodes"][f["path"][-1]]["txid"]
    assert node.rpc("gettxout", leaf, 0, True) is not None and shown[-1] == CHANNEL, shown
    assert shown == PATH_M1, shown
    print(f"[{tag}] the host published member 1's path level by level, then stopped: the amount shown not owed "
          f"went {' -> '.join(str(a) for a in shown)} at the tips the levels confirmed")
    got = pay_at_end(node, tool, f, f["chan"], tag)
    assert got == CHANNEL


def host(tool, f, plan, tip, flags, ask, zero):
    dep = [str(f["depths"][m][0]) for m in sorted(f["depths"])]
    cmd = [tool, "host", plan, str(f["E"]), str(f["ewd"]), str(tip), flags, "1" if ask else "0", "1" if zero else "0",
           "-"] + dep
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"{' '.join(cmd)} failed ({r.returncode}): {r.stderr.strip()}")
    out = {"acts": [], "request": None, "plan": None}
    for line in r.stdout.splitlines():
        w = line.split()
        if w[0] == "request":
            out["request"] = w[1]
        elif w[0] == "plan":
            out["plan"] = {k: int(v) for k, v in kv(w[1:]).items()}
        elif w[0] == "act":
            out["acts"].append(w[1])
    return out


def scenario_forced(node, tool, work, tag):
    f = build(node, tool, tag)
    plan = os.path.join(work, tag + ".force_plan")
    E = f["E"]
    t_ask = f["tip0"] + 2
    while node.rpc("getblockcount") < t_ask:
        mine(node, f)
    first = host(tool, f, plan, t_ask, "0000", True, True)        # a request sent by a test switch, at t_ask
    spare_by = first["plan"]["spare_by"]
    assert spare_by == E - 184 and "FORCE" not in first["acts"], first
    queue = [(f["nodes"][i]["txid"], f["nodes"][i]["tx"]) for i in f["path"]] + [(f["commit"]["txid"], f["commit"]["tx"])]
    forcing, sent, started = False, [], None
    while True:
        tip = node.rpc("getblockcount")
        published = sum(1 for t, _ in queue[:len(f["path"])] if conf_height(node, t) is not None)
        if conf_height(node, f["commit"]["txid"]) is None:
            drained_at(tool, tip, m1_amount(applies(f, published)))
        out = host(tool, f, plan, tip, f"{1 if forcing else 0}000", False, True)
        if "FORCE" in out["acts"] and not forcing:
            forcing, started = True, tip
            assert tip == spare_by, (tip, spare_by)                 # deferred to host_spare_by, not one block earlier
        if not forcing:
            assert tip < spare_by, tip
        if forcing and queue and (not sent or conf_height(node, sent[-1]) is not None):
            txid, tx = queue.pop(0)
            assert node.rpc("sendrawtransaction", tx) == txid
            sent.append(txid)
        if conf_height(node, f["commit"]["txid"]) is not None:
            break
        mine(node, f)
    c = f["commit"]
    ch = conf_height(node, c["txid"])
    tx = node.rpc("getrawtransaction", c["txid"], True)
    receive = [o for o in tx["vout"] if o["scriptPubKey"]["hex"] == f["m1_payout_script"]]
    assert receive == [] and int(c["member_vout"]) == -1, receive
    outs = sorted(sats(o["value"]) for o in tx["vout"])
    host_value, chan_out = int(c["host_value"]), int(c["channel"])
    spent = node.rpc("getrawtransaction", tx["vin"][0]["txid"], True)["vout"][tx["vin"][0]["vout"]]
    assert sats(spent["value"]) == chan_out, (spent, c)                   # the channel output, read from the chain
    # channel.md 4.5 at B_m = 0: the host's main output is the channel output less the fee and the 240 anchor, with
    # no topup; the two outputs are exactly the host's and the anchor
    assert outs == sorted([host_value, 240]) and host_value == chan_out - int(c["fee"]) - 240, (outs, c)
    for q in (f["chan"], f["dist"]):
        r = accept(node, q["tx"])
        assert not r["allowed"], (q["txid"], r)
    ended_when_buried(node, f, tool, ch, "current", tag)
    print(f"[{tag}] request by test switch at {t_ask}: deferred; the host forced member 1 from host_spare_by = "
          f"{started} (E - 184); its commitment {c['txid'][:16]}.. confirmed at {ch} with no output for member 1 "
          f"(outputs: host {host_value} = {chan_out} - fee {c['fee']} - anchor 240): member 1 received nothing, as owed; its channel payout and the "
          f"distribution transaction refused (input spent); no duty left")


SCENARIOS = {"stopped": scenario_stopped, "leaf": scenario_leaf, "forced": scenario_forced}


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
    print("PASS: S3-5, a drained member: no watch_by, the payouts watched, the penalty data kept, the payout at E "
          "shown not owed with the amount that applies; paid exactly that at E with the host stopped; nothing when "
          "the host forces it at host_spare_by")
    return 0


if __name__ == "__main__":
    sys.exit(main())
