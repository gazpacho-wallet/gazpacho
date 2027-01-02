#!/usr/bin/env python3
"""Test for tools/mutate-node.py's shards by measured time and their manifests.

    python3 -I tests/tools/test_node_mutant_shards.py

0. CI's shard count is written once: the matrix of ci.yml's job
   node-mutants-shard (0 to N-1). The job's name and --shard take it from
   strategy.job-total, "node mutants" writes no count (tools/mutate-node.py
   --check-manifests reads the matrix, with ci.yml in its checkout), and
   agent-run.yml's heavy suite reads the matrix of the commit under test (its
   code, run here on ci.yml, gives N). No other place names a count.
1. pick(): for the real list (tests/node/mutants.txt and its folder) and the
   committed weights, at 1 to N shards, every mutant is in exactly one shard,
   each shard keeps list order, and the split is the same whatever order the
   list comes in.
2. The committed weights at CI's N shards: the fullest shard on the slowest
   runner seen (tools/mutate-node.py SLOW times its weights) plus the setup
   (SETUP minutes, no less than the setup last measured) stays within ALARM (70 %) of the job's timeout-minutes.
   When it does not, the failure names the command that proposes a shard
   count and says it is a CI gating change needing a CI-change review.
2a. New mutants need no edit of the weights file: default_s is "p95", the
   95th percentile of the measured weights, computed when the file is read
   (tools/time_shards.py; a bad percentile or a bad weight is refused);
   the list plus 120 mutants the file does not know still splits into N
   shards holding each mutant once, the new ones counted at that default.
   --plan prints the split, the worst case and the smallest shard count
   within TARGET (50 %) of the limit, and that count is right.
3. --check-manifests, the CLI CI's "node mutants" runs, on the real list:
   N good manifests pass; it fails, naming the fault, when a shard is
   missing or doubled, a mutant ran twice or not at all, a shard ran other
   mutants than it was given, or the selection is not the list (a mutant
   left out of every shard), or the run has another shard count than ci.yml's
   matrix.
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
SLOW, SETUP, BUDGET = mn.SLOW, mn.SETUP, mn.ALARM


def job_block(text, job):
    block = text[text.index("\n  %s:\n" % job) + 1:]
    end = re.search(r"\n  [A-Za-z0-9_-]+:\n", block)
    return block[:end.start()] if end else block


def agent_count(agent, ci):
    """Run agent-run.yml's code that reads the node mutant shard count, on ci.yml; its N."""
    lines = agent.split("\n")
    start = next(i for i, x in enumerate(lines) if "# The node mutant shard count" in x)
    end = next(i for i in range(start, len(lines)) if lines[i].strip().startswith("jobs += [job(\"node-mutants-"))
    code = "\n".join(x[14:] for x in lines[start:end])

    class Done:
        stdout = ci

    def err(msg):
        raise AssertionError(msg)
    env = {"re": re, "sha": "HEAD", "err": err,
           "subprocess": type("S", (), {"run": staticmethod(lambda *a, **k: Done)})}
    exec(code, env)
    return env["nn"], "\n".join(lines[start:end + 1])


def shard_count():
    """N and the job's time limit from ci.yml, after checking that only its matrix names N."""
    with open(CI) as f:
        ci = f.read()
    with open(AGENT) as f:
        agent = f.read()
    n, limit = mn.ci_shards(CI)
    job = job_block(ci, "node-mutants-shard")
    check("name: node mutants (shard ${{ matrix.shard }} of ${{ strategy.job-total }})" in job,
          "ci.yml: the shards' name takes N from strategy.job-total")
    check(job.count("--shard ") == 1 and "--shard ${{ matrix.shard }}/${{ strategy.job-total }} " in job,
          "ci.yml: --shard takes N from strategy.job-total")
    check(len(re.findall(r"shard: \[", job)) == 1, "ci.yml: one matrix line, shards 0 to %d" % (n - 1))
    agg = job_block(ci, "node-mutants")
    check(not re.search(r'"\$#" *(=|-eq) *\d', agg) and not re.search(r"want \d+", agg)
          and ".github/workflows/ci.yml" in agg and "tools/mutate-node.py --check-manifests . " in agg,
          "ci.yml: \"node mutants\" writes no count; --check-manifests reads the matrix (ci.yml checked out)")
    node_lines = [x for x in agent.split("\n") if "node-mutants" in x or "node mutants" in x]
    check(not any(re.search(r"of \d|/\d+\b|range\(\d", x) for x in node_lines),
          "agent-run.yml: no node mutant shard count written")
    got, code = agent_count(agent, ci)
    check(got == n and "node-mutants-shard" in code and "range(nn)" in code,
          "agent-run.yml: the heavy suite reads %d node mutant shards from ci.yml's matrix (%s)" % (n, got))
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
        check(all([m for m in MUTANTS if m in q] == p for p, q in [(p, set(p)) for p in parts]), "%d shards: each shard in list order" % n)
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
    ok = worst <= BUDGET * LIMIT
    check(ok, "the committed weights: no shard of %d above %d%% of its %d minutes (%.1f)" % (
        N, BUDGET * 100, LIMIT, worst))
    if not ok:
        _, need, _ = mn.plan(MUTANTS, N, LIMIT, weights, default)
        print("     TO FIX: run `python3 -I tools/mutate-node.py --plan`; it names the shard count to set (%d now).\n"
              "     Set it in the matrix of node-mutants-shard in .github/workflows/ci.yml (shard: [0, ..., %d]),\n"
              "     the one place the count is written. Or, if the mutants' measured times changed, refresh the\n"
              "     weights from a green merge-queue run: python3 -I tools/node-mutant-weights.py --run RUN_ID --prune.\n"
              "     Either is a CI gating change: say so in the pull request and ask for a CI-change review." % (
                  need, need - 1))


def test_setup():
    """SETUP was 4.5 minutes until 2027-01-02, while a shard's setup took up to twice that."""
    with open(mn.WEIGHTS) as f:
        measured = json.load(f).get("setup_min")
    low = lambda setup: measured is None or setup < measured
    check(not low(SETUP), "SETUP (%.1f minutes) is no less than the longest setup measured (%s)" % (SETUP, measured))
    check(low(4.5), "the 4.5 minutes it was are")


def test_new_mutants():
    with open(mn.WEIGHTS) as f:
        raw = json.load(f)
    weights, default = ts.load_weights(mn.WEIGHTS)
    v = sorted(weights.values())
    check(raw["default_s"] == "p95" and default == ts.percentile(v, 95)
          and sum(1 for x in v if x <= default) >= 0.95 * len(v) and sum(1 for x in v if x < default) < 0.95 * len(v),
          "default_s \"p95\": a new mutant counts as %ss, the 95th percentile of %d weights" % (default, len(v)))
    check(ts.percentile([5, 1, 3, 2, 4], 50) == 3 and ts.percentile([5, 1, 3, 2, 4], 100) == 5
          and ts.percentile([5, 1, 3, 2, 4], 1) == 1, "percentile by nearest rank")
    with tempfile.TemporaryDirectory() as tmp:
        for bad in ("p0", "p101", "95", "p9x", True, 0, -1):
            path = os.path.join(tmp, "w.json")
            with open(path, "w") as f:
                json.dump({"default_s": bad, "tests": {"a": 1}}, f)
            try:
                ts.load_weights(path)
                check(False, "default_s %r is refused" % (bad,))
            except ValueError:
                check(True, "default_s %r is refused" % (bad,))
        with open(path, "w") as f:
            json.dump({"default_s": "p95", "tests": {}}, f)
        try:
            ts.load_weights(path)
            check(False, "a percentile of no weights is refused")
        except ValueError:
            check(True, "a percentile of no weights is refused")
    added = [("new-%03d" % i, "core/node/route.c", "x", "y", 0) for i in range(120)]
    more = MUTANTS + added
    parts = [mn.pick(more, k, N, weights, default)[0] for k in range(N)]
    flat = [m[0] for p in parts for m in p]
    check(sorted(flat) == sorted(m[0] for m in more) and len(flat) == len(set(flat)),
          "%d shards: the list and 120 unweighed mutants, each in exactly one shard" % N)
    _, load = mn.pick(more, 0, N, weights, default)
    _, base = mn.pick(MUTANTS, 0, N, weights, default)
    check(abs(sum(load) - sum(base) - 120 * default) < 1e-6,
          "the 120 new mutants count %ss each (%.1f more minutes)" % (default, (sum(load) - sum(base)) / 60))
    text, need, worst = mn.plan(MUTANTS, N, LIMIT, weights, default)
    fits = [mn.worst_minutes(ts.split(NAMES, k, weights, default)[1]) <= mn.TARGET * LIMIT for k in (need - 1, need)]
    check(fits == [need == 1, True], "plan(): %d is the smallest shard count within %d%% of %d minutes" % (
        need, mn.TARGET * 100, LIMIT))
    # Not a gate (the alarm is test 2's): how far CI's count is from the target.
    print("     CI's %d shards: the worst shard %.1f minutes, %.0f%% of %d (target %d%%, alarm %d%%)" % (
        N, worst, 100 * worst / LIMIT, LIMIT, mn.TARGET * 100, mn.ALARM * 100))
    r = subprocess.run([sys.executable, "-I", TOOL, "--plan"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       text=True)
    check(r.returncode == 0 and "the smallest shard count within 50 %% of the limit: %d" % need in r.stdout
          and "CI runs %d " % N in r.stdout, "--plan prints the split and the count to set:\n" + r.stdout.strip())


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
        # a run of N-1 shards that agree with each other: CI's matrix says N
        fewer = [{"assigned": [m[0] for m in mn.pick(MUTANTS, k, N - 1, weights, default)[0]]} for k in range(N - 1)]
        for f in fewer:
            f["ran"] = f["assigned"]
        code, out = check_cli(manifests(tmp, fewer, NAMES, N - 1))
        check(code == 1 and "want %d (ci.yml's matrix)" % N in out, "a run of %d shards, not ci.yml's %d, fails" % (
            N - 1, N))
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
            data = json.load(f)
        got = data["tests"]
        check(data["setup_min"] == 2.1, "the longest setup, from a job's first line to its tree built and tested: %s" % data["setup_min"])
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
    test_setup()
    test_new_mutants()
    test_manifests()
    test_weights_tool()
    test_weights_from_run()
    if failures:
        print("FAIL: %d checks failed" % len(failures))
        sys.exit(1)
    print("PASS")
