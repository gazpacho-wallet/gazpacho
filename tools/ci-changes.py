#!/usr/bin/env python3
"""Which checks does this run need? The job "which checks?" of
.github/workflows/ci.yml runs this; docs/notes/ci.md, "Tiers".

    python3 -I tools/ci-changes.py

Reads EVENT (github.event_name), FULL_CI ("true" when the pull request is
labelled full-ci), and for a merge queue run BASE and HEAD_SHA (the group's
base_sha and head_sha). Writes to the file named by GITHUB_OUTPUT:

  mode       docs, targeted or full (pull requests only; anything else is full)
  tests      the ctest -R pattern of a targeted pull request
  interface  "true" when the browser job must run
  tsan       "true" when the ThreadSanitizer checks must run
  heavy      "false" only for a merge queue group whose every changed file is
             a plain document: the heavy tier then skips. "true" otherwise.
  node_mutants, signer_mutants
             "false" only for a merge queue group, or a pull request labelled
             full-ci, that changes no file the suite depends on (or only
             plain documents): the suite's shards skip and its required check
             passes, saying why. "true" otherwise.
  node_mutants_why, signer_mutants_why
             one line: why the suite runs or skips.

Path-scoped mutation suites (owner, 2026-12-18 and 2026-12-24;
docs/notes/ci.md, "Path-scoped mutation suites"): a suite runs when a
changed file is in its scope (tools/mutant-scope.json, derived from CMake's
target graph and the tools by tools/ci-mutant-scope.py and checked by CTest
ci_mutant_scope, plus what its mutant list targets); every suite runs when
any changed file is in MUTANT_RUN_ALL (the scoping code, imported code,
the core every area uses; ci.yml when its triggers or the suites' jobs
differ from the base's), or is in no
suite's scope and not listed as needed by none (fail closed: a new folder or
tool runs everything). tools/mutant-scope.json runs the suites whose entry
differs from the base's copy. CMake code runs a suite unless ci.yml's CMake
comparison clears it (cmake_check, cmake_base, cmake_head name the suites
and commits). A scope file or mutant list that cannot be read runs every
suite. The nightly run and a dispatch are never scoped.

Pull requests (owner, 2026-12-08): the changes of the merge commit HEAD
against its first parent. Merge groups (owner, 2026-12-18): BASE..HEAD.
Fails closed: a missing commit, a failed or empty diff, an unexpected HEAD
or any other error means mode full and heavy true; and the jobs that read
these outputs also run when this job failed. Standard library only.
"""
import os
import re
import subprocess
import sys

DOCS = re.compile(r"^(docs/|spec/|specs/)|\.md$")
# Always the full suite: build files, CI and its tools, shared
# headers, imported or vendored code, and the core every area uses.
FULL = re.compile(r"(^|/)CMakeLists\.txt$|\.cmake$|^\.github/|^tools/|(^|/)include/"
                  r"|(^|/)third_party/|^core/(superscalar|gazpacho|tree)/")
# One row per area: the paths, and the ctest name families its code
# reaches (a test runs when its name is FAMILY or starts FAMILY_).
# Derived from CMake's target graph with every #include followed:
# a family is listed when any of its tests builds or runs a file of
# the area. A path in no row means full. docs/notes/ci.md, "Targeted".
CORE = "funding|node|lobby|sim|rng|signing|round|journal|program|signer"
AREAS = [
    ("exit",    r"^(core/exit|tests/exit)/",                     "exit"),
    ("core",    r"^(core/(funding|node|lobby|signing)|sim|tests/(funding|node|lobby|signing|sim))/", CORE),
    ("signer",  r"^signer/",                                     "signer|program"),
    ("wallet",  r"^wallet/",                                     "wallet|signer|program"),
    ("chain",   r"^ports/chain/",                                "chain|wallet|signer|program"),
    ("net",     r"^(ports/net|tests/net)/",                      "net|api|funding|fuzz_tree|node|signer|signing|round|program"),
    ("storage", r"^(ports/storage|tests/journal)/",              "journal|storage|signer|program"),
    ("api",     r"^(ports/api|web|tests/api|tests/web)/",        "api|web|node|signer|program"),
    ("program", r"^(program|tests/program)/",                    "program|node|signer"),
    ("tree tests", r"^tests/tree/",                              "tree|fuzz_tree|exit|signer"),
]

# Merge groups only: a plain document is a DOCS path that is Markdown or
# HTML, outside anything FULL names (CI, tools, CMake, imported code), outside
# every tests/ and fuzz/ folder, and not one of the documents a ctest reads.
# Anything else (a script or C file under docs/, a vector, a test's README)
# runs the heavy tier.
GROUP_KINDS = re.compile(r"\.(md|html)$")
GROUP_NEVER = re.compile(r"(^|/)tests?/|^fuzz/")
# The documents a ctest test reads (so a heavy job's ctest reads them too):
#   spec/journal.md      journal_record_codes, journal_codes_unique
#   spec/watchtower.md   tower_wire_spec
#   spec/messages.md     signer_vectors (tools/signer-vectors.py)
#   spec/rules.md        rules_check, rules_explain_check (tools/gen-rules.py,
#                        check-rules.py, check-explain.py)
#   spec/diagnostics.md  diag_check_schema (tests/program/diag_schema.py)
#   docs/design-2026-12/THREAT-MODEL-2.md
#                        hostile_cases_listed (tools/check-hostile-cases.py)
#   docs/design-2026-12/PRESIGN-MAP.md
#                        presign_model (tests/tools/test_presign.py)
#   docs/AFTER-1.0.md    afterlist_check (tests/tools/test_afterlist.py)
# tests/tools/test_ci_changes.py scans the ctest registrations and the
# scripts they run, and fails when a test reads a document missing here.
# (tests/hostile/expected-red.txt, which the same check reads, is under a
# tests/ folder, so it is never a plain document.)
TEST_INPUTS = frozenset({"spec/journal.md", "spec/watchtower.md", "spec/messages.md", "spec/rules.md",
                         "spec/diagnostics.md", "docs/design-2026-12/THREAT-MODEL-2.md",
                         "docs/design-2026-12/PRESIGN-MAP.md",
                         "docs/AFTER-1.0.md"})
# The hostile suite (THREAT-MODEL-2 5; docs/TESTING.md, the hostile-first
# rule): its cheap checks run in every targeted pull request, whatever the
# area; a change to the suite's own files (its cases, its list of expected
# reds, its scripts) is never "documents only" and runs every hostile test
# but the slow ones; and an area whose tests run the program (family
# program) also runs the hostile cases, which drive the program.
HOSTILE_CHEAP = ("hostile_cases_listed", "hostile_claim_oracle", "hostile_hh12_withheld_fulfil")
HOSTILE_PATHS = re.compile(r"^(tests/hostile/|docs/design-2026-12/THREAT-MODEL-2\.md$)")


def classify_pr(changed):
    """The outputs for a pull request whose merge commit changes CHANGED."""
    if not changed:
        return full("empty change list")
    code = [p for p in changed if not DOCS.search(p) or HOSTILE_PATHS.search(p)]
    if not code:
        return out("docs", "documents only", interface="false", tsan="false")
    areas, families = [], set()
    for p in code:
        if FULL.search(p):
            return full(f"{p} needs the full suite")
        if HOSTILE_PATHS.search(p):
            if "hostile" not in areas:
                areas.append("hostile")
            families.add("hostile")
            continue
        row = next((r for r in AREAS if re.search(r[1], p)), None)
        if row is None:
            return full(f"{p} is in no area")
        if row[0] not in areas:
            areas.append(row[0])
        families.update(row[2].split("|"))
    ui = "true" if families & {"program", "api"} else "false"
    if "program" in families:
        families.add("hostile")
    families.update(HOSTILE_CHEAP)
    tests = "^(" + "|".join(sorted(families)) + ")(_|$)"
    tsan = "true" if {"chain", "program"} & set(areas) else "false"
    return out("targeted", "areas: " + ", ".join(areas), tests, ui, tsan)


def plain_document(p):
    return (bool(DOCS.search(p)) and bool(GROUP_KINDS.search(p)) and not FULL.search(p)
            and not GROUP_NEVER.search(p) and p not in TEST_INPUTS)


def classify_group(changed, root=None, base_scope=None, base_ci=None):
    """The outputs for a merge queue group that changes CHANGED: always the
    full mode; the heavy tier skips only when every file is a plain document;
    each mutation suite runs only when a changed file is in its scope (the
    scope read from the tree at ROOT, default this tool's own tree)."""
    if not changed:
        return full("empty change list")
    for p in changed:
        if not plain_document(p):
            o = full(f"{p} is not a plain document: every job runs")
            o.update(mutant_suites(changed, root, base_scope, base_ci))
            return o
    why = "merge group of documents only: the heavy tier skips"
    o = out("full", why, heavy="false")
    for s in SUITES:
        o[s + "_mutants"], o[s + "_mutants_why"] = "false", why
    return o


# Path-scoped mutation suites: the suites, each with its mutant list.
SUITES = {"node": "tests/node/mutants.txt", "signer": "signer/tests/mutants.txt"}
# Any of these runs every suite: CMake code (a CMakeLists.txt anywhere can
# change any target), the CI file that runs the suites and the build action,
# the scoping itself (this classifier, tools/ci-mutant-scope.py and
# tools/mutant-scope.json), and vendored or imported code and the core every
# area uses (and a .gitattributes, which can change the files checked out).
# Not here, since 2026-12-24: a header under an include/ folder
# (each suite's scope holds every folder under its targets' include
# folders, derived), any other file of .github/ (no other workflow, template
# or CODEOWNERS changes what ci.yml's suite jobs run), and the other tools/
# files (each suite's scope names the tools/ files its run depends on, file
# by file; tools/ci-mutant-scope.py derives them). A mutant list runs its own
# suite (its folders are in that suite's scope). A document a ctest reads is
# not here either: the mutation tools run test programs and the signer tool's
# Python tests, none of which reads one; it still runs the heavy tier.
MUTANT_RUN_ALL = re.compile(r"(^|/)CMakeLists\.txt$|\.cmake$|(^|/)\.gitattributes$"
                            r"|^\.github/workflows/ci\.yml$"
                            r"|^tools/(ci-changes\.py|ci-mutant-scope\.py|mutant-scope\.json)$"
                            r"|(^|/)third_party/|^core/(superscalar|gazpacho|tree)/")
# CMake code (since 2026-12-24): run every suite, unless "which mutation suites a CMake change reaches"
# (ci.yml, tools/ci-mutant-scope.py cmake-diff) finds the suite's build the same at both commits. A CMake
# file that also matches the rest of MUTANT_RUN_ALL (under third_party/, core/tree/, ...) runs every suite.
CMAKE = re.compile(r"(^|/)CMakeLists\.txt$|\.cmake$")
MUTANT_RUN_ALL_NOT_CMAKE = re.compile(r"(^|/)\.gitattributes$"
                                      r"|^\.github/workflows/ci\.yml$"
                                      r"|^tools/(ci-changes\.py|ci-mutant-scope\.py|mutant-scope\.json)$"
                                      r"|(^|/)third_party/|^core/(superscalar|gazpacho|tree)/")


def mutant_run_all(p):
    """P runs every suite, or (CMake code) every suite whose build the CMake comparison finds changed."""
    return bool(MUTANT_RUN_ALL.search(p))


def cmake_only(p):
    """P is CMake code and nothing else of MUTANT_RUN_ALL: the CMake comparison may clear it."""
    return bool(CMAKE.search(p)) and not MUTANT_RUN_ALL_NOT_CMAKE.search(p)


def folder(p):
    d = os.path.dirname(p)
    return d + "/" if d else ""


def _load_scope(root=None):
    import json
    root = root or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    with open(os.path.join(root, "tools", "mutant-scope.json"), encoding="utf-8") as f:
        return json.load(f)


def suite_scopes(root=None):
    """({suite: {"folders": set, "files": set}}, {"folders": set, "files": set}) from
    tools/mutant-scope.json, each suite's scope with the targets of its mutant list (and its folder) added:
    the target's folder, or for a tools/ target the file itself. Raises on anything unreadable, missing or
    empty."""
    import json
    root = root or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    with open(os.path.join(root, "tools", "mutant-scope.json"), encoding="utf-8") as f:
        data = json.load(f)
    sys.path.insert(0, os.path.join(root, "tools"))
    try:
        import mutant_lists
    finally:
        sys.path.pop(0)
    scopes = {}
    for s, lst in SUITES.items():
        folders = set(data["suites"][s]["folders"])
        files = set(data["suites"][s]["files"])
        if not folders:
            raise ValueError(f"{s}: an empty scope")
        folders |= {folder(lst), lst[:-len(".txt")] + ".d/"}
        n = 0
        try:
            for _, line in mutant_lists.lines(os.path.join(root, lst)):
                parts = line.rstrip("\n").split("\t")
                if line.strip() and not line.startswith("#") and len(parts) in (4, 5):
                    if parts[1].startswith("tools/"):
                        files.add(parts[1])
                    else:
                        folders.add(folder(parts[1]))
                    n += 1
        except SystemExit as e:   # the loader refuses a stray file in a list's folder
            raise ValueError(str(e))
        if n == 0:
            raise ValueError(f"{lst}: no mutants")
        scopes[s] = {"folders": folders, "files": files}
    none = {"folders": set(data["none"]["folders"]), "files": set(data["none"]["files"])}
    if not none["folders"]:
        raise ValueError("an empty none list")
    return scopes, none


def in_scope(p, sc):
    """tools/ is matched file by file; anything else by its folder (that folder only), or as a file."""
    if p.startswith("tools/"):
        return p in sc["files"]
    return folder(p) in sc["folders"] or p in sc["files"]


def needs_none(p, none):
    """P is known to need no suite: a document (docs/, spec/, specs/, *.md), a file of .github/ other than
    those that run every suite, a tools/ file listed under none, or a file of a folder listed under none."""
    if DOCS.search(p) or p.startswith(".github/"):
        return True
    if p.startswith("tools/"):
        return p in none["files"]
    return folder(p) in none["folders"]


SCOPE_FILE = "tools/mutant-scope.json"
CI_FILE = ".github/workflows/ci.yml"
# The jobs of ci.yml a mutation suite's verdict depends on: the classifier, the CMake comparison, the
# shards and the required aggregators. The shards install their own packages and use no local action.
MUTANT_JOBS = ("changes", "mutant-cmake", "node-mutants-shard", "signer-mutants-shard", "node-mutants",
               "signer-mutants")
# A YAML anchor (an alias needs one): "key: &name", "- &name" or "&name" opening a value line. A shell
# line in a run: block that looks like one also counts (every suite runs: fail closed).
YAML_ANCHOR = re.compile(r"^\s*(?:-\s+)?(?:[\w\"'.-]+:\s+)?&[\w.-]+(?:\s|$)")


def ci_mutant_part(text):
    """{part: text} of ci.yml: everything before its jobs (triggers, permissions, concurrency, env), and
    each job of MUTANT_JOBS, as written (comments included). Raises when a part is missing or the file
    uses YAML anchors or aliases (a job could then take text from elsewhere)."""
    lines = text.split("\n")
    if any(YAML_ANCHOR.search(x) for x in lines):
        raise ValueError("ci.yml uses a YAML anchor or alias")
    if "jobs:" not in lines:
        raise ValueError("ci.yml has no jobs: line")
    k = lines.index("jobs:")
    parts, name = {"(before jobs)": "\n".join(lines[:k])}, None
    for x in lines[k + 1:]:
        m = re.match(r"^  ([A-Za-z0-9_-]+):\s*$", x)
        if m:
            name = m.group(1)
            if name in parts:
                raise ValueError(f"ci.yml names the job {name} twice")
            parts[name] = []
        elif name is not None:
            parts[name].append(x)
    out = {"(before jobs)": parts["(before jobs)"]}
    for j in MUTANT_JOBS:
        if j not in parts:
            raise ValueError(f"ci.yml has no job {j}")
        out[j] = "\n".join(parts[j])
    return out


def mutant_suites(changed, root=None, base_scope=None, base_ci=None):
    """{SUITE_mutants, SUITE_mutants_why} for a change of the files CHANGED (a merge group not of plain
    documents only, or a pull request labelled full-ci). Fails closed: every suite runs on any error, and
    when a changed file is in no suite's scope and not known to need none (a new folder, a new tool)."""
    o = {"cmake_check": ""}

    def every(why):
        for s in SUITES:
            o[s + "_mutants"], o[s + "_mutants_why"] = "true", why
        o["cmake_check"] = ""
        return o
    if not changed:
        return every("no change list")
    # The scope file itself (since 2026-12-24): a suite runs when its own entry differs from the base's
    # copy (BASE_SCOPE(), the parsed file at the base); CTest ci_mutant_scope, in the same run, fails a
    # scope file that is not the derivation's. No base copy: every suite runs.
    scope_changed = []
    if SCOPE_FILE in changed:
        try:
            if base_scope is None:
                raise ValueError("no base to compare with")
            old = base_scope()
            new = _load_scope(root)
            scope_changed = [s for s in SUITES if old["suites"][s] != new["suites"][s]]
        except Exception as e:
            return every(f"{SCOPE_FILE} changed and its base copy could not be compared ({e}): every suite runs")
        changed = [p for p in changed if p != SCOPE_FILE]
    # ci.yml (since 2026-12-24): every suite runs when the part before its jobs or one of MUTANT_JOBS
    # differs from the base's copy (BASE_CI(), its text); a change to other jobs runs none. No base copy, a
    # part missing, or a YAML anchor: every suite runs.
    if CI_FILE in changed:
        try:
            if base_ci is None:
                raise ValueError("no base to compare with")
            r = root or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
            with open(os.path.join(r, CI_FILE), encoding="utf-8") as f:
                new = ci_mutant_part(f.read())
            old = ci_mutant_part(base_ci())
        except Exception as e:
            return every(f"{CI_FILE} changed and could not be compared with its base copy ({e}): every suite runs")
        moved = [k for k in new if new[k] != old[k]]
        if moved:
            return every(f"{CI_FILE} changes {moved[0]}, which the mutation suites run through: every suite runs")
        changed = [p for p in changed if p != CI_FILE]
    hit = next((p for p in changed if mutant_run_all(p) and not cmake_only(p)), None)
    if hit is not None:
        return every(f"{hit} can change every mutation suite")
    cmake = [p for p in changed if cmake_only(p)]
    changed = [p for p in changed if not cmake_only(p)]
    try:
        scopes, none = suite_scopes(root)
    except Exception as e:
        return every(f"the suites' scope could not be read ({e})")
    lost = next((p for p in changed
                 if not any(in_scope(p, scopes[s]) for s in SUITES) and not needs_none(p, none)), None)
    if lost is not None:
        return every(f"{lost} is in no suite's scope and not listed as needed by none "
                     "(tools/mutant-scope.json): every suite runs")
    check = []
    for s in SUITES:
        mine = [p for p in changed if in_scope(p, scopes[s])]
        if s in scope_changed:
            mine = [SCOPE_FILE + " (its entry changed)"] + mine
        if mine:
            more = f" and {len(mine) - 1} more" if len(mine) > 1 else ""
            o[s + "_mutants"], o[s + "_mutants_why"] = "true", f"{mine[0]}{more} in its scope"
        elif cmake:
            # Runs unless the CMake comparison clears it (its job fails or is skipped: it runs).
            more = f" and {len(cmake) - 1} more" if len(cmake) > 1 else ""
            o[s + "_mutants"] = "true"
            o[s + "_mutants_why"] = (f"only CMake code ({cmake[0]}{more}) can reach it, none of the other "
                                     f"{len(changed)} changed files is in its scope: runs unless its build is the "
                                     "same at both commits")
            check.append(s)
        else:
            o[s + "_mutants"] = "false"
            o[s + "_mutants_why"] = (f"none of the {len(changed)} changed files is in its scope "
                                     f"({len(scopes[s]['folders'])} folders and {len(scopes[s]['files'])} files: "
                                     "tools/mutant-scope.json and its mutant list's files)")
    o["cmake_check"] = ",".join(check)
    return o


def out(mode, why, tests="", interface="true", tsan="true", heavy="true"):
    o = dict(mode=mode, why=why, tests=tests, interface=interface, tsan=tsan, heavy=heavy)
    for s in SUITES:
        o[s + "_mutants"], o[s + "_mutants_why"] = "true", "not scoped: " + why
    o["cmake_check"], o["cmake_base"], o["cmake_head"] = "", "", ""
    return o


def full(why):
    return out("full", why)


def git(*a):
    return subprocess.run(["git", *a], check=True, capture_output=True, text=True).stdout


def json_at(rev):
    """tools/mutant-scope.json as committed at REV (raises if absent or unreadable)."""
    import json
    return json.loads(git("show", f"{rev}:{SCOPE_FILE}"))


def changes(env):
    event = env.get("EVENT", "")
    if event == "pull_request":
        try:
            # HEAD is refs/pull/N/merge: HEAD^1 the base, HEAD^2 the head.
            git("rev-parse", "--verify", "--quiet", "HEAD^2")
            # --no-renames: a file moved between areas counts in both.
            changed = git("diff", "--no-renames", "--name-only", "HEAD^1", "HEAD").splitlines()
        except Exception as e:
            print(f"::warning::could not list the pull request's changes ({e}): running every job")
            return full("no change list")
        print("changed files:\n  " + "\n  ".join(changed))
        if env.get("FULL_CI") == "true":
            # Labelled full-ci: every job and the heavy tier, and each mutation suite only when the change
            # reaches it, as in the merge queue (the same rule, so the queue never runs less than this).
            o = full("labelled full-ci")
            o.update(mutant_suites(changed, base_scope=lambda: json_at("HEAD^1"),
                                   base_ci=lambda: git("show", f"HEAD^1:{CI_FILE}")))
            if o["cmake_check"]:
                o["cmake_base"] = git("rev-parse", "--verify", "HEAD^1^{commit}").strip()
                o["cmake_head"] = git("rev-parse", "--verify", "HEAD^{commit}").strip()
            return o
        return classify_pr(changed)
    if event == "merge_group":
        base, head = env.get("BASE", ""), env.get("HEAD_SHA", "")
        try:
            if not re.fullmatch(r"[0-9a-f]{40}", base) or not re.fullmatch(r"[0-9a-f]{40}", head):
                raise ValueError(f"base {base!r} or head {head!r} is not a commit id")
            at = git("rev-parse", "--verify", "HEAD^{commit}").strip()
            if at != head:
                raise ValueError(f"checked out {at}, not the group's head {head}")
            git("cat-file", "-e", base + "^{commit}")
            changed = git("diff", "--no-renames", "--name-only", base, head).splitlines()
        except Exception as e:
            print(f"::warning::could not list the merge group's changes ({e}): running every job")
            return full("no change list")
        print("changed files:\n  " + "\n  ".join(changed))
        o = classify_group(changed, base_scope=lambda: json_at(base), base_ci=lambda: git("show", f"{base}:{CI_FILE}"))
        if o.get("cmake_check"):
            o["cmake_base"], o["cmake_head"] = base, head
        return o
    return full("not a pull request or merge group")


def main():
    try:
        o = changes(os.environ)
    except Exception as e:  # fail closed, whatever went wrong
        print(f"::warning::{e}: running every job")
        o = full("error")
    keys = ["mode", "tests", "interface", "tsan", "heavy"]
    for s in SUITES:
        keys += [s + "_mutants", s + "_mutants_why"]
    keys += ["cmake_check", "cmake_base", "cmake_head"]
    if not o.get("cmake_check") or not re.fullmatch(r"[0-9a-f]{40}", o.get("cmake_base", "")) \
            or not re.fullmatch(r"[0-9a-f]{40}", o.get("cmake_head", "")):
        o["cmake_check"], o["cmake_base"], o["cmake_head"] = "", "", ""   # no comparison: the suites run
    print(f"cmake_check={o['cmake_check']} base={o['cmake_base']} head={o['cmake_head']}")
    print(f"mode={o['mode']} ({o['why']})\ntests={o['tests']}\n"
          f"interface={o['interface']} tsan={o['tsan']} heavy={o['heavy']}")
    for s in SUITES:
        print(f"{s} mutants: {o[s + '_mutants']} ({o[s + '_mutants_why']})")
    with open(os.environ["GITHUB_OUTPUT"], "a") as f:
        for k in keys:
            f.write(f"{k}={' '.join(str(o[k]).split())}\n")


if __name__ == "__main__":
    sys.exit(main())
