#!/usr/bin/env python3
"""Test for tools/mutate-node.py's shards by measured time and their manifests.

    python3 -I tests/tools/test_node_mutant_shards.py

0. CI's shard count, read from .github/workflows/ci.yml: the job's name
   ("of N"), its matrix (0 to N-1), its --shard I/N, the manifest count the
   job "node mutants" wants, and agent-run.yml's heavy suite all say the same N.
1. pick(): for the real list (tests/node/mutants.txt and its folder) and the
   committed weights, at 1 to N shards, every mutant is in exactly one shard,
   each shard keeps list order, and the split is the same whatever order the
   list comes in.
2. The committed weights at CI's N shards: the fullest shard on the slowest
   runner seen (SLOW times its weights) plus the setup (SETUP minutes) stays
   under 70 % of the job's timeout-minutes. When this fails, refresh the
   weights (tools/node-mutant-weights.py) or add shards (docs/notes/ci.md).
3. --check-manifests, the CLI CI's "node mutants" runs, on the real list:
   N good manifests pass; it fails, naming the fault, when a shard is
   missing or doubled, a mutant ran twice or not at all, a shard ran other
   mutants than it was given, or the selection is not the list (a mutant
   left out of every shard).
4. tools/node-mutant-weights.py on made-up job logs: each mutant's time is
   from the line before its result line, the first from the "unmutated tree
   built" line; in an older log (no such line) the first is not timed; the
   weight is the median over the logs; --prune drops mutants seen in none;
   --run reads a run's shard logs through gh, with --allow-escape-sequences
   (gh 2.108 prints nothing without it), and still works with an older gh
   that does not know the flag (a stand-in gh on PATH).
Standard library only; nothing is built.
"""
import importlib.util
import json
import os
import random
import re
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "mutate-node.py")
WTOOL = os.path.join(ROOT, "tools", "node-mutant-weights.py")
CI = os.path.join(ROOT, ".github", "workflows", "ci.yml")
AGENT = os.path.join(ROOT, ".github", "workflows", "agent-run.yml")
# Measured 2026-12-23 over 21 merge-queue and nightly runs (docs/notes/ci.md, "node mutants"): a shard's
# mutants took up to 1.42 times their weights on the slowest runner, and a job's checkout, install and
# first build took up to 4.5 minutes.
SLOW = 1.42
SETUP = 4.5
BUDGET = 0.70   # of the job's time limit
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("mutate_node", TOOL)
mn = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mn)
ts = mn.time_shards
MUTANTS, _ = mn.load(os.path.join(ROOT, "tests/node/mutants.txt"))
NAMES = [m[0] for m in MUTANTS]


def shard_count():
    """N and the job's time limit from ci.yml, after checking the places that name N agree."""
    with open(CI) as f:
        ci = f.read()
    with open(AGENT) as f:
        agent = f.read()
    job = ci[ci.index("\n  node-mutants-shard:\n"):]
    job = job[:job.index("\n\n")]
    n = int(re.search(r"name: node mutants \(shard \$\{\{ matrix.shard \}\} of (\d+)\)", job).group(1))
    limit = int(re.search(r"timeout-minutes: (\d+)", job).group(1))
    matrix = [int(x) for x in re.search(r"shard: \[([0-9, ]+)\]", job).group(1).split(",")]
    check(matrix == list(range(n)), "ci.yml: the matrix is shards 0 to %d" % (n - 1))
    check(re.findall(r"--shard \$\{\{ matrix.shard \}\}/(\d+)", job) == [str(n)], "ci.yml: --shard I/%d" % n)
    agg = ci[ci.index("\n  node-mutants:\n"):]
    agg = agg[:agg.index("\n\n")]
    check(re.findall(r'\[ "\$#" = (\d+) \]', agg) == [str(n)] and "want %d\"" % n in agg,
          "ci.yml: the job \"node mutants\" wants %d manifests" % n)
    check(re.search(r'"node mutants \(shard %d of (\d+)\)" % i, "node-mutants", shard="%d/(\d+)" % i\) '
                    r'for i in range\((\d+)\)', agent).groups() == (str(n),) * 3,
          "agent-run.yml: the heavy suite runs %d node mutant shards" % n)
    return n, limit


N, LIMIT = shard_count()


def test_pick():
    weights, default = ts.load_weights(mn.WEIGHTS)
    check(len(NAMES) > 100 and len(set(NAMES)) == len(NAMES), "the list: %d mutants, each name once" % len(NAMES))
    shuffled = list(MUTANTS)
    random.Random(7).shuffle(shuffled)
    for n in range(1, N + 1):
        parts = [mn.pick(MUTANTS, k, n, weights, default)[0] for k in range(n)]
        flat = [m[0] for p in parts for m in p]
        check(sorted(flat) == sorted(NAMES) and len(flat) == len(set(flat)),
              "%d shards: each of %d mutants in exactly one shard" % (n, len(NAMES)))
        check(all([m for m in MUTANTS if m in p] == p for p in parts), "%d shards: each shard in list order" % n)
        again = [set(m[0] for m in mn.pick(shuffled, k, n, weights, default)[0]) for k in range(n)]
        check(again == [set(m[0] for m in p) for p in parts], "%d shards: the same split whatever the list order" % n)
    try:
        mn.pick([("a", "f", "x", "y", 0), ("b", "f", "x", "y", 0), ("a", "g", "x", "y", 0)], 0, 2, {}, 1)
        check(False, "a name listed twice is refused")
    except AssertionError:
        check(True, "a name listed twice is refused")


def test_committed_weights():
    weights, default = ts.load_weights(mn.WEIGHTS)
    _, load = mn.pick(MUTANTS, 0, N, weights, default)
    unweighed = [x for x in NAMES if x not in weights]
    print("     %d shards, minutes of mutant time: %s (%d mutants at the default %ss)" % (
        N, " ".join("%.1f" % (t / 60) for t in load), len(unweighed), default))
    worst = max(load) / 60 * SLOW + SETUP
    print("     the fullest shard on the slowest runner seen: %.1f minutes, limit %d" % (worst, LIMIT))
    check(worst <= BUDGET * LIMIT, "the committed weights: no shard of %d above %d%% of its %d minutes (%.1f)" % (
        N, BUDGET * 100, LIMIT, worst))


def manifests(tmp, parts, selection, n=None):
    n = n or N
    paths = []
    for k, p in enumerate(parts):
        path = os.path.join(tmp, "m%d-%d.json" % (k, len(paths)))
        ts.write_manifest(path, p.get("shard", k), n, selection, p["assigned"], p["ran"])
        paths.append(path)
    return paths


def check_cli(paths):
    r = subprocess.run([sys.executable, "-I", TOOL, "--check-manifests", ROOT] + paths,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return r.returncode, r.stdout


def test_manifests():
    weights, default = ts.load_weights(mn.WEIGHTS)
    shards = [[m[0] for m in mn.pick(MUTANTS, k, N, weights, default)[0]] for k in range(N)]
    good = [{"assigned": s, "ran": s} for s in shards]
    with tempfile.TemporaryDirectory() as tmp:
        code, out = check_cli(manifests(tmp, good, NAMES))
        check(code == 0 and "%d shards ran each of the %d selected mutants exactly once" % (N, len(NAMES)) in out,
              "%d good manifests pass" % N)

        def fails(parts, selection, want, what):
            code, out = check_cli(manifests(tmp, parts, selection))
            check(code == 1 and want in out, what + " fails (%s)" % want)

        fails(good[:N - 1], NAMES, "want 0 to %d once each" % (N - 1), "a shard missing")
        fails(good + [good[0]], NAMES, "want 0 to %d once each" % (N - 1), "a shard doubled")
        x = shards[1][0]
        twice = [dict(g) for g in good]
        twice[2] = {"assigned": shards[2] + [x], "ran": shards[2] + [x]}
        fails(twice, NAMES, "%s ran 2 times" % x, "a mutant run in two shards")
        notrun = [dict(g) for g in good]
        notrun[3] = {"assigned": shards[3], "ran": shards[3][1:]}
        fails(notrun, NAMES, "shard 3 ran %d mutants, was given %d" % (len(shards[3]) - 1, len(shards[3])),
              "a shard stopping short")
        fails(notrun, NAMES, "%s ran 0 times" % shards[3][0], "a mutant never run")
        # the shards agree with each other but left a listed mutant out (a stale list)
        y = shards[4][0]
        left = [dict(g) for g in good]
        left[4] = {"assigned": shards[4][1:], "ran": shards[4][1:]}
        fails(left, [z for z in NAMES if z != y], "1 missing (%s)" % y, "a selection without a listed mutant")
        odd = manifests(tmp, good, NAMES)
        with open(odd[5]) as f:
            m = json.load(f)
        m["selection"] = m["selection"][1:]
        with open(odd[5], "w") as f:
            json.dump(m, f)
        code, out = check_cli(odd)
        check(code == 1 and "shard 5 saw another selection" in out, "shards that saw different selections fail")


LOG_NEW = """2026-12-17T07:41:32.0158796Z shard 2 of 6: 3 mutants
2026-12-17T07:43:40.0000000Z unmutated tree built and its tests pass
2026-12-17T07:43:44.5000000Z killed   m-a (by node_route)
2026-12-17T07:43:54.5000000Z SURVIVED m-b (triaged: untested: x)
2026-12-17T07:43:55.0000000Z NOTE     m-b is killed but still triaged: drop its triage line
2026-12-17T07:44:04.5000000Z NOBUILD  m-c
2026-12-17T07:44:04.6000000Z          core/node/x.c:1: error: y
2026-12-17T07:44:07.5000000Z BROKEN   m-d (occurs 0 times)
2026-12-17T07:44:30.0000000Z mutants 4: killed 1, survived 1 (triaged 1), not applied or not compiled 2, 30 s
"""
LOG_OLD = """2026-12-17T05:00:00.0000000Z shard 2 of 6: 3 mutants
2026-12-17T05:02:00.0000000Z killed   m-a (by node_route)
2026-12-17T05:02:20.0000000Z killed   m-b (by node)
2026-12-17T05:02:21.0000000Z killed   m-c (by node)
"""


def test_weights_tool():
    with tempfile.TemporaryDirectory() as tmp:
        logs = []
        for i, text in enumerate([LOG_NEW, LOG_OLD]):
            logs.append(os.path.join(tmp, "job%d.log" % i))
            with open(logs[-1], "w") as f:
                f.write(text)
        w = os.path.join(tmp, "w.json")
        with open(w, "w") as f:
            json.dump({"about": "x", "default_s": 20, "tests": {"m-a": 99, "gone": 7}}, f)
        r = subprocess.run([sys.executable, "-I", WTOOL, "--weights", w] + logs,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        with open(w) as f:
            got = json.load(f)["tests"]
        # m-a: 4.5 (new log; the old log's first mutant is not timed); m-b: median of 10 and 20;
        # m-c: median of 10 and 1; m-d: 3
        want = {"gone": 7, "m-a": 4.5, "m-b": 15.0, "m-c": 5.5, "m-d": 3.0}
        check(r.returncode == 0 and got == want, "weights from the logs' time stamps: %s" % got)
        r = subprocess.run([sys.executable, "-I", WTOOL, "--weights", w, "--prune", logs[0]],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        with open(w) as f:
            got = json.load(f)["tests"]
        check(r.returncode == 0 and got == {"m-a": 4.5, "m-b": 10.0, "m-c": 10.0, "m-d": 3.0},
              "--prune keeps only the mutants seen: %s" % got)


FAKE_GH = """#!/bin/sh
# A stand-in for gh: the run's jobs are 7 and 8; a job's log only with --allow-escape-sequences
# (as gh 2.108), or always (MODE=old: an older gh that does not know the flag).
case "$*" in
  *"runs/42/jobs"*) printf '7\\n8\\n' ;;
  *--allow-escape-sequences*)
    if [ "$MODE" = old ]; then echo "unknown flag: --allow-escape-sequences" >&2; exit 1; fi
    cat "$LOGDIR/$(echo "$*" | sed 's|.*jobs/\\([0-9]*\\)/logs.*|\\1|').log" ;;
  *"/logs"*)
    if [ "$MODE" != old ]; then echo "the response contains terminal escape sequences" >&2; exit 1; fi
    cat "$LOGDIR/$(echo "$*" | sed 's|.*jobs/\\([0-9]*\\)/logs.*|\\1|').log" ;;
  *) echo "unexpected: $*" >&2; exit 2 ;;
esac
"""


def test_weights_from_run():
    with tempfile.TemporaryDirectory() as tmp:
        bindir = os.path.join(tmp, "bin")
        os.mkdir(bindir)
        gh = os.path.join(bindir, "gh")
        with open(gh, "w") as f:
            f.write(FAKE_GH)
        os.chmod(gh, os.stat(gh).st_mode | stat.S_IXUSR)
        for job, text in (("7", LOG_NEW), ("8", LOG_OLD)):
            with open(os.path.join(tmp, job + ".log"), "w") as f:
                f.write(text)
        for mode in ("new", "old"):
            w = os.path.join(tmp, "w.json")
            with open(w, "w") as f:
                json.dump({"about": "x", "default_s": 20, "tests": {}}, f)
            env = dict(os.environ, PATH=bindir + os.pathsep + os.environ.get("PATH", ""), LOGDIR=tmp, MODE=mode)
            r = subprocess.run([sys.executable, "-I", WTOOL, "--weights", w, "--run", "42"], env=env,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            with open(w) as f:
                got = json.load(f)["tests"]
            check(r.returncode == 0 and got == {"m-a": 4.5, "m-b": 15.0, "m-c": 5.5, "m-d": 3.0},
                  "--run through %s gh: the logs of the run's shards (%s)" % (mode, got or r.stdout.strip()))


if __name__ == "__main__":
    test_pick()
    test_committed_weights()
    test_manifests()
    test_weights_tool()
    test_weights_from_run()
    if failures:
        print("FAIL: %d checks failed" % len(failures))
        sys.exit(1)
    print("PASS")
