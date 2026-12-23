#!/usr/bin/env python3
"""afterlist check: deferring decisions must point at the after-1.0 register.

    python3 -I tools/afterlist/check.py PR_NUMBER [--register FILE]
    python3 -I tools/afterlist/check.py --body-file FILE [--changed FILE] [--register FILE]
    python3 -I tools/afterlist/check.py --register-only [--register FILE]
    python3 -I tools/afterlist/check.py --docs [--root DIR] [--baseline FILE]
                                       [--print-baseline] [--register FILE]

docs/AFTER-1.0.md is the one register of everything deliberately left out
of 1.0 or of the first milestone. Its rule: a decision or a pull request that
defers something adds or updates an AF row in the same pull request.

This check reads a pull request body (with `gh pr view N --repo
gazpacho-wallet/gazpacho --json body,files`, or from FILE) and lists every
decision line (a line that opens with a D-<source>-<n> ID and carries
[DEVIATION], [UNCLEAR], [OPTIONS] or [CRITICAL], as tools/decisions reads
them) whose text defers. Deferring words: "defer", "deferred", "deferring",
"deferral", "postponed", "later" (not "later in 1.0", "the later of" or
"a later <thing>"), "after 1.0" (or 1.0.0), "post-1.0", "past 1.0",
"beyond 1.0", "not in 1.0", "out of 1.0", "after", "past" or "beyond the
first milestone", "not in the first milestone", "after" a later minor
version (1.2 and up), "next version" or "next release", "first update after"
or "first item after", "post-signet", "not assumed until", and "until ...
passes". Each such line must name an AF-<n> that the register holds. A line
whose deferring word defers nothing may say `no-AF:` followed by the reason;
such lines are listed as notes, never silently passed. A [MILESTONE-ONLY]
measure is 1.0 work registered in docs/MILESTONE-TEMPORARY.md, not a
deferral, so the marker alone does not count. Each line is read on its own,
as tools/decisions reads them: a decision wrapped over several lines is
checked on its first line only, so keep the AF reference on that line.

The same pull request must change docs/AFTER-1.0.md when any of its
decision lines defers (opt-outs aside): with a pull request number the
changed files come from gh; with --body-file from --changed FILE (one path a
line), and without it that rule is not checked (a note says so).

--docs applies the same rule to the decision lines written in the design
notes and specs (every .md under docs/design-2026-12/ and spec/ below
--root, the repository by default). Lines that already deferred with no AF
row when the rule came in are listed in --baseline
(tools/afterlist/docs-baseline.txt: "path<TAB>D-label" a line); any other is
a finding, and a baseline entry that no longer needs to be there is a note.
--print-baseline prints the entries the tree needs, for review, and writes
nothing.

It also checks the register itself: AF IDs canonical (AF-1, not AF-01 or
AF-0), unique and numbered from AF-1 without gaps; every table holding AF
rows has ID, Status and Source columns; every row carries a status (designed,
studied, idea, or retired for a row kept after it was built or withdrawn)
and a source.

Prints IDs, paths, line numbers and findings only, never the body's text.
Never writes to GitHub or to the tree.

Exit: 0 nothing missing; 1 findings; 2 bad input.
Python 3 standard library only.
"""
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools", "decisions"))
import declib  # noqa: E402

REGISTER = os.path.join(ROOT, "docs", "AFTER-1.0.md")
REGISTER_PATH = "docs/AFTER-1.0.md"
BASELINE = os.path.join(HERE, "docs-baseline.txt")
DOC_ROOTS = ("docs/design-2026-12", "spec")

DEFERS = re.compile(
    r"(?<![A-Za-z0-9-])(?:deferred|defers?|deferring|deferrals?|postpone[ds]?"
    # "later", but not "later in 1.0" (D-after10-9), "the later of", or "a later L",
    # "every later share", "no later block" (an adjective after a determiner)
    r"|(?<!\ba )(?<!\ban )(?<!\bthe )(?<!\bevery )(?<!\beach )(?<!\bany )(?<!\bno )later(?! in 1\.0(?![0-9.]*[0-9]))(?! of(?![A-Za-z0-9]))"
    r"|(?:after|post|past|beyond|not in|out of)[ -]1\.0(?:\.0)?(?![0-9.]*[0-9])"
    r"|after 1\.[1-9][0-9]*(?:\.[0-9]+)*"
    r"|(?:after|past|beyond) the first milestone|not in the first milestone"
    r"|next (?:version|release)|first (?:update|item) after|post-signet"
    r"|not assumed until|until [^.;\n]{0,40}?(?<![A-Za-z0-9-])pass(?:es)?)(?![A-Za-z0-9])",
    re.IGNORECASE)
# Any AF-<digits>; one that is not canonical (AF-0, AF-07) is a finding.
AF_REF = re.compile(r"(?<![A-Za-z0-9-])AF-([0-9]+)(?![A-Za-z0-9])")
OPT_OUT = re.compile(r"(?<![A-Za-z0-9-])no-AF:\s*\S", re.IGNORECASE)
STATUSES = ("designed", "studied", "idea", "retired")
STATUS = re.compile(r"^(?:" + "|".join(STATUSES) + r")(?![A-Za-z0-9])", re.IGNORECASE)
EMPTY = " -\u2013\u2014*_`"
# A register row: a table line whose first cell is an AF ID, in bold or not.
ROW = re.compile(r"^\|\s*\**(AF-[0-9]+)\**\s*\|")


def canonical(af):
    """True for AF-<n> with n >= 1 and no leading zero."""
    return re.fullmatch(r"AF-[1-9][0-9]*", af) is not None


def read_register(path):
    """-> ({"AF-n": (line number, cells)}, [findings]) for the register."""
    with open(path, encoding="utf-8") as f:
        text = f.read()
    rows = {}
    order = []
    findings = []
    status_col = source_col = None
    header_line = None
    for no, line in enumerate(text.splitlines(), 1):
        if not line.startswith("|"):
            # A table ends at its first non-table line; the next needs its own header.
            status_col = source_col = None
            header_line = None
            continue
        cells = declib.split_row(line)
        low = [c.lower().strip("* ") for c in cells]
        if low and low[0] == "id":
            header_line = no
            status_col = low.index("status") if "status" in low else None
            source_col = low.index("source") if "source" in low else None
            continue
        m = ROW.match(line)
        if not m:
            continue
        af = m.group(1)
        if not canonical(af):
            findings.append(f"register line {no}: {af} is not canonical (AF-1, AF-2, ...)")
            continue
        if af in rows:
            findings.append(f"register line {no}: {af} used twice (first at line {rows[af][0]})")
            continue
        rows[af] = (no, cells)
        order.append(int(af[3:]))
        if status_col is None or status_col >= len(cells):
            findings.append(f"register line {no}: {af} has no status column")
        elif not STATUS.match(cells[status_col].strip("* ")):
            findings.append(f"register line {no}: {af} status is not one of {', '.join(STATUSES)}")
        if header_line is not None and source_col is None:
            findings.append(f"register line {no}: {af} is in a table with no Source column (header line {header_line})")
        elif source_col is None or source_col >= len(cells) or not cells[source_col].strip(EMPTY):
            findings.append(f"register line {no}: {af} names no source")
    if not rows:
        findings.append("register: no AF rows found")
    else:
        want = list(range(1, len(order) + 1))
        if sorted(order) != want:
            missing = sorted(set(want) - set(order))
            findings.append("register: AF IDs are not AF-1 to AF-%d without gaps (missing %s)"
                            % (len(order), ", ".join("AF-%d" % n for n in missing) or "none; IDs beyond the count"))
    return rows, findings


def deferring_decisions(body):
    """-> [(line, label, AF refs, opted out)] for deferring decision lines.

    A decision line is one tools/decisions treats as defining a label (its
    ID opens the line) and that carries a decision tag. Lines in HTML
    comments and fenced code are skipped, as there.
    """
    out = []
    for no, text in declib.body_lines(body):
        if not declib.TAG.search(text):
            continue
        m = declib.DEFINING.match(text)
        if not m or not DEFERS.search(text):
            continue
        refs = ["AF-" + n for n in AF_REF.findall(text)]
        out.append((no, m.group(1), refs, bool(OPT_OUT.search(text))))
    return out


def check_body(body, rows, where="line "):
    """-> (findings, notes) for one body against the register's rows."""
    findings = []
    notes = []
    for no, label, refs, opted in deferring_decisions(body):
        odd = [r for r in refs if not canonical(r)]
        unknown = [r for r in refs if canonical(r) and r not in rows]
        if odd:
            findings.append(f"{where}{no}: {label} names {', '.join(odd)}, which is not canonical (AF-1, AF-2, ...)")
        if unknown:
            findings.append(f"{where}{no}: {label} names {', '.join(unknown)}, which the register does not hold")
        elif refs and not odd:
            continue
        elif odd:
            continue
        elif opted:
            notes.append(f"{where}{no}: {label} defers by its words but says no-AF (check its reason)")
        else:
            findings.append(f"{where}{no}: {label} defers something but names no AF row")
    return findings, notes


def needs_register_change(body):
    """True when a decision line defers and does not opt out."""
    return any(not opted for _no, _label, _refs, opted in deferring_decisions(body))


def fetch_files(pr):
    """The paths pull request `pr` changes, read with `gh pr view` (read only).

    GZ_GH names a stand-in for gh, as in tools/decisions.
    """
    declib.check_pr(pr)
    gh = os.environ.get("GZ_GH", "gh")
    r = subprocess.run([gh, "pr", "view", str(pr), "--repo", declib.REPO, "--json", "files"],
                       capture_output=True, text=True, timeout=120)
    if r.returncode != 0:
        raise RuntimeError("gh pr view failed: " + declib.redact(r.stderr.strip())[:300])
    return [f.get("path", "") for f in (json.loads(r.stdout).get("files") or [])]


def read_lines_file(path):
    with open(path, encoding="utf-8") as f:
        return [ln.strip() for ln in f if ln.strip() and not ln.lstrip().startswith("#")]


def read_baseline(path):
    """-> {(path, label)} from the baseline file; a missing file is empty."""
    out = set()
    if not os.path.exists(path):
        return out
    for no, line in enumerate(read_lines_file(path), 1):
        parts = line.split("\t")
        if len(parts) != 2 or not declib.DECISION_ID.fullmatch(parts[1].strip()):
            raise ValueError(f"baseline entry {no} is not 'path<TAB>D-label'")
        out.add((parts[0].strip(), parts[1].strip()))
    return out


def doc_files(root):
    """-> sorted repository-relative paths of the .md files the rule covers."""
    out = []
    for top in DOC_ROOTS:
        base = os.path.join(root, top)
        for d, _dirs, files in os.walk(base):
            for name in files:
                if name.endswith(".md"):
                    out.append(os.path.relpath(os.path.join(d, name), root).replace(os.sep, "/"))
    return sorted(out)


def check_docs(root, rows, baseline):
    """-> (findings, notes, deferring lines, needed baseline entries) for the docs."""
    findings = []
    notes = []
    needed = set()
    count = 0
    for rel in doc_files(root):
        with open(os.path.join(root, rel), encoding="utf-8") as f:
            text = f.read()
        found = deferring_decisions(text)
        count += len(found)
        f_findings, f_notes = check_body(text, rows, where=rel + ":")
        bare = {label for _no, label, refs, opted in found if not refs and not opted}
        for msg in f_findings:
            m = re.search(r": (D-\S+) defers something but names no AF row$", msg)
            if m and m.group(1) in bare and (rel, m.group(1)) in baseline:
                continue
            findings.append(msg)
        notes += f_notes
        needed |= {(rel, label) for label in bare}
    for rel, label in sorted(baseline - needed):
        notes.append(f"baseline entry {rel} {label} is no longer needed (the line names an AF row, opts out or is gone)")
    return findings, notes, count, needed


def parse_args(argv):
    args = list(argv)
    opts = {"register": REGISTER, "body_file": None, "register_only": False, "pr": None,
            "changed": None, "docs": False, "root": ROOT, "baseline": BASELINE,
            "print_baseline": False}
    i = 0
    rest = []
    files_opt = {"--register": "register", "--body-file": "body_file", "--changed": "changed",
                 "--root": "root", "--baseline": "baseline"}
    while i < len(args):
        a = args[i]
        if a in files_opt:
            if i + 1 >= len(args):
                raise ValueError(a + " needs a file")
            opts[files_opt[a]] = args[i + 1]
            i += 2
            continue
        if a == "--register-only":
            opts["register_only"] = True
        elif a == "--docs":
            opts["docs"] = True
        elif a == "--print-baseline":
            opts["print_baseline"] = True
        elif a.startswith("-"):
            raise ValueError("unknown option " + a)
        else:
            rest.append(a)
        i += 1
    if opts["print_baseline"] and not opts["docs"]:
        raise ValueError("--print-baseline goes with --docs")
    if opts["register_only"] or opts["docs"]:
        if rest or opts["body_file"] or opts["changed"]:
            raise ValueError("--register-only and --docs take no pull request, body or changed files")
        if opts["register_only"] and opts["docs"]:
            raise ValueError("give --register-only or --docs, not both")
    elif opts["body_file"]:
        if rest:
            raise ValueError("give a pull request number or --body-file, not both")
    else:
        if len(rest) != 1:
            raise ValueError("usage: check.py (PR_NUMBER | --body-file FILE | --register-only | --docs) [--register FILE]")
        if opts["changed"]:
            raise ValueError("--changed goes with --body-file; a pull request's files come from gh")
        declib.check_pr(rest[0])
        opts["pr"] = rest[0]
    return opts


def main(argv):
    try:
        o = parse_args(argv)
        rows, reg_findings = read_register(o["register"])
        body = None
        changed = None
        baseline = set()
        if o["docs"]:
            baseline = read_baseline(o["baseline"])
        elif not o["register_only"]:
            body = declib.load_body(o["pr"], o["body_file"])
            if o["pr"]:
                changed = fetch_files(o["pr"])
            elif o["changed"]:
                changed = read_lines_file(o["changed"])
    except (ValueError, RuntimeError, OSError) as e:
        print("afterlist: " + declib.redact(str(e)), file=sys.stderr)
        return 2
    findings = list(reg_findings)
    notes = []
    checked = 0
    if o["docs"]:
        f, notes, checked, needed = check_docs(o["root"], rows, baseline)
        findings += f
        if o["print_baseline"]:
            for rel, label in sorted(needed):
                print(f"{rel}\t{label}")
            return 0
    elif body is not None:
        checked = len(deferring_decisions(body))
        f, notes = check_body(body, rows)
        findings += f
        if changed is None:
            if needs_register_change(body):
                notes.append("changed files not given, so the rule that this pull request changes "
                             + REGISTER_PATH + " is not checked")
        elif needs_register_change(body) and REGISTER_PATH not in changed:
            findings.append("the pull request defers something but does not change " + REGISTER_PATH)
    for n in notes:
        print("note: " + n)
    for f in findings:
        print("missing: " + f)
    print("afterlist: %d AF rows; %d deferring decision lines; %d findings"
          % (len(rows), checked, len(findings)))
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
