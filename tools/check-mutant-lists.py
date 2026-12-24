#!/usr/bin/env python3
"""Every mutant list, checked in seconds without building anything
(docs/notes/ci.md, "Mutant lists"; CI job "mutant lists apply").

    python3 -I tools/check-mutant-lists.py [SRC] [--base REV]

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
     "# harmless NAME: why" line of tools/signing-mutants.d/ names a rule.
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
     signer, the key handling and the sealed journal and storage files,
     s5s6): every triage line of such a tool gives a written reason (a bare
     "equivalent" fails) and has a row in the guarded allow list
     tools/mutant-triage-allowed.txt whose hash is the mutant's present
     identity() (a changed mutant or rule needs a new review); every row there
     names a triage line; a "# harmless" line of signing-rules, keys or s5s6
     stands in its tool's one triage file (TRIAGE_FILE), a CI-gating file, and
     names a mutant of its tool. A killed mutant still triaged is seen only by
     running it: the runners then fail (STALE).

Also: a tracked *mutants*.txt file no runner reads fails (its mutants would
never run). Exits 1 on any problem, with every problem printed as
"PROBLEM <tool> <name>: <file:line>: <why>". Standard library only.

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
READS = {"node": ("equivalent", "untested"), "onion": ("equivalent", "untested"), "tree": ("equivalent",),
         "signer": ("equivalent",), "exit": ("survivor",), "funding": ("survivor",), "lock": ("survivor",),
         "lock-program": ("survivor",), "storage": ("equivalent", "untested")}
# A record of a mutant deliberately not listed (no runner reads it).
NOT_LISTED = "# not listed NAME: why"
# The one file each guarded "# harmless" tool's triage lines may stand in; each is a CI-gating file
# (tools/check-ci-change-label.py's PROTECTED). The signer's "# equivalent" notes stay beside its mutants,
# under signer/ (code-owned), and are held by the allow list alone.
TRIAGE_FILE = {"signing-rules": "tools/signing-mutants.d/harmless.txt",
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
        if tool in ("tree", "node", "signer", "onion", "keys"):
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
    if tool in ("tree", "node", "onion"):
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


def check(src, base=None):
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
    # Every tracked list file belongs to a runner.
    if os.path.exists(os.path.join(src, "tools", "signing-mutants.py")):
        seen_lists.add("tools/signing-mutants.py")   # its triage folder, tools/signing-mutants.d/
    for p in tracked:
        if is_list_file(p):
            owner = [l for l in seen_lists if p == l or p.startswith(os.path.splitext(l)[0] + ".d/")]
            if not owner:
                problems.append(("-", "-", p, "a mutant list no runner reads (or tools/check-mutant-lists.py "
                                 "does not know): its mutants never run"))
    return problems, lines


GUARDED_SEEN = {}   # tool -> the names its triage holds (filled by guarded_problems)


def harmless_places(ml, path, src, folder_only=False):
    """{name: "file:line"} of the "# harmless" lines of the list at PATH (relative file names; FOLDER_ONLY: of
    its folder alone, as harmless() reads it)."""
    out = {}
    for where, line in ml.lines(path):
        if folder_only and where.startswith(path + ":"):
            continue
        if line.startswith(ml.HARMLESS):
            name = line[len(ml.HARMLESS):].partition(":")[0].strip()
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


def main(argv):
    args, base = [], None
    i = 0
    while i < len(argv):
        if argv[i] == "--base":
            if i + 1 >= len(argv):
                sys.exit(__doc__)
            base = argv[i + 1]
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
    problems, lines = check(src, base)
    for line in lines:
        print(line)
    for tool, name, where, why in problems:
        print("PROBLEM %s %s: %s: %s" % (tool, name, where, why))
    print("%d problems%s, %.1f s" % (len(problems), " (new entries since %s)" % base[:12] if base else "",
                                    time.time() - start))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
