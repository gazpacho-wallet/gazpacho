#!/usr/bin/env python3
"""DG-T1's planted-bypass mutants (spec/diagnostics.md 6.5, 16): the checks
of diag_trace.py must fail for the failure they exist to find.

    python3 -I diag_bypass.py PATH_TO_GAZPACHO_TEST WORK_DIR

A host and a member exchange test pings on loopback with the diagnostic mode
on, three times:

  A. nothing planted: the batch and frame checks pass on both sides (so the
     failures below come from the plants alone);
  B. the host queues one factory message straight to the transport, below
     gzp_net_send (test command bypass-send): the host's frame log holds one
     frame out with no net.send, and the frame check names exactly that
     one; the member's side, which traced what it received, stays clean;
  C. the host appends one journal batch without do_save (bypass-save): the
     journal file holds one batch with no journal.batch stored, and the
     batch check names exactly that batch.
"""
import os
import shutil
import signal
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, Proc, kill_all, peer_id  # noqa: E402
import diag_trace  # noqa: E402

check = Checks()
COMMON = ["--no-chain", "--no-interface", "--diagnostics=on", "--reconnect-ms", "100", "--max-per-address", "0",
          "--test-pings", "6", "--test-ping-ms", "40", "--test-commands", "--test-frame-log", "1"]


class Recorder(Checks):
    """The checks of diag_trace.py, run on a mutant: their failures kept, not counted."""

    def __call__(self, cond, what):
        print(("  ok   " if cond else "  fail ") + what, flush=True)
        if not cond:
            self.failures.append(what)
        return cond


def run(exe, work, name, plant):
    """One host and one member; `plant` is the host's test command(s) sent after the pings.
    The DG-T1 checks' failures per side, or None if the run itself did not go through."""
    logs = os.path.join(work, name, "logs")
    os.makedirs(logs)
    hdir, mdir = os.path.join(work, name, "host"), os.path.join(work, name, "m")
    procs = []
    try:
        h = Proc(name + "-host", [exe, "--data-dir", hdir, "--role", "host", "--listen", "127.0.0.1:0",
                                  "--name", "host"] + COMMON, logs, stdin=True)
        procs.append(h)
        k = h.wait_for(r"host key=([0-9a-f]{66})")
        port = h.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
        if not (k and port):
            check(False, "%s: the host starts" % name)
            return None
        hkey = k.group(1)
        m = Proc(name + "-m", [exe, "--data-dir", mdir, "--role", "member", "--name", "m", "--connect",
                               "%s@127.0.0.1:%s" % (hkey, port.group(1))] + COMMON, logs, stdin=True)
        procs.append(m)
        mk = m.wait_for(r"member key=([0-9a-f]{66})")
        mkey = mk.group(1) if mk else ""
        if not check(m.wait_for(r"pings-done peer=%s n=6" % peer_id(hkey), timeout=30) is not None,
                     "%s: the member's pings are answered" % name):
            return None
        for line, done in plant:
            at = h.mark()
            h.send(line)
            check(h.wait_for(done, timeout=10, start=at) is not None, "%s: the host ran %r" % (name, line))
        time.sleep(1.5)   # the planted frame delivered, and every writer flushed
        for p in (m, h):
            p.p.send_signal(signal.SIGTERM)
        for p in (m, h):
            check(p.exit_code(20) == 0, "%s: %s stops cleanly" % (name, p.name))
        rec = Recorder()
        diag_trace.check = rec
        got = {}
        for side, folder, proc in (("host", hdir, h), ("m", mdir, m)):
            rec.failures = []
            entries = diag_trace.compare(side, folder, exe, [hkey, mkey], 1)
            runs = diag_trace.runs_in_order(entries)
            if runs:
                diag_trace.check_frames(side, entries, runs[0], proc)
            got[side] = list(rec.failures)
        rec.failures = []
        diag_trace.check_between("host", [h], peer_id(hkey), "m", [m], peer_id(mkey), 2)
        diag_trace.check_between("m", [m], peer_id(mkey), "host", [h], peer_id(hkey), 2)
        got["between"] = list(rec.failures)
        diag_trace.check = check
        return got
    finally:
        diag_trace.check = check
        kill_all(procs)


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    a = run(exe, work, "A", [])
    check(a == {"host": [], "m": [], "between": []},
          "A: nothing planted: every DG-T1 check passes on both sides (%s)" % a)
    b = run(exe, work, "B", [("bypass-send 1001", r"bypass-sent kind=1001 ok=1")])
    check(b is not None and len(b["host"]) == 1 and
          b["host"][0].startswith("host: every frame of the transport's log is exactly one trace entry (1 missing;"),
          "B: a message queued below gzp_net_send fails the host's frame check, for that one frame only (%s)"
          % (b and b["host"]))
    check(b is not None and b["m"] == [] and b["between"] == [],
          "B: the member traced what it received; nothing else fails (%s)" % ((b and (b["m"], b["between"])),))
    c = run(exe, work, "C", [("bypass-save", r"bypass-saved incarnation=\d+ sequence=\d+ rc=0")])
    check(c is not None and len(c["host"]) == 1 and
          c["host"][0].startswith("host: every batch in the journal file is in the trace, but for the killed run's "
                                  "last ones (1 of "),
          "C: a batch appended without do_save fails the host's batch check, for that one batch only (%s)"
          % (c and c["host"]))
    check(c is not None and c["m"] == [] and c["between"] == [],
          "C: nothing else fails (%s)" % ((c and (c["m"], c["between"])),))
    return check.result("program_diag_bypass", work)


if __name__ == "__main__":
    sys.exit(main())
