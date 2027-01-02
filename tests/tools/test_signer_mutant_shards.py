#!/usr/bin/env python3
"""Test for tools/mutate-signer.py's shards by measured time and their manifests.

    python3 -I tests/tools/test_signer_mutant_shards.py

0. CI's shard count is written once: the matrix of ci.yml's job
   signer-mutants-shard (0 to N-1). The job's name and --shard take it from
   strategy.job-total, "signer mutants" writes no count (tools/mutate-signer.py
   --check-manifests reads the matrix, with ci.yml in its checkout), and
   agent-run.yml's heavy suite reads the matrix of the commit under test (its
   code, run here on ci.yml, gives N). No other place names a count.
1. pick(): for the real list (signer/tests/mutants.txt and its folder) and the
   committed weights, at 1 to N shards (6 at least), every mutant is in
   exactly one shard, each shard keeps list order, and the split is the same
   whatever order the list comes in; a name listed twice is refused. The
   split is by the committed weights and the names alone (tools/time_shards.py:
   longest first to the least loaded shard, ties by name), nothing of the
   process or the machine.
2. The committed weights at CI's N shards: the fullest shard on the slowest
   runner seen (tools/mutate-signer.py SLOW times its weights) plus the setup
   (SETUP minutes) stays within ALARM (60 %) of the job's timeout-minutes,
   which is still 45. When it does not, the failure names the command that
   proposes a shard count and says it is a CI gating change needing a
   CI-change review.
   The weights are not trusted when they no longer describe the list: at most
   UNMEASURED (5 %) of the mutants may have no measured weight, and the
   default those count as is at least DEFAULT_FLOOR seconds; the file as it
   was on 2026-12-29 (87 of 567 unmeasured, at 14.4 s) fails both.
3. A few new mutants need no edit of the weights file: default_s is "p95", the
   95th percentile of the measured weights; the list plus 60 mutants the
   file does not know still splits into N shards holding each mutant once,
   the new ones counted at that default. --plan prints the split, the worst
   case and the smallest shard count within TARGET (50 %) of the limit, and
   that count is right.
4. --check-manifests, the CLI CI's "signer mutants" runs, on the real list:
   N good manifests pass; it fails, naming the fault, when a shard is missing
   or doubled, a mutant ran twice or not at all, a shard ran other mutants
   than it was given, the selection is not the list, or the run has another
   shard count than ci.yml's matrix.
5. The tool itself, on the check-tags.py mutants only (no build: each runs
   tests/tools/test_check_tags.py on a copy): two shards, each writes a
   manifest, the two cover those mutants once, and the "unmutated tree built"
   line reaches the pipe before the run ends (line-buffered output, which the
   weights are read from).
6. tools/node-mutant-weights.py --signer on a made-up job log: the signer's
   result words ("triaged", "BAD" as well) are timed, into the given file.
Standard library only; nothing is built.
"""
import importlib.util
import json
import os
import random
import re
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "mutate-signer.py")
WTOOL = os.path.join(ROOT, "tools", "node-mutant-weights.py")
CI = os.path.join(ROOT, ".github", "workflows", "ci.yml")
AGENT = os.path.join(ROOT, ".github", "workflows", "agent-run.yml")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("mutate_signer", TOOL)
ms = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ms)
ts = ms.time_shards
MUTANTS, _ = ms.load(os.path.join(ROOT, "signer", "tests", "mutants.txt"))
NAMES = [m[0] for m in MUTANTS]


def job_block(text, job):
    block = text[text.index("\n  %s:\n" % job) + 1:]
    end = re.search(r"\n  [A-Za-z0-9_-]+:\n", block)
    return block[:end.start()] if end else block


def agent_count(agent, ci):
    """Run agent-run.yml's code that reads the signer mutant shard count, on ci.yml; its N."""
    lines = agent.split("\n")
    start = next(i for i, x in enumerate(lines) if "# The signer mutant shard count" in x)
    end = next(i for i in range(start, len(lines)) if lines[i].strip().startswith("jobs += [job(\"signer-mutants-"))
    code = "\n".join(x[14:] for x in lines[start:end])

    def err(msg):
        raise AssertionError(msg)
    env = {"re": re, "ci": ci, "err": err}
    exec(code, env)
    return env["sn"], "\n".join(lines[start:end + 1])


def shard_count():
    """N and the job's time limit from ci.yml, after checking that only its matrix names N."""
    with open(CI) as f:
        ci = f.read()
    with open(AGENT) as f:
        agent = f.read()
    n, limit = ms.ci_shards(CI)
    job = job_block(ci, "signer-mutants-shard")
    check("name: signer mutants (shard ${{ matrix.shard }} of ${{ strategy.job-total }})" in job,
          "ci.yml: the shards' name takes N from strategy.job-total")
    check(job.count("--shard ") == 1 and "--shard ${{ matrix.shard }}/${{ strategy.job-total }} " in job,
          "ci.yml: --shard takes N from strategy.job-total")
    check(len(re.findall(r"shard: \[", job)) == 1, "ci.yml: one matrix line, shards 0 to %d" % (n - 1))
    check(limit == 45, "ci.yml: the shards' limit is still 45 minutes (%d)" % limit)
    agg = job_block(ci, "signer-mutants")
    check(not re.search(r'"\$#" *(=|-eq) *\d', agg) and not re.search(r"want \d+", agg)
          and ".github/workflows/ci.yml" in agg and "tools/mutate-signer.py --check-manifests . " in agg,
          "ci.yml: \"signer mutants\" writes no count; --check-manifests reads the matrix (ci.yml checked out)")
    check("name: signer mutants\n" in agg and "needs: [changes, signer-mutants-shard]" in agg and "always()" in agg
          and '[ "$RESULT" = success ] || { echo "::error::signer mutants: a job failed or was cancelled' in agg,
          "ci.yml: the required check keeps its name \"signer mutants\", needs the shards, runs always, and fails "
          "unless every shard passed")
    signer_lines = [x for x in agent.split("\n") if "signer-mutants-" in x or "signer mutants (" in x]
    check(signer_lines and not any(re.search(r"of \d|/\d+\b|range\(\d", x) for x in signer_lines),
          "agent-run.yml: no signer mutant shard count written")
    got, code = agent_count(agent, ci)
    check(got == n and "signer-mutants-shard" in code and "range(sn)" in code,
          "agent-run.yml: the heavy suite reads %d signer mutant shards from ci.yml's matrix (%s)" % (n, got))
    return n, limit


N, LIMIT = shard_count()


def test_pick():
    weights, default = ts.load_weights(ms.WEIGHTS)
    check(len(NAMES) > 100 and len(set(NAMES)) == len(NAMES), "the list: %d mutants, each name once" % len(NAMES))
    shuffled = list(MUTANTS)
    random.Random(7).shuffle(shuffled)
    for n in range(1, max(N, 6) + 1):
        parts = [ms.pick(MUTANTS, k, n, weights, default)[0] for k in range(n)]
        flat = [m[0] for p in parts for m in p]
        check(sorted(flat) == sorted(NAMES) and len(flat) == len(set(flat)),
              "%d shards: each of %d mutants in exactly one shard" % (n, len(NAMES)))
        check(all([m for m in MUTANTS if m in p] == p for p in parts), "%d shards: each shard in list order" % n)
        again = [set(m[0] for m in ms.pick(shuffled, k, n, weights, default)[0]) for k in range(n)]
        check(again == [set(m[0] for m in p) for p in parts], "%d shards: the same split whatever the list order" % n)
    try:
        ms.pick([("a", "f", "x", "y", 0), ("b", "f", "x", "y", 0), ("a", "g", "x", "y", 0)], 0, 2, {}, 1)
        check(False, "a name listed twice is refused")
    except AssertionError:
        check(True, "a name listed twice is refused")


def test_committed_weights():
    weights, default = ts.load_weights(ms.WEIGHTS)
    _, load = ms.pick(MUTANTS, 0, N, weights, default)
    unweighed = [x for x in NAMES if x not in weights]
    print("     %d shards, minutes of mutant time: %s (%d mutants at the default %ss)" % (
        N, " ".join("%.1f" % (t / 60) for t in load), len(unweighed), default))
    worst = ms.worst_minutes(load)
    print("     the fullest shard on the slowest runner seen: %.1f minutes, limit %d" % (worst, LIMIT))
    ok = worst <= ms.ALARM * LIMIT
    check(ok, "the committed weights: no shard of %d above %d%% of its %d minutes (%.1f)" % (
        N, ms.ALARM * 100, LIMIT, worst))
    if not ok:
        _, need, _ = ms.plan(MUTANTS, N, LIMIT, weights, default)
        print("     TO FIX: run `python3 -I tools/mutate-signer.py --plan`; it names the shard count to set (%d now).\n"
              "     Set it in the matrix of signer-mutants-shard in .github/workflows/ci.yml (shard: [0, ..., %d]),\n"
              "     the one place the count is written. Or, if the mutants' measured times changed, refresh the\n"
              "     weights from a green merge-queue run: python3 -I tools/node-mutant-weights.py --signer --run RUN_ID\n"
              "     --prune. Either is a CI gating change: say so in the pull request and ask for a CI-change review."
              % (need, need - 1))
    stale = ms.stale_weights(NAMES, weights, default)
    check(not stale, "the weights describe the list: %d of %d mutants unmeasured, the default %ss%s" % (
        len(unweighed), len(NAMES), default, "".join("\n     " + x for x in stale)))
    # what the check must refuse: unmeasured mutants past the share, a low default, and the two together as they were
    room = int(ms.UNMEASURED * len(NAMES))
    full = {x: 20.0 for x in NAMES}
    few, many = ({x: 20.0 for x in NAMES[k:]} for k in (room, room + 1))
    check(ms.stale_weights(NAMES, full, ms.DEFAULT_FLOOR) == [] and ms.stale_weights(NAMES, few, ms.DEFAULT_FLOOR) == [],
          "stale_weights(): %d unmeasured of %d are let through" % (room, len(NAMES)))
    got = ms.stale_weights(NAMES, many, ms.DEFAULT_FLOOR)
    check(len(got) == 1 and "no measured weight" in got[0] and NAMES[0] in got[0],
          "stale_weights(): %d unmeasured are refused, by name" % (room + 1))
    got = ms.stale_weights(NAMES, few, ms.DEFAULT_FLOOR - 0.1)
    check(len(got) == 1 and "default" in got[0], "stale_weights(): a default under %ss is refused" % ms.DEFAULT_FLOOR)
    check(len(ms.stale_weights(NAMES, {x: 11.0 for x in NAMES[87:]}, 14.4)) == 2,
          "stale_weights(): 87 unmeasured at 14.4 s, as on 2026-12-29, are refused twice")
    check(0 < ms.UNMEASURED <= 0.05 and ms.DEFAULT_FLOOR >= 22.0, "at most 5 % unmeasured, the default at least 22 s")
    check(0.5 < ms.ALARM <= 0.60 and 0 < ms.TARGET <= 0.50 and ms.SLOW >= 1.25 and ms.SETUP >= 2.3,
          "the alarm is at most 60 %, the target at most 50 %, the slow factor and setup at least those measured")
    # both copies of the signer (SOLO-SWITCHES.md 7, step 7): never counted as less than the release copy alone
    both = ms.both_weights(MUTANTS, weights, default)
    check(ms.BOTH >= 1.0 and sorted(both) == sorted(NAMES) and all(both[x] >= weights.get(x, default) for x in NAMES)
          and all(both[m[0]] == ms.BOTH * weights.get(m[0], default) for m in MUTANTS if m[1].startswith("signer/")),
          "both copies: a mutant of signer/ counts %.1f times its weight, no mutant less than its weight" % ms.BOTH)


def test_new_mutants():
    with open(ms.WEIGHTS) as f:
        raw = json.load(f)
    weights, default = ts.load_weights(ms.WEIGHTS)
    v = sorted(weights.values())
    check(raw["default_s"] == "p95" and default == ts.percentile(v, 95),
          "default_s \"p95\": a new mutant counts as %ss, the 95th percentile of %d weights" % (default, len(v)))
    added = [("new-%03d" % i, "signer/signer.c", "x", "y", 0) for i in range(60)]
    more = MUTANTS + added
    parts = [ms.pick(more, k, N, weights, default)[0] for k in range(N)]
    flat = [m[0] for p in parts for m in p]
    check(sorted(flat) == sorted(m[0] for m in more) and len(flat) == len(set(flat)),
          "%d shards: the list and 60 unweighed mutants, each in exactly one shard" % N)
    _, load = ms.pick(more, 0, N, weights, default)
    _, base = ms.pick(MUTANTS, 0, N, weights, default)
    check(abs(sum(load) - sum(base) - 60 * ms.BOTH * default) < 1e-6,
          "the 60 new mutants count %ss a copy each (%.1f more minutes)" % (default, (sum(load) - sum(base)) / 60))
    text, need, worst = ms.plan(MUTANTS, N, LIMIT, weights, default)
    both = ms.both_weights(MUTANTS, weights, default)
    fits = [ms.worst_minutes(ts.split(NAMES, k, both, default)[1]) <= ms.TARGET * LIMIT for k in (need - 1, need)]
    check(fits == [need == 1, True], "plan(): %d is the smallest shard count within %d%% of %d minutes" % (
        need, ms.TARGET * 100, LIMIT))
    # Not a gate (the alarm is test 2's): how far CI's count is from the target.
    print("     CI's %d shards: the worst shard %.1f minutes, %.0f%% of %d (target %d%%, alarm %d%%)" % (
        N, worst, 100 * worst / LIMIT, LIMIT, ms.TARGET * 100, ms.ALARM * 100))
    # one mutant longer than the target: no count helps, and plan() ends
    _, need1, _ = ms.plan([("a", "f", "x", "y", 0), ("b", "f", "x", "y", 0)], 1, LIMIT, {"a": 3000.0, "b": 1.0}, 1.0)
    check(need1 == 2, "plan(): a mutant longer than the target alone ends the search at one mutant a shard")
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
    n = N
    weights, default = ts.load_weights(ms.WEIGHTS)
    shards = [[m[0] for m in ms.pick(MUTANTS, k, n, weights, default)[0]] for k in range(n)]
    good = [{"assigned": s, "ran": s} for s in shards]
    with tempfile.TemporaryDirectory() as tmp:
        code, out = check_cli(manifests(tmp, good, NAMES, n))
        check(code == 0 and "%d shards ran each of the %d selected mutants exactly once" % (n, len(NAMES)) in out,
              "%d good manifests pass" % n)

        def fails(parts, selection, want, what):
            code, out = check_cli(manifests(tmp, parts, selection, n))
            check(code == 1 and want in out, what + " fails (%s)" % want)

        want_all = "want 0 to %d once each" % (n - 1)
        fails(good[:-1], NAMES, want_all, "a shard missing")
        fails(good + [good[0]], NAMES, want_all, "a shard doubled")
        x = shards[0][0]
        twice = [dict(g) for g in good]
        twice[1] = {"assigned": shards[1] + [x], "ran": shards[1] + [x]}
        fails(twice, NAMES, "%s ran 2 times" % x, "a mutant run in two shards")
        notrun = [dict(g) for g in good]
        notrun[1] = {"assigned": shards[1], "ran": shards[1][1:]}
        fails(notrun, NAMES, "shard 1 ran %d mutants, was given %d" % (len(shards[1]) - 1, len(shards[1])),
              "a shard stopping short")
        fails(notrun, NAMES, "%s ran 0 times" % shards[1][0], "a mutant never run")
        # the shards agree with each other but left a listed mutant out (a stale list)
        y = shards[-1][0]
        left = [dict(g) for g in good]
        left[-1] = {"assigned": shards[-1][1:], "ran": shards[-1][1:]}
        fails(left, [z for z in NAMES if z != y], "1 missing (%s)" % y, "a selection without a listed mutant")
        odd = manifests(tmp, good, NAMES, n)
        with open(odd[1]) as f:
            m = json.load(f)
        m["selection"] = m["selection"][1:]
        with open(odd[1], "w") as f:
            json.dump(m, f)
        code, out = check_cli(odd)
        check(code == 1 and "shard 1 saw another selection" in out, "shards that saw different selections fail")
        # a whole run at another shard count than ci.yml's matrix (the old three, each mutant still once)
        three = [[m[0] for m in ms.pick(MUTANTS, k, 3, weights, default)[0]] for k in range(3)]
        code, out = check_cli(manifests(tmp, [{"assigned": x, "ran": x} for x in three], NAMES, 3))
        check(code == 1 and "3 manifests of 3 shards, want %d (ci.yml's matrix)" % n in out,
              "a run of 3 shards, each mutant once, fails: CI's count is %d" % n)


def test_tool_run():
    tags = [m[0] for m in MUTANTS if m[1] == "tools/check-tags.py"]
    check(len(tags) >= 2, "the list has check-tags.py mutants to run (%d)" % len(tags))
    with tempfile.TemporaryDirectory() as tmp:
        paths = []
        for k in range(2):
            paths.append(os.path.join(tmp, "manifest-%d.json" % k))
            start = time.time()
            p = subprocess.Popen([sys.executable, "-I", TOOL, ROOT, os.path.join(tmp, "work"), "--shard", "%d/2" % k,
                                  "--manifest", paths[-1]] + tags,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            seen, lines = None, []
            for line in p.stdout:
                lines.append(line)
                if line.startswith("unmutated tree built"):
                    seen = time.time()
            code = p.wait()
            end = time.time()
            out = "".join(lines)
            check(code == 0 and "shard %d of 2: " % k in out, "shard %d of 2 of the check-tags.py mutants passes" % k)
            if code:
                print(out[-2000:])
            # each of its mutants runs a test of about a second: a block-buffered pipe would deliver the line at exit
            mine = len(re.findall(r"^(?:killed|triaged) ", out, re.M))
            check(seen is not None and (mine < 2 or end - seen >= 0.5),
                  "shard %d: the line before the first mutant arrives while the run goes on (%.1f s before its end)"
                  % (k, end - seen if seen else -1))
        ms_ = []
        for path in paths:
            with open(path) as f:
                ms_.append(json.load(f))
        ran = sorted(x for m in ms_ for x in m["ran"])
        check(ran == sorted(tags) and all(m["selection"] == sorted(tags) for m in ms_),
              "the two shards' manifests: each check-tags.py mutant ran once")
        check(ts.check_manifests(paths, "the signer mutant shards", "mutant") == 0, "the two manifests check")


LOG = """2026-12-18T07:41:32.0158796Z shard 1 of 3: 4 mutants
2026-12-18T07:43:40.0000000Z unmutated tree built and its tests pass
2026-12-18T07:43:44.5000000Z killed   s-a
2026-12-18T07:43:54.5000000Z triaged  s-b (equivalent: x)
2026-12-18T07:44:04.5000000Z BAD      s-c (does not compile)
2026-12-18T07:44:04.6000000Z signer/x.c:1: error: y
2026-12-18T07:44:07.5000000Z SURVIVED s-d
2026-12-18T07:44:30.0000000Z 4 mutants: 1 killed, 1 survived untriaged, 1 triaged, 1 bad, 50 s
"""


def test_weights_tool():
    with tempfile.TemporaryDirectory() as tmp:
        log = os.path.join(tmp, "job.log")
        with open(log, "w") as f:
            f.write(LOG)
        w = os.path.join(tmp, "w.json")
        with open(w, "w") as f:
            json.dump({"about": "x", "default_s": 20, "tests": {"s-a": 99, "gone": 7}}, f)
        slower = os.path.join(tmp, "slower.log")   # the same shard on a slower runner: s-a takes 6 s, the rest as above
        with open(slower, "w") as f:
            f.write(LOG.replace("07:43:40.0", "07:43:38.5"))
        r = subprocess.run([sys.executable, "-I", WTOOL, "--signer", "--weights", w, slower, log, log],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        with open(w) as f:
            got = json.load(f)["tests"]
        want = {"gone": 7, "s-a": 6.0, "s-b": 10.0, "s-c": 10.0, "s-d": 3.0}
        check(r.returncode == 0 and got == want, "--signer: the slowest time in the logs, from their time stamps: %s" % got)


if __name__ == "__main__":
    test_pick()
    test_committed_weights()
    test_new_mutants()
    test_manifests()
    test_tool_run()
    test_weights_tool()
    if failures:
        print("FAIL: %d checks failed" % len(failures))
        sys.exit(1)
    print("PASS")
