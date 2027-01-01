#!/usr/bin/env python3
"""Refresh tools/ctest-weights-CONFIG.json, each test's measured time in one of CI's sharded ctest jobs.

    python3 -I tools/ctest-weights.py CONFIG --run RUN_ID [--run RUN_ID ...]   # CI runs, read with gh
    python3 -I tools/ctest-weights.py CONFIG LOG [LOG ...]                     # saved job logs

CONFIG is gcc-off, gcc-on, clang-plain or clang-asan: the jobs "build (OFF,
shard ...)", "build (ON, shard ...)", "clang (plain, shard ...)" and "clang
(ASan+UBSan, shard ...)" of ci.yml (and the unsharded "clang (plain)" and
"clang (ASan+UBSan)" of older runs). Reads ctest's result lines ("12/535 Test
#7: node ....   Passed   0.33 sec", or "***Failed" and the like) from those
jobs' logs (read job by job, tools/ci_job_logs.py), or from log files (one job
each), up to ctest's first "Total Test time": what a later step runs, such as
the 1,000 receipts of build (OFF, shard serial), is not in the shards. Writes
each test's time: the largest seen, rounded up to the second. Tests seen in
none keep their old weight; --prune drops them. A test measured now leaves the
file's "estimated" list. default_s, the weight of a test the file does not
list, is set to the mean of the listed tests, rounded up.
tools/ctest-shard.py --weights splits the tests into shards with the file. The
times are of tests run 4 at a time on a 4-core runner, as in CI.
Standard library only (and the gh command for --run).
"""
import argparse
import json
import math
import os
import re
import sys

sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/ci_job_logs.py, under python3 -I too
import ci_job_logs  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
LINE = re.compile(r"\bTest +#[0-9]+: ([A-Za-z0-9_.+-]+) \.*[ *]*[A-Za-z][A-Za-z ]*?\s+([0-9]+(?:\.[0-9]+)?) sec\s*$")
JOBS = {"gcc-off": ("build (OFF, shard ",), "gcc-on": ("build (ON, shard ",),
        "clang-plain": ("clang (plain, shard ", "clang (plain)"),
        "clang-asan": ("clang (ASan+UBSan, shard ", "clang (ASan+UBSan)")}


def path(config):
    return os.path.join(HERE, "ctest-weights-%s.json" % config)


def times(text, seen):
    """Each test's time in one job's log, the largest kept in seen[name]: the job's first ctest run only."""
    for line in text.splitlines():
        if "Total Test time (real)" in line:
            return
        m = LINE.search(line)
        if m:
            name, secs = m.group(1), float(m.group(2))
            seen[name] = max(seen.get(name, 0.0), secs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("config", choices=sorted(JOBS))
    ap.add_argument("logs", nargs="*")
    ap.add_argument("--run", action="append", default=[], help="a CI run id: its job logs, through gh")
    ap.add_argument("--prune", action="store_true", help="drop the weights of tests seen in no log")
    a = ap.parse_args()
    if not a.logs and not a.run:
        ap.error("give --run RUN_ID or log files")
    seen = {}
    for p in a.logs:
        with open(p, errors="replace") as f:
            times(f.read(), seen)
    for run in a.run:
        # only this configuration's jobs: the other builds print the same kind of line
        for text in ci_job_logs.run_logs(run, JOBS[a.config]):
            times(text, seen)
    if not seen:
        print("FAIL: no test result lines found")
        return 1
    f = path(a.config)
    data = {"about": "", "default_s": 1, "tests": {}}
    if os.path.exists(f):
        with open(f) as fh:
            data = json.load(fh)
    old = data["tests"]
    new = {} if a.prune else dict(old)
    for name, secs in seen.items():
        new[name] = int(math.ceil(secs))
    data["tests"] = dict(sorted(new.items()))
    if "estimated" in data:   # a weight measured now is no longer an estimate
        data["estimated"] = sorted(x for x in data["estimated"] if x in new and x not in seen)
    data["default_s"] = max(1, int(math.ceil(sum(new.values()) / len(new))))
    with open(f, "w") as fh:
        json.dump(data, fh, indent=1)
        fh.write("\n")
    changed = sum(1 for x in seen if old.get(x) != new[x])
    print("%d tests measured, %d weights changed, %d tests in the file, default_s %d" % (
        len(seen), changed, len(new), data["default_s"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
