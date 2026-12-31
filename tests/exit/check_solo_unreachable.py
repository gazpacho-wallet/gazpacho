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
The part that lifts the refusal (2f) changes this file last.
D-solo4b-26 (channel.md CN-1d): the channel part and the locked watcher take a channel's output from its terms, never
output 0 of the transaction its id names; a line that does so again fails here (OUTPUT_ZERO), and so does one that
asks whether a channel is over by its transaction alone (OVER, core/node/exitslot.c). The solo rebuild's switch
(GZ_CT_SOLO) and the test library that sets it stay where they are: any other build file that names either fails (BUILD).
The outcome test program_solo_factory_regtest needs bitcoind and is skipped without one, so no required check runs it.
Its option --until-the-switch says that no build forms a solo factory; this check holds the option to the switch: with the
builder's version above 2, or a build file under program/ naming the switch, the option must be gone, and until then it is
there (UNTIL). Whichever of the two moves alone fails here, whatever VERSION and SWITCH_LINES are changed to.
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


def until_findings(root):
    """The outcome test's --until-the-switch against the switch itself: there while it is shut, gone once it is open."""
    def read(name):
        try:
            with open(os.path.join(root, *name.split("/")), encoding="utf-8", errors="replace") as f:
                return f.read()
        except OSError:
            return ""
    cmake = "\n".join(line.split("#")[0] for line in read(UNTIL_FILE).split("\n"))
    if cmake.count(UNTIL_TEST) != 1:
        return ["%s: %s is not run by exactly one test" % (UNTIL_FILE, UNTIL_TEST)]
    versions = ANY_VERSION.findall(code(read(VERSION_FILE)))
    shut = len(versions) == 1 and CLOSED.match(versions[0]) is not None and SWITCH.search(cmake) is None
    if not shut and UNTIL in cmake:
        return ["%s: the switch is not shut and %s still has %s: the outcome test would pass at the old refusal"
                % (UNTIL_FILE, UNTIL_TEST, UNTIL)]
    if shut and UNTIL not in cmake:
        return ["%s: %s runs without %s while no build forms a solo factory" % (UNTIL_FILE, UNTIL_TEST, UNTIL)]
    return []


def self_test():
    """until_findings over small trees: each of the two moved alone fails, both together pass."""
    on = "add_test(NAME x\n  COMMAND py solo_factory_regtest.py exe\n          %s)\n"
    noted = "# the change that opens the switch takes --until-the-switch out here\n" + on % ""
    cases = (("shut, the option there", "2u", on % UNTIL, 0), ("the version moved alone", "3u", on % UNTIL, 1),
             ("moved to an expression", "(GZ_SOLO_ON ? 3u : 2u)", on % UNTIL, 1), ("both moved", "3u", on % "", 0),
             ("the option gone alone", "2u", on % "", 1), ("the option in a comment only", "2u", noted, 1),
             ("moved, and a comment names the option", "3u", noted, 0), ("the define gone", None, on % UNTIL, 1),
             ("a program with the switch on", "2u", on % UNTIL + "target_compile_definitions(p PRIVATE GZ_CT_SOLO=1)\n", 1),
             ("the test gone", "2u", "", 1))
    bad = 0
    for name, version, cmake, want in cases:
        with tempfile.TemporaryDirectory() as d:
            for path, text in ((VERSION_FILE, "" if version is None else "#define GZ_TREE_BUILDER_VERSION_MAX %s\n" % version),
                               (UNTIL_FILE, cmake)):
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
    out, seen, loader, node, sets, switch, version = [], 0, 0, dict.fromkeys(NODE_FILES, 0), 0, 0, 0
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
