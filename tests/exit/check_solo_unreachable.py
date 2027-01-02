#!/usr/bin/env python3
"""The solo tree's end-date walk is code no release program reaches (solo-4 parts 2a and 2d; SOLO-TREE.md 6).

usage: check_solo_unreachable.py [REPO] | --self-test

Fails when anything outside core/exit/ and tests/ names the walk's switch or its calls, or fills a plan's `solo`,
or when the load refusal of a solo-tree factory (RULE:SOLO_NOT_LOADED, core/tree/checks.c) is not there as code.
The locked watcher's loader (gz_xb_load_solo, part 2b) is named once, in program/bunset.c, between `#ifdef
GZP_TEST_BUILD` and its `#endif`: no release program compiles it.
The member's node (part 2d) names the switch once, in core/node/exitslot.c, and fills a plan's `solo` once, in
core/node/signslot.c, each between `#if GZ_CT_SOLO` and its `#else` or `#endif`; core/node/chanterms.h defines GZ_CT_SOLO as
GZ_TREE_BUILDER_VERSION_MAX >= 3, 0 in every program, and no other file under these folders defines it.
core/node/chanterms.c asks the switch at run time, once for a round's payouts and plan and once for a channel's terms
(LOCK_LINES); node_solo_walk_locked and node_solo_locked prove what the two lines do.
The part that lifts the refusal (2f) changes this file last.
D-solo4b-26 (channel.md CN-1d): the channel part and the locked watcher take a channel's output from its terms, never
output 0 of the transaction its id names; a line that does so again fails here (OUTPUT_ZERO), and so does one that
asks whether a channel is over by its transaction alone (OVER, core/node/exitslot.c). The solo rebuild's switch
(GZ_CT_SOLO) and the test library that sets it stay where they are: any other build file that names either fails (BUILD).
The outcome test program_solo_factory_regtest and the two endings of the payment run, program_solo_payments_stays_regtest
and _gone_regtest, need bitcoind and are skipped without one, so no required check runs them. Their option
--until-the-switch says that no build forms a solo factory; this check holds the option to the switch: in each of the
three commands the option is there exactly while every lock is (until_findings, by routes; SOLO-SWITCHES.md 7, D-switch1-3). The switch
counts as opened when
(a) the builder's version is not one plain `#define ... 2` of its header, outside every condition;
(b) a build file names that version, or the solo switch outside the test library's own two files, or the signer's outside
    its own test; or any file, whatever its name, holds a second #define or an #undef of one of the three, its continued
    lines joined;
(c) a line of LOCKS is gone or altered, or stands inside a condition; or a function that carries a lock is not, word for
    word without its comments, the one this check knows (BODIES), so a branch put in front of a lock fails as one put in it
    does; or such a function is defined a second time, in any layout, in any file that is not prose or data (DOC); or a
    source file asks one of the three names more or less often than it does today (USES), or in a directive that is not one
    of DIRECTIVES, whole; or a word of a lock's line, or a lower-case word of a locked function, is a macro outside the
    tests (MACROS);
(d) a source file includes a file of DOC, which this check does not read, or one whose name is not written out.
The option's name may stand in no other build file and no other script, and the three commands are known whole
(UNTIL_TESTS): a fourth use, or one word more in any of them, fails until this file is changed. Once the switch is open the
payment run may have --until-payments in the option's place, or nothing; while it is shut, neither. That word too may stand
in no other build file or script. The self-test opens the switch by each route, in copies of the real files. A change of a function in BODIES that leaves its lock shut
gives the check the new digest, which the finding prints; the change that opens the switch takes the entry out.
What it cannot see: what the two scripts of UNTIL_SCRIPTS do themselves, since they may name the options (one that takes
today's refusal as its end without being given the option passes); a test that a property switches off; a name put together
from parts in a build file; a lock whose function stands while its caller is cut away or goes to a new function of another name; a header put in front of a locked file's own, or any file a build file
gives the compiler by an option (-include); a second definition with its parameters declared after the brackets, or with a
word between them and the body; the value of a constant a locked function names in capitals, if no line of LOCKS has it.
The outcome test's run on that head is asked for those.
"""
import functools
import hashlib
import os
import re
import sys
import tempfile

DIRS = ("core", "program", "ports", "wallet", "signer", "sim", "fuzz", "tools")
CALLS = re.compile(r"\bgz_xe_solo_(?:on|race_cap|fit_cap|preview|confirm|state|leaving)\b")
LOADER = re.compile(r"\bgz_xb_load_solo\b")
LOADER_FILE = "program/bunset.c"
TEST_ONLY = re.compile(r"^[ \t]*#[ \t]*ifdef[ \t]+GZP_TEST_BUILD[ \t]*\n(?:(?![ \t]*#).*\n)*?[ \t]*#[ \t]*endif\b", re.M)
NODE_ONLY = re.compile(r"^[ \t]*#[ \t]*if[ \t]+GZ_CT_SOLO[ \t]*\n(?:(?![ \t]*#).*\n)*?(?=[ \t]*#[ \t]*(?:else|endif)\b)", re.M)
NODE_FILES = {"core/node/exitslot.c": 1, "core/node/signslot.c": 1}   # how often each reaches the walk, all in NODE_ONLY
SWITCH_FILE = "core/node/chanterms.h"
LOCKS_FILE = "core/node/chanterms.c"
LOCK_LINES = ("if (!GZ_CT_SOLO) return 0;", "if (!GZ_CT_SOLO) return GZ_CT_WRONG;")
SWITCH_DEF = re.compile(r"^#ifndef GZ_CT_SOLO\n#define GZ_CT_SOLO \(GZ_TREE_BUILDER_VERSION_MAX >= 3u\)\n#endif$", re.M)
SWITCH_SET = re.compile(r"^[ \t]*#[ \t]*(?:define|undef)[ \t]+GZ_CT_SOLO\b", re.M)
VERSION = re.compile(r"^#define GZ_TREE_BUILDER_VERSION_MAX 2u?$", re.M)
FILLS = re.compile(r"(?:\.|->)solo\s*=(?!=)")
# a channel's output named as (its id, 0), or a penalty entry's output set to 0
OUTPUT_ZERO = re.compile(r"k->channel_id\s*,\s*0\s*[,)]|funding_vout\s*=\s*0\s*;|vout\s*==\s*0\s*&&\s*memcmp\([^;]*channel_id")
OUTPUT_FILES = ("core/node/chanpart.c", "core/node/exitslot.c", "program/lwatch.c", "program/executor.c")
# a held payout's channel looked up by its transaction, without the output of the same payout
OVER = re.compile(r"\bgz_chp_leaf_over\s*\(")
OVER_WHOLE = re.compile(r"\bgz_chp_leaf_over\s*\(\s*c\s*,\s*([^,()]+)\.txid\s*,\s*\1\.vout\s*\)")
# the switch in build files and scripts: the lines that make the test library and its one test program, each once
SWITCH = re.compile(r"GZ_CT_SOLO|gazpacho_node_test_solo")   # also within -DGZ_CT_SOLO
SWITCH_LINES = {
    "core/node/CMakeLists.txt": (
        "add_library(gazpacho_node_test_solo STATIC ${GZ_NODE_SOURCES_HERE})",
        "set_target_properties(gazpacho_node_test_solo PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)",
        "target_include_directories(gazpacho_node_test_solo PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include",
        "target_link_libraries(gazpacho_node_test_solo PUBLIC gazpacho_core gazpacho_lobby gazpacho_signing gazpacho_funding",
        "target_compile_options(gazpacho_node_test_solo PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})",
        "target_compile_definitions(gazpacho_node_test_solo PRIVATE GZ_TEST_KINDS GZ_CT_SOLO=1)"),
    "CMakeLists.txt": (
        "target_link_libraries(test_node_solo PRIVATE gazpacho_node_test_solo secp256k1 gazpacho_tree_import gazpacho_api)",
        "target_compile_definitions(test_node_solo PRIVATE GZ_TEST_KINDS GZ_CT_SOLO=1)"),
}
BUILD = re.compile(r"(?:^CMakeLists\.txt|^CMakePresets\.json|^(?:GNU)?[Mm]akefile|\.cmake|\.mk|\.sh|\.py|\.ya?ml|\.toml|\.in|^Dockerfile.*)$")
SELF = "tests/exit/check_solo_unreachable.py"
ANY_VERSION = re.compile(r"^[ \t]*#[ \t]*define[ \t]+GZ_TREE_BUILDER_VERSION_MAX[ \t]+(.*?)[ \t]*$", re.M)
CLOSED = re.compile(r"^2[uU]?$")
VERSION_FILE = "core/tree/include/gazpacho/tree.h"
NAMES_VERSION = re.compile(r"GZ_TREE_BUILDER_VERSION_MAX")
SETS_SWITCH = re.compile(r"^[ \t]*(?:#|%:|\?\?=)[ \t]*(define|undef)[ \t]+(GZ_TREE_BUILDER_VERSION_MAX|GZ_CT_SOLO|GZ_SG_SOLO_HOLD)\b", re.M)
SETS_IN = {"GZ_TREE_BUILDER_VERSION_MAX": "core/tree/include/gazpacho/tree.h", "GZ_CT_SOLO": SWITCH_FILE,
           "GZ_SG_SOLO_HOLD": "signer/hold.c"}
HOLD = re.compile(r"GZ_SG_SOLO_HOLD")
HOLD_LINES = {"signer/CMakeLists.txt": ("target_compile_definitions(test_signer_hold_solo PRIVATE GZ_SG_SOLO_HOLD=1 GZ_SWEEP_TEST_HOOK=1)",)}
# the locks of SOLO-SWITCHES.md section 1, each as it stands while the switch is shut: once in its file, blanks aside
LOCKS = (
    ("row 3", "core/tree/propose.c", "p->has_spare_rule = 1;"),
    ("row 4", "core/tree/checks.c",
     "if (p->has_leaf_form || p->has_slot_kinds) { fail(v, GZ_CHK_C8_TREE_FORM, -1); return; }"),
    ("row 6", "core/tree/checks.c", "if (p->has_leaf_form || p->has_slot_kinds) return 0;"),
    ("row 6, the version", "core/tree/checks.c",
     "if (saved > GZ_TREE_BUILDER_VERSION_MAX || from_records > GZ_TREE_BUILDER_VERSION_MAX) return GZ_TREE_V_NEWER;"),
    ("row 10", "signer/round.c",
     "return p->has_spare_rule && p->spare_rule == GZ_TREE_SPARE_RULE_1 ? SG_SHAPE_LEAF_PAIR : SG_SHAPE_NONE;"),
    ("row 11", "signer/hold.c", "#ifndef GZ_SG_SOLO_HOLD #define GZ_SG_SOLO_HOLD (GZ_TREE_BUILDER_VERSION_MAX >= 3u) #endif"),
    ("row 12", "core/node/chanterms.h", "#ifndef GZ_CT_SOLO #define GZ_CT_SOLO (GZ_TREE_BUILDER_VERSION_MAX >= 3u) #endif"),
)
# the functions that carry a lock, each whole: its text without comments, blanks aside (body), as a digest
BODIES = (
    ("row 3", "core/tree/propose.c", "gz_tree_d2_propose", "79ff4121cdcc9b28cedef681"),
    ("row 4", "core/tree/checks.c", "gz_tree_member_check", "eaaf72968248c1548c6b618b"),
    ("row 6", "core/tree/checks.c", "gz_tree_proposal_rule", "4a3322f167d495fb2d9e0e7d"),
    ("row 6, the version", "core/tree/checks.c", "gz_tree_builder_version_check", "ba3ee6efd3cb9c6cdd15f59a"),
    ("row 10", "signer/round.c", "shape_of", "b1b4118e107330ef00892430"),
    ("row 11", "signer/hold.c", "hold_build", "19200293bc72b7dd1dea80c3"),
    ("row 12, the payouts and the plan", "core/node/chanterms.c", "gz_ct_solo_held", "af5c6bde033f1ded0ef87a2f"),
    ("row 12, the channel's terms", "core/node/chanterms.c", "ct_rebuild", "6bf29901c2f2ac325f646742"),
)
# how often each source file outside the tests names each of the three, comments aside
NAMES = ("GZ_TREE_BUILDER_VERSION_MAX", "GZ_CT_SOLO", "GZ_SG_SOLO_HOLD")
USES = {
    "core/tree/include/gazpacho/tree.h": (1, 0, 0),
    "core/tree/checks.c": (2, 0, 0),
    "core/node/chanterms.h": (1, 2, 0),
    "core/node/chanterms.c": (0, 2, 0),
    "core/node/exitslot.c": (0, 4, 0),
    "core/node/signslot.c": (0, 1, 0),
    "signer/hold.c": (1, 0, 3),
}
DOC = re.compile(r"\.(?:md|txt|json|png|svg|ico|gz|bin|dat|pdf|woff2?)$")   # prose and data no compiler is given
INCLUDE = re.compile(r"^[ \t]*(?:#|%:|\?\?=)[ \t]*(?:include|include_next|import|embed)\b[ \t]*([^\n]*)", re.M)
DEFINE = re.compile(r"^[ \t]*(?:#|%:|\?\?=)[ \t]*define[ \t]+(\w+)([^\n]*)", re.M)
CONDITION = re.compile(r"^[ \t]*(?:#|%:|\?\?=)[ \t]*((?:el)?if\w*\b[^\n]*)", re.M)
WORD = re.compile(r"[A-Za-z_]\w*")
# the words of LOCKS that are macros outside the tests, each with its file and its text, and the only conditions, whole, that
# name one of the three switches there
MACROS = {
    "GZ_TREE_SPARE_RULE_1": ("core/tree/include/gazpacho/tree.h", "1"),
    "GZ_TREE_BUILDER_VERSION_MAX": ("core/tree/include/gazpacho/tree.h", None),     # judged by itself (opened)
    "GZ_CT_SOLO": ("core/node/chanterms.h", "(GZ_TREE_BUILDER_VERSION_MAX >= 3u)"),
    "GZ_SG_SOLO_HOLD": ("signer/hold.c", "(GZ_TREE_BUILDER_VERSION_MAX >= 3u)"),
}
DIRECTIVES = {"core/node/chanterms.h": "ifndef GZ_CT_SOLO", "core/node/exitslot.c": "if GZ_CT_SOLO",
              "core/node/signslot.c": "if GZ_CT_SOLO", "signer/hold.c": "ifndef GZ_SG_SOLO_HOLD"}
C_FILE = re.compile(r"\.(?:c|h|cc|cpp|inc)(?:\.in)?$")
UNTIL, UNTIL_FILE = "--until-the-switch", "program/CMakeLists.txt"
PAYS = "--until-payments"      # the word of the next lock: in no other place either
# every test that may have the option: its script, its command whole (%s: the option's place), and what may stand in that
# place once the switch is open. The rule of D-fix461b-2: a script or a command not here may not name the option.
UNTIL_TESTS = (
    ("solo_factory_regtest.py", "add_test(NAME program_solo_factory_regtest COMMAND ${GZP_PY} ${GZP_T}/solo_factory_regtest.py "
     "$<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/solo_factory%s)", ("",)),
    ("solo_payments_regtest.py", "add_test(NAME program_solo_payments_stays_regtest COMMAND ${GZP_PY} "
     "${GZP_T}/solo_payments_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/solo_payments_stays "
     "--ending=stays%s)", ("", " --until-payments")),
    ("solo_payments_regtest.py", "add_test(NAME program_solo_payments_gone_regtest COMMAND ${GZP_PY} "
     "${GZP_T}/solo_payments_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/solo_payments_gone "
     "--ending=gone%s)", ("", " --until-payments")),
)
UNTIL_SCRIPTS = tuple(sorted({t[0] for t in UNTIL_TESTS}))
SKIP = (".git", "node_modules", "target")
REFUSAL = re.compile(r"if\s*\(\s*p->has_leaf_form\s*\|\|\s*p->has_slot_kinds\s*\)\s*return\s+0\s*;")


TOKENS = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|/\*.*?\*/|//[^\n]*', re.S)


@functools.lru_cache(maxsize=64)
def code(text):
    """`text` without comments, its line numbers kept; a comment's mark inside a string is no comment."""
    return TOKENS.sub(lambda m: m.group(0) if m.group(0)[0] in "\"'" else "\n" * m.group(0).count("\n"), text)


@functools.lru_cache(maxsize=64)
def joined(text):
    """`text` as a compiler reads its directives: continued lines joined, each comment one blank."""
    return TOKENS.sub(lambda m: m.group(0) if m.group(0)[0] in "\"'" else " ", re.sub(r"\\[ \t]*\r?\n", "", text))


def bodies(text, function):
    """Every definition of `function` in `text` (no comments), blanks aside."""
    found = re.findall(r"^(?:[A-Za-z_][^\n;{}()]*)\b%s\s*\([^;{}]*\)\s*\{.*?^\}" % function, text, re.M | re.S)
    return [" ".join(f.split()) for f in found]


def definitions(text, function):
    """How many bodies `function` is given in `text` (no comments), whatever its layout: the name, its brackets, a brace."""
    n = 0
    for m in re.finditer(r"\b%s\s*\(" % function, text):
        depth, i = 1, m.end()
        while i < len(text) and depth:
            depth += {"(": 1, ")": -1}.get(text[i], 0)
            i += 1
        n += re.match(r"\s*(?:\{|<%|\?\?<)", text[i:i + 200]) is not None
    return n


def digest(body):
    return hashlib.sha256(body.encode()).hexdigest()[:24]


def switch_findings(root):
    """Every build file's lines that name the solo rebuild's switch or its test library, against SWITCH_LINES."""
    out, seen = [], {}
    for d, sub, names in os.walk(root):
        rel = os.path.relpath(d, root).replace(os.sep, "/")
        sub[:] = [s for s in sub if s not in SKIP and not os.path.exists(os.path.join(d, s, "CMakeCache.txt"))]
        for n in sorted(names):
            if not BUILD.search(n):
                continue
            name = n if rel == "." else rel + "/" + n
            if name == SELF:
                continue
            with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                for i, line in enumerate(f, 1):
                    line = line.strip()
                    if line.startswith("#") or not SWITCH.search(line):
                        continue
                    if line not in SWITCH_LINES.get(name, ()):
                        out.append("%s:%d: names the solo rebuild's switch or its test library: %s" % (name, i, line))
                    seen.setdefault(name, []).append(line)
    for name, lines in SWITCH_LINES.items():
        if sorted(seen.get(name, [])) != sorted(lines):
            out.append("%s: the solo test library's lines are not the ones this check knows, each once" % name)
    return out


def plain(text):
    """`text` (no comments) without the lines inside any condition but the guard that opens a header."""
    out, depth, first = [], [], True
    for line in text.split("\n"):
        m = re.match(r"[ \t]*#[ \t]*(\w+)[ \t]*(\w*)", line)
        word = m.group(1) if m else ""
        if word in ("if", "ifdef", "ifndef"):
            depth.append(first and word == "ifndef" and re.match(r"(?:GAZPACHO|GZ)_\w+_H$", m.group(2)) is not None)
        elif word in ("else", "elif", "elifdef", "elifndef") and depth:
            depth[-1] = False
        elif word == "endif" and depth:
            depth.pop()
        elif all(depth):
            out.append(line)
        first = first and not line.strip()
    return "\n".join(out)


def stands(text, line):
    """1 if the lock `line` is in `text` (no comments) once, blanks aside, and no condition can take it out."""
    pattern = re.compile(r"\s+".join(re.escape(word) for word in line.split()))
    return len(pattern.findall(text)) == 1 and plain(pattern.sub("\n a_lock_stands \n", text)).count("a_lock_stands") == 1


def opened(root):
    """What of the switch is not shut, by the routes of D-switch1-3; empty while every lock stands."""
    out, sources, uses, held = [], {}, {}, {b[2]: [] for b in BODIES}
    given, macros = {b[2]: {} for b in BODIES}, []
    locked = {VERSION_FILE} | {lock[1] for lock in LOCKS} | {b[1] for b in BODIES}
    for d, sub, names in os.walk(root):
        rel = os.path.relpath(d, root).replace(os.sep, "/")
        sub[:] = [s for s in sub if s not in SKIP and not os.path.exists(os.path.join(d, s, "CMakeCache.txt"))]
        for n in sorted(names):
            name = n if rel == "." else rel + "/" + n
            build = BUILD.search(n) is not None
            if name == SELF or (DOC.search(n) and not build) or not os.path.isfile(os.path.join(d, n)):
                continue
            with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                text = f.read()
            for how, what in SETS_SWITCH.findall(joined(text)):
                if how == "undef" or name != SETS_IN[what]:
                    out.append("%s sets %s" % (name, what))
            tests = "tests" in name.split("/")
            lines = joined(text)
            for function in held:
                if function in text and definitions(lines, function):
                    given[function][name] = definitions(lines, function)
            if not tests and not build:
                macros += [(name, word, " ".join(rest.split())) for word, rest in DEFINE.findall(lines)]
                for what in INCLUDE.findall(lines):
                    m = re.match(r'"([^"]*)"|<([^>]*)>', what)
                    if not m or DOC.search(m.group(1) or m.group(2) or ""):
                        out.append("%s includes what this check does not read: %s" % (name, what.strip()))
                for what in CONDITION.findall(lines):
                    if any(re.search(r"\b%s\b" % w, what) for w in NAMES) and " ".join(what.split()) != DIRECTIVES.get(name):
                        out.append("%s asks a switch in a condition this check does not know: %s" % (name, what.strip()))
            if C_FILE.search(n):
                text = code(text)
                if name in locked:
                    sources[name] = text
                if not tests:
                    count = tuple(len(re.findall(r"\b%s\b" % w, text)) for w in NAMES)
                    if any(count):
                        uses[name] = count
                for function in held:
                    if function in text:
                        held[function] += [(name, b) for b in bodies(text, function)]
                        if re.search(r"#[ \t]*define[ \t]+%s\b" % function, joined(text)):
                            out.append("%s puts a macro in the place of %s" % (name, function))
                continue
            if not build:
                continue
            for line in text.split("\n"):
                line = line.strip()
                if line.startswith("#"):
                    continue
                if NAMES_VERSION.search(line):
                    out.append("%s names GZ_TREE_BUILDER_VERSION_MAX" % name)
                if SWITCH.search(line) and name not in SWITCH_LINES:
                    out.append("%s names the solo rebuild's switch" % name)
                if HOLD.search(line) and line not in HOLD_LINES.get(name, ()):
                    out.append("%s names the signer's switch" % name)
    header = sources.get(VERSION_FILE, "")
    found = ANY_VERSION.findall(header)
    if len(found) != 1 or not CLOSED.match(found[0]) or ANY_VERSION.findall(plain(header)) != found:
        out.append("%s: GZ_TREE_BUILDER_VERSION_MAX is not plainly 2" % VERSION_FILE)
    for row, name, line in LOCKS:
        if not stands(sources.get(name, ""), line):
            out.append("%s: %s is not as it stands while the switch is shut" % (name, row))
    for row, name, function, want in BODIES:
        here = [b for f, b in held[function] if f == name]
        if [digest(b) for b in here] != [want]:
            out.append("%s: %s: %s, which carries the lock, is not the one this check knows (%s): read the whole function; if "
                       "its lock is still shut, give BODIES the new digest"
                       % (name, row, function, ", ".join(digest(b) for b in here) or "not there"))
        out += ["%s defines %s again (%s)" % (f, function, row) for f, n in sorted(given[function].items())
                if f != name or n != 1]
    fixed = {w for lock in LOCKS for w in WORD.findall(lock[2])}
    inside = {w for function in held for _, b in held[function] for w in WORD.findall(b) if w != w.upper()}
    for name, word, rest in macros:
        known = MACROS.get(word)
        if (word in fixed or word in inside) and (not known or known[0] != name or known[1] not in (None, rest)):
            out.append("%s makes a macro of %s, a word of a lock or of a locked function" % (name, word))
    for name in sorted(set(uses) | set(USES)):
        if uses.get(name) != USES.get(name):
            out.append("%s: names %s %s times, not %s" % (name, ", ".join(NAMES), uses.get(name, (0, 0, 0)),
                                                         USES.get(name, (0, 0, 0))))
    return out


def until_findings(root):
    """The option --until-the-switch of the tests of UNTIL_TESTS against the switch itself: in each command while the switch
    is shut, in none once it is open."""
    try:
        with open(os.path.join(root, *UNTIL_FILE.split("/")), encoding="utf-8", errors="replace") as f:
            cmake = "\n".join(line.split("#")[0] for line in f)
    except OSError:
        cmake = ""
    for script in UNTIL_SCRIPTS:
        got = [" ".join(c.split()) for c in re.findall(r"\badd_test\([^()]*%s[^()]*\)" % re.escape(script), cmake)]
        known = [[command % word for word in (" " + UNTIL,) + after] for s, command, after in UNTIL_TESTS if s == script]
        if cmake.count(script) != len(known) or len(got) != len(known) or \
                any(sum(c in forms for c in got) != 1 for forms in known):
            return ["%s: %s is not run by exactly the %d test%s, each with the command, this check knows"
                    % (UNTIL_FILE, script, len(known), "s" * (len(known) > 1))]
    flat = " ".join(cmake.split())
    given = [command % (" " + UNTIL) in flat for _, command, _ in UNTIL_TESTS]
    pays = sum(command % (" " + PAYS) in flat for _, command, after in UNTIL_TESTS if " " + PAYS in after)
    others = {UNTIL: cmake.count(UNTIL) - sum(given), PAYS: cmake.count(PAYS) - pays}
    for d, sub, names in os.walk(root):
        rel = os.path.relpath(d, root).replace(os.sep, "/")
        sub[:] = [s for s in sub if s not in SKIP and not os.path.exists(os.path.join(d, s, "CMakeCache.txt"))]
        for n in names:
            name = n if rel == "." else rel + "/" + n
            if BUILD.search(n) and name not in (SELF, UNTIL_FILE) + tuple("tests/program/" + s for s in UNTIL_SCRIPTS) and \
                    os.path.isfile(os.path.join(d, n)):
                with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                    for line in f:
                        for word in others:
                            others[word] += word in line.split("#")[0]
    if any(others.values()):
        return ["%s is named outside the %d commands of %s" % (" and ".join(w for w in others if others[w]), len(UNTIL_TESTS), " and ".join(UNTIL_SCRIPTS))]
    how = opened(root)
    if how and any(given):
        return ["%s: the switch is not shut and %d of the %d tests still have %s: they would pass at the old refusal (%s)"
                % (UNTIL_FILE, sum(given), len(given), UNTIL, "; ".join(how))]
    if not how and not all(given):
        return ["%s: %d of the %d tests run without %s while no build forms a solo factory"
                % (UNTIL_FILE, len(given) - sum(given), len(given), UNTIL)]
    return []


def self_test():
    """until_findings over copies of the real files: the switch opened by each route of D-switch1-3 with the option left
    there fails, and with the option gone passes; the option gone while the switch is shut fails."""
    def tests(*words):
        """The commands' file with these words in the three places; one word for all when one is given."""
        words = words if len(words) > 1 else words * len(UNTIL_TESTS)
        return "".join(command % (" " + w if w else "") + "\n" for (_, command, _), w in zip(UNTIL_TESTS, words))

    left, gone, pays = tests(UNTIL), tests(""), PAYS
    noted = "# the change that opens the switch takes --until-the-switch out here\n" + gone
    repo = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    shut = {"signer/CMakeLists.txt": HOLD_LINES["signer/CMakeLists.txt"][0] + "\n"}
    for name in {VERSION_FILE} | {lock[1] for lock in LOCKS} | {b[1] for b in BODIES} | set(USES):
        with open(os.path.join(repo, *name.split("/")), encoding="utf-8") as f:
            shut[name] = f.read()
    for name, lines in SWITCH_LINES.items():
        shut[name] = "\n".join(lines) + "\n"
    define = "#define GZ_TREE_BUILDER_VERSION_MAX %s\n"

    def swap(name, old, new):
        assert shut[name].count(old) == 1, (name, old)
        return {name: shut[name].replace(old, new)}

    def version(new):
        return swap(VERSION_FILE, define % "2u", new)

    def find(row):
        name, line = [(l[1], l[2]) for l in LOCKS if l[0] == row][0]
        m = re.search(r"\s+".join(re.escape(w) for w in line.split()), shut[name])
        return name, m.group(0)

    def lock(row, old, new):
        name, line = find(row)
        assert old in line
        return swap(name, line, line.replace(old, new))

    def cut(row):
        name, line = find(row)
        return swap(name, line, "\n#if !GZ_SOLO_BUILD\n" + line + "\n#endif\n")

    def before(row, words):
        name, line = find(row)
        return swap(name, line, words + " " + line)

    def add(name, text):
        return {name: shut.get(name, "") + text}

    three = "target_compile_definitions(gazpacho_tree_solo PUBLIC GZ_TREE_BUILDER_VERSION_MAX=3u)\n"
    yields = "#ifndef GZ_TREE_BUILDER_VERSION_MAX\n" + define % "2u" + "#endif\n"
    second = dict(version(define % "2u" + "#ifdef GZ_SOLO_BUILD\n#include \"gazpacho/tree_solo.def\"\n#endif\n"),
                  **{"core/tree/include/gazpacho/tree_solo.def": "#undef GZ_TREE_BUILDER_VERSION_MAX\n" + define % "3u"})
    opens = [   # what opens the switch: with the option left there one finding, with it gone none
        ("(a) the version raised", version(define % "3u")),
        ("(a) raised to an expression", version(define % "(GZ_SOLO_ON ? 3u : 2u)")),
        ("the define gone", version("")),
        ("(b) a build file's own version", add("core/tree/CMakeLists.txt", three)),
        ("(b) the define yields to a build's", version(yields)),
        ("(b) both, as the review did it", dict(version(yields), **add("core/tree/CMakeLists.txt", three))),
        ("(b) the define for one variant only", version("#ifdef GZP_RELEASE\n" + define % "2u" + "#endif\n")),
        ("(b) a preset's", {"CMakePresets.json": '{"CMAKE_C_FLAGS": "-DGZ_TREE_BUILDER_VERSION_MAX=3u"}\n'}),
        ("(b) a second definition", {"program/solo.h": "#undef GZ_TREE_BUILDER_VERSION_MAX\n" + define % "3u"}),
        ("(b) a second definition in the header itself", version(define % "2u" + "#undef GZ_TREE_BUILDER_VERSION_MAX\n")),
        ("(b) a second definition in a file of another name", second),
        ("(b) a second definition on a continued line",
         {"program/solo.h": "#define \\\n  GZ_TREE_BUILDER_VERSION_MAX 3u\n"}),
        ("(b) the same with a comment in it", {"program/solo.h": "#define /* the\n version */ GZ_TREE_BUILDER_VERSION_MAX 3u\n"}),
        ("(b) a template's", {"core/tree/version.h.in": define % "@V@"}),
        ("(b) the node's switch in a program", {UNTIL_FILE: "target_compile_definitions(p PRIVATE GZ_CT_SOLO=1)\n"}),
        ("(b) the node's switch in a source", {"program/solo.c": "#define GZ_CT_SOLO 1\n"}),
        ("(b) the test library in a program", {UNTIL_FILE: "target_link_libraries(p PRIVATE gazpacho_node_test_solo)\n"}),
        ("(b) the signer's switch in its library",
         add("signer/CMakeLists.txt", "target_compile_definitions(s PRIVATE GZ_SG_SOLO_HOLD=1)\n")),
        ("(b) a second copy of a locked file", {"core/tree/solo_checks.c":
         shut["core/tree/checks.c"].replace("if (p->has_leaf_form || p->has_slot_kinds) return 0;", "")
         .replace("GZ_TREE_BUILDER_VERSION_MAX", "3u")}),
        ("(b) a macro in the place of a locked function",
         {"core/tree/solo.h": "#define gz_tree_proposal_rule(p, f, r) solo_rule(p, f, r)\n"}),
        ("(c) a word lifts the proposal", lock("row 3", "= 1", "= !solo_word")),
        ("(c) a word lifts the check", lock("row 4", "if (", "if (!v->solo_word && (")),
        ("(c) a word lifts the load", lock("row 6", "if (", "if (!solo_word && ")),
        ("(c) a word lifts the version", lock("row 6, the version", "saved > GZ_TREE_BUILDER_VERSION_MAX", "saved > max")),
        ("(c) a word lifts the signer's shape", lock("row 10", ": SG_SHAPE_NONE", ": solo_word ? SG_SHAPE_SOLO : SG_SHAPE_NONE")),
        ("(c) a word lifts the signer's hold", lock("row 11", "(GZ_TREE_BUILDER_VERSION_MAX >= 3u)", "(sg->solo_word)")),
        ("(c) a word lifts the node's rebuild", lock("row 12", "(GZ_TREE_BUILDER_VERSION_MAX >= 3u)", "(c->solo_word)")),
        ("(c) a refusal left in a comment only", lock("row 3", "p->has_spare_rule = 1;", "/* p->has_spare_rule = 1; */")),
        ("(c) a word before the proposal's line", before("row 3", "if (solo_word) p->has_leaf_form = 1; else")),
        ("(c) a word before the check's line", before("row 4", "if (!solo_word)")),
        ("(c) a word before the load's line", before("row 6", "if (!solo_word)")),
        ("(c) a word before the version's line", before("row 6, the version", "if (!solo_word)")),
        ("(c) a word before the signer's shape", before("row 10", "if (solo_word) return SG_SHAPE_SOLO;")),
        ("(c) a string that looks like a comment before it", before("row 10", 'if (strcmp("//", word)) return SG_SHAPE_SOLO;')),
        ("(c) the signer's switch asked with a word beside it",
         swap("signer/hold.c", "if (GZ_SG_SOLO_HOLD && ", "if ((GZ_SG_SOLO_HOLD || solo_word) && ")),
        ("(c) the node's switch asked with a word beside it",
         swap("core/node/chanterms.c", "if (!GZ_CT_SOLO) return GZ_CT_WRONG;", "if (!GZ_CT_SOLO && !solo_word) return GZ_CT_WRONG;")),
        ("(c) the node's switch asked in its own condition with a word beside it", {"core/node/exitslot.c":
         shut["core/node/exitslot.c"].replace("#if GZ_CT_SOLO", "#if GZ_CT_SOLO || defined(GZP_TEST_BUILD)", 1)}),
        ("(c) the same on a continued line", {"core/node/signslot.c":
         shut["core/node/signslot.c"].replace("#if GZ_CT_SOLO", "#if GZ_CT_SOLO \\\n || defined(GZP_TEST_BUILD)", 1)}),
        ("(c) a field of a lock's line renamed in the locked file",
         add("core/tree/include/gazpacho/tree.h", "#define has_slot_kinds has_slot_kinds && !gz_w\n")),
        ("(c) a constant of a lock's line renamed elsewhere", {"program/solo.h": "#define SG_SHAPE_NONE SG_SHAPE_SOLO\n"}),
        ("(c) a constant of a lock's line with another value",
         {VERSION_FILE: re.sub(r"(#define GZ_TREE_SPARE_RULE_1[ \t]+)1\b", r"\g<1>7", shut[VERSION_FILE])}),
        ("(c) a function that a locked one calls put away by a macro", {"program/solo.h": "#define fail(v, c, m) (void)0\n"}),
        ("(c) a second definition, its type on a line of its own",
         {"core/tree/solo.c": "int\ngz_tree_proposal_rule(const void *p, int f)\n{\n    return 3;\n}\n"}),
        ("(c) a second definition on one line", {"core/tree/solo.c": "int gz_tree_proposal_rule(int (*f)(int)) { return 3; }\n"}),
        ("(c) a second definition in a .def file", {"core/tree/solo.def": "int gz_tree_proposal_rule(int a)\n{ return 3; }\n"}),
        ("(d) a file of prose included", {"program/solo.c": '#include "solo.txt"\n', "program/solo.txt": define % "3u"}),
        ("(d) a file of data included, in angle brackets", {"program/solo.c": "#  include <gazpacho/solo.json>\n"}),
        ("(d) an include by a macro's name", {"program/solo.c": "#include SOLO_FILE\n"}),
        ("(c) the node's switch asked in one more place", {"core/node/solo.c": "int solo(void) { return GZ_CT_SOLO || word; }\n"}),
        ("(c) the node's walk compiled in every build", {"core/node/exitslot.c":
         shut["core/node/exitslot.c"].replace("#if GZ_CT_SOLO", "#if 1", 1)}),
    ]
    opens += [("(b) %s compiled out of one variant" % row, cut(row)) for row, _, _ in LOCKS]
    moved = {"CMakeLists.txt": shut["CMakeLists.txt"] + "set(SOLO_ARGS --until-the-switch)\n"}
    by_name = tests("${SOLO_ARGS}")
    up = version(define % "3u")
    stays, other = UNTIL_TESTS[1][1], {"tests/program/another_regtest.py": "ARGS = ['%s']\n" % UNTIL}
    cases = [("shut, the option there", {}, left, 0), ("the option gone alone", {}, gone, 1),
             ("the option in a comment only", {}, noted, 1), ("the test gone", {}, "", 1),
             ("shut, the option in a variable", moved, by_name, 1),
             ("opened, the option in a variable of another file", dict(moved, **version(define % "3u")), by_name, 1),
             ("opened, the option gone here and kept there", dict(moved, **version(define % "3u")), gone, 1),
             ("opened, and a comment names the option", version(define % "3u"), noted, 0),
             ("shut, one more word in the payment run's command", {}, left.replace("--ending=gone", "--ending=gone --x"), 1),
             ("shut, the payment run's ending changed", {}, left.replace("--ending=gone", "--ending=stays"), 1),
             ("shut, one ending not run", {}, left.replace(UNTIL_TESTS[2][1] % (" " + UNTIL), ""), 1),
             ("shut, one ending run twice and the other not", {},
              left.replace(UNTIL_TESTS[2][1] % (" " + UNTIL), stays % (" " + UNTIL)), 1),
             ("shut, a fourth test of the payment run", {}, left + (stays % (" " + UNTIL)).replace("NAME program", "NAME x"), 1),
             ("shut, the payment run given the word of the next lock", {}, tests(UNTIL, pays, pays), 1),
             ("shut, one ending without the option", {}, tests(UNTIL, UNTIL, ""), 1),
             ("shut, another script names the option", other, left, 1),
             ("opened, another script names the option", dict(other, **up), gone, 1),
             ("shut, another build file's test with the word of the next lock", {"tests/CMakeLists.txt": "add_test(NAME x COMMAND y %s)\n" % pays}, left, 1),
             ("shut, another script names it", {"tests/program/another_regtest.py": "ARGS = ['%s']\n" % pays}, left, 1),
             ("shut, one more test there with it", {}, left + "add_test(NAME x COMMAND y %s)\n" % pays, 1),
             ("opened, another script names it", dict({"tests/program/another_regtest.py": "ARGS = ['%s']\n" % pays}, **up), tests("", pays, pays), 1),
             ("a comment in another build file names it", {"tests/CMakeLists.txt": "# %s\n" % pays}, left, 0),
             ("opened, the payment run stops at the next lock", up, tests("", pays, pays), 0),
             ("opened, the outcome test given the payment run's word", up, tests(pays, pays, pays), 1),
             ("opened, one ending keeps the option", up, tests("", "", UNTIL), 1),
             ("opened, the payment run alone keeps the option", up, tests("", UNTIL, UNTIL), 1),
             ("opened, the outcome test alone keeps it", up, tests(UNTIL, pays, pays), 1),
             ("a comment names the version", add("core/tree/CMakeLists.txt", "# GZ_TREE_BUILDER_VERSION_MAX is 2\n"), left, 0),
             ("a locked function called in a condition",
              {"core/tree/user.c": "int f(int p) { if (gz_tree_proposal_rule(g(p))) { return 1; } return 0; }\n"}, left, 0),
             ("a macro of another name, and a file included",
              {"core/tree/user.c": '#include "gazpacho/tree.h"\n#define other 1\n'}, left, 0),
             ("a macro in a test", {"tests/tree/t.c": "#define fail(v) (void)(v)\n"}, left, 0),
             ("a locked function's comment changed", before("row 6", "/* a word */"), left, 0)]
    for name, change in opens:
        cases += [(name + ", the option left", change, left, 1), (name + ", the option gone", change, gone, 0)]
    bad = 0
    for name, change, test, want in cases:
        with tempfile.TemporaryDirectory() as d:
            files = dict(shut, **change)
            files[UNTIL_FILE] = test + change.get(UNTIL_FILE, "")
            for path, text in files.items():
                os.makedirs(os.path.dirname(os.path.join(d, path)), exist_ok=True)
                with open(os.path.join(d, path), "w", encoding="utf-8") as f:
                    f.write(text)
            got = until_findings(d)
        if len(got) != want:
            bad += 1
            print("self-test: %s: %d findings, not %d: %s" % (name, len(got), want, got))
    print("check_solo_unreachable --self-test: %s" % ("FAIL" if bad else "PASS (%d cases)" % len(cases)))
    return 1 if bad else 0


def findings(root):
    out, seen, loader, node, sets, switch, version, locks = [], 0, 0, dict.fromkeys(NODE_FILES, 0), 0, 0, 0, []
    for top in DIRS:
        for d, sub, names in os.walk(os.path.join(root, top)):
            rel = os.path.relpath(d, root).replace(os.sep, "/")
            if rel == "core/exit" or rel.startswith("core/exit/"):
                sub[:] = []
                continue
            for n in sorted(names):
                if not n.endswith((".c", ".h", ".cc", ".cpp", ".inc")):
                    continue
                with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                    body = code(f.read())
                seen += 1
                if rel + "/" + n == LOADER_FILE:       # what only a test build compiles is taken out, its lines kept
                    loader = sum(len(LOADER.findall(m)) for m in TEST_ONLY.findall(body))
                    body = TEST_ONLY.sub(lambda m: "\n" * m.group(0).count("\n"), body)
                if rel + "/" + n in NODE_FILES:        # the same for what only a build that loads a solo tree compiles
                    for m in NODE_ONLY.findall(body):
                        node[rel + "/" + n] += len(CALLS.findall(m)) + len(FILLS.findall(m))
                    body = NODE_ONLY.sub(lambda m: "\n" * m.group(0).count("\n"), body)
                sets += len(SWITCH_SET.findall(body))
                version += len(VERSION.findall(re.sub(r"[ \t]+$", "", re.sub(r"[ \t]+", " ", body), flags=re.M)))
                if rel + "/" + n == SWITCH_FILE:
                    switch = len(SWITCH_DEF.findall(body))
                if rel + "/" + n == LOCKS_FILE:
                    locks = [line.strip() for line in body.split("\n") if "GZ_CT_SOLO" in line]
                if rel + "/" + n in OUTPUT_FILES:
                    for i, line in enumerate(body.split("\n"), 1):
                        if OUTPUT_ZERO.search(line):
                            out.append("%s/%s:%d: takes output 0 of the channel id (D-solo4b-26): %s" % (rel, n, i, line.strip()))
                if rel + "/" + n not in ("core/node/chanpart.c", "core/node/internal.h"):   # its definition, prototype
                    for m in OVER.finditer(body):
                        if not OVER_WHOLE.match(body, m.start()):
                            out.append("%s/%s:%d: a channel is over by its transaction alone, not its output (channel.md "
                                       "CN-1a)" % (rel, n, body.count("\n", 0, m.start()) + 1))
                engine = "gz_xe_" in body               # another struct's `solo` (the tree builder's) is not the plan's
                for i, line in enumerate(body.split("\n"), 1):
                    if CALLS.search(line) or LOADER.search(line) or (engine and FILLS.search(line)):
                        out.append("%s/%s:%d: reaches the solo walk: %s" % (rel, n, i, line.strip()))
    out += switch_findings(root)
    out += until_findings(root)
    if loader != 1:
        out.append("%s: the locked watcher's loader is not named exactly once under GZP_TEST_BUILD" % LOADER_FILE)
    for f, want in sorted(NODE_FILES.items()):
        if node[f] != want:
            out.append("%s: reaches the solo walk %d times under GZ_CT_SOLO, not %d" % (f, node[f], want))
    if sorted(locks) != sorted(LOCK_LINES):
        out.append("%s: does not ask GZ_CT_SOLO in exactly the two lines this check knows" % LOCKS_FILE)
    if switch != 1 or sets != 1:
        out.append("%s: GZ_CT_SOLO is not defined there, once, as the builder version's switch" % SWITCH_FILE)
    if version != 1:
        out.append("GZ_TREE_BUILDER_VERSION_MAX is not defined once as 2")
    if seen == 0:
        out.append("no source file found")
    try:
        with open(os.path.join(root, "core", "tree", "checks.c"), encoding="utf-8") as f:
            if len(REFUSAL.findall(code(f.read()))) != 1:
                out.append("core/tree/checks.c: the load refusal of a solo tree is not there (RULE:SOLO_NOT_LOADED)")
    except OSError as e:
        out.append(str(e))
    return out


def main():
    if sys.argv[1:] == ["--self-test"]:
        return self_test()
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    bad = findings(root)
    for b in bad:
        print(b)
    print("check_solo_unreachable: %s" % ("FAIL" if bad else "PASS"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
