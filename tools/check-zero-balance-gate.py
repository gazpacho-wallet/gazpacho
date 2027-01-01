#!/usr/bin/env python3
"""The zero-balance gate stays tested, and no channel code lands without it
(spec/safety-rule.md 12; trust audit G-1).

    python3 -I tools/check-zero-balance-gate.py [ROOT] [--build DIR]

Fails (exit 1) when:
  1. a required test of the gate is gone or emptied: the ctest
     tree_zero_balance_gate is not exactly "COMMAND test_tree_gate" on the
     executable built from tests/tree/test_tree_gate.c; or a required test
     function makes no CHECK, holds a return, or is not run from main as a
     top-level RUN_COUNTED(fn); statement before any return;
  2. with --build DIR (the ctest zero_balance_gate_guard): the built test
     programs, run, do not exit 0 with "RESULT: PASS", or a required function
     does not report "COUNTED fn: N checks, 0 failed" with N at least its
     floor below;
  3. channel code exists and is not gated and tested. Channel code is a C
     file under core/, ports/ or program/ whose path names a channel word
     (htlc, channel, chan, commit, commitment, splice, swap_in, fee_credit,
     balance, owed), or that defines a function named gz_chan_, gz_ch_,
     gz_htlc_, gz_ln_, gz_pay_, gz_splice_ or gz_lsp_, or whose name holds
     one of those words as a whole part. Files and functions reviewed as
     crediting no member are listed below (files pinned by their hash). Such
     code then needs
       - a live call of gz_c_zb_credit whose result is used (not under
         "#if 0", "if (0)", "0 &&" or "(void)"), and
       - the ctest channel_interim_zero_balance, running an executable the
         build makes (add_executable), which with --build is run and must
         pass: the channel engine's own test that an INTERIM factory's
         channel holds no balance on every path it can credit (the opening
         split, an HTLC added, a fee credit, a rotation, a splice or
         swap-in, a close paying more than 0).
Limits: the check reads names and text, not meaning. Channel code under
other words, or a gate call that is live but whose answer is ignored in a
way the text does not show, passes it; safety-rule.md 12 ("CI") lists this.
Standard library only. ROOT defaults to the repository holding this file.
"""
import hashlib
import os
import re
import subprocess
import sys

TREE_CMAKE = "core/tree/CMakeLists.txt"
TREE_CTEST = re.compile(r"add_test\s*\(\s*NAME\s+tree_zero_balance_gate\s+COMMAND\s+test_tree_gate\s*\)")
TREE_EXE = re.compile(r"add_executable\s*\(\s*test_tree_gate\s+\$\{GZ_TREE_TESTS\}/test_tree_gate\.c\s*\)")
# (source, function, executable, floor): the floor is the count of checks each made when it was set; lower it
# only with a reason in the PR.
REQUIRED = [
    ("tests/tree/test_tree_gate.c", "interim_nonzero_balance_refused", "test_tree_gate", 154),
    ("tests/tree/test_tree_gate.c", "design2_balance_not_refused", "test_tree_gate", 112),
    ("tests/tree/test_tree_checks.c", "zero_balance_at_signing", "test_tree_checks", 39),
    ("tests/node/test_node_lobby.c", "test_zero_balance_gate_composite", "test_node_lobby", 50),
]
CHANNEL_CTEST = "channel_interim_zero_balance"
SCAN_DIRS = ["core", "ports", "program"]
GATE_FILES = {"core/tree/gate.c", "core/node/zbgate.c"}   # the gate itself
WORDS = {"htlc", "htlcs", "channel", "channels", "chan", "chans", "commit", "commitment", "commitments", "splice",
         "splices", "splicing", "balance", "balances", "owed"}
PAIRS = [("swap", "in"), ("fee", "credit")]
PREFIX = re.compile(r"^gz_(chan|ch|htlc|ln|pay|splice|lsp)_\w*$")
DEF = re.compile(r"^[A-Za-z_][\w \t\*]*?\b([A-Za-z_]\w*)\s*\([^;]*$", re.M)
# Reviewed: crediting no member.
REVIEWED_FILES = {
    # the SuperScalar import (core/superscalar/IMPORT.md), built for its helpers (keys, scripts, fees): its
    # channel and HTLC code is no channel engine of Gazpacho's; pinned, so a change to it is reviewed here again
    "core/superscalar/include/superscalar/channel.h":
        "7d6363f12eabc3d52b8d7d8d1c8ba430b521d9450a1d5d0d0859db8cd46a03b6",
    "core/superscalar/include/superscalar/factory.h":
        "69f20688da076229cf55b5297327e9a48927d938034c3565ad27f5545b38db2d",
    "core/superscalar/include/superscalar/htlc_fee_bump.h":
        "0488b79e75b6aed22beb76f48780b319f9bbdf4e1889d4252c8dce585a5299ce",
    "core/superscalar/include/superscalar/tapscript.h":
        "7403755ad5e3628258d9c3af3a8e5195566a0873c71501c61e1c2c7d786d26fb",
    "core/superscalar/src/factory.c":
        "baded0cadf29b6bb8603caaf6aed5e69cd67647335c3b678780f8a2d19f309fa",
    "core/superscalar/src/fee.c":
        "3f9c85452f89bb123a63d6ea48539d7bd0ead9339fd8ce17096123e326a5ef59",
    "core/superscalar/src/htlc_fee_bump.c":
        "e9a861767543d523599b80b163c1068d6fd60f4c09ebbe6598df6c8eb83e2517",
    "core/superscalar/src/tapscript.c":
        "192b1d26a495a51974bd96b87e74e6d9911bb4fe4128662e93be08614a33e188",
}
REVIEWED_FUNCS = {
    ("core/exit/exit_engine.c", "owed_below"): "the exit plan's arithmetic: reads what the plan owes, credits nothing",
    ("core/exit/exit_engine.c", "gz_xe_owed_snapshot"): "the host's exit plan reads who is owed (fails closed); credits nothing",
    ("core/exit/exit_engine.c", "gz_xe_owed_no_channels"): "the snapshot's hook until a channel engine exists; answers, credits nothing",
    ("core/exit/exit_engine.c", "gz_xe_set_owed"): "W2: what the host's commitment would pay the member, the budget's input; read, credits nothing",
    ("program/executor.c", "port_test_owed"): "test builds only (GZP_TEST_BUILD, --test-owed): the snapshot's hook naming one member owed, so more is held; credits nothing",
    ("ports/storage/crypto/sc_core.c", "sc_commitment"): "a storage key commitment, not a Lightning one",
    ("ports/storage/crypto/sc_core.c", "sc_commitment_ok"): "as sc_commitment",
    ("ports/storage/crypto/sc_internal.h", "sc_commitment"): "as sc_commitment",
    ("ports/storage/crypto/sc_internal.h", "sc_commitment_ok"): "as sc_commitment",
    ("ports/storage/crypto/sc_files.c", "gz_sc_setup_commit"): "commits a storage setup to disk",
    ("core/funding/funding.c", "commit_signed"): "saves the funding transaction's signed state; no member amount",
    ("core/node/exitslot.c", "gz_c_channel_state"): "the member's exit plan and leave read whether it has a channel and what it owes the member (the channel part's record); credits nothing",
    ("core/node/exitslot.c", "gz_c_test_channel"): "test builds only (GZ_TEST_KINDS): sets what gz_c_channel_state answers; credits nothing",
    # BOLT 1 init feature bits (PR #404; discovery's transport offers and reads bit 449, ports/net/peers.c). These
    # two names in these two files only, each exactly: no pattern. A feature field carries no amount.
    ("ports/net/lnmsg.c", "gz_ln_init_write_features"): "writes BOLT 1 init with a feature field (bits only); no amount, credits nothing",
    ("ports/net/lnmsg.h", "gz_ln_init_write_features"): "as in lnmsg.c (its prototype)",
    ("ports/net/lnmsg.c", "gz_ln_init_has_bit"): "reads one feature bit of a received BOLT 1 init; no amount, credits nothing",
    ("ports/net/lnmsg.h", "gz_ln_init_has_bit"): "as in lnmsg.c (its prototype)",
}
# BOLT 1 setup messages (init, ping, pong, alert): carry no amount
LN_SETUP = re.compile(r"^gz_ln_(init|ping|pong|alert)_(read|write|check)$")


def read(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return None


def sha256(path):
    try:
        with open(path, "rb") as f:
            return hashlib.sha256(f.read()).hexdigest()
    except OSError:
        return None


def strip_c(src):
    """Comments, string and character literals blanked; "#if 0" (or false) blocks removed."""
    src = re.sub(r"/\*.*?\*/", " ", src, flags=re.S)
    src = re.sub(r"//[^\n]*", " ", src)
    src = re.sub(r'"(\\.|[^"\\\n])*"', '""', src)
    src = re.sub(r"'(\\.|[^'\\\n])*'", "''", src)
    out, depth, dead = [], 0, 0
    for line in src.split("\n"):
        s = line.strip()
        if re.match(r"#\s*if", s):
            depth += 1
            if not dead and re.match(r"#\s*if\s+(0|false)\b", s):
                dead = depth
            elif dead:
                pass
        elif re.match(r"#\s*endif", s):
            if dead == depth:
                dead = 0
                depth -= 1
                continue
            depth -= 1
        elif dead and dead == depth and re.match(r"#\s*(else|elif)", s):
            dead = 0
            continue
        out.append("" if dead else line)
    return "\n".join(out)


def strip_cmake(text):
    return re.sub(r"#[^\n]*", " ", text or "")


def body_of(src, fn):
    """The body of `fn`'s definition (between its braces), or None."""
    m = re.search(r"\b" + re.escape(fn) + r"\s*\([^;{)]*\)\s*\{", src)
    if not m:
        return None
    i, depth = m.end(), 1
    while i < len(src) and depth:
        depth += {"{": 1, "}": -1}.get(src[i], 0)
        i += 1
    return src[m.end():i - 1] if depth == 0 else None


def top_statements(body):
    """The statements at the top level of a function body, as text."""
    out, cur, depth, paren = [], [], 0, 0
    for ch in body:
        cur.append(ch)
        if ch == "(":
            paren += 1
        elif ch == ")":
            paren -= 1
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0 and paren == 0:
                out.append("".join(cur).strip())
                cur = []
        elif ch == ";" and depth == 0 and paren == 0:
            out.append("".join(cur).strip())
            cur = []
    return [s for s in out if s]


def check_required(root):
    errors = []
    cm = strip_cmake(read(os.path.join(root, TREE_CMAKE)))
    if not TREE_CTEST.search(cm) or not TREE_EXE.search(cm):
        errors.append("%s: the required test must be exactly add_test(NAME tree_zero_balance_gate COMMAND "
                      "test_tree_gate) on add_executable(test_tree_gate ${GZ_TREE_TESTS}/test_tree_gate.c)" % TREE_CMAKE)
    for rel, fn, _, _ in REQUIRED:
        src = read(os.path.join(root, rel))
        src = strip_c(src) if src is not None else ""
        body = body_of(src, fn)
        if body is None:
            errors.append("%s: the required test function %s() is not defined" % (rel, fn))
            continue
        if "CHECK(" not in body or re.search(r"\breturn\b", body):
            errors.append("%s: the required test function %s() must make its CHECKs and hold no return" % (rel, fn))
        main = body_of(src, "main")
        stmts = top_statements(main or "")
        want = "RUN_COUNTED(%s);" % fn
        ok = False
        for s in stmts:
            if re.sub(r"\s+", "", s) == want:
                ok = True
                break
            if re.match(r"return\b", s):
                break
        if not ok:
            errors.append("%s: main does not run %s as a top-level %s before any return" % (rel, fn, want))
    return errors


def word_hit(name):
    parts = [p for p in re.split(r"[^a-z0-9]+", name.lower()) if p]
    if any(p in WORDS for p in parts):
        return True
    return any(a in parts and b in parts and parts.index(b) == parts.index(a) + 1 for a, b in PAIRS)


def channel_sources(root):
    """(rel, src, why) for every channel file not reviewed."""
    out = []
    for top in SCAN_DIRS:
        for d, dirs, files in os.walk(os.path.join(root, top)):
            dirs[:] = sorted(x for x in dirs if not x.startswith("."))
            for f in sorted(files):
                if not f.endswith((".c", ".h")):
                    continue
                path = os.path.join(d, f)
                rel = os.path.relpath(path, root).replace(os.sep, "/")
                if rel in GATE_FILES:
                    continue
                if rel in REVIEWED_FILES and sha256(path) == REVIEWED_FILES[rel]:
                    continue
                src = strip_c(read(path) or "")
                why = []
                if word_hit(rel):
                    why.append("its path")
                for m in DEF.finditer(src):
                    name = m.group(1)
                    if name in ("if", "while", "for", "switch", "return", "sizeof"):
                        continue
                    if not (PREFIX.match(name) or word_hit(name)):
                        continue
                    if (rel, name) in REVIEWED_FUNCS or LN_SETUP.match(name):
                        continue
                    why.append(name + "()")
                if rel in REVIEWED_FILES and not why:
                    why.append("changed since it was reviewed")
                if why:
                    out.append((rel, src, why))
    return out


def live_gate_call(src):
    for m in re.finditer(r"\bgz_c_zb_credit\s*\(", src):
        start = max(src.rfind(";", 0, m.start()), src.rfind("{", 0, m.start()), src.rfind("}", 0, m.start())) + 1
        ctx = src[start:m.start()]
        if re.search(r"\bgz_zb_t\s*$", ctx):
            continue                                   # a declaration or definition
        if not ctx.strip() or re.search(r"\(\s*void\s*\)\s*$", ctx):
            continue                                   # the answer thrown away
        if re.search(r"\b(if|while)\s*\(\s*(0|false)\s*\)", ctx) or re.search(r"\b(0|false)\s*&&", ctx) \
                or re.search(r"\b(1|true)\s*\|\|", ctx):
            continue                                   # never reached
        return True
    return False


def cmake_files(root):
    for d, dirs, files in os.walk(root):
        dirs[:] = [x for x in dirs if not x.startswith(".") and not x.startswith("build")]
        for f in files:
            if f == "CMakeLists.txt" or f.endswith(".cmake"):
                yield os.path.join(d, f)


def channel_test_target(root):
    """The executable the ctest channel_interim_zero_balance runs, if the build makes it; else None."""
    texts = [strip_cmake(read(p)) for p in cmake_files(root)]
    targets = set()
    for t in texts:
        targets.update(re.findall(r"add_executable\s*\(\s*([A-Za-z_][\w-]*)\b", t))
    for t in texts:
        m = re.search(r"add_test\s*\(\s*NAME\s+" + CHANNEL_CTEST + r"\s+COMMAND\s+\$?<?[^\s)]*?([A-Za-z_][\w-]*)>?[\s)]", t)
        if m and m.group(1) in targets:
            return m.group(1)
    return None


def find_exe(build, name):
    for d, dirs, files in os.walk(build):
        dirs[:] = sorted(x for x in dirs if x not in ("CMakeFiles", "_deps") and not x.startswith("."))
        if name in files:
            p = os.path.join(d, name)
            if os.access(p, os.X_OK):
                return p
    return None


def run_exe(build, name):
    """(output, error): the program's output, or why it could not be taken as passing."""
    p = find_exe(build, name)
    if p is None:
        return None, "%s is not built under %s" % (name, build)
    try:
        r = subprocess.run([p], capture_output=True, text=True, timeout=1800)
    except (OSError, subprocess.TimeoutExpired) as e:
        return None, "%s did not run: %s" % (name, e)
    lines = r.stdout.strip().split("\n")
    if r.returncode != 0 or not re.match(r"RESULT: PASS \(\d+ checks\)$", lines[-1] if lines else ""):
        return None, "%s did not pass (exit %d)" % (name, r.returncode)
    return r.stdout, None


def check_runs(root, build, chan):
    errors, outputs = [], {}
    for _, fn, exe, floor in REQUIRED:
        if exe not in outputs:
            outputs[exe] = run_exe(build, exe)
        out, err = outputs[exe]
        if err:
            errors.append(err)
            continue
        m = re.search(r"^COUNTED " + re.escape(fn) + r": (\d+) checks, (\d+) failed$", out, re.M)
        if not m or int(m.group(2)) != 0 or int(m.group(1)) < floor:
            errors.append("%s: %s() did not report at least %d checks, 0 failed (%s)" %
                          (exe, fn, floor, m.group(0) if m else "no COUNTED line"))
    if chan:
        target = channel_test_target(root)
        if target:
            _, err = run_exe(build, target)
            if err:
                errors.append("%s: %s" % (CHANNEL_CTEST, err))
    return errors


def check(root, build=None):
    errors = check_required(root)
    chan = channel_sources(root)
    if chan:
        names = "; ".join("%s (%s)" % (r, ", ".join(w)) for r, _, w in chan)
        if not any(live_gate_call(src) for _, src, _ in chan):
            errors.append("channel code [%s] never calls gz_c_zb_credit on a live path with its answer used: every "
                          "change to what a member is owed must pass the zero-balance gate (safety-rule.md 12)" % names)
        if not channel_test_target(root):
            errors.append("channel code [%s] without the required test %s on an executable the build makes: an "
                          "INTERIM factory's channel must be shown to hold no balance on every path that credits"
                          % (names, CHANNEL_CTEST))
    if build:
        errors += check_runs(root, build, chan)
    return errors, chan


def main(argv):
    args = argv[1:]
    build = None
    if "--build" in args:
        i = args.index("--build")
        if i + 1 >= len(args):
            print("zero-balance gate: --build needs a directory")
            return 2
        build = args[i + 1]
        del args[i:i + 2]
    root = args[0] if args else os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    errors, chan = check(root, build)
    for e in errors:
        print("zero-balance gate: " + e)
    if errors:
        return 1
    print("zero-balance gate: required tests present%s; %s" %
          (", run and counted" if build else "", "channel code gated and tested" if chan else "no channel code yet"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
