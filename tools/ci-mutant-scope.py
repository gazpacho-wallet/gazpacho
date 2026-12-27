#!/usr/bin/env python3
"""Which merge queue changes the mutation suites of .github/workflows/ci.yml
must see; docs/notes/ci.md, "Path-scoped mutation suites".

    python3 -I tools/ci-mutant-scope.py derive SOURCE-DIR [--deps DIR] [--write]
    python3 -I tools/ci-mutant-scope.py check SOURCE-DIR [--deps DIR]

A suite (the node mutants, tools/mutate-node.py; the signer mutants,
tools/mutate-signer.py) can only change its verdict when a file its run
depends on changes: a file a mutant targets, a file compiled or included
into a test target it builds, or a file a test it runs reads. Its scope is
the set of folders holding those files: a changed file is in scope when
the folder it sits in is listed (that folder only, not its subfolders; a
new file beside the listed ones is in scope too, and a file in a new
subfolder can only reach the suite through a CMake change, which runs
every suite, or through an #include in a file that is in scope, and the
check below then fails until its folder is listed). tools/mutant-scope.json holds each suite's
scope; tools/ci-changes.py reads it, adds the folders of the files the
suite's mutant list targets at that commit, and runs the suite in a merge
group only when a changed file is under one of them. Anything that can
change every suite (CI, tools/, CMake, a shared header, a mutant list)
runs every suite there.

derive configures SOURCE-DIR in a throwaway build folder as the mutation
tools do (Release, GZ_MUTATION_BUILD), with CMake's file API, and walks
CMake's own target graph from each suite's test targets: every target they
link, every source of those, every header those sources include (quoted or
angled, resolved against the file's folder and the target's include
folders, followed to the end), plus the files the tools hand their tests
(RUNTIME_INPUTS), the tools' own Python tests, and the scripts of the program
tests the node tool runs for some mutants (its PROGRAM table: the program is
one of the suite's targets, the script's folder is in scope). It prints the scope, or
with --write stores it in tools/mutant-scope.json. --deps DIR is a build's
FetchContent folder (its _deps): the dependencies' sources are taken from
there, so nothing is downloaded.

check (CTest ci_mutant_scope, on a plain build) derives again and fails if
any derived folder is outside the committed scope, if the committed scope
names a suite target the tools no longer build or misses one they do, or if
a file the tools hand their tests is outside it. A change that adds a
dependency changes CMake, so it runs every suite anyway, and this check then
makes it bring the scope up to date in the same change. Standard library
only (and cmake for derive and check).
"""
import glob
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SCOPE_FILE = os.path.join(HERE, "mutant-scope.json")

# Each suite: its tool, its mutant list, the tool's configure options, and the files its tool hands the
# tests at run time (test arguments, read by the test program), which no
# CMake target names. check() reads the tools and fails when they hand a
# test a file this list leaves out.
SUITES = {
    "node": {
        "tool": "tools/mutate-node.py",
        "list": "tests/node/mutants.txt",
        "configure": ["-DCMAKE_BUILD_TYPE=Release", "-DGZ_VALGRIND_TESTS=OFF", "-DGZ_MUTATION_BUILD=ON"],
        "runtime": [],
    },
    "signer": {
        "tool": "tools/mutate-signer.py",
        "list": "signer/tests/mutants.txt",
        "configure": ["-DCMAKE_BUILD_TYPE=Release", "-DGZW_BREAK_CHECKS=OFF", "-DGZ_VALGRIND_TESTS=OFF",
                      "-DGZ_MUTATION_BUILD=ON"],
        # test_signer* read signer/tests/vectors.txt; test_signer_channel
        # reads tests/channel/vectors.txt.
        "runtime": ["signer/tests/vectors.txt", "tests/channel/vectors.txt"],
    },
}


# Sources CMake generates at build time, by their path in the build folder,
# with the folders of their inputs (the custom command's DEPENDS, which the
# file API does not give). derive stops at a generated source missing here.
GENERATED = {
    # ports/api/CMakeLists.txt: embed.cmake turns the interface's files into one C source.
    "ports/api/static_files.c": ["ports/api/", "web/", "web/js/"],
}


def tool_text(src, suite):
    with open(os.path.join(src, SUITES[suite]["tool"]), encoding="utf-8") as f:
        return f.read()


def suite_targets(src, suite):
    """The CMake targets the suite's tool builds, read from the tool itself."""
    text = tool_text(src, suite)
    if suite == "node":
        # The tool's own TARGETS list (the module runs nothing on import).
        spec = importlib.util.spec_from_file_location("mutate_node", os.path.join(src, SUITES[suite]["tool"]))
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        # ... and the programs it builds for its program tests (PROGRAM: {prefix: (ctest, target, script)})
        return sorted(set(mod.TARGETS) | set(e[1] for e in getattr(mod, "PROGRAM", {}).values()))
    return sorted(set(re.findall(r'"--target",\s*"([^"]+)"', text)))


def tool_program_tests(src, suite):
    """The scripts of the program tests the tool runs for some of its mutants (the node tool's PROGRAM). A
    script's folder is in scope, and with it the harness modules beside it that it imports."""
    if suite != "node":
        return []
    spec = importlib.util.spec_from_file_location("mutate_node", os.path.join(src, SUITES[suite]["tool"]))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return sorted(set(e[2] for e in getattr(mod, "PROGRAM", {}).values()))


def tool_python_tests(src, suite):
    """The Python tests the tool runs for mutants of tools/ (TOOL_TESTS)."""
    m = re.search(r"^TOOL_TESTS = \{(.*?)\}\n", tool_text(src, suite), re.S | re.M)
    if not m:
        return []
    return sorted(re.findall(r':\s*"([^"]+)"', m.group(1)))


def tool_runtime_inputs(src, suite):
    """Files of SOURCE-DIR the tool hands its tests: os.path.join(src, "a", "b", ...)
    with literal parts only."""
    out = []
    for args in re.findall(r"os\.path\.join\(src,\s*((?:\"[^\"]+\",?\s*)+)\)", tool_text(src, suite)):
        parts = re.findall(r'"([^"]+)"', args)
        p = "/".join(parts)
        if "." in os.path.basename(p) and not p.endswith(".py"):
            out.append(p)
    return sorted(set(out))


def mutant_files(src, suite):
    """The files the suite's mutant list (and its folder) targets."""
    sys.path.insert(0, os.path.join(src, "tools"))
    try:
        import mutant_lists
    finally:
        sys.path.pop(0)
    files = set()
    for where, line in mutant_lists.lines(os.path.join(src, SUITES[suite]["list"])):
        line = line.rstrip("\n")
        if not line.strip() or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) in (4, 5):
            files.add(parts[1])
    return sorted(files)


def folder(rel):
    d = os.path.dirname(rel)
    return d + "/" if d else ""


INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]', re.M)


def configure(src, build, deps, options):
    q = os.path.join(build, ".cmake", "api", "v1", "query")
    os.makedirs(q)
    open(os.path.join(q, "codemodel-v2"), "w").close()
    cmd = ["cmake", "-S", src, "-B", build] + options
    if deps:
        for name in ("secp256k1-zkp", "utf8proc"):
            d = os.path.join(deps, name + "-src")
            if os.path.isdir(d):
                cmd.append("-DFETCHCONTENT_SOURCE_DIR_%s=%s" % (name.upper(), d))
    # A plain configure, whatever compiler flags the calling build used.
    env = {k: v for k, v in os.environ.items() if k not in ("CFLAGS", "CXXFLAGS", "LDFLAGS", "CC", "CXX")}
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    if r.returncode != 0:
        sys.exit("configure failed:\n" + (r.stdout + r.stderr)[-3000:])


def derive(src, deps=None):
    """{suite: sorted folders}, from CMake's target graph."""
    src = os.path.realpath(src)
    work = tempfile.mkdtemp(prefix="mutant-scope-")
    try:
        out = {}
        for suite in SUITES:
            # A tree configured exactly as the suite's tool configures it.
            build = os.path.join(work, suite)
            configure(src, build, deps, SUITES[suite]["configure"])
            reply = os.path.join(build, ".cmake", "api", "v1", "reply")
            index = json.load(open(sorted(glob.glob(os.path.join(reply, "index-*.json")))[-1]))
            cm = json.load(open(os.path.join(reply, index["reply"]["codemodel-v2"]["jsonFile"])))
            targets = {}
            for t in cm["configurations"][0]["targets"]:
                targets[t["id"]] = json.load(open(os.path.join(reply, t["jsonFile"])))
            by_name = {t["name"]: tid for tid, t in targets.items()}
            files, missing, generated = set(), [], set()
            todo = []
            for name in suite_targets(src, suite):
                if name not in by_name:
                    missing.append(name)
                else:
                    todo.append(by_name[name])
            if missing:
                sys.exit("%s: the tool builds targets CMake does not define: %s" % (suite, " ".join(missing)))
            seen = set()
            while todo:
                tid = todo.pop()
                if tid in seen:
                    continue
                seen.add(tid)
                t = targets[tid]
                todo += [d["id"] for d in t.get("dependencies", [])]
                incs = [i["path"] for g in t.get("compileGroups", []) for i in g.get("includes", [])]
                for s in t.get("sources", []):
                    p = s["path"]
                    if s.get("isGenerated"):
                        rel = os.path.relpath(p, os.path.realpath(build)) if os.path.isabs(p) else p
                        # Not a source of ours: a custom command's placeholder, an object of an
                        # object library (that target is a dependency, walked itself), a stamp
                        # (no extension), or the pinned third-party code under _deps/
                        # (REL is relative to the throwaway build folder, not the source tree).
                        if (rel.endswith((".rule", ".o", ".obj")) or rel.startswith("_deps" + os.sep)
                                or "." not in os.path.basename(rel)):
                            continue
                        if rel not in GENERATED:
                            sys.exit("%s: %s is generated at build time from inputs this tool does not know: "
                                     "add it to GENERATED" % (suite, rel))
                        generated.update(GENERATED[rel])
                        continue
                    p = p if os.path.isabs(p) else os.path.join(src, p)
                    follow(os.path.realpath(p), incs, files)
            rels = repo_paths(files, src, deps)
            rels.update(SUITES[suite]["runtime"])
            rels.update(tool_python_tests(src, suite))
            rels.update(tool_program_tests(src, suite))
            out[suite] = sorted({folder(r) for r in rels} | generated)
        return out
    finally:
        shutil.rmtree(work, ignore_errors=True)


def repo_paths(files, src, deps=None):
    """The files of FILES that belong to SOURCE-DIR, relative to it. A file under
    the FetchContent folder DEPS is the pinned third-party code (a change to it
    is a CMake change, which runs every suite), even when a build folder inside
    SOURCE-DIR (CI's build/) holds that folder, and no commit can change it.
    DEPS may not be SOURCE-DIR or a folder above it: that would drop every file."""
    src = os.path.realpath(src)
    skip = os.path.realpath(deps) + os.sep if deps else None
    if skip and (src + os.sep).startswith(skip):
        sys.exit("--deps %s is the source folder or a folder above it, which would hide every file" % deps)
    rels = set()
    for p in files:
        if p.startswith(src + os.sep) and not (skip and p.startswith(skip)):
            rels.add(os.path.relpath(p, src))
    return rels


def follow(path, incs, files):
    """PATH and every header it includes, resolved against its folder then INCS, followed to the end."""
    todo = [path]
    while todo:
        p = todo.pop()
        if p in files or not os.path.isfile(p):
            continue
        files.add(p)
        try:
            text = open(p, encoding="utf-8", errors="replace").read()
        except OSError:
            continue
        for inc in INCLUDE.findall(text):
            for base in [os.path.dirname(p)] + incs:
                cand = os.path.realpath(os.path.join(base, inc))
                if os.path.isfile(cand):
                    todo.append(cand)
                    break


def load_scope(path=SCOPE_FILE):
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    return {s: data["suites"][s]["folders"] for s in SUITES}, {s: data["suites"][s]["targets"] for s in SUITES}


def check(src, deps):
    src = os.path.realpath(src)
    folders, targets = load_scope(os.path.join(src, "tools", "mutant-scope.json"))
    bad = []
    for suite in SUITES:
        if sorted(targets[suite]) != suite_targets(src, suite):
            bad.append("%s: the scope file's targets %s are not the tool's %s"
                       % (suite, targets[suite], suite_targets(src, suite)))
        text = tool_text(src, suite)
        for opt in SUITES[suite]["configure"]:
            if '"%s"' % opt not in text:
                bad.append("%s: the tool no longer configures with %s; update SUITES" % (suite, opt))
        if len(re.findall(r'"-D[A-Z0-9_]+=', text)) != len(SUITES[suite]["configure"]):
            bad.append("%s: the tool's configure options are not exactly %s; update SUITES"
                       % (suite, SUITES[suite]["configure"]))
        for p in tool_runtime_inputs(src, suite):
            if folder(p) not in folders[suite]:
                bad.append("%s: the tool hands its tests %s, outside the scope" % (suite, p))
        for p in tool_program_tests(src, suite):
            if folder(p) not in folders[suite]:
                bad.append("%s: the tool runs the program test %s, outside the scope" % (suite, p))
    got = derive(src, deps)
    for suite in SUITES:
        for f in got[suite]:
            if f not in folders[suite]:
                bad.append("%s: %s is a dependency of the suite but not in tools/mutant-scope.json" % (suite, f))
    for b in bad:
        print("FAIL " + b)
    if bad:
        print("refresh: python3 -I tools/ci-mutant-scope.py derive . --write")
        return 1
    print("ok   every suite's derived dependencies are in tools/mutant-scope.json (%s)"
          % ", ".join("%s: %d folders" % (s, len(folders[s])) for s in SUITES))
    return 0


def main(argv):
    if len(argv) < 2 or argv[0] not in ("derive", "check"):
        sys.exit(__doc__)
    deps = None
    if "--deps" in argv:
        k = argv.index("--deps")
        deps = argv[k + 1]
        del argv[k:k + 2]
    src = argv[1]
    if argv[0] == "check":
        return check(src, deps)
    got = derive(src, deps)
    data = {"comment": "Written by tools/ci-mutant-scope.py derive . --write; checked by CTest ci_mutant_scope. "
                       "Each suite's folders: what its test targets compile and include, and what its tool "
                       "hands its tests. docs/notes/ci.md, \"Path-scoped mutation suites\".",
            "suites": {s: {"targets": suite_targets(src, s), "folders": got[s]} for s in SUITES}}
    text = json.dumps(data, indent=1, sort_keys=True) + "\n"
    if "--write" in argv:
        with open(os.path.join(src, "tools", "mutant-scope.json"), "w", encoding="utf-8") as f:
            f.write(text)
    sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
