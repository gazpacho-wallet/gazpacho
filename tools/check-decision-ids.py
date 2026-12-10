#!/usr/bin/env python3
"""Every decision line in a pull request body carries a decision ID.

    PR_BODY="$(cat body.md)" python3 -I tools/check-decision-ids.py
    python3 -I tools/check-decision-ids.py body.md [--today YYYY-MM-DD]

A decision line is any line with one of the four tags [DEVIATION],
[UNCLEAR], [OPTIONS] or [CRITICAL] (CONTRIBUTING.md, "Reporting decisions").
It must carry an ID of the form D-<source>-<n>: the pull request's number
(D-123-1), or, written before the pull request existed, the job or branch
name in letters and digits (D-payfix-2). The ID lets every decision be
followed from the pull request to the place it is ruled on.

Lines inside HTML comments (the template's guidance) and fenced code blocks
are not checked. Until ENFORCE_FROM a missing ID is a warning; from that day
it fails the check. Standard library only.
"""
import datetime
import os
import re
import sys

ENFORCE_FROM = datetime.date(2026, 12, 17)

TAG = re.compile(r"\[(DEVIATION|UNCLEAR|OPTIONS|CRITICAL)\]")
DECISION_ID = re.compile(r"(?<![A-Za-z0-9-])D-[A-Za-z0-9]+-[0-9]+(?![A-Za-z0-9-])")


def decision_lines(body):
    """-> [(line number, line)] of the tagged lines outside comments and fences."""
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
        if not fence and TAG.search(text):
            out.append((no, text.strip()))
    return out


def missing_ids(body):
    return [(no, text) for no, text in decision_lines(body) if not DECISION_ID.search(text)]


def main(argv):
    today = datetime.datetime.now(datetime.timezone.utc).date()
    args = list(argv)
    if "--today" in args:
        i = args.index("--today")
        today = datetime.date.fromisoformat(args[i + 1])
        del args[i:i + 2]
    if args:
        with open(args[0], encoding="utf-8") as f:
            body = f.read()
    else:
        body = os.environ.get("PR_BODY", "")
    lines = decision_lines(body)
    bad = missing_ids(body)
    enforce = today >= ENFORCE_FROM
    level = "error" if enforce else "warning"
    for no, text in bad:
        short = text if len(text) <= 100 else text[:97] + "..."
        print(f"::{level}::pull request body line {no}: a decision line without an ID "
              f"(write D-<pr>-<n> first): {short}")
    print(f"{len(lines)} decision lines, {len(bad)} without an ID"
          + ("" if enforce or not bad else f" (warning only until {ENFORCE_FROM.isoformat()})"))
    return 1 if bad and enforce else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
