#!/usr/bin/env python3
"""Split a build's CTest tests (less label slow) into shards for CI.

    python -I tools/ctest-shard.py BUILD_DIR SHARD N [--serial REGEX] [--weights F [--cost-data]]
    python -I tools/ctest-shard.py BUILD_DIR --plan N [--serial REGEX] --weights F

Prints a regular expression for `ctest -R` that selects shard SHARD (1 to N)
or, with SHARD "serial", the tests whose name matches --serial (run alone, in
a shard of their own). Tests joined by a fixture (FIXTURES_SETUP,
FIXTURES_REQUIRED, FIXTURES_CLEANUP) stay in one shard: ctest adds a
fixture's setup test to any run that needs it, so a fixture split across
shards would run its setup twice. A serial test that shares a fixture with
others is refused. Prints nothing for a shard with no tests.

Without --weights the other tests are split by name order, round robin. With
--weights F (a file of tools/ctest-weights.py: {"default_s": S, "tests":
{NAME: seconds}}, each test's measured time in CI; a test it does not list
counts as default_s) they are split by time: the fixture groups longest
first, each to the shard whose estimated run is then the shortest (ties: the
lower shard). A shard's estimate is what ctest -j 4 needs on a 4-core runner:
its RUN_SERIAL tests one after another, then the larger of a quarter of the
rest (each test's seconds times its PROCESSORS, the places it takes of the 4),
the longest of the rest, and for each RESOURCE_LOCK the tests holding it
one after another (the program tests' gzp_free_port lock is about 22 minutes
in all, so a split blind to it can leave one shard waiting on the lock; until
2027-01-01 the estimate was blind to PROCESSORS, and the six exit_mutants
parts, two places each, put 38 minutes of tests in a shard it took for 24). The
split must hold every test exactly once, or the tool fails.

--cost-data also writes the weights of the shard's tests into
BUILD_DIR/Testing/Temporary/CTestCostData.txt, so ctest starts the longest
tests first instead of in test order (no test is added or dropped: ctest -R
still selects). --plan prints each shard's tests and estimate, the dry run
of the split. Standard library only.
"""
import json
import math
import os
import re
import subprocess
import sys

sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/time_shards.py, under python3 -I too
from time_shards import load_weights  # noqa: E402

FIXTURE_PROPS = ("FIXTURES_SETUP", "FIXTURES_REQUIRED", "FIXTURES_CLEANUP")
JOBS = 4          # ctest -j "$(nproc)" on GitHub's 4-core runners
# Measured: the merge-queue runs of 2026-12-22 and 23 took 0.92 to 1.46 times
# this estimate (the lock waits and the tail are not packed perfectly). --plan
# prints the estimate times this, the time to plan for.
SLOW = 1.5


def list_tests(build):
    """The build's tests less label slow: [{name, fixtures, locks, serial, procs}]."""
    out = subprocess.run(["ctest", "--test-dir", build, "--show-only=json-v1", "-LE", "slow"],
                         check=True, capture_output=True, text=True).stdout
    tests = []
    for t in json.loads(out).get("tests", []):
        fx, locks, serial, procs = [], [], False, 1
        for p in t.get("properties", []):
            v = p.get("value")
            vs = v if isinstance(v, list) else [v]
            if p.get("name") in FIXTURE_PROPS:
                fx.extend(str(f) for f in vs)
            elif p.get("name") == "RESOURCE_LOCK":
                locks.extend(str(x) for x in vs)
            elif p.get("name") == "RUN_SERIAL":
                serial = bool(v)
            elif p.get("name") == "PROCESSORS":
                procs = max(1, int(v))
        tests.append({"name": t["name"], "fixtures": fx, "locks": sorted(set(locks)), "serial": serial,
                      "procs": procs})
    return tests


def groups(tests):
    """The fixture groups, each a sorted list of names, in name order."""
    parent = {}

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    for t in tests:
        parent.setdefault(t["name"], t["name"])
        for f in t["fixtures"]:
            key = "fixture:" + f
            parent.setdefault(key, key)
            parent[find(t["name"])] = find(key)
    by_root = {}
    for t in tests:
        by_root.setdefault(find(t["name"]), []).append(t["name"])
    return sorted(sorted(g) for g in by_root.values())


class Load:
    """One shard's running estimate (seconds)."""

    def __init__(self):
        self.serial = 0.0
        self.rest = 0.0
        self.longest = 0.0
        self.locks = {}

    def add(self, t, secs):
        if t["serial"]:
            self.serial += secs
            return
        self.rest += secs * min(t["procs"], JOBS)
        self.longest = max(self.longest, secs)
        for lk in t["locks"]:
            self.locks[lk] = self.locks.get(lk, 0.0) + secs

    def estimate(self):
        return self.serial + max([self.rest / JOBS, self.longest] + list(self.locks.values()))


def split_by_time(gs, by_name, n, weights, default):
    """The N shards (lists of groups) and their Loads: longest group first, to the shard it lengthens least."""
    w = lambda x: weights.get(x, default)
    order = sorted(gs, key=lambda g: (-sum(w(x) for x in g), g))
    shards, loads = [[] for _ in range(n)], [Load() for _ in range(n)]
    for g in order:
        def after(k):
            trial = Load()
            trial.__dict__.update(serial=loads[k].serial, rest=loads[k].rest, longest=loads[k].longest,
                                  locks=dict(loads[k].locks))
            for x in g:
                trial.add(by_name[x], w(x))
            return trial.estimate()
        k = min(range(n), key=lambda i: (after(i), i))
        shards[k].append(g)
        for x in g:
            loads[k].add(by_name[x], w(x))
    return shards, loads


def plan(tests, n, serial=None, weights=None, default=None):
    """{"serial": [names], 1..n: [names]} and, with weights, {key: Load}. Fails unless each test is in one shard."""
    names = [t["name"] for t in tests]
    if len(set(names)) != len(names):
        raise AssertionError("ctest lists a test twice")
    if n < 1:
        raise ValueError("N is at least 1")
    by_name = {t["name"]: t for t in tests}
    alone, rest = [], []
    for g in groups(tests):
        if serial and any(serial.search(x) for x in g):
            if len(g) > 1:
                raise ValueError("a serial test shares a fixture with others: %s" % ", ".join(g))
            alone.extend(g)
        else:
            rest.append(g)
    out, loads = {"serial": sorted(alone)}, {}
    if weights is None:
        for i in range(1, n + 1):
            out[i] = [x for k, g in enumerate(rest) if k % n == i - 1 for x in g]
    else:
        shards, ls = split_by_time(rest, by_name, n, weights, default)
        for i in range(1, n + 1):
            out[i] = sorted(x for g in shards[i - 1] for x in g)
            loads[i] = ls[i - 1]
        s = Load()
        for x in alone:
            s.add(by_name[x], weights.get(x, default))   # its own RUN_SERIAL: the shard runs ctest -j 4 too
        loads["serial"] = s
    # the proof that the shards are a partition: every test once, in exactly one shard
    count = {}
    for v in out.values():
        for x in v:
            count[x] = count.get(x, 0) + 1
    bad = sorted(x for x in set(names) | set(count) if count.get(x) != 1)
    if bad:
        raise AssertionError("shards do not hold each test exactly once: %s" % ", ".join(bad))
    return out, loads


def cost_data(path, names, weights, default):
    """CTestCostData.txt: ctest starts the tests with the largest cost first."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        for x in sorted(names):
            f.write("%s 1 %s\n" % (x, weights.get(x, default)))
        f.write("---\n")


def main(argv):
    opts = {"--serial": None, "--weights": None, "--plan": None}
    flags = {"--cost-data": False}
    args, i = [], 0
    while i < len(argv):
        if argv[i] in opts and i + 1 < len(argv):
            opts[argv[i]] = argv[i + 1]
            i += 2
        elif argv[i] in flags:
            flags[argv[i]] = True
            i += 1
        else:
            args.append(argv[i])
            i += 1
    serial = re.compile(opts["--serial"]) if opts["--serial"] else None
    weights = default = None
    if opts["--weights"]:
        weights, default = load_weights(opts["--weights"])
    if opts["--plan"] is not None:
        if len(args) != 1 or weights is None:
            sys.exit(__doc__)
        out, loads = plan(list_tests(args[0]), int(opts["--plan"]), serial, weights, default)
        for key in ["serial"] + list(range(1, int(opts["--plan"]) + 1)):
            if not out[key]:
                continue
            ld = loads[key]
            print("shard %s: %d tests, estimate %.1f min (x%.1f: %.1f min); serial %.0f s, a quarter of the rest "
                  "%.0f s, longest %.0f s, locks %s" % (
                      key, len(out[key]), ld.estimate() / 60, SLOW, math.ceil(ld.estimate() * SLOW / 6) / 10,
                      ld.serial, ld.rest / JOBS, ld.longest,
                      " ".join("%s=%.0f s" % kv for kv in sorted(ld.locks.items())) or "none"))
        return 0
    if len(args) != 3 or (flags["--cost-data"] and weights is None):
        sys.exit(__doc__)
    build, shard, n = args[0], args[1], int(args[2])
    if shard != "serial" and not (shard.isdigit() and 1 <= int(shard) <= n):
        sys.exit("SHARD is 1 to N, or serial")
    try:
        out, _ = plan(list_tests(build), n, serial, weights, default)
    except ValueError as e:
        sys.exit(str(e))
    mine = out["serial"] if shard == "serial" else out[int(shard)]
    if mine and flags["--cost-data"]:
        cost_data(os.path.join(build, "Testing", "Temporary", "CTestCostData.txt"), mine, weights, default)
    if mine:
        print("^(%s)$" % "|".join(re.escape(x) for x in mine))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
