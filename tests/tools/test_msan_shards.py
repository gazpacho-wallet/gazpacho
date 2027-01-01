#!/usr/bin/env python3
"""Test for tools/msan-shard.py, CI's MemorySanitizer shards by measured time, and their manifests.

    python3 -I tests/tools/test_msan_shards.py

1. plan(): for the committed weights file, with tests it does not list and a
   fixture group, for 1 to 7 shards: every test is in exactly one shard, a
   fixture's tests share one, the split is the same whatever the input order,
   and no shard is above the even share by more than the longest item. A test
   listed twice is refused.
2. The committed weights at CI's shard count (read from ci.yml's job
   msan-shard: its name "of N", its matrix 0 to N-1, its --shard I/N and the
   aggregator's N manifests, all the same N): every shard is at most 20
   minutes of tests on a 4-core runner, and with the most setup and build
   seen (SETUP_MINUTES) at most 70 % of the job's timeout-minutes (read from
   ci.yml), and no single test is above 20 minutes; when this fails, refresh the weights, split the test or add a
   shard (docs/notes/ci.md). The required job keeps the name "clang
   MemorySanitizer", needs every shard, and runs when one failed.
3. --check-manifests passes one run's good manifests and fails, naming the
   fault, when a shard is missing or doubled, a test ran twice or not at all,
   or the shards saw different selections.
4. End to end, with a stand-in ctest on PATH in a throwaway build folder:
   three shards run each test once (the fixture's two together), their
   manifests pass the check, ctest is given the weights as its cost data and
   the shard's tests only, and a shard whose ctest runs a test it was not
   given fails.
Standard library only; nothing is built.
"""
import importlib.util
import json
import os
import re
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "msan-shard.py")
WEIGHTS = os.path.join(ROOT, "tools", "msan-weights.json")
CI = os.path.join(ROOT, ".github", "workflows", "ci.yml")
SHARD_MINUTES = 20    # of tests, 4 at a time
SETUP_MINUTES = 15.5  # a job's time less its tests: the most in merge-queue runs 53053621621 and 53083356464
LIMIT_SHARE = 0.7     # of the job's timeout-minutes
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("msan_shard", TOOL)
ms = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ms)


def test_plan():
    weights, default = ms.load_weights(WEIGHTS)
    tests = [(x, []) for x in sorted(weights)] + [("new_test_a", []), ("new_test_b", []),
                                                    ("fx_setup", ["f1"]), ("fx_user", ["f1"]), ("fx_user2", ["f1"])]
    names = [t[0] for t in tests]
    for n in range(1, 8):
        shards, load = ms.plan(tests, n, weights, default)
        flat = [x for sh in shards for x in sh]
        check(sorted(flat) == sorted(names) and len(flat) == len(set(flat)),
              "%d shards: each of %d tests in exactly one shard" % (n, len(names)))
        check(sum(1 for sh in shards if {"fx_setup", "fx_user", "fx_user2"} & set(sh)) == 1 and
              any({"fx_setup", "fx_user", "fx_user2"} <= set(sh) for sh in shards),
              "%d shards: the fixture's three tests share one shard" % n)
        again, _ = ms.plan(list(reversed(tests)), n, weights, default)
        check(again == shards, "%d shards: the same split whatever the input order" % n)
        w = [weights.get(x, default) for x in names]
        check(max(load) <= sum(w) / n + max(max(w), 3 * default), "%d shards: none above the even share by more "
              "than the longest item" % n)
        check(all(abs(load[k] - sum(weights.get(x, default) for x in shards[k])) < 1e-6 for k in range(n)),
              "%d shards: the loads are the shards' weights" % n)
    try:
        ms.plan([("a", []), ("b", []), ("a", [])], 2, {}, 1)
        check(False, "a test listed twice is refused")
    except AssertionError:
        check(True, "a test listed twice is refused")


def ci_jobs():
    with open(CI) as f:
        ci = f.read()
    body = ci[ci.index("\njobs:\n"):]
    parts = re.split(r"\n  ([A-Za-z0-9_-]+):\n", body)
    return {parts[i]: parts[i + 1] for i in range(1, len(parts), 2)}


def ci_shards():
    """N, from ci.yml's MemorySanitizer shards, checked against every other place that names it; None if they differ."""
    js = ci_jobs()
    job, agg = js.get("msan-shard", ""), js.get("msan", "")
    name = re.findall(r"name: clang MemorySanitizer \(shard \$\{\{ matrix\.shard \}\} of (\d+)\)", job)
    matrix = re.findall(r"\n        shard: \[([0-9, ]+)\]", job)
    run = re.findall(r"--shard \$\{\{ matrix\.shard \}\}/(\d+) ", job)
    want = re.findall(r'\[ "\$#" = (\d+) \] && \[ -e "\$1" \] \|\| \{ echo "::error::\$# MemorySanitizer manifests, '
                      r'want (\d+)"', agg)
    ok = len(name) == 1 and len(matrix) == 1 and len(run) == 1 and len(want) == 1
    check(ok, "ci.yml names the MemorySanitizer shard count once in each place")
    if not ok:
        return None
    n = int(name[0])
    same = ([int(x) for x in matrix[0].split(",")] == list(range(n)) and int(run[0]) == n and
            int(want[0][0]) == n == int(want[0][1]))
    check(same, "every place says %d MemorySanitizer shards (the job's name, matrix, --shard, the manifests)" % n)
    # the required check: its name unchanged, it needs the shards, runs when one failed, and tests their result
    check(("\n" + agg).startswith("\n    name: clang MemorySanitizer\n") and "needs: [changes, msan-shard]" in agg and
          re.search(r"\n    if: >-\n      always\(\) ", agg) is not None and
          '[ "$RESULT" = success ]' in agg and "RESULT: ${{ needs.msan-shard.result }}" in agg,
          "the job named clang MemorySanitizer needs the shards, runs always() and fails unless they all passed")
    check(re.search(r"\n    if: >-\n      !cancelled\(\) && github\.event\.pull_request\.draft != true", job) is not None,
          "the shards skip on a draft")
    return n if same else None


def test_committed_balance():
    weights, default = ms.load_weights(WEIGHTS)
    check(default >= 60, "the default for a new test is at least a minute (%ss)" % default)
    n = ci_shards()
    if n is None:
        return
    _, load = ms.plan([(x, []) for x in sorted(weights)], n, weights, default)
    worst = max(load) / 4 / 60
    check(worst <= SHARD_MINUTES, "%d shards: the heaviest is %.1f minutes of tests on 4 cores, at most %d" % (
        n, worst, SHARD_MINUTES))
    limit = re.findall(r"\n    timeout-minutes: (\d+)\n", ci_jobs().get("msan-shard", ""))
    check(len(limit) == 1, "the MemorySanitizer shard job has one timeout-minutes (%s)" % limit)
    if len(limit) == 1:
        check(worst + SETUP_MINUTES <= LIMIT_SHARE * int(limit[0]), "with %.1f minutes of setup and build that is "
              "%.1f, at most %d %% of the %s-minute limit (%.1f)" % (
                  SETUP_MINUTES, worst + SETUP_MINUTES, 100 * LIMIT_SHARE, limit[0], LIMIT_SHARE * int(limit[0])))
    check(max(weights.values()) / 60 <= SHARD_MINUTES, "no single test above %d minutes (%.1f)" % (
        SHARD_MINUTES, max(weights.values()) / 60))


def manifests(folder, sel, shards, ran=None):
    paths = []
    for k, sh in enumerate(shards):
        p = os.path.join(folder, "m%d.json" % len(os.listdir(folder)))
        with open(p, "w") as f:
            json.dump({"shard": k, "n": len(shards), "selection": sel, "assigned": sorted(sh),
                       "ran": sorted(ran[k] if ran else sh)}, f)
        paths.append(p)
    return paths


def run_tool(args, env=None):
    r = subprocess.run([sys.executable, "-I", TOOL] + args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       text=True, env=env)
    return r.returncode, r.stdout


def test_manifests():
    sel = ["a", "b", "c", "d", "e"]
    good = [["a", "d"], ["b", "e"], ["c"]]
    with tempfile.TemporaryDirectory() as d:
        code, out = run_tool(["--check-manifests"] + manifests(d, sel, good))
        check(code == 0 and "PASS: 3 shards ran each of the 5 selected tests exactly once" in out, "good manifests pass")
        p = manifests(d, sel, good)
        code, out = run_tool(["--check-manifests"] + p[:2])
        check(code == 1 and "want 0 to 2 once each" in out, "a shard missing fails")
        code, out = run_tool(["--check-manifests"] + p + p[1:2])
        check(code == 1 and "want 0 to 2 once each" in out, "a shard twice fails")
        code, out = run_tool(["--check-manifests"] + manifests(d, sel, [["a", "d"], ["b", "e", "a"], ["c"]]))
        check(code == 1 and "a ran 2 times across the shards, not once" in out, "a test in two shards fails")
        code, out = run_tool(["--check-manifests"] + manifests(d, sel, [["a", "d"], ["b"], ["c"]]))
        check(code == 1 and "e ran 0 times across the shards, not once" in out, "a test in no shard fails")
        code, out = run_tool(["--check-manifests"] + manifests(d, sel, good, ran=[["a", "d"], ["b"], ["c"]]))
        check(code == 1 and "shard 1 ran 1 tests, was given 2" in out, "a shard that ran fewer tests fails")
        p = manifests(d, sel, good)
        with open(p[2]) as f:
            m = json.load(f)
        m["selection"] = sel + ["f"]
        with open(p[2], "w") as f:
            json.dump(m, f)
        code, out = run_tool(["--check-manifests"] + p)
        check(code == 1 and "shard 2 saw another selection" in out, "shards with different selections fail")


# A stand-in ctest: --show-only=json-v1 prints the list; a run records its arguments and the cost data it
# found, writes a mark per test it runs (those matching -R, or every test with EXTRA set) and a JUnit report.
CTEST = r'''#!/usr/bin/env python3
import json, os, re, sys
d = os.environ["FAKE_DIR"]
a = sys.argv[1:]
tests = json.load(open(os.path.join(d, "tests.json")))
if "--show-only=json-v1" in a:
    print(json.dumps(tests)); sys.exit(0)
build = a[a.index("--test-dir") + 1]
rx = re.compile(a[a.index("-R") + 1])
names = [t["name"] for t in tests["tests"] if rx.search(t["name"]) or os.environ.get("EXTRA")]
cost = open(os.path.join(build, "Testing", "Temporary", "CTestCostData.txt")).read()
with open(os.path.join(d, "calls"), "a") as f:
    f.write(json.dumps({"args": a, "cost": cost}) + "\n")
with open(os.path.join(d, "marks"), "a") as f:
    f.write("".join(n + "\n" for n in names))
with open(a[a.index("--output-junit") + 1], "w") as f:
    f.write("<testsuite>" + "".join('<testcase name="%s" status="run"/>' % n for n in names) + "</testsuite>")
'''


def test_end_to_end():
    with tempfile.TemporaryDirectory() as d:
        build, bin_ = os.path.join(d, "build"), os.path.join(d, "bin")
        os.makedirs(build)
        os.makedirs(bin_)
        names = ["t_%02d" % k for k in range(11)]
        weights = {x: 10 * (k + 1) for k, x in enumerate(names)}
        wfile = os.path.join(d, "weights.json")
        with open(wfile, "w") as f:
            json.dump({"default_s": 60, "tests": weights}, f)
        tests = [{"name": x, "properties": []} for x in names]
        tests.append({"name": "fx_setup", "properties": [{"name": "FIXTURES_SETUP", "value": ["fx"]}]})
        tests.append({"name": "fx_user", "properties": [{"name": "FIXTURES_REQUIRED", "value": ["fx"]}]})
        with open(os.path.join(d, "tests.json"), "w") as f:
            json.dump({"kind": "ctestInfo", "tests": tests}, f)
        path = os.path.join(bin_, "ctest")
        with open(path, "w") as f:
            f.write(CTEST.replace("/usr/bin/env python3", sys.executable, 1))
        os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)
        env = dict(os.environ, PATH=bin_ + os.pathsep + os.environ.get("PATH", ""), FAKE_DIR=d)
        paths = []
        for k in range(3):
            p = os.path.join(d, "manifest-%d.json" % k)
            code, out = run_tool([build, "--shard", "%d/3" % k, "--manifest", p, "--weights", wfile, "--jobs", "4",
                                  "--timeout", "900"], env)
            check(code == 0, "shard %d of 3 passes" % k)
            paths.append(p)
        with open(os.path.join(d, "marks")) as f:
            marks = f.read().split()
        allnames = names + ["fx_setup", "fx_user"]
        check(sorted(marks) == sorted(allnames), "the three shards ran each of the 13 tests exactly once (%d runs)"
              % len(marks))
        code, out = run_tool(["--check-manifests"] + paths)
        check(code == 0 and "each of the 13 selected tests exactly once" in out, "their manifests pass the check")
        with open(os.path.join(d, "calls")) as f:
            calls = [json.loads(x) for x in f]
        with open(paths[0]) as f:
            m0 = json.load(f)
        a, cost = calls[0]["args"], calls[0]["cost"]
        check(all(x in a for x in ("-LE", "slow", "--no-tests=error", "--output-on-failure")) and
              a[a.index("-j") + 1] == "4" and a[a.index("--timeout") + 1] == "900",
              "ctest runs -LE slow, --no-tests=error, -j 4 and --timeout 900")
        lines = [x.split() for x in cost.splitlines()]
        check(lines[-1] == ["---"] and sorted(x[0] for x in lines[:-1]) == m0["assigned"] and
              all(float(x[2]) == weights.get(x[0], 60) for x in lines[:-1]),
              "ctest's cost data are shard 0's tests with their weights (longest first)")
        check(any({"fx_setup", "fx_user"} <= set(json.load(open(p))["assigned"]) for p in paths),
              "the fixture's two tests ran in one shard")
        # a ctest that runs more than the shard's tests fails the shard
        p = os.path.join(d, "manifest-x.json")
        code, out = run_tool([build, "--shard", "1/3", "--manifest", p, "--weights", wfile],
                             dict(env, EXTRA="1"))
        check(code == 1 and "not the shard's" in out, "a shard whose ctest ran other tests fails")


def main():
    test_plan()
    test_committed_balance()
    test_manifests()
    test_end_to_end()
    if failures:
        print("FAIL: %d checks failed" % len(failures))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
