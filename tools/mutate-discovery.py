#!/usr/bin/env python3
"""Mutation run for discovery (core/discovery: the listing, the withdrawal,
the coin anchor and the reader, spec/discovery.md 5 and 9; the direct
queries, 3 and 6).

Each line of tests/discovery/listing_mutants.txt, and of the files in
tests/discovery/listing_mutants.d/ (query.txt: the queries), is a deliberate
small fault:
    NAME <tab> FILE <tab> OLD <tab> NEW [<tab> N]
OLD must occur exactly once in FILE, or N says which occurrence (1-based).
In OLD and NEW, \\n is a newline and \\\\ a backslash.

The repository's tracked files are copied to WORK/src once and configured in
WORK/build (Release). For each mutant the one file is changed, the two
programs are rebuilt, and EVERY check runs, so the run says which one kills
each mutant:
    test_disc_listing  the vectors and every reader rule (tests/discovery/test_listing.c);
    test_disc_query    D5 and the host and asker rules (tests/discovery/test_query.c);
    disc_fuzz          the listing fuzz target's invariants on 20,000 mutated inputs;
    disc_query_fuzz    the query fuzz target's (tests/discovery/fuzz_query.c), likewise;
    test_disc_program  the program's glue and coin desk (program/disc.c, disc_coins.c; program.txt),
                       tests/discovery/test_disc_program.c.
A mutant neither notices is a survivor. A survivor the list names in a line
"# equivalent NAME: why" or "# untested NAME: why" has been triaged. The run
exits 1 if any survivor is not triaged, or any mutant does not apply or
compile.

usage: tools/mutate-discovery.py SOURCE-DIR WORK-DIR [-j N] [--secp DIR] [NAME...]
  --secp DIR  a secp256k1-zkp source tree to configure with (no download)
"""
import os
import shutil
import subprocess
import sys
import time
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402

LIST = "tests/discovery/listing_mutants.txt"
TARGETS = ["test_disc_listing", "fuzz_disc_listing", "test_disc_query", "fuzz_disc_query", "test_disc_program"]
FUZZ_ARGS = ["20000", "7"]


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
    disc = os.path.join(build, "core", "discovery")
    return [("test_disc_listing", [os.path.join(disc, "test_disc_listing")]),
            ("disc_fuzz", [os.path.join(disc, "fuzz_disc_listing")] + FUZZ_ARGS),
            ("test_disc_query", [os.path.join(disc, "test_disc_query")]),
            ("disc_query_fuzz", [os.path.join(disc, "fuzz_disc_query")] + FUZZ_ARGS),
            ("test_disc_program", [os.path.join(build, "program", "test_disc_program")])]


def main():
    args = sys.argv[1:]
    jobs = "2"
    if "-j" in args:
        i = args.index("-j")
        jobs = args[i + 1]
        del args[i:i + 2]
    secp = None
    if "--secp" in args:
        i = args.index("--secp")
        secp = os.path.abspath(args[i + 1])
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
        if secp:
            cfg.append("-DFETCHCONTENT_SOURCE_DIR_SECP256K1-ZKP=" + secp)
        if shutil.which("ccache"):
            cfg += ["-DCMAKE_C_COMPILER_LAUNCHER=ccache", "-DCMAKE_CXX_COMPILER_LAUNCHER=ccache"]
        code, out = run(cfg, timeout=1800)
        if code:
            sys.exit("configure failed:\n" + out[-3000:])
    make = ["cmake", "--build", build, "-j", jobs, "--target"] + TARGETS
    code, out = run(make, timeout=3600)
    if code:
        sys.exit("the unmutated tree does not build:\n" + out[-3000:])
    for name, cmd in checks(src, build):
        code, out = run(cmd)
        if code:
            sys.exit("the unmutated tree fails %s:\n%s" % (name, out[-2000:]))
    killed, survivors, broken = [], [], []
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
            if code:
                broken.append(name)
                print("NOBUILD  %s" % name, flush=True)
                for line in [x for x in out.splitlines() if "error" in x][:3]:
                    print("         " + line, flush=True)
                continue
            by = []
            for check, cmd in checks(src, build):
                code, out = run(cmd, timeout=600)
                if code:
                    by.append(check)
            if by:
                killed.append(name)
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
          % (len(mutants), len(killed), len(survivors), len(survivors) - len(untriaged), len(broken),
             time.time() - start))
    if orphans and not only:
        print("%d orphaned triage lines" % len(orphans))
    return 1 if untriaged or broken or (orphans and not only) else 0


if __name__ == "__main__":
    sys.exit(main())
