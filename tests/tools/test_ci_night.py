#!/usr/bin/env python3
"""Test for the nightly run of CI (tools/ci-night.py, .github/workflows/ci-nightly.yml; docs/notes/ci.md, "Nightly").

    python3 -I tests/tools/test_ci_night.py

On 2027-01-02 the nightly run checked a commit the merge queue had just checked, and held every machine while the last
job of a merge waited for one.

1. whole(): a merge run counts only if every job of ci.yml ran and passed there. Each job in turn failed, cancelled,
   skipped, unfinished or missing, and a list GitHub cut short, are each refused; "targeted build" alone may be skipped.
2. The command against a stand-in gh: a covered commit is not run again and the run is named; anything else runs, after
   waiting while a merge-queue run is open, until the limit; what cannot be read counts for running.
3. The workflows: ci.yml has no schedule of its own; ci-nightly.yml skips the checks only on a plain "false", gives the
   called ci.yml what ci-label.yml gives it and no more, and on a night with no checks builds every configuration whose
   compiler cache a night's ci.yml saves, on one machine.
4. What reads the night's run: the alarm and the job times do not call such a night passed, red or broken, and still see
   a red one.
Standard library only; nothing is built and GitHub is not called.
"""
import importlib.util
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "ci-night.py")
WF = os.path.join(ROOT, ".github", "workflows")
SHA, OTHER = "a" * 40, "b" * 40
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def read(*path):
    with open(os.path.join(*path), encoding="utf-8") as f:
        return f.read()


spec = importlib.util.spec_from_file_location("ci_night", TOOL)
cn = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cn)
CI = read(WF, "ci.yml")
LISTED = cn.headroom().workflow_jobs(CI)


# --- 1. did the merge run run everything? ------------------------------------------------
def run_of(changed=None, end=None, total=None):
    """A green merge run of ci.yml's jobs, two of each matrix; the job id CHANGED ends END instead (None: not listed)."""
    jobs, templates = [], [n for _, n, _ in LISTED]
    for job, name, _ in LISTED:
        values = (job,) if templates.count(name) > 1 else (1, 2)   # build (OFF) and build (ON) are two jobs of one name
        names = [re.sub(r"\$\{\{.*?\}\}", str(i), name) for i in values] if "${{" in name else [name]
        if job == "targeted":
            jobs.append([name, "skipped"])   # a skipped matrix is one job, under its name as written
        elif job == changed and end == "skipped":
            jobs.append([name, "skipped"])
        else:
            jobs += [[n, end if job == changed and i == 0 else "success"] for i, n in enumerate(names) if not (job == changed and end is None)]
    return [{"total": len(jobs) if total is None else total, "name": n, "conclusion": c} for n, c in jobs]


check(len(LISTED) >= 28 and cn.whole(run_of(), CI) is None, "a green merge run with every one of ci.yml's %d jobs counts" % len(LISTED))
for end in ("failure", "cancelled", "timed_out", "skipped", "neutral", None):
    got = [job for job, _, _ in LISTED if job != "targeted" and cn.whole(run_of(job, end), CI) is None]
    check(got == [], "one job %s, each job in turn: the run does not count (%s)" % (end or "missing", got))
check(cn.whole(run_of("targeted", "failure"), CI) is None, "the targeted build is skipped in every merge run: that is no gap")
check("GitHub listed" in (cn.whole(run_of(total=300), CI) or "") and cn.whole([], CI), "a list GitHub cut short, or an empty one, does not")
unfinished = run_of()
unfinished[0]["conclusion"] = None
check(cn.whole(unfinished, CI) is not None, "nor does a job with no end")
check(cn.MAY_SKIP == ("targeted",) and "github.event_name == 'pull_request' && needs.changes.outputs.mode == 'targeted'" in CI,
      "the one job that may be skipped runs in pull requests alone")

# --- 2. the command ------------------------------------------------------------------------
GH = '''#!%s
import json, os, sys
d = json.load(open(os.environ["FAKE"]))
p = next(x for x in sys.argv if x.startswith("repos/"))
kind = "jobs" if "/jobs" in p else "sha" if "head_sha=" in p else "open"
if kind == "sha" and ("head_sha=" + "a" * 40) not in p: sys.exit("asked about another commit")
if kind in d["down"]: sys.exit("down")
got = d[kind]
if kind == "open":
    n = os.environ["FAKE"] + ".n"
    i = int(open(n).read()) if os.path.exists(n) else 0
    open(n, "w").write(str(i + 1))
    got = got[min(i, len(got) - 1)]
    if got is None: sys.exit("down")
print("\\n".join(json.dumps(x) for x in got))
''' % sys.executable


def turn(sha=(), jobs=(), open_=((),), down=(), minutes=60):
    """(exit code, outputs, summary, log, how often the queue was looked up)."""
    with tempfile.TemporaryDirectory() as t:
        with open(os.path.join(t, "gh"), "w") as f:
            f.write(GH)
        os.chmod(os.path.join(t, "gh"), 0o755)
        fake = os.path.join(t, "fake")
        with open(fake, "w") as f:
            json.dump({"sha": sha, "jobs": jobs, "down": down, "open": [x if x is None else [{"id": i, "status": s} for i, s in x] for x in open_]}, f)
        env = dict(os.environ, PATH=t + os.pathsep + os.environ["PATH"], FAKE=fake, GZ_GH_PAUSE="0",
                   GITHUB_OUTPUT=os.path.join(t, "o"), GITHUB_STEP_SUMMARY=os.path.join(t, "s"))
        p = subprocess.run([sys.executable, "-I", TOOL, "--repo", "o/r", "--sha", SHA, "--minutes", str(minutes), "--poll", "0"],
                           capture_output=True, text=True, env=env, timeout=60)
        rd = lambda n: read(t, n) if os.path.exists(os.path.join(t, n)) else ""
        return p.returncode, dict(l.split("=", 1) for l in rd("o").splitlines()), rd("s"), p.stdout + p.stderr, int(rd("fake.n") or 0)


merged = lambda **more: [dict({"id": 5, "head_sha": SHA, "event": "merge_group", "status": "completed", "conclusion": "success"}, **more)]
BUSY = [(7, "in_progress")]
rc, o, s, log, n = turn(merged(), run_of(), [BUSY])
check(rc == 0 and o["run"] == "false" and o["merge_run"] == "5" and n == 0, "checked whole in its merge run: not run again, and no wait")
check("Not run again tonight" in s and "run 5" in s, "and the run says so and names the run that did: %s" % s.strip())
for what, sha, jobs, word in (("a merge run that left the signer mutants out", merged(), run_of("signer-mutants-shard", "skipped"), "signer mutants"),
                              ("one whose heavy tier was left out", merged(), run_of("valgrind", "skipped"), "valgrind"),
                              ("one that failed", merged(conclusion="failure"), run_of(), "ended failure"),
                              ("one still going", merged(status="in_progress", conclusion=None), run_of(), "no finished run"),
                              ("another commit's run", merged(head_sha=OTHER), run_of(), "no finished run"),
                              ("another event's run", merged(event="pull_request"), run_of(), "no finished run"),
                              ("no merge run", [], [], "no finished run")):
    rc, o, s, log, n = turn(sha, jobs)
    check(rc == 0 and o["run"] == "true" and word in o["why"] and o["why"] in s, "%s: every check runs, and the summary says why" % what)
for down in (["sha"], ["jobs"]):
    rc, o, s, log, n = turn(merged(), run_of(), down=down)
    check(rc == 0 and o["run"] == "true" and "could not be" in o["why"], "the %s lookup fails: every check runs" % down[0])
rc, o, s, log, n = turn(open_=[BUSY, [(7, "queued")], [(7, "completed"), (8, "pending")], [(7, "completed")]])
check(rc == 0 and o["run"] == "true" and n == 4 and log.count("waiting for") == 2 and "queue is empty" in s,
      "while the merge queue has a run waiting or running, it waits (told once for each queue); then the checks run")
rc, o, s, log, n = turn(open_=[BUSY], minutes=0)
check(rc == 0 and o["run"] == "true" and n == 1 and "the longest this run waits" in s and "::warning::" in log and "7" in log,
      "at its limit it runs beside the merge queue, and says so")
rc, o, s, log, n = turn(open_=[None])
check(rc == 0 and o["run"] == "true" and n == 30 and "::warning::" in log, "ten lookups in a row that fail: it runs")
check(turn(open_=[None, None, None, BUSY, []])[1]["run"] == "true", "one that fails is no empty queue")

# --- 3. the workflows ------------------------------------------------------------------------
night, label = read(WF, "ci-nightly.yml"), read(WF, "ci-label.yml")
on = lambda text: set(re.findall(r"^  ([a-z_]+):", re.search(r"^on:\n((?:(?:  .*)?\n)+?)(?=\S)", text, re.M).group(1), re.M))
check("schedule" not in on(CI) and "workflow_call" in on(CI), "ci.yml has no schedule of its own, which would run beside a merge unasked")
check(on(night) == {"schedule"} and night.count("- cron:") == 1, "ci-nightly.yml starts once a night and in no other way")
body = {re.match(r"  ([\w-]+):", b).group(1): b for b in re.split(r"(?m)^(?=  [a-z][\w-]*:\n)", night[night.index("\njobs:\n") + 7:]) if b.strip()}
check(set(body) == {"turn", "checks", "caches"}, "its jobs: %s" % sorted(body))
t, c, k = body["turn"], body["checks"], body["caches"]
check("    name: nightly turn\n" in t and "      run: ${{ steps.turn.outputs.run }}\n" in t and "        id: turn\n" in t
      and 'tools/ci-night.py --repo "$GITHUB_REPOSITORY" --sha "$GITHUB_SHA"\n' in t, "the turn is asked about the commit this run is of")
limit = int(re.search(r"^    timeout-minutes: (\d+)", t, re.M).group(1))
wait = float(re.search(r'"--minutes", type=float, default=(\d+)', read(TOOL)).group(1))
check(wait + 20 <= limit <= 360, "its longest wait, %d minutes, ends before the job's limit, %d, which would fail the night" % (wait, limit))
check("    needs: turn\n" in c and "    if: ${{ !cancelled() && needs.turn.outputs.run != 'false' }}\n" in c and "    uses: ./.github/workflows/ci.yml\n" in c,
      "the checks are ci.yml whole, skipped on a plain 'false' only: a turn that failed or said nothing runs them")
perms = lambda b: re.findall(r"^      ([a-z-]+: \w+)$", re.search(r"^    permissions:\n((?:      .*\n)+)", b, re.M).group(1), re.M)
check(perms(c) == perms(label[label.index("\n  label:\n"):label.index("\n  growth:\n")]) and not any("write" in p for b in (t, c) for p in perms(b)),
      "they get what ci-label.yml gives ci.yml, and nothing here can write: %s" % perms(c))
saved = set()
for b in re.split(r"(?m)^(?=  [a-z][\w-]*:\n)", CI):
    for w in re.findall(r"uses: \./\.github/actions/gz-build\n        with:\n((?:          .*\n)+)", b):
        if 'save-cache: "false"' not in w:
            saved.add(re.search(r"config: (\S+)", w).group(1))
built = set(re.search(r"^        config: \[(.*)\]$", k, re.M).group(1).split(", "))
check(built == saved and len(saved) == 9, "on a night with no checks, each configuration whose cache a night saves is built for it: %s" % sorted(built ^ saved or built))
check("needs.turn.outputs.run == 'false'" in k and "      max-parallel: 1 " in k, "only then, and on one machine")
check('[ "$EVENT" = schedule ]; then save=true' in read(ROOT, ".github", "actions", "gz-build", "action.yml"), "and gz-build saves for that event")
alarm = read(WF, "nightly-alarm.yml")
name = re.search(r"^name: (.*)$", night, re.M).group(1)
check("workflows: [CI, %s]\n" % name in alarm, "the alarm follows the workflow by its name, %s" % name)

# --- 4. who reads the night's run ---------------------------------------------------------------
hr = os.path.join(ROOT, "tools", "ci-job-headroom.py")


def job(n, end, minutes=10):
    return {"name": n, "status": "completed", "conclusion": end, "started_at": "2027-01-03T10:00:00Z",
            "completed_at": "2027-01-03T10:%02d:00Z" % minutes}


def times(jobs):
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "j.json"), "w") as f:
            json.dump(jobs, f)
        p = subprocess.run([sys.executable, "-I", hr, "--jobs-json", os.path.join(d, "j.json")], capture_output=True, text=True)
        return p.returncode, p.stdout


STOOD_DOWN = [job("nightly turn", "success", 1), job("checks", "skipped", 0), job("compiler caches (gcc-off)", "success")]
rc, out = times(STOOD_DOWN)
check(rc == 0 and "did not run again" in out, "job times: a night that stood down has nothing to judge")
check(times(STOOD_DOWN[1:])[0] == 1 and times([job("nightly turn", "failure"), job("checks", "skipped")])[0] == 1
      and times([])[0] == 1, "but a run with no job of ci.yml for any other reason still fails")
rc, out = times([job("nightly turn", "success"), job("checks / build (OFF, shard 1)", "success", 45)])
check(rc == 1 and "FAIL  build-off-shard" in out, "and on a night that ran, a job near its limit is seen under its name there")

spec = importlib.util.spec_from_file_location("nightly_alarm", os.path.join(ROOT, "tools", "nightly-alarm.py"))
na = importlib.util.module_from_spec(spec)
spec.loader.exec_module(na)


def alarm_of(jobs, conclusion):
    na.run_jobs = lambda repo, run: {j["name"]: (j["conclusion"], "u") for j in jobs}
    na.earlier_runs = lambda *a: []
    rep = na.build_report("o/r", 9, 1, conclusion, "u", "2027-01-03T10:00:00Z", 14)
    return rep["red"], na.render(rep)


red, text = alarm_of(STOOD_DOWN, "success")
check(not red and "did not run the checks again" in text and "passed.\n" not in text.replace("each passed.", ""), "the alarm: not red, and not called passed: %s" % text.strip())
red, text = alarm_of([job("nightly turn", "success"), job("checks / handbook up to date", "failure")], "failure")
check(red and "checks / handbook up to date" in text, "a night that ran and failed is red as before")
red, text = alarm_of([job("nightly turn", "success"), job("checks / handbook up to date", "success")], "success")
check(not red and text.endswith("passed.\n"), "one that ran and passed has passed")
red, _ = alarm_of([job("nightly turn", "success"), job("checks", "skipped"), job("compiler caches (msan)", "failure")], "failure")
check(red, "a cache build that fails is red too")

print("%d failed" % len(failures) if failures else "PASS: the nightly run of CI")
sys.exit(1 if failures else 0)
