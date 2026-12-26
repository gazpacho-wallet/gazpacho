#!/usr/bin/env python3
"""Test for tools/check-zero-balance-gate.py.

    python3 -I tests/tools/test_check_zero_balance_gate.py

The repository itself passes. Then, on a throwaway copy of the files the
check reads: each required test renamed, uncalled, called only on a dead
path, emptied with a return or left with no CHECK fails it, as does the
ctest pointed at another command; channel code (by path, prefix or word, in
core/, ports/ or program/, a pinned import file changed) fails it unless it
calls the gate on a live path and has its INTERIM test on a built
executable. With --build, stand-in programs: the counts reported, the floors,
a failure, a missing program. Standard library only.
"""
import os
import shutil
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CHECK = os.path.join(ROOT, "tools", "check-zero-balance-gate.py")
FILES = ["core/tree/CMakeLists.txt", "tests/tree/test_tree_gate.c", "tests/tree/test_tree_checks.c",
         "tests/node/test_node_lobby.c", "core/node/zbgate.c", "core/tree/gate.c",
         "core/superscalar/include/superscalar/channel.h", "core/superscalar/src/fee.c",
         "core/exit/exit_engine.c", "ports/net/lnmsg.c", "ports/net/lnmsg.h"]
failures = []


def run(root, *extra):
    p = subprocess.run([sys.executable, "-I", CHECK, root] + list(extra), capture_output=True, text=True)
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


def expect(name, d, rc, needle=None, extra=(), keep=False):
    got, out = run(d, *extra)
    if got != rc or (needle and needle not in out):
        failures.append("%s: exit %d (want %d): %s" % (name, got, rc, out.strip()))
    if not keep:
        shutil.rmtree(d)


expect("the repository itself", ROOT, 0, "channel code gated and tested", keep=True)
expect("a copy", fresh(), 0, "no channel code yet")

# ---- the required tests ----
d = fresh()
edit(d, "core/tree/CMakeLists.txt", "add_test(NAME tree_zero_balance_gate", "add_test(NAME tree_gate_renamed")
expect("ctest renamed", d, 1, "tree_zero_balance_gate")

d = fresh()
edit(d, "core/tree/CMakeLists.txt", "COMMAND test_tree_gate)", "COMMAND true)")
expect("ctest runs true", d, 1, "tree_zero_balance_gate")

d = fresh()
edit(d, "tests/tree/test_tree_gate.c", "    RUN_COUNTED(interim_nonzero_balance_refused);\n", "")
expect("INTERIM test not run", d, 1, "interim_nonzero_balance_refused")

d = fresh()
edit(d, "tests/tree/test_tree_gate.c", "    RUN_COUNTED(interim_nonzero_balance_refused);\n",
     "    interim_nonzero_balance_refused();\n")
expect("INTERIM test run uncounted", d, 1, "interim_nonzero_balance_refused")

d = fresh()
edit(d, "tests/tree/test_tree_gate.c", "    RUN_COUNTED(interim_nonzero_balance_refused);\n",
     "    if (0) RUN_COUNTED(interim_nonzero_balance_refused);\n")
expect("INTERIM test on a dead path", d, 1, "interim_nonzero_balance_refused")

d = fresh()
edit(d, "tests/tree/test_tree_gate.c", "    RUN_COUNTED(interim_nonzero_balance_refused);\n",
     "#if 0\n    RUN_COUNTED(interim_nonzero_balance_refused);\n#endif\n")
expect("INTERIM test under #if 0", d, 1, "interim_nonzero_balance_refused")

d = fresh()
edit(d, "tests/tree/test_tree_gate.c", "    RUN_COUNTED(design2_balance_not_refused);\n",
     "    return check_done();\n    RUN_COUNTED(design2_balance_not_refused);\n")
expect("design-2 test after a return", d, 1, "design2_balance_not_refused")

d = fresh()       # the reviewer's case 4
edit(d, "tests/tree/test_tree_gate.c", "static void interim_nonzero_balance_refused(void)\n{\n",
     "static void interim_nonzero_balance_refused(void)\n{\n    return;\n")
expect("INTERIM test emptied with a leading return", d, 1, "interim_nonzero_balance_refused")

d = fresh()
edit(d, "tests/tree/test_tree_gate.c", "static void design2_balance_not_refused(void)", "static void d2(void)")
expect("design-2 test not defined", d, 1, "design2_balance_not_refused")

d = fresh()
write(d, "tests/tree/test_tree_checks.c",
      "static void zero_balance_at_signing(void)\n{\n    /* CHECK(1); */\n}\n"
      "int main(void)\n{\n    RUN_COUNTED(zero_balance_at_signing);\n    return 0;\n}\n")
expect("signing test with no CHECK", d, 1, "zero_balance_at_signing")

d = fresh()
edit(d, "tests/node/test_node_lobby.c", "    RUN_COUNTED(test_zero_balance_gate_composite);\n",
     "    /* RUN_COUNTED(test_zero_balance_gate_composite); */\n")
expect("composite test commented out", d, 1, "test_zero_balance_gate_composite")

# ---- channel code ----
CHAN = "#include <stdint.h>\nint %s(void *c, uint64_t split)\n{\n    %s\n}\n"
GATED = "return gz_c_zb_credit(c, 0, 0, 0, split, 0) == 0;"
TEST = ("add_executable(test_channel_interim test_channel_interim.c)\n"
        "add_test(NAME channel_interim_zero_balance COMMAND test_channel_interim)\n")

d = fresh()
write(d, "core/channel/open.c", CHAN % ("gz_chan_open", "return split > 0;"))
expect("channel code, no gate, no test", d, 1, "never calls gz_c_zb_credit")

d = fresh()
write(d, "core/channel/open.c", CHAN % ("gz_chan_open", GATED))
expect("channel code, gated, no test", d, 1, "channel_interim_zero_balance")

d = fresh()       # the reviewer's case 1
write(d, "core/htlc/htlc.c", CHAN % ("gz_htlc_add", "return split > 0;"))
expect("HTLC code under another name", d, 1, "core/htlc/htlc.c")

d = fresh()       # the reviewer's case 2
write(d, "program/chan_x.c", CHAN % ("gz_ch_open", "return split > 0;"))
expect("channel code under program/", d, 1, "program/chan_x.c")

d = fresh()
write(d, "ports/lsp/server.c", CHAN % ("gz_lsp_sell", "return split > 0;"))
expect("LSP code under ports/", d, 1, "gz_lsp_sell")

d = fresh()
write(d, "core/node/credit.c", CHAN % ("gz_c_member_balance_add", "return split > 0;"))
expect("a function named for a balance", d, 1, "gz_c_member_balance_add")

d = fresh()
write(d, "core/node/swapper.c", CHAN % ("gz_c_swap_in_start", "return split > 0;"))
expect("a function named for a swap-in", d, 1, "gz_c_swap_in_start")

d = fresh()
write(d, "core/tree/credit.c", CHAN % ("gz_tree_owed_set", "return split > 0;"))
expect("channel code under core/tree", d, 1, "gz_tree_owed_set")

d = fresh()
edit(d, "core/superscalar/src/fee.c", "#include", "int ss_pay(void);\n#include")
expect("a pinned import file changed", d, 1, "core/superscalar/src/fee.c")

d = fresh()
edit(d, "core/exit/exit_engine.c", "#include", "int gz_xe_owed_credit(int a)\n{\n    return a;\n}\n#include")
expect("a new owed function beside a reviewed one", d, 1, "gz_xe_owed_credit")

# ---- the BOLT 1 init feature helpers (ports/net/lnmsg.c, lnmsg.h): reviewed by exact file and name only ----
LN_C = "int gz_ln_init_has_bit(const uint8_t *msg, size_t len, unsigned bit)\n{\n"
for fn in ("gz_ln_init_write_features", "gz_ln_init_has_bit"):
    for rel in ("ports/net/lnmsg.c", "ports/net/lnmsg.h"):
        with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
            if fn + "(" not in f.read():
                failures.append("fixture: %s is not in %s (drop its reviewed line from the check)" % (fn, rel))

d = fresh()       # the same name in another file is channel code
write(d, "ports/net/lnfeat.c", CHAN % ("gz_ln_init_has_bit", "return split > 0;"))
expect("a reviewed init helper's name in another file", d, 1, "ports/net/lnfeat.c (gz_ln_init_has_bit())")

d = fresh()
write(d, "core/channel/open.c", CHAN % ("gz_ln_init_write_features", "return split > 0;"))
expect("a reviewed init helper's name in channel code", d, 1, "core/channel/open.c")

for fn in ("gz_ln_init_has_bits", "gz_ln_init_write_features2", "gz_ln_init_features", "gz_ln_init_write_credit",
           "gz_ln_has_bit", "gz_ln_update_add", "gz_ln_open_write"):
    d = fresh()   # a near name, or a channel message, beside the reviewed helpers: not covered by them
    edit(d, "ports/net/lnmsg.c", LN_C, CHAN % (fn, "return split > 0;") + LN_C)
    expect("beside the init helpers: " + fn, d, 1, "ports/net/lnmsg.c (%s())" % fn)

d = fresh()       # a credit in the same file: caught by its own name, the helpers hide nothing
edit(d, "ports/net/lnmsg.c", LN_C, CHAN % ("gz_ln_init_balance_set", "return split > 0;") + LN_C)
expect("a balance function beside the init helpers", d, 1, "gz_ln_init_balance_set")

d = fresh()       # the reviewer's case 3
write(d, "core/channel/open.c", CHAN % ("gz_chan_open", "if (0) gz_c_zb_credit(c, 0, 0, 0, split, 0);\n    return 1;"))
write(d, "core/channel/CMakeLists.txt", "add_test(NAME channel_interim_zero_balance COMMAND true)\n")
expect("dead gate call", d, 1, "never calls gz_c_zb_credit")

d = fresh()
write(d, "core/channel/open.c", CHAN % ("gz_chan_open", GATED))
write(d, "core/channel/CMakeLists.txt", "add_test(NAME channel_interim_zero_balance COMMAND true)\n")
expect("channel test runs true", d, 1, "channel_interim_zero_balance")

for body in ["gz_c_zb_credit(c, 0, 0, 0, split, 0);\n    return 1;",
             "(void)gz_c_zb_credit(c, 0, 0, 0, split, 0);\n    return 1;",
             "return 0 && gz_c_zb_credit(c, 0, 0, 0, split, 0) == 0;",
             "#if 0\n    return gz_c_zb_credit(c, 0, 0, 0, split, 0) == 0;\n#endif\n    return 1;"]:
    d = fresh()
    write(d, "core/channel/open.c", CHAN % ("gz_chan_open", body))
    write(d, "core/channel/CMakeLists.txt", TEST)
    expect("gate call not live: " + body.split("\n")[0], d, 1, "never calls gz_c_zb_credit")

d = fresh()
write(d, "core/node/chanslot.c", "/* gz_c_zb_credit( in a comment only */\n" + CHAN % ("gz_chan_slot", "return 1;"))
write(d, "core/channel/CMakeLists.txt", TEST)
expect("gate named in a comment only", d, 1, "never calls gz_c_zb_credit")

d = fresh()
write(d, "core/channel/open.c", CHAN % ("gz_chan_open", GATED))
write(d, "core/channel/CMakeLists.txt", "# " + TEST.replace("\n", "\n# "))
expect("channel test only in a comment", d, 1, "channel_interim_zero_balance")

d = fresh()
write(d, "core/channel/open.c", CHAN % ("gz_chan_open", GATED))
write(d, "core/channel/CMakeLists.txt", TEST)
expect("channel code gated and tested", d, 0, "channel code gated and tested")


# ---- --build: the programs run and their counts ----
def program(b, name, text, rc=0):
    p = os.path.join(b, "sub", name)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "w") as f:
        f.write("#!/bin/sh\ncat <<'EOF'\n%sEOF\nexit %d\n" % (text, rc))
    os.chmod(p, os.stat(p).st_mode | stat.S_IXUSR)


GOOD = {
    "test_tree_gate": "COUNTED interim_nonzero_balance_refused: 154 checks, 0 failed\n"
                      "COUNTED design2_balance_not_refused: 112 checks, 0 failed\nRESULT: PASS (448 checks)\n",
    "test_tree_checks": "COUNTED zero_balance_at_signing: 39 checks, 0 failed\nRESULT: PASS (627 checks)\n",
    "test_node_lobby": "COUNTED test_zero_balance_gate_composite: 50 checks, 0 failed\nRESULT: PASS (8627 checks)\n",
}


def build_case(name, rc, needle, change=None, drop=None, exit_rc=None, chan=False):
    d = fresh()
    b = tempfile.mkdtemp(prefix="zbguard-build-")
    for exe, text in GOOD.items():
        if exe == drop:
            continue
        if change and exe == change[0]:
            text = text.replace(change[1], change[2])
        program(b, exe, text, exit_rc if exit_rc is not None and change and exe == change[0] else 0)
    if chan:
        write(d, "core/channel/open.c", CHAN % ("gz_chan_open", GATED))
        write(d, "core/channel/CMakeLists.txt", TEST)
        if chan == "pass":
            program(b, "test_channel_interim", "RESULT: PASS (3 checks)\n")
        else:
            program(b, "test_channel_interim", "RESULT: FAIL (1 of 3 checks)\n", 1)
    expect(name, d, rc, needle, extra=("--build", b))
    shutil.rmtree(b)


build_case("built and counted", 0, "run and counted")
build_case("a floor not reached", 1, "interim_nonzero_balance_refused",
           ("test_tree_gate", "154 checks", "153 checks"))
build_case("a counted function failed a check", 1, "design2_balance_not_refused",
           ("test_tree_gate", "112 checks, 0 failed", "112 checks, 1 failed"))
build_case("no COUNTED line", 1, "zero_balance_at_signing",
           ("test_tree_checks", "COUNTED zero_balance_at_signing: 39 checks, 0 failed\n", ""))
build_case("a program fails", 1, "test_node_lobby did not pass",
           ("test_node_lobby", "RESULT: PASS (8627 checks)", "RESULT: FAIL (1 of 8627 checks)"), exit_rc=1)
build_case("a program exits 0 without PASS", 1, "test_node_lobby did not pass",
           ("test_node_lobby", "RESULT: PASS (8627 checks)\n", ""))
build_case("a program not built", 1, "test_tree_checks is not built", drop="test_tree_checks")
build_case("the channel test passes", 0, "channel code gated and tested", chan="pass")
build_case("the channel test fails", 1, "channel_interim_zero_balance", chan="fail")

for f in failures:
    print("FAIL " + f)
print("RESULT: %s" % ("FAIL" if failures else "PASS"))
sys.exit(1 if failures else 0)
