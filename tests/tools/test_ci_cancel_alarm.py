#!/usr/bin/env python3
"""Tests for cancelling superseded pull-request runs and for the red-nightly
alarm (docs/notes/ci.md, "Concurrency" and "Nightly alarm").

    python3 -I tests/tools/test_ci_cancel_alarm.py

1. Cancelling: deep-checks-smoke.yml and ci.yml cancel a run in progress only
   for pull_request events, in a group of that one pull request; no other
   event's run is ever cancelled (deep-checks.yml: one line, all kept);
   deep-checks.yml has no merge_group, push or pull_request trigger.
2. ci.yml stays read-only: no job asks for a permission beyond what
   ci-label.yml grants the call (else GitHub rejects every full-ci run at
   startup), and ci.yml has no job of the alarm.
3. nightly-alarm.yml: triggered only by completed CI runs on main and of the
   merge queue, of this repository; no permission at the top; the summary job
   (scheduled runs only) and the job-times job (scheduled and merge-queue
   runs, tools/ci-job-headroom.py) read only; the issue job alone may write issues and runs only when the
   repository variable NIGHTLY_ALARM_ISSUE is 'true'; actions pinned.
4. tools/nightly-alarm.py against a stand-in gh: red jobs and since which
   run (a streak, a lookback that runs out), a startup failure with no jobs,
   skipped jobs not counted red, the summary when off; the issue opened,
   commented on, closed, left alone; a failed lookup opens nothing; an issue
   of the same title by someone else is never touched.
Standard library only; nothing is built and GitHub is not called.
"""
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
WF = os.path.join(ROOT, ".github", "workflows")
TOOL = os.path.join(ROOT, "tools", "nightly-alarm.py")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def read(name):
    with open(os.path.join(WF, name), encoding="utf-8") as f:
        return f.read()


def block(text, key, indent):
    """The lines of the mapping KEY at INDENT spaces (KEY's line included)."""
    m = re.search(r"^%s%s:.*\n((?:%s .*\n|\s*\n)*)" % (" " * indent, re.escape(key), " " * indent), text, re.M)
    return m.group(0) if m else ""


def jobs(text):
    """{job id: its text} of the workflow's jobs."""
    body = text[text.index("\njobs:\n") + 7:]
    out, cur = {}, None
    for line in body.split("\n"):
        m = re.match(r"^  ([A-Za-z0-9_-]+):\s*$", line)
        if m:
            cur = m.group(1)
            out[cur] = ""
        elif re.match(r"^\S", line):
            cur = None
        if cur:
            out[cur] += line + "\n"
    return out


def triggers(text):
    on = block(text, "on", 0)
    return set(re.findall(r"^  ([a-z_]+):", on, re.M))


# 1. Cancelling ---------------------------------------------------------------
sm, conc = read("deep-checks-smoke.yml"), block(read("deep-checks-smoke.yml"), "concurrency", 0)
check("  group: deep-checks-smoke-${{ github.event.pull_request.number }}\n" in conc
      and re.search(r"^  cancel-in-progress: true$", conc, re.M) is not None and triggers(sm) == {"pull_request"},
      "deep-checks-smoke.yml: a pull request's group is its number, and a newer push cancels the run in progress; no other event")
dc = read("deep-checks.yml")
conc = block(dc, "concurrency", 0)
check("github.event_name == 'pull_request' && format('deep-checks-called-{0}', github.run_id) || 'deep-checks-line' }}" in conc,
      "deep-checks.yml: nightly and dispatched runs share one line; a called smoke set is not in it")
check(re.search(r"^  cancel-in-progress: false$", conc, re.M) is not None and re.search(r"^  queue: max$", conc, re.M) is not None
      and conc.count("cancel-in-progress:") == 1, "deep-checks.yml: nothing in the line is cancelled or replaced")
check(triggers(dc) == {"workflow_dispatch", "workflow_call", "schedule"},
      "deep-checks.yml: triggers are dispatch, schedule and the smoke set's call only (%s)" % sorted(triggers(dc)))
check(all("concurrency:" not in j for j in [*jobs(dc).values(), *jobs(sm).values()]), "deep-checks: no job has a group of its own")
ci = read("ci.yml")
cc = block(ci, "concurrency", 0)
check("group: ci-${{ github.event.pull_request.number || github.ref }}-${{ github.event_name }}-" in cc,
      "ci.yml: the group holds the pull request number (or ref) and the event")
check(re.search(r"^  cancel-in-progress: \$\{\{ github\.event_name == 'pull_request' \}\}$", cc, re.M) is not None,
      "ci.yml: only a pull_request run cancels (never merge_group, schedule, dispatch or a call)")
check(all("concurrency:" not in j for j in jobs(ci).values()), "ci.yml: no job has a group of its own")

# 2. ci.yml stays read-only ----------------------------------------------------
label = read("ci-label.yml")
lj = jobs(label)["label"]
granted = dict(re.findall(r"^      ([a-z-]+): (read|write|none)$", block(lj, "permissions", 4), re.M))
check(granted == {"contents": "read", "pull-requests": "read", "statuses": "read"},
      "ci-label.yml: the call grants contents, pull-requests and statuses read (%s)" % granted)
check(re.search(r"^permissions:\n  contents: read\n", ci, re.M) is not None, "ci.yml: the workflow's token reads contents only")
for jid, jt in jobs(ci).items():
    perm = block(jt, "permissions", 4)
    asked = dict(re.findall(r"^      ([a-z-]+): (read|write|none)$", perm, re.M))
    over = {k: v for k, v in asked.items() if v == "write" or (v == "read" and k not in granted)}
    if over or ("permissions:" in jt and not asked and "{}" not in perm):
        check(False, "ci.yml: job %s asks for %s, beyond what ci-label.yml grants" % (jid, over or perm.strip()))
check(not re.search(r"^\s+issues:", ci, re.M) and "nightly-alarm" not in ci and "nightly result" not in ci,
      "ci.yml: no issues permission and no alarm job (it lives in nightly-alarm.yml)")

# 3. nightly-alarm.yml ---------------------------------------------------------
na = read("nightly-alarm.yml")
check(triggers(na) == {"workflow_run"}, "nightly-alarm.yml: triggered by workflow_run only")
check(re.search(r"^  workflow_run:\n    workflows: \[CI, CI \(nightly\)\]\n    types: \[completed\]\n    branches: \[main, 'gh-readonly-queue/main/\*\*'\]\n", na, re.M)
      is not None, "nightly-alarm.yml: only completed runs of CI on main and of its merge queue")
check(re.search(r"^permissions: \{\}$", na, re.M) is not None, "nightly-alarm.yml: no permission at the top")
check(re.search(r"^concurrency:\n  group: nightly-alarm-\$\{\{ github\.run_id \}\}\n"
                r"  cancel-in-progress: false\n", na, re.M) is not None,
      "nightly-alarm.yml: one group per alarm run, never cancelling, so no night's report replaces another")
nj = jobs(na)
check(set(nj) == {"report", "times", "issue"}, "nightly-alarm.yml: three jobs, report, times and issue (%s)" % sorted(nj))
tm = nj.get("times", "")
check(re.search(r"^    if: >-\n      \(github\.event\.workflow_run\.event == 'merge_group'\n"
                r"      \|\| \(github\.event\.workflow_run\.event == 'schedule' && github\.event\.workflow_run\.head_branch == 'main'\)\)\n"
                r"      && github\.event\.workflow_run\.head_repository\.full_name == github\.repository\n", tm, re.M) is not None,
      "nightly-alarm.yml: times runs only for this repository's merge-queue runs and scheduled runs on main")
check(re.search(r"^    permissions:\n      actions: read\n      contents: read\n    [a-z]", tm, re.M) is not None,
      "nightly-alarm.yml: times reads actions and contents, nothing more")
check("tools/ci-job-headroom.py --repo \"$GITHUB_REPOSITORY\" --markdown --all \"$RUN_ID\"" in tm and "|| rc=$?" in tm
      and re.search(r"^          exit \"\$rc\"$", tm, re.M) is not None and "continue-on-error" not in tm,
      "nightly-alarm.yml: times runs tools/ci-job-headroom.py on the run and fails when it fails")
rp = nj.get("report", "")
check("github.event.workflow_run.event == 'schedule'" in rp and "github.event.workflow_run.head_branch == 'main'" in rp
      and "github.event.workflow_run.head_repository.full_name == github.repository" in rp,
      "nightly-alarm.yml: report runs only for this repository's scheduled runs on main")
check(re.search(r"^    permissions:\n      actions: read\n      contents: read\n    [a-z]", rp, re.M) is not None,
      "nightly-alarm.yml: report reads actions and contents, nothing more")
check("issue create" not in rp and "nightly-alarm.py issue" not in rp, "nightly-alarm.yml: report posts nothing")
isj = nj.get("issue", "")
check(re.search(r"^    if: vars\.NIGHTLY_ALARM_ISSUE == 'true'$", isj, re.M) is not None and "needs: report" in isj,
      "nightly-alarm.yml: the issue job runs only when NIGHTLY_ALARM_ISSUE is 'true', after report")
check(re.search(r"^    permissions:\n      contents: read\n      issues: write\n    [a-z]", isj, re.M) is not None,
      "nightly-alarm.yml: the issue job may write issues and read contents, nothing more")
check(len(re.findall(r"^\s+issues: write$", na, re.M)) == 1, "nightly-alarm.yml: issues: write appears once (the issue job)")
uses = re.findall(r"uses: (\S+)", na)
check(uses and all(re.match(r"^[\w.-]+/[\w.-]+@[0-9a-f]{40}$", u) for u in uses), "nightly-alarm.yml: actions pinned to a SHA")
check("ref:" not in na and "head_sha" not in na, "nightly-alarm.yml: never checks out the triggering run's commit")
check(re.search(r"\$\{\{ (github\.event\.workflow_run\.[a-z_.]+|needs\.[a-z.]+) \}\}", re.sub(r"env:\n(?:          .*\n)+", "", na))
      is None, "nightly-alarm.yml: event values reach the scripts only through env")


# 4. The tool against a stand-in gh -------------------------------------------
GH_STUB = r'''#!/usr/bin/env python3
import json, os, sys
a = sys.argv[1:]
st = json.load(open(os.environ["STUB_STATE"]))
with open(os.environ["STUB_LOG"], "a") as f:
    f.write(json.dumps(a) + "\n")
def jq_lines(objs):
    for o in objs:
        print(json.dumps(o))
if a[0] == "api":
    path = [x for x in a[1:] if x.startswith("repos/")][0]
    if st.get("api_fail"):
        sys.exit(1)
    if "/jobs" in path:
        rid = path.split("/runs/")[1].split("/")[0]
        jq_lines([{"name": n, "conclusion": c, "html_url": "https://github.com/o/r/actions/runs/%s/job/%d" % (rid, i)}
                  for i, (n, c) in enumerate(st["jobs"].get(rid, []))])
    else:
        jq_lines([{"id": int(r), "html_url": "https://github.com/o/r/actions/runs/" + r,
                   "created_at": "2026-12-%02dT02:23:00Z" % (int(r) % 28 + 1)} for r in st["jobs"]])
elif a[:2] == ["issue", "list"]:
    if st.get("list_fail"):
        sys.exit(1)
    print(json.dumps(st.get("issues", [])))
elif a[0] == "issue":
    pass
else:
    sys.exit(2)
'''


def tool(args, state, env_extra=None):
    with tempfile.TemporaryDirectory() as d:
        stub = os.path.join(d, "gh")
        with open(stub, "w") as f:
            f.write(GH_STUB)
        os.chmod(stub, 0o755)
        sp, lp, so, go = (os.path.join(d, x) for x in ("state", "log", "summary", "output"))
        with open(sp, "w") as f:
            json.dump(state, f)
        env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "NIGHTLY_ALARM_GH": stub, "STUB_STATE": sp,
               "STUB_LOG": lp, "GITHUB_STEP_SUMMARY": so, "GITHUB_OUTPUT": go,
               "RUN_URL": "https://github.com/o/r/actions/runs/110", "RUN_CREATED": "2026-12-24T02:23:00Z"}
        env.update(env_extra or {})
        argv = [a if a != "@REPORT" else os.path.join(d, "report.json") for a in args]
        if "@REPORT" in args:
            with open(os.path.join(d, "report.json"), "w") as f:
                json.dump(state["report"], f)
        r = subprocess.run([sys.executable, "-I", TOOL] + argv, env=env, capture_output=True, text=True)

        def rd(p):
            return open(p).read() if os.path.exists(p) else ""
        calls = [json.loads(x) for x in rd(lp).splitlines()]
        return r.returncode, r.stdout + r.stderr, calls, rd(so), rd(go)


REPORT = ["report", "--repo", "o/r", "--run-id", "110", "--workflow-id", "5", "--conclusion"]
# Runs 100..110; handbook red since 107, mutants shard red only now, x green; lookback 14 is not reached.
state = {"jobs": {str(r): [["handbook", "failure" if r >= 107 else "success"],
                           ["node mutants (shard 4 of 12)", "cancelled" if r == 110 else "success"],
                           ["x", "success"], ["targeted", "skipped"]] for r in range(100, 111)}}
rc, out, calls, summ, outp = tool(REPORT + ["failure"], state)
rep = json.loads(outp.split("report=", 1)[1]) if "report=" in outp else {}
rows = {r["job"]: r for r in rep.get("jobs", [])}
check(rc == 0 and rep.get("red") is True and set(rows) == {"handbook", "node mutants (shard 4 of 12)"},
      "report: red jobs are the failed and cancelled ones (%s; %s)" % (sorted(rows), out[-300:]))
check(rows.get("handbook", {}).get("since", {}).get("id") == 107 and not rows["handbook"]["since_at_least"],
      "report: handbook red since run 107, the first of its streak")
check(rows.get("node mutants (shard 4 of 12)", {}).get("since", {}).get("id") == 110, "report: a job red only now is red since this run")
check(rep.get("skipped") == ["targeted"], "report: skipped jobs listed, not counted red")
check("| [handbook](https://github.com/o/r/actions/runs/110/job/0) | failure | [run 107](https://github.com/o/r/actions/runs/107)"
      in summ, "report: the summary links the job and the run it is red since")
check("NIGHTLY_ALARM_ISSUE is not 'true'" in summ, "report: the summary says the issue is off")
check(all(c[0] == "api" for c in calls), "report: only reads through gh api (%s)" % sorted({c[0] for c in calls}))
check("::error::the nightly run is red" in out, "report: a red run is annotated")
# The lookback runs out.
rc, out, calls, summ, outp = tool(REPORT + ["failure", "--lookback", "2"], state)
rep2 = json.loads(outp.split("report=", 1)[1])
h = [r for r in rep2["jobs"] if r["job"] == "handbook"][0]
check(h["since"]["id"] == 108 and h["since_at_least"] and "at least since [run 108]" in summ,
      "report: a streak longer than the lookback says 'at least since'")
# Green.
green = {"jobs": {str(r): [["handbook", "success"], ["targeted", "skipped"]] for r in range(100, 111)}}
rc, out, calls, summ, outp = tool(REPORT + ["success"], green, {"NIGHTLY_ALARM_ISSUE": "true"})
grep = json.loads(outp.split("report=", 1)[1])
check(rc == 0 and grep["red"] is False and "passed" in summ and "is on" in summ, "report: a green run is green; the summary says the issue is on")
check(len(calls) == 1, "report: a green run reads only its own jobs")
# A startup failure: no jobs, the run failed.
rc, out, calls, summ, outp = tool(REPORT + ["startup_failure"], {"jobs": {"110": []}})
sf = json.loads(outp.split("report=", 1)[1])
check(sf["red"] is True and sf["jobs"] == [] and "the run itself did not succeed" in summ, "report: a run with no jobs that failed is red")
# gh fails: exit 1, nothing written.
rc, out, calls, summ, outp = tool(REPORT + ["failure"], dict(state, api_fail=True))
check(rc == 1 and "report=" not in outp, "report: a failed lookup fails the job")

ISSUE = ["issue", "--repo", "o/r", "--report", "@REPORT"]
mine = [{"number": 7, "title": "Nightly CI is red"}]
rc, out, calls, *_ = tool(ISSUE, {"report": rep, "issues": []})
check(rc == 0 and [c[:2] for c in calls] == [["issue", "list"], ["issue", "create"]], "issue: red, none open: opens one (%s)" % calls)
lst = calls[0]
check("--author" in lst and lst[lst.index("--author") + 1] == "app/github-actions", "issue: looks only at issues GitHub Actions opened")
body = calls[1][calls[1].index("--body") + 1] if len(calls) > 1 else ""
check("handbook" in body and "run 107" in body and "/actions/runs/110" in body, "issue: the text names the red jobs, since which run, with links")
check(not re.search(r"((^|[\s(])/[A-Za-z]|\b\d{1,3}(\.\d{1,3}){3}\b|token|secret)", body, re.I), "issue: no path, address or secret in the text")
rc, out, calls, *_ = tool(ISSUE, {"report": rep, "issues": mine})
check(rc == 0 and [c[:3] for c in calls] == [["issue", "list", "--repo"], ["issue", "comment", "7"]], "issue: red, open: comments on it (%s)" % calls)
rc, out, calls, *_ = tool(ISSUE, {"report": grep, "issues": mine})
check(rc == 0 and [c[:3] for c in calls] == [["issue", "list", "--repo"], ["issue", "close", "7"]], "issue: green, open: closes it (%s)" % calls)
rc, out, calls, *_ = tool(ISSUE, {"report": grep, "issues": []})
check(rc == 0 and len(calls) == 1, "issue: green, none open: posts nothing")
rc, out, calls, *_ = tool(ISSUE, {"report": rep, "issues": [{"number": 9, "title": "Nightly CI is red (copy)"}]})
check(rc == 0 and calls[-1][:2] == ["issue", "create"], "issue: a title that differs is not its issue")
rc, out, calls, *_ = tool(ISSUE, {"report": rep, "list_fail": True})
check(rc == 1 and len(calls) == 1, "issue: a failed lookup opens nothing and fails")

if failures:
    print("%d FAILED" % len(failures))
    sys.exit(1)
print("all passed")
