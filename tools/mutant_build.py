"""What a mutation runner needs built, read from the CMake registration of a
configured build (never from a hand-kept table).

Every runner with a mutant list (tools/mutate-*.py) declares
build_needs(FILE, reg): the CMake targets a mutant of FILE needs built, where
reg is a Registry of the build it runs in. A runner derives them from the
tests it names for FILE (the programs it runs, the objects or link lines it
links, the sources it compiles), never from a list of targets of its own;
tests/tools/test_deep_checks_targets.py checks every runner's against what
the registration says those tests need, independently of build_needs.

Registry(BUILD) reads:
  - CMake's file API code model (BUILD/.cmake/api/v1/reply): every target,
    its type, the files it makes (artifacts), its sources and the targets it
    depends on. The top CMakeLists.txt asks for it (cmake_file_api, CMake
    3.27 and later); request() asks for it before a configure, and Registry
    re-runs cmake on BUILD once if no reply is there (an older CMake);
  - the CTest files CMake wrote (BUILD/**/CTestTestfile.cmake): every test,
    its command and its labels, as add_test registered them.

Standard library only.
"""
import glob
import json
import os
import re
import subprocess
import sys

QUERY = os.path.join(".cmake", "api", "v1", "query", "codemodel-v2")
REPLY = os.path.join(".cmake", "api", "v1", "reply")


def request(build):
    """Ask CMake for the code model of BUILD (before it is configured)."""
    path = os.path.join(build, QUERY)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "a").close()


def configure(src, build, args, run=None):
    """Configure SRC in BUILD with the code model asked for. RUN(cmd) -> exit
    code (default: subprocess, output discarded). Returns the exit code."""
    request(build)
    cmd = ["cmake", "-S", src, "-B", build] + list(args)
    if run:
        return run(cmd)
    return subprocess.call(cmd, stdout=subprocess.DEVNULL)


def _cmake_words(text):
    """The arguments of one CMake command call, as CTestTestfile.cmake writes
    them: "quoted", [=[bracketed]=] or bare words."""
    out, i = [], 0
    while i < len(text):
        c = text[i]
        if c.isspace():
            i += 1
        elif c == '"':
            j, w = i + 1, []
            while j < len(text) and text[j] != '"':
                if text[j] == "\\" and j + 1 < len(text):
                    w.append(text[j + 1])
                    j += 2
                else:
                    w.append(text[j])
                    j += 1
            out.append("".join(w))
            i = j + 1
        elif text.startswith("[", i) and re.match(r"\[=*\[", text[i:]):
            eq = re.match(r"\[(=*)\[", text[i:]).group(1)
            end = text.index("]%s]" % eq, i)
            out.append(text[i + len(eq) + 2:end])
            i = end + len(eq) + 2
        else:
            j = i
            while j < len(text) and not text[j].isspace():
                j += 1
            out.append(text[i:j])
            i = j
    return out


def _calls(text, name):
    """The argument text of every NAME( ... ) call in TEXT (quotes and
    brackets respected)."""
    out = []
    for m in re.finditer(r"^%s\(" % re.escape(name), text, re.M):
        i, depth, quote = m.end(), 1, False
        while i < len(text) and depth:
            c = text[i]
            if quote:
                if c == "\\":
                    i += 1
                elif c == '"':
                    quote = False
            elif c == '"':
                quote = True
            elif c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
            i += 1
        out.append(text[m.end():i - 1])
    return out


class Registry:
    """The targets and tests of the configured build BUILD."""

    def __init__(self, build, rerun=True):
        if not build:   # an empty path would be the working folder: never configure the source tree in place
            raise SystemExit("NOT BUILT: no build directory given")
        self.build = os.path.abspath(build)
        index = self._index()
        if index is None and rerun:
            request(self.build)
            subprocess.call(["cmake", self.build], stdout=subprocess.DEVNULL)
            index = self._index()
        if index is None:
            raise SystemExit("NOT BUILT: %s has no CMake code model (configure it with tools/mutant_build.py "
                             "request(), or CMake 3.27 or later)" % self.build)
        reply = os.path.join(self.build, REPLY)
        with open(os.path.join(reply, index)) as f:
            idx = json.load(f)
        cm = None
        for r in idx.get("objects", []):
            if r.get("kind") == "codemodel":
                cm = r["jsonFile"]
        if not cm:
            raise SystemExit("NOT BUILT: %s: the CMake reply has no code model" % self.build)
        with open(os.path.join(reply, cm)) as f:
            model = json.load(f)
        self.source = os.path.abspath(model["paths"]["source"])
        cfg = model["configurations"][0]
        ids = {}
        self.targets = {}
        for t in cfg["targets"]:
            with open(os.path.join(reply, t["jsonFile"])) as f:
                tj = json.load(f)
            ids[tj["id"]] = tj["name"]
            self.targets[tj["name"]] = tj
        self.artifact = {}
        for name, tj in self.targets.items():
            tj["deps"] = [ids[d["id"]] for d in tj.get("dependencies", []) if d["id"] in ids]
            for a in tj.get("artifacts", []):
                self.artifact[self._abs(a["path"], self.build)] = name
        self.tests = self._tests()

    def _index(self):
        files = sorted(glob.glob(os.path.join(self.build, REPLY, "index-*.json")))
        return os.path.basename(files[-1]) if files else None

    @staticmethod
    def _abs(path, base):
        return os.path.normpath(path if os.path.isabs(path) else os.path.join(base, path))

    def _tests(self):
        out = {}
        for f in glob.glob(os.path.join(self.build, "**", "CTestTestfile.cmake"), recursive=True):
            if os.sep + "_deps" + os.sep in f:
                continue
            with open(f, errors="replace") as fh:
                text = fh.read()
            for args in _calls(text, "add_test"):
                w = _cmake_words(args)
                if w and w[0] not in out:
                    out[w[0]] = {"argv": w[1:], "labels": [], "dir": os.path.dirname(f)}
            for args in _calls(text, "set_tests_properties"):
                w = _cmake_words(args)
                if "PROPERTIES" not in w:
                    continue
                k = w.index("PROPERTIES")
                props = dict(zip(w[k + 1::2], w[k + 2::2]))
                for name in w[:k]:
                    if name in out:
                        if "LABELS" in props:
                            out[name]["labels"] = [x for x in props["LABELS"].split(";") if x]
                        if "WORKING_DIRECTORY" in props:
                            out[name]["dir"] = props["WORKING_DIRECTORY"]
                        if "ENVIRONMENT" in props:
                            out[name]["env"] = [x for x in props["ENVIRONMENT"].split(";") if x]
        return out

    # --- targets ---------------------------------------------------------------

    def has(self, target):
        return target in self.targets

    def path(self, target):
        """The file TARGET makes (its first artifact), absolute."""
        tj = self.targets.get(target)
        if not tj or not tj.get("artifacts"):
            raise SystemExit("NOT BUILT: no CMake target %r makes a file in %s" % (target, self.build))
        return self._abs(tj["artifacts"][0]["path"], self.build)

    def objects(self, target):
        """The object files of the OBJECT library TARGET, absolute."""
        tj = self.targets.get(target)
        if not tj:
            raise SystemExit("NOT BUILT: no CMake target %r in %s" % (target, self.build))
        return [self._abs(a["path"], self.build) for a in tj.get("artifacts", [])]

    def target_of(self, path):
        """The target that makes PATH (an absolute path in the build): the
        target whose artifact it is, or whose CMakeFiles/TARGET.dir/ holds it
        (its objects, link line, flags); else None."""
        p = os.path.normpath(os.path.abspath(path))
        if p in self.artifact:
            return self.artifact[p]
        m = re.search(r"/CMakeFiles/([^/]+)\.dir/", p)
        if m and self.in_build(p) and m.group(1) in self.targets:
            return m.group(1)
        return None

    def in_build(self, path):
        """Whether PATH, an absolute path, is in the build (a bare program
        name such as "sh" is not a path)."""
        return os.path.isabs(path) and os.path.normpath(path).startswith(self.build + os.sep)

    def targets_of_argv(self, argv, what):
        """The targets that make the files ARGV (a command) runs or takes, in
        order: its program, when that is in the build, must be one target's
        file, or the run stops (SystemExit, a NOT BUILT line; WHAT names who
        needs it); another argument in the build that no target makes is an
        output or scratch path, not a need."""
        return self.targets_of_paths(argv[:1], what) + [
            t for t in self.targets_of_paths(argv[1:], what, strict=False) if t != self.target_of(argv[0])]

    def targets_of_paths(self, paths, what, strict=True):
        """The targets that make PATHS (files in the build; other paths are
        ignored), in order. STRICT: a path in the build that no target makes
        stops the run (SystemExit, a NOT BUILT line): WHAT names who needs it."""
        out = []
        for p in paths:
            if not isinstance(p, str) or not self.in_build(p):
                continue
            t = self.target_of(p)
            if t is None and not strict:
                continue
            if t is None:
                raise SystemExit("NOT BUILT: %s needs %s, which no CMake target of %s makes" % (what, p, self.build))
            if t not in out:
                out.append(t)
        return out

    def closure(self, target):
        """TARGET and every target it depends on, transitively, in order."""
        out, todo = [], [target]
        while todo:
            t = todo.pop(0)
            if t in out:
                continue
            if t not in self.targets:
                raise SystemExit("NOT BUILT: no CMake target %r in %s" % (t, self.build))
            out.append(t)
            todo += self.targets[t]["deps"]
        return out

    def sources(self, target, deps=True, under=None):
        """The C sources (relative to the source tree) TARGET compiles, and,
        with DEPS, those of the libraries of this tree it depends on,
        transitively; UNDER: only those under these folders. In order, each
        once."""
        out = []
        for t in (self.closure(target) if deps else [target]):
            tj = self.targets[t]
            if tj.get("type") not in ("EXECUTABLE", "STATIC_LIBRARY", "OBJECT_LIBRARY", "SHARED_LIBRARY"):
                continue
            for s in tj.get("sources", []):
                full = self._abs(s["path"], self.source)
                if not full.endswith(".c") or not full.startswith(self.source + os.sep) or self.in_build(full):
                    continue
                rel = os.path.relpath(full, self.source)
                if under and not any(rel == u or rel.startswith(u.rstrip("/") + "/") for u in under):
                    continue
                if rel not in out:
                    out.append(rel)
        return out

    def link_inputs(self, target):
        """The libraries TARGET's link line takes, in order, as CMake writes
        them (role "libraries"): absolute paths for files, "-l..." and other
        flags as they are."""
        tj = self.targets[target]
        base = os.path.join(self.build, tj.get("paths", {}).get("build", "."))
        out = []
        for f in tj.get("link", {}).get("commandFragments", []):
            if f.get("role") != "libraries":
                continue
            for w in f["fragment"].split():
                out.append(w if w.startswith("-") else self._abs(w, base))
        return out

    def includes(self, target):
        """TARGET's include folders for its C sources, absolute, in order."""
        out = []
        for cg in self.targets[target].get("compileGroups", []):
            for i in cg.get("includes", []):
                if i["path"] not in out:
                    out.append(i["path"])
        return out

    def defines(self, target):
        """TARGET's preprocessor definitions for its C sources ("NAME" or
        "NAME=VALUE"), in order."""
        out = []
        for cg in self.targets[target].get("compileGroups", []):
            for d in cg.get("defines", []):
                if d["define"] not in out:
                    out.append(d["define"])
        return out

    def program(self, test):
        """The target whose file the registered TEST runs (its argv[0])."""
        argv = self.test(test)["argv"]
        t = self.target_of(argv[0]) if argv else None
        if t is None:
            raise SystemExit("NOT BUILT: the test %s runs %r, which no CMake target makes" % (test, argv[:1]))
        return t

    # --- tests -----------------------------------------------------------------

    def test(self, name):
        """The registered test NAME: {"argv", "labels", "dir"}."""
        if name not in self.tests:
            raise SystemExit("NOT BUILT: no CTest test %r is registered in %s" % (name, self.build))
        return self.tests[name]

    def labelled(self, label):
        """The names of the tests registered with LABEL, in name order."""
        return sorted(n for n, t in self.tests.items() if label in t["labels"])

    def targets_of_tests(self, names):
        """The targets whose files the commands of the tests NAMES run or take."""
        out = []
        for n in names:
            for t in self.targets_of_argv(self.test(n)["argv"], "test " + n):
                if t not in out:
                    out.append(t)
        return out


def union(mod, files, reg):
    """The union, in order, of MOD.build_needs(FILE, REG) over FILES."""
    out = []
    for f in files:
        for t in mod.build_needs(f, reg):
            if t not in out:
                out.append(t)
    return out


def missing(reg, targets):
    """The files of TARGETS that are not there (a target the build did not
    make)."""
    out = []
    for t in targets:
        tj = reg.targets.get(t)
        if tj is None:
            out.append(t)
            continue
        for a in tj.get("artifacts", []):
            p = reg._abs(a["path"], reg.build)
            if not os.path.exists(p):
                out.append(p)
    return out


if __name__ == "__main__":
    # tools/mutant_build.py BUILD TEST...: the targets those tests need.
    r = Registry(sys.argv[1])
    print(" ".join(r.targets_of_tests(sys.argv[2:])))
