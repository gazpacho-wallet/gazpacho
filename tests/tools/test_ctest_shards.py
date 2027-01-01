#!/usr/bin/env python3
"""Test for tools/ctest-shard.py, the shards of CI's gcc and clang ctest jobs, and tools/ctest-weights.py.

    python3 -I tests/tools/test_ctest_shards.py

1. plan() on made-up tests (fixtures, RUN_SERIAL, a RESOURCE_LOCK, tests the
   weights do not list), for 1 to 6 shards, with and without weights: every
   test is in exactly one shard, a fixture's tests share one, the --serial
   tests are alone, the split is the same whatever the input order, and a
   serial test sharing a fixture is refused, as is a test listed twice.
   Without weights the split is the old one (by name, round robin), test for
   test. With weights no shard's estimate is above the provable bound of the
   greedy split: the sum of its measures' totals over N, plus the longest
   group. The lock is spread: no shard holds more than half the locked time
   when four shards could each take a quarter.
2. The committed weights (tools/ctest-weights-CONFIG.json): each loads, and
   ci.yml's job for that build passes it with the same shard count as its
   matrix (and, for clang, as its aggregator's list count). At that count,
   every shard's estimate (tests 4 at a time, the weights' tests only, with
   the RUN_SERIAL, PROCESSORS and RESOURCE_LOCK that the CMakeLists.txt files
   give them) times ctest-shard.py's SLOW, plus the build's measured worst
   (BUILD_MIN), fits in 70% of the job's limit. When this fails, refresh the weights
   (tools/ctest-weights.py) or add a shard (docs/notes/ci.md).
3. The CLI on a stand-in ctest: the regex selects exactly the shard's tests,
   --cost-data writes CTestCostData.txt with the shard's tests and weights,
   --plan prints every shard, and SHARD outside 1 to N is refused.
4. tools/ctest-weights.py on made-up logs: the largest time seen, rounded up;
   default_s the mean; what a later step of the job ran is left out, and a
   measured test leaves "estimated". tools/ctest-weights.py, msan-weights.py
   and valgrind-weights.py --run on a stand-in gh: only the jobs of that
   build that got a runner are read, each job's log by itself, never `gh run
   view --log` (it fails on a run of 150 jobs).
Standard library only; nothing is built.
"""
import importlib.util
import json
import os
import random
import re
import shutil
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "ctest-shard.py")
WTOOL = os.path.join(ROOT, "tools", "ctest-weights.py")
CI = os.path.join(ROOT, ".github", "workflows", "ci.yml")
CONFIGS = ("gcc-off", "gcc-on", "clang-plain", "clang-asan")
# The worst install-and-build step plus the other steps (a job's time less its
# "Test" step), minutes, in the merge-queue runs 53053621621 and 53083356464
# (2027-01-01). Until then 7.0, 15.1, 4.1 and 9.7, from the 30 runs to
# 2026-12-23: the builds had grown by up to 3.6 minutes unseen.
BUILD_MIN = {"gcc-off": 8.3, "gcc-on": 18.1, "clang-plain": 4.6, "clang-asan": 13.4}
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("ctest_shard", TOOL)
cs = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cs)


def T(name, fixtures=(), locks=(), serial=False, procs=1):
    return {"name": name, "fixtures": list(fixtures), "locks": sorted(locks), "serial": serial, "procs": procs}


def cmake_props():
    """[(name pattern, {property: value})] of every set_tests_properties() in the CMakeLists.txt files that sets
    RUN_SERIAL, PROCESSORS or RESOURCE_LOCK: what ctest would report, read without a build. A variable in a
    name (exit_mutants_${k}) stands for any text; a name that is only a variable is left out."""
    out = []
    for folder, dirs, files in os.walk(ROOT):
        dirs[:] = [d for d in dirs if d != ".git" and not os.path.exists(os.path.join(folder, d, "CMakeCache.txt"))]
        if "CMakeLists.txt" not in files:
            continue
        with open(os.path.join(folder, "CMakeLists.txt")) as f:
            text = re.sub(r"(?m)(^|\s)#.*$", r"\1", f.read())
        for call in re.findall(r"set_tests_properties\(([^()]*)\)", text):
            names, _, props = call.partition("PROPERTIES")
            words = props.split()
            got = {k: words[i + 1].strip('"') for i, k in enumerate(words[:-1])
                   if k in ("RUN_SERIAL", "PROCESSORS", "RESOURCE_LOCK")}
            for name in names.split() if got else ():
                parts = re.split(r"\$\{[^}]*\}", name)
                if any(parts):
                    out.append((re.compile(".+".join(re.escape(x) for x in parts)), got))
    return out


def with_props(name, props):
    """T(name) with the properties the CMakeLists.txt files give it."""
    got = {}
    for pattern, p in props:
        if pattern.fullmatch(name):
            got.update(p)
    return T(name, locks=got["RESOURCE_LOCK"].split(";") if "RESOURCE_LOCK" in got else (),
             serial=got.get("RUN_SERIAL", "").upper() in ("TRUE", "ON", "1"), procs=int(got.get("PROCESSORS", 1)))


def made_up():
    rnd = random.Random(7)
    tests = [T("t%03d" % i) for i in range(80)]
    tests += [T("p%02d" % i, locks=["gzp_free_port"]) for i in range(20)]
    tests += [T("fx_setup", fixtures=["db"]), T("fx_a", fixtures=["db"]), T("fx_b", fixtures=["db", "net"]),
              T("fx_c", fixtures=["net"]), T("ser_one", serial=True), T("valgrind_alone", serial=True),
              T("two_places", procs=2), T("unweighted_1"), T("unweighted_2", locks=["gzp_free_port"])]
    weights = {t["name"]: float(rnd.randint(1, 120)) for t in tests if not t["name"].startswith("unweighted")}
    weights["t000"] = 400.0
    return tests, weights, 13.0


def old_round_robin(tests, n, serial):
    """The split before weights (git history of tools/ctest-shard.py), for comparison."""
    gs = cs.groups(tests)
    rest = [g for g in gs if not (serial and any(serial.search(x) for x in g))]
    return {i: [x for k, g in enumerate(rest) if k % n == i - 1 for x in g] for i in range(1, n + 1)}


def bound(tests, out, weights, default, n):
    by = {t["name"]: t for t in tests}
    w = lambda x: weights.get(x, default)
    rest = [x for i in range(1, n + 1) for x in out[i]]
    tot_rest = sum(w(x) * by[x]["procs"] for x in rest if not by[x]["serial"]) / cs.JOBS
    tot_ser = sum(w(x) for x in rest if by[x]["serial"])
    locks = {}
    for x in rest:
        if not by[x]["serial"]:
            for lk in by[x]["locks"]:
                locks[lk] = locks.get(lk, 0.0) + w(x)
    longest = max(sum(w(x) for x in g) for g in cs.groups([by[x] for x in rest]))
    return (tot_rest + tot_ser + sum(locks.values())) / n + longest


def test_plan():
    tests, weights, default = made_up()
    serial = re.compile("^valgrind_alone$")
    for n in range(1, 7):
        for wts in (None, weights):
            out, loads = cs.plan(tests, n, serial, wts, default if wts else None)
            tag = "%d shards, %s" % (n, "by time" if wts else "round robin")
            seen = [x for v in out.values() for x in v]
            check(sorted(seen) == sorted(t["name"] for t in tests) and len(seen) == len(set(seen)),
                  "%s: every test in exactly one shard" % tag)
            check(out["serial"] == ["valgrind_alone"], "%s: the --serial test alone" % tag)
            home = {x: k for k, v in out.items() for x in v}
            check(len({home[x] for x in ("fx_setup", "fx_a", "fx_b", "fx_c")}) == 1,
                  "%s: the fixtures' tests (joined through fx_b) in one shard" % tag)
            shuffled = list(tests)
            random.Random(n).shuffle(shuffled)
            out2, _ = cs.plan(shuffled, n, serial, wts, default if wts else None)
            check(out2 == out, "%s: the same split whatever the input order" % tag)
            if wts is None:
                check({i: out[i] for i in range(1, n + 1)} == old_round_robin(tests, n, serial),
                      "%s: the old split, test for test" % tag)
            else:
                worst = max(loads[i].estimate() for i in range(1, n + 1))
                b = bound(tests, out, weights, default, n)
                check(worst <= b + 1e-9, "%s: worst estimate %.0f s within the greedy bound %.0f s" % (tag, worst, b))
                check("unweighted_1" in home and "unweighted_2" in home, "%s: tests without a weight are placed" % tag)
    # the estimate itself: a lock's tests one after another, RUN_SERIAL ones alone before the rest
    ld = cs.Load()
    for i in range(8):
        ld.add(T("q%d" % i), 100.0)
    check(cs.JOBS == 4 and ld.estimate() == 200.0, "estimate: eight tests of 100 s, 4 at a time, take 200 s (%s)" % ld.estimate())
    ld = cs.Load()
    for i in range(4):
        ld.add(T("l%d" % i, locks=["gzp_free_port"]), 100.0)
    check(ld.estimate() == 400.0, "estimate: four locked tests of 100 s take 400 s, not a quarter (%s)" % ld.estimate())
    ld.add(T("s", serial=True), 50.0)
    check(ld.estimate() == 450.0, "estimate: a RUN_SERIAL test of 50 s adds 50 s (%s)" % ld.estimate())
    ld.add(T("big"), 1000.0)
    check(ld.estimate() == 1050.0, "estimate: the longest test bounds the rest (%s)" % ld.estimate())
    ld = cs.Load()
    for i in range(6):
        ld.add(T("m%d" % i, procs=2), 600.0)
    check(ld.estimate() == 1800.0, "estimate: six tests of 600 s with PROCESSORS 2 take 1,800 s, two at a time, "
          "not 900 (%s)" % ld.estimate())
    ld = cs.Load()
    ld.add(T("wide", procs=16), 100.0)
    check(ld.estimate() == 100.0, "estimate: PROCESSORS above 4 takes all 4 places, no more (%s)" % ld.estimate())
    # six tests of PROCESSORS 2 beside 24 plain ones of the same seconds: each shard gets its share of both
    mt = [T("m%d" % i, procs=2) for i in range(6)] + [T("n%02d" % i) for i in range(24)]
    out, loads = cs.plan(mt, 3, None, {t["name"]: 600.0 for t in mt}, 1.0)
    check([loads[i].estimate() for i in (1, 2, 3)] == [1800.0] * 3,
          "six PROCESSORS 2 tests are spread by the places they take (%s)" % [loads[i].estimate() for i in (1, 2, 3)])
    # 20 short tests that hold the lock (beside two long ones) or run alone: a split blind to the lock or
    # to RUN_SERIAL sees room in shard 1 and puts all 20 there; counted from the lists here, not from the
    # tool's own estimate
    for kind, prop, longs, most in (("locked", {"locks": ["gzp_free_port"]}, 2, 1000.0),
                                    ("RUN_SERIAL", {"serial": True}, 0, 600.0)):
        lt = [T("a%d" % i) for i in range(longs)] + [T("z%02d" % i, **prop) for i in range(20)]
        lw = dict({"a%d" % i: 1000.0 for i in range(longs)}, **{"z%02d" % i: 60.0 for i in range(20)})
        out, _ = cs.plan(lt, 2, None, lw, 1.0)
        per = [60.0 * sum(1 for x in out[i] if x.startswith("z")) for i in (1, 2)]
        check(max(per) <= most, "20 %s tests of 60 s (beside %d of 1000 s): at most %.0f s of them a shard (%s)"
              % (kind, longs, most, per))
    out, loads = cs.plan(tests, 4, serial, weights, default)
    locked = sum(weights.get(t["name"], default) for t in tests if t["locks"])
    most = max(loads[i].locks.get("gzp_free_port", 0.0) for i in range(1, 5))
    check(most <= locked / 2, "4 shards by time: no shard holds over half the locked time (%.0f of %.0f s)" % (most, locked))
    try:
        cs.plan(tests + [T("fx_d", fixtures=["db"])], 2, re.compile("^fx_d$"), weights, default)
        check(False, "a serial test sharing a fixture is refused")
    except ValueError:
        check(True, "a serial test sharing a fixture is refused")
    try:
        cs.plan(tests + [T("t001")], 2, None, weights, default)
        check(False, "a test listed twice is refused")
    except AssertionError:
        check(True, "a test listed twice is refused")


def ci_jobs(text):
    body = text.split("\njobs:\n", 1)[1]
    parts = re.split(r"\n  ([A-Za-z0-9_-]+):\n", "\n" + body)
    return {parts[i]: parts[i + 1] for i in range(1, len(parts), 2)}


def test_committed():
    text = open(CI).read()
    jobs = ci_jobs(text)
    props = cmake_props()
    t = {x: with_props(x, props) for x in ("exit_mutants_1", "exit_mutants_6", "program_chain_watch", "action")}
    check([t[x]["procs"] for x in sorted(t)] == [1, 2, 2, 1] and [x for x in t if t[x]["serial"]] == ["program_chain_watch"]
          and sum(1 for _, p in props if p.get("RESOURCE_LOCK") == "gzp_free_port") > 20,
          "the CMakeLists.txt files' PROCESSORS, RUN_SERIAL and port lock are read")
    for config in CONFIGS:
        path = os.path.join(ROOT, "tools", "ctest-weights-%s.json" % config)
        try:
            weights, default = cs.load_weights(path)
        except (OSError, ValueError, KeyError) as e:
            check(False, "%s: loads (%s)" % (path, e))
            continue
        check(len(weights) > 100, "ctest-weights-%s.json: %d tests, default_s %s" % (config, len(weights), default))
        arg = "--weights tools/ctest-weights-%s.json" % config
        mine = [(k, b) for k, b in jobs.items() if arg in b]
        check(len(mine) == 1, "ci.yml: one job passes %s (%s)" % (arg, ", ".join(k for k, _ in mine)))
        if len(mine) != 1:
            continue
        job, block = mine[0]
        m = re.search(r'tools/ctest-shard\.py build "\$SHARD" (\d+)( --serial \'([^\']+)\')?', block)
        check(m is not None, "%s: runs tools/ctest-shard.py build \"$SHARD\" N" % job)
        if not m:
            continue
        n = int(m.group(1))
        serial = re.compile(m.group(3)) if m.group(3) else None
        mm = re.search(r"\n      matrix:\n((?:        .*\n)+)", block + "\n")
        shards = re.findall(r"shard: (\w+)", mm.group(1)) if mm else []
        inline = re.search(r"shard: \[([0-9, ]+)\]", mm.group(1)) if mm else None
        if inline:
            shards = [x.strip() for x in inline.group(1).split(",")]
        numbered = [s for s in shards if s.isdigit()]
        check(numbered == [str(i) for i in range(1, n + 1)],
              "%s: matrix shards %s are 1 to %d" % (job, shards, n))
        check(("serial" in shards) == (serial is not None and config == "gcc-off"),
              "%s: a shard \"serial\" exactly where --serial picks a test" % job)
        if config.startswith("clang"):
            agg = jobs.get("clang", "")
            entry = re.search(r"\n          - name: [^\n]+\n            config: %s\n            shards: (\d+)\n" % config, agg)
            check('[ "$#" -eq "$SHARDS" ]' in agg and "SHARDS: ${{ matrix.shards }}" in agg and entry is not None
                  and int(entry.group(1)) == n, "ci.yml: clang's aggregator wants %d shard lists for %s" % (n, config))
            check(job in agg.split("\n    needs:")[1].split("\n")[0], "ci.yml: clang's aggregator needs %s" % job)
        lim = re.search(r"\n    timeout-minutes: (\d+)\n", block)
        limit = int(lim.group(1)) if lim else 0
        tests = [with_props(x, props) for x in sorted(weights)]
        out, loads = cs.plan(tests, n, serial, weights, default)
        budget = 0.7 * limit
        for key in [k for k in loads if out[k]]:
            mins = loads[key].estimate() * cs.SLOW / 60 + BUILD_MIN[config]
            check(mins <= budget, "%s shard %s: %.1f min of tests x%.1f + %.1f build = %.1f min, within 70%% of %d (%.0f)"
                  % (config, key, loads[key].estimate() / 60, cs.SLOW, BUILD_MIN[config], mins, limit, budget))


def stand_in(tmp, tests):
    """A ctest on PATH answering --show-only=json-v1 with these tests, and -N -R with the matches."""
    bindir = os.path.join(tmp, "bin")
    os.makedirs(bindir)
    data = {"tests": [{"name": t["name"], "properties":
                       ([{"name": "FIXTURES_REQUIRED", "value": t["fixtures"]}] if t["fixtures"] else []) +
                       ([{"name": "RESOURCE_LOCK", "value": t["locks"]}] if t["locks"] else []) +
                       ([{"name": "RUN_SERIAL", "value": True}] if t["serial"] else []) +
                       ([{"name": "PROCESSORS", "value": t["procs"]}] if t["procs"] > 1 else [])} for t in tests]}
    with open(os.path.join(tmp, "tests.json"), "w") as f:
        json.dump(data, f)
    script = os.path.join(bindir, "ctest")
    with open(script, "w") as f:
        f.write("#!%s\nimport json, sys\nprint(json.dumps(json.load(open(%r))))\n"
                % (sys.executable, os.path.join(tmp, "tests.json")))
    os.chmod(script, os.stat(script).st_mode | stat.S_IEXEC)
    return dict(os.environ, PATH=bindir + os.pathsep + os.environ.get("PATH", ""))


def test_cli():
    tests, weights, default = made_up()
    with tempfile.TemporaryDirectory() as tmp:
        env = stand_in(tmp, tests)
        wf = os.path.join(tmp, "w.json")
        with open(wf, "w") as f:
            json.dump({"default_s": default, "tests": weights}, f)
        build = os.path.join(tmp, "build")
        os.makedirs(build)
        old = os.environ["PATH"]
        os.environ["PATH"] = env["PATH"]
        try:
            got = {t["name"]: t for t in cs.list_tests(build)}
        finally:
            os.environ["PATH"] = old
        check(got == {t["name"]: t for t in tests}, "list_tests(): ctest's fixtures, locks, RUN_SERIAL and PROCESSORS")
        out, _ = cs.plan(tests, 3, re.compile("^valgrind_alone$"), weights, default)
        union = []
        for shard in ("1", "2", "3", "serial"):
            r = subprocess.run([sys.executable, "-I", TOOL, build, shard, "3", "--serial", "^valgrind_alone$",
                                "--weights", wf, "--cost-data"], env=env, capture_output=True, text=True)
            rx = re.compile(r.stdout.strip())
            got = sorted(t["name"] for t in tests if rx.fullmatch(t["name"]))
            want = out["serial" if shard == "serial" else int(shard)]
            check(r.returncode == 0 and got == want, "CLI shard %s: the regex selects exactly its %d tests" % (shard, len(want)))
            union += got
            cost = open(os.path.join(build, "Testing", "Temporary", "CTestCostData.txt")).read().splitlines()
            check(cost[-1] == "---" and sorted(x.split()[0] for x in cost[:-1]) == want and
                  all(float(x.split()[2]) == weights.get(x.split()[0], default) for x in cost[:-1]),
                  "CLI shard %s: --cost-data lists its tests with their weights" % shard)
        check(sorted(union) == sorted(t["name"] for t in tests), "CLI: the four shards together are every test once")
        r = subprocess.run([sys.executable, "-I", TOOL, build, "--plan", "3", "--serial", "^valgrind_alone$",
                            "--weights", wf], env=env, capture_output=True, text=True)
        check(r.returncode == 0 and all(("shard %s:" % k) in r.stdout for k in ("serial", "1", "2", "3")),
              "CLI --plan prints every shard and its estimate")
        for bad in ("0", "4", "x"):
            r = subprocess.run([sys.executable, "-I", TOOL, build, bad, "3"], env=env, capture_output=True, text=True)
            check(r.returncode != 0 and not r.stdout.strip(), "CLI refuses SHARD %s of 3" % bad)


def test_weights_tool():
    with tempfile.TemporaryDirectory() as tmp:
        tool_dir = os.path.join(tmp, "tools")
        os.makedirs(tool_dir)
        with open(WTOOL) as f:
            src = f.read()
        local = os.path.join(tool_dir, "ctest-weights.py")
        with open(local, "w") as f:
            f.write(src)
        shutil.copy(os.path.join(ROOT, "tools", "ci_job_logs.py"), tool_dir)
        with open(os.path.join(tool_dir, "ctest-weights-gcc-on.json"), "w") as f:
            json.dump({"about": "", "default_s": 1, "estimated": ["alpha", "omega"], "tests": {"omega": 1}}, f)
        log1 = os.path.join(tmp, "a.log")
        log2 = os.path.join(tmp, "b.log")
        with open(log1, "w") as f:
            f.write("2026-12-23T01:00:00Z  1/3 Test  #4: alpha ......   Passed    2.10 sec\n"
                    "2026-12-23T01:00:01Z  2/3 Test  #5: beta .......***Failed   10.00 sec\n"
                    "2026-12-23T01:00:02Z Total Test time (real) =  10.50 sec\n"
                    "2026-12-23T01:02:00Z  1/1 Test  #8: later_step ......   Passed   99.00 sec\n")
        with open(log2, "w") as f:
            f.write("  1/2 Test  #4: alpha ......   Passed    3.20 sec\n"
                    "  2/2 Test  #9: gamma ......***Timeout  600.01 sec\n")
        r = subprocess.run([sys.executable, "-I", local, "gcc-on", log1, log2], capture_output=True, text=True)
        data = json.load(open(os.path.join(tool_dir, "ctest-weights-gcc-on.json")))
        check(r.returncode == 0 and data["tests"] == {"alpha": 4, "beta": 10, "gamma": 601, "omega": 1},
              "ctest-weights.py: the largest time seen, rounded up, a later step's test left out (%s)" % data.get("tests"))
        check(data["estimated"] == ["omega"], "ctest-weights.py: a measured test is no longer an estimate")
        check(data["default_s"] == 154, "ctest-weights.py: default_s the mean, rounded up (%s)" % data.get("default_s"))
        r = subprocess.run([sys.executable, "-I", local, "gcc-on"], capture_output=True, text=True)
        check(r.returncode != 0, "ctest-weights.py: refuses to run with no log and no run")


# A stand-in gh: run 42 has these jobs, filtered by the names in the -q expression as jq would; job 5 waited
# for a runner until the run was cancelled (no steps, and asking for its log fails). Any other call fails.
FAKE_GH = r'''#!/usr/bin/env python3
import os, re, sys
a = sys.argv[1:]
JOBS = [(1, "build (OFF, shard 1)", 3), (2, "build (OFF, shard 2)", 3), (3, "build (ON, shard 1)", 3),
        (4, "build (OFF)", 1), (5, "build (OFF, shard 3)", 0), (6, "clang MemorySanitizer (shard 0 of 7)", 3),
        (7, "valgrind (shard 0 of 14)", 3)]
if a[:2] == ["api", "--paginate"] and "/runs/42/jobs" in a[2] and a[3] == "-q":
    want = tuple(re.findall(r'startswith\("([^"]*)"\)', a[4]))
    skip = "select(.steps != [])" in a[4]
    print("\n".join(str(i) for i, n, s in JOBS if n.startswith(want) and (s or not skip)))
elif a[:2] == ["api", "--allow-escape-sequences"] and a[2].endswith("/logs") and "/jobs/5/" not in a[2]:
    print(open(os.path.join(os.environ["LOGDIR"], a[2].split("/jobs/")[1].split("/")[0] + ".log")).read())
else:
    sys.exit("unexpected: %s" % a)
'''


def test_weights_from_run():
    with tempfile.TemporaryDirectory() as tmp:
        tool_dir, bindir = os.path.join(tmp, "tools"), os.path.join(tmp, "bin")
        os.makedirs(tool_dir)
        os.makedirs(bindir)
        for x in ("ctest-weights.py", "msan-weights.py", "valgrind-weights.py", "ci_job_logs.py"):
            shutil.copy(os.path.join(ROOT, "tools", x), tool_dir)
        gh = os.path.join(bindir, "gh")
        with open(gh, "w") as f:
            f.write(FAKE_GH.replace("/usr/bin/env python3", sys.executable, 1))
        os.chmod(gh, os.stat(gh).st_mode | stat.S_IXUSR)
        line = "2027-01-01T00:00:00Z  1/9 Test  #1: %s ......   Passed   %s sec\n"
        total = "2027-01-01T00:00:01Z Total Test time (real) =   9.00 sec\n"
        logs = {1: line % ("a", "2.50") + total + line % ("receipts", "70.0"), 2: line % ("b", "7.00") + total,
                3: line % ("a", "50.0") + total, 4: "", 6: line % ("m", "3.10") + total,
                7: "2027-01-01T00:00:00Z v  ok  12.3s\n"}
        for k, v in logs.items():
            with open(os.path.join(tmp, "%d.log" % k), "w") as f:
                f.write(v)
        env = dict(os.environ, PATH=bindir + os.pathsep + os.environ.get("PATH", ""), LOGDIR=tmp)
        for tool, args, name, want in (
                ("ctest-weights.py", ["gcc-off"], "ctest-weights-gcc-off.json", {"a": 3, "b": 7}),
                ("ctest-weights.py", ["gcc-on"], "ctest-weights-gcc-on.json", {"a": 50}),
                ("msan-weights.py", [], "msan-weights.json", {"m": 4}),
                ("valgrind-weights.py", [], "valgrind-weights.json", {"v": 13})):
            path = os.path.join(tool_dir, name)
            with open(path, "w") as f:
                json.dump({"about": "", "default_s": 60, "estimated": sorted(want), "tests": {}}, f)
            r = subprocess.run([sys.executable, "-I", os.path.join(tool_dir, tool)] + args + ["--run", "42"], env=env,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            with open(path) as f:
                got = json.load(f)
            check(r.returncode == 0 and got["tests"] == want and got["estimated"] == [],
                  "%s --run: %s's jobs that got a runner, job by job, each log by itself (%s)"
                  % (tool, name, got["tests"] or r.stdout.strip()))
        r = subprocess.run([sys.executable, "-I", os.path.join(tool_dir, "ctest-weights.py"), "clang-plain", "--run", "42"],
                           env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        check(r.returncode != 0 and "no job named clang (plain" in r.stdout, "--run on a run without such jobs fails")


test_plan()
test_committed()
test_cli()
test_weights_tool()
test_weights_from_run()
print("%d failures" % len(failures))
sys.exit(1 if failures else 0)
