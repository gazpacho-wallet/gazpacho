#!/usr/bin/env python3
"""program_slice15_s1, program_slice15_s4, program_slice15_s4_owed
(docs/SLICE-1.5-PLAN.md 2.1 S1, 2.4 S4 and P5's tests; build step 7's
negative, crash and reorganisation cases). Built on tentative owner
decisions (2026-12-07); to be compared with the owner's final answers.

    python3 -I slice15_host.py PATH_TO_GAZPACHO_TEST WORK_DIR CASE [BITCOIN_BIN_DIR]

CASE is s1, s4 or s4_owed. Every party is its own gazpacho-test process,
the chain a real Bitcoin Core regtest node behind the Esplora look-alike.
Each fee is 0.1 sat/vB. Every amount is checked to the satoshi by the
independent ledger (tools/chain-ledger.py, P1), never by the program's own
word. Exits 77 (skipped) without bitcoind.

  s1 (plan 2.1; host + 3): the host recovers through its recover command.
     1. The factory goes Live; every member stops.
     2. The preview: the root kickoff (the tree's own transaction) and one
        sweep of every root output, valid from E - 5 (INTERIM).
     3. The confirm: the kickoff broadcast is the tree's, byte for byte; it is
        mined. The host is killed (SIGKILL) and started again: still
        recovering, no destination taken.
     4. At tip E - 6 the sweep (the tool's, built anyway) is refused by the
        node and the look-alike as not final, and the host sends nothing.
     5. At tip E - 5 the host sends the previewed sweep: its txid, size, fee,
        amount and address the preview's. Killed again before it is mined:
        held again with its destination pinned, nothing taken again.
     6. The sweep is mined and the host sees it confirmed. A reorganisation
        takes its block and the one before away (tip E - 6: the sweep, no
        longer final, leaves the mempool), and the look-alike refuses it
        from then on. The host is told each root output is unspent again;
        at E - 5 again it sends the same sweep (refused); B + 3 blocks later
        it still has not ended and the outputs are unspent (review rev2nd191
        F1, F2). Once the server takes it, the same transaction (txid) is
        sent and confirms, and the recovery ends host_timeout_recovered once
        buried.
     7. P1: funding = root fee + anchor (+ its child) + sweep fee + the host's
        amount; the host's amount is the preview's back_sat, at the preview's
        address; each root output spent once, by the sweep. The same ledger
        with one satoshi more expected for the host fails.
     8. The members, started again, judge nothing abandoned, dead or late.
        (They have no exit engine in the program yet, so they cannot yet show
        the factory ended or class its spends S1 and S2: plan 2.1 step 7 is
        left for P4's program half.)

  s4 (plan 2.4 with 2.2's host half; host + 4, depth 2): member m1's path
     (root kickoff, its depth-1 kickoff, its leaf kickoff, its leaf
     transaction) is on chain, the bytes of the signed tree sent one level
     per block (P4, the member's own command, is not built yet). The host
     then sweeps automatically, without any call, each output at its own
     height and not one block before: m1's channel output at H_leaf = E - 20,
     the depth-1 kickoff's other output (m2's) at E - 15, the root's other
     output (the untouched branch of m3 and m4) at E - 5, and m1's spare
     liquidity at 144 confirmations of the leaf transaction (none at 143).
     The host is killed between two sweeps. P1: every output of every
     confirmed transaction of the factory is spent exactly once, by the
     tree or by the host, except the anchors, which are named; the totals
     balance; the host's sweeps pay the host.

  s4_owed (plan 2.4's --test-owed run; H15): the same factory shape, the
     host told member 3 is owed (--test-owed 3, test build). The preview
     holds the root output above m3 (member_owed, member index 2) and sweeps
     only the other. The host's automatic recovery sends the root kickoff,
     sweeps the other root output at E - 5, and never spends the output
     above m3, up to E + 20: it stays unspent and nothing in the mempool
     spends it.
"""
import json
import re
import os
import shutil
import signal
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import passphrase_file, kill_all, TEST_PASSPHRASE  # noqa: E402
import slice1  # noqa: E402
from lobby import started, state, free_port  # noqa: E402
from recover_api import ApiWorld, Api  # noqa: E402

check = slice1.check
TICK = ("--test-sign-tick-ms", "100")
LEDGER = os.path.join(slice1.TOOLS, "chain-ledger.py")
ANCHOR_SAT = 240
SPARE_CSV = 144    # lstock_delay's default (plan 1.5)


# ---- the chain -------------------------------------------------------------

def mine_to(rt, height):
    while rt.cli("getblockcount") < height:
        rt.mine(min(50, height - rt.cli("getblockcount")))


def tip(rt):
    return rt.cli("getblockcount")


def in_mempool(rt, txid):
    try:
        rt.cli("getmempoolentry", txid)
        return True
    except RuntimeError:
        return False


def wait(cond, timeout, step=0.5):
    end = time.time() + timeout
    while time.time() < end:
        if cond():
            return True
        time.sleep(step)
    return False


def spender(rt, txid, vout, mempool=True):
    """The txid that spends txid:vout on chain (the look-alike's outspend), else in the node's mempool, else None."""
    j = json.loads(rt.esplora("/tx/%s/outspend/%d" % (txid, vout)))
    if j.get("spent"):
        return j["txid"]
    if mempool:
        for t in rt.cli("getrawmempool"):
            d = rt.cli("getrawtransaction", t, "1")
            if any(v.get("txid") == txid and v.get("vout") == vout for v in d["vin"]):
                return t
    return None


def confirmations(rt, txid):
    d = slice1.chain_tx(rt, txid)
    return d.get("confirmations", 0) if d else None


def wait_tip(h, height, timeout=240):
    """The host's node has a synced view at a tip at or above `height`: its chain worker's tip-synced line,
    after which the exit engine decides at that tip (so a check that nothing was signed or sent is not made
    against a host still behind, or one that has the tip but not yet its view). True, or False at the limit."""
    rx = re.compile(r"chain-tip-synced height=(\d+)")
    t0 = time.time()
    while time.time() - t0 < timeout:
        if any(int(m.group(1)) >= height for m in (rx.search(l) for l in list(h.lines)) if m):
            return True
        time.sleep(0.25)
    return False


def kill9(h):
    """The host stopped as a power cut would: SIGKILL, no clean end."""
    if h.p.poll() is None:
        h.p.send_signal(signal.SIGKILL)
    h.exit_code(30)


# ---- the factory -------------------------------------------------------------

def make_live(w, rt, names, host_extra=()):
    """Host + len(names) AUTO members, funded and Live; every process stopped. Returns (auto_from, lobby id) or None."""
    addr = w.host_address()
    if not check(addr is not None, "%s: the host's first receive address" % w.name):
        return None
    rt.pay(addr, slice1.FUNDED_SAT)
    h = w.host(*TICK, *host_extra)
    if not check(started(h) and h.wait_for(r"wallet-coins count=1 ", timeout=60) is not None,
                 "%s: the host starts, its coin found" % w.name):
        return None
    n = len(names)
    t = slice1.Terms(w.hkey, 900, target=n, minimum=n, lifetime=144)
    w.open(h, t)
    ms = [w.member(m, "--member-signing", "auto", *TICK) for m in names]
    for m in ms:
        w.join(m, t)
    check(state(h, t, "host", slice1.FUNDING, timeout=300), "%s: the round is signed: Funding" % w.name)
    check(slice1.bury(rt, [h] + ms, t, timeout=120), "%s: the factory goes Live on the host and every member" % w.name)
    pm = h.wait_for(r"exit-planned scope=\w+ auto_from=(\d+)", timeout=30)
    lm = h.wait_for(r"view kind=\d+ id=(lob_[0-9a-f]+)", timeout=10)
    held = h.wait_for(r"exit-hold-ok nodes=\d+ pin=none", timeout=30)
    w.clean("%s: at Live" % w.name)
    w.stop()
    w.terms = t
    if not check(pm is not None and lm is not None and held is not None,
                 "%s: the host planned its recovery at Live (auto_from=%s) and holds the tree"
                 % (w.name, pm.group(1) if pm else None)):
        return None
    return int(pm.group(1)), lm.group(1)


def read_tree(w, rt, *extra):
    """The host's signed tree, from the --test-sweep tool on a copy of the stopped host's folder: the round and every
    node (its display txid from its own bytes). Also the tool's raw lines."""
    copy = os.path.join(w.work, "host-copy")
    shutil.rmtree(copy, ignore_errors=True)
    shutil.copytree(os.path.join(w.work, "host"), copy, symlinks=True)
    a = slice1.ChainWorld.args(w, "host", "host")
    a[a.index("--data-dir") + 1] = copy
    a += ["--test-sweep", str(extra[0] if extra else tip(rt)), "--test-passphrase-file", passphrase_file(),
          "--test-kdf-floor"] + list(extra[1:])
    r = subprocess.run(a, capture_output=True, text=True, timeout=120)
    kv = lambda l: dict(x.split("=", 1) for x in l.split()[1:] if "=" in x)
    lines = r.stdout.splitlines()
    rnd = [kv(l) for l in lines if l.startswith("sweep-round")]
    tree = {}
    for l in lines:
        if l.startswith("sweep-tree"):
            x = kv(l)
            x["txid"] = rt.cli("decoderawtransaction", x["tx"])["txid"]
            for k in ("node", "parent", "vout", "kind", "depth", "first", "count", "cltv", "vsize"):
                x[k] = int(x[k])
            tree[x["node"]] = x
    spends = [kv(l) for l in lines if l.startswith("sweep-spend")]
    return (rnd[0] if rnd else None), tree, spends, lines


def kids(tree, n):
    return [x for x in tree.values() if x["parent"] == n]


def funding_change(rt, funding, amount):
    """The funding transaction's change (its script, its value), checked against what the test knows: the host's
    one coin of FUNDED_SAT less the factory amount and a fee at 0.1 sat/vB. None if it does not hold."""
    txid, vout = funding.split(":")
    d = rt.cli("getrawtransaction", txid, "1")
    outs = [(o["scriptPubKey"]["hex"], round(o["value"] * 1e8)) for i, o in enumerate(d["vout"]) if i != int(vout)]
    fee = slice1.FUNDED_SAT - amount - sum(v for _, v in outs)
    ok = (round(d["vout"][int(vout)]["value"] * 1e8) == amount and len(outs) == 1 and
          d["vsize"] * 0.1 <= fee < d["vsize"] * 0.1 + 1)
    return (outs[0][0], outs[0][1], fee) if ok else None


def ledger(rt, work, label, amount, funding, tree, groups, expect, extra=()):
    """tools/chain-ledger.py over the look-alike, from the host's coin (FUNDED_SAT) through the funding and every
    spend of the factory output: (exit code, its JSON or None, its errors). `amount` is the factory output."""
    ch = funding_change(rt, funding, amount)
    if ch is None:
        return 9, None, "the funding is not the factory amount and a change at 0.1 sat/vB"
    groups = list(groups) + [("change", ch[0])]
    expect = list(expect) + [("change", ch[1])]
    tf = os.path.join(work, "tree-%s.txt" % label)
    with open(tf, "w") as f:
        f.write("".join(x["txid"] + "\n" for x in tree.values()))
    a = [sys.executable, "-I", LEDGER, "--one-server", "--server", rt.url, "--funding", str(slice1.FUNDED_SAT),
         "--tree-file", tf, "--follow", funding, "--json"]
    for g, s in groups:
        a += ["--group", "%s=%s" % (g, s)]
    for g, v in expect:
        a += ["--expect", "%s=%d" % (g, v)]
    a += list(extra)
    r = subprocess.run(a, capture_output=True, text=True, timeout=300)
    with open(os.path.join(work, "ledger-%s.txt" % label), "w") as f:
        f.write(r.stdout + r.stderr)
    try:
        j = json.loads(r.stdout) if r.stdout.strip() else None
    except ValueError:
        j = None
    if j is not None:
        j["funding_fee"] = ch[2]
    return r.returncode, j, r.stderr


# ---- S1 ----------------------------------------------------------------------

def s1(exe, work, rt):
    name = "S1"
    w = ApiWorld(exe, work, "s1", rt)
    w.name = name
    try:
        lv = make_live(w, rt, ["m1", "m2", "m3"])
        if lv is None:
            return
        auto, lob = lv
        rnd, tree, _, _ = read_tree(w, rt)
        if not check(rnd is not None and 0 in tree, "%s: the tool reads the funded round and its tree" % name):
            return
        amount, E = int(rnd["amount"]), int(rnd["end"])
        root = tree[0]
        rk = kids(tree, 0)
        lock = max(x["cltv"] for x in rk)
        check(all(x["cltv"] == E - 5 for x in rk), "%s: every root output times out at E - 5 = %d (INTERIM)" % (name, E - 5))
        rd = rt.cli("decoderawtransaction", root["tx"])
        funding = "%s:%d" % (rd["vin"][0]["txid"], rd["vin"][0]["vout"])
        root_outs = sorted(x["vout"] for x in rk)
        # The sweep spend the tool builds anyway one block early (--test-sweep-force), for the node to judge.
        _, _, forced, _ = read_tree(w, rt, lock - 1, "--test-sweep-force")
        check(len(forced) == len(rk) and all(int(f["locktime"]) == lock for f in forced),
              "%s: the tool builds the spend of each root output below its height anyway (lock time %d)" % (name, lock))

        # 2. The host alone with its interface, any time after the burial and before the automatic start.
        check(tip(rt) < auto - 2, "%s: below the automatic start (%d)" % (name, auto))
        w.api_port = free_port()
        h = w.host(*TICK)
        check(started(h) and h.wait_for(r"interface listening", timeout=60) is not None and
              h.wait_for(r"wallet-coins count=", timeout=60) is not None and
              h.wait_for(r"exit-hold-ok nodes=%d pin=none" % len(tree), timeout=30) is not None,
              "%s: the host starts with its interface, its tree held" % name)
        api = Api(w.api_port)
        check(api.sign_in(), "%s: signed in" % name)
        base = "/host/factories/fac_%s/recover" % lob[4:]
        st, pv = api.call("POST", base + "/preview", {})
        if not check(st == 200 and pv and len(pv.get("transactions", [])) == 2,
                     "%s 2: a preview of two transactions (%s %s)" % (name, st, (pv or {}).get("code"))):
            return
        k, sw = pv["transactions"]
        check(k["kind"] == "tree" and k["txid"] == root["txid"] and k["spends"] == [funding],
              "%s 2: first the root kickoff, the tree's own (%s), spending the funding" % (name, root["txid"]))
        check(sw["kind"] == "sweep" and sorted(sw["spends"]) == sorted("%s:%d" % (root["txid"], v) for v in root_outs) and
              sw["valid_from_tip"] == lock == E - 5 and sw["mined_from_block"] == E - 4,
              "%s 2: then one sweep of the %d root outputs, valid from tip %d, mined from %d" % (name, len(rk), E - 5, E - 4))
        check(pv["back_sat"] + pv["fees_sat"] + pv["left_on_chain_sat"] + pv["held_sat"] == amount and pv["held_sat"] == 0,
              "%s 2: the preview's sums: %d = back %d + fees %d + left %d" % (name, amount, pv["back_sat"], pv["fees_sat"],
                                                                               pv["left_on_chain_sat"]))

        # 3. The confirm: the kickoff sent is the tree's own bytes.
        body = {"request_id": "S1RecoverConfirm01", "preview_id": pv["preview_id"], "confirm": "recover",
                "confirm_back_sat": pv["back_sat"], "passphrase": TEST_PASSPHRASE}
        st, j = api.pcall("POST", base, body)
        check(st == 202 and (j or {}).get("started_by") == "host", "%s 3: the confirm is taken (%s)" % (name, st))
        check(wait(lambda: in_mempool(rt, root["txid"]), 60), "%s 3: the root kickoff is sent" % name)
        if in_mempool(rt, root["txid"]):
            check(rt.cli("getrawtransaction", root["txid"]) == root["tx"],
                  "%s 3: byte for byte the signed tree's root kickoff" % name)
        rt.mine(1)
        check((confirmations(rt, root["txid"]) or 0) >= 1, "%s 3: the root kickoff is mined" % name)
        time.sleep(2)
        kill9(h)
        h = w.host(*TICK)
        check(started(h) and h.wait_for(r"interface listening", timeout=60) is not None and
              h.wait_for(r"exit-hold-ok nodes=%d pin=none" % len(tree), timeout=30) is not None,
              "%s 3: killed and started again: the tree held again, no destination pinned" % name)
        check(h.wait_for(r"wallet-coins count=", timeout=60) is not None, "%s 3: its wallet has read the chain" % name)
        api = Api(w.api_port)
        check(api.sign_in(), "%s 3: signed in again" % name)

        def progress():
            s, j = api.call("GET", base)
            return j if s == 200 else {}
        # After a restart the host's own deep watches are linked a few headers a pass, and until they are
        # answered the next height is not given (null): wait for it, and every answer meanwhile is still
        # this unended host recovery.
        seen = []

        def next_known():
            seen.append(progress())
            return seen[-1].get("first_valid_height") is not None
        wait(next_known, 120)
        g = seen[-1]
        check(all(s.get("started_by") == "host" and s.get("done") is False and
                  s.get("first_valid_height") in (None, lock) for s in seen),
              "%s 3: while the host reads the chain again, the recovery stays started and unended (%d reads)"
              % (name, len(seen)))
        check(g.get("started_by") == "host" and g.get("first_valid_height") == lock and g.get("done") is False,
              "%s 3: still recovering, started by the host, next at %d (%s)" % (name, lock, g))

        # 4. One block early: refused by the node and the look-alike; the host sends nothing.
        mine_to(rt, lock - 1)
        check(wait_tip(h, lock - 1), "%s 4: the host has seen tip %d" % (name, lock - 1))
        time.sleep(4)
        for f in forced:
            ok, why = rt.node.accept(f["tx"])
            st, txt, _ = rt.shim.broadcast(f["tx"])
            check(not ok and "non-final" in why and st != 200 and "non-final" in txt,
                  "%s 4: at tip E - 6 the spend of root output %s is refused as not final by the node (%s) and the "
                  "look-alike (%s)" % (name, f["vout"], why, st))
        check(h.count(r"exit-sweep-signed ") == 0 and h.count(r"exit-destination-take ") == 0 and
              all(spender(rt, root["txid"], v) is None for v in root_outs),
              "%s 4: the host signs nothing, takes no destination; the root outputs unspent" % name)

        # 5. At E - 5: the previewed sweep.
        rt.mine(1)
        check(wait(lambda: in_mempool(rt, sw["txid"]), 120), "%s 5: at tip %d the host sends the previewed sweep %s"
              % (name, lock, sw["txid"]))
        if not in_mempool(rt, sw["txid"]):
            return
        d = rt.cli("getrawtransaction", sw["txid"], "1")
        out = round(d["vout"][0]["value"] * 1e8)
        check(len(d["vout"]) == 1 and out == sw["out_sat"] and
              d["vout"][0]["scriptPubKey"].get("address") == pv["destination"]["address"] and
              d["vsize"] == sw["vsize"] and d["locktime"] == lock,
              "%s 5: %d sat to the previewed address, %d vB, lock time %d" % (name, out, d["vsize"], lock))
        check(sw["amount_in_sat"] - out == sw["fee_sat"] and sw["fee_sat"] >= d["vsize"] * 0.1 and
              sw["fee_sat"] < d["vsize"] * 0.1 + 1, "%s 5: the previewed fee, %d sat at 0.1 sat/vB" % (name, sw["fee_sat"]))
        sweep_hex = rt.cli("getrawtransaction", sw["txid"])
        dest_spk = d["vout"][0]["scriptPubKey"]["hex"]
        takes = h.count(r"exit-destination-take ")
        dm = h.wait_for(r"exit-destination-address index=(\d+) ", timeout=10)
        check(takes == 1 and dm is not None and int(dm.group(1)) == pv["destination"]["wallet_index"],
              "%s 5: one destination taken, the previewed index %d" % (name, pv["destination"]["wallet_index"]))
        dest = int(dm.group(1)) if dm else -1
        kill9(h)
        h = w.host(*TICK)
        check(started(h) and h.wait_for(r"exit-hold-ok nodes=%d pin=%d" % (len(tree), dest), timeout=30) is not None,
              "%s 5: killed with the sweep unmined: held again with destination %d pinned" % (name, dest))
        check(h.wait_for(r"interface listening", timeout=60) is not None and h.wait_for(r"wallet-coins count=", timeout=60)
              is not None, "%s 5: its interface and wallet back" % name)
        api = Api(w.api_port)
        check(api.sign_in(), "%s 5: signed in again" % name)
        time.sleep(3)
        check(h.count(r"exit-destination-take ") == 0, "%s 5: and no other destination taken" % name)

        # 6. The reorganisation of the sweep. First the host sees it confirmed (review rev2nd191 F2).
        rt.mine(1)
        check(confirmations(rt, sw["txid"]) == 1, "%s 6: the sweep is mined at %d" % (name, lock + 1))
        check(wait_tip(h, lock + 1), "%s 6: the host has a synced view at tip %d" % (name, lock + 1))
        check(all(h.wait_for(r"chain-spent outpoint=%s:%d by=%s vin=\d+ conf=1" % (root["txid"], v, sw["txid"]),
                             timeout=60) is not None for v in root_outs),
              "%s 6: the host has seen each root output spent by the sweep, 1 confirmation" % name)
        time.sleep(2)
        check(h.count(r"host_recovery_done") == 0, "%s 6: one confirmation does not end the recovery" % name)
        # No server takes the sweep again for more than B blocks (review rev2nd191 F1 and F2): the look-alike, the
        # host's only server, refuses it.
        rt.shim.refuse(sw["txid"])
        mark = h.mark()
        old = rt.cli("getblockhash", str(lock))
        rt.cli("invalidateblock", old)
        check(tip(rt) == lock - 1 and not slice1.chain_tx(rt, sw["txid"]).get("confirmations"),
              "%s 6: the reorganisation takes blocks %d and %d away: the sweep is off the chain" % (name, lock, lock + 1))
        check(not in_mempool(rt, sw["txid"]), "%s 6: and, not final at tip %d, out of the node's mempool" % (name, lock - 1))
        time.sleep(4)
        check(h.count(r"host_recovery_done", start=mark) == 0 and not in_mempool(rt, sw["txid"]),
              "%s 6: the host does not end, and sends nothing below the height" % name)
        alt = rt.cli("-rpcwallet=miner", "getnewaddress")
        rt.cli("generatetoaddress", "1", alt)   # a new block at E - 5, without the sweep
        check(rt.cli("getblockhash", str(lock)) != old, "%s 6: a new block %d on the other branch" % (name, lock))
        check(h.wait_for(r"chain-reorg from=%d " % lock, timeout=120, start=mark) is not None,
              "%s 6: the host's chain worker sees the reorganisation" % name)
        check(all(h.wait_for(r"chain-unspent outpoint=%s:%d was=%s" % (root["txid"], v, sw["txid"]), timeout=120,
                             start=mark) is not None for v in root_outs),
              "%s 6: and tells the node each root output is unspent again (was the sweep)" % name)
        check(h.wait_for(r"chain-broadcast-result txid=%s outcome=refused" % sw["txid"], timeout=120, start=mark)
              is not None, "%s 6: at tip %d again the host sends the same sweep; the server refuses it" % (name, lock))
        # B + 3 blocks with the sweep refused: before the fix the engine counted the gone block's confirmations
        # and ended host_timeout_recovered here, the root outputs unspent.
        for _ in range(6):
            rt.mine(1)
            wait_tip(h, tip(rt), 60)
        time.sleep(3)
        g = progress()
        check(h.count(r"host_recovery_done") == 0 and g.get("done") is False,
              "%s 6: %d blocks on, the sweep refused, the recovery has not ended (%s)" % (name, tip(rt) - lock, g.get("done")))
        check(all(spender(rt, root["txid"], v) is None for v in root_outs),
              "%s 6: and the root outputs are unspent" % name)
        check(h.count(r"exit-destination-take ") == 0, "%s 6: no new destination taken" % name)
        # The server takes it again: the same transaction is sent and confirms. Unseen for its life, the sweep was
        # retired and signed again (exit.md 6.8): the same txid, every field but the witness the same (a Schnorr
        # signature is made afresh).
        rt.shim.unrefuse(sw["txid"])
        rt.mine(1)
        check(wait(lambda: in_mempool(rt, sw["txid"]), 120),
              "%s 6: once a server takes it again the host sends the same sweep (%s)" % (name, sw["txid"]))
        if in_mempool(rt, sw["txid"]):
            def body(raw):
                d = rt.cli("decoderawtransaction", raw)
                return (d["version"], d["locktime"], [(v["txid"], v["vout"], v["sequence"]) for v in d["vin"]],
                        [(v["value"], v["scriptPubKey"]["hex"]) for v in d["vout"]])
            check(body(rt.cli("getrawtransaction", sw["txid"])) == body(sweep_hex),
                  "%s 6: the first sweep's transaction: inputs, sequences, lock time, outputs" % name)
        rt.mine(1)

        def done():
            j = progress()
            if j.get("done") is True:
                return True
            rt.mine(1)
            return False
        check(wait(done, 90, step=1), "%s 6: the recovery ends once the sweep is buried" % name)
        g = progress()
        check(g.get("ended_how") == "host_timeout_recovered" and h.count(r"host_recovery_done") == 1,
              "%s 6: ended_how host_timeout_recovered (%s)" % (name, g.get("ended_how")))
        mine_to(rt, tip(rt) + 3)

        # 7. P1, from the chain alone.
        rc, j, err = ledger(rt, work, "s1", amount, funding, tree, [("host", dest_spk)], [("host", pv["back_sat"])])
        check(rc == 0 and j is not None, "%s 7: the ledger balances (%s)" % (name, err.strip()[-200:]))
        if j:
            g = j["groups"]
            fees = j["fees"] - j["funding_fee"]
            check(g.get("host") == pv["back_sat"] and fees + g.get("anchor", 0) + g.get("data", 0) ==
                  pv["fees_sat"] + pv["left_on_chain_sat"] and fees + g.get("anchor", 0) + g.get("data", 0) +
                  g["host"] == amount,
                  "%s 7: %d = fees %d + anchor %d + host %d; the host's amount the preview's"
                  % (name, amount, fees, g.get("anchor", 0), g.get("host", 0)))
            txs = {t["txid"]: t for t in j["transactions"]}
            anchor_op = "%s:%d" % (root["txid"], len(rd["vout"]) - 1)
            extra = [t for t in txs if t not in (root["txid"], sw["txid"], funding.split(":")[0])]
            check(root["txid"] in txs and sw["txid"] in txs and
                  all([i["prev"] for i in txs[t]["inputs"]] == [anchor_op] for t in extra),
                  "%s 7: on chain the root kickoff, the sweep, and at most the anchor's child: %s" % (name, extra))
            rs = txs.get(root["txid"], {}).get("outputs", [])
            mine = [o for o in rs if o["n"] in root_outs]
            check(len(mine) == len(root_outs) and all(o.get("spent_by", "").split(":")[0] == sw["txid"] for o in mine),
                  "%s 7: each root output is spent once, by the sweep" % name)
        rc2, _, _ = ledger(rt, work, "s1-broken", amount, funding, tree, [("host", dest_spk)], [("host", pv["back_sat"] + 1)])
        check(rc2 == 1, "%s 7: one satoshi more expected for the host: the ledger fails (exit %s)" % (name, rc2))

        # 8. The members, started again.
        h.stop()
        ms = [w.member(m, "--member-signing", "auto", *TICK) for m in ("m1", "m2", "m3")]
        check(all(started(m) for m in ms), "%s 8: the members start again" % name)
        mine_to(rt, tip(rt) + 2)
        time.sleep(5)
        t = w.terms
        check(not any(slice1.has(m, r"fund-report scope=%s kind=[234]" % t.tag) for m in ms),
              "%s 8: no member judges the factory abandoned, dead or late" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)


# ---- S4 ----------------------------------------------------------------------

def publish(rt, x, label):
    """A signed tree transaction sent as a member would, mined in the next block (one level per block)."""
    for _ in range(200):
        try:
            rt.cli("sendrawtransaction", x["tx"])
            break
        except RuntimeError as e:
            if "non-BIP68-final" not in str(e) and "non-final" not in str(e):
                check(False, "%s: %s refused: %s" % (label, x["txid"], e))
                return False
            rt.mine(1)
    rt.mine(1)
    return check((confirmations(rt, x["txid"]) or 0) >= 1, "%s: node %d (depth %d) %s is mined"
                 % (label, x["node"], x["depth"], x["txid"]))


def s4(exe, work, rt, owed):
    name = "S4-owed" if owed else "S4"
    w = ApiWorld(exe, work, "s4o" if owed else "s4", rt)
    w.name = name
    host_extra = ("--test-owed", "3") if owed else ()
    try:
        lv = make_live(w, rt, ["m1", "m2", "m3", "m4"], host_extra)
        if lv is None:
            return
        auto, lob = lv
        rnd, tree, _, _ = read_tree(w, rt)
        if not check(rnd is not None and 0 in tree, "%s: the tool reads the funded round and its tree" % name):
            return
        amount, E = int(rnd["amount"]), int(rnd["end"])
        root = tree[0]
        rd = rt.cli("decoderawtransaction", root["tx"])
        funding = "%s:%d" % (rd["vin"][0]["txid"], rd["vin"][0]["vout"])
        D = max(x["depth"] for x in tree.values())
        print("     tree: E=%d D=%d %s" % (E, D, [(x["node"], x["parent"], x["vout"], x["kind"], x["depth"], x["first"],
                                                   x["count"], x["cltv"]) for x in tree.values()]))
        rk = kids(tree, 0)
        check(len(rk) == 2 and all(x["cltv"] == E - 5 for x in rk),
              "%s: two root outputs (two branches), each timing out at E - 5 = %d" % (name, E - 5))
        if owed:
            s4_owed(w, rt, work, name, tree, rk, auto, lob, amount, funding, E)
        else:
            s4_paths(w, rt, work, name, tree, rk, amount, funding, E, D)
    finally:
        w.stop()
        kill_all(w.procs)


def s4_paths(w, rt, work, name, tree, rk, amount, funding, E, D):
    # m1's path: its leaf transaction (the node covering member 1 alone that has no child), and its ancestors.
    lv = [x for x in tree.values() if x["first"] == 0 and x["count"] == 1 and not kids(tree, x["node"])]
    if not check(len(lv) == 1, "%s: m1's leaf transaction found" % name):
        return
    leaf = lv[0]
    path = [leaf]
    while path[-1]["parent"] >= 0:
        path.append(tree[path[-1]["parent"]])
    path.reverse()
    H_leaf = E - 10 * D
    check(D == 2 and len(path) == 4 and leaf["cltv"] == H_leaf,
          "%s: m1's path has four steps, its leaf transaction's input at H_leaf = E - 20 = %d" % (name, H_leaf))
    for x in path[1:]:
        want = E - 5 * (2 * x["depth"] - 1) if x is not leaf else H_leaf
        check(x["cltv"] == want, "%s: node %d (depth %d) times out at %d (INTERIM %d)" % (name, x["node"], x["depth"],
                                                                                     x["cltv"], want))
    # 1. m1's path on chain, one level per block, while the host is stopped.
    for x in path:
        if not publish(rt, x, "%s 1" % name):
            return
    lconf = rt.cli("getrawtransaction", leaf["txid"], "1")
    L = rt.cli("getblockheader", lconf["blockhash"])["height"]
    louts = lconf["vout"]
    # The leaf transaction's outputs: the channel output (0) and the spare liquidity (1), then the anchor.
    check(len(louts) == 3 and round(louts[2]["value"] * 1e8) == ANCHOR_SAT,
          "%s 1: m1's leaf transaction holds a channel output, its spare and the anchor" % name)

    # The outputs the host is due to sweep, each at its height (the test's own reading of exit.md 3.2, 7.4).
    on_chain = {x["node"] for x in path}
    due = []   # (tip from which, outpoint, what)
    for x in path:
        for c in kids(tree, x["node"]):
            if c["node"] not in on_chain:
                due.append((c["cltv"], (x["txid"], c["vout"]), "node %d's output %d into node %d (depth %d)"
                            % (x["node"], c["vout"], c["node"], c["depth"])))
    due.append((H_leaf, (leaf["txid"], 0), "m1's channel output"))
    due.append((L + SPARE_CSV - 1, (leaf["txid"], 1), "m1's spare liquidity (%d confirmations)" % SPARE_CSV))
    due.sort()
    heights = [d[0] for d in due]
    check(sorted(set(heights)) == heights and E - 15 in heights and E - 5 in heights and H_leaf in heights,
          "%s: four sweeps due at distinct heights %s (E - 20, E - 15, E - 5 and the spare)" % (name, heights))

    # 2. The host, alone, never asked: each sweep at its height, none a block before.
    h = w.host(*TICK)
    check(started(h) and h.wait_for(r"exit-hold-ok nodes=%d pin=" % len(tree), timeout=30) is not None and
          h.wait_for(r"wallet-coins count=", timeout=60) is not None,
          "%s 2: the host starts again, its tree held, its wallet read" % name)
    dest_spks, swept, sweeps = set(), {}, []
    for i, (H, op, what) in enumerate(due):
        mark = h.mark()
        mine_to(rt, H - 1)
        check(wait_tip(h, H - 1), "%s 2: the host has seen tip %d" % (name, H - 1))
        time.sleep(4)
        check(spender(rt, op[0], op[1]) is None, "%s 2: at tip %d, one block below its height, %s is not spent"
              % (name, H - 1, what))
        check(h.count(r"exit-sweep-signed ", start=mark) == 0 and h.count(r"host_sweep_refused", start=mark) == 0,
              "%s 2: and the host signs and sends nothing for it (a spend the chain would refuse is a fault too)" % name)
        rt.mine(1)
        got = []
        check(wait(lambda: got.append(spender(rt, op[0], op[1])) or got[-1] is not None, 120),
              "%s 2: at tip %d the host spends %s" % (name, H, what))
        s = got[-1]
        if s is None:
            continue
        d = rt.cli("getrawtransaction", s, "1")
        check(len(d["vin"]) == 1 and len(d["vout"]) == 1 and d["locktime"] <= H and d["version"] in (2, 3),
              "%s 2: one input, one output (%s)" % (name, s))
        fee = sum_in(rt, d) - round(d["vout"][0]["value"] * 1e8)
        check(fee >= d["vsize"] * 0.1 and fee < d["vsize"] * 0.1 + 1, "%s 2: at 0.1 sat/vB (%d sat, %d vB)" % (name, fee, d["vsize"]))
        dest_spks.add(d["vout"][0]["scriptPubKey"]["hex"])
        swept[op] = s
        sweeps.append((s, round(d["vout"][0]["value"] * 1e8)))
        rt.mine(1)
        check((confirmations(rt, s) or 0) >= 1, "%s 2: the sweep of %s is mined" % (name, what))
        if i == 1:
            kill9(h)   # killed between two sweeps
            h = w.host(*TICK)
            check(started(h) and h.wait_for(r"exit-hold-ok nodes=%d pin=\d+" % len(tree), timeout=30) is not None and
                  h.wait_for(r"wallet-coins count=", timeout=60) is not None,
                  "%s 2: killed between two sweeps and started again: held, its destination pinned" % name)
    def ended():
        if h.count(r"host_recovery_done") == 1:
            return True
        rt.mine(1)
        return False
    check(wait(ended, 60, step=1), "%s 2: the host's recovery ends once every sweep is buried" % name)
    addrs = {rt.cli("decodescript", s).get("address") for s in dest_spks}
    taken = {m.group(1) for p in w.procs if p.name.startswith("host")
             for m in (re.search(r"exit-destination-address index=\d+ address=(\w+)", l) for l in p.lines) if m}
    check(len(addrs) == 1 and addrs <= taken,
          "%s 2: every sweep pays the one destination the host took, its own receive address %s" % (name, sorted(addrs)))
    mine_to(rt, tip(rt) + 3)

    # 3. P1: every output of every confirmed factory transaction spent once, anchors named, the totals.
    back = sum(v for _, v in sweeps)
    rc, j, err = ledger(rt, work, "s4", amount, funding, tree, [("host", s) for s in dest_spks], [("host", back)])
    check(rc == 0 and j is not None, "%s 3: the ledger balances (%s)" % (name, err.strip()[-300:]))
    if j:
        g = j["groups"]
        left = [(t["txid"], o["n"], o["value"], o["group"]) for t in j["transactions"] for o in t["outputs"]
                if "spent_by" not in o]
        tree_ids = {x["txid"] for x in path}
        check(all(gr in ("host", "change") or (gr == "anchor" and v == ANCHOR_SAT and t in tree_ids) or gr == "data"
                  for t, _, v, gr in left),
              "%s 3: every output left is the host's or a tree transaction's anchor: %s" % (name, left))
        anchors = [(t, n) for t, n, _, gr in left if gr == "anchor"]
        print("     anchors left on chain: %s" % anchors)
        fees = j["fees"] - j["funding_fee"]
        check(amount == fees + sum(v for k, v in g.items() if k != "change") and g.get("host") == back,
              "%s 3: %d = fees %d + %s" % (name, amount, fees, g))
        txs = {t["txid"]: t for t in j["transactions"]}
        check(set(tree_ids) <= set(txs) and not ({x["txid"] for x in tree.values()} - tree_ids) & set(txs),
              "%s 3: only m1's path among the tree's transactions" % name)
        check(all(swept.get(op) in txs for _, op, _ in due), "%s 3: each due output spent by its own sweep" % name)
    rc2, _, _ = ledger(rt, work, "s4-broken", amount, funding, tree, [("host", s) for s in dest_spks], [("host", back - 1)])
    check(rc2 == 1, "%s 3: one satoshi less expected for the host: the ledger fails (exit %s)" % (name, rc2))
    w.clean(name)


def sum_in(rt, d):
    s = 0
    for v in d["vin"]:
        p = rt.cli("getrawtransaction", v["txid"], "1")
        s += round(p["vout"][v["vout"]]["value"] * 1e8)
    return s


def s4_owed(w, rt, work, name, tree, rk, auto, lob, amount, funding, E):
    lock = E - 5
    above = [x for x in rk if x["first"] <= 2 < x["first"] + x["count"]]
    other = [x for x in rk if x not in above]
    if not check(len(above) == 1 and len(other) == 1, "%s: member 3 is below root output %s"
                 % (name, [x["vout"] for x in above])):
        return
    held_op = "%s:%d" % (tree[0]["txid"], above[0]["vout"])
    free_op = "%s:%d" % (tree[0]["txid"], other[0]["vout"])
    w.api_port = free_port()
    h = w.host(*TICK, "--test-owed", "3")
    check(started(h) and h.wait_for(r"interface listening", timeout=60) is not None and
          h.wait_for(r"exit-hold-ok nodes=%d pin=none" % len(tree), timeout=30) is not None and
          h.wait_for(r"wallet-coins count=", timeout=60) is not None,
          "%s: the host starts with its interface, its tree held" % name)
    api = Api(w.api_port)
    check(api.sign_in(), "%s: signed in" % name)
    base = "/host/factories/fac_%s/recover" % lob[4:]
    st, pv = api.call("POST", base + "/preview", {})
    if not check(st == 200 and pv, "%s 1: a preview (%s %s)" % (name, st, (pv or {}).get("code"))):
        return
    sws = [t for t in pv["transactions"] if t["kind"] == "sweep"]
    check(len(sws) == 1 and sws[0]["spends"] == [free_op],
          "%s 1: the preview sweeps only the root output above m1 and m2 (%s)" % (name, free_op))
    check([(x["outpoint"], x["why"], x.get("members")) for x in pv["held"]] == [(held_op, "member_owed", [2])],
          "%s 1: and holds the one above m3: member_owed, member 2 (%s)" % (name, pv["held"]))
    held_v = round(rt.cli("decoderawtransaction", tree[0]["tx"])["vout"][above[0]["vout"]]["value"] * 1e8)
    check(pv["held_sat"] == held_v and
          pv["back_sat"] + pv["fees_sat"] + pv["left_on_chain_sat"] + pv["held_sat"] == amount,
          "%s 1: %d = back %d + fees %d + left %d + held %d" % (name, amount, pv["back_sat"], pv["fees_sat"],
                                                                pv["left_on_chain_sat"], pv["held_sat"]))
    # 2. The automatic recovery: the kickoff at its start, the free output at E - 5, never the owed one.
    mine_to(rt, auto)
    check(wait(lambda: in_mempool(rt, tree[0]["txid"]), 240), "%s 2: at %d the host sends the root kickoff by itself"
          % (name, auto))
    rt.mine(1)
    mine_to(rt, lock - 1)
    check(wait_tip(h, lock - 1), "%s 2: the host has seen tip %d" % (name, lock - 1))
    time.sleep(4)
    check(spender(rt, tree[0]["txid"], other[0]["vout"]) is None and h.count(r"exit-sweep-signed ") == 0,
          "%s 2: at tip %d nothing is swept, nothing signed" % (name, lock - 1))
    rt.mine(1)
    got = []
    check(wait(lambda: got.append(spender(rt, tree[0]["txid"], other[0]["vout"])) or got[-1] is not None, 120),
          "%s 2: at tip %d the host sweeps the root output above m1 and m2" % (name, lock))
    s = got[-1] if got else None
    if s:
        d = rt.cli("getrawtransaction", s, "1")
        check(s == sws[0]["txid"] and len(d["vin"]) == 1, "%s 2: the previewed sweep (%s), one input" % (name, s))
    for _ in range(25):
        rt.mine(1)
        time.sleep(0.6)
    check(wait_tip(h, E + 20), "%s 3: the host has seen tip %d" % (name, E + 20))
    time.sleep(4)
    check(h.count(r"exit-sweep-signed ") == 1 and h.count(r"host_sweep_refused") == 0,
          "%s 3: the host signed one sweep in all, and sent nothing the chain refused" % name)
    check(tip(rt) >= E + 20 and spender(rt, tree[0]["txid"], above[0]["vout"]) is None,
          "%s 3: up to E + 20 (tip %d) the output above m3 is never spent, nor offered" % (name, tip(rt)))
    st, j = api.call("GET", base)
    check(st == 200 and j.get("done") is False, "%s 3: the recovery never ends with an owed output held (%s)"
          % (name, (j or {}).get("done")))
    w.clean(name)


def main():
    exe, work, case = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), sys.argv[3]
    bindir = sys.argv[4] if len(sys.argv) > 4 and sys.argv[4] else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    try:
        if case == "s1":
            s1(exe, work, rt)
        elif case == "s4":
            s4(exe, work, rt, False)
        elif case == "s4_owed":
            s4(exe, work, rt, True)
        else:
            print("unknown case %s" % case)
            return 2
    finally:
        rt.stop()
    return check.result("program_slice15_%s" % case, work)


if __name__ == "__main__":
    sys.exit(main())
