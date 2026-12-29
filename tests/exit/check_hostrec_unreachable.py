#!/usr/bin/env python3
"""The host's recovery is library code no program calls (MT-86; docs/design-2026-12/HOST-RECOVERY.md section 5, part 1).

usage: check_hostrec_unreachable.py [REPO]

Fails when product code other than the two files themselves names their calls. Part 2, which wires the engine into the
host's node, removes this check with MT-86.
"""
import os
import re
import sys

DIRS = ("core", "program", "ports", "wallet", "signer")
OWN = {"core/exit/exit_hostrec.c", "core/exit/include/gazpacho/exit_hostrec.h",
       "core/channel/chan_hostpub.c", "core/channel/include/gazpacho/channel_hostpub.h"}
CALLS = re.compile(r"\bgz_(?:xhr|chhp)_\w+|exit_hostrec\.h|channel_hostpub\.h")


def findings(root):
    out, seen = [], set()
    for top in DIRS:
        for d, sub, names in os.walk(os.path.join(root, top)):
            sub[:] = [s for s in sub if s != "tests"]
            for n in sorted(names):
                if not n.endswith((".c", ".h", ".cc", ".cpp", ".inc")):
                    continue
                rel = os.path.relpath(os.path.join(d, n), root).replace(os.sep, "/")
                if rel in OWN:
                    seen.add(rel)
                    continue
                with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                    for i, line in enumerate(f, 1):
                        if CALLS.search(line):
                            out.append("%s:%d: %s" % (rel, i, line.strip()))
    return out + ["%s is not there" % p for p in sorted(OWN - seen)]


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    bad = findings(root)
    for b in bad:
        print(b)
    print("FAIL: %d" % len(bad) if bad else "PASS: no product code calls the host's recovery")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
