#!/usr/bin/env python3
"""CMakeLists.txt's GZ_SIGNING_SECTIONS against tests/signing/test_signing.c's sections.

Every section of test_signing (a SECTION("name", ...) line outside the signer port's #ifdef) is registered
either itself or as its parts (PART("name-1", ...), PART("name-2", ...)), never both and never neither, so
the CTest tests signing_<section>, signing_port_<section>, signing_route_<section>,
signing_<section>_explained and valgrind_signing_<section> together run every section exactly once; every
listed name is a section or a part the program knows (one it does not know runs nothing and passes).
Each split section's parts are its every PART. errors-2 (test_many_rounds alone) has its own limit
in each of its four CTest registrations. Standard library only.
"""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
failures = []


def check(cond, what):
    print("%s %s" % ("ok  " if cond else "FAIL", what))
    if not cond:
        failures.append(what)


def program_sections(path):
    """(sections, parts, sections under #ifdef) of test_signing.c's main."""
    text = open(path, encoding="utf-8").read()
    main = text[text.index("int main(int argc, char **argv)"):]
    sections, parts, guarded = [], [], []
    depth = 0
    for line in main.splitlines():
        s = line.strip()
        if s.startswith("#if"):
            depth += 1
        elif s.startswith("#endif"):
            depth -= 1
        m = re.match(r'(SECTION|PART)\("([\w-]+)"', s)
        if m:
            if depth:
                guarded.append(m.group(2))
            elif m.group(1) == "SECTION":
                sections.append(m.group(2))
            else:
                parts.append(m.group(2))
    return sections, parts, guarded


def main():
    sections, parts, guarded = program_sections(os.path.join(ROOT, "tests", "signing", "test_signing.c"))
    cml = open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8").read()
    m = re.search(r"set\(GZ_SIGNING_SECTIONS ([^)]*)\)", cml)
    check(m is not None, "CMakeLists.txt sets GZ_SIGNING_SECTIONS")
    listed = m.group(1).split() if m else []
    check(len(listed) == len(set(listed)), "no section listed twice")
    check(guarded == ["port"], "the only section under #ifdef is the signer port's (%s)" % guarded)
    split = sorted({p.rsplit("-", 1)[0] for p in parts})
    check(split == ["errors", "model"], "the split sections are errors and model (%s)" % split)
    check(all(p in ("%s-1" % s, "%s-2" % s) for p in parts for s in [p.rsplit("-", 1)[0]]),
          "each section is split in two halves, -1 and -2")
    want = []
    for s in sections:
        want += [p for p in parts if p.rsplit("-", 1)[0] == s] if s in split else [s]
    check(sorted(listed) == sorted(want), "GZ_SIGNING_SECTIONS is the program's sections, the split ones as their parts:\n"
          "     listed %s\n     want   %s" % (listed, want))
    check(not any(s in listed for s in split), "no split section is also listed whole")
    for use in ("add_test(NAME signing_${tname} COMMAND test_signing ${section})",
                "foreach(section ${GZ_SIGNING_SECTIONS} port)\n  string(REPLACE \"-\" \"_\" tname \"${section}\")\n"
                "  add_test(NAME signing_port_${tname} COMMAND test_signing_port ${section})",
                "foreach(section ${GZ_SIGNING_SECTIONS} port)\n  string(REPLACE \"-\" \"_\" tname \"${section}\")\n"
                "  add_test(NAME signing_route_${tname} COMMAND test_signing_route ${section})",
                "add_test(NAME valgrind_signing_${tname} COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_signing> "
                "${section} tiny)"):
        check(use in cml, "registered from the list: %s" % use.splitlines()[-1].strip())
    m = re.search(r"foreach\(section ([^)$]*)\)\n  string\(REPLACE \"-\" \"_\" tname \"\$\{section\}\"\)\n"
                  r"  add_test\(NAME signing_\$\{tname\}_explained", cml)
    explained = m.group(1).split() if m else []
    check(bool(explained) and all(x in listed for x in explained) and
          not any(s in explained for s in split) and all(p in explained for p in parts),
          "the explained list names listed sections only, the split ones as their parts (%s)" % explained)
    check("add_test(NAME valgrind_signing COMMAND" not in cml, "no valgrind_signing test in one piece is left")
    for t in ("signing_errors_2", "signing_errors_2_explained", "signing_port_errors_2", "signing_route_errors_2"):
        check("set_tests_properties(%s PROPERTIES TIMEOUT ${GZ_SIGNING_ERRORS_2_TIMEOUT})" % t in cml,
              "%s has errors-2's own limit" % t)
    m = re.search(r'if\(CMAKE_C_FLAGS MATCHES "-fsanitize=memory"\)\n  set\(GZ_SIGNING_ERRORS_2_TIMEOUT (\d+)\)\n'
                  r'else\(\)\n  set\(GZ_SIGNING_ERRORS_2_TIMEOUT (\d+)\)\nendif\(\)\n', cml)
    check(m is not None and cml.count("set(GZ_SIGNING_ERRORS_2_TIMEOUT") == 2,
          "errors-2's limit is set in one place: one value under MemorySanitizer, one for every other build")
    if m:
        msan, other = int(m.group(1)), int(m.group(2))
        check(msan == 1500, "errors-2's limit under MemorySanitizer is 1,500 s (%d)" % msan)
        check(other == 900, "errors-2's limit in every other build is 900 s, not MemorySanitizer's (%d)" % other)
        # Each build's measured errors-2 time stays under 60 % (the time check's warning) of that build's limit.
        tools = os.path.join(ROOT, "tools")
        for cfg, fname, lim in (("gcc-off", "ctest-weights-gcc-off.json", other),
                                ("gcc-on", "ctest-weights-gcc-on.json", other),
                                ("clang-plain", "ctest-weights-clang-plain.json", other),
                                ("clang-asan", "ctest-weights-clang-asan.json", other),
                                ("msan", "msan-weights.json", msan)):
            w = json.load(open(os.path.join(tools, fname), encoding="utf-8"))
            w = w.get("tests", w)
            got = max(float(w.get(t, 0)) for t in ("signing_errors_2", "signing_errors_2_explained",
                                                   "signing_port_errors_2", "signing_route_errors_2"))
            check(0 < got <= 0.60 * lim, "%s: errors-2's measured %d s is at most 60 %% of its %d s limit" % (cfg, got, lim))
    check("set_tests_properties(valgrind_signing_errors_1 valgrind_signing_errors_2 PROPERTIES TIMEOUT 1200)" in cml,
          "the valgrind errors parts keep the 1,200 s limit the whole had")
    ci = open(os.path.join(ROOT, ".github", "workflows", "ci.yml"), encoding="utf-8").read()
    check("--serial '^valgrind_signing_'" in ci and "--serial '^valgrind_signing$'" not in ci,
          "ci.yml's shard serial takes the parts of valgrind_signing")
    if failures:
        print("FAIL: %d checks failed" % len(failures))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
