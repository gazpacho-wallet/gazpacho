#!/usr/bin/env python3
"""The exit mutants' parts (tools/mutate-exit.py --part K/N; core/exit/CMakeLists.txt exit_mutants_1 to _N).

Checks, without building anything: the N parts CMake registers hold every mutant of the list exactly once
(their union is the list, none twice); a mutant's part depends on its name alone (the same with the list
reordered, a mutant added or removed); the parts are balanced enough that none nears its limit (the largest
part at most a quarter of the list); --part refuses a bad K/N; and CMake registers N parts, each with
the 1,200 s limit and two compile jobs, and no exit_mutants test in one piece.
"""
import importlib.util
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOL = os.path.join(ROOT, "tools", "mutate-exit.py")
CML = os.path.join(ROOT, "core", "exit", "CMakeLists.txt")
failures = []


def check(cond, what):
    print("%s %s" % ("ok  " if cond else "FAIL", what))
    if not cond:
        failures.append(what)


def listed(*args):
    r = subprocess.run([sys.executable, "-I", TOOL, "--list"] + list(args), capture_output=True, text=True)
    return r.returncode, r.stdout.split(), r.stderr


def main():
    spec = importlib.util.spec_from_file_location("mutate_exit", TOOL)
    me = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(me)
    text = open(CML, encoding="utf-8").read()
    m = re.search(r"set\(GZ_EXIT_MUTANT_PARTS (\d+)\)", text)
    check(m is not None, "core/exit/CMakeLists.txt sets GZ_EXIT_MUTANT_PARTS")
    n = int(m.group(1)) if m else 6
    check(re.search(r"foreach\(k RANGE 1 \$\{GZ_EXIT_MUTANT_PARTS\}\)\s+add_test\(NAME exit_mutants_\$\{k\}", text)
          is not None and "--part ${k}/${GZ_EXIT_MUTANT_PARTS}" in text,
          "CMake registers exit_mutants_1 to _%d, each with --part K/%d" % (n, n))
    check("PROPERTIES TIMEOUT 1200 PROCESSORS 2" in text and "-j 2 --part" in text,
          "each part keeps the 1,200 s limit and runs two compile jobs (PROCESSORS 2)")
    check(not re.search(r"add_test\(NAME exit_mutants\s", text), "no exit_mutants test in one piece is left")

    rc, everything, _ = listed()
    mutants, _ = me.load()
    names = [x[0] for x in mutants]
    check(rc == 0 and everything == names and len(names) > 100, "--list lists every mutant (%d)" % len(names))
    parts = []
    for k in range(1, n + 1):
        rc, got, _ = listed("--part", "%d/%d" % (k, n))
        check(rc == 0, "part %d of %d lists" % (k, n))
        parts.append(got)
    union = [x for p in parts for x in p]
    check(sorted(union) == sorted(names), "the %d parts' union is the whole list (%d of %d)" % (
        n, len(union), len(names)))
    check(len(set(union)) == len(union), "no mutant is in two parts")
    check(all(me.part_of(x, n) == k + 1 for k, p in enumerate(parts) for x in p),
          "each part holds exactly the names its rule gives it")
    biggest = max(len(p) for p in parts)
    check(biggest <= len(names) / 4.0, "the largest part holds %d of %d mutants (at most a quarter)" % (
        biggest, len(names)))
    print("parts: %s" % " ".join(str(len(p)) for p in parts))

    # The rule reads the name only: stable under reordering, additions and removals.
    before = {x: me.part_of(x, n) for x in names}
    after = {x: me.part_of(x, n) for x in reversed(names + ["a-new-mutant"]) if x != names[0]}
    check(all(after[x] == before[x] for x in after if x in before), "a mutant keeps its part when others change")
    check(me.part_of("xso4-solo-floor", 6) == me.part_of("xso4-solo-floor", 6) and
          1 <= me.part_of("anything", 1) <= 1, "the rule is deterministic, 1 to N")

    for bad in ("0/6", "7/6", "1/0", "x", "1-6"):
        rc, _, err = listed("--part", bad)
        check(rc != 0 and "--part wants K/N" in err, "--part %s is refused" % bad)

    # ci.yml checks that the clang plain build registers the six parts.
    ci = open(os.path.join(ROOT, ".github", "workflows", "ci.yml"), encoding="utf-8").read()
    check("-R '^exit_mutants_[0-9]+$' | grep -q 'Total Tests: %d$'" % n in ci,
          "ci.yml's 'exit mutation list ran here' step counts %d parts" % n)

    # ci.yml's MSan guard ("No mutation list runs under MSan") must match every mutation-list test CMake
    # registers (a test whose command runs a tools/mutate-*.py runner), in one piece or in parts, so a
    # renamed or split list cannot slip past it; and it must not match the tools' own tests.
    gm = re.search(r"- name: No mutation list runs under MSan\n(?:.*\n){0,4}?.*ctest --test-dir build -N \| "
                   r"grep -E '([^']+)'", ci)
    check(gm is not None, "ci.yml has the MSan mutation-list guard")
    guard = re.compile(gm.group(1)) if gm else re.compile(r"(?!)")
    regs = []
    for d, _, files in os.walk(ROOT):
        # the folder inside the tree: a checkout under a path that itself has /build in it skips nothing by that
        if any(x in "/" + os.path.relpath(d, ROOT) for x in ("/build", "/.git", "/_deps")):
            continue
        if "CMakeLists.txt" in files:
            t = open(os.path.join(d, "CMakeLists.txt"), encoding="utf-8").read()
            for name, cmd in re.findall(r"add_test\(\s*NAME\s+(\S+)\s+COMMAND\s+([^)]*)\)", t):
                if re.search(r"tools/mutate-[a-z0-9\-]+\.py", cmd):
                    regs.append(name)
    names = sorted({r.replace("${k}", str(k)) for r in regs for k in range(1, n + 1)})
    check("exit_mutants_1" in names and "exit_mutants_%d" % n in names,
          "the mutation-list tests are found: %s" % " ".join(names))
    for t in names + ["exit_mutants", "exit_mutants_12", "keys_mutant", "node_mutants_3"]:
        check(guard.search("  Test  #417: %s" % t) is not None, "the MSan guard matches %s" % t)
    for t in ("exit_mutant_parts", "mutant_lists", "mutant_inputs", "node_mutant_shards", "exit_mutants_x"):
        check(guard.search("  Test  #417: %s" % t) is None, "the MSan guard leaves %s alone" % t)
    if failures:
        print("FAIL: %d checks failed" % len(failures))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
