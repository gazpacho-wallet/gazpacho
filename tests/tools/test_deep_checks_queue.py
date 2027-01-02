#!/usr/bin/env python3
"""Test that no deep-checks run holds a runner while it waits, and that no
night is lost in silence (.github/workflows/deep-checks.yml and
deep-checks-smoke.yml, tools/deep-checks.py tonight; docs/notes/ci.md, "The
queue").

    python3 -I tests/tools/test_deep_checks_queue.py

Until 2027-01-02 a waiting run looked for its turn from a step of its plan, on
a runner, for up to 4 h 30 min, and the nightly run for up to an hour.

1. The line is GitHub's: nightly and dispatched runs share one group with
   "queue: max", which cancels nothing and holds up to 100 waiting runs, none
   of which has a job yet. The plan waits for nothing: no sleep, no loop, 30
   minutes at most. The same look at the workflow as it was finds each old wait.
2. A pull request's smoke set: its own file, its own group, cancelled by the
   next push; called from there, deep-checks.yml stands in neither line.
3. The command against a stand-in gh: put off while merge-queue runs wait,
   without waiting; not at the night's last time, nor after a night that ran
   nothing, nor when started again by hand; nothing twice in a night; what
   cannot be read never stops a run.
4. A night that ran nothing is carried: the next one takes the turn that was
   due, and its summary names the night and why.
5. A put-off run skips every job: each asks the plan for a plain yes.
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
TOOL = os.path.join(ROOT, "tools", "deep-checks.py")
WF = os.path.join(ROOT, ".github", "workflows")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


spec = importlib.util.spec_from_file_location("deep_checks_q", TOOL)
dc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dc)
wf, smoke = read(os.path.join(WF, "deep-checks.yml")), read(os.path.join(WF, "deep-checks-smoke.yml"))


# --- 1. the line ------------------------------------------------------------------------
def bare(text):
    return re.sub(r"(?m)^\s*#.*\n|\s+#.*$", "", text)


def plan_of(text):
    return re.search(r"(?m)^  plan:\n(?:    .*\n|\s*\n)+", bare(text)).group(0)


def holds_a_runner(text):
    """How the plan of the workflow TEXT could hold its runner while it waits."""
    plan, out = plan_of(text), []
    out += ["sleeps"] if re.search(r"\bsleep\b", plan) else []
    out += ["loops"] if re.search(r"\b(?:while|until)\b|for \w+ in \$\(seq", plan) else []
    out += ["runs the queue"] if re.search(r"deep-checks\.py queue\b", plan) else []
    limit = re.search(r"(?m)^    timeout-minutes: (\d+)$", plan)
    out += ["may take %s minutes" % (limit and limit.group(1))] if not limit or int(limit.group(1)) > 30 else []
    return out


def line_of(text):
    """(the group expression, its settings) of the workflow TEXT's own concurrency."""
    block = re.search(r"(?m)^concurrency:\n((?:  .*\n)+)", bare(text)).group(1)
    keys = dict(re.findall(r"(?m)^  ([a-z-]+): (.*)$", block))
    return keys.pop("group"), keys


check(holds_a_runner(wf) == [], "the plan waits for nothing: %s" % holds_a_runner(wf))
at = "      - name: Tonight's turn"
for what, old in (("the queue step", "      - run: python3 -I ci/tools/deep-checks.py queue --repo r --run-id 1 --event e\n"),
                  ("the merge-queue loop", "      - run: |\n          for i in $(seq 1 30); do\n            sleep 120\n          done\n")):
    check(wf.count(at) == 1 and holds_a_runner(wf.replace(at, old + at)) != [], "%s as it was until 2027-01-02: seen" % what)
check(holds_a_runner(wf.replace("timeout-minutes: 30 ", "timeout-minutes: 355 ")) == ["may take 355 minutes"], "and so is its limit")
check("queue" not in re.findall(r'"([a-z-]+)": cmd_', read(TOOL)), "the helper has no command that waits for the line")
GROUP = "${{ github.event_name == 'pull_request' && format('deep-checks-called-{0}', github.run_id) || 'deep-checks-line' }}"
group, how = line_of(wf)
check(group == GROUP, "nightly and dispatched runs are in one group, a called run in one of its own: %s" % group)
check(how == {"queue": "max", "cancel-in-progress": "false"}, "GitHub keeps every waiting run and cancels none: %s" % how)
check(set(re.findall(r"(?m)^  ([a-z_]+):", re.search(r"(?m)^on:\n((?:  .*\n|\n)+)", bare(wf)).group(1)))
      == {"workflow_dispatch", "schedule", "workflow_call"}, "started by hand, at night, or called")

# --- 2. the smoke set --------------------------------------------------------------------
group, how = line_of(smoke)
check(group == "deep-checks-smoke-${{ github.event.pull_request.number }}" and how == {"cancel-in-progress": "true"},
      "a pull request's smoke set has its number's group, and a newer push cancels it")
body = bare(smoke)
check(re.findall(r"(?m)^  ([a-z_]+):$", re.search(r"(?m)^on:\n((?:  .*\n|\n)+)", body).group(1)) == ["pull_request"], "on pull requests only")
check("    uses: ./.github/workflows/deep-checks.yml\n" in body and "    if: github.event.pull_request.draft != true\n" in body,
      "it runs deep-checks.yml itself, and nothing on a draft")
for path in (".github/workflows/deep-checks.yml", ".github/workflows/deep-checks-smoke.yml", ".github/actions/ci-sources/**",
             "tools/deep-checks.py", "tools/mutant_lists.py"):
    check("      - %s\n" % path in body, "a change to %s runs it" % path)
callers = [f for f in sorted(os.listdir(WF)) if "uses: ./.github/workflows/deep-checks.yml" in read(os.path.join(WF, f))]
check(callers == ["deep-checks-smoke.yml"], "nothing else calls deep-checks.yml: %s" % callers)
check('sub("^smoke / "; "")' in wf, "the summary reads the called jobs by their own names")
asked = set(re.findall(r"(?m)^      ([a-z-]+: (?:read|write))$", re.sub(r"(?m)^ {7,}.*\n", "", bare(wf))))
check(asked <= set(re.findall(r"(?m)^      ([a-z-]+: read)$", body)), "the call grants what its jobs ask for: %s" % sorted(asked))

# --- 3. does tonight's run go? ------------------------------------------------------------
GH = '''#!%s -I
import json, os, sys
d = json.load(open(os.environ["FAKE"]))
a = sys.argv[1:]
open(os.environ["FAKE"] + ".calls", "a").write(" ".join(a) + "\\n")
if a[0] != "api": sys.exit("no artifact matches any of the names or patterns provided")
url = next(x for x in a if x.startswith("repos/"))
if any(b in url for b in d["down"]): sys.exit("HTTP 502")
for key, lines in d["api"].items():
    if key in url:
        print("\\n".join(json.dumps(l) for l in lines)); sys.exit(0)
sys.exit("no answer for " + url)
''' % sys.executable
FIRST, LAST = "17 5 * * *", "17 6 * * *"


def run(i, created, status="completed", **more):
    return dict({"id": i, "created_at": created, "run_started_at": created, "run_attempt": 1, "status": status}, **more)


def jobs(*ran, plan="success", at="2027-01-01T06:00:00Z"):
    """A run's jobs: the plan, and RAN; the rest skipped, as GitHub lists them."""
    made = lambda n, end: dict(name=n, conclusion=end, failed=[], created_at=at, started_at=at, completed_at=at)
    return [made("plan", plan)] + [made(n, "success") for n in ran] + [made(n, "skipped") for n in ("fuzz (build)", "regtest (x)", "summary")]


RAN = jobs("sanitizers (gcc 0)")


def command(runs, listed, waiting=0, cron=FIRST, down=(), then=False):
    """`tonight` of run 9: (exit code, go, carried, output, what it asked gh); THEN: nightly.json after it."""
    api = {"runs?event=merge_group&status=queued": [{"id": 500 + i} for i in range(waiting)], "deep-checks.yml/runs": runs,
           "commits/main": [{"sha": "a" * 40}], "ci.yml/runs": [], "ci-nightly.yml/runs": []}
    api.update({"runs/%d/jobs" % i: j for i, j in listed.items()})
    api["runs/9"] = [r for r in runs if r["id"] == 9]
    with tempfile.TemporaryDirectory() as t:
        gh, fake, out = os.path.join(t, "gh"), os.path.join(t, "fake.json"), os.path.join(t, "out")
        with open(gh, "w") as f:
            f.write(GH)
        os.chmod(gh, 0o755)
        with open(fake, "w") as f:
            json.dump({"api": api, "down": list(down)}, f)
        env = dict(os.environ, PATH=t + os.pathsep + os.environ["PATH"], FAKE=fake, GZ_GH_PAUSE="0", GITHUB_OUTPUT=os.path.join(t, "o"),
                   GITHUB_STEP_SUMMARY=os.path.join(t, "s"))
        base = [sys.executable, "-I", TOOL]
        ids = ["--repo", "o/r", "--run-id", "9", "--out", out]
        p = subprocess.run(base + ["tonight"] + ids + ["--cron", cron, "--last-cron", LAST], env=env, capture_output=True, text=True, timeout=60)
        go = dict(l.split("=", 1) for l in read(env["GITHUB_OUTPUT"]).splitlines()).get("go")
        got = (p.returncode, go, json.loads(read(os.path.join(out, "carried.json"))), p.stdout + p.stderr, read(fake + ".calls"))
        if then:
            subprocess.run(base + ["nightly"] + ids, env=env, capture_output=True, text=True, timeout=60, check=True)
            return got + (json.loads(read(os.path.join(out, "nightly.json"))),)
        return got


me = run(9, "2027-01-02T05:20:00Z", "in_progress")
before = run(8, "2027-01-01T05:20:00Z")
night = dc.night_of(me["created_at"])
rc, go, carried, out, _ = command([me, before], {8: RAN})
check((rc, go, carried) == (0, "yes", []), "no merge-queue run waits: it goes")
rc, go, carried, out, calls = command([me, before], {8: RAN}, waiting=3)
check((rc, go) == (0, "no") and "3 merge-queue runs wait" in out and LAST in out and "::warning" in out,
      "three merge-queue runs wait: put off, and it says so and until when")
check(calls.count("status=queued") == 1, "it looked once and ended: no runner held")
check(command([me, before], {8: RAN}, waiting=3, cron=LAST)[1] == "yes", "the night's last time goes whatever the queue holds")
put_off = run(7, "2027-01-02T05:18:00Z")
rc, go, carried, out, _ = command([me, put_off, before], {8: RAN, 7: jobs()}, waiting=3, cron=LAST)
check((go, carried) == ("yes", []), "after the first one was put off it goes, and no night was lost")
for cron in (FIRST, LAST):
    rc, go, _, out, _ = command([me, put_off, before], {8: RAN, 7: RAN}, cron=cron)
    check(go == "no" and "run 7 already ran" in out, "nothing runs twice in a night (%s)" % cron)
later = run(10, "2027-01-02T06:30:00Z", "pending")
check(command([later, me, before], {8: RAN, 10: []})[1] == "yes", "a run that waits in the line behind it has not run")
again = dict(me, run_attempt=2)
check(command([again, put_off, before], {8: RAN, 7: RAN}, waiting=3)[1] == "yes", "one started again by hand goes")
old = run(3, "2026-12-20T05:20:00Z", run_started_at="2027-01-02T05:19:00Z", run_attempt=2)
rc, go, _, _, _ = command([me, before, old], {8: RAN, 3: jobs("msan (0)", at="2026-12-20T05:30:00Z")})
check(go == "yes", "an old night whose failed jobs are run again today is not tonight's run")
for what, down in (("the nightly runs", ["deep-checks.yml/runs"]), ("the merge queue", ["status=queued"]), ("the other run's jobs", ["runs/7/jobs"])):
    theirs = what == "the other run's jobs"
    rc, go, _, out, _ = command([me, put_off, before], {8: RAN, 7: RAN if theirs else jobs()}, waiting=0 if theirs else 3, down=down)
    check((rc, go) == (0, "yes"), "%s cannot be read: it goes" % what)
check(command([before], {8: RAN}, waiting=3)[1] == "yes", "a list without this run itself: it goes")

# --- 4. carried ------------------------------------------------------------------------------
lost = [run(8, "2027-01-01T05:20:00Z"), run(6, "2026-12-31T05:20:00Z"), run(5, "2026-12-30T05:20:00Z")]
listed = {8: jobs(), 6: jobs(plan="failure"), 5: RAN}
rc, go, carried, out, _, turn = command([me] + lost, listed, waiting=3, then=True)
check(go == "yes" and "2 nights before this one ran nothing" in out, "nights that ran nothing: this one does not stand back again")
check([c["night"] for c in carried] == [night - 1, night - 2] and "put off" in carried[0]["why"] and "ended failure" in carried[1]["why"],
      "each is named, with why: %s" % carried)
rc, go, gone, _, _ = command([me, run(5, "2026-12-30T05:20:00Z")], {5: RAN})
check([c["why"] for c in gone] == ["GitHub started no run"] * 2, "a night GitHub never started is carried too: %s" % gone)
check(command([me], {})[2] == [], "before the first run on record no night was lost")
rc, go, both, _, _ = command([me, run(8, "2027-01-01T05:20:00Z"), run(7, "2027-01-01T06:20:00Z")], {8: jobs(), 7: RAN})
check(both == [], "a night whose second run ran is not lost")
check(turn["carried"] == carried, "the turn keeps them")
quiet = command([me, run(5, "2026-12-30T05:20:00Z")], {5: RAN}, then=True)[5]
check(turn["picked"] == quiet["picked"] and not any("run 8" in p or "run 6" in p for p in turn["problems"]),
      "and takes the turn those nights would have taken: they count for none")


def summary(turn):
    with tempfile.TemporaryDirectory() as t:
        os.makedirs(os.path.join(t, "r", "deep-nightly"))
        with open(os.path.join(t, "r", "deep-nightly", "nightly.json"), "w") as f:
            json.dump(turn, f)
        p = subprocess.run([sys.executable, "-I", TOOL, "summary", os.path.join(t, "r"), os.path.join(t, "o"), "--event", "schedule"],
                           capture_output=True, text=True, env={k: v for k, v in os.environ.items() if k != "GITHUB_STEP_SUMMARY"})
        return p.stdout, read(os.path.join(t, "o", "summary.md"))


out, md = summary(turn)
check("**CARRIED: 2 nights before this one ran nothing.**" in md and "- the night of 2027-01-01: run 8 was put off" in md
      and "- the night of 2026-12-31: run 6 has a plan that ended failure" in md and "- carried to tonight: %s" % turn["picked"][0] in md
      and "::warning title=2 nights ran no deep check::" in out, "the summary shows the nights, why, and what was carried")
check("CARRIED" not in summary(dict(turn, carried=[]))[1], "and says nothing when none was lost")

# --- 5. a run that does not go ------------------------------------------------------------------
parts = re.split(r"(?m)^(?=  [a-z][\w-]*:\n)", bare(wf)[bare(wf).index("\njobs:\n"):])[1:]
NO = "needs.plan.outputs.go != 'no'"
for b in parts:
    jid, cond = re.match(r"  ([\w-]+):", b).group(1), (re.search(r"(?m)^    if: (.*)$", b) or [None, ""])[1]
    if jid != "plan":
        check(NO in cond or re.search(r"needs\.plan\.outputs\.run_\w+ == 'true'|needs\.plan\.outputs\.mutation_count != ''|needs\.fuzz-build\.result == 'success'",
                                      cond) is not None, "%s does not run without the plan's yes" % jid)
steps = re.split(r"(?m)^(?=      - )", plan_of(wf))
i = next(n for n, s in enumerate(steps) if "id: tonight" in s)
check(len(steps) > i + 8 and all("steps.tonight.outputs.go != 'no'" in s or "steps.sources.outcome == 'success'" in s for s in steps[i + 1:]),
      "a plan that says no does nothing more")
crons = re.findall(r'(?m)^    - cron: "(.*?)"', wf)
check(crons == [FIRST, LAST] and 'LAST_CRON: "%s"' % crons[-1] in wf, "the plan knows the night's last time: %s" % crons)

if failures:
    print("%d FAILED" % len(failures))
    sys.exit(1)
print("all passed")
