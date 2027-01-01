#!/usr/bin/env python3
"""Test for tools/ci-job-headroom.py: each CI job's time against its timeout-minutes.

    python3 -I tests/tools/test_ci_job_headroom.py

1. The workflow file: every job of the real ci.yml is read with its name and
   its timeout-minutes, and none lacks a limit; a made-up file gives its
   jobs' names (quoted or not, or the job id) and limits.
2. Names: a run's job is matched to the workflow job whose name it is, with
   ${{ ... }} as any text; the most literal name wins ("build (OFF, shard
   1)" is the shard job, "build (OFF)" the aggregate); a name behind
   "caller / " is matched by its last part; "(shard 3 of 10)" matches the job
   whose name now says "of 14"; an unknown name matches nothing.
3. The API's output in each shape (pages of {"jobs": [...]}, a list, one job
   a line) gives the same jobs.
4. The table, on made-up runs: a job at 71 % of its limit fails (exit 1,
   FAIL row), at exactly 70 % it does not; above 60 % is WATCH and exits 0;
   the worst of a job's shards across the runs is the one shown, with its
   run; a cancelled job counts and is marked, unless it never got a runner;
   skipped, queued and running jobs do not; a job that matches nothing is listed and not judged; a
   workflow job with no timeout-minutes fails; nothing that ran fails;
   --all shows the rows under 60 % and --markdown a table.
5. A run id goes through `gh api --paginate .../actions/runs/ID/jobs` (a
   stand-in gh on PATH); a run id that is not a number is refused.
6. The two runs this was raised for, as made-up jobs of their times: 45.0 of
   50 minutes in a green run fails.
Standard library only; nothing is built.
"""
import importlib.util
import json
import os
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "ci-job-headroom.py")
CI = os.path.join(ROOT, ".github", "workflows", "ci.yml")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("ci_job_headroom", TOOL)
hr = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hr)

WORKFLOW = """name: CI
on:
  pull_request:
jobs:
  build-shard:
    name: build (OFF, shard ${{ matrix.shard }})
    runs-on: ubuntu-24.04
    timeout-minutes: 50
    steps:
      - name: not a job name
        timeout-minutes: 3
        run: true

  build:
    name: build (${{ matrix.build }})
    timeout-minutes: 5

  mutants-shard:
    name: "mutants (shard ${{ matrix.shard }} of ${{ strategy.job-total }})"
    timeout-minutes: 45

  fuzz:
    timeout-minutes: 75
"""


def job(name, minutes, conclusion="success", status="completed", start="2026-12-25T10:00:00Z"):
    end = None
    if minutes is not None:
        secs = int(round(minutes * 60))
        end = "2026-12-25T%02d:%02d:%02dZ" % (10 + secs // 3600, secs % 3600 // 60, secs % 60)
    return {"name": name, "status": status, "conclusion": conclusion, "started_at": start, "completed_at": end}


def cli(tmp, runs, extra=(), workflow=WORKFLOW):
    wf = os.path.join(tmp, "wf.yml")
    with open(wf, "w") as f:
        f.write(workflow)
    args = []
    for i, jobs in enumerate(runs):
        path = os.path.join(tmp, "run%d.json" % i)
        with open(path, "w") as f:
            json.dump({"total_count": len(jobs), "jobs": jobs}, f)
        args += ["--jobs-json", path]
    r = subprocess.run([sys.executable, "-I", TOOL, "--workflow", wf] + args + list(extra),
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return r.returncode, r.stdout


def test_workflow():
    with open(CI) as f:
        text = f.read()
    jobs = hr.workflow_jobs(text)
    ids = [j[0] for j in jobs]
    listed = [x[2:-1] for x in text[text.index("\njobs:\n"):].split("\n")
              if x.startswith("  ") and not x.startswith("   ") and x.endswith(":") and not x.lstrip().startswith("#")]
    check(len(jobs) > 20 and ids == listed, "ci.yml: %d jobs read, each key under jobs:" % len(jobs))
    check(all(limit for _, _, limit in jobs),
          "ci.yml: every job has a timeout-minutes (none: %s)" % [j for j, _, limit in jobs if not limit])
    by = dict((j, (name, limit)) for j, name, limit in jobs)
    check(by.get("signer-mutants-shard") == (
        "signer mutants (shard ${{ matrix.shard }} of ${{ strategy.job-total }})", 45)
          and by.get("signer-mutants") == ("signer mutants", 5),
          "ci.yml: the signer mutant shards' name and 45-minute limit, and their aggregate's")
    got = hr.workflow_jobs(WORKFLOW)
    check(got == [("build-shard", "build (OFF, shard ${{ matrix.shard }})", 50), ("build", "build (${{ matrix.build }})", 5),
                  ("mutants-shard", "mutants (shard ${{ matrix.shard }} of ${{ strategy.job-total }})", 45),
                  ("fuzz", "fuzz", 75)],
          "a made-up file: names (quoted, plain, or the job id) and the jobs' own limits, not a step's")
    try:
        hr.workflow_jobs("name: x\non: push\n")
        check(False, "a file with no jobs is refused")
    except ValueError:
        check(True, "a file with no jobs is refused")


def test_names():
    jobs = hr.workflow_jobs(WORKFLOW)

    def m(name):
        found = hr.match(name, jobs)
        return found[0] if found else None
    check(m("build (OFF, shard 1)") == "build-shard" and m("build (OFF, shard serial)") == "build-shard",
          "a shard's name is the shard job's, not the aggregate's")
    check(m("build (OFF)") == "build", "the aggregate's name is the aggregate's")
    check(m("mutants (shard 4 of 6)") == "mutants-shard" and m("mutants (shard 4 of 32)") == "mutants-shard",
          "a name with two expressions, at any shard count")
    check(m("nightly / mutants (shard 0 of 6)") == "mutants-shard" and m("ci / fuzz") == "fuzz",
          "a name behind \"caller / \" is matched by its last part")
    check(m("fuzz") == "fuzz" and m("fuzzy") is None and m("mutants") is None and m("other job") is None,
          "a job id as the name; an unknown name matches nothing")
    with open(CI) as f:
        real = hr.workflow_jobs(f.read())
    want = {"signer mutants (shard 5 of 6)": "signer-mutants-shard", "signer mutants": "signer-mutants",
            "node mutants (shard 31 of 32)": "node-mutants-shard", "node mutants": "node-mutants",
            "clang (plain, shard 2)": "clang-plain-shard", "clang (plain)": "clang",
            "build (ON, shard 3)": "build-on-shard", "libFuzzer, 60 s per target": "fuzz",
            "valgrind (shard 6 of 10)": "valgrind-shard", "valgrind": "valgrind",
            "clang MemorySanitizer (shard 3 of 5)": "msan-shard", "clang MemorySanitizer": "msan",
            "which checks?": "changes"}
    got = dict((k, (hr.match(k, real) or [None])[0]) for k in want)
    check(got == want, "ci.yml's own names: %s" % got)


def test_shapes():
    jobs = [job("fuzz", 10), job("build (OFF)", 1)]
    pages = json.dumps({"total_count": 2, "jobs": jobs[:1]}) + json.dumps({"total_count": 2, "jobs": jobs[1:]})
    lines = "\n".join(json.dumps(j) for j in jobs) + "\n"
    check(hr.parse_jobs(pages) == jobs and hr.parse_jobs(json.dumps(jobs)) == jobs and hr.parse_jobs(lines) == jobs
          and hr.parse_jobs("") == [], "the API's pages, a list and one job a line give the same jobs")
    check(abs(hr.minutes(job("fuzz", 37.5)) - 37.5) < 1e-9 and hr.minutes(job("fuzz", None, None, "in_progress")) is None
          and hr.minutes(job("fuzz", 0, "skipped")) is None and hr.minutes(job("fuzz", None, None, "queued", None)) is None,
          "a job's minutes; none for a skipped, queued or running job")


def test_table():
    with tempfile.TemporaryDirectory() as tmp:
        good = [job("build (OFF, shard 1)", 20), job("build (OFF, shard 2)", 25), job("build (OFF)", 0.2),
                job("mutants (shard 0 of 2)", 18), job("mutants (shard 1 of 2)", 22.5), job("fuzz", 37)]
        code, out = cli(tmp, [good])
        check(code == 0 and "PASS" in out and "FAIL" not in out and "WATCH" not in out
              and "4 workflow jobs ran in 1 run(s): 0 above 70 % of their limit, 0 more above 60 %" in out,
              "every job at or under 60 % passes, with no rows:\n" + out.strip())
        code, out = cli(tmp, [good], ["--all"])
        rows = [x for x in out.split("\n") if x.startswith("ok ")]
        check(code == 0 and [x.split()[1] for x in rows] == ["build-shard", "mutants-shard", "fuzz", "build"]
              and "limit  50  worst  25.0   50 %  build (OFF, shard 2), run0.json" in rows[0],
              "--all: every row, the largest share first, a job's worst shard shown")
        # 32 of 45 minutes is 71 %; 31.5 is exactly 70 %
        over = [job("mutants (shard 0 of 2)", 30), job("mutants (shard 1 of 2)", 32)]
        code, out = cli(tmp, [good, over])
        check(code == 1 and "FAIL  mutants-shard" in out and "worst  32.0   71 %  mutants (shard 1 of 2), run1.json" in out
              and "1 above 70 %" in out and "do not raise a limit" in out and "CI gating change" in out,
              "a job at 71 % of its limit fails, naming the shard and the run:\n" + out.strip())
        code, out = cli(tmp, [[job("mutants (shard 0 of 2)", 31.5)]])
        check(code == 0 and "WATCH mutants-shard" in out and " 70 %" in out and "0 above 70 %" in out
              and "1 more above 60 %" in out, "exactly 70 % is a WATCH row and passes")
        code, out = cli(tmp, [[job("fuzz", 45.5)], [job("fuzz", 45)]])
        check(code == 0 and "WATCH fuzz" in out and "worst  45.5   61 %" in out and "run0.json" in out,
              "above 60 % is printed as WATCH and passes; the worst run is named")
        code, out = cli(tmp, [[job("fuzz", 45)]])
        check(code == 0 and "WATCH" not in out, "exactly 60 % is not a WATCH row")
        code, out = cli(tmp, [good + [job("mutants (shard 1 of 2)", 45.2, "cancelled")]])
        check(code == 1 and "FAIL  mutants-shard" in out and "100 %" in out and "(cancelled)" in out,
              "a job cancelled at its limit counts, and is marked")
        waited = dict(job("fuzz", 105.8, "cancelled"), steps=[], runner_id=0)
        code, out = cli(tmp, [good + [waited]])
        check(code == 0 and "PASS" in out, "a job cancelled while it waited for a runner (no steps) is not judged")
        code, out = cli(tmp, [good + [dict(job("fuzz", 75.1, "cancelled"), steps=[{"name": "Test"}], runner_id=9)]])
        check(code == 1 and "FAIL  fuzz" in out, "a job cancelled at its limit with steps is judged")
        code, out = cli(tmp, [[dict(job("build (OFF, shard 3)", 45), steps=[{"name": "Test"}])]])
        check(code == 1 and "FAIL  build-shard" in out and " 90 %" in out, "45 of 50 minutes in a green run fails")
        idle = [job("fuzz", 70, "skipped"), job("fuzz", None, None, "in_progress"), job("fuzz", None, None, "queued", None)]
        code, out = cli(tmp, [good + idle])
        check(code == 0 and "PASS" in out, "skipped, queued and running jobs are not judged")
        code, out = cli(tmp, [good + [job("valgrind (shard 3 of 8)", 59), job("valgrind (shard 4 of 8)", 12)]])
        check(code == 0 and "not judged, no such job in wf.yml: valgrind (shard N of N): 2 jobs, the longest 59.0 minutes" in out,
              "a job that matches no workflow job is listed and not judged")
        code, out = cli(tmp, [good], workflow=WORKFLOW + "\n  nolimit:\n    name: no limit\n    runs-on: x\n")
        check(code == 1 and "FAIL  nolimit has no timeout-minutes" in out and "1 with no limit" in out,
              "a workflow job with no timeout-minutes fails")
        code, out = cli(tmp, [idle])
        check(code == 1 and "no job of wf.yml ran to an end" in out, "nothing that ran fails")
        code, out = cli(tmp, [good, over], ["--markdown", "--all"])
        check(code == 1 and "| job | limit (min) | worst (min) | share |" in out
              and "| `mutants-shard` | 45 | 32.0 | 71 % | mutants (shard 1 of 2), run1.json | FAIL |" in out
              and "| `fuzz` | 75 | 37.0 | 49 % | fuzz, run0.json | ok |" in out, "--markdown prints the table")
        r = subprocess.run([sys.executable, "-I", TOOL], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        check(r.returncode == 2, "no run and no file is a usage error")


def test_gh():
    with tempfile.TemporaryDirectory() as tmp:
        wf = os.path.join(tmp, "wf.yml")
        with open(wf, "w") as f:
            f.write(WORKFLOW)
        log = os.path.join(tmp, "args")
        with open(os.path.join(tmp, "pages.json"), "w") as f:
            f.write(json.dumps({"jobs": [job("fuzz", 61)]}) + json.dumps({"jobs": [job("build (OFF)", 1)]}))
        gh = os.path.join(tmp, "gh")
        with open(gh, "w") as f:
            f.write("#!/bin/sh\nprintf '%%s\\n' \"$*\" >> '%s'\ncat '%s'\n" % (log, os.path.join(tmp, "pages.json")))
        os.chmod(gh, os.stat(gh).st_mode | stat.S_IXUSR)
        env = dict(os.environ, PATH=tmp + os.pathsep + os.environ["PATH"])
        env.pop("GITHUB_REPOSITORY", None)
        r = subprocess.run([sys.executable, "-I", TOOL, "--workflow", wf, "--repo", "some/repo", "123"], env=env,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        with open(log) as f:
            args = f.read().strip()
        check(r.returncode == 1 and "FAIL  fuzz" in r.stdout and " 81 %  fuzz, run 123" in r.stdout
              and args == "api --paginate repos/some/repo/actions/runs/123/jobs?per_page=100",
              "a run id is read through gh api, every page (%s):\n%s" % (args, r.stdout.strip()))
        r = subprocess.run([sys.executable, "-I", TOOL, "--workflow", wf, "12;x"], env=env,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        check(r.returncode == 2 and "a run id is a number" in r.stdout, "a run id that is not a number is refused")


if __name__ == "__main__":
    test_workflow()
    test_names()
    test_shapes()
    test_table()
    test_gh()
    if failures:
        print("FAIL: %d checks failed" % len(failures))
        sys.exit(1)
    print("PASS")
