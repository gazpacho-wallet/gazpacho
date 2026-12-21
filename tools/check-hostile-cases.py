#!/usr/bin/env python3
"""The threat-coverage check of the hostile suite (the hostile-first rule, docs/TESTING.md;
THREAT-MODEL-2 5.1 rule 7 and 5.5). Cheap: it reads three files and builds nothing,
so it runs on every PR (ctest hostile_cases_listed).

    check-hostile-cases.py [ROOT] [--build DIR]
                                         check the tree at ROOT (default: this one) and,
                                         with --build, the tests as CMake registered them
    check-hostile-cases.py --selftest [--build DIR]
                                         the check, then the same tree (and build) with
                                         one fault at a time, each of which must be refused

Checked:
  1. every case HH-n of THREAT-MODEL-2 5.2 has exactly one row in the test map (5.5),
     and the map names no case 5.2 lacks;
  2. a row's status is green, partial, red or owed; green and partial rows name ctests
     (in backticks) that are registered (add_test, or the hostile foreach), each a
     hostile_* ctest or one listed for that case in OUTSIDE, never this check or
     ci_changes, and none with WILL_FAIL or DISABLED; every case heading of 5.2 has the
     form "**HH-n. ";
  3. a red row's ctest is registered, listed in tests/hostile/expected-red.txt under the
     same case, runs a script of tests/hostile/, and passes only on its "EXPECTED-RED HH-n: "
     line: across every CMake file, exactly one PASS_REGULAR_EXPRESSION, equal to that
     line; LABELS exactly "hostile;expected-red" (so -LE slow cannot drop it); and no
     WILL_FAIL, DISABLED, SKIP_REGULAR_EXPRESSION, SKIP_RETURN_CODE or
     FAIL_REGULAR_EXPRESSION, by set_tests_properties or set_property(TEST ...), by
     name or through a variable that can name it. With --build DIR the same is checked
     on the properties CMake wrote into DIR's CTestTestfile.cmake, the ones ctest obeys,
     and no other property is allowed beyond TIMEOUT; this check's own ctest must pass
     --build and carry no such property either;
  4. every line of expected-red.txt is a red row of the map;
  5. every row names its earliest milestone;
  6. the gap table (5.4): each row's Before is existing, partial or missing and its
     Cover covered, partial or none; a covered or partial row names a case; every
     case or sub-case it names (HH-12, HH-12o, HH-7l, ...) is defined in 5.2; and
     the Counts line states exactly the table's totals.
"""
import os
import re
import shutil
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TM = "docs/design-2026-12/THREAT-MODEL-2.md"   # in tools/ci-changes.py TEST_INPUTS
RED = "tests/hostile/expected-red.txt"
MILESTONES = ("Slice 1.5", "before Slice 2", "before balances", "before mainnet", "later")
STATUSES = ("green", "partial", "red", "owed")


def section(text, start, end):
    a = text.find(start)
    b = text.find(end, a + 1) if a >= 0 else -1
    return text[a:b] if a >= 0 and b > a else ""


def skipped(root, d):
    """A build folder (a top-level build*), git's own folder, or fetched dependencies."""
    parts = os.path.relpath(d, root).split(os.sep)
    return parts[0].startswith("build") or ".git" in parts or "_deps" in parts


SILENCERS = ("WILL_FAIL", "DISABLED", "SKIP_REGULAR_EXPRESSION", "SKIP_RETURN_CODE", "FAIL_REGULAR_EXPRESSION")
RED_LABELS = "hostile;expected-red"
# Ctests outside the suite that a green or partial row may name, per case (unit tests of a case's engine half).
OUTSIDE = {"HH-16": ("test_payment_extpay", "test_payment_forward")}
NEVER = ("ci_changes", "hostile_cases_listed")


def calls(text, name):
    """[(offset, [token])] of every call `name(...)` in CMake text: tokens are bare words or quoted strings
    (quotes kept); comments skipped; a quoted ')' does not end the call."""
    out = []
    for m in re.finditer(r"(?<![\w])%s\s*\(" % re.escape(name), text, re.I):
        i, toks, depth = m.end(), [], 1
        while i < len(text):
            c = text[i]
            if c == "#":
                i = text.find("\n", i)
                i = len(text) if i < 0 else i
            elif c == '"':
                j = i + 1
                while j < len(text) and text[j] != '"':
                    j += 2 if text[j] == "\\" else 1
                toks.append(text[i:j + 1])
                i = j + 1
            elif c == "(":
                depth += 1
                i += 1
            elif c == ")":
                depth -= 1
                i += 1
                if depth == 0:
                    break
            elif c.isspace():
                i += 1
            else:
                j = i
                while j < len(text) and not text[j].isspace() and text[j] not in '()#"':
                    j += 1
                toks.append(text[i:j])
                i = j
        out.append((m.start(), toks))
    return out


def foreach_items(text):
    """[(start, end, var, [items] or None)] of the foreach blocks; None when the items are not literal."""
    out = []
    for m in re.finditer(r"foreach\(\s*(\w+)\s+([^)]*)\)(.*?)endforeach", text, re.S):
        items = m.group(2).split()
        lit = None if any("${" in x or x in ("IN", "RANGE", "LISTS", "ITEMS") for x in items) else items
        out.append((m.start(), m.end(), m.group(1), lit))
    return out


def names_of(token, at, loops):
    """The test names a name token stands for: exact names, or a regex when a variable cannot be resolved."""
    for start, end, var, items in loops:
        if start <= at < end and "${%s}" % var in token and items is not None:
            return [token.replace("${%s}" % var, x) for x in items]
    if "${" in token or "$<" in token:
        return [re.compile(re.sub(r"\\\$\\\{[^}]*\\\}", ".*", re.escape(token)) + "$")]
    return [token]


def registered(root):
    """{ctest name: the CMake text after its add_test} of every test the tree registers, and
    {ctest name: [(property, value)]} of every property any set_tests_properties or set_property(TEST)
    gives it, in file order (a name through an unresolved variable counts for every test it can match)."""
    out, props, wild = {}, {}, []
    for d, _sub, files in os.walk(root):
        if skipped(root, d):
            continue
        for f in files:
            if f != "CMakeLists.txt":
                continue
            text = open(os.path.join(d, f), encoding="utf-8").read()
            loops = foreach_items(text)
            for m in re.finditer(r"add_test\(\s*NAME\s+([A-Za-z0-9_${}.:-]+)", text):
                out[m.group(1)] = text[m.start():]
            for m in re.finditer(r"^\s*gz_\w*test\(\s*([A-Za-z0-9_]+)\s", text, re.M):   # gz_pay_test(name src ...)
                out.setdefault(m.group(1), text[m.start():])
            for m in re.finditer(r"foreach\(c ([^)]*)\)\s*\n\s*add_test\(NAME hostile_\$\{c\}", text):
                for c in m.group(1).split():
                    out["hostile_" + c] = text[m.start():]
            found = []
            for at, toks in calls(text, "set_tests_properties"):
                if "PROPERTIES" not in toks:
                    continue
                k = toks.index("PROPERTIES")
                kv = toks[k + 1:]
                found.append((at, toks[:k], [(kv[i], kv[i + 1] if i + 1 < len(kv) else "")
                                             for i in range(0, len(kv), 2)]))
            for at, toks in calls(text, "set_property"):
                if not toks or toks[0] != "TEST" or "PROPERTY" not in toks:
                    continue
                k = toks.index("PROPERTY")
                names = []
                for t in toks[1:k]:
                    if t in ("DIRECTORY", "APPEND", "APPEND_STRING"):
                        break
                    names.append(t)
                found.append((at, names, [(toks[k + 1] if k + 1 < len(toks) else "", " ".join(toks[k + 2:]))]))
            for at, names, kvs in found:
                for tok in names:
                    for n in names_of(tok, at, loops):
                        if isinstance(n, str):
                            props.setdefault(n, []).extend(kvs)
                        else:
                            wild.append((n, kvs))
    return out, props, wild


def props_of(name, props, wild):
    return list(props.get(name, [])) + [kv for rx, kvs in wild if rx.match(name) for kv in kvs]


def red_errors(c, test, kvs, where):
    """The errors of a red ctest's properties `kvs` [(property, value)]."""
    errs = []
    pre = [v for k, v in kvs if k == "PASS_REGULAR_EXPRESSION"]
    if pre != ['"EXPECTED-RED %s: "' % c]:
        errs.append('%s: ctest %s does not pass only on its EXPECTED-RED line (%s: PASS_REGULAR_EXPRESSION %s, '
                    'want exactly one, "EXPECTED-RED %s: ")' % (c, test, where, pre or "none", c))
    bad = sorted({k for k, _v in kvs if k in SILENCERS})
    if bad:
        errs.append("%s: ctest %s carries %s (%s): a red case must fail when it passes unexpectedly"
                    % (c, test, ", ".join(bad), where))
    labels = [v.strip('"') for k, v in kvs if k == "LABELS"]
    if labels != [RED_LABELS]:
        errs.append('%s: ctest %s has LABELS %s (%s), want exactly "%s"' % (c, test, labels, where, RED_LABELS))
    return errs


def build_tests(build):
    """{ctest name: (the add_test line, [(property, value)])} from every CTestTestfile.cmake under build."""
    out = {}
    for d, _s, files in os.walk(build):
        if "CTestTestfile.cmake" not in files:
            continue
        text = open(os.path.join(d, "CTestTestfile.cmake"), encoding="utf-8").read()
        for _at, toks in calls(text, "add_test"):
            if toks:
                out.setdefault(toks[0], [None, []])[0] = " ".join(toks[1:])
        for _at, toks in calls(text, "set_tests_properties"):
            if "PROPERTIES" in toks:
                k = toks.index("PROPERTIES")
                kv = toks[k + 1:]
                for n in toks[:k]:
                    out.setdefault(n, [None, []])[1].extend((kv[i], kv[i + 1] if i + 1 < len(kv) else "")
                                                         for i in range(0, len(kv), 2))
    return out


def build_errors(build, red):
    """The errors of the build's registrations: every red ctest as rule 3 says, with no property beyond
    LABELS, PASS_REGULAR_EXPRESSION and TIMEOUT; this check's own ctest passing --build and never silenced."""
    errs, bt = [], build_tests(build)
    if not any(v[0] is not None for v in bt.values()):
        return ["--build %s: no CTestTestfile.cmake with tests" % build]
    for c, test in red.items():
        if bt.get(test, [None])[0] is None:
            errs.append("%s: ctest %s is not registered in the build" % (c, test))
            continue
        cmd, kvs = bt[test]
        kvs = [(k, v) for k, v in kvs if k != "_BACKTRACE_TRIPLES"]
        errs += red_errors(c, test, kvs, "the build")
        other = sorted({k for k, _v in kvs} - {"LABELS", "PASS_REGULAR_EXPRESSION", "TIMEOUT"} - set(SILENCERS))
        if other:
            errs.append("%s: ctest %s carries %s in the build: a red case takes no other property"
                        % (c, test, ", ".join(other)))
        if "tests/hostile/" not in cmd.replace("\\", "/"):
            errs.append("%s: ctest %s does not run a script of tests/hostile/ in the build" % (c, test))
    own = bt.get("hostile_cases_listed")
    if own is None or own[0] is None or "--build" not in own[0] or {k for k, _v in own[1]} & set(SILENCERS):
        errs.append("hostile_cases_listed: not registered with --build, or silenced, in the build")
    return errs


GAP_ROW = re.compile(r"\|\s*(GP-\d+)\s*\|([^|]*)\|([^|]*)\|\s*([a-z]+)\b[^|]*\|([^|]*)\|\s*([a-z]+)\s*\|\s*$")
COUNTS = re.compile(r"\*\*Counts\*\*[^\n]*?(\d+) attacks\. Before: (\d+) existing, (\d+) partial, (\d+) missing\. "
                    r"Now: (\d+) covered, (\d+) partial, (\d+) none\.")


def gap_table(tm, defined):
    """The errors of 5.4 (rule 6)."""
    errs, rows = [], []
    sec = section(tm, "### 5.4 ", "### 5.5 ")
    for line in sec.splitlines():
        if line.startswith("| GP-"):
            m = GAP_ROW.match(line)
            if not m:
                errs.append("5.4: a row that does not parse: %r" % line[:60])
                continue
            gp, before, now, cover = m.group(1), m.group(4), m.group(5), m.group(6)
            rows.append((gp, before, cover))
            if before not in ("existing", "partial", "missing"):
                errs.append("%s: Before %r is not existing, partial or missing" % (gp, before))
            if cover not in ("covered", "partial", "none"):
                errs.append("%s: Cover %r is not covered, partial or none" % (gp, cover))
            named = re.findall(r"\bHH-\d+[a-z]?\b", now)
            if cover in ("covered", "partial") and not named:
                errs.append("%s: %s, but its Now names no case" % (gp, cover))
            for n in named:
                if n not in defined:
                    errs.append("%s: names %s, which 5.2 does not define" % (gp, n))
    if not rows:
        errs.append("5.4: no gap row found")
    if len({r[0] for r in rows}) != len(rows):
        errs.append("5.4: a GP id used twice")
    m = COUNTS.search(sec)
    got = (len(rows),) + tuple(sum(1 for r in rows if r[1] == k) for k in ("existing", "partial", "missing")) + \
        tuple(sum(1 for r in rows if r[2] == k) for k in ("covered", "partial", "none"))
    if not m:
        errs.append("5.4: no Counts line (N attacks. Before: ... Now: ...)")
    elif tuple(int(x) for x in m.groups()) != got:
        errs.append("5.4: the Counts line says %s, the table %s" % (tuple(int(x) for x in m.groups()), got))
    return errs


def check(root, build=None):
    errs = []
    tm = open(os.path.join(root, TM), encoding="utf-8").read()
    s52 = section(tm, "### 5.2 ", "### 5.3 ")
    cases = re.findall(r"^\*\*(HH-\d+)\. ", s52, re.M)
    for h in re.findall(r"^\*\*(HH-\d+[^\n]{0,3})", s52, re.M):
        if not re.match(r"HH-\d+\. ", h):
            errs.append('5.2: a case heading not in the form "**HH-n. ": %r' % ("**" + h))
    defined = set(cases) | set(re.findall(r"\*\*(HH-\d+[a-z])\b", s52))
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
    errs += gap_table(tm, defined)
    tests, props, wild = registered(root)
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
                if n == red.get(c):
                    continue
                if n in NEVER or not (n.startswith("hostile_") or n in OUTSIDE.get(c, ())):
                    errs.append("%s: ctest %s is not a hostile ctest nor listed for %s in OUTSIDE" % (c, n, c))
                bad = sorted({k for k, _v in props_of(n, props, wild) if k in ("WILL_FAIL", "DISABLED")})
                if bad:
                    errs.append("%s: ctest %s carries %s" % (c, n, ", ".join(bad)))
        if status == "red":
            if red.get(c) not in names:
                errs.append("%s: red, but not listed in expected-red.txt with its ctest" % c)
            else:
                errs += red_errors(c, red[c], props_of(red[c], props, wild), "the CMake files")
                if "tests/hostile/" not in tests.get(red[c], "")[:600]:
                    errs.append("%s: ctest %s does not run a script of tests/hostile/" % (c, red[c]))
    for c in red:
        if rows.get(c, ("",))[0] != "red":
            errs.append("%s: listed in expected-red.txt but its map row is not red" % c)
    own = tests.get("hostile_cases_listed", "")
    if not re.match(r"add_test\(NAME hostile_cases_listed\s+COMMAND [^)]*--selftest --build ", own):
        errs.append("hostile_cases_listed: its registration must run --selftest --build")
    elif {k for k, _v in props_of("hostile_cases_listed", props, wild)} & set(SILENCERS):
        errs.append("hostile_cases_listed: silenced")
    if build:
        errs += build_errors(build, red)
    return errs, len(cases), sorted(c for c, r in rows.items() if r[0] == "red")


CML = os.path.join("program", "CMakeLists.txt")
RED_TEST = "hostile_hh12_withheld_fulfil"


def append(text):
    return lambda t: t + "\n" + text + "\n"


# Source faults: (file, edit, what, a phrase the refusal must contain). The silencing edits are the one-line
# reactions to a failing test (re-check 1, R1-M1 and L-R1); each must fail this check, so it fails CI.
SOURCE_FAULTS = [
    (RED, lambda t: "\n".join(l for l in t.splitlines() if not l.startswith("HH-12 ")) + "\n",
     "a red case dropped from expected-red.txt", "expected-red.txt"),
    (TM, lambda t: re.sub(r"^\| HH-15 \|.*\n", "", t, count=1, flags=re.M), "a case with no map row", "no row"),
    (TM, lambda t: re.sub(r"^(\| HH-13 \| )owed", r"\1green", t, count=1, flags=re.M),
     "a green row naming no registered ctest", "names no ctest"),
    (TM, lambda t: re.sub(r"^\| HH-13 \| owed \| \|", "| HH-13 | green | `ci_changes` |", t, count=1, flags=re.M),
     "a green row naming ci_changes", "not a hostile ctest"),
    (TM, lambda t: re.sub(r"^\| HH-13 \| owed \| \|", "| HH-13 | green | `hostile_cases_listed` |", t, count=1,
                          flags=re.M), "a green row naming this check", "not a hostile ctest"),
    (TM, lambda t: t.replace("\n**HH-16. ", "\n**HH-17:** A new case.\n\n**HH-16. ", 1),
     "a case heading not written **HH-n. ", "heading"),
    (CML, lambda t: t.replace('PASS_REGULAR_EXPRESSION "EXPECTED-RED HH-12: "', ""),
     "a red case that may pass on anything", "EXPECTED-RED line"),
    (CML, lambda t: t.replace('PASS_REGULAR_EXPRESSION "EXPECTED-RED HH-12: "', 'PASS_REGULAR_EXPRESSION "HH-12"'),
     "a red case passing on a looser line", "EXPECTED-RED line"),
    (CML, append('set_tests_properties(%s PROPERTIES PASS_REGULAR_EXPRESSION "HH-12")' % RED_TEST),
     "a second pass expression appended (CMake keeps the last)", "EXPECTED-RED line"),
    (CML, append("set_tests_properties(%s PROPERTIES DISABLED TRUE)" % RED_TEST), "DISABLED appended", "DISABLED"),
    (CML, append('set_tests_properties(%s PROPERTIES SKIP_REGULAR_EXPRESSION "FAIL HH-12")' % RED_TEST),
     "SKIP_REGULAR_EXPRESSION appended", "SKIP_REGULAR_EXPRESSION"),
    (CML, append("set_tests_properties(%s PROPERTIES WILL_FAIL TRUE)" % RED_TEST), "WILL_FAIL appended", "WILL_FAIL"),
    (CML, append("set_tests_properties(%s PROPERTIES SKIP_RETURN_CODE 1)" % RED_TEST), "SKIP_RETURN_CODE appended",
     "SKIP_RETURN_CODE"),
    (CML, append('set_tests_properties(%s PROPERTIES FAIL_REGULAR_EXPRESSION "EXPECTED-RED")' % RED_TEST),
     "FAIL_REGULAR_EXPRESSION appended", "FAIL_REGULAR_EXPRESSION"),
    (CML, append("set_property(TEST %s PROPERTY WILL_FAIL TRUE)" % RED_TEST), "WILL_FAIL by set_property", "WILL_FAIL"),
    (CML, append("set(_r %s)\nset_tests_properties(${_r} PROPERTIES DISABLED TRUE)" % RED_TEST),
     "DISABLED through a variable", RED_TEST + " carries DISABLED"),
    (CML, lambda t: t.replace('LABELS "hostile;expected-red"', 'LABELS "hostile;expected-red;slow"'),
     "a red case labelled slow (out of -LE slow runs)", "LABELS"),
    (CML, lambda t: t.replace("tests/hostile/hh_claim.py case", "tools/echo-red.py case"),
     "a red case that no longer runs its probing script", "tests/hostile/"),
    (CML, lambda t: t.replace("check-hostile-cases.py --selftest --build ", "check-hostile-cases.py --selftest "),
     "this check registered without --build", "--build"),
    (TM, lambda t: re.sub(r"^(\| GP-11 \|.*?)HH-12o", r"\1HH-12z", t, count=1, flags=re.M),
     "a gap row naming a case 5.2 does not define", "does not define"),
    (TM, lambda t: re.sub(r"^(\| GP-11 \|.*\| )covered( \|)$", r"\1partial\2", t, count=1, flags=re.M),
     "a gap table whose Counts line no longer adds up", "Counts"),
]


def btappend(text):
    return lambda t: t + text + "\n"


# Build faults: edits of the CTestTestfile.cmake that holds the red ctest, as CMake would write them.
BUILD_FAULTS = [
    (btappend('set_tests_properties(%s PROPERTIES  WILL_FAIL "TRUE")' % RED_TEST), "WILL_FAIL in the build", "WILL_FAIL"),
    (btappend('set_tests_properties(%s PROPERTIES  DISABLED "TRUE")' % RED_TEST), "DISABLED in the build", "DISABLED"),
    (btappend('set_tests_properties(%s PROPERTIES  SKIP_REGULAR_EXPRESSION "FAIL HH-12")' % RED_TEST),
     "SKIP_REGULAR_EXPRESSION in the build", "SKIP_REGULAR_EXPRESSION"),
    (lambda t: t.replace('PASS_REGULAR_EXPRESSION "EXPECTED-RED HH-12: "', 'PASS_REGULAR_EXPRESSION "HH-12"'),
     "a looser pass expression in the build", "EXPECTED-RED line"),
    (btappend('set_tests_properties(%s PROPERTIES  ENVIRONMENT "GZ_X=1")' % RED_TEST),
     "another property in the build", "no other property"),
    (lambda t: re.sub(r"^add_test\(%s .*$" % RED_TEST, "", t, flags=re.M), "the red ctest not registered", "not registered"),
]


def selftest(build=None):
    errs, n, reds = check(ROOT, build)
    ok = not errs
    print(("ok   " if ok else "FAIL ") + "this tree%s: %d cases, expected red: %s, %s"
          % (" and build" if build else "", n, ", ".join(reds) or "none", errs or "no fault"))
    files = [TM, RED] + [os.path.relpath(os.path.join(d, "CMakeLists.txt"), ROOT)
                         for d, _s, fs in os.walk(ROOT) if "CMakeLists.txt" in fs and not skipped(ROOT, d)]
    for rel, edit, what, phrase in SOURCE_FAULTS:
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
            e = check(tmp)[0]
            good = clean and changed and any(phrase in x for x in e)
            ok = ok and good
            print(("ok   " if good else "FAIL ") + "refused: %s (%s)" % (what, [x for x in e if phrase in x][:1] or
                                                                         e[:1] or "not refused"))
    if build:
        cts = [os.path.relpath(os.path.join(d, "CTestTestfile.cmake"), build)
               for d, _s, fs in os.walk(build) if "CTestTestfile.cmake" in fs]
        home = [p for p in cts if ("add_test(%s " % RED_TEST) in open(os.path.join(build, p), encoding="utf-8").read()]
        red = dict((c, t) for c, t in [(x, RED_TEST) for x in reds])
        for edit, what, phrase in BUILD_FAULTS:
            with tempfile.TemporaryDirectory() as tmp:
                for p in cts:
                    os.makedirs(os.path.dirname(os.path.join(tmp, p)), exist_ok=True)
                    shutil.copy(os.path.join(build, p), os.path.join(tmp, p))
                clean = not build_errors(tmp, red)
                changed = False
                for p in home:
                    path = os.path.join(tmp, p)
                    before = open(path, encoding="utf-8").read()
                    after = edit(before)
                    changed = changed or after != before
                    open(path, "w", encoding="utf-8").write(after)
                e = build_errors(tmp, red)
                good = clean and changed and len(home) == 1 and any(phrase in x for x in e)
                ok = ok and good
                print(("ok   " if good else "FAIL ") + "refused: %s (%s)" % (what, [x for x in e if phrase in x][:1]
                                                                             or e[:1] or "not refused"))
    else:
        print("note: no --build given; the build's registrations were not checked")
    print("PASS: hostile_cases_listed" if ok else "FAIL: hostile_cases_listed")
    return 0 if ok else 1


def main():
    a = sys.argv[1:]
    build = None
    if "--build" in a:
        i = a.index("--build")
        build = a[i + 1] if i + 1 < len(a) else None
        del a[i:i + 2]
        if not build or not os.path.isdir(build):
            print("FAIL: --build needs the build folder")
            return 1
    if a[:1] == ["--selftest"]:
        return selftest(build)
    root = a[0] if a else ROOT
    errs, n, reds = check(root, build)
    for e in errs:
        print("FAIL " + e)
    print("%s: %d hostile cases, expected red: %s" % ("FAIL" if errs else "PASS", n, ", ".join(reds) or "none"))
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
