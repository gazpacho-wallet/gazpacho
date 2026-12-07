#!/usr/bin/env python3
"""Test for tools/check-zero-balance-gate.py.

    python3 -I tests/tools/test_check_zero_balance_gate.py

Copies the files the check reads into a throwaway tree, then: the copy
passes; each required test removed fails it; channel code added without the
gate's call or without the required channel test fails it; channel code with
both passes. Standard library only.
"""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CHECK = os.path.join(ROOT, "tools", "check-zero-balance-gate.py")
FILES = ["core/tree/CMakeLists.txt", "tests/tree/test_tree_gate.c", "tests/tree/test_tree_checks.c",
         "tests/node/test_node_lobby.c", "core/node/zbgate.c", "core/superscalar/include/superscalar/channel.h"]
failures = []


def run(root):
    p = subprocess.run([sys.executable, "-I", CHECK, root], capture_output=True, text=True)
    return p.returncode, p.stdout


def fresh():
    d = tempfile.mkdtemp(prefix="zbguard-")
    for rel in FILES:
        os.makedirs(os.path.dirname(os.path.join(d, rel)), exist_ok=True)
        shutil.copy(os.path.join(ROOT, rel), os.path.join(d, rel))
    return d


def edit(d, rel, old, new):
    p = os.path.join(d, rel)
    with open(p, encoding="utf-8") as f:
        s = f.read()
    if old not in s:
        failures.append("fixture: %r not in %s" % (old, rel))
    with open(p, "w", encoding="utf-8") as f:
        f.write(s.replace(old, new))


def write(d, rel, text):
    p = os.path.join(d, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "w", encoding="utf-8") as f:
        f.write(text)


def expect(name, d, rc, needle=None):
    got, out = run(d)
    if got != rc or (needle and needle not in out):
        failures.append("%s: exit %d (want %d): %s" % (name, got, rc, out.strip()))
    shutil.rmtree(d)


expect("as it is", fresh(), 0, "no channel code yet")

d = fresh()
edit(d, "core/tree/CMakeLists.txt", "add_test(NAME tree_zero_balance_gate", "add_test(NAME tree_gate_renamed")
expect("ctest renamed", d, 1, "tree_zero_balance_gate")

d = fresh()
edit(d, "tests/tree/test_tree_gate.c", "    interim_nonzero_balance_refused();\n", "")
expect("INTERIM test not called", d, 1, "interim_nonzero_balance_refused")

d = fresh()
edit(d, "tests/tree/test_tree_gate.c", "static void design2_balance_not_refused(void)", "static void d2(void)")
expect("design-2 test not defined", d, 1, "design2_balance_not_refused")

d = fresh()
edit(d, "tests/node/test_node_lobby.c", "    test_zero_balance_gate_composite();\n", "    /* test_zero_balance_gate_composite(); */\n")
expect("composite test commented out", d, 1, "test_zero_balance_gate_composite")

d = fresh()
edit(d, "tests/tree/test_tree_checks.c", "    zero_balance_at_signing();\n", "")
expect("signing test not called", d, 1, "zero_balance_at_signing")

CHAN = "#include <stdint.h>\nint gz_chan_open(void *c, uint64_t split)\n{\n    return %s;\n}\n"
d = fresh()
write(d, "core/channel/open.c", CHAN % "split > 0")
expect("channel code, no gate, no test", d, 1, "never calls gz_c_zb_credit")

d = fresh()
write(d, "core/channel/open.c", CHAN % "gz_c_zb_credit(c, 0, 0, 0, split, 0) == 0")
expect("channel code, gated, no test", d, 1, "channel_interim_zero_balance")

d = fresh()
write(d, "core/node/chanslot.c", "/* gz_c_zb_credit( in a comment only */\n" + CHAN % "1")
write(d, "core/channel/CMakeLists.txt", "add_test(NAME channel_interim_zero_balance COMMAND t)\n")
expect("gate named in a comment only", d, 1, "never calls gz_c_zb_credit")

d = fresh()
write(d, "core/ln/engine.c", "#include <stdint.h>\nint gz_ch_update(uint64_t a)\n{\n    return a > 0;\n}\n")
expect("a gz_ch_ function outside a channel path", d, 1, "never calls gz_c_zb_credit")

d = fresh()
write(d, "core/channel/open.c", CHAN % "gz_c_zb_credit(c, 0, 0, 0, split, 0) == 0")
write(d, "core/channel/CMakeLists.txt", "# add_test(NAME channel_interim_zero_balance COMMAND t)\n")
expect("channel test only in a comment", d, 1, "channel_interim_zero_balance")

d = fresh()
write(d, "core/channel/open.c", CHAN % "gz_c_zb_credit(c, 0, 0, 0, split, 0) == 0")
write(d, "core/channel/CMakeLists.txt", "add_test(NAME channel_interim_zero_balance COMMAND t)\n")
expect("channel code gated and tested", d, 0, "channel code gated and tested")

for f in failures:
    print("FAIL " + f)
print("RESULT: %s" % ("FAIL" if failures else "PASS"))
sys.exit(1 if failures else 0)
