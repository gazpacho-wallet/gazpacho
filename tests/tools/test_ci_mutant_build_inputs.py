#!/usr/bin/env python3
"""Tests for what tools/ci-mutant-scope.py derives from the build itself (fix round 1 of #402, review A,
H2): a script run at build time (`cmake -P`, a shell script) and the files it reads, a forced include and a
linker script join the scope of the suite whose targets use them; a build-time command whose script the tool
does not know stops the derivation (an unknown build input fails CTest ci_mutant_scope); a file CMake reads
while configuring under a name that is not CMake's is a plain input (in every suite's scope). A small CMake project, configured only (no
compiler run beyond CMake's own checks); standard library only.

    python3 -I tests/tools/test_ci_mutant_build_inputs.py
"""
import glob
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
spec = importlib.util.spec_from_file_location("ci_mutant_scope", os.path.join(ROOT, "tools", "ci-mutant-scope.py"))
ms = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ms)
spec = importlib.util.spec_from_file_location("ci_changes", os.path.join(ROOT, "tools", "ci-changes.py"))
cc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cc)

failed = 0


def check(cond, what):
    global failed
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failed += 1


PROJECT = {
    "CMakeLists.txt": """cmake_minimum_required(VERSION 3.16)
project(t C)
include(${CMAKE_SOURCE_DIR}/extra.txt)
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/gen.c
  COMMAND ${CMAKE_COMMAND} -DDIR=${CMAKE_SOURCE_DIR}/web -DOUT=${CMAKE_BINARY_DIR}/gen.c -P ${CMAKE_SOURCE_DIR}/gen.cmake
  DEPENDS ${CMAKE_SOURCE_DIR}/gen.cmake ${CMAKE_SOURCE_DIR}/web/x.txt VERBATIM)
add_library(lib STATIC src/a.c ${CMAKE_BINARY_DIR}/gen.c)
target_compile_options(lib PRIVATE -include ${CMAKE_SOURCE_DIR}/inc/force.h)
add_executable(app src/main.c)
target_link_libraries(app PRIVATE lib)
target_link_options(app PRIVATE -Wl,--version-script=${CMAKE_SOURCE_DIR}/link/app.map)
add_custom_target(odd COMMAND sh ${CMAKE_SOURCE_DIR}/scripts/unknown.sh VERBATIM)
add_executable(app2 src/main.c)
add_dependencies(app2 odd)
""",
    "extra.txt": "set(X 1)\n",
    "gen.cmake": "file(GLOB_RECURSE F ${DIR}/*)\nfile(WRITE ${OUT} \"int g;\\n\")\n",
    "src/a.c": "int a;\n",
    "src/main.c": "int main(void) { return 0; }\n",
    "inc/force.h": "#define F 1\n",
    "link/app.map": "{ global: main; local: *; };\n",
    "web/x.txt": "x\n",
    "web/sub/y.txt": "y\n",
    "scripts/unknown.sh": "cat web/x.txt\n",
    "other/z.c": "int z;\n",
}


def configure(src, build):
    q = os.path.join(build, ".cmake", "api", "v1", "query")
    os.makedirs(q)
    for kind in ("codemodel-v2", "cmakeFiles-v1"):
        open(os.path.join(q, kind), "w").close()
    r = subprocess.run(["cmake", "-S", src, "-B", build, "-G", "Unix Makefiles"], capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout + r.stderr)
    return r.returncode == 0


def reply(build):
    d = os.path.join(build, ".cmake", "api", "v1", "reply")
    index = json.load(open(sorted(glob.glob(os.path.join(d, "index-*.json")))[-1]))
    cm = json.load(open(os.path.join(d, index["reply"]["codemodel-v2"]["jsonFile"])))
    cf = json.load(open(os.path.join(d, index["reply"]["cmakeFiles-v1"]["jsonFile"])))
    targets = {}
    for t in cm["configurations"][0]["targets"]:
        o = json.load(open(os.path.join(d, t["jsonFile"])))
        targets[o["name"]] = o
    return targets, cf


def main():
    if shutil.which("cmake") is None:
        print("FAIL cmake is not installed")
        return 1
    # The real table: the review's reproduction (ports/api/embed.cmake, which writes static_files.c for
    # gazpacho_api and test_node_lobby) is a known build script that reads its folder argument, and is
    # itself CMake code, which runs every suite.
    e = ms.BUILD_SCRIPTS.get("ports/api/embed.cmake")
    check(e is not None and e["folder_args"] is True, "BUILD_SCRIPTS: embed.cmake reads its folder argument (web/)")
    check(all(cc.mutant_run_all(s) or s.startswith(("tests/", "ports/", "program/", "signer/", "core/"))
              for s in ms.BUILD_SCRIPTS), "BUILD_SCRIPTS: every listed script is CMake code or in a source folder")
    check(cc.mutant_run_all("ports/api/embed.cmake"), "embed.cmake runs every suite")
    work = tempfile.mkdtemp(prefix="ci-build-inputs-")
    try:
        src, build = os.path.join(work, "src"), os.path.join(work, "build")
        for rel, text in PROJECT.items():
            os.makedirs(os.path.dirname(os.path.join(src, rel)), exist_ok=True)
            with open(os.path.join(src, rel), "w") as f:
                f.write(text)
        files_all = set(PROJECT)
        if not configure(src, build):
            check(False, "the small project configures")
            return 1
        targets, cf = reply(build)
        saved = dict(ms.BUILD_SCRIPTS)
        try:
            ms.BUILD_SCRIPTS.clear()
            ms.BUILD_SCRIPTS["gen.cmake"] = {"folder_args": True, "reads": []}
            files, folders, problems = ms.build_inputs(src, build, targets["lib"], files_all)
            check(not problems, f"lib: no unknown build input ({problems})")
            check("gen.cmake" in files, "lib: the build-time script is an input")
            check({"web/", "web/sub/"} <= folders, f"lib: the script's folder argument and every folder below ({sorted(folders)})")
            check("web/x.txt" in files, "lib: the custom command's DEPENDS are inputs")
            check("inc/force.h" in files, "lib: a forced include (-include, no #include names it) is an input")
            check("other/" not in folders and "other/z.c" not in files, "lib: a folder nothing names is not an input")
            files, folders, problems = ms.build_inputs(src, build, targets["app"], files_all)
            check("link/app.map" in files, f"app: a linker script on the link line is an input ({sorted(files)})")
            ms.BUILD_SCRIPTS["gen.cmake"] = {"folder_args": False, "reads": ["data/"]}
            files, folders, problems = ms.build_inputs(src, build, targets["lib"], files_all)
            check("web/sub/" not in folders and "data/" in folders,
                  "lib: a script listed as reading no folder argument adds only what its entry says it reads")
            files, folders, problems = ms.build_inputs(src, build, targets["odd"], files_all)
            check(len(problems) == 1 and "scripts/unknown.sh" in problems[0],
                  f"odd: a build-time command running a script the table does not know is a problem ({problems})")
            ms.BUILD_SCRIPTS.clear()
            files, folders, problems = ms.build_inputs(src, build, targets["lib"], files_all)
            check(problems and "gen.cmake" in problems[0], "lib: an unlisted cmake -P script is a problem too")
        finally:
            ms.BUILD_SCRIPTS.clear()
            ms.BUILD_SCRIPTS.update(saved)
        # A target folder with no build.make (another generator): a problem, never an empty answer.
        fake = dict(targets["lib"])
        fake["name"] = "no-such-target"
        _, _, problems = ms.build_inputs(src, build, fake, files_all)
        check(problems and "Makefile generator" in problems[0], "a target without generator rules is a problem")
        # A file CMake reads while configuring under a name that is not CMake's (include(extra.txt), a
        # configure_file input): the reply lists it as a plain input, which derive puts in every suite's files.
        plain = [i["path"] for i in cf["inputs"] if not (i.get("isCMake") or i.get("isExternal") or i.get("isGenerated"))]
        check("extra.txt" in plain and not cc.mutant_run_all("extra.txt"),
              f"include(extra.txt): a plain configure input, so in every suite's scope ({plain})")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("\nall passed" if not failed else f"\n{failed} FAILED")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
