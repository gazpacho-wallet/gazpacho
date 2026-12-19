#!/usr/bin/env python3
"""program_slice15_s23 (docs/SLICE-1.5-PLAN.md 2.2 S2 and 2.3 S3, with the
host's part of S4 that the test tool reaches today): a member leaves alone
with the host stopped, a sibling leaves after it, and the host later
recovers what it may. Every party a separate gazpacho-test process, the
chain a real Bitcoin Core regtest node behind Esplora look-alikes.

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

    python3 -I slice15_s23.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

Terms T1 with a lifetime of 144 (E = the begin + 180), 0.1 sat/vB. Shapes:
host + 4 (every leaf at depth 2: four steps a path) with S2, S3 and the
host's part; host + 9 (depth 3: five steps) with S2 and the host's part.

  S2 1. The factory goes Live on every party; the host is killed.
     2. m1 (a member at the shape's depth) previews and confirms leaving alone.
     3. Its steps go one level per block: each step's block is above its
        parent's; per step, the blocks from its first broadcast to its block
        are printed (the measurement of A, exit.md 4.3).
     5. The host starts again and stops (no node error). Its watch's
        classing of the path (S1) waits for P5 step 4 [PENDING P5].
     6. m1's exit ends (tree path done), never at risk. From the chain, for
        every member: each output its own path spends is unspent or spent by
        its own planned step (shared steps are the same txids), so nothing
        else took any member's way out; after the host's sweep the same check
        names exactly the untouched branch's members, spent by the sweep, so
        it can fail. The members that stayed broadcast nothing and started no
        exit. Their own at_risk display is U-2's, not in P4 [PENDING U-2]:
        a member that has not left runs no exit engine.
        GZ_S23_BREAK=late-check runs the "nothing else took it" check after
        the sweep instead: it must fail (the deliberately broken variant).
        GZ_S23_SHAPES=2 runs the depth-2 shape only.
  S3 (host + 4) m2, m1's sibling under the same depth-1 kickoff, leaves
     alone after S2 step 3: it broadcasts only its own leaf kickoff and leaf
     transaction (never the root or the shared kickoff), each tree txid is
     confirmed once, and on chain the tree is exactly m1's and m2's paths.
  Host (S2 step 5, S4 first half; the test tool --test-sweep until P5's
     recover command lands [SWITCH WHEN P5 LANDS]):
       - every root output's timeout spend at tip E - 6 is refused by the
         node (non-final), and the tool refuses it (not yet);
       - with a member of the untouched branch owed (--test-owed), the tool
         refuses that output (H15);
       - at tip E - 5 the spend of the root output into the untouched branch
         is accepted and mined, paying the host's own receive address; the
         tool's spend of the root output a member's path took is refused by
         the node (its input is spent): only the tree spent it.
     The deeper outputs (a kickoff's other output at E - 15 or E - 25, the
     channel outputs at H_leaf, the spare liquidity after 144 blocks) need
     P5's recover command [PENDING P5]: the test mines past H_leaf and checks
     that nothing spent them.
  Ledger (P1, tools/chain-ledger.py, from the chain alone, two look-alikes):
     from the factory output, every confirmed spend followed: funding =
     fees + 240 per anchor left + the host's sweep + each output left on a
     confirmed tree transaction, each output's value taken from the held
     tree's own bytes (the tool's print), never from the chain; every tree
     transaction on chain is the held tree's; nothing is left to any other
     script, so nothing went to anyone else.
  Members: each leaving member's preview says amount 0 (in Slice 1.5 a
     member is owed nothing: no channel, no balance), its confirm echoes it,
     and no output anywhere pays a member's wallet: a member ends with
     exactly what it is owed, zero, and its own coins (none) untouched.

Exits 77 (skipped) without bitcoind.
"""
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import cmd, kill_all, passphrase_file  # noqa: E402
import regtest_kit as rk  # noqa: E402
import slice1  # noqa: E402
from lobby import started  # noqa: E402

check = slice1.check
FUNDED_SAT = 20000000      # 0.2 coins: enough for a factory of nine members and its fee
TICK = ("--test-sign-tick-ms", "100")
LEDGER = os.path.join(slice1.TOOLS, "chain-ledger.py")
P2A = "51024e73"


def sat(btc):
    return int(round(float(btc) * 100000000))


def tool(w, work, n, height, *extra):
    """The host's test tool on a copy of the stopped host's folder (opening a
    journal can write): its sweep-round, sweep-tree, sweep-refused and
    sweep-spend lines. [SWITCH WHEN P5 LANDS: the recover preview and call.]"""
    src = os.path.join(w.work, "host")
    dst = os.path.join(work, "host-copy-%d" % n)
    shutil.rmtree(dst, ignore_errors=True)
    shutil.copytree(src, dst, symlinks=True)
    a = w.args("host", "host")
    a[a.index("--data-dir") + 1] = dst
    a += ["--test-sweep", str(height), "--test-passphrase-file", passphrase_file(), "--test-kdf-floor"] + list(extra)
    r = subprocess.run(a, capture_output=True, text=True, timeout=120)
    with open(os.path.join(work, "tool-%d.out" % n), "w") as f:
        f.write(r.stdout)
    lines = r.stdout.splitlines()

    def kv(line):
        return dict(x.split("=", 1) for x in line.split()[1:] if "=" in x)
    out = {k: [kv(x) for x in lines if x.startswith("sweep-" + k + " ") or x == "sweep-" + k]
           for k in ("round", "tree", "refused", "spend")}
    out["error"] = [x for x in lines if x.startswith("sweep-error")] + ([r.stderr.strip()] if r.returncode else [])
    out["rc"], out["path"] = r.returncode, os.path.join(work, "tool-%d.out" % n)
    return out


def accept(rt, txhex):
    return rt.cli("testmempoolaccept", json.dumps([txhex]))[0]


def confs(rt, txid):
    try:
        return rt.cli("getrawtransaction", txid, "1").get("confirmations", 0)
    except RuntimeError:
        return 0


def height_of(rt, txid):
    try:
        bh = rt.cli("getrawtransaction", txid, "1").get("blockhash")
    except RuntimeError:
        return None
    return rt.cli("getblockheader", bh)["height"] if bh else None


def spender(rt, txid, vout):
    """The confirmed or unconfirmed spender of txid:vout, from the look-alike's
    /outspend (gettxspendingprevout sees the mempool only), or None."""
    sp = json.loads(rt.esplora("/tx/%s/outspend/%d" % (txid, vout)))
    return sp.get("txid") if sp.get("spent") else None


def foreign_spends(rt, plans, tree, by_txid, ftxid, fvout):
    """Each member's own path, input by input, from the chain: every output a
    planned step spends (the funding output, then each step's parent's
    output) is either unspent or spent by that very step. Anything else (a
    spend no step of the member's own plan made) is listed as (member, step
    index, outpoint, spender): what would put the member at risk."""
    bad = []
    for n, path in sorted(plans.items()):
        for k, x in enumerate(path):
            if k == 0:
                op = (ftxid, int(fvout))
            else:
                op = (path[k - 1], int(tree[by_txid[x]]["vout"]))
            sp = spender(rt, *op)
            if sp is not None and sp != x:
                bad.append((n, k, op, sp))
    return bad


def mine_to(rt, h):
    while rt.node.tip() < h:
        rt.mine(min(25, h - rt.node.tip()))
        time.sleep(0.5)


def queued(p, start=0):
    """Every transaction p's chain port queued, with the line index: (index, parent, child or None),
    each txid in display order when it is one of the known ones (KNOWN), as logged otherwise."""
    out = []
    for i, line in enumerate(p.lines[start:], start):
        m = re.search(r"broadcast-queued id=\d+ txid=([0-9a-f]{64})", line)
        if m:
            out.append((i, disp(m.group(1)), None))
        m = re.search(r"package-queued id=\d+ parent=([0-9a-f]{64}) child=([0-9a-f]{64})", line)
        if m:
            out.append((i, disp(m.group(1)), disp(m.group(2))))
    return out


KNOWN = set()


def disp(x):
    r = bytes.fromhex(x)[::-1].hex()
    return r if r in KNOWN and x not in KNOWN else x


def both_orders(x):
    return {x, bytes.fromhex(x)[::-1].hex()}


def plans_of(ms, t, n_members, name):
    plans = {}
    for n, m in ms.items():
        hit = m.wait_for(r"exit-plan scope=%s steps=(\d+)" % t.tag, timeout=30)
        if hit:
            path = []
            for i in range(int(hit.group(1))):
                s = m.wait_for(r"exit-plan-step scope=%s i=%d txid=([0-9a-f]{64})" % (t.tag, i), timeout=5)
                path.append(s.group(1) if s else None)
            plans[n] = path
    check(len(plans) == n_members, "%s: every member saved its plan at Live (%d of %d)" % (name, len(plans), n_members))
    return plans


def leave(rt, m, mn, t, path, name, steps_left):
    """Preview, a stale confirm refused, the confirm; then a block every two
    seconds until the exit ends. Returns the line mark at the confirm, or None."""
    mark = m.mark()
    m.send(cmd(0x0701, (12, t.scope)))
    pre = m.wait_for(r'command-result id=\S* status=200 error=\S* params=\{"preview_id":"([0-9a-f]{32})",'
                     r'"amount_sat_estimate":(\d+),"fee_sat_estimate":(\d+),"blocks":(\d+)\}', timeout=30, start=mark)
    if not check(pre is not None, "%s: %s's preview answers" % (name, mn)):
        return None
    check(pre.group(2) == "0" and pre.group(3) == "0",
          "%s: %s's preview: amount 0 and fee 0 (owed nothing, anchors pre-paid)" % (name, mn))
    # P4 shows one block a step for the whole path; U-2's fewer blocks for a
    # partly published path is the view's blocks_left (not read here).
    check(int(pre.group(4)) == len(path), "%s: %s's preview: %s blocks for %d steps (%d not yet on chain)"
          % (name, mn, pre.group(4), len(path), steps_left))
    pid = bytes.fromhex(pre.group(1))
    mark = m.mark()
    m.send(cmd(0x0702, (12, t.scope), (14, bytes(16)), (16, struct.pack(">Q", 0))))
    res = m.wait_for(r"command-result id=\S* status=(\d+) error=(\S+)", timeout=30, start=mark)
    check(res is not None and res.group(1) == "410" and res.group(2) == "preview_expired",
          "%s: %s's confirm with another id: 410 preview_expired" % (name, mn))
    mark = m.mark()
    m.send(cmd(0x0702, (12, t.scope), (14, pid), (16, struct.pack(">Q", 0))))
    res = m.wait_for(r"command-result id=\S* status=(\d+)", timeout=30, start=mark)
    if not check(res is not None and res.group(1) == "202", "%s: %s leaves alone (202; got %s)"
                 % (name, mn, res.group(0) if res else "nothing")):
        return None
    sent_at = {}                                     # step txid -> the tip at its first broadcast
    end = time.time() + 600
    while time.time() < end and not slice1.has(m, r"exit_ended"):
        tip = rt.node.tip()
        for _, parent, _c in queued(m, mark):
            for x in both_orders(parent):
                sent_at.setdefault(x, tip)
        rt.mine(1)
        time.sleep(2)
    for _, parent, _c in queued(m, mark):
        for x in both_orders(parent):
            sent_at.setdefault(x, rt.node.tip())
    # The end is the tree path's: exit_ended alone, never with another end's words.
    check(slice1.has(m, r"exit_ended") and not slice1.has(m, r"unexplained_spend|at_risk|funding_spent_elsewhere"),
          "%s: %s's exit ends with its tree path done, never at risk" % (name, mn))
    return mark, sent_at


def decode(rt, txhex):
    return rt.cli("decoderawtransaction", txhex)


def shape(exe, work, rt, second, depth, n_members, with_s3):
    name = "S2 depth %d" % depth + (" + S3" if with_s3 else "")
    wdir = os.path.join(work, "s2d%d" % depth)
    os.makedirs(wdir, exist_ok=True)
    w = slice1.ChainWorld(exe, wdir, "s2d%d" % depth, rt)
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address" % name):
            return
        host_spk = rt.cli("-rpcwallet=miner", "getaddressinfo", addr)["scriptPubKey"]
        rt.pay(addr, FUNDED_SAT)
        h = w.host(*TICK)
        if not check(started(h) and w.hkey is not None, "%s: the host starts" % name):
            return
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % FUNDED_SAT, timeout=60) is not None,
              "%s: the host's wallet port finds its coin" % name)
        t = slice1.Terms(w.hkey, 900, target=n_members, minimum=n_members, lifetime=144)
        w.open(h, t)
        names = ["m%d" % (i + 1) for i in range(n_members)]
        ms = {n: w.member(n, "--member-signing", "auto", *TICK) for n in names}
        check(all(started(m) for m in ms.values()), "%s: %d members start" % (name, n_members))
        for n in names:
            w.join(ms[n], t)
        check(slice1.state(h, t, "host", slice1.FUNDING, timeout=300), "%s: the round is signed" % name)
        # S2 1: Live everywhere, then the host is gone.
        if not check(slice1.bury(rt, [h] + list(ms.values()), t, timeout=180), "%s 1: every party goes Live" % name):
            return
        plans = plans_of(ms, t, n_members, name)
        kill_all([h])
        h.exit_code(10)

        # The held tree, from the host's journal (the test tool, at the tip: nothing yet).
        o = tool(w, wdir, 1, rt.node.tip())
        if not check(o["rc"] == 0 and not o["error"] and len(o["round"]) == 1,
                     "%s: the tool reads the one signed round (%s)" % (name, o["error"][:2])):
            return
        rnd = o["round"][0]
        E = int(rnd["end"])
        ftxid, fvout = rnd["funding"].split(":")
        famount = int(rnd["amount"])
        tree = {int(x["node"]): x for x in o["tree"]}
        by_txid = {x["txid"]: i for i, x in tree.items()}
        KNOWN.update(by_txid)
        check(all(x in by_txid for p in plans.values() for x in p),
              "%s: every member's planned step is a transaction of the host's held tree" % name)
        check(not o["spend"] and all(x["why"] == "not-yet" for x in o["refused"]),
              "%s: at the tip (%d, E = %d) the tool sweeps nothing: not yet" % (name, rt.node.tip(), E))
        dec = {i: decode(rt, x["tx"]) for i, x in tree.items()}
        kids = {i: [j for j, y in tree.items() if int(y["parent"]) == i] for i in tree}

        at_depth = sorted(n for n, p in plans.items() if len(p) == depth + 2)
        if not check(bool(at_depth), "%s: a member at depth %d" % (name, depth)):
            return
        m1n = at_depth[0]
        path1 = plans[m1n]
        sib = [n for n in at_depth if n != m1n and plans[n][:depth] == path1[:depth]]
        if with_s3 and not check(bool(sib), "%s: m1's sibling under the same depth-%d kickoff" % (name, depth - 1)):
            return

        # S2 2-3: m1 leaves alone, one level per block.
        r = leave(rt, ms[m1n], m1n, t, path1, name + " 2", len(path1))
        if r is None:
            return
        mark1, sent1 = r
        hs = [height_of(rt, x) for x in path1]
        check(all(x is not None for x in hs) and all(hs[k] > hs[k - 1] for k in range(1, len(hs))),
              "%s 3: m1's steps confirm one level per block (heights %s)" % (name, hs))
        a_meas = [(hs[k] - sent1[x]) if hs[k] is not None and x in sent1 else None for k, x in enumerate(path1)]
        print("%s 4: A measured, blocks from first broadcast to its block, per step: %s" % (name, a_meas))
        check(all(a is not None and 1 <= a <= 6 for a in a_meas),
              "%s 4: every step mined within A = 6 blocks of its broadcast (%s)" % (name, a_meas))
        q1 = [p for _, p, _c in queued(ms[m1n], mark1)]
        check(q1 and all(x in path1 for x in q1), "%s 3: m1 broadcast only its own path's steps (%d sent)"
              % (name, len(q1)))

        on_chain = set(path1)
        anchors_spent = {p for _, p, c in queued(ms[m1n], mark1) if c}
        if with_s3:
            # S3: the sibling after S2 step 3: only its own two steps.
            m2n = sib[0]
            path2 = plans[m2n]
            # m2's own path, from the chain: its shared steps spent by its own planned txids, nothing else.
            bad = foreign_spends(rt, {m2n: path2}, tree, by_txid, ftxid, fvout)
            check(not bad, "%s: %s, m1's sibling, has every input of its path unspent or spent by its own step "
                  "while m1's path publishes (%s)" % (name, m2n, bad[:2]))
            r = leave(rt, ms[m2n], m2n, t, path2, "S3", len(path2) - depth)
            if r is None:
                return
            mark2, _ = r
            q2 = {p for _, p, _c in queued(ms[m2n], mark2)}
            own = set(path2[depth:])
            check(q2 and q2 <= own, "S3: %s broadcast only its own leaf kickoff and leaf transaction (%d sent, of %d)"
                  % (m2n, len(q2), len(own)))
            check(not (q2 & set(path2[:depth])), "S3: %s never broadcast the root or the shared kickoff" % m2n)
            check(all(confs(rt, x) >= 1 for x in path2), "S3: %s's whole path is on chain" % m2n)
            on_chain |= set(path2)
            anchors_spent |= {p for _, p, c in queued(ms[m2n], mark2) if c}
        # On chain, the tree is exactly the paths published, each txid once.
        confirmed = {x["txid"] for x in tree.values() if confs(rt, x["txid"]) > 0}
        check(confirmed == on_chain,
              "%s: on chain exactly the published paths (%d tree transactions)" % (name, len(on_chain)))
        leavers = {m1n} | ({sib[0]} if with_s3 else set())
        # S2 6, from the chain: for every member, each output its own path spends is unspent or spent
        # by its own planned step (the published paths are shared steps, the same txids), so no
        # member's way out was taken by anything else. (The members' own at_risk display is U-2's,
        # not in P4: a member that has not left runs no exit engine [PENDING U-2].)
        bad = foreign_spends(rt, plans, tree, by_txid, ftxid, fvout)
        if os.environ.get("GZ_S23_BREAK") != "late-check":
            check(not bad, "%s 6: every member's path inputs are unspent or spent by its own steps (%d members; %s)"
                  % (name, len(plans), bad[:2]))
        stayers = [n for n in ms if n not in leavers]
        check(stayers and not any(queued(ms[n]) for n in stayers)
              and not any(slice1.has(ms[n], r"exit_ended|exit_step|unexplained_spend") for n in stayers),
              "%s 6: the %d members that stayed broadcast nothing and started no exit" % (name, len(stayers)))

        # S2 5: the host starts again (its classing of the path is P5 step 4's).
        h2 = w.host(*TICK)
        check(started(h2), "%s 5: the host starts again" % name)
        time.sleep(3)
        h2.stop()
        h2.exit_code(10)
        w.clean(name + " before the host's sweeps")
        for m in ms.values():
            m.stop()

        # Host: the root outputs at E - 6 (refused) and E - 5 (the untouched branch's swept).
        root = tree[0]
        rk_ids = kids[0]
        taken = {i for i in rk_ids if tree[i]["txid"] in on_chain}
        free = [i for i in rk_ids if i not in taken]
        if not check(bool(free) and bool(taken), "%s: the root has outputs taken by the paths and outputs untouched"
                     % name):
            return
        mine_to(rt, E - 6)
        of = tool(w, wdir, 2, E - 6, "--test-sweep-force")
        check(len(of["refused"]) == len(rk_ids) and all(x["why"] == "not-yet" for x in of["refused"]),
              "%s: at E - 6 the tool refuses every root output: not yet" % name)
        check(of["rc"] == 0 and not of["error"] and len(of["spend"]) == len(rk_ids),
              "%s: forced at E - 6, the tool builds every root output's spend for the node to judge" % name)
        for x in of["spend"]:
            a = accept(rt, x["tx"])
            if int(x["node"]) in taken:
                check(not a.get("allowed"), "%s: at E - 6 the node refuses the host's spend of the taken root output "
                      "%s (%s)" % (name, x["vout"], a.get("reject-reason")))
            else:
                check(not a.get("allowed") and a.get("reject-reason") == "non-final",
                      "%s: at E - 6 the node refuses the host's spend of root output %s: non-final (%s)"
                      % (name, x["vout"], a.get("reject-reason")))
        owed_member = int(tree[free[0]]["first"]) + 1
        ow = tool(w, wdir, 3, E - 5, "--test-owed", str(owed_member))
        check([int(x["node"]) for x in ow["refused"] if x["why"] == "owed"] == [free[0]],
              "%s (S4): member %d owed, the tool refuses the output above it (H15)" % (name, owed_member))
        mine_to(rt, E - 5)
        oa = tool(w, wdir, 4, E - 5)
        spends = {int(x["node"]): x for x in oa["spend"]}
        check(set(spends) == set(rk_ids) and not oa["refused"], "%s: at E - 5 the tool builds every root output's spend"
              % name)
        sweeps, swept = [], {}
        for i in rk_ids:
            x = spends.get(i)
            if not x:
                continue
            a = accept(rt, x["tx"])
            if i in taken:
                check(not a.get("allowed") and "missing" in str(a.get("reject-reason")),
                      "%s: the host cannot spend root output %s, which m1's path took (%s)"
                      % (name, x["vout"], a.get("reject-reason")))
                continue
            check(a.get("allowed"), "%s: at E - 5 the node accepts the host's spend of root output %s (%s)"
                  % (name, x["vout"], a.get("reject-reason")))
            d = decode(rt, x["tx"])
            check(len(d["vout"]) == 1 and d["vout"][0]["scriptPubKey"]["hex"] == host_spk
                  and sat(d["vout"][0]["value"]) == int(x["out"]) and d["locktime"] == E - 5,
                  "%s: the spend pays %s sat to the host's own address, lock time E - 5" % (name, x["out"]))
            # The leaf the spend reveals (Bitcoin Core checks it against the output's key) is
            # <E - 5> OP_CLTV OP_DROP <32-byte key> OP_CHECKSIG: the timeout is in the script, so a
            # spend with an earlier lock time fails by consensus, not by the tool's choice.
            wit = d["vin"][0].get("txinwitness", [])
            leaf = bytes.fromhex(wit[1]) if len(wit) == 3 else b""
            n_ = E - 5
            num = n_.to_bytes((n_.bit_length() + 8) // 8, "little")
            check(leaf[:1 + len(num)] == bytes([len(num)]) + num and leaf[1 + len(num):3 + len(num)] == b"\xb1\x75"
                  and leaf[3 + len(num):4 + len(num)] == b"\x20" and leaf[-1:] == b"\xac"
                  and len(leaf) == len(num) + 37,
                  "%s: the host's spend reveals the leaf <E - 5> OP_CLTV OP_DROP <key> OP_CHECKSIG (%s)"
                  % (name, leaf.hex()))
            sweeps.append((rt.cli("sendrawtransaction", x["tx"]), int(x["out"]), int(x["fee"])))
            swept[i] = sweeps[-1][0]
        rt.mine(1)
        check(all(height_of(rt, s) == E - 4 for s, _o, _f in sweeps), "%s: the host's sweep is mined in block E - 4" % name)
        # The path check sees a spend that is not a member's own step: after the sweep it names
        # exactly the untouched branch's members, at their root step, spent by the host's sweep.
        bad = foreign_spends(rt, plans, tree, by_txid, ftxid, fvout)
        want = {(n, 1, (tree[0]["txid"], int(tree[f]["vout"])), swept.get(f))
                for f in free for n, p in plans.items() if p[1] == tree[f]["txid"]}
        if os.environ.get("GZ_S23_BREAK") == "late-check":
            check(not bad, "%s 6 (broken variant, the check after the sweep): no member's path input spent elsewhere (%s)"
                  % (name, bad[:2]))
        check(want and set(bad) == want,
              "%s: the path check names the host's sweep: %d members' root input spent by it (%s)"
              % (name, len(want), sorted(bad)[:1]))
        # [PENDING P5: the deeper outputs (E - 15, E - 25), the channels at
        # H_leaf, the spares after 144 blocks.] Past H_leaf, nothing took them.
        mine_to(rt, E + 3)

        # The ledger, from the chain alone.
        left = {}                                  # script -> expected sat, from the held tree's bytes
        groups = []
        n_anchor_left = 0
        for x in sorted(on_chain):
            i = by_txid[x]
            for v in dec[i]["vout"]:
                spk = v["scriptPubKey"]["hex"]
                if spk == P2A:
                    if x not in anchors_spent:
                        n_anchor_left += 1
                    continue
                child = [j for j in kids[i] if int(tree[j]["vout"]) == v["n"]]
                if child and tree[child[0]]["txid"] in on_chain:
                    continue
                if child and i == 0:
                    continue                       # the root's untouched output: the host's sweep
                check(spender(rt, x, v["n"]) is None, "%s: output %s:%d (%s) is unspent past H_leaf [PENDING P5]"
                      % (name, x[:12], v["n"], "a kickoff's other output" if child else "channel or spare"))
                left[spk] = left.get(spk, 0) + sat(v["value"])
        for k, (spk, v) in enumerate(sorted(left.items())):
            groups += ["--group", "pending%d=%s" % (k, spk), "--expect", "pending%d=%d" % (k, v)]
        host_total = sum(v for _, v, _f in sweeps)
        # Each fee as the held tree's bytes pre-pay it (its input's value from
        # the parent's held bytes, the root's from the round), and the sweeps'
        # as the tool built them: the chain must show exactly these.
        fees = []
        for x in sorted(on_chain):
            i = by_txid[x]
            par = int(tree[i]["parent"])
            vin = famount if par < 0 else sat(dec[par]["vout"][int(tree[i]["vout"])]["value"])
            fees += ["--expect-fee", "%s=%d" % (x, vin - sum(sat(v["value"]) for v in dec[i]["vout"]))]
        fees += sum((["--expect-fee", "%s=%d" % (s_, f_)] for s_, _o, f_ in sweeps), [])
        # The funding's other output is the host's change, outside the factory:
        # named, its total not checked (the factory's side is, to the satoshi).
        fund = rt.cli("getrawtransaction", ftxid, "1")
        change = [o_["scriptPubKey"]["hex"] for o_ in fund["vout"] if o_["n"] != int(fvout)]
        groups += sum((["--group", "change=" + c_] for c_ in change), [])
        tf = os.path.join(wdir, "tree.txt")
        with open(tf, "w") as f:
            f.write("\n".join(x["txid"] for x in tree.values()) + "\n")
        a = [sys.executable, "-I", LEDGER, "--server", rt.url, "--server", second.url, "--funding", str(FUNDED_SAT), "--unchecked-groups",
             "--tree-file", tf, "--follow", "%s:%s" % (ftxid, fvout), "--group", "host=" + host_spk,
             "--expect", "host=%d" % host_total, "--expect", "anchor=%d" % (240 * n_anchor_left)] + groups + fees
        r = subprocess.run(a, capture_output=True, text=True, timeout=300)
        with open(os.path.join(wdir, "ledger.out"), "w") as f:
            f.write(r.stdout + r.stderr)
        check(r.returncode == 0, "%s: the ledger balances to the satoshi from the chain: %d = fees (each as held) + change + %d anchors left "
              "+ %d to the host + %d on outputs pending P5 (exit %d: %s)"
              % (name, FUNDED_SAT, n_anchor_left, host_total, sum(left.values()), r.returncode,
                 (r.stderr.strip() or r.stdout.strip().splitlines()[-1:] or [""])[-1][:200]))
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    second = None
    try:
        # A second look-alike for the ledger, on another spelling of the host.
        second = rk.Shim(rt.node, name="second", host="localhost", log=os.path.join(work, "esplora-second.log"))
        only = os.environ.get("GZ_S23_SHAPES", "2,3").split(",")
        if "2" in only:
            shape(exe, work, rt, second, 2, 4, True)
        if "3" in only:
            shape(exe, work, rt, second, 3, 9, False)
    finally:
        if second:
            second.stop()
        rt.stop()
    return check.result("program_slice15_s23", work)


if __name__ == "__main__":
    sys.exit(main())
