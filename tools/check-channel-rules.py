#!/usr/bin/env python3
"""No two channel rules share a number (C365, C430).

    python3 -I tools/check-channel-rules.py [ROOT]

The rules a test switches off (core/channel/include/gazpacho/channel_rules.h,
GZ_CH_RULE_<NAME> = <id>) are numbered once, in merge order, and a number is
never reused. This check fails when:
  - two rules in the enum have the same id, or the same name;
  - an id is not a positive integer written out (no expressions, so a
    duplicate cannot hide behind arithmetic);
  - a rule-off build names an id no rule has: a `foreach(rule ...)` loop
    of a CMakeLists.txt that compiles with GZ_CH_RULE_OFF=${rule} (0 is the
    all-rules-on build and allowed), or `GZ_CH_RULE_OFF == <n>` /
    `GZ_CH_RULE(<n>)` in a C source or header.
Standard library only. Exit 0 when clean, 1 with one line per problem.
"""
import os
import re
import sys

HEADER = os.path.join("core", "channel", "include", "gazpacho", "channel_rules.h")
SKIP_DIRS = {".git", "_deps"}


def enum_rules(text):
    """[(name, id_text, line)] of every GZ_CH_RULE_<NAME> = ... in the enum."""
    body = re.search(r"enum\s*\{(.*?)\}", text, re.S)
    if body is None:
        return None
    start = text[:body.start(1)].count("\n") + 1
    code = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), body.group(1), flags=re.S)
    code = re.sub(r"//[^\n]*", "", code)
    out = []
    for m in re.finditer(r"\b(GZ_CH_RULE_[A-Z0-9_]+)\s*=\s*([^,}]+)", code):
        out.append((m.group(1), m.group(2).strip(), start + code[:m.start()].count("\n")))
    return out


def walk(root, exts):
    for d, dirs, files in os.walk(root):
        rel = os.path.relpath(d, root)
        dirs[:] = [x for x in dirs if x not in SKIP_DIRS
                   and not (rel == "." and (x == "build" or x.startswith("build-")))]
        for f in files:
            if f == "CMakeLists.txt" and "cmake" in exts or os.path.splitext(f)[1] in exts:
                yield os.path.join(d, f)


def check(root):
    problems = []
    path = os.path.join(root, HEADER)
    try:
        text = open(path, encoding="utf-8").read()
    except OSError as e:
        return ["%s: cannot read (%s)" % (HEADER, e)], 0
    rules = enum_rules(text)
    if not rules:
        return ["%s: no GZ_CH_RULE_* enum found" % HEADER], 0
    by_id, by_name = {}, {}
    for name, idt, line in rules:
        if not re.fullmatch(r"[1-9][0-9]*", idt):
            problems.append("%s:%d: %s = %s is not a plain positive number" % (HEADER, line, name, idt))
            continue
        by_id.setdefault(int(idt), []).append((name, line))
        by_name.setdefault(name, []).append(line)
    for i, names in sorted(by_id.items()):
        if len(names) > 1:
            problems.append("%s: rule id %d shared by %s" % (
                HEADER, i, ", ".join("%s (line %d)" % n for n in names)))
    for name, lines in sorted(by_name.items()):
        if len(lines) > 1:
            problems.append("%s: rule name %s defined %d times" % (HEADER, name, len(lines)))
    ids = set(by_id)

    for p in walk(root, {"cmake"}):
        t = open(p, encoding="utf-8", errors="replace").read()
        for m in re.finditer(r"foreach\s*\(\s*rule\s+([^)]*)\)(.*?)endforeach", t, re.S):
            if "GZ_CH_RULE_OFF" not in m.group(2):
                continue
            line = t[:m.start()].count("\n") + 1
            for n in m.group(1).split():
                if not n.isdigit():
                    problems.append("%s:%d: rule-off loop names %r, not a number" % (os.path.relpath(p, root), line, n))
                elif int(n) != 0 and int(n) not in ids:
                    problems.append("%s:%d: rule-off loop names rule %s, which no rule has" % (os.path.relpath(p, root), line, n))
    for p in walk(root, {".c", ".h", ".inc"}):
        t = open(p, encoding="utf-8", errors="replace").read()
        for m in re.finditer(r"GZ_CH_RULE_OFF\s*==\s*([0-9]+)|GZ_CH_RULE\(\s*([0-9]+)\s*\)", t):
            n = int(m.group(1) or m.group(2))
            if n != 0 and n not in ids:
                problems.append("%s:%d: names rule %d, which no rule has" % (
                    os.path.relpath(p, root), t[:m.start()].count("\n") + 1, n))
    return problems, len(ids)


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    problems, n = check(root)
    for p in problems:
        print("FAIL: " + p)
    if problems:
        return 1
    print("PASS: %d channel rules, each with its own number; every rule-off build names one of them" % n)
    return 0


if __name__ == "__main__":
    sys.exit(main())
