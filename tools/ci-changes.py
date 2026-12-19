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
# tests/tools/test_ci_changes.py scans the ctest registrations and the
# scripts they run, and fails when a test reads a document missing here.
TEST_INPUTS = frozenset({"spec/journal.md", "spec/watchtower.md", "spec/messages.md", "spec/rules.md",
                         "spec/diagnostics.md"})


def classify_pr(changed):
    """The outputs for a pull request whose merge commit changes CHANGED."""
    if not changed:
        return full("empty change list")
    code = [p for p in changed if not DOCS.search(p)]
    if not code:
        return out("docs", "documents only", interface="false", tsan="false")
    areas, families = [], set()
    for p in code:
        if FULL.search(p):
            return full(f"{p} needs the full suite")
        row = next((r for r in AREAS if re.search(r[1], p)), None)
        if row is None:
            return full(f"{p} is in no area")
        if row[0] not in areas:
            areas.append(row[0])
        families.update(row[2].split("|"))
    tests = "^(" + "|".join(sorted(families)) + ")(_|$)"
    ui = "true" if families & {"program", "api"} else "false"
    tsan = "true" if {"chain", "program"} & set(areas) else "false"
    return out("targeted", "areas: " + ", ".join(areas), tests, ui, tsan)


def plain_document(p):
    return (bool(DOCS.search(p)) and bool(GROUP_KINDS.search(p)) and not FULL.search(p)
            and not GROUP_NEVER.search(p) and p not in TEST_INPUTS)


def classify_group(changed):
    """The outputs for a merge queue group that changes CHANGED: always the
    full mode; the heavy tier skips only when every file is a plain document."""
    if not changed:
        return full("empty change list")
    for p in changed:
        if not plain_document(p):
            return full(f"{p} is not a plain document: every job runs")
    return out("full", "merge group of documents only: the heavy tier skips", heavy="false")


def out(mode, why, tests="", interface="true", tsan="true", heavy="true"):
    return dict(mode=mode, why=why, tests=tests, interface=interface, tsan=tsan, heavy=heavy)


def full(why):
    return out("full", why)


def git(*a):
    return subprocess.run(["git", *a], check=True, capture_output=True, text=True).stdout


def changes(env):
    event = env.get("EVENT", "")
    if event == "pull_request":
        if env.get("FULL_CI") == "true":
            return full("labelled full-ci")
        try:
            # HEAD is refs/pull/N/merge: HEAD^1 the base, HEAD^2 the head.
            git("rev-parse", "--verify", "--quiet", "HEAD^2")
            # --no-renames: a file moved between areas counts in both.
            changed = git("diff", "--no-renames", "--name-only", "HEAD^1", "HEAD").splitlines()
        except Exception as e:
            print(f"::warning::could not list the pull request's changes ({e}): running every job")
            return full("no change list")
        print("changed files:\n  " + "\n  ".join(changed))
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
        return classify_group(changed)
    return full("not a pull request or merge group")


def main():
    try:
        o = changes(os.environ)
    except Exception as e:  # fail closed, whatever went wrong
        print(f"::warning::{e}: running every job")
        o = full("error")
    print(f"mode={o['mode']} ({o['why']})\ntests={o['tests']}\n"
          f"interface={o['interface']} tsan={o['tsan']} heavy={o['heavy']}")
    with open(os.environ["GITHUB_OUTPUT"], "a") as f:
        for k in ("mode", "tests", "interface", "tsan", "heavy"):
            f.write(f"{k}={o[k]}\n")


if __name__ == "__main__":
    sys.exit(main())
