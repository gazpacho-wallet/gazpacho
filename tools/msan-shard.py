#!/usr/bin/env python3
"""CI's MemorySanitizer tests in shards by measured time, and the check that the shards ran each test once.

    python3 -I tools/msan-shard.py BUILD_DIR --shard I/N --manifest PATH [--timeout S] [--jobs J] [--weights F]
    python3 -I tools/msan-shard.py BUILD_DIR --plan N [--weights F]
    python3 -I tools/msan-shard.py --check-manifests PATH [PATH ...]

The tests are the build's CTest tests less label slow (as the job "clang
MemorySanitizer" ran them in one job before 2026-12-21). Tests joined by a
fixture (FIXTURES_SETUP, FIXTURES_REQUIRED, FIXTURES_CLEANUP) form one item, so
they stay in one shard: ctest adds a fixture's setup test to any run that needs
it, and a fixture split across shards would run its setup twice. The items are
split by tools/time_shards.py with the seconds in tools/msan-weights.json
(or --weights F; longest first to the least loaded shard; a test it does not list counts as
default_s, a fixture group as the sum of its tests).

--shard runs shard I (0 to N-1): it writes the weights into the build's
Testing/Temporary/CTestCostData.txt, so ctest starts the longest tests first,
then runs `ctest -LE slow -R <the shard's tests> --no-tests=error -j J
--output-junit`, and writes the manifest (the selection, the tests the shard was
given and the ones ctest reports as run). Exits with ctest's status, or 1 if
ctest ran other tests than the shard was given. --plan prints each shard's tests
and its estimate. --check-manifests passes only if one run's manifests have one
selection, are shards 0 to N-1 once each, and between them ran every test once.
Standard library only.
"""
import json
import os
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/time_shards.py, under python3 -I too
from time_shards import check_manifests, load_weights, split, write_manifest  # noqa: E402

WEIGHTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "msan-weights.json")
FIXTURE_PROPS = ("FIXTURES_SETUP", "FIXTURES_REQUIRED", "FIXTURES_CLEANUP")


def list_tests(build):
    """The build's tests less label slow, from ctest's JSON: [(name, [fixture names])]."""
    out = subprocess.run(["ctest", "--test-dir", build, "--show-only=json-v1", "-LE", "slow"],
                         check=True, capture_output=True, text=True).stdout
    tests = []
    for t in json.loads(out).get("tests", []):
        fx = []
        for p in t.get("properties", []):
            if p.get("name") in FIXTURE_PROPS:
                v = p.get("value")
                fx.extend(str(f) for f in (v if isinstance(v, list) else [v]))
        tests.append((t["name"], fx))
    return tests


def groups(tests):
    """The fixture groups: {key: [names]}, key the group's first name in name order."""
    parent = {}

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    for name, fx in tests:
        parent.setdefault(name, name)
        for f in fx:
            key = "fixture:" + f
            parent.setdefault(key, key)
            parent[find(name)] = find(key)
    by_root = {}
    for name, _ in tests:
        by_root.setdefault(find(name), []).append(name)
    return {min(g): sorted(g) for g in by_root.values()}


def plan(tests, n, weights, default):
    """The N shards (lists of test names) and their loads in seconds."""
    names = [t[0] for t in tests]
    if len(set(names)) != len(names):
        raise AssertionError("ctest lists a test twice")
    gs = groups(tests)
    gw = {k: sum(weights.get(x, default) for x in g) for k, g in gs.items()}
    shards, load = split(sorted(gs), n, gw, default)
    return [sorted(x for k in sh for x in gs[k]) for sh in shards], load


def cost_data(path, names, weights, default):
    """CTestCostData.txt: ctest starts the tests with the largest cost first."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        for x in sorted(names):
            f.write("%s 1 %s\n" % (x, weights.get(x, default)))
        f.write("---\n")


def junit_names(path):
    """The tests ctest's JUnit report names (run, whatever their result)."""
    if not os.path.exists(path):
        return []
    return sorted(tc.get("name") for tc in ET.parse(path).getroot().iter("testcase"))


def parse_shard(s):
    m = re.fullmatch(r"(\d+)/(\d+)", s or "")
    if not m or not 0 <= int(m.group(1)) < int(m.group(2)):
        sys.exit("--shard I/N, with 0 <= I < N")
    return int(m.group(1)), int(m.group(2))


def main(argv):
    if argv[:1] == ["--check-manifests"]:
        return check_manifests(argv[1:], "the MemorySanitizer shards", "test")
    args, opt = [], {"--shard": None, "--manifest": None, "--timeout": "900", "--jobs": str(os.cpu_count() or 1),
                     "--weights": WEIGHTS, "--plan": None}
    i = 0
    while i < len(argv):
        if argv[i] in opt and i + 1 < len(argv):
            opt[argv[i]] = argv[i + 1]
            i += 2
        else:
            args.append(argv[i])
            i += 1
    if len(args) != 1:
        sys.exit(__doc__)
    build = args[0]
    weights, default = load_weights(opt["--weights"])
    if opt["--plan"] is not None:
        shards, load = plan(list_tests(build), int(opt["--plan"]), weights, default)
        for k, sh in enumerate(shards):
            print("shard %d/%d: %d tests, %.1f minutes of tests on 4 cores: %s" % (
                k, len(shards), len(sh), load[k] / 240, " ".join(sh)))
        return 0
    if not opt["--shard"] or not opt["--manifest"]:
        sys.exit(__doc__)
    k, n = parse_shard(opt["--shard"])
    tests = list_tests(build)
    shards, load = plan(tests, n, weights, default)
    mine = shards[k]
    selection = [t[0] for t in tests]
    print("shard %d/%d: %d of %d tests, about %.1f minutes of tests on 4 cores (tools/msan-weights.json)" % (
        k, n, len(mine), len(selection), load[k] / 240))
    print(" ".join(mine))
    ran = []
    rc = 0
    if mine:
        cost_data(os.path.join(build, "Testing", "Temporary", "CTestCostData.txt"), mine, weights, default)
        junit = os.path.join(os.path.abspath(build), "msan-shard-junit.xml")
        if os.path.exists(junit):
            os.remove(junit)
        regex = "^(%s)$" % "|".join(re.escape(x) for x in mine)
        sys.stdout.flush()
        rc = subprocess.run(["ctest", "--test-dir", build, "--output-on-failure", "--timeout", opt["--timeout"],
                             "-LE", "slow", "-j", opt["--jobs"], "--no-tests=error", "-R", regex,
                             "--output-junit", junit]).returncode
        ran = junit_names(junit)
    write_manifest(opt["--manifest"], k, n, selection, mine, ran)
    if sorted(ran) != sorted(mine):
        extra = sorted(set(ran) - set(mine))
        missing = sorted(set(mine) - set(ran))
        print("FAIL: ctest ran %d tests, the shard has %d (not run: %s; not the shard's: %s)" % (
            len(ran), len(mine), " ".join(missing[:10]), " ".join(extra[:10])))
        return rc or 1
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
