#!/usr/bin/env python3
"""Test that the deep checks build every target a mutant list's runner links
(tools/deep-checks.py, prep "needs"; job exitrun).

    python3 -I tests/tools/test_deep_checks_targets.py

Until 2026-12-23 the runner built a hand-kept list of CMake targets for the
exit runner that lacked the solo test (test_exit_solo, added with exit_solo.c),
so every exit_solo.c mutant of both nightly exit shards failed to link (run
51060939108): 82 a shard, none of them a kill, so the shards proved nothing.

1. For EVERY mutation tool with a list: a tool whose runner links what a
   build made (it reads a build's link.txt, or a CMake-written --cfg file)
   gets that build from the runner: its prep is "needs" or "full", never a
   hand-kept target list; and a tool with prep "needs" declares
   build_needs(FILE). For every entry of every "needs" list, every target
   build_needs names for its FILE is among the targets the runner builds,
   and is a target this tree's CMake files define.
2. prepare() hands exactly those targets to cmake --build (a stand-in
   run_logged records the command; nothing is built).
3. The check catches the old gap: against the hand-kept exit list of
   2026-12-22 (no solo test), the exit_solo.c entries are named.
4. tools/mutate-exit.py: each test it links (TEST_OBJ) is named by a target
   in the exit_mutants.cfg template; a mutant of exit_solo.c needs the solo
   test's objects; given a cfg whose objects were never built, the run stops
   at once with NOT BUILT and exit 1, before any mutant is compiled.
Standard library only; nothing is built and GitHub is not called.
"""
import contextlib
import glob
import importlib.util
import io
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
failures = []

# The exit runner's targets as tools/deep-checks.py kept them by hand until
# 2026-12-22 (the executables, whose objects the cfg names).
OLD_EXIT = ["test_exit_engine", "test_exit_force", "test_exit_cycle", "test_exit_hostpath"]
OLD_EXIT_OBJ = [t + "_obj" for t in OLD_EXIT]
# Targets defined by a dependency the build fetches (FetchContent), not by this tree.
FETCHED = {"secp256k1": "FetchContent_MakeAvailable(secp256k1-zkp)"}


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def cmake_targets(root):
    names = set()
    for f in glob.glob(os.path.join(root, "**", "CMakeLists.txt"), recursive=True) + \
            glob.glob(os.path.join(root, "cmake", "*.cmake")):
        if "/build" in os.path.relpath(f, root) or "_deps" in f:
            continue
        with open(f, errors="replace") as fh:
            text = fh.read()
        names.update(re.findall(r"\badd_(?:executable|library)\(\s*([\w.-]+)[\s)]", text))
        # foreach(VAR a b c) ... add_executable(test_${VAR} ...) ... endforeach()
        for var, items, body in re.findall(r"\bforeach\(\s*(\w+)\s+([^)]*)\)(.*?)\bendforeach\b", text, re.S):
            words = [w for w in items.split() if "$" not in w and w not in ("IN", "LISTS", "ITEMS")]
            for pre, post in re.findall(r"\badd_(?:executable|library)\(\s*([\w.-]*)\$\{%s\}([\w.-]*)" % var, body):
                names.update(pre + w + post for w in words)
    top = open(os.path.join(root, "CMakeLists.txt")).read()
    names.update(t for t, mark in FETCHED.items() if mark in top)
    return names


def reads_build(dc, tool):
    """Whether the tool's runner links files a build made that it does not
    build itself."""
    t = dc.TOOLS[tool]
    text = open(os.path.join(ROOT, t["script"]), encoding="utf-8").read()
    builds_itself = '"cmake", "--build"' in text or "'cmake', '--build'" in text
    return ("link.txt" in text or "--cfg" in t.get("cmd", [])) and not builds_itself


def uncovered(dc, tool, built):
    """[(list file, line, FILE, missing targets)]: the entries of TOOL's list
    whose build_needs names a target not in BUILT."""
    t = dc.TOOLS[tool]
    mod = dc.load_module(os.path.join(ROOT, t["script"]), "chk_" + tool.replace("-", "_"))
    out = []
    for e in dc.list_entries(ROOT, tool):
        if "error" in e:
            continue
        rel = os.path.relpath(e["path"], t["base"]) if t["base"] else e["path"]
        miss = [x for x in mod.build_needs(rel) if x not in built]
        if miss:
            out.append((e["list"], e["line"], rel, miss))
    return out


def main():
    dc = load("deep_checks", os.path.join(ROOT, "tools", "deep-checks.py"))
    defined = cmake_targets(ROOT)
    check(len(defined) > 50 and "test_exit_solo_obj" in defined, "the tree's CMake targets are read (%d)" % len(defined))

    # 1. every list
    listed = [tool for tool, t in dc.TOOLS.items() if t.get("list")]
    check(len(listed) >= 15, "%d mutation tools have a list" % len(listed))
    for tool in listed:
        t = dc.TOOLS[tool]
        prep = t.get("prep")
        check(not isinstance(prep, list), "%s: no hand-kept target list in the runner (prep %r)" % (tool, prep))
        if reads_build(dc, tool):
            check(prep in ("needs", "full"), "%s links what a build made: the runner builds it (prep %r)" % (tool, prep))
        if prep != "needs":
            continue
        mod = dc.load_module(os.path.join(ROOT, t["script"]), "chk_" + tool.replace("-", "_"))
        check(callable(getattr(mod, "build_needs", None)), "%s: %s declares build_needs" % (tool, t["script"]))
        built = dc.build_targets(ROOT, tool)
        entries = [e for e in dc.list_entries(ROOT, tool) if "error" not in e]
        check(entries and built, "%s: %d entries, the runner builds %s" % (tool, len(entries), " ".join(built)))
        gaps = uncovered(dc, tool, built)
        check(not gaps, "%s: every entry's targets are built%s" % (
            tool, "" if not gaps else ": " + "; ".join("%s:%d %s needs %s" % (l, n, f, ", ".join(m))
                                                       for l, n, f, m in gaps[:5])))
        unknown = [x for x in built if x not in defined]
        check(not unknown, "%s: every target is defined by the CMake files%s" % (
            tool, "" if not unknown else " (not: %s)" % ", ".join(unknown)))

    # 2. prepare() builds exactly those targets
    calls = []

    def fake_run(cmd, log, deadline, cwd=None, env=None):
        calls.append(cmd)
        return 0
    saved = dc.run_logged
    dc.run_logged = fake_run
    try:
        for tool in [x for x in listed if dc.TOOLS[x].get("prep") == "needs"]:
            calls.clear()
            work = tempfile.mkdtemp(prefix="gz-dct-")
            try:
                dc.prepare(ROOT, work, "needs", io.StringIO(), 0, 2, tool)
            finally:
                shutil.rmtree(work, ignore_errors=True)
            b = [c for c in calls if "--build" in c]
            got = b[0][b[0].index("--target") + 1:] if b and "--target" in b[0] else None
            check(got == dc.build_targets(ROOT, tool), "%s: prepare() builds %s" % (tool, got))
    finally:
        dc.run_logged = saved

    # 3. the old exit gap is caught
    gaps = uncovered(dc, "exit", OLD_EXIT_OBJ + dc.build_targets(ROOT, "exit")[1:6])
    solo = [g for g in gaps if g[2] == "exit_solo.c"]
    check(solo and all(g[2] == "exit_solo.c" for g in gaps),
          "the hand-kept exit list of 2026-12-22 misses the exit_solo.c entries (%d named)" % len(solo))
    check("test_exit_solo_obj" in dc.build_targets(ROOT, "exit"), "the exit runner now builds test_exit_solo_obj")

    # 4. tools/mutate-exit.py
    me = load("mutate_exit", os.path.join(ROOT, "tools", "mutate-exit.py"))
    ct = me.cfg_targets(ROOT)
    for unit, key in me.TEST_OBJ.items():
        check(bool(ct.get(key)) and all(x in defined for x in ct[key]),
              "mutate-exit: %s's objects (%s) come from a defined target: %s" % (unit, key, ct.get(key)))
    check("test_exit_solo_obj" in me.build_needs("exit_solo.c"), "mutate-exit: an exit_solo.c mutant needs test_exit_solo_obj")
    check(set(me.build_needs("exit_cycle.c")) >= {"test_exit_cycle_obj", "test_exit_hostpath_obj", "test_exit_engine_obj"},
          "mutate-exit: an exit_cycle.c mutant needs the cycle, hostpath and engine objects")
    with tempfile.TemporaryDirectory(prefix="gz-dct-") as d:
        cfg = os.path.join(d, "exit_mutants.cfg")
        with open(cfg, "w") as f:
            f.write("cc=/bin/false\nflags=\nlib=%s\n" % os.path.join(d, "lib.a"))
            for key in me.TEST_OBJ.values():
                f.write("%s=%s\n" % (key, os.path.join(d, key + ".o")))
        names = []
        for e in dc.list_entries(ROOT, "exit"):
            if "error" not in e and e["path"].endswith("exit_solo.c"):
                names.append(e["name"])
                break
        check(bool(names), "the exit list has an exit_solo.c mutant")
        r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "mutate-exit.py"), "--cfg", cfg] + names[:1],
                           capture_output=True, text=True, timeout=120)
        check(r.returncode == 1 and "NOT BUILT" in r.stdout and "solo_obj.o" in r.stdout
              and "no-link" not in r.stdout and "no-compile" not in r.stdout,
              "mutate-exit: objects never built stop the run with NOT BUILT, exit 1 (%d: %s)" % (
                  r.returncode, (r.stdout + r.stderr).strip()[-200:]))

    print("%d failures" % len(failures))
    return 1 if failures else 0


if __name__ == "__main__":
    with contextlib.suppress(BrokenPipeError):
        sys.exit(main())
