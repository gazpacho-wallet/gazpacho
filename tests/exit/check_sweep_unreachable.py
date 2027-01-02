#!/usr/bin/env python3
"""Nothing asks for a member's sweep while signer purpose 0x0612 is off (MT-84; docs/SLICE-3-PLAN.md 7.4).

usage: check_sweep_unreachable.py REPO [--program FILE ...] [--holds FILE ...]

The source half: outside the files that are the sweep, no product code, of a release or of a test build, names the
engine (gz_xsw_*), the wallet's construction (gzs_*), the signer's entry (gz_sg_ch_sweep), its test operation
(gzst_*), their headers, or the purpose's number. So neither the host's recovery (core/node/recslot.c) nor the exit of
the funded attempt (core/node/exitslot.c) can ask for one, whatever either of them spends.
The linked half: no --program (gazpacho, gazpacho-test) holds one of those symbols, the refusing entry included; every
--holds, a test that does use them, must show at least one, so the look at the programs could fail.
Switching the purpose on (docs/MILESTONE-TEMPORARY.md section 7, row 17) replaces this check with its own.
"""
import os
import re
import subprocess
import sys

DIRS = ("core", "program", "ports", "wallet", "signer", "sim", "fuzz", "web")
OWN = {"core/exit/exit_sweep.c", "core/exit/include/gazpacho/exit_sweep.h", "wallet/sweep/src/sweep.c",
       "wallet/sweep/include/gazpacho/wallet_sweep.h", "signer/chan_sweep.c"}
NAMES = r"(?:gz_xsw_\w+|gzs_\w+|gz_sg_ch_sweep(?:_t)?|gzst_\w+)"
CALLS = re.compile(r"\b%s\b|\b(?:exit_sweep|wallet_sweep|sweep_test_hook)\.h|\b0[xX]0*612[uU]?\b" % NAMES)
SYMBOL = re.compile(r"%s$" % NAMES)
# The declarations, and nothing else, in the two signer headers that hold them.
DECLARED = {
    "signer/include/gazpacho/signer_channel.h": (
        "} gz_sg_ch_sweep_t;",
        "gz_sg_err_t gz_sg_ch_sweep(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, const uint8_t *raw, size_t len,",
        "uint32_t wallet_index, gz_sg_ch_sweep_t *out);"),
    "signer/internal.h": (
        "uint32_t gzst_sg_recv_mark(const gz_signer_t *sg);",
        "gz_sg_err_t gzst_sg_ch_sweep(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, const uint8_t *raw, size_t len,",
        "uint32_t wallet_index, gz_sg_ch_sweep_t *out, int *why);"),
}


def code(text):
    """`text` without comments, its line numbers kept."""
    return re.sub(r"/\*.*?\*/|//[^\n]*", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)


def uses(text, declared=()):
    """(line number, line) of every line of code that names the sweep and is not one of `declared`."""
    return [(i, line.strip()) for i, line in enumerate(code(text).split("\n"), 1)
            if CALLS.search(line) and line.strip() not in declared]


def in_source(root):
    out, seen = [], set()
    for top in DIRS:
        for d, sub, names in os.walk(os.path.join(root, top)):
            sub[:] = [s for s in sub if s != "tests"]
            for n in sorted(names):
                if not n.endswith((".c", ".h", ".cc", ".cpp", ".inc")):
                    continue
                rel = os.path.relpath(os.path.join(d, n), root).replace(os.sep, "/")
                seen.add(rel)
                if rel in OWN:
                    continue
                with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                    out += ["%s:%d: %s" % (rel, i, line) for i, line in uses(f.read(), DECLARED.get(rel, ()))]
    return out + ["%s is not there" % p for p in sorted((OWN | set(DECLARED)) - seen)]


def symbols(path):
    """The sweep's symbols in a linked file; it must have a symbol table."""
    r = subprocess.run(["nm", path], capture_output=True, text=True)
    names = [line.split()[-1] for line in r.stdout.splitlines() if line.strip()]
    if r.returncode != 0 or "main" not in names:
        raise RuntimeError("%s: nm found no symbol table" % path)
    return sorted(set(n for n in names if SYMBOL.match(n)))


def self_test():
    assert uses("a\n/* gz_xsw_next */\nint x = gz_xsw_next(s); // gzs_check") == [(3, "int x = gz_xsw_next(s);")]
    for bad in ('#include "gazpacho/exit_sweep.h"', "gzs_check(a);", "e = gz_sg_ch_sweep(sg);", "ask(0x0612);", "ask(0x612u);"):
        assert uses(bad) and not uses(bad, (bad,)), bad
    assert not uses("gz_sg_host_sweep(sg); sg_sweep_forget(sg); x = 0x0611; gz_sweep_due(); y = 0x06120;")
    assert SYMBOL.match("gz_sg_ch_sweep") and not SYMBOL.match("gz_sg_host_sweep")


def main(argv):
    self_test()
    root, programs, holds, to = argv[1], [], [], None
    for a in argv[2:]:
        if a in ("--program", "--holds"):
            to = programs if a == "--program" else holds
        else:
            to.append(a)
    bad = in_source(root)
    for p in programs:
        bad += ["%s holds %s" % (os.path.basename(p), n) for n in symbols(p)]
    bad += ["%s: a program that uses the sweep shows none of its symbols" % os.path.basename(p)
            for p in holds if not symbols(p)]
    for b in bad:
        print(b)
    print("FAIL: %d" % len(bad) if bad else "PASS: nothing asks for a member's sweep (%d programs, %d that would show it)"
          % (len(programs), len(holds)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
