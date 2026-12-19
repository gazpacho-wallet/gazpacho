"""Shared parsing for the decision tools (decgate, regdoc, dectrack).

A decision line is a line with one of the four tags [DEVIATION], [UNCLEAR],
[OPTIONS] or [CRITICAL] (CONTRIBUTING.md, "Reporting decisions"). Its label
is the decision ID written first on it, D-<source>-<n>: the pull request's
number or a job name in letters and digits, then a count from 1. Other IDs
on the same line are citations, not labels.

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
DECISION_ID = re.compile(_B + r"D-([A-Za-z0-9]+)-([0-9]+)" + _E)
# A range written in the register, D-b012-14..28: every number from 14 to 28.
ID_RANGE = re.compile(_B + r"D-([A-Za-z0-9]+)-([0-9]+)\.\.([0-9]+)" + _E)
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

    labelled: [{"label", "tags", "line", "text"}], one per label, first line
    wins (a later line citing the same label adds its tags). unlabelled:
    [(line number, text)] of tagged lines with no ID.
    """
    labelled = {}
    order = []
    unlabelled = []
    for no, text in body_lines(body):
        tags = TAG.findall(text)
        if not tags:
            continue
        m = DECISION_ID.search(text)
        if not m:
            unlabelled.append((no, text.strip()))
            continue
        label = m.group(0)
        if label not in labelled:
            labelled[label] = {"label": label, "tags": [], "line": no, "text": text.strip()}
            order.append(label)
        for t in tags:
            if t not in labelled[label]["tags"]:
                labelled[label]["tags"].append(t)
    return [labelled[k] for k in order], unlabelled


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
    with open(path, encoding="utf-8") as f:
        text = f.read()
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
    return {"text": text, "lines": lines, "header": header, "header_line": header_at, "rows": rows}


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


def row_number(cells):
    if cells and re.fullmatch(r"[0-9]+", cells[0]):
        return int(cells[0])
    return None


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
