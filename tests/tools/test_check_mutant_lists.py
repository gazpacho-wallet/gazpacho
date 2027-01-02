#!/usr/bin/env python3
"""Test for tools/check-mutant-lists.py, on throwaway git trees.

    python3 -I tests/tools/test_check_mutant_lists.py

Each case starts from a tree holding the real node, tree, exit and storage
runners (and deep-checks.py), source files, a node test and the four lists, with
a base commit; then it changes one thing and asserts the check's exit code
and the exact problem it prints (tool, name, file:line), or that it prints
none:
  1. the clean tree passes, with and without --base;
  2. an entry whose OLD no longer occurs (#279), occurs twice, or whose Nth
     occurrence is missing fails; its Nth occurrence present passes; OLD
     equal to NEW fails;
  3. a name used in the list and again in its .d/ folder fails;
  4. an orphaned "# equivalent NAME:" note fails (#283); the same record
     written "# not listed NAME:" passes;
  5. a note in a form the runner does not read fails ("# untested" in the
     tree list, "# equivalent" in the exit list), and so does one missing its
     colon or with text between the name and its colon (#283: the runner
     reads "NAME (review A)" as the name, an orphan); the exit list's own
     "# survivor: NAME" passes. Storage's two forms (#299), as its triage()
     reads them: "# equivalent NAME:" and "# untested NAME:" pass, in the
     list and in its folder, and triage a new entry; an orphan, a
     "# survivor:" note, a note with text before its colon and a name the
     runner reads but the check's pattern does not each fail;
  6. with --base, a new entry fails unless it is triaged or named in a test
     its runner runs: named only in the list, or only in a test of another
     runner, it still fails; named in tests/node/ it passes; the old entries
     need no name; without --base nothing is asked of new entries. Whether
     the named test kills it is not checked: an existing mutant that a code
     change lets survive (#286) is seen only by running the mutants;
  7. a tracked *mutants*.txt no runner reads fails; a list its runner cannot
     parse fails; a runner reading a note form the check does not know stops
     it; an unknown --base stops the check; no bytecode is written. Guarded
     triage (tools/mutant_lists.py GUARDED; review A of #383): a signing
     triage line passes only with a written reason and a row of the guarded
     allow list naming the rule's present hash; no row, a bare reason, a row
     for another text, a row with no triage line, a malformed row, an orphan
     line and a line in the runner's own source each fail; the same for the
     signing tool's own mutants ("# proven KEY: why");
  8. the real tree passes (every list of this repository applies).
Standard library only; nothing is built.
"""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "check-mutant-lists.py")
failures = []

SOURCE = "int a = 1;\nint b = 2;\nint twice = 0;\nint twice = 0;\n"
NODE_LIST = "# the node list\nm-a\tcore/x/x.c\tint a = 1;\tint a = 0;\n"
TREE_LIST = "t-b\tcore/x/x.c\tint b = 2;\tint b = 3;\n"
EXIT_LIST = "e-1 ## e.c ## int e = 1; ## int e = 0;\n# survivor: e-1 the test cannot see it\n"
STORAGE_LIST = "s-1\tsc.c\tint s = 1;\tint s = 0;\n"
STORAGE = "ports/storage/crypto/tests/mutants.txt"


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def write(tree, rel, text, mode="w"):
    path = os.path.join(tree, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, mode, encoding="utf-8") as f:
        f.write(text)


def git(tree, *args):
    return subprocess.run(["git", "-C", tree, "-c", "user.name=t", "-c", "user.email=t@t", "-c",
                           "commit.gpgsign=false"] + list(args), check=True, capture_output=True, text=True).stdout


def make_tree(tmp):
    tree = os.path.join(tmp, "src")
    for rel in ("tools/deep-checks.py", "tools/mutant_lists.py", "tools/mutate-node.py", "tools/mutate-tree.py",
                "tools/mutate-exit.py", "tools/mutate-storage.py", "tools/time_shards.py"):
        os.makedirs(os.path.dirname(os.path.join(tree, rel)), exist_ok=True)
        shutil.copy(os.path.join(ROOT, rel), os.path.join(tree, rel))
    write(tree, "core/x/x.c", SOURCE)
    write(tree, "core/exit/e.c", "int e = 1;\n")
    write(tree, "tests/node/test_node.c", "/* Kills m-a. */\n")
    write(tree, "tests/node/mutants.txt", NODE_LIST)
    write(tree, "tests/tree/mutants.txt", TREE_LIST)
    write(tree, "tests/exit/exit_mutants.txt", EXIT_LIST)
    write(tree, "ports/storage/crypto/sc.c", "int s = 1;\nint s2 = 1;\n")
    write(tree, STORAGE, STORAGE_LIST)
    git(tree, "init", "-q")
    git(tree, "add", "-A")
    git(tree, "commit", "-q", "-m", "base")
    return tree, git(tree, "rev-parse", "HEAD").strip()


def run(tree, base=None):
    """(exit code, the PROBLEM lines, the whole output). Uncommitted files are
    added, so git ls-files sees them."""
    git(tree, "add", "-A")
    cmd = [sys.executable, "-I", TOOL, tree] + (["--base", base] if base else [])
    r = subprocess.run(cmd, capture_output=True, text=True)
    out = r.stdout + r.stderr
    return r.returncode, [l for l in out.splitlines() if l.startswith("PROBLEM ")], out


def case(title, change, expect, base=False):
    """Apply CHANGE (a function of the tree) to a fresh tree and check that
    the problems are exactly EXPECT (prefixes of PROBLEM lines)."""
    with tempfile.TemporaryDirectory() as tmp:
        tree, sha = make_tree(tmp)
        change(tree)
        rc, problems, out = run(tree, sha if base else None)
        ok = rc == (1 if expect else 0) and len(problems) == len(expect) and \
            all(any(p.startswith("PROBLEM " + e) for p in problems) for e in expect)
        check(ok, title)
        if not ok:
            print(out)


def add(rel, text):
    return lambda tree: write(tree, rel, text, "a")


def put(rel, text):
    return lambda tree: write(tree, rel, text)


# 1. clean
case("1. the clean tree passes", lambda t: None, [])
case("1. the clean tree passes with --base", lambda t: None, [], base=True)

# 2. entries that do not apply
case("2. an entry whose OLD no longer occurs fails (the code changed under it)",
     put("core/x/x.c", SOURCE.replace("int a = 1;", "int a = 2;")),
     ["node m-a: tests/node/mutants.txt:2: OLD occurs 0 times in core/x/x.c, not once"])
case("2. an entry whose OLD occurs twice, with no N, fails",
     add("tests/node/mutants.txt", "m-twice\tcore/x/x.c\tint twice = 0;\tint twice = 1;\n"),
     ["node m-twice: tests/node/mutants.txt:3: OLD occurs 2 times in core/x/x.c, not once"])
case("2. its second occurrence (N = 2) applies",
     add("tests/node/mutants.txt", "m-twice\tcore/x/x.c\tint twice = 0;\tint twice = 1;\t2\n"), [])
case("2. a third occurrence (N = 3) that does not exist fails",
     add("tests/node/mutants.txt", "m-twice\tcore/x/x.c\tint twice = 0;\tint twice = 1;\t3\n"),
     ["node m-twice: tests/node/mutants.txt:3: OLD occurs 2 times in core/x/x.c, occurrence 3 wanted"])
case("2. OLD equal to NEW fails (the mutant changes nothing)",
     add("tests/tree/mutants.txt", "t-same\tcore/x/x.c\tint a = 1;\tint a = 1;\n"),
     ["tree t-same: tests/tree/mutants.txt:2: OLD and NEW are the same"])
case("2. an exit entry (FILE under core/exit) that does not apply fails",
     add("tests/exit/exit_mutants.txt", "e-2 ## e.c ## int f = 1; ## int f = 0;\n"),
     ["exit e-2: tests/exit/exit_mutants.txt:3: OLD occurs 0 times in core/exit/e.c"])

# 3. a name twice
case("3. a name used in the list and again in its folder fails",
     put("tests/node/mutants.d/feature.txt", "m-a\tcore/x/x.c\tint b = 2;\tint b = 0;\n"),
     ["node m-a: tests/node/mutants.txt:2: the name is used twice"])

# 4. orphaned notes
case("4. an orphaned '# equivalent NAME:' note fails",
     add("tests/node/mutants.txt", "# equivalent ghost: it was removed\n"),
     ["node ghost: tests/node/mutants.txt:3: an orphaned triage note"])
case("4. an orphaned note in the folder fails, by its own file and line",
     put("tests/node/mutants.d/feature.txt", "# a comment\n# untested ghost: it was removed\n"),
     ["node ghost: tests/node/mutants.d/feature.txt:2: an orphaned triage note"])
case("4. the same record written '# not listed NAME:' passes",
     add("tests/node/mutants.txt", "# not listed ghost: equivalent, never listed\n"), [])
case("4. a '# survivor:' note in the exit list for no exit mutant fails",
     add("tests/exit/exit_mutants.txt", "# survivor: e-gone why\n"),
     ["exit e-gone: tests/exit/exit_mutants.txt:3: an orphaned triage note"])

# 5. notes the runner does not read
case("5. '# untested NAME:' in the tree list fails (mutate-tree.py reads only '# equivalent')",
     add("tests/tree/mutants.txt", "# untested t-b: no test reaches it\n"),
     ["tree t-b: tests/tree/mutants.txt:2: a '# untested' note mutate-tree.py does not read"])
case("5. '# equivalent NAME:' in the exit list fails (mutate-exit.py reads '# survivor:')",
     add("tests/exit/exit_mutants.txt", "# equivalent e-1: the same\n"),
     ["exit e-1: tests/exit/exit_mutants.txt:3: a '# equivalent' note mutate-exit.py does not read"])
case("5. a node note missing its colon fails (the runner skips it)",
     add("tests/node/mutants.txt", "# equivalent m-a the same\n"),
     ["node -: tests/node/mutants.txt:3: a malformed triage note (its colon must follow the name"])
case("5. a node note with text between the name and its colon fails, by its line (#283)",
     add("tests/node/mutants.txt", "# untested m-a (review A, L-2): reached by the program test only\n"),
     ["node -: tests/node/mutants.txt:3: a malformed triage note (its colon must follow the name at once"])
case("5. the same note with the reference after the colon passes",
     add("tests/node/mutants.txt", "# untested m-a: reached by the program test only (review A, L-2)\n"), [])
case("5. a node '# untested NAME:' note for a listed mutant passes",
     add("tests/node/mutants.txt", "# untested m-a: reached by the program test only\n"), [])
# 5. storage's two note forms (#299), read by mutate-storage.py's triage()
case("5. a storage '# equivalent NAME:' note for a listed mutant passes",
     add(STORAGE, "# equivalent s-1: the same on every build\n"), [])
case("5. a storage '# untested NAME:' note for a listed mutant passes",
     add(STORAGE, "# untested s-1: no test reaches it\n"), [])
case("5. a storage note in the list's folder passes",
     put("ports/storage/crypto/tests/mutants.d/feature.txt", "# untested s-1: no test reaches it\n"), [])
case("5. an orphaned storage note fails",
     add(STORAGE, "# untested ghost: it was removed\n"),
     ["storage ghost: %s:2: an orphaned triage note" % STORAGE])
case("5. a storage '# survivor:' note fails (mutate-storage.py does not read it)",
     add(STORAGE, "# survivor: s-1 why\n"),
     ["storage s-1: %s:2: a '# survivor' note mutate-storage.py does not read" % STORAGE])
case("5. a storage note with text between the name and its colon fails",
     add(STORAGE, "# equivalent s-1 (review A): the same\n"),
     ["storage -: %s:2: a malformed triage note" % STORAGE])
case("5. a storage note whose name the runner reads but the check's pattern does not stops it",
     add(STORAGE, "s/2\tsc.c\tint s2 = 1;\tint s2 = 0;\n# equivalent s/2: the same\n"),
     ["storage -: %s: the runner's triaged names (1) are not this check's reading" % STORAGE])

# 6. new entries need a killing test or a triage note
NEW = "m-new\tcore/x/x.c\tint b = 2;\tint b = 0;\n"
case("6. a new entry named in no test fails",
     add("tests/node/mutants.txt", NEW),
     ["node m-new: tests/node/mutants.txt:3: a new mutant with no test of its runner named"], base=True)
case("6. a new entry in the folder named in no test fails, by its own file and line",
     put("tests/node/mutants.d/feature.txt", "# feature\n" + NEW),
     ["node m-new: tests/node/mutants.d/feature.txt:2: a new mutant with no test"], base=True)
case("6. naming it in the list's own comment does not count",
     add("tests/node/mutants.txt", "# m-new: killed, trust me\n" + NEW),
     ["node m-new: tests/node/mutants.txt:4: a new mutant with no test"], base=True)
case("6. naming it in a test another runner runs does not count",
     lambda t: (add("tests/node/mutants.txt", NEW)(t), put("tests/program/test_prog.c", "/* Kills m-new. */\n")(t)),
     ["node m-new: tests/node/mutants.txt:3: a new mutant with no test"], base=True)
case("6. a longer name containing it does not count",
     lambda t: (add("tests/node/mutants.txt", NEW)(t), add("tests/node/test_node.c", "/* m-new-2 */\n")(t)),
     ["node m-new: tests/node/mutants.txt:3: a new mutant with no test"], base=True)
case("6. named beside its assertion in a node test, it passes",
     lambda t: (add("tests/node/mutants.txt", NEW)(t), add("tests/node/test_node.c", "/* Kills m-new. */\n")(t)),
     [], base=True)
case("6. triaged with a note its runner reads, it passes",
     add("tests/node/mutants.txt", NEW + "# equivalent m-new: the same as m-a\n"), [], base=True)
case("6. a new storage entry triaged '# untested NAME:' passes",
     add(STORAGE, "s-2\tsc.c\tint s2 = 1;\tint s2 = 0;\n# untested s-2: no test reaches it\n"), [], base=True)
case("6. the same storage entry untriaged fails",
     add(STORAGE, "s-2\tsc.c\tint s2 = 1;\tint s2 = 0;\n"),
     ["storage s-2: %s:2: a new mutant with no test" % STORAGE], base=True)
case("6. without --base, a new entry is not asked for a test",
     add("tests/node/mutants.txt", NEW), [])
case("6. an exit entry new since the base, triaged '# survivor:', passes",
     add("tests/exit/exit_mutants.txt", "e-2 ## e.c ## int e = 1; ## int e = 2;\n# survivor: e-2 why\n"), [],
     base=True)

# 7. stray lists, unreadable lists, a bad base
case("7. a tracked *mutants*.txt no runner reads fails",
     put("tests/other/other_mutants.txt", "o-1\tcore/x/x.c\tint a = 1;\tint a = 0;\n"),
     ["- -: tests/other/other_mutants.txt: a mutant list no runner reads"])
case("7. a node list line of three fields: the runner cannot read the list, and that fails",
     add("tests/node/mutants.txt", "m-bad\tcore/x/x.c\tint a = 1;\n"),
     ["node -: tests/node/mutants.txt: its runner cannot read the list"])
case("7. a stray file in a list's folder fails",
     put("tests/node/mutants.d/new.tx", "x\n"),
     ["node -: tests/node/mutants.txt: its runner cannot read the list"])
# The signing tool's triage folder (tools/signing-mutants.d/, "# harmless NAME: why"): owned by the tool, and
# every line names one of its rules. A stand-in tool with one rule, R_ONE.
SIGNING_STANDIN = ('RULES = {"R_ONE": ("int a = 1;", "int a = 2;")}\n'
                   'def rule_variants(src):\n    return [("R_ONE", "core/signing/signing.c", "int a = 2;\\n")]\n'
                   'def generated_keys(src):\n    return {"signing.c:1 delete": "signing.c/f/00112233aabbccdd"}\n'
                   'def key_ids(keys):\n    return {k: k.rsplit("/", 1)[1] for k in keys.values()}\n')


def signing_triage(line, rows=None, script_extra=""):
    def change(tree):
        write(tree, "tools/signing-mutants.py", SIGNING_STANDIN + script_extra)
        write(tree, "tools/signing-mutants.d/harmless.txt", line)
        if rows is not None:
            write(tree, "tools/mutant-triage-allowed.txt", "# the guarded allow list\n" + rows)
    return change


# Guarded triage (review A of #383, H1, M1): a signing triage line counts only with a written reason and a row of
# the guarded allow list whose hash is the rule's present identity.
_ml = __import__("importlib.util").util.spec_from_file_location("ml_t", os.path.join(ROOT, "tools", "mutant_lists.py"))
ML = __import__("importlib.util").util.module_from_spec(_ml)
_ml.loader.exec_module(ML)
R_ONE_ID = ML.identity("core/signing/signing.c", "int a = 1;", "int a = 2;")
WHY = "equivalent; the rule's branch is reached only after the same refusal, so nothing differs"
ROW = "signing-rules R_ONE %s review A and B of #999\n" % R_ONE_ID
case("7. a reasoned signing triage line with its allow-list row passes",
     signing_triage("# harmless R_ONE: %s\n" % WHY, ROW), [])
case("7. a reasoned signing triage line with no allow-list row fails",
     signing_triage("# harmless R_ONE: %s\n" % WHY),
     ["signing-rules R_ONE: tools/signing-mutants.d/harmless.txt:1: no row in the guarded allow list "
      "tools/mutant-triage-allowed.txt (its hash now: %s)" % R_ONE_ID])
case("7. a bare signing triage line fails though its row is there (a one-word verdict is no reason)",
     signing_triage("# harmless R_ONE: equivalent\n", ROW),
     ["signing-rules R_ONE: tools/signing-mutants.d/harmless.txt:1: a bare triage ('equivalent')"])
case("7. a row for another text of the rule fails (the rule changed since its review)",
     signing_triage("# harmless R_ONE: %s\n" % WHY, ROW.replace(R_ONE_ID, "0123456789abcdef")),
     ["signing-rules R_ONE: tools/signing-mutants.d/harmless.txt:1: its row in tools/mutant-triage-allowed.txt "
      "(0123456789abcdef) is for another text of this mutant (%s now)" % R_ONE_ID])
case("7. a row with no triage line fails (it would pre-approve a line without its review)",
     signing_triage("", ROW),
     ["signing-rules R_ONE: tools/mutant-triage-allowed.txt:2: a row of the guarded allow list with no triage line"])
case("7. a row of another guarded tool with no triage line fails too",
     signing_triage("# harmless R_ONE: %s\n" % WHY, ROW + "keys k-1 0123456789abcdef someone\n"),
     ["keys k-1: tools/mutant-triage-allowed.txt:3: a row of the guarded allow list with no triage line"])
case("7. a malformed allow-list row fails",
     signing_triage("# harmless R_ONE: %s\n" % WHY, ROW + "signing-rules R_ONE\n"),
     ["- -: tools/mutant-triage-allowed.txt: tools/mutant-triage-allowed.txt:3: expected 'TOOL NAME HASH APPROVAL'",
      "signing-rules R_ONE: tools/signing-mutants.d/harmless.txt:1: not checked: the guarded allow list cannot be read"])
case("7. a signing triage line naming no rule fails (an orphan)",
     signing_triage("# harmless R_TWO: %s\n" % WHY),
     ["signing-rules R_TWO: tools/signing-mutants.d/harmless.txt:1: a triage line naming no mutant of signing-rules"])
case("7. a malformed signing triage line fails (the runner would stop)", signing_triage("# harmless R_ONE why\n"),
     ["signing-rules -: tools/signing-mutants.py: cannot read"])
case("7. a '# harmless' line in the signing runner's own source fails, and is never a triage (review A of #383, L2)",
     signing_triage("# harmless R_ONE: %s\n" % WHY, ROW, "# harmless R_ONE: %s\n" % WHY),
     ["signing-rules -: tools/signing-mutants.py:8: a '# harmless' line in the runner's own source"])
# The tool's own mutants: "# proven KEY: why" in tools/signing-mutants.d/proven.txt, guarded as tool "signing".
KEY = "signing.c/f/00112233aabbccdd"
PROVEN, KEY_ROW = "# proven %s: %s\n" % (KEY, WHY), "signing %s 00112233aabbccdd review A and B of #999\n" % KEY


def signing_proof(line, rows, where="proven.txt"):
    def change(tree):
        signing_triage("", rows)(tree)
        write(tree, "tools/signing-mutants.d/" + where, line)
    return change


case("7. a reasoned proof of a signing mutant with its allow-list row passes", signing_proof(PROVEN, KEY_ROW), [])
case("7. a proof with no allow-list row fails", signing_proof(PROVEN, ""),
     ["signing %s: tools/signing-mutants.d/proven.txt:1: no row in the guarded allow list" % KEY])
case("7. a bare proof fails", signing_proof("# proven %s: equivalent\n" % KEY, KEY_ROW),
     ["signing %s: tools/signing-mutants.d/proven.txt:1: a bare triage ('equivalent')" % KEY])
case("7. a proof whose line changed fails (its key names no mutant any more)",
     signing_proof(PROVEN.replace("aabb", "aabc"), KEY_ROW.replace("aabb", "aabc")),
     ["signing signing.c/f/00112233aabcccdd: tools/signing-mutants.d/proven.txt:1: a triage line naming no mutant of signing"])
case("7. a proof outside the tool's one proof file fails", signing_proof(PROVEN, KEY_ROW, "harmless.txt"),
     ["signing %s: tools/signing-mutants.d/harmless.txt:1: a triage line outside tools/signing-mutants.d/proven.txt" % KEY])
case("7. a row with no proof fails", signing_proof("", KEY_ROW),
     ["signing %s: tools/mutant-triage-allowed.txt:2: a row of the guarded allow list with no triage line" % KEY])


def new_note_form(tree):
    """The exit runner learns a note form the check does not know."""
    path = os.path.join(tree, "tools", "mutate-exit.py")
    text = open(path, encoding="utf-8").read()
    want = 'if line.startswith("# survivor:"):'
    assert want in text, "tools/mutate-exit.py changed: update this test"
    write(tree, "tools/mutate-exit.py", text.replace(want, 'if line.startswith(("# survivor:", "# waived:")):'))
    write(tree, "tests/exit/exit_mutants.txt", EXIT_LIST.replace("# survivor:", "# waived:"))


case("7. a runner that reads a note form the check does not know stops it (fail closed)", new_note_form,
     ["exit -: tests/exit/exit_mutants.txt: the runner's triaged names (1) are not this check's reading"])
with tempfile.TemporaryDirectory() as tmp:
    tree, _ = make_tree(tmp)
    rc, _, out = run(tree, "0123456789abcdef0123456789abcdef01234567")
    check(rc != 0 and "no such commit" in out, "7. an unknown --base stops the check")
    rc, _, _ = run(tree)
    check(not any(os.path.basename(d) == "__pycache__" for d, _, _ in os.walk(tree)),
          "7. loading the runners writes no bytecode into the tree")

# 8. the real tree
r = subprocess.run([sys.executable, "-I", TOOL, ROOT], capture_output=True, text=True)
check(r.returncode == 0 and "\n0 problems" in "\n" + r.stdout, "8. every list of this repository passes")
if r.returncode:
    print(r.stdout + r.stderr)

if failures:
    print("%d FAILED" % len(failures))
    sys.exit(1)
print("all passed")
