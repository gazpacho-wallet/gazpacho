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

import os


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


def harmless(path, encoding=None):
    """{name: why} from the "# harmless NAME: why" lines of the list at PATH
    and its folder. A malformed one stops the tool (SystemExit)."""
    out = {}
    for where, line in lines(path, encoding=encoding):
        if not line.startswith(HARMLESS):
            continue
        name, sep, why = line[len(HARMLESS):].rstrip("\n").partition(":")
        name, why = name.strip(), why.strip()
        if not sep or not name or " " in name or not why:
            raise SystemExit("%s: expected '# harmless NAME: why'" % where)
        if name in out:
            raise SystemExit("%s: %s is triaged twice" % (where, name))
        out[name] = why
    return out


def triage_report(listed, killed, survivors, triaged, whole):
    """Prints the triage verdicts shared by the runners. LISTED: every mutant
    name of the list; KILLED: the mutants this run killed; SURVIVORS: those
    that survived; TRIAGED: harmless(); WHOLE: the run took the whole list
    (only then do orphans count). Returns (untriaged survivors, orphans)."""
    for n in killed:
        if n in triaged:
            print("NOTE        %s is killed but still triaged harmless: drop its triage line" % n, flush=True)
    orphans = sorted(set(triaged) - set(listed)) if whole else []
    for n in orphans:
        print("ORPHAN      %s (a '# harmless' line with no such mutant)" % n, flush=True)
    return [s for s in survivors if s not in triaged], orphans
