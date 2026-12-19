#!/usr/bin/env python3
"""Tests for the job "which checks?" of .github/workflows/ci.yml
(tools/ci-changes.py) and for the wiring that reads it; docs/notes/ci.md,
"Tiers" (its paragraphs on draft pull requests and docs-only merge groups).

    python3 -I tests/tools/test_ci_changes.py

1. The pull request classes, unchanged: docs, targeted, full.
2. The merge group class: a group of plain documents skips the heavy tier;
   a mixed group, a script under docs/, a document a ctest reads, anything
   under .github/, tools/ or a tests/ folder, and an empty list run it.
3. The command itself, on throwaway git repositories, as the job runs it:
   a docs-only group gives heavy=false; a mixed group heavy=true; and every
   error (a base not in the checkout, a malformed base, a HEAD that is not
   the group's head, an empty diff, no git repository) gives heavy=true.
4. The documents a ctest reads are all in TEST_INPUTS: a scan of the CMake
   files and of the scripts in the tree for paths under docs/, spec/, specs/.
   It sees literal paths only: a test that walks docs/ or builds a path at
   run time is not found, and must be added to TEST_INPUTS by hand.
5. The workflows: every job of ci.yml skips on a draft; every pull_request
   workflow starts on ready_for_review; exactly the heavy jobs read
   heavy=false, need "which checks?", and still run when it failed.
Standard library only; nothing is built and GitHub is not called.
"""
import importlib.util
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "ci-changes.py")
WF = os.path.join(ROOT, ".github", "workflows")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("ci_changes", TOOL)
cc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cc)

# --- 1. pull requests (unchanged) -----------------------------------------------------

o = cc.classify_pr(["docs/notes/ci.md", "spec/exit.md", "README.md"])
check(o["mode"] == "docs" and o["interface"] == "false" and o["heavy"] == "true", "PR: documents only is docs")
o = cc.classify_pr(["core/exit/exit_engine.c", "docs/x.md"])
check(o["mode"] == "targeted" and o["tests"] == "^(exit)(_|$)" and o["interface"] == "false",
      "PR: an exit change is targeted at the exit family")
o = cc.classify_pr(["program/main.c"])
check(o["mode"] == "targeted" and o["interface"] == "true" and o["tsan"] == "true", "PR: program/ runs the browser and TSan")
for p in ("CMakeLists.txt", ".github/workflows/ci.yml", "tools/x.py", "core/tree/tree.c", "fuzz/corpus/a"):
    check(cc.classify_pr([p])["mode"] == "full", f"PR: {p} is full")
check(cc.classify_pr([])["mode"] == "full", "PR: an empty list is full")

# --- 2. merge groups ------------------------------------------------------------------

DOCS_ONLY = ["docs/notes/ci.md", "spec/exit.md", "README.md", "docs/handbook.html", "specs/x.md",
             "docs/design-2026-12/DESIGN-2-BUILD.md", "CONTRIBUTING.md"]
o = cc.classify_group(DOCS_ONLY)
check(o["heavy"] == "false" and o["mode"] == "full", "group: plain documents skip the heavy tier, mode stays full")
for p in ("core/exit/exit_engine.c",                 # code
          "spec/journal.md", "spec/watchtower.md", "spec/messages.md",   # read by ctests
          "docs/notes/s2b-measure/model.py", "docs/notes/s2b-measure/budget.c",  # scripts, code under docs/
          "docs/versions.js", "docs/notes/s2b-measure/final-variant.patch",
          ".github/pull_request_template.md", ".github/workflows/ci.yml",
          "tools/README.md", "tests/web/README.md", "ports/chain/tests/data/README.md",
          "core/superscalar/IMPORT.md", "ports/api/third_party/llhttp/IMPORT.md",
          "CMakeLists.txt", "signer/tests/vectors.txt", "tests/node/mutants.txt", "fuzz/corpus/x.md"):
    o = cc.classify_group(DOCS_ONLY + [p])
    check(o["heavy"] == "true" and o["mode"] == "full", f"group: documents plus {p} run everything")
check(cc.classify_group([])["heavy"] == "true", "group: an empty list runs everything")


# --- 3. the command -------------------------------------------------------------------

def git(cwd, *a):
    return subprocess.run(["git", "-C", cwd, *a], check=True, capture_output=True, text=True).stdout.strip()


def commit(repo, files, msg):
    for p, text in files.items():
        full = os.path.join(repo, p)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, "w") as f:
            f.write(text)
    git(repo, "add", "-A")
    git(repo, "-c", "user.name=t", "-c", "user.email=t@example.invalid", "commit", "-q", "--allow-empty", "-m", msg)
    return git(repo, "rev-parse", "HEAD")


def run(cwd, **env):
    out = os.path.join(tempfile.mkdtemp(), "out")
    e = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "GITHUB_OUTPUT": out, "HOME": cwd,
         "GIT_CONFIG_NOSYSTEM": "1"}
    e.update(env)
    r = subprocess.run([sys.executable, "-I", TOOL], cwd=cwd, env=e, capture_output=True, text=True)
    vals = {}
    if os.path.exists(out):
        for line in open(out):
            k, _, v = line.rstrip("\n").partition("=")
            vals[k] = v
    return r.returncode, vals, r.stdout + r.stderr


with tempfile.TemporaryDirectory() as tmp:
    repo = os.path.join(tmp, "r")
    os.makedirs(repo)
    git(repo, "init", "-q")
    base = commit(repo, {"README.md": "a\n", "core/exit/e.c": "int x;\n", "spec/journal.md": "j\n"}, "base")
    docs = commit(repo, {"README.md": "b\n", "docs/notes/n.md": "n\n", "spec/exit.md": "e\n"}, "docs")
    rc, v, log = run(repo, EVENT="merge_group", BASE=base, HEAD_SHA=docs)
    check(rc == 0 and v.get("heavy") == "false" and v.get("mode") == "full", "command: a docs-only group gives heavy=false")
    check(set(v) == {"mode", "tests", "interface", "tsan", "heavy"}, "command: every output is written")

    mixed = commit(repo, {"docs/notes/m.md": "m\n", "core/exit/e.c": "int y;\n"}, "mixed")
    rc, v, log = run(repo, EVENT="merge_group", BASE=docs, HEAD_SHA=mixed)
    check(rc == 0 and v.get("heavy") == "true", "command: a mixed group gives heavy=true")
    rc, v, log = run(repo, EVENT="merge_group", BASE=base, HEAD_SHA=mixed)
    check(v.get("heavy") == "true", "command: a group of a docs change and a code change gives heavy=true")

    spec_read = commit(repo, {"spec/journal.md": "j2\n"}, "a document a ctest reads")
    rc, v, log = run(repo, EVENT="merge_group", BASE=mixed, HEAD_SHA=spec_read)
    check(v.get("heavy") == "true", "command: spec/journal.md (read by ctest) gives heavy=true")

    # back to the docs-only head for the error cases
    git(repo, "checkout", "-q", docs)
    absent = "0123456789abcdef0123456789abcdef01234567"
    for what, env in (("a base not in the checkout", dict(BASE=absent, HEAD_SHA=docs)),
                      ("a malformed base", dict(BASE="HEAD~1", HEAD_SHA=docs)),
                      ("no base", dict(BASE="", HEAD_SHA=docs)),
                      ("no head", dict(BASE=base, HEAD_SHA="")),
                      ("a HEAD that is not the group's head", dict(BASE=base, HEAD_SHA=mixed)),
                      ("an empty diff", dict(BASE=docs, HEAD_SHA=docs))):
        rc, v, log = run(repo, EVENT="merge_group", **env)
        check(rc == 0 and v.get("heavy") == "true" and v.get("mode") == "full", f"command: {what} gives heavy=true")

    notrepo = os.path.join(tmp, "plain")
    os.makedirs(notrepo)
    rc, v, log = run(notrepo, EVENT="merge_group", BASE=base, HEAD_SHA=docs)
    check(v.get("heavy") == "true", "command: no git repository gives heavy=true")

    for ev in ("schedule", "workflow_dispatch", "push", ""):
        rc, v, log = run(repo, EVENT=ev, BASE=base, HEAD_SHA=docs)
        check(v.get("heavy") == "true" and v.get("mode") == "full", f"command: event {ev or '(none)'} is full, heavy")

    # a pull request: HEAD is a merge commit whose first parent is the base
    git(repo, "checkout", "-q", "-b", "pr", base)
    commit(repo, {"docs/notes/p.md": "p\n"}, "pr change")
    git(repo, "checkout", "-q", "--detach", base)
    git(repo, "-c", "user.name=t", "-c", "user.email=t@example.invalid", "merge", "-q", "--no-ff", "-m", "merge", "pr")
    rc, v, log = run(repo, EVENT="pull_request", FULL_CI="false")
    check(v.get("mode") == "docs" and v.get("heavy") == "true", "command: a docs pull request is docs")
    rc, v, log = run(repo, EVENT="pull_request", FULL_CI="true")
    check(v.get("mode") == "full", "command: a pull request labelled full-ci is full")
    git(repo, "checkout", "-q", base)
    rc, v, log = run(repo, EVENT="pull_request", FULL_CI="false")
    check(v.get("mode") == "full", "command: a pull request with no merge commit is full")

# --- 4. the documents ctests read -----------------------------------------------------

# Scripts that read documents but run only in jobs every merge group still
# runs (handbook, no addresses, signer boundary), never under ctest.
CHEAP_ONLY = {"tools/build-handbook.py", "tools/check-milestone-marks.py", "tools/check-tags.py"}
# A joined path's next part is one path component (letters, digits, _ . -), so
# out("docs", "documents only", ...) is not taken for docs/documents only.
JOIN = re.compile(r"""["'](spec|docs|specs)["']\s*,\s*["']([A-Za-z0-9_.-]+)["']""")
LIT = re.compile(r"""["']((?:spec|docs|specs)/[A-Za-z0-9_./-]+\.[A-Za-z]+)["']""")
joined = lambda s: {m.group(1) + "/" + m.group(2) for m in JOIN.finditer(s)}
check(joined('os.path.join(ROOT, "spec", "journal.md")') == {"spec/journal.md"}, "scan: a joined path is found")
check(joined("os.path.join(d, 'docs', 'notes', 'signer.md')") == {"docs/notes"}, "scan: a joined path in single quotes is found")
check(joined('out("docs", "documents only", interface="false")') == set(), "scan: a mode name and a message are not a path")
check(joined('out("docs", "documents only")\nos.path.join(r, "spec", "messages.md")') == {"spec/messages.md"},
      "scan: a message beside a real path leaves only the path")
CMAKE = re.compile(r"\$\{[A-Za-z0-9_]+\}/((?:spec|docs|specs)/[^\s)\"]+|[^\s)\"]*\.md)\b")
tracked = subprocess.run(["git", "-C", ROOT, "ls-files"], capture_output=True, text=True).stdout.split()
check(len(tracked) > 100, "the scan sees the tree's files")
read, cmake_text = {}, ""
for f in tracked:
    if re.match(r"(docs|spec|specs)/|tests/tools/", f):
        continue
    path = os.path.join(ROOT, f)
    if f.endswith(("CMakeLists.txt", ".cmake")):
        text = "\n".join(line.split("#")[0] for line in open(path, errors="replace").read().splitlines())
        cmake_text += text
        found = {m.group(1) for m in CMAKE.finditer(text)}
    elif f.endswith((".py", ".sh", ".c", ".h", ".js", ".mjs")):
        text = open(path, errors="replace").read()
        found = {m.group(1) + "/" + m.group(2) for m in JOIN.finditer(text)} | {m.group(1) for m in LIT.finditer(text)}
    else:
        continue
    if found and f not in CHEAP_ONLY:
        read[f] = found
for f in sorted(read):
    missing = sorted(p for p in read[f] if p not in cc.TEST_INPUTS)
    check(not missing, f"{f} reads only documents in TEST_INPUTS ({', '.join(sorted(read[f]))})")
seen = set().union(*read.values()) if read else set()
check(seen >= cc.TEST_INPUTS, "the scan still finds every document in TEST_INPUTS: " + ", ".join(sorted(cc.TEST_INPUTS)))
for f in sorted(CHEAP_ONLY):
    check(os.path.basename(f) not in cmake_text, f"{f} is not run by ctest (else its documents belong in TEST_INPUTS)")

# --- 5. the workflows -----------------------------------------------------------------

DRAFT = "github.event.pull_request.draft != true"
GROUP = ("!(github.event_name == 'merge_group' && needs.changes.result == 'success' && "
         "needs.changes.outputs.heavy == 'false')")
HEAVY = {"msan", "valgrind-shard", "ctime-debug", "fuzz", "node-mutants-shard", "signer-mutants-shard",
         "valgrind", "node-mutants", "signer-mutants"}
AGGREGATORS = {"valgrind", "node-mutants", "signer-mutants"}


def jobs(text):
    body = text[text.index("\njobs:\n"):]
    parts = re.split(r"\n  ([A-Za-z0-9_-]+):\n", body)
    return {parts[i]: parts[i + 1] for i in range(1, len(parts), 2)}


def job_if(block):
    m = re.search(r"^    if: (>-\n(?:      .*\n)+|.*)", block + "\n", re.M)
    return " ".join(m.group(1).replace(">-", "").split()) if m else ""


ci = open(os.path.join(WF, "ci.yml")).read()
cj = jobs(ci)
check(len(cj) >= 20, f"ci.yml: {len(cj)} jobs found")
for name, block in cj.items():
    cond = job_if(block)
    check(DRAFT in cond, f"ci.yml: {name} skips on a draft")
    reads = "needs.changes.outputs.heavy" in block
    if name in HEAVY:
        check(GROUP in cond, f"ci.yml: heavy job {name} skips in a docs-only merge group")
        check(re.search(r"^    needs: (changes|\[changes, [a-z-]+\])$", block, re.M) is not None,
              f"ci.yml: heavy job {name} needs which checks?")
        status = "always()" if name in AGGREGATORS else "!cancelled()"
        check(cond.startswith(status + " "), f"ci.yml: {name} starts with {status}, so it runs when which checks? failed")
    else:
        check(not reads, f"ci.yml: {name} (not heavy) never reads heavy")
check(re.search(r"^  pull_request:\n    types: \[opened, synchronize, reopened, ready_for_review\]$", ci, re.M) is not None,
      "ci.yml: pull_request starts on ready_for_review too")
for b in ("off", "on"):
    blk = cj.get("build-" + b, "")
    check("name: build (${{ matrix.build }})" in blk and f'build: ["{b.upper()}"]' in blk,
          f"ci.yml: build-{b} is named from a one-entry matrix (no required check reported on a draft)")
check("fetch-depth: ${{ github.event_name == 'pull_request' && 2 || 1 }}" in cj["changes"]
      and "run: python3 -I tools/ci-changes.py" in cj["changes"], "ci.yml: which checks? runs the classifier")

for f in sorted(os.listdir(WF)):
    text = open(os.path.join(WF, f)).read()
    m = re.search(r"^  pull_request:\n((?:    .*\n|      .*\n)*)", text, re.M)
    if not m:
        continue
    types = re.search(r"^    types: \[(.*)\]$", m.group(1), re.M)
    if f == "ci-label.yml":
        check(types and types.group(1) == "labeled", f"{f}: labels only")
    else:
        check(types and set(t.strip() for t in types.group(1).split(",")) ==
              {"opened", "synchronize", "reopened", "ready_for_review"}, f"{f}: starts on ready_for_review too")
    if f == "ci.yml":
        continue
    js = jobs(text)
    # A job skips on a draft if its own if: says so, or if it needs a job that
    # skips and either has no status function (so an implicit success()) or
    # tests that job's outputs or its success.
    gated, grew = set(), True
    while grew:
        grew = False
        for name, block in js.items():
            if name in gated:
                continue
            cond = job_if(block)
            m = re.search(r"^    needs: (?:\[([^]]*)\]|(\S+))\s*(?:#.*)?$", block, re.M)
            needs = [n.strip() for n in (m.group(1) or m.group(2)).split(",")] if m else []
            implicit = "always()" not in cond and "!cancelled()" not in cond
            if DRAFT in cond or any(n in gated and (implicit or f"needs.{n}.outputs." in cond
                                                    or f"needs.{n}.result == 'success'" in cond) for n in needs):
                gated.add(name)
                grew = True
    for name in js:
        check(name in gated, f"{f}: {name} skips on a draft (itself or through a job it needs)")
    if "plan" in js:
        check(DRAFT in job_if(js["plan"]), f"{f}: its plan skips on a draft")

print()
if failures:
    print(f"{len(failures)} FAILED")
    sys.exit(1)
print("all passed")
