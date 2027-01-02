#!/usr/bin/env python3
"""No target people install is compiled for, or linked with, the test builds' own copies of the libraries that hold the
solo tree's locks (docs/design-2026-12/SOLO-SWITCHES.md 7, step 7; D-switch1-3 (b)).

usage: check_solo_copies.py BUILD_DIR | --self-test

The copies (top-level CMakeLists.txt, "The solo tree's switch") are gazpacho_tree_solo, gazpacho_signer_solo,
gazpacho_signer_vectors_solo and gazpacho_funding_solo, the same sources as gazpacho_tree, gazpacho_signer and
gazpacho_funding compiled with GZ_SOLO_TEST_BUILD; over them the test builds' node and program of the solo tree,
gazpacho_node_test_solo and gazpacho_program_test_solo. tests/exit/check_solo_unreachable.py reads the build files' text;
this check reads what the build made of them, every target of BUILD_DIR (its flags.make and link.txt files, or its
build.ninja; the command of each source in compile_commands.json, where an option given to one source alone stands too;
the archives and programs themselves, where they are built; what an install would do):

  1. the macro GZ_SOLO_TEST_BUILD is given to the compiler for the targets of MAY alone: the copies, the solo node and
     program, and the test programs over them (the solo test program, test_node_solo, and the tests' twins,
     test_NAME_solocopy, each beside its test_NAME);
  2. a link line that names a copy, the solo node or the solo program is of a target of MAY;
  3. no link line names a library and its copy together (one program with two definitions of every function of it, of
     which the linker takes whichever comes first);
  4. a link line of a target of MAY that is a program names each copy it needs and not the library people install: if it
     names libgazpacho_tree.a, libgazpacho_signer.a or libgazpacho_funding.a it fails.

  5. no archive or program but those of MAY holds a name only the copies have (HELD): a copy's archive under another name,
     or one source compiled as the copies', shows there whatever the build files call it;
  6. nothing is installed: the project has no install() rule, and until one is wanted none may come, whatever it names. A
     whole folder, or code, could carry a target of MAY under no name of its own. The generated cmake_install.cmake files
     hold no rule, and the project's own build files no install() (the third-party sources aside).

The self-test gives it builds with each fault. What people install is named nowhere here: every target that is not of MAY
is held to 1 and 2, the release program among them.
"""
import json
import os
import re
import shlex
import sys
import tempfile

MACRO = "GZ_SOLO_TEST_BUILD"
GIVEN = re.compile(r"(?:\b|-D)(?:GZ_SOLO_TEST_BUILD|GZ_SOLO_COPY_NOT_A_RELEASE)\b")    # the macro or the copies' mark, in any form
# the functions only the copies and the solo node compile (tests/program/release_build.py SOLO_NAMES: the same list)
HELD = (b"gz_tree_solo_copy", b"gz_sg_solo_copy", b"gz_fund_solo_copy", b"gz_tree_solo_propose", b"gz_tree_solo_place_end",
        b"sg_rebuild_solo", b"sg_solo_shape", b"gz_node_factory_form")
COPIES = {"gazpacho_tree_solo": "gazpacho_tree", "gazpacho_signer_solo": "gazpacho_signer",
          "gazpacho_signer_vectors_solo": "gazpacho_signer_vectors", "gazpacho_funding_solo": "gazpacho_funding"}
OVER = ("gazpacho_node_test_solo", "gazpacho_program_test_solo")
MAY = re.compile(r"^(?:%s|gazpacho-test-solo|test_node_solo)$" % "|".join(list(COPIES) + list(OVER)))
# A twin: a test's own sources built once more over the copies (signer/CMakeLists.txt gz_signer_solo_twin;
# test_tree_checks_solocopy). The ending _solocopy is theirs alone: the name is a twin's only when it is a test's and that
# test is a target of the build too.
TWIN = re.compile(r"^(test_\w+)_solocopy$")
NO_INSTALL = "none is allowed until one is wanted, and then this check has to say what it may carry"
LIB = re.compile(r"(?:^|[\s/,=:])lib([\w-]+)\.a(?=[\s,\"']|$)")     # also as a word of -Wl,...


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
                    defines = f.read()      # every line: a source's own options stand in comments there
            if "link.txt" in names:
                with open(os.path.join(d, "link.txt"), encoding="utf-8", errors="replace") as f:
                    text = f.read()
                # the whole line but what it makes: an option before the objects can name an archive too
                libs = set(LIB.findall(re.sub(r" -o \S+", " ", text) if " -o " in text else ""))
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
                libs = libs | set(LIB.findall(m.group(4) + " " + " ".join(re.findall(r"^\s*(?:LINK_LIBRARIES|LINK_FLAGS|FLAGS) = (.*)$", block, re.M))))
            out[name] = (defines, libs)
    path = os.path.join(build, "compile_commands.json")
    if found and os.path.exists(path):
        with open(path, encoding="utf-8") as f:
            for e in json.load(f):
                words = shlex.split(e["command"])
                m = re.search(r"CMakeFiles/([^/]+)\.dir/", words[words.index("-o") + 1]) if "-o" in words else None
                if m and GIVEN.search(e["command"]):
                    defines, libs = out.get(m.group(1), ("", set()))
                    out[m.group(1)] = (defines + "\n-D%s (%s)" % (MACRO, e["file"]), libs)
    return out if found else None


def install_calls(build):
    """Every install() in the build files of the project the folder `build` is of."""
    try:
        with open(os.path.join(build, "CMakeCache.txt"), encoding="utf-8", errors="replace") as f:
            home = re.search(r"^CMAKE_HOME_DIRECTORY:INTERNAL=(.+)$", f.read(), re.M)
    except OSError:
        home = None
    if not home:
        return ["no CMakeCache.txt that names the project's folder: its install rules were not read"]
    out = []
    for d, sub, files in os.walk(home.group(1)):
        sub[:] = [s for s in sub if s not in (".git", "node_modules", "_deps") and not os.path.exists(os.path.join(d, s, "CMakeCache.txt"))]
        for n in sorted(files):
            if n != "CMakeLists.txt" and not n.endswith(".cmake"):
                continue
            path = os.path.join(d, n)
            with open(path, encoding="utf-8", errors="replace") as f:
                if any(re.match(r"\s*install\s*(?:\(|$)", line.split("#")[0], re.I) for line in f):
                    out.append("%s has an install(): %s" % (os.path.relpath(path, home.group(1)), NO_INSTALL))
    return out


def made(build, names):
    """What the build's own files say: archives and programs that hold a name of the copies, and any install."""
    out = install_calls(build)
    for d, sub, files in os.walk(build):
        sub[:] = [s for s in sub if s not in ("_deps", "CMakeFiles")]
        for n in sorted(files):
            path = os.path.join(d, n)
            if n == "cmake_install.cmake":
                with open(path, encoding="utf-8", errors="replace") as f:
                    # CMake puts each rule, of files or of code, under a question of its component, and copies with file()
                    if re.search(r"\bCMAKE_INSTALL_COMPONENT\s+STREQUAL\b|\bfile\s*\(\s*(?:INSTALL|COPY)", f.read()):
                        out.append("%s holds an install rule: %s" % (os.path.relpath(path, build), NO_INSTALL))
                continue
            if os.path.islink(path) or not (n.endswith(".a") or os.access(path, os.X_OK)):
                continue
            if is_copy(re.sub(r"^lib(.*)\.a$", r"\1", n), names):
                continue
            with open(path, "rb") as f:
                head = f.read(8)
                if head[:4] != b"\x7fELF" and head != b"!<arch>\n":
                    continue
                data = head + f.read()
            held = [h.decode() for h in HELD if h in data]
            if held:
                out.append("%s holds %s: only the test builds' copies do" % (os.path.relpath(path, build), ", ".join(held)))
    return out


def findings(build):
    got = targets(build)
    if not got:
        return ["%s: no target found (no flags.make, link.txt or build.ninja): not a build folder" % build]
    out, seen = [], 0
    for name, (defines, libs) in sorted(got.items()):
        may = is_copy(name, got)
        if GIVEN.search(defines):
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
    if not os.path.exists(os.path.join(build, "compile_commands.json")):
        out.append("no compile_commands.json: an option given to one source alone was not read")
    out += made(build, got)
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
        # the two lines CMake writes for an option of one source (review B of #472, M2)
        ("the macro given to one source of the tree", with_("gazpacho_tree",
         "C_DEFINES = \n\n# Custom defines: core/tree/CMakeFiles/gazpacho_tree.dir/checks.c.o_DEFINES = GZ_SOLO_TEST_BUILD=1\n"), 1),
        ("an option of one source of the signer", with_("gazpacho_signer",
         "C_DEFINES = \n\n# Custom options: signer/CMakeFiles/gazpacho_signer.dir/round.c.o_OPTIONS = -DGZ_SOLO_TEST_BUILD=1\n"), 1),
        ("the copies' mark given to a library people install", with_("gazpacho_tree", "C_DEFINES = -DGZ_SOLO_COPY_NOT_A_RELEASE=1\n"), 1),
        ("the library people install compiled with the macro", with_("gazpacho_tree", "C_DEFINES = -DGZ_SOLO_TEST_BUILD=1\n"), 1),
        ("the release program links the tree's copy",
         with_("gazpacho", link=release[1].replace("libgazpacho_tree.a", "libgazpacho_tree_solo.a")), 1),
        ("the release program links the signer's copy",
         with_("gazpacho", link=release[1].replace("libgazpacho_signer.a", "libgazpacho_signer_solo.a")), 1),
        ("the release program links the funding copy",
         with_("gazpacho", link=release[1].replace("libgazpacho_funding.a", "libgazpacho_funding_solo.a")), 1),
        ("the release program links the solo node",
         with_("gazpacho", link=release[1].replace("\n", " ../core/node/libgazpacho_node_test_solo.a\n")), 1),
        ("a copy among the link's options, before the objects", with_("gazpacho", link=release[1].replace(
            "cc ", "cc -Wl,--whole-archive core/tree/libgazpacho_tree_solo.a -Wl,--no-whole-archive ", 1)), 1),
        ("the same as a word of one option", with_("gazpacho", link=release[1].replace(
            "cc ", "cc -Wl,--whole-archive,core/tree/libgazpacho_tree_solo.a,--no-whole-archive ", 1)), 1),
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
    # what only the build's own files show: {path: bytes}, added to the build as it is
    files = [
        ("a source of the signer compiled with the macro, by its command alone", {"compile_commands.json": json.dumps(
            [{"directory": "/b", "file": "/s/signer/round.c", "command":
              "cc -D GZ_SOLO_TEST_BUILD=1 -o signer/CMakeFiles/gazpacho_signer.dir/round.c.o -c /s/signer/round.c"}]).encode()}, 1),
        ("no compile_commands.json", {"compile_commands.json": None}, 1),
        ("the signer's copy under another name", {"signer/libother.a": b"!<arch>\n....gz_sg_solo_copy\0"}, 1),
        ("the signer's shape in the release signer", {"signer/libgazpacho_signer.a": b"!<arch>\n....sg_solo_shape\0"}, 1),
        ("the copy's function in the release program", {"program/gazpacho": b"\x7fELF....gz_tree_solo_copy\0"}, 1),
        ("the same in the solo program and in a copy", {"program/gazpacho-test-solo": b"\x7fELF....gz_tree_solo_copy\0",
                                                        "core/libgazpacho_tree_solo.a": b"!<arch>\n....gz_tree_solo_copy\0"}, 0),
        ("an install of a twin", {"cmake_install.cmake": b'file(INSTALL DESTINATION "/usr/local/bin" TYPE EXECUTABLE FILES '
                                                         b'"/b/signer/test_signer_solocopy")\n'}, 1),
        ("an install of a copy's archive", {"cmake_install.cmake": b'file(INSTALL FILES "/b/libgazpacho_tree_solo.a")\n'}, 1),
        ("an install of the release program", {"cmake_install.cmake": b'file(INSTALL FILES "/b/program/gazpacho")\n'}, 1),
        ("an install of a whole folder", {"cmake_install.cmake":
         b'if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)\n  file(INSTALL DESTINATION '
         b'"/usr/local/bin" TYPE DIRECTORY FILES "/b/program/")\nendif()\n'}, 1),
        ("an install by code", {"cmake_install.cmake": b'if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT '
                                                       b'CMAKE_INSTALL_COMPONENT)\n  execute_process(COMMAND x)\nendif()\n'}, 1),
        ("what CMake writes with no rule", {"cmake_install.cmake":
         b'if(NOT CMAKE_INSTALL_COMPONENT)\n  set(CMAKE_INSTALL_COMPONENT)\nendif()\ninclude("/b/core/cmake_install.cmake")\n'}, 0),
        ("an install() in a build file", {"src/CMakeLists.txt": b"INSTALL (CODE \"file(COPY a b)\" ALL_COMPONENTS)\n"}, 1),
        ("an install() on two lines", {"src/core/x.cmake": b"install\n  (TARGETS t)\n"}, 1),
        ("a comment that names it", {"src/CMakeLists.txt": b"# install(TARGETS t) is not wanted: what people install\n"}, 0),
        ("no CMakeCache.txt", {"CMakeCache.txt": None}, 1),
    ]
    cases = [(name, build, {}, want) for name, build, want in cases] + [(name, good, more, want) for name, more, want in files]
    bad = 0
    for name, build, more, want in cases:
        with tempfile.TemporaryDirectory() as d:
            for target, (defines, link) in build.items():
                t = os.path.join(d, "x", "CMakeFiles", target + ".dir")
                os.makedirs(t)
                with open(os.path.join(t, "flags.make"), "w", encoding="utf-8") as f:
                    f.write(defines)
                if link:
                    with open(os.path.join(t, "link.txt"), "w", encoding="utf-8") as f:
                        f.write(link)
            base = {"compile_commands.json": b"[]", "src/CMakeLists.txt": b"add_library(l l.c)\n",
                    "CMakeCache.txt": ("CMAKE_HOME_DIRECTORY:INTERNAL=%s\n" % os.path.join(d, "src")).encode()}
            for path, data in dict(base, **more).items():
                if data is not None:
                    os.makedirs(os.path.dirname(os.path.join(d, path)), exist_ok=True)
                    with open(os.path.join(d, path), "wb") as f:
                        f.write(data)
                    os.chmod(os.path.join(d, path), 0o755)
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
