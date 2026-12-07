#!/usr/bin/env python3
"""The zero-balance gate stays tested, and no channel code lands without it
(spec/safety-rule.md 12; trust audit G-1).

    python3 -I tools/check-zero-balance-gate.py [ROOT]

Fails (exit 1) when:
  1. a required test of the gate is gone: its ctest name is not registered,
     or one of its test functions is no longer defined and called;
  2. channel code exists (a C file under core/ whose path names "channel",
     or that defines a function starting gz_chan_ or gz_ch_) and
       - none of it calls gz_c_zb_credit (the composite's gate), or
       - the ctest "channel_interim_zero_balance" is not registered: the
         channel engine's own test that an INTERIM factory's channel holds
         no balance, on every path it can credit (the opening split, an
         HTLC added, a fee credit, a rotation, a splice or swap-in, a close
         paying more than 0).
Standard library only. ROOT defaults to the repository holding this file.
"""
import os
import re
import sys

REQUIRED_CTEST = [
    ("core/tree/CMakeLists.txt", "tree_zero_balance_gate"),
]
REQUIRED_FUNCTIONS = [
    ("tests/tree/test_tree_gate.c", "interim_nonzero_balance_refused"),
    ("tests/tree/test_tree_gate.c", "design2_balance_not_refused"),
    ("tests/tree/test_tree_checks.c", "zero_balance_at_signing"),
    ("tests/node/test_node_lobby.c", "test_zero_balance_gate_composite"),
]
CHANNEL_CTEST = "channel_interim_zero_balance"
GATE_CALL = re.compile(r"\bgz_c_zb_credit\s*\(")
CHANNEL_DEF = re.compile(r"^[A-Za-z_][\w \t\*]*\b(gz_chan_\w+|gz_ch_\w+)\s*\([^;]*$", re.M)
SKIP_DIRS = {"core/superscalar", "core/tree", "core/node/zbgate.c"}


def read(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return None


def strip_comments(src):
    src = re.sub(r"/\*.*?\*/", " ", src, flags=re.S)
    return re.sub(r"//[^\n]*", " ", src)


def ctest_registered(root, name):
    pat = re.compile(r"add_test\s*\(\s*NAME\s+" + re.escape(name) + r"\b")
    for d, dirs, files in os.walk(root):
        dirs[:] = [x for x in dirs if not x.startswith(".") and not x.startswith("build")]
        for f in files:
            if f == "CMakeLists.txt" or f.endswith(".cmake"):
                text = read(os.path.join(d, f)) or ""
                if pat.search(re.sub(r"#[^\n]*", " ", text)):
                    return True
    return False


def defined_and_called(src, fn):
    body = strip_comments(src)
    defined = re.search(r"\b(static\s+)?void\s+" + re.escape(fn) + r"\s*\(\s*void\s*\)\s*\{", body)
    calls = len(re.findall(r"\b" + re.escape(fn) + r"\s*\(\s*\)\s*;", body))
    return bool(defined) and calls >= 1


def channel_sources(root):
    out = []
    core = os.path.join(root, "core")
    for d, dirs, files in os.walk(core):
        dirs[:] = sorted(x for x in dirs if not x.startswith("."))
        for f in sorted(files):
            if not f.endswith((".c", ".h")):
                continue
            path = os.path.join(d, f)
            rel = os.path.relpath(path, root).replace(os.sep, "/")
            if any(rel == s or rel.startswith(s + "/") for s in SKIP_DIRS):
                continue
            src = strip_comments(read(path) or "")
            if "channel" in rel.lower() or CHANNEL_DEF.search(src):
                out.append((rel, src))
    return out


def check(root):
    errors = []
    for rel, name in REQUIRED_CTEST:
        text = re.sub(r"#[^\n]*", " ", read(os.path.join(root, rel)) or "")
        if not re.search(r"add_test\s*\(\s*NAME\s+" + re.escape(name) + r"\b", text):
            errors.append("%s: the required test %s is not registered" % (rel, name))
    for rel, fn in REQUIRED_FUNCTIONS:
        src = read(os.path.join(root, rel))
        if src is None or not defined_and_called(src, fn):
            errors.append("%s: the required test function %s() is not defined and called" % (rel, fn))
    chan = channel_sources(root)
    if chan:
        names = ", ".join(r for r, _ in chan)
        if not any(GATE_CALL.search(src) for _, src in chan):
            errors.append("channel code (%s) never calls gz_c_zb_credit: every change to what a member is owed "
                          "must pass the zero-balance gate (safety-rule.md 12)" % names)
        if not ctest_registered(root, CHANNEL_CTEST):
            errors.append("channel code (%s) without the required test %s: an INTERIM factory's channel must be "
                          "shown to hold no balance on every path that credits" % (names, CHANNEL_CTEST))
    return errors


def main(argv):
    root = argv[1] if len(argv) > 1 else os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    errors = check(root)
    for e in errors:
        print("zero-balance gate: " + e)
    if errors:
        return 1
    print("zero-balance gate: required tests present; %s" %
          ("channel code gated and tested" if channel_sources(root) else "no channel code yet"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
