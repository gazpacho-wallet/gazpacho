#!/usr/bin/env python3
"""Test that the deep checks' summary job says what really happened
(tools/deep-checks.py summary, .github/workflows/deep-checks.yml).

    python3 -I tests/tools/test_deep_checks_summary.py

On 2026-12-27 all 16 "mutation (signing N)" jobs of the nightly run failed
and its summary job passed (D-380-13).

1. Recorded runs (tests/tools/data/deep-runs/RUN.json: the summary job's own
   needs context, less the plan's shard matrix, and the run's jobs with their
   failed steps, as GitHub gave them): every one with a real failure fails the
   summary, which names each red job, tells apart the jobs the deadline kept
   from running, and lists the suites that were not due; the green one of
   2026-12-23 passes. They are older than the nightly turn, so each is given
   the turn it would have had (nightly.json), every suite finished the night
   before. The nights of 2026-12-30, 12-31 and 2027-01-01 have their results
   too: the jobs the deadline kept from running or cut short end the night red
   under their own heading, apart from the one that failed, whether GitHub shows
   a failed job as failed or (continue-on-error) as green.
2. Made from those: a due job that failed, was cancelled, timed out or was
   skipped fails the summary; so do a failed plan, a missing plan output and a
   jobs list that could not be read; a job not due does not.
3. The workflow: the summary waits for every other job, and SUMMARY_JOBS names
   each as the workflow does.
The nightly run's turn has a test of its own: test_deep_checks_nightly.py.
Standard library only; nothing is built and GitHub is not called.
"""
import copy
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
RUNS = os.path.join(HERE, "data", "deep-runs")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("deep_checks_s", TOOL)
dc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dc)


def recorded(run):
    with open(os.path.join(RUNS, "%d.json" % run)) as f:
        d = json.load(f)
    d["jobs"], more = dc.regtest_split(d["jobs"], d.get("results"))   # one job until 2027-01-02: read as today's two
    return dict(d, results=more) if more else d


REGTEST = dc.SUITES["regtest"][2]["regtest"]


def turn_of(d):
    """The nightly.json run D would have had: what its jobs are, all of it finished the night before."""
    picked = []
    for u in dc.units():
        tool, _, shard = u.partition(" ")
        names = [j["name"] for j in d["jobs"] if j.get("conclusion") != "skipped"]
        if ("mutation (%s %s)" % (tool, shard.split("/")[0]) in names) if shard else \
                any(dc.job_id(n) in dc.SUITES[u][2] for n in names):
            picked.append(u)
    before = {"night": 19999, "run": 1, "ok": True, "minutes": 1}
    last = {u: dict(before) for u in dc.units()}
    for suite, (_, _, jids) in dc.SUITES.items():   # each of its jobs, the msan shards too if none was listed
        names = {j["name"] for j in d["jobs"] if dc.job_id(j["name"]) in jids and "$" not in j["name"]} or {suite}
        last[suite].update(listed=True, parts={n: dict(before) for n in names})
    return {"night": 20000, "sha": "0" * 40, "picked": picked, "units": dc.units(), "covered": {}, "problems": [], "last": last}


def artifact_of(name):
    """The artifact the job NAME uploads its result.json in, or None."""
    jid = dc.job_id(name)
    if jid in dc.NO_RESULT or jid is None:
        return None
    return {"valgrind-ctime": "deep-valgrind-ctime", "regtest": "deep-regtest-%s/tests" % name[9:10], "onion-diff": "deep-onion-diff"}.get(
        jid, "deep-%s-%s" % (jid, name[name.find("(") + 1:-1].replace(" ", "-")))


def summary(d, jobs=True, results=(), turn=None):
    """The summary's exit code, standard output and summary.md on the run D, with RESULTS or D's own; a green job of a
    nightly run that has neither gets a result that is ok."""
    results = [dict(r, artifact=r.get("artifact") or artifact_of("mutation (%s %d)" % (r["tool"], r["shard"]))) for r in results or d.get("results", [])]
    if d["event"] == "schedule" and not d.get("results"):
        have = {r["artifact"] for r in results}
        results += [dict(artifact=a, name=j["name"], kind="run", status="ok") for j in d["jobs"] if j["conclusion"] == "success"
                    for a in [artifact_of(j["name"])] if a and a not in have]
    with tempfile.TemporaryDirectory() as t:
        res, out = os.path.join(t, "results"), os.path.join(t, "out")
        os.mkdir(res)
        for r in results:
            os.makedirs(os.path.join(res, r["artifact"]))
            with open(os.path.join(res, r["artifact"], "result.json"), "w") as f:
                json.dump(r, f)
        if d["event"] == "schedule":
            os.mkdir(os.path.join(res, "deep-nightly"))
            with open(os.path.join(res, "deep-nightly", "nightly.json"), "w") as f:
                json.dump(turn or turn_of(d), f)
        with open(os.path.join(t, "needs.json"), "w") as f:
            json.dump(d["needs"], f)
        with open(os.path.join(t, "jobs.jsonl"), "w") as f:
            f.write("".join(json.dumps(j) + "\n" for j in d["jobs"]) if jobs else "")
        env = {k: v for k, v in os.environ.items() if k != "GITHUB_STEP_SUMMARY"}
        p = subprocess.run([sys.executable, "-I", TOOL, "summary", res, out, "--needs", os.path.join(t, "needs.json"),
                            "--jobs", os.path.join(t, "jobs.jsonl"), "--event", d["event"]],
                           capture_output=True, text=True, env=env)
        with open(os.path.join(out, "summary.md")) as f:
            return p.returncode, p.stdout, f.read()


def red_of(md):
    """{name: why} of summary.md's red list."""
    m = re.search(r"\*\*RED: (\d+) jobs.*?\n\n((?:- .*\n)+)", md)
    if not m:
        return {}
    got = dict(l[2:].split(": ", 1) for l in m.group(2).splitlines())
    check(len(got) == int(m.group(1)), "the red count is the list's length (%d)" % len(got))
    return got


def not_run_of(md):
    """{name: why} of summary.md's list of jobs the night had no time for."""
    m = re.search(r"\*\*NOT RUN: (\d+) jobs.*?\n\n((?:- .*\n)+)", md)
    got = dict(l[2:].split(": ", 1) for l in m.group(2).splitlines()) if m else {}
    check(not m or len(got) == int(m.group(1)), "the not-run count is the list's length (%d)" % len(got))
    return got


# --- 1. recorded runs ----------------------------------------------------------------
sig = recorded(52104295757)
rc, out, md = summary(sig, results=[dict(kind="mutation", tool="signing", shard=14, status="survivors", survivors=24,
                                         mutants=174, name="signing 15/16"),
                                    dict(kind="mutation", tool="signing", shard=0, status="timeout", survivors=0,
                                         mutants=175, name="signing 1/16")])
red = red_of(md)
check(rc == 1, "2026-12-27: the summary fails (exit %d)" % rc)
late = not_run_of(md)
check(set(red) == {"mutation (signing %d)" % i for i in (0, 1, *range(10, 16))} and not set(red) & set(late),
      "2026-12-27: it names the 8 signing jobs that failed as red, only them: %s" % sorted(red))
check(set(late) == {"mutation (signing %d)" % i for i in range(2, 10)}
      and all(w.startswith("did not start: the nightly deadline") for w in late.values()),
      "2026-12-27: shards 2 to 9 did not start (the deadline): not run, apart from the red ones")
check(red.get("mutation (signing 14)") == "failed: 24 of 174 mutants survived", "2026-12-27: shard 14's survivors are told")
check("time budget ran out" in red.get("mutation (signing 0)", ""), "2026-12-27: shard 0's time ran out")
check("::error title=8 due jobs did not succeed::" in out, "2026-12-27: an error annotation")
check("Not due tonight: " in md and "regtest" in md.split("Not due tonight: ")[1].split("\n")[0],
      "2026-12-27: regtest is listed as not due tonight")

rc, out, md = summary(recorded(51942943341))
red = red_of(md)
late = not_run_of(md)
check(rc == 1 and set(red) == {"valgrind (5)", *REGTEST},
      "2026-12-26: valgrind 5 and regtest failed: %s" % sorted(red))
check(set(late) == {"msan (OpenSSL)", "msan"} and late["msan"] == "did not start: openssl-msan did not run",
      "2026-12-26: OpenSSL did not start and the msan shards behind it did not: not run")
check("Not due tonight: mutation." in md, "2026-12-26: only mutation was not due")

rc, out, md = summary(recorded(51784012129))
n = sum(1 for j in recorded(51784012129)["jobs"] if any(f.startswith(dc.DEADLINE_STEP) for f in j["failed"]))
check(rc == 1 and len(red_of(md)) + len(not_run_of(md)) == 49 and len(not_run_of(md)) == n > 0,
      "2026-12-25: all 49 mutation jobs named, %d red and %d not run" % (len(red_of(md)), len(not_run_of(md))))

rc, out, md = summary(recorded(52176292154))
check(rc == 1 and set(red_of(md)) == set(REGTEST) and "Not due in this run: " in md,
      "a dispatch of regtest alone: its failure is named, the rest not due in this run")

# The three nights rev469a replayed: each was green with jobs not run.
for run, day, failed, waited in (
        (52754206869, "2026-12-30", set(), {"valgrind (4)", "valgrind (5)", "msan (OpenSSL)", "msan"}),
        (52970889969, "2026-12-31", {"mutation (tree 0)"}, 55),
        (53146922451, "2027-01-01", set(), {"valgrind (%d)" % i for i in (0, 2, 3, 4, 5)} | {"msan (OpenSSL)", "msan"})):
    for shown in ("failed", "green"):
        d = recorded(run)
        for r in d["results"]:   # none of these recorded yet that the deadline stopped it; each ended at it
            if r["status"] == "timeout":
                r.update(cut=True, found=False)
        if shown == "green":
            for j in d["jobs"]:
                j["conclusion"] = "success" if j["conclusion"] == "failure" else j["conclusion"]
            for v in d["needs"].values():
                v["result"] = "success" if v["result"] == "failure" else v["result"]
        rc, out, md = summary(d)
        red, late = set(red_of(md)), set(not_run_of(md))
        check(rc == 1 and "STALE" not in md and red == failed and (len(late) == waited if isinstance(waited, int) else late == waited),
              "%s, failed jobs shown %s: exit %d, red %s, %d not run" % (day, shown, rc, sorted(red) or "none", len(late)))
        check("::error title=%d jobs not run (no check of these failed)::" % len(late) in out, "%s: and an annotation that says no check of those failed" % day)

good = recorded(51331571948)
rc, out, md = summary(good)
check(rc == 0 and not red_of(md) and "::error" not in out, "2026-12-23: the green run passes (exit %d)" % rc)
check("Not due tonight: mutation." in md, "2026-12-23: mutation was not due")


# --- 2. made from them ----------------------------------------------------------------
def with_job(name, jid, end, result, failed=()):
    d = copy.deepcopy(good)
    d["jobs"] = [j for j in d["jobs"] if j["name"] != name and not (jid == "regtest" and j["name"] in REGTEST)] + [dict(name=name, conclusion=end, failed=list(failed))]
    d["needs"][jid] = {"result": result, "outputs": {}}
    return d


for end, result, why in (("failure", "failure", "failed: Build"), ("cancelled", "cancelled", "cancelled"),
                         ("timed_out", "failure", "timed out"), (None, "failure", "did not finish"),
                         ("startup_failure", "failure", "startup_failure")):
    rc, _, md = summary(with_job("valgrind (3)", "valgrind", end, result, ["Build"] if end == "failure" else []))
    check(rc == 1 and red_of(md) == {"valgrind (3)": why}, "a due job that ended %s: red, %r" % (end, why))
rc, _, md = summary(with_job("diag overhead (DG-T6b, report)", "diag-overhead", "failure", "success", ["Build"]))
check(rc == 1 and red_of(md) == {"diag overhead (DG-T6b, report)": "failed: Build"},
      "a report job that broke is named, though continue-on-error shows it green to its dependents")
rc, _, md = summary(with_job("regtest (x)", "regtest", "skipped", "skipped"))
check(rc == 1 and "did not start" in red_of(md).get("regtest", ""), "a due job that GitHub skipped: red")
d = with_job("regtest (x)", "regtest", "skipped", "skipped")
d["needs"]["plan"]["outputs"].pop("run_regtest")
check(summary(d)[0] == 1, "a plan output that is missing counts as due")
d["needs"]["plan"]["outputs"]["run_regtest"] = "false"
check(summary(d)[0] == 0, "the same job, not due: not red")
rc, _, md = summary(sig, jobs=False)
check(rc == 1 and red_of(md).get("mutation") == "failed", "no jobs list: still red, by the job's id")
d = copy.deepcopy(good)
rc, _, md = summary(d, turn=dict(turn_of(good)), jobs=False)
check(rc == 1 and "valgrind" in red_of(md), "no jobs list and every job green to its dependents (continue-on-error): red")
d = copy.deepcopy(good)
d["needs"] = {k: {"result": "failure" if k == "plan" else "skipped", "outputs": {}} for k in d["needs"]}
d["jobs"] = [dict(name="plan", conclusion="failure", failed=["Check the inputs"])]
rc, _, md = summary(d)
check(rc == 1 and red_of(md).get("plan") == "failed: Check the inputs" and "regtest" in red_of(md),
      "a failed plan: red, and nothing is called not due")
for event, suite, due in (("schedule", "mutation", True), ("workflow_dispatch", "all", True),
                          ("workflow_dispatch", "fuzz", False), ("pull_request", "smoke", False)):
    check(dc.job_due("diag-overhead", {"suite": suite}, event) == due, "the reports, %s of %s: due %s" % (event, suite, due))

# --- 3. the workflow -------------------------------------------------------------------
with open(os.path.join(ROOT, ".github", "workflows", "deep-checks.yml")) as f:
    wf = f.read()
body = wf[wf.index("\njobs:\n"):]
names = dict(re.findall(r"^  ([a-z][\w-]*):\n    name: (.+)$", body, re.M))
check(len(names) == len(re.findall(r"^  [a-z][\w-]*:$", body, re.M)), "every job of the workflow has a name")
block = body[body.index("\n  summary:\n"):]
waits = [x.strip() for x in re.search(r"needs: \[(.*)\]", block).group(1).split(",")]
check(set(waits) == set(names) - {"summary"}, "the summary waits for every other job: %s"
      % sorted(set(waits) ^ (set(names) - {"summary"})))
check({j for j, _, _ in dc.SUMMARY_JOBS} == set(waits), "SUMMARY_JOBS holds exactly those")
for jid, name in names.items():
    if jid != "summary":
        shown = re.sub(r"\$\{\{.*?\}\}", "x", name)
        check(dc.job_id(shown) == jid, "%r is the job %s (%s)" % (shown, jid, dc.job_id(shown)))
outs = set(re.findall(r"^      (\w+): \$\{\{ steps\.", body[:body.index("    steps:")], re.M))
check({k for _, _, k in dc.SUMMARY_JOBS if k and k != "report"} <= outs, "every output the table reads is the plan's")
check("if: always() && github.event.pull_request.draft != true && needs.plan.outputs.go != 'no'\n" in block, "the summary runs after a failed plan too; only a nightly run that did not go has none")
reg = body[body.index("\n  regtest:\n"):body.index("\n  diag-overhead:\n")]
check(0 < reg.find('ci-sources/apt.sh" --playwright chromium') < reg.find("npx playwright install chromium") < reg.find("none may skip"),
      "the regtest job installs the browser's packages, then the browser, before the tests that may not skip")
check(reg.count('grep -q "\\*\\*\\*Skipped"') == 2, "both of its skip checks stand")

print("%d failed" % len(failures) if failures else "PASS: deep-checks summary")
sys.exit(1 if failures else 0)
