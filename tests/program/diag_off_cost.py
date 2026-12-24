#!/usr/bin/env python3
"""DG-T6a, OFF COSTS NOTHING (spec/diagnostics.md 10.2, 16; owner,
2026-12-20). A required test.

    python3 -I diag_off_cost.py GAZPACHO_TEST GAZPACHO_TEST_DIAGOUT WORK_DIR [ROUNDS]

GAZPACHO_TEST is the test build with the trace compiled in, run with
--diagnostics=off; GAZPACHO_TEST_DIAGOUT is the same sources with every
trace hook compiled out (GZP_DIAG_OUT, diag.h). The ping workload
(diag_bench.py) runs ROUNDS times (default 11) on each, interleaved, the
order swapped every round, so the machine's load falls on both alike.

Per step, per journal sync (the quantity journal.batch.sync_us reports) and
per journal append (with its syncs and hooks), the median of the per-round
ratios OFF / compiled out must not exceed 1 + the noise band: the larger of
1 % and three standard errors of that median (diag_bench.paired). A round
that does not measure fails the test; nothing is retried.
"""
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diag_bench import paired, run_pings  # noqa: E402
from gzp_harness import Checks  # noqa: E402

check = Checks()
NAMES = (("step", "engine time per step"), ("sync", "journal sync time (journal.batch.sync_us)"),
         ("save", "journal append with its syncs and hooks"))


def main():
    if len(sys.argv) not in (4, 5):
        print(__doc__)
        return 2
    exe_in, exe_out, work = (os.path.abspath(a) for a in sys.argv[1:4])
    rounds = int(sys.argv[4]) if len(sys.argv) == 5 else 11
    if rounds < 5:
        print("at least 5 rounds")
        return 2
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    res = {"out": [], "off": []}
    for n in range(rounds):
        order = (("out", exe_out), ("off", exe_in)) if n % 2 == 0 else (("off", exe_in), ("out", exe_out))
        got = {}
        for name, exe in order:
            got[name] = run_pings(exe, work, logs, "off", "%s%d" % (name, n))
            check(got[name] is not None, "round %d, %s: measured" % (n, name))
        if got["out"] and got["off"]:
            res["out"].append(got["out"])
            res["off"].append(got["off"])
            print("round %d: step %.2f / %.2f us, sync %.0f / %.0f us, append %.0f / %.0f us (out / off)" %
                  (n, got["out"]["step"], got["off"]["step"], got["out"]["sync"], got["off"]["sync"],
                   got["out"]["save"], got["off"]["save"]), flush=True)
    check(all(r["entries"] == 0 for r in res["off"] + res["out"]), "no trace record made with the mode off")
    if len(res["out"]) >= 5:
        for key, what in NAMES:
            ref, med, excess, band = paired([r[key] for r in res["out"]], [r[key] for r in res["off"]])
            line = ("%s: compiled out %.2f us, OFF %.2f us; OFF over compiled out %+.2f %%, noise band %.2f %% (%d rounds)"
                    % (what, ref, med, 100 * excess, 100 * band, len(res["out"])))
            print("dg-t6a " + line, flush=True)
            check(excess <= band, line)
    else:
        check(False, "at least 5 measured rounds")
    return check.result("diag_off_cost", logs)


if __name__ == "__main__":
    sys.exit(main())
