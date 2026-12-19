#!/usr/bin/env python3
"""tools/check-field-numbers.py against throwaway trees (C428).

Asserts outcomes: a field table with two fields on one number fails, naming
the number and both fields; the same table with distinct numbers passes; an
enum that is not a field table (an odd or implicit value) is not judged; a
tree with no field table, or without an --expect name, fails.
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "..", "tools", "check-field-numbers.py")
fails = 0


def run(files, *extra):
    with tempfile.TemporaryDirectory() as d:
        for rel, text in files.items():
            p = os.path.join(d, rel)
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, "w") as fh:
                fh.write(text)
        r = subprocess.run([sys.executable, "-I", TOOL, d] + list(extra), capture_output=True, text=True)
        return r.returncode, r.stdout


def check(cond, what):
    global fails
    if not cond:
        fails += 1
        print("FAIL: " + what)


DUP = "enum {\n    T_SCOPE = 2, T_TREE = 40, T_WHY = 42,\n    T_PROFILE = 42\n};\n"
OK = "enum {\n    T_SCOPE = 2, T_TREE = 40, T_WHY = 42,\n    T_PROFILE = 44\n};\n"
NOT_TABLE = "enum { A = 1, B = 1 };\nenum { C = 2, D, E = 2 };\n"

rc, out = run({"core/funding/funding.c": DUP})
check(rc == 1, "a duplicate field number fails (rc %d)" % rc)
check("field 42 given to both T_WHY and T_PROFILE" in out, "the report names the number and both fields: " + out)

rc, out = run({"core/funding/funding.c": OK}, "--expect", "T_PROFILE")
check(rc == 0, "distinct numbers pass (rc %d): %s" % (rc, out))

rc, out = run({"core/funding/funding.c": OK + NOT_TABLE})
check(rc == 0, "enums that are not field tables are not judged (rc %d): %s" % (rc, out))

rc, out = run({"core/funding/funding.c": NOT_TABLE})
check(rc == 1 and "no field table found" in out, "no field table at all fails: " + out)

rc, out = run({"core/funding/funding.c": OK}, "--expect", "T_MISSING")
check(rc == 1 and "T_MISSING" in out, "a missing --expect name fails: " + out)

rc, out = run({"ports/storage/x.c": "/* enum { X = 2, Y = 2 }; */\n" + OK})
check(rc == 0, "a commented-out enum is not read (rc %d): %s" % (rc, out))

print("check-field-numbers self-test: %s" % ("FAILED" if fails else "passed"))
sys.exit(1 if fails else 0)
