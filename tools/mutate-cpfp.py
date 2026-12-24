#!/usr/bin/env python3
"""Mutation run for the speed-up child's fee rules (wallet/tx/src/cpfp.c).

Each line of wallet/tx/tests/cpfp_mutants.txt is a deliberate small fault:

    NAME ## OLD ## NEW [## N]

OLD must occur exactly once in cpfp.c, or N says which occurrence (1-based).
Each mutant is applied to a scratch copy of cpfp.c (never to the source
tree), compiled with wallet/tx/tests/test_tx_cpfp.c and linked against an
already built tree's wallet libraries; the test must fail. A mutant the test
does not notice is a survivor; every survivor must carry a "# survivor:" note
in the list or be killed by a test.

usage: tools/mutate-cpfp.py BUILD_DIR [NAME...]
Exits 1 if any mutant survived without a triage note, or did not compile.
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "wallet", "tx", "src", "cpfp.c")
TEST = os.path.join(ROOT, "wallet", "tx", "tests", "test_tx_cpfp.c")
LIST = os.path.join(ROOT, "wallet", "tx", "tests", "cpfp_mutants.txt")
CC = os.environ.get("CC", "cc")
NL = chr(92) + "n"


def load():
    out, triaged = [], set()
    for line in open(LIST):
        line = line.rstrip("\n")
        if line.startswith("# survivor:"):
            triaged.add(line.split()[2])
            continue
        if not line.strip() or line.startswith("#"):
            continue
        f = [x.strip() for x in line.split(" ## ")]
        which = int(f[3]) if len(f) > 3 else 0
        out.append((f[0], "cpfp.c", f[1].replace(NL, "\n"), f[2].replace(NL, "\n"), which))
    return out, triaged


def run_one(build, m):
    name, _, old, new, which = m
    text = open(SRC).read()
    count = text.count(old)
    if (which == 0 and count != 1) or (which and count < which):
        return "bad-list (%d matches)" % count
    pos = -1
    for _ in range(which or 1):
        pos = text.index(old, pos + 1)
    work = tempfile.mkdtemp(prefix="mutcpfp-")
    try:
        src = os.path.join(work, "cpfp.c")
        open(src, "w").write(text[:pos] + new + text[pos + len(old):])
        exe = os.path.join(work, "t")
        inc = ["-I" + os.path.join(ROOT, p) for p in ("wallet/tx/include", "wallet/include", "core/superscalar/include")]
        inc.append("-I" + os.path.join(build, "_deps", "secp256k1-zkp-src", "include"))
        libs = [os.path.join(build, p) for p in ("wallet/tx/libgazpacho_wallet_tx.a", "wallet/libgazpacho_wallet_keys.a",
                                                 "libgazpacho_superscalar.a",
                                                 "_deps/secp256k1-zkp-build/src/libsecp256k1.a")]
        r = subprocess.run([CC, "-std=c11", "-O1", "-w", "-o", exe] + inc + [src, TEST] + libs + ["-lcrypto"],
                           capture_output=True)
        if r.returncode != 0:
            return "no-compile"
        try:
            r = subprocess.run([exe], capture_output=True, timeout=60)
        except subprocess.TimeoutExpired:
            return "killed (timeout)"
        return "killed" if r.returncode != 0 else "SURVIVED"
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    build, names = sys.argv[1], sys.argv[2:]
    mutants, triaged = load()
    if names:
        mutants = [m for m in mutants if m[0] in names]
    bad, counts = 0, {}
    for m in mutants:
        res = run_one(build, m)
        kind = res.split()[0]
        if kind == "SURVIVED" and m[0] in triaged:
            res, kind = "survived (triaged)", "triaged"
        counts[kind] = counts.get(kind, 0) + 1
        print("%-36s %s" % (m[0], res), flush=True)
        if kind in ("SURVIVED", "no-compile", "bad-list"):
            bad += 1
    print("mutants: %d; %s" % (len(mutants), ", ".join("%s %d" % kv for kv in sorted(counts.items()))))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
