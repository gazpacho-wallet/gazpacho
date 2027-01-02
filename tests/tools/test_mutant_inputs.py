#!/usr/bin/env python3
"""Tests of tools/check-mutant-lists.py's build-inputs check (tool_inputs), on throwaway trees and builds.

  1. a tool that reads a target's link line from the build fails unless its deep-checks.py prep builds that
     target (a list holding it, or "full"); one that reads only a target's flags fails with prep None;
  2. the scratch-build tools' compiled sets, read from the real runners: tower compiles its library, the
     member's code, the listener, the store and its tests and not the signer's prebuilt archives; funding
     its three sources; tower-chan chan.c alone; exit every C file of core/exit;
  3. on a configured build (DependInfo.cmake and link.txt), a target compiles its own sources and those of
     every archive and object library its link line names;
  4. a target-rebuilding tool (here a stand-in "node" runner): a mutant whose C file no target it builds
     compiles fails; one compiled into an archive a target links passes; a target it names that the build
     lacks fails; without --build its files are not judged (the line says --build is needed);
  5. --build on a folder with no target folders fails;
  6. the exit configuration's targets must exist in the build;
  7. the real tree, with nothing built, has no input problem;
  8. a target a tool builds only where valgrind's headers are (test_signer_ctime): required where the
     build's CMakeCache.txt says they are, not checked where it says not, a problem where it lacks the entry;
     the tool or the CMakeLists.txt dropping that condition fails (HOST_TARGETS stale);
  9. every program a target-rebuilding tool runs is a target it builds: the api tool's targets are read from the
     build's tests labelled api, and its old hand-kept list is refused for test_api_positions alone;
 10. two tools added at once (the merge queue combines pull requests), in different shapes and known to the check
     by their loader alone (run_load, which a pull request adding a tool teaches), pass together; a target left
     out of one is refused, for that tool alone.
 11. a mutant whose name has a prefix of the tool's PROGRAM table is judged by that program's sources too, and
     no other mutant is.
Standard library only; nothing is built.
"""
import importlib.util
import os
import sys
import tempfile
import textwrap

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "check-mutant-lists.py")
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location("check_mutant_lists", TOOL)
cml = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cml)
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)


class DC:
    def __init__(self, tools):
        self.TOOLS = tools


def fake_build(build, src, targets):
    """targets: {name: (folder, [sources], [archive or object targets linked])}."""
    for name, (folder, sources, links) in targets.items():
        d = os.path.join(build, folder, "CMakeFiles", name + ".dir")
        deps = "".join('  "%s" "%s/%s.o" "gcc" "x.o.d"\n' % (os.path.join(src, s), d, os.path.basename(s))
                       for s in sources)
        write(os.path.join(d, "DependInfo.cmake"), "set(CMAKE_DEPENDS_DEPENDENCY_FILES\n%s  )\n" % deps)
        words = ["/usr/bin/cc", "-O2", "CMakeFiles/%s.dir/main.c.o" % name, "-o", name]
        for l in links:
            if l.endswith("_obj"):
                words.append("CMakeFiles/%s.dir/x.c.o" % l)
            else:
                words.append("../lib%s.a" % l)
        write(os.path.join(d, "link.txt"), " ".join(words) + "\n")


def main():
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "src")
        # 1. link line and flags read from the build, against the prep
        write(os.path.join(src, "tools", "mutate-fake.py"), textwrap.dedent('''\
            import os
            def link(b):
                return os.path.join(b, "CMakeFiles", "test_fake.dir", "link.txt")
            def flags(b):
                return os.path.join(b, "CMakeFiles", "gazpacho_fake.dir", "flags.make")
            '''))
        for prep, bad in ((["test_other"], True), (["test_fake"], False), ("full", False), (None, True),
                          ("configure", True)):
            out = cml.tool_inputs(src, DC({"fake": dict(script="tools/mutate-fake.py", list=None, prep=prep)}),
                                  [], [])
            link_bad = any(p[1] == "test_fake" for p in out)
            flags_bad = any(p[1] == "gazpacho_fake" for p in out)
            check(link_bad == bad, "a link line read with prep %r: %s" % (prep, "fails" if bad else "passes"))
            check(flags_bad == (prep is None), "the flags read with prep %r: %s" % (
                prep, "fails" if prep is None else "passes"))

        # 3. a configured build's record of sources and links
        build = os.path.join(tmp, "build")
        fake_build(build, src, {"test_n": ("tests/n", ["tests/n/test_n.c"], ["gazpacho_n", "test_o_obj"]),
                                "gazpacho_n": (".", ["core/n/a.c", "core/n/b.c"], []),
                                "test_o_obj": ("tests/n", ["tests/n/o.c"], []),
                                "gazpacho_other": (".", ["core/other/z.c"], [])})
        idx = cml.target_index(build)
        check(sorted(idx) == ["gazpacho_n", "gazpacho_other", "test_n", "test_o_obj"], "the build's targets are found")
        got = cml.target_compiles(src, idx, "test_n")
        check(got == {"tests/n/test_n.c", "core/n/a.c", "core/n/b.c", "tests/n/o.c"},
              "a target compiles its sources and its archives' and object libraries' (%s)" % sorted(got or []))
        check(cml.target_compiles(src, idx, "nope") is None, "an unknown target is None")

        # 4. a target-rebuilding tool: its mutants' C files against its targets
        write(os.path.join(src, "tests", "node", "mutants.txt"), "x\n")
        write(os.path.join(src, "core", "n", "a.c"), "int a = 1;\n")
        write(os.path.join(src, "tools", "mutate-node.py"), textwrap.dedent('''\
            TARGETS = ["test_n", "test_missing"]
            def load(path):
                return ([("m-in-lib", "core/n/a.c", "int a = 1;", "int a = 0;"),
                         ("m-header", "core/n/n.h", "x", "y"),
                         ("m-elsewhere", "core/other/z.c", "int z;", "int y;")], set())
            '''))
        dc = DC({"node": dict(script="tools/mutate-node.py", list="tests/node/mutants.txt", sep="\t", prep=None)})
        lines = []
        out = cml.tool_inputs(src, dc, [], lines, build)
        names = sorted(p[1] for p in out)
        check(names == ["m-elsewhere", "test_missing"], "build mode: the mutant compiled by no target of the tool and "
              "the target the build lacks fail; the archive's file and the header pass (%s)" % names)
        check(any("core/other/z.c is not compiled by mutate-node.py" in p[3] for p in out),
              "the problem names the file and the runner")
        lines = []
        out = cml.tool_inputs(src, dc, [], lines)
        check(out == [] and any("need --build" in l for l in lines), "without --build its files are not judged")

        # 11. a mutant judged by a program its name's prefix names (PROGRAM)
        node = os.path.join(src, "tools", "mutate-node.py")
        with open(node, encoding="utf-8") as f:
            plain = f.read()
        prog = plain.replace(', "test_missing"]', ']\nPROGRAM = {"pg-": ("program_z", "gz-prog", "z.py")}')
        prog = prog.replace('"m-elsewhere", "core/other/z.c"', '"pg-in", "core/prog/p.c", "int p;", "int q;"),\n'
                            '             ("pg-out", "core/other/z.c", "int z;", "int y;"),\n'
                            '             ("m-in-prog", "core/prog/p.c"')
        write(node, prog)
        out = cml.tool_inputs(src, dc, [], [], build)
        check("gz-prog" in [p[1] for p in out], "a program of PROGRAM that the build lacks fails (%s)" % out)
        fake_build(build, src, {"gz-prog": ("program", ["program/main.c"], ["prog_lib"]),
                                "prog_lib": ("program", ["core/prog/p.c"], [])})
        out = cml.tool_inputs(src, dc, [], [], build)
        check(sorted(p[1] for p in out) == ["m-in-prog", "pg-out"], "a mutant of the prefix passes by its program's "
              "sources; one in a file the program lacks fails, and so does a mutant without the prefix (%s)" % out)
        write(node, plain)

        # 5. --build on a folder that is no configured build
        empty = os.path.join(tmp, "empty")
        os.makedirs(empty)
        out = cml.tool_inputs(src, DC({}), [], [], empty)
        check(len(out) == 1 and "no CMake target folders" in out[0][3], "--build with no targets fails")

        # 6. the exit configuration's targets exist in the build
        write(os.path.join(src, "core", "exit", "CMakeLists.txt"),
              'file(GENERATE OUTPUT ${X}/exit_mutants.cfg CONTENT\n"obj=$<TARGET_OBJECTS:test_o_obj>\n'
              'lib=$<TARGET_LINKER_FILE:gazpacho_n>;$<TARGET_LINKER_FILE:gazpacho_gone>;'
              '$<TARGET_LINKER_FILE:OpenSSL::Crypto>\n")\n')
        out = cml.tool_inputs(src, DC({}), [], [], build)
        check([p[1] for p in out] == ["gazpacho_gone"], "an exit configuration target the build lacks fails, an "
              "imported one (OpenSSL::Crypto) is not asked for (%s)" % [p[1] for p in out])
        os.remove(os.path.join(src, "core", "exit", "CMakeLists.txt"))

        # 8. a target the tool builds only where valgrind's headers are (HOST_TARGETS: the signer's
        #    test_signer_ctime): required where the build's cache says this is such a build, not checked where it
        #    says not, a problem where the cache lacks the entry; and the tool and the CMakeLists.txt must still
        #    hold that condition (no build needed)
        sig_tool = textwrap.dedent('''\
            import os, shutil
            targets = ["--target", "test_n"]
            if shutil.which("valgrind") and os.path.exists("/usr/include/valgrind/memcheck.h"):
                targets += ["--target", "test_signer_ctime"]
            def load(path):
                return ([("s-in-lib", "core/n/a.c", "int a = 1;", "int a = 0;")], set())
            ''')
        sig_cml = ("check_include_file(valgrind/memcheck.h GZ_SIGNER_HAVE_MEMCHECK_H)\n"
                   "if(GZ_SIGNER_HAVE_MEMCHECK_H)\n  add_executable(test_signer_ctime tests/x.c)\nendif()\n")
        write(os.path.join(src, "tools", "mutate-signer.py"), sig_tool)
        write(os.path.join(src, "signer", "CMakeLists.txt"), sig_cml)
        write(os.path.join(src, "signer", "tests", "mutants.txt"), "x\n")
        sdc = DC({"signer": dict(script="tools/mutate-signer.py", list="signer/tests/mutants.txt", sep="\t",
                                 prep=None)})
        cache = os.path.join(build, "CMakeCache.txt")
        for value, want in (("1", ["test_signer_ctime"]), ("ON", ["test_signer_ctime"]), ("", []), ("0", []),
                            (None, ["test_signer_ctime"])):
            write(cache, "CMAKE_BUILD_TYPE:STRING=Release\n" +
                  ("" if value is None else "GZ_SIGNER_HAVE_MEMCHECK_H:INTERNAL=%s\n" % value))
            lines = []
            out = cml.tool_inputs(src, sdc, [], lines, build)
            check([p[1] for p in out] == want, "the valgrind-only target with GZ_SIGNER_HAVE_MEMCHECK_H %r: %s (%s)"
                  % (value, "fails when absent" if want else "not checked here", out))
            if not want:
                check(any("test_signer_ctime: not checked here" in l for l in lines) and
                      any("signer" in l and "inputs (1 targets): 1 mutants' files compiled, 0 problems" in l
                          for l in lines), "the line says what is not checked here (%s)" % lines)
        # with the cache saying valgrind's headers are, the target present passes
        fake_build(build, src, {"test_signer_ctime": ("signer", ["core/n/a.c"], [])})
        write(cache, "GZ_SIGNER_HAVE_MEMCHECK_H:INTERNAL=1\n")
        out = cml.tool_inputs(src, sdc, [], [], build)
        check(out == [], "the valgrind-only target present where the cache says so passes (%s)" % out)
        # the tool adds it unconditionally, or the CMakeLists.txt drops the condition: HOST_TARGETS is stale
        write(os.path.join(src, "tools", "mutate-signer.py"),
              sig_tool.replace('    targets += ["--target", "test_signer_ctime"]\n', "    pass\n")
              .replace('targets = ["--target", "test_n"]', 'targets = ["--target", "test_n", "--target", '
                       '"test_signer_ctime"]'))
        out = cml.tool_inputs(src, sdc, [], [])
        check([p[2] for p in out] == ["tools/mutate-signer.py"], "the tool building it unconditionally fails (%s)"
              % out)
        write(os.path.join(src, "tools", "mutate-signer.py"), sig_tool)
        write(os.path.join(src, "signer", "CMakeLists.txt"), "add_executable(test_signer_ctime tests/x.c)\n")
        out = cml.tool_inputs(src, sdc, [], [])
        check([p[2] for p in out] == ["signer/CMakeLists.txt"], "the target defined unconditionally fails (%s)" % out)

        # 9. the programs a tool runs, against the targets it builds
        src, build = os.path.join(tmp, "src9"), os.path.join(tmp, "build9")
        api = ["test_api_json", "test_api_positions", "gz-api-fake"]
        fake_build(build, src, dict([(t, ("ports/api", ["ports/api/%s.c" % t], [])) for t in api],
                                    test_other=("ports/api", ["ports/api/o.c"], [])))
        here = os.path.join(build, "ports", "api")
        write(os.path.join(here, "CTestTestfile.cmake"), "".join(
            'add_test(%s %s)\nset_tests_properties(%s PROPERTIES  LABELS "%s" TIMEOUT "300")\n' % (
                n, " ".join('"%s"' % w for w in cmd), n, label) for n, cmd, label in (
                    ("api_json", [os.path.join(here, api[0])], "api"),
                    ("[=[api_positions]=]", [os.path.join(here, api[1])], "slow;api"),
                    ("api_e2e_fake", ["/usr/bin/python3", "-I", "e2e.py", os.path.join(here, api[2])], "api"),
                    ("other", [os.path.join(here, "test_other")], "net"))))
        write(os.path.join(src, "tests", "api", "mutants.txt"), "a-one\tports/api/test_api_json.c\tx\ty\n")
        with open(os.path.join(ROOT, "tools", "mutate-api.py"), encoding="utf-8") as f:
            text = f.read()
        write(os.path.join(src, "tools", "mutant_lists.py"),
              open(os.path.join(ROOT, "tools", "mutant_lists.py"), encoding="utf-8").read())
        dc = DC({"api": dict(script="tools/mutate-api.py", list="tests/api/mutants.txt", sep="\t", prep=None)})
        write(os.path.join(src, "tools", "mutate-api.py"), text)
        mod = cml.load_module(os.path.join(src, "tools", "mutate-api.py"), "t_api9")
        check(mod.targets(build) == sorted(api), "the api tool builds the programs of every test labelled api and no "
              "other (%s)" % mod.targets(build))
        lines = []
        out = cml.tool_inputs(src, dc, [], lines, build)
        check(out == [] and any("runs: 3 programs of the build, 3 of them built" in l for l in lines),
              "the api tool's targets pass (%s)" % (out or lines))
        write(os.path.join(src, "tools", "mutate-api.py"), text.replace(
            "def targets(build):", 'TARGETS = ["test_api_json", "gz-api-fake"]\n\n\ndef unused(build):'))
        out = cml.tool_inputs(src, dc, [], [], build)
        check([p[1] for p in out] == ["test_api_positions"] and "does not build it" in out[0][3],
              "a hand-kept api list without test_api_positions is refused for it alone (%s)" % out)

        # 10. two tools added at once, one with checks(SRC, BUILD), one with TESTS
        src, build = os.path.join(tmp, "src10"), os.path.join(tmp, "build10")
        fake_build(build, src, {t: ("core/" + t[5], ["core/%s/%s.c" % (t[5], t)], [])
                                for t in ("test_p1", "test_p2", "test_q1", "test_q2")})
        tools, body = {}, {}
        for x, runs in (("p", 'def checks(src, build):\n    return [(t, [os.path.join(build, "core", "p", t), src]) '
                              'for t in ("test_p1", "test_p2")]\n'),
                        ("q", 'TESTS = [("q1", ["core/q/test_q1"]), ("q2", ["python3", "q.py", "core/q/test_q2"])]\n')):
            write(os.path.join(src, "tests", x, "mutants.txt"), "x\n")
            body[x] = ('import os\nTARGETS = ["test_%s1", "test_%s2"]\n' % (x, x) + runs +
                       'def load(path):\n    return [("%s-one", "core/%s/test_%s1.c", "x", "y")], set()\n' % (x, x, x))
            write(os.path.join(src, "tools", "mutate-%s.py" % x), body[x])
            tools["new-" + x] = dict(script="tools/mutate-%s.py" % x, list="tests/%s/mutants.txt" % x, sep="\t",
                                     prep=None)
        run_load = cml.run_load
        cml.run_load = lambda tool, mod, src, lst: mod.load(os.path.join(src, lst))
        lines = []
        out = cml.tool_inputs(src, DC(tools), [], lines, build)
        check(out == [] and sum(1 for l in lines if "runs: 2 programs of the build, 2 of them built" in l) == 2,
              "two tools added at once pass, both checked (%s)" % (out or lines))
        for x in "pq":
            write(os.path.join(src, "tools", "mutate-%s.py" % x), body[x].replace(', "test_%s2"]' % x, "]", 1))
            out = cml.tool_inputs(src, DC(tools), [], [], build)
            check([p[:2] for p in out] == [("new-" + x, "test_%s2" % x)], "a target left out of one added tool is "
                  "refused for that tool alone (%s)" % out)
            write(os.path.join(src, "tools", "mutate-%s.py" % x), body[x])
        cml.run_load = run_load

    # 2. the scratch-build tools, read from the real runners
    def mod(script):
        return cml.load_module(os.path.join(ROOT, script), "t_" + os.path.basename(script).replace("-", "_")[:-3])
    tower = cml.scratch_sources(ROOT, "tower", mod("tools/mutate-tower.py"))
    check({"core/tower/blob.c", "core/tower/member.c", "program/tower/twstore.c", "program/tower/twlink.c",
           "signer/tower.c", "tests/tower/test_tower_store.c"} <= tower, "tower compiles its own sources and tests")
    check("signer/signer.c" not in tower and not any(f.startswith("signer/") and f.endswith(".c") and
                                                     f not in ("signer/tower.c", "signer/tests/tw_test_keys.c",
                                                               "signer/tests/test_signer_tower.c")
                                                     for f in tower),
          "tower does not compile the signer's prebuilt archives (a mutant there is never built)")
    fund = cml.scratch_sources(ROOT, "funding", mod("tools/mutate-funding.py"))
    check({f for f in fund if f.endswith(".c")} == {"core/funding/funding.c", "core/funding/txsize.c",
                                                    "core/funding/speedup.c"},
          "funding compiles its three sources (%s)" % sorted(f for f in fund if f.endswith(".c")))
    check(cml.scratch_sources(ROOT, "tower-chan", mod("tools/mutate-tower-chan.py")) == {"core/tower/chan.c"},
          "tower-chan compiles chan.c alone")
    ex = cml.scratch_sources(ROOT, "exit", mod("tools/mutate-exit.py"))
    check({"core/exit/exit_solo.c", "core/exit/exit_force.c"} <= ex, "exit compiles every C file of core/exit")
    check(cml.scratch_sources(ROOT, "node", mod("tools/mutate-node.py")) is None,
          "a target-rebuilding tool has no fixed set (the build decides)")

    # 7. the real tree
    dc = cml.load_module(os.path.join(ROOT, "tools", "deep-checks.py"), "gz_dc_t")
    lines = []
    out = cml.tool_inputs(ROOT, dc, [], lines)
    check(out == [], "the real tree has no input problem with nothing built (%s)" % out[:3])
    check(sum(1 for l in lines if "inputs (static)" in l) == 6, "six tools are checked statically")

    if failures:
        print("FAIL: %d checks failed" % len(failures))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
