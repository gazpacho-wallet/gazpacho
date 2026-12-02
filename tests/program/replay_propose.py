#!/usr/bin/env python3
"""program_replay_propose (Slice 1.5 plan, P6g; the program half of S11):
the host's --test-replay-propose against a member restored from a backup,
every party a separate gazpacho-test process, the chain a real Bitcoin Core
regtest node (as program_slice1, whose node and Esplora look-alike it uses).

    python3 -I replay_propose.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

Exits 77 (skipped) when BITCOIN_BIN_DIR holds no bitcoind. Every fee is 0.1 sat/vB.

  1. The host (--test-replay-propose) opens lobby A; m1 joins it alone (seated,
     before the ready check: the lobby is not full), is stopped, and its
     journal is copied (the backup). m1 starts again, m2 and m3 join: the round
     is signed and the host reaches Funding; the host keeps each proposal it
     sent ("test-replay-propose kept").
  2. m1 is stopped and started from the backup (--test-restore-from: a new
     restore epoch). It leaves its old seat in A out (lobby-left-out,
     keys_unavailable: K1), so it does not come back for A; it joins the
     host's lobby B (the host's second coin) under its new epoch. That
     connection is new to the host, which sends it A's proposal again
     ("test-replay-propose sent ... ok=1").
  3. The restored m1 drops it (no slot for A): no round begins for A, nothing
     is signed, no seat in A opens. Its answer to the host, if any, is written
     as a note (the plan expected round_abort reason 12; with K1 the proposal
     never reaches the signing engine).
Every process is checked for no node-error, repair or fatal line.
"""
import os
import shutil
import time
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, kill_all  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
from lobby import started, state  # noqa: E402

check = Checks()
lobby.check = check
slice1.check = check
FUNDING = slice1.FUNDING
FUNDED_SAT = slice1.FUNDED_SAT


def has(p, pattern, start=0):
    return p.count(pattern, start) > 0


def replay(exe, work, rt, name="S11 replayed proposal"):
    w = slice1.ChainWorld(exe, work, "rp", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return
        rt.pay(addr, FUNDED_SAT)
        rt.pay(addr, FUNDED_SAT)
        h = w.host("--test-replay-propose", *tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
            return
        check(h.wait_for(r"wallet-coins count=2 total_sat=%d" % (2 * FUNDED_SAT), timeout=30) is not None,
              "%s: its wallet port finds its two coins" % name)

        # 1. m1 alone in lobby A (seated, no ready check yet: the lobby is not full); the backup;
        # then the others join and A's round is signed.
        t = slice1.Terms(w.hkey, 900)
        w.open(h, t)
        m1 = w.member("m1", "--member-signing", "auto", *tick)
        check(started(m1), "%s: m1 starts" % name)
        w.join(m1, t)
        check(m1.wait_for(r"slot-opened scope=%s .*role=member" % t.tag, timeout=20) is not None and
              h.wait_for(r"lobby scope=%s role=host state=1 joined=1 " % t.tag, timeout=20) is not None,
              "%s: m1 is seated in A, alone" % name)
        m1.stop()
        backup = os.path.join(w.work, "m1-backup.gzj")
        shutil.copy(os.path.join(w.work, "m1", "journal.gzj"), backup)
        ms = {"m1": w.member("m1", "--member-signing", "auto", *tick)}
        for n in ("m2", "m3"):
            ms[n] = w.member(n, "--member-signing", "auto", *tick)
        check(all(started(m) for m in ms.values()), "%s: three members start" % name)
        for n in ("m2", "m3"):
            w.join(ms[n], t)
        check(state(h, t, "host", FUNDING, timeout=240), "%s: lobby A's round is signed: the host reaches Funding" % name)
        check(h.count(r"test-replay-propose kept scope=%s " % t.tag) >= 3,
              "%s: the host kept the proposal it sent each member" % name)

        # 2. m1 restored from the backup; the host sends it A's proposal again.
        ms["m1"].stop()
        mark = h.mark()
        r1 = w.member("m1", "--member-signing", "auto", "--test-restore-from", backup, *tick)
        check(started(r1), "%s: m1 starts again from the backup, as a restore" % name)
        check(r1.wait_for(r"attention lobby-left-out scope=%s role=member why=keys_unavailable" % t.tag,
                          timeout=20) is not None,
              "%s: the restored m1 leaves its old seat in A out (its keys are under the old epoch)" % name)
        # So it does not come back for A: it joins the host's lobby B, under its new epoch.
        b = slice1.Terms(w.hkey, 901)
        w.open(h, b)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % b.tag, timeout=10, start=mark) is not None,
              "%s: the host opens lobby B (from its second coin)" % name)
        rm = r1.mark()
        w.join(r1, b)
        s = h.wait_for(r"test-replay-propose sent scope=%s to=(\S+) ok=(\d)" % t.tag, timeout=60, start=mark)
        check(s is not None and s.group(2) == "1", "%s: the host sends the restored m1 A's proposal again" % name)

        # 3. The restored m1 holds nothing for A: the proposal reaches no engine and nothing is signed.
        check(r1.wait_for(r"drop why=no-slot kind=64 ", timeout=30, start=rm) is not None,
              "%s: the restored m1 drops it: no slot for A" % name)
        time.sleep(3)
        a = h.find(r"test-replay-propose answer from=(\S+) kind=78 reason=(-?\d+)", start=mark)[1]
        print("note %s: the restored m1's answer to the replay: %s" % (name, a.group(0) if a else "none"))
        check(not has(r1, r"sign-begin scope=%s|sign-outcome scope=%s|test-send kind=7[06] scope=%s" %
                      (t.tag, t.tag, t.tag)) and not has(r1, r"slot-opened scope=%s" % t.tag),
              "%s: it begins no round for A, signs nothing and opens no seat in it" % name)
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
        replay(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_replay_propose", work)


if __name__ == "__main__":
    sys.exit(main())
