#!/usr/bin/env python3
"""DG-T6a, OFF COSTS NOTHING (spec/diagnostics.md 10.4 rule 1, 16; owner,
2026-12-20). A required test.

    python3 -I diag_off_cost.py --timing=required|skip:WHY GAZPACHO_TEST[,...] GAZPACHO_TEST_DIAGOUT[,...]
                                WORK_DIR [ROUNDS]

GAZPACHO_TEST is the test build with the trace compiled in, run with
--diagnostics=off; GAZPACHO_TEST_DIAGOUT is the same sources with every
trace hook compiled out (GZP_DIAG_OUT, diag.h). Each may be a comma-separated
list of the same build at several code placements (program/CMakeLists.txt,
layout_pad.c.in), the two lists of the same length; round n uses placement
n mod their number for both. Two checks, on the same runs of the ping
workload (diag_bench.py), at most ROUNDS rounds (default 24):

1. The deterministic guard, exact (no timing). Every hook of the hook surface
   opens a counting scope at its first statement (GZD_HOOK_OUT or
   GZD_HOOK_SCOPE; program/test_work.h; that every hook does is
   program_diag_hooks, diag_hooks.py); both executables count, per thread,
   the log and format calls, hashes, heap allocations and system calls their
   own code makes. Every process of every run reports its scopes and the work
   counted inside them with the mode off: OFF must equal compiled out, which
   is none of each, and the scopes must be live (more than zero). The hooks
   the compiled-out build runs too (GZD_HOOK_SCOPE: the diagnostics' own run
   control, the ports' forwarders) are counted apart, and OFF's count must
   equal compiled out's in the same round, kind by kind (a forwarder, absent
   compiled out, must count none). With no
   trace record made. This is the class of the frame-log regression (PR 208:
   a log line, a SHA-256 and a write per message, from a hook, with the mode
   off), caught whatever the machine's load. Pure computation in a hook is
   the OFF-path check's (program_diag_offpath: no loop, no call, a few
   instructions per hook), not timed.

2. The timing check, statistical. Each round runs the workload on the two
   builds AT THE SAME TIME (two host-member pairs), so the machine's speed of
   the moment falls on both alike; which pair starts first alternates. The
   rounds rotate through the code placements (where code sits moves a step's
   time by a few per cent; rotated, that is noise of mean about zero). Five
   quantities, each per process, a round's excess the mean over host and
   member of ln(OFF / compiled out):
     step       the median step (with its hooks): every step's typical cost;
     step-total the mean of the steps under 40 times the process's median
                step: the steps' total cost, which a cost on a few steps
                cannot hide from (a step preempted for a scheduler slice,
                milliseconds, is left out; one a hook made twenty times
                dearer counts in full);
     cpu        the process's CPU time (user and system, every thread, from
                its first step): the whole run's cost, hooks outside the
                steps included; preemption does not inflate it;
     sync       the median journal sync (journal.batch.sync_us);
     save       the median journal append with its syncs and hooks.
   Each fails when the lower confidence bound of its median excess, at
   1 - ALPHA, is above the floor (1 %): with 24 rounds, when 20 or more rounds
   show OFF over compiled out by more than 1 %. The bound is the sign test's
   (diag_bench.sign_bound): distribution-free, so if OFF's true median excess
   is at most 1 % a quantity fails with probability at most ALPHA (0.1 %),
   whatever the noise; the five together at most 0.5 %. The test stops as
   soon as every quantity's outcome is decided (a quantity with 5 rounds at
   or under the floor can no longer reach 20 of 24; one with 20 over has
   failed): the outcome is exactly the full 24 rounds', in fewer.

   The timing means nothing under a sanitizer or valgrind. --timing comes
   from the build (CMake: required, or skip:sanitizer when the build's flags
   have -fsanitize); every process also says what checks it (diag-build:
   the compilers' macros, valgrind's client request). With skip, or with a
   process under a checker, the timing check is skipped (4 rounds, the guard
   only); a checker under --timing=required fails the test, so a plain build
   can never skip it, and a run that timed says so ("dg-t6a timing check
   ran").

A run that does not measure fails the test; nothing is retried.
"""
import math
import os
import random
import shutil
import sys
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diag_bench import binom_upper, sign_bound, sign_rank, run_pings  # noqa: E402
from gzp_harness import Checks  # noqa: E402

check = Checks()
ALPHA = 0.001  # each quantity's false-failure rate, at most
FLOOR = 0.01  # the excess the check allows: 1 %
PINGS = 100  # per run: about 300 steps a process
# The rare-step quantity's horizon: its counts pooled over the first
# RARE_ROUNDS rounds (about 7,000 steps a build), decided there, once; the
# run goes on at least that far unless another quantity has failed.
RARE_ROUNDS = 24
GUARD_ROUNDS = 4  # with the timing skipped: every placement once
WORK = ("log", "hash", "alloc", "syscall")
NAMES = (("step", "engine time per step (median)", "step_q50"),
         ("step-total", "engine time of all steps (mean under 40 medians)", "step_cm40"),
         ("cpu", "process CPU time (user + system)", "cpu_us"),
         ("sync", "journal sync time (journal.batch.sync_us)", "sync_q50"),
         ("save", "journal append with its syncs and hooks", "save_q50"))


def schedule(n_place, rounds, rng):
    """The code placement of each build in each round, drawn independently
    for the two builds and balanced (each placement as often as the others,
    in a random order): no pair of layouts recurs in step, so the layouts'
    bias is noise around their mean rather than a fixed offset per round."""
    out = []
    for _ in range(2):
        seq = []
        while len(seq) < rounds:
            block = list(range(n_place))
            rng.shuffle(block)
            seq += block
        out.append(seq[:rounds])
    return list(zip(*out))


def rare_state(a, b, a_us, b_us, out_us):
    """The rare-step quantity's outcome over the pooled rounds: OFF's steps of
    40 medians and more that used their CPU (a, their time a_us) against
    compiled out's (b, b_us). Run at the same time, a step the machine made
    long falls on either build alike: with no OFF cost each such step is
    OFF's with probability 1/2 at most, so P(Binomial(a + b, 1/2) >= a) is
    an exact bound on the chance of a count this lopsided. Fails when that is
    at most ALPHA and the excess time is above the floor (1 % of compiled
    out's step time)."""
    p = binom_upper(a, a + b)
    return ("fail" if p <= ALPHA and a_us - b_us > FLOOR * out_us else "pass"), p


def round_pair(exe_in, exe_out, work, logs, n):
    """One round: both builds' workloads at the same time."""
    got = {}
    order = (("out", exe_out), ("off", exe_in)) if n % 2 == 0 else (("off", exe_in), ("out", exe_out))

    def go(name, exe):
        got[name] = run_pings(exe, work, logs, "off", "%s%d" % (name, n), pings=PINGS)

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
            elif name == "off" and any(w["both_" + k] != (got["out"]["procs"][role]["work"] or {}).get("both_" + k)
                                       for k in WORK):
                o = got["out"]["procs"][role]["work"] or {}
                problem = ("work with the mode off in the hooks the compiled-out build also runs (GZD_HOOK_SCOPE): "
                           "OFF counted %s, first in %s; compiled out %s" %
                           ({k: w["both_" + k] for k in WORK}, w["first_both"], {k: o.get("both_" + k) for k in WORK}))
            else:
                continue
            check(False, where + problem)
            bad += 1
        if got[name]["entries"]:
            check(False, "round %d, %s: %d trace records made with the mode off" % (n, name, got[name]["entries"]))
            bad += 1
    return bad


def decided(diffs, rounds, fail_at):
    """'fail', 'pass' or None: the sign test's outcome at `rounds`, if the
    rounds so far already fix it."""
    over = sum(d > math.log1p(FLOOR) for d in diffs)
    if over >= fail_at:
        return "fail"
    if len(diffs) - over > rounds - fail_at:
        return "pass"
    return None


def main():
    args = sys.argv[1:]
    timing = next((a.split("=", 1)[1] for a in args if a.startswith("--timing=")), None)
    args = [a for a in args if not a.startswith("--timing=")]
    seed = next((int(a.split("=", 1)[1]) for a in args if a.startswith("--seed=")), None)
    args = [a for a in args if not a.startswith("--seed=")]
    if timing is None or not (timing == "required" or timing.startswith("skip:")) or len(args) not in (3, 4):
        print(__doc__)
        return 2
    ins, outs = ([os.path.abspath(e) for e in a.split(",")] for a in args[0:2])
    work = os.path.abspath(args[2])
    rounds = int(args[3]) if len(args) == 4 else 24
    if len(ins) != len(outs):
        print("the two lists of placements differ in length")
        return 2
    k = sign_rank(rounds, ALPHA)
    if k < 1:
        print("at least %d rounds" % next(n for n in range(1, 100) if sign_rank(n, ALPHA) >= 1))
        return 2
    fail_at = rounds - k + 1
    if seed is None:
        seed = int.from_bytes(os.urandom(4), "big")
    places = schedule(len(ins), max(rounds, GUARD_ROUNDS), random.Random(seed))
    rare = {"a": 0, "b": 0, "a_us": 0, "b_us": 0, "out_us": 0, "state": None, "p": 1.0}
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    timed = timing == "required"
    diffs = {key: [] for key, _, _ in NAMES}
    measured, scopes, bad, n = 0, {"off": 0, "out": 0}, 0, 0
    print("at most %d rounds, %d code placements each drawn per round (seed %d), the two builds at the same time "
          "in each; timing %s" % (rounds, len(ins), seed, timing), flush=True)
    while n < (rounds if timed else GUARD_ROUNDS):
        pi, po = places[n]
        got = round_pair(ins[pi], outs[po], work, logs, n)
        for name in ("out", "off"):
            if got[name] is None:
                check(False, "round %d, %s: measured" % (n, name))
        if not (got["out"] and got["off"]):
            break
        measured += 1
        bad += guard(n, got, scopes)
        checkers = sorted({p["checker"] or "unreported" for s in ("off", "out") for p in got[s]["procs"].values()})
        if checkers != ["none"]:
            if not check(not timed, "round %d: the processes run under %s%s" % (
                    n, ", ".join(checkers), ", but the build requires the timing check (--timing=required)" if timed
                    else ", and the build skips the timing check (--timing=%s)" % timing)):
                break
        line = []
        for key, _, field in NAMES:
            per_role = []
            for role in ("host", "member"):
                q = [got[s]["procs"][role]["q"] for s in ("off", "out")]
                a, b = (x.get(field) if x else None for x in q)
                per_role.append(math.log(a / b) if a and b else None)
            if None in per_role:
                check(False, "round %d: %s measured in both processes of both builds" % (n, key))
                continue
            diffs[key].append(sum(per_role) / len(per_role))
            line.append("%s %+.2f %%" % (key, 100 * (math.exp(diffs[key][-1]) - 1)))
        rr = {s_: [got[s_]["procs"][r]["rare"] for r in ("host", "member")] for s_ in ("off", "out")}
        if any(x is None for v in rr.values() for x in v):
            check(False, "round %d: the rare-step figures (diag-rare) reported by every process" % n)
        elif n < RARE_ROUNDS:
            rare["a"] += sum(x["step_heavy40"] for x in rr["off"])
            rare["b"] += sum(x["step_heavy40"] for x in rr["out"])
            rare["a_us"] += sum(x["step_heavy40_us"] for x in rr["off"])
            rare["b_us"] += sum(x["step_heavy40_us"] for x in rr["out"])
            rare["out_us"] += sum(got["out"]["procs"][r]["step_us"] for r in ("host", "member"))
            line.append("rare %d against %d (long %d against %d)" % (
                sum(x["step_heavy40"] for x in rr["off"]), sum(x["step_heavy40"] for x in rr["out"]),
                sum(x["step_long40"] for x in rr["off"]), sum(x["step_long40"] for x in rr["out"])))
        n += 1
        if timed and n == RARE_ROUNDS:
            rare["state"], rare["p"] = rare_state(rare["a"], rare["b"], rare["a_us"], rare["b_us"], rare["out_us"])
        print("round %d (placements OFF %d, compiled out %d): OFF over compiled out: %s" % (
            n - 1, pi, po, ", ".join(line)), flush=True)
        if timed:
            states = [decided(diffs[key], rounds, fail_at) for key, _, _ in NAMES] + [rare["state"]]
            if "fail" in states or all(states):
                break
    if not check(measured == n and n > 0, "every round measured (%d)" % measured):
        return check.result("diag_off_cost", logs)
    check(bad == 0,
          "the deterministic guard: in %d runs of each build, every process's hooks ran (%d scopes with the mode "
          "OFF, %d compiled out) and did no counted work (log or format calls, hashes, allocations, system calls) "
          "with the mode off, OFF as compiled out: none in the compiled-out hooks, the same as compiled out in the "
          "others; no trace record made" %
          (measured, scopes["off"], scopes["out"]))
    if not timed:
        print("dg-t6a timing check skipped (%s): the guard ran on %d rounds" % (timing[5:], measured), flush=True)
        return check.result("diag_off_cost", logs)
    print("dg-t6a timing check ran: %d rounds (the outcome of %d, decided)" % (n, rounds), flush=True)
    for key, what, _ in NAMES:
        if not check(len(diffs[key]) == n, "%s measured in every round" % what):
            continue
        d = diffs[key]
        over = sum(x > math.log1p(FLOOR) for x in d)
        state = decided(d, rounds, fail_at)
        _, med, lo, hi = sign_bound(d, ALPHA)
        pct = lambda x: 100 * (math.exp(x) - 1)  # noqa: E731
        bound = ""
        if len(d) == rounds:
            bound = ", %.1f %% bound [%+.2f %%, %+.2f %%]" % (100 * (1 - ALPHA), pct(lo), pct(hi))
        line = ("%s: OFF over compiled out, median %+.2f %%%s (%d rounds, %d over %.0f %%, fails at %d of %d: %s)" %
                (what, pct(med), bound, len(d), over, 100 * FLOOR, fail_at, rounds,
                 {"fail": "failed", "pass": "cannot fail"}.get(state, "undecided")))
        print("dg-t6a " + line, flush=True)
        check(state == "pass", line)
    what = "steps of 40 medians and more that used their CPU (pooled over the first %d rounds)" % RARE_ROUNDS
    if rare["state"] is None:
        line = "%s: undecided (%d rounds run: another quantity decided the run)" % (what, n)
        print("dg-t6a " + line, flush=True)
        check(n < RARE_ROUNDS and any(decided(diffs[key], rounds, fail_at) == "fail" for key, _, _ in NAMES), line)
    else:
        line = ("%s: OFF %d (%.0f us) against compiled out %d (%.0f us), P(Binomial) %.2g, excess %.2f %% of the "
                "steps' time (fails at P <= %g and over %.0f %%: %s)" % (
                    what, rare["a"], rare["a_us"], rare["b"], rare["b_us"], rare["p"],
                    100 * (rare["a_us"] - rare["b_us"]) / max(rare["out_us"], 1), ALPHA, 100 * FLOOR,
                    "failed" if rare["state"] == "fail" else "passed"))
        print("dg-t6a " + line, flush=True)
        check(rare["state"] == "pass", line)
    return check.result("diag_off_cost", logs)


if __name__ == "__main__":
    sys.exit(main())
