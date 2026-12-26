#!/usr/bin/env python3
"""Compare each test's time in this CI run with its own limit and its committed weight.

    python3 -I tools/check-test-times.py --junit FILE (--build DIR | --tests-json FILE)
        --config CONFIG [--default-timeout S] [--weights FILE] [--exceptions FILE]
        [--summary FILE] [--run-id ID]

Reads the JUnit file ctest wrote for the tests this job ran (ctest
--output-junit FILE) and each test's own limit: its TIMEOUT property, from
`ctest --test-dir DIR --show-only=json-v1` (or that output saved in FILE),
else the --timeout the job gave ctest (--default-timeout, 600 in ci.yml).
Only this run's times are used: no history, so the check cannot be made red
by another run's runner.

  FAIL  a test that ran took more than 80 % of its own limit (it timed out,
        or one slow runner from timing out). Exits 1.
  WARN  more than 60 % of its limit; or more than twice its committed weight
        in tools/ctest-weights-CONFIG.json (a test the file does not list
        counts as the file's default_s, as tools/ctest-shard.py counts it),
        counted from 30 s at least, so a 1 s test taking 3 s says nothing.
        The weights then need refreshing: the warning prints the command.
        A warning never fails the job.

A test that did not run (skipped, not run, disabled) is not judged. An
exception lowers a FAIL to a warning, and only through the reviewed file
tools/test-time-exceptions.json: each entry names the test, the CONFIGs it
holds for (or "*"), the reason and the date it was granted (YYYY-MM-DD), and
the most of its limit it may take (max_share, at most 1.0). An excepted test
is still printed, with its reason, in the log and the job summary; an
exception file that is malformed fails the check. Nothing else is exempt.

Every finding is printed as a GitHub annotation (::error:: or ::warning::)
and, with --summary (ci.yml passes $GITHUB_STEP_SUMMARY), as a table in the
job summary. Standard library only (and ctest, for --build).
"""
import argparse
import datetime
import json
import math
import os
import subprocess
import sys
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
FAIL_SHARE = 0.80
WARN_SHARE = 0.60
WEIGHT_FACTOR = 2.0
WEIGHT_FLOOR = 30.0       # seconds: the doubling is counted from at least this
EXCEPTIONS = os.path.join(HERE, "test-time-exceptions.json")
CONFIGS = ("gcc-off", "gcc-on", "clang-plain", "clang-asan")


def junit_times(path):
    """{name: seconds} of the tests that ran, from ctest's JUnit file."""
    root = ET.parse(path).getroot()
    out = {}
    for tc in root.iter("testcase"):
        name = tc.get("name")
        status = (tc.get("status") or "run").lower()
        if not name or status in ("notrun", "disabled") or tc.find("skipped") is not None:
            continue
        out[name] = float(tc.get("time") or 0.0)
    return out


def limits(info, default):
    """{name: seconds} each test's own limit: its TIMEOUT property, else `default`."""
    out = {}
    for t in info.get("tests", []):
        lim = None
        for p in t.get("properties", []):
            if p.get("name") == "TIMEOUT":
                try:
                    lim = float(p.get("value"))
                except (TypeError, ValueError):
                    lim = None
        out[t["name"]] = lim if lim and lim > 0 else float(default)
    return out


def load_exceptions(path, today=None):
    """[entry], each checked; raises ValueError on a malformed file or entry."""
    with open(path) as f:
        data = json.load(f)
    if not isinstance(data, dict) or not isinstance(data.get("exceptions"), list):
        raise ValueError("%s: wants {\"about\": ..., \"exceptions\": [...]}" % path)
    seen = set()
    for i, e in enumerate(data["exceptions"]):
        where = "%s: exception %d" % (path, i + 1)
        if not isinstance(e, dict):
            raise ValueError("%s: not an object" % where)
        extra = set(e) - {"test", "configs", "reason", "date", "max_share"}
        if extra:
            raise ValueError("%s: unknown keys %s" % (where, ", ".join(sorted(extra))))
        if not isinstance(e.get("test"), str) or not e["test"]:
            raise ValueError("%s: no test name" % where)
        cf = e.get("configs")
        if not isinstance(cf, list) or not cf or any(c != "*" and c not in CONFIGS for c in cf):
            raise ValueError("%s: configs is a list of %s or \"*\"" % (where, ", ".join(CONFIGS)))
        if not isinstance(e.get("reason"), str) or len(e["reason"].strip()) < 20:
            raise ValueError("%s: a reason of a sentence at least is needed" % where)
        try:
            d = datetime.date.fromisoformat(e.get("date") or "")
        except (TypeError, ValueError):
            raise ValueError("%s: date is YYYY-MM-DD" % where)
        if today and d > today:
            raise ValueError("%s: date %s is in the future" % (where, d))
        ms = e.get("max_share")
        if not isinstance(ms, (int, float)) or isinstance(ms, bool) or not FAIL_SHARE < ms <= 1.0:
            raise ValueError("%s: max_share is above %.2f and at most 1.0" % (where, FAIL_SHARE))
        for c in cf:
            if (e["test"], c) in seen:
                raise ValueError("%s: %s is excepted twice for %s" % (where, e["test"], c))
            seen.add((e["test"], c))
    return data["exceptions"]


def exception_for(exceptions, name, config):
    for e in exceptions:
        if e["test"] == name and ("*" in e["configs"] or config in e["configs"]):
            return e
    return None


def judge(times, lims, weights, default_w, exceptions, config):
    """[(level, name, seconds, limit, share, weight, why)], level FAIL, EXCEPTED or WARN, worst first."""
    out = []
    for name, secs in sorted(times.items()):
        lim = lims.get(name)
        if lim is None:
            out.append(("FAIL", name, secs, 0.0, 0.0, None, "not in ctest's test list: no limit known"))
            continue
        share = secs / lim
        w = weights.get(name, default_w)
        why = []
        level = None
        if share > FAIL_SHARE:
            e = exception_for(exceptions, name, config)
            if e and share <= e["max_share"]:
                level = "EXCEPTED"
                why.append("%.0f %% of its %d s limit, above %.0f %%; excepted (%s, %s): %s" % (
                    share * 100, lim, FAIL_SHARE * 100, e["date"], "max %.0f %%" % (e["max_share"] * 100), e["reason"]))
            else:
                level = "FAIL"
                why.append("%.0f %% of its %d s limit, above %.0f %%%s" % (
                    share * 100, lim, FAIL_SHARE * 100,
                    "" if not e else " and above its exception's %.0f %%" % (e["max_share"] * 100)))
        elif share > WARN_SHARE:
            level = "WARN"
            why.append("%.0f %% of its %d s limit, above %.0f %%" % (share * 100, lim, WARN_SHARE * 100))
        if w is not None and secs > WEIGHT_FACTOR * max(float(w), WEIGHT_FLOOR):
            level = level or "WARN"
            why.append("%.0f s, more than twice its committed weight (%s s%s)" % (
                secs, w, "" if name in weights else ", the default for an unlisted test"))
        if level:
            out.append((level, name, secs, lim, share, w, "; ".join(why)))
    rank = {"FAIL": 0, "EXCEPTED": 1, "WARN": 2}
    out.sort(key=lambda r: (rank[r[0]], -r[4], r[1]))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--junit", required=True)
    ap.add_argument("--build")
    ap.add_argument("--tests-json")
    ap.add_argument("--config", required=True, choices=CONFIGS)
    ap.add_argument("--default-timeout", type=float, default=600.0)
    ap.add_argument("--weights")
    ap.add_argument("--exceptions", default=EXCEPTIONS)
    ap.add_argument("--summary")
    ap.add_argument("--run-id", default=os.environ.get("GITHUB_RUN_ID", "RUN_ID"))
    ap.add_argument("--today", help=argparse.SUPPRESS)
    a = ap.parse_args(argv)
    if bool(a.build) == bool(a.tests_json):
        ap.error("give --build or --tests-json")
    weights_path = a.weights or os.path.join(HERE, "ctest-weights-%s.json" % a.config)
    today = datetime.date.fromisoformat(a.today) if a.today else datetime.date.today()
    try:
        exceptions = load_exceptions(a.exceptions, today)
    except (OSError, ValueError) as e:
        print("::error::test-time exceptions: %s" % e)
        return 1
    if not os.path.exists(a.junit):
        print("::error::no JUnit file %s: did ctest run with --output-junit?" % a.junit)
        return 1
    times = junit_times(a.junit)
    if a.tests_json:
        with open(a.tests_json) as f:
            info = json.load(f)
    else:
        info = json.loads(subprocess.run(["ctest", "--test-dir", a.build, "--show-only=json-v1"],
                                         check=True, capture_output=True, text=True).stdout)
    lims = limits(info, a.default_timeout)
    with open(weights_path) as f:
        wdata = json.load(f)
    weights, default_w = wdata.get("tests", {}), wdata.get("default_s")
    rows = judge(times, lims, weights, default_w, exceptions, a.config)
    refresh = "python3 -I tools/ctest-weights.py %s --run %s" % (a.config, a.run_id)
    stale = any("committed weight" in r[6] for r in rows)
    worst = max(((s / lims[n], n) for n, s in times.items() if lims.get(n)), default=(0.0, "-"))
    for level, name, secs, lim, share, w, why in rows:
        kind = "error" if level == "FAIL" else "warning"
        print("::%s::%s %s: %.0f s: %s" % (kind, level, name, secs, why))
    if stale:
        print("::warning::the committed weights (%s) are stale; refresh them with: %s" % (
            os.path.basename(weights_path), refresh))
    nfail = sum(1 for r in rows if r[0] == "FAIL")
    print("%d tests ran; the most of its own limit: %s, %.0f %%; %d over %.0f %% (fail), %d excepted, %d warnings" % (
        len(times), worst[1], worst[0] * 100, nfail, FAIL_SHARE * 100,
        sum(1 for r in rows if r[0] == "EXCEPTED"), sum(1 for r in rows if r[0] == "WARN")))
    if a.summary:
        with open(a.summary, "a") as f:
            f.write("### Test times against their limits (%s)\n\n" % a.config)
            f.write("%d tests ran; the most of its own limit: `%s`, %.0f %%. Fails above %.0f %% of a test's limit; "
                    "warns above %.0f %% or above twice its committed weight.\n\n" % (
                        len(times), worst[1], worst[0] * 100, FAIL_SHARE * 100, WARN_SHARE * 100))
            if rows:
                f.write("| | test | time | limit | share | weight | why |\n|---|---|---|---|---|---|---|\n")
                for level, name, secs, lim, share, w, why in rows:
                    f.write("| %s | `%s` | %.0f s | %d s | %.0f %% | %s | %s |\n" % (
                        level, name, secs, lim, share * 100, "-" if w is None else "%s s" % w, why.replace("|", "/")))
                f.write("\n")
            if stale:
                f.write("Weights to refresh: `%s`\n\n" % refresh)
    return 1 if nfail else 0


if __name__ == "__main__":
    sys.exit(main())
