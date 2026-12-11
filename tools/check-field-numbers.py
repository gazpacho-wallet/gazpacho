#!/usr/bin/env python3
"""No two fields of one record type share a number (C428, after C365).

A journal record's fields are TLV types, and the code names them in an enum
per record type (for example core/funding/funding.c: P_* for funding_plan,
S1_* for funding_signed, T_* for funding_status). C compilers accept two
enumerators with one value, so a merge that adds a field on each side with
the same number (funding_status field 42: T_WHY and T_PROFILE) compiles and
writes two meanings under one type.

This check reads every enum of the C sources under SOURCE-DIR whose
enumerators all have an explicit, even, decimal value (the form of a record's
field table; an enum with any other member is not a field table) and fails
when one value appears twice in such an enum. It also fails, as a self-test,
if it finds no field table at all, or if --expect NAME is given and no field
table has an enumerator NAME (so the scan cannot silently stop matching).

usage: tools/check-field-numbers.py SOURCE-DIR [--expect NAME]...
"""
import os
import re
import sys

DIRS = ("core", "ports", "program", "signer")
ENUM = re.compile(r"\benum\s*(\w+\s*)?\{([^{}]*)\}", re.S)
MEMBER = re.compile(r"^\s*([A-Za-z_]\w*)\s*(?:=\s*(.+?))?\s*$", re.S)
COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)


def tables(text):
    """Yield (line, [(name, value)]) for each enum that is a field table."""
    clean = COMMENT.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), text)
    for m in ENUM.finditer(clean):
        members = []
        ok = True
        for part in m.group(2).split(","):
            if not part.strip():
                continue
            mm = MEMBER.match(part)
            if not mm or mm.group(2) is None or not re.fullmatch(r"[0-9]+", mm.group(2)):
                ok = False
                break
            v = int(mm.group(2))
            if v == 0 or v % 2:
                ok = False
                break
            members.append((mm.group(1), v))
        if ok and len(members) >= 2:
            yield clean.count("\n", 0, m.start()) + 1, members


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    src = argv[1]
    expect = []
    i = 2
    while i < len(argv):
        if argv[i] == "--expect" and i + 1 < len(argv):
            expect.append(argv[i + 1])
            i += 2
        else:
            print("unknown argument: " + argv[i])
            return 2
    bad = 0
    n_tables = 0
    names = set()
    for d in DIRS:
        for root, _, files in os.walk(os.path.join(src, d)):
            for f in sorted(files):
                if not f.endswith((".c", ".h")):
                    continue
                path = os.path.join(root, f)
                with open(path, encoding="utf-8", errors="replace") as fh:
                    text = fh.read()
                for line, members in tables(text):
                    n_tables += 1
                    seen = {}
                    for name, v in members:
                        names.add(name)
                        if v in seen:
                            print("%s:%d: field %d given to both %s and %s"
                                  % (os.path.relpath(path, src), line, v, seen[v], name))
                            bad += 1
                        else:
                            seen[v] = name
    if n_tables == 0:
        print("no field table found: the scan no longer matches the code")
        return 1
    for name in expect:
        if name not in names:
            print("no field table has %s: the scan no longer matches the code" % name)
            bad += 1
    print("%d field tables checked, %d duplicate or missing" % (n_tables, bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
