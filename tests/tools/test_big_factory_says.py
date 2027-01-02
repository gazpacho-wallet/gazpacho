#!/usr/bin/env python3
"""program_big_factory says why it did not run, and shows its tool's last lines when the tool fails.

    python3 -I tests/tools/test_big_factory_says.py

1. The gate that never opens: the load, memory or swap that kept it shut, with the limits, which are the owner's.
2. The whole test on a busy machine: it fails, says NOT RUN and the loads, and starts no size.
3. A tool that fails (a stand-in): its exit code and last lines are in the output, and the check still fails.
Standard library only; no node and no program is started, and nothing waits."""
import contextlib
import io
import os
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, "tests", "program"))
import big_factory as bf  # noqa: E402

FAILED = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        FAILED.append(what)


class NoSleep:
    """big_factory's clock: nothing waits (the watchdog's thread ends at its first look)."""
    slept = []

    @staticmethod
    def time():
        return 0.0

    @classmethod
    def sleep(cls, s):
        if s == 2:
            raise SystemExit
        cls.slept.append(s)


def gate(loads, avail=8000, swap=(0,)):
    loads, swap = list(loads), list(swap)
    bf.load1 = lambda: loads.pop(0) if len(loads) > 1 else loads[0]
    bf.meminfo = lambda: {"MemAvailable": avail, "SwapFree": swap.pop(0) if len(swap) > 1 else swap[0]}
    with contextlib.redirect_stdout(io.StringIO()):
        g = bf.Guard()
        return g.gate("x"), g.why_shut


def fake_tool(folder, name, text):
    path = os.path.join(folder, name)
    with open(path, "w") as f:
        f.write("#!/bin/sh\n" + text)
    os.chmod(path, 0o755)
    return path


def main():
    bf.time = NoSleep
    check((bf.GATE_LOAD, bf.GATE_AVAIL_MB, bf.STOP_AVAIL_MB, bf.GATE_WAIT_S, bf.GATE_TRIES) == (6.0, 4096, 2048, 120, 5),
          "the gate's limits are the owner's of 2026-12-09")
    check(gate([5.99]) == (True, ""), "a quiet machine: the gate opens")
    check(gate([7.5, 6.66, 5.0]) == (True, ""), "it opens as soon as the load is below the limit")
    ok, why = gate([7.77, 6.66, 8.39])
    check(not ok and "6 looks over 600 s" in why and "load 6.66 to 8.39" in why and "below 6.0" in why and "memory" not in why, "load: " + why)
    ok, why = gate([1.0], avail=3000)
    check(not ok and "available memory 3000 to 3000 MB" in why and "4096" in why and "load" not in why, "memory: " + why)
    ok, why = gate([1.0], swap=range(9000, 0, -100))
    check(not ok and "swap growing in 6" in why and "load" not in why, "swap: " + why)

    with tempfile.TemporaryDirectory() as tmp:
        # the whole test, its node and tool stand-ins, on a busy machine
        class NoNode:
            def __init__(self, *a):
                pass

            def stop(self):
                pass
        fake_tool(tmp, "bitcoind", "exit 1\n")
        bf.slice1.Regtest = NoNode
        bf.params = lambda tool, n: {"levels": "x", "D": 1, "funding": 1, "nodes": n, "script": ""}
        bf.load1 = lambda: 7.0
        bf.meminfo = lambda: {"MemAvailable": 8000, "SwapFree": 0}
        out, sys.argv = io.StringIO(), ["big_factory.py", "no-program", "no-tool", os.path.join(tmp, "w"), tmp]
        with contextlib.redirect_stdout(out):
            code = bf.main()
        line = [l for l in out.getvalue().splitlines() if "NOT RUN" in l]
        check(code == 1 and len(line) == 1 and line[0].startswith("FAIL") and "before program 16" in line[0] and "load 7.00 to 7.00" in line[0],
              "the whole test on a busy machine fails and says: %s" % (line or out.getvalue()[-300:]))

        # the host's tool
        class World:
            work = tmp

            def args(self, who, role):
                return [fake_tool(tmp, "tool", "i=0; while [ $i -lt 40 ]; do echo line-$i; i=$((i+1)); done\n"
                                               "echo the-reason >&2; exit 3\n"), "--data-dir", "d"]
        bf.copy_running = lambda *a, **k: None
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            r = bf.sweep_tool(World(), 7)
        text = out.getvalue()
        check("ended with 3" in text and "line-39" in text and "line-24" not in text and "the-reason" in text,
              "the host's tool fails: its code and last lines are shown")
        check(r["error"] == ["the-reason"] and not r["tree"], "and the caller still sees the error")
    print("FAIL: %d" % len(FAILED) if FAILED else "PASS")
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
