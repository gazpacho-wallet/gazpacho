#!/usr/bin/env python3
"""The diagnostic mode's overhead (spec/diagnostics.md DG-T6; slow, nightly).

    python3 -I diag_overhead.py PATH_TO_GAZPACHO_TEST WORK_DIR [ROUNDS]

A host and a member exchange test pings over loopback, ROUNDS times (default
5) with --diagnostics=off and as many with --diagnostics=on, alternating so
that the machine's load falls on both alike. Each process prints, at its
stop (test build), the time its steps took with their hooks and the time
its journal appends took with their syncs and hooks ("diag-overhead"). The
median over the rounds, per step and per append, with the mode on must be
within 5 % of the mode off; a run whose steps are too few to measure fails.
"""
import os
import shutil
import signal
import statistics
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, Proc, kill_all  # noqa: E402

check = Checks()
PINGS = 200
COMMON = ["--no-chain", "--no-interface", "--handshake-ms", "3000", "--recv-ms", "3000", "--send-ms", "3000",
          "--reconnect-ms", "100", "--max-per-address", "0", "--test-pings", str(PINGS), "--test-ping-ms", "5"]


def one(exe, work, logs, mode, n):
    """(per-step us, per-append us) summed over both processes, or None."""
    tag = "%s%d" % (mode, n)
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
        for p in (h, m):
            p.wait_for(r"pings-done", timeout=60)
        time.sleep(0.5)
        steps = step_us = saves = save_us = 0
        for p in (m, h):
            p.p.send_signal(signal.SIGTERM)
            p.exit_code(30)
            o = p.find(r"diag-overhead steps=(\d+) step_us=(\d+) saves=(\d+) save_us=(\d+)")[1]
            if not o:
                return None
            steps += int(o.group(1))
            step_us += int(o.group(2))
            saves += int(o.group(3))
            save_us += int(o.group(4))
        if steps < 100 or saves < 20:
            return None
        return step_us / steps, save_us / saves
    finally:
        kill_all(procs)
        shutil.rmtree(hdir, ignore_errors=True)
        shutil.rmtree(mdir, ignore_errors=True)


def main():
    if len(sys.argv) not in (3, 4):
        print(__doc__)
        return 2
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    rounds = int(sys.argv[3]) if len(sys.argv) == 4 else 5
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    res = {"off": [], "on": []}
    for n in range(rounds):
        for mode in ("off", "on"):
            r = one(exe, work, logs, mode, n)
            check(r is not None, "round %d, mode %s: measured (%s)" % (n, mode, r))
            if r:
                res[mode].append(r)
    if res["off"] and res["on"]:
        off_step = statistics.median(x[0] for x in res["off"])
        on_step = statistics.median(x[0] for x in res["on"])
        off_save = statistics.median(x[1] for x in res["off"])
        on_save = statistics.median(x[1] for x in res["on"])
        print("overhead: step %.1f -> %.1f us, append %.1f -> %.1f us" % (off_step, on_step, off_save, on_save))
        check(on_step <= off_step * 1.05,
              "engine time per step with the mode on within 5 %% (%.1f us off, %.1f us on)" % (off_step, on_step))
        check(on_save <= off_save * 1.05,
              "journal append and sync time with the mode on within 5 %% (%.1f us off, %.1f us on)" %
              (off_save, on_save))
    return check.result("diag_overhead", logs)


if __name__ == "__main__":
    sys.exit(main())
