#!/usr/bin/env python3
"""Test for tools/slice1-run.py's sign-in again after the idle sign-out, with no program and no chain.

    python3 -I tests/tools/test_slice1_run.py

The API run signs a party in again on 401 not_signed_in only when the idle rule ended its session:
the session's idle_sign_out_at (GET /session, read after every sign-in) has passed, and the
program's log has a new "api session N signed out (idle)" line. Any other 401 fails the run. Also:
--idle-ms is refused off regtest and below its floor. Standard library only.
"""
import importlib.util
import os
import subprocess
import sys
import tempfile
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(os.path.dirname(os.path.dirname(HERE)), "tools", "slice1-run.py")

spec = importlib.util.spec_from_file_location("slice1_run", TOOL)
s1 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(s1)

failures = []


def check(cond, what):
    print("%s %s" % ("ok  " if cond else "FAIL", what))
    if not cond:
        failures.append(what)


class FakeParty(s1.Party):
    """A Party with no process: call() answers from a script, sign_in() is counted."""

    def __init__(self, answers, idle_at, lines=()):
        self.name, self.log = "m1", self.logged
        self.passphrase, self.session, self.sign_ins = "a test passphrase", "tok", 0
        self.idle_at, self.idle_seen, self.idle_line_wait = idle_at, 0, 0.2
        self.lines, self.cv = list(lines), threading.Condition()
        self.answers, self.calls, self.signed_in, self.logs = list(answers), [], 0, []

    def logged(self, line):
        self.logs.append(line)

    def call(self, method, path, body=None):
        self.calls.append((method, path))
        return self.answers.pop(0)

    def sign_in(self, passphrase):
        self.signed_in += 1
        self.session = "tok2"


IDLE_LINE = "2026-12-04T01:00:00Z api session 3 signed out (idle)"
NOT_SIGNED_IN = (401, {"code": "not_signed_in", "message": "Not signed in.", "field": None, "params": None})


def raises(fn):
    try:
        fn()
    except RuntimeError as e:
        return str(e)
    return None


def main():
    now = s1.time.time()

    # the rule itself; idle_sign_out_at is in whole seconds, rounded down
    check(not s1.idle_sign_in_due(None, now), "no idle time known: never due")
    check(not s1.idle_sign_in_due(int(now) + 60, now), "a minute before the idle time: not due")
    check(not s1.idle_sign_in_due(int(now) + 2, now), "two seconds before: not due")
    check(s1.idle_sign_in_due(int(now), now), "at the idle time: due")
    check(s1.idle_sign_in_due(int(now) - 600, now), "after it: due")
    check(s1.idle_lines("") == 0, "no line, no idle sign-out")
    check(s1.idle_lines("\n".join([IDLE_LINE, "api session 4 signed out (revoked)", "api session 5 signed out (idle)"])) == 2,
          "only the idle lines are counted")

    # an idle sign-out: the time has passed and the log says so; signed in once, the call sent again
    p = FakeParty([NOT_SIGNED_IN, (200, {"stage": "active"})], int(now) - 5, [IDLE_LINE])
    j = p.ok("GET", "/lobbies/x")
    check(j == {"stage": "active"} and p.signed_in == 1 and p.sign_ins == 1, "idle sign-out: signed in again, call repeated")
    check(p.calls == [("GET", "/lobbies/x"), ("GET", "/lobbies/x")], "the same call, twice")
    check(any("idle rule" in x for x in p.logs) and not any("no reason given" in x for x in p.logs),
          "the log names the idle rule, not an empty reason")
    check(not any(p.passphrase in x for x in p.logs), "the passphrase is not logged")

    # signed out before the idle time: revoked, replaced or ended early; the run fails, no sign-in
    p = FakeParty([NOT_SIGNED_IN], int(now) + 300, [IDLE_LINE])
    e = raises(lambda: p.ok("GET", "/lobbies/x"))
    check(e is not None and "before its idle sign-out time" in e and p.signed_in == 0, "a 401 before the idle time fails")
    check(e is not None and p.passphrase not in e, "the error does not hold the passphrase")

    # no idle time known (no GET /session since the sign-in): fails
    p = FakeParty([NOT_SIGNED_IN], None, [IDLE_LINE])
    check(raises(lambda: p.ok("GET", "/status")) is not None and p.signed_in == 0, "no idle time known: a 401 fails")

    # the time has passed, but the program logged no idle end: fails
    p = FakeParty([NOT_SIGNED_IN], int(now) - 5, ["api session 3 signed out (revoked)"])
    e = raises(lambda: p.ok("GET", "/status"))
    check(e is not None and "signed out (idle)" in e and p.signed_in == 0, "no idle line in the log: fails")

    # a second sign-out needs a second line: one line heals one sign-out only
    p = FakeParty([NOT_SIGNED_IN, (200, {}), NOT_SIGNED_IN], int(now) - 5, [IDLE_LINE])
    p.ok("GET", "/status")
    p.idle_at = int(now) - 1
    e = raises(lambda: p.ok("GET", "/status"))
    check(e is not None and p.signed_in == 1, "the same idle line is not counted twice")

    # the line can come a moment after the 401 (the program writes it from its idle tick)
    p = FakeParty([NOT_SIGNED_IN, (200, {})], int(now) - 5)
    p.idle_line_wait = 5

    def late():
        with p.cv:
            p.lines.append(IDLE_LINE)
            p.cv.notify_all()
    threading.Timer(0.5, late).start()
    check(raises(lambda: p.ok("GET", "/status")) is None and p.signed_in == 1, "a line written just after the 401 counts")

    # a 401 with another code, or a 403, is never healed
    p = FakeParty([(401, {"code": "words_check_failed"})], int(now) - 5, [IDLE_LINE])
    check(raises(lambda: p.ok("GET", "/status")) is not None and p.signed_in == 0, "another 401 code fails")
    p = FakeParty([(423, {"code": "wallet_locked"})], int(now) - 5, [IDLE_LINE])
    check(raises(lambda: p.ok("GET", "/status")) is not None and p.signed_in == 0, "a locked wallet fails")

    # --idle-ms: regtest only, and at least its floor
    with tempfile.TemporaryDirectory() as d:
        for argv, what in ((["--chain", "regtest", "--idle-ms", str(s1.IDLE_MS_MIN - 1)], "below the floor"),
                           (["--chain", "regtest", "--idle-ms", "1000"], "1000 ms"),
                           (["--chain", "signet", "--idle-ms", str(s1.IDLE_MS_MIN)], "on signet")):
            r = subprocess.run([sys.executable, "-I", TOOL, "--program", "/bin/true", "--out", os.path.join(d, "o")] + argv,
                               capture_output=True, text=True, timeout=60)
            check(r.returncode == 2 and "--idle-ms" in r.stderr and str(s1.IDLE_MS_MIN) in r.stderr,
                  "--idle-ms refused %s (exit %d)" % (what, r.returncode))
            check(not os.path.exists(os.path.join(d, "o")), "nothing written when refused (%s)" % what)

    print("%d failed" % len(failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
