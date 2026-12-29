#!/usr/bin/env python3
"""program_d2_attempts_regtest (docs/notes/d2-open.md 6, OF-1 and OF-5; HH-33e
and f): a design-2 attempt that fails once its members hold commitment 0, and
the lobby's next attempt, between separate gazpacho-test processes with their
own real signers, on a real Bitcoin Core regtest node.

    python3 -I d2_attempts_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

Exits 77 (skipped) when BITCOIN_BIN_DIR holds no bitcoind. Every fee here is
0.1 sat/vB. Test builds only: a release build refuses term 40 (switch S-A).
Each lobby has four members and a minimum of three.

  1. withheld: m1 opens its channel to the end, takes the results, and never
     sends its ack (--test-withhold-ack). The host never funds the attempt,
     names m1, and has its four places back. m2 is killed between the attempts
     and started again. The next attempt is m2, m3 and m4: each lets its
     signer go of the first tree, has it hold the second, opens a second
     channel at another index, stores commitment 0 and acks. The first
     attempt's channels stay on their records.
  2. stopped: m1 is stopped before it answers O1 and then killed, once the
     other three have stored their channels. The attempt fails, m1 comes back
     and sits out one ready check, and the next attempt is opened and acked by
     those three.
In both, no honest member's hold is refused and none says an opening failed in
the attempt that ends, the host broadcasts nothing (its recovery plan for
design 2 is not built: program_d2_open_regtest, 3) and the coin is unspent.
Then every wallet is stopped and started again, twice, on what it saved.
Every process is checked for no node-error, repair or fatal line.
"""
import os
import signal
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
from gzp_harness import kill_all  # noqa: E402
import d2_open_regtest as O  # noqa: E402
import d2_ready_regtest as D  # noqa: E402
from lobby import conditions, started  # noqa: E402
from slice1 import FUNDED_SAT, ChainWorld, Regtest, Terms, has  # noqa: E402

check, lines = D.check, O.lines
TICK = ("--test-sign-tick-ms", "100")
HONEST = ("m2", "m3", "m4")


def member(w, who, *more):
    return w.member(who, "--member-signing", "auto", *(TICK + more))


def until(ok, timeout=30):
    end = time.monotonic() + timeout
    while not ok() and time.monotonic() < end:
        time.sleep(0.1)
    return ok()


def attempt(exe, work, rt, which):
    name = "1 withheld" if which == "withheld" else "2 stopped"
    w = ChainWorld(exe, work, which, rt)
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return
        coin = rt.pay(addr, FUNDED_SAT)
        h = w.host(*TICK)
        check(started(h) and h.wait_for(r"wallet-coins count=1 total_sat=%d" % FUNDED_SAT, timeout=30) is not None,
              "%s: the host starts and finds its coin" % name)
        t = D.design2(Terms(w.hkey, 900, target=4, minimum=3))
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        ms = {"m1": member(w, "m1", *(("--test-withhold-ack",) if which == "withheld" else ()))}
        for n in HONEST:
            ms[n] = member(w, n)
        check(all(started(m) for m in ms.values()), "%s: four members start" % name)
        for m in ms.values():
            w.join(m, t, conditions(max_tree_feerate=5000))
        check(h.wait_for(r"sign-begin scope=%s .*members=4" % t.tag, timeout=240) is not None,
              "%s: the first attempt has the four members" % name)
        if which == "withheld":
            check(ms["m1"].wait_for(r"test-withhold-ack dropped scope=%s" % t.tag, timeout=240) is not None,
                  "%s: m1 opens, takes the results, and withholds its ack" % name)
            check(h.count(r"chan-open-stored ") == 4, "%s: the host holds four channels" % name)
        else:
            check(h.wait_for(r"release-held commit0 scope=%s" % t.tag, timeout=240) is not None,
                  "%s: every partial signature is in" % name)
            os.kill(ms["m1"].p.pid, signal.SIGSTOP)
        for n in HONEST:
            check(ms[n].wait_for(r"chan-open-stored channel=(\w+)", timeout=120) is not None, "%s: %s's channel is stored" % (name, n))
        if which == "stopped":
            check(not has(ms["m1"], r"chan-open-stored") and not has(h, r"sign-outcome"), "%s: m1's is not" % name)
            ms["m1"].p.kill()
            ms["m1"].exit_code(timeout=10)
        first = {n: lines(ms[n], r"chan-opening channel=(\w+) role=member")[0][1].group(1) for n in HONEST}
        old = {}
        check(h.wait_for(r"sign-outcome scope=%s .*blamed=1\b" % t.tag, timeout=300) is not None,
              "%s: the attempt ends at the host, one member named" % name)
        check(h.wait_for(r"chan-index-retired ", timeout=30) is not None, "%s: the host's places come back" % name)
        if which == "stopped":   # back, so the lobby is at its target again (terms.md 9); it sits out one ready check
            old["m1"] = ms["m1"]
            ms["m1"] = member(w, "m1")
            check(started(ms["m1"]), "%s: m1 starts again" % name)
        if which == "withheld":   # killed between the two attempts
            old["m2"] = ms["m2"]
            ms["m2"].p.kill()
            ms["m2"].exit_code(timeout=10)
            ms["m2"] = member(w, "m2")
            check(started(ms["m2"]) and ms["m2"].wait_for(r"chan-resumed channel=%s own_n=0 other_n=0 " % first["m2"], timeout=30)
                  is not None, "%s: m2, killed and started again, has its first channel back" % name)

        two = h.wait_for(r"sign-begin scope=%s .*members=3" % t.tag, timeout=400)
        if not check(two is not None, "%s: the next attempt has the three others" % name):
            return
        at = h.index_of(r"sign-begin scope=%s .*members=3" % t.tag, timeout=1)
        check(h.count(r"chan-index-retired ") == 4, "%s: the host has retired the four channels of the first" % name)
        for n in HONEST:
            m = ms[n]
            check(m.wait_for(r"chan-parked channel=%s" % first[n], timeout=240) is not None,
                  "%s: %s's signer lets go of the first tree" % (name, n))
            end = m.wait_for(r"sign-outcome scope=%s .*outcome=1\b" % t.tag, timeout=240)
            check(end is not None, "%s: %s acks the second attempt" % (name, n))
            o = [x.group(1) for _, x in lines(m, r"chan-opening channel=(\w+) role=member")]
            s = [x.group(1) for _, x in lines(m, r"chan-open-stored channel=(\w+)")]
            want = 1 if n in old else 2
            check(len(o) == len(s) == want and o == s and o[-1] != first[n], "%s: %s opened and stored a second channel" % (name, n))
            check(not has(m, r"chan-(hold-missing|bind-refused|open-failed|open-refused|places-full)"),
                  "%s: nothing of %s's is refused" % (name, n))
        end = h.wait_for(r"sign-outcome scope=%s .*blamed=0\b" % t.tag, timeout=60, start=at)
        stored = [i for i, _ in lines(h, r"chan-open-stored ") if i > at]
        check(len(stored) == 3 and end is not None, "%s: the host holds the three, and names nobody" % name)
        check(h.count(r"sign-begin scope=%s" % t.tag) == 2, "%s: two attempts, not more" % name)
        cs = [x.group(1) for _, x in lines(h, r"chan-index-reserved c=(\d+) ")]
        check(len(cs) == 7 and len(set(cs)) == 7, "%s: no index c is given twice (%s)" % (name, ",".join(cs)))
        check(h.wait_for(r"exit-plan-refused-tree scope=%s" % t.tag, timeout=60) is not None and not has(h, r"broadcast-queued"),
              "%s: the host signs no funding, so nothing is broadcast" % name)
        rt.mine(1)
        check(D.coin_unspent(rt, coin, addr), "%s: the host's coin is unspent" % name)
        check(h.wait_for(r"lobby scope=%s role=host state=7" % t.tag, timeout=30) is not None and
              h.count(r"chan-index-retired ") == 7, "%s: the lobby ends Failed, and the host's places are free: it never signed"
              % name)
        w.stop()
        # the journals: the first attempt's channel used and kept; the second's too, at another index
        kept = {}
        for n in HONEST:
            idx = O.records(D.batches(w, n), D.REC_CHAN_INDEX)
            last = {f.get(2): f.get(18) for _, f in idx}
            c = {f.get(2): f.get(16) for _, f in idx}
            kept[n] = sorted(k.hex()[:16] for k in last)
            check(len(last) == 2 and set(last.values()) == {b"\x02"}, "%s: %s keeps both channels on record" % (name, n))
            check(len(c) == 2, "%s: %s: two leaves" % (name, n))
        # every wallet starts again from what it saved, twice: a member that completed both attempts holds two
        # payouts_held of one lobby, each its own funding's (d2-open.md 6.4)
        done = {n: [f.get(2) for _, f in O.records(D.batches(w, n), D.REC_PAYOUTS_HELD)] for n in HONEST}
        check(all(len(d) == len(set(d)) == (2 if which == "withheld" else 1) for d in done.values()),
              "%s: each completed attempt's payouts are on record once, by its own funding" % name)
        for again in ("first", "second"):
            ps = {"host": w.host(*TICK)}
            for n in ms:
                ps[n] = member(w, n)
            for n, p in ps.items():
                check(started(p), "%s: %s starts again, the %s time" % (name, n, again))
            for n in HONEST:
                p = ps[n]
                got = until(lambda: p.count(r"exit-attempt scope=%s plan=1" % t.tag) == len(done[n]))
                check(got, "%s: %s has each completed attempt's payouts and plan back" % (name, n))
                # the lobby was cancelled, so no hold is built and no channel bound (D-b9b3-10): the first attempt's is
                # parked, the second's said; both kept and their leaves watched
                ends = p.wait_for(r"chan-bind-refused channel=", timeout=30) is not None
                parked = [x.group(1) for _, x in lines(p, r"chan-parked channel=(\w+) at=start")]
                bare = [x.group(1) for _, x in lines(p, r"chan-bind-refused channel=(\w+)")]
                check(ends and parked == [first[n]] and sorted(parked + bare) == kept[n] and
                      p.count(r"chan-hold-missing scope=\w+ round=\w+ at=start why=lobby") == 1 and
                      all(has(p, r"watch-outpoint txid=%s\w+ vout=0 " % k) for k in kept[n]),
                      "%s: %s keeps both channels, each watched" % (name, n))
            w.stop()
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work, bindir = sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = Regtest(bindir, work)
    try:
        for which in ("withheld", "stopped"):
            attempt(exe, work, rt, which)
    finally:
        rt.stop()
    return check.result("program_d2_attempts_regtest", work)


if __name__ == "__main__":
    sys.exit(main())
