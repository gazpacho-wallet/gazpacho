#!/usr/bin/env python3
"""program_slice2_switches (docs/SLICE-2-PLAN.md, SL2-E4): Slice 2's test
switches, in gazpacho-test. (The release build's refusal of each is in
release_build.py, with their names in its TEST_STRINGS.)

    python3 -I slice2_switches.py PATH_TO_GAZPACHO_TEST WORK_DIR

  1. --test-kill-after-send KIND:M acts. A member sends six test pings; the
     host answers each (kind 32767) after saving its ping record.
     a. Without the switch, the member has six answers and the host's
        journal six ping records (the control: what the switch changes).
     b. With --test-kill-after-send 32767:2 the host exits with the test
        code (70) right after its second answer: the member has exactly two
        answers (the second answer reached it), and the host's journal holds
        exactly the two ping records saved before them: nothing written after
        the kill point, though more pings came.
     c. Restarted on its folder without the switch, the host answers the
        rest: six in all at the member, six distinct ping records.
     d. Its value is checked: KIND:M, both decimal, kind 1 to 65534, M from 1.
  2. The payment switches, kept for the payment engine (switches2.h): each is
     taken in its role and announced at the start as not acting yet
     ("test-switch name=.. value=.. acts=no why=no-payment-engine"), with its
     value; in the other role it is refused (exit 2) before any folder is
     made; a bad value is refused. When the engine reads them (acts=yes),
     this test fails until each gets its outcome test here.
"""
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, Proc, dump_journal, kill_all, ping_payloads, run  # noqa: E402

check = Checks()
PINGS = 6

# (switch, value or None, role it is for, a bad value or None)
PAYMENT_SWITCHES = (
    ("--test-final-cltv-short", "1", "member", "0"),
    ("--test-host-accept-short-delta", "5", "host", "0"),
    ("--test-host-no-remove", None, "host", None),
    ("--test-host-publish-revoked", "3", "host", "-1"),
    ("--test-payee-hold", None, "member", None),
    ("--test-payer-claim-timeout", None, "member", None),
)


FAKE_HOST = "02" + "11" * 32 + "@127.0.0.1:9"   # a member's --connect that leads nowhere


def host_args(exe, folder, *extra, port=0):
    return [exe, "--data-dir", folder, "--role", "host", "--listen", "127.0.0.1:%d" % port, "--no-chain",
            "--no-interface", "--name", "host"] + list(extra)


def role_args(role):
    return ["--listen", "127.0.0.1:0"] if role == "host" else ["--connect", FAKE_HOST, "--reconnect-ms", "100000"]


def ping_case(exe, work, logs, procs):
    def world(tag, *host_extra):
        hdir = os.path.join(work, tag + "-host")
        h = Proc(tag + "-host", host_args(exe, hdir, *host_extra), logs)
        procs.append(h)
        k = h.wait_for(r"host key=([0-9a-f]{66})")
        port = h.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
        if not (k and port):
            return None, None, hdir
        m = Proc(tag + "-m", [exe, "--data-dir", os.path.join(work, tag + "-m"), "--role", "member", "--name", "m",
                              "--no-chain", "--no-interface", "--reconnect-ms", "100",
                              "--connect", "%s@127.0.0.1:%s" % (k.group(1), port.group(1)),
                              "--test-pings", str(PINGS), "--test-ping-ms", "50"], logs)
        procs.append(m)
        return h, m, hdir

    # a. the control
    h, m, hdir = world("control")
    check(m is not None and m.wait_for(r"pings-done", timeout=30) is not None, "1a: without the switch every ping is answered")
    if h:
        h.stop()
        check(m.count(r"pong peer=") == PINGS and len(set(ping_payloads(dump_journal(hdir, exe)))) == PINGS,
              "1a: %d answers at the member, %d ping records in the host's journal" % (PINGS, PINGS))
    if m:
        m.stop()

    # b. the kill point
    h, m, hdir = world("kill", "--test-kill-after-send", "32767:2")
    if not check(h is not None and m is not None, "1b: the host and member start"):
        return
    check(h.wait_for(r"test-kill-after-send armed kind=32767 n=2") is not None, "1b: the switch is announced")
    code = h.exit_code(30)
    check(code == 70, "1b: the host exits with the test code right after its second answer (exit %s)" % code)
    check(h.find(r"test-kill-after-send sent kind=32767 n=2 peer=")[0] is not None and
          h.find(r"test-kill-after-send exit why=(closed|send-time)")[0] is not None,
          "1b: it says which send and why it left")
    time.sleep(1)
    pongs = m.count(r"pong peer=")
    check(pongs == 2, "1b: the member has exactly the two answers sent (%d)" % pongs)
    saved = ping_payloads(dump_journal(hdir, exe))
    check(len(saved) == 2, "1b: the host's journal holds exactly the two pings saved before them, nothing after (%d: %s)"
          % (len(saved), saved))
    check(h.count(r"save-failed") == 0, "1b: no save failed: the later ones were held, not tried")

    # c. the restart
    port = h.find(r"listening address=127\.0\.0\.1:(\d+)")[1].group(1)
    h2 = Proc("kill-host-2", host_args(exe, hdir, port=int(port)), logs)
    procs.append(h2)
    check(m.wait_for(r"pings-done", timeout=60) is not None, "1c: restarted without the switch, the host answers the rest")
    h2.stop()
    m.stop()
    saved = set(ping_payloads(dump_journal(hdir, exe)))
    check(len(saved) == PINGS, "1c: %d distinct ping records in the host's journal (%d)" % (PINGS, len(saved)))

    # d. its value
    for bad in ("32767", "0:1", "65535:1", "32767:0", "x:1", "32767:", ":2", "32767:2x", "1234567:1"):
        folder = os.path.join(work, "bad")
        code, out = run(exe, *host_args(exe, folder, "--test-kill-after-send", bad)[1:])
        check(code == 2 and "bad argument: --test-kill-after-send" in out and not os.path.exists(folder),
              "1d: --test-kill-after-send %s refused (exit %s)" % (bad, code))


def payment_switches(exe, work, logs, procs):
    for sw, val, role, bad in PAYMENT_SWITCHES:
        args = [sw] + ([val] if val is not None else [])
        folder = os.path.join(work, "sw" + sw.replace("-", "_"))
        p = Proc("sw" + sw, [exe, "--data-dir", folder, "--role", role, "--name", role[0], "--no-chain",
                             "--no-interface"] + role_args(role) + args, logs)
        procs.append(p)
        m = p.wait_for(r"test-switch name=(\S+) value=(-?\d+) acts=(\w+) why=(\S+)", timeout=30)
        check(m is not None and m.group(1) == sw and m.group(2) == (val or "1"),
              "2: %s is taken by a %s and announced with its value" % (sw, role))
        check(m is not None and m.group(3) == "no" and m.group(4) == "no-payment-engine",
              "2: %s says it does not act yet (no payment engine); once it acts, give it its outcome test here" % sw)
        check(p.wait_for(r"ready incarnation=", timeout=30) is not None, "2: with %s the program starts as usual" % sw)
        p.stop()
        other = "member" if role == "host" else "host"
        ofolder = folder + "-other"
        code, out = run(exe, "--data-dir", ofolder, "--role", other, "--no-chain", "--no-interface",
                        *role_args(other), *args)
        check(code == 2 and ("are for a %s" % role) in out and not os.path.exists(ofolder),
              "2: %s refused for a %s (exit %s)" % (sw, other, code))
        if bad is not None:
            code, out = run(exe, "--data-dir", ofolder, "--role", role, "--no-chain", "--no-interface",
                            *role_args(role), sw, bad)
            check(code == 2 and ("bad argument: %s" % sw) in out and not os.path.exists(ofolder),
                  "2: %s %s refused (exit %s)" % (sw, bad, code))


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs = []
    try:
        ping_case(exe, work, logs, procs)
        payment_switches(exe, work, logs, procs)
    finally:
        kill_all(procs)
    return check.result("program_slice2_switches", logs)


if __name__ == "__main__":
    sys.exit(main())
