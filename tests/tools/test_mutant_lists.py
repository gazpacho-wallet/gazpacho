#!/usr/bin/env python3
"""Test for the per-feature mutant list folders (tools/mutant_lists.py and its
copy in tools/deep-checks.py; CONTRIBUTING.md, "Mutant lists").

    python3 -I tests/tools/test_mutant_lists.py

A list LIST.txt is read whole, then LIST.d/*.txt in sorted order. Checked on
throwaway trees:
  1. the order of the files, and that anything but a *.txt file in the folder
     stops the reading (its mutants would otherwise never run);
  2. every mutation tool with a list, and tools/close-rules.py: with its real
     list copied and one new entry in LIST.d/, its own loader returns every
     entry of the real list and then the new one, its OLD text unescaped;
     tools/mutate-node.py also takes a triage note from the folder;
     tools/mutate-lock-program.py refuses a folder file without its own
     '# tests:' line;
  3. tools/deep-checks.py: its list entries name the file and line each comes
     from; the list check finds a name used in both the list and the folder
     and an entry of the folder that does not apply; select=changed takes the
     one entry whose folder line changed (and a changed folder file is not
     counted as a changed test, which would select every mutant).
  4. the "# harmless NAME: why" triage lines (tools/mutant_lists.py, read by
     the keys, net and s5s6 runners): read from the list and its folder, a
     malformed or repeated one stops the tool, and only a listed survivor is
     left out of the untriaged ones; an orphan counts in a whole run only.
  5. guarded triage (tools/mutant_lists.py GUARDED; review A of #383, H1
     and M1), on a throwaway tree with its own allow list: a survivor with
     no triage line fails; a bare one ("equivalent") is REFUSED and fails; a
     reasoned one with no allow-list row, or a row for another text of the
     mutant, is REFUSED and fails; a reasoned one with its row passes; a
     killed mutant still triaged fails (STALE); a tool not guarded keeps the
     old form. The signing runner's own triage_of() reads the folder alone
     (L2) and applies the guard.
  6. the signing tool's own mutants (tools/signing-mutants.py mutants), on a
     throwaway engine: a "# proven KEY: why" line prints its survivor
     TRIAGED, and no other; a line that only moved (lines added above, in
     its function or not; its indent or comment changed) keeps its proof; a
     line whose code changed loses it, as does one that moved to another
     function or got a twin in its own, and the same text elsewhere never
     has it; an unproven survivor, a bare reason, no allow-list row, a row
     for another hash, a killed mutant still proven and a proof of no mutant
     each fail; the real proofs all name a mutant of today's engine.
Standard library only; nothing is built.
"""
import contextlib
import importlib.util
import io
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def load(path, name, argv=None):
    saved = sys.argv
    sys.argv = [path] + (argv or [])
    try:
        spec = importlib.util.spec_from_file_location(name, path)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
    finally:
        sys.argv = saved
    return mod


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)


def tool_tree(tmp, script, lst):
    """A throwaway tree holding the tool, the helper and the tool's real list."""
    for rel in (script, "tools/mutant_lists.py", "tools/time_shards.py"):
        dest = os.path.join(tmp, rel)
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        shutil.copy(os.path.join(ROOT, rel), dest)
    dest = os.path.join(tmp, lst)
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    shutil.copy(os.path.join(ROOT, lst), dest)


# --- 1. the helper ----------------------------------------------------------------

ml = load(os.path.join(ROOT, "tools", "mutant_lists.py"), "mutant_lists_t")
with tempfile.TemporaryDirectory() as tmp:
    main = os.path.join(tmp, "tests", "x", "x_mutants.txt")
    write(main, "a\n")
    check(ml.list_files(main) == [main], "no folder: the list alone")
    d = os.path.join(tmp, "tests", "x", "x_mutants.d")
    write(os.path.join(d, "b-later.txt"), "c\n")
    write(os.path.join(d, "a-first.txt"), "b")   # no newline at the end
    check(ml.list_files(main) == [main, os.path.join(d, "a-first.txt"), os.path.join(d, "b-later.txt")],
          "the list, then the folder's files in sorted order")
    got = [(w.replace(tmp + os.sep, ""), l) for w, l in ml.lines(main)]
    check(got == [(os.path.join("tests", "x", "x_mutants.txt") + ":1", "a\n"),
                  (os.path.join("tests", "x", "x_mutants.d", "a-first.txt") + ":1", "b"),
                  (os.path.join("tests", "x", "x_mutants.d", "b-later.txt") + ":1", "c\n")],
          "lines() gives each line with its file and line number")
    for bad in ("new.tx", ".gitkeep", "notes.md"):
        write(os.path.join(d, bad), "x\n")
        try:
            ml.list_files(main)
            stopped = False
        except SystemExit as e:
            stopped = bad in str(e.code)
        check(stopped, "a stray %s in the folder stops the tool, naming it" % bad)
        os.remove(os.path.join(d, bad))
    os.makedirs(os.path.join(d, "sub.txt"))
    try:
        ml.list_files(main)
        stopped = False
    except SystemExit:
        stopped = True
    check(stopped, "a folder named *.txt in the folder stops the tool")


# --- 2. every tool's own loader ------------------------------------------------------

dc = load(os.path.join(ROOT, "tools", "deep-checks.py"), "deep_checks_t")
NAME = "zz-folder-entry"
# (tool, script, list, field separator)
CASES = [(t, v["script"], v["list"], v["sep"]) for t, v in dc.TOOLS.items() if v.get("list")]
CASES.append(("close", "tools/close-rules.py", "tests/close/close_mutants.txt", " ## "))
check(len(CASES) >= 15, "%d tools with a list (the deep checks' table and close-rules)" % len(CASES))


def call(tool, mod, tmp, path):
    if tool in ("tree", "node", "signer", "onion", "discovery", "keys"):
        return mod.load(path)
    if tool in ("api", "net", "s5s6", "close"):
        return mod.load(tmp)
    if tool == "lock-program":
        return mod.load(tmp, set())
    if tool == "storage":
        return mod.load(os.path.join(tmp, "ports", "storage", "crypto"))
    return mod.load()   # chain-watch, exit, funding, lock, tower: the list beside the tool


def names(result):
    items = result[0] if isinstance(result, tuple) else result
    return [m["name"] if isinstance(m, dict) else m[0] for m in items], items


for tool, script, lst, sep in CASES:
    with tempfile.TemporaryDirectory() as tmp:
        tool_tree(tmp, script, lst)
        path = os.path.join(tmp, lst)
        argv = [tmp, tmp, tmp] if tool == "s5s6" else []
        mod = load(os.path.join(tmp, script), "t_" + tool.replace("-", "_"), argv)
        with contextlib.redirect_stdout(io.StringIO()):
            before, _ = names(call(tool, mod, tmp, path))
        folder = os.path.splitext(path)[0] + ".d"
        head = "# tests: ^x$\n" if tool == "lock-program" else ""
        fields = [NAME, "f.c", "a\\nb", "c"]
        write(os.path.join(folder, "10-feature.txt"), head + sep.join(fields) + "\n")
        if tool == "node":
            write(os.path.join(folder, "20-triage.txt"), "# equivalent %s: the same as the list's\n" % NAME)
        with contextlib.redirect_stdout(io.StringIO()):
            result = call(tool, mod, tmp, path)
        after, items = names(result)
        check(after == before + [NAME] and len(before) > 0,
              "%s: the %d entries of %s, then the folder's one" % (tool, len(before), lst))
        new = items[-1]
        old = new["old"] if isinstance(new, dict) else new[2]
        check(old == "a\nb", "%s: the folder entry's OLD is unescaped as the list's are" % tool)
        if tool == "node":
            check(NAME in result[1], "node: a triage note in the folder counts")
        if tool == "lock-program":
            write(os.path.join(folder, "10-feature.txt"), sep.join(fields) + "\n")
            try:
                mod.load(tmp, set())
                refused = False
            except SystemExit as e:
                refused = "10-feature.txt:1" in str(e.code)
            check(refused, "lock-program: a folder file without its own '# tests:' line is refused, by file and line")


# --- 3. tools/deep-checks.py ---------------------------------------------------------

with tempfile.TemporaryDirectory() as src:
    write(os.path.join(src, "tools", "mutate-exit.py"), "")
    write(os.path.join(src, "core", "exit", "e.c"), "int a = 1;\nint b = 2;\nint c = 3;\n")
    write(os.path.join(src, "tests", "exit", "exit_mutants.txt"), "# the list\nm-a ## e.c ## int a = 1; ## int a = 0;\n")
    write(os.path.join(src, "tests", "exit", "exit_mutants.d", "b-feature.txt"),
          "m-c ## e.c ## int c = 3; ## int c = 0;\n# a note\nm-b ## e.c ## int b = 2; ## int b = 0;\n")
    write(os.path.join(src, "tests", "exit", "exit_mutants.d", "a-feature.txt"), "m-d ## e.c ## int d ## int e\n")
    es = dc.list_entries(src, "exit")
    check([(e["name"], e["list"], e["line"]) for e in es] ==
          [("m-a", "tests/exit/exit_mutants.txt", 2),
           ("m-d", "tests/exit/exit_mutants.d/a-feature.txt", 1),
           ("m-c", "tests/exit/exit_mutants.d/b-feature.txt", 1),
           ("m-b", "tests/exit/exit_mutants.d/b-feature.txt", 3)],
          "deep-checks: entries in list order, each with its file and line")
    check(es[3]["path"] == "core/exit/e.c" and es[3]["old"] == "int b = 2;", "deep-checks: a folder entry's file and OLD")
    changed = {"tests/exit/exit_mutants.d/b-feature.txt": {3}}
    check(dc.tests_changed("exit", changed) == [], "deep-checks: a changed folder file is not a changed test")
    check(dc.select_changed(src, "exit", changed) == ["m-d", "m-b"],
          "deep-checks: select=changed takes the changed folder entry (and m-d, which does not apply)")
    check(dc.select_changed(src, "exit", {"core/exit/e.c": {3}}) == ["m-d", "m-c"],
          "deep-checks: select=changed takes the folder entry acting on a changed code line")
    check(dc.tests_changed("exit", {"tests/exit/test_exit.c": {1}}) == ["tests/exit/test_exit.c"],
          "deep-checks: a changed test beside the folder is still a changed test")
    write(os.path.join(src, "tests", "exit", "exit_mutants.d", "c-again.txt"), "m-a ## e.c ## int c ## int x\n")
    out = os.path.join(src, "out")
    with contextlib.redirect_stdout(io.StringIO()) as log:
        rc = dc.cmd_lists([src, out])
    text = log.getvalue()
    check(rc == 1, "deep-checks lists: fails")
    check("NOT APPLIED exit m-a: tests/exit/exit_mutants.d/c-again.txt:1: the name is used again "
          "(first at tests/exit/exit_mutants.txt:2)" in text, "deep-checks lists: a name used in the list and a folder file")
    check("NOT APPLIED exit m-d: tests/exit/exit_mutants.d/a-feature.txt:1: OLD occurs 0 times" in text,
          "deep-checks lists: a folder entry that does not apply, by file and line")
    check("exit           5 listed, 2 do not apply" in text, "deep-checks lists: the folder's entries are counted")
    write(os.path.join(src, "tests", "exit", "exit_mutants.d", "stray.tx"), "")
    with contextlib.redirect_stdout(io.StringIO()) as log:
        rc = dc.cmd_lists([src, out])
    check(rc == 1 and "stray.tx" in log.getvalue(), "deep-checks lists: a stray file in the folder fails the check")


# --- 4. harmless triage lines ------------------------------------------------------

with tempfile.TemporaryDirectory() as tmp:
    main = os.path.join(tmp, "tests", "h", "h_mutants.txt")
    write(main, "# harmless m-a: equivalent, the value is public\n# triage in prose: m-b\nm-a\tf\to\tn\n")
    write(os.path.join(tmp, "tests", "h", "h_mutants.d", "harmless.txt"), "# harmless m-c: defence in depth\n")
    got = ml.harmless(main)
    check(got == {"m-a": "equivalent, the value is public", "m-c": "defence in depth"},
          "harmless(): the list's and the folder's lines, nothing from prose")
    with contextlib.redirect_stdout(io.StringIO()) as log:
        untriaged, orphans = ml.triage_report(["m-a", "m-b", "m-c", "m-d"], ["m-c"], ["m-a", "m-b"], got, True)
    check(untriaged == ["m-b"] and orphans == [], "triage_report(): a survivor triaged only in prose still counts")
    check("NOTE        m-c is killed" in log.getvalue(), "triage_report(): a killed mutant still triaged is noted")
    with contextlib.redirect_stdout(io.StringIO()) as log:
        untriaged, orphans = ml.triage_report(["m-a"], [], ["m-a"], got, True)
    check(untriaged == [] and orphans == ["m-c"] and "ORPHAN" in log.getvalue(),
          "triage_report(): a triage line with no mutant is an orphan in a whole run")
    with contextlib.redirect_stdout(io.StringIO()):
        check(ml.triage_report(["m-a"], [], ["m-a"], got, False)[1] == [], "triage_report(): no orphans in a selection")
    for bad in ("# harmless m-e\n", "# harmless m-e:   \n", "# harmless two words: why\n", "# harmless m-a: again\n"):
        write(os.path.join(tmp, "tests", "h", "h_mutants.d", "z-bad.txt"), bad)
        try:
            ml.harmless(main)
            stopped = False
        except SystemExit:
            stopped = True
        check(stopped, "harmless(): %r stops the tool" % bad.strip())
# The runners' TRIAGED lines are not survivors to tools/deep-checks.py; their SURVIVED lines are.
check(dc.survivors_of("keys", "pub-wipe                                 TRIAGED (harmless: x)\n"
                              "main-role                                SURVIVED\n") == ["main-role"],
      "deep-checks: keys' TRIAGED line is not a survivor")
check(dc.survivors_of("net", "TRIAGED     peers-ping-same-length       harmless: x\n"
                             "SURVIVED    peers-max-conns-off          ports/net/peers.c: ...\n") == ["peers-max-conns-off"],
      "deep-checks: net's TRIAGED line is not a survivor")
check(dc.survivors_of("s5s6", "TRIAGED view_kept harmless: x\n17 mutants, 1 survived: mark_restart\n") == ["mark_restart"]
      and dc.survivors_of("s5s6", "TRIAGED view_kept harmless: x\n17 mutants, 0 survived: \n") == [],
      "deep-checks: s5s6's survivors line names only the untriaged")
check(not dc.other_problems("TRIAGED view_kept harmless: x\nNOTE        m is killed but still triaged harmless\n", False),
      "deep-checks: TRIAGED and NOTE lines are not problems")
check(dc.survivors_of("signing-rules", "TRIAGED HOST_PROPOSE_SIGNED harmless: x\nSURVIVOR PORT_WIPE_MADE\n")
      == ["PORT_WIPE_MADE"], "deep-checks: signing-rules' TRIAGED line is not a survivor")
# The signing tool's rules are a dict in the tool, not a list file: its triage names rules of RULES.
_sm_spec = importlib.util.spec_from_file_location("signing_mutants", os.path.join(ROOT, "tools", "signing-mutants.py"))
_sm = importlib.util.module_from_spec(_sm_spec)
_sm_spec.loader.exec_module(_sm)
_sm_tri = ml.harmless(os.path.join(ROOT, "tools", "signing-mutants.py"), folder_only=True)
check(_sm_tri and set(_sm_tri) <= set(_sm.RULES), "tools/signing-mutants.d: every harmless line names a rule")
for lst in ("tests/program/keys_mutants.txt", "tests/net/mutants.txt", "tools/mutants-s5s6.txt"):
    listed = {l.split("\t")[0] for _, l in ml.lines(os.path.join(ROOT, lst), encoding=None)
              if l.strip() and not l.startswith("#")}
    tri = ml.harmless(os.path.join(ROOT, lst))
    check(tri and set(tri) <= listed, "%s: every harmless line names a listed mutant" % lst)

# --- 5. guarded triage --------------------------------------------------------------

REASON = "equivalent; the value written is public, so no test can tell the two programs apart"
with tempfile.TemporaryDirectory() as tmp:
    ids = {"m-a": ml.identity("core/x.c", "a < b", "a <= b"), "m-b": ml.identity("core/x.c", "x = 1", "x = 2", 2)}
    check(ids["m-a"] != ml.identity("core/x.c", "a < b", "a <= b", 2) and ids["m-a"] != ml.identity("core/y.c", "a < b", "a <= b")
          and ids["m-a"] == ml.identity(" core/x.c ", "a < b", "a <= b", None), "identity(): file, text and occurrence count")

    def allow(rows):
        write(os.path.join(tmp, ml.ALLOWED), "# comment\n\n" + "".join("%s %s %s %s\n" % r for r in rows))

    def run(tool, triaged, killed, survivors, listed=("m-a", "m-b"), whole=True):
        """The runner's two calls: honoured(), then triage_report(); (untriaged survivors, failing lines, log)."""
        with contextlib.redirect_stdout(io.StringIO()) as log:
            kept = ml.honoured(tool, tmp, triaged, ids)
            untriaged, fails = ml.triage_report(list(listed), killed, survivors, kept, whole, tool)
        return untriaged, fails, log.getvalue()

    allow([("signing-rules", "m-a", ids["m-a"], "review A and B of #999")])
    u, f, log = run("signing-rules", {}, [], ["m-a"])
    check(u == ["m-a"] and f == [], "guarded: a survivor with no triage line fails (untriaged)")
    u, f, log = run("signing-rules", {"m-a": "equivalent"}, [], ["m-a"])
    check(u == ["m-a"] and "REFUSED     m-a triage: a bare triage" in log,
          "guarded: a bare triage line ('equivalent') is REFUSED and its survivor fails, though the row is there")
    u, f, log = run("signing-rules", {"m-a": "harmless; trust me"}, [], ["m-a"])
    check(u == ["m-a"] and "a bare triage" in log, "guarded: a one-phrase triage line is REFUSED")
    u, f, log = run("signing-rules", {"m-a": REASON}, [], ["m-a"])
    check(u == [] and f == [] and "REFUSED" not in log, "guarded: a reasoned triage line with its allow-list row passes")
    u, f, log = run("signing-rules", {"m-b": REASON}, [], ["m-b"])
    check(u == ["m-b"] and "no row in the guarded allow list" in log and ids["m-b"] in log,
          "guarded: a reasoned triage line with no row is REFUSED (the message gives its hash)")
    u, f, log = run("keys", {"m-a": REASON}, [], ["m-a"])
    check(u == ["m-a"] and "no row" in log, "guarded: a row of another tool does not count")
    allow([("signing-rules", "m-a", ml.identity("core/x.c", "a < b", "a > b"), "review A and B of #999")])
    u, f, log = run("signing-rules", {"m-a": REASON}, [], ["m-a"])
    check(u == ["m-a"] and "is for another text of this mutant" in log,
          "guarded: a row for another text of the mutant (the rule changed since its review) is REFUSED")
    allow([("signing-rules", "m-a", ids["m-a"], "review A and B of #999")])
    u, f, log = run("signing-rules", {"m-a": REASON}, ["m-a"], [])
    check(f == ["m-a"] and "STALE       m-a is killed but still triaged" in log,
          "guarded: a killed mutant still triaged fails the run (stale triage)")
    u, f, log = run("signing-rules", {"m-a": REASON}, ["m-a"], [], whole=False)
    check(f == ["m-a"], "guarded: stale counts in a selection too")
    with contextlib.redirect_stdout(io.StringIO()) as log2:
        u, f = ml.triage_report(["m-a"], ["m-a"], [], {"m-a": "x"}, False, "net")
    check(f == [] and "NOTE" in log2.getvalue(), "not guarded (net): a killed mutant still triaged is only noted")
    check(ml.honoured("net", tmp, {"m-a": "x"}, ids) == {"m-a": "x"}, "not guarded (net): honoured() keeps every line")
    for bad in ("signing-rules m-a %s\n" % ids["m-a"], "close m-a %s who\n" % ids["m-a"], "keys m-a 12zz who\n",
                "keys m-a %s who\nkeys m-a %s who\n" % (ids["m-a"], ids["m-a"])):
        write(os.path.join(tmp, ml.ALLOWED), bad)
        try:
            ml.allowed(tmp)
            stopped = False
        except SystemExit:
            stopped = True
        check(stopped, "allowed(): %r stops the tool" % bad.strip())

# The signing runner itself: triage from tools/signing-mutants.d/ alone, under the guard.
with tempfile.TemporaryDirectory() as tmp:
    tool_tree(tmp, "tools/signing-mutants.py", "tools/signing-mutants.py")
    sm = load(os.path.join(tmp, "tools", "signing-mutants.py"), "signing_mutants_t5")
    rid = sm.rule_ids()
    rule = "HOST_SIG" if "HOST_SIG" in sm.RULES else sorted(sm.RULES)[0]
    with open(os.path.join(tmp, "tools", "signing-mutants.py"), "a", encoding="utf-8") as f:
        f.write("# harmless S1_SAVE_FIRST: %s\n" % REASON)          # in the source: never read
    write(os.path.join(tmp, "tools", "signing-mutants.d", "harmless.txt"),
          "# harmless %s: equivalent; trust me\n# harmless S4_FRESH_ID: %s\n" % (rule, REASON))
    write(os.path.join(tmp, ml.ALLOWED), "signing-rules %s %s who\nsigning-rules S4_FRESH_ID %s who\n"
          % (rule, rid[rule], rid["S4_FRESH_ID"]))
    with contextlib.redirect_stdout(io.StringIO()) as log:
        got = sm.triage_of(tmp)
    check(got == {"S4_FRESH_ID": REASON}, "signing runner: only the reasoned, allow-listed folder line is honoured: %r" % got)
    check(("REFUSED     %s triage: a bare triage" % rule) in log.getvalue(),
          "signing runner: review A's bogus '%s: equivalent; trust me' line is REFUSED" % rule)
    check("S1_SAVE_FIRST" not in got, "signing runner: a '# harmless' line in its own source is not read (L2)")

# --- 6. the signing tool's own mutants: "# proven KEY: why" ---------------------------

ENGINE_C = """int first(int a)
{
    if (a < 3) return 0;
    return 1;
}
/* about second() */
static int second(int a,
                  int b)
{
    a = b;
    if (a < 3) return 0;   /* the bound */
    return 1;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    tool_tree(tmp, "tools/signing-mutants.py", "tools/signing-mutants.py")
    shutil.rmtree(os.path.join(tmp, "tools", "signing-mutants.d"), ignore_errors=True)
    sm = load(os.path.join(tmp, "tools", "signing-mutants.py"), "signing_mutants_t6")
    for rel in sm.ENGINE:
        write(os.path.join(tmp, rel), "")
    SIG_C = os.path.join(tmp, "core/signing/signing.c")
    LT = " (?<![<>=!-])<(?![<=])-><="

    def mutants_run(engine, proven=None, rows=None, killed=(), argv=()):
        """(exit code, log) of a whole `mutants` run over ENGINE, its builds replaced: a mutant in KILLED is killed."""
        write(SIG_C, engine)
        if proven is not None:
            write(os.path.join(tmp, "tools", "signing-mutants.d", "proven.txt"), proven)
            write(os.path.join(tmp, ml.ALLOWED), rows)
        bytext = {v[2]: v[0] for v in sm.mutant_variants(tmp)}
        sm.run_variant = lambda build, rel, text, args, timeout: (
            ("killed", "t.c:1") if bytext[text] in killed else ("survived", ""))
        saved, sys.argv = sys.argv, ["signing-mutants.py", "mutants", tmp, "b"] + list(argv)
        rc = 0
        try:
            with contextlib.redirect_stdout(io.StringIO()) as out:
                sm.main()
        except SystemExit as e:
            rc = e.code or 0
        finally:
            sys.argv = saved
        return rc, out.getvalue()

    def survivors(log):
        return dc.survivors_of("signing", log)

    write(SIG_C, ENGINE_C)
    N2 = "core/signing/signing.c:11" + LT
    N1 = "core/signing/signing.c:3" + LT
    keys = sm.generated_keys(tmp)
    key = keys[N2]
    hsh = key.rsplit("/", 1)[1]
    check(key.startswith("signing.c/second/") and keys[N1].startswith("signing.c/first/")
          and keys[N1].rsplit("/", 1)[1] != hsh, "keys: the same text in two functions gives two keys")
    check(len(set(keys.values())) == len(keys) == len(sm.mutant_variants(tmp)), "keys: one of its own for every mutant")
    LINE, ROWS = "# proven %s: %s\n" % (key, REASON), "signing %s %s who\n" % (key, hsh)
    rc, log = mutants_run(ENGINE_C)
    allnames = survivors(log)
    check(rc == 0 and N2 in allnames and N1 in allnames and "TRIAGED" not in log, "no proof: every survivor is a SURVIVOR")
    rc, log = mutants_run(ENGINE_C, LINE, ROWS)
    check(rc == 0 and survivors(log) == [n for n in allnames if n != N2] and ("TRIAGED %s proven: " % N2) in log,
          "a proven survivor prints TRIAGED, and only it")

    def after(change, line, what, keeps):
        """The run over the changed engine: LINE's mutant keeps its proof, or has lost it (and the proof is an orphan)."""
        text = change(ENGINE_C)
        name = "core/signing/signing.c:%d%s" % (line, LT)
        rc, log = mutants_run(text, LINE, ROWS)
        if keeps:
            ok = text != ENGINE_C and rc == 0 and name not in survivors(log) and ("TRIAGED %s proven: " % name) in log
        else:
            ok = text != ENGINE_C and rc == 1 and name in survivors(log) and "TRIAGED" not in log and ("ORPHAN      " + key) in log
        check(ok, what)

    IF = "    if (a < 3) return 0;   /* the bound */\n"
    after(lambda t: "int z;\n\n" + t, 13, "a line moved by lines above its function keeps its proof", True)
    after(lambda t: t.replace("    a = b;\n", "    a = b;\n    b = 1;\n"), 12, "a line moved inside its function keeps its proof", True)
    after(lambda t: t.replace(IF, "      if (a < 3) return 0;   /* said otherwise */\n"), 11,
          "a line whose indent and comment alone changed keeps its proof", True)
    after(lambda t: t.replace(IF, "    if (a < 4) return 0;   /* the bound */\n"), 11, "a CHANGED line loses its proof", False)
    after(lambda t: t.replace(IF, "    if (b < 3) return 0;   /* the bound */\n"), 11, "a line testing another variable loses its proof", False)
    after(lambda t: t.replace(IF, "    if (a < 3) return 1;   /* the bound */\n"), 11,
          "a line changed beside the mutated place loses its proof", False)
    after(lambda t: t.replace("static int second(", "static int third("), 11, "a line in another function loses its proof", False)
    after(lambda t: t.replace("    a = b;\n", "    if (a < 3) return 0;\n"), 10,
          "a twin put before the line does not take its proof", False)
    after(lambda t: t.replace("    a = b;\n", "    if (a < 3) return 0;\n"), 11, "and the line itself loses it", False)
    rc, log = mutants_run(ENGINE_C, "# proven %s: equivalent\n" % key, ROWS)
    check(N2 in survivors(log) and "a bare triage" in log, "a bare 'equivalent' is REFUSED")
    rc, log = mutants_run(ENGINE_C, LINE, "")
    check(N2 in survivors(log) and "no row in the guarded allow list" in log, "a proof with no allow-list row is REFUSED")
    rc, log = mutants_run(ENGINE_C, LINE, ROWS.replace(hsh + " who", "0123456789abcdef who"))
    check(N2 in survivors(log) and "is for another text" in log, "a row with another hash is REFUSED")
    rc, log = mutants_run(ENGINE_C, LINE, ROWS.replace("signing ", "signing-rules ", 1))
    check(N2 in survivors(log), "a row of the signing rules does not count for the tool's own mutants")
    rc, log = mutants_run(ENGINE_C, LINE.replace("# proven", "# harmless"), ROWS)
    check(N2 in survivors(log), "a '# harmless' line (the rules' form) proves no mutant")
    rc, log = mutants_run(ENGINE_C, LINE, ROWS, killed=(N2,))
    check(rc == 1 and ("STALE mutant: " + N2) in log and ("STALE       " + key) in log, "a killed mutant still proven fails (STALE)")
    write(os.path.join(tmp, "names"), N1 + "\n")
    rc, log = mutants_run("int z;\n" + ENGINE_C.replace("a < 3) return 0;   /*", "a < 4) return 0;   /*"), LINE, ROWS,
                          argv=("--names", os.path.join(tmp, "names")))
    check(rc == 0 and "ORPHAN" not in log, "a run of some names does not count orphans")
_sm_keys = _sm.generated_keys(ROOT)
_sm_proven = ml.harmless(os.path.join(ROOT, "tools", "signing-mutants.py"), folder_only=True, mark=ml.PROVEN)
check(_sm_proven and set(_sm_proven) <= set(_sm_keys.values()), "tools/signing-mutants.d: every proven line names a mutant")
check(not dc.other_problems("".join("TRIAGED x proven: %s\n" % w for w in _sm_proven.values()), generated=True),
      "deep-checks: no proof's words read as a failure of the run")

if failures:
    print("%d FAILED" % len(failures))
    sys.exit(1)
print("all passed")
