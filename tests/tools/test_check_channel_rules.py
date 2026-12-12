#!/usr/bin/env python3
"""Test for tools/check-channel-rules.py: two channel rules never share a number.

    python3 -I tests/tools/test_check_channel_rules.py

Builds throwaway trees with a channel_rules.h, a CMakeLists.txt rule-off loop
and a test source, and checks the verdict and the rules each failure names:
the clean tree passes; a shared id (the C430 case: two branches both taking
23 and 24), a repeated name, an expression as an id, and a rule-off build of
an id no rule has each fail. Then the real tree must pass. Standard library only.
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CHECK = os.path.join(ROOT, "tools", "check-channel-rules.py")
failures = []

ENUM = """#define GZ_CH_RULE(id) (GZ_CH_RULE_OFF != (id))
enum {
    GZ_CH_RULE_A = 1,   /* = 9 in a comment is not an id */
    GZ_CH_RULE_HOLD = 23,
    GZ_CH_RULE_RELEASED = 24,
%s
};
"""
CMAKE = """foreach(rule %s)
  add_executable(t_off${rule} t.c)
  target_compile_definitions(t_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
endforeach()
foreach(rule 99)
  message(STATUS "a loop that defines no rule-off macro is not a rule-off build")
endforeach()
"""
SRC = """#if GZ_CH_RULE_OFF == %s
int x;
#endif
"""


def tree(extra, loop="0 1 23 24 25 26", src="26"):
    d = tempfile.mkdtemp(prefix="chrules-")
    inc = os.path.join(d, "core", "channel", "include", "gazpacho")
    os.makedirs(inc)
    open(os.path.join(inc, "channel_rules.h"), "w").write(ENUM % extra)
    open(os.path.join(d, "core", "channel", "CMakeLists.txt"), "w").write(CMAKE % loop)
    os.makedirs(os.path.join(d, "tests"))
    open(os.path.join(d, "tests", "t.c"), "w").write(SRC % src)
    return d


def run(root):
    r = subprocess.run([sys.executable, "-I", CHECK, root], capture_output=True, text=True)
    return r.returncode, r.stdout


def expect(name, root, rc, *needles):
    got, out = run(root)
    if got != rc:
        failures.append("%s: exit %d, wanted %d\n%s" % (name, got, rc, out))
        return
    for n in needles:
        if n not in out:
            failures.append("%s: output lacks %r\n%s" % (name, n, out))


GOOD = "    GZ_CH_RULE_WATCH_BREACH = 25,\n    GZ_CH_RULE_WATCH_SECOND = 26"
expect("clean", tree(GOOD), 0, "PASS: 5 channel rules")
expect("shared id (C430: 23 and 24 taken twice)",
       tree("    GZ_CH_RULE_WATCH_BREACH = 23,\n    GZ_CH_RULE_WATCH_SECOND = 24", loop="23 24", src="24"), 1,
       "rule id 23 shared by GZ_CH_RULE_HOLD", "GZ_CH_RULE_WATCH_BREACH",
       "rule id 24 shared by GZ_CH_RULE_RELEASED", "GZ_CH_RULE_WATCH_SECOND")
expect("repeated name", tree("    GZ_CH_RULE_HOLD = 25"), 1, "rule name GZ_CH_RULE_HOLD defined 2 times")
expect("expression id", tree("    GZ_CH_RULE_WATCH_BREACH = 22 + 1"), 1,
       "GZ_CH_RULE_WATCH_BREACH = 22 + 1 is not a plain positive number")
expect("loop names a missing rule", tree(GOOD, loop="0 23 27"), 1,
       "rule-off loop names rule 27, which no rule has")
expect("source names a missing rule", tree(GOOD, src="30"), 1, "names rule 30, which no rule has")
expect("the real tree", ROOT, 0, "PASS:")

for f in failures:
    print("FAIL: " + f)
if failures:
    sys.exit(1)
print("PASS: check-channel-rules: clean tree, shared id, repeated name, expression id, missing rule in a loop"
      " and in a source; the real tree passes")
