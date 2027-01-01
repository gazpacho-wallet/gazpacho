#!/usr/bin/env python3
"""program_recovery (spec/exit.md 6.8; P5 build step 5, TENTATIVE 2026-12-08):
the host's own recovery of a Live factory, end to end, on a real Bitcoin Core
regtest node: the program alone broadcasts the root kickoff and sweeps its
timed-out outputs, through two restarts.

    python3 -I recovery.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

A host and three AUTO members fund a factory as program_slice1 does, and it
goes Live: the host saves exit_hold and its signer holds the tree. The members
stop; the tool (--test-sweep, on a copy) gives the tree for the checks.

  1. Below the automatic start nothing is sent. At it, the host sends the root
     kickoff by itself; it is mined.
  2. Restart 1, between the kickoff and the sweep: the signer holds the tree
     again from the journal, no destination is pinned yet.
  3. One block below the outputs' timeout: no sweep. At it: the host takes a
     receive index (the mark kept first), the signer signs the sweep, it is
     sent.
  4. Restart 2, before the sweep is mined: held again with the destination
     pinned, no second destination taken; the sweep is mined.
  5. P1: funding = root fee + root anchor + sweep fee + what the sweep pays,
     paid to the address of the destination index taken, at 0.1 sat/vB. No
     other tree transaction is on chain; each root output is spent by the
     sweep, nothing else.
Exits 77 (skipped) without bitcoind.
"""
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import passphrase_file, kill_all  # noqa: E402
import slice1  # noqa: E402
from lobby import started, state  # noqa: E402

check = slice1.check
TICK = ("--test-sign-tick-ms", "100")


def tool(w, folder, height):
    a = w.args("host", "host")
    a[a.index("--data-dir") + 1] = folder
    a += ["--test-sweep", str(height), "--test-passphrase-file", passphrase_file(), "--test-kdf-floor"]
    r = subprocess.run(a, capture_output=True, text=True, timeout=120)
    lines = r.stdout.splitlines()
    kv = lambda l: dict(x.split("=", 1) for x in l.split()[1:] if "=" in x)
    return r.returncode, {
        "round": [kv(l) for l in lines if l.startswith("sweep-round")],
        "tree": [kv(l) for l in lines if l.startswith("sweep-tree")],
    }


def tx_outputs(hexstr):
    """The output values of a serialized transaction (with or without witnesses), read here from its bytes."""
    b = bytes.fromhex(hexstr)
    at = 4

    def varint():
        nonlocal at
        v = b[at]
        at += 1
        if v < 0xfd:
            return v
        n = {0xfd: 2, 0xfe: 4, 0xff: 8}[v]
        v = int.from_bytes(b[at:at + n], "little")
        at += n
        return v
    if b[at] == 0 and b[at + 1] == 1:
        at += 2
    for _ in range(varint()):
        at += 36
        n = varint()   # read first: `at += varint()` would add to the value of `at` from before the call
        at += n + 4
    outs = []
    for _ in range(varint()):
        outs.append(int.from_bytes(b[at:at + 8], "little"))
        at += 8
        n = varint()
        at += n
    return outs


def wallet_total(h, start=0):
    """The host wallet's total from its latest complete coin list since `start`, or None."""
    m = None
    for l in h.lines[start:]:
        x = re.search(r"wallet-coins count=\d+ total_sat=(\d+) lookups-failed=0\s*$", l)
        if x:
            m = int(x.group(1))
    return m


def in_mempool(rt, txid):
    for t in (txid, bytes.fromhex(txid)[::-1].hex()):
        try:
            rt.cli("getmempoolentry", t)
            return True
        except RuntimeError:
            pass
    return False


def mine_to(rt, height):
    while rt.cli("getblockcount") < height:
        rt.mine(min(50, height - rt.cli("getblockcount")))


def wait_tip(h, height, start=0, timeout=60):
    """The host's node has seen the tip `height` (its chain worker's tip line)."""
    end = time.time() + timeout
    while time.time() < end:
        for l in h.lines[start:]:
            m = re.search(r"\btip(?:=| height=)(\d+)", l)
            if m and int(m.group(1)) >= height:
                return True
        time.sleep(0.25)
    return False


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    w = slice1.ChainWorld(exe, work, "recovery", rt)
    try:
        addr = w.host_address()
        if not check(addr is not None, "the host's first receive address"):
            return check.result("program_recovery", work)
        rt.pay(addr, slice1.FUNDED_SAT)
        h = w.host(*TICK)
        if not check(started(h) and w.hkey is not None, "the host starts"):
            return check.result("program_recovery", work)
        check(h.wait_for(r"wallet-coins count=1 ", timeout=30) is not None, "its wallet port finds its coin")
        t = slice1.Terms(w.hkey, 900, lifetime=144)
        w.open(h, t)
        ms = [w.member(n, "--member-signing", "auto", *TICK) for n in ("m1", "m2", "m3")]
        check(all(started(m) for m in ms), "three members start")
        for m in ms:
            w.join(m, t)
        check(state(h, t, "host", slice1.FUNDING, timeout=300), "the round is signed: Funding")
        check(slice1.bury(rt, [h] + ms, t), "the factory goes Live on the host and every member")
        pm = h.wait_for(r"exit-planned scope=\w+ auto_from=(\d+)", timeout=30)
        auto = int(pm.group(1)) if pm else None
        check(auto is not None, "the host plans its recovery at Live (auto_from=%s)" % auto)
        check(h.wait_for(r"exit-hold-ok nodes=\d+ pin=none", timeout=10) is not None and
              h.wait_for(r"exit-held scope=", timeout=10) is not None,
              "and its signer holds the tree it rebuilt itself, no destination yet")
        w.clean("at Live")
        w.stop()
        if auto is None:
            return check.result("program_recovery", work)

        # The tree, from the tool on a copy (the round's amount, every node's txid and size).
        copy = os.path.join(w.work, "host-copy")
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(os.path.join(w.work, "host"), copy, symlinks=True)
        rc, o = tool(w, copy, rt.cli("getblockcount"))
        check(rc == 0 and len(o["round"]) == 1, "the tool reads the funded round")
        if not o["round"]:
            return check.result("program_recovery", work)
        amount = int(o["round"][0]["amount"])
        tree = {int(x["node"]): x for x in o["tree"]}
        root = tree[0]
        kids = [x for x in o["tree"] if x["parent"] == "0"]
        lock = max(int(x["cltv"]) for x in kids)
        check(lock > auto, "the root outputs' timeout (%d) is above the automatic start (%d)" % (lock, auto))

        # 1. The automatic start: nothing below it, the root kickoff at it.
        mine_to(rt, auto - 1)
        h = w.host(*TICK)
        check(started(h), "the host starts again, alone")
        check(h.wait_for(r"exit-hold-ok nodes=%d pin=none" % len(tree), timeout=30) is not None,
              "restart 0: the tree held again from exit_hold")
        time.sleep(3)
        check(not slice1.chain_tx(rt, root["txid"]) and not in_mempool(rt, root["txid"]),
              "one block below the automatic start, no kickoff is sent")
        rt.mine(1)
        check(h.wait_for(r"package-queued id=\d+ parent=(%s|%s) " % (root["txid"], bytes.fromhex(root["txid"])[::-1].hex()), timeout=60) is not None,
              "at %d the recovery starts: the root kickoff queued with its anchor's child" % auto)
        # The run's record names every transaction sent: both of a package, whole (SOLO-SWITCHES.md row 36).
        p = h.wait_for(r"test-broadcast-package len=(\d+) parent_len=(\d+) hex=([0-9a-f]+)", timeout=30)
        n, cut = (int(p.group(1)), int(p.group(2))) if p else (0, 0)
        both = []
        for x in (p.group(3)[:2 * cut], p.group(3)[2 * cut:]) if p else ():
            try:
                both.append(rt.cli("decoderawtransaction", x))
            except RuntimeError:                 # no transaction: the check below says so by name
                both.append(None)
        check(p is not None and len(p.group(3)) == 2 * n and 0 < cut < n and all(isinstance(x, dict) for x in both)
              and len(both) == 2 and both[0].get("txid") in (root["txid"], bytes.fromhex(root["txid"])[::-1].hex())
              and [v.get("txid") for v in both[1].get("vin", [])] == [both[0].get("txid")],
              "the package's line gives the root kickoff and the child that spends it, each whole")
        end = time.time() + 60
        while time.time() < end and not in_mempool(rt, root["txid"]):
            time.sleep(0.5)
        check(in_mempool(rt, root["txid"]), "the host sends the root kickoff by itself")
        rt.mine(1)
        check(slice1.chain_tx(rt, root["txid"]).get("confirmations", 0) >= 1, "the root kickoff is mined")
        check(h.count(r"exit-destination-take ") == 0, "no destination taken by the start")
        time.sleep(2)
        w.clean("after the kickoff")

        # 2. Restart 1, in the middle: kickoff mined, nothing swept.
        h.stop()
        h = w.host(*TICK)
        check(started(h) and h.wait_for(r"exit-hold-ok nodes=%d pin=none" % len(tree), timeout=30) is not None,
              "restart 1: the tree held again, no destination pinned")
        # the wallet's first read done: a receive index is given only once the chain shows which are used
        check(h.wait_for(r"wallet-coins count=", timeout=60) is not None, "its wallet port has read the chain")

        # 3. The sweep: not one block early, then at the timeout.
        mine_to(rt, lock - 1)
        time.sleep(4)
        check(h.count(r"exit-sweep-signed ") == 0 and h.count(r"exit-destination-take ") == 0,
              "one block below the timeout (%d), no sweep and no destination" % lock)
        rt.mine(1)
        dm = h.wait_for(r"exit-destination-address index=(\d+) address=(\w+)", timeout=60)
        sm = h.wait_for(r"exit-sweep-signed inputs=(\d+) fee=(\d+) vsize=(\d+) dest=(\d+)", timeout=60)
        check(dm is not None and sm is not None, "at %d the host takes a receive index and signs the sweep" % lock)
        if dm is None or sm is None:
            return check.result("program_recovery", work)
        dest, dest_addr = int(dm.group(1)), dm.group(2)
        check(int(sm.group(1)) == len(kids) and int(sm.group(4)) == dest,
              "the sweep spends the %d root outputs and pays index %d" % (len(kids), dest))
        check(dest >= 1, "never index 0 (the program's own)")
        check(h.wait_for(r"exit-destination scope=\w+ index=%d" % dest, timeout=10) is not None,
              "exit_destination saved")
        end = time.time() + 60
        sweep_txid = None
        while time.time() < end and sweep_txid is None:
            for txid in rt.cli("getrawmempool"):
                d = rt.cli("getrawtransaction", txid, "1")
                if any(v.get("txid") in (root["txid"], bytes.fromhex(root["txid"])[::-1].hex()) for v in d["vin"]):
                    sweep_txid = txid
            time.sleep(0.5)
        check(sweep_txid is not None, "the sweep is sent")

        # 4. Restart 2, the sweep not yet mined: held with the pin, nothing taken again.
        h.stop()
        h = w.host(*TICK)
        check(started(h) and h.wait_for(r"exit-hold-ok nodes=%d pin=%d" % (len(tree), dest), timeout=30) is not None,
              "restart 2: the tree held again with the destination pinned")
        time.sleep(3)
        check(h.count(r"exit-destination-take ") == 0, "and no second destination is taken")
        end = time.time() + 30
        before = wallet_total(h)
        while before is None and time.time() < end:
            time.sleep(0.5)
            before = wallet_total(h)
        mk = len(h.lines)
        rt.mine(1)
        if not check(sweep_txid and slice1.chain_tx(rt, sweep_txid).get("confirmations", 0) >= 1, "the sweep is mined"):
            return check.result("program_recovery", work)

        # 5. Every satoshi, the destination, the fee rate, nothing else.
        sw = slice1.chain_tx(rt, sweep_txid)
        rtx = slice1.chain_tx(rt, root["txid"])
        outs = [round(v["value"] * 1e8) for v in rtx["vout"]]
        root_fee = amount - sum(outs)
        kid_vouts = [int(k["vout"]) for k in kids]
        anchors = sum(v for i, v in enumerate(outs) if i not in kid_vouts)
        swept_in = sum(outs[i] for i in kid_vouts)
        paid = sum(round(v["value"] * 1e8) for v in sw["vout"])
        sweep_fee = swept_in - paid
        check(len(sw["vin"]) == len(kids) and sorted(v["vout"] for v in sw["vin"]) == sorted(kid_vouts),
              "the sweep spends exactly the root's outputs to members")
        check(amount == root_fee + anchors + sweep_fee + paid,
              "every satoshi: %d = root fee %d + anchor %d + sweep fee %d + to the host %d"
              % (amount, root_fee, anchors, sweep_fee, paid))
        # What the host is owed, independently (rev2nd181 L2): the root's outputs to members as the tool's own
        # signed root bytes give them, less the fee at 0.1 sat/vB of the sweep's size, rounded up.
        tool_outs = tx_outputs(root["tx"])
        owed = sum(tool_outs[i] for i in kid_vouts)
        want = owed - (100 * sw["vsize"] + 999) // 1000
        check(paid == want, "the sweep pays the host %d = the members' root outputs %d (the tool's tree) - fee at "
              "0.1 sat/vB (%d)" % (paid, owed, want))
        # And the host's wallet owns it: its coin list grows by exactly that much once the sweep is mined.
        end = time.time() + 60
        after = None
        while time.time() < end and (after is None or before is None or after != before + paid):
            time.sleep(0.5)
            after = wallet_total(h, mk)
        check(before is not None and after == before + paid,
              "the host's wallet lists the sweep's output as its own (%s -> %s sat)" % (before, after))
        check(sweep_fee == int(sm.group(2)), "the sweep's fee is the one signed (%d)" % sweep_fee)
        vs = sw["vsize"]
        check(sweep_fee >= vs * 0.1 and sweep_fee < vs * 0.1 + 1, "the sweep pays 0.1 sat/vB (%d sat, %d vB)" % (sweep_fee, vs))
        check(len(sw["vout"]) == 1 and sw["vout"][0]["scriptPubKey"].get("address") == dest_addr,
              "one output, to the receive address of index %d" % dest)
        others = [x for i, x in tree.items() if i != 0 and slice1.chain_tx(rt, x["txid"])]
        check(not others, "no other tree transaction (no member's path) was published")
        good = True
        for v in kid_vouts:
            r = rt.esplora("/tx/%s/outspend/%s" % (rtx["txid"], v))
            good = good and '"spent":true' in r.replace(" ", "") and sw["txid"] in r
        check(good, "each root output is spent by the sweep, nothing else")
        w.clean("after the recovery")
    finally:
        w.stop()
        kill_all(w.procs)
        rt.stop()
    return check.result("program_recovery", work)


if __name__ == "__main__":
    sys.exit(main())
