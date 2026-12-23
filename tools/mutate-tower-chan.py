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

Build the target test_channel_blob in the build directory first.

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


def build_needs(path):
    """The CMake targets a mutant of PATH needs built first (tools/deep-checks.py
    builds them): test_channel_blob, whose object and link line toolchain reads."""
    return ["test_channel_blob"]


def build_dir(arg):
    for b in (arg, os.environ.get("GZ_BUILD", ""), os.path.join(ROOT, "build-rel")):
        if b and os.path.exists(os.path.join(b, "core", "channel", "test_channel_blob")):
            return os.path.abspath(b)
    sys.exit("mutate-tower-chan: no build directory with core/channel/test_channel_blob (set GZ_BUILD)")


def toolchain(b):
    """(compile flags for chan.c, the test's link inputs with the mutated
    object in place of libgazpacho_tower_chan.a)."""
    with open(os.path.join(b, "core", "tower", "CMakeFiles", "gazpacho_tower_chan.dir", "flags.make")) as f:
        inc = []
        for line in f:
            if line.startswith("C_INCLUDES") or line.startswith("C_DEFINES"):
                inc += shlex.split(line.split("=", 1)[1])
    chdir = os.path.join(b, "core", "channel")
    with open(os.path.join(chdir, "CMakeFiles", "test_channel_blob.dir", "link.txt")) as f:
        toks = shlex.split(f.read())
    inputs = []
    for t in toks:
        if t.endswith(".o") or t.endswith(".a") or t.endswith(".so") or t.startswith("-l") or t == "-lm":
            p = t if (t.startswith("-l") or os.path.isabs(t)) else os.path.normpath(os.path.join(chdir, t))
            inputs.append(p)
    if not any(p.endswith("libgazpacho_tower_chan.a") for p in inputs):
        sys.exit("mutate-tower-chan: the test's link line does not hold libgazpacho_tower_chan.a")
    return inc, inputs


def run_one(m, inc, inputs, text):
    name, _, old, new, nth = m
    mutated = apply(text, old, new, nth)
    if mutated is None:
        return name, "stale"
    with tempfile.TemporaryDirectory(prefix="gzmut-") as d:
        src = os.path.join(d, "chan.c")
        obj = os.path.join(d, "chan.o")
        exe = os.path.join(d, "t")
        with open(src, "w") as f:
            f.write(mutated)
        if subprocess.run([CC, "-std=c11", "-O1", "-w", "-c", src, "-o", obj] + inc,
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode:
            return name, "no-compile"
        link = [obj if p.endswith("libgazpacho_tower_chan.a") else p for p in inputs]
        if subprocess.run([CC, "-o", exe] + link + ["-lpthread"],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode:
            return name, "no-compile"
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
    b = build_dir(bdir)
    inc, inputs = toolchain(b)
    res = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
        for name, how in ex.map(lambda m: run_one(m, inc, inputs, text), muts):
            res[name] = how
            print("%-28s %s" % (name, how), flush=True)
    counts = {}
    for how in res.values():
        counts[how] = counts.get(how, 0) + 1
    print("total %d: %s" % (len(res), ", ".join("%s %d" % kv for kv in sorted(counts.items()))))
    return 0 if set(res.values()) <= {"killed"} else 1


if __name__ == "__main__":
    sys.exit(main())
