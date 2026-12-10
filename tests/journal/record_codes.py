#!/usr/bin/env python3
"""journal_record_codes: no two record types share a journal code.

    python3 -I record_codes.py [REPO_ROOT]

spec/journal.md's registry (section 9.1's tables, one row per record:
| `0xAAAARRRR` | `name` | ...) is the authority. Checked:

  1. every code in the registry names exactly one record, and every record
     name has exactly one code;
  2. every record-type constant in the C sources (#define GZ_..._REC_... or
     GZ_RECORD_... with a 32-bit value in a journal area) is a registered code,
     so the code cannot write a type the registry gives to nothing, or reuse
     one by mistake under a new name; several names for the SAME record (the
     guard's three headers) are allowed, as they are one record;
  3. the journal's known-type list (ports/storage/journal.c) holds registered
     codes only, each once;
  4. the records named below are given the registry's code by their constant
     (the collision this test was written for: exit_hold first took
     0x0007001a, which the design-2 spec gives to payouts_held).
Exit 0 and "PASS", or 1 with every finding.
"""
import os
import re
import sys

ROOT = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.abspath(
    os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))

# Record name -> the constant that writes it (checked: same code as the registry).
NAMED = {
    "exit_hold": "GZ_XS_REC_HOLD",
    "exit_destination": "GZ_XS_REC_DEST",
    "exit_plan": "GZ_XE_REC_PLAN",
    "exit_started": "GZ_XE_REC_STARTED",
    "exit_sweep": "GZ_XE_REC_SWEEP",
    "guard": "GZ_RECORD_GUARD",
    "close_plan": "GZ_CLOSE_REC_PLAN",
    "close_status": "GZ_CLOSE_REC_STATUS",
    "close_approval": "GZ_CLOSE_REC_APPROVAL",
    "close_basis": "GZ_CL_REC_BASIS",
}

# Areas of journal records (PROTOCOL.md 10.4); the test builds' areas (0x7e57 to 0x7e5a) are not journal records
# of the registry.
TEST_AREAS = range(0x7e57, 0x7e5b)

failures = []


def fail(msg):
    failures.append(msg)


def registry():
    codes, names = {}, {}
    with open(os.path.join(ROOT, "spec", "journal.md"), encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            m = re.match(r"^\| `0x([0-9a-fA-F]{8})` \| `([a-z0-9_]+)` \|", line)
            if not m:
                continue
            code, name = int(m.group(1), 16), m.group(2)
            if code in codes:
                fail("spec/journal.md:%d: code 0x%08x given to `%s`, already `%s`" % (n, code, name, codes[code]))
            if name in names and names[name] != code:
                fail("spec/journal.md:%d: `%s` has two codes, 0x%08x and 0x%08x" % (n, name, names[name], code))
            codes.setdefault(code, name)
            names.setdefault(name, code)
    if len(codes) < 50:
        fail("spec/journal.md: only %d registry rows read; the table format changed?" % len(codes))
    return codes, names


def constants():
    found = {}
    pat = re.compile(r"#define\s+(GZ_\w*REC\w*|GZ_RECORD_\w+)\s+\(?(?:\(uint32_t\))?\s*0x([0-9a-fA-F]{8})[uU]?\b")
    for top in ("core", "ports", "program", "signer", "wallet"):
        for d, _, files in os.walk(os.path.join(ROOT, top)):
            for fn in files:
                if not fn.endswith((".h", ".c")):
                    continue
                p = os.path.join(d, fn)
                with open(p, encoding="utf-8", errors="replace") as f:
                    for n, line in enumerate(f, 1):
                        m = pat.search(line)
                        if m:
                            found.setdefault(m.group(1), []).append((int(m.group(2), 16), os.path.relpath(p, ROOT), n))
    return found


def known_list():
    with open(os.path.join(ROOT, "ports", "storage", "journal.c"), encoding="utf-8") as f:
        s = f.read()
    m = re.search(r"static const uint32_t known\[\] = \{(.*?)\};", s, re.S)
    if not m:
        fail("ports/storage/journal.c: the known-type list was not found")
        return []
    body = re.sub(r"/\*.*?\*/", "", m.group(1), flags=re.S)
    return [int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{8})", body)]


def main():
    codes, names = registry()
    consts = constants()
    by_code = {}
    for name, uses in consts.items():
        vals = {v for v, _, _ in uses}
        if len(vals) > 1:
            fail("%s has different values: %s" % (name, ", ".join("0x%08x" % v for v in sorted(vals))))
        for v, p, n in uses:
            if (v >> 16) in TEST_AREAS:
                continue
            if v not in codes:
                fail("%s:%d: %s = 0x%08x is not in spec/journal.md's registry" % (p, n, name, v))
            by_code.setdefault(v, set()).add(name)
    for rec, const in NAMED.items():
        if rec not in names:
            fail("spec/journal.md: no row for `%s`" % rec)
        elif const not in consts:
            fail("%s (the constant of `%s`) not found" % (const, rec))
        elif any(v != names[rec] for v, _, _ in consts[const]):
            fail("%s = 0x%08x, but spec/journal.md gives `%s` 0x%08x" % (const, consts[const][0][0], rec, names[rec]))
    known = known_list()
    seen = set()
    for v in known:
        if v in seen and v != 0x0001001c:   # seat_key is listed twice on purpose (its own comment and the K1 line)
            fail("ports/storage/journal.c: 0x%08x listed twice in the known types" % v)
        seen.add(v)
        if v not in codes:
            fail("ports/storage/journal.c: known type 0x%08x is not in spec/journal.md's registry" % v)
    if failures:
        for f in failures:
            print("FAIL " + f)
        print("journal_record_codes: %d finding(s)" % len(failures))
        return 1
    print("PASS: %d registry codes, each one record; %d record constants and %d known types all registered" %
          (len(codes), len(consts), len(known)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
