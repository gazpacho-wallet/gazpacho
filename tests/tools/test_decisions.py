#!/usr/bin/env python3
"""Test for tools/decisions/ (decgate, regdoc, dectrack) on made-up fixtures.

    python3 -I tests/tools/test_decisions.py

The real register is private and never committed; the fixtures in
tests/tools/data/decisions/ are small invented files. GitHub is never
called: a stand-in gh (GZ_GH) prints a fixture body and records its
arguments, so the test also proves the only call is a read. Standard
library only.
"""
import hashlib
import json
import os
import shutil
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOLS = os.path.join(ROOT, "tools", "decisions")
DATA = os.path.join(HERE, "data", "decisions")
REGISTER = os.path.join(DATA, "register.md")
BODY = os.path.join(DATA, "body.md")
SECRET = "ghp_ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
failures = []
checks = 0


def expect(name, cond, out=""):
    global checks
    checks += 1
    if not cond:
        failures.append(f"{name}\n{out}")


def run(tool, *args, env=None, cwd=None):
    r = subprocess.run([sys.executable, "-I", os.path.join(TOOLS, tool + ".py"), *args],
                       capture_output=True, text=True, env=env, cwd=cwd, timeout=60)
    return r.returncode, r.stdout, r.stderr


def sha(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def cells(row):
    sys.path.insert(0, TOOLS)
    import declib
    return declib.split_row(row)


def fake_gh(tmp, body, status=0):
    """A stand-in gh printing `body` as gh's JSON and logging its arguments."""
    log = os.path.join(tmp, "gh-args.json")
    path = os.path.join(tmp, "gh")
    with open(os.path.join(tmp, "body.json"), "w", encoding="utf-8") as f:
        json.dump({"body": body}, f)
    with open(path, "w", encoding="utf-8") as f:
        f.write(f"""#!{sys.executable} -I
import json, sys
with open({log!r}, "a") as f:
    f.write(json.dumps(sys.argv[1:]) + "\\n")
if {status}:
    sys.stderr.write("HTTP 404 token=gho_ABCDEFGHIJKLMNOPQRSTUVWXYZ0123\\n")
    sys.exit({status})
sys.stdout.write(open({os.path.join(tmp, "body.json")!r}).read())
""")
    os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)
    env = dict(os.environ, GZ_GH=path)
    return env, log


def calls(log):
    if not os.path.exists(log):
        return []
    with open(log) as f:
        return [json.loads(x) for x in f if x.strip()]


def test_decgate(tmp):
    with open(BODY, encoding="utf-8") as f:
        body = f.read()
    env, log = fake_gh(tmp, body)
    rc, out, err = run("decgate", "42", REGISTER, env=env)
    expect("decgate: missing labels exit 1", rc == 1, out + err)
    expect("decgate: only call is gh pr view N --repo R --json body",
           calls(log) == [["pr", "view", "42", "--repo", "gazpacho-wallet/gazpacho", "--json", "body"]], str(calls(log)))
    lines = out.splitlines()
    labels = [x.split()[0] for x in lines if x.startswith("D-")]
    expect("decgate: labels in order, first ID per line, comments and fences skipped",
           labels == ["D-alpha-1", "D-gamma-2", "D-delta-1", "D-delta-2"], out)
    expect("decgate: registered label", any(x.startswith("D-alpha-1 ") and x.endswith("in register") for x in lines), out)
    expect("decgate: a range in the register holds its numbers",
           any(x.startswith("D-gamma-2 ") and x.endswith("in register") for x in lines), out)
    expect("decgate: missing labels named",
           sum(1 for x in lines if x.endswith("MISSING")) == 2
           and any(x.startswith("D-delta-1 ") and x.endswith("MISSING") for x in lines), out)
    expect("decgate: a cited ID is not a label", "D-alpha-2" not in "".join(labels), out)
    expect("decgate: tags of a later line join its label",
           any(x.startswith("D-delta-2  [DEVIATION] [UNCLEAR]") for x in lines), out)
    expect("decgate: unlabelled tagged line warned", "warning: line 11:" in out, out)
    expect("decgate: an ID glued to a word is no ID", "warning: line 21:" in out and "glued" not in "".join(labels), out)
    expect("decgate: a comment over several lines is skipped", "D-comment-1" not in out, out)
    expect("decgate: summary", "4 decision labels, 2 tagged lines without an ID, 2 not in the register" in out, out)
    expect("decgate: never prints the body's text or a secret",
           SECRET not in out + err and "Pick a colour" not in out and "ghp_" not in out + err, out)

    rc, out, err = run("decgate", "42", REGISTER, "--body-file", BODY)
    expect("decgate: --body-file gives the same verdict", rc == 1 and "2 not in the register" in out, out + err)
    rc, out, err = run("decgate", "42", "--body-file", BODY)
    expect("decgate: no register lists labels and exits 0", rc == 0 and "MISSING" not in out and "D-delta-1" in out, out + err)

    full = os.path.join(tmp, "full.md")
    with open(REGISTER, encoding="utf-8") as f:
        text = f.read()
    with open(full, "w", encoding="utf-8") as f:
        f.write(text + "| 9 | x | D-delta-1 and D-delta-2 | y |\n")
    rc, out, err = run("decgate", "42", full, "--body-file", BODY)
    expect("decgate: all registered exits 0", rc == 0 and "0 not in the register" in out, out + err)

    os.unlink(log)
    for bad in ("4a", "-1", "0", "42;rm", ""):
        rc, out, err = run("decgate", bad, REGISTER, env=env)
        expect(f"decgate: bad number {bad!r} refused", rc == 2, out + err)
    expect("decgate: gh never called for a bad number", calls(log) == [], str(calls(log)))
    rc, out, err = run("decgate", "42", os.path.join(tmp, "nope.md"), env=env)
    expect("decgate: unreadable register exits 2", rc == 2, out + err)
    env2, _ = fake_gh(tmp, body, status=1)
    rc, out, err = run("decgate", "42", REGISTER, env=env2)
    expect("decgate: gh failure exits 2 with the error redacted",
           rc == 2 and "gh pr view failed" in err and "gho_" not in err and "[REDACTED]" in err, err)


def test_regdoc(tmp):
    reg = os.path.join(tmp, "reg.md")
    shutil.copy(REGISTER, reg)
    before = sha(reg)
    rc, out, err = run("regdoc", "42", reg, "--body-file", BODY, "--today", "2026-12-19", cwd=tmp)
    rows = [x for x in out.splitlines() if x.startswith("|")]
    expect("regdoc: dry run exits 0", rc == 0, out + err)
    expect("regdoc: dry run leaves the register alone", sha(reg) == before)
    expect("regdoc: one row per missing label", len(rows) == 2, out)
    expect("regdoc: says nothing was written", "not written" in out, out)
    if len(rows) == 2:
        a, b = cells(rows[0]), cells(rows[1])
        expect("regdoc: the register's column count", len(a) == 9 and len(b) == 9, out)
        expect("regdoc: next row numbers", a[0] == "7" and b[0] == "8", out)
        expect("regdoc: label column, list marker and backticks dropped",
               a[1].startswith("D-delta-1 [CRITICAL] New and missing") and b[1] == "D-delta-2 [DEVIATION] Also missing.", out)
        expect("regdoc: pipe escaped", "\\| with a pipe" in rows[0], out)
        expect("regdoc: secret redacted", SECRET not in out and "[REDACTED]" in a[1], out)
        expect("regdoc: pull request column", a[5] == "PR #42", out)
        expect("regdoc: date column", a[8] == "2026-12-19", out)
        expect("regdoc: other cells", a[2] == "see text" and a[7] == "see text", out)

    rc, out, err = run("regdoc", "42", reg, "--write", "--body-file", BODY, "--today", "2026-12-19", cwd=tmp)
    expect("regdoc: --write exits 0", rc == 0 and "appended 2 rows" in out, out + err)
    with open(reg, encoding="utf-8") as f:
        text = f.read()
    with open(REGISTER, encoding="utf-8") as f:
        orig = f.read()
    expect("regdoc: --write appends at the end, nothing else changed",
           text.startswith(orig) and text[len(orig):] == "".join(r + "\n" for r in rows), text[len(orig):])
    rc, out, err = run("decgate", "42", reg, "--body-file", BODY)
    expect("regdoc: after --write decgate passes", rc == 0, out + err)
    after = sha(reg)
    rc, out, err = run("regdoc", "42", reg, "--write", "--body-file", BODY, cwd=tmp)
    expect("regdoc: second --write adds nothing", rc == 0 and sha(reg) == after and "already in the register" in out, out + err)
    expect("regdoc: no temporary file left", not [n for n in os.listdir(tmp) if n.startswith(".regdoc-")])

    # A register with no final newline, and only the recent row format (all four labels missing).
    recent = os.path.join(tmp, "recent.md")
    with open(recent, "w", encoding="utf-8") as f:
        f.write("| 30 | see text | D-x-1 [OPTIONS] t | As the PR states | PR #9 (x) | no | no | ok | 2026-12-18 |\n"
                "| 31 | see text | D-x-2 [OPTIONS] t | As the PR states | PR #9 (x) | no | no | ok | 2026-12-18 |")
    rc, out, err = run("regdoc", "42", recent, "--write", "--body-file", BODY, "--today", "2026-12-19", cwd=tmp)
    with open(recent, encoding="utf-8") as f:
        lines = f.read().splitlines()
    new = cells(lines[2]) if len(lines) > 2 else []
    expect("regdoc: copies the rows' own layout",
           rc == 0 and len(lines) == 6 and new[0] == "32" and new[1] == "see text"
           and new[2].startswith("D-alpha-1") and cells(lines[5])[2].startswith("D-delta-2")
           and new[4] == "PR #42" and new[8] == "2026-12-19", "\n".join(lines) + err)
    expect("regdoc: last row not glued to the new one", lines[1].endswith("2026-12-18 |"), "\n".join(lines))

    # Only a header: its names place the cells.
    hdr = os.path.join(tmp, "hdr.md")
    with open(hdr, "w", encoding="utf-8") as f:
        f.write("| # | Decision | Written in | Date |\n|---|---|---|---|\n")
    rc, out, err = run("regdoc", "42", hdr, "--body-file", BODY, "--today", "2026-12-19", cwd=tmp)
    row = cells([x for x in out.splitlines() if x.startswith("|")][0]) if rc == 0 else []
    expect("regdoc: header-only register",
           row[:1] == ["1"] and row[1].startswith("D-alpha-1") and row[2:] == ["PR #42", "2026-12-19"], out + err)

    # Refuses to write inside a git work tree; no change made.
    repo = os.path.join(tmp, "repo")
    os.makedirs(os.path.join(repo, ".git"))
    os.makedirs(os.path.join(repo, "sub"))
    inreg = os.path.join(repo, "sub", "reg.md")
    shutil.copy(REGISTER, inreg)
    h = sha(inreg)
    rc, out, err = run("regdoc", "42", inreg, "--write", "--body-file", BODY, cwd=tmp)
    expect("regdoc: refuses to write in a git work tree", rc == 2 and "git work tree" in err and sha(inreg) == h, out + err)
    rc, out, err = run("regdoc", "42", inreg, "--body-file", BODY, cwd=tmp)
    expect("regdoc: dry run in a git work tree still prints", rc == 0 and out.count("\n|") + out.startswith("|") == 2, out + err)

    for args in (["42"], ["x", reg], ["42", reg, "--today"], ["42", reg, "--today", "19-12-2026"]):
        rc, out, err = run("regdoc", *args, "--body-file", BODY, cwd=tmp)
        expect(f"regdoc: bad arguments {args[1:]} refused", rc == 2, out + err)

    with open(BODY, encoding="utf-8") as f:
        body = f.read()
    env, log = fake_gh(tmp, body)
    rc, out, err = run("regdoc", "42", reg, env=env, cwd=tmp)
    expect("regdoc: reads the body only with gh pr view",
           rc == 0 and calls(log) == [["pr", "view", "42", "--repo", "gazpacho-wallet/gazpacho", "--json", "body"]], str(calls(log)))


def test_dectrack(tmp):
    rc, out, err = run("dectrack", REGISTER)
    expect("dectrack: exits 0 without --strict", rc == 0, out + err)
    for want in ("rows: 8", "[DEVIATION] 1", "[UNCLEAR] 2", "[OPTIONS] 3", "[CRITICAL] 1", "no tag 2",
                 "decision IDs: 8 in 3 prefixes", "D-beta  3", "D-gamma  3", "D-alpha  2",
                 "malformed: 2 rows without 9 columns, 1 row numbers used twice or more",
                 "line 9: 4 columns", "line 10: 3 columns", "row 3: lines 7, 8"):
        expect(f"dectrack: {want!r}", want in out, out)
    expect("dectrack: an escaped pipe is not a column", "line 8:" not in out.split("malformed")[1].split("row 3")[0], out)
    expect("dectrack: no row text printed", "Pick a colour" not in out and "Which side" not in out, out)
    rc, out, err = run("dectrack", REGISTER, "--strict")
    expect("dectrack: --strict fails on findings", rc == 1, out + err)
    clean = os.path.join(tmp, "clean.md")
    with open(clean, "w", encoding="utf-8") as f:
        f.write("| # | Decision |\n|---|---|\n| 1 | D-a-1 [OPTIONS] x |\n| 2 | D-a-2 [UNCLEAR] y |\n")
    rc, out, err = run("dectrack", clean, "--strict")
    expect("dectrack: --strict passes a clean register",
           rc == 0 and "malformed: 0 rows without 2 columns, 0 row numbers" in out, out + err)
    hdr = os.path.join(tmp, "hdr.md")
    with open(hdr, "w", encoding="utf-8") as f:
        f.write("| # | Decision | Notes |\n|---|---|---|\n" + "".join(f"| {n} | D-a-{n} | x | y |\n" for n in (1, 2, 3))
                + "| 4 | D-a-4 | x |\n")
    rc, out, err = run("dectrack", hdr)
    expect("dectrack: the header's column count wins over the commonest",
           "malformed: 3 rows without 3 columns" in out and "line 3: 4 columns" in out, out + err)
    rc, out, err = run("dectrack", os.path.join(tmp, "nope.md"))
    expect("dectrack: unreadable register exits 2", rc == 2, out + err)
    rc, out, err = run("dectrack")
    expect("dectrack: usage exits 2", rc == 2, out + err)


def write(path, text, newline="\n"):
    with open(path, "w", encoding="utf-8", newline=newline) as f:
        f.write(text)
    return path


def labels_of(out):
    return [x.split()[0] for x in out.splitlines() if x.startswith("D-")]


def test_hyphen_slugs(tmp):
    body = write(os.path.join(tmp, "body.md"),
                 "- D-api-check-flake-1 `[OPTIONS]` How positions are drawn.\n"
                 "- D-get-unstuck-3 [UNCLEAR] Paying a helper (section 9.1, D-claimsafe-1).\n"
                 "- D-claim-safety-10 `[OPTIONS]` A claim window (D-claimsafe-5).\n"
                 "- D-221-5 [DEVIATION] A numeric source.\n"
                 "- D-s1a1b-10 [UNCLEAR] Letters and digits.\n"
                 "- D-refusal-reconnect-2 [CRITICAL] Not in the register.\n"
                 "- [OPTIONS] XD-glued-thing-1 is glued to a word.\n")
    reg = write(os.path.join(tmp, "reg.md"),
                "| # | Decision |\n|---|---|\n"
                "| 1 | D-api-check-flake-1 [OPTIONS] x |\n"
                "| 2 | D-get-unstuck-1..5 (#290) |\n"
                "| 3 | D-claimsafe-1 D-claimsafe-5 D-claim-safety-10 |\n"
                "| 4 | D-221-5 and D-s1a1b-10 |\n")
    rc, out, err = run("decgate", "42", reg, "--body-file", body)
    expect("hyphen: labels with hyphenated sources, citations not labels",
           labels_of(out) == ["D-api-check-flake-1", "D-get-unstuck-3", "D-claim-safety-10",
                              "D-221-5", "D-s1a1b-10", "D-refusal-reconnect-2"], out)
    expect("hyphen: a hyphenated range in the register holds its numbers",
           any(x.startswith("D-get-unstuck-3 ") and x.endswith("in register") for x in out.splitlines()), out)
    expect("hyphen: missing hyphenated label fails the gate",
           rc == 1 and any(x.startswith("D-refusal-reconnect-2 ") and x.endswith("MISSING") for x in out.splitlines())
           and "6 decision labels, 1 tagged lines without an ID, 1 not in the register" in out, out + err)
    rc, out, err = run("dectrack", reg)
    for want in ("D-get-unstuck  5", "D-api-check-flake  1", "D-claim-safety  1", "D-claimsafe  2", "D-221  1"):
        expect(f"hyphen: dectrack prefix {want!r}", want in out, out)


def test_citation_first(tmp):
    body = write(os.path.join(tmp, "body.md"),
                 "- **Step 3:** the hook is gone (D-cit-2 [CRITICAL]); see also (D-cit-1).\n"
                 "- Later prose mentions D-cit-1 [UNCLEAR] in passing.\n"
                 "- Note: see D-cit-9 [OPTIONS] mid-sentence, defined nowhere.\n"
                 "\n"
                 "- `[DEVIATION] D-cit-1 The first decision.`\n"
                 "- `[CRITICAL] D-cit-2 The second decision | with a pipe.`\n"
                 "| D-cit-3 | [OPTIONS] A table row |\n"
                 "- **RESOLVED (piece 5)**: `[UNCLEAR] D-cit-4 Defined after a lead-in.`\n")
    reg = write(os.path.join(tmp, "reg.md"),
                "| 5 | see text | D-old-1 [OPTIONS] t | As the PR states | PR #9 (x) | no | no | ok | 2026-12-18 |\n")
    rc, out, err = run("decgate", "42", reg, "--body-file", body)
    lines = out.splitlines()
    expect("citation: labels in the order of their defining lines",
           labels_of(out) == ["D-cit-9", "D-cit-1", "D-cit-2", "D-cit-3", "D-cit-4"], out)
    expect("citation: the defining line, not the earlier citation",
           any(x.startswith("D-cit-2  [CRITICAL]  (line 6)") for x in lines)
           and any(x.startswith("D-cit-1  [DEVIATION] [UNCLEAR]  (line 5)") for x in lines), out)
    expect("citation: a label only cited is still checked",
           rc == 1 and any(x.startswith("D-cit-9 ") and "cited only" in x and x.endswith("MISSING") for x in lines), out)
    rc, out, err = run("regdoc", "42", reg, "--body-file", body, "--today", "2026-12-19", cwd=tmp)
    rows = [cells(x) for x in out.splitlines() if x.startswith("|")]
    texts = [r[2] for r in rows if len(r) > 2]
    expect("citation: regdoc row text is the defining line",
           rc == 0 and len(texts) == 4
           and texts[0] == "[DEVIATION] D-cit-1 The first decision."
           and texts[1] == "[CRITICAL] D-cit-2 The second decision \\| with a pipe."
           and "D-cit-3" in texts[2] and "A table row" in texts[2]
           and "D-cit-4 Defined after a lead-in." in texts[3]
           and "Step 3" not in out and "in passing" not in out, out + err)
    expect("citation: no row for a label only cited; named on stderr",
           "D-cit-9" not in out and "D-cit-9 (line 3) is only cited" in err, out + err)


def test_crlf(tmp):
    sys.path.insert(0, TOOLS)
    for name, text in (("crlf.md", "# Register\r\n\r\n| # | Decision |\r\n|---|---|\r\n| 1 | D-alpha-1 [OPTIONS] x |\r\n"),
                       ("crlf-open.md", "| # | Decision |\r\n|---|---|\r\n| 1 | D-alpha-1 [OPTIONS] x |"),
                       ("lf.md", "| # | Decision |\n|---|---|\n| 1 | D-alpha-1 [OPTIONS] x |\n")):
        reg = os.path.join(tmp, name)
        with open(reg, "wb") as f:
            f.write(text.encode())
        orig = text.encode()
        eol = b"\r\n" if b"\r\n" in orig else b"\n"
        rc, out, err = run("regdoc", "42", reg, "--write", "--body-file", BODY, "--today", "2026-12-19", cwd=tmp)
        with open(reg, "rb") as f:
            got = f.read()
        prefix = orig if orig.endswith(eol) else orig + eol
        tail = got[len(prefix):]
        expect(f"crlf: {name}: existing bytes kept, only lines appended",
               rc == 0 and got.startswith(prefix) and tail.count(eol) == 3, repr(got[-300:]) + err)
        expect(f"crlf: {name}: appended lines use the file's line ending",
               tail.endswith(eol) and tail.replace(eol, b"").count(b"\n") == 0
               and tail.replace(eol, b"").count(b"\r") == 0, repr(tail))
    # A register edited between the read and the write is not overwritten.
    import declib
    import regdoc
    reg = os.path.join(tmp, "raced.md")
    write(reg, "| # | Decision |\r\n|---|---|\r\n", newline="")
    r = declib.read_register(reg)
    write(reg, "| # | Decision |\r\n|---|---|\r\n| 1 | added meanwhile |\r\n", newline="")
    try:
        regdoc.append(reg, r, ["| 2 | x |"])
        refused = False
    except OSError:
        refused = True
    with open(reg, "rb") as f:
        expect("crlf: a register changed since the read is refused",
               refused and f.read().endswith(b"added meanwhile |\r\n"))


def test_split_rows(tmp):
    reg = write(os.path.join(tmp, "reg.md"),
                "| # | Decision |\n|---|---|\n| 1 | D-a-1 |\n| 2a | x |\n| 2b | y |\n| 2c | z |\n"
                "| 2d | w |\n| 3 | D-a-3 |\n| 2b | again |\n")
    rc, out, err = run("dectrack", reg, "--strict")
    expect("split: split rows reported", "split rows: 1 row numbers split" in out
           and "row 2 split into 2a, 2b, 2c, 2d (lines 4, 5, 6, 7)" in out, out)
    expect("split: a reused split number is a duplicate",
           rc == 1 and "row 2b: lines 5, 9" in out and "1 row numbers used twice" in out, out + err)
    clean = write(os.path.join(tmp, "clean.md"), "| # | Decision |\n|---|---|\n| 1 | x |\n| 2a | y |\n| 2b | z |\n")
    rc, out, err = run("dectrack", clean, "--strict")
    expect("split: split rows alone are not findings",
           rc == 0 and "row 2 split into 2a, 2b" in out and "0 row numbers used twice" in out, out + err)
    rc, out, err = run("regdoc", "42", clean, "--body-file", BODY, "--today", "2026-12-19", cwd=tmp)
    expect("split: regdoc numbers after the largest row, split rows included",
           rc == 0 and cells([x for x in out.splitlines() if x.startswith("|")][0])[0] == "3", out + err)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        for t in (test_decgate, test_regdoc, test_dectrack, test_hyphen_slugs,
                  test_citation_first, test_crlf, test_split_rows):
            sub = os.path.join(tmp, t.__name__)
            os.makedirs(sub)
            t(sub)
    if failures:
        for f in failures:
            print("FAIL: " + f)
        print(f"{len(failures)} of {checks} checks failed")
        return 1
    print(f"decision tools: {checks} checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
