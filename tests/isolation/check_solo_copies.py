#!/usr/bin/env python3
"""No target people install is compiled for, or linked with, the test builds' own copies of the libraries that hold the
solo tree's locks (docs/design-2026-12/SOLO-SWITCHES.md 7, step 7; D-switch1-3 (b)).

usage: check_solo_copies.py BUILD_DIR | --self-test

The copies (top-level CMakeLists.txt, "The solo tree's switch") are gazpacho_tree_solo, gazpacho_signer_solo,
gazpacho_signer_vectors_solo and gazpacho_funding_solo, the same sources as gazpacho_tree, gazpacho_signer and
gazpacho_funding compiled with GZ_SOLO_TEST_BUILD; over them the test builds' node and program of the solo tree,
gazpacho_node_test_solo and gazpacho_program_test_solo. tests/exit/check_solo_unreachable.py reads the build files' text;
this check reads what the build made of them, every target of BUILD_DIR (its flags.make and link.txt files, or its
build.ninja):

  1. the macro GZ_SOLO_TEST_BUILD is given to the compiler for the targets of MAY alone: the copies, the solo node and
     program, and the test programs over them (the solo test program, test_node_solo, and the tests' twins,
     test_NAME_solocopy, each beside its test_NAME);
  2. a link line that names a copy, the solo node or the solo program is of a target of MAY;
  3. no link line names a library and its copy together (one program with two definitions of every function of it, of
     which the linker takes whichever comes first);
  4. a link line of a target of MAY that is a program names each copy it needs and not the library people install: if it
     names libgazpacho_tree.a, libgazpacho_signer.a or libgazpacho_funding.a it fails.

The self-test gives it builds with each fault. What people install is named nowhere here: every target that is not of MAY
is held to 1 and 2, the release program among them.
"""
import os
import re
import sys
import tempfile

MACRO = "GZ_SOLO_TEST_BUILD"
COPIES = {"gazpacho_tree_solo": "gazpacho_tree", "gazpacho_signer_solo": "gazpacho_signer",
          "gazpacho_signer_vectors_solo": "gazpacho_signer_vectors", "gazpacho_funding_solo": "gazpacho_funding"}
OVER = ("gazpacho_node_test_solo", "gazpacho_program_test_solo")
MAY = re.compile(r"^(?:%s|gazpacho-test-solo|test_node_solo)$" % "|".join(list(COPIES) + list(OVER)))
# A twin: a test's own sources built once more over the copies (signer/CMakeLists.txt gz_signer_solo_twin;
# test_tree_checks_solocopy). The ending _solocopy is theirs alone: the name is a twin's only when it is a test's and that
# test is a target of the build too.
TWIN = re.compile(r"^(test_\w+)_solocopy$")
LIB = re.compile(r"(?:^|[\s/])lib([\w-]+)\.a(?=\s|$)")


def is_copy(name, names):
    """1 when the target `name` may have the macro and the copies, in a build whose targets are `names`."""
    twin = TWIN.match(name)
    return MAY.match(name) is not None or (twin is not None and twin.group(1) in names)


def targets(build):
    """{target: (its compiler definitions, the libraries its link line names)} of a build folder; None: not a build."""
    out, found = {}, False
    for d, sub, names in os.walk(build):
        sub[:] = [s for s in sub if s != "_deps"]
        if os.path.basename(d).endswith(".dir") and os.path.basename(os.path.dirname(d)) == "CMakeFiles":
            name = os.path.basename(d)[:-4]
            defines, libs = "", set()
            if "flags.make" in names:
                with open(os.path.join(d, "flags.make"), encoding="utf-8", errors="replace") as f:
                    defines = " ".join(line for line in f if "DEFINES" in line or "FLAGS" in line)
            if "link.txt" in names:
                with open(os.path.join(d, "link.txt"), encoding="utf-8", errors="replace") as f:
                    text = f.read()
                libs = set(LIB.findall(text.split(" -o ", 1)[1] if " -o " in text else ""))
            if "flags.make" in names or "link.txt" in names:
                out[name] = (defines, libs)
                found = True
            sub[:] = []
    ninja = os.path.join(build, "build.ninja")
    if os.path.exists(ninja):
        found = True
        with open(ninja, encoding="utf-8", errors="replace") as f:
            text = f.read()
        for block in re.split(r"\n(?=build )", text):
            m = re.match(r"build (\S+): (C_COMPILER|C_EXECUTABLE_LINKER|C_STATIC_LIBRARY_LINKER)__([\w.-]+?)_(?:unscanned_)?"
                         r"(?:Release|Debug|RelWithDebInfo|MinSizeRel|)\b([^\n]*)", block)
            if not m:
                continue
            name = m.group(3)
            defines, libs = out.get(name, ("", set()))
            if m.group(2) == "C_COMPILER":
                defines += " " + " ".join(re.findall(r"^\s*(?:DEFINES|FLAGS) = (.*)$", block, re.M))
            elif m.group(2) == "C_EXECUTABLE_LINKER":
                libs = libs | set(LIB.findall(m.group(4) + " " + " ".join(re.findall(r"^\s*LINK_LIBRARIES = (.*)$", block, re.M))))
            out[name] = (defines, libs)
    return out if found else None


def findings(build):
    got = targets(build)
    if not got:
        return ["%s: no target found (no flags.make, link.txt or build.ninja): not a build folder" % build]
    out, seen = [], 0
    for name, (defines, libs) in sorted(got.items()):
        may = is_copy(name, got)
        if re.search(r"-D\s*%s\b" % MACRO, defines):
            seen += 1
            if not may:
                out.append("%s is compiled with %s: only the test builds' copies and what stands on them may be" % (name, MACRO))
        named = sorted(x for x in libs if x in COPIES or x in OVER)
        if named and not may:
            out.append("%s links %s: a library of the test builds of the solo tree" % (name, ", ".join(named)))
        for copy, lib in sorted(COPIES.items()):
            if copy in libs and lib in libs:
                out.append("%s links %s and its copy %s together" % (name, lib, copy))
        if may and libs:
            for lib in ("gazpacho_tree", "gazpacho_signer", "gazpacho_funding"):
                if lib in libs:
                    out.append("%s, a program of the test builds of the solo tree, links %s and not its copy" % (name, lib))
    for need in ("gazpacho-test-solo", "gazpacho_tree_solo", "gazpacho_signer_solo", "gazpacho_funding_solo"):
        if need not in got:
            out.append("%s: no such target in this build" % need)
    if "gazpacho" not in got:
        out.append("gazpacho: the release program is no target of this build")
    for prog in ("gazpacho", "gz-journal", "gz-net", "gazpacho-test"):    # a link line not read is no link line checked
        if prog in got and not got[prog][1]:
            out.append("%s: the program's link line was not found" % prog)
    if "gazpacho-test-solo" in got:
        for copy in ("gazpacho_funding_solo", "gazpacho_signer_solo", "gazpacho_tree_solo"):
            if copy not in got["gazpacho-test-solo"][1]:
                out.append("gazpacho-test-solo does not link %s: its link line was not read, or it is not the test "
                           "builds' program of the solo tree" % copy)
    if not seen:
        out.append("no target is compiled with %s: the flags were not read" % MACRO)
    return out


def self_test():
    good = {
        "gazpacho_tree": ("C_DEFINES = \n", None), "gazpacho_tree_solo": ("C_DEFINES = -DGZ_SOLO_TEST_BUILD=1\n", None),
        "gazpacho_signer": ("C_DEFINES = \n", None), "gazpacho_signer_solo": ("C_DEFINES = -DGZ_SOLO_TEST_BUILD=1\n", None),
        "gazpacho_funding_solo": ("C_DEFINES = -DGZ_SOLO_TEST_BUILD=1\n", None),
        "gazpacho": ("C_DEFINES = \n", "cc main.c.o -o gazpacho libgazpacho_program.a ../core/tree/libgazpacho_tree.a "
                                       "../signer/libgazpacho_signer.a ../core/funding/libgazpacho_funding.a\n"),
        "gazpacho-test-solo": ("C_DEFINES = -DGZP_TEST_BUILD=1 -DGZ_SOLO_TEST_BUILD=1\n",
                               "cc main.c.o -o gazpacho-test-solo libgazpacho_program_test_solo.a "
                               "../core/node/libgazpacho_node_test_solo.a ../core/tree/libgazpacho_tree_solo.a "
                               "../signer/libgazpacho_signer_solo.a ../core/funding/libgazpacho_funding_solo.a\n"),
        "test_signer": ("C_DEFINES = \n", "cc t.c.o -o test_signer libgazpacho_signer.a ../core/tree/libgazpacho_tree.a\n"),
        "test_signer_solocopy": ("C_DEFINES = -DGZ_SOLO_TEST_BUILD=1\n",
                                 "cc t.c.o -o test_signer_solocopy libgazpacho_signer_solo.a ../core/tree/libgazpacho_tree_solo.a\n"),
    }
    release = good["gazpacho"]
    solo = good["gazpacho-test-solo"]

    def with_(name, defines=None, link=None):
        d, l = good.get(name, ("C_DEFINES = \n", None))
        return dict(good, **{name: (defines if defines is not None else d, link if link is not None else l)})

    cases = [
        ("as built", good, 0),
        ("the release program's link line not read", with_("gazpacho", link=""), 1),
        ("the solo program without the signer's copy", with_("gazpacho-test-solo", link=solo[1].replace(
            "../signer/libgazpacho_signer_solo.a ", "")), 1),
        ("the release program compiled with the macro", with_("gazpacho", "C_DEFINES = -DGZ_SOLO_TEST_BUILD=1\n"), 1),
        ("the macro among its flags", with_("gazpacho", "C_FLAGS = -O2 -D GZ_SOLO_TEST_BUILD\n"), 1),
        ("the library people install compiled with the macro", with_("gazpacho_tree", "C_DEFINES = -DGZ_SOLO_TEST_BUILD=1\n"), 1),
        ("the release program links the tree's copy",
         with_("gazpacho", link=release[1].replace("libgazpacho_tree.a", "libgazpacho_tree_solo.a")), 1),
        ("the release program links the signer's copy",
         with_("gazpacho", link=release[1].replace("libgazpacho_signer.a", "libgazpacho_signer_solo.a")), 1),
        ("the release program links the funding copy",
         with_("gazpacho", link=release[1].replace("libgazpacho_funding.a", "libgazpacho_funding_solo.a")), 1),
        ("the release program links the solo node",
         with_("gazpacho", link=release[1].replace("\n", " ../core/node/libgazpacho_node_test_solo.a\n")), 1),
        ("the release program links both", with_("gazpacho", link=release[1].replace("\n", " libgazpacho_tree_solo.a\n")), 1),
        ("another program links a copy", with_("gazpacho-tower", link="cc t.o -o gazpacho-tower /x/libgazpacho_signer_solo.a\n"), 1),
        ("the solo program links the library people install",
         with_("gazpacho-test-solo", link=solo[1].replace("libgazpacho_signer_solo.a", "libgazpacho_signer.a")), 1),
        ("the solo program links a library and its copy",
         with_("gazpacho-test-solo", link=solo[1].replace("\n", " ../core/tree/libgazpacho_tree.a\n")), 1),
        ("a test of the leaf pair named like a copy's", with_("test_tree_checks", link="cc t.o -o test_tree_checks libgazpacho_tree.a\n"), 0),
        ("a program that only takes a twin's ending", with_("gazpacho-tower_solocopy",
         link="cc t.o -o gazpacho-tower_solocopy /x/libgazpacho_signer_solo.a\n"), 1),
        ("a twin of no test", with_("test_tower_solocopy", "C_DEFINES = -DGZ_SOLO_TEST_BUILD=1\n"), 1),
        ("no release program", {k: v for k, v in good.items() if k != "gazpacho"}, 1),
        ("no solo program", {k: v for k, v in good.items() if k != "gazpacho-test-solo"}, 1),
        ("nothing compiled with the macro", {k: (v[0].replace("-DGZ_SOLO_TEST_BUILD=1", ""), v[1]) for k, v in good.items()}, 1),
    ]
    bad = 0
    for name, build, want in cases:
        with tempfile.TemporaryDirectory() as d:
            for target, (defines, link) in build.items():
                t = os.path.join(d, "x", "CMakeFiles", target + ".dir")
                os.makedirs(t)
                with open(os.path.join(t, "flags.make"), "w", encoding="utf-8") as f:
                    f.write(defines)
                if link:
                    with open(os.path.join(t, "link.txt"), "w", encoding="utf-8") as f:
                        f.write(link)
            got = findings(d)
        if (len(got) > 0) != (want > 0):
            bad += 1
            print("self-test: %s: %d findings, where %s: %s" % (name, len(got), "some are due" if want else "none is", got))
    with tempfile.TemporaryDirectory() as d:
        if not findings(d):
            bad += 1
            print("self-test: an empty folder passes")
    print("check_solo_copies --self-test: %s" % ("FAIL" if bad else "PASS (%d cases)" % (len(cases) + 1)))
    return 1 if bad else 0


def main():
    if sys.argv[1:] == ["--self-test"]:
        return self_test()
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    bad = findings(sys.argv[1])
    for b in bad:
        print(b)
    print("check_solo_copies: %s" % ("FAIL" if bad else "PASS"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
