#!/usr/bin/env python3
"""afterlist check: deferring decisions must point at the after-1.0 register.

    python3 -I tools/afterlist/check.py PR_NUMBER [--register FILE]
    python3 -I tools/afterlist/check.py --body-file FILE [--register FILE]
    python3 -I tools/afterlist/check.py --register-only [--register FILE]

docs/AFTER-1.0.md is the one register of everything deliberately left out
of 1.0 or of the first milestone. Its rule: a decision or a pull request that
defers something adds or updates an AF row in the same pull request.

This check reads a pull request body (with `gh pr view N --repo
gazpacho-wallet/gazpacho --json body`, or from FILE) and lists every decision
line (a line that opens with a D-<source>-<n> ID and carries [DEVIATION],
[UNCLEAR], [OPTIONS] or [CRITICAL], as tools/decisions reads them) whose text
defers: "deferred", "defer", "later", "after 1.0", "post-1.0", "past 1.0",
"beyond 1.0", "not in 1.0", "out of 1.0", "after the first milestone" or
"[MILESTONE-ONLY]". Each such line must name an AF-<n> that the register
holds. A line whose deferring word defers nothing may say `no-AF:` followed
by the reason; such lines are listed as notes, never silently passed.

It also checks the register itself: AF IDs unique and numbered from AF-1
without gaps, and every row carrying a status (designed, studied or idea)
and at least one source.

Prints IDs, line numbers and findings only, never the body's text. Never
writes to GitHub.

Exit: 0 nothing missing; 1 findings; 2 bad input.
Python 3 standard library only.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools", "decisions"))
import declib  # noqa: E402

REGISTER = os.path.join(ROOT, "docs", "AFTER-1.0.md")

DEFERS = re.compile(
    r"(?<![A-Za-z0-9-])(?:deferred|defers?|deferring|later"
    r"|(?:after|post|past|beyond|not in|out of)[ -]1\.0(?![0-9.]*[0-9])"
    r"|after the first milestone)(?![A-Za-z0-9])"
    r"|\[MILESTONE-ONLY\]",
    re.IGNORECASE)
AF_REF = re.compile(r"(?<![A-Za-z0-9-])AF-([1-9][0-9]*)(?![A-Za-z0-9])")
OPT_OUT = re.compile(r"(?<![A-Za-z0-9-])no-AF:\s*\S", re.IGNORECASE)
STATUSES = ("designed", "studied", "idea")
# A register row: a table line whose first cell is an AF ID, in bold or not.
ROW = re.compile(r"^\|\s*\**(AF-[1-9][0-9]*)\**\s*\|")


def read_register(path):
    """-> ({"AF-n": (line number, cells)}, [findings]) for the register."""
    with open(path, encoding="utf-8") as f:
        text = f.read()
    rows = {}
    order = []
    findings = []
    status_col = source_col = None
    for no, line in enumerate(text.splitlines(), 1):
        if line.startswith("|"):
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            low = [c.lower().strip("* ") for c in cells]
            if "status" in low and "id" in low:
                status_col = low.index("status")
                source_col = low.index("source") if "source" in low else None
                continue
        m = ROW.match(line)
        if not m:
            continue
        af = m.group(1)
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if af in rows:
            findings.append(f"register line {no}: {af} used twice (first at line {rows[af][0]})")
            continue
        rows[af] = (no, cells)
        order.append(int(af[3:]))
        if status_col is None or status_col >= len(cells):
            findings.append(f"register line {no}: {af} has no status column")
        else:
            st = cells[status_col].lower().strip("* ")
            if not any(st.startswith(s) for s in STATUSES):
                findings.append(f"register line {no}: {af} status is not one of {', '.join(STATUSES)}")
        if source_col is not None and (source_col >= len(cells) or not cells[source_col].strip("- ")):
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


def check_body(body, rows):
    """-> (findings, notes) for one body against the register's rows."""
    findings = []
    notes = []
    for no, label, refs, opted in deferring_decisions(body):
        unknown = [r for r in refs if r not in rows]
        if unknown:
            findings.append(f"line {no}: {label} names {', '.join(unknown)}, which the register does not hold")
        elif refs:
            continue
        elif opted:
            notes.append(f"line {no}: {label} defers by its words but says no-AF (check its reason)")
        else:
            findings.append(f"line {no}: {label} defers something but names no AF row")
    return findings, notes


def parse_args(argv):
    args = list(argv)
    opts = {"register": REGISTER, "body_file": None, "register_only": False, "pr": None}
    i = 0
    rest = []
    while i < len(args):
        a = args[i]
        if a in ("--register", "--body-file"):
            if i + 1 >= len(args):
                raise ValueError(a + " needs a file")
            opts["register" if a == "--register" else "body_file"] = args[i + 1]
            i += 2
            continue
        if a == "--register-only":
            opts["register_only"] = True
        elif a.startswith("-"):
            raise ValueError("unknown option " + a)
        else:
            rest.append(a)
        i += 1
    if opts["register_only"]:
        if rest or opts["body_file"]:
            raise ValueError("--register-only takes no pull request or body")
    elif opts["body_file"]:
        if rest:
            raise ValueError("give a pull request number or --body-file, not both")
    else:
        if len(rest) != 1:
            raise ValueError("usage: check.py (PR_NUMBER | --body-file FILE | --register-only) [--register FILE]")
        declib.check_pr(rest[0])
        opts["pr"] = rest[0]
    return opts


def main(argv):
    try:
        o = parse_args(argv)
        rows, reg_findings = read_register(o["register"])
        body = None
        if not o["register_only"]:
            body = declib.load_body(o["pr"], o["body_file"])
    except (ValueError, RuntimeError, OSError) as e:
        print("afterlist: " + declib.redact(str(e)), file=sys.stderr)
        return 2
    findings = list(reg_findings)
    notes = []
    checked = 0
    if body is not None:
        checked = len(deferring_decisions(body))
        f, notes = check_body(body, rows)
        findings += f
    for n in notes:
        print("note: " + n)
    for f in findings:
        print("missing: " + f)
    print("afterlist: %d AF rows; %d deferring decision lines; %d findings"
          % (len(rows), checked, len(findings)))
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
