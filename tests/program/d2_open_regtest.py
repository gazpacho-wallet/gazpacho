#!/usr/bin/env python3
"""program_d2_open_regtest (docs/notes/d2-open.md 3.2 R5, 6 and 13; B9b): the first
channels of a design-2 factory opened inside its creation round, by the real
programs with their real signers, on a real Bitcoin Core regtest node.

    python3 -I d2_open_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import d2_ready_regtest as D  # noqa: E402
from gzp_harness import kill_all  # noqa: E402
from lobby import conditions, started  # noqa: E402
from slice1 import FUNDED_SAT, ChainWorld, Regtest, Terms  # noqa: E402

check = D.check


def run(exe, work, rt):
    w = ChainWorld(exe, work, "open", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        rt.pay(addr, FUNDED_SAT)
        h = w.host(*tick)
        started(h)
        h.wait_for(r"wallet-coins count=1", timeout=30)
        t = D.design2(Terms(w.hkey, 900))
        w.open(h, t)
        h.wait_for(r"slot-opened", timeout=10)
        ms = {n: D.member(w, n, tick) for n in ("m1", "m2", "m3")}
        for m in ms.values():
            started(m)
        for m in ms.values():
            w.join(m, t, conditions(max_tree_feerate=5000))
        h.wait_for(r"sign-outcome", timeout=240)
        h.wait_for(r"$^", timeout=20)
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work, bindir = sys.argv[1:4]
    os.makedirs(work, exist_ok=True)
    rt = Regtest(bindir, work)
    try:
        run(exe, work, rt)
    finally:
        rt.stop()


if __name__ == "__main__":
    sys.exit(main())
