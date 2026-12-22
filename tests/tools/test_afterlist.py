#!/usr/bin/env python3
"""Test for tools/afterlist/check.py: deferring decisions name an AF row.

    python3 -I tests/tools/test_afterlist.py

On small throwaway registers and pull request bodies (no network: bodies
come from --body-file, or a stand-in gh), throwaway trees for --docs, then
the repository's own docs/AFTER-1.0.md with --register-only. Standard
library only.
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CHECK = os.path.join(ROOT, "tools", "afterlist", "check.py")
REAL = os.path.join(ROOT, "docs", "AFTER-1.0.md")
failures = []

HEAD = "| ID | What | Why not in 1.0 | Revisit when | Depends on | Detail | Source | Status |\n" \
       "|---|---|---|---|---|---|---|---|\n"


def row(n, status="studied", source="#999 2"):
    return f"| **AF-{n}** | a thing | a reason | a trigger | none | D-x-1 | {source} | {status} |\n"


GOOD = "# Register\n\n## Theme\n\n" + HEAD + row(1) + row(2, "designed") + row(3, "idea")


def check(cond, msg):
    if not cond:
        failures.append(msg)
        print("FAIL: " + msg)


def run(register_text, body=None, extra=(), changed=None):
    d = tempfile.mkdtemp()
    reg = os.path.join(d, "AFTER.md")
    with open(reg, "w", encoding="utf-8") as f:
        f.write(register_text)
    args = [sys.executable, "-I", CHECK, "--register", reg]
    if body is None:
        args.append("--register-only")
    else:
        bf = os.path.join(d, "body.md")
        with open(bf, "w", encoding="utf-8") as f:
            f.write(body)
        args += ["--body-file", bf]
        if changed is not None:
            cf = os.path.join(d, "changed.txt")
            with open(cf, "w", encoding="utf-8") as f:
                f.write("\n".join(changed) + "\n")
            args += ["--changed", cf]
    args += list(extra)
    r = subprocess.run(args, capture_output=True, text=True, timeout=60)
    return r.returncode, r.stdout + r.stderr


# Tags are built from pieces so this file is not itself a decision line.
O = "[" + "OPTIONS" + "]"
U = "[" + "UNCLEAR" + "]"
MO = "[" + "MILESTONE-ONLY" + "]"

# 1. The register alone.
code, out = run(GOOD)
check(code == 0, f"a good register passes ({out.strip()})")
check("3 AF rows" in out, "the rows are counted")
code, out = run(GOOD + row(2))
check(code == 1 and "AF-2 used twice" in out, "an AF ID used twice is a finding")
code, out = run("# R\n\n" + HEAD + row(1) + row(3))
check(code == 1 and "missing AF-2" in out, "a gap in the numbers is a finding")
code, out = run("# R\n\n" + HEAD + row(1, status="maybe"))
check(code == 1 and "status is not one of" in out, "an unknown status is a finding")
code, out = run("# R\n\n" + HEAD + row(1, source=" "))
check(code == 1 and "names no source" in out, "a row with no source is a finding")
code, out = run("# R\n\nno table here\n")
check(code == 1 and "no AF rows" in out, "an empty register is a finding")
code, out = run("# R\n\n" + HEAD + row(1, status="Designed (spec merged)"))
check(code == 0, "a status may carry a note after its word")
code, out = run("# R\n\n" + HEAD + row(1, status="retired (built in #400)"))
check(code == 0, "a retired row passes (the doc's rule keeps retired rows)")
code, out = run("# R\n\n" + HEAD + row(1, status="idealistic"))
check(code == 1 and "status is not one of" in out, "a status must be a whole word, not a prefix")
code, out = run("# R\n\n" + HEAD + row(1, source="\u2014"))
check(code == 1 and "names no source" in out, "a source of a dash only is no source")
code, out = run("# R\n\n| ID | What | Status |\n|---|---|---|\n| **AF-1** | a thing | idea |\n")
check(code == 1 and "no Source column" in out, "a table with no Source column is a finding")
code, out = run("# R\n\n" + HEAD + row(1) + "\n| ID | What |\n|---|---|\n| **AF-2** | b |\n")
check(code == 1 and "AF-2 has no status column" in out, "a later table without a Status column does not borrow the earlier one's")
code, out = run("# R\n\n" + HEAD + "| **AF-1** | a \\| b | r | t | none | D-x-1 | #9 | studied |\n")
check(code == 0, f"an escaped pipe stays inside its cell ({out.strip()})")
code, out = run("# R\n\n" + HEAD + row(1) + "| **AF-02** | a | r | t | none | D | #9 | idea |\n")
check(code == 1 and "AF-02" in out and "not canonical" in out, "a zero-padded AF ID in the register is a finding")
code, out = run("# R\n\n" + HEAD + row(1) + "| AF-0 | a | r | t | none | D | #9 | idea |\n")
check(code == 1 and "AF-0" in out and "not canonical" in out, "AF-0 in the register is a finding")

# 2. Deferring decision lines in a body.
cases = [
    # (body, expected exit, substring, message)
    (f"- D-77-1 {O} Thing — choice: after 1.0 (AF-2)\n", 0, "1 deferring", "a deferring line naming a held AF passes"),
    (f"- D-77-1 {O} Thing — choice: after 1.0\n", 1, "D-77-1 defers something but names no AF row",
     "after 1.0 without an AF is a finding"),
    (f"- D-77-2 {U} Thing — choice: deferred to signet data\n", 1, "D-77-2", "deferred without an AF is a finding"),
    (f"- D-77-3 {O} Thing — choice: build it later\n", 1, "D-77-3", "later without an AF is a finding"),
    (f"- D-77-4 {O} Thing — choice: post-1.0\n", 1, "D-77-4", "post-1.0 without an AF is a finding"),
    (f"- D-77-5 {O} Thing — choice: after the first milestone\n", 1, "D-77-5",
     "after the first milestone without an AF is a finding"),
    (f"- D-77-6 {O} Thing {MO} — choice: x\n", 0, "0 deferring",
     "a milestone-only marker is 1.0 work (MILESTONE-TEMPORARY), not a deferral"),
    (f"- D-77-22 {O} Thing — choice: after 1.0.0\n", 1, "D-77-22", "after 1.0.0 is a deferring phrase"),
    (f"- D-77-23 {O} Thing — choice: past the first milestone\n", 1, "D-77-23",
     "past the first milestone is a deferring phrase"),
    (f"- D-77-24 {O} Thing — choice: beyond the first milestone\n", 1, "D-77-24",
     "beyond the first milestone is a deferring phrase"),
    (f"- D-77-25 {O} Thing — choice: a deferral to signet\n", 1, "D-77-25", "deferral is a deferring word"),
    (f"- D-77-26 {O} Thing — choice: postponed\n", 1, "D-77-26", "postponed is a deferring word"),
    (f"- D-77-27 {O} Thing — choice: later (AF-01)\n", 1, "AF-01",
     "a zero-padded AF reference is named, not read as missing"),
    (f"- D-77-7 {O} Thing — choice: Not in 1.0\n", 1, "D-77-7", "not in 1.0 (any case) without an AF is a finding"),
    (f"- D-77-8 {O} Thing — choice: after 1.0 (AF-9)\n", 1, "AF-9, which the register does not hold",
     "an AF the register does not hold is a finding"),
    (f"- D-77-9 {O} Thing — choice: now, in 1.0 — revisit at the spec pass\n", 0, "0 deferring",
     "a decision that defers nothing is not checked"),
    (f"- D-77-10 {O} Thing — choice: after 1.0.1\n", 0, "0 deferring",
     "a version such as 1.0.1 is not the word 1.0"),
    (f"- D-77-11 {O} Thing — choice: a later block; no-AF: 'later' means the next block\n", 0,
     "says no-AF", "an explicit no-AF opt-out is listed as a note, not passed silently"),
    (f"- D-77-12 {O} Thing — choice: later no-AF:\n", 1, "D-77-12", "no-AF with no reason is not an opt-out"),
    (f"The text says after 1.0 but carries no decision tag\n", 0, "0 deferring",
     "an untagged line is not a decision"),
    (f"- {O} after 1.0, no ID\n", 0, "0 deferring", "a tagged line with no ID is decgate's business, not this check's"),
    (f"- See D-77-13 {O}, deferred\n", 0, "0 deferring",
     "a line that only cites an ID mid-sentence does not define it"),
    (f"```\n- D-77-14 {O} after 1.0\n```\n", 0, "0 deferring", "fenced code is skipped"),
    (f"<!-- D-77-15 {O} after 1.0 -->\n", 0, "0 deferring", "HTML comments are skipped"),
    (f"| D-77-16 | {O} later | x |\n", 1, "D-77-16", "a table row opening with the ID is a decision line"),
    (f"- D-77-17 {O} a — choice: later (AF-1, AF-3)\n", 0, "1 deferring", "several held AF IDs pass"),
    (f"- D-77-18 {O} a — choice: later (AF-1, AF-7)\n", 1, "AF-7", "one unknown AF among several is a finding"),
    (f"- D-77-19 {O} the collateral rule\n", 0, "0 deferring", "'collateral' is not 'later'"),
    (f"- D-77-20 {O} it defers to the owner (XAF-1)\n", 1, "D-77-20", "XAF-1 is not an AF reference"),
    # Wording the first version missed (review of #371, M2).
    (f"- D-77-30 {O} The delay — choice: not assumed until MP-21 passes\n", 1, "D-77-30",
     "'not assumed until' defers"),
    (f"- D-77-31 {O} Thing — choice: not in the first milestone\n", 1, "D-77-31",
     "'not in the first milestone' defers"),
    (f"- D-77-32 {O} Thing — choice: after 1.2.0\n", 1, "D-77-32", "a later minor version defers"),
    (f"- D-77-33 {O} Thing — choice: in the next version\n", 1, "D-77-33", "'next version' defers"),
    (f"- D-77-34 {O} Thing — choice: post-signet\n", 1, "D-77-34", "'post-signet' defers"),
    (f"- D-77-35 {O} Thing — choice: the first update after the release\n", 1, "D-77-35",
     "'the first update after' defers"),
    (f"- D-77-36 {O} Thing — choice: built only once the regtest passes; waits until the CI suite passes\n", 1,
     "D-77-36", "'until ... passes' defers"),
    (f"- D-77-37 {O} Thing — choice: not assumed until MP-21 passes (AF-2)\n", 0, "1 deferring",
     "the new wording passes with a held AF"),
    # "later" that defers nothing (review of #371, L1).
    (f"- D-77-40 {O} Thing — choice: later in 1.0, by the build order\n", 0, "0 deferring",
     "'later in 1.0' is not a deferral (D-after10-9)"),
    (f"- D-77-41 {O} Thing — choice: the later of the two dates\n", 0, "0 deferring", "'the later of' is not a deferral"),
    (f"- D-77-42 {O} Thing — choice: a later source; a later L\n", 0, "0 deferring",
     "'a later <thing>' is not a deferral"),
    (f"- D-77-43 {O} Thing — choice: every later share; no later block\n", 0, "0 deferring",
     "'every later' and 'no later' are not deferrals"),
    (f"- D-77-44 {O} Thing — choice: the 1.0.0 date is later\n", 1, "D-77-44",
     "a bare 'later' still defers"),
]
for body, want, sub, msg in cases:
    code, out = run(GOOD, body)
    check(code == want and sub in out, f"{msg} (exit {code}: {out.strip()})")

# The body's text is never echoed.
code, out = run(GOOD, f"- D-77-21 {O} SECRETWORD — later\n")
check("SECRETWORD" not in out, "the body's text is never printed")

# The same pull request changes the register (review of #371, M2).
DEF = f"- D-77-50 {O} Thing — choice: after 1.0 (AF-1)\n"
code, out = run(GOOD, DEF, changed=["docs/x.md"])
check(code == 1 and "does not change docs/AFTER-1.0.md" in out,
      f"a deferring body whose pull request leaves the register alone is a finding ({out.strip()})")
code, out = run(GOOD, DEF, changed=["docs/x.md", "docs/AFTER-1.0.md"])
check(code == 0, f"a deferring body whose pull request changes the register passes ({out.strip()})")
code, out = run(GOOD, DEF)
check(code == 0 and "not checked" in out, "without changed files the rule is a note, not a pass in silence")
code, out = run(GOOD, f"- D-77-51 {O} Thing — choice: now\n", changed=["docs/x.md"])
check(code == 0, "a body that defers nothing need not change the register")
code, out = run(GOOD, f"- D-77-52 {O} build it later; no-AF: the next block\n", changed=["docs/x.md"])
check(code == 0, "an opted-out line alone need not change the register")

# A pull request number: body and files from a stand-in gh.
sd = tempfile.mkdtemp()
stub = os.path.join(sd, "gh")
with open(stub, "w", encoding="utf-8") as f:
    f.write("#!" + sys.executable + " -I\n"
            "import json, sys\n"
            "a = sys.argv[1:]\n"
            "assert a[:2] == ['pr', 'view'] and '--repo' in a, a\n"
            "want = a[a.index('--json') + 1]\n"
            "body = '- D-77-60 [' + 'OPTIONS] x after 1.0 (AF-1)'\n"
            "files = [{'path': 'spec/x.md'}] if a[2] == '5' else [{'path': 'docs/AFTER-1.0.md'}]\n"
            "print(json.dumps({'body': body} if want == 'body' else {'files': files}))\n")
os.chmod(stub, 0o755)
d = tempfile.mkdtemp()
reg = os.path.join(d, "AFTER.md")
with open(reg, "w", encoding="utf-8") as f:
    f.write(GOOD)
env = dict(os.environ, GZ_GH=stub)
r = subprocess.run([sys.executable, "-I", CHECK, "5", "--register", reg], capture_output=True, text=True,
                   timeout=60, env=env)
check(r.returncode == 1 and "does not change docs/AFTER-1.0.md" in r.stdout,
      f"a pull request's files are read from gh ({r.stdout.strip()} {r.stderr.strip()})")
r = subprocess.run([sys.executable, "-I", CHECK, "6", "--register", reg], capture_output=True, text=True,
                   timeout=60, env=env)
check(r.returncode == 0, f"a pull request that changes the register passes ({r.stdout.strip()} {r.stderr.strip()})")
r = subprocess.run([sys.executable, "-I", CHECK, "6", "--register", reg, "--changed", reg],
                   capture_output=True, text=True, timeout=60, env=env)
check(r.returncode == 2, "--changed with a pull request number exits 2")

# --docs: the design notes and specs (review of #371, M2).
def docs_tree(files, baseline=None):
    root = tempfile.mkdtemp()
    for rel, text in files.items():
        p = os.path.join(root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w", encoding="utf-8") as f:
            f.write(text)
    bl = os.path.join(root, "baseline.txt")
    with open(bl, "w", encoding="utf-8") as f:
        f.write("# comment\n" + "".join(f"{a}\t{b}\n" for a, b in (baseline or [])))
    return root, bl


def run_docs(files, baseline=None, extra=()):
    root, bl = docs_tree(files, baseline)
    reg = os.path.join(root, "AFTER.md")
    with open(reg, "w", encoding="utf-8") as f:
        f.write(GOOD)
    r = subprocess.run([sys.executable, "-I", CHECK, "--docs", "--root", root, "--baseline", bl,
                        "--register", reg] + list(extra), capture_output=True, text=True, timeout=60)
    return r.returncode, r.stdout + r.stderr


NOTE = "docs/design-2026-12/NOTE.md"
code, out = run_docs({NOTE: f"- `D-note-1 {O} x — choice: after 1.0`\n"})
check(code == 1 and NOTE + ":1: D-note-1 defers something but names no AF row" in out,
      f"--docs finds a deferring row in a design note ({out.strip()})")
code, out = run_docs({"spec/sub/s.md": f"- **D-spec-2** `{U} x — not assumed until MP-21 passes`\n"})
check(code == 1 and "spec/sub/s.md:1: D-spec-2" in out, "--docs reads spec/ and its folders")
code, out = run_docs({NOTE: f"- `D-note-1 {O} x — choice: after 1.0 (AF-3)`\n"})
check(code == 0, "--docs passes a row naming a held AF")
code, out = run_docs({NOTE: f"- `D-note-1 {O} x — choice: after 1.0 (AF-9)`\n"})
check(code == 1 and "AF-9" in out, "--docs names an AF the register does not hold")
code, out = run_docs({NOTE: f"- `D-note-1 {O} x — choice: after 1.0`\n"}, [(NOTE, "D-note-1")])
check(code == 0, f"--docs passes a baselined row ({out.strip()})")
code, out = run_docs({NOTE: f"- `D-note-1 {O} x — choice: after 1.0`\n- `D-note-2 {O} later`\n"},
                     [(NOTE, "D-note-1")])
check(code == 1 and "D-note-2" in out and "D-note-1 defers" not in out, "the baseline covers only its own rows")
code, out = run_docs({NOTE: f"- `D-note-1 {O} x — choice: after 1.0 (AF-1)`\n"}, [(NOTE, "D-note-1")])
check(code == 0 and "no longer needed" in out, "a baseline entry no longer needed is a note")
code, out = run_docs({"docs/other/x.md": f"- `D-note-1 {O} after 1.0`\n"})
check(code == 0 and "0 deferring" in out, "--docs reads only docs/design-2026-12/ and spec/")
code, out = run_docs({NOTE: f"- `D-note-1 {O} after 1.0`\n- `D-note-3 {O} now`\n"}, extra=["--print-baseline"])
check(code == 0 and out.strip().splitlines()[0] == NOTE + "\tD-note-1" and "D-note-3" not in out,
      f"--print-baseline lists the rows that need an entry ({out.strip()})")
root, bl = docs_tree({NOTE: "x\n"})
with open(bl, "w", encoding="utf-8") as f:
    f.write("no tab here\n")
r = subprocess.run([sys.executable, "-I", CHECK, "--docs", "--root", root, "--baseline", bl],
                   capture_output=True, text=True, timeout=60)
check(r.returncode == 2, "a malformed baseline exits 2")
r = subprocess.run([sys.executable, "-I", CHECK, "--docs", "--register-only"], capture_output=True, text=True, timeout=60)
check(r.returncode == 2, "--docs with --register-only exits 2")

# Bad input.
r = subprocess.run([sys.executable, "-I", CHECK, "--register", "/nonexistent/x.md", "--register-only"],
                   capture_output=True, text=True, timeout=60)
check(r.returncode == 2, "an unreadable register exits 2")
r = subprocess.run([sys.executable, "-I", CHECK, "12a"], capture_output=True, text=True, timeout=60)
check(r.returncode == 2, "a bad pull request number exits 2")
r = subprocess.run([sys.executable, "-I", CHECK, "--register-only", "5"], capture_output=True, text=True, timeout=60)
check(r.returncode == 2, "--register-only with a number exits 2")

# 3. The repository's own register.
r = subprocess.run([sys.executable, "-I", CHECK, "--register", REAL, "--register-only"],
                   capture_output=True, text=True, timeout=60)
check(r.returncode == 0, "docs/AFTER-1.0.md passes its own check: " + r.stdout.strip())
n = 0
for word in r.stdout.split():
    if word.isdigit():
        n = int(word)
        break
check(n >= 40, f"docs/AFTER-1.0.md holds at least 40 AF rows (found {n})")

if failures:
    print(f"{len(failures)} failure(s)")
    sys.exit(1)
print("afterlist: all checks passed")
