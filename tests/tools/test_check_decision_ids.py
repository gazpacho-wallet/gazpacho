#!/usr/bin/env python3
"""Test for tools/check-decision-ids.py: which lines need an ID, and when it fails.

    python3 -I tests/tools/test_check_decision_ids.py

Runs the check on pull request bodies, before and after its enforcement
date, through both inputs (a file and the PR_BODY variable), and checks the
exit code and the lines it names. Standard library only.
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CHECK = os.path.join(os.path.dirname(os.path.dirname(HERE)), "tools", "check-decision-ids.py")
BEFORE, AFTER = "2026-12-16", "2026-12-17"
failures = []


def run(body, today, via_env=False):
    if via_env:
        env = dict(os.environ, PR_BODY=body)
        r = subprocess.run([sys.executable, "-I", CHECK, "--today", today], capture_output=True, text=True, env=env)
    else:
        with tempfile.NamedTemporaryFile("w", suffix=".md", delete=False) as f:
            f.write(body)
        try:
            r = subprocess.run([sys.executable, "-I", CHECK, f.name, "--today", today], capture_output=True, text=True)
        finally:
            os.unlink(f.name)
    return r.returncode, r.stdout


def expect(name, cond, out=""):
    if not cond:
        failures.append(f"{name}\n{out}")


GOOD = """## Decisions made where the specification was silent

- D-219-1 [OPTIONS] Fee ladder rungs — designer silent — options: 3 or 5 — choice: 5 — revisit on mainnet
- `D-payfix-2 [CRITICAL] restore guard — spec 4.2 — options: sign or refuse — refuse — revisit never`
- [DEVIATION] HTLC shape (D-145-3) — BOLT 3 — options: one or many — one — revisit with upstream
"""

BAD = """## What changed

Plain text with no tag.

## Decisions

- [UNCLEAR] which height counts — designer silent — choice: the tip
- D-12 [DEVIATION] a short form that is not an ID
- XD-219-1 [OPTIONS] an ID glued to a word does not count
"""

IGNORED = """<!--
Write each decision as: D-<pr>-<n> [DEVIATION] title
[CRITICAL] guidance inside a comment
-->
<!-- [OPTIONS] one-line comment --> text after a comment
```
[UNCLEAR] inside a fenced block
```
"""

# every tagged line carries an ID: passes on both dates, through both inputs
for via in (False, True):
    rc, out = run(GOOD, AFTER, via)
    expect(f"good body passes after the date (env={via})", rc == 0 and "3 decision lines, 0 without an ID" in out, out)

# lines without a proper ID: warned before the date, failed from it, each line named
rc, out = run(BAD, BEFORE)
expect("bad body only warns before the date", rc == 0 and out.count("::warning::") == 3 and "::error::" not in out, out)
expect("the warning says when it starts failing", "warning only until 2026-12-17" in out, out)
for via in (False, True):
    rc, out = run(BAD, AFTER, via)
    expect(f"bad body fails from the date (env={via})", rc == 1 and out.count("::error::") == 3, out)
for line in ("line 7:", "line 8:", "line 9:"):
    expect(f"the failing {line} is named", line in out, out)
expect("a line without a tag is not a decision line", "Plain text" not in out, out)

# comments and fenced blocks are not decision lines; text after a comment is
rc, out = run(IGNORED, AFTER)
expect("comments and fences are skipped", rc == 0 and "0 decision lines" in out, out)
rc, out = run(IGNORED.replace("text after a comment", "[OPTIONS] after a comment"), AFTER)
expect("a tag after a closed comment counts", rc == 1 and "line 5:" in out, out)

# an empty body (no PR_BODY) has nothing to check
rc, out = run("", AFTER, True)
expect("empty body passes", rc == 0 and "0 decision lines" in out, out)

if failures:
    print("FAIL:\n" + "\n".join(failures))
    sys.exit(1)
print("check-decision-ids: all cases pass")
