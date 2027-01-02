#!/usr/bin/env python3
"""No regtest script asks its node for more than 100 blocks in one call (tests/program/mine_blocks.py).

    python3 -I tests/tools/test_mine_blocks.py

1. The helper against a stand-in node: every block asked for once, in order, never more than 100 a call.
2. Every Python script of the repository: a call that names generatetoaddress or generatetodescriptor
   itself gives a literal count of 1 to 100; any other count goes through the helper.
3. That check finds a count over 100, a variable and a bitcoin-cli count in text.
Standard library only; no node is started."""
import ast
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, "tests", "program"))
from mine_blocks import BLOCKS_A_CALL, mine_blocks  # noqa: E402

METHODS = ("generatetoaddress", "generatetodescriptor")
FAILED = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        FAILED.append(what)


def long_calls(source, name):
    """["NAME:LINE", ...]: the calls whose block count is not a literal of 1 to 100."""
    out = []
    for c in ast.walk(ast.parse(source, name)):
        if not isinstance(c, ast.Call):
            continue
        for i, a in enumerate(c.args[:-1]):
            if isinstance(a, ast.Constant) and a.value in METHODS:
                n = c.args[i + 1].value if isinstance(c.args[i + 1], ast.Constant) else None
                if not (str(n).isdigit() and 1 <= int(n) <= 100):
                    out.append("%s:%d" % (name, c.lineno))
    return out


def scripts():
    for folder, subs, files in os.walk(ROOT):
        subs[:] = sorted(s for s in subs if not s.startswith((".", "build")) and s != "node_modules")
        for f in sorted(files):
            if f.endswith(".py"):
                yield os.path.join(folder, f)


def main():
    check(BLOCKS_A_CALL == 100, "the helper asks for at most 100 blocks a call")
    for n in (-1, 0, 1, 99, 100, 101, 1152, 1200):
        asked, height = [], [0]

        def node(method, k, to):
            asked.append((method, k, to))
            height[0] += k
            return list(range(height[0] - k, height[0]))
        got = mine_blocks(node, n, "a")
        check(got == list(range(max(n, 0))) and all(m == METHODS[0] and 1 <= k <= 100 and to == "a" for m, k, to in asked),
              "%d blocks: %d calls, each block once and in order" % (n, len(asked)))
    found, seen = [], 0
    for path in scripts():
        with open(path, encoding="utf-8") as f:
            text = f.read()
        if any(m in text for m in METHODS):
            seen += 1
            found += long_calls(text, os.path.relpath(path, ROOT))
    check(seen >= 20, "the scripts that mine are found (%d)" % seen)
    check(not found, "every count over 100, or not a literal, goes through mine_blocks: %s" % (found or "yes"))
    for bad in ('n.rpc("generatetoaddress", 101, a)', 'n.rpc("generatetoaddress", k, a)', 'n.cli("generatetoaddress", str(k), a)',
                'n.cli("generatetoaddress", "1200", a)', 'n.rpc("generatetodescriptor", 101, d)'):
        check(long_calls(bad, "x") == ["x:1"], "found: " + bad)
    for good in ('n.rpc("generatetoaddress", 100, a)', 'n.cli("generatetoaddress", "1", a)'):
        check(long_calls(good, "x") == [], "allowed: " + good)
    print("FAIL: %d" % len(FAILED) if FAILED else "PASS")
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
