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
     past the bound are refused and change nothing. Started again with the helper's options, the
     host is still two hours ahead.
  4. A program started without the option refuses the command.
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


def host(exe, work, logs, procs, extra):
    port = free_port()
    p = Proc("host", [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen", "127.0.0.1:0", "--no-chain",
                      "--test-regtest", "--interface-port", str(port)] + extra, logs, stdin=True)
    procs.append(p)
    check(p.wait_for(r"listening address=") is not None, "a regtest host starts (%s)" % " ".join(extra))
    for _ in range(10):
        st, s = api(port, "POST", "/session", {"passphrase": TEST_PASSPHRASE})
        if st != 429:
            break
        time.sleep(((s or {}).get("params") or {}).get("retry_after_s", 1) + 0.1)
    return p, port, s and s.get("session")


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

        clock = RunClock()
        p, port, s = host(exe, work, logs, procs, clock.args())
        clock.add(p)
        soon = int(time.time()) + 3600
        check(past(port, s, soon) is False, "a deadline an hour from now is not past")
        clock.forward(7200)
        check(past(port, s, soon) is True, "the clock two hours on, it is")                 # Kills rclk-unmoved, rclk-draft-clock.
        for word in ("7199", "0", "-1", "9000x", "x", "315360001"):
            at = p.mark()
            p.send("clock-ahead " + word)
            check(p.wait_for(r"test-clock ahead=%s ok=0$" % word, start=at) is not None and past(port, s, soon) is True,
                  "clock-ahead %s is refused, the clock stays" % word)                      # Kills rclk-back, rclk-junk, rclk-no-bound.
        p.stop()
        p, port, s = host(exe, work, logs, procs, clock.args())
        check(past(port, s, soon) is True, "started again with the helper's options: still two hours on")   # Kills rclk-restart.
        p.stop()
        p, port, s = host(exe, work, logs, procs, ["--test-commands"])
        p.send("clock-ahead 7200")
        check(p.wait_for(r"test-clock ahead=7200 ok=0$") is not None and past(port, s, soon) is False,
              "without the option at the start the command is refused")                               # Kills rclk-unopened.
    finally:
        kill_all(procs)
    return check.result("run clock", logs)


if __name__ == "__main__":
    sys.exit(main())
