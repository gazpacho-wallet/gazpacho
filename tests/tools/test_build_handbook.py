#!/usr/bin/env python3
"""Test for the trigger classifier of tools/build-handbook.py (review of #405, M1, L2).

    python3 -I tests/tools/test_build_handbook.py

CI's "handbook up to date" compares docs/handbook.html strictly when a change
touches the handbook's inputs (the chapters, the generator, its pinned renderer)
or the page itself, and when the change's files cannot be listed. Cases: inputs
only, the page only, the generator only, the renderer pin only, none, an empty
list, an unreadable list; the same through the command line; the committed
build date; and the workflow step's use of both. Nothing built, no network,
no Markdown renderer needed. Standard library only.
"""
import importlib.util
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "build-handbook.py")
spec = importlib.util.spec_from_file_location("hb", TOOL)
hb = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hb)
failures = []


def expect(what, cond, detail=""):
    print(("ok   " if cond else "FAIL ") + what + ("" if cond else ": " + detail))
    if not cond:
        failures.append(what)


def cli(*args):
    r = subprocess.run([sys.executable, "-I", TOOL] + list(args), capture_output=True, text=True)
    return r.returncode, r.stdout.strip(), r.stderr


def cli_list(content):
    with tempfile.NamedTemporaryFile("wb", suffix=".txt", delete=False) as f:
        f.write(content)
    try:
        return cli("--classify", f.name)
    finally:
        os.unlink(f.name)


CHAPTER = "docs/PLAN.md"
OTHER = ["core/tree/payout.c", "docs/notes/ci.md", "README.md"]
expect("a chapter is an input", CHAPTER in hb.inputs())
expect("the generator and its pin are inputs",
       {"tools/build-handbook.py", "tools/handbook-requirements.txt"} <= set(hb.inputs()))
expect("the page is a trigger but not an input", hb.OUTPUT in hb.triggers() and hb.OUTPUT not in hb.inputs())
expect("every input is a file in the tree",
       all(os.path.isfile(os.path.join(ROOT, f)) for f in hb.triggers()),
       ", ".join(f for f in hb.triggers() if not os.path.isfile(os.path.join(ROOT, f))))

# 1. The classifier.
cases = [
    ("inputs only", [CHAPTER, "spec/safety-rule.md"], True),
    ("the page only (a hand edit)", ["docs/handbook.html"], True),
    ("the generator only", ["tools/build-handbook.py"], True),
    ("the renderer pin only", ["tools/handbook-requirements.txt"], True),
    ("inputs among other files", OTHER + [CHAPTER], True),
    ("none", OTHER, False),
    ("an empty list", [], True),
    ("blank lines only", ["", ""], True),
    ("an unreadable list", None, True),
]
for what, changed, want in cases:
    strict, why = hb.classify(changed)
    expect("classify: %s is %s" % (what, "strict" if want else "lenient"), strict is want, why)
strict, why = hb.classify(["docs/handbook.html", "README.md"])
expect("classify: the reason names the touched file", "docs/handbook.html" in why and "README.md" not in why, why)
expect("classify: a path is matched whole, not as a prefix or suffix",
       hb.classify(["docs/PLAN.md.orig", "x/docs/PLAN.md", "docs/handbook.html.bak"])[0] is False)

# 2. The command line (as the workflow runs it).
rc, out, err = cli_list(b"docs/handbook.html\n")
expect("cli: the page only is strict", rc == 0 and out.startswith("strict: "), out + err)
rc, out, err = cli_list(("\n".join([CHAPTER]) + "\n").encode())
expect("cli: inputs only is strict", rc == 0 and out.startswith("strict: "), out + err)
rc, out, err = cli_list(b"tools/build-handbook.py\n")
expect("cli: the generator only is strict", rc == 0 and out.startswith("strict: "), out + err)
rc, out, err = cli_list(("\n".join(OTHER) + "\n").encode())
expect("cli: none is lenient", rc == 0 and out.startswith("lenient: "), out + err)
rc, out, err = cli_list(b"")
expect("cli: an empty list is strict", rc == 0 and out.startswith("strict: "), out + err)
rc, out, err = cli_list(b"\xff\xfe not text\n")
expect("cli: an undecodable list is strict", rc == 0 and out.startswith("strict: "), out + err)
missing = os.path.join(tempfile.gettempdir(), "hb-no-such-list-%d.txt" % os.getpid())
rc, out, err = cli("--classify", missing)
expect("cli: a missing list (the diff failed) is strict", rc == 0 and out.startswith("strict: "), out + err)
rc, out, err = cli("--classify")
expect("cli: --classify without a file is a usage error, not lenient", rc != 0 and not out.startswith("lenient"), out + err)
rc, out, err = cli("--bogus")
expect("cli: an unknown option is a usage error", rc != 0 and "usage" in err, out + err)
rc, out, err = cli("--inputs")
expect("cli: --inputs runs without the renderer and lists the inputs", rc == 0 and out.split("\n") == hb.inputs(), err)

# 3. The committed build date (--as-committed rebuilds with it, so the page compares byte for byte).
saved = hb.OUT
with tempfile.TemporaryDirectory() as d:
    hb.OUT = os.path.join(d, "handbook.html")
    open(hb.OUT, "w").write('<script>\n{\n "built": "2026-12-01",\n}\n')
    expect("date: the committed page's date is used", hb.committed_date() == "2026-12-01")
    open(hb.OUT, "w").write(' "built": "2026-13-45",\n')
    expect("date: an invalid date falls back to today", hb.committed_date() == hb.datetime.date.today().isoformat())
    os.unlink(hb.OUT)
    expect("date: no page falls back to today", hb.committed_date() == hb.datetime.date.today().isoformat())
hb.OUT = saved

# 4. The workflow step: both copies of the classifier, a byte-for-byte comparison.
wf = open(os.path.join(ROOT, ".github", "workflows", "ci.yml")).read()
job = re.search(r"^  handbook:\n((?:(?!^  \S).*\n)*)", wf, re.M)
expect("ci.yml: the job handbook exists", job is not None)
if job:
    j = job.group(1)
    expect("ci.yml: the job keeps its name", "    name: handbook up to date\n" in j)
    expect("ci.yml: the head's classifier is run", "tools/build-handbook.py --classify" in j)
    expect("ci.yml: the base's classifier is run too", re.search(r'git show "\$base:tools/build-handbook\.py"', j) is not None)
    expect("ci.yml: the page is rebuilt with its committed date", "tools/build-handbook.py --as-committed" in j)
    expect("ci.yml: no line of the page is ignored in the comparison", "git diff --quiet -I" not in j and " -I '^" not in j)
    expect("ci.yml: the failure message gives the command",
           "python -m pip install --require-hashes -r tools/handbook-requirements.txt && python tools/build-handbook.py" in j)
    expect("ci.yml: the classifier test runs in the job", "python3 -I tests/tools/test_build_handbook.py" in j)

print("%d failure(s)" % len(failures) if failures else "all ok")
sys.exit(1 if failures else 0)
