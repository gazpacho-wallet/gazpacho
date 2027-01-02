#!/usr/bin/env python3
"""Fail when a change touches CI or the hostile suite's guards unless its exact head commit was reviewed.

Any pull request can rewrite the CI it is tested by: a workflow, the build
action, a CTestCustom file or the hostile check itself (review B of #358,
re-check 4, M-R6: one edit to .github/actions/gz-build/action.yml silenced
HH-12 with CI green). No check inside the tree can refuse that, because the
change edits the check's own surroundings. So such a change needs a human
read of the CI change itself, and this check makes that read required: it
fails unless the pull request's current head commit carries the commit
status ci-change-reviewed with state success, which the coordinator sets on
that exact commit only after both reviewers have checked it for tampering
(docs/TESTING.md, "CI changes"; CONTRIBUTING.md):

    gh api repos/OWNER/REPO/statuses/SHA -f state=success -f context=ci-change-reviewed

The approval is bound to the commit, not to a time. Rounds 5 and 6 bound a
label to the time the head arrived; reviews of #358 beat that each round
(M-R7, R6-M1, M-R8, R6-M2: a force-push back to an ancestor, the label,
then a fast-forward back to the unreviewed child kept an old arrival time).
A commit status belongs to one commit (SHA), so any other head, older or
newer, reached by any push, has no status of its own and is refused. A head
that is exactly a commit the reviewers approved passes, whatever pushes came
between: its content is the content they read. The label of that name is
not read: it is at most a marker for people.

The status counts when the latest status of the context ci-change-reviewed
on the head commit (the highest id) has state success and was not set by a
bot (a pull request's own workflow token sets statuses as
github-actions[bot]; the coordinator sets them as a user). A later status of
the context with another state (failure, error, pending) withdraws the
approval.

The guarded paths (PROTECTED below):
  - everything under .github/ (workflows, the build action, CODEOWNERS);
  - any CTestCustom file, anywhere;
  - the triage of mutants in signing and key-handling code, and what reads
    and honours it (review A of #383, H1: one unreviewed "# harmless" line
    turned a signing survivor green): the guarded allow list
    tools/mutant-triage-allowed.txt, the triage files
    tools/signing-mutants.d/, tools/mutants-s5s6.d/harmless.txt and
    tests/program/keys_mutants.d/harmless.txt, tools/mutant_lists.py,
    tools/check-mutant-lists.py, the runners tools/signing-mutants.py,
    tools/mutate-signer.py, tools/mutate-keys.py and tools/mutate-s5s6.py,
    tools/deep-checks.py (which counts their survivors), and the tests of
    the triage code (tests/tools/test_mutant_lists.py,
    tests/tools/test_check_mutant_lists.py);
  - the hostile manifest, the list of expected reds, the claim oracle and
    the coverage check (tests/hostile/ctest-manifest.json,
    tests/hostile/expected-red.txt, tests/hostile/hh_claim.py,
    tools/check-hostile-cases.py);
  - what decides which checks a run needs: tools/ci-changes.py, the scope
    file tools/mutant-scope.json, tools/mutant_lists.py (which it reads),
    tools/ci-mutant-scope.py (the scope file's check) and
    tests/tools/test_ci_changes.py; and the red-nightly alarm
    (tools/nightly-alarm.py, tests/tools/test_ci_cancel_alarm.py); and
    whether main is checked again tonight (tools/ci-night.py,
    tests/tools/test_ci_night.py);
  - the test of the shared third-party sources every build is made from
    (.github/actions/ci-sources): tests/tools/test_ci_sources.py;
  - the handbook's gate and its refresh: tools/check-handbook.py (what the
    required job "handbook up to date" fails on, by event, and who may
    change the committed page), tools/refresh-handbook.sh (the one script a
    workflow runs with a token that may push a branch) and their test,
    tests/tools/test_build_handbook.py;
  - how CI splits its tests and mutants into shards and checks that each
    ran once: tools/ctest-shard.py, tools/time_shards.py, the weight files
    tools/ctest-weights-*.json, tools/msan-shard.py, tools/msan-weights.json,
    tools/ci-valgrind.py, tools/valgrind-tests.py,
    tools/valgrind-weights.json, tools/mutate-node.py,
    tools/node-mutant-weights.json, tools/mutate-signer.py,
    tools/signer-mutant-weights.json; which deep checks and mutants a run
    picks: tools/deep-checks.py, tools/regtest-weights.json; how long and on what the fuzzers run:
    tools/run-fuzz.sh; the node version every regtest run needs:
    tools/core-floor.py; and the tests of these tools (test_ctest_shards,
    test_msan_shards, test_memcheck_shards, test_node_mutant_shards,
    test_signer_mutant_shards, test_deep_checks_*, test_core_floor);
  - this check and its test.
The list is derived from the workflows, and its test keeps it so: every
file under tools/, and every .json or .txt data file, that a file under
.github/ names outside a comment, and every file under tools/ that a
guarded tool imports or names, must be guarded or be listed in the test's
DECIDES_NOTHING table with the reason it decides nothing about which jobs
or tests run, how they are split, or with what limits (a check that is
itself the test, a test's data, a report). The table lives in the guarded
test, so adding to it is a CI change too.
A rename counts by its old path and by its new one.

In CI (job "no addresses or local paths" of ci.yml, a required check):

    python3 -I tools/check-ci-change-label.py --github

reads the event from GITHUB_EVENT_NAME and GITHUB_EVENT_PATH and the rest
through the GitHub API with the job's read-only token (GH_TOKEN):
  - pull_request: the pull request's current head commit, which must be the
    commit this run tests (the event's head; else a newer run decides), its
    changed files (and the count GitHub gives, which must match), and the
    commit statuses of its head commit;
  - merge_group: the group's changed files (git diff --no-renames between
    the queue's base_sha, fetched beforehand, and HEAD), the pull requests
    in the group (the one the queue's head ref names, and every commit
    between base and head whose first line is "Merge pull request #N ..."
    or ends "(#N)"), and each one's files and its head commit's statuses as
    above. Every guarded file in the group's diff must be among the guarded
    files of an approved pull request of the group;
  - any other event (schedule, workflow_dispatch): nothing to guard.
Every lookup that fails, is truncated, or cannot be matched fails closed.

Offline, for tests and by hand:

    python3 -I tools/check-ci-change-label.py --files LIST [--head SHA] [--reviewed SHA ...]

LIST holds one changed path a line; --reviewed names a commit that carries
the approval. Exit 0: allowed; 1: refused (one line per reason); 2: usage.
Standard library only. (The file keeps its round-5 name, so its guarded
path and its CODEOWNERS line stay the same.)
"""
import json
import os
import re
import subprocess
import sys
import urllib.error
import urllib.request

CONTEXT = "ci-change-reviewed"
PROTECTED = (
    (re.compile(r"^\.github/"), "CI (.github/)"),
    (re.compile(r"(^|/)CTestCustom[^/]*$"), "a CTestCustom file"),
    (re.compile(r"^tests/hostile/(ctest-manifest\.json|expected-red\.txt|hh_claim\.py)$"),
     "the hostile suite's manifest, expected reds or claim oracle"),
    (re.compile(r"^tools/check-hostile-cases\.py$"), "the hostile coverage check"),
    # What decides which checks a run needs (job "which checks?" of ci.yml runs the head's own copy), the
    # scope file and the code it reads, the check of that file, and the red-nightly alarm (review C of
    # #402, M2): a change to them is a change to CI.
    (re.compile(r"^(tools/(ci-changes\.py|mutant-scope\.json|mutant_lists\.py|ci-mutant-scope\.py"
                r"|nightly-alarm\.py|ci-night\.py)|tests/tools/(test_ci_changes|test_ci_cancel_alarm|test_ci_sources|test_ci_night)\.py)$"),
     "what decides which checks run (tools/ci-changes.py, its scope file, tools/ci-night.py and their tests) or the nightly alarm"),
    # The handbook's gate and its refresh (#405): the check decides, by event, what the required job
    # "handbook up to date" fails on and who may change the committed page; the refresh script is what the
    # one workflow job with a token that may push runs. The generator they both run
    # (tools/build-handbook.py) is what is tested, and is listed in the test's table.
    (re.compile(r"^(tools/(check-handbook\.py|refresh-handbook\.sh)|tests/tools/test_build_handbook\.py)$"),
     "the handbook's gate (tools/check-handbook.py), its refresh (tools/refresh-handbook.sh) or their test"),
    # How CI splits its tests and mutants into shards (and checks that every shard ran once), what it reads
    # to do so, which deep checks and mutants a run picks, how long the fuzzers run, and the node version
    # every regtest run needs; each with its test (rev402d and rev402e of #402, M1). The list is derived
    # from the workflows: tests/tools/test_check_ci_change_label.py fails when a workflow, or a tool
    # guarded here, runs or reads a file under tools/ (or a .json or .txt data file) that is neither
    # guarded nor named there as one that decides nothing about what runs.
    (re.compile(r"^(tools/(ctest-shard\.py|time_shards\.py|ctest-weights-[\w-]+\.json|msan-shard\.py"
                r"|msan-weights\.json|ci-valgrind\.py|valgrind-tests\.py|valgrind-weights\.json|deep-checks\.py|regtest-weights\.json"
                r"|mutate-node\.py|mutate-signer\.py|node-mutant-weights\.json|signer-mutant-weights\.json"
                r"|run-fuzz\.sh|core-floor\.py)"
                r"|tests/tools/(test_ctest_shards|test_msan_shards|test_memcheck_shards|test_node_mutant_shards"
                r"|test_signer_mutant_shards|test_deep_checks_[a-z_]+|test_core_floor)\.py)$"),
     "how CI shards its tests and mutants, picks deep checks, bounds the fuzzers or the node version"),
    (re.compile(r"^(tools/check-ci-change-label\.py|tests/tools/test_check_ci_change_label\.py)$"),
     "this check"),
    # The triage of mutants in signing and key-handling code, and what reads and honours it (review A of #383,
    # H1): a survivor of these runners is triaged only by a reasoned line with a row in the guarded allow list
    # (tools/mutant_lists.py, GUARDED), so the list, the triage files, the code that applies them and its tests
    # change only under this review.
    (re.compile(r"^(tools/(mutant-triage-allowed\.txt|mutant_lists\.py|check-mutant-lists\.py|signing-mutants\.py"
                r"|signing-mutants\.d/[^/]+|mutants-s5s6\.d/harmless\.txt|mutate-signer\.py|mutate-keys\.py"
                r"|mutate-s5s6\.py|deep-checks\.py)"
                r"|tests/program/keys_mutants\.d/harmless\.txt"
                r"|tests/tools/(test_mutant_lists|test_check_mutant_lists)\.py)$"),
     "the triage of signing and key-handling mutants (the guarded allow list, its triage files, or the code that "
     "reads and honours them)"),
)
API = "https://api.github.com"
SHOWN = 20


def guarded(path):
    """Why PATH is guarded, or None."""
    for rx, why in PROTECTED:
        if rx.search(path):
            return why
    return None


def approval(sha, statuses):
    """Whether the commit SHA is approved, from its commit statuses (any
    order, any context): (True, None) or (False, why)."""
    mine = [x for x in statuses if x.get("context") == CONTEXT]
    if not mine:
        return False, "its head commit %s carries no commit status %s" % (sha, CONTEXT)
    last = max(mine, key=lambda x: int(x["id"]))
    who = last.get("creator") or {}
    if last.get("state") != "success":
        return False, ("the latest status %s of its head commit %s is %s, not success"
                       % (CONTEXT, sha, last.get("state")))
    if who.get("type") != "User" or str(who.get("login", "")).endswith("[bot]"):
        return False, ("the status %s of its head commit %s was set by %s, not by a person: a workflow's token "
                       "cannot approve" % (CONTEXT, sha, who.get("login")))
    return True, None


def pr_errors(pr):
    """Errors for one pull request: a dict with number, files (every path,
    old and new names), head (its head commit) and approved (the result of
    approval() for that commit)."""
    hits = sorted({p for p in pr["files"] if guarded(p)})
    if not hits:
        return []
    what = "; ".join("%s (%s)" % (p, guarded(p)) for p in hits[:SHOWN])
    if len(hits) > SHOWN:
        what += "; and %d more" % (len(hits) - SHOWN)
    ok, why = pr["approved"]
    if ok:
        return []
    return ["pull request #%s changes CI or the hostile suite's guards, and %s: %s. The coordinator sets the status "
            "%s=success on that exact commit only after both reviewers have checked it; any other commit, older or "
            "newer, needs its own (docs/TESTING.md, \"CI changes\")" % (pr["number"], why, what, CONTEXT)]


def group_errors(changed, prs):
    """Errors for a merge group whose diff changes CHANGED and which holds
    the pull requests PRS (as for pr_errors)."""
    errs = []
    for pr in prs:
        errs += pr_errors(pr)
    covered = set()
    for pr in prs:
        if pr["approved"][0]:
            covered |= {p for p in pr["files"] if guarded(p)}
    for p in sorted({p for p in changed if guarded(p)}):
        if p not in covered:
            errs.append("merge group: %s (%s) is changed, and no approved pull request of the group (%s) changes it"
                        % (p, guarded(p), ", ".join("#%s" % pr["number"] for pr in prs) or "none found"))
    return errs


class Api:
    """GET requests to the GitHub API with the job's token."""

    def __init__(self, repo, token):
        self.repo, self.token = repo, token

    def get(self, path):
        url = path if path.startswith("https://") else "%s/repos/%s/%s" % (API, self.repo, path)
        req = urllib.request.Request(url, headers={"Accept": "application/vnd.github+json",
                                                   "Authorization": "Bearer " + self.token,
                                                   "X-GitHub-Api-Version": "2022-11-28",
                                                   "User-Agent": "ci-change-label-check"})
        with urllib.request.urlopen(req, timeout=60) as r:
            return json.load(r)

    def pages(self, path, key=None, limit=40):
        """Every item of a paginated list (100 a page)."""
        out, sep = [], "&" if "?" in path else "?"
        for n in range(1, limit + 1):
            page = self.get("%s%sper_page=100&page=%d" % (path, sep, n))
            items = page[key] if key else page
            out += items
            if len(items) < 100:
                return out
        raise RuntimeError("%s: more than %d pages" % (path, limit))


def pr_record(api, number, sha=None):
    """What pr_errors needs, read through the API. SHA: the commit this run
    tests, which must still be the pull request's head (None: any)."""
    pr = api.get("pulls/%d" % number)
    head = pr["head"]["sha"]
    if not re.fullmatch(r"[0-9a-f]{40}", head or ""):
        raise RuntimeError("pull request #%d: head commit %r" % (number, head))
    files = api.pages("pulls/%d/files" % number)
    if len(files) != pr["changed_files"]:
        raise RuntimeError("pull request #%d: GitHub lists %d of its %d changed files"
                           % (number, len(files), pr["changed_files"]))
    paths = set()
    for f in files:
        paths.add(f["filename"])
        if f.get("previous_filename"):
            paths.add(f["previous_filename"])
    rec = {"number": number, "files": sorted(paths), "head": head, "approved": (False, "nothing read")}
    if any(guarded(p) for p in paths):
        if sha is not None and sha != head:
            rec["approved"] = (False, "this run tests %s but its head is now %s (the head's own run decides)"
                               % (sha, head))
        else:
            rec["approved"] = approval(head, api.pages("commits/%s/statuses" % head))
    return rec


def group_prs(api, event, base, head):
    """The pull requests of a merge group: the one its head ref names and
    each commit between base and head whose first line is "Merge pull
    request #N ..." or ends "(#N)"."""
    nums = set()
    m = re.match(r"^refs/heads/gh-readonly-queue/.+/pr-([0-9]+)-[0-9a-f]+$", event.get("head_ref") or "")
    if m:
        nums.add(int(m.group(1)))
    cmp = api.get("compare/%s...%s" % (base, head))
    if cmp["total_commits"] != len(cmp["commits"]):
        raise RuntimeError("merge group: GitHub lists %d of its %d commits" % (len(cmp["commits"]),
                                                                              cmp["total_commits"]))
    for c in cmp["commits"]:
        first = c["commit"]["message"].split("\n", 1)[0]
        m = re.match(r"^Merge pull request #([0-9]+) ", first) or re.search(r"\(#([0-9]+)\)$", first)
        if m:
            nums.add(int(m.group(1)))
    return sorted(nums)


def git_changed(base, head="HEAD"):
    out = subprocess.run(["git", "diff", "--name-only", "--no-renames", base, head], capture_output=True,
                         text=True, check=True).stdout
    return [x for x in out.splitlines() if x]


def github_errors(name, event, api, changed=git_changed):
    """Errors for the CI event NAME with payload EVENT."""
    if name in ("pull_request", "pull_request_target"):
        ev = event["pull_request"]
        return pr_errors(pr_record(api, int(ev["number"]), ev["head"]["sha"]))
    if name == "merge_group":
        mg = event["merge_group"]
        files = changed(mg["base_sha"], mg["head_sha"])
        if not files:
            raise RuntimeError("merge group: empty diff between %s and %s" % (mg["base_sha"], mg["head_sha"]))
        if not any(guarded(p) for p in files):
            return []
        nums = group_prs(api, mg, mg["base_sha"], mg["head_sha"])
        return group_errors(files, [pr_record(api, n) for n in nums])
    print("%s: no pull request to guard" % name)
    return []


def main(argv):
    if argv[:1] == ["--github"] and len(argv) == 1:
        name = os.environ.get("GITHUB_EVENT_NAME", "")
        try:
            with open(os.environ["GITHUB_EVENT_PATH"], encoding="utf-8") as f:
                event = json.load(f)
            errs = github_errors(name, event, Api(os.environ["GITHUB_REPOSITORY"], os.environ["GH_TOKEN"]))
        except (KeyError, ValueError, OSError, RuntimeError, urllib.error.URLError,
                subprocess.CalledProcessError) as e:
            errs = ["could not read the change or its head commit's statuses (%s: %s): refused, fail closed"
                    % (type(e).__name__, e)]
    else:
        files, head, reviewed, i = None, None, set(), 0
        while i < len(argv):
            a = argv[i]
            if a in ("--files", "--head", "--reviewed") and i + 1 < len(argv):
                v = argv[i + 1]
                if a == "--files":
                    with open(v, encoding="utf-8") as f:
                        files = [x.strip() for x in f if x.strip()]
                elif a == "--head":
                    head = v
                else:
                    reviewed.add(v)
                i += 2
            else:
                files = None
                break
        if files is None:
            print("usage: --files LIST [--head SHA] [--reviewed SHA ...] | --github", file=sys.stderr)
            return 2
        ok = head is not None and head in reviewed
        errs = pr_errors({"number": "(offline)", "files": files, "head": head,
                          "approved": (True, None) if ok else
                          (False, "its head commit %s is not among the reviewed commits" % head)})
    for e in errs:
        print("::error::" + e if os.environ.get("GITHUB_ACTIONS") == "true" else "error: " + e)
    if not errs:
        print("ci-change review check: allowed")
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
