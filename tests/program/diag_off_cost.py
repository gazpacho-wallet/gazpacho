#!/usr/bin/env python3
"""DG-T6a, OFF COSTS NOTHING (spec/diagnostics.md 10.4 rule 1, 16; owner,
2026-12-20). A required test.

    python3 -I diag_off_cost.py GAZPACHO_TEST[,...] GAZPACHO_TEST_DIAGOUT[,...] WORK_DIR [ROUNDS]

GAZPACHO_TEST is the test build with the trace compiled in, run with
--diagnostics=off; GAZPACHO_TEST_DIAGOUT is the same sources with every
trace hook compiled out (GZP_DIAG_OUT, diag.h). Each may be a comma-separated
list of the same build at several code placements (program/CMakeLists.txt,
layout_pad.c.in), the two lists of the same length; round n uses placement
n mod their number for both. Two checks, on the same runs of the ping
workload (diag_bench.py), ROUNDS rounds (default 24):

1. The deterministic guard, exact (no timing). Every trace hook opens a
   counting scope at its first statement (GZD_HOOK_OUT; program/test_work.h);
   both executables count, per thread, the log and format calls, hashes,
   heap allocations and system calls their own code makes. Every process of
   every run reports its scopes and the work counted inside them with the
   mode off: OFF must equal compiled out, which is none of each, and the
   scopes must be live (more than zero). With no trace record made. This is
   the class of the frame-log regression (PR 208: a log line, a SHA-256 and
   a write per message, from a hook, with the mode off), caught whatever the
   machine's load.

2. The timing check, statistical. Each round runs the workload on the two
   builds AT THE SAME TIME (two host-member pairs), so the machine's speed of
   the moment (other jobs, frequency, a neighbour's cache use) falls on both
   alike; which pair starts first alternates. The rounds rotate through the
   code placements: where code sits moves a step's time by a few per cent
   with no change to the code, and the two builds' code sits at different
   places, so one fixed pair carries a placement bias of either sign that no
   number of rounds removes; rotated, it is noise of mean about zero. Per
   process, each duration is
   taken by its robust location (diag_bench.LOCATION: the median for a step,
   an append and a sync), so a step the scheduler preempted (milliseconds
   instead of microseconds) does not move it. A round's excess is the mean,
   over host and member, of ln(OFF / compiled out). Each quantity fails when
   the lower confidence bound of the median excess, at 1 - ALPHA, is above the
   floor (1 %): with ROUNDS = 24, when 20 or more rounds show OFF over
   compiled out by more than 1 %. The bound is the sign test's
   (diag_bench.sign_bound): distribution-free, so if OFF's true median excess
   is at most 1 % a quantity fails with probability at most ALPHA (0.1 %),
   whatever the noise; the three quantities together at most 0.3 %.

A run that does not measure fails the test; nothing is retried.
"""
import math
import os
import shutil
import sys
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diag_bench import LOCATION, sign_bound, run_pings  # noqa: E402
from gzp_harness import Checks  # noqa: E402

check = Checks()
ALPHA = 0.001  # each quantity's false-failure rate, at most
FLOOR = 0.01  # the excess the check allows: 1 %
WORK = ("log", "hash", "alloc", "syscall")
NAMES = (("step", "engine time per step"), ("sync", "journal sync time (journal.batch.sync_us)"),
         ("save", "journal append with its syncs and hooks"))


def round_pair(exe_in, exe_out, work, logs, n):
    """One round: both builds' workloads at the same time."""
    got = {}
    order = (("out", exe_out), ("off", exe_in)) if n % 2 == 0 else (("off", exe_in), ("out", exe_out))

    def go(name, exe):
        got[name] = run_pings(exe, work, logs, "off", "%s%d" % (name, n))

    threads = [threading.Thread(target=go, args=o) for o in order]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    return got


def guard(n, got, scopes):
    """The deterministic guard on one round: every process of both builds.
    Adds the scopes to `scopes`; returns the number of failures."""
    bad = 0
    for name in ("off", "out"):
        for role, p in sorted(got[name]["procs"].items()):
            w = p["work"]
            where = "round %d, %s, %s: " % (n, name, role)
            if w is not None:
                scopes[name] += w["scopes"]
            if w is None:
                problem = "the guard's counts not reported"
            elif not w["scopes"]:
                problem = "no hook scope counted: the guard is not running"
            elif any(w[k] for k in WORK):
                problem = ("work in a hook with the mode off, counted %s, first in %s; compiled out does none" %
                           ({k: w[k] for k in WORK if w[k]}, w["first"]))
            else:
                continue
            check(False, where + problem)
            bad += 1
        if got[name]["entries"]:
            check(False, "round %d, %s: %d trace records made with the mode off" % (n, name, got[name]["entries"]))
            bad += 1
    return bad


def main():
    if len(sys.argv) not in (4, 5):
        print(__doc__)
        return 2
    ins, outs = ([os.path.abspath(e) for e in a.split(",")] for a in sys.argv[1:3])
    work = os.path.abspath(sys.argv[3])
    rounds = int(sys.argv[4]) if len(sys.argv) == 5 else 24
    if len(ins) != len(outs):
        print("the two lists of placements differ in length")
        return 2
    if sign_bound([0.0] * rounds, ALPHA)[0] < 1:
        print("at least %d rounds" % next(n for n in range(1, 100) if sign_bound([0.0] * n, ALPHA)[0] >= 1))
        return 2
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    diffs = {key: [] for key, _ in NAMES}
    measured, scopes, bad = 0, {"off": 0, "out": 0}, 0
    print("%d rounds, %d code placements, the two builds at the same time in each" % (rounds, len(ins)), flush=True)
    for n in range(rounds):
        got = round_pair(ins[n % len(ins)], outs[n % len(outs)], work, logs, n)
        for name in ("out", "off"):
            if got[name] is None:
                check(False, "round %d, %s: measured" % (n, name))
        if not (got["out"] and got["off"]):
            continue
        measured += 1
        bad += guard(n, got, scopes)
        line = []
        for key, _ in NAMES:
            per_role = []
            for role in ("host", "member"):
                a, b = (LOCATION[key](got[s]["procs"][role]) for s in ("off", "out"))
                per_role.append(math.log(a / b) if a and b else None)
            if None in per_role:
                check(False, "round %d: %s measured in both processes of both builds" % (n, key))
                continue
            diffs[key].append(sum(per_role) / len(per_role))
            line.append("%s %+.2f %%" % (key, 100 * (math.exp(diffs[key][-1]) - 1)))
        print("round %d (placement %d): OFF over compiled out: %s" % (n, n % len(ins), ", ".join(line)), flush=True)
    if not check(measured == rounds, "every round measured (%d of %d)" % (measured, rounds)):
        return check.result("diag_off_cost", logs)
    check(bad == 0,
          "the deterministic guard: in %d runs of each build, every process's hooks ran (%d scopes with the mode "
          "OFF, %d compiled out) and did no counted work (log or format calls, hashes, allocations, system calls) "
          "with the mode off, OFF as compiled out: none; no trace record made" %
          (rounds, scopes["off"], scopes["out"]))
    for key, what in NAMES:
        if not check(len(diffs[key]) == rounds, "%s measured in every round" % what):
            continue
        k, med, lo, hi = sign_bound(diffs[key], ALPHA)
        pct = lambda d: 100 * (math.exp(d) - 1)  # noqa: E731
        over = sum(d > math.log1p(FLOOR) for d in diffs[key])
        line = ("%s: OFF over compiled out, median %+.2f %%, %.1f %% bound [%+.2f %%, %+.2f %%] (%d rounds, %d over "
                "%.0f %%, fails at %d)" % (what, pct(med), 100 * (1 - ALPHA), pct(lo), pct(hi), len(diffs[key]), over,
                                           100 * FLOOR, len(diffs[key]) - k + 1))
        print("dg-t6a " + line, flush=True)
        check(lo <= math.log1p(FLOOR), line)
    return check.result("diag_off_cost", logs)


if __name__ == "__main__":
    sys.exit(main())
