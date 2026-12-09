#!/usr/bin/env python3
"""DG-T10 at the level of entry types (spec/diagnostics.md 5.3 to 5.10, 16).

    python3 -I diag_schema.py SOURCE_ROOT

The entry types the spec's field tables define (the first column of the
tables of 5.3 to 5.9, which 5.10 calls the field registry) and the types of
the code's table (program/diag_types.c, `[GZD_T_*] = {"name", ...}`) must
agree both ways:

  - every type of the code's table is in the spec, except the diag.* types
    (the trace's own, 10.2 and 12, which have no field table) and test.*
    (the test build's controls);
  - every type of the spec is in the code's table, except those listed in
    NOT_BUILT below, each with the piece that will build it.

NOT_BUILT may only shrink: a listed type that the code's table now has
fails this test until its line is removed, and a type missing from both the
table and the list fails it too. Fields are not compared here: the spec
gives them in prose, with their enumerations inline.
"""
import os
import re
import sys

# The spec's types not yet in the code's table, and what will build them.
NOT_BUILT = {
    "engine.state": "DG-2 (the core's step explanation)",
    "engine.refused": "DG-2 (the core's step explanation)",
    "journal.start": "the journal's start entry (B14; DEVIATION in the PR)",
    "journal.failure": "the journal's failure entry (B14)",
    "program.kdf": "the KDF hook (B19)",
    "program.recovery": "the recovery hook (B19)",
    "clock.jump": "the clock-jump hook (B6)",
    "signer.request": "gz_sg_* wrappers (B20, the sweep)",
    "signer.answer": "gz_sg_* wrappers (B20, the sweep)",
    "watcher.check": "the watchtower (1.0.0)",
    "watcher.publish": "the watchtower (1.0.0)",
}
CODE_ONLY = re.compile(r"^(diag|test)\.")


def spec_types(text):
    out = set()
    a = text.index("### 5.3 ")
    b = text.index("### 5.10 ")
    for line in text[a:b].splitlines():
        m = re.match(r"^\| ([^|]+)\|", line)
        if not m:
            continue
        cell = m.group(1)
        names = re.findall(r"`([a-z]+\.[a-z_]+)`", cell)
        if names and re.fullmatch(r"[\s`a-z._/,]+", cell):
            out.update(names)
    return out


def code_types(text):
    return set(re.findall(r'\[GZD_T_[A-Z0-9_]+\]\s*=\s*\{\s*"([a-z_]+\.[a-z_]+)"', text))


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    root = sys.argv[1]
    with open(os.path.join(root, "spec", "diagnostics.md")) as f:
        spec = spec_types(f.read())
    with open(os.path.join(root, "program", "diag_types.c")) as f:
        code = code_types(f.read())
    fails = []
    if len(spec) < 40 or len(code) < 40:
        fails.append("too few types read (spec %d, code %d): the tables' form changed" % (len(spec), len(code)))
    for t in sorted(code - spec):
        if not CODE_ONLY.match(t):
            fails.append("%s is in the code's table but in no field table of the spec" % t)
    for t in sorted(spec - code):
        if t not in NOT_BUILT:
            fails.append("%s is in the spec but not in the code's table (build it, or list it in NOT_BUILT)" % t)
    for t in sorted(NOT_BUILT):
        if t in code:
            fails.append("%s is built now: remove it from NOT_BUILT" % t)
        if t not in spec:
            fails.append("%s is listed in NOT_BUILT but the spec has no such type" % t)
    for f in fails:
        print("FAIL " + f)
    print("diag_schema: spec %d types, code %d, both %d, not built %d" %
          (len(spec), len(code), len(spec & code), len(NOT_BUILT)))
    print("PASS" if not fails else "FAIL: %d" % len(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
