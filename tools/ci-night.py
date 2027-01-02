#!/usr/bin/env python3
"""Does tonight's CI run check main again? (.github/workflows/ci-nightly.yml,
its first job; docs/notes/ci.md, "Nightly".)

    python3 -I tools/ci-night.py --repo OWNER/NAME --sha SHA [--minutes 240] [--poll 300]

1. If the merge queue's run of this very commit ran and passed every check,
   they do not run again: run=false, and the run that did is named. Ran and
   passed is meant strictly (whole() below): the run is green, GitHub listed
   all its jobs, each ended success, and every job of ci.yml is among them. A
   merge group whose heavy tier or a mutation suite was left out (only
   documents changed, or nothing in the suite's scope) has skipped jobs, and
   then the night runs everything. Only "targeted build" may be skipped: it is
   a pull request's short form of the build shards.
2. Else, while a merge-queue run is open (waiting or running), it waits, on
   this one machine, looking every --poll seconds, and --minutes at most; then
   it runs whatever the queue holds. Until 2027-01-02 the nightly run started
   at once: on that night it held every machine while the last job of a merge
   waited for one.

Anything that cannot be read counts for running: a failed lookup of the
commit's run is "not covered", and ten failed lookups of the queue in a row
end the wait. Writes run=, merge_run= and why= to $GITHUB_OUTPUT and says the
same in the run's summary. Exits 0 once it has decided; if it dies instead,
run= is missing and the workflow runs the checks. Only reads GitHub (gh,
GH_TOKEN with actions: read). Standard library only.
"""
import argparse
import importlib.util
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
WORKFLOW = os.path.join(os.path.dirname(HERE), ".github", "workflows", "ci.yml")
MAY_SKIP = ("targeted",)   # ci.yml's job ids that a merge group never runs


def headroom():
    """tools/ci-job-headroom.py: it reads a workflow file's jobs and matches a run's job names to them."""
    spec = importlib.util.spec_from_file_location("ci_job_headroom", os.path.join(HERE, "ci-job-headroom.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def gh_lines(path, jq, *more):
    """gh api's answer, one JSON value a line, or None if it fails three times."""
    for i in range(3):
        r = subprocess.run(["gh", "api", *more, path, "--jq", jq], capture_output=True, text=True)
        if r.returncode == 0:
            try:
                return [json.loads(x) for x in r.stdout.splitlines() if x.strip()]
            except ValueError:
                pass
        if i < 2:
            time.sleep(float(os.environ.get("GZ_GH_PAUSE", "10")))
    return None


def whole(jobs, workflow):
    """Why JOBS ([{"total", "name", "conclusion"}], a green run's) are not every check of ci.yml (WORKFLOW: its text)
    run and passed, or None if they are."""
    if not jobs or len(jobs) != jobs[0]["total"]:
        return "GitHub listed %d of its %s jobs" % (len(jobs), jobs[0]["total"] if jobs else "?")
    hr = headroom()
    listed = hr.workflow_jobs(workflow)
    ran = {}   # by the name as ci.yml writes it: two jobs may share one ("build (...)" is build (OFF) and build (ON))
    for j in jobs:
        found = hr.match(j["name"], listed)
        if j["conclusion"] == "success":
            if found:
                ran.setdefault(found[1], set()).add(j["name"])
        elif not (j["conclusion"] == "skipped" and found and found[0] in MAY_SKIP):
            return '"%s" ended %s there' % (j["name"], j["conclusion"])
    want = [name for job, name, _ in listed if job not in MAY_SKIP]
    gone = [name for name in want if len(ran.get(name, ())) < want.count(name)]
    return '"%s" is not among its jobs' % gone[0] if gone else None


def covered(repo, sha, workflow):
    """(the merge queue's run that ran and passed every check on SHA, or None; why)."""
    runs = gh_lines("repos/%s/actions/workflows/ci.yml/runs?event=merge_group&head_sha=%s&per_page=20" % (repo, sha),
                    ".workflow_runs[] | {id, head_sha, event, status, conclusion}")
    if runs is None:
        return None, "the merge queue's run of this commit could not be looked up"
    why = "the merge queue has no finished run of this commit"
    for r in runs:
        if r["head_sha"] != sha or r["event"] != "merge_group" or r["status"] != "completed":
            continue
        if r["conclusion"] != "success":
            why = "the merge queue's run %d of this commit ended %s" % (r["id"], r["conclusion"])
            continue
        jobs = gh_lines("repos/%s/actions/runs/%d/jobs?filter=latest&per_page=100" % (repo, r["id"]),
                        ".total_count as $t | .jobs[] | {total: $t, name, conclusion}", "--paginate")
        short = "its jobs could not be read" if jobs is None else whole(jobs, workflow)
        if short is None:
            return r["id"], "the merge queue's run %d ran every check on this commit, and each passed" % r["id"]
        why = "the merge queue's run %d of this commit did not run every check: %s" % (r["id"], short)
    return None, why


def open_merges(repo):
    """The merge queue's CI runs that are waiting or running, or None if they cannot be listed."""
    runs = gh_lines("repos/%s/actions/workflows/ci.yml/runs?event=merge_group&per_page=50" % repo,
                    ".workflow_runs[] | {id, status}")
    return None if runs is None else [r["id"] for r in runs if r["status"] != "completed"]


def wait(repo, minutes, poll):
    """Wait while a merge-queue run is open; what to tell."""
    start, errors, last = time.time(), 0, None
    while True:
        runs = open_merges(repo)
        waited = round((time.time() - start) / 60)
        after = ", after %d minutes of waiting for the merge queue" % waited if waited else ""
        if runs is None:
            errors += 1
            if errors >= 10:
                print("::warning::the merge queue could not be looked up ten times in a row: the checks run now")
                return "the merge queue could not be looked up" + after
        else:
            errors = 0
            if not runs:
                return "the merge queue is empty" + after
            if runs != last:
                print("waiting for the merge queue's runs %s" % ", ".join(map(str, runs)), flush=True)
                last = runs
        if time.time() - start >= minutes * 60:
            print("::warning::the merge queue still has run %s after %d minutes: the checks run beside it" % (
                ", ".join(map(str, last or [])) or "?", minutes))
            return "the merge queue was not empty for %d minutes, the longest this run waits" % minutes
        time.sleep(poll)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--repo", required=True)
    ap.add_argument("--sha", required=True)
    ap.add_argument("--minutes", type=float, default=240)
    ap.add_argument("--poll", type=float, default=300)
    a = ap.parse_args(argv)
    if not re.fullmatch(r"[0-9a-f]{40}", a.sha):
        sys.exit("::error::not a commit: %s" % a.sha)
    with open(WORKFLOW, encoding="utf-8") as f:
        run, why = covered(a.repo, a.sha, f.read())
    if run:
        told = "**Not run again tonight:** %s. Nothing was left unchecked; the compiler caches are refreshed." % why
        print("::notice::not run again tonight: %s" % why)
    else:
        print("the checks run tonight: %s" % why, flush=True)
        then = wait(a.repo, a.minutes, a.poll)
        told = "**Every check runs tonight:** %s. Started now: %s." % (why, then)
    out = "run=%s\nmerge_run=%s\nwhy=%s\n" % ("false" if run else "true", run or "", why)
    for var, text in (("GITHUB_OUTPUT", out), ("GITHUB_STEP_SUMMARY", told + "\n")):
        if os.environ.get(var):
            with open(os.environ[var], "a", encoding="utf-8") as f:
                f.write(text)
    print(told)
    return 0


if __name__ == "__main__":
    sys.exit(main())
