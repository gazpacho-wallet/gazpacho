#!/usr/bin/env python3
"""Refresh tools/msan-weights.json, the measured time of each test under MemorySanitizer in CI.

    python3 -I tools/msan-weights.py --run RUN_ID [--run RUN_ID ...]   # CI runs, read with gh
    python3 -I tools/msan-weights.py LOG [LOG ...]                     # saved job logs

Reads ctest's result lines ("12/535 Test #7: node ....   Passed   0.33 sec", or
"***Failed", "***Timeout" and the like) from the MemorySanitizer jobs' logs of
the given runs of ci.yml (`gh run view ID --log`, one call a run: the lines of
the jobs named "clang MemorySanitizer", shards included) or from log files, and
writes each test's time: the largest seen, rounded up to the second. Tests seen
in none keep their old weight; --prune drops them (a test no longer
registered). tools/msan-shard.py splits the tests into shards of about equal
time with the file; a test with no weight counts as the file's default_s. The
times are of tests run 4 at a time on a 4-core runner, as in CI.
Standard library only (and the gh command for --run).
"""
import argparse
import json
import math
import os
import re
import subprocess
import sys

WEIGHTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "msan-weights.json")
LINE = re.compile(r"\bTest +#[0-9]+: ([A-Za-z0-9_.+-]+) \.*[ *]*[A-Za-z][A-Za-z ]*?\s+([0-9]+(?:\.[0-9]+)?) sec\s*$")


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
        # only the MemorySanitizer jobs' lines: the gcc and clang jobs print the same kind
        times("\n".join(x for x in out.splitlines() if x.startswith("clang MemorySanitizer")), seen)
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
    with open(a.weights, "w") as f:
        json.dump(data, f, indent=1)
        f.write("\n")
    changed = sum(1 for x in seen if old.get(x) != new[x])
    print("%d tests measured, %d weights changed, %d tests in the file" % (len(seen), changed, len(new)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
