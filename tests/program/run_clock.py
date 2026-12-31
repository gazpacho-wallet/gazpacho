#!/usr/bin/env python3
"""program_run_clock: the run's clock in the program (program/runclock.h), moved
through the regtest kit's own helper (regtest_kit.py, RunClock). No chain.

    python3 -I run_clock.py PATH_TO_GAZPACHO_TEST WORK_DIR

  1. --test-clock-ahead on signet (the default), testnet4 and mainnet, also with
     --test-regtest given: exit 2 before the data folder is made.
  2. A regtest host. A lobby draft whose deadline is an hour from now can be
     previewed; the clock moved two hours, the same deadline is past: the
     program's clock moved, and the API reads the one the lobby is judged by.
  3. The clock never goes back: a lower value, words that are no number and one
     past the bound are refused and change nothing. Started again by the helper
     (RunClock.restart), the host is still two hours ahead: no wait of its ends
     early.
  4. A program started without the option refuses the command, and the helper
     refuses that program.
  5. Locked, a program follows the clock as well: a member with its locked
     watcher, a member nobody watches for, and a host. Its other test commands
     are refused where nobody watches, and the end of its input does not keep it
     busy.
  6. A program that saw no block (no chain here, beside a node at height 5): the
     helper does not move the clock on, neither at the first step nor in mine().

program_run_clock_regtest (run_clock_regtest.py) has the same helper on real
blocks.
"""
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, Proc, TEST_PASSPHRASE, free_port, kill_all, run  # noqa: E402
from regtest_kit import RunClock  # noqa: E402
from release_build import api  # noqa: E402

check = Checks()


def past(port, session, deadline):
    """Whether the host's preview calls this deadline past (None: no preview)."""
    st, pv = api(port, "POST", "/host/preview", {"name": "x", "target": 3, "minimum": 3, "deadline_at": deadline}, session)
    return "deadline_past" in [p.get("code") for p in pv.get("problems") or []] if st == 200 and pv else None


def host_args(exe, work, port):
    return [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen", "127.0.0.1:0", "--no-chain",
            "--test-regtest", "--interface-port", str(port)]


def signed_in(p, port, what):
    check(p.wait_for(r"listening address=") is not None, "a regtest host starts (%s)" % what)
    for _ in range(10):
        st, s = api(port, "POST", "/session", {"passphrase": TEST_PASSPHRASE})
        if st != 429:
            break
        time.sleep(((s or {}).get("params") or {}).get("retry_after_s", 1) + 0.1)
    return s and s.get("session")


class Blocks:
    """A Net of one node, with a height (None: no chain yet) that no program here is told of."""
    nodes = []

    def __init__(self, height):
        self.height = height

    def tip(self):
        return self.height

    def mine(self, n, address=None):
        self.height = (self.height or 0) + n
        return ["00" * 32] * n


def cpu_s(proc):
    """The processor time a running program has used."""
    with open("/proc/%d/stat" % proc.p.pid) as f:
        t = f.read().rsplit(")", 1)[1].split()
    return (int(t[11]) + int(t[12])) / os.sysconf("SC_CLK_TCK")


def refused(f, *a):
    """The helper's reason when it refuses, or ""."""
    try:
        f(*a)
    except RuntimeError as e:
        return str(e)
    return ""


NO_HOST = ["--connect", "0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798@127.0.0.1:1"]   # nobody listens there


def locked(exe, work, logs, procs):
    """5: three locked programs."""
    os.makedirs(os.path.join(work, "keystore"))
    for name, role, extra, watched in (("watched", "member", NO_HOST + ["--test-key-store", os.path.join(work, "keystore")], True),
                                       ("nobody", "member", NO_HOST, False), ("lockedhost", "host", ["--listen", "127.0.0.1:0"], False)):
        clock = RunClock()
        clock.ahead = 600
        args = [exe, "--data-dir", os.path.join(work, name), "--role", role, "--no-chain", "--test-regtest", "--no-interface"] + extra
        first = clock.start(name, args, logs)
        procs.append(first)
        check(first.wait_for(r"ready incarnation=") is not None, "%s: its folder is made" % name)
        p = clock.restart(first, ["--test-stay-locked"])
        procs.append(p)
        check(p.wait_for(r"locked: waiting for the local interface") is not None and
              p.wait_for(r"lwatch state=nobody_locked reason=%s" % ("no_chain" if watched else "no_key_store")) is not None,
              "%s starts locked" % name)
        check(refused(clock.forward, 300) == "", "%s, locked, follows the clock" % name)     # Kills rclk-locked, rclk-locked-watch.
        p.send("clock-ahead 899")
        check(p.wait_for(r"test-clock ahead=899 ok=0$") is not None, "%s, locked: never back" % name)   # Kills rclk-locked-any.
        p.send("tip 7")
        check(p.wait_for(r"lwatch-test-tip height=7$" if watched else
                         r"lwatch-test-command refused why=nobody_watches command=tip$") is not None,
              "%s, locked: another command %s" % (name, "is taken" if watched else "is refused, with its reason"))   # Kills rclk-locked-others.
        p.p.stdin.close()
        time.sleep(0.5)
        used = cpu_s(p)
        time.sleep(2)
        used = cpu_s(p) - used
        check(p.p.poll() is None and used < 1.0, "%s, locked: its input ended, it waits (%.2f s of processor time in 2 s)" % (name, used))   # Kills rclk-locked-eof.
        p.stop()


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    os.environ["XDG_RUNTIME_DIR"] = work
    procs = []
    try:
        for net in ([], ["--network", "signet"], ["--network", "testnet4"], ["--network", "mainnet"],
                    ["--test-regtest", "--network", "signet"], ["--test-regtest", "--network", "testnet4"],
                    ["--test-regtest", "--network", "mainnet"]):
            code, out = run(exe, "--data-dir", os.path.join(work, "x"), "--role", "host", "--no-chain", *net,
                            "--test-clock-ahead", "600")
            want = "mainnet" if "mainnet" in net else "--test-clock-ahead is accepted on regtest only"
            check(code == 2 and want in out and not os.path.exists(os.path.join(work, "x")),
                  "refused before any file is made: %s (exit %s)" % (" ".join(net) or "the default network", code))  # Kills rclk-any-network.

        clock, port = RunClock(), free_port()
        p = clock.start("host", host_args(exe, work, port), logs)
        procs.append(p)
        s = signed_in(p, port, "on the helper's clock")
        soon = int(time.time()) + 3600
        check(past(port, s, soon) is False, "a deadline an hour from now is not past")
        clock.forward(7200)
        check(past(port, s, soon) is True, "the clock two hours on, it is")                 # Kills rclk-unmoved, rclk-draft-clock.
        for word in ("7199", "0", "-1", "9000x", "x", "315360001"):
            at = p.mark()
            p.send("clock-ahead " + word)
            check(p.wait_for(r"test-clock ahead=%s ok=0$" % word, start=at) is not None and past(port, s, soon) is True,
                  "clock-ahead %s is refused, the clock stays" % word)                      # Kills rclk-back, rclk-junk, rclk-no-bound.
        p = clock.restart(p)
        procs.append(p)
        s = signed_in(p, port, "again, by the helper")
        check(past(port, s, soon) is True, "started again by the helper: still two hours on")   # Kills rclk-restart, rclk-helper-restart.
        clock.net, clock.SEEN_S, at = Blocks(5), 1, p.mark()
        for step, f, n in (("a step", clock.forward, 300), ("a block", clock.mine, 1)):
            why = refused(f, n)
            check("saw the tip None, the node's is 5" in why and clock.ahead == 7200 and p.count("test-clock ahead=", at) == 0,
                  "a host that saw no block: %s does not move the clock (%s)" % (step, why))   # Kills rclk-unseen, rclk-unseen-first.
        clock.net = Blocks(None)
        why = refused(clock.mine, 1)
        check("saw the tip None, the node's is 1" in why and clock.ahead == 7500, "nor is a last block it did not see passed over (%s)" % why)   # Kills rclk-unseen-last.
        p.stop()
        p = Proc("host", host_args(exe, work, port) + ["--test-commands"], logs, stdin=True)
        procs.append(p)
        s = signed_in(p, port, "without the clock's option")
        check("give it args()" in refused(clock.add, p), "the helper refuses a program that is not on its clock")   # Kills rclk-helper-add.
        p.send("clock-ahead 7200")
        check(p.wait_for(r"test-clock ahead=7200 ok=0$") is not None and past(port, s, soon) is False,
              "without the option at the start the command is refused")                               # Kills rclk-unopened.
        locked(exe, work, logs, procs)
    finally:
        kill_all(procs)
    return check.result("run clock", logs)


if __name__ == "__main__":
    sys.exit(main())
