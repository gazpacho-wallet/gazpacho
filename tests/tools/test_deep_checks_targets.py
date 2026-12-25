#!/usr/bin/env python3
"""Test that every mutation runner builds what its tests need, read from the
CMake registration, and that this test would see a target left out (job
exitrun; fix round 1 of #380, M2 of both reviews).

    python3 -I tests/tools/test_deep_checks_targets.py BUILD

BUILD: a configured build of this tree (CTest passes its own). Nothing is
built and GitHub is not called.

Until 2026-12-23 the runner built a hand-kept list of CMake targets for the
exit runner that lacked the solo test, so every exit_solo.c mutant of both
nightly exit shards failed to link (run 51060939108) and proved nothing. The
first version of this test compared each runner's build_needs with the union
of the same build_needs, so it could not fail: review (a) removed 7 targets
from the runners and it refused 2.

The oracle here is independent of build_needs. This file reads the
registration itself (its own readers of BUILD's CTestTestfile.cmake files
and of CMake's file API code model; not tools/mutant_build.py), and asks each
runner only what it runs: uses(FILE, reg), the registered tests, commands
and build files it runs or links for a mutant of FILE (its run code is built
on the same data), and, for a runner that compiles by hand, compiles(FILE,
reg), the sources it compiles for each test.

1. Every mutation tool with a list: either it builds no chosen set of
   targets (storage, s5s6, lock-program build the whole tree, lock compiles
   its one file and test), or it declares build_needs and uses, and for
   EVERY entry of its list the targets build_needs names are exactly the
   targets that make what uses() names (a test's program and the build
   files it takes, the objects and libraries the exit cfg names, a link
   line's target). A test it names must be registered; a program or file in
   the build that no target makes is refused. The api runner must run every
   test labelled api (review (a) M3: test_api_positions was not built).
2. A runner that compiles by hand: for every test it names, the sources it
   compiles plus those of the libraries it links prebuilt are exactly the C
   sources of the test program's targets in this tree, and the entry's FILE
   is among those compiled whenever the program holds it (no mutant runs
   against a program that does not contain it).
3. The parametrised negative test: for every runner, each target its
   build_needs names over its list is removed in turn, and each source a
   hand-compiling runner compiles for a test is removed in turn; the check
   must refuse every one. Plus the reviewers' own edits: exit without
   test_exit_force_obj or secp256k1, tower without test_tower_member,
   tower-chan building test_channel, net with no needs, the api runner's
   old hand list, the exit list of 2026-12-22.
4. signing and signing-rules: tools/deep-checks.py has no fallback table;
   tools/signing-mutants.py's build_needs is exactly the targets of the
   programs it runs (RUNS), each removal refused; a tool naming neither
   stops the shard with a line broken_runner() knows.
5. prepare() configures, then hands exactly build_targets() to cmake --build
   (a stand-in records the commands).
6. tools/mutant_lists.py: "# expected not to compile NAME: why" lines; a
   build failure is "not compiled" or "not linked", printed NOT-COMPILED /
   NOT-LINKED, never a kill; every list runner reports its build failures
   through not_built (none counts one as killed: keys' "killed by the
   compiler" and net's "(build)" kills are gone).
7. tools/mutate-exit.py, given objects that were never built, stops with
   NOT BUILT and exit 1 before any mutant is compiled.
Standard library only.
"""
import contextlib
import glob
import importlib.util
import io
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
failures = []

# The exit runner's targets as tools/deep-checks.py kept them by hand until 2026-12-22.
OLD_EXIT = ["test_exit_engine_obj", "test_exit_force_obj", "test_exit_cycle_obj", "test_exit_hostpath_obj"]
# The api runner's hand-kept TARGETS until fix round 1 of #380 (no test_api_positions).
OLD_API = ["test_api_json", "test_api_status", "test_api_server", "test_api_peer", "gz-api-fake",
           "fuzz_api_http", "fuzz_api_json"]
# The runners that build no chosen set of targets, and why.
# How each runner that declares build_needs gets its build: "needs" (the
# runner reads the shared build deep-checks.py prepares) or None (it builds
# a copy of its own from build_needs).
PREP = {"chain-watch": "needs", "net": "needs", "exit": "needs", "funding": "needs", "tower": "needs",
        "tower-chan": "needs", "tree": None, "node": None, "api": None, "keys": None, "signer": None, "onion": None}
WHOLE = {"storage": "builds the whole tree (prep full); its sources come from its CMakeLists.txt",
         "s5s6": "builds the whole configured tree and runs ctest -R",
         "lock-program": "builds the whole configured tree and runs ctest -R",
         "lock": "compiles core/lock/idle_lock.c and its one test itself"}


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


# --- this test's own reading of the registration ----------------------------------

class Oracle:
    """BUILD's tests (CTestTestfile.cmake) and targets (file API code model),
    read here, not through tools/mutant_build.py."""

    def __init__(self, build):
        self.build = os.path.abspath(build)
        self.tests = {}
        for f in glob.glob(os.path.join(self.build, "**", "CTestTestfile.cmake"), recursive=True):
            if "/_deps/" in f:
                continue
            for line in open(f, errors="replace"):
                line = re.sub(r"\[(=*)\[(.*?)\]\1\]", lambda m: shlex.quote(m.group(2)), line.strip())
                m = re.match(r"(add_test|set_tests_properties)\((.*)\)$", line)
                if not m:
                    continue
                w = shlex.split(m.group(2))
                if m.group(1) == "add_test":
                    self.tests.setdefault(w[0], {"argv": w[1:], "labels": []})
                elif "PROPERTIES" in w:
                    k = w.index("PROPERTIES")
                    props = dict(zip(w[k + 1::2], w[k + 2::2]))
                    for n in w[:k]:
                        if n in self.tests and "LABELS" in props:
                            self.tests[n]["labels"] = props["LABELS"].split(";")
        reply = os.path.join(self.build, ".cmake", "api", "v1", "reply")
        idx = sorted(glob.glob(os.path.join(reply, "index-*.json")))
        if not idx:
            raise SystemExit("FAIL: %s has no CMake code model" % self.build)
        index = json.load(open(idx[-1]))
        cm = next(o["jsonFile"] for o in index["objects"] if o["kind"] == "codemodel")
        model = json.load(open(os.path.join(reply, cm)))
        self.source = os.path.abspath(model["paths"]["source"])
        raw = {}
        for t in model["configurations"][0]["targets"]:
            raw[t["id"]] = json.load(open(os.path.join(reply, t["jsonFile"])))
        self.targets, self.made = {}, {}
        for tid, tj in raw.items():
            srcs = []
            for s in tj.get("sources", []):
                p = os.path.normpath(os.path.join(self.source, s["path"]))
                if p.endswith(".c") and p.startswith(self.source + "/") and not p.startswith(self.build + "/"):
                    srcs.append(os.path.relpath(p, self.source))
            self.targets[tj["name"]] = {"type": tj["type"], "srcs": srcs,
                                        "deps": [raw[d["id"]]["name"] for d in tj.get("dependencies", [])
                                                 if d["id"] in raw]}
            for a in tj.get("artifacts", []):
                self.made[os.path.normpath(os.path.join(self.build, a["path"]))] = tj["name"]

    def maker(self, path):
        p = os.path.normpath(path)
        if p in self.made:
            return self.made[p]
        m = re.search(r"/CMakeFiles/([^/]+)\.dir/", p)
        return m.group(1) if m and m.group(1) in self.targets else None

    def inside(self, path):
        return isinstance(path, str) and os.path.normpath(path).startswith(self.build + "/")

    def closure_sources(self, target):
        seen, todo, out = [], [target], set()
        while todo:
            t = todo.pop()
            if t in seen or t not in self.targets:
                continue
            seen.append(t)
            if self.targets[t]["type"] in ("EXECUTABLE", "STATIC_LIBRARY", "OBJECT_LIBRARY", "SHARED_LIBRARY"):
                out.update(self.targets[t]["srcs"])
            todo += self.targets[t]["deps"]
        return out

    def needed(self, items):
        """(targets, refusals): the targets that make what ITEMS names."""
        need, bad = [], []

        def take(path, strict, who):
            if not self.inside(path):
                return
            t = self.maker(path)
            if t is None and strict:
                bad.append("%s: %s is made by no CMake target" % (who, path))
            elif t is not None and t not in need:
                need.append(t)
        for kind, val in items:
            if kind == "test":
                if val not in self.tests:
                    bad.append("the test %s is not registered" % val)
                    continue
                argv = self.tests[val]["argv"]
                take(argv[0], True, "test " + val)
                for a in argv[1:]:
                    take(a, False, "test " + val)
            elif kind == "argv":
                take(val[0], True, "command %s" % val[0])
                for a in val[1:]:
                    take(a, False, "command %s" % val[0])
            elif kind == "file":
                take(val, True, "file")
            else:
                bad.append("unknown use %r" % (kind,))
        return need, bad


def entries(dc, tool):
    t = dc.TOOLS[tool]
    out = []
    for e in dc.list_entries(ROOT, tool):
        if "error" in e:
            continue
        rel = os.path.relpath(e["path"], t["base"]) if t["base"] else e["path"]
        out.append((e["list"], e["line"], rel, os.path.normpath(os.path.join(t["base"], rel))))
    return out


def refusals(oracle, reg, tool, mod, ents):
    """Every way TOOL's build_needs (and compiles) differs from what the
    registration says its tests need, over the entries ENTS."""
    out, cache = [], {}
    for lst, line, rel, repo in ents:
        where = "%s:%d %s" % (os.path.relpath(lst, ROOT), line, rel)
        try:
            items = [tuple(x) if x[0] != "argv" else ("argv", tuple(x[1])) for x in mod.uses(rel, reg)]
            have = list(mod.build_needs(rel, reg))
        except SystemExit as e:
            out.append("%s: the runner stops: %s" % (where, e.code))
            continue
        key = tuple(items)
        if key not in cache:
            cache[key] = oracle.needed([(k, list(v) if k == "argv" else v) for k, v in items])
        need, bad = cache[key]
        out += ["%s: %s" % (where, b) for b in bad]
        if set(have) != set(need):
            out.append("%s: build_needs %s, the tests need %s (missing %s, extra %s)" % (
                where, sorted(have), sorted(need), sorted(set(need) - set(have)), sorted(set(have) - set(need))))
        if tool == "api":
            named = {v for k, v in items if k == "test"}
            gone = [n for n, t in oracle.tests.items() if "api" in t["labels"] and n not in named]
            if gone:
                out.append("%s: the api runner does not run the api tests %s" % (where, ", ".join(sorted(gone))))
        if hasattr(mod, "compiles"):
            compiled_somewhere = False
            for test, comp, pre in mod.compiles(rel, reg):
                if test not in oracle.tests:
                    out.append("%s: compiles for the unregistered test %s" % (where, test))
                    continue
                covered = set(comp)
                for lib in pre:
                    covered |= set(oracle.targets.get(lib, {}).get("srcs", []))
                # the program the entry stands for: one of the programs the test's command runs or takes (a
                # script test may run two: net_gz_net runs gz-net and net_peer)
                progs = [oracle.maker(a) for a in oracle.tests[test]["argv"] if oracle.inside(a)]
                progs = [x for x in progs if x and oracle.targets[x]["type"] == "EXECUTABLE"]
                wants = [oracle.closure_sources(x) for x in progs] or [set()]
                want = next((w for w in wants if w == covered), wants[0])
                if covered != want:
                    out.append("%s: for %s it compiles or links %d sources, the program has %d (missing %s, extra %s)"
                               % (where, test, len(covered), len(want), sorted(want - covered)[:4],
                                  sorted(covered - want)[:4]))
                if repo in want and repo not in comp:
                    out.append("%s: %s's program holds %s but the runner does not compile it" % (where, test, repo))
                compiled_somewhere |= repo in comp
            if not compiled_somewhere:
                out.append("%s: no test the runner compiles holds %s" % (where, repo))
    return out


@contextlib.contextmanager
def patched(mod, name, value):
    saved = getattr(mod, name)
    setattr(mod, name, value)
    try:
        yield
    finally:
        setattr(mod, name, saved)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    build = os.path.abspath(sys.argv[1])
    dc = load("deep_checks", os.path.join(ROOT, "tools", "deep-checks.py"))
    mb = load("mutant_build_t", os.path.join(ROOT, "tools", "mutant_build.py"))
    ml = load("mutant_lists_t", os.path.join(ROOT, "tools", "mutant_lists.py"))
    reg = mb.Registry(build)   # (re-runs cmake once if the build has no code model)
    oracle = Oracle(build)
    check(len(oracle.targets) > 100 and len(oracle.tests) > 100 and oracle.source == ROOT,
          "the registration of %s is read here: %d targets, %d tests" % (build, len(oracle.targets), len(oracle.tests)))

    # 1, 2. every list
    listed = [tool for tool, t in dc.TOOLS.items() if t.get("list")]
    check(len(listed) >= 16, "%d mutation tools have a list" % len(listed))
    mods, ents = {}, {}
    for tool in listed:
        t = dc.TOOLS[tool]
        text = open(os.path.join(ROOT, t["script"]), encoding="utf-8").read()
        check(not isinstance(t.get("prep"), list), "%s: no hand-kept target list in the runner" % tool)
        if tool in WHOLE:
            check('"--target"' not in text and "def build_needs" not in text,
                  "%s builds no chosen targets: %s" % (tool, WHOLE[tool]))
            continue
        mod = load("chk_" + tool.replace("-", "_"), os.path.join(ROOT, t["script"]))
        declared = callable(getattr(mod, "build_needs", None)) and callable(getattr(mod, "uses", None))
        check(declared, "%s: %s declares build_needs and uses" % (tool, t["script"]))
        if not declared:
            continue
        check(t.get("prep") in ("needs", None), "%s: prep %r (needs, or the tool builds its own copy)" % (tool, t.get("prep")))
        # Fix round 2 of #380 (L5 of review a): pinned per tool, so that a runner
        # that reads the shared build cannot lose its preparation unseen.
        check(tool in PREP and t.get("prep") == PREP[tool], "%s: prep %r, pinned %r" % (tool, t.get("prep"),
                                                                                       PREP.get(tool, "(none)")))
        if t.get("prep") is None:
            check("mutant_build.Registry(" in text and text.count("build_needs(") >= 2,
                  "%s builds what its build_needs names in its own copy" % tool)
        mods[tool], ents[tool] = mod, entries(dc, tool)
        bad = refusals(oracle, reg, tool, mod, ents[tool])
        need = mb.union(mod, sorted({e[2] for e in ents[tool]}), reg)
        check(not bad, "%s: %d entries, build_needs is what the tests need (%d targets%s)%s" % (
            tool, len(ents[tool]), len(need), ", compiles checked" if hasattr(mod, "compiles") else "",
            "" if not bad else ": " + "; ".join(bad[:4])))

    # 3. the parametrised negative test
    for tool, mod in mods.items():
        files = sorted({e[2] for e in ents[tool]})
        sample = []   # one entry per FILE: a removal must be refused on some entry of that file
        seen = set()
        for e in ents[tool]:
            if e[2] not in seen:
                seen.add(e[2])
                sample.append(e)
        union = mb.union(mod, files, reg)
        missed = []
        for gone in union:
            orig = mod.build_needs
            with patched(mod, "build_needs", lambda f, r, orig=orig, gone=gone: [x for x in orig(f, r) if x != gone]):
                if not refusals(oracle, reg, tool, mod, sample):
                    missed.append(gone)
        check((union or hasattr(mod, "compiles")) and not missed, "%s: each of its %d targets removed in turn is refused%s" % (
            tool, len(union), "" if not missed else " (NOT: %s)" % ", ".join(missed)))
        if hasattr(mod, "compiles"):
            pairs = sorted({(test, s) for e in sample for test, comp, _ in mod.compiles(e[2], reg) for s in comp})
            missed = []
            for test, s in pairs:
                orig = mod.compiles
                drop = (lambda f, r, orig=orig, test=test, s=s:
                        [(t, [x for x in c if not (t == test and x == s)], p) for t, c, p in orig(f, r)])
                with patched(mod, "compiles", drop):
                    if not refusals(oracle, reg, tool, mod, sample):
                        missed.append("%s:%s" % (test, s))
            check(pairs and not missed, "%s: each of the %d sources it compiles for a test, removed in turn, is refused%s"
                  % (tool, len(pairs), "" if not missed else " (NOT: %s)" % ", ".join(missed[:6])))

    def refused_with(tool, needs, files=None, what=""):
        if tool not in mods:
            check(False, "refused: %s (the runner declares no needs)" % what)
            return []
        mod = mods[tool]
        orig = mod.build_needs
        sel = [e for e in ents[tool] if files is None or e[2] in files]
        with patched(mod, "build_needs", lambda f, r: needs(orig(f, r), f)):
            bad = refusals(oracle, reg, tool, mod, sel)
        check(bad, "refused: %s (%s)" % (what, bad[0][:150] if bad else "NOT refused"))
        return bad
    refused_with("exit", lambda n, f: [x for x in n if x != "test_exit_force_obj"], what="exit without test_exit_force_obj")
    refused_with("exit", lambda n, f: [x for x in n if x != "secp256k1"], what="exit without secp256k1")
    bad = refused_with("exit", lambda n, f: [x for x in n if x in OLD_EXIT or not x.endswith("_obj")],
                       what="the exit list of 2026-12-22 (no solo test)")
    check(bad and all(" exit_solo.c: " in b for b in bad), "it names only the exit_solo.c entries (%d)" % len(bad))
    refused_with("tower", lambda n, f: [x for x in n if x != "test_tower_member"], what="tower without test_tower_member")
    refused_with("tower-chan", lambda n, f: ["test_channel" if x == "test_channel_blob" else x for x in n],
                 what="tower-chan building test_channel instead of test_channel_blob")
    refused_with("net", lambda n, f: [], what="net with no needs")
    bad = refused_with("api", lambda n, f: OLD_API, what="the api runner's old hand list")
    check(any("test_api_positions" in b for b in bad), "it names test_api_positions")

    # 4. signing
    check(not hasattr(dc, "SIGNING_TARGETS"), "tools/deep-checks.py keeps no fallback table for the signing tests")
    sm = load("signing_t", os.path.join(ROOT, "tools", "signing-mutants.py"))
    exes = list(dict.fromkeys(e for e, _ in sm.RUNS))
    need, bad = oracle.needed([("file", os.path.join(build, e)) for e in exes])
    have = sm.build_needs(dc.SIGNING_FILE, reg)
    check(not bad and set(have) == set(need) and len(have) == len(exes),
          "signing-mutants.py builds exactly the programs it runs: %s" % " ".join(have))
    missed = []
    for gone in have:
        if set(x for x in have if x != gone) == set(need):
            missed.append(gone)
    check(not missed, "each of its %d targets removed in turn is refused" % len(have))
    with tempfile.TemporaryDirectory(prefix="gz-dct-") as d:
        os.makedirs(os.path.join(d, "tools"))
        open(os.path.join(d, "tools", "signing-mutants.py"), "w").write("# names nothing\n")
        try:
            dc.signing_runs(d, build)
            msg = None
        except SystemExit as e:
            msg = str(e.code)
        check(msg and dc.broken_runner(msg), "a signing tool naming no targets stops the shard as broken: %r" % msg)

    # 5. prepare()
    calls = []

    def fake_run(cmd, log, deadline, cwd=None, env=None):
        calls.append(cmd)
        return 0

    class Helper:
        request = staticmethod(lambda b: None)
        Registry = staticmethod(lambda b: reg)
        missing = staticmethod(lambda r, t: [])
    with patched(dc, "run_logged", fake_run), patched(dc, "build_helper", lambda src: Helper):
        for tool in [x for x in mods if dc.TOOLS[x].get("prep") == "needs"]:
            calls.clear()
            work = tempfile.mkdtemp(prefix="gz-dct-")
            try:
                dc.prepare(ROOT, work, "needs", io.StringIO(), 0, 2, tool)
            finally:
                shutil.rmtree(work, ignore_errors=True)
            want = dc.build_targets(ROOT, tool, reg)
            b = [c for c in calls if "--build" in c]
            got = b[0][b[0].index("--target") + 1:] if b and "--target" in b[0] else []
            check(calls and calls[0][:2] == ["cmake", "-S"] and got == want and (want or not b),
                  "%s: prepare() configures, then builds %s" % (tool, " ".join(got) or "nothing"))

    # 6. not compiled, not linked, expected
    with tempfile.TemporaryDirectory(prefix="gz-dct-") as d:
        lst = os.path.join(d, "m.txt")
        open(lst, "w").write("# expected not to compile m2: a type change no C compiler takes\nm1\tx\ty\tz\n")
        check(ml.expected_no_build(lst) == {"m2": "a type change no C compiler takes"}, "an expected-not-to-compile mark")
        open(lst, "w").write("# expected not to compile m2\n")
        try:
            ml.expected_no_build(lst)
            ok = False
        except SystemExit:
            ok = True
        check(ok, "a mark with no reason stops the tool")
    check(ml.build_failure("x.c:3:1: error: expected ';'") == "not compiled", "a compiler error: not compiled")
    check(ml.build_failure("/usr/bin/ld: t.o: undefined reference to `gz_x'\ncollect2: error: ld returned 1 exit status")
          == "not linked", "a linker error: not linked")
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        v = [ml.not_built("m1", "x.c:1: error: e", {}), ml.not_built("m2", "undefined reference to `f'", {}),
             ml.not_built("m3", "x.c:1: error: e", {"m3": "why"})]
    out = buf.getvalue()
    check(v == ["not compiled", "not linked", "expected"] and "NOT-COMPILED m1" in out and "NOT-LINKED   m2" in out
          and "EXPECTED-NO-BUILD m3" in out and dc.not_built(out) == (1, 1), "not_built's verdicts and lines: %r" % out)
    for tool in listed:
        text = open(os.path.join(ROOT, dc.TOOLS[tool]["script"]), encoding="utf-8").read()
        check("mutant_lists.not_built(" in text and "mutant_lists.expected_no_build(" in text
              and "killed by the compiler" not in text and '"(build)"' not in text and "by the compiler" not in text,
              "%s reports a mutant that does not build through not_built, never as killed" % tool)

    # 7. tools/mutate-exit.py
    me = mods["exit"]
    with tempfile.TemporaryDirectory(prefix="gz-dct-") as d:
        cfg = os.path.join(d, "exit_mutants.cfg")
        with open(cfg, "w") as f:
            f.write("cc=/bin/false\nflags=\nlib=%s\n" % os.path.join(d, "lib.a"))
            for key in me.TEST_OBJ.values():
                f.write("%s=%s\n" % (key, os.path.join(d, key + ".o")))
        names = [n for n in (e["name"] for e in dc.list_entries(ROOT, "exit") if "error" not in e
                             and e["path"].endswith("exit_solo.c"))][:1]
        check(bool(names), "the exit list has an exit_solo.c mutant")
        r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "mutate-exit.py"), "--cfg", cfg] + names,
                           capture_output=True, text=True, timeout=120)
        check(r.returncode == 1 and "NOT BUILT" in r.stdout and "solo_obj.o" in r.stdout and "lib.a" in r.stdout
              and "NOT-" not in r.stdout and dc.broken_runner(r.stdout),
              "mutate-exit: objects and libraries never built stop the run with NOT BUILT, exit 1 (%d: %s)" % (
                  r.returncode, (r.stdout + r.stderr).strip()[-200:]))

    print("%d failures" % len(failures))
    return 1 if failures else 0


if __name__ == "__main__":
    with contextlib.suppress(BrokenPipeError):
        sys.exit(main())
