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
(LOCKS); node_solo_walk_locked and node_solo_locked prove what the two lines do.
The part that lifts the refusal (2f) changes this file last.
D-solo4b-26 (channel.md CN-1d): the channel part and the locked watcher take a channel's output from its terms, never
output 0 of the transaction its id names; a line that does so again fails here (OUTPUT_ZERO), and so does one that
asks whether a channel is over by its transaction alone (OVER, core/node/exitslot.c). The solo rebuild's switch
(GZ_CT_SOLO) and the test library that sets it stay where they are: any other build file that names either fails (BUILD).
The outcome test program_solo_factory_regtest needs bitcoind and is skipped without one, so no required check runs it.
Its option --until-the-switch says that no build forms a solo factory; this check holds the option to the switch: the
option is there exactly while every lock is (until_findings, by routes; SOLO-SWITCHES.md 7, D-switch1-3). The switch counts
as opened when (a) the builder's version is not one plain `#define ... 2` of its header, outside every condition; (b) a
build file names that version, or the solo switch outside the test library's own two files, or the signer's outside its
own test, or a second definition stands in any source file; (c) a line of LOCKS is gone or altered, as a run-time word
would alter it, or stands inside a condition. The self-test opens the switch by each route. What it cannot see: a name put together from parts in a build
file, and a lock whose line stands while its caller is cut away; the outcome test's run on that head is asked for those.
"""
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
LOCKS = ("if (!GZ_CT_SOLO) return 0;", "if (!GZ_CT_SOLO) return GZ_CT_WRONG;")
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
SETS_SWITCH = re.compile(r"^[ \t]*#[ \t]*(?:define|undef)[ \t]+(GZ_TREE_BUILDER_VERSION_MAX|GZ_CT_SOLO|GZ_SG_SOLO_HOLD)\b", re.M)
SETS_IN = {"GZ_TREE_BUILDER_VERSION_MAX": "core/tree/include/gazpacho/tree.h", "GZ_CT_SOLO": SWITCH_FILE,
           "GZ_SG_SOLO_HOLD": "signer/hold.c"}
HOLD = re.compile(r"GZ_SG_SOLO_HOLD")
HOLD_LINES = {"signer/CMakeLists.txt": ("target_compile_definitions(test_signer_hold_solo PRIVATE GZ_SG_SOLO_HOLD=1)",)}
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
C_FILE = re.compile(r"\.(?:c|h|cc|cpp|inc)(?:\.in)?$")
UNTIL, UNTIL_FILE, UNTIL_TEST = "--until-the-switch", "program/CMakeLists.txt", "solo_factory_regtest.py"
SKIP = (".git", "node_modules", "target")
REFUSAL = re.compile(r"if\s*\(\s*p->has_leaf_form\s*\|\|\s*p->has_slot_kinds\s*\)\s*return\s+0\s*;")


def code(text):
    """`text` without comments, its line numbers kept."""
    return re.sub(r"/\*.*?\*/|//[^\n]*", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)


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
    out, sources = [], {}
    for d, sub, names in os.walk(root):
        rel = os.path.relpath(d, root).replace(os.sep, "/")
        sub[:] = [s for s in sub if s not in SKIP and not os.path.exists(os.path.join(d, s, "CMakeCache.txt"))]
        for n in sorted(names):
            name = n if rel == "." else rel + "/" + n
            if name == SELF or not (BUILD.search(n) or C_FILE.search(n)):
                continue
            with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                text = f.read()
            if C_FILE.search(n):
                text = code(text)
                for m in SETS_SWITCH.finditer(text):
                    if name != SETS_IN[m.group(1)]:
                        out.append("%s sets %s" % (name, m.group(1)))
                if name == VERSION_FILE or any(name == lock[1] for lock in LOCKS):
                    sources[name] = text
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
    return out


def until_findings(root):
    """The outcome test's --until-the-switch against the switch itself: there while it is shut, gone once it is open."""
    try:
        with open(os.path.join(root, *UNTIL_FILE.split("/")), encoding="utf-8", errors="replace") as f:
            cmake = "\n".join(line.split("#")[0] for line in f)
    except OSError:
        cmake = ""
    if cmake.count(UNTIL_TEST) != 1:
        return ["%s: %s is not run by exactly one test" % (UNTIL_FILE, UNTIL_TEST)]
    how = opened(root)
    if how and UNTIL in cmake:
        return ["%s: the switch is not shut and %s still has %s: the outcome test would pass at the old refusal (%s)"
                % (UNTIL_FILE, UNTIL_TEST, UNTIL, "; ".join(how))]
    if not how and UNTIL not in cmake:
        return ["%s: %s runs without %s while no build forms a solo factory" % (UNTIL_FILE, UNTIL_TEST, UNTIL)]
    return []


def self_test():
    """until_findings over small trees: the switch opened by each route of D-switch1-3 with the option left there fails,
    and with the option gone passes; the option gone while the switch is shut fails."""
    on = "add_test(NAME x\n  COMMAND py solo_factory_regtest.py exe\n          %s)\n"
    noted = "# the change that opens the switch takes --until-the-switch out here\n" + on % ""
    head = "/* a header */\n#ifndef GAZPACHO_TREE_H\n#define GAZPACHO_TREE_H\n%s#endif\n"
    version = "#define GZ_TREE_BUILDER_VERSION_MAX %s\n"
    shut = {VERSION_FILE: head % version % "2u", "signer/CMakeLists.txt": HOLD_LINES["signer/CMakeLists.txt"][0] + "\n"}
    for name, lines in SWITCH_LINES.items():
        shut[name] = "\n".join(lines) + "\n"

    def lines_of(line):
        return line.replace(" #", "\n#") + "\n"

    for _, name, line in LOCKS:
        shut[name] = shut.get(name, "") + lines_of(line)
    three = "target_compile_definitions(gazpacho_tree_solo PUBLIC GZ_TREE_BUILDER_VERSION_MAX=3u)\n"

    def lock(row, old, new):
        name, line = [(l[1], l[2]) for l in LOCKS if l[0] == row][0]
        assert old in line and lines_of(line) in shut[name]
        return {name: shut[name].replace(lines_of(line), lines_of(line.replace(old, new)))}

    def cut(row):
        name, line = [(l[1], l[2]) for l in LOCKS if l[0] == row][0]
        return {name: shut[name].replace(lines_of(line), "#if !GZ_SOLO_BUILD\n" + lines_of(line) + "#endif\n")}

    opens = [   # what opens the switch: with the option left there one finding, with it gone none
        ("(a) the version raised", {VERSION_FILE: head % version % "3u"}),
        ("(a) raised to an expression", {VERSION_FILE: head % version % "(GZ_SOLO_ON ? 3u : 2u)"}),
        ("the define gone", {VERSION_FILE: head % ""}),
        ("(b) a build file's own version", {"core/tree/CMakeLists.txt": three}),
        ("(b) the define yields to a build's",
         {VERSION_FILE: head % ("#ifndef GZ_TREE_BUILDER_VERSION_MAX\n" + version % "2u" + "#endif\n")}),
        ("(b) both, as the review did it", {"core/tree/CMakeLists.txt": three, VERSION_FILE:
         head % ("#ifndef GZ_TREE_BUILDER_VERSION_MAX\n" + version % "2u" + "#endif\n")}),
        ("(b) the define for one variant only", {VERSION_FILE: head % ("#ifdef GZP_RELEASE\n" + version % "2u" + "#endif\n")}),
        ("(b) a preset's", {"CMakePresets.json": '{"CMAKE_C_FLAGS": "-DGZ_TREE_BUILDER_VERSION_MAX=3u"}\n'}),
        ("(b) a second definition", {"program/solo.h": "#undef GZ_TREE_BUILDER_VERSION_MAX\n" + version % "3u"}),
        ("(b) a template's", {"core/tree/version.h.in": version % "@V@"}),
        ("(b) the node's switch in a program", {UNTIL_FILE: "target_compile_definitions(p PRIVATE GZ_CT_SOLO=1)\n"}),
        ("(b) the node's switch in a source", {"program/solo.c": "#define GZ_CT_SOLO 1\n"}),
        ("(b) the test library in a program", {UNTIL_FILE: "target_link_libraries(p PRIVATE gazpacho_node_test_solo)\n"}),
        ("(b) the signer's switch in its library",
         {"signer/CMakeLists.txt": shut["signer/CMakeLists.txt"] + "target_compile_definitions(s PRIVATE GZ_SG_SOLO_HOLD=1)\n"}),
        ("(c) a word lifts the proposal", lock("row 3", "= 1", "= !solo_word")),
        ("(c) a word lifts the check", lock("row 4", "if (", "if (!v->solo_word && (")),
        ("(c) a word lifts the load", lock("row 6", "if (", "if (!solo_word && ")),
        ("(c) a word lifts the version", lock("row 6, the version", "saved > GZ_TREE_BUILDER_VERSION_MAX", "saved > max")),
        ("(c) a word lifts the signer's shape", lock("row 10", ": SG_SHAPE_NONE", ": solo_word ? SG_SHAPE_SOLO : SG_SHAPE_NONE")),
        ("(c) a word lifts the signer's hold", lock("row 11", "(GZ_TREE_BUILDER_VERSION_MAX >= 3u)", "(sg->solo_word)")),
        ("(c) a word lifts the node's rebuild", lock("row 12", "(GZ_TREE_BUILDER_VERSION_MAX >= 3u)", "(c->solo_word)")),
        ("(c) a refusal left in a comment only",
         {"core/tree/propose.c": "/* p->has_spare_rule = 1; */\n"}),
    ]
    opens += [("(b) %s compiled out of one variant" % row, cut(row)) for row, _, _ in LOCKS]
    cases = [("shut, the option there", {}, on % UNTIL, 0), ("the option gone alone", {}, on % "", 1),
             ("the option in a comment only", {}, noted, 1), ("the test gone", {}, "", 1),
             ("opened, and a comment names the option", {VERSION_FILE: head % version % "3u"}, noted, 0),
             ("a comment names the version", {"core/tree/CMakeLists.txt": "# GZ_TREE_BUILDER_VERSION_MAX is 2\n"}, on % UNTIL, 0)]
    for name, change in opens:
        cases += [(name + ", the option left", change, on % UNTIL, 1), (name + ", the option gone", change, on % "", 0)]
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
    if sorted(locks) != sorted(LOCKS):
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
