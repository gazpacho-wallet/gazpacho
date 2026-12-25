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

FLOOR = 0.01  # the excess the gate allows: 1 %
STEP_FNS = ("gzp_off_icount_step",)
AROUND_FNS = ("gzp_off_icount_before", "gzp_off_icount_after")
# The guard's own counting (program/test_work.c: the scope every hook opens in a test build): test builds
# only, compiled into each test library separately (with and without GZP_DIAG_OUT), so not the same code in
# the two builds; left out of the gate's totals with what it calls, and printed (D-offreg-7).
GUARD_FNS = ("gzp_test_scope_enter", "gzp_test_scope_exit", "gzp_test_inner_begin", "gzp_test_inner_end")
COUNTED = STEP_FNS + AROUND_FNS
PLANT_PCT = 1.5  # the cost and begin controls' planted cost, per cent of a step
# What the hooks around a step call with the mode off on main, that compiled out never runs (D-offreg-6):
# gzpf_summary_end's emit of the empty file summary, gzd_begin from the runner and journal hooks (which test
# the mode there), and the C library's memset (gzpf_summary_begin clears its summary, about 7.5 KB, at every
# journal append; the name is the C library's variant for the machine: __memset_avx2_unaligned_erms, ...).
AROUND_KNOWN = ("emit", "gzd_begin", "memset")


def around_known(name):
    return name in AROUND_KNOWN or (name.startswith("__memset_") and name.count(" ") == 0)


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
    for line in open(path):
        line = line.rstrip("\n")
        if line.startswith("fn="):
            fn, call = line[3:], False
        elif line.startswith("cfn="):
            cfn = line[4:]
            firstcall.setdefault(fn, cfn)
        elif line.startswith("calls="):
            call = True
        elif line.startswith("totals:") or line.startswith("summary:"):
            total = int(line.split()[1])
        elif line and (line[0].isdigit() or line[0] in "+-*"):
            parts = line.split()
            if len(parts) < 2 or fn is None:
                continue
            cost = int(parts[1])
            if call:
                call = False
                if fn in GUARD_FNS and cfn not in GUARD_FNS:
                    guard += cost
            else:
                self_[fn] = self_.get(fn, 0) + cost
                if fn in GUARD_FNS:
                    guard += cost
    named = {}
    for n, c in self_.items():
        if re.fullmatch(r"0x[0-9a-f]+", n):
            n = "plt:" + re.sub(r"^__(\w+?)_(avx|evex|sse|erms)\w*$", r"\1", firstcall.get(n, "?"))
        named[n] = named.get(n, 0) + c
    return total, named, guard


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
    for region, fns in (("step", STEP_FNS), ("around", AROUND_FNS)):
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
        total, self_, guard = parse(outf)
        if total is None or total != sum(self_.values()) or not total or not all(f in self_ for f in fns[:1]):
            fail("%s: the callgrind output read: totals %s, the functions' sum %d" % (name, total, sum(self_.values())))
            return None
        if res.get("workload", wl) != wl:
            fail("%s: the same workload in both counted runs of one build" % name)
            return None
        res["workload"] = wl
        res[region] = {"total": total, "self": self_, "guard": guard, "product": total - guard}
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
    return a["step"]["self"] == b["step"]["self"] and a["around"]["self"] == b["around"]["self"]


def gate(off, out, what="OFF"):
    """The gate's checks 1 to 3 on two builds' counts; returns the number of failures."""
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
    o, c = off["around"]["total"], out["around"]["total"]
    print("dg-t6a around the step (the executor's hooks before a step and around carrying out its actions), %s over "
          "compiled out: %+d instructions in all, %+.2f a step (%d against %d; reported, not held to the 1 %%: "
          "D-offreg-6)" % (what, o - c, (o - c) / steps, o, c), flush=True)
    new = sorted(n for n in off["around"]["self"] if n not in out["around"]["self"] and not around_known(n))
    line = ("nothing runs in %s's hooks around the step that compiled out never runs there, but what they call with "
            "the mode off today (%s: D-offreg-6)" % (what, ", ".join(AROUND_KNOWN[:2]) + " and memset"))
    if new:
        fail(line + ": " + ", ".join(new))
        bad += 1
    else:
        ok(line)
    print("dg-t6a around the step, where %s and compiled out differ (every function whose count differs):" % what)
    print("\n".join(breakdown(off["around"], out["around"])), flush=True)
    return bad


def selftest():
    """The gate's own rules on made-up counts and a made-up callgrind file (no valgrind, no program)."""
    bad = 0

    def expect(cond, what):
        nonlocal bad
        print(("ok   " if cond else "FAIL ") + "selftest: " + what, flush=True)
        bad += not cond

    def build(step, around, fns_step=("a",), fns_around=("emit",), wl=(200, 1000, 400, 400)):
        def region(total, fns):
            return {"total": total + 7, "self": {f: 1 for f in fns}, "guard": 7, "product": total}
        return {"step": region(step, fns_step), "around": region(around, fns_around), "workload": wl}

    out = build(100000, 500)
    with open(os.devnull, "w") as null:
        keep, sys.stdout = sys.stdout, null
        try:
            r = [gate(build(101000, 900), out), gate(build(101001, 500), out), gate(build(100000, 500, ("a", "h")), out),
                 gate(build(100000, 500, fns_around=("emit", "gzd_begin", "__memset_avx2_unaligned_erms")), out),
                 gate(build(100000, 500, fns_around=("emit", "w")), out),
                 gate(build(100000, 500, wl=(200, 1001, 400, 400)), out)]
        finally:
            sys.stdout = keep
    expect(r[0] == 0, "OFF exactly 1 % over compiled out passes (the around count is not held to it)")
    expect(r[1] == 1, "one instruction more than 1 % fails")
    expect(r[2] == 1, "a function in OFF's steps that compiled out's never run fails")
    expect(r[3] == 0, "around the step, emit, gzd_begin and the C library's memset are known")
    expect(r[4] == 1, "around the step, any other new function fails")
    expect(r[5] == 1, "a different workload fails")
    path = os.path.join(os.environ.get("TMPDIR", "/tmp"), "diag_off_icount_selftest.%d" % os.getpid())
    with open(path, "w") as f:
        f.write("version: 1\nevents: Ir\nfl=x.c\nfn=gzp_test_scope_exit\n0 5\ncfn=memcmp\ncalls=1 0\n0 3\n"
                "fn=0x0000000004070600\n0 2\ncfn=__memcmp_avx2_movbe\ncalls=4 0\n0 9\nfn=__memcmp_avx2_movbe\n0 12\n"
                "fn=memcmp\n0 3\nfn=step\n0 40\n+1 6\ncfn=gzp_test_scope_exit\ncalls=1 0\n0 8\ntotals: 68\n")
    total, self_, guard = parse(path)
    os.unlink(path)
    expect(total == 68 and sum(self_.values()) == 68, "the parser's self costs add up to the totals (calls are not "
           "the caller's own: %s)" % sorted(self_.items()))
    expect(self_.get("step") == 46 and guard == 8, "a function's self cost is its own lines; the guard's own counting "
           "is its self cost with what it calls (%s, %d)" % (self_.get("step"), guard))
    expect(self_.get("plt:memcmp") == 2, "a function callgrind cannot name is named after its one callee: plt:memcmp")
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
    if control and (control not in ("cost", "helper", "begin", "pad") or not cexe):
        print(__doc__)
        return 2
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    bad = 0
    print("dg-t6a instruction count: %s against %s, %d rounds of the ping workload, count %s" %
          (os.path.basename(off_exe), os.path.basename(out_exe), rounds, mode), flush=True)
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
    if control in ("cost", "begin"):
        # Calibrate: the loop's cost per iteration from one run with 64 iterations, then plant 1.5 % of a
        # compiled-out step (cost: one loop a step; begin: one loop per gzd_begin call, so 1.5 % of a step
        # over each gzd_begin call of the run).
        base = count(valgrind, off_exe, rounds, work, "off")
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
        print("dg-t6a control %s: %.1f instructions per planted iteration in a run (%s), %d iterations planted: about "
              "%.1f %% of a compiled-out step's instructions, in all" %
              (control, per_iter, "one loop a step" if control == "cost" else "one loop per gzd_begin call", iters,
               PLANT_PCT), flush=True)
        off = count(valgrind, cexe, rounds, work, "control", {"GZP_ICOUNT_PLANT": str(iters)})
        if not off:
            print("RESULT: FAIL")
            return 1
        bad += gate(off, out, "the control (%s)" % control)
    elif control == "helper":
        off = count(valgrind, cexe, rounds, work, "control")
        if not off:
            print("RESULT: FAIL")
            return 1
        bad += gate(off, out, "the control (helper)")
    elif control == "pad":
        a = count(valgrind, off_exe, rounds, work, "off")
        b = count(valgrind, cexe, rounds, work, "pad")
        if not a or not b:
            print("RESULT: FAIL")
            return 1
        line = ("the OFF build at another code placement (1040 bytes of code linked first) counts exactly the same, "
                "function by function: step %d and %d, around %d and %d" %
                (a["step"]["total"], b["step"]["total"], a["around"]["total"], b["around"]["total"]))
        if same(a, b):
            ok(line)
        else:
            fail(line)
            print("\n".join(breakdown(b["step"], a["step"]) + breakdown(b["around"], a["around"])))
            bad += 1
    else:
        again = count(valgrind, out_exe, rounds, work, "out2")
        off = count(valgrind, off_exe, rounds, work, "off")
        if not again or not off:
            print("RESULT: FAIL")
            return 1
        line = ("exact: the compiled-out build counted twice, the same function by function (step %d and %d, around "
                "%d and %d)" % (out["step"]["total"], again["step"]["total"], out["around"]["total"],
                                again["around"]["total"]))
        if same(again, out):
            ok(line)
        else:
            fail(line)
            print("\n".join(breakdown(again["step"], out["step"]) + breakdown(again["around"], out["around"])))
            bad += 1
        bad += gate(off, out)
    print("RESULT: %s" % ("FAIL" if bad else "PASS"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
