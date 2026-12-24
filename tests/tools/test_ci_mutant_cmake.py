#!/usr/bin/env python3
"""Tests of tools/ci-mutant-scope.py cmake-diff, the comparison that lets a CMake change skip a mutation suite
whose build it does not change (docs/notes/ci.md, "Path-scoped mutation suites").

    python3 -I tests/tools/test_ci_mutant_cmake.py

On a small CMake project in a throwaway git repository (a library, a test program linking it, an unrelated
program, a generated header and a downloaded-source stand-in): a comment, a new unrelated target or a change
to the unrelated program leaves the suite's build the same; a new source, a compile definition, a flag, a link
library, a custom command, a configure-time generated file or a change to its dependency's folder makes it
differ; a commit that does not exist, a target that is gone, or a tree that does not configure is an error,
which the command reports as "differs" (the suite runs) with exit 0. Needs cmake and a C compiler.
"""
import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
spec = importlib.util.spec_from_file_location("ci_mutant_scope", os.path.join(ROOT, "tools", "ci-mutant-scope.py"))
ms = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ms)

failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


if not shutil.which("cmake") or not (shutil.which("cc") or shutil.which("gcc")):
    print("skipped: no cmake or no C compiler")
    sys.exit(0)

BASE_FILES = {
    "CMakeLists.txt": """cmake_minimum_required(VERSION 3.16)
project(t C)
configure_file(cfg.h.in ${CMAKE_BINARY_DIR}/gen/cfg.h)
add_subdirectory(lib)
add_subdirectory(app)
add_subdirectory(other)
""",
    "cfg.h.in": "#define T_VERSION 1\n",
    "lib/CMakeLists.txt": "add_library(tlib STATIC a.c)\ntarget_include_directories(tlib PUBLIC ${CMAKE_BINARY_DIR}/gen)\n",
    "lib/a.c": "int a(void) { return 1; }\n",
    "lib/b.c": "int b(void) { return 2; }\n",
    "app/CMakeLists.txt": "add_executable(test_t t.c)\ntarget_link_libraries(test_t tlib)\n",
    "app/t.c": "int a(void);\nint main(void) { return a() - 1; }\n",
    "other/CMakeLists.txt": "add_executable(other o.c)\n",
    "other/o.c": "int main(void) { return 0; }\n",
}


def git(repo, *a):
    return subprocess.run(["git", "-C", repo, *a], check=True, capture_output=True, text=True).stdout.strip()


def commit(repo, files, msg):
    for rel, text in files.items():
        path = os.path.join(repo, rel)
        if text is None:
            os.remove(path)
            continue
        os.makedirs(os.path.dirname(path) or repo, exist_ok=True)
        with open(path, "w") as f:
            f.write(text)
    git(repo, "add", "-A")
    git(repo, "-c", "user.name=t", "-c", "user.email=t@example.invalid", "commit", "-q", "-m", msg)
    return git(repo, "rev-parse", "HEAD")


PLAN = {"node": ([], ["test_t"])}

with tempfile.TemporaryDirectory() as tmp:
    repo = os.path.join(tmp, "r")
    os.makedirs(repo)
    git(repo, "init", "-q")
    base = commit(repo, BASE_FILES, "base")

    def same(files, what, want):
        git(repo, "checkout", "-q", base)
        head = commit(repo, files, what)
        got = ms.cmake_same(repo, base, head, ["node"], plan=PLAN)["node"]
        check(got[0] == want, f"{what}: {'same' if want else 'differs'} ({got[1]})")

    same({"lib/CMakeLists.txt": "# a comment\n" + BASE_FILES["lib/CMakeLists.txt"]}, "a comment in CMake", True)
    same({"other/CMakeLists.txt": "add_executable(other o.c)\ntarget_compile_definitions(other PRIVATE X=1)\n"},
         "a definition on an unrelated target", True)
    same({"CMakeLists.txt": BASE_FILES["CMakeLists.txt"] + "add_executable(more other/o.c)\n"},
         "a new unrelated target", True)
    same({"lib/CMakeLists.txt": BASE_FILES["lib/CMakeLists.txt"].replace("a.c", "a.c b.c")},
         "a new source in the linked library", False)
    same({"lib/CMakeLists.txt": BASE_FILES["lib/CMakeLists.txt"] + "target_compile_definitions(tlib PRIVATE Y=2)\n"},
         "a compile definition on the linked library", False)
    same({"CMakeLists.txt": BASE_FILES["CMakeLists.txt"].replace("project(t C)", "project(t C)\nadd_compile_options(-O1)")},
         "a global compile flag", False)
    same({"app/CMakeLists.txt": BASE_FILES["app/CMakeLists.txt"] + "target_link_libraries(test_t m)\n"},
         "a link library on the test", False)
    same({"app/CMakeLists.txt": BASE_FILES["app/CMakeLists.txt"]
          + "add_custom_command(TARGET test_t POST_BUILD COMMAND ${CMAKE_COMMAND} -E echo hi)\n"},
         "a custom command on the test", False)
    same({"CMakeLists.txt": BASE_FILES["CMakeLists.txt"].replace("cfg.h.in ${CMAKE_BINARY_DIR}/gen/cfg.h",
                                                                 "cfg.h.in ${CMAKE_BINARY_DIR}/gen/cfg.h @ONLY")
          .replace("project(t C)", "project(t C)\nset(EXTRA 1)"),
          "cfg.h.in": "#define T_VERSION 2\n"},
         "a configure-time generated header", False)
    same({"CMakeLists.txt": BASE_FILES["CMakeLists.txt"].replace(
        "add_subdirectory(lib)", "file(WRITE ${CMAKE_BINARY_DIR}/_deps/dep-src/d.h \"int d;\\n\")\nadd_subdirectory(lib)")},
         "a downloaded source tree's content", False)
    same({"other/o.c": "int main(void) { return 1; }\n"}, "a non-CMake change (scoped by path, not here)", True)
    same({"other/CMakeLists.txt": BASE_FILES["other/CMakeLists.txt"]
          + "file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/other.cfg \"x=2\\n\")\n"},
         "a file another area's CMake writes in its own build folder", True)
    same({"lib/CMakeLists.txt": BASE_FILES["lib/CMakeLists.txt"]
          + "file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/tlib.cfg \"x=2\\n\")\n"},
         "a file written in the linked library's build folder", False)
    same({"CMakeLists.txt": BASE_FILES["CMakeLists.txt"] + "file(WRITE ${CMAKE_BINARY_DIR}/data/vec.txt \"v\\n\")\n",
          "app/CMakeLists.txt": BASE_FILES["app/CMakeLists.txt"]
          + "target_compile_definitions(test_t PRIVATE VEC=\\\"${CMAKE_BINARY_DIR}/data/vec.txt\\\")\n"},
         "a generated data file the test is compiled to read", False)

    # A generated data file named only in the test's flags: its content alone changes, through CMake.
    git(repo, "checkout", "-q", base)
    vec = lambda v: {"CMakeLists.txt": BASE_FILES["CMakeLists.txt"] + "file(WRITE ${CMAKE_BINARY_DIR}/data/vec.txt \"%s\\n\")\n" % v,
                     "app/CMakeLists.txt": BASE_FILES["app/CMakeLists.txt"]
                     + "target_compile_definitions(test_t PRIVATE VEC=\\\"${CMAKE_BINARY_DIR}/data/vec.txt\\\")\n"}
    b2 = commit(repo, vec("v1"), "a data file the test reads")
    h2 = commit(repo, vec("v2"), "its content changed")
    got = ms.cmake_same(repo, b2, h2, ["node"], plan=PLAN)["node"]
    check(not got[0] and "data/vec.txt" in got[1], f"a generated data file named in the test's flags, its content changed: differs ({got[1]})")
    h3 = commit(repo, {"other/CMakeLists.txt": BASE_FILES["other/CMakeLists.txt"] + "# x\n"}, "unrelated")
    got = ms.cmake_same(repo, h2, h3, ["node"], plan=PLAN)["node"]
    check(got[0], f"with that data file, an unrelated CMake change: same ({got[1]})")

    # Errors: the comparison raises; the command reports differs and exits 0.
    git(repo, "checkout", "-q", base)
    gone = commit(repo, {"app/CMakeLists.txt": "add_executable(test_u t.c)\ntarget_link_libraries(test_u tlib)\n"},
                  "the suite's target is gone")
    try:
        ms.cmake_same(repo, base, gone, ["node"], plan=PLAN)
        raised = False
    except Exception:
        raised = True
    check(raised, "a suite target that no longer exists is an error")
    git(repo, "checkout", "-q", base)
    broken = commit(repo, {"lib/CMakeLists.txt": "add_library(tlib STATIC nothere.c)\n"}, "does not configure")
    try:
        ms.cmake_same(repo, base, broken, ["node"], plan=PLAN)
        raised = False
    except Exception:
        raised = True
    check(raised, "a tree that does not configure is an error")
    outf = os.path.join(tmp, "out")
    r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "ci-mutant-scope.py"), "cmake-diff", repo,
                        base, "0" * 40, "node,signer", "--output", outf], capture_output=True, text=True)
    text = open(outf).read() if os.path.exists(outf) else ""
    check(r.returncode == 0 and "node_cmake=differs" in text and "signer_cmake=differs" in text
          and "node_cmake_why=the CMake comparison failed" in text and "::warning::" in r.stdout,
          "command: a commit that does not exist reports differs for every suite asked, exit 0")
    r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "ci-mutant-scope.py"), "cmake-diff", repo,
                        base, base, "node,nosuch"], capture_output=True, text=True)
    check(r.returncode == 2, "command: an unknown suite is a usage error")

print()
if failures:
    print(f"{len(failures)} FAILED")
    sys.exit(1)
print("all passed")
