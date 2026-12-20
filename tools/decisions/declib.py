"""Shared parsing for the decision tools (decgate, regdoc, dectrack).

A decision line is a line with one of the four tags [DEVIATION], [UNCLEAR],
[OPTIONS] or [CRITICAL] (CONTRIBUTING.md, "Reporting decisions"). Its label
is the decision ID that opens it, D-<source>-<n>: the pull request's
number or a job name (letters and digits, words joined by hyphens, as in
D-api-check-flake-1), then a count from 1. Other IDs are citations.

The register is a private markdown file of table rows, one row per decision.
It is never part of the repository; these tools only read it, and regdoc
appends to it on request. Standard library only.
"""
import json
import os
import re
import subprocess

REPO = "gazpacho-wallet/gazpacho"
TAGS = ("DEVIATION", "UNCLEAR", "OPTIONS", "CRITICAL")
TAG = re.compile(r"\[(DEVIATION|UNCLEAR|OPTIONS|CRITICAL)\]")
_B = r"(?<![A-Za-z0-9-])"
_E = r"(?![A-Za-z0-9-])"
# The source may hold hyphens (D-get-unstuck-3); the last hyphen-and-digits
# group is the count, so D-221-5 is source 221, count 5.
_SLUG = r"([A-Za-z0-9]+(?:-[A-Za-z0-9]+)*)"
DECISION_ID = re.compile(_B + r"D-" + _SLUG + r"-([0-9]+)" + _E)
# A range written in the register, D-b012-14..28: every number from 14 to 28.
ID_RANGE = re.compile(_B + r"D-" + _SLUG + r"-([0-9]+)\.\.([0-9]+)" + _E)
# A line that defines a decision opens with its ID: after an optional list
# marker, quote or table pipe, an optional short lead-in ending in a colon
# ("New:", "**RESOLVED in piece 5**:"), any backticks or bold, and any tags.
_LEAD = r"[`*_>|#\s]|\[(?:DEVIATION|UNCLEAR|OPTIONS|CRITICAL)\]"
DEFINING = re.compile(r"^\s*(?:(?:[-*+]|[0-9]+[.)])\s+)?(?:[^:\n]{1,60}:)?(?:" + _LEAD + r")*"
                      + _B + r"(D-" + _SLUG + r"-[0-9]+)" + _E)
# A range is expanded only up to this many numbers, so a typo cannot make a huge set.
MAX_RANGE = 200

# Strings that look like credentials or private keys. Anything printed from a
# pull request body or a register passes through redact() first.
_SECRETS = [
    re.compile(r"\bgh[pousr]_[A-Za-z0-9]{20,}"),
    re.compile(r"\bgithub_pat_[A-Za-z0-9_]{20,}"),
    re.compile(r"\b[xtuvyzXYZ]prv[1-9A-HJ-NP-Za-km-z]{100,}"),
    re.compile(r"\bAKIA[0-9A-Z]{16}\b"),
    re.compile(r"(?i)\bbearer\s+[A-Za-z0-9._~+/=-]{16,}"),
    re.compile(r"-----BEGIN [A-Z ]*PRIVATE KEY-----.*?(-----END [A-Z ]*PRIVATE KEY-----|$)", re.S),
    re.compile(r"(?i)\b(token|password|passphrase|secret|api[_-]?key)\s*[:=]\s*\S+"),
]


def redact(text):
    for pat in _SECRETS:
        text = pat.sub("[REDACTED]", text)
    return text


def body_lines(body):
    """-> [(line number, text)] outside HTML comments and fenced code."""
    out = []
    fence = False
    comment = False
    for no, line in enumerate(body.splitlines(), 1):
        text = line
        if comment:
            if "-->" not in text:
                continue
            text = text.split("-->", 1)[1]
            comment = False
        while "<!--" in text:
            pre, post = text.split("<!--", 1)
            if "-->" in post:
                text = pre + post.split("-->", 1)[1]
            else:
                text = pre
                comment = True
        if re.match(r"^\s*(```|~~~)", text):
            fence = not fence
            continue
        if not fence:
            out.append((no, text))
    return out


def decisions_in_body(body):
    """-> (labelled, unlabelled).

    labelled: [{"label", "tags", "line", "text", "defined"}], one per label,
    in body order. A tagged line that opens with an ID (DEFINING) defines
    that label; the first such line gives its line and text. A tagged line
    whose first ID sits mid-sentence only cites it: its tags join the label,
    and a label that is only ever cited is still listed (so the gate checks
    it) with "defined" False, its line and text those of the first citation.
    Tags of defining lines come first, then tags only citations add.
    unlabelled: [(line number, text)] of tagged lines with no ID.
    """
    defined = {}
    cited = {}
    tags_of = {}  # label -> (tags of defining lines, tags of citations)
    unlabelled = []
    for no, text in body_lines(body):
        tags = TAG.findall(text)
        if not tags:
            continue
        m = DEFINING.match(text)
        if m:
            label, into = m.group(1), defined
        else:
            m = DECISION_ID.search(text)
            if not m:
                unlabelled.append((no, text.strip()))
                continue
            label, into = m.group(0), cited
        if label not in into:
            into[label] = {"label": label, "line": no, "text": text.strip()}
        lt = tags_of.setdefault(label, ([], []))[0 if into is defined else 1]
        for t in tags:
            if t not in lt:
                lt.append(t)
    out = []
    for label in tags_of:
        d = dict(defined.get(label) or cited[label])
        d["defined"] = label in defined
        own, more = tags_of[label]
        d["tags"] = own + [t for t in more if t not in own]
        out.append(d)
    out.sort(key=lambda d: d["line"])
    return out, unlabelled


def split_row(line):
    """Cells of a markdown table row (escaped pipes stay inside a cell)."""
    s = line.strip()
    if s.startswith("|"):
        s = s[1:]
    if s.endswith("|") and not s.endswith("\\|"):
        s = s[:-1]
    return [c.strip() for c in re.split(r"(?<!\\)\|", s)]


def is_separator(cells):
    return bool(cells) and all(re.fullmatch(r":?-{3,}:?", c) for c in cells)


def read_register(path):
    """-> {"lines", "header", "rows"}; rows are {"line", "cells", "raw"}.

    The header is the first table row followed by a separator row. Separator
    rows and the header are not rows.
    """
    with open(path, "rb") as f:
        raw = f.read()
    text = raw.decode("utf-8")
    lines = text.splitlines()
    header = None
    header_at = None
    rows = []
    for i, line in enumerate(lines):
        if not line.lstrip().startswith("|"):
            continue
        cells = split_row(line)
        if is_separator(cells):
            if header is None and i > 0 and lines[i - 1].lstrip().startswith("|"):
                header = split_row(lines[i - 1])
                header_at = i - 1
                rows = [r for r in rows if r["line"] != i]  # the header was taken as a row
            continue
        rows.append({"line": i + 1, "cells": cells, "raw": line})
    return {"raw": raw, "eol": line_ending(raw), "text": text, "lines": lines, "header": header, "header_line": header_at, "rows": rows}


def ids_in_text(text):
    """Every decision ID a register cell names, ranges expanded."""
    out = set()
    for m in ID_RANGE.finditer(text):
        lo, hi = int(m.group(2)), int(m.group(3))
        if lo <= hi and hi - lo < MAX_RANGE:
            for n in range(lo, hi + 1):
                out.add(f"D-{m.group(1)}-{n}")
    for m in DECISION_ID.finditer(text):
        out.add(m.group(0))
    return out


def register_ids(reg):
    out = set()
    for r in reg["rows"]:
        out |= ids_in_text(r["raw"])
    return out


def line_ending(raw):
    """The file's line ending, taken from its first line: CRLF, CR or LF."""
    m = re.search(rb"\r\n|\r|\n", raw)
    return m.group(0).decode() if m else "\n"


def row_key(cells):
    """A row's number as written, digits with an optional split letter (2, 2a)."""
    if cells and re.fullmatch(r"[0-9]+[a-z]?", cells[0]):
        return cells[0]
    return None


def row_number(cells):
    """The row's number without a split letter (2a gives 2)."""
    k = row_key(cells)
    return int(k.rstrip("abcdefghijklmnopqrstuvwxyz")) if k else None


def check_pr(pr):
    if not re.fullmatch(r"[1-9][0-9]{0,6}", str(pr)):
        raise ValueError("the pull request number must be digits")


def fetch_body(pr):
    """The body of pull request `pr`, read with `gh pr view` (read only).

    GZ_GH names a stand-in for gh (the tests use one); the arguments are fixed,
    so it works from any directory.
    """
    check_pr(pr)
    gh = os.environ.get("GZ_GH", "gh")
    r = subprocess.run([gh, "pr", "view", str(pr), "--repo", REPO, "--json", "body"],
                       capture_output=True, text=True, timeout=120)
    if r.returncode != 0:
        raise RuntimeError("gh pr view failed: " + redact(r.stderr.strip())[:300])
    return json.loads(r.stdout).get("body") or ""


def load_body(pr, body_file):
    if body_file:
        with open(body_file, encoding="utf-8") as f:
            return f.read()
    return fetch_body(pr)
