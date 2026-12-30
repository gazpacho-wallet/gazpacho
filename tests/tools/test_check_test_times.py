#!/usr/bin/env python3
"""Tests of tools/check-test-times.py: a test's time in this run against its own limit and its weight."""
import importlib.util
import io
import json
import os
import sys
import tempfile
from contextlib import redirect_stdout

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOL = os.path.join(ROOT, "tools", "check-test-times.py")
spec = importlib.util.spec_from_file_location("check_test_times", TOOL)
ctt = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ctt)

failures = []


def check(cond, what):
    print("%s %s" % ("ok  " if cond else "FAIL", what))
    if not cond:
        failures.append(what)


def junit(cases):
    """ctest's JUnit form: cases are (name, seconds, status)."""
    rows = []
    for name, secs, status in cases:
        inner = "<skipped/>" if status == "skipped" else ("<failure message=\"Failed\"/>" if status == "fail" else "")
        st = "run" if status == "skipped" else status
        rows.append('<testcase name="%s" classname="%s" time="%s" status="%s">%s</testcase>' % (
            name, name, secs, st, inner))
    return ('<?xml version="1.0" encoding="UTF-8"?>\n<testsuite name="Test" tests="%d">%s</testsuite>\n' % (
        len(cases), "".join(rows)))


def tests_json(limits):
    """ctest --show-only=json-v1's form: limits {name: TIMEOUT or None}."""
    out = []
    for name, lim in limits.items():
        props = [{"name": "WORKING_DIRECTORY", "value": "/b"}]
        if lim is not None:
            props.append({"name": "TIMEOUT", "value": lim})
        out.append({"name": name, "command": ["/b/" + name], "properties": props})
    return {"kind": "ctestInfo", "version": {"major": 1, "minor": 0}, "tests": out}


def run(d, cases, limits, weights, exceptions=None, extra=()):
    """The tool's exit code, its output and its job summary."""
    files = {"j.xml": junit(cases), "t.json": json.dumps(tests_json(limits)),
             "w.json": json.dumps({"about": "", "default_s": weights.pop("_default", 10), "tests": weights}),
             "e.json": json.dumps({"about": "", "exceptions": exceptions or []})}
    for k, v in files.items():
        with open(os.path.join(d, k), "w") as f:
            f.write(v)
    summary = os.path.join(d, "summary.md")
    if os.path.exists(summary):
        os.remove(summary)
    out = io.StringIO()
    with redirect_stdout(out):
        rc = ctt.main(["--junit", os.path.join(d, "j.xml"), "--tests-json", os.path.join(d, "t.json"),
                       "--config", "gcc-on", "--weights", os.path.join(d, "w.json"),
                       "--exceptions", os.path.join(d, "e.json"), "--summary", summary, "--run-id", "123",
                       "--today", "2026-12-25"] + list(extra))
    text = open(summary).read() if os.path.exists(summary) else ""
    return rc, out.getvalue(), text


def main():
    with tempfile.TemporaryDirectory() as d:
        # 1. Everything inside 60 %: passes, no annotation; the default limit is --default-timeout (600).
        rc, out, summ = run(d, [("a", 100, "run"), ("b", 300, "run")], {"a": None, "b": 1200}, {"a": 90, "b": 290})
        check(rc == 0 and "::" not in out, "inside 60 %% of each limit: pass, no annotation (%s)" % out.strip())
        check("most of its own limit: b, 25 %" in out, "the worst share is reported: b, 300 of its 1,200")
        check("Test times against their limits (gcc-on)" in summ, "the job summary gets the table's heading")

        # 2. Above 80 % of its own TIMEOUT: fails, as an error annotation, in the summary too.
        rc, out, summ = run(d, [("slow", 961, "run"), ("ok", 10, "run")], {"slow": 1200, "ok": None},
                            {"slow": 900, "ok": 10})
        check(rc == 1 and "::error::FAIL slow" in out and "80 % of its 1200 s limit" in out,
              "961 s of a 1,200 s limit (80.1 %) fails")
        check("| FAIL | `slow` |" in summ, "the failure is in the job summary")

        # 3. Exactly 80 % passes (with a warning): the rule is "above".
        rc, out, _ = run(d, [("edge", 480, "run")], {"edge": None}, {"edge": 470})
        check(rc == 0 and "::warning::WARN edge" in out, "480 of 600 (80 %) warns, does not fail")

        # 4. Above 60 % warns, never fails.
        rc, out, _ = run(d, [("w", 361, "run")], {"w": None}, {"w": 350})
        check(rc == 0 and "::warning::WARN w" in out and "above 60 %" in out, "361 of 600 warns")

        # 5. A timed-out test (status fail, time at its limit) fails here too.
        rc, out, _ = run(d, [("hung", 1200.3, "fail")], {"hung": 1200}, {"hung": 900})
        check(rc == 1 and "FAIL hung" in out, "a test killed at its limit fails the check")

        # 6. More than twice its weight warns and prints the one refresh command; not below the 30 s floor.
        rc, out, summ = run(d, [("grew", 130, "run"), ("tiny", 5, "run"), ("tiny2", 61, "run")],
                            {"grew": None, "tiny": None, "tiny2": None}, {"grew": 60, "tiny": 1, "tiny2": 1})
        check(rc == 0 and "::warning::WARN grew" in out and "twice its committed weight (60 s)" in out,
              "130 s against a weight of 60 warns")
        check("WARN tiny:" not in out, "a 1 s test taking 5 s does not warn (the doubling counts from 30 s)")
        check("WARN tiny2" in out, "a 1 s test taking 61 s does (more than twice the 30 s floor)")
        check("python3 -I tools/ctest-weights.py gcc-on --run 123" in out and
              "python3 -I tools/ctest-weights.py gcc-on --run 123" in summ, "the refresh command is printed once")

        # 7. A test the weights do not list counts as default_s.
        rc, out, _ = run(d, [("new", 100, "run")], {"new": None}, {"_default": 20})
        check(rc == 0 and "WARN new" in out and "the default for an unlisted test" in out,
              "an unlisted test is compared with default_s")

        # 8. Skipped, not run and disabled tests are not judged.
        rc, out, _ = run(d, [("s", 599, "skipped"), ("n", 599, "notrun"), ("x", 599, "disabled")],
                         {"s": None, "n": None, "x": None}, {})
        check(rc == 0 and "::" not in out and "0 tests ran" in out, "tests that did not run are not judged")

        # 9. A test that ran but is not in ctest's list fails (no limit known: never silently passed).
        rc, out, _ = run(d, [("ghost", 1, "run")], {}, {})
        check(rc == 1 and "FAIL ghost" in out, "a test with no known limit fails")

        # 10. An exception lowers a FAIL to EXCEPTED, still reported with its reason; past its max_share it fails.
        exc = [{"test": "big", "configs": ["gcc-on"], "reason": "one 2,048-slot round, cannot be split; measured",
                "date": "2026-12-25", "max_share": 0.9}]
        rc, out, summ = run(d, [("big", 1000, "run")], {"big": 1200}, {"big": 1000}, exceptions=list(exc))
        check(rc == 0 and "::warning::EXCEPTED big" in out and "cannot be split" in out and "| EXCEPTED |" in summ,
              "an excepted test above 80 % passes and is still reported with its reason")
        rc, out, _ = run(d, [("big", 1100, "run")], {"big": 1200}, {"big": 1000}, exceptions=list(exc))
        check(rc == 1 and "FAIL big" in out and "above its exception's 90 %" in out,
              "above its exception's max_share it fails")
        exc_other = [dict(exc[0], configs=["clang-asan"])]
        rc, out, _ = run(d, [("big", 1000, "run")], {"big": 1200}, {"big": 1000}, exceptions=exc_other)
        check(rc == 1, "an exception for another configuration does not apply")

        # 11. A malformed exception file fails the check: no reason, a bad date, a future date, a share of 2.
        bad = [dict(exc[0], reason=""), dict(exc[0], date="25/12/2026"), dict(exc[0], date="2027-01-01"),
               dict(exc[0], max_share=2), dict(exc[0], max_share=0.5), dict(exc[0], configs=[]),
               dict(exc[0], extra=1), {"configs": ["*"], "reason": "x" * 30, "date": "2026-12-25", "max_share": 0.9}]
        for i, e in enumerate(bad):
            rc, out, _ = run(d, [("ok", 1, "run")], {"ok": None}, {"ok": 1}, exceptions=[e])
            check(rc == 1 and "::error::test-time exceptions" in out, "malformed exception %d fails the check" % i)
        rc, out, _ = run(d, [("ok", 1, "run")], {"ok": None}, {"ok": 1}, exceptions=[exc[0], exc[0]])
        check(rc == 1, "a test excepted twice for one configuration fails the check")

        # 12. A missing JUnit file fails.
        with open(os.path.join(d, "e.json"), "w") as f:
            json.dump({"about": "", "exceptions": []}, f)
        out = io.StringIO()
        with redirect_stdout(out):
            rc = ctt.main(["--junit", os.path.join(d, "none.xml"), "--tests-json", os.path.join(d, "t.json"),
                           "--config", "gcc-on", "--weights", os.path.join(d, "w.json"),
                           "--exceptions", os.path.join(d, "e.json")])
        check(rc == 1 and "no JUnit file" in out.getvalue(), "no JUnit file: fail")

    # 13. The committed exception file is valid, and empty at the start.
    ex = ctt.load_exceptions(ctt.EXCEPTIONS)
    check(ex == [], "tools/test-time-exceptions.json is valid and empty (%d entries)" % len(ex))

    # 14. ci.yml runs the check after every sharded ctest run, with the job's --timeout and its configuration.
    with open(os.path.join(ROOT, ".github", "workflows", "ci.yml")) as f:
        ci = f.read()
    for cfg, n in (("gcc-off", 1), ("gcc-on", 1), ("clang-plain", 1), ("clang-asan", 1)):
        check(ci.count("tools/check-test-times.py --junit \"$RUNNER_TEMP/junit.xml\" --build build --config %s "
                       "--default-timeout 600" % cfg) >= n, "ci.yml checks the test times of %s" % cfg)
    check(ci.count("--output-junit \"$RUNNER_TEMP/junit.xml\"") >= 5,
          "every sharded ctest run of ci.yml (and the targeted one) writes its JUnit file")

    if failures:
        print("FAIL: %d checks failed" % len(failures))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
