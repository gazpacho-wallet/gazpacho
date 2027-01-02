#!/usr/bin/env python3
"""The threat-coverage check of the hostile suite (the hostile-first rule, docs/TESTING.md;
THREAT-MODEL-2 5.1 rule 7 and 5.5). Cheap: it reads the documents, the CMake files, the
workflows and the build's ctest files, and builds nothing, so it runs on every PR (ctest
hostile_cases_listed).

    check-hostile-cases.py [ROOT] [--build DIR]
                                         check the tree at ROOT (default: this one) and,
                                         with --build, the tests as CMake registered them
    check-hostile-cases.py --selftest [--build DIR [--run-red]]
                                         the check, then the same tree (and build, and
                                         ran-marker) with one fault at a time, each of
                                         which must be refused; --run-red (CI's step
                                         outside ctest) first runs each red case's
                                         command itself
    check-hostile-cases.py --write-manifest --build DIR
                                         print the manifest of DIR's effective hostile
                                         ctests, to review and check in

Checked:
  1. every case HH-n of THREAT-MODEL-2 5.2 has exactly one row in the test map (5.5),
     and the map names no case 5.2 lacks;
  2. a row's status is green, partial, red or owed; green and partial rows name ctests
     (in backticks) that are registered (add_test, or the hostile foreach), each a
     hostile_* ctest or one listed for that case in OUTSIDE, never this check or
     ci_changes, and none with WILL_FAIL or DISABLED; the row of a case in REQUIRED is
     green and names each ctest required there, which the manifest holds with its command; every case heading of 5.2 has the
     form "**HH-n. ";
  3. a red row's ctest is registered, listed in tests/hostile/expected-red.txt under the
     same case, runs a script of tests/hostile/, and passes only on its "EXPECTED-RED HH-n: "
     line: across every CMake file, exactly one PASS_REGULAR_EXPRESSION, equal to that
     line; LABELS exactly "hostile;expected-red" (so -LE slow cannot drop it); and no
     WILL_FAIL, DISABLED, SKIP_REGULAR_EXPRESSION, SKIP_RETURN_CODE or
     FAIL_REGULAR_EXPRESSION, by set_tests_properties or set_property(TEST ...), by
     name or through a variable that can name it; FIXTURES_SETUP exactly "<ctest>_ran",
     which this check's own ctest requires (FIXTURES_REQUIRED), so ctest always runs the
     red case first; and its registration exactly its RED_COMMANDS form (its own script,
     the test build, this source tree, its work folder: no echo, no other binary or root).
     With --build DIR the same is checked on what CMake wrote into DIR's
     CTestTestfile.cmake, the file ctest obeys: no other property beyond TIMEOUT, the
     command token for token with this tree, this build and the configured Python, no
     command there but add_test, set_tests_properties and subdirs; this check's own ctest
     must pass --build on DIR itself and carry no silencing property either;
  3a. no ignore list (re-check 2, R2-M1, M-R4): no CTestCustom file in the sources or
     the build, no CMake file naming CTEST_CUSTOM_, CTestCustom or TEST_INCLUDE_FILES, and
     no workflow ctest run excluding fixtures (-FA, -FS, -FC) or, by a literal -E, a red
     ctest or this check;
  3b. with --build, each red case's ran-marker WORK/ran (WORK: its command's work folder)
     is exactly what its script's ran_record(exe, src) gives now (the tree, the binary's
     hash, the oracle's digest, the EXPECTED-RED verdict); it is deleted once read, so
     each check needs a run of the case of its own;
  3c. (round 4, the structural guarantee) the manifest tests/hostile/ctest-manifest.json
     keeps its own rules (manifest_errors), and with --build every hostile ctest's
     effective configuration, as `ctest --show-only=json-v1` gives it for the whole
     build, equals the manifest: the same tests, commands and properties
     (effective_errors); ci.yml runs this check outside ctest in every per-PR build job
     (outside_step_errors), and that step runs each red case itself (run_red);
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
GREEN_NEVER = ("WILL_FAIL", "DISABLED", "SKIP_REGULAR_EXPRESSION", "FAIL_REGULAR_EXPRESSION", "PASS_REGULAR_EXPRESSION")
# Ctests outside the suite that a green or partial row may name, per case (unit tests of a case's engine half).
OUTSIDE = {"HH-16": ("test_payment_extpay", "test_payment_forward"), "HH-23": ("program_factories",),
           "HH-30": ("chain_guard", "program_chain_real_hang", "program_chain_real_decoy", "program_chain_real_early",
                     "program_chain_real_two-slow", "program_chain_real_crowd1", "program_chain_real_crowd2",
                     "program_chain_real_crowd3", "program_chain_real_rows", "program_chain_real_backlog"),
           "HH-31": ("chain_guard", "program_chain_real_bytes", "program_chain_real_tip"),
           "HH-42": ("node_solo_gate_walk",), "HH-48": ("node_planfirst", "node_planfirst_release")}
# Ctests a case's row must name, whatever else it names, in the manifest with the command that row means: the one test
# that sees the good case pass, where every other test of the case is content with a refusal. node_solo_gate_walk is the
# only test of the zero-balance gate that sees a solo tree's member credited (over the library that loads a solo tree).
REQUIRED = {"HH-42": {"node_solo_gate_walk": ["${BUILD}/test_node_solo", "solo-gate"]}}
NEVER = ("ci_changes", "hostile_cases_listed")
OWN = "hostile_cases_listed"
# The one command each red ctest may run (re-check 2, R2-M1 and M-R4), keyed by ctest: its script, which must
# write WORK/ran with ran_record(exe, src) before its EXPECTED-RED line, the binary it is given and its work
# folder. In the CMake source it is RED_SRC_FORM, token for token; in the build, the same with CMake's values
# (build_errors). So a swapped binary, source root or script, or an echo of the EXPECTED-RED line, is refused.
RED_COMMANDS = {"hostile_hh12_withheld_fulfil": ("tests/hostile/hh_claim.py", "gazpacho-test", "hostile_hh12")}
RED_SRC_FORM = ["${GZP_PY}", "${CMAKE_SOURCE_DIR}/%s", "case", "$<TARGET_FILE:%s>", "${CMAKE_SOURCE_DIR}",
                "${CMAKE_CURRENT_BINARY_DIR}/%s"]
OWN_SRC_FORM = ["NAME", OWN, "COMMAND", "${GZP_PY}", "${CMAKE_SOURCE_DIR}/tools/check-hostile-cases.py", "--selftest",
                "--build", "${CMAKE_BINARY_DIR}"]
RAN = "ran"


def fixture(test):
    """The fixture a red ctest sets up and this check's ctest requires: ctest then runs the red case before the
    check in every run that selects the check (a fixture's setup is added even to -R, -E and label runs)."""
    return test + "_ran"


def unq(v):
    return v[1:-1] if len(v) >= 2 and v[0] == v[-1] == '"' else v


def red_src_form(test):
    script, exe, work = RED_COMMANDS[test]
    return ["NAME", test, "COMMAND", RED_SRC_FORM[0], RED_SRC_FORM[1] % script, RED_SRC_FORM[2],
            RED_SRC_FORM[3] % exe, RED_SRC_FORM[4], RED_SRC_FORM[5] % work]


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
    setup = [unq(v) for k, v in kvs if k == "FIXTURES_SETUP"]
    if setup != [fixture(test)]:
        errs.append("%s: ctest %s has FIXTURES_SETUP %s (%s), want exactly %s, which %s requires, so the case runs "
                    "before the check reads its ran-marker" % (c, test, setup, where, fixture(test), OWN))
    return errs


def own_requires(kvs, red):
    """The fixtures of red ctests that this check's ctest does not require (empty: all required)."""
    req = set()
    for k, v in kvs:
        if k == "FIXTURES_REQUIRED":
            req |= set(unq(v).split(";"))
    return sorted(fixture(t) for t in red.values() if fixture(t) not in req)


def build_tests(build):
    """{ctest name: [[the add_test tokens, unquoted], [(property, value)], the CTestTestfile.cmake's folder
    relative to build]} from every CTestTestfile.cmake under build; and the errors of a CTestTestfile.cmake
    holding anything but add_test, set_tests_properties and subdirs (an include() is TEST_INCLUDE_FILES: a
    script ctest runs that can change any test)."""
    out, errs = {}, []
    for d, _s, files in os.walk(build):
        if "CTestTestfile.cmake" not in files:
            continue
        rel = os.path.relpath(d, build)
        text = open(os.path.join(d, "CTestTestfile.cmake"), encoding="utf-8").read()
        body = re.sub(r"#[^\n]*", "", text)
        for m in re.finditer(r"^\s*([A-Za-z_]\w*)\s*\(", body, re.M):
            if m.group(1) not in ("add_test", "set_tests_properties", "subdirs"):
                errs.append("--build: %s/CTestTestfile.cmake runs %s(): ctest would run it before the tests, so it "
                            "could change a red case" % (rel, m.group(1)))
        for _at, toks in calls(text, "add_test"):
            if toks:
                e = out.setdefault(re.sub(r"^\[=*\[|\]=*\]$", "", toks[0]), [None, [], rel])
                e[0], e[2] = [unq(x) for x in toks[1:]], rel
        for _at, toks in calls(text, "set_tests_properties"):
            if "PROPERTIES" in toks:
                k = toks.index("PROPERTIES")
                kv = toks[k + 1:]
                for n in toks[:k]:
                    out.setdefault(re.sub(r"^\[=*\[|\]=*\]$", "", n), [None, [], rel])[1].extend(
                        (kv[i], kv[i + 1] if i + 1 < len(kv) else "") for i in range(0, len(kv), 2))
    return out, errs


def cache(build):
    """{name: value} of the build's CMakeCache.txt."""
    out = {}
    try:
        for line in open(os.path.join(build, "CMakeCache.txt"), encoding="utf-8"):
            m = re.match(r"([A-Za-z_][\w-]*):[A-Z]+=(.*)$", line.rstrip("\n"))
            if m:
                out[m.group(1)] = m.group(2)
    except OSError:
        pass
    return out


def custom_files(build):
    """The CTestCustom files under build (ctest reads CTestCustom.cmake and CTestCustom.ctest, whose
    CTEST_CUSTOM_TESTS_IGNORE drops a test from every run, -N included)."""
    out = []
    for d, _s, files in os.walk(build):
        out += [os.path.relpath(os.path.join(d, f), build) for f in files if f.lower().startswith("ctestcustom")]
    return sorted(out)


def red_build_command(build, c, test, bt, root):
    """(the errors of the red ctest's command in the build, (exe, src, work) or None)."""
    cc = cache(build)
    home, built = cc.get("CMAKE_HOME_DIRECTORY", ""), cc.get("CMAKE_CACHEFILE_DIR", "")
    py = cc.get("_Python3_EXECUTABLE") or cc.get("Python3_EXECUTABLE", "")
    if not home or not built or not py:
        return ["%s: --build %s: no CMakeCache.txt with the source, build and Python paths" % (c, build)], None
    if os.path.realpath(home) != os.path.realpath(root):
        return ["%s: --build %s was configured from %s, not from this tree %s" % (c, build, home, root)], None
    script, exe_name, work_name = RED_COMMANDS[test]
    cmd, _kvs, rel = bt[test]
    d = os.path.normpath(os.path.join(built, rel))
    want = [py, "-I", os.path.join(home, script), "case", os.path.join(d, exe_name), home, os.path.join(d, work_name)]
    if [os.path.normpath(x) for x in cmd] != [os.path.normpath(x) for x in want]:
        return ["%s: ctest %s runs %s in the build, want exactly %s: a red case runs its own script on this tree "
                "with the test build, nothing else" % (c, test, " ".join(cmd), " ".join(want))], None
    return [], (want[4], want[5], want[6])


def build_errors(build, red, root=ROOT):
    """The errors of the build's registrations: every red ctest as rule 3 says, with no property beyond
    LABELS, PASS_REGULAR_EXPRESSION, TIMEOUT and its FIXTURES_SETUP, and its exact command; no CTestCustom
    file; this check's own ctest passing --build on this build, requiring every red fixture, never silenced."""
    bt, errs = build_tests(build)
    if not any(v[0] is not None for v in bt.values()):
        return ["--build %s: no CTestTestfile.cmake with tests" % build]
    for f in custom_files(build):
        errs.append("--build: %s exists: ctest reads it, and its CTEST_CUSTOM_TESTS_IGNORE drops a test from every "
                    "run, so no CTestCustom file is allowed in the build" % f)
    for c, test in red.items():
        if bt.get(test, [None])[0] is None:
            errs.append("%s: ctest %s is not registered in the build" % (c, test))
            continue
        _cmd, kvs, _rel = bt[test]
        kvs = [(k, v) for k, v in kvs if k != "_BACKTRACE_TRIPLES"]
        errs += red_errors(c, test, kvs, "the build")
        other = sorted({k for k, _v in kvs} - {"LABELS", "PASS_REGULAR_EXPRESSION", "TIMEOUT", "FIXTURES_SETUP"}
                       - set(SILENCERS))
        if other:
            errs.append("%s: ctest %s carries %s in the build: a red case takes no other property"
                        % (c, test, ", ".join(other)))
        if test not in RED_COMMANDS:
            errs.append("%s: ctest %s has no entry in RED_COMMANDS (tools/check-hostile-cases.py)" % (c, test))
            continue
        errs += red_build_command(build, c, test, bt, root)[0]
    own = bt.get(OWN)
    cc = cache(build)
    if own is None or own[0] is None:
        errs.append("%s: not registered in the build" % OWN)
    else:
        want = [cc.get("_Python3_EXECUTABLE") or cc.get("Python3_EXECUTABLE", ""), "-I",
                os.path.join(cc.get("CMAKE_HOME_DIRECTORY", ""), "tools", "check-hostile-cases.py"), "--selftest",
                "--build", cc.get("CMAKE_CACHEFILE_DIR", "")]
        if [os.path.normpath(x) for x in own[0]] != [os.path.normpath(x) for x in want]:
            errs.append("%s: runs %s in the build, want exactly %s (--build on this build)"
                        % (OWN, " ".join(own[0]), " ".join(want)))
        if {k for k, _v in own[1]} & set(SILENCERS):
            errs.append("%s: silenced in the build" % OWN)
        miss = own_requires(own[1], red)
        if miss:
            errs.append("%s: does not require the fixture %s in the build, so ctest can run it without the red "
                        "case" % (OWN, ", ".join(miss)))
    return errs


def load_script(root, script):
    import importlib.util
    path = os.path.join(root, script)
    spec = importlib.util.spec_from_file_location("red_%x" % abs(hash(path)), path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def ran_check(mod, c, exe, src, work, consume):
    """The errors of a red case's ran-marker WORK/ran against what its script's ran_record(exe, src) gives now;
    the marker is deleted when consume is set, so each check needs a run of the case of its own."""
    path = os.path.join(work, RAN)
    if not os.path.isfile(path):
        return ["%s: no ran-marker %s: the red case did not run its oracle before this check (it was not run, was "
                "ignored, or ran something else)" % (c, path)]
    got = open(path, encoding="utf-8").read()
    if consume:
        os.remove(path)
    want = mod.ran_record(exe, src)
    if got != want:
        diff = [x for x in got.splitlines() if x not in want.splitlines()]
        return ["%s: the ran-marker %s is not what the case gives on this tree and binary now (%s)"
                % (c, path, "; ".join(diff)[:200] or "lines missing")]
    if "\nverdict EXPECTED-RED %s: " % c not in got:
        return ["%s: the ran-marker %s records no EXPECTED-RED verdict" % (c, path)]
    return []


def ran_errors(build, red, root=ROOT, consume=True):
    """Each red ctest's ran-marker, read from the work folder its build command names."""
    errs = []
    bt, _e = build_tests(build)
    for c, test in red.items():
        if test not in RED_COMMANDS or bt.get(test, [None])[0] is None:
            continue
        e, args = red_build_command(build, c, test, bt, root)
        if e:
            continue                         # build_errors names it
        errs += ran_check(load_script(root, RED_COMMANDS[test][0]), c, args[0], args[1], args[2], consume)
    return errs


# --- The effective configuration against the manifest (re-check 3, R3-M1 and M-R5) -------------------------
# Every earlier round closed one route by name. This closes the class: the check reads what ctest itself will
# do, `ctest --show-only=json-v1` over the whole build (after CMake, CTestCustom ignore lists, include() and
# TEST_INCLUDE_FILES scripts, if() blocks and every property), keeps the hostile ctests (SCOPE), and compares
# each with the checked-in manifest: the same set of names, the same command token for token, the same value of
# every property (WILL_FAIL, DISABLED, SKIP_RETURN_CODE, SKIP_/PASS_/FAIL_REGULAR_EXPRESSION, LABELS, TIMEOUT,
# WORKING_DIRECTORY, ENVIRONMENT, fixtures, ...). Any difference fails. The manifest itself is held to fixed
# rules (manifest_errors): no ctest in it is inverted, disabled or skipped on output; only a listed red case
# has a pass expression, exactly its EXPECTED-RED line; a red case and this check have fixed commands and
# property sets. So blessing a silencing edit into the manifest fails too.
MANIFEST = "tests/hostile/ctest-manifest.json"
SCOPE_LABELS = ("hostile", "expected-red")
SCOPE_CMD = ("/tests/hostile/", "/tools/check-hostile-cases.py")
NEVER_PROPS = ("WILL_FAIL", "DISABLED", "SKIP_REGULAR_EXPRESSION", "FAIL_REGULAR_EXPRESSION")
RED_PROPS = {"FIXTURES_SETUP", "LABELS", "PASS_REGULAR_EXPRESSION", "TIMEOUT", "WORKING_DIRECTORY"}
OWN_PROPS = {"FIXTURES_REQUIRED", "LABELS", "TIMEOUT", "WORKING_DIRECTORY"}
OWN_LABELS = ["hostile"]
NODE_SKIP = 77                             # a node case skips (77) without bitcoind; nothing else may skip


def in_scope(name, cmd, props):
    """A hostile ctest: named hostile_*, labelled hostile or expected-red, or running a script of tests/hostile/
    or this check (so a renamed or relabelled copy is still in scope)."""
    labels = props.get("LABELS") or []
    return name.startswith("hostile_") or any(x in SCOPE_LABELS for x in labels) or \
        any(s in tok for tok in cmd for s in SCOPE_CMD)


def ctest_exe(build):
    exe = cache(build).get("CMAKE_CTEST_COMMAND", "")
    return exe if exe and os.path.isfile(exe) else (shutil.which("ctest") or "ctest")


def ctest_json(build):
    """(the tests of `ctest --show-only=json-v1` run in build, or None, error)."""
    import json
    import subprocess
    try:
        p = subprocess.run([ctest_exe(build), "--show-only=json-v1"], cwd=build, capture_output=True, text=True,
                           timeout=300)
    except (OSError, subprocess.SubprocessError) as e:
        return None, "ctest --show-only=json-v1 in %s did not run: %s" % (build, e)
    if p.returncode != 0:
        return None, "ctest --show-only=json-v1 in %s failed (rc %d): %s" % (build, p.returncode, p.stderr[-300:])
    try:
        return json.loads(p.stdout).get("tests", []), None
    except ValueError as e:
        return None, "ctest --show-only=json-v1 in %s gave no JSON: %s" % (build, e)


def normalizer(build):
    """A function that writes a build-specific string with ${BUILD}, ${SOURCE} and ${PYTHON}, from the build's
    cache (so the manifest is the same on every machine)."""
    cc = cache(build)
    built = os.path.normpath(cc.get("CMAKE_CACHEFILE_DIR", "") or build)
    home = os.path.normpath(cc.get("CMAKE_HOME_DIRECTORY", "") or ROOT)
    py = cc.get("_Python3_EXECUTABLE") or cc.get("Python3_EXECUTABLE", "")

    def norm(v):
        if isinstance(v, list):
            return [norm(x) for x in v]
        if not isinstance(v, str):
            return v
        if py and v == py:
            return "${PYTHON}"
        here = os.path.normpath(os.path.abspath(build))    # the folder read (a copy's default working folder)
        for path, var in ((built, "${BUILD}"), (here, "${BUILD}"), (home, "${SOURCE}")):   # the build first
            if v == path:
                return var
            if v.startswith(path + "/"):
                return var + v[len(path):]
        return v
    return norm


def effective(tests, norm):
    """{name: {"command": [...], "properties": {name: value}}} of the hostile ctests among `tests` (ctest's
    json-v1 list), normalized. LABELS are sorted. DEPENDS is dropped only when it is exactly what ctest adds for
    the test's FIXTURES_REQUIRED (the tests setting those fixtures up); any other DEPENDS stays and must match."""
    setups = {}
    for t in tests:
        for p in t.get("properties", []):
            if p.get("name") == "FIXTURES_SETUP":
                for f in p.get("value") or []:
                    setups.setdefault(f, set()).add(t["name"])
    out = {}
    for t in tests:
        props = {p["name"]: norm(p.get("value")) for p in t.get("properties", [])}
        cmd = norm(t.get("command") or [])
        if not in_scope(t["name"], cmd, props):
            continue
        if "LABELS" in props and isinstance(props["LABELS"], list):
            props["LABELS"] = sorted(props["LABELS"])
        dep = props.get("DEPENDS")
        if dep is not None:
            implied = set()
            for f in props.get("FIXTURES_REQUIRED") or []:
                implied |= setups.get(f, set())
            if set(dep) == implied and implied:
                del props["DEPENDS"]
        out[t["name"]] = {"command": cmd, "properties": props}
    return out


def load_manifest(root):
    import json
    try:
        with open(os.path.join(root, MANIFEST), encoding="utf-8") as fh:
            m = json.load(fh)
    except (OSError, ValueError) as e:
        return None, ["%s: unreadable: %s" % (MANIFEST, e)]
    tests = m.get("tests") if isinstance(m, dict) else None
    if not isinstance(tests, dict) or not tests:
        return None, ["%s: no \"tests\" object" % MANIFEST]
    return tests, []


def red_manifest_command(test, wd):
    script, exe, work = RED_COMMANDS[test]
    return ["${PYTHON}", "-I", "${SOURCE}/" + script, "case", wd + "/" + exe, "${SOURCE}", wd + "/" + work]


OWN_MANIFEST_COMMAND = ["${PYTHON}", "-I", "${SOURCE}/tools/check-hostile-cases.py", "--selftest", "--build", "${BUILD}"]


def manifest_errors(man, red, rows):
    """The manifest's own rules: what no hostile ctest may carry, whoever edits the manifest."""
    errs = []
    reds = {t: c for c, t in red.items()}
    named = {n for c, (status, names, _m) in rows.items() if status in ("green", "partial") for n in names}
    for name, e in sorted(man.items()):
        props = e.get("properties", {}) if isinstance(e, dict) else {}
        cmd = e.get("command", []) if isinstance(e, dict) else []
        if not isinstance(props, dict) or not isinstance(cmd, list) or not cmd:
            errs.append("%s: %s has no command or properties" % (MANIFEST, name))
            continue
        if not in_scope(name, cmd, props):
            errs.append("%s: %s is not a hostile ctest (SCOPE): keep it out of the manifest" % (MANIFEST, name))
        bad = [k for k in NEVER_PROPS if k in props]
        if bad:
            errs.append("%s: %s carries %s: no hostile ctest is inverted, disabled or skipped or failed on output"
                        % (MANIFEST, name, ", ".join(bad)))
        if "SKIP_RETURN_CODE" in props and (props["SKIP_RETURN_CODE"] != NODE_SKIP or name in reds or name == OWN):
            errs.append("%s: %s has SKIP_RETURN_CODE %s: only a green node case may skip, on %d"
                        % (MANIFEST, name, props["SKIP_RETURN_CODE"], NODE_SKIP))
        if "PASS_REGULAR_EXPRESSION" in props and name not in reds:
            errs.append("%s: %s has a pass expression but is not a listed red case: a green ctest passes on its exit "
                        "code alone (re-check 3, L-R8)" % (MANIFEST, name))
        if name in reds:
            c = reds[name]
            if set(props) != RED_PROPS:
                errs.append("%s: red ctest %s has the properties %s, want exactly %s"
                            % (MANIFEST, name, sorted(props), sorted(RED_PROPS)))
            if props.get("PASS_REGULAR_EXPRESSION") != ["EXPECTED-RED %s: " % c]:
                errs.append("%s: red ctest %s does not pass only on its EXPECTED-RED line" % (MANIFEST, name))
            if props.get("LABELS") != sorted(RED_LABELS.split(";")):
                errs.append("%s: red ctest %s has LABELS %s" % (MANIFEST, name, props.get("LABELS")))
            if props.get("FIXTURES_SETUP") != [fixture(name)]:
                errs.append("%s: red ctest %s does not set up %s" % (MANIFEST, name, fixture(name)))
            wd = props.get("WORKING_DIRECTORY", "")
            if name not in RED_COMMANDS or not str(wd).startswith("${BUILD}") or \
                    cmd != red_manifest_command(name, wd):
                errs.append("%s: red ctest %s runs %s, want its RED_COMMANDS form" % (MANIFEST, name, cmd))
        elif name in RED_COMMANDS and name not in named:
            errs.append("%s: %s is a red case's ctest (RED_COMMANDS) but neither listed red nor named by a green "
                        "or partial row" % (MANIFEST, name))
        if name == OWN:
            if set(props) != OWN_PROPS:
                errs.append("%s: %s has the properties %s, want exactly %s"
                            % (MANIFEST, OWN, sorted(props), sorted(OWN_PROPS)))
            if props.get("LABELS") != OWN_LABELS:
                errs.append("%s: %s has LABELS %s, want exactly %s" % (MANIFEST, OWN, props.get("LABELS"), OWN_LABELS))
            if sorted(props.get("FIXTURES_REQUIRED") or []) != sorted(fixture(t) for t in reds):
                errs.append("%s: %s does not require exactly the red fixtures %s"
                            % (MANIFEST, OWN, sorted(fixture(t) for t in reds)))
            if cmd != OWN_MANIFEST_COMMAND:
                errs.append("%s: %s runs %s, want %s" % (MANIFEST, OWN, cmd, OWN_MANIFEST_COMMAND))
    for t in list(reds) + [OWN]:
        if t not in man:
            errs.append("%s: %s is missing" % (MANIFEST, t))
    for n in sorted(named):
        if n.startswith("hostile_") and n not in man:
            errs.append("%s: %s, named by a green or partial row, is missing" % (MANIFEST, n))
    return errs


def diff_entry(name, want, got):
    errs = []
    if got["command"] != want.get("command"):
        errs.append("%s: runs %s, the manifest says %s" % (name, got["command"], want.get("command")))
    wp, gp = want.get("properties", {}), got["properties"]
    for k in sorted(set(wp) | set(gp)):
        if k not in gp:
            errs.append("%s: has no %s, the manifest says %r" % (name, k, wp[k]))
        elif k not in wp:
            errs.append("%s: carries %s %r, which the manifest does not" % (name, k, gp[k]))
        elif gp[k] != wp[k]:
            errs.append("%s: %s is %r, the manifest says %r" % (name, k, gp[k], wp[k]))
    return errs


def effective_errors(build, root=ROOT, only=None):
    """The differences between the build's effective hostile ctests and the manifest; with only, for that one
    ctest (the red case checking its own registration)."""
    man, errs = load_manifest(root)
    if man is None:
        return errs
    tests, e = ctest_json(build)
    if tests is None:
        return [e]
    eff = effective(tests, normalizer(build))
    pre = "the effective ctest configuration (ctest --show-only=json-v1): "
    for name, got in sorted(eff.items()):
        if only and name != only:
            continue
        inv = [k for k in ("WILL_FAIL", "DISABLED") if got["properties"].get(k)]
        if inv:
            errs.append(pre + "%s carries %s: its result is inverted or dropped" % (name, ", ".join(inv)))
        if name not in man:
            errs.append(pre + "%s is a hostile ctest the manifest %s does not list" % (name, MANIFEST))
        else:
            errs += [pre + x for x in diff_entry(name, man[name], got)]
    for name in sorted(man):
        if (not only or name == only) and name not in eff:
            errs.append(pre + "%s is in the manifest but ctest would not run it (not registered, out of scope, "
                        "behind an if(), or dropped by a CTestCustom ignore list)" % name)
    # A property CMake wrote that json-v1 does not show (a newer or unknown one) cannot be compared: refuse it.
    bt, _e = build_tests(build)
    for name in sorted(eff):
        if only and name != only:
            continue
        written = {k for k, _v in bt.get(name, [None, [], ""])[1]} - {"_BACKTRACE_TRIPLES"}
        hidden = written - set(eff[name]["properties"])
        if hidden:
            errs.append("%s: CTestTestfile.cmake gives %s, which ctest's json does not show, so the manifest cannot "
                        "pin it" % (name, ", ".join(sorted(hidden))))
    return errs


def write_manifest(build, root=ROOT):
    """Print the manifest of this build's effective hostile ctests (to review and check in by hand)."""
    import json
    tests, e = ctest_json(build)
    if tests is None:
        print("FAIL " + e)
        return 1
    eff = effective(tests, normalizer(build))
    print(json.dumps({"about": "The effective ctest configuration of every hostile ctest, as ctest --show-only="
                               "json-v1 gives it (tools/check-hostile-cases.py, effective_errors). Any "
                               "difference in the build fails the check; the manifest's own rules are "
                               "manifest_errors.", "tests": eff}, indent=1, sort_keys=True))
    return 0


def run_red(build, red, root=ROOT):
    """Run each red ctest's command as ctest would (its effective command, working folder and environment),
    outside ctest, so no ctest property, selection or ignore list can change its result; it must exit 0 on
    its EXPECTED-RED line and leave its ran-marker. Returns the errors."""
    import subprocess
    tests, e = ctest_json(build)
    if tests is None:
        return [e]
    errs = []
    byname = {t["name"]: t for t in tests}
    for c, test in sorted(red.items()):
        t = byname.get(test)
        if not t or not t.get("command"):
            errs.append("%s: --run-red: ctest %s has no command in the build" % (c, test))
            continue
        props = {p["name"]: p.get("value") for p in t.get("properties", [])}
        env = dict(os.environ)
        for kv in props.get("ENVIRONMENT") or []:
            k, _s, v = kv.partition("=")
            env[k] = v
        try:
            p = subprocess.run(t["command"], cwd=props.get("WORKING_DIRECTORY") or build, env=env,
                               capture_output=True, text=True, timeout=float(props.get("TIMEOUT") or 1500))
        except (OSError, subprocess.SubprocessError) as x:
            errs.append("%s: --run-red: %s did not run: %s" % (c, test, x))
            continue
        out = p.stdout + p.stderr
        sys.stdout.write("".join("  | " + x + "\n" for x in out.splitlines()))
        if p.returncode != 0 or not re.search(r"(?m)^EXPECTED-RED %s: " % re.escape(c), p.stdout):
            errs.append("%s: --run-red: %s exited %d without its EXPECTED-RED line: the red case no longer holds "
                        "(or was changed)" % (c, test, p.returncode))
    return errs


WORKFLOWS = (".github",)


def source_ignore_errors(root, red):
    """Ignore and skip routes outside the test properties (re-check 2, M-R4): a CTestCustom file, a
    CTEST_CUSTOM_ setting or TEST_INCLUDE_FILES anywhere in the source tree's CMake files; in the workflows,
    a ctest run that excludes fixtures (-FA, -FS, -FC) or excludes a red ctest or this check by -E."""
    errs = []
    for d, sub, files in os.walk(root):
        if skipped(root, d):
            sub[:] = []
            continue
        rel = os.path.relpath(d, root)
        for f in files:
            p = os.path.normpath(os.path.join(rel, f))
            if f.lower().startswith("ctestcustom"):
                errs.append("%s: a CTestCustom file in the sources (its ignore lists drop tests)" % p)
                continue
            if f == "CMakeLists.txt" or f.endswith((".cmake", ".cmake.in", ".ctest")):
                text = open(os.path.join(d, f), encoding="utf-8", errors="replace").read()
                text = re.sub(r"(?m)^\s*#.*$", "", text)       # whole-line comments only
                for w in ("CTEST_CUSTOM_", "CTestCustom", "TEST_INCLUDE_FILE"):
                    if w.lower() in text.lower():
                        errs.append("%s: names %s, which can drop or change a red ctest outside its properties"
                                    % (p, w))
            if p.split(os.sep)[0] in WORKFLOWS and f.endswith((".yml", ".yaml", ".sh")):
                text = open(os.path.join(d, f), encoding="utf-8", errors="replace").read()
                text = re.sub(r"\\\n\s*", " ", text)        # a command continued over lines is one line
                for n, line in enumerate(text.splitlines(), 1):
                    if not re.search(r"\bctest\b", line):
                        continue
                    if re.search(r"(?<![\w-])(-FA|-FS|-FC|--fixture-exclude-\w+)\b", line):
                        errs.append("%s:%d: a ctest run that excludes fixtures, so a red case's check could run "
                                    "without it" % (p, n))
                    if re.search(r"(?<![\w-])(--exclude-from-file|--tests-from-file|--tests-information|"
                                 r"-I\s*['\"]?[\d,\[])", line):
                        errs.append("%s:%d: a ctest run selecting tests from a file or by index, which this check "
                                    "cannot read (re-check 3, R3-L1)" % (p, n))
                    for m in re.finditer(r"(?<![\w-])(?:-E|--exclude-regex)[ =](['\"]?)([^'\"\s]+)\1", line):
                        pat = m.group(2)
                        if "$" in pat.replace("$'", "").rstrip("$"):
                            if f not in VARIABLE_E_OK:
                                errs.append("%s:%d: ctest -E %s through a variable, which this check cannot read: "
                                            "only %s's dispatcher input may (re-check 3, R3-L1, M-R5)"
                                            % (p, n, pat, ", ".join(VARIABLE_E_OK)))
                            continue         # the dispatcher's own input, not a gate
                        try:
                            rx = re.compile(pat)
                        except re.error:
                            continue
                        hit = [t for t in list(red.values()) + [OWN] if rx.search(t)]
                        if hit:
                            errs.append("%s:%d: ctest -E %s excludes %s" % (p, n, pat, ", ".join(hit)))
    return errs + outside_step_errors(root)


# The check outside ctest (re-check 3, R3-M1 and M-R5): a plain step, after the build, in every per-PR job that
# builds and tests, so no ctest property, label, selection or ignore list can drop it. It reads the effective
# configuration against the manifest, runs each red case's command itself, and checks its ran-marker. The source
# scan requires the step, exactly, in each of these jobs of ci.yml: no if:, no continue-on-error.
VARIABLE_E_OK = ("agent-run.yml",)
OUTSIDE_JOBS = ("build-off-shard", "build-on-shard", "targeted")
OUTSIDE_NAME = "- name: The hostile cases outside ctest (tools/check-hostile-cases.py --run-red)"
OUTSIDE_RUN = ("run: ${{ steps.hostile-py.outputs.python-path }} -I tools/check-hostile-cases.py --selftest "
               "--build build --run-red")
# The step right before it: setup-python's interpreter, by the absolute path it outputs, with PATH left alone,
# so a python3 an earlier step puts on PATH cannot stand in for the check (review B of #358, M-R6).
OUTSIDE_PY = ["- name: Python for the hostile check, by absolute path (not PATH)",
              "id: hostile-py",
              "uses: actions/setup-python@6d4fd22b20465ccc0f7354476588e8df7c9ca0e0 # v7.1.0",
              "with:",
              'python-version: "3.12"',
              "update-environment: false"]


def outside_step_errors(root):
    path = os.path.join(root, CI)
    try:
        text = open(path, encoding="utf-8").read()
    except OSError:
        return ["%s: unreadable, so the check outside ctest cannot be confirmed" % CI]
    errs, jobs, cur = [], {}, None
    body = text.split("\njobs:\n", 1)[1] if "\njobs:\n" in text else ""
    for line in body.splitlines():
        m = re.match(r"^  ([A-Za-z0-9_-]+):\s*$", line)
        if m:
            cur = m.group(1)
            jobs[cur] = []
        elif cur and not re.match(r"^\S", line):
            jobs[cur].append(line)
    for j in OUTSIDE_JOBS:
        lines = [x for x in jobs.get(j, []) if x.strip() and not x.strip().startswith("#")]
        if any(re.match(r"^    continue-on-error:", x) for x in lines):
            errs.append("%s: job %s may fail without failing CI (continue-on-error)" % (CI, j))
        at = [i for i, x in enumerate(lines) if x.strip() == OUTSIDE_NAME]
        if len(at) != 1:
            errs.append("%s: job %s has %d steps \"%s\", want exactly one: the hostile check must run outside ctest "
                        "(re-check 3, R3-M1, M-R5)" % (CI, j, len(at), OUTSIDE_NAME[7:]))
            continue
        if [x.strip() for x in lines[max(0, at[0] - len(OUTSIDE_PY)):at[0]]] != OUTSIDE_PY:
            errs.append("%s: job %s's step \"%s\" must follow exactly the step %r (setup-python, by absolute "
                        "path, PATH left alone; M-R6)" % (CI, j, OUTSIDE_NAME[7:], OUTSIDE_PY))
        ind = len(lines[at[0]]) - len(lines[at[0]].lstrip())
        step = []
        for x in lines[at[0] + 1:]:
            if len(x) - len(x.lstrip()) <= ind:
                break
            step.append(x.strip())
        if step != [OUTSIDE_RUN]:
            errs.append("%s: job %s's step \"%s\" is %s, want exactly [%r] (no if:, env: or continue-on-error)"
                        % (CI, j, OUTSIDE_NAME[7:], step, OUTSIDE_RUN))
    return errs


def source_command_errors(root, red, props, wild):
    """Each red ctest's registration in the sources, token for token (RED_SRC_FORM), and this check's own."""
    errs, regs = [], {}
    for d, _sub, files in os.walk(root):
        if skipped(root, d) or "CMakeLists.txt" not in files:
            continue
        text = open(os.path.join(d, "CMakeLists.txt"), encoding="utf-8").read()
        for _at, toks in calls(text, "add_test"):
            if len(toks) >= 2 and toks[0] == "NAME":
                regs.setdefault(toks[1], []).append(toks)
    for c, test in red.items():
        if test not in RED_COMMANDS:
            errs.append("%s: ctest %s has no entry in RED_COMMANDS (tools/check-hostile-cases.py)" % (c, test))
            continue
        got = regs.get(test, [])
        if len(got) != 1 or got[0] != red_src_form(test):
            errs.append("%s: ctest %s is registered as %s, want exactly add_test(%s)"
                        % (c, test, [" ".join(g) for g in got] or "nothing", " ".join(red_src_form(test))))
    own = regs.get(OWN, [])
    if len(own) != 1 or own[0] != OWN_SRC_FORM:
        errs.append("%s: its registration must be exactly add_test(%s)" % (OWN, " ".join(OWN_SRC_FORM)))
    miss = own_requires(props_of(OWN, props, wild), red)
    if miss:
        errs.append("%s: does not require the fixture %s, so ctest can run it without the red case"
                    % (OWN, ", ".join(miss)))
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


def check(root, build=None, consume=True, run_red_cases=False):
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
                kvs = props_of(n, props, wild)
                bad = sorted({k for k, _v in kvs if k in GREEN_NEVER} |
                             {k for k, v in kvs if k == "SKIP_RETURN_CODE" and unq(v) != str(NODE_SKIP)})
                if bad:
                    errs.append("%s: ctest %s carries %s: a green or partial row's ctest passes on its exit code "
                                "alone, and only a node case may skip, on %d (re-check 3, L-R8)"
                                % (c, n, ", ".join(bad), NODE_SKIP))
        if status == "red":
            if red.get(c) not in names:
                errs.append("%s: red, but not listed in expected-red.txt with its ctest" % c)
            else:
                errs += red_errors(c, red[c], props_of(red[c], props, wild), "the CMake files")
    for c in red:
        if rows.get(c, ("",))[0] != "red":
            errs.append("%s: listed in expected-red.txt but its map row is not red" % c)
    red = {c: t for c, t in red.items() if rows.get(c, ("",))[0] == "red"}
    errs += source_command_errors(root, red, props, wild)
    errs += source_ignore_errors(root, red)
    own_kvs = props_of(OWN, props, wild)
    if {k for k, _v in own_kvs} & set(SILENCERS):
        errs.append("%s: silenced" % OWN)
    own_named = props.get(OWN, [])        # by name (a loop over every test, such as program_'s, is the build's)
    other = sorted({k for k, _v in own_named} - {"TIMEOUT", "FIXTURES_REQUIRED", "LABELS"})
    if other or [unq(v) for k, v in own_named if k == "LABELS"] != OWN_LABELS:
        errs.append("%s: its properties must be exactly TIMEOUT, FIXTURES_REQUIRED and LABELS %s (re-check 3, R3-M1: "
                    "no pass expression, no other label), not %s" % (OWN, ";".join(OWN_LABELS), own_named))
    man, merrs = load_manifest(root)
    errs += merrs if man is None else manifest_errors(man, red, rows)
    for c, want in sorted(REQUIRED.items()):
        status, names, _m = rows.get(c, ("", [], ""))
        for n, cmd in sorted(want.items()):
            if status != "green" or n not in names:
                errs.append("%s: its row must be green and name %s (REQUIRED)" % (c, n))
            if man is not None and man.get(n, {}).get("command") != cmd:
                errs.append("%s: %s must run %s in the manifest (REQUIRED)" % (c, n, " ".join(cmd)))
    if build:
        errs += build_errors(build, red, root)
        errs += effective_errors(build, root)
        if run_red_cases:
            errs += run_red(build, red, root)
        if consume:
            errs += ran_errors(build, red, root)
    return errs, len(cases), sorted(c for c, r in rows.items() if r[0] == "red")


CML = os.path.join("program", "CMakeLists.txt")
CI = os.path.join(".github", "workflows", "ci.yml")
RED_TEST = "hostile_hh12_withheld_fulfil"


def append(text):
    return lambda t: t + "\n" + text + "\n"


# Source faults: (file, edit, what, a phrase the refusal must contain). The silencing edits are the one-line
# reactions to a failing test (re-check 1, R1-M1 and L-R1); each must fail this check, so it fails CI.
SOURCE_FAULTS = [
    (RED, lambda t: "\n".join(l for l in t.splitlines() if not l.startswith("HH-12 ")) + "\n",
     "a red case dropped from expected-red.txt", "expected-red.txt"),
    (TM, lambda t: t.replace("`hostile_solo_gate`, `node_solo_gate_walk`", "`hostile_solo_gate`", 1),
     "the gate's row without the one test that sees a credit given", "must be green and name node_solo_gate_walk"),
    (TM, lambda t: re.sub(r"^(\| HH-42 \| )green", r"\1partial", t, count=1, flags=re.M),
     "the gate's row no longer green", "must be green and name node_solo_gate_walk"),
    ("CMakeLists.txt", lambda t: t.replace("add_test(NAME node_solo_gate_walk COMMAND test_node_solo solo-gate)\n", "", 1),
     "the one test that sees a credit given no longer registered", "node_solo_gate_walk is not registered"),
    (MANIFEST, lambda t: re.sub(r'("node_solo_gate_walk": \{\s*"command": \[\s*"\$\{BUILD\}/)test_node_solo"',
                                r'\1test_node_lobby"', t, count=1),
     "that test run over the library that credits nobody", "node_solo_gate_walk must run"),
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
     "a red case that no longer runs its probing script", "registered as"),
    (CML, lambda t: t.replace("check-hostile-cases.py --selftest --build ", "check-hostile-cases.py --selftest "),
     "this check registered without --build", "registration must be exactly"),
    # Re-check 2 (R2-M1, M-R4): the command and ignore-list routes, each as the reviewers wrote it.
    (CML, lambda t: t.replace("COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/hostile/hh_claim.py case",
                              'COMMAND ${CMAKE_COMMAND} -E echo "EXPECTED-RED HH-12: " '
                              "${CMAKE_SOURCE_DIR}/tests/hostile/hh_claim.py case"),
     "the red ctest's command an echo of its EXPECTED-RED line", "registered as"),
    (CML, lambda t: t.replace("hh_claim.py case $<TARGET_FILE:gazpacho-test>", "hh_claim.py case $<TARGET_FILE:gazpacho>"),
     "the red ctest given the release gazpacho instead of gazpacho-test", "registered as"),
    (CML, lambda t: t.replace("${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/hostile_hh12",
                              "${CMAKE_SOURCE_DIR}/docs ${CMAKE_CURRENT_BINARY_DIR}/hostile_hh12"),
     "the red ctest given docs/ as its source root", "registered as"),
    (CML, append('file(WRITE ${CMAKE_BINARY_DIR}/CTestCustom.cmake "set(CTEST_CUSTOM_TESTS_IGNORE %s)")' % RED_TEST),
     "a CTestCustom ignore list written by CMake", "CTEST_CUSTOM_"),
    (CML, append("configure_file(ctest_custom.in ${CMAKE_BINARY_DIR}/CTestCustom.ctest)"),
     "a CTestCustom file configured into the build", "CTestCustom"),
    (os.path.join("program", "CTestCustom.cmake.in"), lambda t: t + "set(CTEST_CUSTOM_TESTS_IGNORE %s)\n" % RED_TEST,
     "a CTestCustom file in the sources", "CTestCustom file in the sources"),
    (CML, append("set_property(DIRECTORY PROPERTY TEST_INCLUDE_FILES ${CMAKE_CURRENT_SOURCE_DIR}/x.cmake)"),
     "a TEST_INCLUDE_FILES script (it can change any test)", "TEST_INCLUDE_FILE"),
    (CML, lambda t: t.replace("\n                       FIXTURES_SETUP %s_ran)" % RED_TEST, ")"),
     "the red ctest no longer a fixture of this check", "FIXTURES_SETUP"),
    (CML, lambda t: t.replace("\n                       FIXTURES_REQUIRED %s_ran)" % RED_TEST, ")"),
     "this check no longer requiring the red ctest", "does not require"),
    (CML, lambda t: t.replace("--selftest --build ${CMAKE_BINARY_DIR})", "--selftest --build ${CMAKE_BINARY_DIR}/clean)"),
     "this check pointed at another build folder", "registration must be exactly"),
    (CI, lambda t: t.replace("-R \"$TESTS\" -E '^valgrind_' --no-tests=error",
                             "-R \"$TESTS\" -E '^(valgrind_|hostile_hh12)' --no-tests=error", 1),
     "CI's targeted ctest excluding the red case by -E", "excludes " + RED_TEST),
    (CI, lambda t: t.replace("-R \"$TESTS\" -E '^valgrind_' --no-tests=error",
                             "-R \"$TESTS\" -E '^valgrind_' -FS 'hostile_.*' --no-tests=error", 1),
     "CI's targeted ctest excluding fixture setups (-FS)", "excludes fixtures"),
    (TM, lambda t: re.sub(r"^(\| GP-11 \|.*?)HH-12o", r"\1HH-12z", t, count=1, flags=re.M),
     "a gap row naming a case 5.2 does not define", "does not define"),
    (TM, lambda t: re.sub(r"^(\| GP-11 \|.*\| )covered( \|)$", r"\1partial\2", t, count=1, flags=re.M),
     "a gap table whose Counts line no longer adds up", "Counts"),
    # Re-check 3 (R3-M1, M-R5, R3-L1, L-R8): the routes that drop or loosen the check itself, in the sources.
    (CML, append("set_tests_properties(%s %s hostile_claim_oracle PROPERTIES WILL_FAIL TRUE)" % (RED_TEST, OWN)),
     "WILL_FAIL on the red case, this check and the oracle in one line (R3-M1)", OWN + ": silenced"),
    (CML, append("set_tests_properties(%s %s hostile_claim_oracle PROPERTIES DISABLED TRUE)" % (RED_TEST, OWN)),
     "DISABLED on the red case, this check and the oracle (R3-M1)", OWN + ": silenced"),
    (CML, append('set_tests_properties(%s PROPERTIES PASS_REGULAR_EXPRESSION "HH-12")' % OWN),
     "a pass expression on this check (every refusal line starts HH-12:) (R3-M1)", "must be exactly TIMEOUT"),
    (CML, append('set_tests_properties(%s PROPERTIES LABELS "slow")' % OWN),
     "this check labelled slow, out of every -LE slow run (R3-M1, M-R5)", "must be exactly TIMEOUT"),
    (CML, append('set_tests_properties(hostile_never_fund PROPERTIES PASS_REGULAR_EXPRESSION "HH-0")'),
     "a green row's ctest given a pass expression (L-R8)", "passes on its exit code"),
    (CML, append('set_tests_properties(hostile_never_fund PROPERTIES SKIP_RETURN_CODE 1)'),
     "a green row's ctest skipping on 1 (L-R8)", "passes on its exit code"),
    (CI, lambda t: t.replace("-R \"$TESTS\" -E '^valgrind_' --no-tests=error", "-R \"$TESTS\" -E \"$SKIP\" --no-tests=error", 1),
     "CI's targeted ctest excluding through a variable -E (M-R5, R3-L1)", "through a variable"),
    (CI, lambda t: t.replace("-R \"$TESTS\" -E '^valgrind_' --no-tests=error",
                             "-R \"$TESTS\" -E '^valgrind_' --exclude-from-file skip.txt --no-tests=error", 1),
     "CI's targeted ctest excluding from a file (R3-L1)", "from a file"),
    (CI, lambda t: t.replace("-R \"$TESTS\" -E '^valgrind_' --no-tests=error",
                             "-R \"$TESTS\" -E '^valgrind_' -I 1,400 --no-tests=error", 1),
     "CI's targeted ctest selecting by index (-I) (M-R5)", "by index"),
    (CI, lambda t: re.sub(r"(?m)^ *%s\n(?: *#.*\n)* *%s\n" % (re.escape(OUTSIDE_NAME), re.escape(OUTSIDE_RUN)), "", t,
                          count=1),
     "the check outside ctest removed from a job (M-R5)", "outside ctest"),
    (CI, lambda t: t.replace(OUTSIDE_NAME + "\n", OUTSIDE_NAME + "\n        if: false\n", 1),
     "the check outside ctest switched off by if: false", "want exactly"),
    (CI, lambda t: t.replace(OUTSIDE_NAME + "\n", OUTSIDE_NAME + "\n        continue-on-error: true\n", 1),
     "the check outside ctest allowed to fail (continue-on-error)", "want exactly"),
    (CI, lambda t: t.replace(OUTSIDE_RUN, OUTSIDE_RUN.replace(" --run-red", ""), 1),
     "the check outside ctest without --run-red (the red case not run)", "want exactly"),
    (CI, lambda t: t.replace(OUTSIDE_RUN, "run: python3 -I tools/check-hostile-cases.py --selftest --build build "
                             "--run-red", 1),
     "the check outside ctest through PATH's python3 (a fake on GITHUB_PATH stands in; M-R6)", "want exactly"),
    (CI, lambda t: re.sub(r"(?m)^ *%s\n(?: +.*\n)*? *update-environment: false\n" % re.escape(OUTSIDE_PY[0]), "", t,
                          count=1),
     "the setup-python step before the check outside ctest removed (M-R6)", "setup-python"),
    (CI, lambda t: t.replace("          update-environment: false\n", "          update-environment: true\n", 1),
     "setup-python allowed to change PATH before the check outside ctest (M-R6)", "setup-python"),
    # The manifest's own rules: a silencing edit blessed into the manifest is refused too.
    (MANIFEST, lambda t: manifest_edit(t, RED_TEST, {"WILL_FAIL": True}),
     "WILL_FAIL written into the manifest for the red case", "carries WILL_FAIL"),
    (MANIFEST, lambda t: manifest_edit(t, "hostile_never_fund", {"WILL_FAIL": True}),
     "WILL_FAIL written into the manifest for a green case (an inverted exit code)", "carries WILL_FAIL"),
    (MANIFEST, lambda t: manifest_edit(t, OWN, {"DISABLED": True}),
     "DISABLED written into the manifest for this check", "carries DISABLED"),
    (MANIFEST, lambda t: manifest_edit(t, OWN, {"LABELS": ["hostile", "slow"]}),
     "this check labelled slow in the manifest", "has LABELS"),
    (MANIFEST, lambda t: manifest_edit(t, OWN, {"PASS_REGULAR_EXPRESSION": ["HH-12"]}),
     "a pass expression for this check in the manifest", "not a listed red case"),
    (MANIFEST, lambda t: manifest_edit(t, "hostile_never_fund", {"PASS_REGULAR_EXPRESSION": ["HH-0"]}),
     "a pass expression for a green case in the manifest (L-R8)", "not a listed red case"),
    (MANIFEST, lambda t: manifest_edit(t, RED_TEST, {"PASS_REGULAR_EXPRESSION": ["HH-12"]}),
     "a looser pass expression for the red case in the manifest", "EXPECTED-RED line"),
    (MANIFEST, lambda t: manifest_edit(t, RED_TEST, {"SKIP_RETURN_CODE": 1}),
     "SKIP_RETURN_CODE for the red case in the manifest", "SKIP_RETURN_CODE"),
    (MANIFEST, lambda t: manifest_edit(t, "hostile_claim_oracle", {"SKIP_REGULAR_EXPRESSION": ["FAIL"]}),
     "SKIP_REGULAR_EXPRESSION for the oracle in the manifest", "carries SKIP_REGULAR_EXPRESSION"),
    (MANIFEST, lambda t: manifest_edit(t, RED_TEST, None), "the red case dropped from the manifest", "is missing"),
    (MANIFEST, lambda t: manifest_edit(t, OWN, None), "this check dropped from the manifest", "is missing"),
    (MANIFEST, lambda t: manifest_edit(t, RED_TEST, {"command": ["cmake", "-E", "echo", "EXPECTED-RED HH-12: "]}),
     "an echo as the red case's command in the manifest", "RED_COMMANDS form"),
]


def manifest_edit(text, name, change):
    """The manifest text with ctest `name` dropped (change None) or changed: "command" replaces the command,
    any other key sets that property."""
    import json
    m = json.loads(text)
    if change is None:
        m["tests"].pop(name, None)
    else:
        for k, v in change.items():
            if k == "command":
                m["tests"][name]["command"] = v
            else:
                m["tests"][name]["properties"][k] = v
    return json.dumps(m, indent=1, sort_keys=True) + "\n"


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
    # Re-check 2 (R2-M1, M-R4), as CMake would write each route into the build.
    (lambda t: re.sub(r'^(add_test\(%s .*)/gazpacho-test" ' % RED_TEST, r'\1/gazpacho" ', t, flags=re.M),
     "the release gazpacho in the red ctest's command", "want exactly"),
    (lambda t: re.sub(r'^(add_test\(%s .*)" ("[^"]*/hostile_hh12"\))$' % RED_TEST, r'\1/docs" \2', t, flags=re.M),
     "docs/ as the red ctest's source root", "want exactly"),
    (lambda t: re.sub(r'^add_test\(%s "[^"]*" "-I" ("[^"]*hh_claim.py")' % RED_TEST,
                      r'add_test(%s "cmake" "-E" "echo" "EXPECTED-RED HH-12: " \1' % RED_TEST, t, flags=re.M),
     "an echo of the EXPECTED-RED line as the red ctest's command", "want exactly"),
    (lambda t: re.sub(r'^add_test\(%s "[^"]*"' % RED_TEST, 'add_test(%s "python3.12"' % RED_TEST, t,
                      flags=re.M), "another interpreter for the red ctest", "want exactly"),
    (lambda t: t, "a CTestCustom.cmake ignore list in the build", "CTestCustom",
     {"CTestCustom.cmake": "set(CTEST_CUSTOM_TESTS_IGNORE %s)\n" % RED_TEST}),
    (lambda t: t, "a CTestCustom.ctest ignore list in a build subfolder", "CTestCustom",
     {os.path.join("program", "CTestCustom.ctest"): "set(CTEST_CUSTOM_TESTS_IGNORE %s)\n" % RED_TEST}),
    (btappend('include("hh12_override.cmake")'), "an include() in the build (TEST_INCLUDE_FILES)", "include()"),
    (lambda t: re.sub(r' FIXTURES_SETUP "%s_ran"' % RED_TEST, "", t), "the red ctest's fixture dropped in the build",
     "FIXTURES_SETUP"),
    (lambda t: re.sub(r' FIXTURES_REQUIRED "%s_ran"' % RED_TEST, "", t),
     "this check no longer requiring the red ctest in the build", "does not require"),
    (lambda t: re.sub(r'("--selftest" "--build" "[^"]*)"\)', r'\1/clean")', t), "this check reading another build folder",
     "want exactly"),
]


def props_line(names, text):
    return lambda t, _tmp: t + "set_tests_properties(%s PROPERTIES  %s)\n" % (" ".join(names), text)


def drop_tests(names):
    return lambda t, _tmp: "".join(x for x in t.splitlines(True)
                                   if not re.match(r"^(add_test|set_tests_properties)\((%s) " % "|".join(names), x))


def sub_line(test, pat, rep):
    return lambda t, _tmp: re.sub(r"(?m)^(add_test\(%s .*)$" % test,
                                  lambda m: re.sub(pat, rep, m.group(1), count=1), t, count=1)


# Effective faults (re-check 3): each edit is made to a copy of the build's CTestTestfile.cmake files, as CMake
# (or a script ctest runs) would leave them; then the real ctest reads the copy (--show-only=json-v1) and the
# comparison with the manifest must refuse it. (edit(text, tmp), extra files {path: text}, what, phrase)
EFFECTIVE_FAULTS = [
    (props_line([RED_TEST], 'WILL_FAIL "TRUE"'), {}, "WILL_FAIL on the red case", RED_TEST + " carries WILL_FAIL"),
    (props_line([RED_TEST, OWN, "hostile_claim_oracle"], 'WILL_FAIL "TRUE"'), {},
     "WILL_FAIL on the red case, this check and the oracle (R3-M1, the one line)", OWN + " carries WILL_FAIL"),
    (props_line([RED_TEST, OWN, "hostile_claim_oracle"], 'DISABLED "TRUE"'), {},
     "DISABLED on the red case, this check and the oracle (R3-M1)", OWN + " carries DISABLED"),
    (props_line([OWN], 'PASS_REGULAR_EXPRESSION "HH-12"'), {}, "a loose pass expression on this check (R3-M1)",
     OWN + ": carries PASS_REGULAR_EXPRESSION"),
    (lambda t, tmp: props_line([OWN], 'LABELS "slow"')(props_line([RED_TEST], 'WILL_FAIL "TRUE"')(t, tmp), tmp), {},
     "this check labelled slow and WILL_FAIL on the red case (M-R5)", OWN + ": LABELS is"),
    (lambda t, _tmp: t, {"CTestCustom.cmake": "set(CTEST_CUSTOM_TESTS_IGNORE %s %s)\n" % (RED_TEST, OWN)},
     "a CTestCustom ignore list naming the red case and this check (M-R5)", OWN + " is in the manifest but ctest"),
    (drop_tests([RED_TEST, OWN]), {}, "both registrations behind an if() (M-R5)", RED_TEST + " is in the manifest"),
    (props_line(["hostile_never_fund"], 'WILL_FAIL "TRUE"'), {}, "WILL_FAIL on a green case (an inverted exit code)",
     "hostile_never_fund carries WILL_FAIL"),
    (props_line([RED_TEST], 'SKIP_RETURN_CODE "1"'), {}, "SKIP_RETURN_CODE on the red case",
     RED_TEST + ": carries SKIP_RETURN_CODE"),
    (props_line([RED_TEST], 'SKIP_REGULAR_EXPRESSION "FAIL HH-12"'), {}, "SKIP_REGULAR_EXPRESSION on the red case",
     RED_TEST + ": carries SKIP_REGULAR_EXPRESSION"),
    (props_line(["hostile_claim_oracle"], 'FAIL_REGULAR_EXPRESSION "x"'), {}, "FAIL_REGULAR_EXPRESSION on the oracle",
     "hostile_claim_oracle: carries FAIL_REGULAR_EXPRESSION"),
    (props_line([RED_TEST], 'PASS_REGULAR_EXPRESSION "HH-12"'), {}, "a looser pass expression on the red case",
     RED_TEST + ": PASS_REGULAR_EXPRESSION is"),
    (props_line([RED_TEST], 'ENVIRONMENT "GZ_X=1"'), {}, "an environment for the red case",
     RED_TEST + ": carries ENVIRONMENT"),
    (props_line([RED_TEST], 'WORKING_DIRECTORY "/"'), {}, "another working folder for the red case",
     RED_TEST + ": WORKING_DIRECTORY is"),
    (props_line(["hostile_feemarket"], 'TIMEOUT "1"'), {}, "a node case's timeout changed", "hostile_feemarket: TIMEOUT is"),
    (lambda t, _tmp: t.replace(' FIXTURES_SETUP "%s_ran"' % RED_TEST, ""), {}, "the red case's fixture dropped",
     RED_TEST + ": has no FIXTURES_SETUP"),
    (sub_line(RED_TEST, r'"/[^"]*/gazpacho-test"', '"/bin/true"'), {}, "the release or another binary for the red case",
     RED_TEST + ": runs"),
    (sub_line(RED_TEST, r'"-I" "([^"]*)/tests/hostile/hh_claim.py"', r'"-c" "print(1)" "\1"'),
     {}, "an echo of the EXPECTED-RED line as the red case's command", RED_TEST + ": runs"),
    (sub_line(OWN, r'"--build" "([^"]*)"', r'"--build" "\1/clean"'), {}, "this check reading another build folder",
     OWN + ": runs"),
    (lambda t, tmp: t + 'include("%s")\n' % os.path.join(tmp, "x.cmake"),
     {"x.cmake": 'set_tests_properties(%s PROPERTIES WILL_FAIL "TRUE")\n' % RED_TEST},
     "an include() script inverting the red case (TEST_INCLUDE_FILES)", RED_TEST + " carries WILL_FAIL"),
    (lambda t, _tmp: t + 'add_test(hostile_extra "/bin/true")\n', {}, "a hostile ctest the manifest does not list",
     "hostile_extra is a hostile ctest the manifest"),
    (lambda t, _tmp: t + 'add_test(hh12_copy "/usr/bin/python3" "%s/tests/hostile/hh_claim.py" "oracle")\n' % ROOT,
     {}, "a copy of a hostile script under another name", "hh12_copy is a hostile ctest the manifest"),
]


def copy_build(build, tmp):
    """Copy the build's ctest files and cache into tmp; the path of the CTestTestfile.cmake holding RED_TEST."""
    home = None
    for d, _s, fs in os.walk(build):
        if "CTestTestfile.cmake" in fs:
            rel = os.path.relpath(os.path.join(d, "CTestTestfile.cmake"), build)
            os.makedirs(os.path.dirname(os.path.join(tmp, rel)), exist_ok=True)
            shutil.copy(os.path.join(build, rel), os.path.join(tmp, rel))
            if ("add_test(%s " % RED_TEST) in open(os.path.join(build, rel), encoding="utf-8").read():
                home = rel
    shutil.copy(os.path.join(build, "CMakeCache.txt"), os.path.join(tmp, "CMakeCache.txt"))
    return home


def effective_selftest(build):
    """Each EFFECTIVE_FAULTS edit, read back by the real ctest, must be refused; the clean copy accepted. Then
    --run-red against a red case that fails, and the case's own registration check against WILL_FAIL."""
    ok = True
    for edit, extra, what, phrase in EFFECTIVE_FAULTS:
        with tempfile.TemporaryDirectory() as tmp:
            home = copy_build(build, tmp)
            clean = effective_errors(tmp) == [] and home is not None
            path = os.path.join(tmp, home or "x")
            before = open(path, encoding="utf-8").read() if home else ""
            after = edit(before, tmp)
            if home:
                open(path, "w", encoding="utf-8").write(after)
            for p, text in extra.items():
                open(os.path.join(tmp, p), "w", encoding="utf-8").write(text)
            e = effective_errors(tmp)
            good = clean and (after != before or extra) and any(phrase in x for x in e)
            ok = ok and good
            print(("ok   " if good else "FAIL ") + "refused (effective): %s (%s)"
                  % (what, ([x for x in e if phrase in x][:1] or e[:1] or ["not refused"])[0][:160]))
    red = {"HH-12": RED_TEST}
    with tempfile.TemporaryDirectory() as tmp:
        home = copy_build(build, tmp)
        path = os.path.join(tmp, home)
        t = open(path, encoding="utf-8").read()
        t = sub_line(RED_TEST, r'"-I" "[^"]*/tests/hostile/hh_claim.py" "case"',
                     '"-I" "-c" "print(\'FAIL HH-12: features present\'); raise SystemExit(1)" "case"')(t, tmp)
        open(path, "w", encoding="utf-8").write(t)
        e = run_red(tmp, red)
        good = any("without its EXPECTED-RED line" in x for x in e)
        ok = ok and good
        print(("ok   " if good else "FAIL ") + "refused (--run-red): the red case's command fails outside ctest (%s)"
              % (e[:1] or "not refused"))
    mod = load_script(ROOT, RED_COMMANDS[RED_TEST][0])
    with tempfile.TemporaryDirectory() as tmp:
        home = copy_build(build, tmp)
        errs0, inv0 = mod.own_registration(tmp, ROOT)
        path = os.path.join(tmp, home)
        open(path, "a", encoding="utf-8").write('set_tests_properties(%s PROPERTIES  WILL_FAIL "TRUE")\n' % RED_TEST)
        errs1, inv1 = mod.own_registration(tmp, ROOT)
        good = errs0 == [] and not inv0 and inv1 and any("WILL_FAIL" in x for x in errs1)
        ok = ok and good
        print(("ok   " if good else "FAIL ") + "the red case checks its own registration: clean accepted, WILL_FAIL "
              "seen as inverted (%s; %s)" % (errs0[:1] or "clean", errs1[:1]))
    return ok


def selftest(build=None, runred=False):
    saved = {}
    pre = []
    if build and runred:                     # outside ctest: run each red case first, as ctest would
        _e, _n, reds0 = check(ROOT, None)
        tm_red = {}
        for line in open(os.path.join(ROOT, RED), encoding="utf-8"):
            f = [x.strip() for x in line.split("|")]
            if line.strip() and not line.startswith("#") and len(f) == 4 and f[0] in reds0:
                tm_red[f[0]] = f[1]
        pre = run_red(build, tm_red)
        for x in pre:
            print("FAIL " + x)
    if build:                                # the red cases' ran-markers, read before the check deletes them
        bt, _e = build_tests(build)
        for test in RED_COMMANDS:
            if bt.get(test, [None])[0] is not None:
                e, args = red_build_command(build, "", test, bt, ROOT)
                p = os.path.join(args[2], RAN) if not e else ""
                if p and os.path.isfile(p):
                    saved[test] = (args, open(p, encoding="utf-8").read())
    errs, n, reds = check(ROOT, build)
    ok = not errs and not pre
    print(("ok   " if ok else "FAIL ") + "this tree%s: %d cases, expected red: %s, %s"
          % (" and build" if build else "", n, ", ".join(reds) or "none", errs or "no fault"))
    if os.environ.get("GITHUB_ACTIONS") == "true":     # B L4: an expected red shown, not a plain green
        print("::notice title=Expected red (tests/hostile/expected-red.txt)::%s" % (", ".join(reds) or "none"))
    files = [TM, RED, MANIFEST] + [os.path.relpath(os.path.join(d, "CMakeLists.txt"), ROOT)
                         for d, _s, fs in os.walk(ROOT) if "CMakeLists.txt" in fs and not skipped(ROOT, d)] + \
        [os.path.relpath(os.path.join(d, f), ROOT) for top in WORKFLOWS for d, _s, fs in os.walk(os.path.join(ROOT, top))
         for f in fs if f.endswith((".yml", ".yaml", ".sh"))]
    for rel, edit, what, phrase in SOURCE_FAULTS:
        with tempfile.TemporaryDirectory() as tmp:
            for p in files:
                os.makedirs(os.path.dirname(os.path.join(tmp, p)), exist_ok=True)
                shutil.copy(os.path.join(ROOT, p), os.path.join(tmp, p))
            clean = not check(tmp)[0]
            path = os.path.join(tmp, rel)
            before = open(path, encoding="utf-8").read() if os.path.exists(path) else ""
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
        for fault in BUILD_FAULTS:
            edit, what, phrase = fault[:3]
            extra = fault[3] if len(fault) > 3 else {}
            with tempfile.TemporaryDirectory() as tmp:
                for p in cts + ["CMakeCache.txt"]:
                    os.makedirs(os.path.dirname(os.path.join(tmp, p)), exist_ok=True)
                    shutil.copy(os.path.join(build, p), os.path.join(tmp, p))
                clean = not build_errors(tmp, red)
                changed = bool(extra)
                for p in home:
                    path = os.path.join(tmp, p)
                    before = open(path, encoding="utf-8").read()
                    after = edit(before)
                    changed = changed or after != before
                    open(path, "w", encoding="utf-8").write(after)
                for p, text in extra.items():
                    open(os.path.join(tmp, p), "w", encoding="utf-8").write(text)
                e = build_errors(tmp, red)
                good = clean and changed and len(home) == 1 and any(phrase in x for x in e)
                ok = ok and good
                print(("ok   " if good else "FAIL ") + "refused: %s (%s)" % (what, [x for x in e if phrase in x][:1]
                                                                             or e[:1] or "not refused"))
        ok = effective_selftest(build) and ok
        ok = ran_selftest(saved, reds) and ok
    else:
        print("note: no --build given; the build's registrations and the red cases' ran-markers were not checked")
    print("PASS: hostile_cases_listed" if ok else "FAIL: hostile_cases_listed")
    return 0 if ok else 1


def ran_selftest(saved, reds):
    """The ran-marker check against a marker that is missing, reused, or from another tree, binary, oracle or
    verdict: each must be refused; the marker the case wrote in this run must be accepted (once)."""
    ok = True
    if RED_TEST not in saved:
        print("FAIL ran-marker faults: no ran-marker of %s to test with (run it first: ctest runs it as this "
              "check's fixture)" % RED_TEST)
        return False
    (exe, src, _work), good_text = saved[RED_TEST]
    mod = load_script(ROOT, RED_COMMANDS[RED_TEST][0])
    c = reds[0] if reds else "HH-12"
    lines = good_text.splitlines(True)

    def swap(prefix, new):
        return "".join(new if x.startswith(prefix) else x for x in lines)
    faults = [
        (None, "no ran-marker (the case was ignored or not run)", "no ran-marker"),
        (swap("src ", "src %s\n" % os.path.join(src, "docs")), "a marker from another source tree", "is not what"),
        (swap("exe-sha256 ", "exe-sha256 %s\n" % ("0" * 64)), "a marker from another binary", "is not what"),
        (swap("oracle ", "oracle 11 rows sha256 %s\n" % ("0" * 64)), "a marker from another oracle", "is not what"),
        (swap("verdict ", "verdict EXPECTED-RED %s: \n" % c), "a marker with an echoed verdict", "is not what"),
    ]
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, RAN)
        open(path, "w", encoding="utf-8").write(good_text)
        first = ran_check(mod, c, exe, src, tmp, True)
        again = ran_check(mod, c, exe, src, tmp, True)
        good = first == [] and any("no ran-marker" in x for x in again)
        ok = ok and good
        print(("ok   " if good else "FAIL ") + "ran-marker: this run's marker accepted once, then refused as used "
              "(%s; %s)" % (first or "accepted", again[:1]))
        for text, what, phrase in faults:
            if os.path.exists(path):
                os.remove(path)
            if text is not None:
                open(path, "w", encoding="utf-8").write(text)
            e = ran_check(mod, c, exe, src, tmp, True)
            good = (text is None or text != good_text) and any(phrase in x for x in e)
            ok = ok and good
            print(("ok   " if good else "FAIL ") + "refused: %s (%s)" % (what, [x for x in e if phrase in x][:1]
                                                                         or e[:1] or "not refused"))
    return ok


def main():
    a = sys.argv[1:]
    build = None
    runred = "--run-red" in a
    a = [x for x in a if x != "--run-red"]
    if "--write-manifest" in a:
        a.remove("--write-manifest")
        return write_manifest(a[a.index("--build") + 1]) if "--build" in a else 1
    if "--build" in a:
        i = a.index("--build")
        build = a[i + 1] if i + 1 < len(a) else None
        del a[i:i + 2]
        if not build or not os.path.isdir(build):
            print("FAIL: --build needs the build folder")
            return 1
    if runred and not build:
        print("FAIL: --run-red needs --build")
        return 1
    if a[:1] == ["--selftest"]:
        return selftest(build, runred)
    root = a[0] if a else ROOT
    errs, n, reds = check(root, build, run_red_cases=runred)
    for e in errs:
        print("FAIL " + e)
    print("%s: %d hostile cases, expected red: %s" % ("FAIL" if errs else "PASS", n, ", ".join(reds) or "none"))
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
