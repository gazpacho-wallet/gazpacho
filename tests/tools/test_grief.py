#!/usr/bin/env python3
"""Test for tools/grief/model.py, the griefing audit model.

    python3 -I tests/tools/test_grief.py

Runs the model's self-checks (PR #367's table 3.2 reproduced to the sat, and the properties the
audit's argument rests on), then checks that each section of
docs/design-2026-12/GRIEFING-AUDIT.md section 4 holds exactly the model's table rows, in order,
with no stale or extra row. Standard library only; no network.
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "grief", "model.py")
DOC = os.path.join(ROOT, "docs", "design-2026-12", "GRIEFING-AUDIT.md")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def run(*args):
    return subprocess.run([sys.executable, "-I", TOOL, *args], capture_output=True, text=True)


r = run("--check")
check(r.returncode == 0 and "checks passed" in r.stdout, "model self-checks pass")

r = run()
check(r.returncode == 0, "model prints its tables")
doc = open(DOC, encoding="utf-8").read().splitlines()


def model_tables(out):
    tabs, cur = {}, None
    for ln in out.splitlines():
        if ln.startswith("## ") and ln[4:5] == ".":
            cur = ln[3]
            tabs[cur] = []
        elif cur and ln.startswith("|"):
            tabs[cur].append(ln)
    return tabs


def doc_rows(heading):
    at = [i for i, ln in enumerate(doc) if ln.startswith(heading)]
    if len(at) != 1:
        return None
    out = []
    for ln in doc[at[0] + 1:]:
        if ln.startswith("#"):
            break
        if ln.startswith("|"):
            out.append(ln)
    return out


SECTIONS = {"A": "### 4.1 ", "B": "### 4.2 ", "C": "### 4.3 ", "D": "### 4.4 ", "E": "### 4.5 ",
            "F": "### 4.6 ", "G": "### 4.7 "}
tabs = model_tables(r.stdout)
check(sorted(tabs) == sorted(SECTIONS), f"the model prints tables {''.join(sorted(tabs))}")
for letter, heading in SECTIONS.items():
    rows = doc_rows(heading)
    check(rows is not None, f"the document has one heading {heading.strip()}")
    check(rows == tabs.get(letter), f"table {letter} under {heading.strip()} equals the model's")

# The headline figures quoted in section 0 come from the model's tables.
text = "\n".join(doc)
for fig in ("2,793 / 7,310 / 38,630 / 194,470", "317,980", "42 / 2,078 / 33,398 / 189,238",
            "2,665 / 5,565 / 30,660 / 153,300", "1,248 / 2,810 / 15,048 / 75,238", "4,884 / 7,784 / 30,660 / 153,300",
            "98,685", "416,665", "199,670"):
    check(fig in text, f"the document quotes {fig}")
out = r.stdout
for fig in ("2,793", "7,310", "38,630", "194,470", "317,980", "2,078", "33,398", "189,238",
            "1,248", "2,810", "15,048", "75,238", "4,884", "7,784", "208", "416,665", "199,670"):
    check(fig in out, f"the model prints {fig}")

if failures:
    print(f"{len(failures)} failure(s)")
    sys.exit(1)
print("all checks passed")
