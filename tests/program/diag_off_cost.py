#!/usr/bin/env python3
"""DG-T6a, OFF COSTS NOTHING (spec/diagnostics.md 10.4 rule 1, 16; owner, 2026-12-20): the guard over every
hook (a merge gate) and the wall clock (a nightly report since D-chat-38; the merge gate's measure is the
instruction count, diag_off_icount.py).

    python3 -I diag_off_cost.py --timing=report|skip:WHY [--seed=N] GAZPACHO_TEST[,...]
                                GAZPACHO_TEST_DIAGOUT[,...] WORK_DIR [ROUNDS]

GAZPACHO_TEST is the test build with the trace compiled in, run with
--diagnostics=off; GAZPACHO_TEST_DIAGOUT is the same sources with every
trace hook compiled out (GZP_DIAG_OUT, diag.h). Each may be a comma-separated
list of the same build at several code placements (program/CMakeLists.txt,
layout_pad.c.in), the two lists of the same length, their i-th entries
placement pair i. Each round draws its pair: every pair once in each block of
as many rounds as there are pairs, in an order drawn from SEED (random unless
given; printed), so no pair's bias recurs in step with the rounds (PR 417's
per-round draw kept within the symmetric pairs: D-offm1-5). The pairs move the offset between the two builds' shared
code (every library but the program's own) through seven values, the larger
pad on each build in as many pairs, and the test checks that the offset moves
(diag-layout: one offset per pair, at least four different). Two checks, on
the same runs of the ping workload (diag_bench.py):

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

2. The wall clock (--timing=report, nightly; skipped with skip:WHY, which
   runs the guard on one round per placement pair). Each round runs the
   workload on the two builds AT THE SAME TIME (two host-member pairs), so the
   machine's speed of the moment falls on both alike; which pair starts first
   alternates; each round draws its placement pair (above). Five
   quantities, each per process, a round's excess the mean over host and
   member of ln(OFF / compiled out):
     step       the median step (with its hooks);
     step-total the mean of the steps under 40 times the process's median;
     cpu        the process's CPU time (user and system, every thread);
     sync       the median journal sync (journal.batch.sync_us);
     save       the median journal append with its syncs and hooks.
   The REPORT (WORK_DIR/diag_off_cost_report.json and .md, and the job
   summary when $GITHUB_STEP_SUMMARY is set): per quantity, the median excess
   at each placement pair, the spread across pairs (the placement bias, which
   three versions of this check found larger than the 1 % it tested), the
   median over all rounds and the sign test's 99.9 % bound (diag_bench.
   sign_bound). It fails only on a gross effect: both step quantities with
   every pair's median above +5 % (GROSS), a cost no placement explains, so a
   real cache-level slowdown that adds no instructions still raises a flag.
   All ROUNDS rounds run (default 32: four per pair); nothing stops early.

   A SIXTH QUANTITY, the rare costly steps (PR 417, D-offcost-19; in the
   report since D-offm1-4): per process, the steps of 40 medians and more
   whose thread used CPU for at least half their wall time (a preempted step
   uses little CPU, so it is left out: program/test_work.c), each with its
   time, pooled over all the rounds per build. Run at the same time, a step
   the machine made long falls on either build alike: with no OFF cost each
   such step is OFF's with probability 1/2 at most, so the exact permutation
   bound on OFF's share of their time (diag_bench.perm_upper) bounds the
   chance of a split this lopsided. Reported with the others; the nightly
   fails on it on its own strong signal only: P at most ALPHA (0.1 %) and
   OFF's excess time over 1 % of compiled out's whole step time.

   The wall clock means nothing under a sanitizer or valgrind: every process
   says what checks it (diag-build); a process under a checker in a report
   run fails the test.

A run that does not measure fails the test; nothing is retried.
"""
import json
import math
import os
import random
import shutil
import statistics
import sys
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diag_bench import perm_upper, sign_bound, sign_rank, run_pings  # noqa: E402
from gzp_harness import Checks  # noqa: E402

check = Checks()
ALPHA = 0.001  # each quantity's false-failure rate, at most

PINGS = 100  # per run: about 250 steps a process
GROSS = 0.05  # the report fails when both step quantities exceed this at every placement pair
REPORT_ROUNDS = 32  # four per placement pair
FLOOR = 0.01  # the rare-step quantity's floor: OFF's excess time over 1 % of compiled out's step time
RARE_UNIT = 50  # us: the permutation bound's resolution (a step of 40 medians is some 250 us or more)
WORK = ("log", "hash", "alloc", "syscall")
NAMES = (("step", "engine time per step (median)", "step_q50"),
         ("step-total", "engine time of all steps (mean under 40 medians)", "step_cm40"),
         ("cpu", "process CPU time (user + system)", "cpu_us"),
         ("sync", "journal sync time (journal.batch.sync_us)", "sync_q50"),
         ("save", "journal append with its syncs and hooks", "save_q50"))


def schedule(n_pairs, rounds, rng):
    """The placement pair of each round: every pair once in each block of n_pairs rounds, each block in an
    order drawn from rng (balanced, and no pair recurs in step with the rounds)."""
    seq = []
    while len(seq) < rounds:
        block = list(range(n_pairs))
        rng.shuffle(block)
        seq += block
    return seq[:rounds]


def rare_new():
    return {"a_steps": [], "b_steps": [], "out_us": 0}


def rare_add(rare, a_steps, b_steps, out_us):
    """One round's rare-step figures pooled: each build's steps of 40 medians and more that used their CPU (us
    each), and compiled out's whole step time (us)."""
    rare["a_steps"] += a_steps
    rare["b_steps"] += b_steps
    rare["out_us"] += out_us


def rare_state(a_steps, b_steps, out_us, alpha=ALPHA, need_p=True):
    """The rare-step quantity's outcome over the pooled rounds: OFF's such steps (a_steps) against compiled
    out's (b_steps). The chance that a random half-split of all of them gives OFF's side as much time as OFF
    has (diag_bench.perm_upper, exact) bounds the chance of a split this lopsided with no OFF cost. Fails when
    that is at most alpha and the excess time is above the floor (1 % of compiled out's step time).
    Returns (outcome, p). With need_p false (the simulations), p is None where the outcome is settled
    without it: the floor not met; OFF's rounded time at most half of all (the split is symmetric, so the
    chance is at least 1/2); or Hoeffding's bound on the same split, exp(-2 t^2 / sum v^2), at most alpha
    (the exact chance is never above it). The outcome is the same either way."""
    if sum(a_steps) - sum(b_steps) <= FLOOR * out_us:
        return "pass", (perm_upper(a_steps, b_steps, RARE_UNIT) if need_p else None)
    if not need_p:
        va = [(v + RARE_UNIT // 2) // RARE_UNIT for v in a_steps]
        vb = [(v + RARE_UNIT // 2) // RARE_UNIT for v in b_steps]
        s, tot, sq = sum(va), sum(va) + sum(vb), sum(v * v for v in va + vb)
        if 2 * s <= tot:
            return "pass", None
        if math.exp(-2.0 * (s - tot / 2.0) ** 2 / sq) <= alpha:
            return "fail", None
    p = perm_upper(a_steps, b_steps, RARE_UNIT)
    return ("fail" if p <= alpha else "pass"), p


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


def pct(x):
    return 100 * (math.exp(x) - 1)


def report(diffs, pairs, n_pairs, rounds, work, rare=None, seed=None):
    """The wall-clock report: per quantity and placement pair, the median excess; the spread; the bound.
    Writes WORK_DIR/diag_off_cost_report.json and .md (and the job summary); returns the gross effect's
    quantities (empty: none)."""
    rep = {"rounds": rounds, "pairs": n_pairs, "gross_floor_pct": 100 * GROSS, "quantities": {}}
    md = ["### DG-T6a wall clock, OFF over compiled out (nightly report; not a merge gate)", "",
          "%d rounds over %d placement pairs; per pair the median excess, %%; spread = largest less smallest "
          "pair median (the placement bias); gross = every pair above +%.0f %%." % (rounds, n_pairs, 100 * GROSS),
          "", "| quantity | " + " | ".join("pair %d" % i for i in range(n_pairs)) +
          " | spread | median | 99.9 % bound | gross |", "|" + "---|" * (n_pairs + 5)]
    gross = []
    for key, what, _ in NAMES:
        d = diffs[key]
        if not d:
            continue
        per = []
        for i in range(n_pairs):
            x = [v for v, p in zip(d, pairs) if p == i]
            per.append(statistics.median(x) if x else None)
        got = [x for x in per if x is not None]
        _, med, lo, hi = sign_bound(d, ALPHA)
        is_gross = len(got) == n_pairs and all(x > math.log1p(GROSS) for x in got)
        if is_gross and key in ("step", "step-total"):
            gross.append(key)
        spread = pct(max(got)) - pct(min(got)) if got else 0.0
        rep["quantities"][key] = {"what": what, "pair_median_pct": [round(pct(x), 3) if x is not None else None
                                                                   for x in per],
                                  "spread_pct": round(spread, 3), "median_pct": round(pct(med), 3),
                                  "bound_pct": [round(pct(lo), 3), round(pct(hi), 3)], "gross": is_gross}
        md.append("| %s | %s | %.2f | %+.2f | [%+.2f, %+.2f] | %s |" % (
            key, " | ".join("%+.2f" % pct(x) if x is not None else "-" for x in per), spread, pct(med), pct(lo),
            pct(hi), "yes" if is_gross else "no"))
        print("dg-t6a report %s: per pair %s; spread %.2f %%; median %+.2f %%, 99.9 %% bound [%+.2f %%, %+.2f %%]%s" %
              (what, ", ".join("%+.2f %%" % pct(x) if x is not None else "-" for x in per), spread, pct(med),
               pct(lo), pct(hi), ", every pair above +%.0f %%" % (100 * GROSS) if is_gross else ""), flush=True)
    rep["gross"] = gross
    rep["seed"] = seed
    md += ["", "Fails only when both step quantities are gross: %s." % (", ".join(gross) if gross else "no")]
    if rare is not None:
        state, p = rare_state(rare["a_steps"], rare["b_steps"], rare["out_us"])
        a_us, b_us = sum(rare["a_steps"]), sum(rare["b_steps"])
        rep["rare"] = {"off_steps": len(rare["a_steps"]), "off_us": a_us, "out_steps": len(rare["b_steps"]),
                       "out_us": b_us, "p": p, "excess_pct": round(100 * (a_us - b_us) / max(rare["out_us"], 1), 3),
                       "state": state}
        line = ("rare costly steps (40 medians and more, CPU at least half their time; pooled over %d rounds): OFF %d "
                "(%d us) against compiled out %d (%d us), P %.2g, excess %.2f %% of the steps' time (fails at P <= "
                "%g and over %.0f %%: %s)" % (rounds, len(rare["a_steps"]), a_us, len(rare["b_steps"]), b_us, p,
                                             rep["rare"]["excess_pct"], ALPHA, 100 * FLOOR,
                                             "failed" if state == "fail" else "passed"))
        print("dg-t6a report " + line, flush=True)
        md += ["", "Rare " + line[5:] + "."]
    with open(os.path.join(work, "diag_off_cost_report.json"), "w") as f:
        json.dump(rep, f, indent=1)
    with open(os.path.join(work, "diag_off_cost_report.md"), "w") as f:
        f.write("\n".join(md) + "\n")
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a") as f:
            f.write("\n".join(md) + "\n")
    return gross


def main():
    args = sys.argv[1:]
    timing = next((a.split("=", 1)[1] for a in args if a.startswith("--timing=")), None)
    seed = next((int(a.split("=", 1)[1]) for a in args if a.startswith("--seed=")), None)
    args = [a for a in args if not a.startswith("--timing=") and not a.startswith("--seed=")]
    if timing is None or not (timing == "report" or timing.startswith("skip:")) or len(args) not in (3, 4):
        print(__doc__)
        return 2
    ins, outs = ([os.path.abspath(e) for e in a.split(",")] for a in args[0:2])
    work = os.path.abspath(args[2])
    timed = timing == "report"
    rounds = int(args[3]) if len(args) == 4 else (REPORT_ROUNDS if timed else len(ins))
    if len(ins) != len(outs):
        print("the two lists of placements differ in length")
        return 2
    if timed and sign_rank(rounds, ALPHA) < 1:
        print("at least %d rounds" % next(n for n in range(1, 100) if sign_rank(n, ALPHA) >= 1))
        return 2
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    diffs = {key: [] for key, _, _ in NAMES}
    pairs = []
    measured, scopes, bad, n = 0, {"off": 0, "out": 0}, 0, 0
    rel = {}  # placement pair: the offsets (bytes, in a page) of OFF's shared code from compiled out's
    if seed is None:
        seed = int.from_bytes(os.urandom(4), "big")
    order = schedule(len(ins), rounds, random.Random(seed))
    rare = rare_new()
    print("%d rounds, %d code placement pairs drawn per round (seed %d), the two builds at the same time in each; "
          "timing %s" % (rounds, len(ins), seed, timing), flush=True)
    while n < rounds:
        pi = order[n]
        got = round_pair(ins[pi], outs[pi], work, logs, n)
        for name in ("out", "off"):
            if got[name] is None:
                check(False, "round %d, %s: measured" % (n, name))
        if not (got["out"] and got["off"]):
            break
        measured += 1
        bad += guard(n, got, scopes)
        for role in ("host", "member"):
            lay = [got[s]["procs"][role]["layout"] for s in ("off", "out")]
            if None in lay:
                check(False, "round %d, %s: where the shared code sits reported by both builds (diag-layout)" %
                      (n, role))
                bad += 1
            else:
                rel.setdefault(pi, set()).add((lay[0] - lay[1]) % 4096)
        checkers = sorted({p["checker"] or "unreported" for s in ("off", "out") for p in got[s]["procs"].values()})
        if checkers != ["none"]:
            if not check(not timed, "round %d: the processes run under %s%s" % (
                    n, ", ".join(checkers), ", but the wall-clock report needs a plain build" if timed
                    else ", and the build skips the wall clock (--timing=%s)" % timing)):
                break
        line = []
        if timed:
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
                line.append("%s %+.2f %%" % (key, pct(diffs[key][-1])))
            pairs.append(pi)
            rr = {s_: [got[s_]["procs"][r]["rare"] for r in ("host", "member")] for s_ in ("off", "out")}
            if any(x is None for v in rr.values() for x in v):
                check(False, "round %d: the rare-step figures (diag-rare) reported by every process" % n)
            else:
                rare_add(rare, [v for x in rr["off"] for v in x["steps"]], [v for x in rr["out"] for v in x["steps"]],
                         sum(got["out"]["procs"][r]["step_us"] for r in ("host", "member")))
                line.append("rare %d against %d" % (sum(len(x["steps"]) for x in rr["off"]),
                                                    sum(len(x["steps"]) for x in rr["out"])))
        n += 1
        print("round %d (pair %d)%s" % (n - 1, pi, ": OFF over compiled out: " + ", ".join(line) if line else ""),
              flush=True)
    if not check(measured == n and n > 0, "every round measured (%d)" % measured):
        return check.result("diag_off_cost", logs)
    check(bad == 0,
          "the deterministic guard: in %d runs of each build, every process's hooks ran (%d scopes with the mode "
          "OFF, %d compiled out) and did no counted work (log or format calls, hashes, allocations, system calls) "
          "with the mode off, OFF as compiled out: none in the compiled-out hooks, the same as compiled out in the "
          "others; no trace record made" %
          (measured, scopes["off"], scopes["out"]))
    # The pairs must move the two builds' shared code against each other, not only together
    # (program/CMakeLists.txt): a fixed relative offset is a fixed bias in every round. One offset per pair,
    # at least four different ones (the pads take four values a build; with gcc's 64-byte alignment of the
    # core's objects the positions in a cache line may be fewer: printed).
    offs = [sorted(rel.get(i, ())) for i in range(len(ins))]
    single = [o[0] for o in offs if len(o) == 1]
    check(len(single) == len(ins) and len(set(single)) >= min(4, len(ins)),
          "the code placements rotate the offset between the two builds' shared code: %s bytes (in a page) at "
          "placements 0 to %d, %d of them different (%d different in a cache line)" %
          (", ".join("/".join(str(x) for x in o) or "none" for o in offs), len(ins) - 1, len(set(single)),
           len({x % 64 for x in single})))
    if not timed:
        print("dg-t6a wall clock skipped (%s): the guard ran on %d rounds" % (timing[5:], measured), flush=True)
        return check.result("diag_off_cost", logs)
    print("dg-t6a wall clock ran: %d rounds (a report; the merge gate is the instruction count)" % n, flush=True)
    for key, what, _ in NAMES:
        check(len(diffs[key]) == n, "%s measured in every round" % what)
    gross = report(diffs, pairs, len(ins), n, work, rare, seed)
    check(len(gross) < 2, "no gross effect: both step quantities above +%.0f %% at every placement pair%s" %
          (100 * GROSS, " (%s)" % ", ".join(gross) if gross else ""))
    state, p = rare_state(rare["a_steps"], rare["b_steps"], rare["out_us"])
    check(state == "pass", "no strong signal of rare costly steps on OFF (P %.2g; fails at P <= %g with OFF's excess "
          "time over %.0f %%)" % (p, ALPHA, 100 * FLOOR))
    return check.result("diag_off_cost", logs)


if __name__ == "__main__":
    sys.exit(main())
