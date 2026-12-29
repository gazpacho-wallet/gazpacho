#!/usr/bin/env python3
"""Test that the deep checks' summary job says what really happened
(tools/deep-checks.py summary, .github/workflows/deep-checks.yml).

    python3 -I tests/tools/test_deep_checks_summary.py

On 2026-12-27 all 16 "mutation (signing N)" jobs of the nightly run failed
and its summary job passed (D-380-13).

1. Recorded runs (tests/tools/data/deep-runs/RUN.json: the summary job's own
   needs context, less the plan's shard matrix, and the run's jobs with their
   failed steps, as GitHub gave them): every red one now fails the summary,
   which names each red job and lists the suites that were not due; the green
   one of 2026-12-23 passes.
2. Made from those: a due job that failed, was cancelled, timed out or was
   skipped fails the summary; so do a failed plan, a missing plan output and a
   jobs list that could not be read; a job not due does not.
3. The workflow: the summary waits for every other job, and SUMMARY_JOBS names
   each as the workflow does.
4. The nightly run's share by day: regtest at least every second night, and
   both mutation shares in each cycle.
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
        return json.load(f)


def summary(d, jobs=True, results=()):
    """The summary's exit code, standard output and summary.md on the run D."""
    with tempfile.TemporaryDirectory() as t:
        res, out = os.path.join(t, "results"), os.path.join(t, "out")
        os.mkdir(res)
        for i, r in enumerate(results):
            os.mkdir(os.path.join(res, "r%d" % i))
            with open(os.path.join(res, "r%d" % i, "result.json"), "w") as f:
                json.dump(r, f)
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


# --- 1. recorded runs ----------------------------------------------------------------
sig = recorded(52104295757)
rc, out, md = summary(sig, results=[dict(kind="mutation", tool="signing", shard=14, status="survivors", survivors=24,
                                         mutants=174, name="signing 15/16"),
                                    dict(kind="mutation", tool="signing", shard=0, status="timeout", survivors=0,
                                         mutants=175, name="signing 1/16")])
red = red_of(md)
check(rc == 1, "2026-12-27: the summary fails (exit %d)" % rc)
check(set(red) == {"mutation (signing %d)" % i for i in range(16)}, "2026-12-27: it names all 16 signing jobs, only them")
check(all(red.get("mutation (signing %d)" % i, "").startswith("did not start: the nightly deadline") for i in range(2, 10)),
      "2026-12-27: shards 2 to 9 did not start (the deadline)")
check(red.get("mutation (signing 14)") == "failed: 24 of 174 mutants survived", "2026-12-27: shard 14's survivors are told")
check("time budget ran out" in red.get("mutation (signing 0)", ""), "2026-12-27: shard 0's time ran out")
check("::error title=16 due jobs did not succeed::" in out, "2026-12-27: an error annotation")
check("Not due tonight: " in md and "regtest" in md.split("Not due tonight: ")[1].split("\n")[0],
      "2026-12-27: regtest is listed as not due tonight")

rc, out, md = summary(recorded(51942943341))
red = red_of(md)
check(rc == 1 and set(red) == {"valgrind (5)", "msan (OpenSSL)", "regtest (Bitcoin Core 29.2)", "msan"},
      "2026-12-26: valgrind 5, OpenSSL, regtest and the msan shards that never ran are named: %s" % sorted(red))
check(red.get("msan", "").startswith("did not start"), "2026-12-26: msan was due and did not start")
check("Not due tonight: mutation." in md, "2026-12-26: only mutation was not due")

rc, out, md = summary(recorded(51784012129))
check(rc == 1 and len(red_of(md)) == 49, "2026-12-25: 49 red mutation jobs named (%d)" % len(red_of(md)))

rc, out, md = summary(recorded(52176292154))
check(rc == 1 and set(red_of(md)) == {"regtest (Bitcoin Core 29.2)"} and "Not due in this run: " in md,
      "a dispatch of regtest alone: its failure is named, the rest not due in this run")

good = recorded(51331571948)
rc, out, md = summary(good)
check(rc == 0 and not red_of(md) and "::error" not in out, "2026-12-23: the green run passes (exit %d)" % rc)
check("Not due tonight: mutation." in md, "2026-12-23: mutation was not due")


# --- 2. made from them ----------------------------------------------------------------
def with_job(name, jid, end, result, failed=()):
    d = copy.deepcopy(good)
    d["jobs"] = [j for j in d["jobs"] if j["name"] != name] + [dict(name=name, conclusion=end, failed=list(failed))]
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
rc, _, md = summary(with_job("regtest (Bitcoin Core 29.2)", "regtest", "skipped", "skipped"))
check(rc == 1 and "did not start" in red_of(md).get("regtest", ""), "a due job that GitHub skipped: red")
d = with_job("regtest (Bitcoin Core 29.2)", "regtest", "skipped", "skipped")
d["needs"]["plan"]["outputs"].pop("run_regtest")
check(summary(d)[0] == 1, "a plan output that is missing counts as due")
d["needs"]["plan"]["outputs"]["run_regtest"] = "false"
check(summary(d)[0] == 0, "the same job, not due: not red")
rc, _, md = summary(sig, jobs=False)
check(rc == 1 and red_of(md) == {"mutation": "failed"}, "no jobs list: still red, by the job's id")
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
check("if: always() && github.event.pull_request.draft != true\n" in block, "the summary runs after a failed plan too")
reg = body[body.index("\n  regtest:\n"):body.index("\n  diag-overhead:\n")]
check(0 < reg.find('ci-sources/apt.sh" --playwright chromium') < reg.find("npx playwright install chromium") < reg.find("none may skip"),
      "the regtest job installs the browser's packages, then the browser, before the tests that may not skip")
check(reg.count('grep -q "\\*\\*\\*Skipped"') == 2, "both of its skip checks stand")

# --- 4. the nightly share ---------------------------------------------------------------
m = re.search(r"night=\$\(\( due / 86400 % (\d+) \)\)\n(?:.*\n)*?( +case \$night in\n(?:.*\n)*? +esac\n)", wf)
cycle = int(m.group(1))
script = "for night in $(seq 0 %d); do\n%s echo $SUITE $TOOLS\ndone" % (cycle - 1, m.group(2))
nights = [tuple(l.split()) for l in subprocess.run(["bash", "-c", script], capture_output=True, text=True,
                                                   check=True).stdout.splitlines()]
check(len(nights) == cycle and "CYCLE=$(( due / 86400 / %d ))" % cycle in wf, "a cycle of %d nights: %s" % (cycle, nights))
check(all("checks" in (nights[i][0], nights[(i + 1) % cycle][0]) for i in range(cycle)),
      "the checks share, regtest included, is due at least every second night")
check(all("mutation" in (nights[i][0], nights[(i + 1) % cycle][0]) for i in range(cycle)),
      "a mutation share is due at least every second night")
check({("mutation", "signing"), ("mutation", "except-signing")} <= set(nights), "both mutation shares are in the cycle")

print("%d failed" % len(failures) if failures else "PASS: deep-checks summary")
sys.exit(1 if failures else 0)
