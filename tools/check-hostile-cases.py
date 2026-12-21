#!/usr/bin/env python3
"""The threat-coverage check of the hostile suite (the hostile-first rule, docs/TESTING.md;
THREAT-MODEL-2 5.1 rule 7 and 5.5). Cheap: it reads three files and builds nothing,
so it runs on every PR (ctest hostile_cases_listed).

    check-hostile-cases.py [ROOT]        check the tree at ROOT (default: this one)
    check-hostile-cases.py --selftest    the check, then the same tree with one fault
                                         at a time, each of which must be refused

Checked:
  1. every case HH-n of THREAT-MODEL-2 5.2 has exactly one row in the test map (5.5),
     and the map names no case 5.2 lacks;
  2. a row's status is green, partial, red or owed; green and partial rows name ctests
     (in backticks) that are registered (add_test, or the hostile foreach);
  3. a red row's ctest is registered, listed in tests/hostile/expected-red.txt under the
     same case, and passes only on its "EXPECTED-RED HH-n: " line
     (PASS_REGULAR_EXPRESSION in the CMake file that registers it);
  4. every line of expected-red.txt is a red row of the map;
  5. every row names its earliest milestone.
"""
import os
import re
import shutil
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TM = os.path.join("docs", "design-2026-12", "THREAT-MODEL-2.md")
RED = os.path.join("tests", "hostile", "expected-red.txt")
MILESTONES = ("Slice 1.5", "before Slice 2", "before balances", "before mainnet", "later")
STATUSES = ("green", "partial", "red", "owed")


def section(text, start, end):
    a = text.find(start)
    b = text.find(end, a + 1) if a >= 0 else -1
    return text[a:b] if a >= 0 and b > a else ""


def registered(root):
    """{ctest name: the CMake text after its add_test} of every test the tree registers."""
    out = {}
    for d, _sub, files in os.walk(root):
        if "/build" in d or "/.git" in d or "/_deps" in d:
            continue
        for f in files:
            if f != "CMakeLists.txt":
                continue
            text = open(os.path.join(d, f), encoding="utf-8").read()
            for m in re.finditer(r"add_test\(\s*NAME\s+([A-Za-z0-9_${}.:-]+)", text):
                out[m.group(1)] = text[m.start():]
            for m in re.finditer(r"^\s*gz_\w*test\(\s*([A-Za-z0-9_]+)\s", text, re.M):   # gz_pay_test(name src ...)
                out.setdefault(m.group(1), text[m.start():])
            for m in re.finditer(r"foreach\(c ([^)]*)\)\s*\n\s*add_test\(NAME hostile_\$\{c\}", text):
                for c in m.group(1).split():
                    out["hostile_" + c] = text[m.start():]
    return out


def check(root):
    errs = []
    tm = open(os.path.join(root, TM), encoding="utf-8").read()
    cases = re.findall(r"^\*\*(HH-\d+)\. ", section(tm, "### 5.2 ", "### 5.3 "), re.M)
    rows = {}
    for line in section(tm, "### 5.5 ", "\n## ").splitlines():
        m = re.match(r"\|\s*(HH-\d+)\s*\|\s*([a-z]+)\s*\|([^|]*)\|([^|]*)\|", line)
        if m:
            if m.group(1) in rows:
                errs.append("%s: two rows in the test map" % m.group(1))
            rows[m.group(1)] = (m.group(2), re.findall(r"`([A-Za-z0-9_:]+)`", m.group(3)), m.group(4).strip())
    if not cases:
        errs.append("no case HH-n found in THREAT-MODEL-2 5.2")
    for c in cases:
        if c not in rows:
            errs.append("%s: in 5.2 but has no row in the test map (5.5)" % c)
    for c in rows:
        if c not in cases:
            errs.append("%s: a row in the test map but no case in 5.2" % c)
    tests = registered(root)
    red = {}
    for line in open(os.path.join(root, RED), encoding="utf-8"):
        if line.strip() and not line.startswith("#"):
            f = [x.strip() for x in line.split("|")]
            if len(f) != 4 or not all(f):
                errs.append("expected-red.txt: a line needs 4 fields: %r" % line.strip())
                continue
            red[f[0]] = f[1]
    for c, (status, names, milestone) in rows.items():
        if status not in STATUSES:
            errs.append("%s: status %r is not one of %s" % (c, status, STATUSES))
        if not any(milestone.startswith(m) for m in MILESTONES):
            errs.append("%s: earliest milestone %r is not one of %s" % (c, milestone, MILESTONES))
        if status in ("green", "partial", "red"):
            if not names:
                errs.append("%s: a %s row names no ctest" % (c, status))
            for n in names:
                if n not in tests:
                    errs.append("%s: ctest %s is not registered" % (c, n))
        if status == "red":
            if red.get(c) not in names:
                errs.append("%s: red, but not listed in expected-red.txt with its ctest" % c)
            elif not re.search(r'PASS_REGULAR_EXPRESSION\s+"EXPECTED-RED %s: "' % c, tests.get(red[c], "")[:1500]):
                errs.append("%s: ctest %s does not pass only on its EXPECTED-RED line" % (c, red[c]))
    for c in red:
        if rows.get(c, ("",))[0] != "red":
            errs.append("%s: listed in expected-red.txt but its map row is not red" % c)
    return errs, len(cases), sum(1 for r in rows.values() if r[0] == "red")


def selftest():
    errs, n, nred = check(ROOT)
    ok = not errs
    print(("ok   " if ok else "FAIL ") + "this tree: %d cases, %d red, %s" % (n, nred, errs or "no fault"))
    faults = [
        (RED, lambda t: "\n".join(l for l in t.splitlines() if not l.startswith("HH-12 ")) + "\n",
         "a red case dropped from expected-red.txt"),
        (TM, lambda t: re.sub(r"^\| HH-15 \|.*\n", "", t, count=1, flags=re.M), "a case with no map row"),
        (TM, lambda t: re.sub(r"^(\| HH-13 \| )owed", r"\1green", t, count=1, flags=re.M),
         "a green row naming no registered ctest"),
        (os.path.join("program", "CMakeLists.txt"),
         lambda t: t.replace('PASS_REGULAR_EXPRESSION "EXPECTED-RED HH-12: "', ""), "a red case that may pass on anything"),
    ]
    files = [TM, RED] + [os.path.relpath(os.path.join(d, "CMakeLists.txt"), ROOT)
                         for d, _s, fs in os.walk(ROOT) if "CMakeLists.txt" in fs and
                         not any(x in d for x in ("/build", "/.git", "/_deps"))]
    for rel, edit, what in faults:
        with tempfile.TemporaryDirectory() as tmp:
            for p in files:
                os.makedirs(os.path.dirname(os.path.join(tmp, p)), exist_ok=True)
                shutil.copy(os.path.join(ROOT, p), os.path.join(tmp, p))
            clean = not check(tmp)[0]
            path = os.path.join(tmp, rel)
            before = open(path, encoding="utf-8").read()
            after = edit(before)
            changed = after != before
            open(path, "w", encoding="utf-8").write(after)
            e, _n, _r = check(tmp)
            good = clean and changed and len(e) == 1
            ok = ok and good
            print(("ok   " if good else "FAIL ") + "refused: %s (%s)" % (what, e[:1] if e else "not refused"))
    print("PASS: hostile_cases_listed" if ok else "FAIL: hostile_cases_listed")
    return 0 if ok else 1


def main():
    if sys.argv[1:2] == ["--selftest"]:
        return selftest()
    root = sys.argv[1] if len(sys.argv) > 1 else ROOT
    errs, n, nred = check(root)
    for e in errs:
        print("FAIL " + e)
    print("%s: %d hostile cases, %d expected red" % ("FAIL" if errs else "PASS", n, nred))
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
