#!/usr/bin/env python3
"""The solo tree: only the test builds' own copies reach it, and every library and program people install still
refuses one by each lock (solo-4 parts 2a and 2d; SOLO-TREE.md 6; SOLO-SWITCHES.md 7, step 7; D-switch1-3 (b)).

usage: check_solo_unreachable.py [REPO] | --self-test

THE SWITCH IS OPEN IN TEST BUILDS ONLY. The libraries that hold the solo tree's locks are built twice (top-level
CMakeLists.txt, "The solo tree's switch"): as every program people install links them, and as the test builds' own copies,
the same sources compiled with GZ_SOLO_TEST_BUILD. This check reads every source file twice over:
  - THE RELEASE VIEW: the text as a compiler without GZ_SOLO_TEST_BUILD reads it (release: what stands between `#ifdef
    GZ_SOLO_TEST_BUILD` and its `#else` or `#endif` taken out). In that view every lock of SOLO-SWITCHES.md section 1 is as
    it stood before the switch: each line of LOCKS, each function of BODIES word for word by the digest it had then, every
    use of the three older switches (USES), the builder version plainly 2. All that follows under (a) to (d) is asked of
    this view.
  - THE TEST VIEW: each line of TEST_LINES stands once in its file between `#ifdef GZ_SOLO_TEST_BUILD` and its `#else` or
    `#endif`, and nowhere in the release view: the version 3, the host's solo proposal, the member's solo check, the
    signer's shape and rebuild, the node's rebuild, reservation and requirement, the three screens and the set-aside.
The name GZ_SOLO_TEST_BUILD itself: no file defines or undefines it; outside the tests a source names it only as `#ifdef
GZ_SOLO_TEST_BUILD`, whole; a build file names it, the copies, the mark gz_solo_copies or the solo test program only in the
lines of SWITCH_LINES, each once. So no line gives the macro or a copy to a target people install. The macro comes with the
copies' mark GZ_SOLO_COPY_NOT_A_RELEASE (D-switch8-1): each line of GUARDS, a compile error where the macro stands without the
mark or in the release program, stands once in its file inside the macro's block, and the mark is asked nowhere else. In a
public header the macro adds functions and changes constants, never a type (type_findings): the libraries between the copies
are compiled once, without it. What this check cannot
read in a build file, the build itself is asked: the ctest solo_copies_linked reads every link line the build made, and
tests/program/release_build.py finds no mark of a copy in the release program.

Fails when anything outside core/exit/ and tests/ names the walk's switch or its calls, or fills a plan's `solo`,
or when the load refusal of a solo-tree factory (RULE:SOLO_NOT_LOADED, core/tree/checks.c) is not there as code.
The locked watcher's loader (gz_xb_load_solo, part 2b) is named once, in program/bunset.c, between `#ifdef
GZP_TEST_BUILD` and its `#endif`: no release program compiles it.
The member's node (part 2d) names the switch once, in core/node/exitslot.c, and fills a plan's `solo` once, in
core/node/signslot.c, each between `#if GZ_CT_SOLO` and its `#else` or `#endif`; core/node/chanterms.h defines GZ_CT_SOLO as
GZ_TREE_BUILDER_VERSION_MAX >= 3, 0 in every program people install, and no other file under these folders defines it.
core/node/chanterms.c asks the switch at run time, once for a round's payouts and plan and once for a channel's terms
(LOCK_LINES); node_solo_walk_locked and node_solo_locked prove what the two lines do.
D-solo4b-26 (channel.md CN-1d): the channel part and the locked watcher take a channel's output from its terms, never
output 0 of the transaction its id names; a line that does so again fails here (OUTPUT_ZERO), and so does one that
asks whether a channel is over by its transaction alone (OVER, core/node/exitslot.c).
The outcome test (program_solo_factory_stays_regtest and _gone_regtest) and the payment run (program_solo_payments_stays_regtest
and _gone_regtest), each one test an ending, need bitcoind and are skipped without one, so no required check runs them. Their
four commands are known whole (UNTIL_TESTS): the solo test program, and no other option. The options --until-the-switch and
--until-payments, under which they passed at a lock, went with the locks and may stand in no build file and no script again,
those two scripts included (until_findings).
In the release view the switch counts as opened when
(a) the builder's version is not one plain `#define ... 2` of its header, outside every condition;
(b) a build file names that version, or the signer's older switch outside its own test; or any file, whatever its name,
    holds a second #define or an #undef of one of the three older switches, its continued lines joined, or any #define or
    #undef of GZ_SOLO_TEST_BUILD;
(c) a line of LOCKS is gone or altered, or stands inside a condition; or a function that carries a lock is not, word for
    word without its comments, the one this check knows (BODIES), so a branch put in front of a lock fails as one put in it
    does; or such a function is defined a second time, in any layout, in any file that is not prose or data (DOC); or a
    source file asks one of the three names more or less often than it does today (USES), or in a directive that is not one
    of DIRECTIVES, whole; or a word of a lock's line, or a lower-case word of a locked function, is a macro outside the
    tests (MACROS);
(d) a source file includes a file of DOC, which this check does not read, or one whose name is not written out.
The self-test opens the release view by each route, in copies of the real files, takes each test line away, and gives the
macro and the copies to what people install. A change of a function in BODIES that leaves its lock shut gives the check the
new digest, which the finding prints.
What it cannot see: a name put together from parts in a build file; a lock whose function stands while its caller is cut
away or goes to a new function of another name; a header put in front of a locked file's own, or any file a build file
gives the compiler by an option (-include); a second definition with its parameters declared after the brackets, or with a
word between them and the body; the value of a constant a locked function names in capitals, if no line of LOCKS has it.
The outcome test's run on that head, solo_copies_linked and the object comparison of the pull request are asked for those.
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
SWITCH_DEF = re.compile(r"^#ifndef GZ_CT_SOLO\n#define GZ_CT_SOLO \(GZ_TREE_BUILDER_VERSION_MAX >= 3u\)\n#elif !defined\(GZ_TEST_KINDS\)\n"
                        r"#error \"the solo tree's switch outside the test builds' own copies\"\n#endif$", re.M)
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
# also within -DGZ_CT_SOLO; and the test builds' copies, their macro, their mark and the solo test program
SWITCH = re.compile(r"GZ_CT_SOLO|GZ_SOLO_TEST_BUILD|GZ_SOLO_COPY_NOT_A_RELEASE|GZ_SOLO_COPIES|gz_solo_copies|gz_solo_refuse_(?:flags|targets)\b|gazpacho[-_][A-Za-z0-9_${}-]*solo\b")
MACRO = "GZ_SOLO_TEST_BUILD"
MARK = "GZ_SOLO_COPY_NOT_A_RELEASE"    # what the copies alone are given beside the macro (core/tree/CMakeLists.txt)
# the compile errors inside the macro's blocks: the macro by itself (in the tree's header, and in the two headers with a
# block of it that a source may read without the tree's), and the macro in the release program
GUARDS = (
    ("core/tree/include/gazpacho/tree.h", "#ifndef GZ_SOLO_COPY_NOT_A_RELEASE #error \"the solo tree's switch outside the test "
     "builds' own copies: the libraries people install refuse a solo tree\" #endif #define GZ_TREE_BUILDER_VERSION_MAX 3u"),
    ("core/node/include/gazpacho/node_read.h", "#ifndef GZ_SOLO_COPY_NOT_A_RELEASE #error \"the solo tree's switch outside "
     "the test builds' own copies\" #endif"),
    ("program/factories.h", "#ifndef GZ_SOLO_COPY_NOT_A_RELEASE #error \"the solo tree's switch outside the test builds' "
     "own copies\" #endif"),
    ("program/main.c", "#ifndef GZP_TEST_BUILD #error \"the solo tree's switch in the program people install\" #endif"),
)
SWITCH_LINES = {
    'CMakeLists.txt': (
        "$<IF:$<BOOL:$<TARGET_PROPERTY:GZ_SOLO_COPIES>>,gazpacho_${it}_solo,gazpacho_${it}>)",
        "function(gz_solo_copies)",
        "set_target_properties(${ARGN} PROPERTIES GZ_SOLO_COPIES ON)",
        "target_link_libraries(test_node_solo PRIVATE gazpacho_node_test_solo secp256k1 gazpacho_tree_import gazpacho_api)",
        "target_compile_definitions(test_node_solo PRIVATE GZ_TEST_KINDS GZ_CT_SOLO=1)",
        "gz_solo_copies(test_node_solo)",
        "gz_solo_refuse_flags()",
        "gz_solo_refuse_targets()",
    ),
    'tools/solo-flag-refusal.cmake': (
        'set(GZ_SOLO_IN_FLAGS "GZ_SOLO_TEST_BUILD|GZ_SOLO_COPY_NOT_A_RELEASE|GZ_CT_SOLO|GZ_SG_SOLO_HOLD")',
        'set(GZ_SOLO_ON_TARGETS "GZ_SOLO_TEST_BUILD|GZ_SOLO_COPY_NOT_A_RELEASE")',
        'set(GZ_SOLO_MAY "^(${GZ_SOLO_IN_LINKS}|gazpacho-test-solo|test_node_solo|test_[a-z0-9_]+_solocopy)$")',
        "function(gz_solo_refuse_flags)",
        "get_target_property(copy ${t} GZ_SOLO_COPIES)",
        'gz_solo_refused("GZ_SOLO_COPIES of ${t}")',
        "function(gz_solo_refuse_targets)",
        "gz_solo_refuse_flags()      # again: a folder read since may have changed them",
    ),
    'core/funding/CMakeLists.txt': (
        "add_library(gazpacho_funding_solo STATIC ${GZ_FUNDING_SOURCES})",
        "set_target_properties(gazpacho_funding_solo PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)",
        "target_include_directories(gazpacho_funding_solo PUBLIC ${GZ_FUNDING_DIR}/include)",
        "target_link_libraries(gazpacho_funding_solo PUBLIC gazpacho_core gazpacho_tree_pick)",
        "target_compile_options(gazpacho_funding_solo PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})",
        "target_compile_definitions(gazpacho_funding_solo PRIVATE GZ_SOLO_TEST_BUILD=1)",
        "gz_solo_copies(gazpacho_funding_solo)",
    ),
    'core/node/CMakeLists.txt': (
        "add_library(gazpacho_node_test_solo STATIC ${GZ_NODE_SOURCES_HERE})",
        "set_target_properties(gazpacho_node_test_solo PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)",
        "target_include_directories(gazpacho_node_test_solo PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include",
        "target_link_libraries(gazpacho_node_test_solo PUBLIC gazpacho_core gazpacho_lobby gazpacho_signing gazpacho_funding_pick",
        "target_compile_options(gazpacho_node_test_solo PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})",
        "target_compile_definitions(gazpacho_node_test_solo PRIVATE GZ_TEST_KINDS GZ_CT_SOLO=1)",
        "gz_solo_copies(gazpacho_node_test_solo)",
    ),
    'core/tree/CMakeLists.txt': (
        "add_library(gazpacho_tree_solo STATIC ${GZ_TREE_SOURCES})",
        "set_target_properties(gazpacho_tree_solo PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)",
        "target_include_directories(gazpacho_tree_solo PUBLIC ${GZ_TREE_DIR}/include ${PROJECT_SOURCE_DIR}/core/gazpacho/include)",
        "target_compile_options(gazpacho_tree_solo PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})",
        "target_compile_definitions(gazpacho_tree_solo PUBLIC GZ_SOLO_TEST_BUILD=1 GZ_SOLO_COPY_NOT_A_RELEASE=1)",
        "gz_solo_copies(test_tree_checks_solocopy)",
    ),
    'program/CMakeLists.txt': (
        "set(lib gazpacho_program_test_solo)",
        "set(node gazpacho_node_test_solo)",
        "gz_solo_copies(${lib})",
        "add_executable(gazpacho-test-solo main.c)",
        "target_link_libraries(gazpacho-test-solo PRIVATE gazpacho_program_test_solo)",
        "target_compile_options(gazpacho-test-solo PRIVATE ${GZ_NEW_CODE_WARNINGS})",
        "gz_solo_copies(gazpacho-test-solo)",
        "$<TARGET_FILE:gazpacho-test-solo>)",
        "add_test(NAME program_solo_factory_stays_regtest COMMAND ${GZP_PY} ${GZP_T}/solo_factory_regtest.py $<TARGET_FILE:gazpacho-test-solo> ${CMAKE_CURRENT_BINARY_DIR}/solo_factory_stays --ending=stays --release-libs $<TARGET_FILE:gazpacho-test> --release $<TARGET_FILE:gazpacho>)",
        "add_test(NAME program_solo_factory_gone_regtest COMMAND ${GZP_PY} ${GZP_T}/solo_factory_regtest.py $<TARGET_FILE:gazpacho-test-solo> ${CMAKE_CURRENT_BINARY_DIR}/solo_factory_gone --ending=gone --release-libs $<TARGET_FILE:gazpacho-test> --release $<TARGET_FILE:gazpacho>)",
        "add_test(NAME program_solo_payments_stays_regtest COMMAND ${GZP_PY} ${GZP_T}/solo_payments_regtest.py $<TARGET_FILE:gazpacho-test-solo> ${CMAKE_CURRENT_BINARY_DIR}/solo_payments_stays --ending=stays)",
        "add_test(NAME program_solo_payments_gone_regtest COMMAND ${GZP_PY} ${GZP_T}/solo_payments_regtest.py $<TARGET_FILE:gazpacho-test-solo> ${CMAKE_CURRENT_BINARY_DIR}/solo_payments_gone --ending=gone)",
    ),
    'signer/CMakeLists.txt': (
        "add_library(gazpacho_signer_solo STATIC signer.c policy.c sweep.c hold.c channel.c chan_sign.c chan_balance.c chan_pay.c",
        "set_target_properties(gazpacho_signer_solo PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)",
        "target_include_directories(gazpacho_signer_solo PUBLIC ${GZ_SIGNER_DIR}/include",
        "target_link_libraries(gazpacho_signer_solo PUBLIC gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree_pick",
        "target_compile_options(gazpacho_signer_solo PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)",
        "gz_solo_copies(gazpacho_signer_solo)",
        "target_compile_definitions(${twin} PRIVATE GZ_SOLO_TEST_BUILD=1)",
        "gz_solo_copies(${twin})",
        "add_library(gazpacho_signer_vectors_solo STATIC signer.c policy.c sweep.c hold.c channel.c chan_sign.c chan_balance.c",
        "set_target_properties(gazpacho_signer_vectors_solo PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)",
        "target_include_directories(gazpacho_signer_vectors_solo PUBLIC ${GZ_SIGNER_DIR}/include",
        "target_compile_definitions(gazpacho_signer_vectors_solo PRIVATE GZ_SG_VECTORS GZ_SG_VECTORS_BUILD_TARGET)",
        "target_link_libraries(gazpacho_signer_vectors_solo PUBLIC gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx",
        "target_compile_options(gazpacho_signer_vectors_solo PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)",
        "gz_solo_copies(gazpacho_signer_vectors_solo)",
    ),
}
BUILD = re.compile(r"(?:^CMakeLists\.txt|^CMakePresets\.json|^(?:GNU)?[Mm]akefile|\.cmake|\.mk|\.sh|\.py|\.ya?ml|\.toml|\.in|^Dockerfile.*)$")
SELF = "tests/exit/check_solo_unreachable.py"
# the checks that name the copies and their marks to refuse them where they must not be
KNOWS = (SELF, "tests/isolation/check_solo_copies.py", "tests/isolation/check_solo_refused.py", "tests/program/release_build.py")
ANY_VERSION = re.compile(r"^[ \t]*#[ \t]*define[ \t]+GZ_TREE_BUILDER_VERSION_MAX[ \t]+(.*?)[ \t]*$", re.M)
CLOSED = re.compile(r"^2[uU]?$")
VERSION_FILE = "core/tree/include/gazpacho/tree.h"
NAMES_VERSION = re.compile(r"GZ_TREE_BUILDER_VERSION_MAX")
SETS_SWITCH = re.compile(r"^[ \t]*(?:#|%:|\?\?=)[ \t]*(define|undef)[ \t]+"
                         r"(GZ_TREE_BUILDER_VERSION_MAX|GZ_CT_SOLO|GZ_SG_SOLO_HOLD|GZ_SOLO_TEST_BUILD|GZ_SOLO_COPY_NOT_A_RELEASE)\b", re.M)
SETS_IN = {"GZ_TREE_BUILDER_VERSION_MAX": "core/tree/include/gazpacho/tree.h", "GZ_CT_SOLO": SWITCH_FILE,
           "GZ_SG_SOLO_HOLD": "signer/hold.c"}
HOLD = re.compile(r"GZ_SG_SOLO_HOLD")
HOLD_LINES = {"signer/CMakeLists.txt": ("target_compile_definitions(test_signer_hold_solo PRIVATE GZ_SG_SOLO_HOLD=1)",),
              "tools/solo-flag-refusal.cmake": (    # which refuses it in a flag
                  'set(GZ_SOLO_IN_FLAGS "GZ_SOLO_TEST_BUILD|GZ_SOLO_COPY_NOT_A_RELEASE|GZ_CT_SOLO|GZ_SG_SOLO_HOLD")',)}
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
    ("row 12", "core/node/chanterms.h", "#ifndef GZ_CT_SOLO #define GZ_CT_SOLO (GZ_TREE_BUILDER_VERSION_MAX >= 3u) "
     "#elif !defined(GZ_TEST_KINDS) #error \"the solo tree's switch outside the test builds' own copies\" #endif"),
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
UNTIL, PAYS, UNTIL_FILE = "--until-the-switch", "--until-payments", "program/CMakeLists.txt"
# every test that runs the real solo factory: its script, and its command whole (%s: where an option once stood). A script
# or a command not here may not run it (D-fix461b-2).
UNTIL_TESTS = tuple(
    [("solo_factory_regtest.py", "add_test(NAME program_solo_factory_{0}_regtest COMMAND ${{GZP_PY}} ${{GZP_T}}/solo_factory_regtest.py "
      "$<TARGET_FILE:gazpacho-test-solo> ${{CMAKE_CURRENT_BINARY_DIR}}/solo_factory_{0} --ending={0} --release-libs "
      "$<TARGET_FILE:gazpacho-test> --release $<TARGET_FILE:gazpacho>%s)".format(e)) for e in ("stays", "gone")] +
    [("solo_payments_regtest.py", "add_test(NAME program_solo_payments_{0}_regtest COMMAND ${{GZP_PY}} ${{GZP_T}}/solo_payments_regtest.py "
      "$<TARGET_FILE:gazpacho-test-solo> ${{CMAKE_CURRENT_BINARY_DIR}}/solo_payments_{0} --ending={0}%s)".format(e)) for e in ("stays", "gone")])
# what the test builds' own copies alone compile, each line once in its file between `#ifdef GZ_SOLO_TEST_BUILD` and its
# `#else` or `#endif`, blanks aside, and nowhere in the release view (SOLO-SWITCHES.md, the rows of step 7)
TEST_LINES = (
    ("row 12's constant", "core/tree/include/gazpacho/tree.h", "#define GZ_TREE_BUILDER_VERSION_MAX 3u"),
    ("row 3", "core/tree/propose.c", "gz_d2h_err_t gz_tree_solo_propose(const gz_tree_d2_host_in_t *in, gz_tree_proposal_t *p)"),
    ("row 4", "core/tree/checks.c", "if (d2 && p->has_leaf_form) { member_solo(in, p, t, v, &ro, n, own); return; }"),
    ("row 5", "core/tree/checks.c", "x.leaf_form = p->has_leaf_form ? p->leaf_form : GZ_TREE_LEAF_FORM_PAIR;"),
    ("row 10, the shape", "signer/round.c", "return gz_tree_solo_records(p) == GZ_CHK_OK ? SG_SHAPE_SOLO : SG_SHAPE_NONE;"),
    ("row 10, the rebuild", "signer/rebuild.c", "if (d2 && p->has_leaf_form) return sg_rebuild_solo(sg, &r->o, p, n);"),
    ("row 7", "core/node/signslot.c", "return sg_build_in_solo(c, o, p, prm, bi) == GZ_ZBW_OK;"),
    ("row 9", "core/node/signslot.c", "if (sg_solo(c->sg_tree)) leaf = sg_last(c->sg_tree, own);"),
    ("row 4, the node", "core/node/signslot.c",
     "if (mi.profile == GZ_TREE_PROFILE_D2 && !(p->has_leaf_form && p->leaf_form == GZ_TREE_LEAF_FORM_SOLO)) {"),
    ("row 3, the funding", "core/node/signslot.c", "if (gz_tree_params_solo(o, (uint32_t)n, &prm) != GZ_TREE_P_OK)"),
    ("row 3, the proposal", "core/node/signslot.c", "if (gz_tree_solo_propose(&di, p) != GZ_D2H_OK)"),
    ("row 44", "core/funding/setaside.c", "if (gz_tree_params_solo(t, n, &p) != GZ_TREE_P_OK) return 0;"),
    ("row 32", "program/api_lobby.c",
     "gzp_api_planning_feerate(a), 0, GZ_TREE_LEAF_FORM_SOLO, !row, lobby_reserve(a, o, &t));"),
    ("row 45", "program/factories.c", "a.form == GZ_TREE_FORM_SOLO ? GZ_TREE_LEAF_FORM_SOLO : GZ_TREE_LEAF_FORM_PAIR, 1,"),
)
SOLO_IF = re.compile(r"^[ \t]*#[ \t]*ifdef[ \t]+GZ_SOLO_TEST_BUILD[ \t]*$")
ANY_IF = re.compile(r"^[ \t]*(?:#|%:|\?\?=)[ \t]*(if\w*|else|elif\w*|endif)\b")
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


def release(text):
    """`text` as a compiler without GZ_SOLO_TEST_BUILD reads it, its line numbers kept; what only the test builds' copies
    compile; and 1 if a block of the macro has a form this check does not follow (an #elif of it, or no #endif)."""
    view, test, stack, odd = [], [], [], 0
    # a directive is read where the compiler reads one: not inside a comment (a block "opened" and "closed" by two
    # comments would leave its lines in every release and out of this view)
    for line, bare in zip(text.split("\n"), code(text).split("\n")):
        m = ANY_IF.match(bare)
        word = m.group(1) if m else ""
        mine = stack and stack[-1] in ("test", "rest")
        if SOLO_IF.match(bare):
            stack.append("test")
            view.append("")
            continue
        if word.startswith("if"):
            stack.append("other")
        elif word.startswith("elif") and mine:
            odd = 1
        elif word == "else" and mine:
            stack[-1] = "rest" if stack[-1] == "test" else "odd"
            view.append("")
            continue
        elif word == "endif" and stack:
            if stack.pop() != "other":
                view.append("")
                continue
        if "test" in stack or "odd" in stack:
            test.append(line)
            view.append("")
        else:
            view.append(line)
    return "\n".join(view), "\n".join(test), odd or bool(stack)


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
            if name in KNOWS:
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
    out, sources, uses, held, tested = [], {}, {}, {b[2]: [] for b in BODIES}, {}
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
                if how == "undef" or name != SETS_IN.get(what):
                    out.append("%s sets %s" % (name, what))
            tests = "tests" in name.split("/")
            if MACRO in text and not build:
                # the release view from here on; what the test builds' copies alone compile is kept for TEST_LINES
                asked = [" ".join(w.split()) for w in CONDITION.findall(joined(text)) if MACRO in w]
                named = len(re.findall(r"\b%s\b" % MACRO, code(text) if C_FILE.search(n) else joined(text)))
                text, tested[name], odd = release(text)
                if not tests and (odd or named != len(asked) or any(w != "ifdef " + MACRO for w in asked)):
                    out.append("%s names %s otherwise than as `#ifdef %s`, whole, with its #else or #endif" % (name, MACRO, MACRO))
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
            if not build or name in KNOWS:
                continue
            for line in text.split("\n"):
                line = line.strip()
                if line.startswith("#"):
                    continue
                if NAMES_VERSION.search(line):
                    out.append("%s names GZ_TREE_BUILDER_VERSION_MAX" % name)
                if SWITCH.search(line) and line not in SWITCH_LINES.get(name, ()):
                    out.append("%s names the solo rebuild's switch, the test builds' copies or their macro: %s" % (name, line))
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
    return out, sources, tested


def test_findings(root, sources, tested):
    """Each line of TEST_LINES: compiled by the test builds' own copies, and by nothing else."""
    out = []
    for row, name, line in TEST_LINES:
        pattern = re.compile(r"\s+".join(re.escape(word) for word in line.split()))
        view = sources.get(name)
        if view is None:
            try:
                with open(os.path.join(root, *name.split("/")), encoding="utf-8", errors="replace") as f:
                    view = code(release(f.read())[0])
            except OSError:
                view = ""
        if len(pattern.findall(code(tested.get(name, "")))) != 1:
            out.append("%s: %s: the test builds' own line is not there once under %s: %s" % (name, row, MACRO, line))
        if pattern.search(view):
            out.append("%s: %s: a line of the test builds' copies stands where every build compiles it: %s" % (name, row, line))
    return out


TYPE = re.compile(r"\b(?:typedef|(?:struct|union|enum)\s*\w*\s*\{)")


def type_findings(root):
    """The macro and its mark in the headers and sources outside the tests: each line of GUARDS once in its file, inside the
    macro's block; the mark asked by that line alone; and no type that depends on the macro in a public header."""
    out, marked = [], {}
    for d, sub, names in os.walk(root):
        rel = os.path.relpath(d, root).replace(os.sep, "/")
        sub[:] = [s for s in sub if s not in SKIP and not os.path.exists(os.path.join(d, s, "CMakeCache.txt"))]
        if "tests" in rel.split("/"):
            continue
        for n in sorted(names):
            name = n if rel == "." else rel + "/" + n
            if not C_FILE.search(n):
                continue
            with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                text = code(f.read())
            if MARK in text:
                marked[name] = len(re.findall(r"\b%s\b" % MARK, text))
            if MACRO not in text or not rel.endswith("include/gazpacho"):    # a folder's own header is compiled with it
                continue
            depth, block, clean = 0, [], re.sub(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', "", text)
            clean = re.sub(r'\bextern\s*\{', "", clean)      # extern "C" {, its string gone: no type; its closing brace below
            for i, line in enumerate(clean.split("\n"), 1):
                m = ANY_IF.match(line)
                if m:
                    word = m.group(1)
                    if SOLO_IF.match(line):
                        block.append(True)
                        if depth > 0:
                            out.append("%s:%d: %s inside a type of a header: a library compiled without it would read the "
                                       "type otherwise than the copies" % (name, i, MACRO))
                    elif word.startswith("if"):
                        block.append(False)
                    elif word == "endif" and block:
                        block.pop()
                    continue
                if any(block) and TYPE.search(line):
                    out.append("%s:%d: a type under %s in a header: the macro adds functions and constants alone" % (name, i, MACRO))
                depth = max(0, depth + line.count("{") - line.count("}"))
    for name, line in GUARDS:
        try:
            with open(os.path.join(root, *name.split("/")), encoding="utf-8", errors="replace") as f:
                test = code(release(f.read())[1])
        except OSError:
            test = ""
        if " ".join(test.split()).count(line) != 1:
            out.append("%s: the compile error for %s outside the copies is not there once, in its block: %s" % (name, MACRO, line))
    want = {name: 1 for name, line in GUARDS if MARK in line}
    if marked != want:
        out.append("%s is asked elsewhere than in the compile error: %s" % (MARK, marked))
    return out


def until_findings(root):
    """The switch as D-switch1-3 (b) has it: the tests of UNTIL_TESTS run by the solo test program with no option, every lock shut
    in the release view, every test line in the copies alone, the copies' names in the build files' known lines only."""
    try:
        with open(os.path.join(root, *UNTIL_FILE.split("/")), encoding="utf-8", errors="replace") as f:
            cmake = "\n".join(line.split("#")[0] for line in f)
    except OSError:
        cmake = ""
    for script in sorted({t[0] for t in UNTIL_TESTS}):
        got = [" ".join(c.split()) for c in re.findall(r"\badd_test\([^()]*%s[^()]*\)" % re.escape(script), cmake)]
        known = [command % "" for s, command in UNTIL_TESTS if s == script]
        if cmake.count(script) != len(known) or got != known:
            return ["%s: %s is not run by exactly %d tests, one an ending, with the commands this check knows: the solo test program, no other option"
                    % (UNTIL_FILE, script, len(known))]
    others = {word: cmake.count(word) for word in (UNTIL, PAYS)}
    for d, sub, names in os.walk(root):
        rel = os.path.relpath(d, root).replace(os.sep, "/")
        sub[:] = [s for s in sub if s not in SKIP and not os.path.exists(os.path.join(d, s, "CMakeCache.txt"))]
        for n in names:
            name = n if rel == "." else rel + "/" + n
            if BUILD.search(n) and name not in (SELF, UNTIL_FILE) and os.path.isfile(os.path.join(d, n)):
                with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                    for line in f:
                        for word in others:
                            others[word] += word in line.split("#")[0]
    if any(others.values()):
        return ["%s is named in a build file or a script: the option went with its lock, and no test passes at an old refusal"
                % " and ".join(w for w in others if others[w])]
    how, sources, tested = opened(root)
    out = ["the release view: " + h for h in how]
    return out + test_findings(root, sources, tested) + switch_findings(root) + type_findings(root)


def self_test():
    """until_findings over copies of the real files: as they stand, nothing; the release view opened by each route of
    D-switch1-3, a test line taken away, the macro or a copy given to what people install, the old option back: a finding."""
    def tests(*words):
        """The four commands with these words where an option once stood; one word for all when one is given."""
        words = words if len(words) > 1 else words * len(UNTIL_TESTS)
        return "".join(command % (" " + w if w else "") + "\n" for (_, command), w in zip(UNTIL_TESTS, words))

    now = tests("")
    left, old = tests(UNTIL), now.replace("gazpacho-test-solo", "gazpacho-test")
    stays, gone = (command % "" for _, command in UNTIL_TESTS[2:])      # the payment run's two
    another = {"tests/program/another_regtest.py": "ARGS = ['%s']\n" % UNTIL}
    noted = "# the option --until-the-switch went with the switch\n" + now
    repo = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    shut = {}
    for name in {VERSION_FILE} | {lock[1] for lock in LOCKS} | {b[1] for b in BODIES} | set(USES) | {t[1] for t in TEST_LINES} | {g[0] for g in GUARDS}:
        with open(os.path.join(repo, *name.split("/")), encoding="utf-8") as f:
            shut[name] = f.read()
    for name, lines in SWITCH_LINES.items():
        shut[name] = "\n".join(line for line in lines if line not in now.split("\n")) + "\n"
    shut["signer/CMakeLists.txt"] += HOLD_LINES["signer/CMakeLists.txt"][0] + "\n"
    define = "#define GZ_TREE_BUILDER_VERSION_MAX %s\n"

    def swap(name, old, new):
        assert shut[name].count(old) == 1, (name, old)
        return {name: shut[name].replace(old, new)}

    def version(new):
        return swap(VERSION_FILE, define % "2u", new)

    def find(row, table=LOCKS):
        name, line = [(l[1], l[2]) for l in table if l[0] == row][0]
        m = re.search(r"\s+".join(re.escape(w) for w in line.split()), shut[name])
        return name, m.group(0)

    def lock(row, old, new):
        name, line = find(row)
        assert old in line
        return swap(name, line, line.replace(old, new))

    def cut(row, how="#if !GZ_SOLO_BUILD"):
        name, line = find(row)
        return swap(name, line, "\n%s\n" % how + line + "\n#endif\n")

    def before(row, words):
        name, line = find(row)
        return swap(name, line, words + " " + line)

    def add(name, text):
        return {name: shut.get(name, "") + text}

    def untested(row):
        name, line = find(row, TEST_LINES)
        return swap(name, line, "")

    def everywhere(row):
        name, line = find(row, TEST_LINES)
        return add(name, "\n" + line + "\n")

    three = "target_compile_definitions(gazpacho_tree_solo PUBLIC GZ_TREE_BUILDER_VERSION_MAX=3u)\n"
    yields = "#ifndef GZ_TREE_BUILDER_VERSION_MAX\n" + define % "2u" + "#endif\n"
    second = dict(version(define % "2u" + "#ifdef GZ_SOLO_BUILD\n#include \"gazpacho/tree_solo.def\"\n#endif\n"),
                  **{"core/tree/include/gazpacho/tree_solo.def": "#undef GZ_TREE_BUILDER_VERSION_MAX\n" + define % "3u"})
    opens = [   # what opens the release view, or takes the switch from the test builds, or hands it on: a finding each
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
        ("(b) the node's switch in a program", add(UNTIL_FILE, "target_compile_definitions(p PRIVATE GZ_CT_SOLO=1)\n")),
        ("(b) the node's switch in a source", {"program/solo.c": "#define GZ_CT_SOLO 1\n"}),
        ("(b) the node's switch from outside with no compile error",
         swap("core/node/chanterms.h", "#elif !defined(GZ_TEST_KINDS)\n#error", "#elif 0\n#error")),
        ("(b) the test library in a program", add(UNTIL_FILE, "target_link_libraries(p PRIVATE gazpacho_node_test_solo)\n")),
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
        ("(c) a copy's line in every build, its directives inside comments",
         swap("signer/round.c", "        return gz_tree_solo_records(p) == GZ_CHK_OK ? SG_SHAPE_SOLO : SG_SHAPE_NONE;\n#endif\n",
              "        return gz_tree_solo_records(p) == GZ_CHK_OK ? SG_SHAPE_SOLO : SG_SHAPE_NONE;\n#endif\n"
              "/* a\n#ifdef GZ_SOLO_TEST_BUILD\n*/\n    if (p->has_leaf_form) return SG_SHAPE_SOLO;\n/*\n#endif\n*/\n")),
        ("(c) a second definition for the copies only", {"core/tree/solo.c":
         "#ifdef GZ_SOLO_TEST_BUILD\n#else\nint gz_tree_proposal_rule(int a)\n{ return 3; }\n#endif\n"}),
        ("(d) a file of prose included", {"program/solo.c": '#include "solo.txt"\n', "program/solo.txt": define % "3u"}),
        ("(d) a file of data included, in angle brackets", {"program/solo.c": "#  include <gazpacho/solo.json>\n"}),
        ("(d) an include by a macro's name", {"program/solo.c": "#include SOLO_FILE\n"}),
        ("(c) the node's switch asked in one more place", {"core/node/solo.c": "int solo(void) { return GZ_CT_SOLO || word; }\n"}),
        ("(c) the node's walk compiled in every build", {"core/node/exitslot.c":
         shut["core/node/exitslot.c"].replace("#if GZ_CT_SOLO", "#if 1", 1)}),
        # the test builds' macro and copies, handed on
        ("the macro given to the library people install",
         add("core/tree/CMakeLists.txt", "target_compile_definitions(gazpacho_tree PUBLIC GZ_SOLO_TEST_BUILD=1)\n")),
        ("the macro given to every target", add("CMakeLists.txt", "add_compile_definitions(GZ_SOLO_TEST_BUILD=1)\n")),
        ("a preset's macro", {"CMakePresets.json": '{"CMAKE_C_FLAGS": "-DGZ_SOLO_TEST_BUILD"}\n'}),
        ("the release program marked for the copies", add(UNTIL_FILE, "gz_solo_copies(gazpacho)\n")),
        ("the release program marked by the property", add(UNTIL_FILE, "set_target_properties(gazpacho PROPERTIES GZ_SOLO_COPIES ON)\n")),
        ("the release program links a copy", add(UNTIL_FILE, "target_link_libraries(gazpacho PRIVATE gazpacho_tree_solo)\n")),
        ("the release program links the signer's copy", add(UNTIL_FILE, "target_link_libraries(gazpacho PRIVATE gazpacho_signer_solo)\n")),
        ("the release program's library is the solo one", add(UNTIL_FILE, "target_link_libraries(gazpacho PRIVATE gazpacho_program_test_solo)\n")),
        ("a known line of the copies gone", swap("core/tree/CMakeLists.txt",
         "target_compile_definitions(gazpacho_tree_solo PUBLIC GZ_SOLO_TEST_BUILD=1 GZ_SOLO_COPY_NOT_A_RELEASE=1)\n", "")),
        # the macro by itself (rev472a M1), and a type that depends on it (L2)
        ("the mark given to the library people install",
         add("core/tree/CMakeLists.txt", "target_compile_definitions(gazpacho_tree PUBLIC GZ_SOLO_COPY_NOT_A_RELEASE=1)\n")),
        ("the mark defined in a source", {"program/solo.h": "#define GZ_SOLO_COPY_NOT_A_RELEASE 1\n"}),
        ("the mark asked elsewhere", {"program/solo.c": "#ifdef GZ_SOLO_COPY_NOT_A_RELEASE\nint solo;\n#endif\n"}),
        ("the compile error gone from the tree", swap(VERSION_FILE, "#ifndef GZ_SOLO_COPY_NOT_A_RELEASE\n", "#if 0\n")),
        ("the compile error gone from the node's header", swap("core/node/include/gazpacho/node_read.h",
         "#ifndef GZ_SOLO_COPY_NOT_A_RELEASE\n", "#if 0\n")),
        ("the compile error gone from the program's header", swap("program/factories.h",
         "#ifndef GZ_SOLO_COPY_NOT_A_RELEASE\n", "#if 0\n")),
        ("the tree's compile error a warning", swap(VERSION_FILE, "#error \"the solo", "#warning \"the solo")),
        ("the compile error gone from the release program", swap("program/main.c", "#ifndef GZP_TEST_BUILD\n#error",
         "#ifndef GZP_TEST_BUILD\n#warning")),
        ("the flags not refused at the top", swap("CMakeLists.txt", "gz_solo_refuse_flags()\n", "")),
        ("the targets not refused at the end", swap("CMakeLists.txt", "gz_solo_refuse_targets()\n", "")),
        ("the macro taken from the names refused in flags", {"tools/solo-flag-refusal.cmake":
         shut["tools/solo-flag-refusal.cmake"].replace("GZ_SOLO_TEST_BUILD|", "")}),
        ("the macro inside a struct of a header", {"core/tree/include/gazpacho/solo.h":
         "typedef struct {\n    int a;\n#ifdef GZ_SOLO_TEST_BUILD\n    int b;\n#endif\n} solo_t;\n"}),
        ("a type under the macro in a header", {"core/tree/include/gazpacho/solo.h":
         "#ifdef GZ_SOLO_TEST_BUILD\ntypedef struct { int b; } solo_t;\n#endif\n"}),
        ("a struct under the macro's other branch in a header", {"core/funding/include/gazpacho/solo.h":
         "#ifdef GZ_SOLO_TEST_BUILD\nstruct solo { int b; };\n#else\nstruct solo { int a; };\n#endif\n"}),
        ("the macro defined in a source", {"program/solo.h": "#define GZ_SOLO_TEST_BUILD 1\n"}),
        ("the macro defined in the locked header", add(VERSION_FILE, "#define GZ_SOLO_TEST_BUILD\n")),
        ("the macro undefined to ask it the other way", {"program/solo.h": "#undef GZ_SOLO_TEST_BUILD\n"}),
        ("the macro asked with a word beside it",
         {"program/solo.c": "#if defined(GZ_SOLO_TEST_BUILD) || defined(GZP_TEST_BUILD)\nint solo;\n#endif\n"}),
        ("the macro asked the other way round", {"program/solo.c": "#ifndef GZ_SOLO_TEST_BUILD\nint solo;\n#endif\n"}),
        ("the macro asked in an #elif of its own block", swap("core/funding/setaside.c", "#ifdef GZ_SOLO_TEST_BUILD\n/* The mark",
         "#ifdef GZ_SOLO_TEST_BUILD\n#elif 1\n/* The mark")),
        ("the macro named in code", {"program/solo.c": "int solo(void) { return GZ_SOLO_TEST_BUILD; }\n"}),
        ("a lock asked of the copies only", cut("row 6", "#ifdef GZ_SOLO_TEST_BUILD")),
        ("a lock taken from the copies' other branch", cut("row 4", "#ifdef GZ_SOLO_TEST_BUILD\n#else\n#else")),
    ]
    opens += [("(b) %s compiled out of one variant" % row, cut(row)) for row, _, _ in LOCKS]
    opens += [("%s: the copies' line gone" % row, untested(row)) for row, _, _ in TEST_LINES]
    opens += [("%s: the copies' line in every build" % row, everywhere(row)) for row, _, _ in TEST_LINES if row != "row 12's constant"]
    moved = {"CMakeLists.txt": shut["CMakeLists.txt"] + "set(SOLO_ARGS --until-the-switch)\n"}
    cases = [("as it stands", {}, now, 0), ("the old option back", {}, left, 1), ("the test program of the leaf pair", {}, old, 1),
             ("the test gone", {}, "", 1), ("the option in a variable", moved, tests("${SOLO_ARGS}"), 1),
             ("the option back in the outcome test alone", {}, tests(UNTIL, UNTIL, "", ""), 1),
             ("the option back in the payment run alone", {}, tests("", "", UNTIL, UNTIL), 1),
             ("the option back in one ending", {}, tests("", "", "", UNTIL), 1),
             ("the payment run given the word of the second lock", {}, tests("", "", PAYS, PAYS), 1),
             ("the outcome test given it", {}, tests(PAYS, PAYS, "", ""), 1),
             ("the payment run by the leaf pair's test program", {}, now.replace(gone, gone.replace("test-solo", "test")), 1),
             ("one more word in the payment run's command", {}, now.replace(gone, gone.replace("--ending=gone", "--ending=gone --x")), 1),
             ("the payment run's ending changed", {}, now.replace(gone, gone.replace("--ending=gone", "--ending=stays")), 1),
             ("one ending of the payment run not run", {}, now.replace(gone + "\n", ""), 1),
             ("one ending of it run twice and the other not", {}, now.replace(gone, stays), 1),
             ("a third test of the payment run", {}, now + stays.replace("NAME program", "NAME x") + "\n", 1),
             ("another script names the option", another, now, 1),
             ("another script names the word of the second lock", {"tests/program/another_regtest.py": "ARGS = ['%s']\n" % PAYS}, now, 1),
             ("the payment run's own script names the option", {"tests/program/solo_payments_regtest.py": "ARGS = ['%s']\n" % UNTIL}, now, 1),
             ("the payment run's own script names the word of the second lock",
              {"tests/program/solo_payments_regtest.py": "ARGS = ['%s']\n" % PAYS}, now, 1),
             ("another build file's test with it", {"tests/CMakeLists.txt": "add_test(NAME x COMMAND y %s)\n" % PAYS}, now, 1),
             ("one more test there with it", {}, now + "add_test(NAME x COMMAND y %s)\n" % PAYS, 1),
             ("a comment in another build file names it", {"tests/CMakeLists.txt": "# %s\n" % PAYS}, now, 0),
             ("one of the two endings' tests gone", {}, now.split("\n")[0] + "\n", 1),
             ("the option in a variable of another file, unused", moved, now, 1),
             ("a comment names the option", {}, noted, 0),
             ("a comment names the version", add("core/tree/CMakeLists.txt", "# GZ_TREE_BUILDER_VERSION_MAX is 2\n"), now, 0),
             ("a comment names the macro", add("core/tree/CMakeLists.txt", "# GZ_SOLO_TEST_BUILD is the copies'\n"), now, 0),
             ("a source's comment names the macro", {"program/solo.c": "/* GZ_SOLO_TEST_BUILD */\nint solo;\n"}, now, 0),
             ("a locked function called in a condition",
              {"core/tree/user.c": "int f(int p) { if (gz_tree_proposal_rule(g(p))) { return 1; } return 0; }\n"}, now, 0),
             ("a macro of another name, and a file included",
              {"core/tree/user.c": '#include "gazpacho/tree.h"\n#define other 1\n'}, now, 0),
             ("a macro in a test", {"tests/tree/t.c": "#define fail(v) (void)(v)\n"}, now, 0),
             ("a test that asks the macro its own way",
              {"tests/tree/t.c": "#if defined(GZ_SOLO_TEST_BUILD) && !defined(OTHER)\nint solo;\n#endif\n"}, now, 0),
             ("a lock in the release branch of a block of the copies", cut("row 6", "#ifdef GZ_SOLO_TEST_BUILD\n#else"), now, 0),
             ("a function and a constant under the macro in a header", {"core/tree/include/gazpacho/solo.h":
              "#ifdef __cplusplus\nextern \"C\" {\n#endif\ntypedef struct { int a; } solo_t;\n#ifdef GZ_SOLO_TEST_BUILD\n"
              "int solo(const struct other *o);\n#define SOLO 1\n#endif\n#ifdef __cplusplus\n}\n#endif\n"}, now, 0),
             ("a field under the macro in a folder's own header, which one library alone compiles", {"program/solo.h":
              "typedef struct {\n    int a;\n#ifdef GZ_SOLO_TEST_BUILD\n    int b;\n#endif\n} solo_t;\n"}, now, 0),
             ("a locked function's comment changed", before("row 6", "/* a word */"), now, 0)]
    cases += [(name, change, now, 1) for name, change in opens]
    bad = 0
    for name, change, test, want in cases:
        with tempfile.TemporaryDirectory() as d:
            files = dict(shut, **change)
            files[UNTIL_FILE] = files[UNTIL_FILE] + test
            for path, text in files.items():
                os.makedirs(os.path.dirname(os.path.join(d, path)), exist_ok=True)
                with open(os.path.join(d, path), "w", encoding="utf-8") as f:
                    f.write(text)
            got = until_findings(d)
        if (len(got) > 0) != (want > 0):
            bad += 1
            print("self-test: %s: %d findings, where %s: %s" % (name, len(got), "some are due" if want else "none is", got))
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
