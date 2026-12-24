"""The ping workload and the statistics DG-T6a and DG-T6b share
(spec/diagnostics.md 10.2, 16). Test side only, standard library only.

run_pings() starts a host and a member of one gazpacho-test binary that
exchange test pings over loopback; at their stop (SIGTERM) each prints its
"diag-overhead" line (test builds, executor.c): the steps and their time
with their hooks, the journal appends and their time with their syncs and
hooks, the journal table's syncs and their time, and the trace records made.
The two processes' figures are summed.

paired() compares a build or mode with a reference measured in the same
rounds, interleaved: the median of the per-round ratios, and the noise band,
the larger of 1 % and three standard errors of that median (from the
spread of the per-round ratios, so a load that moves both alike cancels).
"""
import math
import os
import re
import shutil
import signal
import statistics
import time

from gzp_harness import Proc, kill_all

PINGS = 200
COMMON = ["--no-chain", "--no-interface", "--handshake-ms", "3000", "--recv-ms", "3000", "--send-ms", "3000",
          "--reconnect-ms", "100", "--max-per-address", "0", "--test-pings", str(PINGS), "--test-ping-ms", "5"]
LINE = (r"diag-overhead steps=(\d+) step_us=(\d+) saves=(\d+) save_us=(\d+) syncs=(\d+) sync_us=(\d+)"
        r" entries=(\d+)")
KEYS = ("steps", "step_us", "saves", "save_us", "syncs", "sync_us", "entries")
FLOOR = 0.01  # the band's floor: 1 %


def run_pings(exe, work, logs, mode, tag):
    """{'step': us per step, 'save': us per append, 'sync': us per sync,
    'entries_per_step', plus the raw sums}, or None if the run did not
    measure (too few steps, appends or syncs, or a process missing)."""
    hdir, mdir = os.path.join(work, tag + "-h"), os.path.join(work, tag + "-m")
    procs = []
    try:
        h = Proc(tag + "-host", [exe, "--data-dir", hdir, "--role", "host", "--listen", "127.0.0.1:0", "--name", "h",
                                 "--diagnostics=" + mode] + COMMON, logs)
        procs.append(h)
        k = h.wait_for(r"host key=([0-9a-f]{66})")
        port = h.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
        if not k or not port:
            return None
        m = Proc(tag + "-member", [exe, "--data-dir", mdir, "--role", "member", "--name", "m", "--connect",
                                   "%s@127.0.0.1:%s" % (k.group(1), port.group(1)), "--diagnostics=" + mode] + COMMON,
                 logs)
        procs.append(m)
        # The first side to finish its pings says so and closes the link,
        # which ends the other's; either line ends the workload.
        end = time.time() + 60
        while not (h.find(r"pings-done")[1] or m.find(r"pings-done")[1]):
            if time.time() > end:
                return None
            time.sleep(0.05)
        time.sleep(0.5)
        tot = dict.fromkeys(KEYS, 0)
        for p in (m, h):
            p.p.send_signal(signal.SIGTERM)
            p.exit_code(30)
            o = p.find(LINE)[1]
            if not o:
                return None
            for i, key in enumerate(KEYS):
                tot[key] += int(o.group(i + 1))
        if tot["steps"] < 100 or tot["saves"] < 20 or tot["syncs"] < 20:
            return None
        r = dict(tot)
        r["step"] = tot["step_us"] / tot["steps"]
        r["save"] = tot["save_us"] / tot["saves"]
        r["sync"] = tot["sync_us"] / tot["syncs"]
        r["entries_per_step"] = tot["entries"] / tot["steps"]
        return r
    finally:
        kill_all(procs)
        shutil.rmtree(hdir, ignore_errors=True)
        shutil.rmtree(mdir, ignore_errors=True)


def paired(ref, test):
    """ref, test: per-round values of the same rounds. Returns (median of
    ref, median of test, the median per-round excess of test over ref as a
    fraction, the noise band as a fraction)."""
    ratios = [t / r for r, t in zip(ref, test) if r > 0]
    excess = statistics.median(ratios) - 1.0
    sd = statistics.stdev(ratios) if len(ratios) > 1 else float("inf")
    se_median = 1.2533 * sd / math.sqrt(len(ratios))  # the standard error of a median
    return statistics.median(ref), statistics.median(test), excess, max(FLOOR, 3.0 * se_median)


def wanted(line):
    """The figures of a diag-overhead line as a dict (for the trend file)."""
    m = re.search(LINE, line)
    return {k: int(m.group(i + 1)) for i, k in enumerate(KEYS)} if m else None
