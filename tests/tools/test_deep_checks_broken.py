#!/usr/bin/env python3
"""Test that a mutation runner which runs no mutant fails loudly
(tools/deep-checks.py; job storagefix).

    python3 -I tests/tools/test_deep_checks_broken.py

From 2026-12-09 to 2026-12-17 tools/mutate-storage.py could not link its
unmutated baseline (its hand-kept source list lacked sc_bundle.c). Its four
nightly shards were red, but the nightly run had many other red shards and
the summary job stayed green, so no storage mutant ran for a week unnoticed.

1. broken_runner() knows every mutation tool's "the unmutated code fails"
   line, and none of the lines a working run prints.
2. mutate() on a stand-in tool: a failed baseline gives status "broken" with
   the tool's line as the note, and exit 1; surviving mutants give
   "survivors" (exit 3); a mutant that does not apply gives "failed", not
   "broken"; a clean run gives "ok". A tool whose list cannot be read, or
   that crashes before naming any mutant, gives "broken" too (nothing ran);
   a crash after a mutant ran gives "failed".
3. summary: a broken shard is named at the top, as a GitHub error
   annotation, and the summary exits 1.
   Fix round 1 of #380 (M1 of both reviews): a runner that could not build
   what it needs (a "NOT BUILT:" line, tower-chan's or tower's "no build
   directory") is broken, not failed, so the summary fails; a shard none of
   whose mutants was built is broken too. A mutant that did not compile or
   link (NOT-COMPILED / NOT-LINKED, tools/mutant_lists.py not_built) is
   counted apart (not_compiled, not_linked), never as a kill, and fails the
   shard: status "failed", distinct from "survivors".
   Fix round 2 of #380 (R1 / N1): the summary is green only if every
   planned mutation shard wrote a result and ran to its end, no runner was
   broken, every mutant built (or is marked as refused at compile time), no
   shard left an untriaged survivor (on a nightly; a pull request's smoke
   set passes survivors, as its shards do) or failed otherwise, and every
   job succeeded. Each cause is tested alone, with its own headline and
   error annotation.
4. tools/mutate-storage.py takes the library's sources and fuzz targets from
   ports/storage/crypto/CMakeLists.txt: on this tree, exactly the sc_*.c
   files of the folder and the fuzz_sc_*.c files of its tests (so a new
   source cannot be left out again); on a throwaway tree, a source added to
   GZ_SC_SOURCES is built; a missing file or an unreadable list stops it
   with a FAIL line that broken_runner() recognises.
5. The storage list's triage lines ("# equivalent NAME: why", "# untested
   NAME: why"): parsed up to the colon; none names a missing mutant; deep-
   checks counts a triaged survivor as neither a survivor nor a problem, and
   an orphaned triage line as a problem.
Standard library only; nothing is built and GitHub is not called.
"""
import contextlib
import glob
import importlib.util
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


dc = load("deep_checks_b", os.path.join(ROOT, "tools", "deep-checks.py"))
ms = load("mutate_storage_b", os.path.join(ROOT, "tools", "mutate-storage.py"))

# --- 1. the tools' baseline lines --------------------------------------------------
BROKEN_LINES = [
    "FAIL: the unmutated code does not pass (compile): /usr/bin/ld: undefined reference to `gz_sc_bundle_open'",
    "FAIL: the unmutated tests do not build",
    "FAIL: the unmutated tests fail: a, b",
    "the unmutated tests fail; fix them first:",
    "the unmutated build fails: x",
    "BASELINE FAILS: library build",
    "the unmutated tree does not build:",
    "the unmutated tree fails test test_x:",
    "baseline build failed:",
    "baseline: test test_tree fails without any mutant",
    "the unmutated journal does not pass: x",
    "FAILED before the run: configure failed",
    "FAIL: cannot read the library's sources (GZ_SC_SOURCES) from x",
    "baseline: test_lobby_vectors does not link",
    "baseline: core/lobby does not build",
    "baseline: test vectors (test_lobby_vectors) fails on the unmutated engine: 1",
    "NOT BUILT: /b/core/exit/CMakeFiles/test_exit_solo_obj.dir/test_exit_solo.c.o (build the targets build_needs names)",
    "mutate-tower-chan: no build directory with the program of channel_blob (set GZ_BUILD)",
    "mutate-tower: no build directory with libsecp256k1.a and libsodium.a (set GZ_BUILD)",
    "FAIL: the unmutated exit tests do not pass (exit_solo): not linked: undefined reference to `main'",
    "FAIL: cannot read the targets of tools/signing-mutants.py (no build_needs or RUNS)",
    # fix round 2 of #380 (L7, N3 of review b; L5 of review a)
    "NOT BUILT: mutate-tower-chan: the test's link line does not hold libgazpacho_tower_chan.a",
    "NOT BUILT: no /b/core/exit/exit_mutants.cfg (configure the build first)",
    "NOT BUILT: no build directory given",
    "NOT BUILT: tools/mutate-exit.py units(): no tests named for core/exit/exit_new.c",
]
OK_LINES = [
    "baseline: every test passes on the unmutated engine",
    "baseline passes",
    "KILLED   info_separator                     vectors: 0000",
    "SURVIVED some_mutant",
    "INVALID  m1                                 OLD occurs 0 times",
    "COMPILE  m2                                 x.c:1: error",
    "207 mutants: 200 killed, 7 survived, 0 did not compile, 0 invalid",
    "NOT-COMPILED m3 x.c:1: error: expected ';'",
    "NOT-LINKED   m4 undefined reference to `gz_x'",
    "EXPECTED-NO-BUILD m5 (not compiled; the list: the type change cannot compile)",
    "not built: 1 not compiled, 1 not linked, 0 expected not to compile (marked in the list)",
]
for line in BROKEN_LINES:
    got = dc.broken_runner("start\n" + line + "\nmore\n")
    check(got == line[:300], "a broken runner: %r" % line[:60])
for line in OK_LINES:
    check(dc.broken_runner("start\n" + line + "\n") is None, "not a broken runner: %r" % line[:60])
check(dc.broken_runner("FAIL: the unmutated code does not pass (compile): x") is not None,
      "a broken line with no newline after it")
# fix round 1 of #380: a runner's line for a passing baseline is the one deep-checks lets pass ("baseline:" alone
# is a problem word): tower-chan's first wording made its clean shard "failed"
for path in sorted(glob.glob(os.path.join(ROOT, "tools", "mutate-*.py"))):
    with open(path) as f:
        lines = [l.strip() for l in f if re.match(r'\s*print\("baseline:', l)]
    check(all(l.startswith('print("baseline: every test passes') for l in lines),
          "%s's baseline line is not a problem: %s" % (os.path.basename(path), lines))
    check(not [l for l in lines if dc.other_problems(l.split('"')[1] + "\n")],
          "%s's baseline line passes other_problems" % os.path.basename(path))
# fix round 1 of #380: blank lines before a line (CMake's configure output ends with some) are not part of it
check(not dc.other_problems("-- Generating done\n\n\nbaseline: every test passes on the unmutated tree\nm1 killed\n"),
      "a passing baseline after blank lines is not a problem")
check(dc.broken_runner("-- done\n\n\nFAIL: the unmutated keys tests fail: keys\n") ==
      "FAIL: the unmutated keys tests fail: keys", "a broken line after blank lines is named whole")
# fix round 2 of #380: the tools really print those NOT BUILT lines
mb = load("mutant_build_b", os.path.join(ROOT, "tools", "mutant_build.py"))
sys.path.insert(0, os.path.join(ROOT, "tools"))
mx = load("mutate_exit_b", os.path.join(ROOT, "tools", "mutate-exit.py"))


def exits(fn):
    try:
        fn()
    except SystemExit as e:
        return str(e.code)
    return None


got = exits(lambda: mb.Registry(""))
check(got is not None and dc.broken_runner(got) is not None, "an empty build path: NOT BUILT, never the working "
      "folder configured in place: %r" % got)
got = exits(lambda: mx.config(os.path.join(ROOT, "no-such-build", "exit_mutants.cfg")))
check(got is not None and dc.broken_runner(got) is not None, "exit with no cfg: NOT BUILT: %r" % got)
got = exits(lambda: mx.units("exit_new.c"))
check(got is not None and dc.broken_runner(got) is not None, "exit: a file with no tests named stops: %r" % got)
check(all(exits(lambda f=f: mx.units(f)) is None for f in {m[1] for m in mx.load()[0]}),
      "exit: every file of its list has its tests named")
with open(os.path.join(ROOT, "tools", "mutate-tower-chan.py")) as f:
    check('sys.exit("NOT BUILT: mutate-tower-chan: the test\'s link line does not hold' in f.read(),
          "tower-chan's link-line failure is a NOT BUILT line")
# The text each tool really prints for a failed baseline is one of these lines.
for path, needle in [("tools/mutate-storage.py", "FAIL: the unmutated code does not pass"),
                     ("tools/mutate-net.py", "BASELINE FAILS: "), ("tools/mutate-tree.py", "baseline build failed:"),
                     ("tools/mutate-node.py", "the unmutated tree does not build:"),
                     ("tools/mutate-onion.py", "the unmutated tree fails "),
                     ("tools/mutate-api.py", "the unmutated tests fail; fix them first"),
                     ("tools/mutate-lock.py", "the unmutated build fails: "),
                     ("tests/journal/mutate.py", "the unmutated journal does not pass: "),
                     ("tools/lobby-mutate.py", "does not link"), ("tools/lobby-mutate.py", "fails on the unmutated")]:
    with open(os.path.join(ROOT, path)) as f:
        check(needle in f.read(), "%s still prints %r" % (path, needle))


# --- 2. mutate() on a stand-in tool ------------------------------------------------
FAKE = r'''import os, sys
mode = os.environ["FAKE_MODE"]
names = sys.argv[2:]
if mode == "baseline":
    print("FAIL: the unmutated code does not pass (compile): undefined reference to `gz_sc_bundle_open'")
    sys.exit(1)
if mode == "crash":
    print("Traceback (most recent call last):\nsubprocess.CalledProcessError: gcc returned 1")
    sys.exit(1)
if mode == "crash-after":
    print("KILLED   %s" % names[0])
    print("Traceback (most recent call last):\nsubprocess.CalledProcessError: gcc returned 1")
    sys.exit(1)
if mode == "invalid":
    print("INVALID  %s OLD occurs 0 times" % names[0])
    sys.exit(1)
if mode == "notbuilt":
    print("NOT BUILT: /b/core/exit/CMakeFiles/test_exit_solo_obj.dir/test_exit_solo.c.o (build the targets)")
    sys.exit(1)
if mode == "nobuilddir":
    print("mutate-tower-chan: no build directory with the program of channel_blob (set GZ_BUILD)")
    sys.exit(1)
if mode == "nocompile":
    print("KILLED   %s" % names[0])
    print("NOT-COMPILED %s x.c:1: error: expected ';'" % names[1])
    print("not built: 1 not compiled, 0 not linked, 0 expected not to compile (marked in the list)")
    sys.exit(1)
if mode == "nolink-all":
    for n in names:
        print("NOT-LINKED   %s undefined reference to `gz_x'" % n)
    sys.exit(1)
if mode == "nolink-some":
    print("KILLED   %s" % names[0])
    print("NOT-LINKED   %s undefined reference to `gz_x'" % names[1])
    sys.exit(1)
if mode == "slow":
    import time
    print("KILLED   %s" % names[0], flush=True)
    time.sleep(600)
if mode == "expected":
    print("KILLED   %s" % names[0])
    print("EXPECTED-NO-BUILD %s (not compiled; the list: why)" % names[1])
    sys.exit(0)
for n in names:
    print(("SURVIVED %s" if mode == "survive" and n == "m2" else "KILLED   %s") % n)
sys.exit(0)
'''


RUN_MUTATE = r'''import importlib.util, json, sys
spec = importlib.util.spec_from_file_location("dc", sys.argv[1])
dc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dc)
dc.TOOLS.update(json.loads(sys.argv[2]))
sys.exit(dc.cmd_mutate(sys.argv[3:]))
'''
FAKE_TOOLS = {"fake": dict(script="tools/fake.py", list="fake/mutants.txt", sep="\t", base="", esc="nt", shards=1,
                           prep=None, cmd=["{src}"], survivor=r"^SURVIVED\s+(\S+)")}
FAKE_TOOLS["fake-nolist"] = dict(FAKE_TOOLS["fake"], list="fake/none.txt")
FAKE_TOOLS["fake-marked"] = dict(FAKE_TOOLS["fake"], list="fake/marked.txt")
FAKE_TOOLS["fake-orphan"] = dict(FAKE_TOOLS["fake"], list="fake/orphan.txt")


def run_mutate(src, tmp, mode, tool="fake", budget="5"):
    """deep-checks.py mutate on a stand-in tool, in a child process (its
    output pump writes to the real stdout)."""
    out = os.path.join(tmp, "out-%s-%s" % (tool, mode))
    env = dict(os.environ, FAKE_MODE=mode, RUNNER_TEMP=os.path.join(tmp, "runner"))
    p = subprocess.run([sys.executable, "-I", "-c", RUN_MUTATE, os.path.join(ROOT, "tools", "deep-checks.py"),
                        json.dumps(FAKE_TOOLS), src, tool, "0", "1", out, "--budget", budget],
                       capture_output=True, text=True, env=env)
    with open(os.path.join(out, "result.json")) as f:
        return p.returncode, json.load(f), out

tmp = tempfile.mkdtemp(prefix="gz-dc-broken-")
try:
    src = os.path.join(tmp, "src")
    os.makedirs(os.path.join(src, "tools"))
    os.makedirs(os.path.join(src, "fake"))
    os.makedirs(os.path.join(tmp, "runner"))
    with open(os.path.join(src, "tools", "fake.py"), "w") as f:
        f.write(FAKE)
    with open(os.path.join(src, "fake", "mutants.txt"), "w") as f:
        f.write("m1\tx.c\ta\tb\nm2\tx.c\tc\td\n")
    with open(os.path.join(src, "x.c"), "w") as f:
        f.write("a c\n")
    with open(os.path.join(src, "fake", "marked.txt"), "w") as f:
        f.write("# expected not to compile m2: the mutant's point is that the compiler refuses it\n"
                "m1\tx.c\ta\tb\nm2\tx.c\tc\td\n")
    with open(os.path.join(src, "fake", "orphan.txt"), "w") as f:
        f.write("# expected not to compile m9: no such mutant\nm1\tx.c\ta\tb\n")

    rc, r, out_broken = run_mutate(src, tmp, "baseline")
    check(r["status"] == "broken" and rc == 1, "a failed baseline: status broken, exit 1 (got %s, %s)" %
          (r["status"], rc))
    check("gz_sc_bundle_open" in r.get("note", "") and r["note"].startswith("the runner ran no mutant: "),
          "its note names the runner and the tool's line: %r" % r.get("note", "")[:80])
    check(r["survivors"] == 0, "a broken runner reports no survivors")
    rc, r, out_surv = run_mutate(src, tmp, "survive")
    check(r["status"] == "survivors" and rc == dc.SURVIVORS_ONLY and r["survivors"] == 1,
          "a surviving mutant: status survivors, exit 3, one survivor (got %s, %s)" % (r["status"], rc))
    with open(os.path.join(out_surv, "survivors.txt")) as f:
        check(f.read() == "fake\tm2\n", "the survivor is m2")
    rc, r, out_invalid = run_mutate(src, tmp, "invalid")
    check(r["status"] == "failed" and rc == 1, "a mutant that does not apply: failed, not broken (got %s)" %
          r["status"])
    rc, r, _ = run_mutate(src, tmp, "crash")
    check(r["status"] == "broken" and "crashed before any mutant: subprocess.CalledProcessError" in r.get("note", ""),
          "a crash before any mutant: broken (got %s, %r)" % (r["status"], r.get("note", "")[:70]))
    rc, r, _ = run_mutate(src, tmp, "crash-after")
    check(r["status"] == "failed" and rc == 1, "a crash after a mutant ran: failed, not broken (got %s)" % r["status"])
    rc, r, out_ok = run_mutate(src, tmp, "ok")
    check(r["status"] == "ok" and rc == 0 and r["mutants"] == 2, "a clean run: ok, both mutants (got %s)" %
          r["status"])
    rc, r, out_nolist = run_mutate(src, tmp, "ok", tool="fake-nolist")
    check(r["status"] == "broken" and rc == 1 and "FAILED before the run" in r.get("note", ""),
          "an unreadable list: broken (got %s, %r)" % (r["status"], r.get("note", "")[:60]))
    # fix round 1 of #380, M1: a target the runner needs that was not built is a broken runner
    rc, r, out_notbuilt = run_mutate(src, tmp, "notbuilt")
    check(r["status"] == "broken" and rc == 1 and "NOT BUILT" in r.get("note", ""),
          "a target not built (NOT BUILT): broken, exit 1 (got %s, %r)" % (r["status"], r.get("note", "")[:60]))
    rc, r, _ = run_mutate(src, tmp, "nobuilddir")
    check(r["status"] == "broken" and rc == 1, "tower-chan's no build directory: broken (got %s)" % r["status"])
    rc, r, out_nocomp = run_mutate(src, tmp, "nocompile")
    check(r["status"] == "failed" and rc == 1 and r.get("not_compiled") == 1 and r.get("not_linked") == 0
          and "1 mutants not compiled" in r.get("note", ""),
          "a mutant that did not compile: counted apart, the shard failed, not ok and not survivors (got %s, %s, %r)"
          % (r["status"], r.get("not_compiled"), r.get("note", "")[:60]))
    rc, r, _ = run_mutate(src, tmp, "nolink-all")
    check(r["status"] == "broken" and rc == 1 and r.get("not_linked") == 2,
          "no mutant of the shard linked: broken (got %s, %r)" % (r["status"], r.get("note", "")[:70]))
    rc, r, out_nolink_some = run_mutate(src, tmp, "nolink-some")
    check(r["status"] == "failed" and rc == 1 and r.get("not_linked") == 1,
          "one mutant of two did not link: failed (got %s)" % r["status"])
    rc, r, out_timeout = run_mutate(src, tmp, "slow", budget="0")
    check(r["status"] == "timeout" and rc == 1, "a shard past its time budget: timeout (got %s)" % r["status"])
    # fix round 2 of #380 (N2, N4 of review b): a mutant refused at compile
    # time on purpose is its own class, counted apart, and does not fail the
    # shard; a marked mutant that builds after all fails it (a stale mark
    # would hide a build failure); a mark naming no mutant fails the lists check.
    rc, r, _ = run_mutate(src, tmp, "expected", tool="fake-marked")
    check(r["status"] == "ok" and rc == 0 and r.get("refused") == 1 and r.get("not_compiled") == 0,
          "a marked mutant refused at compile time: counted as refused, the shard ok (got %s, %r)"
          % (r["status"], r.get("refused")))
    rc, r, _ = run_mutate(src, tmp, "ok", tool="fake-marked")
    check(r["status"] == "failed" and rc == 1 and "m2" in r.get("note", "") and r.get("refused") == 0,
          "a mutant marked as refused at compile time that built: the shard fails (got %s, %r)"
          % (r["status"], r.get("note", "")[:80]))
    rc, r, out_lists_orphan = run_mutate(src, tmp, "ok", tool="lists")
    check(r["status"] == "failed" and rc == 1, "the lists check fails on a mark naming no mutant (got %s)" %
          r["status"])
    with open(os.path.join(out_lists_orphan, "log.txt")) as f:
        lt = f.read()
    check("m9" in lt and "fake-orphan" in lt and "refused at compile time: fake-marked m2" in lt,
          "it names the orphan mark, and lists every mark: %r" % [l for l in lt.splitlines() if "m9" in l or
                                                                  "refused" in l])
    rc, r, out_expected = run_mutate(src, tmp, "expected")
    check(r["status"] == "ok" and rc == 0 and r.get("not_compiled") == 0,
          "a mutant the list expects not to compile: not counted, ok (got %s)" % r["status"])

    # --- 3. the summary ----------------------------------------------------------------
    def summary(dirs, name, needs=None, event=""):
        res = os.path.join(tmp, "res-" + name)
        for d in dirs:
            shutil.copytree(d, os.path.join(res, "deep-mutation-" + os.path.basename(d)))
        os.makedirs(res, exist_ok=True)
        o = os.path.join(tmp, "sum-" + name)
        argv = [sys.executable, "-I", os.path.join(ROOT, "tools", "deep-checks.py"), "summary", res, o]
        if needs is not None:
            nf = os.path.join(tmp, "needs-%s.json" % name)
            with open(nf, "w") as f:
                json.dump(needs, f)
            argv += ["--needs", nf]
        p = subprocess.run(argv, capture_output=True, text=True,
                           env=dict(os.environ, GITHUB_STEP_SUMMARY="", GITHUB_EVENT_NAME=event))
        with open(os.path.join(o, "summary.md")) as f:
            return p.returncode, p.stdout, f.read()

    def planned(*shards, **results):
        """A needs.json: the plan's mutation matrix (tool fake, shards SHARDS of
        their count) and the jobs' results (mutation: success by default)."""
        inc = [{"tool": "fake", "shard": s, "of": of} for s, of in shards]
        out = {"plan": {"result": "success", "outputs": {"mutation": json.dumps({"include": inc})}},
               "mutation": {"result": "success", "outputs": {}}}
        for k, v in results.items():
            out[k] = {"result": v, "outputs": {}}
        return out

    # Fix round 2 of #380 (R1 of review b, N1 of review a): a green summary
    # means every planned shard ran to its end, no runner was broken, every
    # mutant built (or is marked as refused at compile time), and no shard
    # left an untriaged survivor or another problem. Each cause has its own
    # headline and error annotation, and makes the summary exit 1.
    CAUSES = {"incomplete": "**SHARDS THAT DID NOT RUN TO THE END:",
              "broken": "**BROKEN RUNNERS:",
              "nobuild": "**MUTANTS THAT DID NOT BUILD:",
              "survivors": "**UNTRIAGED SURVIVING MUTANTS:",
              "failed": "**FAILED SHARDS:",
              "jobs": "**JOBS NOT SUCCESSFUL:"}

    def causes(md):
        return sorted(k for k, v in CAUSES.items() if v in md)

    rc, stdout, md = summary([out_ok], "clean", needs=planned((0, 1)))
    check(rc == 0 and causes(md) == [] and "::error" not in stdout,
          "a clean planned shard: the summary is green (exit %d, %s)" % (rc, causes(md)))
    rc, stdout, md = summary([out_ok, out_expected], "expected", needs=planned((0, 1)))
    check(rc == 0 and causes(md) == [],
          "a mutant marked as refused at compile time does not fail the summary (exit %d, %s)" % (rc, causes(md)))

    rc, stdout, md = summary([out_broken, out_surv, out_ok], "broken")
    check(rc == 1, "a broken shard fails the summary (exit %d)" % rc)
    head = md.split("\n")
    check(head[2].startswith("**BROKEN RUNNERS: fake ran no mutant at all.**"),
          "the broken runner is the summary's first line: %r" % head[2][:70])
    check("::error title=broken mutation runner fake::" in stdout, "and an error annotation")
    check("1 of them broken runners" in md, "the headline counts it")
    rc, stdout, md = summary([out_nolist], "nolist")
    check(rc == 1 and "fake-nolist" in md.split("\n")[2], "an unreadable list is named as broken too")
    rc, stdout, md = summary([out_notbuilt, out_ok], "notbuilt")
    check(rc == 1 and md.split("\n")[2].startswith("**BROKEN RUNNERS: fake") and "NOT BUILT" in md
          and "::error title=broken mutation runner fake::" in stdout,
          "a target not built fails the summary, named first (exit %d)" % rc)

    # one cause at a time: each fails the summary with its own words, and only its own
    rc, stdout, md = summary([out_nocomp, out_ok], "nocomp", needs=planned((0, 1)))
    check("| fake 1/1 | failed | 1 | 2 | 0 | 1 / 0 / 0 |" in md,
          "the summary table counts the mutants not compiled / not linked apart: %r" %
          [l for l in md.splitlines() if l.startswith("| fake")][:1])
    check(rc == 1 and causes(md) == ["nobuild"] and "::error title=mutants that did not build::" in stdout
          and "fake 1/1: 1 not compiled, 0 not linked" in md,
          "one mutant that did not compile fails the summary as a build failure (exit %d, %s)" % (rc, causes(md)))
    rc, stdout, md = summary([out_nolink_some], "nolink", needs=planned((0, 1)))
    check(rc == 1 and causes(md) == ["nobuild"] and "fake 1/1: 0 not compiled, 1 not linked" in md,
          "one mutant that did not link fails the summary as a build failure (exit %d, %s)" % (rc, causes(md)))
    rc, stdout, md = summary([out_surv], "surv", needs=planned((0, 1), mutation="failure"))
    check(rc == 1 and causes(md) == ["survivors"] and "::error title=untriaged surviving mutants::" in stdout,
          "an untriaged survivor fails the nightly summary (exit %d, %s)" % (rc, causes(md)))
    rc, stdout, md = summary([out_surv], "surv-pr", needs=planned((0, 1)), event="pull_request")
    check(rc == 0 and causes(md) == [] and "::notice" in stdout,
          "on a pull request's smoke set (the shard passes exit 3 there) a survivor is a notice (exit %d, %s)"
          % (rc, causes(md)))
    rules = os.path.join(tmp, "rules-unproven")
    shutil.copytree(out_ok, rules)
    with open(os.path.join(rules, "covered.txt"), "w") as f:
        f.write("RULE_X\tnode-m\n")
    rc, stdout, md = summary([rules], "unproven-pr", needs=planned((0, 1)), event="pull_request")
    check(rc == 1 and causes(md) == ["survivors"] and "RULE_X" in md,
          "a signing rule whose node mutant was not killed still fails a pull request's summary (exit %d, %s)"
          % (rc, causes(md)))
    rc, stdout, md = summary([out_nocomp], "nocomp-pr", needs=planned((0, 1)), event="pull_request")
    check(rc == 1 and causes(md) == ["nobuild"], "a build failure fails a pull request's summary too (exit %d)" % rc)
    rc, stdout, md = summary([out_invalid], "invalid", needs=planned((0, 1)))
    check(rc == 1 and causes(md) == ["failed"] and "::error title=failed shards::" in stdout,
          "a shard that failed for another reason (a mutant that does not apply) fails the summary (exit %d, %s)"
          % (rc, causes(md)))
    rc, stdout, md = summary([out_timeout], "timeout", needs=planned((0, 1)))
    check(rc == 1 and causes(md) == ["incomplete"] and "fake 1/1: stopped by the time budget" in md
          and "::error title=shards that did not run to the end::" in stdout,
          "a shard stopped by its time budget fails the summary (exit %d, %s)" % (rc, causes(md)))
    rc, stdout, md = summary([out_ok], "missing", needs=planned((0, 2), (1, 2)))
    check(rc == 1 and causes(md) == ["incomplete"] and "fake 2/2: planned, but no result" in md,
          "a planned shard that wrote no result fails the summary (exit %d, %s)" % (rc, causes(md)))
    rc, stdout, md = summary([out_ok], "job", needs=planned((0, 1), valgrind="failure"))
    check(rc == 1 and causes(md) == ["jobs"] and "valgrind (failure)" in md
          and "::error title=jobs not successful::" in stdout,
          "a job that failed without a failing result fails the summary (exit %d, %s)" % (rc, causes(md)))
    rc, stdout, md = summary([out_ok], "cancel", needs=planned((0, 1), mutation="cancelled"))
    check(rc == 1 and causes(md) == ["jobs"], "a cancelled job fails the summary (exit %d, %s)" % (rc, causes(md)))
    rc, stdout, md = summary([out_ok, out_nocomp, out_surv, out_timeout], "all", needs=planned((0, 1)))
    check(rc == 1 and causes(md) == ["incomplete", "nobuild", "survivors"],
          "several causes: each is named (exit %d, %s)" % (rc, causes(md)))

    # --- 4. mutate-storage.py reads the build's lists --------------------------------
    crypto = os.path.join(ROOT, "ports", "storage", "crypto")
    lib, fuzz = ms.from_cmake(crypto)
    on_disk = sorted(os.path.basename(p) for p in glob.glob(os.path.join(crypto, "sc_*.c")))
    check(sorted(lib) == on_disk, "the library is every sc_*.c of the folder: %s" % " ".join(lib))
    check("sc_bundle.c" in lib, "sc_bundle.c (the file the old list missed) is in it")
    fz = sorted(os.path.basename(p)[5:-2] for p in glob.glob(os.path.join(crypto, "tests", "fuzz_sc_*.c")))
    check(sorted(fuzz) == fz, "the fuzz targets are every tests/fuzz_sc_*.c: %s" % " ".join(fuzz))

    cdir = os.path.join(tmp, "crypto")
    os.makedirs(os.path.join(cdir, "tests"))
    for n in ("sc_a.c", "sc_b.c", "sc_new.c", "tests/fuzz_sc_x.c"):
        open(os.path.join(cdir, n), "w").close()

    def cmake(text):
        with open(os.path.join(cdir, "CMakeLists.txt"), "w") as f:
            f.write(text)
        buf = io.StringIO()
        try:
            with contextlib.redirect_stdout(buf):
                return ms.from_cmake(cdir)
        except SystemExit as e:
            return str(e.code)

    good = ("# set(GZ_SC_SOURCES sc_old.c)\nset(GZ_SC_SOURCES sc_a.c sc_b.c\n  sc_new.c)  # sc_c.c\n"
            "foreach(f sc_x)\n  if(GZ_LIBFUZZER)\n  endif()\nendforeach()\n")
    check(cmake(good) == (["sc_a.c", "sc_b.c", "sc_new.c"], ["sc_x"]),
          "a source added to GZ_SC_SOURCES is built, comments ignored: %r" % (cmake(good),))
    bad = cmake(good.replace("sc_new.c)", "sc_gone.c)"))
    check(isinstance(bad, str) and bad.startswith("FAIL: ") and "sc_gone.c" in bad and dc.broken_runner(bad),
          "a source that does not exist: a FAIL line, a broken runner: %r" % (bad,))
    bad = cmake(good.replace("GZ_SC_SOURCES", "GZ_SC_SRCS"))
    check(isinstance(bad, str) and dc.broken_runner(bad) is not None, "no GZ_SC_SOURCES: a broken runner: %r" % (bad,))
    bad = cmake(good.replace("foreach(f sc_x)", "foreach(g sc_x)"))
    check(isinstance(bad, str) and dc.broken_runner(bad) is not None, "no fuzz loop: a broken runner: %r" % (bad,))

    # --- 5. the storage list's triage lines -------------------------------------------
    with open(os.path.join(cdir, "tests", "mutants.txt"), "w") as f:
        f.write("# equivalent m_eq: libsodium's bound is above ours\n# untested m_un (review): why\n"
                "# untested m_ok: no allocator fault injection\n# a comment: not triage\n"
                "m_eq\tsc_a.c\tx\ty\nm_ok\tsc_a.c\tx\tz\n")
    tri = ms.triage(cdir)
    check(tri == {"m_eq": "equivalent: libsodium's bound is above ours",
                  "m_ok": "untested: no allocator fault injection"},
          "triage lines: the name ends at the colon, a name with a space is not one: %r" % (tri,))
    real = ms.triage(crypto)
    names = {m[0] for m in ms.load(crypto)}
    check(not [n for n in real if n not in names], "no triage line of the storage list names a missing mutant: %s" %
          " ".join(n for n in real if n not in names))
    check(not dc.PROBLEMS.search("TRIAGED  ceiling_memlimit                   equivalent: x\n") and
          not dc.re.search(dc.TOOLS["storage"]["survivor"], "TRIAGED  ceiling_memlimit  equivalent: x", dc.re.M),
          "a triaged survivor is neither a problem nor a survivor to deep-checks")
    check(dc.PROBLEMS.search("ORPHAN   gone (a triage line with no such mutant)\n") is not None,
          "an orphaned triage line is a problem to deep-checks")
finally:
    shutil.rmtree(tmp, ignore_errors=True)

print("%d failures" % len(failures))
sys.exit(1 if failures else 0)
