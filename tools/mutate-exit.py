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
alone) runs test_exit_sweep (cfg key sweep_obj). A mutant of exit_engine.c runs test_exit_solo_walk (the solo tree's
end-date walk and leaving before it, solo-4; cfg key solo_walk_obj; about two
seconds), then
test_exit_engine, and is killed if either fails; one of exit_bundle.c runs
test_exit_solo_bundle (solo-4 part 2b; cfg key solo_bundle_obj), then
test_exit_engine. A mutant the
test does not notice is a survivor; one that does not compile tests nothing
and is reported apart. Every survivor must be triaged in
tests/exit/exit_mutants.txt (a "# survivor: NAME why" note) or killed by a test.

usage: tools/mutate-exit.py --cfg FILE [-j N] [--part K/N] [NAME...]
       tools/mutate-exit.py --list [--part K/N]
Exits 1 if any mutant survived without a triage note, or did not compile.

--part K/N (K from 1 to N) runs only the mutants of part K: those whose name's
SHA-256, its first 8 hex digits read as a number, is K - 1 modulo N. The rule
reads only the name, so a mutant stays in its part when others are added,
removed or reordered, and the N parts hold every mutant exactly once. CTest
registers the list as N tests, exit_mutants_1 to exit_mutants_N
(core/exit/CMakeLists.txt), which run side by side: in one piece,
exit_mutants took up to 922 s of its 1,200 s limit and then timed out at it
(clang plain, the merge-queue and pull-request runs to 2026-12-24). The nightly
deep checks (tools/deep-checks.py, "exit") name their shard's mutants instead.
--list prints the names of the selected mutants, one per line, and runs
nothing (no --cfg needed). Standard library only.
"""
import concurrent.futures
import hashlib
import os
import re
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


def part_of(name, n):
    """The part (1 to n) of mutant `name`: the first 8 hex digits of its name's SHA-256, modulo n, plus 1."""
    return int(hashlib.sha256(name.encode("utf-8")).hexdigest()[:8], 16) % n + 1


def parse_part(text):
    """(K, N) of "K/N", 1 <= K <= N; exits with a message otherwise."""
    m = re.fullmatch(r"([0-9]+)/([0-9]+)", text or "")
    if not m or not 1 <= int(m.group(1)) <= int(m.group(2)):
        sys.exit("mutate-exit: --part wants K/N with 1 <= K <= N, not %r" % text)
    return int(m.group(1)), int(m.group(2))


def config(path):
    cfg = {}
    with open(path) as f:
        for line in f:
            line = line.strip()
            if "=" in line:
                k, v = line.split("=", 1)
                cfg[k] = [x for x in v.split(";") if x]
    for k in ("cc", "obj", "lib", "force_obj", "cycle_obj", "hostpath_obj", "solo_obj", "request_obj", "drain_obj",
              "solo_walk_obj", "solo_bundle_obj", "hostrec_obj", "tdl_obj", "sweep_obj"):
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
                 ["exit_solo_bundle", "exit_engine"] if path == "exit_bundle.c" else
                 ["exit_hostrec"] if path == "exit_hostrec.c" else
                 ["exit_tdl"] if path == "exit_tdl.c" else
                 ["exit_sweep"] if path == "exit_sweep.c" else ["exit_solo_walk", "exit_engine"])
        test_objs = {"exit_force": cfg["force_obj"], "exit_cycle": cfg["cycle_obj"],
                     "exit_hostpath": cfg["hostpath_obj"], "exit_solo": cfg["solo_obj"], "exit_request": cfg["request_obj"],
                     "exit_drain": cfg["drain_obj"], "exit_solo_walk": cfg["solo_walk_obj"],
                     "exit_solo_bundle": cfg["solo_bundle_obj"],
                     "exit_hostrec": cfg["hostrec_obj"], "exit_tdl": cfg["tdl_obj"],
                     "exit_sweep": cfg["sweep_obj"],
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
    jobs, cfg_path, part, listing = 4, None, None, False
    while args[:1] in (["-j"], ["--cfg"], ["--part"], ["--list"]):
        if args[0] == "--list":
            listing, args = True, args[1:]
            continue
        if len(args) < 2:
            sys.exit(__doc__)
        if args[0] == "-j":
            jobs = int(args[1])
        elif args[0] == "--part":
            part = parse_part(args[1])
        else:
            cfg_path = args[1]
        args = args[2:]
    if not cfg_path and not listing:
        sys.exit(__doc__)
    mutants, triaged = load()
    names = [m[0] for m in mutants]
    if len(set(names)) != len(names):
        sys.exit("mutate-exit: a mutant name is listed twice: %s" % ", ".join(
            sorted({x for x in names if names.count(x) > 1})))
    if args:
        mutants = [m for m in mutants if m[0] in args]
    if part:
        mutants = [m for m in mutants if part_of(m[0], part[1]) == part[0]]
        if not listing:
            print("part %d of %d: %d mutants" % (part[0], part[1], len(mutants)), flush=True)
    if listing:
        for m in mutants:
            print(m[0])
        return 0
    cfg = config(cfg_path)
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
