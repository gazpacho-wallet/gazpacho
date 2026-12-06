#!/usr/bin/env python3
"""T14, program_no_probes (contract-v2.md section 14).

    python3 -I no_probes.py SOURCE_DIR

The program builds against main's core only: no core probe (GZP_CORE_*) is
left in program/ or tests/program/, and no source anywhere names the
withdrawn GZ_RANDOM_OTHER. Exits 1 and lists every finding otherwise.

What is scanned: the files git tracks, when SOURCE_DIR is the top of a git
work tree (so a copy left in the working tree, such as a mutation run's
.work/, or a build folder, is not the source and is not read); otherwise, as
in a copy without .git, every file under SOURCE_DIR except .git, .work and
build folders. Either way docs/ and core/superscalar/ (imported byte for
byte) are left out.
"""
import os
import re
import subprocess
import sys

PROBE = re.compile(r"\bGZP_CORE_[A-Z_]+")
OLD = re.compile(r"\bGZ_RANDOM_OTHER\b")
CODE = (".c", ".h", ".txt", ".cmake", ".py", ".sh")
SKIP_DIRS = {".git", ".work", "core/superscalar", "docs"}


def skipped(rel):
    """1 if REL (a file's path from the root, with /) lies in a folder that is not scanned."""
    parts = rel.split("/")[:-1]
    for i, d in enumerate(parts):
        if "/".join(parts[:i + 1]) in SKIP_DIRS or d.startswith("build"):
            return True
    return False


def tracked(root):
    """The files git tracks under ROOT, if ROOT is the top of a git work tree; None otherwise (no git, not a
    work tree, or ROOT is a folder inside another work tree, whose own files git would not list)."""
    try:
        top = subprocess.run(["git", "-C", root, "rev-parse", "--show-toplevel"], capture_output=True, check=True)
        if os.path.realpath(top.stdout.decode("utf-8", "replace").strip()) != os.path.realpath(root):
            return None
        out = subprocess.run(["git", "-C", root, "ls-files", "-z"], capture_output=True, check=True).stdout
    except (OSError, subprocess.CalledProcessError):
        return None
    return [p for p in out.decode("utf-8", "replace").split("\0") if p]


def walked(root):
    files = []
    for dirpath, dirnames, names in os.walk(root):
        rel = os.path.relpath(dirpath, root).replace(os.sep, "/")
        dirnames[:] = [d for d in dirnames
                       if (d if rel == "." else rel + "/" + d) not in SKIP_DIRS and not d.startswith("build")]
        for f in names:
            files.append(os.path.relpath(os.path.join(dirpath, f), root).replace(os.sep, "/"))
    return files


def main():
    root = os.path.abspath(sys.argv[1])
    me = os.path.abspath(__file__)
    found = []
    files = tracked(root)
    how = "tracked files"
    if files is None:
        files, how = walked(root), "every file (no git work tree)"
    for relf in sorted(files):
        f = relf.rsplit("/", 1)[-1]
        path = os.path.join(root, relf)
        if skipped(relf) or not f.endswith(CODE) and f != "CMakeLists.txt" or os.path.abspath(path) == me:
            continue
        try:
            text = open(path, encoding="utf-8", errors="replace").read()
        except OSError:
            continue
        for n, line in enumerate(text.splitlines(), 1):
            if OLD.search(line):
                found.append("%s:%d: GZ_RANDOM_OTHER" % (relf, n))
            if relf.startswith(("program/", "tests/program/")) and PROBE.search(line):
                found.append("%s:%d: core probe %s" % (relf, n, PROBE.search(line).group(0)))
    for f in found:
        print("FOUND " + f)
    if found:
        print("FAIL: %d finding(s) in %d %s" % (len(found), len(files), how))
        return 1
    print("PASS: no core probes, no GZ_RANDOM_OTHER (%d %s)" % (len(files), how))
    return 0


if __name__ == "__main__":
    sys.exit(main())
