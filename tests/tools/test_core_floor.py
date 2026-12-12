#!/usr/bin/env python3
"""Test for tools/core-floor.py, the Bitcoin Core 29.2 floor (CVE-2025-62861).

    python3 -I tests/tools/test_core_floor.py

Each case is a stand-in bitcoind (a shell script printing what a real
`bitcoind -version` prints, or something else) in a throwaway folder. The
verdict (exit code) and the line printed are checked for each; then
tests/program/regtest_kit.py's floor, which a regtest node of the program
tests goes through, is checked to refuse the same versions. Standard library
only; no node is started.
"""
import os
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "core-floor.py")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def stand_in(folder, first_line, code=0, executable=True):
    os.makedirs(folder)
    exe = os.path.join(folder, "bitcoind")
    with open(exe, "w") as f:
        f.write("#!/bin/sh\n")
        if first_line is not None:
            f.write("printf '%%s\\n' '%s' 'Copyright (C) 2009-2025 The Bitcoin Core developers'\n" % first_line)
        f.write("exit %d\n" % code)
    if executable:
        os.chmod(exe, os.stat(exe).st_mode | stat.S_IXUSR)
    return folder


def run(folder):
    r = subprocess.run([sys.executable, "-I", TOOL, folder], capture_output=True, text=True, timeout=60)
    return r.returncode, (r.stdout + r.stderr).strip()


CASES = [
    # (name, first line of -version, exit code of the stand-in, executable, expected verdict, words in the line)
    ("29.2.0", "Bitcoin Core daemon version v29.2.0", 0, True, 0, "29.2.0: at or above the floor 29.2"),
    ("29.2 without a patch number", "Bitcoin Core daemon version v29.2", 0, True, 0, "29.2.0: at or above"),
    ("29.3.0", "Bitcoin Core daemon version v29.3.0", 0, True, 0, "29.3.0: at or above"),
    ("30.0.0", "Bitcoin Core daemon version v30.0.0", 0, True, 0, "30.0.0: at or above"),
    ("32.1.0", "Bitcoin Core daemon version v32.1.0", 0, True, 0, "32.1.0: at or above"),
    ("29.10.0 (numeric, not text, order)", "Bitcoin Core daemon version v29.10.0", 0, True, 0, "29.10.0: at or above"),
    ("29.1.0", "Bitcoin Core daemon version v29.1.0", 0, True, 1,
     "Bitcoin Core 29.1.0 is below the floor 29.2 (CVE-2025-62861"),
    ("29.1.9", "Bitcoin Core daemon version v29.1.9", 0, True, 1, "29.1.9 is below the floor 29.2"),
    ("29.0.0", "Bitcoin Core daemon version v29.0.0", 0, True, 1, "29.0.0 is below the floor 29.2"),
    ("28.2.0", "Bitcoin Core daemon version v28.2.0", 0, True, 1, "28.2.0 is below the floor 29.2"),
    ("a release candidate is refused", "Bitcoin Core daemon version v29.2.0rc1", 0, True, 1, "names no released version"),
    ("a development build is refused", "Bitcoin Core daemon version v29.99.0-0123abcd", 0, True, 1,
     "names no released version"),
    ("no version in the output", "something else entirely", 0, True, 1, "names no released version"),
    ("no output at all", None, 0, True, 1, "names no released version"),
    ("a version but bitcoind failed", "Bitcoin Core daemon version v29.2.0", 3, True, 1, "names no released version (exit 3)"),
    ("not executable", "Bitcoin Core daemon version v29.2.0", 0, False, 1, "no bitcoind in"),
]


def main():
    with tempfile.TemporaryDirectory() as tmp:
        for i, (name, line, code, x, want, words) in enumerate(CASES):
            d = stand_in(os.path.join(tmp, "c%d" % i), line, code, x)
            rc, out = run(d)
            check(rc == want and words in out, "%s: exit %d (want %d), %r" % (name, rc, want, out))
        rc, out = run(os.path.join(tmp, "missing"))
        check(rc == 1 and "no bitcoind in" in out, "no folder: exit %d, %r" % (rc, out))
        rc, out = subprocess.run([sys.executable, "-I", TOOL], capture_output=True, text=True).returncode, ""
        check(rc != 0, "no argument: refused (exit %d)" % rc)

        # The program tests' regtest kit asks the same tool, before it starts a node.
        sys.path.insert(0, os.path.join(ROOT, "tests", "program"))
        import regtest_kit as rk  # noqa: E402
        for i, (name, line, want) in enumerate((("29.1.0", "Bitcoin Core daemon version v29.1.0", False),
                                                ("29.2.0", "Bitcoin Core daemon version v29.2.0", True))):
            d = stand_in(os.path.join(tmp, "k%d" % i), line)
            try:
                rk.require_core_floor(d)
                got = True
            except SystemExit as e:
                got = False
                check("below the floor 29.2" in str(e), "regtest_kit %s: says why (%s)" % (name, e))
            check(got == want, "regtest_kit %s: %s" % (name, "accepted" if got else "refused"))
    if failures:
        print("FAIL: %d of the core-floor checks" % len(failures))
        return 1
    print("PASS: core-floor")
    return 0


if __name__ == "__main__":
    sys.exit(main())
