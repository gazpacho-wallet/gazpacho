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

# 16-19. Rule 5, the code locks (MT-58; docs/notes/d2-open.md 10, revbsb L-4): while MT-58's marker is in
# docs/notes/d2-open.md, core/node/chanpart.c keeps both lock lines.
LOCK_MARK = (M + " MT-58, The payment stop stand-in kept. Here: two locks. Real 1.0: the factory's dates. "
             "Designed: `docs/notes/d2-open.md` 8.")
LOCK_NOTE = "# Open\n\n## 8. Terms\n\n" + LOCK_MARK + "\n"
ROW58 = "| MT-58 | `docs/notes/d2-open.md` 10 | stop |"
BOTH = ("    cfg->host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN;\n"
        "    cc->design2 = 0;     /* L1 */\n")
run("locks held",
    {"docs/notes/d2-open.md": LOCK_NOTE, "core/node/chanpart.c": BOTH},
    [ROW58], 0, want=("1 marker(s), 0 finding(s)",))
run("S-B removed under MT-58",
    {"docs/notes/d2-open.md": LOCK_NOTE,
     "core/node/chanpart.c": BOTH.replace("cc->design2 = 0;", "cc->design2 = derived;")},
    [ROW58], 1, want=("MT-58 locks core/node/chanpart.c, which no longer has 'cc->design2 = 0;'",))
run("S-C removed under MT-58",
    {"docs/notes/d2-open.md": LOCK_NOTE,
     "core/node/chanpart.c": BOTH.replace("GZ_CH_STANDIN_STOP_UNKNOWN", "stop_bound")},
    [ROW58], 1, want=("which no longer has 'cfg->host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN;'",))
run("only in a comment",
    {"docs/notes/d2-open.md": LOCK_NOTE,
     "core/node/chanpart.c": "    /* cc->design2 = 0; */\n    cfg->host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN;\n"},
    [ROW58], 1, want=("no longer has 'cc->design2 = 0;'",))
# rev286a L-3: only live code holds a lock; a marker moved away from its lock's file is a finding.
run("only under #if 0, beside a live switch",
    {"docs/notes/d2-open.md": LOCK_NOTE,
     "core/node/chanpart.c": ("#if 0\n    cc->design2 = 0;\n#endif\n    cc->design2 = 1;\n"
                              "    cfg->host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN;\n")},
    [ROW58], 1, want=("no longer has 'cc->design2 = 0;'",))
run("only in the #else of #if 1, nested",
    {"docs/notes/d2-open.md": LOCK_NOTE,
     "core/node/chanpart.c": ("#if 1\n    cc->design2 = 1;\n#else\n#ifdef X\n#endif\n    cc->design2 = 0;\n#endif\n"
                              "    cfg->host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN;\n")},
    [ROW58], 1, want=("no longer has 'cc->design2 = 0;'",))
run("inside a block comment's middle line",
    {"docs/notes/d2-open.md": LOCK_NOTE,
     "core/node/chanpart.c": ("    /* was:\ncc->design2 = 0;\n    */ cc->design2 = 1;\n"
                              "    cfg->host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN;\n")},
    [ROW58], 1, want=("no longer has 'cc->design2 = 0;'",))
run("live after an #if 0 block and under an #ifdef",
    {"docs/notes/d2-open.md": LOCK_NOTE,
     "core/node/chanpart.c": ("#if 0\n    x = \"/*\";\n#endif\n#ifdef GZ_TEST\n" + BOTH + "#endif\n")},
    [ROW58], 0, want=("1 marker(s), 0 finding(s)",))
run("marker moved to another file",
    {"docs/notes/other.md": "# Other\n\n" + LOCK_MARK + "\n", "core/node/chanpart.c": "    cc->design2 = 1;\n"},
    ["| MT-58 | `docs/notes/other.md` 10 | stop |"], 1,
    want=("MT-58 locks core/node/chanpart.c, but its marker is here, not in docs/notes/d2-open.md",))
run("lock file missing",
    {"docs/notes/d2-open.md": LOCK_NOTE},
    [ROW58], 1, want=("MT-58 locks core/node/chanpart.c, which is missing",))
# The same rule for MT-26 (audit of #382, M-3): while spec/close.md marks the Slice 1.5 form of the close, the
# close library keeps both refusals on a recorded balance and the node keeps the line that reads the record.
MARK26 = (M + " MT-26, The zero-balance gate's INTERIM parts. Here: the Slice 1.5 form. Real 1.0: the INTERIM "
          "branch retired. Designed: `spec/close.md` 0.")
CLOSE26 = "# Close\n\n## 0. Form\n\n" + MARK26 + "\n"
ROW26 = "| MT-26 | `spec/close.md` section 0 | the Slice 1.5 form |"
LIB26 = ("    if (m->recorded_balance != 0) return GZ_CLOSE_A_BALANCE_HELD;   /* RULE */\n"
         "    if (m->recorded_balance != 0) FAIL(GZ_CCL_BALANCE, GZ_CLOSE_R_SHAPE);\n")
NODE26 = ("    int why = gz_chp_close_held(c, b->scope, &held);\n"
          "    return held > state ? held : state;\n"
          "    m->recorded_balance = recorded_balance(c, b);   /* a constant b never meets a real balance */\n")
PART26 = "        if (!k->active && !k->have_snap) {   /* RULE */\n"
run("MT-26: the gate before balances held",
    {"spec/close.md": CLOSE26, "core/close/close.c": LIB26, "core/node/closeslot.c": NODE26,
     "core/node/chanpart.c": PART26},
    [ROW26], 0, want=("1 marker(s), 0 finding(s)",))
# review b of #424, L-1: the lock also holds the call that reads the channels and its fail-closed line
run("MT-26: the channels no longer read",
    {"spec/close.md": CLOSE26, "core/close/close.c": LIB26, "core/node/chanpart.c": PART26,
     "core/node/closeslot.c": NODE26.replace("gz_chp_close_held(c, b->scope, &held);", "0;")},
    [ROW26], 1, want=("which no longer has 'int why = gz_chp_close_held(c, b->scope, &held);'",))
run("MT-26: an unreadable channel no longer refuses",
    {"spec/close.md": CLOSE26, "core/close/close.c": LIB26, "core/node/closeslot.c": NODE26,
     "core/node/chanpart.c": PART26.replace("!k->active && !k->have_snap", "0")},
    [ROW26], 1, want=("MT-26 locks core/node/chanpart.c, which no longer has 'if (!k->active && !k->have_snap) {'",))
run("MT-26: the refusal at signing removed",
    {"spec/close.md": CLOSE26, "core/node/closeslot.c": NODE26, "core/node/chanpart.c": PART26,
     "core/close/close.c": LIB26.replace("if (m->recorded_balance != 0) FAIL(", "if (0) FAIL(")},
    [ROW26], 1, want=("MT-26 locks core/close/close.c, which no longer has 'if (m->recorded_balance != 0) FAIL(GZ_CCL_BALANCE",))
run("MT-26: the not-ready answer removed",
    {"spec/close.md": CLOSE26, "core/node/closeslot.c": NODE26, "core/node/chanpart.c": PART26,
     "core/close/close.c": LIB26.replace("    if (m->recorded_balance != 0) return GZ_CLOSE_A_BALANCE_HELD;   /* RULE */\n", "")},
    [ROW26], 1, want=("which no longer has 'if (m->recorded_balance != 0) return GZ_CLOSE_A_BALANCE_HELD;'",))
run("MT-26: the view no longer reads the recorded balance",
    {"spec/close.md": CLOSE26, "core/close/close.c": LIB26, "core/node/chanpart.c": PART26,
     "core/node/closeslot.c": NODE26.replace("recorded_balance(c, b);", "0;")},
    [ROW26], 1, want=("MT-26 locks core/node/closeslot.c, which no longer has 'm->recorded_balance = recorded_balance(c, b);'",))
run("MT-26: only one source of the record read",
    {"spec/close.md": CLOSE26, "core/close/close.c": LIB26, "core/node/chanpart.c": PART26,
     "core/node/closeslot.c": NODE26.replace("return held > state ? held : state;", "return state;")},
    [ROW26], 1, want=("which no longer has 'return held > state ? held : state;'",))
run("MT-26: marker and gate removed together",
    {"spec/close.md": "# Close\n\n## 0. Form\n", "core/close/close.c": "    /* reads b */\n",
     "core/node/closeslot.c": "    m->b = chan_b;\n"},
    [], 0, want=("0 marker(s), 0 finding(s)",))
run("marker and locks removed together",
    {"docs/notes/d2-open.md": "# Open\n\n## 8. Terms\n", "core/node/chanpart.c": "    cc->design2 = derived;\n"},
    [], 0, want=("0 marker(s), 0 finding(s)",))

# 15. The repository itself is clean.
r = subprocess.run([sys.executable, "-I", CHECK], capture_output=True, text=True)
if r.returncode != 0:
    failures.append("repository: rc %d, output:\n%s" % (r.returncode, r.stdout))

for f in failures:
    print("FAIL", f)
print("test_check_milestone_marks: %d failure(s)" % len(failures))
sys.exit(1 if failures else 0)
