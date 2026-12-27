#!/usr/bin/env python3
"""DG-T6b, ON IS MEASURED ON REAL WORK (spec/diagnostics.md 10.4, 16; owner,
2026-12-20). The nightly report; never a required check, never a failure
for a figure.

    python3 -I diag_overhead.py GAZPACHO_TEST WORK_DIR [--rounds N] [--e2e]
                                [--report FILE] [--baseline FILE]

Trends (always): the ping workload (diag_bench.py) with the mode off and on,
interleaved, ROUNDS times (default 5): the per-step overhead (us and %), the
journal sync time with the mode on against off, the trace records made per
step and the cost per record (ns per entry: the per-step overhead over the
records made per step).

End to end (--e2e): each scenario run whole with the mode off and on
(GZP_DIAG_MODE, applied by gzp_harness.Proc to every gazpacho-test process
that does not choose its own mode), interleaved, ROUNDS times:
    payment   tests/program/slice2.py: payments member to member through the
              host (the payments harness)
    signing   tests/program/signing.py: a full factory signing round
Per scenario: the median wall time off and on and the overhead, flagged
above about 5 %; the engine time and records made of every process, from
their diag-overhead lines; a scenario that fails is reported as failed.

--baseline: the last stored report. A scenario whose (1 + overhead) grew by
more than about 10 % over the baseline's is flagged (a GitHub warning line);
a missing or unreadable baseline is said and is no failure. --report writes
this run's figures as JSON (the next baseline).

The exit code is 0 whatever the figures; 2 for a usage error, 1 only if
nothing at all could be measured.
"""
import glob
import json
import os
import shutil
import statistics
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from diag_bench import run_pings, wanted  # noqa: E402

ON_LIMIT = 0.05      # about 5 % of end-to-end time (10.4, rule 2)
REGRESSION = 0.10    # about 10 % over the last stored baseline
SCENARIOS = (("payment", "slice2.py"), ("signing", "signing.py"))


def warn(msg):
    print("::warning title=DG-T6b::" + msg, flush=True)


def micro(exe, work, rounds):
    logs = os.path.join(work, "logs")
    os.makedirs(logs, exist_ok=True)
    res = {"off": [], "on": []}
    for n in range(rounds):
        for mode in (("off", "on") if n % 2 == 0 else ("on", "off")):
            r = run_pings(exe, work, logs, mode, "%s%d" % (mode, n))
            print("ping round %d, %s: %s" % (n, mode, "not measured" if r is None else
                                             "step %.2f us, sync %.0f us, %.2f records per step" %
                                             (r["step"], r["sync"], r["entries_per_step"])), flush=True)
            if r:
                res[mode].append(r)
    if not res["off"] or not res["on"]:
        return None
    med = {m: {k: statistics.median(r[k] for r in res[m]) for k in ("step", "sync", "save", "entries_per_step")}
           for m in res}
    over_us = med["on"]["step"] - med["off"]["step"]
    eps = med["on"]["entries_per_step"]
    return {
        "rounds": min(len(res["off"]), len(res["on"])),
        "step_off_us": med["off"]["step"], "step_on_us": med["on"]["step"],
        "step_overhead_us": over_us, "step_overhead": over_us / med["off"]["step"],
        "sync_off_us": med["off"]["sync"], "sync_on_us": med["on"]["sync"],
        "sync_overhead": med["on"]["sync"] / med["off"]["sync"] - 1.0,
        "records_per_step": eps,
        "ns_per_entry": 1000.0 * over_us / eps if eps > 0 else None,
    }


def scenario_once(exe, work, script, mode):
    """(wall seconds, engine us, records, passed) of one whole run."""
    sw = os.path.join(work, "run")
    shutil.rmtree(sw, ignore_errors=True)
    env = dict(os.environ, GZP_DIAG_MODE=mode)
    t0 = time.monotonic()
    p = subprocess.run([sys.executable, "-I", os.path.join(HERE, script), exe, sw], env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    wall = time.monotonic() - t0
    step_us = entries = 0
    for path in glob.glob(os.path.join(sw, "**", "*.log"), recursive=True):
        with open(path, errors="replace") as f:
            for line in f:
                w = wanted(line) if "diag-overhead" in line else None
                if w:
                    step_us += w["step_us"]
                    entries += w["entries"]
    if p.returncode != 0:
        with open(os.path.join(work, "failed-%s-%s.txt" % (os.path.basename(script), mode)), "w") as f:
            f.write(p.stdout)
    shutil.rmtree(sw, ignore_errors=True)
    return wall, step_us, entries, p.returncode == 0


def scenario(exe, work, name, script, rounds):
    res = {"off": [], "on": []}
    failed = 0
    for n in range(rounds):
        for mode in (("off", "on") if n % 2 == 0 else ("on", "off")):
            wall, step_us, entries, ok = scenario_once(exe, work, script, mode)
            print("%s round %d, %s: %.1f s, engine %d us, %d records%s" %
                  (name, n, mode, wall, step_us, entries, "" if ok else ", FAILED"), flush=True)
            if ok:
                res[mode].append((wall, step_us, entries))
            else:
                failed += 1
    out = {"rounds": rounds, "failed_runs": failed}
    if res["off"] and res["on"]:
        off = statistics.median(r[0] for r in res["off"])
        on = statistics.median(r[0] for r in res["on"])
        out.update({"wall_off_s": off, "wall_on_s": on, "overhead": on / off - 1.0,
                    "engine_off_us": statistics.median(r[1] for r in res["off"]),
                    "engine_on_us": statistics.median(r[1] for r in res["on"]),
                    "records_on": statistics.median(r[2] for r in res["on"])})
        if out["overhead"] > ON_LIMIT:
            warn("%s: the mode on costs %.1f %% of end-to-end time (about 5 %% expected)" %
                 (name, 100 * out["overhead"]))
    else:
        warn("%s: not measured (%d failed runs)" % (name, failed))
    return out


def compare(report, baseline_path):
    try:
        with open(baseline_path) as f:
            base = json.load(f)
    except (OSError, ValueError) as e:
        print("baseline: none (%s)" % e)
        return []
    flags = []
    for name in [s[0] for s in SCENARIOS]:
        now, then = report.get("e2e", {}).get(name, {}), base.get("e2e", {}).get(name, {})
        if "overhead" in now and "overhead" in then:
            growth = (1 + now["overhead"]) / (1 + then["overhead"]) - 1.0
            print("%s: overhead %.1f %% now, %.1f %% at the baseline (%s)" %
                  (name, 100 * now["overhead"], 100 * then["overhead"], base.get("when", "?")))
            if growth > REGRESSION:
                flags.append(name)
                warn("%s: the mode on's end-to-end time grew %.1f %% over the baseline" % (name, 100 * growth))
    return flags


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        print(__doc__)
        return 2
    exe, work = os.path.abspath(args[0]), os.path.abspath(args[1])
    opts = args[2:]
    rounds, e2e, report_path, baseline = 5, False, None, None
    while opts:
        o = opts.pop(0)
        if o == "--rounds" and opts:
            rounds = int(opts.pop(0))
        elif o == "--e2e":
            e2e = True
        elif o == "--report" and opts:
            report_path = os.path.abspath(opts.pop(0))
        elif o == "--baseline" and opts:
            baseline = os.path.abspath(opts.pop(0))
        else:
            print(__doc__)
            return 2
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    report = {"when": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "commit": os.environ.get("GITHUB_SHA", "")}
    report["micro"] = micro(exe, os.path.join(work, "micro"), rounds)
    if report["micro"]:
        m = report["micro"]
        print("trend: step %.2f -> %.2f us (%+.1f %%), sync %+.1f %%, %.2f records per step, %s ns per entry" %
              (m["step_off_us"], m["step_on_us"], 100 * m["step_overhead"], 100 * m["sync_overhead"],
               m["records_per_step"], "%.0f" % m["ns_per_entry"] if m["ns_per_entry"] is not None else "-"))
    if e2e:
        report["e2e"] = {}
        for name, script in SCENARIOS:
            sw = os.path.join(work, name)
            os.makedirs(sw)
            report["e2e"][name] = scenario(exe, sw, name, script, rounds)
        report["flags"] = compare(report, baseline) if baseline else []
    if report_path:
        with open(report_path, "w") as f:
            json.dump(report, f, indent=1, sort_keys=True)
    print(json.dumps(report, indent=1, sort_keys=True))
    measured = report["micro"] or any("overhead" in v for v in report.get("e2e", {}).values())
    return 0 if measured else 1


if __name__ == "__main__":
    sys.exit(main())
