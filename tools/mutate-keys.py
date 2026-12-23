#!/usr/bin/env python3
"""Mutation run for the key port (P8; docs/notes/keys.md 10).

Each line of tests/program/keys_mutants.txt is a deliberate small fault:
    NAME <tab> FILE <tab> OLD <tab> NEW [<tab> N]
OLD must occur exactly once in FILE, or N says which occurrence (1-based);
\\n in OLD or NEW is a newline. Each mutant is applied in a scratch copy of
the source tree (never the source tree itself), the affected targets are
rebuilt there incrementally, and the key port's tests run; a mutant no test
notices is a survivor. A survivor the list triages as harmless
("# harmless NAME: why", tools/mutant_lists.py) prints TRIAGED and does not
fail the run; any other survivor does.

The CMake targets rebuilt are build_needs(FILE, reg): the targets whose
files the tests below run or take, read from the scratch build's CMake
registration (tools/mutant_build.py), never a hand-kept list. The unmutated
copy must build and pass every test first ("FAIL: the unmutated keys ..."
otherwise). A mutant that does not compile or link is NOT-COMPILED /
NOT-LINKED: never a kill, and it fails the run unless the list marks it
"# expected not to compile NAME: why" (tools/mutant_lists.py).

usage: tools/mutate-keys.py SOURCE-DIR SCRATCH-DIR [NAME...]
"""
import os
import shutil
import subprocess
import sys
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_build  # noqa: E402
import mutant_lists  # noqa: E402

TESTS = [  # name, argv (relative to the build), fast ones first
    ("keys", ["program/test_program_keys"]),
    ("keys_rare", ["program/test_program_keys_rare"]),
    ("net", ["program/test_program_net"]),
    ("fuzz", ["program/fuzz_keys", "4000"]),
    ("vectors", [sys.executable, "-I", "{src}/tools/keys-vectors.py", "--check", "{src}/tests/program/keys_vectors.h"]),
    ("derived_keys", [sys.executable, "-I", "{src}/tests/program/derived_keys.py", "program/gazpacho-test", "{work}/dk"]),
]


def tests(reg):
    """[(name, argv)]: the commands run for every mutant, in order, with the
    paths of REG's build (the programs relative to it) and source copy."""
    work = os.path.dirname(reg.build)
    out = []
    for tname, argv in TESTS:
        argv = [a.format(src=reg.source, work=work) for a in argv]
        out.append((tname, [os.path.join(reg.build, a) if a.startswith("program/") else a for a in argv]))
    return out


def uses(path, reg):
    """What a mutant of PATH runs: every test's command."""
    return [("argv", argv) for _, argv in tests(reg)]


def build_needs(path, reg):
    """The CMake targets a mutant of PATH needs rebuilt: those whose files
    its tests run or take (REG: the build's registration)."""
    out = []
    for _, argv in uses(path, reg):
        for t in reg.targets_of_argv(argv, "mutate-keys"):
            if t not in out:
                out.append(t)
    return out


def unescape(t):
    out, i = [], 0
    while i < len(t):
        if t[i] == "\\" and i + 1 < len(t):
            out.append("\n" if t[i + 1] == "n" else t[i + 1])
            i += 2
        else:
            out.append(t[i])
            i += 1
    return "".join(out)


def load(path):
    ms = []
    for _, line in mutant_lists.lines(path, encoding=None):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        p = line.split("\t")
        ms.append((p[0], p[1], unescape(p[2]), unescape(p[3]), int(p[4]) if len(p) > 4 else None))
    return ms


def apply(text, old, new, nth):
    c = text.count(old)
    if nth is None:
        return text.replace(old, new) if c == 1 else None
    if c < nth:
        return None
    at = -1
    for _ in range(nth):
        at = text.index(old, at + 1)
    return text[:at] + new + text[at + len(old):]


def run(argv, cwd, timeout):
    try:
        return subprocess.run(argv, cwd=cwd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                              timeout=timeout).returncode
    except subprocess.TimeoutExpired:
        return -1


def run_build(cmd, cwd, timeout):
    """(exit code, output) of a build command."""
    try:
        r = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
        return r.returncode, r.stdout.decode(errors="replace")
    except subprocess.TimeoutExpired:
        return -1, "timeout"


def main():
    src, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    only = set(sys.argv[3:])
    tree, build = os.path.join(work, "tree"), os.path.join(work, "build")
    if not os.path.isdir(tree):
        shutil.copytree(src, tree, ignore=shutil.ignore_patterns(".git", "build*"))
    if not os.path.isdir(build):
        if mutant_build.configure(tree, build, ["-DCMAKE_BUILD_TYPE=RelWithDebInfo", "-DGZ_MUTATION_BUILD=ON",
                                                "-DGZ_VALGRIND_TESTS=OFF"]) != 0:
            sys.exit("configure failed")
    survivors, killed, broken = [], 0, []
    lst = os.path.join(src, "tests/program/keys_mutants.txt")
    triaged = mutant_lists.harmless(lst)
    expected = mutant_lists.expected_no_build(lst)
    listed, dead = load(lst), []
    reg = mutant_build.Registry(build)
    targets = mutant_build.union(sys.modules[__name__], [m[1] for m in listed if not only or m[0] in only], reg)
    make = ["cmake", "--build", build, "-j3", "--target"] + targets
    code, out = run_build(make, build, 3600)
    if code != 0:
        print("FAIL: the unmutated keys tree does not build:\n" + out[-3000:])
        return 1
    gone = mutant_build.missing(reg, targets)
    if gone:
        print("NOT BUILT: %s (the targets build_needs names)" % ", ".join(gone[:5]))
        return 1
    for tname, argv in tests(reg):
        if run(argv, build, 600) != 0:
            print("FAIL: the unmutated keys tests fail: %s" % tname)
            return 1
    print("baseline: every test passes on the unmutated tree", flush=True)
    nobuild = []
    for name, rel, old, new, nth in listed:
        if only and name not in only:
            continue
        path = os.path.join(tree, rel)
        with open(path) as f:
            orig = f.read()
        text = apply(orig, old, new, nth)
        if text is None:
            broken.append((name, "old text not found once"))
            continue
        with open(path, "w") as f:
            f.write(text)
        try:
            code, out = run_build(make, build, 900)
            if code != 0:   # tests nothing: never a kill
                nobuild.append(mutant_lists.not_built(name, out, expected))
                continue
            by = None
            for tname, argv in tests(reg):
                if run(argv, build, 600) != 0:
                    by = tname
                    break
            if by:
                killed += 1
                dead.append(name)
                print("%-40s killed by %s" % (name, by))
            elif name in triaged:
                survivors.append(name)
                print("%-40s TRIAGED (harmless: %s)" % (name, triaged[name]))
            else:
                survivors.append(name)
                print("%-40s SURVIVED" % name)
        finally:
            with open(path, "w") as f:
                f.write(orig)
            sys.stdout.flush()
    subprocess.call(make, stdout=subprocess.DEVNULL)
    untriaged, orphans = mutant_lists.triage_report([m[0] for m in listed], dead, survivors, triaged, not only)
    print("mutants: %d killed, %d survived untriaged %r, %d not applied %r"
          % (killed, len(untriaged), untriaged, len(broken), broken))
    if len(survivors) > len(untriaged):
        print("triaged harmless: %s" % " ".join(s for s in survivors if s not in untriaged))
    print(mutant_lists.not_built_counts(nobuild))
    failed = [v for v in nobuild if v != "expected"]
    return 1 if untriaged or broken or orphans or failed else 0


if __name__ == "__main__":
    sys.exit(main())
