#!/usr/bin/env python3
"""Test for tools/presign/model.py, the pre-signing map's model.

    python3 -I tests/tools/test_presign.py

Runs the model's self-checks (channel.md 11.2's state_blob_size and per-1,000-payment totals,
CLAIM-SAFETY 5.1's rung counts and low fees, LH1-STUDY's per-update figures, COVER-1.0's rung
bytes, reproduced exactly), then checks that each table of docs/design-2026-12/PRESIGN-MAP.md
section 3 holds exactly the model's rows, in order, and that the figures section 0 quotes are the
model's. Standard library only; no network.
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "presign", "model.py")
DOC = os.path.join(ROOT, "docs", "design-2026-12", "PRESIGN-MAP.md")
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


SECTIONS = {"A": "### 3.1 ", "B": "### 3.2 ", "C": "### 3.3 ", "D": "### 3.4 "}
tabs = model_tables(r.stdout)
check(sorted(tabs) == sorted(SECTIONS), f"the model prints tables {''.join(sorted(tabs))}")
for letter, heading in SECTIONS.items():
    rows = doc_rows(heading)
    check(rows is not None, f"the document has one heading {heading.strip()}")
    check(rows == tabs.get(letter), f"table {letter} under {heading.strip()} equals the model's")

# The headline figures of section 0 come from the model's tables.
text = "\n".join(doc)
out = r.stdout
for fig in ("10,272", "2,038", "7,708", "16,348", "28,288", "308,160", "3,081,600", "30,816,000",
            "374,928,000", "4,225", "11,050", "1,216", "28.5 ms"):
    check(fig in out, f"the model prints {fig}")
for fig in ("10,272 bytes per channel update", "20,544 bytes", "0.31, 3.1 and 30.8 MB", "375 MB",
            "4.2 to 11 kB", "13 to 34 rungs", "28.5 ms", "33 bytes"):
    check(fig in text, f"the document quotes {fig}")

# Decision labels: numbered from D-presign-11 (D-presign-1 to -10 are docs/notes/presigned-safety.md's),
# each defined once in section 7.
defs = re.findall(r"^- \*\*(D-presign-\d+)\*\* `\[(DEVIATION|UNCLEAR|OPTIONS|CRITICAL)\]", text, re.M)
nums = [int(d.split("-")[-1]) for d, _ in defs]
check(nums and nums == list(range(11, 11 + len(nums))), "decisions D-presign-11 onwards, in order, once each")
used = {int(n) for n in re.findall(r"D-presign-(\d+)", text)}
check(used <= set(range(1, 11)) | set(nums), "every D-presign label cited is defined here or in presigned-safety.md")
check(not re.search(r"\btrust|\bstaking", text, re.I), "the document avoids the words the brief excludes")

if failures:
    print(f"{len(failures)} failure(s)")
    sys.exit(1)
print("all passed")
