#!/usr/bin/env python3
"""Mutation run for the exit engine (core/exit), as the CTest test exit_mutants.

Each line of tests/exit/exit_mutants.txt is a deliberate small fault:

    NAME ## FILE ## OLD ## NEW [## N]

OLD must occur exactly once in FILE (a path under core/exit), or N says which
occurrence (1-based). Each mutant is applied to a scratch copy (never to the
source tree), the engine alone is compiled with the C compiler, and linked
with the test's object and the libraries the build already made (named in
the configuration file CMake writes); then test_exit_engine runs. A mutant of
exit_force.c (the host's forcing scheduler, piece H2) is linked with
test_exit_force's object instead (cfg key force_obj), and that test runs;
a mutant of exit_cycle.c (the host's dated climb, B0-14) runs
test_exit_cycle (cfg key cycle_obj), test_exit_hostpath (cfg key
hostpath_obj) and test_exit_engine, and is killed if any fails; a mutant of
exit_hostpath.c (the host's path) runs test_exit_hostpath; a mutant of
exit_solo.c (the solo tree's payout procedure, solo-4) runs test_exit_solo
(cfg key solo_obj); a mutant of exit_request.c (the member's close request,
S3-3) runs test_exit_request (cfg key request_obj); a mutant of exit_drain.c
(the drained state and the watch duty, S3-5) runs test_exit_drain (cfg key
drain_obj); a mutant of exit_sweep.c (the member's sweeps after leaving
alone) runs test_exit_sweep (cfg key sweep_obj). A mutant the
test does not notice is a survivor; one that does not compile tests nothing
and is reported apart. Every survivor must be triaged in
tests/exit/exit_mutants.txt (a "# survivor: NAME why" note) or killed by a test.

usage: tools/mutate-exit.py --cfg FILE [-j N] [--only SRC | --except SRC] [NAME...]

--only SRC runs only the mutants of the source file SRC (for example
exit_sweep.c), --except SRC every other one: the CTest tests exit_mutants
(--except exit_sweep.c) and exit_sweep_mutants (--only exit_sweep.c) split the
one list between them, so that together they run every mutant exactly once
and neither nears its time limit (fix round 1 of #410: exit_mutants was at
922 s of its 1,200 s on the clang plain runner).
Exits 1 if any mutant survived without a triage note, or did not compile.
Standard library only.
"""
import concurrent.futures
import os
import shutil
import subprocess
import sys
import tempfile
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXIT = os.path.join(ROOT, "core", "exit")
LIST = os.path.join(ROOT, "tests", "exit", "exit_mutants.txt")
INC = ["-I" + os.path.join(ROOT, p) for p in ("core/gazpacho/include", "core/tree/include")]
NL = chr(92) + "n"


def load():
    out, triaged = [], set()
    for where, line in mutant_lists.lines(LIST, encoding=None):
        line = line.rstrip("\n")
        if line.startswith("# survivor:"):
            triaged.add(line.split()[2])
            continue
        if not line or line.startswith("#"):
            continue
        part = line.split(" ## ")
        if len(part) not in (4, 5):
            sys.exit("%s: expected NAME ## FILE ## OLD ## NEW [## N]" % where)
        name, path, old, new = part[:4]
        out.append((name, path, old.replace(NL, "\n"), new.replace(NL, "\n"), int(part[4]) if len(part) == 5 else 0))
    return out, triaged


def config(path):
    cfg = {}
    with open(path) as f:
        for line in f:
            line = line.strip()
            if "=" in line:
                k, v = line.split("=", 1)
                cfg[k] = [x for x in v.split(";") if x]
    for k in ("cc", "obj", "lib", "force_obj", "cycle_obj", "hostpath_obj", "solo_obj", "request_obj", "drain_obj",
              "sweep_obj"):
        if not cfg.get(k):
            sys.exit("%s: no %s" % (path, k))
    return cfg


def run_one(m, cfg):
    name, path, old, new, which = m
    work = tempfile.mkdtemp(prefix="gz-mute-")
    try:
        src = os.path.join(work, "exit")
        shutil.copytree(EXIT, src)
        target = os.path.join(src, path)
        text = open(target).read()
        count = text.count(old)
        if which == 0 and count != 1:
            return name, "bad-list (%d matches)" % count
        if which and count < which:
            return name, "bad-list (%d matches)" % count
        pos = -1
        for _ in range(which or 1):
            pos = text.index(old, pos + 1)
        open(target, "w").write(text[:pos] + new + text[pos + len(old):])
        units = (["exit_force"] if path == "exit_force.c" else
                 ["exit_cycle", "exit_hostpath", "exit_engine"] if path == "exit_cycle.c" else
                 ["exit_hostpath"] if path == "exit_hostpath.c" else
                 ["exit_solo"] if path == "exit_solo.c" else
                 ["exit_request"] if path == "exit_request.c" else
                 ["exit_drain"] if path == "exit_drain.c" else
                 ["exit_sweep"] if path == "exit_sweep.c" else ["exit_engine"])
        test_objs = {"exit_force": cfg["force_obj"], "exit_cycle": cfg["cycle_obj"],
                     "exit_hostpath": cfg["hostpath_obj"], "exit_solo": cfg["solo_obj"], "exit_request": cfg["request_obj"],
                     "exit_drain": cfg["drain_obj"], "exit_sweep": cfg["sweep_obj"],
                     "exit_engine": cfg["obj"]}
        cc = cfg["cc"][0]
        flags = cfg.get("flags", [])
        objs = []
        # every source of the exit core (the engine, the bundle (W3) and the forcing
        # scheduler (H2)), the mutated one among them; the test of the mutated unit
        for c in sorted(f for f in os.listdir(src) if f.endswith(".c")):
            obj = os.path.join(work, c[:-2] + ".o")
            r = subprocess.run([cc] + flags + ["-std=c11", "-O1", "-w", "-c", "-o", obj, "-I" + os.path.join(src, "include")] +
                               INC + [os.path.join(src, c)], capture_output=True)
            if r.returncode != 0:
                return name, "no-compile"
            objs.append(obj)
        for unit in units:
            exe = os.path.join(work, "test_" + unit)
            r = subprocess.run([cc] + flags + ["-o", exe] + objs + test_objs[unit] + ["-Wl,--start-group"] + cfg["lib"] +
                               ["-Wl,--end-group", "-lpthread", "-ldl", "-lm"], capture_output=True)
            if r.returncode != 0:
                return name, "no-link: " + r.stderr.decode(errors="replace")[-300:]
            try:
                r = subprocess.run([exe], capture_output=True, timeout=300)
            except subprocess.TimeoutExpired:
                return name, "killed (timeout)"
            if r.returncode != 0:
                return name, "killed"
        return name, "SURVIVED"
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    args = sys.argv[1:]
    jobs, cfg_path, only, other = 4, None, None, None
    while args[:1] in (["-j"], ["--cfg"], ["--only"], ["--except"]):
        if len(args) < 2:
            sys.exit(__doc__)
        if args[0] == "-j":
            jobs = int(args[1])
        elif args[0] == "--only":
            only = args[1]
        elif args[0] == "--except":
            other = args[1]
        else:
            cfg_path = args[1]
        args = args[2:]
    if not cfg_path or (only and other):
        sys.exit(__doc__)
    cfg = config(cfg_path)
    mutants, triaged = load()
    if only or other:
        if (only or other) not in set(m[1] for m in mutants):
            sys.exit("%s: no mutant of %s in the list" % (cfg_path, only or other))
        mutants = [m for m in mutants if m[1] == only] if only else [m for m in mutants if m[1] != other]
    if args:
        mutants = [m for m in mutants if m[0] in args]
    bad = 0
    counts = {}
    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        for name, res in ex.map(lambda m: run_one(m, cfg), mutants):
            kind = res.split()[0].rstrip(":")
            if kind == "SURVIVED" and name in triaged:
                res, kind = "survived (triaged)", "triaged"
            counts[kind] = counts.get(kind, 0) + 1
            print("%-40s %s" % (name, res), flush=True)
            if kind in ("SURVIVED", "no-compile", "no-link", "bad-list"):
                bad += 1
    print("mutants: %d; %s" % (len(mutants), ", ".join("%s %d" % kv for kv in sorted(counts.items()))))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
