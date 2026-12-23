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


# A mutant the list expects not to build, on a line of its own:
#     # expected not to compile NAME: why
# (the name ends at the first colon; the reason is required). Every other
# mutant that does not compile or link tests nothing: the runners print it
# NOT-COMPILED or NOT-LINKED (not_built below), never count it killed, and
# fail the run; tools/deep-checks.py counts those lines. A marked mutant that
# does not build prints EXPECTED-NO-BUILD and does not fail the run.
EXPECTED_NO_BUILD = "# expected not to compile "
# A linker's words: a mutant whose build fails with one of these compiled.
LINK_ERRORS = re.compile(r"undefined reference to|multiple definition of|ld returned \d+ exit status|collect2: error|"
                         r"cannot find -l|ld: cannot find|undefined symbol|relocation [^\n]* against")


def expected_no_build(path, encoding=None):
    """{name: why} from the "# expected not to compile NAME: why" lines of the
    list at PATH and its folder. A malformed one stops the tool (SystemExit)."""
    out = {}
    for where, line in lines(path, encoding=encoding):
        if not line.startswith(EXPECTED_NO_BUILD):
            continue
        name, sep, why = line[len(EXPECTED_NO_BUILD):].rstrip("\n").partition(":")
        name, why = name.strip(), why.strip()
        if not sep or not name or " " in name or not why:
            raise SystemExit("%s: expected '# expected not to compile NAME: why'" % where)
        if name in out:
            raise SystemExit("%s: %s is marked twice" % (where, name))
        out[name] = why
    return out


def build_failure(output):
    """"not linked" if OUTPUT (a failed build's) holds a linker error, else
    "not compiled"."""
    return "not linked" if LINK_ERRORS.search(output or "") else "not compiled"


def first_error(output):
    """The first line of OUTPUT that names an error (else its first line), cut short."""
    rows = [r.strip() for r in (output or "").splitlines() if r.strip()]
    return next((r for r in rows if "error" in r or "undefined reference" in r), rows[0] if rows else "")[:240]


def not_built(name, output, expected, prefix="", kind=None):
    """Prints the verdict of mutant NAME whose build failed with OUTPUT:
    "NOT-COMPILED NAME ..." or "NOT-LINKED NAME ..." (KIND when the runner
    knows which step failed, else build_failure), or "EXPECTED-NO-BUILD NAME
    ..." when EXPECTED (expected_no_build()) names it. Returns "not compiled",
    "not linked" or "expected". Such a mutant is never a kill; the first two
    fail the run."""
    kind = kind or build_failure(output)
    if name in expected:
        print("EXPECTED-NO-BUILD %s (%s; the list: %s)" % (name, kind, expected[name]), flush=True)
        return "expected"
    print("%s %s %s%s" % ("NOT-LINKED  " if kind == "not linked" else "NOT-COMPILED", name, prefix,
                          first_error(output)), flush=True)
    return kind


def not_built_counts(verdicts):
    """The closing line of a run's build failures, from not_built()'s returns."""
    return "not built: %d not compiled, %d not linked, %d expected not to compile (marked in the list)" % (
        verdicts.count("not compiled"), verdicts.count("not linked"), verdicts.count("expected"))
