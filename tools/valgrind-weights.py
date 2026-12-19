#!/usr/bin/env python3
"""Refresh tools/valgrind-weights.json, the measured time of each test under memcheck in CI.

    python3 -I tools/valgrind-weights.py --run RUN_ID [--run RUN_ID ...]   # CI runs, read with gh
    python3 -I tools/valgrind-weights.py LOG [LOG ...]                     # saved job logs

Reads the result lines tools/valgrind-tests.py prints ("NAME  ok  123.4s", "NAME  FAILED (exit N)  5.0s")
from the valgrind shards' logs of the given runs (a merge-queue or main run of ci.yml; `gh run view ID
--log`, one call a run) or from log files, and writes each test's time: the largest seen, rounded up to
the second. Tests seen in none of them keep their old weight; a test measured
now leaves the file's "estimated" list. --prune drops the weights of tests that
were seen in none (a test that is no longer registered). tools/valgrind-tests.py --shard uses the file to
split the tests into shards of about equal time; a test with no weight counts as the file's default_s.
Standard library only (and the gh command for --run).
"""
import argparse
import json
import math
import os
import re
import subprocess
import sys

WEIGHTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "valgrind-weights.json")
LINE = re.compile(r"(?:^|\s)([A-Za-z0-9_.+-]+)\s+(?:ok|FAILED)\b.*?\s([0-9]+(?:\.[0-9]+)?)s\s*$")


def times(text, seen):
    for line in text.splitlines():
        m = LINE.search(line)
        if m:
            name, secs = m.group(1), float(m.group(2))
            seen[name] = max(seen.get(name, 0.0), secs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("logs", nargs="*")
    ap.add_argument("--run", action="append", default=[], help="a CI run id: its job logs, through gh")
    ap.add_argument("--weights", default=WEIGHTS)
    ap.add_argument("--prune", action="store_true", help="drop the weights of tests seen in no log")
    a = ap.parse_args()
    if not a.logs and not a.run:
        ap.error("give --run RUN_ID or log files")
    seen = {}
    for path in a.logs:
        with open(path, errors="replace") as f:
            times(f.read(), seen)
    for run in a.run:
        out = subprocess.run(["gh", "run", "view", run, "--log"], check=True,
                             stdout=subprocess.PIPE, text=True, errors="replace").stdout
        # only the valgrind shards' lines: other jobs print no such lines, but stay safe
        times("\n".join(l for l in out.splitlines() if l.startswith("valgrind (shard")), seen)
    if not seen:
        print("FAIL: no test result lines found")
        return 1
    with open(a.weights) as f:
        data = json.load(f)
    old = data["tests"]
    new = {} if a.prune else dict(old)
    for name, secs in seen.items():
        new[name] = int(math.ceil(secs))
    data["tests"] = dict(sorted(new.items()))
    # a weight measured now is no longer an estimate
    if "estimated" in data:
        data["estimated"] = sorted(x for x in data["estimated"] if x in new and x not in seen)
    with open(a.weights, "w") as f:
        json.dump(data, f, indent=1)
        f.write("\n")
    changed = sum(1 for n in seen if old.get(n) != new[n])
    print("%d tests measured, %d weights changed, %d tests in the file" % (len(seen), changed, len(new)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
