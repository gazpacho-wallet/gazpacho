"""Where a mutation tool's mutants are listed: its main list file, then the
per-feature files beside it.

A list LIST (for example tests/exit/exit_mutants.txt) is read first, then
every *.txt file in the folder named after it with ".d" in place of ".txt"
(tests/exit/exit_mutants.d/), in sorted file-name order. Each file has the
main list's format. New mutants go in a new file there (CONTRIBUTING.md,
"Mutant lists"), so parallel branches do not all append to the same last
lines of one file and conflict.

The folder may hold only *.txt files: anything else (a misspelt "new.tx", an
editor's backup) would be silently skipped, its mutants never run, so it
stops the tool instead.

tools/deep-checks.py holds its own copy of list_files() (the workflow checks
that helper out alone); keep the two in step.
"""

import hashlib
import os
import re


def list_dir(path):
    """The per-feature folder of the list at PATH."""
    stem, ext = os.path.splitext(path)
    return stem + ".d"


def list_files(path):
    """[PATH, then the *.txt files of its folder in sorted order]. A folder
    entry that is not a regular *.txt file stops the tool (SystemExit)."""
    d = list_dir(path)
    if not os.path.isdir(d):
        return [path]
    extra = []
    for name in sorted(os.listdir(d)):
        full = os.path.join(d, name)
        if not name.endswith(".txt") or name.startswith(".") or not os.path.isfile(full):
            raise SystemExit("%s: only *.txt list files belong here, not %r" % (d, name))
        extra.append(full)
    return [path] + extra


def lines(path, encoding="utf-8"):
    """Every line of every file of the list at PATH, in order: (where, line)
    with where "FILE:N" for messages and line as read (its newline kept)."""
    for f in list_files(path):
        with open(f, encoding=encoding) as fh:
            for n, line in enumerate(fh, 1):
                yield "%s:%d" % (f, n), line


# A survivor the list has triaged as harmless, on a line of its own:
#     # harmless NAME: why
# (the name ends at the first colon; the reason is required). Read by the
# runners that report survivors (tools/mutate-keys.py, mutate-net.py,
# mutate-s5s6.py): such a survivor prints "TRIAGED", not "SURVIVED", and does
# not fail the run. Anything else, including a survivor triaged only in prose
# or as "not reachable" or "follow-up", still fails. A triage line naming no
# mutant is an ORPHAN and fails a run of the whole list.
HARMLESS = "# harmless "
# The same form for a tool that makes its mutants itself (tools/signing-mutants.py mutants): "# proven KEY: why",
# KEY naming the mutant by what it changes and not by its line number (that tool's generated_keys()).
PROVEN = "# proven "


def harmless(path, encoding=None, folder_only=False, mark=HARMLESS):
    """{name: why} from the "# harmless NAME: why" lines of the list at PATH
    and its folder (FOLDER_ONLY: the folder alone, for a tool whose PATH is
    its own source, tools/signing-mutants.py: a line there would be a hidden
    second triage place). MARK: the lines' form, HARMLESS or PROVEN. A
    malformed one stops the tool (SystemExit)."""
    out = {}
    src = lines(path, encoding=encoding)
    if folder_only:
        src = ((w, l) for w, l in src if not w.startswith(path + ":"))
    for where, line in src:
        if not line.startswith(mark):
            continue
        name, sep, why = line[len(mark):].rstrip("\n").partition(":")
        name, why = name.strip(), why.strip()
        if not sep or not name or " " in name or not why:
            raise SystemExit("%s: expected '%sNAME: why'" % (where, mark))
        if name in out:
            raise SystemExit("%s: %s is triaged twice" % (where, name))
        out[name] = why
    return out


def triage_report(listed, killed, survivors, triaged, whole, tool=None):
    """Prints the triage verdicts shared by the runners. LISTED: every mutant
    name of the list; KILLED: the mutants this run killed; SURVIVORS: those
    that survived; TRIAGED: harmless() (for a GUARDED tool, what honoured()
    kept); WHOLE: the run took the whole list (only then do orphans count);
    TOOL: the runner's deep-checks name. Returns (untriaged survivors,
    orphans); for a GUARDED tool a killed mutant still triaged is STALE and is
    returned with the orphans, so the run fails: its triage no longer
    describes the code and must be dropped (or re-argued) under review."""
    stale = []
    for n in killed:
        if n in triaged:
            if tool in GUARDED:
                print("STALE       %s is killed but still triaged: drop its triage line and its row in %s"
                      % (n, ALLOWED), flush=True)
                stale.append(n)
            else:
                print("NOTE        %s is killed but still triaged harmless: drop its triage line" % n, flush=True)
    orphans = sorted(set(triaged) - set(listed)) if whole else []
    for n in orphans:
        print("ORPHAN      %s (a triage line with no such mutant)" % n, flush=True)
    return [s for s in survivors if s not in triaged], orphans + sorted(stale)


# Guarded triage (review A of #383, H1 and M1). A survivor of a tool in
# GUARDED (signing, key handling, the sealed journal and storage files) is
# treated as triaged only if all three hold:
#   1. its triage line gives a written reason, in the list's own form
#      ("# harmless NAME: why"; the signer's "# equivalent NAME: why"): at
#      least MIN_WORDS words and MIN_CHARS characters, so a one-word verdict
#      ("equivalent", "harmless; trust me") is refused;
#   2. it has a row in ALLOWED, the guarded allow list, naming the tool, the
#      mutant and the mutant's identity() (a hash of its file, old text, new
#      text and occurrence): a later change of the mutant, or of the rule it
#      removes, no longer matches, so its triage needs a new review;
#   3. it is not killed (triage_report: STALE).
# ALLOWED is a CI-gating file (tools/check-ci-change-label.py's PROTECTED and
# .github/CODEOWNERS): a row is added only through a pull request whose head
# commit carries ci-change-reviewed, which the coordinator sets after both
# reviewers have checked the reason. Anything else is refused: the runner
# prints REFUSED and the survivor counts as a survivor; tools/check-mutant-
# lists.py reports each as a PROBLEM without building anything.
# "signing" is tools/signing-mutants.py's own operator mutants ("# proven KEY: why"); "signing-rules" its rules.
GUARDED = ("signing-rules", "signing", "signer", "keys", "s5s6")
ALLOWED = "tools/mutant-triage-allowed.txt"
MIN_WORDS, MIN_CHARS = 8, 40
WORD = re.compile(r"[A-Za-z0-9_]+")


def identity(file, old, new, nth=0):
    """The 16 hex digits naming one mutant's text: its file, old and new
    text and occurrence (0: the only one)."""
    raw = "\0".join((file.strip(), old, new, str(nth or 0)))
    return hashlib.sha256(raw.encode("utf-8")).hexdigest()[:16]


def unreasoned(why):
    """None if WHY is a written reason (rule 1 above), else what it lacks."""
    if len(WORD.findall(why)) < MIN_WORDS or len(why.strip()) < MIN_CHARS:
        return ("a bare triage (%r): a guarded tool's triage gives its reason, at least %d words and %d characters"
                % (why.strip()[:60], MIN_WORDS, MIN_CHARS))
    return None


def allowed(src):
    """{(tool, name): (hash, approval, where)} from ALLOWED under SRC: lines
    "TOOL NAME HASH APPROVAL..." (whitespace separated; APPROVAL is who
    reviewed the reason, and when). Comments and blank lines are skipped. A
    malformed line, an unknown tool or a row given twice stops the tool
    (SystemExit). A missing file allows nothing."""
    out = {}
    path = os.path.join(src, ALLOWED)
    if not os.path.exists(path):
        return out
    with open(path, encoding="utf-8") as fh:
        for n, line in enumerate(fh, 1):
            if not line.strip() or line.startswith("#"):
                continue
            f = line.split(None, 3)
            where = "%s:%d" % (ALLOWED, n)
            if len(f) < 4 or f[0] not in GUARDED or not re.fullmatch(r"[0-9a-f]{16}", f[2]):
                raise SystemExit("%s: expected 'TOOL NAME HASH APPROVAL' with TOOL one of %s and HASH 16 hex digits"
                                 % (where, ", ".join(GUARDED)))
            if (f[0], f[1]) in out:
                raise SystemExit("%s: %s %s is listed twice" % (where, f[0], f[1]))
            out[(f[0], f[1])] = (f[2], f[3].strip(), where)
    return out


def triage_refusals(tool, src, triaged, ids):
    """{name: why} of the triage lines of TOOL that are not honoured (rules 1
    and 2 above). TRIAGED: {name: reason}; IDS: {name: identity()} of the
    tool's mutants. A name with no mutant is left to the orphan checks. Empty
    for a tool not in GUARDED."""
    if tool not in GUARDED:
        return {}
    rows = allowed(src)
    out = {}
    for name in sorted(triaged):
        if name not in ids:
            continue
        why = unreasoned(triaged[name])
        row = rows.get((tool, name))
        if why is None and row is None:
            why = ("no row in the guarded allow list %s (its hash now: %s): a guarded tool's triage needs one, added "
                   "in a pull request the coordinator marks ci-change-reviewed after both reviews" % (ALLOWED, ids[name]))
        elif why is None and row[0] != ids[name]:
            why = ("its row in %s (%s) is for another text of this mutant (%s now): the mutant or its rule changed "
                   "since the triage was reviewed" % (ALLOWED, row[0], ids[name]))
        if why:
            out[name] = why
    return out


def honoured(tool, src, triaged, ids):
    """TRIAGED less what triage_refusals() refuses, each refusal printed as
    "REFUSED NAME: why". A runner of a GUARDED tool calls this before it
    reports, so a refused triage leaves its survivor a survivor."""
    refused = triage_refusals(tool, src, triaged, ids)
    for name, why in sorted(refused.items()):
        print("REFUSED     %s triage: %s" % (name, why), flush=True)
    return {k: v for k, v in triaged.items() if k not in refused}
