#!/usr/bin/env python3
"""Every mutant list, checked in seconds without building anything
(docs/notes/ci.md, "Mutant lists"; CI job "mutant lists apply").

    python3 -I tools/check-mutant-lists.py [SRC] [--base REV] [--build DIR]

SRC is the source tree (default: the tree this file is in). Each mutation
runner is loaded from SRC as a module, and its own loader reads its list (the
main file, then the *.txt files of its .d/ folder, tools/mutant_lists.py), so
the check reads every line exactly as the runner will. Then:

  1. Every entry applies to one place: its OLD text occurs exactly once in its
     file, or its Nth occurrence exists (N given), tested with the runner's
     own apply function where it has one that does not write the tree. OLD is
     not empty and differs from NEW, and no name is used twice in a tool.
     The signing rules (tools/signing-mutants.py) and the lobby's named
     mutants (tools/lobby-mutate.py) are checked the same way; every
     "# harmless NAME: why" line of tools/signing-mutants.d/ names a rule,
     and every "# proven KEY: why" line there a mutant the signing tool makes
     of today's code (its generated_keys(): a line that moved keeps its key,
     a changed one loses it and is an orphan here).
  2. No orphaned triage note: every "# equivalent NAME:", "# untested NAME:"
     or "# survivor: NAME" line names a mutant of its own list, in a form its
     runner reads (a note the runner ignores leaves its survivor failing the
     run), no such line lacks its colon, and nothing stands between the name
     and its colon ("# untested NAME (review A): why" is read as a note for
     the mutant "NAME (review A)", an orphan: #283). A record of a mutant
     deliberately not listed is written "# not listed NAME: why", which no
     runner reads.
  3. With --base REV (the pull request's base, or the merge queue's): every
     entry whose name is not in REV's lists is either triaged (a note its
     runner reads) or named, as a whole word, in a test file its runner runs
     (deep-checks.py TEST_FILES, and the test programs and scripts the runner
     names). Naming the mutant beside the assertion that kills it ("Kills
     NAME") is the convention. A new mutant named only in the list's own
     comments, or only in a test another runner runs, fails here.

  4. Guarded triage (tools/mutant_lists.py, GUARDED: the signing rules, the
     signing engine's own mutants, the signer, the key handling and the sealed journal and storage files,
     s5s6): every triage line of such a tool gives a written reason (a bare
     "equivalent" fails) and has a row in the guarded allow list
     tools/mutant-triage-allowed.txt whose hash is the mutant's present
     identity() (a changed mutant or rule needs a new review); every row there
     names a triage line; a "# harmless" line of signing-rules, keys or s5s6
     stands in its tool's one triage file (TRIAGE_FILE), a CI-gating file, and
     names a mutant of its tool. A killed mutant still triaged is seen only by
     running it: the runners then fail (STALE).

Also: a tracked *mutants*.txt file no runner reads fails (its mutants would
never run). And every object library core/exit/CMakeLists.txt names in
exit_mutants.cfg is built by deep-checks.py's exit preparation (its target,
or the test program of the same name without "_obj", is in TOOLS["exit"]
["prep"]): an object left out is not built there, so every mutant linked
with it ends "no-link" and fails the shard (the xso4-* group, test_exit_solo,
left out when the solo tree's payout procedure was added). Exits 1 on any problem, with every problem printed as
"PROBLEM <tool> <name>: <file:line>: <why>". Standard library only.

Every tool's build inputs (tool_inputs below): a tool that links a target
from the build has that target built by its deep-checks.py preparation, and
every mutant's file is one the tool compiles; with --build DIR (a configured
build; the ctest mutant_inputs passes its own), also for the tools that
rebuild CMake targets (node, tree, api, onion, keys, signer), from the build's
own record of each target's sources and link line, and every program of the
build such a tool runs is one it builds.

What this cannot see: whether a mutant is really killed. Neither a new
mutant's named test, nor an existing mutant's test after a code change, is
run here. The #286 queue failure was the second kind: payout-floor-load had
been listed, and named by its killing test, for a long time; #286 added a
second raise in the code, so that test stopped killing it. No static check
sees that. Only running the mutants does: the merge queue's runs, the deep
checks, and the follow-up this check leaves open, a pull-request job that
runs only the mutants of the changed lines (deep-checks.py plan --select
changed). This check stops the failures that can be seen without a build:
an entry that does not apply (#279), an orphaned or unread note (#283), and
a new mutant with no test of its runner named.
"""
import contextlib
import fnmatch
import importlib.util
import io
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True   # loading the runners must not write into the tree

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# The lists no deep-checks.py tool holds: (tool, runner, list, separator).
EXTRA = [("close", "tools/close-rules.py", "tests/close/close_mutants.txt", " ## ")]
EXTRA_TEST_FILES = {"close": ["tests/close/*", "core/close/test_*"]}
# The folder a list's FILE field is relative to (default: the tree's root).
BASE_DIR = {"chain-watch": "ports/chain", "exit": "core/exit", "funding": "core/funding", "lock": "core/lock",
            "storage": "ports/storage/crypto", "close": "core/close"}
# A triage note, in the forms the runners read: "# equivalent NAME: why",
# "# untested NAME: why" (tools/mutate-node.py, mutate-onion.py, ...) and
# "# survivor: NAME why" (mutate-exit.py, ...). Group 1: the kind, 2: the name.
# mutate-storage.py's TRIAGE reads "# equivalent NAME: why" and "# untested
# NAME: why" too (#299); a name it reads that this pattern does not (its name
# is any run of characters up to the colon) stops the check below.
NOTE = re.compile(r"^# (?:(equivalent|untested) ([A-Za-z0-9][\w.+-]*):|(survivor): ([A-Za-z0-9][\w.+-]*)(?=\s|$))")
# One that looks like a note but is read wrongly or not at all: a missing
# colon, or text between the name and its colon (node and onion read the
# name up to the first colon, so "NAME (review A)" names no mutant: #283).
NEAR = re.compile(r"^# (?:(?:equivalent|untested) [A-Za-z0-9][\w.+-]*(?:\s|$)|survivor\s+[A-Za-z0-9])")
# The note forms each runner reads (its load() returns them as triaged;
# storage's triage(), see run_load); a
# runner not named reads none. Checked against the runner on every run: the
# names its loader returns as triaged must be exactly the names of the notes
# of these forms, or the check stops (teach it the runner's new form).
READS = {"node": ("equivalent", "untested"), "onion": ("equivalent", "untested"),
         "discovery": ("equivalent", "untested"), "tree": ("equivalent",),
         "signer": ("equivalent",), "exit": ("survivor",), "funding": ("survivor",), "lock": ("survivor",),
         "lock-program": ("survivor",), "storage": ("equivalent", "untested")}
# A record of a mutant deliberately not listed (no runner reads it).
NOT_LISTED = "# not listed NAME: why"
# The one file each guarded "# harmless" tool's triage lines may stand in; each is a CI-gating file
# (tools/check-ci-change-label.py's PROTECTED). The signer's "# equivalent" notes stay beside its mutants,
# under signer/ (code-owned), and are held by the allow list alone.
TRIAGE_FILE = {"signing-rules": "tools/signing-mutants.d/harmless.txt",
               "signing": "tools/signing-mutants.d/proven.txt",
               "keys": "tests/program/keys_mutants.d/harmless.txt",
               "s5s6": "tools/mutants-s5s6.d/harmless.txt"}


def load_module(path, name, argv=None):
    saved = sys.argv
    sys.argv = [path] + (argv or [])
    try:
        spec = importlib.util.spec_from_file_location(name, path)
        mod = importlib.util.module_from_spec(spec)
        with contextlib.redirect_stdout(io.StringIO()):
            spec.loader.exec_module(mod)
    finally:
        sys.argv = saved
    return mod


def run_load(tool, mod, src, lst):
    """The runner's own loader: (entries, triaged names or None). An entry is
    (name, file from SRC, old, new, nth); nth 0: OLD must occur once."""
    path = os.path.join(src, lst)
    with contextlib.redirect_stdout(io.StringIO()) as out:
        if tool in ("tree", "node", "signer", "onion", "discovery", "keys"):
            res = mod.load(path)
        elif tool in ("api", "net", "s5s6", "close"):
            res = mod.load(src)
        elif tool == "lock-program":
            res = mod.load(src, set())
        elif tool == "storage":
            # mutate-storage.py's load() returns the entries only; its notes are
            # read by its own triage(), the function its run uses (#299).
            root = os.path.join(src, "ports", "storage", "crypto")
            res = mod.load(root)
            if res is not None:
                res = (res, mod.triage(root))
        elif tool in ("chain-watch", "exit", "funding", "lock", "tower", "tower-chan"):
            res = mod.load()   # the list beside the runner (its ROOT is SRC)
        else:
            raise SystemExit("tools/check-mutant-lists.py does not know how %s loads its list; teach it" % tool)
    if res is None:   # mutate-storage.py prints a malformed line and returns None
        raise ValueError(out.getvalue().strip() or "the loader refused the list")
    items, triaged = (res if isinstance(res, tuple) else (res, None))
    base = BASE_DIR.get(tool, "")
    entries = []
    for m in items:
        if isinstance(m, dict):   # close-rules.py
            if "error" in m:
                entries.append((m["name"], None, m["error"], None, 0))
            else:
                entries.append((m["name"], m["path"], m["old"], m["new"], 0))
            continue
        name, rel, old, new = m[0], m[1], m[2], m[3]
        nth = m[4] if len(m) > 4 and isinstance(m[4], int) else 0
        entries.append((name, os.path.join(base, rel.strip()) if base else rel.strip(), old, new, nth or 0))
    return entries, (set(triaged) if triaged is not None else None)


def runner_apply(tool, mod, src, entry):
    """None if the entry applies, else why not; the runner's own function
    where it has one, else the rule every runner states (OLD once, or its Nth
    occurrence exists)."""
    name, rel, old, new, nth = entry
    if rel is None:
        return old   # the loader's own error
    if tool == "close":
        return mod.applies(src, dict(name=name, path=rel, old=old, new=new))
    full = os.path.normpath(os.path.join(src, rel))
    if not full.startswith(os.path.normpath(src) + os.sep):
        return "FILE %s is outside the tree" % rel
    try:
        with open(full, encoding="utf-8") as f:
            text = f.read()
    except (OSError, UnicodeDecodeError) as e:
        return "cannot read %s: %s" % (rel, getattr(e, "strerror", None) or e)
    if not old:
        return "OLD is empty"
    if old == new:
        return "OLD and NEW are the same: the mutant changes nothing"
    count = text.count(old)
    why = "OLD occurs %d times in %s%s" % (count, rel, ", occurrence %d wanted" % nth if nth else ", not once")
    if tool in ("tree", "node", "onion", "discovery"):
        return None if mod.replaced(text, old, new, nth)[0] is not None else why
    if tool in ("signer", "lock-program", "tower-chan"):
        return None if mod.apply(text, old, new, nth) is not None else why
    if tool == "keys":
        return None if mod.apply(text, old, new, nth or None) is not None else why
    if tool == "tower":
        return None if mod.apply(text, old, new, nth)[0] is not None else why
    if tool == "api":
        try:
            mod.apply(full, old, new, nth)
            return None
        except ValueError:
            return why
    if tool in ("net", "storage"):   # these write the file: a scratch copy
        with tempfile.TemporaryDirectory() as tmp:
            copy = os.path.join(tmp, "f")
            shutil.copy(full, copy)
            return None if mod.apply(copy, old, new, nth or None) is None else why
    # chain-watch, exit, funding, lock, s5s6: the rule is inline in the runner.
    ok = count == 1 if not nth else count >= nth
    return None if ok else why


def list_files(src, lst):
    d = os.path.splitext(lst)[0] + ".d"
    out = [lst]
    if os.path.isdir(os.path.join(src, d)):
        out += [d + "/" + n for n in sorted(os.listdir(os.path.join(src, d)))]
    return out


def note_lines(src, lst):
    """[(where, kind, name)] of every triage note of a list; kind "malformed"
    (name: the line) for one no runner reads."""
    out = []
    for f in list_files(src, lst):
        try:
            with open(os.path.join(src, f), encoding="utf-8") as fh:
                for no, line in enumerate(fh, 1):
                    m = NOTE.match(line)
                    if m:
                        out.append(("%s:%d" % (f, no), m.group(1) or m.group(3), m.group(2) or m.group(4)))
                    elif NEAR.match(line):
                        out.append(("%s:%d" % (f, no), "malformed", line.strip()[:60]))
        except (OSError, UnicodeDecodeError):
            pass   # the loader reports a stray file
    return out


def entry_lines(src, lst, sep):
    """{name: "file:line"} of a list's entries, for messages."""
    out = {}
    for f in list_files(src, lst):
        try:
            with open(os.path.join(src, f), encoding="utf-8") as fh:
                for no, line in enumerate(fh, 1):
                    if line.strip() and not line.startswith("#"):
                        out.setdefault(line.split(sep)[0].strip(), "%s:%d" % (f, no))
        except (OSError, UnicodeDecodeError):
            pass
    return out


def git(src, *args):
    return subprocess.run(["git", "-C", src] + list(args), check=True, capture_output=True, text=True,
                          errors="replace").stdout


def base_names(src, base, lst, sep):
    """The entry names of a list (and its folder) at revision BASE."""
    files = []
    d = os.path.splitext(lst)[0] + ".d"
    listed = git(src, "ls-tree", "-r", "--name-only", base, "--", lst, d + "/").splitlines()
    files = [f for f in listed if f == lst or (f.startswith(d + "/") and f.endswith(".txt"))]
    names = set()
    for f in files:
        for line in git(src, "show", "%s:%s" % (base, f)).splitlines():
            if line.strip() and not line.startswith("#"):
                names.add(line.split(sep)[0].strip())
    return names


def runner_test_files(src, tracked, tool, mod, globs):
    """The tracked test files a runner runs: deep-checks.py's globs for it,
    and every tracked test file (under a tests/ folder, or named test_* or
    fuzz_*) whose path, or name less its suffix, the runner names."""
    text = open(mod.__file__, encoding="utf-8").read()
    for k in dir(mod):
        if k.isupper():
            text += "\n" + repr(getattr(mod, k))
    words = set(re.findall(r"[\w./-]+", text))
    stems = set(os.path.basename(w) for w in words)
    out = set()
    for p in tracked:
        if is_list_file(p):   # a list names every mutant: it is not a test
            continue
        if any(fnmatch.fnmatch(p, g) for g in globs):
            out.add(p)
            continue
        base = os.path.basename(p)
        stem = os.path.splitext(base)[0]
        testish = "/tests/" in "/" + p or base.startswith(("test_", "fuzz_"))
        if testish and (p in words or (stem in stems and (stem.startswith(("test_", "fuzz_")) or p in words))):
            out.add(p)
    return sorted(out)


def is_list_file(p):
    """A mutant list file, or a file in a list's .d/ folder."""
    return bool(re.search(r"mutants[^/]*\.txt$", os.path.basename(p)) or re.search(r"mutants[^/]*\.d/[^/]+$", p))


def mentioned(src, files, names):
    """The names, of NAMES, that occur as a whole word in one of FILES."""
    found = set()
    pats = {n: re.compile(r"(?<![\w-])" + re.escape(n) + r"(?![\w-])") for n in names}
    for f in files:
        try:
            text = open(os.path.join(src, f), encoding="utf-8", errors="replace").read()
        except OSError:
            continue
        for n, pat in pats.items():
            if n not in found and n in text and pat.search(text):
                found.add(n)
    return found


def check(src, base=None, build=None):
    """[(tool, name, where, why)] of every problem, and the summary lines."""
    dc = load_module(os.path.join(src, "tools", "deep-checks.py"), "gz_deep_checks")
    cases = [(t, v["script"], v["list"], v["sep"]) for t, v in dc.TOOLS.items() if v.get("list")] + EXTRA
    test_globs = dict(dc.TEST_FILES, **EXTRA_TEST_FILES)
    tracked = git(src, "ls-files").splitlines()
    problems, lines = [], []
    seen_lists = set()
    ml = load_module(os.path.join(src, "tools", "mutant_lists.py"), "gz_mutant_lists")
    try:
        rows = ml.allowed(src)
    except SystemExit as e:
        problems.append(("-", "-", ml.ALLOWED, str(e.code)))
        rows = {}
    GUARDED_SEEN.clear()
    for tool, script, lst, sep in cases:
        seen_lists.add(lst)
        if not os.path.exists(os.path.join(src, script)) or not os.path.exists(os.path.join(src, lst)):
            lines.append("%-14s not on this tree" % tool)
            continue
        n0 = len(problems)
        where_of = entry_lines(src, lst, sep)
        try:
            argv = [src, src, src] if tool == "s5s6" else []
            mod = load_module(os.path.join(src, script), "gz_mut_" + tool.replace("-", "_"), argv)
            entries, triaged = run_load(tool, mod, src, lst)
        except (SystemExit, Exception) as e:
            msg = e.code if isinstance(e, SystemExit) else "%s: %s" % (type(e).__name__, e)
            problems.append((tool, "-", lst, "its runner cannot read the list: %s" % msg))
            lines.append("%-14s cannot be read" % tool)
            continue
        # 1. every entry applies once; no name twice
        names = set()
        for e in entries:
            at = where_of.get(e[0], lst)
            if e[0] in names:
                problems.append((tool, e[0], at, "the name is used twice in the list and its folder"))
            names.add(e[0])
            why = runner_apply(tool, mod, src, e)
            if why:
                problems.append((tool, e[0], at, why))
        # 2. triage notes: each names a mutant, in a form the runner reads
        notes = note_lines(src, lst)
        read = set(n for _, k, n in notes if k in READS.get(tool, ()))
        malformed = any(k == "malformed" for _, k, _ in notes)   # reported by line below; it explains a difference
        if read != (triaged or set()) and not malformed:
            problems.append((tool, "-", lst, "the runner's triaged names (%d) are not this check's reading of the "
                             "notes (%d): teach READS in tools/check-mutant-lists.py its note forms" % (
                                 len(triaged or ()), len(read))))
        for at, kind, name in notes:
            if kind == "malformed":
                problems.append((tool, "-", at, "a malformed triage note (its colon must follow the name at once, "
                                 "as in '# untested NAME: why (review A)'): %r" % name))
            elif name not in names:
                problems.append((tool, name, at, "an orphaned triage note: no mutant of %s has this name (a record "
                                 "of a mutant deliberately not listed is written '%s')" % (tool, NOT_LISTED)))
            elif kind not in READS.get(tool, ()):
                problems.append((tool, name, at, "a '# %s' note %s does not read (%s reads %s)" % (
                    kind, os.path.basename(script), tool, triage_forms(tool))))
        # 4. guarded triage: a written reason, a row of the guarded allow list, the triage file
        if tool in ml.GUARDED:
            try:
                if tool == "signer":
                    reasons = mod.load(os.path.join(src, lst))[1]
                    places = {}
                else:
                    reasons = ml.harmless(os.path.join(src, lst))
                    places = harmless_places(ml, os.path.join(src, lst), src)
                ids = {e[0]: ml.identity(e[1] or "", e[2] or "", e[3] or "", e[4]) for e in entries}
                problems += guarded_problems(ml, src, tool, reasons, ids, places)
            except SystemExit as e:
                problems.append((tool, "-", lst, "its triage cannot be read: %s" % e.code))
        # 3. new entries: triaged, or named in a test file the runner runs
        new = []
        if base:
            try:
                old_names = base_names(src, base, lst, sep)
            except subprocess.CalledProcessError as e:
                problems.append((tool, "-", lst, "cannot read the list at %s: %s" % (base, e.stderr.strip())))
                old_names = None
            if old_names is not None:
                new = [e[0] for e in entries if e[0] not in old_names]
                bare = [n for n in new if not triaged or n not in triaged]
                files = runner_test_files(src, tracked, tool, mod, test_globs.get(tool, []))
                named = mentioned(src, files, bare)
                for n in bare:
                    if n not in named:
                        problems.append((tool, n, where_of.get(n, lst),
                                         "a new mutant with no test of its runner named: name it beside the "
                                         "assertion that kills it, in a test %s runs (%s), or triage it (%s)" % (
                                             os.path.basename(script), ", ".join(test_globs.get(tool, [])) or
                                             "its test programs", triage_forms(tool))))
        lines.append("%-14s %4d entries, %3d notes%s, %d problems" % (
            tool, len(entries), len(notes), ", %d new" % len(new) if base else "", len(problems) - n0))
    # The named mutants the generating tools keep in their own code.
    problems += named_rules(src, dc, lines)
    # Every row of the guarded allow list names a triage line of its tool (a row with none would pre-approve a
    # future line without its review).
    for (tool, name), (_, _, where) in sorted(rows.items()):
        if name not in GUARDED_SEEN.get(tool, set()):
            problems.append((tool, name, where, "a row of the guarded allow list with no triage line of %s: drop it"
                             % tool))
    problems += exit_prep(src, dc, lines)
    # Every tracked list file belongs to a runner.
    if os.path.exists(os.path.join(src, "tools", "signing-mutants.py")):
        seen_lists.add("tools/signing-mutants.py")   # its triage folder, tools/signing-mutants.d/
    for p in tracked:
        if is_list_file(p):
            owner = [l for l in seen_lists if p == l or p.startswith(os.path.splitext(l)[0] + ".d/")]
            if not owner:
                problems.append(("-", "-", p, "a mutant list no runner reads (or tools/check-mutant-lists.py "
                                 "does not know): its mutants never run"))
    # Every tool's build inputs: what it links from a build is built by its preparation, and every mutant's
    # file is one the tool compiles (with --build, also for the tools that rebuild CMake targets).
    problems += tool_inputs(src, dc, cases, lines, build)
    return problems, lines


GUARDED_SEEN = {}   # tool -> the names its triage holds (filled by guarded_problems)


def harmless_places(ml, path, src, folder_only=False, mark=None):
    """{name: "file:line"} of the "# harmless" lines (MARK: another form) of the list at PATH (relative file names;
    FOLDER_ONLY: of its folder alone, as harmless() reads it)."""
    mark = mark or ml.HARMLESS
    out = {}
    for where, line in ml.lines(path):
        if folder_only and where.startswith(path + ":"):
            continue
        if line.startswith(mark):
            name = line[len(mark):].partition(":")[0].strip()
            out.setdefault(name, os.path.relpath(where.rsplit(":", 1)[0], src) + ":" + where.rsplit(":", 1)[1])
    return out


def guarded_problems(ml, src, tool, reasons, ids, places):
    """Problems of a GUARDED tool's triage (section 4 of the module's text). REASONS: {name: why}; IDS:
    {mutant name: identity()}; PLACES: {name: "file:line"} of its "# harmless" lines (empty for the signer)."""
    out = []
    GUARDED_SEEN.setdefault(tool, set()).update(reasons)
    home = TRIAGE_FILE.get(tool)
    for name in sorted(reasons):
        at = places.get(name, home or tool)
        if home and not at.startswith(home + ":"):
            out.append((tool, name, at, "a triage line outside %s, the tool's one guarded triage file" % home))
        if name not in ids:
            out.append((tool, name, at, "a triage line naming no mutant of %s (an orphan)" % tool))
    try:
        refused = ml.triage_refusals(tool, src, reasons, ids)
    except SystemExit:   # a malformed allow list: reported once, by check()
        refused = {name: "not checked: the guarded allow list cannot be read" for name in reasons if name in ids}
    for name, why in sorted(refused.items()):
        out.append((tool, name, places.get(name, home or tool), why))
    return out


# --- the build inputs of every mutation tool ----------------------------------------------------------
# A mutant whose file the tool never compiles is never built: it "survives" every run, or (where the tool
# links a prebuilt test) ends no-link when that test is not built first. #382 found the second kind for the
# exit tool (exit_prep above); these checks generalise it to every tool of deep-checks.py TOOLS that has a
# preparation or target list (and close-rules.py).
#
# Without a build (the job "mutant lists apply"):
#   a. a tool that reads a CMake target's link line (CMakeFiles/T.dir/link.txt: its objects and archives) needs
#      T built by its preparation (deep-checks.py prep: a list holding T, or "full"); one that reads only a
#      target's flags (flags.make) needs a configured build (prep not None);
#   b. a tool that compiles a fixed set of sources from its scratch copy (exit, funding, lock, chain-watch,
#      tower, tower-chan) compiles every mutant's file: a C file of that set, or a header under a folder it
#      copies.
# With --build DIR (a configured build: the ctest mutant_inputs):
#   c. a tool that rebuilds CMake targets (TARGETS: node, tree, api, onion, keys; mutate-signer.py's --target
#      list) and runs them has every mutant's C file compiled into one of those targets or an archive one of
#      them links (the build's DependInfo.cmake and link.txt files); one that rebuilds the whole build (s5s6,
#      lock-program), into some target of it. (net and storage compile source lists of their own: not checked.)
#      A target the tool builds only on some hosts (HOST_TARGETS: test_signer_ctime, where valgrind's headers
#      are) is required where the build's CMakeCache.txt says this is such a host, and not checked elsewhere.
#      A tool with a TARGETS list or a targets(BUILD) function is such a tool without being named here.
#   d. every object library and archive the exit configuration (exit_mutants.cfg) links is a target of the
#      build.
#   e. every program of the build such a tool runs (tool_runs) is one of the targets it builds: the api tool ran
#      test_api_positions and did not build it, so its unmutated tests failed and none of its mutants ran.
LINK_READ = re.compile(r'"CMakeFiles",\s*"([\w.+-]+)\.dir",\s*"link\.txt"')
FLAGS_READ = re.compile(r'"CMakeFiles",\s*"([\w.+-]+)\.dir",\s*"flags\.make"')
TARGET_TOOLS = ("node", "tree", "api", "onion", "keys", "signer")
# A target a tool builds only on some hosts, with the CMake cache entry that says whether this build is one:
# mutate-signer.py builds and runs test_signer_ctime only where valgrind and its headers are (CI's signer mutant
# jobs install valgrind), and signer/CMakeLists.txt defines it only where valgrind/memcheck.h is. Where the entry
# is true the target must exist like any other; where it is false the tool would not build it either, so this
# build does not judge it (CI's clang and MSan builds have no valgrind); a cache without the entry is a problem.
# host_targets_static() checks that the tool and the CMakeLists.txt still hold that condition.
HOST_TARGETS = {("signer", "test_signer_ctime"): ("GZ_SIGNER_HAVE_MEMCHECK_H", "signer/CMakeLists.txt",
                                                  "valgrind and its headers are (the signer mutant jobs)")}
WHOLE_BUILD_TOOLS = ("s5s6", "lock-program")      # they rebuild the whole build for each mutant


def headers_under(src, dirs):
    out = set()
    for d in dirs:
        for root, _, files in os.walk(os.path.join(src, d)):
            out.update(os.path.relpath(os.path.join(root, f), src) for f in files if f.endswith(".h"))
    return out


def scratch_sources(src, tool, mod):
    """The repository paths `tool` compiles from its scratch copy (C files and the headers it copies), or None
    for a tool that does not compile a fixed set (it rebuilds CMake targets, or generates its mutants)."""
    if tool == "exit":
        d = os.path.join("core", "exit")
        return {os.path.join(d, f) for f in os.listdir(os.path.join(src, d)) if f.endswith(".c")} | \
            headers_under(src, [d])
    if tool == "funding":
        text = open(mod.__file__, encoding="utf-8").read()
        m = re.search(r"srcs = \[(.*?)\] \+ OTHER", text, re.S)
        if not m:
            raise ValueError("cannot read the sources mutate-funding.py compiles (srcs = [...] + OTHER)")
        return {os.path.join("core", "funding", f) for f in re.findall(r'"(\w+\.c)"', m.group(1))} | \
            headers_under(src, ["core/funding"])
    if tool == "lock":
        text = open(mod.__file__, encoding="utf-8").read()
        return {os.path.join("core", "lock", f) for f in re.findall(r'os\.path\.join\(src, "(\w+\.c)"\)', text)} | \
            headers_under(src, ["core/lock"])
    if tool == "chain-watch":
        files = list(mod.LIB) + [f for t in mod.TESTS + getattr(mod, "ESPLORA_TESTS", []) for f in t[1].split()]
        return {os.path.join("ports", "chain", f) for f in files} | headers_under(src, ["ports/chain"])
    if tool == "tower":
        files = list(mod.LIB) + list(mod.MEMBER) + list(mod.LINK) + ["program/tower/twstore.c"] + \
            [t[1] for t in mod.TESTS]
        return set(files) | headers_under(src, mod.TREES)
    if tool == "tower-chan":
        return {mod.SRC}
    return None


def target_index(build):
    """{target: its CMakeFiles/T.dir folder} of a configured build."""
    idx = {}
    for root, dirs, _ in os.walk(build):
        if os.path.basename(root) == "CMakeFiles":
            for d in dirs:
                if d.endswith(".dir"):
                    idx.setdefault(d[:-4], os.path.join(root, d))
            dirs[:] = [d for d in dirs if not d.endswith(".dir")]
        elif root.endswith(".dir"):
            dirs[:] = []
    return idx


def target_sources(src, tdir):
    """The repository paths of the C files a target compiles (its DependInfo.cmake)."""
    p = os.path.join(tdir, "DependInfo.cmake")
    if not os.path.exists(p):
        return set()
    text = open(p, encoding="utf-8").read()
    out = set()
    for f in re.findall(r'^\s*"([^"]+\.c)" "', text, re.M):
        rel = os.path.relpath(os.path.realpath(f), os.path.realpath(src))
        if not rel.startswith(".."):
            out.add(rel)
    return out


def target_compiles(src, idx, target):
    """Every C file built into `target` or an archive or object library its link line names."""
    tdir = idx.get(target)
    if not tdir:
        return None
    out = set(target_sources(src, tdir))
    link = os.path.join(tdir, "link.txt")
    if os.path.exists(link):
        for w in open(link, encoding="utf-8").read().split():
            b = os.path.basename(w)
            if b.endswith(".a") and b.startswith("lib") and b[3:-2] in idx:
                out |= target_sources(src, idx[b[3:-2]])
            elif b.endswith(".o") and ".dir" in w:
                lib = w.split("CMakeFiles/")[-1].split(".dir/")[0]
                if lib in idx:
                    out |= target_sources(src, idx[lib])
    return out


def rebuilds_targets(tool, mod):
    return tool in TARGET_TOOLS or bool(getattr(mod, "TARGETS", None)) or callable(getattr(mod, "targets", None))


def labelled_commands(build, label):
    """The command of every test of a configured build that `ctest -L label` runs (its CTestTestfile.cmake files)."""
    text = ""
    for root, _, files in os.walk(build):
        if "CTestTestfile.cmake" in files:
            text += open(os.path.join(root, "CTestTestfile.cmake"), encoding="utf-8").read() + "\n"
    name = r"\((?:\[=*\[)?([\w.+-]+)(?:\]=*\])? "
    labels = {n: v for n, v in re.findall(r"^set_tests_properties" + name + r'.*?\bLABELS "([^"]*)"', text, re.M)}
    return [re.findall(r'"([^"]*)"', rest) for n, rest in re.findall(r"^add_test" + name + r"(.*)\)$", text, re.M)
            if any(re.search(label, one) for one in labels.get(n, "").split(";") if one)]


def tool_runs(tool, mod, src, build):
    """The commands a target-rebuilding tool runs for a mutant, each a list of words, or None when the tool keeps
    them in no form known here: a ctest label, a tests/checks(SRC, BUILD) or test_runs(BUILD) function, a TESTS
    list of (name, command), or (signer) the paths it joins to its build."""
    text = open(mod.__file__, encoding="utf-8").read()
    label = re.search(r'"ctest",[^\]]*"-L",\s*"([^"]+)"', text)
    if label:
        return labelled_commands(build, label.group(1))
    if tool == "signer":
        return [[os.path.join(build, *re.findall(r'"([^"]+)"', j))]
                for j in re.findall(r'os\.path\.join\(build((?:,\s*"[\w.+-]+")+)\)', text)] + \
            [[os.path.join(build, "signer", t)] for names in re.findall(r"for t in \(([^)]*)\)", text)
             for t in re.findall(r'"(test_signer\w*)"', names)]
    for name, args in (("test_runs", (build,)), ("tests", (src, build)), ("checks", (src, build))):
        if callable(getattr(mod, name, None)):
            return [cmd for _, cmd in getattr(mod, name)(*args)]
    if all(isinstance(t, tuple) and len(t) == 2 and isinstance(t[1], list) for t in getattr(mod, "TESTS", [0])):
        return [cmd for _, cmd in mod.TESTS]
    return None


def run_targets(idx, build, commands):
    """The targets of the build whose program or archive a word of `commands` names (a path, absolute or from the
    build), and the programs run from the build that no target of it makes."""
    out, unknown = set(), set()
    for cmd in commands:
        for i, w in enumerate(cmd):
            path = os.path.normpath(os.path.join(build, w))
            base = os.path.basename(path)
            name = base[3:-2] if base.startswith("lib") and base.endswith(".a") else base
            if name in idx and os.path.realpath(os.path.dirname(os.path.dirname(idx[name]))) == \
                    os.path.realpath(os.path.dirname(path)):
                out.add(name)
            elif i == 0 and "/" in w and path.startswith(os.path.normpath(build) + os.sep):
                unknown.add(name)
    return out, unknown


def tool_targets(tool, mod, build):
    """The CMake targets a target-rebuilding tool builds and runs."""
    if callable(getattr(mod, "targets", None)):
        return list(mod.targets(build))
    if tool == "signer":
        text = open(mod.__file__, encoding="utf-8").read()
        return sorted(set(re.findall(r'"--target",\s*"([\w.+-]+)"', text)))
    return list(getattr(mod, "TARGETS", []))


def cache_entries(build):
    """{name: value} of a build's CMakeCache.txt ({} without one)."""
    p = os.path.join(build, "CMakeCache.txt")
    out = {}
    if os.path.exists(p):
        for line in open(p, encoding="utf-8", errors="replace"):
            m = re.match(r"([\w.+-]+):[A-Z]+=(.*)$", line.rstrip("\n"))
            if m:
                out[m.group(1)] = m.group(2)
    return out


def cache_true(v):
    """CMake's truth of a cache value."""
    v = v.strip().upper()
    return not (v in ("", "0", "OFF", "NO", "FALSE", "N", "IGNORE", "NOTFOUND") or v.endswith("-NOTFOUND"))


def host_targets_static(src, dc):
    """Each HOST_TARGETS entry still matches its tool and its CMakeLists.txt: the tool adds the target once, under
    an if that names valgrind/memcheck.h, and the CMakeLists.txt defines it only inside if(ENTRY), ENTRY being
    set by check_include_file(valgrind/memcheck.h ENTRY). Needs no build: it runs in every configuration."""
    out = []
    for (tool, tg), (var, cml, _) in sorted(HOST_TARGETS.items()):
        t = dict(dc.TOOLS).get(tool)
        if not t or not os.path.exists(os.path.join(src, t["script"])):
            continue
        lines = open(os.path.join(src, t["script"]), encoding="utf-8").read().splitlines()
        at = [i for i, l in enumerate(lines) if re.search(r'"--target",\s*"%s"' % re.escape(tg), l)]
        ok = len(at) == 1
        if ok:
            ind = len(lines[at[0]]) - len(lines[at[0]].lstrip())
            head = next((l for l in reversed(lines[:at[0]]) if l.strip() and len(l) - len(l.lstrip()) < ind), "")
            ok = head.lstrip().startswith("if ") and "valgrind/memcheck.h" in head
        if not ok:
            out.append((tool, tg, t["script"], "tools/check-mutant-lists.py's HOST_TARGETS takes %s as built only "
                        "where valgrind/memcheck.h is, but the tool no longer adds it once under such an if: "
                        "update HOST_TARGETS" % tg))
        p = os.path.join(src, cml)
        text = open(p, encoding="utf-8").read() if os.path.exists(p) else ""
        if not (re.search(r"if\(%s\)\s*\n\s*add_executable\(%s\s" % (re.escape(var), re.escape(tg)), text) and
                re.search(r"check_include_file\(valgrind/memcheck\.h\s+%s\)" % re.escape(var), text)):
            out.append((tool, tg, cml, "tools/check-mutant-lists.py's HOST_TARGETS takes %s as defined inside "
                        "if(%s), set by check_include_file(valgrind/memcheck.h %s), but %s no longer says so: "
                        "update HOST_TARGETS" % (tg, var, var, cml)))
    return out


def tool_inputs(src, dc, cases, lines, build=None):
    out = []
    idx = target_index(build) if build else None
    if idx and not any(os.path.exists(os.path.join(d, "DependInfo.cmake")) for d in idx.values()):
        idx = {}   # another generator (Ninja) keeps no DependInfo.cmake: nothing to read the sources from
    if build and not idx:
        out.append(("-", "-", build, "--build: no CMake target folders (CMakeFiles/*.dir) here: not a configured "
                    "build of the Unix Makefiles generator"))
        idx = None
    cache = cache_entries(build) if idx is not None else {}
    out += host_targets_static(src, dc)
    tools = dict(dc.TOOLS)
    for tool, t in sorted(tools.items()):
        script = os.path.join(src, t["script"])
        if not os.path.exists(script):
            continue
        text = open(script, encoding="utf-8").read()
        prep = t.get("prep")
        n0 = len(out)
        # a. what the tool reads from the build is built (or configured) by its preparation
        for tg in sorted(set(LINK_READ.findall(text))):
            if not (prep == "full" or (isinstance(prep, list) and tg in prep)):
                out.append((tool, tg, t["script"], "the tool reads %s's link line (its objects and archives) from "
                            "the build, but tools/deep-checks.py's %s prep (%r) does not build %s: every mutant "
                            "ends no-link (or the tool stops) in the deep checks" % (tg, tool, prep, tg)))
        for tg in sorted(set(FLAGS_READ.findall(text)) - set(LINK_READ.findall(text))):
            if prep is None:
                out.append((tool, tg, t["script"], "the tool reads %s's flags from a configured build, but "
                            "tools/deep-checks.py's %s prep is None (nothing configured)" % (tg, tool)))
        if idx is not None and isinstance(prep, list):
            for tg in prep:
                if tg not in idx:
                    out.append((tool, tg, "tools/deep-checks.py", "the %s prep builds %s, which is no target of "
                                "this build" % (tool, tg)))
        # b, c. every mutant's file is compiled by the tool
        lst = t.get("list")
        if not lst or not os.path.exists(os.path.join(src, lst)):
            continue
        try:
            argv = [src, src, src] if tool == "s5s6" else []
            mod = load_module(script, "gz_inputs_" + tool.replace("-", "_"), argv)
            entries, _ = run_load(tool, mod, src, lst)
        except (SystemExit, Exception):
            lines.append("%-14s inputs: its list cannot be read (the problem above)" % tool)
            continue
        try:
            compiled = scratch_sources(src, tool, mod)
        except (SystemExit, Exception) as e:
            msg = e.code if isinstance(e, SystemExit) else "%s: %s" % (type(e).__name__, e)
            out.append((tool, "-", t["script"], "cannot read what the tool compiles: %s" % msg))
            continue
        where_of = entry_lines(src, lst, t["sep"])
        how, elsewhere = "static", []
        if compiled is None and idx is not None and rebuilds_targets(tool, mod):
            try:
                targets, runs = tool_targets(tool, mod, build), tool_runs(tool, mod, src, build)
            except (SystemExit, Exception) as e:
                out.append((tool, "-", t["script"], "cannot read the targets it builds or the programs it runs: %s"
                            % (e.code if isinstance(e, SystemExit) else "%s: %s" % (type(e).__name__, e))))
                continue
            compiled, missing, elsewhere = set(), [], []
            for tg in targets:
                host = HOST_TARGETS.get((tool, tg))
                if host and host[0] not in cache:
                    out.append((tool, tg, t["script"], "the tool builds %s only where %s; this build's "
                                "CMakeCache.txt has no %s to say whether it is such a build (renamed?)" % (
                                    tg, host[2], host[0])))
                    continue
                if host and not cache_true(cache[host[0]]):
                    elsewhere.append(tg)   # the tool would not build it here either
                    continue
                c = target_compiles(src, idx, tg)
                if c is None:
                    missing.append(tg)
                else:
                    compiled |= c
            for tg in missing:
                out.append((tool, tg, t["script"], "the tool builds and runs %s, which is no target of this "
                            "build" % tg))
            if runs is None:
                lines.append("%-14s runs: not checked: no list of the programs it runs is known here" % tool)
            else:
                ran, unknown = run_targets(idx, build, runs)
                for tg in sorted((ran | unknown) - set(targets)):
                    if (tool, tg) in HOST_TARGETS:
                        continue   # judged above
                    out.append((tool, tg, t["script"], "the tool runs %s and does not build it: its unmutated tests "
                                "fail (or run a stale program) and no mutant is judged" % tg))
                lines.append("%-14s runs: %d programs of the build, %d of them built by the tool" % (
                    tool, len(ran | unknown), len((ran | unknown) & set(targets))))
            for tg in elsewhere:
                lines.append("%-14s %s: not checked here: the tool builds it only where %s (%s is false in this "
                             "build)" % (tool, tg, HOST_TARGETS[(tool, tg)][2], HOST_TARGETS[(tool, tg)][0]))
            how = "%d targets" % (len(targets) - len(elsewhere))
        elif compiled is None and idx is not None and tool in WHOLE_BUILD_TOOLS:
            compiled = set()
            for tdir in idx.values():
                compiled |= target_sources(src, tdir)
            how = "the whole build"
        if compiled is None:
            lines.append("%-14s inputs: %d problems (its mutants' files: %s)" % (
                tool, len(out) - n0, "need --build" if tool in WHOLE_BUILD_TOOLS or rebuilds_targets(tool, mod) else
                "not checked: it compiles its own source lists"))
            continue
        unjudged = 0
        for e in entries:
            f = os.path.normpath(e[1]) if e[1] else None
            if f and f not in compiled and (how == "static" or f.endswith(".c")):
                if how != "static" and elsewhere:
                    unjudged += 1   # perhaps compiled by the target this build lacks: judged where it is built
                    continue
                out.append((tool, e[0], where_of.get(e[0], lst), "%s is not compiled by %s (%s): the mutant is "
                            "never built, so it can never be killed" % (
                                f, os.path.basename(t["script"]),
                                "its scratch build" if how == "static" else "its " + how + " and what they link")))
        lines.append("%-14s inputs (%s): %d mutants' files compiled, %d problems%s" % (
            tool, how, len(entries) - unjudged, len(out) - n0,
            "; %d not checked here (not compiled by the targets this build has)" % unjudged if unjudged else ""))
    # d. the exit configuration's object libraries and archives are targets of this build
    if idx is not None:
        cml = os.path.join(src, "core", "exit", "CMakeLists.txt")
        if os.path.exists(cml):
            m = re.search(r"exit_mutants\.cfg\s+CONTENT\s+\"(.*?)\"\)", open(cml, encoding="utf-8").read(), re.S)
            for tg in (re.findall(r"\$<TARGET_(?:OBJECTS|LINKER_FILE):([\w.+-]+)>", m.group(1)) if m else []):
                if tg not in idx and "::" not in tg:
                    out.append(("exit", tg, "core/exit/CMakeLists.txt", "exit_mutants.cfg links %s, which is no "
                                "target of this build" % tg))
    return out


def triage_forms(tool):
    kinds = READS.get(tool, ())
    if not kinds:
        return "no triage notes: every mutant must be killed"
    return ", ".join("'# survivor: NAME why'" if k == "survivor" else "'# %s NAME: why'" % k for k in kinds)


def named_rules(src, dc, lines):
    """The signing rules and the lobby's named mutants."""
    out = []
    if os.path.exists(os.path.join(src, "tools", "signing-mutants.py")):
        try:
            variants = dc.signing_module(src).rule_variants(src)
            bad = [v[0] for v in variants if v[1] is None]
            for name in bad:
                out.append(("signing-rules", name, "core/signing/signing.c",
                            "its RULE: marker is not on exactly one line, or the line lacks the rule's text"))
            # Its triage (tools/signing-mutants.d/, "# harmless NAME: why", tools/mutant_lists.py): every line
            # names a rule; a malformed one stops the runner, so it is a problem here too.
            # Read from the folder alone (review A of #383, L2); a "# harmless" line in the tool's own source is a
            # problem, never a triage. Guarded (section 4): a reason and a row of the allow list per line.
            ml = load_module(os.path.join(src, "tools", "mutant_lists.py"), "gz_mutant_lists")
            sm = dc.signing_module(src)
            script = os.path.join(src, "tools", "signing-mutants.py")
            with open(script, encoding="utf-8") as fh:
                for no, line in enumerate(fh, 1):
                    if line.startswith(ml.HARMLESS):
                        out.append(("signing-rules", "-", "tools/signing-mutants.py:%d" % no,
                                    "a '# harmless' line in the runner's own source: triage stands in %s only"
                                    % TRIAGE_FILE["signing-rules"]))
            reasons = ml.harmless(script, folder_only=True)
            places = harmless_places(ml, script, src, folder_only=True)
            ids = {name: ml.identity("core/signing/signing.c", old, new) for name, (old, new) in sm.RULES.items()}
            n0 = len(out)
            out += guarded_problems(ml, src, "signing-rules", reasons, ids, places)
            bad += [p[1] for p in out[n0:]]
            lines.append("%-14s %4d rules, %d problems" % ("signing-rules", len(variants), len(bad)))
            # The tool's own operator mutants: "# proven KEY: why", under the same guard.
            keys = sm.generated_keys(src)
            n0 = len(out)
            proven = ml.harmless(script, folder_only=True, mark=ml.PROVEN)
            out += guarded_problems(ml, src, "signing", proven, sm.key_ids(keys),
                                    harmless_places(ml, script, src, folder_only=True, mark=ml.PROVEN))
            lines.append("%-14s %4d mutants made, %d proven, %d problems" % ("signing", len(keys), len(proven), len(out) - n0))
        except (SystemExit, Exception) as e:
            out.append(("signing-rules", "-", "tools/signing-mutants.py", "cannot read: %s" % e))
    if os.path.exists(os.path.join(src, "tools", "lobby-mutate.py")):
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                named = [j for j in dc.lobby_jobs(src) if j[1] < 0]
            lines.append("%-14s %4d named mutants, 0 problems" % ("lobby", len(named)))
        except SystemExit as e:   # the tool's own check: a named mutant that does not apply once
            out.append(("lobby", "named", "tools/lobby-mutate.py", str(e.code)))
            lines.append("%-14s named mutants: 1 problem" % "lobby")
        except Exception as e:
            out.append(("lobby", "-", "tools/lobby-mutate.py", "cannot read: %s: %s" % (type(e).__name__, e)))
    return out


def exit_prep(src, dc, lines):
    """Every object library in exit_mutants.cfg is built by the exit shard's preparation."""
    cml = os.path.join("core", "exit", "CMakeLists.txt")
    t = dc.TOOLS.get("exit")
    if not t or not os.path.exists(os.path.join(src, cml)):
        return []
    text = open(os.path.join(src, cml), encoding="utf-8").read()
    m = re.search(r"exit_mutants\.cfg\s+CONTENT\s+\"(.*?)\"\)", text, re.S)
    if not m:
        return [("exit", "-", cml, "cannot find the exit_mutants.cfg block")]
    objs = re.findall(r"\$<TARGET_OBJECTS:([\w.-]+)>", m.group(1))
    prep = t.get("prep") if isinstance(t.get("prep"), list) else []
    out = []
    for o in objs:
        if o not in prep and not (o.endswith("_obj") and o[:-4] in prep):
            out.append(("exit", o, cml, "exit_mutants.cfg links %s, but tools/deep-checks.py's exit prep builds "
                        "neither it nor %s: its mutants end no-link in the deep checks" % (o, o[:-4])))
    lines.append("%-14s %4d test objects built first, %d problems" % ("exit prep", len(objs), len(out)))
    return out


def main(argv):
    args, base, build = [], None, None
    i = 0
    while i < len(argv):
        if argv[i] in ("--base", "--build"):
            if i + 1 >= len(argv):
                sys.exit(__doc__)
            if argv[i] == "--base":
                base = argv[i + 1]
            else:
                build = os.path.abspath(argv[i + 1])
            i += 2
            continue
        if argv[i].startswith("-"):
            sys.exit(__doc__)
        args.append(argv[i])
        i += 1
    if len(args) > 1:
        sys.exit(__doc__)
    src = os.path.abspath(args[0] if args else HERE)
    if base:
        try:
            base = git(src, "rev-parse", "--verify", "--quiet", base + "^{commit}").strip()
        except subprocess.CalledProcessError:
            sys.exit("--base %s: no such commit in %s (fetch it first)" % (base, src))
    start = time.time()
    problems, lines = check(src, base, build)
    for line in lines:
        print(line)
    for tool, name, where, why in problems:
        print("PROBLEM %s %s: %s: %s" % (tool, name, where, why))
    print("%d problems%s, %.1f s" % (len(problems), " (new entries since %s)" % base[:12] if base else "",
                                    time.time() - start))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
