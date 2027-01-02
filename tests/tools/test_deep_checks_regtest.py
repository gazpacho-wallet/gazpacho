#!/usr/bin/env python3
"""Test for the regtest selection of the deep checks (tools/deep-checks.py
regtest-tests, the regtest job's "every test that needs a node" step in
.github/workflows/deep-checks.yml).

    python3 -I tests/tools/test_deep_checks_regtest.py

1. On a throwaway tree: a test script needs a node when it reads
   GZ_BITCOIN_BIN itself, or when a module it imports from its own folder
   does, through any chain of such imports (both import forms, a cycle
   ends); a script that imports nothing of the kind, a module outside the
   source tree, or an opt-in live test (GZ_LIVE_TESTS: the public signet)
   does not.
2. On this source tree: tower_regtest_late's script (which reads the
   variable only through regtest_tower) and program_recover_api's are
   selected, program_slice1_signet's (opt-in, live) is not.
3. The two parts (tools/regtest-weights.json): each test in exactly one, the
   same split in both jobs, and no part planned above 70 % of the tests'
   budget, whatever order ctest takes. The one job there was until 2027-01-02
   is above it: 87 % measured.
4. The workflow: each part runs its own tests with the budget planned for; the
   tree and the hostile-host suite run once each; a failed part does not stop
   the other; the helper's files are checked out.
Standard library only; nothing is built.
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
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("deep_checks_r", TOOL)
dc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dc)


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)


with open(os.path.join(ROOT, "tools", "regtest-weights.json")) as f:
    WEIGHTS = json.load(f)
with open(os.path.join(ROOT, ".github", "workflows", "deep-checks.yml")) as f:
    text = f.read()
JOB = text[text.index("\n  regtest:\n"):text.index("\n  diag-overhead:\n")]
PARTS = [int(x) for x in re.search(r"(?m)^        part: \[(.*)\]$", JOB).group(1).split(",")]
BUDGET = int(re.search(r"(?m)^          b=(\d+); d=.*\n.*regtest tests, part", JOB).group(1))


def parts():
    names = sorted(WEIGHTS["tests"])
    got = dc.regtest_parts(names, len(PARTS))
    check(sorted(n for p, _ in got for n in p) == names and len(got) == len(PARTS) == 2, "each of the %d tests is in exactly one of the parts" % len(names))
    worst = lambda of, ns=names: max(m for _, m in dc.regtest_parts(ns, of))
    limit = dc.REGTEST_SHARE * BUDGET
    check(worst(len(PARTS)) <= limit, "no part is planned above 70 %% of its %d minutes: %.0f" % (BUDGET, worst(len(PARTS))))
    check(worst(1) > limit, "the one job there was is: %.0f minutes" % worst(1))
    check(worst(len(PARTS), names + ["new_%d" % i for i in range(3)]) <= limit, "nor with three new tests nobody has timed")
    check(set(WEIGHTS["estimated"]) <= set(names) and all(w > 0 for w in WEIGHTS["tests"].values()), "every weight is a time, every estimate one of them")
    # the command itself: a stand-in ctest lists a made-up tree's tests
    with tempfile.TemporaryDirectory() as tmp:
        src, listed = os.path.join(tmp, "src"), []
        write(os.path.join(src, "needs.py"), "GZ_BITCOIN_BIN = 1\n")
        for n in ["alpha", "beta", "gamma", "delta", "epsilon"] + ["t%d" % i for i in range(60)]:
            listed.append({"name": n, "command": ["python3", os.path.join(src, "needs.py")]})
        listed.append({"name": "other", "command": ["true"]})
        write(os.path.join(tmp, "ctest"), "#!/bin/sh\ncat '%s'\n" % os.path.join(tmp, "list.json"))
        write(os.path.join(tmp, "list.json"), json.dumps({"tests": listed}))
        os.chmod(os.path.join(tmp, "ctest"), 0o755)
        env = dict(os.environ, PATH=tmp + os.pathsep + os.environ["PATH"])

        def ask(*more):
            p = subprocess.run([sys.executable, "-I", TOOL, "regtest-tests", tmp, src, *more], env=env, capture_output=True, text=True)
            return p.returncode, re.findall(r"[^|()^$\\]+", p.stdout.strip()), p.stderr
        whole = ask()[1]
        got = [ask(str(i), "2", "--budget", "110") for i in PARTS]
        check(len(whole) == 65 and sorted(got[0][1] + got[1][1]) == sorted(whole) and "other" not in whole,
              "the command: the two parts together are the whole selection, each test once")
        check("::warning title=regtest part 1 of 2::planned" in got[0][2] and "::warning" not in ask("1", "9", "--budget", "110")[2],
              "a part planned above 70 % of its budget is told on the run's page")
        check(ask("3", "2")[0] != 0, "there is no third part of two")


def workflow():
    check("    name: regtest (${{ matrix.part }} of 2, Bitcoin Core 29.2)\n" in JOB and PARTS == [1, 2], "two parts, named so")
    check('regtest-tests build src "$PART" "$PARTS" --budget %d)' % BUDGET in JOB and "          PART: ${{ matrix.part }}\n" in JOB
          and "          PARTS: ${{ strategy.job-total }}\n" in JOB, "each runs its own part, planned against the budget it has")
    check("      fail-fast: false\n      max-parallel: 1 " in JOB, "a failed part does not stop the other; one runner at a time")
    for step, part in (("A T1 tree on regtest", 1), ("The hostile-host suite", 2)):
        check(re.search(r"      - name: %s.*\n        if: steps\.has\.outputs\.run == 'true' && matrix\.part == %d\n" % (step, part), JOB) is not None,
              "%s runs once, in part %d" % (step, part))
    check("          name: deep-regtest-${{ matrix.part }}\n" in JOB, "each part keeps its own results")
    check(all("            %s\n" % f in JOB for f in ("tools/deep-checks.py", "tools/time_shards.py", "tools/regtest-weights.json")),
          "the files the split needs are checked out")


def main():
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "src")
        t = os.path.join(src, "tests")
        write(os.path.join(t, "kit.py"), 'import os\nBIN = os.environ.get("GZ_BITCOIN_BIN")\n')
        write(os.path.join(t, "middle.py"), "import json, kit  # noqa\n")
        write(os.path.join(t, "direct.py"), 'import os\nprint(os.environ.get("GZ_BITCOIN_BIN"))\n')
        write(os.path.join(t, "via_import.py"), "import sys\nimport kit\n")
        write(os.path.join(t, "via_from.py"), "from kit import BIN  # noqa\n")
        write(os.path.join(t, "via_chain.py"), "    from middle import kit  # noqa\n")
        write(os.path.join(t, "plain.py"), "import os, json\nfrom collections import OrderedDict  # noqa\n")
        write(os.path.join(t, "cycle_a.py"), "import cycle_b\n")
        write(os.path.join(t, "cycle_b.py"), "import cycle_a\n")
        write(os.path.join(t, "live.py"), 'import kit\nif not os.environ.get("GZ_LIVE_TESTS"): sys.exit(77)\n')
        write(os.path.join(tmp, "elsewhere", "outside.py"), 'GZ_BITCOIN_BIN = 1\n')
        write(os.path.join(t, "imports_outside.py"), "import outside\n")
        tests = [{"name": n, "command": ["/usr/bin/python3", "-I", os.path.join(t, n + ".py"), "x"]}
                 for n in ("direct", "via_import", "via_from", "via_chain", "plain", "cycle_a", "live",
                           "imports_outside")]
        tests.append({"name": "not_python", "command": ["/bin/sh", os.path.join(t, "direct.sh")]})
        tests.append({"name": "outside_tree", "command": ["python3", os.path.join(tmp, "elsewhere", "outside.py")]})
        got = dc.regtest_names(tests, os.path.abspath(src))
        check(got == ["direct", "via_chain", "via_from", "via_import"],
              "a throwaway tree: the scripts reading GZ_BITCOIN_BIN, themselves or through their imports (%s)" % got)

    src = os.path.abspath(ROOT)
    p = lambda *x: os.path.join(src, *x)
    check(dc.needs_node(p("tests", "tower", "regtest_rev2nd196.py"), src) == 1,
          "tower_regtest_late's script needs a node (through regtest_tower)")
    check(dc.needs_node(p("tests", "program", "recover_api.py"), src) == 1, "program_recover_api's script needs a node")
    check(dc.needs_node(p("tests", "program", "slice1_signet.py"), src) == 0,
          "program_slice1_signet's (opt-in, live signet) is not a regtest test")
    parts()
    workflow()
    if failures:
        print("FAIL: %d check(s)" % len(failures))
        return 1
    print("deep_checks_regtest: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
