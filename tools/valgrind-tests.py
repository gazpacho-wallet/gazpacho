#!/usr/bin/env python3
"""Run the compiled CTest tests of a build under valgrind's memcheck.

    python -I tools/valgrind-tests.py BUILD_DIR [-j N] [--exclude REGEX] [--include REGEX]
                                      [--args "NAME=ARG ..."] [--shard I/N]

Asks CTest for the registered tests (ctest --show-only=json-v1) and runs each
one whose command is a program built in BUILD_DIR, with the same arguments and
working directory, under

    valgrind --error-exitcode=99 --leak-check=full --errors-for-leak-kinds=definite
             --track-origins=yes --quiet

Tests run through sh or python (the isolation checks, the tool scripts) are
left out: valgrind would check the shell, not our code. A test fails if it
fails on its own or if valgrind reports a memory error or a definite leak.
--args replaces one test's arguments, to run a long test on a smaller case
(valgrind is twenty to fifty times slower than the program alone). Tests run
N at a time (default: the number of processors); each test's own
output is printed in one piece when it finishes. Exits 1 if any test failed.
--shard I/N (I from 0) runs only the Ith of N shards of the selected tests,
split by measured time: tools/valgrind-weights.json (--weights) gives each
test's seconds under memcheck in CI (a test it does not list counts as its
default_s), and the tests are dealt longest first, each to the shard with the
least time so far (ties: the lower shard, then name order). Every shard
computes the same split from the same selection, and the script checks before
running that the N shards together hold each selected test exactly once,
failing otherwise. --manifest FILE writes the selection, the shard and the
tests that ran to FILE; --check-manifests FILE... (no build needed) passes only
if the N manifests of one run have the same selection, are shards 0 to N-1
once each, and between them ran every selected test exactly once: CI's
required job "valgrind" runs it on the shards' manifests. The --args check is
made on the whole selection, before the shard is taken, so it is as strict as
without --shard. Within a run the longest tests start first.
Standard library only.
"""
import argparse
import concurrent.futures
import json
import os
import re
import subprocess
import sys
import time

WEIGHTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "valgrind-weights.json")

VALGRIND = ["valgrind", "--error-exitcode=99", "--leak-check=full",
            "--errors-for-leak-kinds=definite", "--track-origins=yes", "--quiet"]


def load_weights(path):
    with open(path) as f:
        data = json.load(f)
    default = data["default_s"]
    tests = data["tests"]
    if not isinstance(default, (int, float)) or default <= 0 or not all(
            isinstance(v, (int, float)) and v >= 0 for v in tests.values()):
        raise ValueError("%s: default_s must be > 0 and every weight >= 0" % path)
    return tests, default


def split(names, n, weights, default):
    """The N shards of names, by time: longest first, each to the least loaded shard."""
    shards, load = [[] for _ in range(n)], [0.0] * n
    for name in sorted(names, key=lambda x: (-weights.get(x, default), x)):
        k = min(range(n), key=lambda i: (load[i], i))
        shards[k].append(name)
        load[k] += weights.get(name, default)
    # the proof that the split is a partition: every name once, in exactly one shard
    count = {}
    for sh in shards:
        for name in sh:
            count[name] = count.get(name, 0) + 1
    bad = sorted(x for x in set(names) | set(count) if count.get(x, 0) != 1 or names.count(x) != 1)
    if bad:
        raise AssertionError("shards do not hold each test exactly once: %s" % ", ".join(bad))
    return shards, load


def check_manifests(paths):
    """CI's proof across the shard jobs: one run's manifests cover the selection exactly once."""
    ms = []
    for path in paths:
        with open(path) as f:
            ms.append(json.load(f))
    if not ms:
        print("FAIL: no manifests")
        return 1
    n, selection = ms[0]["n"], ms[0]["selection"]
    errors = []
    if sorted(m["shard"] for m in ms) != list(range(n)):
        errors.append("shards %s, want 0 to %d once each" % (sorted(m["shard"] for m in ms), n - 1))
    for m in ms:
        if m["n"] != n or m["selection"] != selection:
            errors.append("shard %s saw another selection or shard count" % m["shard"])
        if sorted(m["ran"]) != sorted(m["assigned"]):
            errors.append("shard %s ran %d tests, was given %d" % (m["shard"], len(m["ran"]), len(m["assigned"])))
    ran = {}
    for m in ms:
        for name in m["ran"]:
            ran[name] = ran.get(name, 0) + 1
    if len(set(selection)) != len(selection):
        errors.append("the selection names a test twice")
    for name in sorted(set(selection) | set(ran)):
        if ran.get(name, 0) != 1:
            errors.append("%s ran %d times across the shards, not once" % (name, ran.get(name, 0)))
    if errors:
        print("FAIL: the valgrind shards did not run each test exactly once:\n  " + "\n  ".join(errors))
        return 1
    print("PASS: %d shards ran each of the %d selected tests exactly once" % (n, len(selection)))
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build", nargs="?")
    ap.add_argument("--exclude", default=None, help="skip tests whose name matches")
    ap.add_argument("--include", default=None, help="run only tests whose name matches")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("-v", "--verbose", action="store_true", help="print every test's output")
    ap.add_argument("--shard", default=None, metavar="I/N", help="run only shard I (from 0) of N, split by measured time")
    ap.add_argument("--weights", default=WEIGHTS, help="the measured times (tools/valgrind-weights.json)")
    ap.add_argument("--manifest", default=None, metavar="FILE", help="write the selection and the tests run to FILE")
    ap.add_argument("--check-manifests", nargs="+", default=None, metavar="FILE",
                    help="only check that one run's shard manifests ran each selected test exactly once")
    ap.add_argument("--args", action="append", default=[], metavar="NAME=ARGS",
                    help="run test NAME with these arguments instead (space-separated)")
    args = ap.parse_args()
    if args.check_manifests:
        return check_manifests(args.check_manifests)
    if not args.build:
        ap.error("BUILD_DIR is needed")
    build = os.path.abspath(args.build)
    override = {}
    for a in args.args:
        name, _, rest = a.partition("=")
        override[name] = rest.split()

    info = json.loads(subprocess.run(
        ["ctest", "--test-dir", build, "--show-only=json-v1"],
        check=True, capture_output=True, text=True).stdout)

    jobs, skipped, changed = [], [], set()
    for t in info.get("tests", []):
        name, cmd = t["name"], t.get("command") or []
        if args.include and not re.search(args.include, name):
            continue
        if args.exclude and re.search(args.exclude, name):
            continue
        if not cmd or not os.path.abspath(cmd[0]).startswith(build + os.sep):
            skipped.append(name)
            continue
        cwd, will_fail = build, False
        for p in t.get("properties", []):
            if p.get("name") == "WORKING_DIRECTORY":
                cwd = p["value"]
            if p.get("name") == "WILL_FAIL":
                will_fail = str(p.get("value")).upper() in ("1", "ON", "TRUE", "YES", "Y")
        if name in override:
            cmd = cmd[:1] + override.pop(name)
            changed.add(name)
        jobs.append((name, cmd, cwd, will_fail))
    if override:
        print("FAIL: --args names no test: %s" % ", ".join(sorted(override)))
        return 1
    weights, default = load_weights(args.weights)
    selection = sorted(j[0] for j in jobs)
    i, n = 0, 1
    if args.shard:
        m = re.fullmatch(r"(\d+)/(\d+)", args.shard)
        if not m or int(m.group(2)) < 1 or int(m.group(1)) >= int(m.group(2)):
            print("FAIL: --shard wants I/N with 0 <= I < N")
            return 1
        i, n = int(m.group(1)), int(m.group(2))
    shards, load = split(selection, n, weights, default)
    mine = set(shards[i])
    # longest first, so a long test does not start last and hold the run open alone
    jobs = sorted((j for j in jobs if j[0] in mine), key=lambda j: (-weights.get(j[0], default), j[0]))
    if args.shard:
        unweighed = sorted(x for x in selection if x not in weights)
        print("shards by measured time (%s), minutes of test time: %s" % (
            os.path.basename(args.weights), " ".join("%d:%.1f" % (k, t / 60) for k, t in enumerate(load))))
        if unweighed:
            print("not in the weights file, counted as %ss each: %s" % (default, " ".join(unweighed)))
        print("shard %d of %d: %d tests: %s" % (i, n, len(jobs), " ".join(j[0] for j in jobs)))
    for name, cmd, _, _ in jobs:
        if name in changed:
            print("%s: run as %s" % (name, " ".join(os.path.basename(c) if i == 0 else c
                                                     for i, c in enumerate(cmd))))

    def run(job):
        name, cmd, cwd, will_fail = job
        start = time.time()
        r = subprocess.run(VALGRIND + cmd, cwd=cwd, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True, errors="replace")
        # A WILL_FAIL test passes when the program refuses (non-zero exit), as in CTest,
        # but never when valgrind itself reports an error (its own exit code, 99).
        ok = (r.returncode not in (0, 99)) if will_fail else (r.returncode == 0)
        return name, r.returncode, ok, r.stdout, time.time() - start

    failed, ran, ran_names = [], 0, []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for name, code, ok, output, secs in pool.map(run, jobs):
            ran += 1
            ran_names.append(name)
            status = ("ok" if code == 0 else "ok (refused as expected, exit %d)" % code) if ok                 else "FAILED (exit %d)" % code
            if not ok or args.verbose:
                sys.stdout.write(output)
            print("%-40s %s  %.1fs" % (name, status, secs), flush=True)
            if not ok:
                failed.append(name)

    print("not run under valgrind (script tests): %s" % (", ".join(skipped) or "none"))
    if args.manifest:
        with open(args.manifest, "w") as f:
            json.dump({"shard": i, "n": n, "selection": selection, "assigned": sorted(mine),
                       "ran": sorted(ran_names)}, f, indent=1)
    if failed:
        print("FAIL: %d of %d tests failed under valgrind: %s" % (len(failed), ran, ", ".join(failed)))
        return 1
    if ran == 0:
        print("FAIL: no tests matched")
        return 1
    print("PASS: %d tests clean under valgrind" % ran)
    return 0


if __name__ == "__main__":
    sys.exit(main())
