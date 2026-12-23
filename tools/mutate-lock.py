#!/usr/bin/env python3
"""Mutation run for the idle lock's controller (core/lock).

Each line of tests/lock/lock_mutants.txt is a deliberate small fault:

    NAME ## FILE ## OLD ## NEW [## N]

OLD must occur exactly once in FILE (a path under core/lock), or N says
which occurrence (1-based). Each mutant is applied to a scratch copy (never
to the source tree), compiled with the C compiler alone together with
tests/lock/test_idle_lock.c, and run. A mutant the test does not notice is a
survivor; one that does not compile tests nothing and is reported apart.
Every survivor must be triaged in the list (a "# survivor: NAME" note) or
killed by a test.

usage: tools/mutate-lock.py [-j N] [NAME...]
Exits 1 if any mutant survived without a triage note, did not compile, or
no longer applies.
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
LOCK = os.path.join(ROOT, "core", "lock")
LIST = os.path.join(ROOT, "tests", "lock", "lock_mutants.txt")
TEST = os.path.join(ROOT, "tests", "lock", "test_idle_lock.c")
CC = os.environ.get("CC", "cc")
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


def build_run(src, exe):
    r = subprocess.run([CC, "-std=c11", "-O1", "-w", "-o", exe, "-I" + os.path.join(src, "include"),
                        os.path.join(src, "idle_lock.c"), TEST], capture_output=True)
    if r.returncode != 0:   # compiled and linked in one step: the output says which failed
        return ("no-build", r.stderr.decode(errors="replace"))
    try:
        r = subprocess.run([exe], capture_output=True, timeout=120)
    except subprocess.TimeoutExpired:
        return "killed (timeout)"
    return "killed (test_idle_lock)" if r.returncode != 0 else "SURVIVED"


def run_one(m):
    name, path, old, new, which = m
    work = tempfile.mkdtemp(prefix="gz-mutl-")
    try:
        src = os.path.join(work, "lock")
        shutil.copytree(LOCK, src)
        target = os.path.join(src, path)
        text = open(target).read()
        count = text.count(old)
        if (which == 0 and count != 1) or (which and count < which):
            return name, "bad-list (%d matches)" % count
        pos = -1
        for _ in range(which or 1):
            pos = text.index(old, pos + 1)
        open(target, "w").write(text[:pos] + new + text[pos + len(old):])
        return name, build_run(src, os.path.join(work, "t"))
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    args = sys.argv[1:]
    jobs = 2
    if args[:1] == ["-j"]:
        jobs, args = int(args[1]), args[2:]
    mutants, triaged = load()
    if args:
        mutants = [m for m in mutants if m[0] in args]
    # the unmutated controller passes, or every kill means nothing
    work = tempfile.mkdtemp(prefix="gz-mutl-")
    try:
        base = build_run(LOCK, os.path.join(work, "t"))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    if base != "SURVIVED":
        print("the unmutated build fails: %s" % (base if isinstance(base, str) else mutant_lists.first_error(base[1])))
        return 1
    expected = mutant_lists.expected_no_build(LIST)
    bad = 0
    counts = {}
    nobuild = []
    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        for name, res in ex.map(run_one, mutants):
            if isinstance(res, tuple):   # did not compile or link: never a kill
                kind = mutant_lists.not_built(name, res[1], expected)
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
