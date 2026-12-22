#!/usr/bin/env python3
"""Test for tools/valgrind-tests.py's shards by measured time and their manifests.

    python3 -I tests/tools/test_memcheck_shards.py

1. split(): for the committed weights file, with tests it does not list, and
   for 1 to 7 shards, every test is in exactly one shard, the split is the
   same each time, and no shard is above the even share by more than the
   longest test (the longest-first bound). A name given twice is refused.
2. The committed weights at CI's shard count (read from ci.yml's job
   valgrind-shard: its name "of N", its matrix 0 to N-1, its --shard I/N, the
   aggregator's N manifests, and agent-run.yml's N shards, all the same N):
   every shard is at most 28 minutes of test time on a 4-core runner (about
   32 with setup and the build), and no single test is above 28 minutes; when
   this fails, refresh the weights, split the test or add a shard
   (docs/notes/ci.md).
3. --check-manifests passes one run's good manifests and fails, naming the
   fault, when a shard is missing or doubled, a test ran twice or not at all,
   a shard ran other tests than it was given, or the shards saw different
   selections.
4. End to end, with stand-in ctest and valgrind on PATH in a throwaway build
   folder: three shards run each test once (each program writes a mark), their
   manifests pass the check, and the tests run longest first.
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
TOOL = os.path.join(ROOT, "tools", "valgrind-tests.py")
WEIGHTS = os.path.join(ROOT, "tools", "valgrind-weights.json")
CI = os.path.join(ROOT, ".github", "workflows", "ci.yml")
AGENT_RUN = os.path.join(ROOT, ".github", "workflows", "agent-run.yml")
SHARD_MINUTES = 28   # of tests, 4 at a time; with about 4 minutes of setup and build, well inside the 60-minute limit
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("valgrind_tests", TOOL)
vt = importlib.util.module_from_spec(spec)
spec.loader.exec_module(vt)


def test_split():
    weights, default = vt.load_weights(WEIGHTS)
    names = sorted(weights) + ["new_test_a", "new_test_b"]
    for n in range(1, 8):
        shards, load = vt.split(names, n, weights, default)
        flat = [x for sh in shards for x in sh]
        check(sorted(flat) == sorted(names) and len(flat) == len(set(flat)),
              "%d shards: each of %d tests in exactly one shard" % (n, len(names)))
        again, _ = vt.split(list(reversed(names)), n, weights, default)
        check(again == shards, "%d shards: the same split whatever the input order" % n)
        w = [weights.get(x, default) for x in names]
        check(max(load) <= sum(w) / n + max(w), "%d shards: none above the even share by more than the longest test" % n)
        check(all(abs(load[k] - sum(weights.get(x, default) for x in shards[k])) < 1e-6 for k in range(n)),
              "%d shards: the loads are the shards' weights" % n)
    try:
        vt.split(["a", "b", "a"], 2, {}, 1)
        check(False, "a name given twice is refused")
    except AssertionError:
        check(True, "a name given twice is refused")


def ci_shards():
    """N, from ci.yml's valgrind shards, checked against every other place that names it; None if they differ."""
    with open(CI) as f:
        ci = f.read()
    with open(AGENT_RUN) as f:
        agent = f.read()
    job = ci[ci.index("\n  valgrind-shard:\n"):]
    job = job[:job.index("\n  # ", 1)]
    name = re.findall(r"name: valgrind \(shard \$\{\{ matrix\.shard \}\} of (\d+)\)", job)
    matrix = re.findall(r"\n        shard: \[([0-9, ]+)\]", job)
    run = re.findall(r"--shard \$\{\{ matrix\.shard \}\}/(\d+) ", job)
    agg = re.findall(r'\[ "\$#" = (\d+) \] && \[ -e "\$1" \] \|\| \{ echo "::error::\$# valgrind manifests, want (\d+)"', ci)
    ag = re.findall(r'"valgrind \(shard %d of (\d+)\)" % i, "valgrind", "valgrind", shard="%d/(\d+)" % i\) for i in range\((\d+)\)', agent)
    ag0 = re.findall(r'if \[ "\$SHARD" = 0/(\d+) \]', agent)
    check(len(name) == 1 and len(matrix) == 1 and len(run) == 1 and len(agg) == 1 and len(ag) == 1 and len(ag0) == 1,
          "ci.yml and agent-run.yml name the valgrind shard count once in each place")
    if not (len(name) == 1 and len(matrix) == 1 and len(run) == 1 and len(agg) == 1 and len(ag) == 1 and len(ag0) == 1):
        return None
    n = int(name[0])
    same = ([int(x) for x in matrix[0].split(",")] == list(range(n)) and int(run[0]) == n and
            int(agg[0][0]) == n == int(agg[0][1]) and all(int(x) == n for x in ag[0]) and int(ag0[0]) == n)
    check(same, "every place says %d valgrind shards (the job's name, matrix, --shard, the manifests, agent-run.yml)" % n)
    return n if same else None


def test_committed_balance():
    weights, default = vt.load_weights(WEIGHTS)
    check(default >= 60, "the default for a new test is at least a minute (%ss)" % default)
    n = ci_shards()
    if n is None:
        return
    _, load = vt.split(sorted(weights), n, weights, default)
    worst = max(load) / 4 / 60
    check(worst <= SHARD_MINUTES, "%d shards: the heaviest is %.1f minutes of tests on 4 cores, at most %d" % (
        n, worst, SHARD_MINUTES))
    check(max(weights.values()) / 60 <= SHARD_MINUTES, "no single test above %d minutes (%.1f)" % (
        SHARD_MINUTES, max(weights.values()) / 60))


def manifests(folder, sel, shards, ran=None, n=None):
    paths = []
    for k, sh in enumerate(shards):
        p = os.path.join(folder, "m%d.json" % len(os.listdir(folder)))
        with open(p, "w") as f:
            json.dump({"shard": k, "n": n if n is not None else len(shards), "selection": sel,
                       "assigned": sorted(sh), "ran": sorted(ran[k] if ran else sh)}, f)
        paths.append(p)
    return paths


def run_check(paths):
    r = subprocess.run([sys.executable, "-I", TOOL, "--check-manifests"] + paths,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return r.returncode, r.stdout


def test_manifests():
    sel = ["a", "b", "c", "d", "e"]
    good = [["a", "d"], ["b", "e"], ["c"]]
    with tempfile.TemporaryDirectory() as d:
        code, out = run_check(manifests(d, sel, good))
        check(code == 0 and "PASS: 3 shards ran each of the 5 selected tests exactly once" in out, "good manifests pass")
        p = manifests(d, sel, good)
        code, out = run_check(p[:2])
        check(code == 1 and "want 0 to 2 once each" in out, "a shard missing fails")
        code, out = run_check(p + p[1:2])
        check(code == 1 and "want 0 to 2 once each" in out, "a shard twice fails")
        code, out = run_check(manifests(d, sel, [["a", "d"], ["b", "e", "a"], ["c"]]))
        check(code == 1 and "a ran 2 times across the shards, not once" in out, "a test in two shards fails")
        code, out = run_check(manifests(d, sel, [["a", "d"], ["b"], ["c"]]))
        check(code == 1 and "e ran 0 times across the shards, not once" in out, "a test in no shard fails")
        code, out = run_check(manifests(d, sel, good, ran=[["a", "d"], ["b"], ["c"]]))
        check(code == 1 and "shard 1 ran 1 tests, was given 2" in out and "e ran 0 times" in out,
              "a shard that ran fewer tests than it was given fails")
        p = manifests(d, sel, good)
        with open(p[2]) as f:
            m = json.load(f)
        m["selection"] = sel + ["f"]
        with open(p[2], "w") as f:
            json.dump(m, f)
        code, out = run_check(p)
        check(code == 1 and "shard 2 saw another selection" in out, "shards with different selections fail")
        code, out = run_check(manifests(d, sel, good, n=4))
        check(code == 1, "manifests of 4 shards with only 3 present fail")


def write_exe(path, body):
    with open(path, "w") as f:
        f.write(body)
    os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)


def test_end_to_end():
    with tempfile.TemporaryDirectory() as d:
        build, bin_ = os.path.join(d, "build"), os.path.join(d, "bin")
        os.makedirs(build)
        os.makedirs(bin_)
        names = ["t_%02d" % k for k in range(11)]
        weights = {n: 10 * (k + 1) for k, n in enumerate(names)}
        wfile = os.path.join(d, "weights.json")
        with open(wfile, "w") as f:
            json.dump({"default_s": 60, "tests": weights}, f)
        prog = os.path.join(build, "prog")
        write_exe(prog, "#!/bin/sh\necho \"$1\" >> \"%s\"\nexit 0\n" % os.path.join(d, "marks"))
        tests = [{"name": n, "command": [prog, n], "properties": []} for n in names]
        tests.append({"name": "script_test", "command": ["/bin/sh", "x"], "properties": []})
        with open(os.path.join(d, "tests.json"), "w") as f:
            json.dump({"tests": tests}, f)
        # stand-ins: ctest prints the test list; valgrind drops its own options and runs the program
        write_exe(os.path.join(bin_, "ctest"), "#!/bin/sh\ncat \"%s\"\n" % os.path.join(d, "tests.json"))
        write_exe(os.path.join(bin_, "valgrind"), "#!/bin/sh\nwhile [ \"${1#--}\" != \"$1\" ]; do shift; done\nexec \"$@\"\n")
        env = dict(os.environ, PATH=bin_ + os.pathsep + os.environ.get("PATH", ""))
        paths, outs = [], []
        for k in range(3):
            p = os.path.join(d, "manifest-%d.json" % k)
            r = subprocess.run([sys.executable, "-I", TOOL, build, "-j", "1", "--shard", "%d/3" % k,
                                "--weights", wfile, "--manifest", p],
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env)
            check(r.returncode == 0 and "PASS:" in r.stdout, "shard %d of 3 passes" % k)
            outs.append(r.stdout)
            paths.append(p)
        with open(os.path.join(d, "marks")) as f:
            marks = f.read().split()
        check(sorted(marks) == names, "the three shards ran each of the 11 tests exactly once (%d runs)" % len(marks))
        code, out = run_check(paths)
        check(code == 0 and "each of the 11 selected tests exactly once" in out, "their manifests pass the check")
        with open(paths[0]) as f:
            m = json.load(f)
        order = [l.split()[0] for l in outs[0].splitlines() if l.startswith("t_") and " ok " in l]
        check(order == sorted(m["assigned"], key=lambda x: -weights[x]) and order[0] == "t_10",
              "shard 0 ran its tests longest first: %s" % " ".join(order))
        check("script_test" in outs[0] and "script_test" not in m["selection"], "script tests stay out of the selection")


def main():
    test_split()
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
