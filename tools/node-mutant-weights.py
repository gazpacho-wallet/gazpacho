#!/usr/bin/env python3
"""Refresh tools/node-mutant-weights.json, the measured time of each node mutant in CI
(with --signer: tools/signer-mutant-weights.json, the signer mutants').

    python3 -I tools/node-mutant-weights.py --run RUN_ID [--run RUN_ID ...]   # CI runs, read with gh
    python3 -I tools/node-mutant-weights.py LOG [LOG ...]                     # saved job logs
    [--prune] [--signer]

Reads the node mutant shards' job logs of the given runs (a merge-queue or
main run of ci.yml: `gh api .../runs/ID/jobs`, then each shard's log) or saved
job logs. GitHub stamps every log line with its time; a mutant's time is from
the line before its result line ("killed", "SURVIVED", "BROKEN", "NOBUILD") to
that line: the previous mutant's result, or tools/mutate-node.py's "unmutated
tree built ..." line (tools/mutate-signer.py prints the same line, and its
results "killed", "SURVIVED", "triaged", "BAD") (in older logs the first mutant of a shard is not
timed). Each mutant's weight is the median of its times in the logs given, to
a tenth of a second: runners differ by about a fifth in speed from run to
run, and the median of several runs follows the mutant, not the runner. With
--signer it is the slowest of them: medians of fast runners put signer shards
over their limit (2026-12-29).
Mutants seen in no log keep their old weight; --prune drops those (a mutant
no longer listed). --signer reads the jobs "signer mutants (shard ...)" and
writes tools/signer-mutant-weights.json. tools/mutate-node.py --shard (and
tools/mutate-signer.py --shard) uses the file to split the
mutants into shards of about equal time (tools/time_shards.py); a mutant with
no weight counts as the file's default_s. Standard library only (and the gh
command for --run).
"""
import argparse
import datetime
import json
import os
import re
import statistics
import subprocess
import sys

WEIGHTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "node-mutant-weights.json")
SIGNER_WEIGHTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "signer-mutant-weights.json")
REPO = "repos/gazpacho-wallet/gazpacho"
STAMP = re.compile(r"^(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d(?:\.\d+)?)Z (.*)$")
# tools/mutate-node.py's result words, then tools/mutate-signer.py's ("triaged", "BAD")
RESULT = re.compile(r"^(?:killed|SURVIVED|BROKEN|NOBUILD|triaged|BAD)\s+(\S+)")
START = re.compile(r"^unmutated tree built")
SHARD = re.compile(r"^shard \d+ of \d+: ")


def stamp(text):
    day, _, frac = text.partition(".")
    return datetime.datetime.fromisoformat(day).timestamp() + (float("0." + frac) if frac else 0.0)


def times(text, seen):
    """Each mutant's seconds in one shard's log, appended to seen[name]."""
    prev = None
    for line in text.splitlines():
        m = STAMP.match(line.lstrip("\ufeff"))
        if not m:
            continue
        t, body = stamp(m.group(1)), m.group(2)
        if START.match(body) or SHARD.match(body):
            prev = t if START.match(body) else None   # older logs: the shard line comes before the build
            continue
        r = RESULT.match(body)
        if r:
            if prev is not None:
                seen.setdefault(r.group(1), []).append(t - prev)
            prev = t


def gh(*args):
    return subprocess.run(["gh"] + list(args), check=True, stdout=subprocess.PIPE, text=True,
                          errors="replace").stdout


def job_log(job):
    """One job's log. A job log holds terminal escape sequences (the compiler's colours), and gh 2.108
    refuses to print those unless told to: it then prints nothing and fails. An older gh does not know the
    flag, and prints the log without it."""
    path = "%s/actions/jobs/%s/logs" % (REPO, job)
    r = subprocess.run(["gh", "api", "--allow-escape-sequences", path], stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, text=True, errors="replace")
    if r.returncode == 0:
        return r.stdout
    if "allow-escape-sequences" in r.stderr:
        return gh("api", path)
    sys.exit("gh api %s failed: %s" % (path, r.stderr.strip()))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("logs", nargs="*")
    ap.add_argument("--run", action="append", default=[], help="a CI run id: its node (or with --signer, signer) mutant shards' logs, through gh")
    ap.add_argument("--weights", default=None)
    ap.add_argument("--signer", action="store_true",
                    help="the signer mutant shards' logs and tools/signer-mutant-weights.json")
    ap.add_argument("--prune", action="store_true", help="drop the weights of mutants seen in no log")
    a = ap.parse_args()
    if not a.logs and not a.run:
        ap.error("give --run RUN_ID or log files")
    if a.weights is None:
        a.weights = SIGNER_WEIGHTS if a.signer else WEIGHTS
    jobname = "signer mutants (shard" if a.signer else "node mutants (shard"
    seen = {}
    for path in a.logs:
        with open(path, errors="replace") as f:
            times(f.read(), seen)
    for run in a.run:
        jobs = gh("api", "--paginate", "%s/actions/runs/%s/jobs?per_page=100" % (REPO, run),
                  "-q", '.jobs[] | select(.name | startswith("%s")) | .id' % jobname).split()
        if not jobs:
            sys.exit("run %s has no %s ...) jobs" % (run, jobname))
        for job in jobs:
            times(job_log(job), seen)
    if not seen:
        print("FAIL: no timed mutant result lines found")
        return 1
    with open(a.weights) as f:
        data = json.load(f)
    old = data["tests"]
    new = {} if a.prune else dict(old)
    for name, secs in seen.items():
        new[name] = round(max(secs) if a.signer else statistics.median(secs), 1)
    data["tests"] = dict(sorted(new.items()))
    with open(a.weights, "w") as f:
        json.dump(data, f, indent=1)
        f.write("\n")
    changed = sum(1 for n in seen if old.get(n) != new[n])
    print("%d mutants timed, %d weights changed, %d mutants in the file" % (len(seen), changed, len(new)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
