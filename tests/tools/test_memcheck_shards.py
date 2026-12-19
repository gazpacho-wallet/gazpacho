#!/usr/bin/env python3
"""Test for tools/valgrind-tests.py's shards by measured time and their manifests.

    python3 -I tests/tools/test_memcheck_shards.py

1. split(): for the committed weights file, with tests it does not list, and
   for 1 to 7 shards, every test is in exactly one shard, the split is the
   same each time, and no shard is above the even share by more than the
   longest test (the longest-first bound). A name given twice is refused.
2. The committed weights at CI's 4 shards: every shard is at most 30 minutes
   of test time on a 4-core runner (about 35 with the build); when this
   fails, refresh the weights or add a shard (docs/notes/ci.md).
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
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "valgrind-tests.py")
WEIGHTS = os.path.join(ROOT, "tools", "valgrind-weights.json")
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


def test_committed_balance():
    weights, default = vt.load_weights(WEIGHTS)
    check(default >= 60, "the default for a new test is at least a minute (%ss)" % default)
    _, load = vt.split(sorted(weights), 4, weights, default)
    worst = max(load) / 4 / 60
    check(worst <= 30, "4 shards: the heaviest is %.1f minutes of tests on 4 cores, at most 30" % worst)
    check(max(weights.values()) / 60 <= 30, "no single test above 30 minutes (%.1f)" % (max(weights.values()) / 60))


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
