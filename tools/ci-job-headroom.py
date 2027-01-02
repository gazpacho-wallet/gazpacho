#!/usr/bin/env python3
"""Each CI job's time in a run against the job's own limit (its timeout-minutes).

    python3 -I tools/ci-job-headroom.py RUN_ID [RUN_ID ...] [--workflow FILE] [--repo OWNER/NAME]
    python3 -I tools/ci-job-headroom.py --jobs-json FILE [--jobs-json FILE ...] [--workflow FILE]
        [--markdown] [--all]

tools/check-test-times.py compares each test with its own limit inside the
job that ran it. A job's whole time is known only after the job ends, so it
is read here from outside the run: `gh api repos/OWNER/NAME/actions/runs/
RUN_ID/jobs` (--repo, else $GITHUB_REPOSITORY, else gazpacho-wallet/gazpacho),
or that output saved in FILE (the API's {"jobs": [...]} pages one after the
other, a list of jobs, or one job a line). Each job that ran (it started and
ended, was not skipped, and got a runner: a job cancelled while it waited
for one has times but no steps) is matched by its name to a job of the workflow
file (default .github/workflows/ci.yml: a name with ${{ ... }} matches any
text there, the most literal name wins, and a name behind "caller / " is
matched by its last part; a name that writes its shard count, as "valgrind
(shard 3 of 10)", also matches at another count), and its minutes are compared with that job's
timeout-minutes. A cancelled job counts: one cancelled at its limit is the
case this looks for.

One row per workflow job: the limit, the worst time among its jobs in the
runs given (which job, which run) and the share of the limit, the largest
share first.

  FAIL  above 70 % of the limit: one slow runner from being cancelled (a
        slow runner takes up to about 1.4 times a usual one's time, and
        1.4 x 70 % is 98 %). Exits 1. It was 80 % until 2027-01-01.
  WATCH above 60 %: printed, exits 0. Split the job before it reaches 70 %
        (a limit is raised only for a job that cannot be split, with the
        measurement, never to hide a hang).

Rows at or below 60 % are printed too with --all. A job of the workflow
file with no timeout-minutes fails the check (GitHub's default is 6 hours),
whether or not it ran. A job of the run that matches no job of the workflow
file is listed and not judged. --markdown prints the table for a pull
request. nightly-alarm.yml runs it after every merge-queue run and every
nightly run of ci.yml (not judged, and no failure: a night whose checks were not
run again, "nightly turn" passed and "checks" skipped, tools/ci-night.py), so a job that nears its limit turns that check red while
its run is still green. Standard library only (and the gh command for RUN_ID).
"""
import argparse
import datetime
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORKFLOW = os.path.join(ROOT, ".github", "workflows", "ci.yml")
FAIL_SHARE = 0.70
WATCH_SHARE = 0.60
RAN = ("success", "failure", "cancelled", "timed_out")


def workflow_jobs(text):
    """[(job id, name template, timeout-minutes or None)] of a workflow file, in file order. No YAML library:
    the jobs are the keys two spaces in under "jobs:", their name and timeout-minutes four spaces in."""
    m = re.search(r"^jobs:[ \t]*$", text, re.M)
    if not m:
        raise ValueError("no jobs: in the workflow file")
    body = text[m.end():]
    end = re.search(r"^\S", body, re.M)
    if end:
        body = body[:end.start()]
    heads = list(re.finditer(r"^  ([A-Za-z0-9_-]+):[ \t]*$", body, re.M))
    out = []
    for i, h in enumerate(heads):
        block = body[h.end():heads[i + 1].start() if i + 1 < len(heads) else len(body)]
        name = re.search(r"^    name:[ \t]*(.+?)[ \t]*$", block, re.M)
        limit = re.search(r"^    timeout-minutes:[ \t]*(\d+)[ \t]*$", block, re.M)
        template = name.group(1) if name else h.group(1)
        if len(template) >= 2 and template[0] == template[-1] and template[0] in "'\"":
            template = template[1:-1]
        out.append((h.group(1), template, int(limit.group(1)) if limit else None))
    if not out:
        raise ValueError("no jobs in the workflow file")
    return out


def name_pattern(template):
    """The regular expression of a job's name, and how many of its characters are literal."""
    parts = re.split(r"\$\{\{.*?\}\}", template)
    # "(shard ${{ matrix.shard }} of 14)": the run may be of a commit with another count
    lit = [re.sub(r"(?<= of )\d+(?=\\\)$)", r"\\d+", re.sub(r"\\ ", " ", re.escape(p))) for p in parts]
    return re.compile(".+?".join(lit)), sum(len(p) for p in parts)


def match(name, jobs):
    """The workflow job a run's job belongs to, or None: the name whole, else its part after the last " / ".
    The most literal name wins; of equal ones (two matrix jobs named alike) the smaller limit, so the share is
    never understated."""
    for candidate in (name, name.rsplit(" / ", 1)[-1]):
        best = None
        for job, template, limit in jobs:
            pattern, literal = name_pattern(template)
            if pattern.fullmatch(candidate):
                key = (-literal, limit if limit is not None else 0)
                if best is None or key < best[0]:
                    best = (key, (job, template, limit))
        if best:
            return best[1]
    return None


def stamp(text):
    return datetime.datetime.fromisoformat(text.replace("Z", "+00:00")).timestamp()


def parse_jobs(text):
    """The jobs in the API's output: pages of {"jobs": [...]}, a list, or one job a line."""
    out, at, dec = [], 0, json.JSONDecoder()
    while True:
        while at < len(text) and text[at].isspace():
            at += 1
        if at >= len(text):
            return out
        value, at = dec.raw_decode(text, at)
        if isinstance(value, dict) and "jobs" in value:
            out += value["jobs"]
        elif isinstance(value, list):
            out += value
        else:
            out.append(value)


def minutes(job):
    """A job's minutes if it ran to an end, else None (skipped, queued, still running, or cancelled before it
    got a runner: GitHub gives that one a start and an end too, but no steps)."""
    if job.get("status") != "completed" or job.get("conclusion") not in RAN:
        return None
    if job.get("steps") == []:
        return None
    if not job.get("started_at") or not job.get("completed_at"):
        return None
    return max(0.0, stamp(job["completed_at"]) - stamp(job["started_at"])) / 60


def table(runs, jobs):
    """runs: [(label, [API job])]. Rows [(job id, limit, worst minutes, share, run's job name, label, conclusion)],
    the largest share first; the names that match no workflow job (digits as N, with how many and the longest);
    the workflow jobs with no limit."""
    worst, unmatched = {}, {}
    for label, api_jobs in runs:
        for j in api_jobs:
            mins = minutes(j)
            if mins is None:
                continue
            found = match(j["name"], jobs)
            if not found:
                unmatched.setdefault(re.sub(r"\d+", "N", j["name"]), []).append(mins)
                continue
            job, _, limit = found
            if limit is None:
                continue
            if job not in worst or mins > worst[job][1]:
                worst[job] = (limit, mins, mins / limit, j["name"], label, j.get("conclusion"))
    rows = sorted(((job,) + v for job, v in worst.items()), key=lambda r: (-r[3], r[0]))
    others = ["%s: %d jobs, the longest %.1f minutes" % (k, len(v), max(v)) for k, v in sorted(unmatched.items())]
    return rows, others, [job for job, _, limit in jobs if limit is None]


def stood_down(api_jobs):
    """Is this a night whose checks the merge queue had already run on the same commit (tools/ci-night.py)?"""
    ends = {j.get("name"): j.get("conclusion") for j in api_jobs}
    return ends.get("nightly turn") == "success" and ends.get("checks") == "skipped"


def verdict(share):
    return "FAIL" if share > FAIL_SHARE else "WATCH" if share > WATCH_SHARE else "ok"


def render(rows, show_all, markdown):
    shown = [r for r in rows if show_all or r[3] > WATCH_SHARE]
    lines = []
    if markdown:
        lines += ["| job | limit (min) | worst (min) | share | worst job, run | |", "|---|---|---|---|---|---|"]
        for job, limit, mins, share, name, label, concl in shown:
            lines.append("| `%s` | %d | %.1f | %.0f %% | %s, %s%s | %s |" % (
                job, limit, mins, 100 * share, name, label, "" if concl == "success" else " (%s)" % concl,
                verdict(share)))
    else:
        for job, limit, mins, share, name, label, concl in shown:
            lines.append("%-5s %-22s limit %3d  worst %5.1f  %3.0f %%  %s, %s%s" % (
                verdict(share), job, limit, mins, 100 * share, name, label,
                "" if concl == "success" else " (%s)" % concl))
    return "\n".join(lines)


def main(argv):
    ap = argparse.ArgumentParser(usage=__doc__.replace("%", "%%"))
    ap.add_argument("runs", nargs="*")
    ap.add_argument("--jobs-json", action="append", default=[])
    ap.add_argument("--workflow", default=WORKFLOW)
    ap.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY") or "gazpacho-wallet/gazpacho")
    ap.add_argument("--markdown", action="store_true")
    ap.add_argument("--all", action="store_true")
    a = ap.parse_args(argv)
    if not a.runs and not a.jobs_json:
        ap.error("give a run id or --jobs-json FILE")
    with open(a.workflow) as f:
        jobs = workflow_jobs(f.read())
    runs = []
    for path in a.jobs_json:
        with open(path) as f:
            runs.append((os.path.basename(path), parse_jobs(f.read())))
    for run in a.runs:
        if not re.fullmatch(r"\d+", run):
            ap.error("a run id is a number: %r" % run)
        r = subprocess.run(["gh", "api", "--paginate", "repos/%s/actions/runs/%s/jobs?per_page=100" % (a.repo, run)],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if r.returncode != 0:
            sys.exit("gh api failed for run %s: %s" % (run, r.stderr.strip()))
        runs.append(("run %s" % run, parse_jobs(r.stdout)))
    rows, unmatched, unlimited = table(runs, jobs)
    if not rows and not unlimited and all(stood_down(api_jobs) for _, api_jobs in runs):
        print("PASS: nothing to judge: the checks did not run again that night, the merge queue had run them on the same commit")
        return 0
    if not rows:
        print("FAIL: no job of %s ran to an end in what was given" % os.path.basename(a.workflow))
        return 1
    text = render(rows, a.all, a.markdown)
    if text:
        print(text)
    for name in unmatched:
        print("not judged, no such job in %s: %s" % (os.path.basename(a.workflow), name))
    for job in unlimited:
        print("FAIL  %s has no timeout-minutes" % job)
    fails = [r for r in rows if r[3] > FAIL_SHARE]
    watch = [r for r in rows if WATCH_SHARE < r[3] <= FAIL_SHARE]
    print("%d workflow jobs ran in %d run(s): %d above %.0f %% of their limit, %d more above %.0f %%%s" % (
        len(rows), len(runs), len(fails), 100 * FAIL_SHARE, len(watch), 100 * WATCH_SHARE,
        "; %d with no limit" % len(unlimited) if unlimited else ""))
    if fails or unlimited:
        print("FAIL: split the job (more shards, or its work in two jobs); do not raise a limit to hide a hang. "
              "This is a CI gating change: say so in the pull request.")
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
