#!/usr/bin/env python3
"""Mutation run for the exit engine (core/exit), as the CTest test exit_mutants.

Each line of tests/exit/exit_mutants.txt is a deliberate small fault:

    NAME ## FILE ## OLD ## NEW [## N]

OLD must occur exactly once in FILE (a path under core/exit), or N says which
occurrence (1-based). Each mutant is applied to a scratch copy (never to the
source tree), the engine alone is compiled with the C compiler, and linked
with the test's object and the libraries the build already made (named in
the configuration file CMake writes); then test_exit_engine runs. A mutant of
exit_force.c (the host's forcing scheduler, piece H2) is linked with
test_exit_force's object instead (cfg key force_obj), and that test runs;
a mutant of exit_cycle.c (the host's dated climb, B0-14) runs
test_exit_cycle (cfg key cycle_obj), test_exit_hostpath (cfg key
hostpath_obj) and test_exit_engine, and is killed if any fails; a mutant of
exit_hostpath.c (the host's path) runs test_exit_hostpath; a mutant of
exit_solo.c (the solo tree's payout procedure, solo-4) runs test_exit_solo
(cfg key solo_obj). A mutant the
test does not notice is a survivor; one that does not compile tests nothing
and is reported apart. Every survivor must be triaged in
tests/exit/exit_mutants.txt (a "# survivor: NAME why" note) or killed by a test.

The CMake targets a mutant needs built (build_needs: its tests' objects and
the libraries, as the cfg template in core/exit/CMakeLists.txt names them)
are what tools/deep-checks.py builds; if any object the chosen mutants' tests
link is missing, the run stops with NOT BUILT before any mutant, since a
mutant that cannot link kills nothing.

usage: tools/mutate-exit.py --cfg FILE [-j N] [NAME...]
Exits 1 if any mutant survived without a triage note, or did not compile or
link (NOT-COMPILED / NOT-LINKED: never a kill) unless the list marks it
"# expected not to compile NAME: why"; first the unmutated code must pass
the chosen mutants' tests ("FAIL: the unmutated ..." otherwise).
Standard library only.
"""
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXIT = os.path.join(ROOT, "core", "exit")
LIST = os.path.join(ROOT, "tests", "exit", "exit_mutants.txt")
INC = ["-I" + os.path.join(ROOT, p) for p in ("core/gazpacho/include", "core/tree/include")]
NL = chr(92) + "n"


# The test each unit is linked into and run as, by the cfg key of its object
# files (core/exit/CMakeLists.txt writes the cfg).
TEST_OBJ = {"exit_engine": "obj", "exit_force": "force_obj", "exit_cycle": "cycle_obj",
            "exit_hostpath": "hostpath_obj", "exit_solo": "solo_obj"}


def units(path):
    """The tests a mutant of PATH (a file under core/exit) runs, in order."""
    run = {"exit_force.c": ["exit_force"],
           "exit_cycle.c": ["exit_cycle", "exit_hostpath", "exit_engine"],
           "exit_hostpath.c": ["exit_hostpath"],
           "exit_solo.c": ["exit_solo"],
           "exit_engine.c": ["exit_engine"],
           "exit_bundle.c": ["exit_engine"]}
    if path not in run:   # a new file's mutants would silently run against the wrong test
        sys.exit("NOT BUILT: tools/mutate-exit.py units(): no tests named for core/exit/%s" % path)
    return run[path]


def cfg_targets(root=ROOT):
    """{cfg key: [CMake targets]}: the targets whose files each line of the
    cfg names, read from the file(GENERATE) template in core/exit/CMakeLists.txt
    (imported targets such as OpenSSL::Crypto are left out: nothing builds them)."""
    with open(os.path.join(root, "core", "exit", "CMakeLists.txt")) as f:
        text = f.read()
    m = re.search(r"file\(GENERATE OUTPUT \$\{CMAKE_CURRENT_BINARY_DIR\}/exit_mutants\.cfg CONTENT\s*\"(.*?)\"\)",
                  text, re.S)
    if not m:
        sys.exit("core/exit/CMakeLists.txt: no exit_mutants.cfg template")
    out = {}
    for line in m.group(1).splitlines():
        if "=" in line:
            key, val = line.split("=", 1)
            out[key.strip()] = [t for t in re.findall(r"\$<TARGET_(?:OBJECTS|LINKER_FILE):([\w:.-]+)>", val)
                                if "::" not in t]
    return out


def build_needs(path, reg=None, root=ROOT):
    """The CMake targets a mutant of PATH needs built before it runs: its
    tests' object files and the libraries every link takes, as the cfg
    template names them (tools/deep-checks.py builds the union over the list;
    REG, the build's registration, is not needed: the template is CMake's)."""
    t = cfg_targets(root)
    need = [x for u in units(path) for x in t.get(TEST_OBJ[u], [])] + t.get("lib", [])
    if not all(t.get(TEST_OBJ[u]) for u in units(path)):
        sys.exit("core/exit/CMakeLists.txt: the cfg names no target for %s" %
                 ", ".join(TEST_OBJ[u] for u in units(path) if not t.get(TEST_OBJ[u])))
    return list(dict.fromkeys(need))


def uses(path, reg):
    """What a mutant of PATH links that a build made, as the build's own
    exit_mutants.cfg (written by CMake at configure time) names it: its tests'
    objects and every library, [("file", path)]. build_needs reads the
    template instead; tests/tools/test_deep_checks_targets.py checks that the
    two agree."""
    cfg = config(os.path.join(reg.build, "core", "exit", "exit_mutants.cfg"))
    return [("file", p) for p in [p for u in units(path) for p in cfg[TEST_OBJ[u]]] + cfg["lib"]]


def missing_objects(mutants, cfg):
    """The object files and libraries the chosen mutants' tests link that are
    not there (a target the build did not make): each such mutant would fail
    to link, which proves nothing, so the run stops first."""
    keys = sorted({TEST_OBJ[u] for m in mutants for u in units(m[1])})
    return [p for p in [p for k in keys for p in cfg[k]] + cfg["lib"] if not os.path.exists(p)]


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


def config(path):
    if not os.path.isfile(path):
        sys.exit("NOT BUILT: no %s (configure the build first)" % path)
    cfg = {}
    with open(path) as f:
        for line in f:
            line = line.strip()
            if "=" in line:
                k, v = line.split("=", 1)
                cfg[k] = [x for x in v.split(";") if x]
    for k in ["cc", "lib"] + list(TEST_OBJ.values()):
        if not cfg.get(k):
            sys.exit("%s: no %s" % (path, k))
    return cfg


def run_one(m, cfg, only_units=None):
    """(name, verdict): "SURVIVED", "killed ...", "bad-list ...", or
    ("not compiled" | "not linked", the compiler's output). A mutant with no
    FILE (None) is the unmutated code, run against ONLY_UNITS."""
    name, path, old, new, which = m
    work = tempfile.mkdtemp(prefix="gz-mute-")
    try:
        src = os.path.join(work, "exit")
        shutil.copytree(EXIT, src)
        if path is not None:
            target = os.path.join(src, path)
            text = open(target).read()
            count = text.count(old)
            if which == 0 and count != 1:
                return name, "bad-list (%d matches)" % count
            if which and count < which:
                return name, "bad-list (%d matches)" % count
            pos = -1
            for _ in range(which or 1):
                pos = text.index(old, pos + 1)
            open(target, "w").write(text[:pos] + new + text[pos + len(old):])
        test_objs = {unit: cfg[key] for unit, key in TEST_OBJ.items()}
        cc = cfg["cc"][0]
        flags = cfg.get("flags", [])
        objs = []
        # every source of the exit core (the engine, the bundle (W3) and the forcing
        # scheduler (H2)), the mutated one among them; the test of the mutated unit
        for c in sorted(f for f in os.listdir(src) if f.endswith(".c")):
            obj = os.path.join(work, c[:-2] + ".o")
            r = subprocess.run([cc] + flags + ["-std=c11", "-O1", "-w", "-c", "-o", obj, "-I" + os.path.join(src, "include")] +
                               INC + [os.path.join(src, c)], capture_output=True)
            if r.returncode != 0:
                return name, ("not compiled", r.stderr.decode(errors="replace"))
            objs.append(obj)
        for unit in (only_units if path is None else units(path)):
            exe = os.path.join(work, "test_" + unit)
            r = subprocess.run([cc] + flags + ["-o", exe] + objs + test_objs[unit] + ["-Wl,--start-group"] + cfg["lib"] +
                               ["-Wl,--end-group", "-lpthread", "-ldl", "-lm"], capture_output=True)
            if r.returncode != 0:
                return name, ("not linked", r.stderr.decode(errors="replace"))
            try:
                r = subprocess.run([exe], capture_output=True, timeout=300)
            except subprocess.TimeoutExpired:
                return name, "killed (timeout)"
            if r.returncode != 0:
                return name, "killed"
        return name, "SURVIVED"
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    args = sys.argv[1:]
    jobs, cfg_path = 4, None
    while args[:1] in (["-j"], ["--cfg"]):
        if args[0] == "-j":
            jobs = int(args[1])
        else:
            cfg_path = args[1]
        args = args[2:]
    if not cfg_path:
        sys.exit(__doc__)
    cfg = config(cfg_path)
    mutants, triaged = load()
    if args:
        mutants = [m for m in mutants if m[0] in args]
    gone = missing_objects(mutants, cfg)
    if gone:
        print("NOT BUILT: %s (build the targets tools/mutate-exit.py build_needs names)" % ", ".join(gone))
        return 1
    if not mutants:
        print("mutants: 0")
        return 0
    expected = mutant_lists.expected_no_build(LIST)
    # The unmutated code must build and pass every test the chosen mutants
    # run, or every verdict below is the runner's, not a mutant's.
    need = sorted({u for m in mutants for u in units(m[1])})
    _, res = run_one(("baseline", None, None, None, 0), cfg, need)
    if res != "SURVIVED":
        print("FAIL: the unmutated exit tests do not pass (%s): %s" % (
            ", ".join(need), res if isinstance(res, str) else res[0] + ": " + mutant_lists.first_error(res[1])))
        return 1
    print("baseline: every test passes on the unmutated exit code (%s)" % ", ".join(need), flush=True)
    bad = 0
    counts = {}
    nobuild = []
    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        for name, res in ex.map(lambda m: run_one(m, cfg), mutants):
            if isinstance(res, tuple):   # did not compile or link: never a kill
                kind = mutant_lists.not_built(name, res[1], expected, kind=res[0])
                nobuild.append(kind)
                counts[kind] = counts.get(kind, 0) + 1
                bad += kind != "expected"
                continue
            kind = res.split()[0].rstrip(":")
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
