#!/usr/bin/env python3
"""Mutation run for the chain worker and the watch engine (ports/chain).

Each line of ports/chain/tests/watch_mutants.txt is a deliberate small fault:

    NAME ## FILE ## OLD ## NEW [## N]

OLD must occur exactly once in FILE (a path under ports/chain), or N says
which occurrence (1-based). "\n" in OLD or NEW is a newline. Each mutant is
applied to a scratch copy of ports/chain (never to the source tree), the
library and two test programs are compiled there with the C compiler alone,
and the tests are run: chain_test_watch (the engine, exact event sequences),
chain_test_fair (slow and hostile servers beside an honest one) and then chain_test_chainw (the worker thread); a mutant of esplora.c or
chain.c is run against chain_test_esplora too, one of chain.c against
chain_test_results, one of multi.c (the comparing backend) against
chain_test_multi first, and one of source.c (a chain source's settings)
against chain_test_source first. A mutant none notices is
a survivor. A mutant that does not compile is reported apart: it tests
nothing.

usage: tools/mutate-chain-watch.py [-j N] [NAME...]
Prints one line per mutant and the counts; exits 1 if any survived or did
not compile. Standard library only.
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
PORT = os.path.join(ROOT, "ports", "chain")
LIB = ["chain.c", "headers.c", "verify.c", "json.c", "esplora.c", "multi.c", "watch.c",
       "chainw.c", "source.c", "source_cred.c", "tests/test_support.c", "tests/sim.c"]
# One slow or refusing server beside an honest one, on a simulated clock (chain_multi.h, "Fairness"); it takes the
# Electrum and own-node backends too.
FAIR = ("fair", "tests/test_fair.c tests/fairsim.c electrum/electrum.c electrum/electrum_parse.c "
                "ownnode/ownnode.c ownnode/ownnode_parse.c", 120)
TESTS = [("watch", "tests/test_watch.c", 120), FAIR, ("chainw", "tests/test_chainw.c", 300)]
# A mutant of the Esplora backend or the interface's wrappers is run against
# chain_test_esplora as well (the current minimum fee read, Slice 1.5 P9).
ESPLORA_TESTS = [("esplora", "tests/test_esplora.c", 300)]
# The tests of the file mutated, run before the two above (they are the ones
# that should notice): the comparing backend's quorum and its absent servers
# (D-chainwire-3), the result names (D-chainwire-1), a source's settings
# (D-chainwire-5) and its credential files (rev415a H2).
FIRST_TESTS = {"multi.c": [("multi", "tests/test_multi.c", 300)],
               "source.c": [("source", "tests/test_source.c", 120)],
               "source_cred.c": [("source", "tests/test_source.c", 120)]}
LATER_TESTS = {"esplora.c": ESPLORA_TESTS,
               "chain.c": ESPLORA_TESTS + [("results", "tests/test_results.c", 60)]}
CC = os.environ.get("CC", "cc")
NL_MARK = chr(92) + "n"  # how a newline is written in the list


def load():
    out = []
    for where, line in mutant_lists.lines(os.path.join(PORT, "tests", "watch_mutants.txt"), encoding=None):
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


def run_one(mutant):
    name, path, old, new, which = mutant
    work = tempfile.mkdtemp(prefix="gz-mut-")
    try:
        src = os.path.join(work, "chain")
        shutil.copytree(PORT, src)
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
        tests = FIRST_TESTS.get(path, []) + TESTS + LATER_TESTS.get(path, [])
        for test, source, limit in tests:
            exe = os.path.join(work, test)
            cmd = [CC, "-std=c11", "-O1", "-Wall", "-Wextra", "-I" + os.path.join(src, "include"),
                   "-I" + os.path.join(src, "electrum", "include"), "-I" + os.path.join(src, "ownnode", "include"),
                   '-DGZ_TEST_DATA_DIR="%s"' % os.path.join(src, "tests", "data")]
            cmd += [os.path.join(src, s) for s in LIB] + [os.path.join(src, x) for x in source.split()]
            cmd += ["-o", exe, "-lcrypto", "-lpthread"]
            built = subprocess.run(cmd, capture_output=True, text=True)
            if built.returncode != 0:
                return name, "NO-COMPILE", built.stderr.strip().splitlines()[0][:160]
            try:
                env = dict(os.environ, GZ_CHAINW_ROUNDS="12", GZ_FAIR_SHORT="1")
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
    jobs = 2
    if args[:1] == ["-j"]:
        jobs = int(args[1])
        args = args[2:]
    mutants = [m for m in load() if not args or m[0] in args]
    names = [m[0] for m in mutants]
    if len(set(names)) != len(names):
        sys.exit("watch_mutants.txt: a name is used twice")
    counts = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        for name, verdict, detail in pool.map(run_one, mutants):
            counts[verdict] = counts.get(verdict, 0) + 1
            print("%-10s %-28s %s" % (verdict, name, detail), flush=True)
    print("%d mutants: %d caught, %d survived, %d did not compile, %d bad list entries" % (
        len(mutants), counts.get("caught", 0), counts.get("SURVIVED", 0),
        counts.get("NO-COMPILE", 0), counts.get("BAD-LIST", 0)))
    return 0 if counts.get("caught", 0) == len(mutants) else 1


if __name__ == "__main__":
    sys.exit(main())
