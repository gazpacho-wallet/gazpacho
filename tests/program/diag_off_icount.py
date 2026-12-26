#!/usr/bin/env python3
"""DG-T6a's merge gate, OFF COSTS NOTHING counted in instructions (spec/diagnostics.md 10.4 rule 1, 16;
D-chat-38). A required test.

    python3 -I diag_off_icount.py --count=required|skip:WHY [--valgrind=PATH] [--rounds=N]
                                  [--control=cost|helper|begin|pad --control-exe=EXE]
                                  OFF_EXE OUT_EXE WORK_DIR

    python3 -I diag_off_icount.py --selftest     (the rules on made-up counts)

OFF_EXE and OUT_EXE are test_off_icount.c built against the test build (the trace compiled in, run with
the mode off) and against the build with every hook compiled out (GZP_DIAG_OUT). Each runs the ping
workload in one process and one thread with nothing taken from the machine (fixed random sequence, a
clock the program steps, storage in memory): the same events on the same bytes in both builds.

Run under callgrind (valgrind --tool=callgrind) with collection on only inside the counted functions
(--toggle-collect): gzp_off_icount_step, the engine step as the executor runs it (deliver()'s calls: the step's
hooks around gz_node_handle, the ports' notes inside it), and gzp_off_icount_before / _after, the hooks
the executor calls around a step to carry out its actions. Startup, the harness and the C library's own
setup are never counted, so the counts are exact and the same in every run (no clock, no thread, no
address-dependent branch: checked by running the compiled-out build twice and the OFF build at a
different code placement, the pad control). Every instruction executed counts; callgrind counts each
iteration of a repeated string instruction (rep stos, rep movs) as one. The C library's memcmp and memcpy
take a number of instructions that depends on their buffers' alignment: the runs see the same environment
and an executable path of the same length, and the driver keeps its state page-aligned and makes each
counted call at the same offset of the stack in its page, so the core's buffers sit alike in both builds;
what is left is OFF's own (with gcc 15 OFF's step function keeps one more register, so its frame is 16
bytes deeper and the core's stack buffers 16 bytes lower: memcmp +1,522 instructions, 0.03 % of the
steps, counted).

The gate, each a failure on its own:
1. STEP: instructions per step (the step with its hooks, B1: the quantity rule 1 names), OFF at most
   1 % over compiled out: OFF_total <= 1.01 * OUT_total over the same steps. The figure, absolute and
   per step, is printed whatever the outcome.
2. NOTHING NEW: no function runs inside OFF's counted functions (step and around it) that compiled out
   never runs there: a call added to a hook's OFF path, before its test of the mode, is named.
3. THE SAME WORKLOAD: both builds report the same events, saves and sends, and the workload checked
   itself (every ping saved; RESULT: PASS).
4. EXACT: the compiled-out build run twice counts the same, function by function.
Around the step (before / after), the hooks' OFF work is counted and reported, function by function
(every function whose count differs is listed), but not held to the 1 %: its denominator, the journal's
append and the network adapter's send, is not run here (D-offreg-6).

--count comes from the build (CMake): required, or skip:sanitizer when the build's flags have
-fsanitize (the counted run under ASan, MSan or TSan instrumentation would count the instrumentation):
then the two executables run once each natively, the workload's own checks and the same-workload check
only, and the test says "dg-t6a instruction count skipped". A required count with no valgrind fails.

--control runs a negative (or positive) control instead (ctest, program/CMakeLists.txt): `cost`,
`helper` and `begin` count CONTROL_EXE in place of OFF_EXE and must fail (cost: about 1.5 % of a step's
instructions in the step hook's OFF path, calibrated from the counts; helper: a call before the step
hook's test of the mode; begin: a loop at gzd_begin's entry, 1.5 % of a step per call); `pad` counts
CONTROL_EXE (the OFF driver with 1040 bytes of code linked first) against OFF_EXE and must find exactly
the same counts.
"""
import os
import re
import shutil
import subprocess
import sys

FLOOR = 0.01  # the excess the gate allows: 1 % (the step, B1; the append, B14)
STEP_FNS = ("gzp_off_icount_step",)
# Around the step: collection toggles on at the entry of each of these and off again at its exit, so the
# append (also named, and called from inside _after) toggles it off while it runs: the append is counted
# in a run of its own (APPEND_FNS), never twice.
AROUND_FNS = ("gzp_off_icount_before", "gzp_off_icount_after", "gzp_off_icount_append")
APPEND_FNS = ("gzp_off_icount_append",)
# L1 (D-offm1-3): the counted step is executor.c's own: deliver() makes the step's hooks through these two
# functions, and so does the driver; each must run once a step in the counted step.
STEP_SITES = ("gzp_exec_step_open", "gzp_exec_step_close")  # executor_step.h: one definition, inlined
# The guard's own counting (program/test_work.c: the scope every hook opens in a test build): test builds
# only, compiled into each test library separately (with and without GZP_DIAG_OUT), so not the same code in
# the two builds; left out of the gate's totals with what it calls, and printed (D-offreg-7).
GUARD_FNS = ("gzp_test_scope_enter", "gzp_test_scope_exit", "gzp_test_inner_begin", "gzp_test_inner_end")
PLANT_PCT = 1.5  # the cost control's planted cost, per cent of a step
# The hooks around the step, per hook (D-offm1-2). A hook's count is its own instructions with what it calls
# that is not itself a hook or the guard's counting (emit, gzd_begin, memset, ... are charged to the hook
# that called them; a hook a hook calls is charged to its own group). The groups, each with the calls that
# are its unit: (group, region, hooks, unit hook). Any other hook in the append is the journal table's (B18:
# the forwarders' clock and their file.op/summary note, gzpf_op, gzpf_us, gzpf_fd_class, ...), per append;
# any other hook around the step is "other", per step.
GROUPS = (
    ("submit", "around", ("gzpd_submit_begin", "gzpd_submit_end"), "gzpd_submit_begin"),  # B3, per submit
    ("carry", "around", ("gzpd_carry",), "gzpd_carry"),  # B13, per action handed over
    ("confirm", "around", ("gzpd_confirm",), "gzpd_confirm"),  # B4, per confirmation
    ("timer", "around", ("gzpd_timer",), "gzpd_timer"),  # timers, per call
    ("other", "around", None, None),  # any other hook before or after the step, per step
    ("summary", "append", ("gzpf_summary_begin", "gzpf_summary_end", "gzpf_summary_hold", "gzpf_summary_release"),
     "gzpf_summary_begin"),  # B18's file.summary, per append
    ("batch", "append", ("gzpd_batch",), "gzpd_batch"),  # B14's journal.batch, per append
    ("append", "append", None, "gzpf_summary_begin"),  # B18: the journal table's hooks, per append
)
HOOK = re.compile(r"^gzp[dcnfw]_\w+$")
# The ceilings: OFF's instructions over compiled out's, per unit of each group, at most (an absolute count,
# exact like the rest: the workload's counts are the same in every run). Instruction counts are the
# compiler's, so they are kept per compiler and major version, like the OFF-path check's bounds
# (diag_hooks.py OFF_COMPILERS, D-offreg-9): CI's compilers, gcc 13 and clang 18, gate; any other compiler
# fails, naming this table and printing its measured figures to extend it with. Each ceiling is the
# compiler's measured figure, rounded up to the next whole instruction, plus 2 (D-offm1-2), on the final
# code. Measured with gcc 13.4, gcc 15.2, clang 18.1.8 and clang 21.1.8; CI's gcc 13.3 and clang 18.1.3
# printed the same figures for every group in their first run, and in their second after the one-loop
# gzpd_submit_end (D-offm1-7). The FIFO's kind kept as given (D-offm1-8) then lowered the submit group on
# all four and clang's carry group; those rows were measured again and lowered with it.
CEILINGS = {
    # measured: submit 33.79, carry 34, confirm 5, timer 3, other 0, summary 10, batch 9, append 104
    ("gcc", 13): {"submit": 36, "carry": 36, "confirm": 7, "timer": 5, "other": 2, "summary": 12, "batch": 11,
                  "append": 106},
    # measured: submit 32.79, carry 34, confirm 5, timer 3, other 0, summary 9, batch 9, append 44
    ("gcc", 15): {"submit": 35, "carry": 36, "confirm": 7, "timer": 5, "other": 2, "summary": 11, "batch": 11,
                  "append": 46},
    # measured: submit 36.39, carry 34, confirm 6, timer 4, other 0, summary 12, batch 10, append 148 (the
    # journal table's forwarders evaluate the descriptor's class, an argument, before gzpf_op tests the
    # mode: D-offcost-23)
    ("clang", 18): {"submit": 39, "carry": 36, "confirm": 8, "timer": 6, "other": 2, "summary": 14, "batch": 12,
                    "append": 150},
    # measured: submit 37.79, carry 34, confirm 6, timer 4, other 0, summary 12, batch 10, append 148
    ("clang", 21): {"submit": 40, "carry": 36, "confirm": 8, "timer": 6, "other": 2, "summary": 14, "batch": 12,
                    "append": 150},
}


def fail(msg):
    print("FAIL " + msg, flush=True)


def ok(msg):
    print("ok " + msg, flush=True)


def parse(path):
    """(totals, self cost per function, inclusive cost of the guard's own counting) of a callgrind output
    file written with --compress-strings=no --compress-pos=no. A call's line, after calls=, is the
    callee's inclusive cost: not the caller's self cost. A function callgrind cannot name (a PLT stub, at
    another address in each executable) is named after the one function it calls: "plt:memcmp"."""
    self_, firstcall, guard, fn, cfn, call, total = {}, {}, 0, None, None, False, None
    edges, ncalls = {}, {}  # (caller, callee): inclusive cost of the calls; callee: number of calls
    for line in open(path):
        line = line.rstrip("\n")
        if line.startswith("fn="):
            fn, call = line[3:], False
        elif line.startswith("cfn="):
            cfn = line[4:]
            firstcall.setdefault(fn, cfn)
        elif line.startswith("calls="):
            call = True
            ncalls[cfn] = ncalls.get(cfn, 0) + int(line[6:].split()[0])
        elif line.startswith("totals:") or line.startswith("summary:"):
            total = int(line.split()[1])
        elif line and (line[0].isdigit() or line[0] in "+-*"):
            parts = line.split()
            if len(parts) < 2 or fn is None:
                continue
            cost = int(parts[1])
            if call:
                call = False
                edges[(fn, cfn)] = edges.get((fn, cfn), 0) + cost
                if fn in GUARD_FNS and cfn not in GUARD_FNS:
                    guard += cost
            else:
                self_[fn] = self_.get(fn, 0) + cost
                if fn in GUARD_FNS:
                    guard += cost

    def name(n):
        if re.fullmatch(r"0x[0-9a-f]+", n):
            return "plt:" + re.sub(r"^__(\w+?)_(avx|evex|sse|erms)\w*$", r"\1", firstcall.get(n, "?"))
        return n
    named = {}
    for n, c in self_.items():
        named[name(n)] = named.get(name(n), 0) + c
    # Per hook: its own instructions, with the inclusive cost of what it calls that is neither a hook nor the
    # guard's counting (a hook it calls is counted as that hook).
    hooks = {}
    for n, c in self_.items():
        if HOOK.match(n):
            hooks[n] = hooks.get(n, 0) + c
    for (a, b), c in edges.items():
        if HOOK.match(a) and not HOOK.match(b) and b not in GUARD_FNS:
            hooks[a] = hooks.get(a, 0) + c
    return total, named, guard, hooks, ncalls


def run_native(exe, rounds):
    p = subprocess.run([exe, str(rounds)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=600)
    return p.returncode, p.stdout


def workload(out):
    m = re.search(r"icount-done rounds=(\d+) events=(\d+) host_events=\d+ member_events=\d+ saves=(\d+) sends=(\d+)",
                  out)
    passed = "RESULT: PASS" in out
    return (tuple(int(x) for x in m.groups()) if m else None), passed


# Every counted run sees the same environment and an executable path of the same length (a link in a
# folder of its own: WORK/x/a, WORK/x/b, ...), so that the process's stack starts at the same offset in
# both builds (argv, the environment and the executable's name are at its top): the C library's memcmp
# and memcpy count instructions by their buffers' alignment (test_off_icount.c pins the rest).
ENV_KEEP = ("VALGRIND_LIB",)
PLANT_WIDTH = 10  # GZP_ICOUNT_PLANT is always set, to this many digits


def count(valgrind, exe, rounds, work, tag, env=None):
    """{'step': {'total', 'self'}, 'around': {...}, 'workload'} of one build: two counted runs, collection
    on inside the step only, then inside the hooks around it only. None if a run failed."""
    res = {}
    links = os.path.join(work, "x")
    os.makedirs(links, exist_ok=True)
    link = os.path.join(links, chr(ord("a") + len(os.listdir(links))))
    os.symlink(exe, link)
    plant = int((env or {}).get("GZP_ICOUNT_PLANT", "0"))
    e = {k: os.environ[k] for k in ENV_KEEP if k in os.environ}
    e.update({"PATH": "/usr/bin:/bin", "LC_ALL": "C", "GZP_ICOUNT_PLANT": "%0*d" % (PLANT_WIDTH, plant)})
    for region, fns in (("step", STEP_FNS), ("around", AROUND_FNS), ("append", APPEND_FNS)):
        name = "%s-%s" % (tag, region)
        outf = os.path.join(work, name + ".callgrind")
        cmd = [valgrind, "--tool=callgrind", "--callgrind-out-file=" + outf, "--collect-atstart=no",
               "--compress-strings=no", "--compress-pos=no"]
        cmd += ["--toggle-collect=" + f for f in fns]
        cmd += [link, "%05d" % rounds]
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=900, env=e)
        with open(os.path.join(work, name + ".log"), "w") as f:
            f.write(p.stdout)
        wl, passed = workload(p.stdout)
        if p.returncode != 0 or not os.path.exists(outf) or not wl or not passed:
            fail("%s: the counted run of %s ran its workload to the end (exit %d; log %s.log)" %
                 (name, os.path.basename(exe), p.returncode, name))
            print("\n".join(p.stdout.splitlines()[-15:]))
            return None
        total, self_, guard, hooks, ncalls = parse(outf)
        if total is None or total != sum(self_.values()) or not total or not all(f in self_ for f in fns[:1]):
            fail("%s: the callgrind output read: totals %s, the functions' sum %d" % (name, total, sum(self_.values())))
            return None
        if res.get("workload", wl) != wl:
            fail("%s: the same workload in both counted runs of one build" % name)
            return None
        res["workload"] = wl
        res[region] = {"total": total, "self": self_, "guard": guard, "product": total - guard, "hooks": hooks,
                       "calls": ncalls}
        res["log"] = p.stdout
    return res


def breakdown(a, b, limit=25):
    """Lines of the functions whose counts differ between counts a and b of one region."""
    names = set(a["self"]) | set(b["self"])
    d = sorted(((a["self"].get(n, 0) - b["self"].get(n, 0), n) for n in names), key=lambda x: (-abs(x[0]), x[1]))
    lines = ["    %+12d  %12d  %12d  %s" % (x, a["self"].get(n, 0), b["self"].get(n, 0), n) for x, n in d if x]
    more = len(lines) - limit
    return (["    %12s  %12s  %12s  %s" % ("difference", "first", "second", "function (self instructions)")] +
            lines[:limit] + (["    ... and %d more" % more] if more > 0 else [])) if lines else ["    (none)"]


def same(a, b):
    return all(a[r]["self"] == b[r]["self"] for r in ("step", "around", "append"))


def group_counts(r, region):
    """{group: (count, units)} of one build's region: the hooks' counts summed per group (GROUPS)."""
    hooks, calls = r[region]["hooks"], r[region]["calls"]
    named = set(h for g in GROUPS if g[1] == region and g[2] for h in g[2])
    out = {}
    for g, reg, members, unit in GROUPS:
        if reg != region:
            continue
        if members:
            c = sum(hooks.get(h, 0) for h in members)
        else:
            c = sum(v for h, v in hooks.items() if h not in named)
        units = calls.get(unit, 0) if unit else r["workload"][1]
        out[g] = (c, units)
    return out


def compiler_key(spec):
    """("gcc", 13) from CMake's "GNU-13.3.0", ("clang", 18) from "Clang-18.1.3"; None if not given."""
    m = re.fullmatch(r"(GNU|Clang|AppleClang)-(\d+)(\.[\d.]*)?", spec or "")
    if not m:
        return None
    return ("gcc" if m.group(1) == "GNU" else "clang", int(m.group(2)))


def gate(off, out, what="OFF", compiler=None):
    """The gate's checks on two builds' counts; returns the number of failures. Prints every figure, the
    per cent and the per-hook counts included, whatever the outcome (L2: CI prints these lines)."""
    bad = 0
    if off["workload"] != out["workload"]:
        fail("the same workload in both builds: %s %s, compiled out %s (rounds, events, saves, sends)" %
             (what, off["workload"], out["workload"]))
        return 1
    steps = out["workload"][1]
    o, c = off["step"]["product"], out["step"]["product"]
    d = o - c
    line = ("instructions per step (B1), %s over compiled out: %+.3f %% (%d against %d over %d steps: %+d in all, "
            "%+.2f a step; the gate: at most +%.0f %%)" % (what, 100.0 * d / c, o, c, steps, d, d / steps, 100 * FLOOR))
    ro, rc = off["step"]["total"], out["step"]["total"]
    print("dg-t6a with the guard's own counting (test builds only, left out above: %d and %d): %+.3f %% (%d against "
          "%d)" % (off["step"]["guard"], out["step"]["guard"], 100.0 * (ro - rc) / rc, ro, rc), flush=True)
    print("dg-t6a " + line, flush=True)
    if o > c * (1 + FLOOR):
        fail(line)
        bad += 1
    else:
        ok(line)
    new = sorted(n for n in off["step"]["self"] if n not in out["step"]["self"])
    line = "nothing runs in %s's steps that compiled out's steps never run" % what
    if new:
        fail(line + ": " + ", ".join(new))
        bad += 1
    else:
        ok(line + " (%d functions)" % len(off["step"]["self"]))
    print("dg-t6a in the step, where %s and compiled out differ (every function whose count differs):" % what)
    print("\n".join(breakdown(off["step"], out["step"])), flush=True)
    for region, title in (("around", "the hooks around the step (before it, submit, carry, timers; the append "
                                     "counted on its own)"),
                          ("append", "the journal append (do_save, B14, with its file calls through the traced "
                                     "table, B18)")):
        o, c = off[region]["product"], out[region]["product"]
        print("dg-t6a %s, %s over compiled out: %+d instructions in all, %+.2f a step (%d against %d)" %
              (title, what, o - c, (o - c) / steps, o, c), flush=True)
        new = sorted(n for n in off[region]["self"] if n not in out[region]["self"])
        line = "nothing runs in %s's %s that compiled out never runs there" % (what, title.split(" (")[0][4:])
        if new:
            fail(line + ": " + ", ".join(new))
            bad += 1
        else:
            ok(line)
        print("dg-t6a %s, where %s and compiled out differ (every function whose count differs):" %
              (title.split(" (")[0], what))
        print("\n".join(breakdown(off[region], out[region])), flush=True)
    # B14: the whole append path, OFF over compiled out, at most 1 % of the append's own instructions.
    o, c = off["append"]["product"], out["append"]["product"]
    saves = out["workload"][2]
    line = ("instructions per journal append (B14, the append with its hooks), %s over compiled out: %+.3f %% (%d "
            "against %d over %d appends: %+.2f an append; the gate: at most +%.0f %%)" %
            (what, 100.0 * (o - c) / c if c else 0.0, o, c, saves, (o - c) / saves if saves else 0.0, 100 * FLOOR))
    print("dg-t6a " + line, flush=True)
    if not c or o > c * (1 + FLOOR):
        fail(line)
        bad += 1
    else:
        ok(line)
    # The per-hook ceilings (D-offm1-2).
    table = CEILINGS.get(compiler) if compiler else None
    print("dg-t6a the hooks around the step, per hook group, %s over compiled out (compiler %s; ceilings %s):" %
          (what, "%s %d" % compiler if compiler else "not given",
           "CEILINGS[%r]" % (compiler,) if table else "none: an unknown compiler"), flush=True)
    print("    %-8s %10s %12s %12s %10s %9s %9s" % ("group", "units", "OFF", "compiled out", "excess", "a unit",
                                                     "ceiling"))
    measured = {}
    for region in ("around", "append"):
        go, gc = group_counts(off, region), group_counts(out, region)
        for g in go:
            (co, units), (cc, _) = go[g], gc[g]
            ex = co - cc
            per = ex / units if units else float(ex)
            measured[g] = per
            ceil = table.get(g) if table else None
            print("    %-8s %10d %12d %12d %+10d %+9.2f %9s" % (g, units, co, cc, ex, per,
                                                             "-" if ceil is None else ceil), flush=True)
            if table is None:
                continue
            line = ("the hooks around the step, group %s: %s over compiled out %+.2f instructions a unit (%+d over "
                    "%d), at most %s" % (g, what, per, ex, units, ceil))
            if ceil is None or per > ceil:
                fail(line + ("" if ceil is not None else ": no ceiling for this group"))
                bad += 1
            else:
                ok(line)
    if table is None:
        fail("the per-hook ceilings are kept per compiler and major version (CEILINGS in diag_off_icount.py, measured "
             "for CI's gcc 13 and clang 18); this build's compiler %s has none: add its row from the figures above "
             "(each rounded up, plus 2) in a pull request of its own (D-offm1-2)" %
             ("%s %d" % compiler if compiler else "(not given: --compiler)"))
        print("dg-t6a measured row: %r: {%s}" % (compiler, ", ".join('"%s": %.2f' % kv for kv in measured.items())))
        bad += 1
    return bad


DELIVER_CALLS = ["gz_node_handle"]
DRIVER_CALLS = ["gzp_exec_step_open", "gz_node_handle", "gzp_exec_step_close"]


def c_body(text, head):
    """The body of the function whose definition starts with `head` (brace-matched), comments blanked and
    the test-build branch of each #ifdef GZP_TEST_BUILD block left out (up to its #else, #elif or #endif;
    an #else or #elif branch is kept, being what the other builds run; nested #if blocks kept whole)."""
    i = text.find(head)
    if i < 0:
        return None
    j = text.find("{", i)
    depth, k = 0, j
    while k < len(text):
        depth += {"{": 1, "}": -1}.get(text[k], 0)
        if depth == 0:
            break
        k += 1
    body = re.sub(r"/\*.*?\*/|//[^\n]*", " ", text[j + 1:k], flags=re.S)
    out, skip = [], 0
    for ln in body.split("\n"):
        t = ln.strip()
        if skip:
            if skip == 1 and (t.startswith("#else") or t.startswith("#elif")):
                skip = 0  # the other builds' branch: read
                continue
            skip += 1 if t.startswith("#if") else -1 if t.startswith("#endif") else 0
            continue
        if t.startswith("#ifdef GZP_TEST_BUILD"):
            skip = 1
            continue
        out.append(ln)
    return "\n".join(out)


def calls_in(body):
    return [m.group(1) for m in re.finditer(r"\b([A-Za-z_]\w*)\s*\(", body)
            if m.group(1) not in ("if", "while", "for", "switch", "return", "sizeof")]


def norm(body):
    return re.sub(r"\s+", "", body or "")


def source_check(executor_text, driver_text, step_text=None):
    """L1 (D-offm1-3), on the sources: deliver() makes the step's hooks through the step sites of
    executor_step.h (one definition each, inlined where called), with nothing between them but gz_node_handle
    and its own bookkeeping, test-build code left out; the driver's counted step makes the same calls; both
    sources take the step sites from that header and neither defines its own; the header's sites make the
    step hooks; the driver's port notes are executor.c's. Returns failure lines."""
    errs = []
    for who, text in (("executor.c", executor_text), ("the counted driver", driver_text)):
        if '#include "executor_step.h"' not in text:
            errs.append("%s takes the step sites from executor_step.h" % who)
        for f in STEP_SITES:
            if re.search(r"\b%s\s*\([^;{)]*\)\s*\{" % f, text):
                errs.append("%s defines no step site of its own (%s)" % (who, f))
    if step_text is not None:
        for f, hook in zip(STEP_SITES, ("gzpd_step_begin", "gzpd_step_end")):
            m = re.search(r"static inline void %s\([^;{]*\)\s*\{" % f, step_text)
            b = c_body(step_text, m.group(0)) if m else None
            if b is None or calls_in(b)[:1] != [hook]:
                errs.append("executor_step.h's %s makes the step hook %s" % (f, hook))
    d = c_body(executor_text, "static void deliver(")
    if d is None:
        return ["executor.c: deliver() not found"]
    k = calls_in(d)
    if k.count("gzp_exec_step_open") != 1 or k.count("gzp_exec_step_close") != 1:
        errs.append("deliver() calls gzp_exec_step_open and gzp_exec_step_close once each (calls: %s)" % ", ".join(k))
    else:
        mid = k[k.index("gzp_exec_step_open") + 1:k.index("gzp_exec_step_close")]
        if mid != DELIVER_CALLS:
            errs.append("deliver() calls nothing but %s between its step sites (test-build code left out): %s" %
                        (", ".join(DELIVER_CALLS), ", ".join(mid) or "(none)"))
    for f in ("gzpd_step_begin", "gzpd_step_end"):
        if f in k:
            errs.append("deliver() makes the step's hooks only through executor.c's step sites, not %s" % f)
    m = re.search(r"gz_status_t gzp_off_icount_step\([^;{]*\)\s*\{", driver_text)
    s = c_body(driver_text, m.group(0)) if m else None
    if s is None or calls_in(s) != DRIVER_CALLS:
        errs.append("the counted step makes exactly deliver()'s calls: %s (it makes: %s)" %
                    (", ".join(DRIVER_CALLS), ", ".join(calls_in(s)) if s is not None else "not found"))
    # The ports' notes: executor.c's port_clock and port_mono keep their counters as the driver's do; its
    # port_random notes the draw as the driver's does.
    for ex_head, dr_head in (("static uint64_t port_clock(void *ctx)", "static inline uint64_t port_clock_seen("),
                             ("static uint64_t port_mono(void *ctx)", "static inline uint64_t port_mono_seen(")):
        eb, db = c_body(executor_text, ex_head), c_body(driver_text, dr_head)
        ei = eb[eb.find("gzpd_exec_t"):] if eb else ""
        di = db[db.find("gzpd_exec_t"):] if db else ""
        if not ei or norm(ei) != norm(di):
            errs.append("the driver's %s keeps the counters as executor.c's %s does" %
                        (dr_head.split()[-1].rstrip("("), ex_head.split()[1] + " " + ex_head.split()[2].split("(")[0]))
    eb = c_body(executor_text, "static void port_random(void *ctx")
    db = c_body(driver_text, "static inline void port_random_seen(")
    pick = lambda b: [norm(x) for x in (b or "").split(";")  # noqa: E731
                      if norm(x).startswith(("gzpd_random(", "if(purpose==GZ_RANDOM_SECRET)"))]
    if not pick(eb) or pick(eb) != pick(db):
        errs.append("the driver's port_random_seen notes a draw as executor.c's port_random does")
    return errs


GOOD_EXECUTOR = """
#include "executor_step.h"
static void port_random(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    gzp_os_random(out, len);
    gzpd_random(gzpd_current, purpose == GZ_RANDOM_SECRET, len); /* B5 */
    if (purpose == GZ_RANDOM_SECRET) GZP_SECRET("random_secret", out, len);
}
static uint64_t port_clock(void *ctx)
{
    uint64_t t = gzp_wall_ms();
    gzpd_exec_t *d = gzpd_current;
    if (d) {
        if (!d->now_calls++) d->now_first = t;
        d->now_last = t;
    }
    return t;
}
static uint64_t port_mono(void *ctx)
{
    uint64_t t = gzp_mono_ms();
    gzpd_exec_t *d = gzpd_current;
    if (d) {
        if (!d->mono_calls++) d->mono_first = t;
        d->mono_last = t;
    }
    return t;
}
static void deliver(gzp_exec_t *ex, const gz_event_t *ev)
{
    gz_action_list_reset(&ex->list);
    gzp_exec_step_open(&ex->dg, ev); /* B1 */
    st = gz_node_handle(ex->node, ev, &ex->list);
    ex->delivered++;
#ifdef GZP_TEST_BUILD
    if (ex->opt->x) {
        gz_action_list_reset(&ex->list);
    }
#endif
    gzp_exec_step_close(&ex->dg, ex->node, st, &ex->list, gate);
    submit(ex);
}
"""
GOOD_STEP = """
static inline void gzp_exec_step_open(gzpd_exec_t *dg, const gz_event_t *ev)
{
    gzpd_step_begin(dg, ev);
}
static inline void gzp_exec_step_close(gzpd_exec_t *dg, gz_node_t *node, gz_status_t st,
                                       const gz_action_list_t *list, int gate)
{
    gzpd_step_end(dg, st, list, gate, (unsigned)(st != GZ_OK ? gz_node_error_area(node) : 0));
}
"""
GOOD_DRIVER = """
#include "executor_step.h"
static inline void port_random_seen(gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    gzpd_random(gzpd_current, purpose == GZ_RANDOM_SECRET, len);
    if (purpose == GZ_RANDOM_SECRET) GZP_SECRET("random_secret", out, len);
    (void)out;
}
static inline uint64_t port_clock_seen(uint64_t t)
{
    gzpd_exec_t *d = gzpd_current;
    if (d) {
        if (!d->now_calls++) d->now_first = t;
        d->now_last = t;
    }
    return t;
}
static inline uint64_t port_mono_seen(uint64_t t)
{
    gzpd_exec_t *d = gzpd_current;
    if (d) {
        if (!d->mono_calls++) d->mono_first = t;
        d->mono_last = t;
    }
    return t;
}
__attribute__((noinline)) gz_status_t gzp_off_icount_step(gzpd_exec_t *dg, gz_node_t *node, const gz_event_t *ev,
                                                          gz_action_list_t *list);
__attribute__((noinline)) gz_status_t gzp_off_icount_step(gzpd_exec_t *dg, gz_node_t *node, const gz_event_t *ev,
                                                          gz_action_list_t *list)
{
    gzp_exec_step_open(dg, ev);
    gz_status_t st = gz_node_handle(node, ev, list);
    gzp_exec_step_close(dg, node, st, list, 0);
    return st;
}
"""


def selftest():
    """The gate's own rules on made-up counts, a made-up callgrind file and made-up sources (no valgrind, no
    program)."""
    bad = 0

    def expect(cond, what):
        nonlocal bad
        print(("ok   " if cond else "FAIL ") + "selftest: " + what, flush=True)
        bad += not cond

    TC = ("testcc", 1)
    CEILINGS[TC] = {"submit": 10, "carry": 10, "confirm": 10, "timer": 10, "other": 0, "summary": 10, "batch": 10,
                    "append": 10}
    STEPS = 1000

    def build(step, around, append=100000, fns_step=("a",), fns_around=("x",), wl=(200, STEPS, 400, 400),
              submit=0):
        def region(total, fns, hooks=None, calls=None):
            return {"total": total + 7, "self": {f: 1 for f in fns}, "guard": 7, "product": total,
                    "hooks": hooks or {}, "calls": calls or {}}
        calls = {"gzpd_submit_begin": 100, "gzpd_carry": 300, "gzpd_confirm": 50, "gzpd_timer": 10}
        return {"step": region(step, fns_step),
                "around": region(around, fns_around, {"gzpd_submit_begin": 500 + submit, "gzpd_carry": 900}, calls),
                "append": region(append, ("j",), {"gzpf_summary_begin": 400, "gzpd_batch": 400, "gzpf_op": 800},
                                 {"gzpf_summary_begin": 400, "gzpd_batch": 400}),
                "workload": wl}

    out = build(100000, 500)
    with open(os.devnull, "w") as null:
        keep, sys.stdout = sys.stdout, null
        try:
            r = [gate(build(101000, 900, 101000), out, compiler=TC),
                 gate(build(101001, 500), out, compiler=TC),
                 gate(build(100000, 500, fns_step=("a", "h")), out, compiler=TC),
                 gate(build(100000, 500, fns_around=("x", "emit")), out, compiler=TC),
                 gate(build(100000, 500, 101001), out, compiler=TC),
                 gate(build(100000, 500, submit=1001), out, compiler=TC),
                 gate(build(100000, 500, submit=1000), out, compiler=TC),
                 gate(build(100000, 500), out, compiler=("testcc", 2)),
                 gate(build(100000, 500, wl=(200, 1001, 400, 400)), out, compiler=TC)]
        finally:
            sys.stdout = keep
    del CEILINGS[TC]
    expect(r[0] == 0, "OFF exactly 1 % over compiled out, step and append, passes (the around total is printed only)")
    expect(r[1] == 1, "one instruction more than 1 % of the step fails")
    expect(r[2] == 1, "a function in OFF's steps that compiled out's never run fails")
    expect(r[3] == 1, "around the step, any function compiled out never runs there fails (emit included)")
    expect(r[4] == 1, "one instruction more than 1 % of the append fails (B14)")
    expect(r[5] == 1, "a hook group over its ceiling by one instruction in all fails (submit: 10.01 a submit)")
    expect(r[6] == 0, "a hook group exactly at its ceiling passes")
    expect(r[7] == 1, "a compiler with no ceilings fails")
    expect(r[8] == 1, "a different workload fails")
    path = os.path.join(os.environ.get("TMPDIR", "/tmp"), "diag_off_icount_selftest.%d" % os.getpid())
    with open(path, "w") as f:
        f.write("version: 1\nevents: Ir\nfl=x.c\nfn=gzp_test_scope_exit\n0 5\ncfn=memcmp\ncalls=1 0\n0 3\n"
                "fn=0x0000000004070600\n0 2\ncfn=__memcmp_avx2_movbe\ncalls=4 0\n0 9\nfn=__memcmp_avx2_movbe\n0 12\n"
                "fn=memcmp\n0 3\nfn=step\n0 40\n+1 6\ncfn=gzp_test_scope_exit\ncalls=1 0\n0 8\n"
                "fn=gzpd_carry\n0 5\ncfn=memset\ncalls=2 0\n0 9\ncfn=gzp_test_scope_exit\ncalls=2 0\n0 0\n"
                "cfn=gzpd_us\ncalls=2 0\n0 0\nfn=memset\n0 9\ntotals: 82\n")
    total, self_, guard, hooks, ncalls = parse(path)
    os.unlink(path)
    expect(total == 82 and sum(self_.values()) == 82, "the parser's self costs add up to the totals (calls are not "
           "the caller's own: %s)" % sorted(self_.items()))
    expect(self_.get("step") == 46 and guard == 8, "a function's self cost is its own lines; the guard's own counting "
           "is its self cost with what it calls (%s, %d)" % (self_.get("step"), guard))
    expect(self_.get("plt:memcmp") == 2, "a function callgrind cannot name is named after its one callee: plt:memcmp")
    expect(hooks.get("gzpd_carry") == 14 and ncalls.get("gzpd_us") == 2 and ncalls.get("memset") == 2,
           "a hook's count is its own with what it calls that is neither a hook nor the guard (%s, calls %s)" %
           (hooks, ncalls))
    expect(source_check(GOOD_EXECUTOR, GOOD_DRIVER, GOOD_STEP) == [], "L1: deliver() and the counted step agree "
           "(%s)" % source_check(GOOD_EXECUTOR, GOOD_DRIVER, GOOD_STEP))
    planted = [
        ("deliver() with a trace call between its step sites",
         GOOD_EXECUTOR.replace("    ex->delivered++;\n",
                               "    ex->delivered++;\n    gzpd_random(gzpd_current, 0, 1);\n"),
         GOOD_DRIVER),
        ("deliver() making the step hook itself", GOOD_EXECUTOR.replace("gzp_exec_step_open(&ex->dg, ev);",
                                                                       "gzpd_step_begin(&ex->dg, ev);"), GOOD_DRIVER),
        ("the counted step without executor.c's closing site", GOOD_EXECUTOR,
         GOOD_DRIVER.replace("gzp_exec_step_close(dg, node, st, list, 0);", "gzpd_step_end(dg, st, list, 0, 0);")),
        ("the driver's clock note drifted", GOOD_EXECUTOR,
         GOOD_DRIVER.replace("if (!d->now_calls++) d->now_first = t;", "d->now_calls++;")),
        ("deliver() with a trace call in the #else of a test-build block",
         GOOD_EXECUTOR.replace("        gz_action_list_reset(&ex->list);\n    }\n#endif\n",
                               "        gz_action_list_reset(&ex->list);\n    }\n#else\n    gzpd_random(gzpd_current, 0, 1);\n"
                               "#endif\n"),
         GOOD_DRIVER),
        ("executor.c's random note drifted",
         GOOD_EXECUTOR.replace("purpose == GZ_RANDOM_SECRET, len); /* B5 */", "1, len);"), GOOD_DRIVER),
    ]
    planted += [
        ("the driver with a step site of its own", GOOD_EXECUTOR,
         GOOD_DRIVER + "\nstatic inline void gzp_exec_step_open(gzpd_exec_t *dg, const gz_event_t *ev)\n{\n}\n"),
        ("executor.c not taking the step sites from executor_step.h",
         GOOD_EXECUTOR.replace('#include "executor_step.h"\n', ""), GOOD_DRIVER),
    ]
    for what, ex, dr in planted:
        e = source_check(ex, dr, GOOD_STEP)
        expect(len(e) >= 1, "L1 fails on %s (%s)" % (what, "; ".join(e)))
    e = source_check(GOOD_EXECUTOR, GOOD_DRIVER, GOOD_STEP.replace("gzpd_step_end(dg", "gzpd_step_end_on(dg"))
    expect(len(e) >= 1, "L1 fails on executor_step.h's closing site not making the step hook (%s)" % "; ".join(e))
    print("RESULT: %s" % ("FAIL" if bad else "PASS"))
    return 1 if bad else 0


def main():
    args = sys.argv[1:]
    if args == ["--selftest"]:
        return selftest()
    opt = {}
    pos = []
    for a in args:
        if a.startswith("--") and "=" in a:
            k, v = a[2:].split("=", 1)
            opt[k] = v
        else:
            pos.append(a)
    mode = opt.get("count")
    if mode is None or not (mode == "required" or mode.startswith("skip:")) or len(pos) != 3:
        print(__doc__)
        return 2
    off_exe, out_exe, work = (os.path.abspath(x) for x in pos)
    rounds = int(opt.get("rounds", "200"))
    control = opt.get("control")
    cexe = os.path.abspath(opt["control-exe"]) if "control-exe" in opt else None
    if control and (control not in ("cost", "helper", "begin", "pad", "submit") or not cexe):
        print(__doc__)
        return 2
    compiler = compiler_key(opt.get("compiler"))
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    bad = 0
    print("dg-t6a instruction count: %s against %s, %d rounds of the ping workload, count %s, compiler %s" %
          (os.path.basename(off_exe), os.path.basename(out_exe), rounds, mode, opt.get("compiler", "not given")),
          flush=True)
    if "source" in opt and not control:
        # L1 (D-offm1-3): the counted step is deliver()'s, read from the sources (also under a sanitizer).
        root = opt["source"]
        with open(os.path.join(root, "program", "executor.c")) as f:
            ex_text = f.read()
        with open(os.path.join(root, "tests", "program", "test_off_icount.c")) as f:
            dr_text = f.read()
        with open(os.path.join(root, "program", "executor_step.h")) as f:
            st_text = f.read()
        errs = source_check(ex_text, dr_text, st_text)
        for e in errs:
            fail("L1 " + e)
        if not errs:
            ok("L1 the counted step is deliver()'s: executor.c's step sites around gz_node_handle, nothing else of "
               "the trace between them, the ports' notes the same")
        bad += len(errs)
    if mode.startswith("skip:"):
        res = {}
        for tag, exe in (("off", off_exe), ("out", out_exe)):
            rc, text = run_native(exe, rounds)
            res[tag] = workload(text)
            if rc != 0 or not res[tag][0] or not res[tag][1]:
                fail("%s: the workload ran to the end and checked itself (exit %d)" % (tag, rc))
                print("\n".join(text.splitlines()[-15:]))
                bad += 1
        if not bad and res["off"][0] != res["out"][0]:
            fail("the same workload in both builds: OFF %s, compiled out %s" % (res["off"][0], res["out"][0]))
            bad += 1
        if not bad:
            ok("the workload ran to the end in both builds, the same (%s: rounds, events, saves, sends)" %
               (res["off"][0],))
        print("dg-t6a instruction count skipped (%s): the workload ran natively in both builds" % mode[5:], flush=True)
        print("RESULT: %s" % ("FAIL" if bad else "PASS"))
        return 1 if bad else 0
    valgrind = opt.get("valgrind") or shutil.which("valgrind")
    if not valgrind or not os.path.exists(valgrind):
        fail("valgrind found: the instruction count is the merge gate and needs it (install valgrind; CI's "
             ".github/actions/gz-build/configs.sh lists it for every unsanitized build)")
        print("RESULT: FAIL")
        return 1
    out = count(valgrind, out_exe, rounds, work, "out")
    if not out:
        print("RESULT: FAIL")
        return 1
    T = lambda r: r["step"]["product"] + r["around"]["product"]  # noqa: E731
    if control == "cost":
        # Calibrate on the control's own program: the loop's cost per iteration from its runs with 0 and 64
        # iterations, then plant 1.5 % of a compiled-out step (one loop a step).
        base = count(valgrind, cexe, rounds, work, "probe0", {"GZP_ICOUNT_PLANT": "0"})
        probe = count(valgrind, cexe, rounds, work, "probe", {"GZP_ICOUNT_PLANT": "64"})
        if not base or not probe:
            print("RESULT: FAIL")
            return 1
        added = T(probe) - T(base)
        if added <= 0:
            fail("the control's planted loop costs instructions on the counted path (%d for 64 iterations)" % added)
            print("RESULT: FAIL")
            return 1
        per_iter = added / 64.0
        iters = max(1, int(round(PLANT_PCT / 100.0 * out["step"]["product"] / per_iter)))
        print("dg-t6a control %s: %.1f instructions per planted iteration in a run (one loop a step), %d iterations "
              "planted: about %.1f %% of a compiled-out step's instructions, in all" %
              (control, per_iter, iters, PLANT_PCT), flush=True)
        off = count(valgrind, cexe, rounds, work, "control", {"GZP_ICOUNT_PLANT": str(iters)})
        if not off:
            print("RESULT: FAIL")
            return 1
        bad += gate(off, out, "the control (%s)" % control, compiler)
    elif control in ("helper", "submit"):
        off = count(valgrind, cexe, rounds, work, "control")
        if not off:
            print("RESULT: FAIL")
            return 1
        bad += gate(off, out, "the control (%s)" % control, compiler)
    elif control in ("pad", "begin"):
        # pad: the OFF build with 1040 bytes of code linked first; begin: a loop of 1.5 % of a step at
        # gzd_begin's entry (a link-time wrapper): with the mode off no hook counted here reaches gzd_begin
        # (D-offm1-1), so both count exactly as the OFF build does, function by function.
        a = count(valgrind, off_exe, rounds, work, "off")
        b = count(valgrind, cexe, rounds, work, control, {"GZP_ICOUNT_PLANT": "20000"} if control == "begin" else None)
        if not a or not b:
            print("RESULT: FAIL")
            return 1
        what = ("the OFF build at another code placement (1040 bytes of code linked first)" if control == "pad" else
                "the OFF build with a loop at gzd_begin's entry (never reached with the mode off)")
        line = ("%s counts exactly the same, function by function: step %d and %d, around %d and %d, append %d and %d" %
                (what, a["step"]["total"], b["step"]["total"], a["around"]["total"], b["around"]["total"],
                 a["append"]["total"], b["append"]["total"]))
        if control == "begin":
            # Not vacuous: the wrapper is linked for the library's own calls and its loop is planted.
            m = re.search(r"gzd_begin's wrapper ran (\d+) times in the workload, then (\d+) for a boundary hook, its "
                          r"loop (\d+) iterations", b.get("log", ""))
            live = ("the control's gzd_begin wrapper is live: %s" %
                    (("%s calls in the workload, %s for a boundary hook, %s iterations" % m.groups()) if m else
                     "no line from it"))
            if m and int(m.group(2)) >= 1 and int(m.group(3)) == 20000:
                ok(live)
            else:
                fail(live)
                bad += 1
        if same(a, b):
            ok(line)
        else:
            fail(line)
            print("\n".join(breakdown(b["step"], a["step"]) + breakdown(b["around"], a["around"]) +
                            breakdown(b["append"], a["append"])))
            bad += 1
    else:
        again = count(valgrind, out_exe, rounds, work, "out2")
        off = count(valgrind, off_exe, rounds, work, "off")
        if not again or not off:
            print("RESULT: FAIL")
            return 1
        line = ("exact: the compiled-out build counted twice, the same function by function (step %d and %d, around "
                "%d and %d, append %d and %d)" % (out["step"]["total"], again["step"]["total"], out["around"]["total"],
                                                  again["around"]["total"], out["append"]["total"],
                                                  again["append"]["total"]))
        if same(again, out):
            ok(line)
        else:
            fail(line)
            print("\n".join(breakdown(again["step"], out["step"]) + breakdown(again["around"], out["around"]) +
                            breakdown(again["append"], out["append"])))
            bad += 1
        bad += gate(off, out, "OFF", compiler)
    print("RESULT: %s" % ("FAIL" if bad else "PASS"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
