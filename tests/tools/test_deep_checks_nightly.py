#!/usr/bin/env python3
"""Test the nightly deep checks' turn and its verdict (tools/deep-checks.py
nightly and summary, .github/workflows/deep-checks.yml; docs/notes/ci.md,
"The nightly run").

    python3 -I tests/tools/test_deep_checks_nightly.py

On 2026-12-31 the nightly run was red with 50 mutation jobs that never
started, and one real gap would have hidden among them.

1. The turn: the suite or shard finished longest ago first, within a night's
   time; over 60 nights none gets old, and one that never finishes holds no
   other up.
2. What a night's record says: a job refused, cut short or broken did not
   finish; survivors and failures did; a changed number of shards.
3. The merge queue's run of the same commit: only a whole green one counts.
4. The command against a stand-in gh (GitHub is not called).
5. The summary on planted nights: all suites waiting, one stale, one really
   failing, one cut short with and without a failure found.
6. deep-checks.py run and mutate mark a check the deadline cut short.
7. The plan's matrix is the turn; the workflow hands the turn on, and only the
   timed jobs leave the verdict to the summary.
Standard library only; nothing is built.
"""
import importlib.util
import json
import os
import re
import stat
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "deep-checks.py")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("deep_checks_n", TOOL)
dc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dc)
UNITS = dc.units()
CI = {"node": 1, "signer": 1}
DEADLINE = "The nightly run's deadline (6 h 30 min from its start)"


def fin(night, ok=True, minutes=30, run=7):
    return {"night": night, "run": run, "ok": ok, "minutes": minutes}


def cost(last, u):
    s = dc.suite_of(u)
    return max(last[u]["minutes"], dc.COST.get(s, 0)) if u in last else dc.COST.get(s, dc.COST_ELSE)


# --- 1. the turn ----------------------------------------------------------------------
last = {u: fin(100) for u in UNITS}
last["tree 3/6"] = fin(90)
p = dc.pick(last, {}, {}, 101)
check(p[0] == "tree 3/6", "the shard finished longest ago is first: %s" % p[:2])
del last["lobby 2/6"]
check(dc.pick(last, {}, {}, 101)[0] == "lobby 2/6", "one never finished comes before it")
last = {u: fin(100) for u in UNITS}
last["valgrind"] = fin(95)
p = dc.pick(last, {}, {}, 101)
check(p[0] == "valgrind" and all(dc.SUITES.get(u, ("long",))[0] != "long" for u in p),
      "the oldest decides the kind of the night: %s" % p)
check("regtest" not in p and "regtest" in dc.pick(last, {}, {}, 102), "regtest: every second night, whatever the kind")
last["valgrind"] = fin(95, minutes=5000)
check(dc.pick(last, {}, {}, 101) == ["valgrind"], "the head of the line gets its turn, however long it takes")
check(not any(dc.suite_of(u) in CI for u in dc.pick({}, {}, CI, 101)), "what CI ran on this commit is not picked")
for first in ("node", "signing-rules"):
    last = {u: fin(50 if dc.suite_of(u) == first else 60 if dc.suite_of(u) in ("node", "signing-rules") else 100) for u in UNITS}
    got = {dc.suite_of(u) for u in dc.pick(last, {}, {}, 101)}
    check(first in got and len(got & {"node", "signing-rules"}) == 1,
          "node and signing-rules never share a night (the rules bring node mutants of their own): %s first" % first)


def nights(hung=None, n=60, start=None):
    """Run N nights of turns; {unit: its greatest age}. HUNG is started each time and never finishes."""
    last, tried, worst = dict(start or {u: fin(100) for u in UNITS}), {}, {u: 0 for u in UNITS}
    for night in range(101, 101 + n):
        p = dc.pick(last, tried, CI, night)
        c = {u: cost(last, u) for u in UNITS}
        long = [u for u in p if u != "regtest"]
        if len(long) > 1 and dc.wall(long, c) > dc.NIGHT_MINUTES:
            failures.append("night %d is too long" % night)
        for u in p:
            tried[u] = night
            if u != hung:
                last[u] = fin(night, minutes=c[u])
        for u in UNITS:
            if dc.suite_of(u) not in CI:
                worst[u] = max(worst[u], night - last[u]["night"])
    return worst


# December 2026's times, where the table has none
real = {u: fin(100, minutes={"api": 25, "net": 12, "storage": 14, "keys": 14, "s5s6": 35, "exit": 6, "funding": 3, "tower": 16,
                             "chain-watch": 6, "lobby": 20, "onion": 3, "lock": 1}.get(dc.suite_of(u), 2)) for u in UNITS}
w = nights(start=real)
check(max(w.values()) < dc.STALE_NIGHTS, "60 nights: no suite ever older than %d nights (stale: over %d)"
      % (max(w.values()), dc.STALE_NIGHTS))
for hung in ("valgrind", "signing 3/16", "fuzz"):
    w = nights(hung, start=real)
    rest = max(v for u, v in w.items() if u != hung)
    check(w[hung] >= 50 and rest <= dc.STALE_NIGHTS, "%s never finishes: no other gets older than %d nights" % (hung, rest))


# --- 2. one night's record -------------------------------------------------------------
def job(name, end="success", failed=(), minutes=10):
    return {"name": name, "conclusion": end, "failed": list(failed), "started_at": "2026-12-31T10:00:00Z",
            "completed_at": "2026-12-31T10:%02d:00Z" % minutes}


def res(artifact, status, **more):
    return dict({"artifact": artifact, "status": status, "name": artifact}, **more)


def jobs_of(unit, end="success", failed=()):
    """Every job of UNIT, all ending the same way."""
    tool, _, shard = unit.partition(" ")
    if shard:
        return [job("mutation (%s %s)" % (tool, shard.split("/")[0]), end, failed)]
    names = {"sanitizers": ["sanitizers (%s %d)" % (c, i) for c in ("gcc", "clang") for i in range(3)]
             + ["sanitizers (chain workers under TSan)"],
             "valgrind": ["valgrind (%d)" % i for i in range(6)] + ["valgrind (constant time)"],
             "msan": ["msan (OpenSSL)"] + ["msan (%d)" % i for i in range(5)],
             "fuzz": ["fuzz (build)", "fuzz (fuzz_a)", "fuzz (fuzz_b)", "onion differential"],
             "regtest": ["regtest (Bitcoin Core 29.2)"]}[tool]
    return [job(n, end, failed) for n in names]


def results(unit, status="ok", **more):
    """The result.json of a mutation unit."""
    tool, shard = unit.split(" ")
    i, of = shard.split("/")
    return [res("deep-mutation-%s-%s" % (tool, i), status, kind="mutation", tool=tool, shard=int(i), of=int(of),
                mutants=9, survivors=1 if status == "survivors" else 0, **more)]


n = dc.read_night(jobs_of("sanitizers"), [])
check(n == {"sanitizers": {"tried": True, "finished": True, "ok": True, "minutes": 70}}, "a green suite finished: %s" % n)
n = dc.read_night([j for j in jobs_of("valgrind") if "constant" not in j["name"]], [])
check(not n["valgrind"]["finished"], "a suite with a job missing did not finish")
js = jobs_of("valgrind")
js[4] = job("valgrind (4)", "failure", ["This shard's tests"])
for status, want in (("failed", True), ("timeout", False), ("broken", False)):
    n = dc.read_night(js, [res("deep-valgrind-4", status)])
    check(n["valgrind"]["finished"] == want and not n["valgrind"]["ok"], "a shard that %s: finished %s, not ok" % (status, want))
check(not dc.read_night(js, [])["valgrind"]["finished"], "a failed job with no result did not finish")
n = dc.read_night(jobs_of("tree 0/6", "failure", [DEADLINE]), [])
check(n["tree 0/6"] == {"tried": False, "finished": False, "ok": False, "minutes": 10}, "a refused job was not even tried")
n = dc.read_night(jobs_of("tree 0/6", "failure", ["Run the shard"]), results("tree 0/6", "survivors"))
check(n["tree 0/6"]["finished"] and not n["tree 0/6"]["ok"], "a shard with survivors ran to its end")
n = dc.read_night(jobs_of("node 0/1"), results("node 0/1", partial=True))
check(n == {}, "the node mutants a signing rule brought are not the node suite")
check(not dc.read_night(jobs_of("node 0/16"), [])["node 0/16"]["finished"], "one shard with no result: of how many is unknown")
js = [j for i in range(6) for j in jobs_of("tree %d/6" % i)]
check(dc.read_night(js, [])["tree 5/6"]["finished"], "the whole tool's shards, all green, with no result kept: finished")
check(not dc.read_night(jobs_of("regtest", "failure", ["Every test"]), [res("deep-regtest/tests", "failed")])["regtest"]["finished"],
      "a failed regtest job skipped its later parts: not finished")

old = {"node %d/4" % i: {"finished": True, "ok": True, "minutes": 100, "tried": True} for i in range(4)}
got = dc.last_finished([{"night": 9, "run": 2, "units": {"node 0/4": old["node 0/4"]}}, {"night": 5, "run": 1, "units": old}])
check(set(got) == {"node %d/16" % i for i in range(16)} and {f["night"] for f in got.values()} == {5},
      "another number of shards: the old ones' oldest finish stands for all the new ones")
del old["node 2/4"]
check(dc.last_finished([{"night": 5, "run": 1, "units": old}]) == {}, "and nothing if one of the old ones is missing")

# --- 3. the merge queue's run ------------------------------------------------------------
good = [job("node mutants (shard %d of 3)" % i) for i in range(3)] + [job("node mutants"), job("signer mutants (shard 0 of 1)"),
                                                                     job("signer mutants")]
check(dc.read_ci(good) == {"node", "signer"}, "every shard and the job over them green: both suites ran")
for what, js in (("a shard missing", good[1:]), ("a shard skipped", [job("node mutants (shard 0 of 3)", "skipped")] + good[1:]),
                 ("a shard failed", [job("node mutants (shard 0 of 3)", "failure")] + good[1:]),
                 ("the job over them failed", [j if j["name"] != "node mutants" else job("node mutants", "failure") for j in good]),
                 ("out of the group's scope: no shard ran", good[3:])):
    check(dc.read_ci(js) == {"signer"}, "node mutants, %s: not run" % what)
with open(os.path.join(ROOT, ".github", "workflows", "ci.yml")) as f:
    ci = f.read()
for tool, label in dc.CI_SUITES.items():
    check("\n    name: %s (shard ${{ matrix.shard }} of ${{ strategy.job-total }})\n" % label in ci
          and "\n    name: %s\n" % label in ci, "ci.yml has the jobs %r" % label)
    m = re.search(r"run: python3 -I (tools/mutate-\w+\.py) \. \S+ -j \S+ --shard \$\{\{ matrix\.shard \}\}/\$\{\{ strategy\.job-total \}\} "
                  r"--manifest %s-mutants" % tool, ci)
    check(m and m.group(1) == dc.TOOLS[tool]["script"], "ci.yml's %s shards run the same tool, over its whole list" % tool)

# --- 4. the command, against a stand-in gh -----------------------------------------------
GH = '''#!%s -I
import json, os, sys
d = json.load(open(os.environ["FAKE"]))
a = sys.argv[1:]
if a[:2] == ["run", "download"]:
    t, rs = a[a.index("-D") + 1], d["results"].get(a[2])
    if rs is None or ("summary" in a) == d.get("no_summary", False): sys.exit(1)
    if "summary" in a: json.dump(rs, open(os.path.join(t, "results.json"), "w")); sys.exit(0)
    for r in rs:
        os.makedirs(os.path.join(t, r["artifact"]))
        json.dump({k: v for k, v in r.items() if k != "artifact"}, open(os.path.join(t, r["artifact"], "result.json"), "w"))
    sys.exit(0)
url = next(x for x in a if x.startswith("repos/"))
if any(b in url for b in d.get("down", [])): sys.exit("HTTP 502")
for key, lines in d["api"].items():
    if key in url:
        print("\\n".join(json.dumps(l) for l in lines)); sys.exit(0)
sys.exit("no answer for " + url)
''' % sys.executable
SHA, OLD = "a" * 40, "b" * 40


def nightly(api, results=None, down=(), no_summary=False):
    with tempfile.TemporaryDirectory() as t:
        gh = os.path.join(t, "gh")
        with open(gh, "w") as f:
            f.write(GH)
        os.chmod(gh, os.stat(gh).st_mode | stat.S_IXUSR)
        fake, out = os.path.join(t, "fake.json"), os.path.join(t, "out")
        with open(fake, "w") as f:
            json.dump({"api": api, "results": results or {}, "down": list(down), "no_summary": no_summary}, f)
        env = dict(os.environ, PATH=t + os.pathsep + os.environ["PATH"], FAKE=fake, GZ_GH_PAUSE="0",
                   GITHUB_OUTPUT=os.path.join(t, "o"))
        env.pop("GITHUB_STEP_SUMMARY", None)
        p = subprocess.run([sys.executable, "-I", TOOL, "nightly", "--repo", "o/r", "--run-id", "9", "--out", out],
                           capture_output=True, text=True, env=env)
        if p.returncode:
            return p.returncode, p.stderr, {}
        with open(os.path.join(out, "nightly.json")) as f:
            turn = json.load(f)
        with open(os.path.join(t, "o")) as f:
            return 0, p.stdout, dict(turn, outputs=dict(l.rstrip("\n").split("=", 1) for l in f))


def api(sha_of_ci=SHA, ahead="ahead"):
    return {"commits/main": [{"sha": SHA}], "runs/9": [{"created_at": "2027-01-02T04:00:00Z"}],
            "deep-checks.yml/runs": [{"id": 9, "created_at": "2027-01-02T04:00:00Z", "status": "in_progress"},
                                     {"id": 8, "created_at": "2026-12-31T13:00:00Z", "status": "completed"}],
            "runs/8/jobs": jobs_of("sanitizers") + jobs_of("tree 0/6", "failure", ["Run the shard"]),
            "ci.yml/runs?event=merge_group": [{"id": 5, "created_at": "2026-12-31T20:00:00Z", "head_sha": sha_of_ci,
                                               "status": "completed"}],
            "ci.yml/runs?event=schedule": [], "compare/": [{"status": ahead}], "runs/5/jobs": good}


night = dc.night_of("2027-01-02T04:00:00Z")
check(night == dc.night_of("2027-01-01T05:17:00Z") == dc.night_of("2027-01-01T05:16:59Z") + 1,
      "a run started at 04:00 belongs to the night before's 05:17")
rc, out, t = nightly(api(), {"8": results("tree 0/6", "survivors")})
check(rc == 0 and t["sha"] == SHA and t["night"] == night, "the turn names main's commit and the night")
check(t["last"]["sanitizers"]["night"] == night - 1 and t["last"]["tree 0/6"]["run"] == 8, "the earlier run's finishes are read")
check(t["covered"] == {"node": 5, "signer": 5} and not any(dc.suite_of(u) in CI for u in t["picked"]),
      "the merge queue ran node and signer on this commit: neither runs again")
check("CI run 5 ran it whole on this commit" in out, "and the run says so, naming the CI run")
o = t["outputs"]
check(o["sha"] == SHA and o["run_mutation"] == "true" and set(o["tools"].split(",")) == {dc.suite_of(u) for u in t["picked"]
                                                                                       if " " in u},
      "the plan's outputs are the turn's")
check({k: o[k] for _, k, _ in dc.SUITES.values()} == {k: str(s in t["picked"]).lower() for s, (_, k, _) in dc.SUITES.items()},
      "each suite's run_ output too")
rc, out, t = nightly(api(), {"8": results("tree 0/6", "survivors")}, no_summary=True)
check(t["last"]["tree 0/6"]["run"] == 8, "a run whose summary is gone: its jobs' own results are read")
rc, out, t = nightly(api(OLD))
check(t["covered"] == {} and t["last"]["node 3/16"]["night"] == dc.night_of("2026-12-31T20:00:00Z"),
      "an earlier commit of main: its age counts, and the suite is not set aside tonight")
rc, out, t = nightly(api(OLD, "diverged"))
check("node 3/16" not in t["last"], "a merge group that never reached main does not count")
rc, out, t = nightly(api(), down=["deep-checks.yml/runs"])
check(rc == 0 and t["problems"] and "sanitizers" not in t["last"] and t["picked"],
      "the nights before cannot be listed: a turn all the same, and every suite counts as never finished")
check(nightly(api(), down=["commits/main"])[0] == 1, "main's head cannot be read: the plan fails")


# --- 5. the summary on planted nights ------------------------------------------------------
def summary(turn, jobs, results=(), needs_red=()):
    with tempfile.TemporaryDirectory() as t:
        r, out = os.path.join(t, "results"), os.path.join(t, "out")
        for x in results:
            os.makedirs(os.path.join(r, x["artifact"]))
            with open(os.path.join(r, x["artifact"], "result.json"), "w") as f:
                json.dump(x, f)
        os.makedirs(os.path.join(r, "deep-nightly"))
        with open(os.path.join(r, "deep-nightly", "nightly.json"), "w") as f:
            json.dump(turn, f)
        on = {k: str(s in turn["picked"]).lower() for s, (_, k, _) in dc.SUITES.items()}
        on["mutation_count"] = str(sum(" " in u for u in turn["picked"]))
        ids = {dc.job_id(j["name"]) for j in jobs}
        # continue-on-error: a timed job shows success to the summary whatever it did
        needs = {j: {"result": "failure" if j in needs_red else "success" if j in ids or k in (None, "report") else "skipped",
                     "outputs": on if j == "plan" else {}} for j, _, k in dc.SUMMARY_JOBS}
        with open(os.path.join(t, "needs.json"), "w") as f:
            json.dump(needs, f)
        with open(os.path.join(t, "jobs.jsonl"), "w") as f:
            f.write("".join(json.dumps(j) + "\n" for j in jobs))
        env = {k: v for k, v in os.environ.items() if k != "GITHUB_STEP_SUMMARY"}
        env["GITHUB_RUN_ID"] = "77"
        p = subprocess.run([sys.executable, "-I", TOOL, "summary", r, out, "--needs", os.path.join(t, "needs.json"),
                            "--jobs", os.path.join(t, "jobs.jsonl"), "--event", "schedule"], capture_output=True, text=True, env=env)
        with open(os.path.join(out, "summary.md")) as f:
            return p.returncode, p.stdout, f.read()


def turn_of(last, picked, night=101):
    return {"night": night, "sha": SHA, "picked": picked, "last": last, "covered": {}, "units": UNITS, "problems": []}


def row(md, suite):
    return next((l for l in md.splitlines() if l.startswith("| %s |" % suite)), "")


last = {u: fin(95) for u in UNITS}
p = dc.pick(last, {}, {}, 101)
rc, out, md = summary(turn_of(last, p), [j for u in p for j in jobs_of(u, "failure", [DEADLINE])])
check(rc == 0 and "RED" not in md and "STALE" not in md and "::error" not in out,
      "all suites waiting: no job started, the summary is green (exit %d)" % rc)
check("**Not run: %d jobs" % sum(len(jobs_of(u)) for u in p) in md and "::warning title=" in out, "and says how many did not run")
check(row(md, dc.suite_of(p[0])).split("|")[3].strip() == "6" and " 0 finished" in row(md, dc.suite_of(p[0])),
      "each keeps its age, 6 nights: %s" % row(md, dc.suite_of(p[0])))
after = {u: 101 for u, x in dc.read_night([j for u in p for j in jobs_of(u, "failure", [DEADLINE])], []).items() if x["tried"]}
check(after == {} and dc.pick(last, after, {}, 102)[0] in {u for u in UNITS}, "none counts as tried, so all stay at the head")

fine = [j for u in p for j in jobs_of(u)]
fine_r = [r for u in p if " " in u for r in results(u)]
for age, want in ((dc.STALE_NIGHTS, 0), (dc.STALE_NIGHTS + 1, 1)):
    waiting = next(u for u in UNITS if " " in u and u not in p)
    rc, out, md = summary(turn_of(dict(last, **{waiting: fin(101 - age)}), p), fine, fine_r)
    check(rc == want and (("**STALE: 1 suites" in md and "- %s: last finished %d nights ago" % (dc.suite_of(waiting), age) in md)
                          == bool(want)), "one suite %d nights old, the rest fine: exit %d" % (age, rc))
rc, out, md = summary(turn_of({u: f for u, f in last.items() if u != waiting}, p), fine, fine_r)
check(rc == 1 and "- %s: not finished in any night on record" % dc.suite_of(waiting) in md, "never finished: stale")

shard = next(u for u in p if " " in u)
name = jobs_of(shard)[0]["name"]
js = [j for u in p if u != shard for j in jobs_of(u, "failure", [DEADLINE])] + jobs_of(shard, "failure", ["Run the shard"])
rc, out, md = summary(turn_of(last, p), js, results(shard, "survivors"))
check(rc == 1 and "**RED: 1 jobs" in md and "- %s: failed: 1 of 9 mutants survived" % name in md,
      "one really failing among jobs that did not run: red, and it alone is named red")
check("**Not run: " in md and name not in md.split("**Not run: ")[1].split("\n\n")[1], "the others are told apart from it")
check("| red |" in row(md, dc.suite_of(shard)), "its suite's last verdict is red")
for status, more, want in (("timeout", dict(cut=True, found=False), 0), ("timeout", dict(cut=True, found=True), 1),
                           ("timeout", dict(cut=False, found=False), 1), ("broken", {}, 1), ("failed", {}, 1)):
    js = [j for j in fine if j["name"] != name] + jobs_of(shard, "failure", ["Run the shard"])
    rc, out, md = summary(turn_of(last, p), js, [r for r in fine_r if r["artifact"] not in
                                                 {x["artifact"] for x in results(shard)}] + results(shard, status, **more))
    check(rc == want and ("RED" in md) == bool(want) and ("**Not run: 1 jobs" in md) == (not want),
          "a shard that ended %s %s: exit %d" % (status, more, rc))
for what, js, rs in (("a failed step", [job(name, failed=["Run the shard"])], results(shard)),
                     ("a result that is not ok", [job(name)], results(shard, "survivors"))):
    rc, out, md = summary(turn_of(last, p), [j for j in fine if j["name"] != name] + js,
                          [r for r in fine_r if r["artifact"] != rs[0]["artifact"]] + rs)
    check(rc == 1 and "- %s: failed" % name in md, "a job shown green (continue-on-error) with %s: red" % what)
js = [j for u in p for j in jobs_of(u, "success", [DEADLINE])]
rc, out, md = summary(turn_of(last, p), js)
check(rc == 0 and "**Not run: %d jobs" % len(js) in md, "a refused job shown green: not run all the same")
rc, out, md = summary(turn_of(last, p), [j for j in fine if j["name"] != name], fine_r)
check(rc == 1 and "- %s: was due, and GitHub's list" % shard in md, "a picked shard missing from the run's jobs: red")
rc, out, md = summary(turn_of(last, p), fine, fine_r, needs_red=["diag-off-wallclock"])
check(rc == 1 and "- diag-off-wallclock: failed" in md, "an untimed job that failed: red")
rc, out, md = summary(turn_of(last, p), fine + [job("mutation (lists 0)", "failure", ["Run the shard"])],
                      fine_r + [res("deep-mutation-lists-0", "failed", kind="mutation", tool="lists", shard=0, of=1)])
check(rc == 1 and "- mutation (lists 0): failed" in md, "a mutant list that no longer applies: red")


# --- 6. cut short at the deadline ------------------------------------------------------------
def run_cut(script, deadline, budget="0"):
    with tempfile.TemporaryDirectory() as t:
        env = dict(os.environ, GZ_DEADLINE=str(int(deadline)))
        rc = subprocess.run([sys.executable, "-I", TOOL, "run", "x", t, "--budget", budget, "--", "sh", "-c", script],
                            capture_output=True, env=env).returncode
        with open(os.path.join(t, "result.json")) as f:
            return rc, json.load(f)


rc, r = run_cut("echo 'a_test    ok 1.0s'; exec sleep 30", time.time() + 5)
check(rc == 1 and r["status"] == "timeout" and r["cut"] and not r["found"], "a check stopped at the deadline: cut short, nothing found")
for line in (" 3/9 Test #3: a_test ....***Failed   1.0 sec", "a_test            FAIL  1.0s", "==12==ERROR: AddressSanitizer: heap",
             "x.c:3:4: runtime error: shift"):
    rc, r = run_cut("echo '%s'; exec sleep 30" % line, time.time() + 5)
    check(r["cut"] and r["found"], "stopped at the deadline after printing %r: found" % line)
rc, r = run_cut("exec sleep 30", time.time() + 7200)
check(r["status"] == "timeout" and not r["cut"], "stopped by its own limit, hours before the deadline: not cut short")
rc, r = run_cut("exit 1", time.time() + 5, "1")
check(r["status"] == "failed" and not r["cut"], "a failure near the deadline is a failure")

for left, want in ((5, ("timeout", True)), (7200, ("broken", False))):
    with tempfile.TemporaryDirectory() as t:   # no source there: the preparation fails
        subprocess.run([sys.executable, "-I", TOOL, "mutate", t, "tree", "0", "6", os.path.join(t, "out")], capture_output=True,
                       env=dict(os.environ, GZ_DEADLINE=str(int(time.time() + left)), RUNNER_TEMP=t))
        with open(os.path.join(t, "out", "result.json")) as f:
            r = json.load(f)
    check((r["status"], r["cut"]) == want, "a shard whose preparation failed %d s before the deadline: %s" % (left, want[0]))

killed = "killed    d2-rebuild-no-link (by d2)\n156 mutants: 145 killed, 11 survived, 0 did not compile, 0 not applicable; 2100 s\n"
check(not dc.other_problems(killed), "2026-12-31, tree 0: a killed mutant whose name holds a verdict's word is no problem")
for line in ("some-mutant   no-link\n", "x: no-link (ld failed)\n", "a no build\n", "some-mutant no-compile\n", "the text does not apply\n"):
    check(dc.other_problems(line), "the verdict itself still is: %r" % line)

# --- 7. the plan and the workflow ---------------------------------------------------------------
with tempfile.TemporaryDirectory() as t:
    for picked in (["tree 4/6", "lobby 2/6", "tree 1/6", "regtest"], ["signing-rules 3/8", "exit 1/2"]):
        with open(os.path.join(t, "n.json"), "w") as f:
            json.dump(turn_of({}, picked), f)
        env = {k: v for k, v in os.environ.items() if k != "GITHUB_OUTPUT"}
        tools = ",".join(dict.fromkeys(dc.suite_of(u) for u in picked if " " in u))
        out = subprocess.run([sys.executable, "-I", TOOL, "plan", ROOT, "--tools", tools, "--selection", os.path.join(t, "s.json"),
                              "--nightly", os.path.join(t, "n.json")], capture_output=True, text=True, env=env, check=True).stdout
        got = ["%(tool)s %(shard)d/%(of)d" % m for m in json.loads(re.search(r"^mutation=(.*)$", out, re.M).group(1))["include"]]
        want = ["lists 0/1"] + [u for u in picked if " " in u]
        extra = [u for u in got if u not in want]
        check([u for u in got if u not in extra] == want and "mutation_count=%d\n" % len(got) in out
              and (extra == [] if "exit 1/2" not in picked else all(u.startswith("node ") for u in extra)),
              "the matrix is the list check and the turn, in its order: %s" % got)

with open(os.path.join(ROOT, ".github", "workflows", "deep-checks.yml")) as f:
    wf = f.read()
body = re.split(r"(?m)^(?=  [a-z][\w-]*:\n)", wf[wf.index("\njobs:\n"):])
soft = "    continue-on-error: ${{ needs.plan.outputs.deadline != '' }}"
timed = {re.match(r"  ([\w-]+):", b).group(1) for b in body if "- name: " + dc.DEADLINE_STEP in b}
check(timed == {re.match(r"  ([\w-]+):", b).group(1) for b in body if soft in b} and
      timed == {j for _, _, ids in dc.SUITES.values() for j in ids} | {"mutation"},
      "the jobs the deadline can refuse, and only they, leave the verdict to the summary: %s" % sorted(timed))
plan = next(b for b in body if b.startswith("  plan:\n"))
check(plan.index("deep-checks.py nightly ") < plan.index("name: deep-nightly") < plan.index("id: inputs")
      and plan.count("        if: github.event_name == 'schedule'\n") == 3, "the turn is taken and kept first, on a nightly run alone")
script = re.search(r"        id: inputs\n(?:.*\n)*?        run: \|\n((?:          .*\n|\n)+)", plan).group(1)
script = re.sub(r"(?m)^          ", "", script)


def inputs(event, turn="{}"):
    with tempfile.TemporaryDirectory() as t:
        e = dict(os.environ, GITHUB_OUTPUT=os.path.join(t, "o"), GITHUB_STEP_SUMMARY=os.path.join(t, "s"), REF="main", SUITE="all",
                 TOOLS="all", SHARDS="0", FUZZ_SECONDS="600", SELECT="all", BASE="main", NAMES="", EVENT=event, TURN=turn)
        p = subprocess.run(["bash", "-e", "-c", script], capture_output=True, text=True, env=e)
        with open(e["GITHUB_OUTPUT"], "a+") as f:
            f.seek(0)
            return p.returncode, dict(l.rstrip("\n").split("=", 1) for l in f)


if subprocess.run(["sh", "-c", "command -v jq"], capture_output=True).returncode:
    print("skip: no jq here: the plan's input step is not run")
else:
    turn = {"sha": SHA, "tools": "tree,lobby", "run_fuzz": "false", "run_valgrind": "false", "run_msan": "false",
            "run_sanitizers": "false", "run_regtest": "true", "run_mutation": "true"}
    rc, o = inputs("schedule", json.dumps(turn))
    check(rc == 0 and {k: o.get(k) for k in turn if k != "sha"} == {k: v for k, v in turn.items() if k != "sha"},
          "the nightly run's suites are the turn's: %s" % o)
    check(o.get("par") == o.get("parz") == "3" and abs(int(o["deadline"]) - time.time() - 390 * 60) < 60,
          "on 3 runners, for 6 h 30 min")
    check(inputs("schedule")[0] != 0, "a nightly run with no turn fails its plan")
    rc, o = inputs("workflow_dispatch")
    check(rc == 0 and o["deadline"] == "" and all(o["run_" + x] == "true" for x in
                                                  ("fuzz", "mutation", "valgrind", "msan", "sanitizers", "regtest")),
          "a dispatch of everything still runs everything, with no deadline")

print("%d failed" % len(failures) if failures else "PASS: deep-checks nightly")
sys.exit(1 if failures else 0)
