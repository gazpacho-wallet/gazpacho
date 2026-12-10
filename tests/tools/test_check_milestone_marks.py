#!/usr/bin/env python3
"""Test for tools/check-milestone-marks.py: every way a marker can be right or wrong.

    python3 -I tests/tools/test_check_milestone_marks.py

Builds small throwaway trees (a spec, a design note and the register) and
checks the verdict and the findings for each. Standard library only.
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CHECK = os.path.join(os.path.dirname(os.path.dirname(HERE)), "tools", "check-milestone-marks.py")
M = "[MILESTONE-" + "ONLY]"
failures = []

DESIGN = """# Sales

## 4. Transactions

### 4.1 The step
"""

GOOD = (M + " MT-01, One member per leaf. Here: K = 1 in this table. Real 1.0: shared leaves (K > 1) "
        "with sales. Designed: `docs/full-scope/02-sales.md` 4.1.")
GOOD2 = (M + " MT-02, Payout to one wallet. Here: the destination. Real 1.0: derived addresses. "
         "Designed: not yet designed.")

REGISTER = """# First-milestone-only measures

| MT | Where marked | What |
|---|---|---|
{rows}
"""


def tree(files, rows):
    d = tempfile.mkdtemp()
    files = dict(files)
    files.setdefault("docs/full-scope/02-sales.md", DESIGN)
    files["docs/MILESTONE-TEMPORARY.md"] = REGISTER.format(rows="\n".join(rows))
    for rel, text in files.items():
        p = os.path.join(d, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w", encoding="utf-8") as fh:
            fh.write(text)
    return d


def run(name, files, rows, want_rc, want=(), not_want=()):
    d = tree(files, rows)
    r = subprocess.run([sys.executable, "-I", CHECK, "--root", d], capture_output=True, text=True)
    out = r.stdout + r.stderr
    ok = r.returncode == want_rc and all(w in out for w in want) and not any(w in out for w in not_want)
    if not ok:
        failures.append("%s: rc %d, output:\n%s" % (name, r.returncode, out))


ROW1 = "| MT-01 | `spec/terms.md` 4.1 | K = 1 |"
ROW2 = "| MT-02 | `docs/DESIGN.md` 13 | wallet |"

# 1. A marker on its own line and one in a table cell, both registered: clean.
run("good line and cell",
    {"spec/terms.md": "# Terms\n\n" + GOOD + "\n",
     "docs/DESIGN.md": "# Design\n\n| Item | Note |\n|---|---|\n| wallet | " + GOOD2 + " |\n"},
    [ROW1, ROW2], 0, want=("2 marker(s), 0 finding(s)",))

# 2. A mention in a code span and in a fenced block is not a marker.
run("mentions",
    {"spec/terms.md": "# Terms\n\nUse `" + M + "` to mark.\n\n```\n" + M + " MT-nn, x\n```\n\n" + GOOD + "\n"},
    [ROW1], 0, want=("1 marker(s), 0 finding(s)",))

# 3. A marker inside a sentence is refused.
run("mid-sentence",
    {"spec/terms.md": "# Terms\n\nThis rule " + GOOD + "\n"},
    [ROW1], 1, want=("spec/terms.md:3: a marker must begin a line or a table cell",))

# 4. No "Real 1.0:" part.
run("no replacement",
    {"spec/terms.md": "# Terms\n\n" + GOOD.replace("Real 1.0: shared leaves (K > 1) with sales. ", "") + "\n"},
    [ROW1], 1, want=("spec/terms.md:3: marker not in the form",))

# 5. An empty "Real 1.0:".
run("empty replacement",
    {"spec/terms.md": "# Terms\n\n" + GOOD.replace("shared leaves (K > 1) with sales", "") + "\n"},
    [ROW1], 1, want=("marker not in the form",))

# 6. "Designed:" naming no file and not saying "not yet designed".
run("designed nowhere",
    {"spec/terms.md": "# Terms\n\n" + GOOD.replace("`docs/full-scope/02-sales.md` 4.1", "later") + "\n"},
    [ROW1], 1, want=("MT-01 'Designed:' names no file",))

# 7. "Designed:" naming a missing file.
run("missing file",
    {"spec/terms.md": "# Terms\n\n" + GOOD.replace("02-sales.md", "99-none.md") + "\n"},
    [ROW1], 1, want=("docs/full-scope/99-none.md, which does not exist",))

# 8. "Designed:" naming a missing section.
run("missing section",
    {"spec/terms.md": "# Terms\n\n" + GOOD.replace("` 4.1.", "` 7.2.") + "\n"},
    [ROW1], 1, want=("section 7.2 of docs/full-scope/02-sales.md, which has no such heading",))

# 9. Two places, one number.
run("duplicate number",
    {"spec/terms.md": "# Terms\n\n" + GOOD + "\n",
     "spec/exit.md": "# Exit\n\n" + GOOD + "\n"},
    [ROW1], 1, want=("MT-01 already marks",))

# 10. A marker with no register row.
run("no row",
    {"spec/terms.md": "# Terms\n\n" + GOOD + "\n"},
    [], 1, want=("MT-01 has no row in docs/MILESTONE-TEMPORARY.md",))

# 11. A register row with no marker.
run("no marker",
    {"spec/terms.md": "# Terms\n\n" + GOOD + "\n"},
    [ROW1, ROW2], 1, want=("MT-02 has no marker",))

# 12. A register row that names another file.
run("row names another file",
    {"spec/terms.md": "# Terms\n\n" + GOOD + "\n"},
    ["| MT-01 | `spec/exit.md` 1.1 | K = 1 |"], 1, want=("MT-01's row does not name spec/terms.md",))

# 13. Two rows for one number.
run("two rows",
    {"spec/terms.md": "# Terms\n\n" + GOOD + "\n"},
    [ROW1, ROW1], 1, want=("MT-01 has two rows",))

# 14. No register at all.
d = tempfile.mkdtemp()
os.makedirs(os.path.join(d, "spec"))
with open(os.path.join(d, "spec", "terms.md"), "w") as fh:
    fh.write("# Terms\n")
r = subprocess.run([sys.executable, "-I", CHECK, "--root", d], capture_output=True, text=True)
if r.returncode != 1 or "docs/MILESTONE-TEMPORARY.md: missing" not in r.stdout:
    failures.append("no register: rc %d, output:\n%s" % (r.returncode, r.stdout))

# 15. The repository itself is clean.
r = subprocess.run([sys.executable, "-I", CHECK], capture_output=True, text=True)
if r.returncode != 0:
    failures.append("repository: rc %d, output:\n%s" % (r.returncode, r.stdout))

for f in failures:
    print("FAIL", f)
print("test_check_milestone_marks: %d failure(s)" % len(failures))
sys.exit(1 if failures else 0)
