#!/usr/bin/env python3
"""Mutation run for the idle lock's rules outside its controller
(spec/local-api.md 4.10; B0-4, B0-13): the node's holds at their source, the
payment engine's holds, the sealed deadline list (B10) in the executor, the
locked headline, the API's count of use, and the program's drop.

Each line of tests/lock/lock_program_mutants.txt is one small fault:
    NAME <tab> FILE <tab> OLD <tab> NEW [<tab> N]
(FILE relative to the source tree; OLD must occur exactly once, or N says
which occurrence, 1-based; \\n is a newline and \\t a tab). A comment line
    # tests: REGEX
names the ctest tests (-R) that must kill the mutants below it, up to the
next such line. Each mutant is applied to a scratch copy of SOURCE-DIR,
built in a scratch build tree (configured like BUILD-DIR), and its tests
run (never the slow ones). A mutant no test notices survived; one that does
not apply or compile tests nothing and fails the run. A survivor the list
names in a line "# survivor: NAME why" has been triaged.

    python3 tools/mutate-lock-program.py SOURCE-DIR BUILD-DIR WORK-DIR [NAME...]

Writes WORK-DIR/results.txt. Standard library only.
"""
import os
import shutil
import subprocess
import sys
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402

LIST = "tests/lock/lock_program_mutants.txt"


def unescape(t):
    return t.replace("\\n", "\n").replace("\\t", "\t")


def run(cmd, cwd, timeout, env=None):
    try:
        r = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout, env=env)
        return r.returncode, r.stdout.decode(errors="replace")
    except subprocess.TimeoutExpired:
        return -1, "timeout"


def load(src, only):
    mutants, triaged, tests, at = [], set(), None, None
    for where, line in mutant_lists.lines(os.path.join(src, LIST), encoding=None):
        if where.rsplit(":", 1)[0] != at:   # each file names its own tests (a '# tests:' line)
            at, tests = where.rsplit(":", 1)[0], None
        line = line.rstrip("\n")
        if line.startswith("# tests:"):
            tests = line.split(":", 1)[1].strip()
            continue
        if line.startswith("# survivor:"):
            triaged.add(line.split()[2])
            continue
        if not line.strip() or line.startswith("#"):
            continue
        f = line.split("\t")
        if len(f) not in (4, 5) or not tests:
            sys.exit("%s: expected NAME, FILE, OLD, NEW [, N] after a '# tests:' line in its file" % where)
        name = f[0]
        if not only or name in only:
            mutants.append((name, f[1], unescape(f[2]), unescape(f[3]), int(f[4]) if len(f) == 5 else 0, tests))
    return mutants, triaged


def apply(text, old, new, nth):
    if nth == 0:
        return text.replace(old, new) if text.count(old) == 1 else None
    at = -1
    for _ in range(nth):
        at = text.find(old, at + 1)
        if at < 0:
            return None
    return text[:at] + new + text[at + len(old):]


def main():
    SRC, BUILD, WORK = (os.path.abspath(a) for a in sys.argv[1:4])
    mutants, triaged = load(SRC, set(sys.argv[4:]))
    os.makedirs(WORK, exist_ok=True)
    src = os.path.join(WORK, "src")
    bld = os.path.join(WORK, "build")
    if os.path.exists(src):
        shutil.rmtree(src)
    shutil.copytree(SRC, src, ignore=shutil.ignore_patterns(".git", "build*", ".work"))
    cache = open(os.path.join(BUILD, "CMakeCache.txt")).read()
    btype = [l.split("=", 1)[1] for l in cache.splitlines() if l.startswith("CMAKE_BUILD_TYPE:")][0]
    deps = [l.split("=", 1)[1] for l in cache.splitlines() if l.startswith("GZ_DEPS_DIR:")]
    cfg = ["cmake", "-S", src, "-B", bld, "-DCMAKE_BUILD_TYPE=" + btype]
    if deps and deps[0]:
        cfg.append("-DGZ_DEPS_DIR=" + deps[0])
    if not os.path.exists(bld):
        code, out = run(cfg, WORK, 1800)
        if code:
            print(out)
            return 2
    code, out = run(["nice", "-n", "15", "cmake", "--build", bld, "-j3"], WORK, 7200)
    if code:
        print(out[-3000:])
        return 2
    results = []
    expected = mutant_lists.expected_no_build(os.path.join(SRC, LIST))

    def save(echo=True):
        with open(os.path.join(WORK, "results.txt"), "w") as f:
            for n, r in results:
                f.write("%s\t%s\n" % (n, r))
        if echo:
            print(results[-1][0], results[-1][1], flush=True)

    for name, path, old, new, nth, tests in mutants:
        target = os.path.join(src, path)
        text = open(target).read()
        mutated = apply(text, old, new, nth)
        if mutated is None:
            results.append((name, "BAD-MUTANT (%d matches)" % text.count(old)))
            save()
            continue
        open(target, "w").write(mutated)
        try:
            code, out = run(["nice", "-n", "15", "cmake", "--build", bld, "-j3"], WORK, 3600)
            if code:   # did not compile or link: never a kill (not_built prints the line)
                kind = mutant_lists.not_built(name, out, expected)
                results.append((name, kind if kind != "expected" else "expected not to compile"))
                save(echo=False)
                continue
            code, out = run(["nice", "-n", "15", "ctest", "-j2", "-R", tests, "-LE", "slow", "--timeout", "900",
                             "--stop-on-failure"], bld, 7200)
            killer = ""
            for l in out.splitlines():
                if "***Failed" in l or "***Timeout" in l or "Exception" in l:
                    killer = l.split(":")[1].split()[0] if ":" in l else l
                    break
            if code == 0 and "No tests were found" in out:
                results.append((name, "BAD-MUTANT (no test matches %s)" % tests))
            else:
                results.append((name, ("killed by " + killer) if code else "SURVIVED"))
        finally:
            open(target, "w").write(text)
            os.utime(target, None)   # a restored file is rebuilt (its mtime moves forward)
        save()
    run(["nice", "-n", "15", "cmake", "--build", bld, "-j3"], WORK, 3600)
    surv = [n for n, r in results if r == "SURVIVED" and n not in triaged]
    bad = [n for n, r in results if r.startswith("BAD-MUTANT") or r in ("not compiled", "not linked")]
    print("%d mutants, %d survived: %s" % (len(results), len(surv), " ".join(surv)))
    print(mutant_lists.not_built_counts([r for _, r in results if r in ("not compiled", "not linked")] +
                                        ["expected" for _, r in results if r == "expected not to compile"]))
    if bad:
        print("%d did not apply or compile: %s" % (len(bad), " ".join(bad)))
        return 1
    return 1 if surv else 0


if __name__ == "__main__":
    sys.exit(main())
