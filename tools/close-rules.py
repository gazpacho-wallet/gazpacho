#!/usr/bin/env python3
"""Rule switch-offs and mutants of the cooperative close's library (core/close).

usage:
  close-rules.py check SRC                 every entry of the list applies: OLD occurs exactly once in its
                                           file, on the line carrying its marker (no build)
  close-rules.py run SRC BUILD [NAME...]   each entry (or those named) applied in turn: the close's tests
                                           rebuilt in BUILD and run; each must fail

The list is tests/close/close_mutants.txt, one entry a line:

    NAME ## FILE ## OLD ## NEW

FILE is relative to core/close. The marker is RULE-CLOSE:<NAME up to the first "/">, on a line OLD covers.
In OLD and NEW, \\n stands for a newline. SRC is a checkout and BUILD a configured CMake build of it: each
entry is written into SRC, the targets below are rebuilt and run, and the file is put back (wrong versions
live only here, never in the library). Every entry must be killed: the run exits 1 if one survives, does not
compile, or does not apply. GZ_RUN_WRAP, if set, is a command prefix (split on spaces) put before every
build, e.g. the server's load gate (the tests themselves take well under a second each). Standard library
only.
"""
import os
import re
import subprocess
import sys
import time
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402

LIST = "tests/close/close_mutants.txt"
BASE = "core/close"
TARGETS = ["test_close", "test_close_member", "test_close_round"]
TESTS = ["core/close/test_close", "core/close/test_close_member", "test_close_round"]
WRAP = os.environ.get("GZ_RUN_WRAP", "").split()
NL = "\\n"


def load(src):
    out = []
    for where, line in mutant_lists.lines(os.path.join(src, LIST)):
        line = line.rstrip("\n")
        if not line.strip() or line.startswith("#"):
            continue
        part = line.split(" ## ")
        if len(part) != 4:
            out.append(dict(name=part[0].strip(), error="%s: expected NAME ## FILE ## OLD ## NEW" % where))
            continue
        name, path, old, new = part
        out.append(dict(name=name.strip(), path=os.path.join(BASE, path.strip()),
                        old=old.replace(NL, "\n"), new=new.replace(NL, "\n")))
    return out


def applies(src, m):
    """None if entry m applies, else why not."""
    if "error" in m:
        return m["error"]
    try:
        text = open(os.path.join(src, m["path"]), encoding="utf-8").read()
    except OSError as e:
        return "cannot read %s: %s" % (m["path"], e.strerror)
    if not m["old"] or m["old"] == m["new"]:
        return "OLD empty or equal to NEW"
    n = text.count(m["old"])
    if n != 1:
        return "OLD occurs %d times in %s, not once" % (n, m["path"])
    at = text.index(m["old"])
    first = text.rfind("\n", 0, at) + 1
    last = text.find("\n", at + len(m["old"]))
    covered = text[first:last if last >= 0 else len(text)]
    marker = "RULE-CLOSE:" + m["name"].split("/")[0]
    if not re.search(re.escape(marker) + r"\b", covered):
        return "OLD is not on the line of its marker %s" % marker
    return None


def check(src):
    bad, names = 0, set()
    entries = load(src)
    for m in entries:
        why = applies(src, m)
        if m["name"] in names:
            why = "the name is used twice"
        names.add(m["name"])
        if why:
            bad += 1
            print("%-32s NOT-APPLICABLE %s" % (m["name"], why))
    print("CHECK: %d entries, %d not applicable" % (len(entries), bad))
    return bad


def tests_fail(build):
    """The tests that fail (with their first failing check), or 'timeout'."""
    failed = []
    for t in TESTS:
        try:
            r = subprocess.run([os.path.join(build, t)], capture_output=True, timeout=1800, cwd=build)
        except subprocess.TimeoutExpired:
            failed.append(os.path.basename(t) + ":timeout")
            continue
        if r.returncode != 0:
            at = re.findall(r"FAIL \S*/(\w+\.c:\d+)", r.stdout.decode(errors="replace"))
            failed.append(os.path.basename(t) + (":" + at[0] if at else ""))
    return failed


def build_ok(build):
    b = subprocess.run(WRAP + ["cmake", "--build", build, "-j2", "--target"] + TARGETS, capture_output=True, timeout=3600)
    return b.returncode == 0


def run(src, build, names):
    entries = load(src)
    if names:
        entries = [m for m in entries if m["name"] in names]
        missing = set(names) - set(m["name"] for m in entries)
        for n in sorted(missing):
            print("%-32s NOT-APPLICABLE no such entry" % n)
        if missing:
            return 1
    if not build_ok(build):
        print("FAIL: the unmutated tests do not build")
        return 1
    base = tests_fail(build)
    if base:
        print("FAIL: the unmutated tests fail: %s" % ", ".join(base))
        return 1
    counts, start, bad = {}, time.time(), []
    for m in entries:
        why = applies(src, m)
        if why:
            res, info = "NOT-APPLICABLE", why
        else:
            path = os.path.join(src, m["path"])
            orig = open(path, encoding="utf-8").read()
            try:
                with open(path, "w", encoding="utf-8") as f:
                    f.write(orig.replace(m["old"], m["new"], 1))
                if not build_ok(build):
                    res, info = "NO-COMPILE", ""
                else:
                    failed = tests_fail(build)
                    res, info = ("KILLED", " ".join(failed)) if failed else ("SURVIVED", "")
            finally:
                with open(path, "w", encoding="utf-8") as f:
                    f.write(orig)
        counts[res] = counts.get(res, 0) + 1
        if res != "KILLED":
            bad.append(m["name"])
        print("%-32s %s %s" % (m["name"], res, info), flush=True)
    build_ok(build)   # leave the build matching the source
    print("SUMMARY: %s in %.0f s" % (counts, time.time() - start))
    for n in bad:
        print("NOT KILLED", n)
    return 1 if bad else 0


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ("check", "run") or (sys.argv[1] == "run" and len(sys.argv) < 4):
        sys.exit(__doc__)
    if sys.argv[1] == "check":
        sys.exit(1 if check(sys.argv[2]) else 0)
    sys.exit(run(sys.argv[2], sys.argv[3], sys.argv[4:]))


if __name__ == "__main__":
    main()
