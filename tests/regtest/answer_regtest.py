#!/usr/bin/env python3
"""Slice 3, piece S3-2 on a real Bitcoin Core regtest node: the host answers a
member's close_request by forcing its path and its latest co-signed
commitment (spec/exit.md CH-21, H-4, 4.3, 4.4; docs/SLICE-3-PLAN.md S3-R1,
S3-R5, S3-T1, S3-T2, S3-T6, S3-T8).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. THE KEYS ARE TEST KEYS.

A T1-4 design-2 tree at 0.1 sat/vB (funding 804,835), built and signed by
tests/regtest/force_regtest with the test keys, funded and buried. The host
runs its scheduler (core/exit/exit_force.h) at every tip with force_plan kept
in a file (force_regtest host), so a restart reads only what was saved.
Balances stay at or below UNPROTECTED_MAX (1,000 sat on a 100,000-sat
channel) until the balance gate closes (plan section 6): 1,000 and 200.

  answered  member 1 (b = 1,000) asks mid-life, long before any notice, the
            wind-down or host_spare_by. Asserted: forcing starts in the block
            the request arrived (T_recv), never earlier, with no notice; the
            host broadcasts exactly member 1's held path (every txid equal to
            the held bytes) and then its latest co-signed commitment (txid
            equal); the commitment confirms by T_recv + CLOSE_ANSWER_BLOCKS
            (144), buried with M_host to spare; member 1's output is exactly
            1,000 at its receive script; the host's output is the channel
            minus b, the commitment's fee (read from the confirmed bytes, at
            0.1 sat/vB of its own size) and the 240-sat anchor; the member
            spends nothing; ended_how 9. Then at tip E: the channel payout of
            member 1 is refused (input spent) and every sibling's payout
            whose input is still unspent is accepted: their seats untouched.
  dust      b = 200: the output is 330 and the host's 130 lower (the topup,
            channel.md 4.5). With K-H2 (the host dies after saving the
            request, before any broadcast: the restarted host forces from the
            file) and K-H3 (after the leaf kickoff confirmed: the restart
            rebuilds every transaction with the same txids and broadcasts only
            the missing steps, each once).
  khost1    K-H1: the host dies after the receipt, before its save: the
            restarted host starts nothing; the member's resend 3 blocks later
            is saved with that tip, and the answer is due from it.
  late      the host is off until host_force_by + 1, and the request arrives
            then: nothing is saved (force_plan holds no request) and the host
            broadcasts nothing through tip E; at tip E the distribution transaction (its
            held txid) is accepted and pays member 1 at least its capacity.

It starts its own regtest bitcoind (own datadir, a free RPC port on the
loopback address, listen=0, no peers; force_regtest.py's Node), runs, and
stops it.

usage: answer_regtest.py FORCE_REGTEST WORKDIR
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from force_regtest import Node, run, kv, sats, accept, conf_height  # noqa: E402
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

WALLET = "gz-answer"
B = 3
RATE = 100        # sat/kvB: the owner's 0.1 sat/vB
CAPACITY = 100000
A = 6
M_HOST = 8
CAB = 144         # CLOSE_ANSWER_BLOCKS (exit.md 4.3)
ANCHOR = 240      # the host commitment's P2A anchor
DUST = 330


def build(node, tool, bal, tag):
    addr = node.rpc("getnewaddress", wallet=WALLET)
    w = run([tool, "params"]).split()
    amount, script = int(w[w.index("funding") + 1]), w[w.index("script") + 1]
    assert amount == 804835, amount
    info = node.rpc("getdescriptorinfo", f"rawtr({script[4:]})")
    fund_addr = node.rpc("deriveaddresses", info["descriptor"])[0]
    ftxid = node.rpc("sendtoaddress", fund_addr, f"{amount / 1e8:.8f}", wallet=WALLET)
    mine_blocks(node.rpc, B, addr)
    ftx = node.rpc("getrawtransaction", ftxid, True)
    vout = next(o["n"] for o in ftx["vout"] if o["scriptPubKey"]["hex"] == script)
    tip0 = node.rpc("getblockcount")
    ewd = tip0 + 150
    E = ewd + 190
    f = {"addr": addr, "ftxid": ftxid, "vout": vout, "amount": amount, "tip0": tip0, "ewd": ewd, "E": E, "bal": bal}
    f.update(parse(run([tool, "build", ftxid, str(vout), str(amount), str(E), f"bal={bal}"])))
    print(f"[{tag}] T1-4 design 2: funding {ftxid}:{vout}, {amount} sat; E_wd {ewd}, E {E}; b = {bal}")
    return f


def parse(text):
    nodes, payouts, depths, commit = [], [], {}, None
    for line in text.splitlines():
        w = line.split()
        if not w:
            continue
        if w[0] == "node":
            nodes.append(kv(w))
        elif w[0] == "payout":
            d = kv(w)
            d["pays"] = []
            payouts.append(d)
        elif w[0] == "pays":
            payouts[int(w[1])]["pays"].append((int(w[2]), int(w[3]), w[4]))
        elif w[0] == "member":
            depths[int(w[1])] = (int(w[3]), int(w[5]))
        elif w[0] == "commit":
            commit = kv(w[1:])
    chan = next(q for q in payouts if q["kind"] == "3" and q["first"] == "0")
    leaf = int(chan["node"])
    path, i = [], leaf
    while i >= 0:
        path.append(i)
        i = int(nodes[i]["parent"])
    path.reverse()
    return {"nodes": nodes, "payouts": payouts, "depths": depths, "commit": commit, "chan": chan, "path": path}


def host(tool, f, plan, tip, flags, ask, kill="-"):
    dep = [str(f["depths"][m][0]) for m in sorted(f["depths"])]
    cmd = [tool, "host", plan, str(f["E"]), str(f["ewd"]), str(tip), flags, "1" if ask else "0", "0", kill] + dep
    r = subprocess.run(cmd, capture_output=True, text=True)
    if kill != "-" and r.returncode == 3:
        return None                                             # the host died where it was told to
    if r.returncode != 0:
        sys.exit(f"{' '.join(cmd)} failed ({r.returncode}): {r.stderr.strip()}")
    out = {"acts": [], "request": None, "answer": None, "plan": None}
    for line in r.stdout.splitlines():
        w = line.split()
        if w[0] == "request":
            out["request"] = w[1]
        elif w[0] == "answer":
            out["answer"] = {k: int(v) for k, v in kv(w[1:]).items()}
        elif w[0] == "plan":
            out["plan"] = {k: int(v) for k, v in kv(w[1:]).items()}
        elif w[0] == "act":
            out["acts"].append(w[1])
    return out


def scenario(node, tool, work, mode):
    bal = 200 if mode == "dust" else 1000
    f = build(node, tool, bal, mode)
    addr, E, nodes, commit, path = f["addr"], f["E"], f["nodes"], f["commit"], f["path"]
    d1, plen = f["depths"][0]
    assert plen == len(path) == d1 + 2 == 4, (f["depths"], path)
    plan = os.path.join(work, mode + ".force_plan")
    member_main = 0 if bal == 0 else max(bal, DUST)
    assert int(commit["member_value"]) == member_main and int(commit["balance"]) == bal
    assert int(commit["topup"]) == (DUST - bal if 0 < bal < DUST else 0)
    queue = [(nodes[i]["txid"], nodes[i]["tx"]) for i in path] + [(commit["txid"], commit["tx"])]
    held = [t for t, _ in queue]

    first = host(tool, f, plan, node.rpc("getblockcount"), "0000", False)
    fb = first["plan"]["force_by"]
    assert fb == E - 40 and first["plan"]["spare_by"] == E - 184, first["plan"]
    # mid-life: before notice_at (here tip0 + 12: the factory is short), host_spare_by and the wind-down
    t_ask = f["tip0"] + 2 if mode != "late" else fb + 1
    assert mode == "late" or t_ask + 3 < first["plan"]["notice"], first["plan"]
    flags = {"f": 0, "o": 0, "l": 0}
    seen, sent = {}, []
    asked_at, resend_at, t_recv, answer = None, None, None, None
    killed_after_save = False
    rebuilt = False
    end = E if mode in ("answered", "late") else None
    while True:
        tip = node.rpc("getblockcount")
        if end is not None and tip >= end:
            break
        if end is None and flags["o"]:
            break
        if tip > E:
            sys.exit(f"[{mode}] ran past E")
        if mode == "late" and tip < t_ask:                       # the host is off until host_force_by + 1
            node.rpc("generatetoaddress", 1, addr)
            continue
        ask = False
        kill = "-"
        if tip == t_ask:
            ask, asked_at = True, tip
            if mode == "khost1":
                kill = "before_save"
                resend_at = tip + 3                             # the member resends at its next connection
            if mode == "dust":
                kill = "after_save"
        if resend_at is not None and tip == resend_at:
            ask = True
        fl = f"{flags['f']}{flags['o']}{flags['l']}0"
        out = host(tool, f, plan, tip, fl, ask, kill)
        if out is None:
            if kill == "before_save":
                assert host(tool, f, plan, tip, fl, False)["answer"] is None   # nothing saved
                seen["killed_before_save"] = tip
            else:
                killed_after_save = True
                seen["killed_after_save"] = tip
            node.rpc("generatetoaddress", 1, addr)
            continue
        if mode == "late" and ask:
            assert out["request"] == "late" and out["answer"] is None, out   # nothing saved
        if ask and mode != "late":
            assert out["request"] == "save", (tip, out)
        if out["answer"] and t_recv is None:
            t_recv, answer = out["answer"]["t_recv"], out["answer"]
        if out["answer"]:
            assert out["answer"]["t_recv"] == t_recv            # never moved
        for act in out["acts"]:
            assert act not in seen, (act, tip)
            seen[act] = tip
            if act == "FORCE":
                flags["f"] = 1
            elif act == "END_LOSS":
                flags["l"] = 1
        # K-H3: the host restarts once the leaf kickoff is confirmed: every transaction rebuilt, same txids
        if mode == "dust" and not rebuilt and len(sent) >= len(path) - 1 and conf_height(node, sent[-1]) is not None:
            g = parse(run([tool, "build", f["ftxid"], str(f["vout"]), str(f["amount"]), str(E), f"bal={bal}"]))
            assert [n["txid"] for n in g["nodes"]] == [n["txid"] for n in nodes]
            assert g["commit"]["txid"] == commit["txid"]                 # its signature's nonce is fresh, its txid not
            resumed = [(t, x) for t, x in [(g["nodes"][i]["txid"], g["nodes"][i]["tx"]) for i in g["path"]]
                       + [(g["commit"]["txid"], g["commit"]["tx"])] if conf_height(node, t) is None]
            assert [t for t, _ in resumed] == [t for t, _ in queue], (resumed, queue)   # only the missing steps
            queue = resumed
            rebuilt = True
            seen["rebuilt"] = tip
        if flags["f"] and queue:
            if not sent or conf_height(node, sent[-1]) is not None:
                txid, tx = queue.pop(0)
                assert txid not in sent
                assert node.rpc("sendrawtransaction", tx) == txid, txid
                sent.append(txid)
        ch = conf_height(node, commit["txid"])
        if ch is not None and tip - ch + 1 >= B:
            flags["o"] = 1
        node.rpc("generatetoaddress", 1, addr)

    if mode == "late":
        assert "FORCE" not in seen and sent == [], (seen, sent)
        assert seen.get("END_LOSS") == fb + 1, seen              # H20 only
        tip = node.rpc("getblockcount")
        assert tip == E
        dist = next(q for q in f["payouts"] if q["node"] == "-1")
        r = accept(node, dist["tx"])
        assert r["allowed"] and r["txid"] == dist["txid"], r
        paid = [a for m, a, _ in dist["pays"] if m == 0]
        assert len(paid) == 1 and paid[0] >= CAPACITY, dist["pays"]
        print(f"[late] request at host_force_by + 1 = {fb + 1}: not saved, only end_loss; nothing broadcast "
              f"through tip E = {E}; the distribution transaction {dist['txid'][:16]}.. accepted at tip E, paying "
              f"member 1 {paid[0]}")
        return
    exp_recv = asked_at + 3 if mode == "khost1" else asked_at
    assert t_recv == exp_recv, (t_recv, exp_recv)
    assert answer["due"] == t_recv + CAB and answer["start_by"] == t_recv + CAB - M_HOST - (d1 + 3) * A, answer
    assert seen["FORCE"] == (t_recv + 1 if killed_after_save else t_recv), seen   # K-H2: the restart's first tip
    assert seen["FORCE"] <= answer["start_by"] and "NOTICE" not in seen and "END_LOSS" not in seen, seen
    assert sent == held, (sent, held)                           # the held path, then the commitment, each once
    ch = conf_height(node, commit["txid"])
    for t in sent:
        assert conf_height(node, t) is not None, t
    assert ch <= answer["due"] and ch + (B - 1) + M_HOST <= answer["due"], (ch, answer)
    ctx = node.rpc("getrawtransaction", commit["txid"], True)
    vins = sum(sats(node.rpc("getrawtransaction", v["txid"], True)["vout"][v["vout"]]["value"]) for v in ctx["vin"])
    outs = [sats(o["value"]) for o in ctx["vout"]]
    fee = vins - sum(outs)
    assert vins == int(commit["channel"]), (vins, commit)
    assert fee == (ctx["vsize"] * RATE + 999) // 1000 == int(commit["fee"]), (fee, ctx["vsize"], commit["fee"])
    mo = ctx["vout"][int(commit["member_vout"])]
    assert sats(mo["value"]) == member_main and mo["scriptPubKey"]["hex"] == commit["member_script"], mo
    topup = DUST - bal if 0 < bal < DUST else 0
    host_value = vins - bal - fee - ANCHOR - topup
    assert host_value in outs and int(commit["host_value"]) == host_value, (outs, host_value)
    assert sorted(outs) == sorted([host_value, member_main, ANCHOR]), outs
    how = run([tool, "how", str(ch), str(E)]).split()
    assert how == ["ended_how", "9"], how
    if mode == "khost1":
        assert seen["killed_before_save"] == asked_at
    if mode == "dust":
        assert killed_after_save and rebuilt, seen
    msg = (f"[{mode}] asked at {asked_at}" + (f" (lost before the save; resent and saved at {t_recv})" if mode == "khost1" else "")
           + f"; T_recv {t_recv}, start_by {answer['start_by']}, due {answer['due']}; forcing at {seen['FORCE']}"
           + (" (the restart after the save)" if killed_after_save else "") + "; no notice")
    print(msg)
    print(f"[{mode}] path of {len(path)} (held txids) and the commitment {commit['txid'][:16]}.. confirmed at {ch} <= "
          f"due - (B - 1) - M_host = {answer['due'] - B + 1 - M_HOST}; member 1 gets {member_main} (b = {bal}, topup "
          f"{topup}); host {host_value} = {vins} - {bal} - fee {fee} - {ANCHOR} - {topup}; ended_how 9"
          + (f"; restarted at {seen['rebuilt']} with the same txids, only missing steps sent" if rebuilt else ""))
    if mode != "answered":
        return
    # at tip E: member 1's channel payout refused (its input spent); every sibling payout whose input is unspent valid
    assert node.rpc("getblockcount") == E
    r = accept(node, f["chan"]["tx"])
    assert not r["allowed"] and r.get("reject-reason") in ("missing-inputs", "bad-txns-inputs-missingorspent"), r
    # every payout, classified from the tree alone (rev266a L-3): its input spent by member 1's held path or
    # commitment, its input's transaction never published, or its input live; then the chain must agree exactly
    spent_by_path = {(int(nodes[i]["parent"]), int(nodes[i]["vout"])) for i in path} | {(path[-1], 0)}
    want = {"spent": [], "unpublished": [], "live": []}
    for q in f["payouts"]:
        at = (int(q["node"]), int(q["vout"]))
        if at in spent_by_path or at[0] == -1:                    # the funding: spent by the root kickoff
            want["spent"].append(q["txid"])
        elif at[0] >= 0 and at[0] not in path:
            want["unpublished"].append(q["txid"])
        else:
            want["live"].append(q["txid"])
    got = {"spent": [], "unpublished": [], "live": []}
    path_vins = set()
    for t in sent:
        for v in node.rpc("getrawtransaction", t, True)["vin"]:
            path_vins.add((v["txid"], v["vout"]))
    for q in f["payouts"]:
        vin = node.rpc("decoderawtransaction", q["tx"])["vin"][0]
        r = accept(node, q["tx"])
        if (vin["txid"], vin["vout"]) in path_vins:
            assert not r["allowed"] and r.get("reject-reason") in ("missing-inputs", "bad-txns-inputs-missingorspent"), r
            got["spent"].append(q["txid"])
        elif conf_height(node, vin["txid"]) is None:
            assert not r["allowed"], r
            got["unpublished"].append(q["txid"])
        else:
            assert node.rpc("gettxout", vin["txid"], vin["vout"], True) is not None, (q["txid"], "spent elsewhere")
            assert r["allowed"] and r["txid"] == q["txid"], (q["txid"], r)
            got["live"].append(q["txid"])
    assert got == want, (got, want)
    sib_live = [q["txid"] for q in f["payouts"] if q["txid"] in got["live"] and not any(m == 0 for m, _, _ in q["pays"])]
    assert f["chan"]["txid"] in got["spent"]
    assert len(sib_live) >= 2 and all(t in got["spent"] for t in want["spent"]), got   # members 2, 3, 4 have live seats
    print(f"[answered] at tip E, all {len(f['payouts'])} payouts classified as the tree says: {len(got['spent'])} on "
          f"outputs member 1's path or commitment spent (refused, the channel payout among them), "
          f"{len(got['unpublished'])} on outputs never published, {len(got['live'])} on live outputs accepted with "
          f"their held txids ({len(sib_live)} of them the siblings')")


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    tool, work = sys.argv[1], sys.argv[2]
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    modes = sys.argv[3:] or ["answered", "dust", "khost1", "late"]
    for mode in modes:
        node = Node(bindir, os.path.join(work, mode))
        try:
            node.rpc("createwallet", WALLET)
            addr = node.rpc("getnewaddress", wallet=WALLET)
            mine_blocks(node.rpc, 101, addr)
            scenario(node, tool, work, mode)
        finally:
            node.stop()
    print("PASS: S3-2, the host answers a close request by forcing from T_recv; the member's output is max(b, 330) "
          "to the sat, due by T_recv + 144; kill points K-H1, K-H2, K-H3; a request after host_force_by starts nothing")
    return 0


if __name__ == "__main__":
    sys.exit(main())
