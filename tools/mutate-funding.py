#!/usr/bin/env python3
"""Mutation run for the funding engine (core/funding).

Each line of tests/funding/funding_mutants.txt is a deliberate small fault:

    NAME ## FILE ## OLD ## NEW [## N]

OLD must occur exactly once in FILE (a path under core/funding), or N says
which occurrence (1-based). Each mutant is applied to a scratch copy (never
to the source tree), and the programs of the registered tests funding,
funding_guard and funding_model are compiled with the C compiler alone and
run. Each program is compiled from the sources CMake compiles into it (its
own and its libraries': the funding engine, the contract, the tree), read
from a configured build's code model (tools/mutant_build.py), never from a
list kept here. A mutant none notices is a survivor. First the unmutated
code must pass ("FAIL: the unmutated ..." otherwise). A mutant that does not
compile or link tests nothing: it is NOT-COMPILED / NOT-LINKED, never a
kill, and fails the run unless the list marks it "# expected not to compile
NAME: why". Every survivor must be triaged in
tests/funding/funding_mutants.txt (a "# survivor:" note) or killed by a test.

usage: tools/mutate-funding.py [--build DIR] [-j N] [NAME...]
DIR: a configured CMake build of this tree (else GZ_BUILD, else build-rel in
the repository); nothing in it needs to be built.
Exits 1 if any mutant survived without a triage note, or did not compile or
link.
"""
import concurrent.futures
import os
import shutil
import subprocess
import sys
import tempfile
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_build  # noqa: E402
import mutant_lists  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FUND = os.path.join(ROOT, "core", "funding")
LIST = os.path.join(ROOT, "tests", "funding", "funding_mutants.txt")
CC = os.environ.get("CC", "cc")
INC = ["-I" + os.path.join(ROOT, p) for p in ("core/gazpacho/include", "core/tree/include", "tests/funding")]
# The registered tests a mutant runs (core/funding/CMakeLists.txt) and the
# arguments it gives each (test_funding_model: 60 rounds here, CTest's 300).
TESTS = [("funding", []), ("funding_guard", []), ("funding_model", ["60"])]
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


def build_needs(path, reg):
    """The CMake targets a mutant of PATH needs built: none (every source is
    compiled here); the run needs only a configured build's registration."""
    return []


def uses(path, reg):
    """The files of the build a mutant of PATH links: none."""
    return []


def compiles(path, reg):
    """[(test, the repository sources compiled into its program here, the
    libraries linked prebuilt)] for a mutant of PATH: each program's sources
    as CMake compiles them (its own and its libraries')."""
    return [(t, reg.sources(reg.program(t)), []) for t, _ in TESTS]


def build_dir(arg):
    """(the build, its registration): --build DIR when given, else GZ_BUILD,
    else build-rel in the repository."""
    for b in ([arg] if arg else [os.environ.get("GZ_BUILD", ""), os.path.join(ROOT, "build-rel")]):
        if b and os.path.exists(os.path.join(b, "CMakeCache.txt")):
            return os.path.abspath(b), mutant_build.Registry(b)
    print("NOT BUILT: no configured build for %s (give --build DIR)" % sys.argv[0], flush=True)
    sys.exit(1)


def run_one(m, plan):
    """(name, verdict) with verdict "SURVIVED", "killed ...", "bad-list ...",
    or ("not compiled" | "not linked", the compiler's output). PLAN:
    compiles() with each test's arguments. A mutant with FILE None is the
    unmutated code."""
    name, path, old, new, which = m
    work = tempfile.mkdtemp(prefix="gz-mutf-")
    try:
        src = os.path.join(work, "funding")
        shutil.copytree(FUND, src)
        if path is not None:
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
        inc = ["-I" + os.path.join(src, "include")] + INC
        for t, sources, args in plan:
            exe = os.path.join(work, "t_" + t)
            # a source of the funding engine from the mutated copy, any other from the tree
            srcs = [os.path.join(src, os.path.relpath(x, "core/funding")) if x.startswith("core/funding/")
                    else os.path.join(ROOT, x) for x in sources]
            r = subprocess.run([CC, "-std=c11", "-O1", "-w", "-o", exe] + inc + srcs, capture_output=True, text=True)
            if r.returncode != 0:
                return name, (mutant_lists.build_failure(r.stderr), r.stderr)
            try:
                r = subprocess.run([exe] + args, capture_output=True, timeout=300)
            except subprocess.TimeoutExpired:
                return name, "killed (timeout)"
            if r.returncode != 0:
                return name, "killed (%s)" % t
        return name, "SURVIVED"
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    args = sys.argv[1:]
    jobs, bdir = 2, ""
    while args[:1] in (["-j"], ["--build"]):
        if args[0] == "-j":
            jobs = int(args[1])
        else:
            bdir = args[1]
        args = args[2:]
    mutants, triaged = load()
    if args:
        mutants = [m for m in mutants if m[0] in args]
    _, reg = build_dir(bdir)
    targs = dict(TESTS)
    plan = [(t, srcs, targs[t]) for t, srcs, _ in compiles("funding.c", reg)]
    # The unmutated code must build and pass every test, or every verdict
    # below is the runner's, not a mutant's.
    _, res = run_one(("baseline", None, None, None, 0), plan)
    if res != "SURVIVED":
        print("FAIL: the unmutated funding engine does not pass: %s" % (
            res if isinstance(res, str) else res[0] + ": " + mutant_lists.first_error(res[1])), flush=True)
        return 1
    print("baseline: every test passes on the unmutated funding engine", flush=True)
    expected = mutant_lists.expected_no_build(LIST)
    bad = 0
    counts, nobuild = {}, []
    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        for name, res in ex.map(lambda m: run_one(m, plan), mutants):
            if isinstance(res, tuple):   # did not compile or link: never a kill
                kind = mutant_lists.not_built(name, res[1], expected, kind=res[0])
                nobuild.append(kind)
                counts[kind] = counts.get(kind, 0) + 1
                bad += kind != "expected"
                continue
            kind = res.split()[0]
            if kind == "SURVIVED" and name in triaged:
                res, kind = "survived (triaged)", "triaged"
            counts[kind] = counts.get(kind, 0) + 1
            print("%-40s %s" % (name, res), flush=True)
            if kind in ("SURVIVED", "bad-list"):
                bad += 1
    print("mutants: %d; %s" % (len(mutants), ", ".join("%s %d" % kv for kv in sorted(counts.items()))))
    print(mutant_lists.not_built_counts(nobuild))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
