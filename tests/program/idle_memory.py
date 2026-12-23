#!/usr/bin/env python3
"""program_idle_memory: a node holds in memory what it uses, not what it could.

    python3 -I idle_memory.py GAZPACHO_TEST WORK_DIR

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

A host and a member start (no chain, their storage unlocked, the locked
watcher started and stopped at the unlock as in every run) and sit idle.
Each process's peak memory (VmHWM) must be at most IDLE_HWM_KB.

Why: program_big_factory (nightly) bounds every process of a factory at 64 MiB
(rev306a L3). On 2026-12-20 every process, idle or not, peaked at 88 MB, 85 MB
of it before any lobby: two blocks the program keeps for its whole run were
made resident in full whether used or not, the locked watcher's channel files
(19.3 MB under the ladder profile, cleared in full at every stop) and the exit
engines' table (19.9 MB, zeroed in full at the first start). Fixed, an idle
node peaks at 44 to 48 MB (Release, gcc 13, 2026-12-21): the signing engine's
own state (15.8 MB, set at start) and the channel part's (2.1 MB), the
transport, the wallet and the libraries. IDLE_HWM_KB leaves about 8 MB above
that; either block made resident again passes it by about 10 MB. This check
runs in seconds and needs no node, so the per-pull-request runs and the
mutation runners see a regression the nightly ramp would find only at night.

Not registered in sanitizer builds, whose shadow memory is not the program's.
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lobby  # noqa: E402
from gzp_harness import Checks  # noqa: E402

IDLE_HWM_KB = 56 * 1024
check = Checks()
lobby.check = check


def hwm_kb(proc):
    """VmHWM of a running process in kB, or 0 when it cannot be read."""
    try:
        with open("/proc/%d/status" % proc.p.pid) as f:
            m = re.search(r"^VmHWM:\s+(\d+)", f.read(), re.M)
        return int(m.group(1)) if m else 0
    except OSError:
        return 0


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    exe, work = sys.argv[1], sys.argv[2]
    if not os.path.exists("/proc/self/status"):
        print("SKIP: no /proc (VmHWM is read from /proc/PID/status)")
        return 77
    w = lobby.World(exe, work, "idle")
    try:
        h = w.host()
        if not check(lobby.started(h) and w.hkey is not None, "the host starts"):
            return check.result("program_idle_memory", w.logs)
        m = w.member("m1")
        if not check(lobby.started(m), "the member starts"):
            return check.result("program_idle_memory", w.logs)
        # The unlock stopped the locked watcher in both (its stop is what cleared its files in full).
        for p in (h, m):
            check(p.wait_for(r"lwatch state=", timeout=10) is not None, "%s: the locked watcher ran and stopped" % p.name)
        time.sleep(2)   # idle: timers, the member's connection, the API
        for p in (h, m):
            kb = hwm_kb(p)
            # Kills mem-lw-stop-clears-all, mem-exit-block-zeroed and mem-blocks-written.
            check(0 < kb <= IDLE_HWM_KB, "%s: an idle node's peak memory at most %d kB (%d kB)" % (p.name, IDLE_HWM_KB, kb))
    finally:
        w.stop()
    return check.result("program_idle_memory", w.logs)


if __name__ == "__main__":
    sys.exit(main())
