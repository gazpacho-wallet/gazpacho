#!/usr/bin/env python3
"""Mutation run for the chain worker and the watch engine (ports/chain).

Each line of ports/chain/tests/watch_mutants.txt is a deliberate small fault:

    NAME ## FILE ## OLD ## NEW [## N]

OLD must occur exactly once in FILE (a path under ports/chain), or N says
which occurrence (1-based). "\\n" in OLD or NEW is a newline. Each mutant is
applied to a scratch copy of ports/chain (never to the source tree), and the
programs of the registered tests chain_watch (the engine, exact event
sequences) and chain_chainw (the worker thread) are compiled there with the C
compiler alone and run; a mutant of esplora.c or chain.c is run against
chain_esplora too. Each program is compiled from the sources CMake compiles
into it (its own and its libraries', read from a configured build's code
model, tools/mutant_build.py), never from a list kept here. A mutant none
notices is a survivor. First the unmutated code must pass ("FAIL: the
unmutated ..." otherwise). A mutant that does not compile or link tests
nothing: it is NOT-COMPILED / NOT-LINKED, never a kill, and fails the run
unless the list marks it "# expected not to compile NAME: why".

usage: tools/mutate-chain-watch.py [--build DIR] [-j N] [NAME...]
DIR: a configured CMake build of this tree (else GZ_BUILD, else build-rel in
the repository); nothing in it needs to be built.
Prints one line per mutant and the counts; exits 1 if any survived or did
not compile or link. Standard library only.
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
PORT = os.path.join(ROOT, "ports", "chain")
LIST = os.path.join(PORT, "tests", "watch_mutants.txt")
# The registered tests a mutant runs (ports/chain/CMakeLists.txt), each with
# its time limit; a mutant of the Esplora backend or the interface's wrappers
# also runs chain_esplora (the current minimum fee read, Slice 1.5 P9).
TESTS = [("chain_watch", 120), ("chain_chainw", 300)]
ESPLORA_TESTS = [("chain_esplora", 300)]
ESPLORA_FILES = ("esplora.c", "chain.c")
CC = os.environ.get("CC", "cc")
NL_MARK = chr(92) + "n"  # how a newline is written in the list


def load():
    out = []
    for where, line in mutant_lists.lines(LIST, encoding=None):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        part = line.split(" ## ")
        if len(part) not in (4, 5):
            sys.exit("%s: expected NAME ## FILE ## OLD ## NEW [## N]" % where)
        name, path, old, new = part[:4]
        which = int(part[4]) if len(part) == 5 else 0
        out.append((name, path, old.replace(NL_MARK, chr(10)), new.replace(NL_MARK, chr(10)), which))
    return out


def tests(path):
    """The registered tests a mutant of PATH (under ports/chain) runs."""
    return TESTS + (ESPLORA_TESTS if path in ESPLORA_FILES else [])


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
    return [(t, reg.sources(reg.program(t)), []) for t, _ in tests(path)]


def build_dir(arg):
    """(the build, its registration): --build DIR when given, else GZ_BUILD,
    else build-rel in the repository."""
    for b in ([arg] if arg else [os.environ.get("GZ_BUILD", ""), os.path.join(ROOT, "build-rel")]):
        if b and os.path.exists(os.path.join(b, "CMakeCache.txt")):
            return os.path.abspath(b), mutant_build.Registry(b)
    print("NOT BUILT: no configured build for %s (give --build DIR)" % sys.argv[0], flush=True)
    sys.exit(1)


def run_one(mutant, plan):
    """(name, verdict, detail): "caught", "SURVIVED", "BAD-LIST", or "not
    compiled" / "not linked" with the compiler's output. PLAN: compiles()
    and the time limits for each FILE. A mutant with FILE None is the
    unmutated code, run against every test of PLAN[None]."""
    name, path, old, new, which = mutant
    work = tempfile.mkdtemp(prefix="gz-mut-")
    try:
        src = os.path.join(work, "chain")
        shutil.copytree(PORT, src)
        if path is not None:
            target = os.path.join(src, path)
            with open(target) as f:
                text = f.read()
            count = text.count(old)
            if count == 0 or (which == 0 and count != 1) or which > count:
                return name, "BAD-LIST", "OLD occurs %d times in %s" % (count, path)
            at = -1
            for _ in range(which or 1):
                at = text.index(old, at + 1)
            with open(target, "w") as f:
                f.write(text[:at] + new + text[at + len(old):])
        for test, sources, limit in plan[path]:
            exe = os.path.join(work, "t_" + test)
            cmd = [CC, "-std=c11", "-O1", "-Wall", "-Wextra", "-I" + os.path.join(src, "include"),
                   '-DGZ_TEST_DATA_DIR="%s"' % os.path.join(src, "tests", "data")]
            # a source of the port from the mutated copy, any other from the tree
            cmd += [os.path.join(src, os.path.relpath(s, "ports/chain")) if s.startswith("ports/chain/")
                    else os.path.join(ROOT, s) for s in sources]
            built = subprocess.run(cmd + ["-o", exe, "-lcrypto", "-lpthread"], capture_output=True, text=True)
            if built.returncode != 0:
                return name, mutant_lists.build_failure(built.stderr), built.stderr
            try:
                env = dict(os.environ, GZ_CHAINW_ROUNDS="12")
                ran = subprocess.run([exe], capture_output=True, timeout=limit, env=env)
                if ran.returncode != 0:
                    return name, "caught", test
            except subprocess.TimeoutExpired:
                return name, "caught", test + " (hung)"
        return name, "SURVIVED", ""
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
    mutants = [m for m in load() if not args or m[0] in args]
    names = [m[0] for m in mutants]
    if len(set(names)) != len(names):
        sys.exit("watch_mutants.txt: a name is used twice")
    _, reg = build_dir(bdir)
    limits = dict(TESTS + ESPLORA_TESTS)
    plan = {}
    for path in [None] + sorted({m[1] for m in mutants}):
        plan[path] = [(t, srcs, limits[t]) for t, srcs, _ in
                      compiles(path if path is not None else ESPLORA_FILES[0], reg)]
    # The unmutated code must build and pass every test, or every verdict
    # below is the runner's, not a mutant's.
    _, verdict, detail = run_one(("baseline", None, None, None, 0), plan)
    if verdict != "SURVIVED":
        print("FAIL: the unmutated chain watch does not pass: %s %s" % (
            verdict, mutant_lists.first_error(detail) if verdict.startswith("not ") else detail), flush=True)
        return 1
    print("baseline: every test passes on the unmutated port", flush=True)
    expected = mutant_lists.expected_no_build(LIST)
    counts, nobuild = {}, []
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        for name, verdict, detail in pool.map(lambda m: run_one(m, plan), mutants):
            if verdict in ("not compiled", "not linked"):   # never a kill
                verdict = mutant_lists.not_built(name, detail, expected, kind=verdict)
                nobuild.append(verdict)
            else:
                print("%-10s %-28s %s" % (verdict, name, detail), flush=True)
            counts[verdict] = counts.get(verdict, 0) + 1
    print("%d mutants: %d caught, %d survived, %d did not compile or link, %d bad list entries" % (
        len(mutants), counts.get("caught", 0), counts.get("SURVIVED", 0),
        counts.get("not compiled", 0) + counts.get("not linked", 0), counts.get("BAD-LIST", 0)))
    print(mutant_lists.not_built_counts(nobuild))
    return 0 if counts.get("caught", 0) + counts.get("expected", 0) == len(mutants) else 1


if __name__ == "__main__":
    sys.exit(main())
