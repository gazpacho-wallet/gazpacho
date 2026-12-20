#!/usr/bin/env python3
"""Journal record type numbers are unique (spec/journal.md section 9; the
exit_hold/payouts_held collision of C365 is the case it guards).

Checks:
  1. every row of spec/journal.md's record tables (| `0x........` | `name` |)
     names a different number and a different record;
  2. every number is even (journal.md: odd numbers are reserved), but for
     the rows of ODD_OK, each by number and name, whose row says **Odd**
     (an older program skips them: journal.md 9, the odd/even rule);
  3. every record type constant in the code (#define GZ_..._REC_... 0x........)
     is a number of that table, and no number is given two constants whose
     names say different records within one header.

usage: tools/check-journal-codes.py [ROOT]
Exits 1 on the first kind of failure, listing every case. Standard library only.
"""
import os
import re
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROW = re.compile(r"^\| `(0x[0-9a-f]{8})` \| `([a-z_0-9]+)`")
# The odd record types a design chose on purpose: number -> name. diag_mode: docs/notes/diag-explain.md
# 10.2, D1 (merged design #204): a program that does not know it skips it, which fails toward off.
ODD_OK = {"0x000d0027": "diag_mode"}
DEF = re.compile(r"#define (GZ_[A-Z0-9_]*REC_[A-Z0-9_]+)\s+(0x[0-9a-fA-F]{8})u?\b")


def main():
    bad = []
    by_code, by_name = {}, {}
    with open(os.path.join(ROOT, "spec", "journal.md")) as f:
        for n, line in enumerate(f, 1):
            m = ROW.match(line)
            if not m:
                continue
            code, name = m.group(1), m.group(2)
            if code in by_code and by_code[code][0] != name:
                bad.append("journal.md:%d: %s is %s and also %s (line %d)" % (n, code, name, by_code[code][0], by_code[code][1]))
            if name in by_name and by_name[name][0] != code:
                bad.append("journal.md:%d: %s is %s and also %s (line %d)" % (n, name, code, by_name[name][0], by_name[name][1]))
            if int(code, 16) & 1 and not (ODD_OK.get(code) == name and "**Odd**" in line):
                bad.append("journal.md:%d: %s is odd" % (n, code))
            by_code.setdefault(code, (name, n))
            by_name.setdefault(name, (code, n))
    if not by_code:
        bad.append("journal.md: no record table found")
    for top in ("core", "signer", "ports", "program", "wallet"):
        for d, _, files in os.walk(os.path.join(ROOT, top)):
            for fn in files:
                if not fn.endswith(".h"):
                    continue
                path = os.path.join(d, fn)
                seen = {}
                with open(path, errors="replace") as f:
                    for n, line in enumerate(f, 1):
                        m = DEF.search(line)
                        if not m:
                            continue
                        const, code = m.group(1), m.group(2).lower()
                        rel = os.path.relpath(path, ROOT)
                        if code not in by_code:
                            bad.append("%s:%d: %s = %s is not in journal.md's tables" % (rel, n, const, code))
                        if code in seen and seen[code] != const:
                            bad.append("%s:%d: %s and %s are both %s" % (rel, n, const, seen[code], code))
                        seen.setdefault(code, const)
    for b in bad:
        print(b)
    print("journal codes: %d records in the spec; %s" % (len(by_code), "FAIL" if bad else "unique"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
