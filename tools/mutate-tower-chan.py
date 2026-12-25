#!/usr/bin/env python3
"""Mutation run for a channel's blobs (core/tower/chan.c, SL2-B7).

Each line of tests/tower/tower_chan_mutants.txt (and of the .txt files in
tests/tower/tower_chan_mutants.d/, tools/mutant_lists.py) is a deliberate
small fault:

    NAME ## FILE ## OLD ## NEW [## N]

OLD must occur exactly once in FILE, or N says which occurrence (1-based).
"\\n" in OLD or NEW is a newline. The test it must be caught by,
tests/channel/test_channel_blob.c, runs the channel simulator, so it links
most of the project: this tool takes the test's object file and its link
line from a configured and built build directory (--build DIR, or
GZ_BUILD; else build-rel in the repository), compiles the mutated chan.c
alone into a scratch folder (never the source tree), links it in place of
libgazpacho_tower_chan.a and runs the test. A mutant the test does not
notice is a survivor; one that does not compile is reported apart. Mutants
compile with warnings off (-w).

Build the targets build_needs names (the program of the registered test
channel_blob) in the build directory first; the unmutated file must pass
first ("FAIL: the unmutated ..."). A mutant that does not compile or link is
NOT-COMPILED / NOT-LINKED, never a kill, and fails the run unless the list
marks it "# expected not to compile NAME: why".

usage: tools/mutate-tower-chan.py [--check] [--build DIR] [-j N] [NAME...]
--check only confirms that every listed OLD still applies. Exits 1 if any
mutant survived, did not compile, or no longer applies. Standard library
only.
"""
import concurrent.futures
import os
import shlex
import subprocess
import sys
import tempfile

sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_build  # noqa: E402
import mutant_lists  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIST = os.path.join(ROOT, "tests", "tower", "tower_chan_mutants.txt")
SRC = "core/tower/chan.c"
CC = os.environ.get("CC", "cc")
NL_MARK = chr(92) + "n"
TIMEOUT = 120


def load():
    """Every mutant of the list and its folder: (name, file, old, new, n)."""
    out = []
    for where, line in mutant_lists.lines(LIST):
        line = line.rstrip("\n")
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        parts = [p.strip() for p in line.split(" ## ")]
        if len(parts) not in (4, 5):
            sys.exit("%s: not NAME ## FILE ## OLD ## NEW [## N]" % where)
        name, path, old, new = parts[:4]
        nth = int(parts[4]) if len(parts) == 5 else 0
        out.append((name, path, old.replace(NL_MARK, "\n"), new.replace(NL_MARK, "\n"), nth))
    return out


def apply(text, old, new, nth):
    count = text.count(old)
    if nth == 0:
        if count != 1:
            return None
        return text.replace(old, new, 1)
    if nth > count:
        return None
    at = -1
    for _ in range(nth):
        at = text.index(old, at + 1)
    return text[:at] + new + text[at + len(old):]


# The registered test a mutant must be caught by (core/channel/CMakeLists.txt):
# its program's link line, with the mutated object in place of the library.
TEST = "channel_blob"
LIBRARY = "gazpacho_tower_chan"


def flags_file(reg):
    """The compile flags CMake wrote for LIBRARY (toolchain reads them)."""
    return os.path.join(os.path.dirname(reg.path(LIBRARY)), "CMakeFiles", LIBRARY + ".dir", "flags.make")


def uses(path, reg):
    """What a mutant of PATH runs and reads from the build: the registered
    test TEST (its program's object and link line, every archive on it) and
    LIBRARY's compile flags."""
    return [("test", TEST), ("file", flags_file(reg))]


def build_needs(path, reg):
    """The CMake targets a mutant of PATH needs built first (tools/deep-checks.py
    builds them): those that make what uses() names."""
    return list(dict.fromkeys(reg.targets_of_tests([TEST]) + reg.targets_of_paths([flags_file(reg)], "flags")))


def program(reg):
    """The program TEST runs (a file in the build), from the registration."""
    argv = reg.test(TEST)["argv"]
    if not argv or reg.target_of(argv[0]) is None:
        sys.exit("NOT BUILT: the test %s runs %r, which no CMake target makes" % (TEST, argv[:1]))
    return argv[0]


def build_dir(arg):
    """The build: --build DIR when given (never another one), else GZ_BUILD,
    else build-rel in the repository; the program of TEST must be there."""
    for b in ([arg] if arg else [os.environ.get("GZ_BUILD", ""), os.path.join(ROOT, "build-rel")]):
        if b and os.path.isdir(b):
            reg = mutant_build.Registry(b)
            exe = program(reg)
            if not os.path.exists(exe):
                sys.exit("NOT BUILT: %s (build the targets build_needs names: %s)" % (
                    exe, " ".join(build_needs(SRC, reg))))
            return os.path.abspath(b), reg
    sys.exit("mutate-tower-chan: no build directory with the program of %s (set GZ_BUILD)" % TEST)


def toolchain(b, reg):
    """(compile flags for chan.c, the test's link inputs with the mutated
    object in place of libgazpacho_tower_chan.a)."""
    with open(flags_file(reg)) as f:
        inc = []
        for line in f:
            if line.startswith("C_INCLUDES") or line.startswith("C_DEFINES"):
                inc += shlex.split(line.split("=", 1)[1])
    exe = program(reg)
    chdir = os.path.dirname(exe)
    with open(os.path.join(chdir, "CMakeFiles", reg.target_of(exe) + ".dir", "link.txt")) as f:
        toks = shlex.split(f.read())
    inputs = []
    for t in toks:
        if t.endswith(".o") or t.endswith(".a") or t.endswith(".so") or t.startswith("-l") or t == "-lm":
            p = t if (t.startswith("-l") or os.path.isabs(t)) else os.path.normpath(os.path.join(chdir, t))
            inputs.append(p)
    if not any(p.endswith("libgazpacho_tower_chan.a") for p in inputs):
        sys.exit("NOT BUILT: mutate-tower-chan: the test's link line does not hold libgazpacho_tower_chan.a")
    return inc, inputs


def run_one(m, inc, inputs, text):
    """(name, verdict): "killed", "SURVIVED", "stale", or ("not compiled" |
    "not linked", the compiler's output). A mutant with OLD None is the
    unmutated file."""
    name, _, old, new, nth = m
    mutated = text if old is None else apply(text, old, new, nth)
    if mutated is None:
        return name, "stale"
    with tempfile.TemporaryDirectory(prefix="gzmut-") as d:
        src = os.path.join(d, "chan.c")
        obj = os.path.join(d, "chan.o")
        exe = os.path.join(d, "t")
        with open(src, "w") as f:
            f.write(mutated)
        r = subprocess.run([CC, "-std=c11", "-O1", "-w", "-c", src, "-o", obj] + inc, capture_output=True, text=True)
        if r.returncode:
            return name, ("not compiled", r.stderr)
        link = [obj if p.endswith("libgazpacho_tower_chan.a") else p for p in inputs]
        r = subprocess.run([CC, "-o", exe] + link + ["-lpthread"], capture_output=True, text=True)
        if r.returncode:
            return name, ("not linked", r.stderr)
        try:
            r = subprocess.run([exe], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=TIMEOUT)
            return name, "killed" if r.returncode else "SURVIVED"
        except subprocess.TimeoutExpired:
            return name, "killed"


def main():
    args = sys.argv[1:]
    check = "--check" in args
    jobs, bdir, names = 2, "", []
    i = 0
    while i < len(args):
        a = args[i]
        if a == "--check":
            pass
        elif a == "-j":
            jobs = max(1, min(3, int(args[i + 1])))
            i += 1
        elif a == "--build":
            bdir = args[i + 1]
            i += 1
        else:
            names.append(a)
        i += 1
    muts = load()
    for m in muts:
        if m[1] != SRC:
            sys.exit("mutate-tower-chan: %s: this tool mutates %s only" % (m[0], SRC))
    if names:
        muts = [m for m in muts if m[0] in names]
    with open(os.path.join(ROOT, SRC)) as f:
        text = f.read()
    if check:
        bad = [m[0] for m in muts if apply(text, m[2], m[3], m[4]) is None]
        for n in bad:
            print("stale", n)
        print("%d mutants, %d stale" % (len(muts), len(bad)))
        return 1 if bad else 0
    b, reg = build_dir(bdir)
    inc, inputs = toolchain(b, reg)
    gone = [p for p in inputs if os.path.isabs(p) and not os.path.exists(p)]
    if gone:
        print("NOT BUILT: %s (build the targets build_needs names)" % ", ".join(gone[:5]))
        return 1
    # The unmutated file must compile, link and pass, or every verdict below
    # is the runner's, not a mutant's.
    _, how = run_one(("baseline", SRC, None, None, 0), inc, inputs, text)
    if how != "SURVIVED":
        print("FAIL: the unmutated %s does not pass %s: %s" % (
            SRC, TEST, how if isinstance(how, str) else how[0] + ": " + mutant_lists.first_error(how[1])))
        return 1
    print("baseline: every test passes on the unmutated %s (%s)" % (SRC, TEST), flush=True)
    expected = mutant_lists.expected_no_build(LIST)
    res, nobuild = {}, []
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
        for name, how in ex.map(lambda m: run_one(m, inc, inputs, text), muts):
            if isinstance(how, tuple):   # did not compile or link: never a kill
                how = mutant_lists.not_built(name, how[1], expected, kind=how[0])
                nobuild.append(how)
            else:
                print("%-28s %s" % (name, how), flush=True)
            res[name] = how
    counts = {}
    for how in res.values():
        counts[how] = counts.get(how, 0) + 1
    print("total %d: %s" % (len(res), ", ".join("%s %d" % kv for kv in sorted(counts.items()))))
    print(mutant_lists.not_built_counts(nobuild))
    return 0 if set(res.values()) <= {"killed", "expected"} else 1


if __name__ == "__main__":
    sys.exit(main())
