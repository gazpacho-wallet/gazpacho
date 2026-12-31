#!/usr/bin/env python3
"""A test registered under if(VAR) must not come before the find_program(VAR ...) that sets VAR.

CMake caches what find_program finds. A test under `if(GZ_PYTHON3)` that the root CMakeLists.txt reaches before
the first `find_program(GZ_PYTHON3 python3)` is therefore missing on a first configure and there on every later
one: a builder's folder has it, CI (which configures once) never runs it, and nothing looks wrong.

This walks the CMakeLists.txt files in the order CMake reads them (add_subdirectory is followed where it stands;
the bodies of function() and macro() are skipped, they run where they are called) and reports every if() that
tests a find_program variable before any find_program of that variable has been read.

usage: tools/check-first-configure.py [SOURCE-DIR]
       tools/check-first-configure.py --self-test
Exit 0: none. Exit 1: findings, one a line.
"""
import os
import re
import shutil
import sys
import tempfile

FIND = re.compile(r"^\s*find_program\(\s*([A-Za-z0-9_]+)")
SUB = re.compile(r"^\s*add_subdirectory\(\s*([^\s)]+)")
IF = re.compile(r"^\s*(?:if|elseif)\s*\((.*)\)\s*(?:#.*)?$")
OPEN = re.compile(r"^\s*(function|macro)\s*\(")
CLOSE = re.compile(r"^\s*(endfunction|endmacro)\s*\(")
WORD = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")


def lines_of(path):
    with open(path, encoding="utf-8") as f:
        return f.read().splitlines()


def names(root, rel="CMakeLists.txt", seen=None):
    """Every variable some find_program of the tree sets."""
    seen = set() if seen is None else seen
    out = set()
    path = os.path.join(root, rel)
    if path in seen or not os.path.isfile(path):
        return out
    seen.add(path)
    for line in lines_of(path):
        m = FIND.match(line)
        if m:
            out.add(m.group(1))
        m = SUB.match(line)
        if m and "$" not in m.group(1):
            out |= names(root, os.path.join(os.path.dirname(rel), m.group(1), "CMakeLists.txt"), seen)
    return out


def walk(root, rel, known, found, problems, seen):
    path = os.path.join(root, rel)
    if path in seen or not os.path.isfile(path):
        return
    seen.add(path)
    depth = 0
    for no, line in enumerate(lines_of(path), 1):
        if OPEN.match(line):
            depth += 1
            continue
        if CLOSE.match(line):
            depth = max(0, depth - 1)
            continue
        if depth:
            continue
        m = FIND.match(line)
        if m:
            found.add(m.group(1))
            continue
        m = IF.match(line)
        if m:
            for w in WORD.findall(m.group(1)):
                if w in known and w not in found:
                    problems.append("%s:%d: if(%s) is read before any find_program(%s ...): the test under it is "
                                    "missing on a first configure" % (rel, no, w, w))
            continue
        m = SUB.match(line)
        if m and "$" not in m.group(1):
            walk(root, os.path.join(os.path.dirname(rel), m.group(1), "CMakeLists.txt"), known, found, problems, seen)


def check(root):
    problems = []
    walk(root, "CMakeLists.txt", names(root), set(), problems, set())
    return problems


def self_test():
    def tree(files):
        d = tempfile.mkdtemp(prefix="first-configure-")
        for rel, text in files.items():
            p = os.path.join(d, rel)
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, "w", encoding="utf-8") as f:
                f.write(text)
        return d

    sub = "find_program(PY python3)\nif(PY)\n  add_test(NAME b COMMAND ${PY} b.py)\nendif()\n"
    late = tree({"CMakeLists.txt": "if(PY)\n  add_test(NAME a COMMAND ${PY} a.py)\nendif()\nadd_subdirectory(sub)\n",
                 "sub/CMakeLists.txt": sub})
    good = tree({"CMakeLists.txt": "find_program(PY python3)\nif(PY)\n  add_test(NAME a COMMAND ${PY} a.py)\nendif()\n"
                                   "add_subdirectory(sub)\n", "sub/CMakeLists.txt": sub})
    func = tree({"CMakeLists.txt": "function(f)\n  if(PY)\n  endif()\nendfunction()\nadd_subdirectory(sub)\nf()\n",
                 "sub/CMakeLists.txt": sub})
    other = tree({"CMakeLists.txt": "if(NOT OTHER)\nendif()\nadd_subdirectory(sub)\nif(PY AND X)\nendif()\n",
                  "sub/CMakeLists.txt": sub})
    ok = True
    got = check(late)
    if len(got) != 1 or not got[0].startswith("CMakeLists.txt:1:"):
        print("self-test: a test before its find_program was not reported: %r" % got)
        ok = False
    for name, d in (("found first", good), ("in a function's body", func), ("after the subdirectory found it", other)):
        got = check(d)
        if got:
            print("self-test: %s was reported: %r" % (name, got))
            ok = False
    for d in (late, good, func, other):
        shutil.rmtree(d, ignore_errors=True)
    print("self-test: %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


def main():
    if sys.argv[1:2] == ["--self-test"]:
        return self_test()
    root = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    problems = check(root)
    for p in problems:
        print(p)
    print("check-first-configure: %d finding(s)" % len(problems))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
