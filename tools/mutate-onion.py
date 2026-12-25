#!/usr/bin/env python3
"""Mutation run for the BOLT 4 onion (core/onion), gate B0-9 (row 247).
Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

Each line of tests/onion/onion_mutants.txt is a deliberate small fault:
    NAME <tab> FILE <tab> OLD <tab> NEW [<tab> N]
OLD must occur exactly once in FILE, or N says which occurrence (1-based).
In OLD and NEW, \\n is a newline and \\\\ a backslash.

The repository's tracked files are copied to WORK/src once and configured in
WORK/build (Release). For each mutant the one file is changed, test_onion and
onion_diff_tool are rebuilt, and BOTH checks run, so the run says which one
kills each mutant:
    test_onion  BOLT 4's vector and the onion's unit checks;
    onion_diff  the differential against Electrum's onion (fixed seed, the
                ctest run's size).
A mutant neither notices is a survivor. A survivor the list names in a line
"# equivalent NAME: why" or "# untested NAME: why" has been triaged. The run
exits 1 if any survivor is not triaged, or any mutant does not apply or
compile. It ends with the mutants only the differential kills: what the
vector alone would have missed. The targets rebuilt are build_needs(FILE,
reg): those whose files the two checks run or take, read from the scratch
build's CMake registration (tools/mutant_build.py), never a hand-kept list.
A mutant that does not compile or link is NOT-COMPILED / NOT-LINKED: never
a kill, and it fails the run unless the list marks it "# expected not to
compile NAME: why" (tools/mutant_lists.py).

usage: tools/mutate-onion.py SOURCE-DIR WORK-DIR [-j N] [NAME...]
"""
import os
import shutil
import subprocess
import sys
import time
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_build  # noqa: E402
import mutant_lists  # noqa: E402

LIST = "tests/onion/onion_mutants.txt"
DIFF_ARGS = ["--seed", "247", "--cases", "24", "--tlv", "2000"]


def unescape(text):
    out, i = [], 0
    while i < len(text):
        if text[i] == "\\" and i + 1 < len(text):
            out.append("\n" if text[i + 1] == "n" else text[i + 1])
            i += 2
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def load(path):
    mutants, triaged = [], {}
    for where, line in mutant_lists.lines(path):
        line = line.rstrip("\n")
        for kind in ("equivalent", "untested"):
            if line.startswith("# %s " % kind) and ":" in line:
                name, why = line[len("# %s " % kind):].split(":", 1)
                triaged[name.strip()] = "%s: %s" % (kind, why.strip())
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) not in (4, 5):
            sys.exit("%s: expected 4 or 5 tab-separated fields" % where)
        nth = int(parts[4]) if len(parts) == 5 else 0
        mutants.append((parts[0], parts[1], unescape(parts[2]), unescape(parts[3]), nth))
    return mutants, triaged


def replaced(text, old, new, nth):
    count = text.count(old)
    if nth == 0:
        if count != 1:
            return None, "occurs %d times" % count
        return text.replace(old, new, 1), None
    if count < nth:
        return None, "occurs %d times, wanted occurrence %d" % (count, nth)
    at = -1
    for _ in range(nth):
        at = text.index(old, at + 1)
    return text[:at] + new + text[at + len(old):], None


def run(cmd, cwd=None, timeout=600):
    try:
        r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=timeout)
        return r.returncode, r.stdout + r.stderr
    except subprocess.TimeoutExpired:
        return 124, "timeout"


def checks(src, build):
    onion = os.path.join(build, "core", "onion")
    return [("test_onion", [os.path.join(onion, "test_onion")]),
            ("onion_diff", [sys.executable, "-I", os.path.join(src, "tests", "onion", "onion_diff.py"),
                            os.path.join(onion, "onion_diff_tool")] + DIFF_ARGS)]


def uses(path, reg):
    """What a mutant of PATH runs: both checks' commands (checks())."""
    return [("argv", cmd) for _, cmd in checks(reg.source, reg.build)]


def build_needs(path, reg):
    """The CMake targets a mutant of PATH needs rebuilt: those whose files
    the checks run or take (REG: the build's registration)."""
    out = []
    for _, argv in uses(path, reg):
        for t in reg.targets_of_argv(argv, "mutate-onion"):
            if t not in out:
                out.append(t)
    return out


def main():
    args = sys.argv[1:]
    jobs = "2"
    if "-j" in args:
        i = args.index("-j")
        jobs = args[i + 1]
        del args[i:i + 2]
    if len(args) < 2:
        sys.exit(__doc__)
    source, work, only = os.path.abspath(args[0]), os.path.abspath(args[1]), set(args[2:])
    src, build = os.path.join(work, "src"), os.path.join(work, "build")
    mutants, triaged = load(os.path.join(source, LIST))
    names = set(m[0] for m in mutants)
    orphans = sorted(n for n in triaged if n not in names)
    for n in orphans:
        print("ORPHAN   %s (a triage line with no such mutant)" % n, flush=True)
    unknown = sorted(only - names)
    if unknown:
        sys.exit("no such mutants: %s" % ", ".join(unknown))
    if only:
        mutants = [m for m in mutants if m[0] in only]
    shutil.rmtree(src, ignore_errors=True)
    os.makedirs(src)
    code, files = run(["git", "ls-files", "-co", "--exclude-standard"], cwd=source)
    if code:
        sys.exit("git ls-files failed:\n" + files)
    for rel in files.splitlines():
        if os.path.isfile(os.path.join(source, rel)):
            os.makedirs(os.path.dirname(os.path.join(src, rel)) or src, exist_ok=True)
            shutil.copy2(os.path.join(source, rel), os.path.join(src, rel))
    if not os.path.exists(os.path.join(build, "CMakeCache.txt")):
        cfg = ["cmake", "-S", src, "-B", build, "-DCMAKE_BUILD_TYPE=Release", "-DGZ_VALGRIND_TESTS=OFF",
               "-DGZ_MUTATION_BUILD=ON"]
        if shutil.which("ccache"):
            cfg += ["-DCMAKE_C_COMPILER_LAUNCHER=ccache", "-DCMAKE_CXX_COMPILER_LAUNCHER=ccache"]
        mutant_build.request(build)
        code, out = run(cfg, timeout=1800)
        if code:
            sys.exit("configure failed:\n" + out[-3000:])
    reg = mutant_build.Registry(build)
    targets = mutant_build.union(sys.modules[__name__], [m[1] for m in mutants] or ["core/onion"], reg)
    expected = mutant_lists.expected_no_build(os.path.join(source, LIST))
    make = ["cmake", "--build", build, "-j", jobs, "--target"] + targets
    code, out = run(make, timeout=3600)
    if code:
        sys.exit("the unmutated tree does not build:\n" + out[-3000:])
    gone = mutant_build.missing(reg, targets)
    if gone:
        sys.exit("NOT BUILT: %s (the targets build_needs names)" % ", ".join(gone[:5]))
    for name, cmd in checks(src, build):
        code, out = run(cmd)
        if code:
            sys.exit("the unmutated tree fails %s:\n%s" % (name, out[-2000:]))
    killed, survivors, broken, diff_only, nobuild = [], [], [], [], []
    start = time.time()
    for name, rel, old, new, nth in mutants:
        path = os.path.join(src, rel)
        with open(path, encoding="utf-8") as f:
            original = f.read()
        text, why = replaced(original, old, new, nth)
        if text is None:
            broken.append(name)
            print("BROKEN   %s (%s)" % (name, why), flush=True)
            continue
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        try:
            code, out = run(make, timeout=1800)
            if code:   # tests nothing: never a kill
                nobuild.append(mutant_lists.not_built(name, out, expected))
                continue
            by = []
            for check, cmd in checks(src, build):
                code, out = run(cmd, timeout=600)
                if code:
                    by.append(check)
            if by:
                killed.append(name)
                if by == ["onion_diff"]:
                    diff_only.append(name)
                print("killed   %s (by %s)" % (name, ", ".join(by)), flush=True)
                if name in triaged:
                    print("NOTE     %s is killed but still triaged: drop its triage line" % name, flush=True)
            else:
                survivors.append(name)
                print("SURVIVED %s%s" % (name, " (triaged: %s)" % triaged[name] if name in triaged else ""), flush=True)
        finally:
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(original)
            now = time.time()
            os.utime(path, (now, now))
    run(make, timeout=1800)
    untriaged = [s for s in survivors if s not in triaged]
    print("mutants %d: killed %d, survived %d (triaged %d), not applied or not compiled %d, %.0f s"
          % (len(mutants), len(killed), len(survivors), len(survivors) - len(untriaged), len(broken) + len(nobuild),
             time.time() - start))
    print(mutant_lists.not_built_counts(nobuild))
    print("killed by the differential only (test_onion misses them): %d%s"
          % (len(diff_only), (": " + ", ".join(diff_only)) if diff_only else ""))
    if orphans and not only:
        print("%d orphaned triage lines" % len(orphans))
    failed = [v for v in nobuild if v != "expected"]
    return 1 if untriaged or broken or failed or (orphans and not only) else 0


if __name__ == "__main__":
    sys.exit(main())
