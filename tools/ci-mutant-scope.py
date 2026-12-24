#!/usr/bin/env python3
"""Which changes the mutation suites of .github/workflows/ci.yml must see, in a merge group or a full-ci pull
request; docs/notes/ci.md, "Path-scoped mutation suites".

    python3 -I tools/ci-mutant-scope.py derive SOURCE-DIR [--deps DIR] [--write]
    python3 -I tools/ci-mutant-scope.py check SOURCE-DIR [--deps DIR]

A suite (the node mutants, tools/mutate-node.py; the signer mutants, tools/mutate-signer.py) can only change
its verdict when a file its run depends on changes: a file a mutant targets, a file compiled or included into
a test target it builds, a file a test it runs reads, or a tools/ file its run uses. tools/mutant-scope.json
holds each suite's scope (folders, matched by the folder a changed file sits in, that folder only; and
files, tools/ matched file by file) and "none", the folders and tools/ files no suite needs.
tools/ci-changes.py reads it, adds what the suite's mutant list targets at that commit, and runs a suite only
when a changed file is in its scope; a changed file in no scope and not under none (a new folder or tool)
runs every suite, and so do every file of .github/, every CMake file, the scoping, imported and core code.

derive configures SOURCE-DIR in a throwaway build folder as the mutation tools do (Release,
GZ_MUTATION_BUILD), with CMake's file API, and walks CMake's own target graph from each suite's test targets:
every target they link, every source of those, every header those sources include (quoted or angled,
resolved against the file's folder and the target's include folders, followed to the end, with every
folder an include was looked up in), plus the files the tools hand their tests (RUNTIME_INPUTS), the tools'
own Python tests, the non-CMake files CMake reads, what the build-time commands of those targets read
(BUILD_SCRIPTS: derive stops at a command it does not know), and the tools/ files the run names. It prints the scope,
or with --write stores it in tools/mutant-scope.json. --deps DIR is a build's FetchContent folder (its
_deps): the dependencies' sources are taken from there, so nothing is downloaded.

check (CTest ci_mutant_scope, on a plain build) derives again and fails if any derived folder or file is
outside the committed scope or listed under none, if the committed scope names a suite target the tools no
longer build or misses one they do, if a file the tools hand their tests is outside it, or if a tracked
file under core/, signer/, wallet/, ports/ or program/ is in no suite's folders and not under none.

Standard library only (and cmake and git for derive and check).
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


# Commands the build runs for a target, other than compiling, linking and CMake's own housekeeping (fix round
# 1 of #402, H2: a script run at build time is invisible to the configured build). build_inputs() reads the
# generator's rules of every target a suite reaches; a command there that names a repository path runs a
# script, and that script must be listed here with what it reads, else derive stops (an unknown build input
# fails CTest ci_mutant_scope until someone states it). Every repository path on such a command line and every
# repository path the target's rules depend on joins the suite's scope: a file by its folder, a folder with
# every tracked folder below it, unless the entry says the script reads none of its folder arguments. "reads":
# further repository folders it reads that its command line does not name. The scripts themselves are CMake
# code or sit in a scoped folder.
BUILD_SCRIPTS = {
    # Reads WEB_DIR/<each FILES entry> (web/ and below) and writes static_files.c for gazpacho_api.
    "ports/api/embed.cmake": {"folder_args": True, "reads": []},
    # Asks git for the commit id and whether the work tree is dirty (the program's version string); SRC is
    # git's working folder, no file under it reaches the build beyond that string.
    "program/gzp_commit.cmake": {"folder_args": False, "reads": []},
    # Renames symbols in objects the build wrote, with a map the build wrote: no repository file.
    "tests/oracle/rename_508.sh": {"folder_args": False, "reads": []},
}
# Generator lines that are CMake's own housekeeping or a compile, never a script of ours.
HOUSEKEEPING = re.compile(r"\$\((C|CXX|ASM)_(FLAGS|DEFINES|INCLUDES)\)|cmake_echo_color|-E cmake_link_script"
                          r"|cmake_clean_target|-E cmake_depends|-E echo_append|-E touch |-E make_directory "
                          r"|cmake_clean\.cmake")


def build_inputs(src, build, target, files_all):
    """(files, folders, problems) for TARGET (its file-API object) in BUILD, configured from SRC: the repository
    paths its generator rules (build.make), flags (flags.make) and link line (link.txt) name, read as
    BUILD_SCRIPTS says (see there). PROBLEMS: a command naming a repository path whose script is not in
    BUILD_SCRIPTS, or rules that cannot be read (a generator other than Makefiles)."""
    src, build = os.path.realpath(src), os.path.realpath(build)
    d = os.path.join(build, target["paths"]["build"], "CMakeFiles", target["name"] + ".dir")
    pat = re.compile(re.escape(src) + r"(?:/[^\s;|\"'=:,)]*)?")
    tracked_folders = sorted({folder(p) for p in files_all})
    files, folders, problems = set(), set(), []

    def take(path, folder_args=True, below=True):
        path = os.path.normpath(path)
        if path == build or path.startswith(build + os.sep):
            return
        rel = os.path.relpath(path, src)
        if rel == ".":
            rel = ""
        if os.path.isdir(path):
            if folder_args and not below:
                folders.add(rel + "/" if rel else "")   # an include or library folder: itself
            elif folder_args:
                f = rel + "/" if rel else ""
                folders.update(x for x in tracked_folders if x.startswith(f))
                # tools/ is matched file by file: every tracked file below joins instead.
                files.update(x for x in files_all if x.startswith(f) and x.startswith("tools/"))
        elif rel in files_all or os.path.isfile(path):
            files.add(rel)
    paths = os.path.join(d, "build.make")
    if not os.path.isfile(paths):
        return files, folders, ["%s: no %s (derive needs the Makefile generator)" % (target["name"], paths)]
    for name in ("build.make", "flags.make", "link.txt"):
        f = os.path.join(d, name)
        if not os.path.isfile(f):
            continue
        for line in open(f, encoding="utf-8", errors="replace"):
            if line.startswith("#") or re.match(r"(CMAKE_SOURCE_DIR|CMAKE_BINARY_DIR|CMAKE_COMMAND|RM|EQUALS|SHELL) = ",
                                                line):
                continue   # the generator's own variables (the source folder, cmake itself)
            outside = lambda x: not (os.path.normpath(x) == build or os.path.normpath(x).startswith(build + os.sep))
            found = [m.group(0) for m in pat.finditer(line) if outside(m.group(0))]
            if not found:
                continue
            if name == "build.make" and line.startswith("\t") and not HOUSEKEEPING.search(line):
                cmd = line.split("&&", 1)[1] if line.lstrip().startswith("cd ") and "&&" in line else line
                rels = [os.path.relpath(os.path.normpath(x), src) for x in pat.findall(cmd) if outside(x)]
                if not rels:
                    continue   # names only the build folder (beside the source in CI: CMake's own scripts)
                script = next((r for r in rels if r in BUILD_SCRIPTS), None)
                if script is None:
                    problems.append("%s: a build-time command names %s and runs no script of BUILD_SCRIPTS: "
                                    "state what it reads there (%s)" % (target["name"], rels[0] if rels else
                                                                        os.path.relpath(found[0], src),
                                                                        " ".join(line.split())[:200]))
                    continue
                entry = BUILD_SCRIPTS[script]
                files.add(script)
                folders.update(entry["reads"])
                for x in pat.findall(cmd):
                    if outside(x):
                        take(x, entry["folder_args"])
                continue
            # A compile or CMake's housekeeping (cmake_depends names the source folder): files only.
            housekeeping = name == "build.make" and line.startswith("\t")
            for x in found:
                take(x, not housekeeping, below=False)
    return files, folders, problems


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
        return sorted(set(mod.TARGETS))
    return sorted(set(re.findall(r'"--target",\s*"([^"]+)"', text)))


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
    for kind in ("codemodel-v2", "cmakeFiles-v1"):
        open(os.path.join(q, kind), "w").close()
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


def tracked(src):
    """Every file git tracks in SOURCE-DIR (the derivation needs the folders that exist)."""
    r = subprocess.run(["git", "-C", src, "ls-files"], capture_output=True, text=True)
    if r.returncode != 0 or not r.stdout.strip():
        sys.exit("git ls-files failed in %s: the scope needs the tracked files" % src)
    return r.stdout.splitlines()


def classifier(src):
    """tools/ci-changes.py of SOURCE-DIR, for its rules (run_all, DOCS)."""
    spec = importlib.util.spec_from_file_location("ci_changes", os.path.join(src, "tools", "ci-changes.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def code_text(path):
    """The part of a tools/ file that can name another file at run time: for Python, its names and its
    string literals other than docstrings (comments and docstrings dropped); for a shell script, its lines
    less comment lines; for anything else (data: .txt, .json), nothing."""
    import io
    import tokenize
    try:
        text = open(path, encoding="utf-8", errors="replace").read()
    except OSError:
        return ""
    if path.endswith(".py") or text.startswith("#!/usr/bin/env python"):
        keep, prev = [], tokenize.NEWLINE
        words = {tokenize.NAME, tokenize.STRING, getattr(tokenize, "FSTRING_MIDDLE", tokenize.STRING)}
        statement_start = (tokenize.NEWLINE, tokenize.NL, tokenize.INDENT, tokenize.DEDENT, tokenize.ENCODING)
        try:
            for tok in tokenize.generate_tokens(io.StringIO(text).readline):
                docstring = tok.type == tokenize.STRING and prev in statement_start
                if tok.type in words and not docstring:
                    keep.append(tok.string)
                if tok.type not in (tokenize.COMMENT, tokenize.NL):
                    prev = tok.type
        except (tokenize.TokenError, SyntaxError):
            return text   # unreadable as Python: every word counts
        return "\n".join(keep)
    if path.endswith(".sh") or text.startswith("#!"):
        return "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("#"))
    return ""


def tool_closure(src, seeds, files):
    """The tracked tools/ files the SEEDS depend on: every tools/ file whose name (or, for a Python module,
    whose module name as a word) appears in the code of a seed or of a file already found (code_text: names
    and string literals, not comments or docstrings), followed to the end."""
    tools = [p for p in files if p.startswith("tools/")]
    found, todo, seen = set(), list(seeds), set()
    while todo:
        p = todo.pop()
        if p in seen:
            continue
        seen.add(p)
        if p.startswith("tools/"):
            found.add(p)
        text = code_text(os.path.join(src, p))
        for t in tools:
            if t in seen:
                continue
            name = os.path.basename(t)
            stem = name[:-3] if name.endswith(".py") else None
            if name in text or (stem and stem.isidentifier() and re.search(r"\b%s\b" % re.escape(stem), text)):
                todo.append(t)
    return found


def derive(src, deps=None):
    """{suite: {"folders": [...], "files": [...]}, "none": {...}}, from CMake's target graph.

    A suite's folders: the folders of every file its test targets compile or include, of the files its tool
    hands its tests and of the tool's Python tests, every folder of the include folders of those targets
    (and their subfolders: a header added there could be found first by an #include), and its mutant list's
    folder and the list's .d folder. Its files: the tools/ files its tool, its mutants' tools/ targets and its
    Python tests name (tools/ is matched file by file, never as a folder), and the files CMake reads while
    configuring that are not CMake code (CMake code runs every suite). "none": the tracked folders outside
    docs/, spec/, specs/, tools/ and .github/ that no suite needs, and the tools/ files no suite needs and
    that do not run every suite: a change there runs no suite. A changed file in none of these lists runs
    every suite (tools/ci-changes.py), so a new folder or tool is never skipped by mistake."""
    src = os.path.realpath(src)
    cc = classifier(src)
    files_all = tracked(src)
    folders_all = sorted({folder(p) for p in files_all})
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
            cf = json.load(open(os.path.join(reply, index["reply"]["cmakeFiles-v1"]["jsonFile"])))
            targets = {}
            for t in cm["configurations"][0]["targets"]:
                targets[t["id"]] = json.load(open(os.path.join(reply, t["jsonFile"])))
            by_name = {t["name"]: tid for tid, t in targets.items()}
            files, missing, generated, cands = set(), [], set(), set()
            todo = []
            for name in suite_targets(src, suite):
                if name not in by_name:
                    missing.append(name)
                else:
                    todo.append(by_name[name])
            if missing:
                sys.exit("%s: the tool builds targets CMake does not define: %s" % (suite, " ".join(missing)))
            seen, build_files, build_folders, problems = set(), set(), set(), []
            while todo:
                tid = todo.pop()
                if tid in seen:
                    continue
                seen.add(tid)
                t = targets[tid]
                todo += [d["id"] for d in t.get("dependencies", [])]
                incs = [i["path"] for g in t.get("compileGroups", []) for i in g.get("includes", [])]
                bf, bd, bp = build_inputs(src, build, t, set(files_all))
                build_files |= bf
                build_folders |= bd
                problems += bp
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
                    follow(os.path.realpath(p), incs, files, cands)
            if problems:
                sys.exit("%s: build inputs this tool does not know:\n  %s" % (suite, "\n  ".join(sorted(set(problems)))))
            rels = repo_paths(files, src, deps)
            rels |= {r for r in build_files if not cc.mutant_run_all(r)}
            rels.update(SUITES[suite]["runtime"])
            rels.update(tool_python_tests(src, suite))
            # Every folder an #include of those files was looked up in, up to where it was found: a header
            # added there would be compiled in instead (repository folders only).
            incfolders = {folder(c) for c in repo_paths(cands, src, deps)}
            # Files CMake read while configuring (configure_file inputs, file(READ), ...), not CMake code.
            inputs = set()
            for i in cf.get("inputs", []):
                if i.get("isCMake") or i.get("isExternal") or i.get("isGenerated"):
                    continue
                p = i["path"] if os.path.isabs(i["path"]) else os.path.join(src, i["path"])
                inputs |= repo_paths({os.path.realpath(p)}, src, deps)
            inputs = {p for p in inputs if not cc.mutant_run_all(p)}
            lst = SUITES[suite]["list"]
            seeds = {SUITES[suite]["tool"], lst} | set(tool_python_tests(src, suite))
            seeds |= {p for p in mutant_files(src, suite) if p.startswith("tools/")}
            seeds |= {p for p in files_all if p.startswith(lst[:-len(".txt")] + ".d/")}
            tool_files = tool_closure(src, seeds, files_all)
            tool_files = {p for p in tool_files if not cc.mutant_run_all(p)}
            fold = {folder(r) for r in rels if not r.startswith("tools/")} | generated | incfolders | build_folders
            fold |= {folder(lst), lst[:-len(".txt")] + ".d/"}
            fold = {f for f in fold if not f.startswith(("tools/", ".github/"))}
            fls = {r for r in rels | inputs if r.startswith("tools/")} | tool_files | inputs
            out[suite] = {"folders": sorted(fold), "files": sorted(fls)}
        used_folders = set().union(*(set(v["folders"]) for v in out.values()))
        used_files = set().union(*(set(v["files"]) for v in out.values()))
        none_folders = sorted(f for f in folders_all
                              if f and f not in used_folders and not f.startswith(("tools/", ".github/"))
                              and not cc.DOCS.search(f) and not cc.mutant_run_all(f + "x.c"))
        none_files = sorted(p for p in files_all
                            if p.startswith("tools/") and p not in used_files and not cc.mutant_run_all(p))
        out["none"] = {"folders": none_folders, "files": none_files}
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


def follow(path, incs, files, cands=None):
    """PATH and every header it includes, resolved against its folder then INCS, followed to the end. CANDS,
    if given, gets every path an #include was looked up at up to the one found (all of them when none was):
    a file added at one of those paths would be compiled in instead, so their folders are in the scope."""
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
                if cands is not None:
                    cands.add(cand)
                if os.path.isfile(cand):
                    todo.append(cand)
                    break


def load_scope(path=SCOPE_FILE):
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    return data


# The source roots whose every tracked file must sit in a folder of some suite's scope or of "none" (a new
# folder there fails CTest ci_mutant_scope and ci_changes until the scope file is derived again; until then
# a change in it runs every suite).
ROOTS = ("core/", "signer/", "wallet/", "ports/", "program/")


def unmapped(data, files, run_all):
    """The tracked FILES under ROOTS whose folder is in no suite's folders and not in none's, less those
    RUN_ALL(path) says run every suite (imported and vendored code)."""
    known = set(data["none"]["folders"])
    for s in SUITES:
        known |= set(data["suites"][s]["folders"])
    return sorted(p for p in files if p.startswith(ROOTS) and folder(p) not in known and not run_all(p))


def check(src, deps):
    src = os.path.realpath(src)
    data = load_scope(os.path.join(src, "tools", "mutant-scope.json"))
    bad = []
    for suite in SUITES:
        committed = data["suites"][suite]
        if sorted(committed["targets"]) != suite_targets(src, suite):
            bad.append("%s: the scope file's targets %s are not the tool's %s"
                       % (suite, committed["targets"], suite_targets(src, suite)))
        text = tool_text(src, suite)
        for opt in SUITES[suite]["configure"]:
            if '"%s"' % opt not in text:
                bad.append("%s: the tool no longer configures with %s; update SUITES" % (suite, opt))
        if len(re.findall(r'"-D[A-Z0-9_]+=', text)) != len(SUITES[suite]["configure"]):
            bad.append("%s: the tool's configure options are not exactly %s; update SUITES"
                       % (suite, SUITES[suite]["configure"]))
        for p in tool_runtime_inputs(src, suite):
            if folder(p) not in committed["folders"]:
                bad.append("%s: the tool hands its tests %s, outside the scope" % (suite, p))
    for p in unmapped(data, tracked(src), classifier(src).mutant_run_all):
        bad.append("%s is in no suite's folders and not in none's" % p)
    got = derive(src, deps)
    for suite in SUITES:
        committed = data["suites"][suite]
        for f in got[suite]["folders"]:
            if f not in committed["folders"]:
                bad.append("%s: %s is a dependency of the suite but not in tools/mutant-scope.json" % (suite, f))
            if f in data["none"]["folders"]:
                bad.append("%s: %s is a dependency of the suite but listed as needed by none" % (suite, f))
        for p in got[suite]["files"]:
            if p not in committed["files"] and (p.startswith("tools/") or folder(p) not in committed["folders"]):
                bad.append("%s: %s is a dependency of the suite but not in tools/mutant-scope.json" % (suite, p))
            if p in data["none"]["files"]:
                bad.append("%s: %s is a dependency of the suite but listed as needed by none" % (suite, p))
    for b in bad:
        print("FAIL " + b)
    if bad:
        print("refresh: python3 -I tools/ci-mutant-scope.py derive . --write")
        return 1
    print("ok   every suite's derived dependencies are in tools/mutant-scope.json (%s; none: %d folders, %d files)"
          % (", ".join("%s: %d folders, %d files" % (s, len(data["suites"][s]["folders"]),
                                                      len(data["suites"][s]["files"])) for s in SUITES),
             len(data["none"]["folders"]), len(data["none"]["files"])))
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
                       "Each suite's folders: what its test targets compile and include (with every folder "
                       "under their include folders), what its tool hands its tests, its mutant list's folders; "
                       "its files: the tools/ files its run names and the non-CMake files CMake reads. none: "
                       "the folders and tools/ files no suite needs. A changed file in none of these runs "
                       "every suite. docs/notes/ci.md, \"Path-scoped mutation suites\".",
            "suites": {s: {"targets": suite_targets(src, s), "folders": got[s]["folders"],
                           "files": got[s]["files"]} for s in SUITES},
            "none": got["none"]}
    text = json.dumps(data, indent=1, sort_keys=True) + "\n"
    if "--write" in argv:
        with open(os.path.join(src, "tools", "mutant-scope.json"), "w", encoding="utf-8") as f:
            f.write(text)
    sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
