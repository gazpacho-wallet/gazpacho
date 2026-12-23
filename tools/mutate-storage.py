#!/usr/bin/env python3
"""Mutation run for ports/storage/crypto (engineering checklist item 8).

Each line of ports/storage/crypto/tests/mutants.txt is a deliberate small fault:
    NAME <tab> FILE <tab> OLD <tab> NEW [<tab> N]
(three fields: NEW is empty, the mutant deletes OLD). FILE is relative to ports/storage/crypto. OLD must occur exactly once, or N
says which occurrence (1-based); \\n in OLD or NEW is a newline, \\t a tab.
Lines starting with # are comments. Each mutant is applied to a scratch copy
(never to the source tree); the storage library (test and release builds),
the helpers and every storage test are compiled there against the libsodium
and utf8proc of BUILD-DIR, and every test runs (the constant-time test under
valgrind when it is installed). The library's sources and the fuzz targets are
read from ports/storage/crypto/CMakeLists.txt, so they follow the build. A mutant that no test notices is a survivor;
a mutant that does not compile is reported apart (it proves nothing).
Survivors are triaged in docs/notes/storage-crypto.md, and in the list as
    # equivalent NAME: why        or        # untested NAME: why
(the name ends at the first colon). A triaged survivor prints "TRIAGED", not
"SURVIVED"; a triaged mutant that is killed prints a NOTE (drop the line); in
a run of the whole list a triage line naming no mutant prints "ORPHAN". The
run exits 1 on an untriaged survivor, an orphan, or a mutant that does not
apply or compile.

usage: tools/mutate-storage.py SOURCE-DIR BUILD-DIR [NAME...]
Standard library only.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402

CMAKE = "CMakeLists.txt"   # in ports/storage/crypto: the library's sources and fuzz targets come from it
TESTS = [  # name, sources, arguments, test library (True) or release (False)
    ("vectors", ["tests/test_vectors.c", "tests/sc_test.c"], [], True),
    ("formats", ["tests/test_formats.c", "tests/sc_test.c"], [], True),
    ("files", ["tests/test_files.c", "tests/sc_test.c"], [], True),
    ("release", ["tests/test_release.c"], [], False),
]
FUZZ_RUNS = "4000"   # iterations of each fuzz target (CTest runs 20000)


def from_cmake(src):
    """(LIB, FUZZ) read from SRC/CMakeLists.txt: the sources of GZ_SC_SOURCES
    and the fuzz targets of its foreach(f ...) loop, so the runner builds what
    the build builds. A hand-kept copy fell behind once: sc_bundle.c was added
    to the library on 2026-12-09 and the runner's baseline stopped linking
    (job storagefix). Exits with a FAIL line if either cannot be read."""
    with open(os.path.join(src, CMAKE)) as f:
        text = re.sub(r"#[^\n]*", "", f.read())
    m = re.search(r"set\(\s*GZ_SC_SOURCES\s+([^)]*)\)", text)
    lib = m.group(1).split() if m else []
    m = re.search(r"foreach\(\s*f\s+([^)]*)\)\s*if\(GZ_LIBFUZZER\)", text)
    fuzz = m.group(1).split() if m else []
    if not lib or not all(re.fullmatch(r"sc_\w+\.c", x) for x in lib):
        sys.exit("FAIL: cannot read the library's sources (GZ_SC_SOURCES) from %s" % os.path.join(src, CMAKE))
    if not fuzz or not all(re.fullmatch(r"sc_\w+", x) for x in fuzz):
        sys.exit("FAIL: cannot read the fuzz targets (foreach(f ...)) from %s" % os.path.join(src, CMAKE))
    missing = [x for x in lib if not os.path.exists(os.path.join(src, x))] + [
        "tests/fuzz_%s.c" % x for x in fuzz if not os.path.exists(os.path.join(src, "tests", "fuzz_%s.c" % x))]
    if missing:
        sys.exit("FAIL: cannot read the library's sources: %s names files that do not exist: %s" %
                 (CMAKE, ", ".join(missing)))
    return lib, fuzz

def unescape(text):
    out, i = [], 0
    while i < len(text):
        if text[i] == "\\" and i + 1 < len(text):
            out.append({"n": "\n", "t": "\t"}.get(text[i + 1], text[i + 1]))
            i += 2
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def apply(path, old, new, nth):
    with open(path) as f:
        text = f.read()
    count = text.count(old)
    if nth is None and count != 1:
        return "OLD occurs %d times" % count
    if nth is not None and count < nth:
        return "OLD occurs %d times, wanted occurrence %d" % (count, nth)
    pos = -1
    for _ in range(nth or 1):
        pos = text.index(old, pos + 1)
    with open(path, "w") as f:
        f.write(text[:pos] + new + text[pos + len(old):])
    return None


def cc(args, cwd):
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-g0", "-w"] + args, cwd=cwd, capture_output=True, text=True)
    return r.returncode == 0, r.stderr[-2000:]


def build_and_test(work, deps):
    inc = ["-I", "include", "-I", ".", "-I", deps["sodium_inc"], "-I", deps["u8_inc"], "-DUTF8PROC_STATIC"]
    libs = [deps["sodium_lib"], deps["u8_lib"]]
    objs = {}
    for flavour, defs in (("test", ["-DGZ_SC_TEST_ENTRY"]), ("rel", []), ("ctime", ["-DGZ_SC_TEST_ENTRY", "-DGZ_SC_CTIME"])):
        if flavour == "ctime" and not deps["valgrind"]:
            continue
        objs[flavour] = []
        for src in deps["lib"]:
            obj = "%s_%s.o" % (flavour, src[:-2])
            ok, err = cc(["-c", src, "-o", obj] + inc + defs, work)
            if not ok:
                return "compile", err
            objs[flavour].append(obj)
    ok, err = cc(["tests/kdf_helper.c", "-o", "sc_kdf_helper", "-DGZ_SC_TEST_ENTRY"] + inc + objs["test"] + libs, work)
    if not ok:
        return "compile", err
    ok, err = cc(["tests/bad_helper.c", "-o", "sc_bad_helper"], work)
    if not ok:
        return "compile", err
    helper = os.path.join(work, "sc_kdf_helper")
    bad = os.path.join(work, "sc_bad_helper")
    for name, srcs, args, testlib in deps["tests"]:
        flags = ["-DGZ_SC_TEST_ENTRY"] if testlib else []
        defs = ['-DGZ_SC_HELPER="%s"' % helper, '-DGZ_SC_BAD_HELPER="%s"' % bad]
        ok, err = cc(srcs + ["-o", "t_" + name] + inc + flags + defs + objs["test" if testlib else "rel"] + libs, work)
        if not ok:
            return "compile", err
        try:
            r = subprocess.run([os.path.join(work, "t_" + name)] + args, cwd=work, capture_output=True,
                               text=True, timeout=300)
        except subprocess.TimeoutExpired:
            return "killed", "%s: timeout" % name
        if r.returncode != 0:
            return "killed", "%s: %s" % (name, (r.stderr or r.stdout)[-300:])
    if deps["valgrind"]:
        ok, err = cc(["tests/test_ctime.c", "-o", "t_ctime", "-DGZ_SC_TEST_ENTRY", "-DGZ_SC_CTIME"] + inc +
                     objs["ctime"] + libs, work)
        if not ok:
            return "compile", err
        r = subprocess.run([sys.executable, "-I", "tests/ctime-check.py", "valgrind", "./t_ctime"], cwd=work,
                           capture_output=True, text=True, timeout=600)
        if r.returncode != 0:
            return "killed", "ctime: %s" % (r.stdout + r.stderr)[-300:]
    return "survived", ""


TRIAGE = re.compile(r"^# (equivalent|untested) ([^:\s]+):\s*(.*)$")


def triage(src):
    """{name: "equivalent: why" or "untested: why"} from the triage lines of
    SRC/tests/mutants.txt and its folder."""
    out = {}
    for _, line in mutant_lists.lines(os.path.join(src, "tests", "mutants.txt"), encoding=None):
        m = TRIAGE.match(line.rstrip("\n"))
        if m:
            out[m.group(2)] = "%s: %s" % (m.group(1), m.group(3))
    return out


def load(src):
    """The mutants of SRC/tests/mutants.txt and of its folder SRC/tests/mutants.d/
    (SRC: ports/storage/crypto), or None after printing a malformed line."""
    mutants = []
    for where, line in mutant_lists.lines(os.path.join(src, "tests", "mutants.txt"), encoding=None):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) == 3:  # NEW empty: the mutant deletes OLD
            parts.append("")
        if len(parts) not in (4, 5):
            print("FAIL: %s: malformed line: %r" % (where, line))
            return None
        name, fname, old, new = parts[:4]
        nth = int(parts[4]) if len(parts) == 5 else None
        mutants.append((name, fname, unescape(old), unescape(new), nth))
    return mutants


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    src = os.path.abspath(os.path.join(sys.argv[1], "ports", "storage", "crypto"))
    build = os.path.abspath(sys.argv[2])
    only = set(sys.argv[3:])
    deps = {
        "sodium_inc": os.path.join(build, "libsodium", "include"),
        "sodium_lib": os.path.join(build, "libsodium", "lib", "libsodium.a"),
        "u8_inc": os.path.join(build, "_deps", "utf8proc-src"),
        "u8_lib": os.path.join(build, "_deps", "utf8proc-build", "libutf8proc.a"),
        "valgrind": shutil.which("valgrind") is not None,
    }
    lib, fuzz = from_cmake(src)
    deps["lib"] = lib
    deps["tests"] = TESTS + [("fuzz_" + f[3:], ["tests/fuzz_%s.c" % f, "tests/fuzz_main.c"], [FUZZ_RUNS], True)
                             for f in fuzz]
    print("library: %s\ntests: %s" % (" ".join(lib), " ".join(t[0] for t in deps["tests"])), flush=True)
    for k in ("sodium_lib", "u8_lib"):
        if not os.path.exists(deps[k]):
            print("FAIL: %s not found; build BUILD-DIR first" % deps[k])
            return 2
    mutants = load(src)
    if mutants is None:
        return 2
    triaged = triage(src)
    orphans = sorted(n for n in triaged if n not in {m[0] for m in mutants})
    if not only:
        for n in orphans:
            print("ORPHAN   %s (a triage line with no such mutant)" % n, flush=True)
    mutants = [m for m in mutants if not only or m[0] in only]
    work_root = tempfile.mkdtemp(prefix="gz-mutate-storage-")
    results = {"killed": [], "survived": [], "compile": [], "invalid": []}
    expected = mutant_lists.expected_no_build(os.path.join(src, "tests", "mutants.txt"))
    nobuild = []
    try:
        base = os.path.join(work_root, "base")
        shutil.copytree(src, base)
        status, err = build_and_test(base, deps)
        if status != "survived":
            print("FAIL: the unmutated code does not pass (%s): %s" % (status, err))
            return 1
        for name, fname, old, new, nth in mutants:
            work = os.path.join(work_root, "m")
            shutil.rmtree(work, ignore_errors=True)
            shutil.copytree(src, work)
            problem = apply(os.path.join(work, fname), old, new, nth)
            if problem:
                results["invalid"].append(name)
                print("INVALID  %-34s %s" % (name, problem), flush=True)
                continue
            status, err = build_and_test(work, deps)
            if status == "compile":   # did not compile or link: never a kill
                kind = mutant_lists.not_built(name, err, expected)
                nobuild.append(kind)
                if kind != "expected":
                    results["compile"].append(name)
                continue
            results[status].append(name)
            if status == "survived" and name in triaged:
                print("TRIAGED  %-34s %s" % (name, triaged[name]), flush=True)
                continue
            print("%-8s %-34s %s" % (status.upper(), name, err.splitlines()[0] if err else ""), flush=True)
            if status == "killed" and name in triaged:
                print("NOTE     %s is killed but still triaged: drop its triage line" % name, flush=True)
    finally:
        shutil.rmtree(work_root, ignore_errors=True)
    total = len(mutants) - len(results["invalid"]) - len(nobuild)
    print("\n%d mutants: %d killed, %d survived, %d did not compile, %d invalid" % (
        len(mutants), len(results["killed"]), len(results["survived"]), len(results["compile"]),
        len(results["invalid"])))
    print(mutant_lists.not_built_counts(nobuild))
    if total:
        print("score: %.1f%% of compiling mutants killed" % (100.0 * len(results["killed"]) / total))
    untriaged = [n for n in results["survived"] if n not in triaged]
    if results["survived"]:
        print("survivors: %s (untriaged: %s)" % (", ".join(results["survived"]), ", ".join(untriaged) or "none"))
    if orphans and not only:
        print("%d orphaned triage lines" % len(orphans))
    return 1 if results["invalid"] or results["compile"] or untriaged or (orphans and not only) else 0


if __name__ == "__main__":
    sys.exit(main())
