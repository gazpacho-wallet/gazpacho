#!/usr/bin/env python3
"""Test for tools/grief/model.py, the griefing audit model.

    python3 -I tests/tools/test_grief.py

Runs the model's self-checks (PR #367's table 3.2 and 2.9 at its pinned commit reproduced to the
sat, and the properties the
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
            "F": "### 4.6 ", "G": "### 4.7 ", "H": "### 4.8 ", "I": "### 4.9 "}
tabs = model_tables(r.stdout)
check(sorted(tabs) == sorted(SECTIONS), f"the model prints tables {''.join(sorted(tabs))}")
for letter, heading in SECTIONS.items():
    rows = doc_rows(heading)
    check(rows is not None, f"the document has one heading {heading.strip()}")
    check(rows == tabs.get(letter), f"table {letter} under {heading.strip()} equals the model's")

# The headline figures quoted in section 0 and the decisions come from the model's tables (#367 at
# 08e3a6b4: the HTLC-timeout's anchor is host money), and the stale round-2 figures are gone.
text = "\n".join(doc)
for fig in ("3,123 / 7,640 / 38,960 / 194,800", "4,497 / 13,865 / 63,860 / 319,300",
            "458 / 2,075 / 8,300 / 41,500", "372 / 2,408 / 33,728 / 189,568",
            "2,665 / 5,565 / 30,660 / 153,300", "1,248 / 2,810 / 15,048 / 75,238",
            "4,884 / 7,784 / 30,660 / 153,300", "2,755 / 5,655 / 7,710 / 18,670",
            "24,455 / 32,335 / 76,750 / 302,430", "98,685", "417,985", "99,670", "85,210",
            "11,541", "517,360", "9,876", "08e3a6b4", "5953a9fa", "13,893", "7,236",
            "5,342 / 9,859 / 38,960 / 194,800", "4,868"):
    check(fig in text, f"the document quotes {fig}")
for stale in ("194,470", "317,980", "416,665", "199,670", "2,793 / 7,310", "42 / 2,078",
              "e1f2a68f"):
    check(stale not in text, f"the document no longer quotes the stale {stale}")
out = r.stdout
for fig in ("3,123", "7,640", "38,960", "194,800", "319,300", "2,408", "33,728", "189,568",
            "1,248", "2,810", "15,048", "75,238", "4,884", "7,784", "208", "417,985", "99,670",
            "85,210", "11,541", "302,430", "32,335", "517,360", "4,867,601", "13,893", "7,236",
            "5,342", "9,859", "4,868"):
    check(fig in out, f"the model prints {fig}")
# Round 4: the withdrawn forms are not recommended again (rev370a RM1 to RM3)
for gone in ("signs no further update for that channel", "N_s = 1 for public lobbies",
             "further incoming payments to that seat **wait**",
             # round 5 (rev370a RM4, RM5, RL4, RL5): no failure of a written-off seat's new
             # payments, no channel error for a late fulfil, no budget on external sends
             "not a new refusal class", "offers the seat **no new payment**",
             "answers with an `error`", "its own sends that fail at the payee"):
    check(gone not in text, f"the document no longer proposes: {gone}")
# Round 5: table 4.9 separates honest members from attackers, and an honest member costs the host 0
i_rows = tabs.get("I", [])[2:]
check(len(i_rows) == 4 and all(r.split("|")[3].strip() == "0" and r.split("|")[4].strip() == "0"
                               for r in i_rows),
      "table 4.9: an honest member, back before or after U, costs the host 0")
check("Honest" in tabs.get("I", [""])[0] and "Attacker" in tabs.get("I", [""])[0],
      "table 4.9 has separate honest and attacker columns")
check("12.1" in text and "trimmed_written_off" in text, "M12 names the member-side change to channel.md 12.1")
for word in ("trust", "staking"):
    check(word not in text.lower(), f"the document does not use the word {word}")

if failures:
    print(f"{len(failures)} failure(s)")
    sys.exit(1)
print("all checks passed")
