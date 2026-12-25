#!/usr/bin/env python3
"""Mutation run for the tower's rules (core/tower, program/tower and signer/tower.c).

Each line of tests/tower/tower_mutants.txt is a deliberate small fault:

    NAME ## FILE ## OLD ## NEW [## N]

OLD must occur exactly once in FILE (a path under the repository root), or N
says which occurrence (1-based). "\\n" in OLD or NEW is a newline.

What is compiled and linked comes from the CMake registration of a configured
build (tools/mutant_build.py), never from a table here. For each test the
tool runs (TESTS: registered CTest names), its program P is the target the
test runs; the libraries of this tree in P's closure that hold a FILE of the
list (any entry) are compiled by hand, from a scratch copy (never the source
tree), each source with its own target's include folders, definitions and
C dialect, together with P's own sources; P is linked with those objects and
the rest of its own link line as CMake wrote it (the other libraries,
prebuilt in the build, and libsecp256k1, libsodium, OpenSSL), and run with
its registered arguments. A mutant no test notices is a survivor. Mutants
are compiled with warnings off (-w): a mutant that leaves a parameter
unused, for example, builds here although the project's GZ_WERROR build
would refuse it.

The build is --build DIR (never another one when given), else GZ_BUILD,
else build-rel in the repository; build the targets build_needs names there
first (the tests' programs, whose link lines are read). A missing link input
stops the run with NOT BUILT; the unmutated code must pass every test first
("FAIL: the unmutated tower does not pass ..."). A mutant that does not
compile or link is NOT-COMPILED / NOT-LINKED, never caught, and fails the
run unless the list marks it "# expected not to compile NAME: why".

usage: tools/mutate-tower.py [--check] [--build DIR] [-j N] [NAME...]
--check only confirms that every listed OLD still applies. Prints one line
per mutant and the counts; exits 1 if any survived, did not compile or
link, or no longer applies. Standard library only.
"""
import concurrent.futures
import os
import shutil
import subprocess
import sys
import tempfile
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_build  # noqa: E402
import mutant_lists  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIST = os.path.join(ROOT, "tests", "tower", "tower_mutants.txt")
# The tests a mutant runs against (the test plan; registered CTest names). What
# each one compiles and links is read from the build's registration (plan()).
TESTS = ["tower_lib", "tower_engine", "tower_sched", "tower_store", "rev2nd184", "tower_wire", "tower_vectors",
         "tower_member", "tower_serve", "signer_tower"]
LIMIT = 300
CC = os.environ.get("CC", "cc")
NL_MARK = chr(92) + "n"


def registry(build):
    """The registration of the build: BUILD when given, else GZ_BUILD, else
    build-rel in the repository."""
    for b in ([build] if build else [os.environ.get("GZ_BUILD", ""), os.path.join(ROOT, "build-rel")]):
        if b and os.path.isdir(b):
            return mutant_build.Registry(b)
    sys.exit("NOT BUILT: mutate-tower: no configured build directory (--build DIR or GZ_BUILD)")


def listed_files():
    """Every FILE the list mutates (all entries)."""
    return sorted({m[1] for m in load()})


def build_needs(path, reg):
    """The CMake targets a mutant of PATH needs built first (tools/deep-checks.py
    builds them): the programs of TESTS, whose link lines (and the archives on
    them) the run reads."""
    return reg.targets_of_tests(TESTS)


def uses(path, reg):
    """What a mutant of PATH runs: every test of TESTS (its program's link line)."""
    return [("test", t) for t in TESTS]


def _libraries(reg, prog):
    """The static libraries of this tree in PROG's closure, in order."""
    return [t for t in reg.closure(prog)[1:] if reg.targets[t].get("type") == "STATIC_LIBRARY"
            and reg.sources(t, deps=False)]


def plan(reg, files=None):
    """{test: {"program", "hand" (libraries compiled by hand: those holding a
    listed FILE), "prebuilt" (the other libraries of this tree, linked from the
    build), "sources" [(source, owning target)], "link" (P's link line less
    the hand libraries' archives), "args"}} for every test of TESTS."""
    files = set(listed_files() if files is None else files)
    out = {}
    for t in TESTS:
        prog = reg.program(t)
        libs = _libraries(reg, prog)
        hand = [lib for lib in libs if set(reg.sources(lib, deps=False)) & files]
        drop = {reg.path(lib) for lib in hand}
        srcs = [(x, prog) for x in reg.sources(prog, deps=False)]
        srcs += [(x, lib) for lib in hand for x in reg.sources(lib, deps=False)]
        out[t] = {"program": prog, "hand": hand, "prebuilt": [lib for lib in libs if lib not in hand],
                  "sources": srcs, "link": [w for w in reg.link_inputs(prog) if w not in drop],
                  "args": reg.test(t)["argv"][1:]}
    return out


def compiles(path, reg):
    """[(test, [sources compiled by hand], [libraries of this tree linked prebuilt])]: what plan() gives."""
    return [(t, [x for x, _ in p["sources"]], p["prebuilt"]) for t, p in plan(reg).items()]


def flags(reg, owner, work):
    """The flags a source of OWNER is compiled with: its C dialect, -O1 -w,
    its include folders (those of the source tree in the scratch copy WORK)
    and its definitions."""
    std = "-std=c11"
    for cg in reg.targets[owner].get("compileGroups", []):
        for f in cg.get("compileCommandFragments", []):
            for w in f["fragment"].split():
                if w.startswith("-std="):
                    std = w
    out = [std, "-O1", "-w"]
    for i in reg.includes(owner):
        if i.startswith(reg.source + os.sep) and not reg.in_build(i):
            i = os.path.join(work, os.path.relpath(i, reg.source))
        out.append("-I" + i)
    return out + ["-D" + d for d in reg.defines(owner)]


def copy_roots(reg, pl):
    """The folders of the source tree a run copies: those of every source
    compiled and every include folder of the source tree, outermost only."""
    dirs = set()
    for p in pl.values():
        for x, owner in p["sources"]:
            dirs.add(os.path.dirname(x))
            for i in reg.includes(owner):
                if i.startswith(reg.source + os.sep) and not reg.in_build(i):
                    dirs.add(os.path.relpath(i, reg.source))
    roots = []
    for d in sorted(dirs, key=lambda d: (d.count("/"), d)):
        if not any(d == r or d.startswith(r + "/") for r in roots):
            roots.append(d)
    return roots


def load():
    out = []
    for where, line in mutant_lists.lines(LIST, encoding=None):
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


def apply(text, old, new, which):
    count = text.count(old)
    if count == 0 or (which == 0 and count != 1) or which > count:
        return None, count
    at = -1
    for _ in range(which or 1):
        at = text.index(old, at + 1)
    return text[:at] + new + text[at + len(old):], count


def run_one(mutant, reg, pl, roots):
    """(name, verdict, detail): "caught", "SURVIVED", "BAD-LIST", or "not
    compiled" / "not linked" with the compiler's output as detail. A mutant
    with no FILE (None) is the unmutated code."""
    name, path, old, new, which = mutant
    work = tempfile.mkdtemp(prefix="gz-twmut-")
    try:
        for r in roots:
            shutil.copytree(os.path.join(reg.source, r), os.path.join(work, r))
        if path is not None:
            target = os.path.join(work, path)
            if not os.path.exists(target):
                return name, "BAD-LIST", "%s is compiled into no test" % path
            with open(target) as f:
                text, count = apply(f.read(), old, new, which)
            if text is None:
                return name, "BAD-LIST", "OLD occurs %d times in %s" % (count, path)
            with open(target, "w") as f:
                f.write(text)
        objs = {}
        for test, p in pl.items():
            mine = []
            for src, owner in p["sources"]:
                key = (src, owner)
                if key not in objs:
                    obj = os.path.join(work, "o", owner, src + ".o")
                    os.makedirs(os.path.dirname(obj), exist_ok=True)
                    r = subprocess.run([CC] + flags(reg, owner, work) + ["-c", os.path.join(work, src), "-o", obj],
                                       capture_output=True, text=True)
                    if r.returncode != 0:
                        return name, "not compiled", "%s: %s" % (test, r.stderr)
                    objs[key] = obj
                mine.append(objs[key])
            exe = os.path.join(work, "t_" + test)
            libs = [w for w in p["link"] if not w.startswith("-")]
            opts = [w for w in p["link"] if w.startswith("-")]
            r = subprocess.run([CC, "-o", exe] + mine + ["-Wl,--start-group"] + libs + ["-Wl,--end-group"] + opts +
                               ["-lpthread"], capture_output=True, text=True)
            if r.returncode != 0:
                return name, "not linked", "%s: %s" % (test, r.stderr)
            cwd = os.path.join(work, "run_" + test)
            os.makedirs(cwd)
            try:
                ran = subprocess.run([exe] + p["args"], capture_output=True, timeout=LIMIT, cwd=cwd)
                if ran.returncode != 0:
                    return name, "caught", test
            except subprocess.TimeoutExpired:
                return name, "caught", test + " (hung)"
        return name, "SURVIVED", ""
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    args = sys.argv[1:]
    jobs, check, build = 2, False, ""
    while args[:1] in (["-j"], ["--check"], ["--build"]):
        if args[0] == "--check":
            check, args = True, args[1:]
        elif args[0] == "--build":
            build, args = args[1], args[2:]
        else:
            jobs, args = int(args[1]), args[2:]
    mutants = [m for m in load() if not args or m[0] in args]
    names = [m[0] for m in mutants]
    if len(set(names)) != len(names):
        sys.exit("tower_mutants.txt: a name is used twice")
    if check:
        bad = 0
        for name, path, old, new, which in mutants:
            with open(os.path.join(ROOT, path)) as f:
                text, count = apply(f.read(), old, new, which)
            if text is None:
                bad += 1
                print("BAD-LIST   %-34s OLD occurs %d times in %s" % (name, count, path))
        print("%d mutants: %d apply, %d do not" % (len(mutants), len(mutants) - bad, bad))
        return 1 if bad else 0
    reg = registry(build)
    pl = plan(reg)
    gone = sorted({w for p in pl.values() for w in p["link"] if os.path.isabs(w) and not os.path.exists(w)})
    if gone:
        print("NOT BUILT: %s (build the targets build_needs names: %s)" % (
            ", ".join(gone[:5]), " ".join(build_needs(None, reg))), flush=True)
        return 1
    roots = copy_roots(reg, pl)
    # The unmutated code must build and pass every test, or every verdict
    # below is the runner's, not a mutant's (27 to 29 of 66 once "did not
    # compile" for a header the runner did not copy).
    _, verdict, detail = run_one(("baseline", None, None, None, 0), reg, pl, roots)
    if verdict != "SURVIVED":
        print("FAIL: the unmutated tower does not pass: %s %s" % (verdict, mutant_lists.first_error(detail)), flush=True)
        return 1
    print("baseline: every test passes on the unmutated tower", flush=True)
    expected = mutant_lists.expected_no_build(LIST)
    counts, nobuild = {}, []
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        for name, verdict, detail in pool.map(lambda m: run_one(m, reg, pl, roots), mutants):
            if verdict in ("not compiled", "not linked"):   # tests nothing: never caught
                verdict = mutant_lists.not_built(name, detail, expected, kind=verdict)
                nobuild.append(verdict)
            else:
                print("%-10s %-34s %s" % (verdict, name, detail), flush=True)
            counts[verdict] = counts.get(verdict, 0) + 1
    print("%d mutants: %d caught, %d survived, %d did not compile or link, %d bad list entries" % (
        len(mutants), counts.get("caught", 0), counts.get("SURVIVED", 0),
        counts.get("not compiled", 0) + counts.get("not linked", 0), counts.get("BAD-LIST", 0)))
    print(mutant_lists.not_built_counts(nobuild))
    return 0 if counts.get("caught", 0) + counts.get("expected", 0) == len(mutants) else 1


if __name__ == "__main__":
    sys.exit(main())
