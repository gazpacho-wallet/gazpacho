#!/usr/bin/env python3
"""Test for the regtest selection of the deep checks (tools/deep-checks.py
regtest-tests, the regtest job's "every test that needs a node" step in
.github/workflows/deep-checks.yml).

    python3 -I tests/tools/test_deep_checks_regtest.py

1. On a throwaway tree: a test script needs a node when it reads
   GZ_BITCOIN_BIN itself, or when a module it imports from its own folder
   does, through any chain of such imports (both import forms, a cycle
   ends); a script that imports nothing of the kind, a module outside the
   source tree, or an opt-in live test (GZ_LIVE_TESTS: the public signet)
   does not.
2. On this source tree: tower_regtest_late's script (which reads the
   variable only through regtest_tower) and program_recover_api's are
   selected, program_slice1_signet's (opt-in, live) is not.
Standard library only; nothing is built.
"""
import importlib.util
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "deep-checks.py")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("deep_checks_r", TOOL)
dc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dc)


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "src")
        t = os.path.join(src, "tests")
        write(os.path.join(t, "kit.py"), 'import os\nBIN = os.environ.get("GZ_BITCOIN_BIN")\n')
        write(os.path.join(t, "middle.py"), "import json, kit  # noqa\n")
        write(os.path.join(t, "direct.py"), 'import os\nprint(os.environ.get("GZ_BITCOIN_BIN"))\n')
        write(os.path.join(t, "via_import.py"), "import sys\nimport kit\n")
        write(os.path.join(t, "via_from.py"), "from kit import BIN  # noqa\n")
        write(os.path.join(t, "via_chain.py"), "    from middle import kit  # noqa\n")
        write(os.path.join(t, "plain.py"), "import os, json\nfrom collections import OrderedDict  # noqa\n")
        write(os.path.join(t, "cycle_a.py"), "import cycle_b\n")
        write(os.path.join(t, "cycle_b.py"), "import cycle_a\n")
        write(os.path.join(t, "live.py"), 'import kit\nif not os.environ.get("GZ_LIVE_TESTS"): sys.exit(77)\n')
        write(os.path.join(tmp, "elsewhere", "outside.py"), 'GZ_BITCOIN_BIN = 1\n')
        write(os.path.join(t, "imports_outside.py"), "import outside\n")
        tests = [{"name": n, "command": ["/usr/bin/python3", "-I", os.path.join(t, n + ".py"), "x"]}
                 for n in ("direct", "via_import", "via_from", "via_chain", "plain", "cycle_a", "live",
                           "imports_outside")]
        tests.append({"name": "not_python", "command": ["/bin/sh", os.path.join(t, "direct.sh")]})
        tests.append({"name": "outside_tree", "command": ["python3", os.path.join(tmp, "elsewhere", "outside.py")]})
        got = dc.regtest_names(tests, os.path.abspath(src))
        check(got == ["direct", "via_chain", "via_from", "via_import"],
              "a throwaway tree: the scripts reading GZ_BITCOIN_BIN, themselves or through their imports (%s)" % got)

    src = os.path.abspath(ROOT)
    p = lambda *x: os.path.join(src, *x)
    check(dc.needs_node(p("tests", "tower", "regtest_rev2nd196.py"), src) == 1,
          "tower_regtest_late's script needs a node (through regtest_tower)")
    check(dc.needs_node(p("tests", "program", "recover_api.py"), src) == 1, "program_recover_api's script needs a node")
    check(dc.needs_node(p("tests", "program", "slice1_signet.py"), src) == 0,
          "program_slice1_signet's (opt-in, live signet) is not a regtest test")
    if failures:
        print("FAIL: %d check(s)" % len(failures))
        return 1
    print("deep_checks_regtest: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
