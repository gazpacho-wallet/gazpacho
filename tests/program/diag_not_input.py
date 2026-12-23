#!/usr/bin/env python3
"""DG-T14, the trace is not an input (spec/diagnostics.md 16).

    python3 -I diag_not_input.py PATH_TO_GAZPACHO_TEST WORK_DIR

A host and a member exchange test pings on loopback with the diagnostic mode
on, and stop. Their two folders are then copied four times, and in each copy
diag/ is left as it is, deleted, cut (every segment truncated in the middle of
a frame), or replaced (every segment overwritten with random bytes of its own
size). Each copy's host and member run again, the same way, and stop.

Across the four second runs:
  1. both processes start, reach ready under incarnation 2 and stop cleanly;
  2. the records the second run appended to each journal file are the same,
     type by type and count by count;
  3. the factory messages each process sent and received (its transport frame
     log, below the trace) are the same, kind by kind and count by count;
  4. the engine.action kinds of each process's second run are the same;
  5. the second run is traced: its trace reads back, and a damaged earlier
     segment is counted as unreadable or simply missing, never fatal.
"""
import collections
import os
import shutil
import signal
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, Proc, dump_journal, kill_all, peer_id  # noqa: E402
import diag_trace  # noqa: E402

check = Checks()
diag_trace.check = check
PINGS = 8
COMMON = ["--no-chain", "--no-interface", "--diagnostics=on", "--reconnect-ms", "100", "--max-per-address", "0",
          "--test-pings", str(PINGS), "--test-ping-ms", "40", "--test-frame-log", "1"]
KEEPALIVE = {16, 17, 18, 19}   # init, error, ping, pong: the transport's own, timing-dependent


def run_pair(exe, base, logs, tag):
    """One host and one member on the folders under base; their Procs after a clean stop, or None."""
    procs = []
    try:
        h = Proc(tag + "-host", [exe, "--data-dir", os.path.join(base, "host"), "--role", "host", "--listen",
                                 "127.0.0.1:0", "--name", "host"] + COMMON, logs)
        procs.append(h)
        k = h.wait_for(r"host key=([0-9a-f]{66})")
        port = h.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
        if not (k and port):
            return None
        m = Proc(tag + "-m", [exe, "--data-dir", os.path.join(base, "m"), "--role", "member", "--name", "m",
                              "--connect", "%s@127.0.0.1:%s" % (k.group(1), port.group(1))] + COMMON, logs)
        procs.append(m)
        if m.wait_for(r"pings-done peer=%s n=%d" % (peer_id(k.group(1)), PINGS), timeout=30) is None:
            return None
        time.sleep(1.0)
        for p in (m, h):
            p.p.send_signal(signal.SIGTERM)
        codes = [p.exit_code(20) for p in (m, h)]
        return (h, m) if codes == [0, 0] else None
    finally:
        kill_all(procs)


def damage(folder, how):
    d = os.path.join(folder, "diag")
    if how == "deleted":
        shutil.rmtree(d)
        return
    for n in sorted(os.listdir(d)):
        p = os.path.join(d, n)
        if not n.endswith(".gzt"):
            continue
        size = os.path.getsize(p)
        if how == "cut":
            with open(p, "r+b") as f:
                f.truncate(max(1, size // 2 + 3))
        elif how == "replaced":
            with open(p, "wb") as f:
                f.write(os.urandom(size))


def second_run_records(folder, exe):
    j = dump_journal(folder, exe)
    return collections.Counter(r[0] for e in j if e[0] == "BTCH" and e[1] == 2 for r in e[3])


def factory_frames(proc):
    return collections.Counter((d, t) for d, _, t, _ in diag_trace.frame_log(proc) if t not in KEEPALIVE)


def actions(folder, exe):
    code, entries, stats = diag_trace.diag_dump(exe, folder)
    runs = diag_trace.runs_in_order(entries)
    last = runs[-1] if runs else None
    return (code, len(runs), stats,
            collections.Counter(e["action"] for e in entries if e["run"] == last and e["type"] == "engine.action"))


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    first = os.path.join(work, "first")
    os.makedirs(first)
    if not check(run_pair(exe, first, logs, "first") is not None, "the first run: pings answered, clean stops"):
        return check.result("program_diag_not_input", logs)
    got = {}
    for how in ("intact", "deleted", "cut", "replaced"):
        base = os.path.join(work, how)
        shutil.copytree(first, base)
        if how != "intact":
            for who in ("host", "m"):
                damage(os.path.join(base, who), how)
        pair = run_pair(exe, base, logs, how)
        if not check(pair is not None, "%s: the second run: pings answered, both stop cleanly" % how):
            continue
        h, m = pair
        check(h.count(r"ready incarnation=2\b") == 1 and m.count(r"ready incarnation=2\b") == 1,
              "%s: both start under incarnation 2" % how)
        got[how] = {}
        for who, proc in (("host", h), ("m", m)):
            folder = os.path.join(base, who)
            code, nruns, stats, acts = actions(folder, exe)
            unreadable = int(stats.get("unreadable", "-1"))
            check(code == 0 and sum(acts.values()) > 0 and
                  (unreadable == 0 if how in ("intact", "deleted") else unreadable >= 0),
                  "%s %s: the second run is traced and reads back (%d runs, %s)" % (how, who, nruns, stats))
            got[how][who] = (second_run_records(folder, exe), factory_frames(proc), acts)
    base = got.get("intact")
    for how in ("deleted", "cut", "replaced"):
        if not base or how not in got:
            continue
        for who in ("host", "m"):
            rec0, fr0, ac0 = base[who]
            rec, fr, ac = got[how][who]
            check(rec == rec0 and sum(rec0.values()) > 0,
                  "%s %s: the second run's journal records are the same as with diag/ intact (%s vs %s)" %
                  (how, who, dict(rec), dict(rec0)))
            check(fr == fr0 and sum(fr0.values()) > 0,
                  "%s %s: the same factory messages sent and received (%s vs %s)" % (how, who, dict(fr), dict(fr0)))
            check(ac == ac0, "%s %s: the same engine actions (%s vs %s)" % (how, who, dict(ac), dict(ac0)))
    return check.result("program_diag_not_input", logs)


if __name__ == "__main__":
    sys.exit(main())
