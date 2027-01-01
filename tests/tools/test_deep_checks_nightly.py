#!/usr/bin/env python3
"""Test the nightly deep checks' turn and its verdict (tools/deep-checks.py
nightly and summary, .github/workflows/deep-checks.yml; docs/notes/ci.md,
"The nightly run").

    python3 -I tests/tools/test_deep_checks_nightly.py

On 2026-12-31 the nightly run was red with 50 mutation jobs that never
started, and one real gap would have hidden among them.

1. The turn: two halves, one a night in turn, so the sanitizers, valgrind,
   msan, the fuzz targets and regtest run every second night; the mutation
   shard finished longest ago first, within a night's time. 60 nights, with
   nothing lost, with runners and whole nights lost at random, and with parts
   that never finish: how old anything gets.
2. What a night's record says: a job refused, cut short or broken did not
   finish; survivors and failures did; each job of a suite has its own age; a
   changed number of shards; a mutant keeps its shard when the list changes.
3. The merge queue's run of the same commit: only a whole green one counts.
4. The command against a stand-in gh (GitHub is not called).
5. The summary on planted nights: anything not run ends red under its own
   heading, one stale, one really failing, one cut short with and without a
   failure printed, a job or a result missing, a suite still red.
6. deep-checks.py run and mutate mark a check the deadline cut short; what each
   mutation tool had printed by then, in its real line format.
7. The plan's matrix is the turn; the workflow hands the turn on, and only the
   timed jobs leave the verdict to the summary.
Standard library only; nothing is built.
"""
import importlib.util
import heapq
import json
import os
import random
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


NAMES = {"sanitizers": ["sanitizers (%s %d)" % (c, i) for c in ("gcc", "clang") for i in range(3)]
         + ["sanitizers (chain workers under TSan)"],
         "valgrind": ["valgrind (%d)" % i for i in range(6)] + ["valgrind (constant time)"],
         "msan": ["msan (OpenSSL)"] + ["msan (%d)" % i for i in range(5)],
         "fuzz": ["fuzz (build)"] + ["fuzz (fuzz_%d)" % i for i in range(31)] + ["onion differential"],
         "regtest": ["regtest (Bitcoin Core 29.2)"]}
FIRST, SECOND = {"sanitizers", "fuzz", "regtest"}, {"valgrind", "msan"}


def fin(night, ok=True, minutes=30, run=7, parts=None):
    """A newest finish; PARTS: a suite's jobs, {name: minutes}."""
    f = {"night": night, "run": run, "ok": ok, "minutes": minutes}
    return dict(f, listed=True, minutes=sum(parts.values()), parts={n: dict(f, minutes=m) for n, m in parts.items()}) if parts else f


# Minutes of each job as GitHub gave them, 2026-12-15 to 2027-01-01 (valgrind: the highest of the last nights)
TOOK = {"sanitizers": [69, 61, 55, 40, 33, 61, 2], "valgrind": [195, 82, 115, 155, 90, 80, 6], "msan": [6] + [30] * 5,
        "fuzz": [13] + [10] * 31 + [13], "regtest": [104]}
TOOK_MUTATION = {"api": 25, "net": 12, "storage": 14, "keys": 14, "s5s6": 35, "exit": 6, "funding": 3, "tower": 5, "chain-watch": 6,
                 "lobby": 20, "onion": 3, "lock": 1, "discovery": 2, "tower-chan": 2, "signer": 38, "tree": 35, "signing-rules": 37,
                 "lock-program": 74, "node": 45, "journal": 49, "signing": 70}
check(set(TOOK) == set(dc.SUITES) and set(TOOK_MUTATION) == set(dc.TOOLS), "the simulation knows a time for every suite and tool")


def start(age=lambda i, u: 1):
    """Everything finished AGE nights before night 100, at the measured times."""
    return {u: fin(100 - age(i, u), parts=dict(zip(NAMES[u], TOOK[u]))) if u in TOOK else
            fin(100 - age(i, u), minutes=TOOK_MUTATION[dc.suite_of(u)]) for i, u in enumerate(UNITS)}


# --- 1. the turn ----------------------------------------------------------------------
last = start()
last["tree 3/6"] = fin(90)
second = {u: [99, 0] for u in SECOND}   # the second half ran last
p = dc.pick(last, second, {}, 101)
check(set(p[:3]) == FIRST and p[3] == "tree 3/6", "the first half, then the shard finished longest ago: %s" % p[:5])
del last["lobby 2/6"]
check(dc.pick(last, second, {}, 101)[3] == "lobby 2/6", "one never finished comes before it")
p = dc.pick(last, {u: [99, 0] for u in FIRST}, {}, 101)
check(set(p) == SECOND, "the night after: the second half, and no mutation: %s" % p)
p = dc.pick(dict(last, msan=fin(60), valgrind=fin(60)), {**{u: [99, 9] for u in SECOND}, **{u: [98, 0] for u in FIRST}}, {}, 100)
check(set(p[:3]) == FIRST, "a half that did not finish waits for its turn all the same: the other keeps every second night")
p = dc.pick(dict(last, msan=fin(60)), {u: [99, 0] for u in FIRST | SECOND}, {}, 100)
check(set(p) == SECOND, "both started the same night (as until 2027-01-01): the half with the oldest suite first")
last["signing 3/32"] = fin(50, minutes=5000)
last["lobby 2/6"] = fin(99)
check(dc.pick(last, second, {}, 101)[3:] == ["signing 3/32"] + dc.pick(last, second, {}, 101)[4:], "the head of the line runs, however long it takes")
check(not any(dc.suite_of(u) in CI for u in dc.pick({}, {}, CI, 101)), "what CI ran on this commit is not picked")
for first in ("node", "signing-rules"):
    last = start(lambda i, u: 50 if dc.suite_of(u) == first else 40 if dc.suite_of(u) in ("node", "signing-rules") else 1)
    got = {dc.suite_of(u) for u in dc.pick(last, second, {}, 101)}
    check(first in got and len(got & {"node", "signing-rules"}) == 1,
          "node and signing-rules never share a night (the rules bring node mutants of their own): %s first" % first)
last = start(lambda i, u: 30 if " " in u else 1)
tries = dict(second, **{"api 0/3": [98, 1], "api 1/3": [98, 2]})
line = dc.pick(dict(last, **{u: fin(75) for u in ("tree 0/6", "tree 1/6")}), tries, {}, 101)
check("api 0/3" not in line, "a shard that was started and did not finish gives way to those older than %d nights" % dc.TRY_AGAIN)
last = start(lambda i, u: 15 if " " in u else 1)
last["api 0/3"] = last["api 1/3"] = fin(60)
line = dc.pick(last, tries, {}, 101)
check(line[3] == "api 0/3" and "api 1/3" not in line, "and comes before the younger ones; after two such nights in a row it waits longer")
check(dc.too_long(["valgrind", "msan"], start()) == [] and len(dc.too_long(["valgrind"], dict(start(), valgrind=fin(
    99, parts=dict(zip(NAMES["valgrind"], [400] * 7)))))) == 1, "a suite that outgrows its night is told")

record = lambda m, **more: dict({"tried": True, "finished": True, "ok": True, "red": False, "minutes": m}, **more)


def nights(n=60, seed=0, lost_nights=0.0, lost_jobs=0.0, hang=(), covered=CI, vary=0.0, age=lambda i, u: 1 + i % 27 if " " in u else 1, settle=0, told=None):
    """N nights of turns, through the real pick, add_night and tries_of: the greatest age of a suite and of a mutation
    shard, those of HANG left out, after SETTLE nights. A night is lost whole (GitHub starts none), or a runner is lost and
    its job finishes nothing; the shards take their time VARY more or less, and the deadline refuses and cuts as the
    workflow's does. TOLD is given each night and the units that finished in it."""
    rnd, last, hist, worst = random.Random(seed), start(age), [], {True: 0, False: 0}
    for night in range(100, 100 + n):
        if rnd.random() >= lost_nights:
            done, free = {}, [0] * dc.RUNNERS["par_long"]
            p = dc.pick(last, dc.tries_of(hist), covered, night)
            for u in p:
                ends = lambda m, at=0: rnd.random() >= lost_jobs and u not in hang and at + m <= 390
                if u in TOOK:
                    parts = {j: record(m, finished=ends(m)) for j, m in zip(NAMES[u], TOOK[u])}
                    done[u] = record(sum(TOOK[u]), parts=parts, whole=True, finished=all(x["finished"] for x in parts.values()))
                    if u == "fuzz":
                        free = dc.lane(TOOK[u][1:-1], len(free), TOOK[u][0])
                    continue
                at, m = heapq.heappop(free), TOOK_MUTATION[dc.suite_of(u)] * (1 + rnd.uniform(-vary, vary))
                done[u] = record(m, finished=ends(m, at)) if at <= 360 else record(0, tried=False, finished=False)
                heapq.heappush(free, min(390, at + m))
            hist.insert(0, {"night": night, "run": night, "units": done})
            if told:
                told(night, [u for u, x in done.items() if x["finished"]])
            last = dc.add_night(last, done, night, night)
        for u in UNITS:
            if dc.suite_of(u) not in covered and u not in hang and night >= 100 + settle:
                worst[u in TOOK] = max(worst[u in TOOK], night - (dc.finished_in(last, u) or 0))
    return worst[True], worst[False]


s_, m_ = nights(120, settle=60)
check(s_ == 1 and m_ < 30, "nothing lost: every suite every second night, every mutation shard within %d nights" % (m_ + 1))
s_, m_ = nights(160, covered={}, settle=80)
check(s_ == 1 and m_ < 42, "node and signer never covered by the merge queue: the suites the same, a shard within %d nights" % (m_ + 1))
for what, args, s_most, m_most in (
        ("1 job in 100 lost", dict(lost_jobs=0.01), 5, 40), ("1 night in 10 lost", dict(lost_nights=0.1), 5, 40),
        ("1 job in 50 and 1 night in 20 lost", dict(lost_jobs=0.02, lost_nights=0.05), 7, 60)):   # past STALE_NIGHTS: told as stale
    got = [nights(60, seed, vary=0.2, **args) for seed in range(6)]
    s_, m_ = max(g[0] for g in got), max(g[1] for g in got)
    check(s_ <= s_most and m_ <= m_most, "60 nights, %s, 6 times over: no suite older than %d nights, no mutation shard than %d"
          % (what, s_, m_))
for hang in (("valgrind",), ("fuzz",), ("signing 3/32",), ("valgrind", "fuzz", "signing 3/32", "tree 1/6", "journal 0/1")):
    s_, m_ = nights(90, hang=hang)
    check(s_ <= 1 and m_ <= 32, "%s never finish: no other suite older than %d nights, no shard than %d" % (", ".join(hang), s_, m_))


# --- 2. one night's record -------------------------------------------------------------
def job(name, end="success", failed=(), minutes=10):
    return {"name": name, "conclusion": end, "failed": list(failed), "started_at": "2026-12-31T10:00:00Z",
            "completed_at": "2026-12-31T10:%02d:00Z" % minutes}


def res(artifact, status, **more):
    return dict({"artifact": artifact, "status": status, "name": artifact}, **more)


def jobs_of(unit, end="success", failed=()):
    """Every job of UNIT, all ending the same way (two fuzz targets)."""
    tool, _, shard = unit.partition(" ")
    if shard:
        return [job("mutation (%s %s)" % (tool, shard.split("/")[0]), end, failed)]
    names = [n for n in NAMES[tool] if not re.match(r"fuzz \(fuzz_\d*[2-9]\)|fuzz \(fuzz_\d\d", n)]
    return [job(n, end, failed) for n in names]


def results(unit, status="ok", **more):
    """The result.json of every job of UNIT that leaves one."""
    if " " not in unit:
        return [res("deep-" + re.sub(r"[ (]+", "-", n).rstrip(")") if "constant" not in n and "onion" not in n and "regtest" not in n
                    else {"v": "deep-valgrind-ctime", "o": "deep-onion-diff", "r": "deep-regtest/tests"}[n[0]], status, kind="run", **more)
                for n in (j["name"] for j in jobs_of(unit)) if dc.job_id(n) not in dc.NO_RESULT]
    tool, shard = unit.split(" ")
    i, of = shard.split("/")
    return [res("deep-mutation-%s-%s" % (tool, i), status, kind="mutation", tool=tool, shard=int(i), of=int(of),
                **dict(dict(mutants=9, survivors=1 if status == "survivors" else 0, kept=True), **more))]


n = dc.read_night(jobs_of("sanitizers"), [])
check({k: v for k, v in n["sanitizers"].items() if k != "parts"} == {"tried": True, "finished": True, "ok": True, "red": False, "minutes": 70,
                                                                      "whole": True} and len(n["sanitizers"]["parts"]) == 7,
      "a green suite finished, and each of its 7 jobs")
n = dc.read_night([j for j in jobs_of("valgrind") if "constant" not in j["name"]], [])
check(not n["valgrind"]["finished"], "a suite with a job missing did not finish")
js = jobs_of("valgrind")
js[4] = job("valgrind (4)", "failure", ["This shard's tests"])
rest = [x for x in results("valgrind") if x["artifact"] != "deep-valgrind-4"]
for status, want in (("failed", True), ("timeout", False), ("broken", False)):
    n = dc.read_night(js, rest + [res("deep-valgrind-4", status)])
    check(n["valgrind"]["finished"] == want and not n["valgrind"]["ok"], "a shard that %s: finished %s, not ok" % (status, want))
check(not dc.read_night(js, [])["valgrind"]["finished"], "a failed job with no result did not finish")
n = dc.read_night([j for j in jobs_of("valgrind") if j["name"] != "valgrind (3)"], results("valgrind"))
check(not n["valgrind"]["finished"] and not n["valgrind"]["whole"], "nor did a suite of which GitHub lists 5 of 6 shards")
n = dc.read_night(jobs_of("valgrind"), [x for x in results("valgrind") if x["artifact"] != "deep-valgrind-3"])
check(not n["valgrind"]["finished"], "nor did one with a green job that left no result")
n = dc.read_night([dict(j, conclusion="failure", failed=["Chain worker and program chain worker under ThreadSanitizer"]) if "TSan" in j["name"]
                   else j for j in jobs_of("sanitizers")], results("sanitizers"))["sanitizers"]
check(n["finished"] and n["red"] and not n["ok"], "a race TSan found is a finish, and red, though the job leaves no result")
with open(os.path.join(ROOT, ".github", "workflows", "deep-checks.yml")) as f:
    check("      - name: %s" % dc.TSAN_STEP in f.read(), "the workflow has that step")
n = dc.read_night(jobs_of("tree 0/6", "failure", [DEADLINE]), results("tree 1/6"))
check(n["tree 0/6"] == {"tried": False, "finished": False, "ok": False, "red": False, "minutes": 10}, "a refused job was not even tried")
for more, want in ((dict(cut=True, found=False), False), (dict(cut=True, found=True), True), (dict(cut=False, found=False), True), ({}, False)):
    n = dc.read_night(jobs_of("tree 0/6", "failure", ["Run the shard"]), results("tree 0/6", "timeout", **more))
    check(n["tree 0/6"]["red"] == want, "a shard that timed out %s: judged red %s" % (more, want))
n = dc.read_night(jobs_of("tree 0/6", "failure", ["Run the shard"]), results("tree 0/6", "survivors"))
check(n["tree 0/6"]["finished"] and not n["tree 0/6"]["ok"], "a shard with survivors ran to its end")
n = dc.read_night(jobs_of("node 0/1"), results("node 0/1", partial=True))
check(n == {}, "the node mutants a signing rule brought are not the node suite")
check(not dc.read_night(jobs_of("node 0/16"), [])["node 0/16p"]["finished"], "one shard with no result: of how many is unknown")
js = [j for i in range(6) for j in jobs_of("tree %d/6" % i)]
check(dc.read_night(js, [])["tree 5/6p"]["finished"], "the whole tool's shards, all green, with no result kept: finished")
check(not dc.read_night(jobs_of("regtest", "failure", ["Every test"]), [res("deep-regtest/tests", "failed")])["regtest"]["finished"],
      "a failed regtest job skipped its later parts: not finished")

n = dc.read_night(jobs_of("tree 0/6"), results("tree 0/6", kept=False))
check(set(n) == {"tree 0/6p"}, "a shard cut by place in the list (until 2027-01-01) is not today's shard of that number")

# each job of a suite has its own age: one lost runner does not take the suite's night away
gone = lambda u, *lost: {u: record(9, whole=True, finished=not lost, parts={j: record(3, finished=j not in lost) for j in NAMES[u]})}
last = dc.add_night({}, gone("fuzz"), 10, 1)
last = dc.add_night(last, gone("fuzz", "fuzz (fuzz_3)"), 12, 2)
check((last["fuzz"]["night"], last["fuzz"]["run"]) == (10, 1), "a suite is as old as its oldest job")
last = dc.add_night(last, gone("fuzz", "fuzz (fuzz_4)"), 14, 3)
check(last["fuzz"]["night"] == 12, "another job lost the next time: the suite is no older than that one")
short = gone("fuzz")
del short["fuzz"]["parts"]["fuzz (fuzz_3)"]
check(dc.add_night(last, short, 16, 4)["fuzz"]["night"] == 16, "a fuzz target that is gone is forgotten")
short["fuzz"]["whole"] = False
check(dc.add_night(last, short, 16, 4)["fuzz"]["night"] == 14, "but not if GitHub's list was short")
check(dc.add_night({}, short, 16, 4)["fuzz"]["night"] is None, "and a suite never listed whole has no finish")

# a mutant keeps its shard when the list, or the code around it, changes
with tempfile.TemporaryDirectory() as t:
    os.makedirs(os.path.join(t, "core", "signing"))
    lines = ["    x%d = y[%d] + 1;" % (i, i) for i in range(400)]
    shards = {}
    for what, code in (("before", lines), ("after", ["/* new */"] * 3 + lines[:100] + ["    fresh();"] + lines[101:])):
        with open(os.path.join(t, "core", "signing", "a.c"), "w") as f:
            f.write("\n".join(code))
        names = ["core/signing/a.c:%d \\+->-" % (i + 1) for i, l in enumerate(code) if "+" in l]
        shards[what] = {code[int(re.search(r":(\d+)", n).group(1)) - 1]: i for i in range(32) for n in dc.kept_shard(t, "signing", names, i, 32)}
        check(len(shards[what]) == len(names), "signing, %s: each mutant in exactly one shard" % what)
    check(all(shards["after"][l] == i for l, i in shards["before"].items() if l in shards["after"]),
          "signing: lines added above and one replaced: every other mutant stays in its shard")
names = ["m%d" % i for i in range(300)]
at = {n: i for i in range(6) for n in dc.kept_shard(ROOT, "tree", names, i, 6)}
new = {n: i for i in range(6) for n in dc.kept_shard(ROOT, "tree", names[:50] + ["fresh"] + names[51:], i, 6)}
check(len(at) == 300 and all(new[n] == i for n, i in at.items() if n in new), "a list with one entry added and one gone: the same")


def longest_unrun(cut):
    """120 nights in which the tree list gains two entries and loses one every night; CUT(names, shard) is what a shard
    runs: the most nights a mutant went without a run (from the night it was added, or from the start)."""
    rnd, names, ran, worst = random.Random(1), ["m%d" % i for i in range(150)], {}, [0]
    def told(night, units):
        for i in range(2):
            names.insert(rnd.randrange(len(names)), "new%d-%d" % (night, i))
        names.pop(rnd.randrange(len(names)))
        for u in units:
            if u.startswith("tree "):
                ran.update(dict.fromkeys(cut(names, int(u.split(" ")[1].split("/")[0])), night))
        worst[0] = max([worst[0]] + [night - ran.setdefault(n, night) for n in names])
    nights(120, told=told)
    return worst[0]


kept, place = longest_unrun(lambda ns, i: dc.kept_shard(ROOT, "tree", ns, i, 6)), longest_unrun(lambda ns, i: dc.shard_of(ns, i, 6))
check(kept < 30 < place, "a list that changes every night: no mutant goes unrun longer than %d nights (cut by place in the list: %d)" % (kept, place))
for tool in dc.TOOLS:
    if not dc.TOOLS[tool].get("whole"):
        names, of = dc.list_names(ROOT, tool), dc.TOOLS[tool]["shards"]
        got = [n for i in range(of) for n in dc.kept_shard(ROOT, tool, names, i, of)]
        check(sorted(got) == sorted(names), "%s: today's %d mutants, each in one of %d shards" % (tool, len(names), of))

old = {"node %d/4p" % i: {"finished": True, "ok": True, "minutes": 100, "tried": True} for i in range(4)}
got = dc.last_finished([{"night": 9, "run": 2, "units": {"node 0/4p": old["node 0/4p"]}}, {"night": 5, "run": 1, "units": old}])
check(set(got) == {"node %d/16" % i for i in range(16)} and {f["night"] for f in got.values()} == {5},
      "another number of shards: the old ones' oldest finish stands for all the new ones")
del old["node 2/4p"]
check(dc.last_finished([{"night": 5, "run": 1, "units": old}]) == {}, "and nothing if one of the old ones is missing")
got = dc.last_finished([{"night": 9, "run": 2, "units": {"api 0/3": record(5)}}], {"api 1/3": fin(4), "api 0/3": fin(3)})
check(got["api 1/3"]["night"] == 4 and got["api 0/3"]["night"] == 9, "what GitHub no longer keeps is taken from the turn before")
got = dc.tries_of([{"night": 9, "units": {"a": record(1, finished=False), "b": record(1, tried=False, finished=False), "c": record(1)}},
                   {"night": 8, "units": {"a": record(1, finished=False), "b": record(1), "c": record(1, finished=False)}},
                   {"night": 7, "units": {"a": record(1)}}])
check(got == {"a": [9, 2], "b": [8, 0], "c": [9, 0]}, "the last night that started each, and how often in a row it did not finish: %s" % got)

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
    if "deep-nightly" in a:
        if a[2] not in d["turns"]: sys.exit(1)
        json.dump(d["turns"][a[2]], open(os.path.join(t, "nightly.json"), "w")); sys.exit(0)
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


def nightly(api, results=None, down=(), no_summary=False, turns=None):
    with tempfile.TemporaryDirectory() as t:
        gh = os.path.join(t, "gh")
        with open(gh, "w") as f:
            f.write(GH)
        os.chmod(gh, os.stat(gh).st_mode | stat.S_IXUSR)
        fake, out = os.path.join(t, "fake.json"), os.path.join(t, "out")
        with open(fake, "w") as f:
            json.dump({"api": api, "results": results or {}, "down": list(down), "no_summary": no_summary, "turns": turns or {}}, f)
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
night8 = results("sanitizers") + results("tree 0/6", "survivors")
rc, out, t = nightly(api(), {"8": night8})
check(rc == 0 and t["sha"] == SHA and t["night"] == night, "the turn names main's commit and the night")
check(t["last"]["sanitizers"]["night"] == night - 1 and t["last"]["tree 0/6"]["run"] == 8, "the earlier run's finishes are read")
check(t["covered"] == {"node": 5, "signer": 5} and not any(dc.suite_of(u) in CI for u in t["picked"]),
      "the merge queue ran node and signer on this commit: neither runs again")
check("CI run 5 ran it whole on this commit" in out, "and the run says so, naming the CI run")
o = t["outputs"]
check(o["sha"] == SHA and o["run_mutation"] == "false", "the plan's outputs are the turn's: no mutation in the second half")
check({k: o[k] for _, k, _ in dc.SUITES.values()} == {k: str(s in t["picked"]).lower() for s, (_, k, _) in dc.SUITES.items()},
      "each suite's run_ output too")
check({k: o[k] for k in dc.RUNNERS} == {k: str(n) for k, n in dc.RUNNERS.items()}, "and the runners of each matrix")
check(set(t["picked"]) == SECOND, "the sanitizers ran last: tonight is the other half's")
check(t["red"] == {"tree 0/6": {"night": night - 1, "run": 8}}, "what was red when it last ran is noted: %s" % t["red"])
a = api()
a["deep-checks.yml/runs"].append({"id": 7, "created_at": "2026-12-20T13:00:00Z", "run_started_at": "2027-01-01T06:00:00Z", "status": "in_progress"})
rc, out, t = nightly(a, {"8": night8}, turns={"7": {"picked": ["valgrind", "msan"], "last": {}}})
o = t["outputs"]
check(o["run_mutation"] == "true" and set(o["tools"].split(",")) == {dc.suite_of(u) for u in t["picked"] if " " in u},
      "the first half's outputs name its mutation tools")
check(FIRST <= set(t["picked"]), "another nightly run is still going with the second half: tonight takes the first")
rc, out, t = nightly(a, {"8": night8})
check(any("run 7 is still going" in p for p in t["problems"]), "and if its turn cannot be read, that is told")
a = api()
a["runs/9"][0]["created_at"] = "2026-12-20T05:20:00Z"
a["runs/9"][0]["run_started_at"] = "2027-01-02T04:00:00Z"
rc, out, t = nightly(a, {"8": night8})
check(t["night"] == night and t["last"]["sanitizers"]["night"] == night - 1, "an old run made again belongs to the night it is made in")
rc, out, t = nightly(api(), {"8": night8}, turns={"8": {"picked": [], "last": {"api 2/3": fin(night - 50)}}})
check(t["last"]["api 2/3"]["night"] == night - 50, "a finish older than what GitHub keeps is taken from the newest turn")
for key, what in (("deep-checks.yml/runs", "the run list"), ("runs/8/jobs", "a finished run's job list")):
    a = api()
    a[key] = []
    rc, out, t = nightly(a)
    check(rc == 0 and any("GitHub names none" in p for p in t["problems"]), "%s comes back empty: told, not believed" % what)
rc, out, t = nightly(api(), {"8": night8}, no_summary=True)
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
def summary(turn, jobs, results=(), needs_red=(), targets=2):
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
                     "outputs": on if j == "plan" else {"count": str(targets)} if j == "fuzz-build" else {}} for j, _, k in dc.SUMMARY_JOBS}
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


last = start(lambda i, u: 6 if " " in u else 2)   # night 101: 7 nights and 3
p = dc.pick(last, second, {}, 101)
waiting_jobs = [j for u in p for j in jobs_of(u, "failure", [DEADLINE])]
rc, out, md = summary(turn_of(last, p), waiting_jobs)
check(rc == 1 and "**RED" not in md and "STALE" not in md, "no job started all night: red (exit %d), though no check failed" % rc)
heading = "**NOT RUN: %d jobs the night had no time for**" % len(waiting_jobs)
check(heading in md and "No check of these failed" in md and "::error title=%d jobs not run" % len(waiting_jobs) in out,
      "under its own heading, which says that no check failed")
check(row(md, "sanitizers").split("|")[3].strip() == "3" and " 0 finished" in row(md, "sanitizers"),
      "each keeps its age: %s" % row(md, "sanitizers"))
check(dc.tries_of([{"night": 101, "units": dc.read_night(waiting_jobs, [])}]) == {}, "none counts as started, so the same half goes again")

fine = [j for u in p for j in jobs_of(u)]
fine_r = [r for u in p for r in results(u)]
rc, out, md = summary(turn_of(last, p), fine, fine_r)
check(rc == 0 and "**" not in md.split("## Each suite")[0] and "::" not in out, "a night that ran it all and found nothing: green (exit %d)" % rc)
waiting = next(u for u in UNITS if " " in u and u not in p)
for unit, limit in ((waiting, dc.STALE_NIGHTS["mutation"]), ("valgrind", dc.STALE_NIGHTS["suite"])):
    for age, want in ((limit, 0), (limit + 1, 1)):
        f = fin(101 - age, parts=dict(zip(NAMES[unit], TOOK[unit])) if unit in TOOK else None)
        rc, out, md = summary(turn_of(dict(last, **{unit: f}), p), fine, fine_r)
        check(rc == want and (("**STALE: 1 suites" in md and "- %s: last finished %d nights ago" % (dc.suite_of(unit), age) in md)
                              == bool(want)), "%s %d nights old, the rest fine: exit %d" % (dc.suite_of(unit), age, rc))
rc, out, md = summary(turn_of({u: f for u, f in last.items() if u != waiting}, p), fine, fine_r)
check(rc == 1 and "- %s: not finished in any night on record" % dc.suite_of(waiting) in md, "never finished: stale")

shard = next(u for u in p if " " in u)
name = jobs_of(shard)[0]["name"]
js = [j for u in p if u != shard for j in jobs_of(u, "failure", [DEADLINE])] + jobs_of(shard, "failure", ["Run the shard"])
rc, out, md = summary(turn_of(last, p), js, results(shard, "survivors"))
check(rc == 1 and "**RED: 1 jobs" in md and "- %s: failed: 1 of 9 mutants survived" % name in md,
      "one really failing among jobs that did not run: it alone is named red")
check("**NOT RUN: " in md and name not in md.split("**NOT RUN: ")[1].split("\n\n")[1], "the others are told apart from it")
check("| red |" in row(md, dc.suite_of(shard)), "its suite's last verdict is red")
others = [r for r in fine_r if r["artifact"] != results(shard)[0]["artifact"]]
for status, more, want in (("timeout", dict(cut=True, found=False, survivors=0), "not run"), ("timeout", dict(cut=True, found=True, survivors=2), "red"),
                           ("timeout", dict(cut=True, found=True, survivors=0), "red"), ("timeout", dict(cut=False, found=False), "red"),
                           ("broken", {}, "red"), ("failed", {}, "red")):
    js = [j for j in fine if j["name"] != name] + jobs_of(shard, "failure", ["Run the shard"])
    rc, out, md = summary(turn_of(last, p), js, others + results(shard, status, **more))
    check(rc == 1 and ("**RED: 1 jobs" in md) == (want == "red") and ("**NOT RUN: 1 jobs" in md) == (want == "not run"),
          "a shard that ended %s %s: %s (exit %d)" % (status, more, want, rc))
    if more.get("cut"):
        check({0: "nothing printed so far" if not more["found"] else "had printed a failure", 2: "2 survivors printed before"}[more["survivors"]]
              in md, "and the line says what it had printed")
turn = turn_of(last, ["journal 0/1"])
rc, out, md = summary(turn, jobs_of("journal 0/1", "failure", ["Run the shard"]), results("journal 0/1", "timeout", cut=True, found=False, unknown=True))
check(rc == 1 and "its survivors are not known" in md and "nothing printed" not in md, "a tool that prints its survivors only at its end: cut short, not known")
for what, js, rs in (("a failed step", [job(name, failed=["Run the shard"])], results(shard)),
                     ("a result that is not ok", [job(name)], results(shard, "survivors")), ("no result", [job(name)], [])):
    rc, out, md = summary(turn_of(last, p), [j for j in fine if j["name"] != name] + js, others + rs)
    check(rc == 1 and "- %s: %s" % (name, "failed" if rs else "shown green, but it left no result") in md,
          "a job shown green (continue-on-error) with %s: red" % what)
m = re.search(r"\| (\d+) of \d+, (\d+) finished \|", row(md, dc.suite_of(shard)))
check(m and int(m.group(1)) == int(m.group(2)) + 1, "and it does not count as finished: %s" % row(md, dc.suite_of(shard)))
wrong = []
for u in sorted(FIRST | SECOND):   # every job that uploads a result must have one; the others need none
    for j in jobs_of(u):
        rs = [r for r in results(u) if r not in dc.results_of(j, results(u))]
        rc, out, md = summary(turn_of(last, [u]), jobs_of(u), rs)
        if (rc == 1) != (dc.job_id(j["name"]) not in dc.NO_RESULT):
            wrong.append(j["name"])
check(not wrong, "every job that uploads a result must have one, and no other: %s" % wrong)
js = [j for u in p for j in jobs_of(u, "success", [DEADLINE])]
rc, out, md = summary(turn_of(last, p), js)
check(rc == 1 and heading in md and "**RED" not in md, "a refused job shown green: not run all the same")
rc, out, md = summary(turn_of(last, p), [j for j in fine if j["name"] != name], others)
check(rc == 1 and "- %s: was due, and GitHub's list" % shard in md, "a picked shard missing from the run's jobs: red")
v = turn_of(last, ["valgrind"])
js = [j for j in jobs_of("valgrind") if j["name"] != "valgrind (3)"]
rs = [dict(r, status="failed") if r["artifact"] == "deep-valgrind-3" else r for r in results("valgrind")]
rc, out, md = summary(v, js, rs)
check(rc == 1 and "- valgrind: was due, and GitHub's list of the run's jobs has 5 of its 6" in md
      and "- deep-valgrind-3: its result says failed, and GitHub's list" in md, "a shard GitHub does not list, its result a failure: red, twice over")
check(" 0 finished" in row(md, "valgrind"), "and valgrind did not finish")
rc, out, md = summary(v, js, results("valgrind"))
check(rc == 1, "the same with a green result: red too")
rc, out, md = summary(turn_of(last, ["fuzz"]), jobs_of("fuzz"), results("fuzz"), targets=3)
check(rc == 1 and "- fuzz: was due, and GitHub's list of the run's jobs has 2 of its 3" in md, "a fuzz target the build named and GitHub does not list: red")
rc, out, md = summary(turn_of(last, p), fine, fine_r, needs_red=["diag-off-wallclock"])
check(rc == 1 and "- diag-off-wallclock: failed" in md, "an untimed job that failed: red")
rc, out, md = summary(turn_of(last, p), fine + [job("mutation (lists 0)", "failure", ["Run the shard"])],
                      fine_r + [res("deep-mutation-lists-0", "failed", kind="mutation", tool="lists", shard=0, of=1)])
check(rc == 1 and "- mutation (lists 0): failed" in md, "a mutant list that no longer applies: red")

# what was red when it last ran, and did not run again
old = dict(turn_of(last, p), red={waiting: {"night": 96, "run": 55}, shard: {"night": 90, "run": 44}, "signing 3/16p": {"night": 80, "run": 33}})
rc, out, md = summary(old, fine, fine_r)
known = md.split("**KNOWN RED: ")[1].split("## ")[0] if "KNOWN RED" in md else ""
check(known.startswith("1 suites") and "- %s: 1 of its parts, last in run 55, 5 nights ago" % dc.suite_of(waiting) in known and "::warning title=" in out,
      "a suite still red from an earlier night is named at the top, with its run: %s" % known[:160])
check("run 44" not in known and rc == 0, "one that ran again tonight and passed is not (exit %d)" % rc)
check("run 33" not in known, "nor a shard cut another way, once every shard of today's has finished since")
check("| red |" in row(md, dc.suite_of(waiting)), "and its last verdict in the table is red")
old["last"] = {u: f for u, f in last.items() if u != "signing 9/32"}
check("run 33" in summary(old, fine, fine_r)[2].split("## Each suite")[0], "but it is while one of them has not")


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

for left in (5, 7200):
    with tempfile.TemporaryDirectory() as t:   # no source there: the preparation fails
        subprocess.run([sys.executable, "-I", TOOL, "mutate", t, "tree", "0", "6", os.path.join(t, "out")], capture_output=True,
                       env=dict(os.environ, GZ_DEADLINE=str(int(time.time() + left)), RUNNER_TEMP=t))
        with open(os.path.join(t, "out", "result.json")) as f:
            r = json.load(f)
    check((r["status"], r["cut"]) == ("broken", False), "a shard whose preparation failed by itself, %d s before the deadline: broken" % left)


def stopped(tool, printed, end=None, prep=False, left=5, names=("some-mutant", "another"), shard="0", of="1", selection=None, ran=None):
    """The real mutate command on TOOL, whose run prints PRINTED and then ends with END (None: stopped by the time limit);
    nothing is started. PREP: it is the preparation that ends so. NAMES: the tool's list; SELECTION: the plan's selection.json; RAN takes the command
    line. (result.json, survivors.txt's lines)."""
    keep = {k: getattr(dc, k) for k in ("run_logged", "list_names", "prepare", "prepare_signing", "signing_rule_covered", "lobby_jobs")}
    with tempfile.TemporaryDirectory() as t, open(os.devnull, "w") as null:
        def run_logged(cmd, log, deadline, cwd=None, env=None):
            if ran is not None:
                ran[:] = cmd
            log.write("$ tool\n" + ("" if tool == "lobby" else printed))
            if tool == "lobby" and not prep:   # its verdicts go to a file
                os.makedirs(cmd[-2], exist_ok=True)
                with open(os.path.join(cmd[-2], "results.txt"), "w") as f:
                    f.write(printed)
            if end is None:
                log.write("\n" + dc.STOPPED + "\n")
            return end
        dc.run_logged, dc.list_names = run_logged, lambda src, tool: list(names)
        dc.signing_rule_covered, dc.lobby_jobs = (lambda src: {}), (lambda src: [])
        if not prep:
            dc.prepare, dc.prepare_signing = (lambda *a: os.path.join(t, "b")), (lambda *a: [os.path.join(t, "b")])
        env, stdout = dict(os.environ), sys.stdout
        os.environ.update(GZ_DEADLINE=str(int(time.time() + left)), RUNNER_TEMP=t)
        sys.stdout = null
        try:
            more = []
            if selection:
                more = ["--selection", os.path.join(t, "selection.json")]
                with open(more[1], "w") as f:
                    json.dump(selection, f)
            dc.cmd_mutate([ROOT, tool, shard, of, os.path.join(t, "out")] + more)
        finally:
            sys.stdout = stdout
            os.environ.clear()
            os.environ.update(env)
            for k, v in keep.items():
                setattr(dc, k, v)
        with open(os.path.join(t, "out", "result.json")) as f, open(os.path.join(t, "out", "survivors.txt")) as g:
            return json.load(f), g.read().splitlines()


r, _ = stopped("exit", "", end=None, prep=True)
check((r["status"], r["cut"]) == ("timeout", True) and "the nightly deadline came first" in r["note"],
      "a preparation the time limit stopped, at the deadline: cut short")
r, _ = stopped("exit", "", end=None, prep=True, left=7200)
check((r["status"], r["cut"]) == ("broken", False), "the same hours before the deadline: broken")
r, _ = stopped("exit", "", end=1, prep=True)
check((r["status"], r["cut"]) == ("broken", False) and "configure failed" in r["note"], "one that failed in the deadline's last seconds: broken")

names = ["m%d" % i for i in range(40)]
for tool in ("tree", "node"):
    for nightly_ in (True, False):
        cmd = []
        r, _ = stopped(tool, "", end=0, names=names, shard="2", of="6", ran=cmd,
                       selection={"mode": "all", "tools": {tool: names}, "nightly": nightly_})
        want = dc.kept_shard(ROOT, tool, names, 2, 6) if nightly_ else ["2/6"] if tool == "node" else dc.shard_of(names, 2, 6)
        check(cmd[-len(want):] == want and not any(n in cmd[:-len(want)] for n in names) and r["kept"] == nightly_,
              "%s, %s: shard 2 runs %s" % (tool, "nightly" if nightly_ else "by hand", "the mutants kept to it" if nightly_ else "its place in the list"))

# What each tool prints as a mutant survives: the statement in its source, what it prints of it, and the survivor's name.
# A shard stopped after that line is red; one stopped before any is not run.
LIVE = {
    "signing-rules": ('print("%-60s %s %s" % (name, r[0], r[1]), flush=True)', ("H11_MEMBER", "survived", ""), "H11_MEMBER"),
    "tree": ('print(f"SURVIVED  {name}", flush=True)', dict(name="some-mutant"), "some-mutant"),
    "node": ('print("SURVIVED %s%s" % (name,', ("some-mutant", ""), "some-mutant"),
    "api": ('print("%-34s %-9s %5.0fs" % (name, verdict,', ("some-mutant", "SURVIVED", 3), "some-mutant"),
    "chain-watch": ('print("%-10s %-28s %s" % (verdict, name, detail), flush=True)', ("SURVIVED", "some-mutant", ""), "some-mutant"),
    "net": ('print("SURVIVED    %-28s %s: %r -> %r" % (name, path, old, new), flush=True)', ("some-mutant", "a.c", "x", "y"), "some-mutant"),
    "storage": ('print("%-8s %-34s %s" % (status.upper(), name,', ("SURVIVED", "some-mutant", ""), "some-mutant"),
    "keys": ('print("%-40s SURVIVED" % name)', "some-mutant", "some-mutant"),
    "s5s6": ("print(results[-1][0], results[-1][1], flush=True)", "some-mutant SURVIVED", "some-mutant"),
    "exit": ('print("%-40s %s" % (name, res), flush=True)', ("some-mutant", "SURVIVED"), "some-mutant"),
    "funding": ('print("%-40s %s" % (name, res), flush=True)', ("some-mutant", "SURVIVED"), "some-mutant"),
    "lock": ('print("%-40s %s" % (name, res), flush=True)', ("some-mutant", "SURVIVED"), "some-mutant"),
    "lock-program": ("print(results[-1][0], results[-1][1], flush=True)", "some-mutant SURVIVED", "some-mutant"),
    "signer": ('print("SURVIVED %s" % name)', "some-mutant", "some-mutant"),
    "tower": ('print("%-10s %-34s %s" % (verdict, name, detail), flush=True)', ("SURVIVED", "some-mutant", ""), "some-mutant"),
    "tower-chan": ('print("%-28s %s" % (name, how), flush=True)', ("some-mutant", "SURVIVED"), "some-mutant"),
    "onion": ('print("SURVIVED %s%s" % (name,', ("some-mutant", ""), "some-mutant"),
    "discovery": ('print("SURVIVED %s%s" % (name,', ("some-mutant", ""), "some-mutant"),
    "lobby": ('log.write(f"{res} {name}:{i + 1} {what} | {where} | now: {now}"', "SURVIVED a.c:12 == -> != | None | now: x", "a.c:12 == -> !="),
    "journal": ('print("SURVIVED %04d line %d: %s" %', None, None),
    "signing": ('print("%-60s %s %s" % (name, r[0], r[1]), flush=True)', ("core/signing/a.c:12 ==->!=", "survived", ""), "core/signing/a.c:12 ==->!="),
}
UNTRIAGED_TOLD = {"signing-rules", "tree", "s5s6", "lock-program", "signing"}   # the others mark a triaged survivor in its own line, or have none
check(set(LIVE) == set(dc.TOOLS), "every tool has its line here")
for tool, (code, values, name) in LIVE.items():
    with open(os.path.join(ROOT, dc.TOOLS[tool]["script"])) as f:
        check(code in f.read(), "%s still prints %s" % (tool, code))
    if values is None:
        r, names = stopped(tool, "40 of 900\nsecond stage, with sanitizers: 3\n")
        check(r["cut"] and not r["found"] and r["unknown"] and names == [] and "its survivors are not known" in r["note"],
              "%s prints its survivors only at its end: stopped before, they are not known, and the result says so" % tool)
        continue
    fmt = re.search(r'"(.*?)"(?: %|,|\))', code)
    line = (values if "results[-1]" in code or "log.write" in code else fmt.group(1).format(**values) if isinstance(values, dict)
            else fmt.group(1) % values)
    r, names = stopped(tool, line + "\n")
    check(r["status"] == "timeout" and r["cut"] and r["found"] and names == ["%s\t%s" % (tool, name)],
          "%s stopped at the deadline after %r: found" % (tool, line.rstrip()))
    check(("may include triaged ones" in r["note"]) == (tool in UNTRIAGED_TOLD), "%s: whether that line tells a triaged one apart is said" % tool)
    ok = line.replace("SURVIVED", "killed").replace("survived", "killed")
    r, names = stopped(tool, ok + "\n")
    check(r["cut"] and not r["found"] and not r["unknown"] and names == [], "%s stopped after %r: nothing printed so far" % (tool, ok.rstrip()))
for tool, line in (("node", "SURVIVED some-mutant (triaged: why)"), ("exit", "%-40s survived (triaged)" % "some-mutant"),
                   ("keys", "%-40s TRIAGED (harmless: why)" % "some-mutant"), ("net", "TRIAGED     %-28s harmless: why" % "some-mutant")):
    r, names = stopped(tool, line + "\n")
    check(not r["found"] and names == [], "%s stopped after a triaged survivor, %r: not one" % (tool, line))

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
        with open(os.path.join(t, "s.json")) as f:
            check(json.load(f)["nightly"] is True, "the selection says it is the nightly run's")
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
            "run_sanitizers": "false", "run_regtest": "true", "run_mutation": "true", "par_long": "5", "par_sanitizers": "6",
            "par_valgrind": "7", "par_msan": "8"}
    rc, o = inputs("schedule", json.dumps(turn))
    check(rc == 0 and all(o.get(k) == v for k, v in turn.items() if k.startswith(("run_", "tools"))),
          "the nightly run's suites are the turn's: %s" % o)
    check([o.get(k) for k in ("parz", "pars", "parv", "parm")] == ["5", "6", "7", "8"] and abs(int(o["deadline"]) - time.time() - 390 * 60) < 60,
          "and the runners of each matrix, for 6 h 30 min")
    check(inputs("schedule", json.dumps({k: v for k, v in turn.items() if k != "par_msan"}))[0] != 0, "a turn that leaves one out fails the plan")
    check(inputs("schedule")[0] != 0, "a nightly run with no turn fails its plan")
    rc, o = inputs("workflow_dispatch")
    check(rc == 0 and o["deadline"] == "" and all(o["run_" + x] == "true" for x in
                                                  ("fuzz", "mutation", "valgrind", "msan", "sanitizers", "regtest")),
          "a dispatch of everything still runs everything, with no deadline")
    check([o[k] for k in ("parz", "pars", "parv", "parm")] == ["1"] * 4, "one runner for each of its matrices: %s" % o)
for jid, key in (("sanitizers", "pars"), ("valgrind", "parv"), ("msan", "parm"), ("fuzz", "parz"), ("mutation", "parz")):
    b = next(b for b in body if b.startswith("  %s:\n" % jid))
    check("max-parallel: ${{ fromJSON(needs.plan.outputs.%s) }}" % key in b and "      %s: ${{ steps.inputs.outputs.%s }}\n" % (key, key) in plan,
          "%s runs on the plan's %s runners" % (jid, key))
for suite, (_, _, jids) in dc.SUITES.items():   # how many jobs each makes, as the workflow's matrix says
    for jid, n in jids.items():
        b = next(b for b in body if b.startswith("  %s:\n" % jid))
        m = re.search(r"^      matrix:\n((?:        .*\n)+)", b, re.M)
        lists = [len(x.split(",")) for x in re.findall(r"^        \w+: \[(.*)\]$", m.group(1), re.M)] if m else []
        size = 1
        for x in lists:
            size *= x
        check(n is None and "fromJSON(needs.fuzz-build.outputs.targets)" in b or n == size, "%s makes %s jobs" % (jid, n))
b = next(b for b in body if b.startswith("  openssl-msan:\n"))
check("    needs: [plan, sanitizers, tsan]" in b, "msan does not wait for valgrind")
check(wf.count("retention-days: 90   #") == 2, "the turn and the summary are kept as long as the turn may look back")

print("%d failed" % len(failures) if failures else "PASS: deep-checks nightly")
sys.exit(1 if failures else 0)
