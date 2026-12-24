#!/usr/bin/env python3
"""Test for the deep-checks queue (tools/deep-checks.py queue, the plan's
first step in .github/workflows/deep-checks.yml; docs/notes/ci.md, "The queue").

    python3 -I tests/tools/test_deep_checks_queue.py

1. queue_ahead() on made-up run lists: the nightly (schedule) run and a pull
   request's smoke set wait for no one, however long the queue; every other
   run waits for an open nightly
   run and for the open runs whose attempt started before its own; a re-run
   of an old run (its small id, its new start) queues behind the runs already
   waiting; and over every pair of open runs, never do both wait for the other.
2. A dry run of the command itself, with a stand-in gh answering from a
   script: the nightly run and a smoke set start without asking gh; a dispatch waits until
   the run ahead completes; it fails after its minutes, naming the run ahead;
   it starts, warned, after 10 failed lookups.
Standard library only; nothing is built and GitHub is not called.
"""
import importlib.util
import itertools
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "deep-checks.py")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("deep_checks_q", TOOL)
dc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dc)


def run(i, event, started, status="in_progress", branch="b"):
    return dict(databaseId=i, event=event, startedAt=started, status=status, headBranch=branch)


def ids(rs):
    return sorted(r["databaseId"] for r in rs)


# --- 1. the order --------------------------------------------------------------------

# Eight dispatches queued in front, the first going for hours: the nightly run starts at once.
q = [run(100 + k, "workflow_dispatch", "2026-12-15T0%d:00:00Z" % k) for k in range(8)]
q.append(run(200, "schedule", "2026-12-15T09:00:00Z"))
check(dc.queue_ahead(q, 200, "schedule") == [], "the nightly run waits for no one, with 8 runs queued before it")
# A dispatch made after the nightly run: waits for the nightly run and the 8 before it.
q.append(run(201, "workflow_dispatch", "2026-12-15T09:01:00Z", status="queued"))
check(ids(dc.queue_ahead(q, 201, "workflow_dispatch")) == list(range(100, 108)) + [200],
      "a later dispatch waits for the earlier runs and the nightly run")
# A dispatch made before the nightly run, still waiting: it waits for the nightly run too.
check(ids(dc.queue_ahead(q, 103, "workflow_dispatch")) == [100, 101, 102, 200],
      "a waiting dispatch lets an open nightly run go first")
check(ids(dc.queue_ahead(q, 100, "workflow_dispatch")) == [200], "the first dispatch waits only for the nightly run")
# Completed runs never hold anyone.
done = [run(1, "workflow_dispatch", "2026-12-15T00:00:00Z", status="completed"),
        run(2, "schedule", "2026-12-15T00:00:00Z", status="completed"),
        run(3, "workflow_dispatch", "2026-12-15T01:00:00Z")]
check(dc.queue_ahead(done, 3, "workflow_dispatch") == [], "completed runs, nightly ones too, hold no one")
# A re-run of an old run: id 50, its new attempt started after run 300 began waiting.
rr = [run(50, "workflow_dispatch", "2026-12-15T10:05:00Z"),
      run(300, "workflow_dispatch", "2026-12-15T10:00:00Z", status="in_progress"),
      run(301, "pull_request", "2026-12-15T10:06:00Z", status="queued")]
check(ids(dc.queue_ahead(rr, 50, "workflow_dispatch")) == [300], "a re-run of an old run waits for the run going now")
check(ids(dc.queue_ahead(rr, 300, "workflow_dispatch")) == [], "the run going now does not wait for the re-run")
rr.append(run(302, "workflow_dispatch", "2026-12-15T10:07:00Z", status="queued"))
check(ids(dc.queue_ahead(rr, 302, "workflow_dispatch")) == [50, 300, 301], "a run made after the re-run waits for it")
# A pull request's smoke set (one job at a time) waits for no one, as waiting held a runner too; every
# later run still waits for it.
check(dc.queue_ahead(rr, 301, "pull_request") == [], "a smoke set waits for no one, with two runs open before it")
check(301 in ids(dc.queue_ahead(rr, 302, "workflow_dispatch")), "a later dispatch waits for an open smoke set")
# Same start second: the smaller id goes first.
tie = [run(7, "workflow_dispatch", "2026-12-15T10:00:00Z"), run(8, "workflow_dispatch", "2026-12-15T10:00:00Z")]
check(ids(dc.queue_ahead(tie, 8, "workflow_dispatch")) == [7] and dc.queue_ahead(tie, 7, "workflow_dispatch") == [],
      "the same start: the smaller id goes first")
# No two runs wait for each other, on every pair of a mixed queue.
mixed = q + rr + tie + [run(400, "schedule", "2026-12-15T08:00:00Z"), run(401, "pull_request", None, status="pending")]
ev = {r["databaseId"]: r["event"] for r in mixed}
both = [(a, b) for a, b in itertools.combinations(ev, 2)
        if b in ids(dc.queue_ahead(mixed, a, ev[a])) and a in ids(dc.queue_ahead(mixed, b, ev[b]))]
check(both == [], "no pair of the %d open runs waits for each other" % len(mixed))
try:
    dc.queue_ahead(q, 999, "workflow_dispatch")
    raised = False
except ValueError:
    raised = True
check(raised, "a run missing from the list is an error (a failed lookup), not an empty queue")


# --- 2. the command, against a stand-in gh -------------------------------------------

def dry_run(answers, event, run_id, minutes=5):
    """Run `deep-checks.py queue` with gh answering ANSWERS in turn (a list of
    run lists, or None for a failed call; the last repeats). Returns (exit
    code, output, gh calls)."""
    with tempfile.TemporaryDirectory() as tmp:
        with open(os.path.join(tmp, "answers.json"), "w") as f:
            json.dump(answers, f)
        gh = os.path.join(tmp, "gh")
        with open(gh, "w") as f:
            f.write("#!%s\n" % sys.executable + r'''import json, os, sys
d = os.path.dirname(os.path.abspath(__file__))
n = int(open(os.path.join(d, "calls")).read()) if os.path.exists(os.path.join(d, "calls")) else 0
open(os.path.join(d, "calls"), "w").write(str(n + 1))
a = json.load(open(os.path.join(d, "answers.json")))
x = a[min(n, len(a) - 1)]
if x is None:
    sys.exit(1)
print(json.dumps(x))
''')
        os.chmod(gh, 0o755)
        env = dict(os.environ, PATH=tmp + os.pathsep + os.environ.get("PATH", ""))
        env.pop("GITHUB_STEP_SUMMARY", None)
        p = subprocess.run([sys.executable, "-I", TOOL, "queue", "--repo", "o/r", "--run-id", str(run_id),
                            "--event", event, "--minutes", str(minutes), "--poll", "0"],
                           env=env, capture_output=True, text=True, timeout=60)
        calls_file = os.path.join(tmp, "calls")
        calls = int(open(calls_file).read()) if os.path.exists(calls_file) else 0
        return p.returncode, p.stdout + p.stderr, calls


ahead = run(10, "workflow_dispatch", "2026-12-15T10:00:00Z")
me = run(11, "workflow_dispatch", "2026-12-15T10:01:00Z")
rc, out, calls = dry_run([[ahead, me]], "schedule", 12)
check(rc == 0 and calls == 0 and "own lane" in out, "dry run: the nightly run starts at once, without asking gh")
rc, out, calls = dry_run([[ahead, me], [ahead, me], [dict(ahead, status="completed"), me]], "workflow_dispatch", 11)
check(rc == 0 and calls == 3 and "10 workflow_dispatch b in_progress" in out and out.count("waiting for") == 1,
      "dry run: a dispatch waits (said once) until the run ahead completes, then starts")
rc, out, calls = dry_run([[ahead, me]], "workflow_dispatch", 11, minutes=0)
check(rc == 1 and "::error::" in out and "(10)" in out, "dry run: after its minutes it fails, naming the run ahead")
rc, out, calls = dry_run([None], "workflow_dispatch", 11)
check(rc == 0 and calls == 10 and "::warning::" in out, "dry run: 10 failed lookups, then it starts with a warning")
rc, out, calls = dry_run([[ahead]], "workflow_dispatch", 11)
check(rc == 0 and calls == 10 and "not among" in out, "dry run: its own run missing counts as a failed lookup")
rc, out, calls = dry_run([[dict(ahead, status="completed"), me]], "workflow_dispatch", 11)
check(rc == 0 and calls == 1 and "no earlier deep-checks run is open" in out, "dry run: an empty queue starts at once")
rc, out, calls = dry_run([[ahead, me]], "pull_request", 11)
check(rc == 0 and calls == 0 and "smoke set" in out, "dry run: a smoke set starts at once, without asking gh")

if failures:
    print("%d FAILED" % len(failures))
    sys.exit(1)
print("all passed")
