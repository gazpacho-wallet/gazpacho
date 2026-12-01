#!/usr/bin/env python3
"""program_abort_partials (Slice 1.5 plan, P6e; the program half of S9, step 1):
the host's --test-abort-after-partials on the local test chain, every party a
separate gazpacho-test process, the chain a real Bitcoin Core regtest node
(as program_slice1, whose node and Esplora look-alike it uses).

    python3 -I abort_partials.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

Exits 77 (skipped) when BITCOIN_BIN_DIR holds no bitcoind. Every fee is 0.1 sat/vB.

  1. A host with --test-abort-after-partials and four AUTO members. Every
     member sends its partial signatures; the host's node holds all but the
     last and, at the last, does not deliver it and cancels the round
     ("test-abort-after-partials cancel ... missing=<one participant>"): the
     engine saves round_ended and sends round_abort to every member.
  2. The host never combines: no round_complete, no Funding for that attempt,
     no funding broadcast while the members end it.
  3. Each member, whose partial signatures are out, ends the attempt as not
     signed to completion (a sign-outcome other than funding), never acks it.
What follows (the member's Unfinished, then Abandoned after one signing
budget; the host's next attempt, H11) is written as notes, not checked here.
Every process is checked for no node-error, repair or fatal line.
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, kill_all  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
from lobby import started  # noqa: E402

check = Checks()
lobby.check = check
slice1.check = check
FUNDED_SAT = slice1.FUNDED_SAT


def has(p, pattern, start=0):
    return p.count(pattern, start) > 0


def abort_partials(exe, work, rt, name="S9 abort after partials"):
    w = slice1.ChainWorld(exe, work, "ap", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return
        rt.pay(addr, FUNDED_SAT)
        h = w.host("--test-abort-after-partials", *tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
            return
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % FUNDED_SAT, timeout=30) is not None,
              "%s: its wallet port finds its one coin" % name)
        t = slice1.Terms(w.hkey, 900, target=4, minimum=4)
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        names = ("m1", "m2", "m3", "m4")
        ms = {n: w.member(n, "--member-signing", "auto", *tick) for n in names}
        check(all(started(m) for m in ms.values()), "%s: four members start" % name)
        for n in names:
            w.join(ms[n], t)

        # 1. The cancel, at the last partial signatures.
        b = h.wait_for(r"sign-begin scope=%s check=(\S+) members=4" % t.tag, timeout=240)
        if not check(b is not None, "%s: the round begins with the four members" % name):
            return
        c = h.wait_for(r"test-abort-after-partials cancel scope=%s missing=(\d+)" % t.tag, timeout=120)
        if not check(c is not None, "%s: the host's node cancels the round at its last partial signatures" % name):
            return
        miss = int(c.group(1))
        check(miss != 0 and miss & (miss - 1) == 0,
              "%s: exactly one participant's partial signatures were still to come (missing=%d)" % (name, miss))

        # 2. Never combined, never funded on that attempt.
        time.sleep(5)
        first = b.group(1)
        check(not has(h, r"sign-outcome scope=%s check=%s outcome=1" % (t.tag, first)) and
              not has(h, r"broadcast-queued id=\d+ txid="),
              "%s: the host never completes that attempt and broadcasts no funding" % name)

        # 3. Each member: its partials out, the attempt ends without funding, no ack.
        outs = {}
        for n in names:
            m = ms[n].wait_for(r"sign-outcome scope=%s check=%s outcome=(\d+)" % (t.tag, first), timeout=60)
            outs[n] = m.group(1) if m else None
        check(all(v is not None and v != "1" for v in outs.values()),
              "%s: every member ends the attempt without funding (outcomes %s)" % (name, outs))
        print("note %s: the members' outcomes for the cancelled attempt: %s" % (name, outs))
        later = h.find(r"sign-begin scope=%s check=(?!%s)\S+ members=" % (t.tag, first))[1]
        print("note %s: the host's next attempt: %s" % (name, later.group(0) if later else "none within the test"))
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work = sys.argv[1], sys.argv[2]
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    try:
        abort_partials(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_abort_partials", work)


if __name__ == "__main__":
    sys.exit(main())
