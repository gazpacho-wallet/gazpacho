#!/usr/bin/env python3
"""program_recovery_restart (spec/exit.md 6.8; rev2nd181 M1, TENTATIVE
2026-12-08): a restart between the funding's broadcast and Live plans the
factory from the build inputs the check before funding journaled (exit_hold),
on a real Bitcoin Core regtest node. The program refuses a cancel once the
lobby is in Funding, so the lobby closing in that window (a late burial) is
covered by tests/node/test_node_exit.c, test_restart_before_live_lobby_closed.

    python3 -I recovery_restart.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

A host and three AUTO members sign a factory to Funding. The funding is
broadcast and mined once (one confirmation, below the burial), and every
process stops. Only the host starts again. Blocks are mined to the burial:

  1. the host plans its recovery at Live (exit-planned) from the journaled
     inputs (exit-inputs journaled=1), never host_recovery_unplanned, and its
     signer holds the tree rebuilt from them (exit-hold-ok with every node);
  2. at the automatic start the host broadcasts the root kickoff by itself,
     and its txid is the funded tree's root (the tool's read of the round):
     the host's money in the factory has its working recovery.
Exits 77 (skipped) without bitcoind.
"""
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import slice1  # noqa: E402
from lobby import started, state  # noqa: E402
from recovery import tool, in_mempool, mine_to, TICK  # noqa: E402

check = slice1.check


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    w = slice1.ChainWorld(exe, work, "recovery_restart", rt)
    try:
        addr = w.host_address()
        if not check(addr is not None, "the host's first receive address"):
            return check.result("program_recovery_restart", work)
        rt.pay(addr, slice1.FUNDED_SAT)
        h = w.host(*TICK)
        if not check(started(h) and w.hkey is not None, "the host starts"):
            return check.result("program_recovery_restart", work)
        check(h.wait_for(r"wallet-coins count=1 ", timeout=30) is not None, "its wallet port finds its coin")
        t = slice1.Terms(w.hkey, 900, lifetime=144)
        w.open(h, t)
        ms = [w.member(n, "--member-signing", "auto", *TICK) for n in ("m1", "m2", "m3")]
        check(all(started(m) for m in ms), "three members start")
        for m in ms:
            w.join(m, t)
        check(state(h, t, "host", slice1.FUNDING, timeout=300), "the round is signed: Funding")
        txid = slice1.funding_txid(h, t)
        if not check(txid is not None, "the host broadcasts the funding"):
            return check.result("program_recovery_restart", work)
        end = time.time() + 30
        while time.time() < end and not in_mempool(rt, txid):
            time.sleep(0.25)
        rt.mine(1)
        check(slice1.chain_tx(rt, txid), "the funding is mined (one confirmation, not buried)")
        w.stop()

        # The host alone, restarted before the burial: the waiting plan's build inputs come back from the journal
        # (the exit_hold its check saved), not from memory.
        h = w.host(*TICK)
        check(started(h), "the host starts again, alone, before the burial")
        end = time.time() + 120
        while time.time() < end and not h.wait_for(r"exit-planned scope=|host_recovery_unplanned", timeout=1):
            rt.mine(1)
        pm = h.wait_for(r"exit-planned scope=%s auto_from=(\d+)" % t.tag, timeout=5)
        check(h.count(r"host_recovery_unplanned") == 0, "1: no host_recovery_unplanned")
        check(pm is not None, "1: the host plans its recovery at Live")
        check(h.wait_for(r"exit-inputs scope=%s journaled=1" % t.tag, timeout=5) is not None,
              "1: from the build inputs its check journaled before the funding was signed")
        held = h.wait_for(r"exit-hold-ok nodes=(\d+) pin=none", timeout=10)
        check(held is not None and h.wait_for(r"exit-held scope=%s" % t.tag, timeout=10) is not None,
              "1: and its signer holds the tree it rebuilt itself")
        w.clean("at Live after the restart")
        h.stop()
        if pm is None or held is None:
            return check.result("program_recovery_restart", work)
        auto = int(pm.group(1))

        copy = os.path.join(w.work, "host-copy")
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(os.path.join(w.work, "host"), copy, symlinks=True)
        rc, o = tool(w, copy, rt.cli("getblockcount"))
        check(rc == 0 and len(o["round"]) == 1, "the tool reads the funded round")
        if not o["round"]:
            return check.result("program_recovery_restart", work)
        tree = {int(x["node"]): x for x in o["tree"]}
        check(int(held.group(1)) == len(tree), "1: the held tree has every node of the funded tree (%d)" % len(tree))

        # 2. The automatic start: the funded tree's root kickoff, sent by the host alone.
        mine_to(rt, auto - 1)
        h = w.host(*TICK)
        check(started(h), "the host starts again")
        rt.mine(1)
        end = time.time() + 60
        while time.time() < end and not in_mempool(rt, tree[0]["txid"]):
            time.sleep(0.5)
        check(in_mempool(rt, tree[0]["txid"]) or slice1.chain_tx(rt, tree[0]["txid"]),
              "2: at the automatic start the host sends the funded tree's root kickoff (%s)" % tree[0]["txid"][:16])
        w.clean("at the automatic start")
        return check.result("program_recovery_restart", work)
    finally:
        w.stop()
        rt.stop()


if __name__ == "__main__":
    sys.exit(main())
