#!/usr/bin/env python3
"""The diagnostic mode's timed choice across a restart (spec/diagnostics.md
3.1 rule 2; docs/notes/diag-explain.md 10.2, 10.3, 10.5; register row 415).

    python3 -I diag_timed.py PATH_TO_GAZPACHO_TEST WORK_DIR

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

One host data folder on the journal stand-in (--test-standin-store, whose
plain file lets the test rewrite a record and its hash), started again and
again:

  1. PATCH mode 1h is saved as diag_mode (state 1, its times, this run's
     incarnation) before the answer;
  2. a restart mid-window: on, source person, the same until; the record
     written again with the new incarnation;
  3. a corrupt record (state 7): the program starts, the choice is not kept
     (fail toward off: the build default decides);
  4. a record whose incarnation is not the start just before: ignored, and
     cleared;
  5. a wall clock behind the moment of choosing: off, whatever the build
     default;
  6. an until that has passed: not kept, and cleared;
  7. PATCH off: the record cleared; the next start has no timed choice;
  8. a run started with --diagnostics=off: off, and the record cleared;
  9. a choice kept by a restart with seconds left ends at its time limit
     within that run.
"""
import hashlib
import os
import signal
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, Proc, kill_all, parse_journal  # noqa: E402
from diag_trace import free_port, socket_call  # noqa: E402

check = Checks()
REC = 0x000d0027
LIMIT_MS = 600000  # --test-diag-limit-ms: "1h" lasts ten minutes here


def tlv(fields):
    out = b""
    for t, v in fields:
        out += bytes([t, len(v)]) + v
    return out


def record(state, set_at, until, duration, inc):
    return tlv([(2, bytes([state])), (4, struct.pack(">Q", set_at)), (6, struct.pack(">Q", until)),
                (8, struct.pack(">Q", duration)), (10, struct.pack(">Q", inc))])


def parse_record(b):
    f, p = {}, 0
    while p + 2 <= len(b):
        t, ln = b[p], b[p + 1]
        f[t] = b[p + 2:p + 2 + ln]
        p += 2 + ln
    return {"state": f[2][0], "set_at": struct.unpack(">Q", f[4])[0], "until": struct.unpack(">Q", f[6])[0],
            "duration": struct.unpack(">Q", f[8])[0], "inc": struct.unpack(">Q", f[10])[0]}


def journal(folder):
    return parse_journal(os.path.join(folder, "journal.standin"))


def last_record(folder):
    recs = [parse_record(r[1]) for e in journal(folder) if e[0] == "BTCH" for r in e[3] if r[0] == REC]
    return recs[-1] if recs else None


def last_incarnation(folder):
    incs = [e[1] for e in journal(folder) if e[0] == "INCN"]
    return incs[-1] if incs else 0


def rewrite_last(folder, new_bytes):
    """The last diag_mode record's bytes replaced (the same length), its entry's hash made again."""
    path = os.path.join(folder, "journal.standin")
    with open(path, "rb") as f:
        data = bytearray(f.read())
    off, where = 16, None
    while off + 8 <= len(data):
        tag, ln = struct.unpack(">II", data[off:off + 8])
        if tag == 0x42544348:
            body = off + 8
            n = struct.unpack(">I", data[body + 16:body + 20])[0]
            p = body + 20
            for _ in range(n):
                t, rl = struct.unpack(">II", data[p:p + 8])
                if t == REC:
                    where = (off, ln, p + 8, rl)
                p += 8 + rl
        off += 8 + ln + 32
    assert where and where[3] == len(new_bytes), "no diag_mode record of that length"
    eoff, eln, roff, rl = where
    data[roff:roff + rl] = new_bytes
    data[eoff + 8 + eln:eoff + 8 + eln + 32] = hashlib.sha256(bytes(data[eoff:eoff + 8 + eln])).digest()
    with open(path, "wb") as f:
        f.write(data)


class Run:
    def __init__(self, exe, folder, logs, name, *extra):
        self.folder = folder
        self.p = Proc(name, [exe, "--data-dir", folder, "--role", "host", "--listen", "127.0.0.1:0", "--name", "dt",
                             "--no-chain", "--test-standin-store", "--test-diag-limit-ms", str(LIMIT_MS),
                             "--interface-port", str(free_port())] + list(extra), logs)
        self.up = self.p.wait_for(r"listening address") is not None

    def call(self, method, body=None):
        return socket_call(self.folder, os.environ["XDG_RUNTIME_DIR"], method, "/settings/diagnostics", body)

    def settings(self):
        return self.call("GET")[1]

    def stop(self):
        self.p.p.send_signal(signal.SIGTERM)
        return self.p.exit_code(30) == 0


def main():
    exe, work = sys.argv[1], sys.argv[2]
    os.makedirs(work, exist_ok=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs, exist_ok=True)
    runtime = os.path.join(work, "runtime")
    os.makedirs(runtime, mode=0o700, exist_ok=True)
    os.environ["XDG_RUNTIME_DIR"] = runtime
    folder = os.path.join(work, "host")
    procs = []

    def start(name, *extra):
        r = Run(exe, folder, logs, name, *extra)
        procs.append(r.p)
        check(r.up, "%s: the program starts" % name)
        return r

    def not_kept(name, g):
        return g.get("source") != "person" and g.get("until") is None

    try:
        # 1. the choice saved before the answer
        r = start("r1")
        t0 = int(time.time() * 1000)
        c1, g1 = r.call("PATCH", {"mode": "1h"})
        until1 = g1.get("until")
        check(c1 == 200 and g1.get("on") is True and g1.get("source") == "person" and until1 is not None and
              abs(until1 * 1000 - (t0 + LIMIT_MS)) < 5000, "1h: on, a person's, until in ten minutes (%s %s)" % (c1, g1))
        check(r.stop(), "r1: stops cleanly")
        rec, inc1 = last_record(folder), last_incarnation(folder)
        check(rec is not None and rec["state"] == 1 and rec["inc"] == inc1 and rec["duration"] == LIMIT_MS and
              rec["until"] == rec["set_at"] + LIMIT_MS and rec["until"] // 1000 == until1,
              "1h: diag_mode saved with its times and the run's incarnation %d (%s)" % (inc1, rec))

        # 2. a restart mid-window
        r = start("r2")
        g = r.settings()
        check(g.get("on") is True and g.get("source") == "person" and g.get("until") == until1,
              "restart mid-window: still on, a person's, the same until (%s)" % g)
        check(r.p.find(r"diag-mode journal=kept")[0] is not None and
              r.p.find(r"diag-mode saved state=1")[0] is not None,
              "restart mid-window: the record kept, and written again at the start")
        check(r.stop(), "r2: stops cleanly")
        rec2, inc2 = last_record(folder), last_incarnation(folder)
        check(inc2 == inc1 + 1 and rec2["inc"] == inc2 and rec2["state"] == 1 and rec2["until"] == rec["until"] and
              rec2["set_at"] == rec["set_at"], "restart: the record names the new incarnation, same times (%s)" % rec2)

        # 3. a corrupt record: the start goes on, the choice is not kept
        bad = record(1, rec2["set_at"], rec2["until"], rec2["duration"], rec2["inc"])
        bad = bytes([bad[0], bad[1], 7]) + bad[3:]
        rewrite_last(folder, bad)
        r = start("r3")
        g = r.settings()
        check(not_kept("r3", g), "a corrupt record: the program starts, no timed choice (%s)" % g)
        check(r.p.find(r"diag-mode journal=kept")[0] is None, "a corrupt record: nothing kept from it")
        check(r.stop(), "r3: stops cleanly")

        # 4. an incarnation that is not the start just before: ignored, then cleared
        now = int(time.time() * 1000)
        rewrite_last(folder, record(1, now - 1000, now - 1000 + LIMIT_MS, LIMIT_MS, last_incarnation(folder) - 1))
        r = start("r4")
        g = r.settings()
        check(not_kept("r4", g) and r.p.find(r"diag-mode journal=ignored")[0] is not None,
              "a record from before the start just before: ignored (%s)" % g)
        check(r.stop(), "r4: stops cleanly")
        rec4 = last_record(folder)
        check(rec4["state"] == 0, "the ignored record is cleared (%s)" % rec4)

        # 5. the wall clock behind the moment of choosing: off
        now = int(time.time() * 1000)
        rewrite_last(folder, record(1, now + 3600000, now + 3600000 + LIMIT_MS, LIMIT_MS, last_incarnation(folder)))
        r = start("r5")
        g = r.settings()
        check(g.get("on") is False and r.p.find(r"diag-mode journal=clock_behind")[0] is not None,
              "the clock behind the choice: off, whatever the build default (%s)" % g)
        check(r.stop(), "r5: stops cleanly")

        # 6. an until that has passed: not kept, cleared
        now = int(time.time() * 1000)
        rewrite_last(folder, record(1, now - 2 * LIMIT_MS, now - LIMIT_MS, LIMIT_MS, last_incarnation(folder)))
        r = start("r6")
        g = r.settings()
        check(not_kept("r6", g) and r.p.find(r"diag-mode journal=kept")[0] is None,
              "a passed until: no timed choice (%s)" % g)
        check(r.stop(), "r6: stops cleanly")
        check(last_record(folder)["state"] == 0, "the passed choice is cleared")

        # 7. off clears it
        r = start("r7")
        c, g = r.call("PATCH", {"mode": "1h"})
        check(c == 200 and g.get("source") == "person", "1h again (%s %s)" % (c, g))
        c, g = r.call("PATCH", {"mode": "off"})
        check(c == 200 and g.get("on") is False, "off: off now (%s %s)" % (c, g))
        check(r.stop(), "r7: stops cleanly")
        check(last_record(folder)["state"] == 0, "off: the record cleared before the answer")
        r = start("r8")
        g = r.settings()
        check(not_kept("r8", g), "after an off, a restart brings no timed choice back (%s)" % g)
        # 8. a run with --diagnostics=off clears a standing choice
        c, g = r.call("PATCH", {"mode": "1h"})
        check(c == 200 and g.get("source") == "person", "1h in r8 (%s %s)" % (c, g))
        check(r.stop(), "r8: stops cleanly")
        r = start("r9", "--diagnostics=off")
        g = r.settings()
        check(g.get("on") is False and r.p.find(r"diag-mode journal=kept")[0] is None,
              "--diagnostics=off decides for its run (%s)" % g)
        check(r.stop(), "r9: stops cleanly")
        check(last_record(folder)["state"] == 0, "the command line's run cleared the stored choice")

        # 9. kept by a restart with seconds left: ends at its limit in that run
        now = int(time.time() * 1000)
        rewrite_last(folder, record(1, now - LIMIT_MS + 6000, now + 6000, LIMIT_MS, last_incarnation(folder)))
        r = start("r10")
        g = r.settings()
        check(g.get("on") is True and g.get("source") == "person", "seconds left: on after the restart (%s)" % g)
        check(r.p.wait_for(r"Diagnostic mode is off: its time limit was reached", timeout=40) is not None,
              "seconds left: off at the time limit within the run")
        g = r.settings()
        check(g.get("on") is False, "seconds left: off afterwards (%s)" % g)
        check(r.stop(), "r10: stops cleanly")
    finally:
        kill_all(procs)
    if check.failures:
        print("FAIL: %d check(s)" % len(check.failures))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
