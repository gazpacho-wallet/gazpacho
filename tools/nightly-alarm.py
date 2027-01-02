#!/usr/bin/env python3
"""The red-nightly alarm (.github/workflows/nightly-alarm.yml; docs/notes/ci.md,
"Nightly alarm"). It runs after each completed scheduled CI run on main.

    python3 -I tools/nightly-alarm.py report --repo OWNER/NAME --run-id N \\
        --workflow-id W --conclusion C [--lookback 14]
    python3 -I tools/nightly-alarm.py issue --repo OWNER/NAME --report FILE

report: reads the run's jobs (latest attempt) through `gh api` (the token
needs actions: read), and for every job that is not green walks back
through the earlier completed scheduled runs on main (at most --lookback of
them) to find the first run of its current red streak. It writes a short
table to the run's summary ($GITHUB_STEP_SUMMARY), the report as JSON to
$GITHUB_OUTPUT (report=...) and to standard output. It changes nothing.

issue: (the token needs issues: write; the workflow runs it only when the
repository variable NIGHTLY_ALARM_ISSUE is 'true') opens the issue "Nightly
CI is red" when the report is red and none is open, comments on the open
one when it is red again, and closes it on the first green report. It finds
its issue by exact title among the open issues opened by GitHub Actions, so
an issue anyone else opens with that title is never touched. A failed
lookup stops it (exit 1) rather than open a second issue.

Red: a job that ended failure, cancelled, timed_out, startup_failure or
action_required; or a run that did not succeed with no such job (a startup
failure has no jobs). Skipped jobs are listed, not counted red: on the
schedule some jobs skip by design. A night whose checks the merge queue had
already run on the same commit (tools/ci-night.py: "nightly turn" passed and
"checks" was skipped) is not red, and the text says that they did not run
again, never that they passed tonight. The text holds job names, results and
links to the runs and jobs on GitHub, nothing else.
Standard library only.
"""
import argparse
import json
import os
import subprocess
import sys

TITLE = "Nightly CI is red"
RED = frozenset({"failure", "cancelled", "timed_out", "startup_failure", "action_required"})
GH = os.environ.get("NIGHTLY_ALARM_GH", "gh")


def gh(*args):
    """Run gh; its standard output, or raise RuntimeError."""
    r = subprocess.run([GH, *args], capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError("gh %s: exit %d: %s" % (args[0] if args else "", r.returncode, r.stderr.strip()[:300]))
    return r.stdout


def lines_json(text):
    return [json.loads(x) for x in text.splitlines() if x.strip()]


def run_jobs(repo, run_id):
    """{job name: (conclusion, url)} of the run's latest attempt."""
    out = gh("api", "--paginate", "repos/%s/actions/runs/%d/jobs?filter=latest&per_page=100" % (repo, run_id),
             "--jq", ".jobs[] | {name, conclusion, html_url}")
    return {j["name"]: (j.get("conclusion") or "none", j.get("html_url") or "") for j in lines_json(out)}


def earlier_runs(repo, workflow_id, run_id, lookback):
    """The completed scheduled runs on main before RUN_ID, newest first:
    [{id, url, created}]."""
    out = gh("api", "repos/%s/actions/workflows/%d/runs?event=schedule&branch=main&status=completed&per_page=%d"
             % (repo, workflow_id, min(100, lookback + 5)),
             "--jq", ".workflow_runs[] | {id, html_url, created_at}")
    runs = [r for r in lines_json(out) if int(r["id"]) < run_id]
    runs.sort(key=lambda r: int(r["id"]), reverse=True)
    return [{"id": int(r["id"]), "url": r.get("html_url") or "", "created": r.get("created_at") or ""}
            for r in runs[:lookback]]


def build_report(repo, run_id, workflow_id, conclusion, run_url, created, lookback):
    jobs = run_jobs(repo, run_id)
    red = sorted(n for n, (c, _) in jobs.items() if c in RED)
    skipped = sorted(n for n, (c, _) in jobs.items() if c == "skipped")
    this = {"id": run_id, "url": run_url, "created": created}
    since = {n: this for n in red}
    exhausted = set()
    if red:
        open_ = set(red)
        prev = earlier_runs(repo, workflow_id, run_id, lookback)
        for r in prev:
            if not open_:
                break
            pj = run_jobs(repo, r["id"])
            for n in sorted(open_):
                if pj.get(n, ("none", ""))[0] in RED:
                    since[n] = r
                else:
                    open_.discard(n)
        exhausted = open_ if len(prev) >= lookback else set()
    rows = [{"job": n, "result": jobs[n][0], "url": jobs[n][1], "since": since[n],
             "since_at_least": n in exhausted} for n in red]
    is_red = bool(red) or conclusion != "success"
    stood_down = jobs.get("nightly turn", ("",))[0] == "success" and jobs.get("checks", ("",))[0] == "skipped"
    return {"red": is_red, "run": this, "conclusion": conclusion, "jobs": rows, "skipped": skipped, "stood_down": stood_down,
            "lookback": lookback}


def since_text(row):
    s = row["since"]
    day = (s.get("created") or "")[:10]
    return "%s[run %d](%s)%s" % ("at least since " if row["since_at_least"] else "", s["id"], s["url"],
                                 " (%s)" % day if day else "")


def render(rep):
    run = rep["run"]
    day = (run.get("created") or "")[:10]
    head = "The scheduled CI run on main, [run %d](%s)%s, " % (run["id"], run["url"], " of %s" % day if day else "")
    if not rep["red"] and rep.get("stood_down"):
        return head + ("did not run the checks again: the merge queue had run every one of them on the same commit, and "
                       "each passed. The run's summary names that run.\n")
    if not rep["red"]:
        return head + "passed.\n"
    out = [head + "is red (run conclusion: %s).\n" % rep["conclusion"]]
    if rep["jobs"]:
        out += ["| job | result | red since |", "|---|---|---|"]
        out += ["| [%s](%s) | %s | %s |" % (r["job"].replace("|", "/"), r["url"], r["result"], since_text(r))
                for r in rep["jobs"]]
    else:
        out.append("No job ended red: the run itself did not succeed (for example a startup failure).")
    if rep["skipped"]:
        out.append("\nSkipped (not counted red): " + ", ".join(rep["skipped"]))
    return "\n".join(out) + "\n"


def cmd_report(a):
    run_url = os.environ.get("RUN_URL", "")
    created = os.environ.get("RUN_CREATED", "")
    rep = build_report(a.repo, a.run_id, a.workflow_id, a.conclusion, run_url, created, a.lookback)
    text = render(rep)
    mode = "on" if os.environ.get("NIGHTLY_ALARM_ISSUE") == "true" else "off"
    note = ("\nThe tracking issue is %s (repository variable NIGHTLY_ALARM_ISSUE%s).\n"
            % (mode, " is 'true'" if mode == "on" else " is not 'true': this summary is the only output"))
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as f:
            f.write("## Nightly result\n\n" + text + note)
    if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as f:
            f.write("report=%s\n" % json.dumps(rep, separators=(",", ":")))
    print(json.dumps(rep, indent=1))
    if rep["red"]:
        print("::error::the nightly run is red: " + (", ".join(r["job"] for r in rep["jobs"]) or rep["conclusion"]))
    return 0


def find_issue(repo):
    out = gh("issue", "list", "--repo", repo, "--state", "open", "--author", "app/github-actions",
             "--search", 'in:title "%s"' % TITLE, "--limit", "50", "--json", "number,title")
    nums = sorted(int(i["number"]) for i in json.loads(out or "[]") if i.get("title") == TITLE)
    return nums[0] if nums else None


def cmd_issue(a):
    with open(a.report, encoding="utf-8") as f:
        rep = json.load(f)
    num = find_issue(a.repo)
    text = render(rep)
    if rep["red"]:
        if num is None:
            gh("issue", "create", "--repo", a.repo, "--title", TITLE, "--body",
               text + "\nOpened by .github/workflows/nightly-alarm.yml. It comments here after each red "
               "scheduled run and closes this issue after the next green one (docs/notes/ci.md, \"Nightly alarm\").")
            print("opened the issue")
        else:
            gh("issue", "comment", str(num), "--repo", a.repo, "--body", text)
            print("commented on issue %d" % num)
    elif num is not None:
        gh("issue", "close", str(num), "--repo", a.repo, "--comment", text)
        print("closed issue %d" % num)
    else:
        print("green, no issue open: nothing to do")
    return 0


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = p.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("report")
    r.add_argument("--repo", required=True)
    r.add_argument("--run-id", type=int, required=True)
    r.add_argument("--workflow-id", type=int, required=True)
    r.add_argument("--conclusion", required=True)
    r.add_argument("--lookback", type=int, default=14)
    i = sub.add_parser("issue")
    i.add_argument("--repo", required=True)
    i.add_argument("--report", required=True)
    a = p.parse_args(argv)
    try:
        return cmd_report(a) if a.cmd == "report" else cmd_issue(a)
    except (RuntimeError, ValueError, KeyError, OSError) as e:
        print("::error::nightly alarm: %s" % e)
        return 1


if __name__ == "__main__":
    sys.exit(main())
