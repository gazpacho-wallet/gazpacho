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
6. Path-scoped mutation suites (docs/notes/ci.md, "Path-scoped mutation
   suites"): a change to a signer file runs the signer suites; a docs or
   unrelated change skips them; a mutant list or its tool runs its own
   suite; ci.yml, the build action, the scoping, CMake and imported code run
   every suite; a file in no suite's scope and not listed under none (a new
   folder or tool) runs every suite (fail closed); every tracked file under
   core/, signer/, wallet/, ports/, program/ is in a suite's scope or under
   none; more changed files never run fewer suites (so the merge group never
   runs less than a full-ci pull request); every file a mutant targets and
   every folder of tools/mutant-scope.json runs its suite; an unreadable
   scope runs every suite; and in ci.yml only the suites' shards skip on it,
   only in a merge group or a full-ci pull request, while their required
   aggregators run, say why, and pass only when no shard ran. (CTest
   ci_mutant_scope checks tools/mutant-scope.json against CMake's target
   graph.)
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
CHEAP = "hostile_cases_listed|hostile_claim_oracle|hostile_hh12_withheld_fulfil"
o = cc.classify_pr(["core/exit/exit_engine.c", "docs/x.md"])
check(o["mode"] == "targeted" and o["tests"] == "^(exit|" + CHEAP + ")(_|$)" and o["interface"] == "false",
      "PR: an exit change is targeted at the exit family and the hostile suite's cheap checks")
o = cc.classify_pr(["program/main.c"])
check(o["mode"] == "targeted" and o["interface"] == "true" and o["tsan"] == "true", "PR: program/ runs the browser and TSan")

# The hostile suite (docs/TESTING.md, the hostile-first rule): its cheap checks run in every targeted
# pull request; its own files are never documents only; an area that runs the program runs its cases.
def runs(o, name):
    return o["mode"] == "full" or (o["mode"] == "targeted" and re.search(o["tests"], name) is not None)
for ch in (["core/exit/exit_engine.c"], ["ports/net/noise.c"], ["program/faults.c"], ["signer/signer.c"],
           ["tests/tree/x.c"], ["ports/api/route.c", "docs/x.md"]):
    o = cc.classify_pr(ch)
    for t in cc.HOSTILE_CHEAP:
        check(runs(o, t), f"PR: {ch} runs {t}")
o = cc.classify_pr(["program/faults.c"])
check(runs(o, "hostile_never_fund") and runs(o, "hostile_feemarket"), "PR: program/ runs the hostile cases")
o = cc.classify_pr(["core/exit/exit_engine.c"])
check(not runs(o, "hostile_never_fund"), "PR: an exit-only change runs only the cheap hostile checks")
for p in ("docs/design-2026-12/THREAT-MODEL-2.md", "tests/hostile/expected-red.txt", "tests/hostile/hh_claim.py"):
    o = cc.classify_pr([p, "docs/notes/ci.md"])
    check(o["mode"] == "targeted" and all(runs(o, t) for t in cc.HOSTILE_CHEAP + ("hostile_feemarket",))
          and not runs(o, "program_slice1"), f"PR: {p} is not documents only: it runs the hostile tests")
check(cc.classify_pr(["docs/design-2026-12/DESIGN-2-BUILD.md"])["mode"] == "docs",
      "PR: another design document is still documents only")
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
    check(set(v) == {"mode", "tests", "interface", "tsan", "heavy", "node_mutants", "node_mutants_why",
                     "signer_mutants", "signer_mutants_why"}, "command: every output is written")
    check(v.get("node_mutants") == "false" and v.get("signer_mutants") == "false",
          "command: a docs-only group skips both mutation suites")

    mixed = commit(repo, {"docs/notes/m.md": "m\n", "core/exit/e.c": "int y;\n"}, "mixed")
    rc, v, log = run(repo, EVENT="merge_group", BASE=docs, HEAD_SHA=mixed)
    check(rc == 0 and v.get("heavy") == "true", "command: a mixed group gives heavy=true")
    rc, v, log = run(repo, EVENT="merge_group", BASE=base, HEAD_SHA=mixed)
    check(v.get("heavy") == "true", "command: a group of a docs change and a code change gives heavy=true")

    # The scope comes from the tool's own tree (in CI, the group's checkout).
    signer_c = commit(repo, {"signer/signer.c": "int s;\n"}, "a signer file")
    rc, v, log = run(repo, EVENT="merge_group", BASE=mixed, HEAD_SHA=signer_c)
    check(rc == 0 and v.get("signer_mutants") == "true" and v.get("node_mutants") == "true" and "signer/signer.c" in
          v.get("signer_mutants_why", ""), "command: a signer file runs the signer suites (and the node suite, which links it)")
    other = commit(repo, {"ports/net/n.c": "int n;\n", "docs/notes/o.md": "o\n"}, "unrelated code")
    rc, v, log = run(repo, EVENT="merge_group", BASE=signer_c, HEAD_SHA=other)
    check(rc == 0 and v.get("heavy") == "true" and v.get("node_mutants") == "false" and v.get("signer_mutants") == "false"
          and "scope" in v.get("signer_mutants_why", ""), "command: an unrelated code change skips both suites, saying why")
    sf = commit(repo, {"tools/mutant-scope.json": "{}\n"}, "a scope file the base does not have")
    rc, v, log = run(repo, EVENT="merge_group", BASE=other, HEAD_SHA=sf)
    check(v.get("node_mutants") == "true" and v.get("signer_mutants") == "true" and "base copy" in v.get("node_mutants_why", ""),
          "command: a scope file with no base copy runs every suite")
    other = sf
    lst = commit(repo, {"signer/tests/mutants.d/new.txt": "x\n"}, "a mutant list")
    rc, v, log = run(repo, EVENT="merge_group", BASE=other, HEAD_SHA=lst)
    check(v.get("signer_mutants") == "true" and v.get("node_mutants") == "false",
          "command: a change to the signer's mutant list runs the signer suite (and not the node suite)")
    wf = commit(repo, {".github/workflows/ci.yml": "x\n"}, "the CI file")
    rc, v, log = run(repo, EVENT="merge_group", BASE=lst, HEAD_SHA=wf)
    check(v.get("node_mutants") == "true" and v.get("signer_mutants") == "true", "command: a CI change runs every suite")
    mixed = wf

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
        check(v.get("node_mutants") == "true" and v.get("signer_mutants") == "true", f"command: {what} runs every mutation suite")

    notrepo = os.path.join(tmp, "plain")
    os.makedirs(notrepo)
    rc, v, log = run(notrepo, EVENT="merge_group", BASE=base, HEAD_SHA=docs)
    check(v.get("heavy") == "true", "command: no git repository gives heavy=true")

    for ev in ("schedule", "workflow_dispatch", "push", ""):
        rc, v, log = run(repo, EVENT=ev, BASE=base, HEAD_SHA=docs)
        check(v.get("heavy") == "true" and v.get("mode") == "full", f"command: event {ev or '(none)'} is full, heavy")
        check(v.get("node_mutants") == "true" and v.get("signer_mutants") == "true",
              f"command: event {ev or '(none)'} runs every mutation suite (never scoped)")

    # a pull request: HEAD is a merge commit whose first parent is the base
    git(repo, "checkout", "-q", "-b", "pr", base)
    commit(repo, {"docs/notes/p.md": "p\n"}, "pr change")
    git(repo, "checkout", "-q", "--detach", base)
    git(repo, "-c", "user.name=t", "-c", "user.email=t@example.invalid", "merge", "-q", "--no-ff", "-m", "merge", "pr")
    rc, v, log = run(repo, EVENT="pull_request", FULL_CI="false")
    check(v.get("mode") == "docs" and v.get("heavy") == "true", "command: a docs pull request is docs")
    rc, v, log = run(repo, EVENT="pull_request", FULL_CI="true")
    check(v.get("mode") == "full", "command: a pull request labelled full-ci is full")
    check(v.get("node_mutants") == "false" and v.get("signer_mutants") == "false" and "scope" in v.get("node_mutants_why", ""),
          "command: a full-ci pull request of documents only skips both suites, saying why")
    git(repo, "checkout", "-q", "-b", "pr2", base)
    commit(repo, {"signer/signer.c": "int t;\n", "ports/net/n.c": "int m;\n"}, "pr2 change")
    git(repo, "checkout", "-q", "--detach", base)
    git(repo, "-c", "user.name=t", "-c", "user.email=t@example.invalid", "merge", "-q", "--no-ff", "-m", "merge", "pr2")
    rc, v, log = run(repo, EVENT="pull_request", FULL_CI="true")
    check(v.get("mode") == "full" and v.get("signer_mutants") == "true" and v.get("node_mutants") == "true",
          "command: a full-ci pull request touching the signer runs the suites that reach it")
    rc, v, log = run(repo, EVENT="pull_request", FULL_CI="false")
    check(v.get("node_mutants") == "true" and v.get("signer_mutants") == "true",
          "command: a pull request without full-ci is never scoped (its mutant jobs do not run at all)")
    git(repo, "checkout", "-q", base)
    rc, v, log = run(repo, EVENT="pull_request", FULL_CI="false")
    check(v.get("mode") == "full", "command: a pull request with no merge commit is full")

# --- 4. the documents ctests read -----------------------------------------------------

# Scripts that read documents but run only in jobs every merge group still
# runs (handbook, no addresses, signer boundary), never under ctest.
CHEAP_ONLY = {"tools/build-handbook.py", "tools/check-milestone-marks.py", "tools/check-tags.py"}
# afterlist --docs walks docs/design-2026-12/ and spec/ (the scan cannot see
# a walk) and runs as a step of "no addresses or local paths", never under
# ctest: no ctest may run it on the tree, else every document there is read
# by a ctest and belongs in TEST_INPUTS.
cmake_all = "".join(open(os.path.join(ROOT, f), errors="replace").read()
                    for f in subprocess.run(["git", "-C", ROOT, "ls-files"], capture_output=True, text=True).stdout.split()
                    if f.endswith(("CMakeLists.txt", ".cmake")))
check("--docs" not in cmake_all, "no ctest runs afterlist --docs on the tree (its documents are not in TEST_INPUTS)")
wf_ci = open(os.path.join(ROOT, ".github", "workflows", "ci.yml")).read()
check(re.search(r"^  no-addresses:\n(?:(?!^  \S).*\n)*?        run: python3 -I tools/afterlist/check\.py --docs$",
                wf_ci, re.M) is not None,
      "ci.yml: the job no addresses or local paths runs afterlist --docs (every event, documents-only included)")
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
HEAVY = {"msan-shard", "valgrind-shard", "ctime-debug", "fuzz", "node-mutants-shard", "signer-mutants-shard",
         "msan", "valgrind", "node-mutants", "signer-mutants"}
AGGREGATORS = {"msan", "valgrind", "node-mutants", "signer-mutants"}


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

# --- Fix round 1 of #402 (review A: M1, M2): the scope guards are registered; a red nightly is seen ---------
# M1: every build (OFF) shard fails unless ci_mutant_scope and ci_changes are each registered exactly once
# (before its ctest run), so a CMake or package change cannot unregister the scope check silently.
_off = cj["build-off-shard"]
for _t in ("ci_mutant_scope", "ci_changes"):
    check(re.search(r"for t in ci_mutant_scope ci_changes; do\n\s+n=\$\(grep -cx \"\$t\" \"\$RUNNER_TEMP/lists/full.txt\""
                    r" \|\| true\)\n\s+\[ \"\$n\" = 1 \] \|\| \{ echo \"::error::\$t is registered \$n times in this build,"
                    r" not once\"; exit 1; \}\n\s+done\n\s+ctest --test-dir build --output-on-failure", _off) is not None,
          f"ci.yml: every build (OFF) shard requires {_t} registered exactly once, before its tests run")
_cm = open(os.path.join(ROOT, "CMakeLists.txt")).read()
check("add_test(NAME ci_mutant_scope" in _cm and "LABELS" not in _cm[_cm.index("add_test(NAME ci_mutant_scope"):
                                                                    _cm.index("add_test(NAME ci_mutant_scope") + 400],
      "CMakeLists.txt: ci_mutant_scope is registered with no label (no -LE slow drops it)")
check("ci_mutant_cmake" not in _cm and not os.path.exists(os.path.join(ROOT, "tests", "tools", "test_ci_mutant_cmake.py")),
      "CMakeLists.txt: the configured-build comparison's test is gone with the comparison")
check("ci_mutant_build_inputs" in _cm, "CMakeLists.txt: the derivation's build-input test is registered")
# M2: the job "nightly result" needs every other job, runs only on the schedule, may write issues and
# nothing else, and posts only to this repository's one tracking issue.
_na = cj["nightly-alarm"]
_needs = re.search(r"^    needs: \[(.*)\]$", _na, re.M)
check(_needs is not None and set(x.strip() for x in _needs.group(1).split(",")) == set(cj) - {"nightly-alarm"},
      "ci.yml: nightly result needs every other job")
check(job_if(_na) == "always() && " + DRAFT + " && github.event_name == 'schedule'",
      "ci.yml: nightly result runs after every job, on the schedule only")
check(re.search(r"^    permissions:\n      issues: write\n    steps:", _na, re.M) is not None,
      "ci.yml: nightly result's token may write issues and nothing more")
check("GH_REPO: ${{ github.repository }}" in _na and "uses:" not in _na and "checkout" not in _na,
      "ci.yml: nightly result posts to this repository only, runs no action and checks out nothing")
_run = re.search(r"^        run: \|\n((?:          .*\n|\n)+)", _na + "\n", re.M).group(1)
_run = "\n".join(x[10:] for x in _run.split("\n"))
check(set(re.findall(r"\bgh ([a-z]+ [a-z]+)", _run)) == {"issue list", "issue comment", "issue create", "issue close"},
      "ci.yml: nightly result only lists, comments on, opens and closes issues")


def _alarm(needs, open_issue):
    with tempfile.TemporaryDirectory() as d:
        log = os.path.join(d, "calls")
        with open(os.path.join(d, "gh"), "w") as f:
            f.write("#!/bin/sh\nprintf '%s\\n@@\\n' \"$*\" >> " + log + "\n"
                    "case \"$1 $2\" in 'issue list') " + ("echo 7" if open_issue else "true") + ";; esac\n")
        os.chmod(os.path.join(d, "gh"), 0o755)
        env = {"PATH": d + ":" + os.environ.get("PATH", "/usr/bin:/bin"), "NEEDS": json.dumps(needs),
               "RUN_URL": "https://example.invalid/run/1", "GH_REPO": "o/r"}
        r = subprocess.run(["bash", "-e", "-c", _run], env=env, capture_output=True, text=True)
        calls = open(log).read().split("\n@@\n")[:-1] if os.path.exists(log) else []
        return r.returncode, calls, r.stdout + r.stderr


import json
_green = {"handbook": {"result": "success"}, "targeted": {"result": "skipped"}}
_red = {"handbook": {"result": "failure"}, "node-mutants-shard": {"result": "cancelled"}, "x": {"result": "success"}}
rc, calls, out = _alarm(_red, False)
check(rc == 0 and len(calls) == 2 and calls[1].startswith("issue create --title Nightly CI is red --body")
      and "handbook (failure)" in calls[1] and "node-mutants-shard (cancelled)" in calls[1] and "x (" not in calls[1],
      f"nightly result: a red run with no open issue opens one naming the jobs not green ({calls})")
rc, calls, out = _alarm(_red, True)
check(rc == 0 and len(calls) == 2 and calls[1].startswith("issue comment 7 --body") and "handbook (failure)" in calls[1],
      f"nightly result: a red run with the issue open comments on it ({calls})")
rc, calls, out = _alarm(_green, True)
check(rc == 0 and len(calls) == 2 and calls[1].startswith("issue close 7 --comment"),
      f"nightly result: a green run closes the open issue ({calls})")
rc, calls, out = _alarm(_green, False)
check(rc == 0 and len(calls) == 1 and calls[0].startswith("issue list"), f"nightly result: a green run with no issue posts nothing ({calls})")

# --- 6. path-scoped mutation suites ---------------------------------------------------

def suites(changed, root=None):
    o = cc.classify_group(changed, root)
    return o["node_mutants"], o["signer_mutants"]


for p in ("signer/signer.c", "signer/sweep.c", "signer/tests/test_signer.c", "signer/tests/vectors.txt",
          "signer/include/gazpacho/signer.h", "tests/tools/test_check_tags.py", "tests/channel/vectors.txt",
          "core/lobby/host.c",    # core/lobby/: the signer links gazpacho_lobby (signer part 1)
          "core/channel/chan_commit.c"):   # core/channel/: the signer tool mutates it (solo-3)
    check(suites([p])[1] == "true", f"scope: {p} runs the signer suites")
for p in ("core/node/api.c", "core/channel/chan_engine.c", "tests/node/test_node.c", "core/payment/pay_ext.c",
          "web/js/app.js", "web/index.html"):   # web/: embedded into the API library the node tests link
    check(suites([p])[0] == "true", f"scope: {p} runs the node suites")
for p in ("core/node/api.c", "tests/node/test_node.c", "core/payment/pay_ext.c", "core/close/close.c"):
    check(suites([p])[1] == "false", f"scope: {p} (no signer test builds it) skips the signer suites")
for ch in (["docs/notes/ci.md"], ["spec/exit.md", "README.md"], ["docs/x.md", "CONTRIBUTING.md"]):
    check(suites(ch) == ("false", "false"), f"scope: documents {ch} skip both suites")
for p in sorted(cc.TEST_INPUTS):
    o = cc.classify_group([p])
    check(o["heavy"] == "true" and suites([p]) == ("false", "false"),
          f"scope: {p} (read by a ctest, by no mutation tool) runs the heavy tier but no mutation suite")
for p in ("ports/net/noise.c", "ports/chain/x.c", "ports/storage/journal.c", "tests/web/flows.spec.js",
          "fuzz/corpus/chain_parse/x", "sim/sim.c", "docs/notes/s2b-measure/model.py", "tools/build-handbook.py"):
    check(suites([p, "docs/notes/ci.md"]) == ("false", "false"), f"scope: unrelated {p} skips both suites")
    check("not in" not in cc.classify_group([p])["signer_mutants_why"]
          and "scope" in cc.classify_group([p])["signer_mutants_why"], f"scope: a skipped suite says why ({p})")
# A mutant list, its folder and its tool run their own suite.
for p, want in (("tests/node/mutants.txt", ("true", "false")), ("tests/node/mutants.d/zz.txt", ("true", "false")),
                ("tools/mutate-node.py", ("true", "false")), ("signer/tests/mutants.txt", ("true", "true")),   # signer/tests/: node tests build from it too

                ("signer/tests/mutants.d/new.txt", ("false", "true")), ("tools/mutate-signer.py", ("false", "true"))):
    check(suites([p, "ports/net/noise.c"]) == want, f"scope: {p} runs its own suite {want}")
check(suites(["tools/mutant_lists.py"]) == ("true", "true"), "scope: the list loader both tools use runs both suites")
for p in (".github/workflows/ci.yml", ".github/actions/gz-build/action.yml", "tools/mutant-scope.json",
          "tools/ci-changes.py", "tools/ci-mutant-scope.py", "CMakeLists.txt", "ports/net/CMakeLists.txt",
          "cmake/x.cmake", "core/tree/tree.c", ".gitattributes",
          "core/gazpacho/action.c", "ports/api/third_party/llhttp/src/llhttp.c"):
    check(suites([p, "ports/net/noise.c"]) == ("true", "true"), f"scope: {p} runs every suite")
# The scope file: compared with its base copy, a suite runs when its own entry changed; no base copy, or one
# that cannot be read, runs every suite.
import copy as _copy
import json as _json
_head_scope = _json.load(open(os.path.join(ROOT, "tools", "mutant-scope.json")))
o = cc.mutant_suites(["tools/mutant-scope.json"], base_scope=lambda: _copy.deepcopy(_head_scope))
check((o["node_mutants"], o["signer_mutants"]) == ("false", "false"), "scope: the scope file with no suite entry changed runs no suite")
_b = _copy.deepcopy(_head_scope)
_b["none"]["folders"] = _b["none"]["folders"][1:]
o = cc.mutant_suites(["tools/mutant-scope.json", "docs/x.md"], base_scope=lambda: _b)
check((o["node_mutants"], o["signer_mutants"]) == ("false", "false"), "scope: only the none list changed runs no suite")
_b = _copy.deepcopy(_head_scope)
_b["suites"]["node"]["folders"] = _b["suites"]["node"]["folders"][1:]
o = cc.mutant_suites(["tools/mutant-scope.json"], base_scope=lambda: _b)
check((o["node_mutants"], o["signer_mutants"]) == ("true", "false") and "entry changed" in o["node_mutants_why"],
      "scope: the node entry changed runs the node suite only")
_b = _copy.deepcopy(_head_scope)
_b["suites"]["signer"]["files"] = []
o = cc.mutant_suites(["tools/mutant-scope.json", "core/node/api.c"], base_scope=lambda: _b)
check((o["node_mutants"], o["signer_mutants"]) == ("true", "true"), "scope: the signer entry changed beside a node file runs both")
o = cc.mutant_suites(["tools/mutant-scope.json", "core/newarea/x.c"], base_scope=lambda: _copy.deepcopy(_head_scope))
check((o["node_mutants"], o["signer_mutants"]) == ("true", "true"), "scope: the scope file beside an unmapped path runs every suite")
for what, bs in (("no base copy", None), ("an unreadable base copy", lambda: (_ for _ in ()).throw(ValueError("x"))),
                 ("a base copy without the suite", lambda: {"suites": {}})):
    o = cc.mutant_suites(["tools/mutant-scope.json"], base_scope=bs)
    check((o["node_mutants"], o["signer_mutants"]) == ("true", "true"), f"scope: the scope file with {what} runs every suite")

# --- Fix round 1 of #402 (review A: H1, H2, L2) -------------------------------------------------------
# No comparison clears a workflow or a CMake change: every file of .github/ and every CMake file runs every
# suite (tools/ci-changes.py MUTANT_RUN_ALL), and so does a new root file. The reviewer's reproductions
# run as commands on throwaway repositories (the scope comes from the tool's own tree, as in CI).
_ci_text = open(os.path.join(WF, "ci.yml")).read()
_embed = open(os.path.join(ROOT, "ports", "api", "embed.cmake")).read()
_new_job = "\n  zz-notes:\n    runs-on: ubuntu-24.04\n    steps:\n      - run: true\n"
H1_ATTACKS = {
    # H1.1: a top-level key after a new last job is inherited by every shard.
    "a new last job, then a top-level env (CFLAGS=-DNDEBUG)": _ci_text + _new_job + "env:\n  CFLAGS: -DNDEBUG\n",
    "a new last job, then top-level defaults": _ci_text + _new_job + "defaults:\n  run:\n    shell: bash -e {0}\n",
    # H1.2: anchors the old text rule could not see.
    "an anchor after a tag (!!str &x)": _ci_text.replace("permissions:\n  contents: read",
                                                         "permissions:\n  contents: !!str &x read", 1),
    "an anchor in a flow mapping ({A: &x 1})": _ci_text + "  zz-flow:\n    env: {A: &x 1}\n    runs-on: ubuntu-24.04\n"
                                               "    steps:\n      - run: true\n",
    "a comment only": _ci_text + "# a comment\n",
}
with tempfile.TemporaryDirectory() as tmp:
    repo = os.path.join(tmp, "r")
    os.makedirs(repo)
    git(repo, "init", "-q")
    prev = commit(repo, {".github/workflows/ci.yml": _ci_text, "ports/api/embed.cmake": _embed,
                         "README.md": "r\n"}, "base")
    for what, text in H1_ATTACKS.items():
        check(text != _ci_text, f"fix round 1, H1: the attack changes ci.yml ({what})")
        head = commit(repo, {".github/workflows/ci.yml": text}, what)
        rc, v, log = run(repo, EVENT="merge_group", BASE=prev, HEAD_SHA=head)
        check(rc == 0 and v.get("node_mutants") == "true" and v.get("signer_mutants") == "true"
              and "every mutation suite" in v.get("node_mutants_why", ""),
              f"fix round 1, H1: ci.yml with {what} runs every suite")
        prev = head
    # H2: embed.cmake runs at build time and writes static_files.c, which test_node_lobby links; the review
    # dropped its "/" alias row. Any CMake file runs every suite, whatever a configured build says.
    row = next((x for x in _embed.splitlines() if '{\\"/\\",' in x), None)
    check(row is not None, "fix round 1, H2: embed.cmake has the \"/\" alias row the review dropped")
    head = commit(repo, {"ports/api/embed.cmake": _embed.replace(row + "\n", "", 1) if row else _embed + "#\n"},
                  "embed.cmake without the / alias row")
    rc, v, log = run(repo, EVENT="merge_group", BASE=prev, HEAD_SHA=head)
    check(rc == 0 and v.get("node_mutants") == "true" and v.get("signer_mutants") == "true",
          "fix round 1, H2: the review's embed.cmake change runs every suite (node included)")
    check(not any(k.startswith("cmake_") for k in v), "fix round 1, H2: no CMake comparison is asked for or written")
    prev = head
    head = commit(repo, {"Dockerfile": "FROM x\n"}, "a new root file")
    rc, v, log = run(repo, EVENT="merge_group", BASE=prev, HEAD_SHA=head)
    check(v.get("node_mutants") == "true" and v.get("signer_mutants") == "true",
          "fix round 1, L2: a new file at the root runs every suite")
check("" not in _json.load(open(os.path.join(ROOT, "tools", "mutant-scope.json")))["none"]["folders"],
      "fix round 1, L2: the scope file lists no root folder under none")
check(not hasattr(cc, "ci_mutant_part") and not hasattr(cc, "cmake_only"),
      "fix round 1: the ci.yml text comparison and the CMake shortcut are gone")
_scope_tool = open(os.path.join(ROOT, "tools", "ci-mutant-scope.py")).read()
check("cmake-diff" not in _scope_tool and "build_fingerprint" not in _scope_tool,
      "fix round 1: the configured-build comparison is gone from tools/ci-mutant-scope.py")

# The re-attack (PR body, "Ten ways to change mutant behaviour without touching a suite's own files"): each
# row is a change that alters what a suite builds or runs, and what must run. "all": every suite, for a
# reason that is not a scope hit; "node", "signer": that suite runs (whatever the other does).
TEN_WAYS = [
    (1, "a shared header", "core/gazpacho/include/gazpacho/gazpacho.h", "all"),
    (1, "a shared header the node tests include", "core/node/include/gazpacho/chan_port.h", "node"),
    (1, "a new header that shadows a system one", "core/node/include/stdint.h", "node"),
    (2, "a compile flag in the parent CMakeLists", "CMakeLists.txt", "all"),
    (2, "a compile flag in an area's CMakeLists", "ports/net/CMakeLists.txt", "all"),
    (2, "a CMake module", "cmake/flags.cmake", "all"),
    (2, "a preset or toolchain file", "CMakePresets.json", "all"),
    (2, "a toolchain file", "toolchains/arm.cmake", "all"),
    (3, "a build-time generator script", "ports/api/embed.cmake", "all"),
    (3, "a generated source's input", "web/js/app.js", "node"),
    (3, "a configure_file template", "program/gzp_config.h.cmake.in", "all"),
    (3, "a build-time script's input", "web/index.html", "node"),
    (4, "a node test helper", "tests/node/node_test.h", "node"),
    (4, "a signer test helper", "signer/tests/sign_standin.h", "signer"),
    (5, "the node runner", "tools/mutate-node.py", "node"),
    (5, "the signer runner", "tools/mutate-signer.py", "signer"),
    (6, "the mutant list loader", "tools/mutant_lists.py", "node"),
    (6, "the mutant list loader", "tools/mutant_lists.py", "signer"),
    (6, "the node mutant list", "tests/node/mutants.txt", "node"),
    (6, "the shard split", "tools/node-mutant-weights.json", "node"),
    (6, "the scope file's tools", "tools/ci-mutant-scope.py", "all"),
    (7, "an environment variable in the workflow", ".github/workflows/ci.yml", "all"),
    (7, "an environment variable in the build action", ".github/actions/gz-build/configs.sh", "all"),
    (7, "a reusable workflow", ".github/workflows/new-reusable.yml", "all"),
    (8, "a job timeout", ".github/workflows/ci.yml", "all"),
    (8, "the runner's per-mutant timeout", "tools/mutate-node.py", "node"),
    (8, "the signer shard split", "tools/signer-mutant-weights.json", "signer"),
    (9, "the runner image", ".github/workflows/ci.yml", "all"),
    (9, "a container or tool pin at the root", "Dockerfile", "all"),
    (9, "a new folder (a dev container)", ".devcontainer/devcontainer.json", "all"),
    (9, "a local action", ".github/actions/gz-build/action.yml", "all"),
    (10, "a git attribute", ".gitattributes", "all"),
    (10, "a git attribute in a folder", "core/node/.gitattributes", "all"),
    (10, "an ignore file (which files the node runner copies)", ".gitignore", "all"),
    (10, "an ignore file in a folder", "signer/.gitignore", "all"),
    (10, "a submodule", ".gitmodules", "all"),
]
for n, what, path, want in TEN_WAYS:
    o = cc.classify_group([path, "docs/notes/ci.md"])
    got = (o["node_mutants"], o["signer_mutants"])
    if want == "all":
        ok = got == ("true", "true") and "in its scope" not in o["node_mutants_why"]
    else:
        ok = o[want + "_mutants"] == "true"
    check(ok, f"ten ways, row {n} ({what}): {path} runs {want} ({got})")
check(len({r[0] for r in TEN_WAYS}) == 10, "ten ways: ten kinds of change, each with a test")

# Fail closed: a file in no suite's scope and not listed under none (a new folder, a new tool) runs every suite.
for p in ("wallet/cli/main.c", "core/newarea/x.c", "tools/new-tool.py", "fuzz/newdir/x", "newtop/x.c"):
    o = cc.classify_group([p, "docs/notes/ci.md"])
    check((o["node_mutants"], o["signer_mutants"]) == ("true", "true") and "not listed" in o["node_mutants_why"],
          f"scope: unmapped {p} runs every suite, saying why")
# Every tracked file under core/, signer/, wallet/, ports/, program/ is in a suite's scope or listed under none.
spec_ms = importlib.util.spec_from_file_location("ci_mutant_scope0", os.path.join(ROOT, "tools", "ci-mutant-scope.py"))
ms0 = importlib.util.module_from_spec(spec_ms)
spec_ms.loader.exec_module(ms0)
if os.path.isdir(os.path.join(ROOT, ".git")) or os.path.isfile(os.path.join(ROOT, ".git")):
    _data = ms0.load_scope(os.path.join(ROOT, "tools", "mutant-scope.json"))
    _lost = ms0.unmapped(_data, ms0.tracked(ROOT), cc.mutant_run_all)
    check(not _lost, f"scope: every tracked file under {', '.join(ms0.ROOTS)} belongs to a suite or to none {_lost[:5]}")
    _both = set(_data["none"]["folders"]) & set().union(*(set(_data["suites"][s]["folders"]) for s in cc.SUITES))
    check(not _both, f"scope: no folder is both in a suite's scope and under none {sorted(_both)[:3]}")
    check(ms0.unmapped(_data, ["core/zz_new_area/x.c", "signer/x.c", "README.md"], cc.mutant_run_all)
          == ["core/zz_new_area/x.c"], "scope: the unmapped check finds a file in a new folder under core/")
# Monotone: adding changed files never turns a suite off, so a merge group (whose diff holds the pull
# request's) never runs less than the pull request's full-ci run.
import random as _random
_rng = _random.Random(1224)
_pool = ["signer/signer.c", "core/node/api.c", "ports/net/noise.c", "docs/notes/ci.md", "tools/mutate-node.py",
         "tools/build-handbook.py", "core/newarea/x.c", "CMakeLists.txt", "core/lobby/host.c", "sim/sim.c",
         "tests/node/mutants.txt", "spec/exit.md", ".github/CODEOWNERS", "core/payment/pay_ext.c"]
_bad = []
for _ in range(300):
    a = _rng.sample(_pool, _rng.randint(1, 4))
    b = a + _rng.sample(_pool, _rng.randint(1, 4))
    sa, sb = cc.mutant_suites(a), cc.mutant_suites(b)
    if any(sa[s + "_mutants"] == "true" and sb[s + "_mutants"] != "true" for s in cc.SUITES):
        _bad.append((a, b))
check(not _bad, f"scope: more changed files never run fewer suites (300 random pairs) {_bad[:1]}")

# Every file a mutant targets, and every folder of the scope file, runs its suite.
sc = cc.suite_scopes()
import json as _json
scope_file = _json.load(open(os.path.join(ROOT, "tools", "mutant-scope.json")))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import mutant_lists  # noqa: E402
for s_name, lst in cc.SUITES.items():
    targets = {line.split("\t")[1] for _, line in mutant_lists.lines(os.path.join(ROOT, lst))
               if line.strip() and not line.startswith("#") and len(line.split("\t")) in (4, 5)}
    check(len(targets) > 5, f"scope: {s_name}'s list targets {len(targets)} files")
    miss = [t for t in targets if cc.classify_group([t])[s_name + "_mutants"] != "true"]
    check(not miss, f"scope: every file {s_name}'s mutants target runs its suite {miss[:3]}")
    miss = [f for f in scope_file["suites"][s_name]["folders"]
            if cc.classify_group([f + "zz_new_file.c"])[s_name + "_mutants"] != "true"]
    check(not miss, f"scope: a new file in each of {s_name}'s scope folders runs its suite {miss[:3]}")
    check(not any(f == "" or f.startswith("/") or ".." in f for f in scope_file["suites"][s_name]["folders"]),
          f"scope: {s_name}'s folders are repository paths")

# The scope file names the targets the tools build (the CMake-derived folders
# are checked by CTest ci_mutant_scope, which configures a tree).
spec2 = importlib.util.spec_from_file_location("ci_mutant_scope", os.path.join(ROOT, "tools", "ci-mutant-scope.py"))
ms = importlib.util.module_from_spec(spec2)
spec2.loader.exec_module(ms)
for s_name in cc.SUITES:
    check(sorted(scope_file["suites"][s_name]["targets"]) == ms.suite_targets(ROOT, s_name),
          f"scope: tools/mutant-scope.json names every target tools/mutate-{s_name}.py builds")
    for p in ms.tool_runtime_inputs(ROOT, s_name) + ms.tool_python_tests(ROOT, s_name):
        check(cc.classify_group([p])[s_name + "_mutants"] == "true", f"scope: {p}, which the {s_name} tool's tests read, runs it")
check("signer/tests/vectors.txt" in ms.tool_runtime_inputs(ROOT, "signer")
      and "tests/channel/vectors.txt" in ms.tool_runtime_inputs(ROOT, "signer"), "scope: the signer tool's test inputs are found")

# The derivation's include walk and its reading of the tools (no CMake here).
with tempfile.TemporaryDirectory() as tmp:
    for rel, text in {"a/x.c": '#include "y.h"\n#include <gazpacho/z.h>\n', "a/y.h": '# include "../b/w.h"\n',
                      "b/w.h": "int w;\n", "inc/gazpacho/z.h": '#include "v.h"\n', "inc/gazpacho/v.h": "",
                      "c/never.h": ""}.items():
        os.makedirs(os.path.dirname(os.path.join(tmp, rel)), exist_ok=True)
        open(os.path.join(tmp, rel), "w").write(text)
    got = set()
    ms.follow(os.path.join(tmp, "a", "x.c"), [os.path.join(tmp, "inc")], got)
    got = {os.path.relpath(p, tmp) for p in got}
    check(got == {"a/x.c", "a/y.h", "b/w.h", "inc/gazpacho/z.h", "inc/gazpacho/v.h"},
          f"derive: quoted, angled, relative and nested includes are followed to the end ({sorted(got)})")
check(ms.folder("core/node/api.c") == "core/node/" and ms.folder("README.md") == "",
      "derive: a file's folder, the root as an empty folder")
# A build folder inside the source tree (CI's build/) holds the FetchContent
# folder: its pinned third-party files are not repository folders of a suite;
# the suite's own files and files outside the tree are kept and dropped as before.
with tempfile.TemporaryDirectory() as tmp:
    src = os.path.realpath(tmp)
    deps = os.path.join(src, "build", "_deps")
    got = ms.repo_paths({os.path.join(src, "core", "node", "a.c"),
                         os.path.join(deps, "secp256k1-zkp-src", "include", "secp256k1.h"),
                         os.path.join(src, "build", "gen.h"),
                         "/elsewhere/x.h"}, src, deps)
    check(got == {"core/node/a.c", "build/gen.h"},
          f"derive: files under the FetchContent folder inside the tree are not suite folders ({sorted(got)})")
    got = ms.repo_paths({os.path.join(deps, "secp256k1-zkp-src", "include", "secp256k1.h")}, src, None)
    check(got == {"build/_deps/secp256k1-zkp-src/include/secp256k1.h"},
          "derive: without a FetchContent folder nothing under the tree is dropped")
    for bad in (src, os.path.dirname(src)):
        try:
            ms.repo_paths({os.path.join(src, "core", "node", "a.c")}, src, bad)
            refused = False
        except SystemExit:
            refused = True
        check(refused, f"derive: a FetchContent folder that is the source tree or above it is refused ({bad})")

# Fails closed: a scope that cannot be read, is empty, or a list with no mutants runs every suite.
with tempfile.TemporaryDirectory() as tmp:
    os.makedirs(os.path.join(tmp, "tools"))
    os.makedirs(os.path.join(tmp, "tests", "node"))
    os.makedirs(os.path.join(tmp, "signer", "tests"))
    import shutil
    shutil.copy(os.path.join(ROOT, "tools", "mutant_lists.py"), os.path.join(tmp, "tools"))
    check(suites(["ports/net/noise.c"], tmp) == ("true", "true"), "scope: no scope file runs every suite")
    with open(os.path.join(tmp, "tools", "mutant-scope.json"), "w") as f:
        f.write("{not json")
    check(suites(["ports/net/noise.c"], tmp) == ("true", "true"), "scope: a malformed scope file runs every suite")
    good = {"suites": {s: {"folders": ["signer/"], "files": [], "targets": []} for s in cc.SUITES},
            "none": {"folders": ["ports/net/", "ports/x/sub/"], "files": []}}
    with open(os.path.join(tmp, "tools", "mutant-scope.json"), "w") as f:
        _json.dump(good, f)
    for lst in cc.SUITES.values():
        open(os.path.join(tmp, lst), "w").write("# nothing\n")
    check(suites(["ports/net/noise.c"], tmp) == ("true", "true"), "scope: a mutant list with no mutants runs every suite")
    for lst in cc.SUITES.values():
        open(os.path.join(tmp, lst), "w").write("m1\tports/x/y.c\ta\tb\n")
    check(suites(["ports/net/noise.c"], tmp) == ("false", "false"), "scope: a stand-in tree with a readable scope skips")
    check(suites(["ports/x/z.c"], tmp) == ("true", "true"), "scope: a file beside a mutant's target runs the suite")
    check(suites(["ports/x/sub/z.c"], tmp) == ("false", "false"), "scope: a folder is matched exactly, not its subfolders")
    check(suites(["ports/q/z.c"], tmp) == ("true", "true"), "scope: a folder in no scope and not under none runs every suite")
    good["none"]["folders"] = []
    with open(os.path.join(tmp, "tools", "mutant-scope.json"), "w") as f:
        _json.dump(good, f)
    check(suites(["ports/net/noise.c"], tmp) == ("true", "true"), "scope: an empty none list runs every suite")
    good["none"]["folders"] = ["ports/net/"]
    with open(os.path.join(tmp, "tools", "mutant-scope.json"), "w") as f:
        _json.dump(good, f)
    os.makedirs(os.path.join(tmp, "signer", "tests", "mutants.d"))
    open(os.path.join(tmp, "signer", "tests", "mutants.d", "bad.tx"), "w").write("")
    check(suites(["ports/net/noise.c"], tmp) == ("true", "true"), "scope: a list folder the loader refuses runs every suite")
    good["suites"]["node"]["folders"] = []
    with open(os.path.join(tmp, "tools", "mutant-scope.json"), "w") as f:
        _json.dump(good, f)
    check(suites(["ports/net/noise.c"], tmp) == ("true", "true"), "scope: an empty scope runs every suite")

# ci.yml: the shards skip only in a merge group that is out of their scope and
# when "which checks?" succeeded; the aggregators run there, say why, and pass
# only when no shard ran; no other job and no other workflow reads the outputs.
for s_name in cc.SUITES:
    out_key = f"needs.changes.outputs.{s_name}_mutants == 'false'"
    skip = (f"!((github.event_name == 'merge_group' || github.event_name == 'pull_request') && "
            f"needs.changes.result == 'success' && {out_key})")
    shard = cj[f"{s_name}-mutants-shard"]
    check(skip in job_if(shard), f"ci.yml: {s_name} mutant shards skip only in an out-of-scope merge group or full-ci pull request")
    agg = cj[f"{s_name}-mutants"]
    check(out_key not in job_if(agg), f"ci.yml: the required {s_name} mutants check is not skipped by scope (it runs and says why)")
    check(f"OUT_OF_SCOPE: ${{{{ (github.event_name == 'merge_group' || github.event_name == 'pull_request') && "
          f"needs.changes.result == 'success' && {out_key} }}}}" in agg
          and f"WHY: ${{{{ needs.changes.outputs.{s_name}_mutants_why }}}}" in agg
          and '[ "$RESULT" = skipped ] ||' in agg and "GITHUB_STEP_SUMMARY" in agg,
          f"ci.yml: {s_name} mutants passes out of scope only with its shards skipped, and says why")
    steps = re.split(r"\n      - ", agg)
    after = steps[steps.index(next(x for x in steps if x.startswith("name: Is this change in the suite's scope?"))) + 1:]
    check(len(after) == 4 and all("if: steps.scope.outputs.skip != 'true'" in x for x in after),
          f"ci.yml: every later step of {s_name} mutants runs unless the suite is out of scope")
    check(f"{s_name}_mutants: ${{{{ steps.scope.outputs.{s_name}_mutants }}}}" in cj["changes"],
          f"ci.yml: which checks? exports {s_name}_mutants")
for name, block in cj.items():
    if name in ("changes", "node-mutants-shard", "signer-mutants-shard", "node-mutants", "signer-mutants"):
        continue
    check("_mutants ==" not in block and "_mutants_why" not in block, f"ci.yml: {name} does not read the suites' scope")
for m in re.finditer(r"needs\.changes\.outputs\.[a-z]+_mutants == 'false'", ci):
    before = ci[max(0, m.start() - 200):m.start()]
    check("(github.event_name == 'merge_group' || github.event_name == 'pull_request') && "
          "needs.changes.result == 'success' && " in before[-140:],
          "ci.yml: a suite is skipped by scope only in a merge group or a pull request (never nightly or dispatched)")
for f in sorted(os.listdir(WF)):
    if f != "ci.yml":
        check("_mutants ==" not in open(os.path.join(WF, f)).read(), f"{f}: never scoped (the nightly deep checks run every suite)")

print()
if failures:
    print(f"{len(failures)} FAILED")
    sys.exit(1)
print("all passed")
