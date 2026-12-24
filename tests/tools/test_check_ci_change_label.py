#!/usr/bin/env python3
"""Test for tools/check-ci-change-label.py (review B of #358, M-R6; round 7: the approval is bound to the commit).

    python3 -I tests/tools/test_check_ci_change_label.py

A fake changed-files list with and without an approved head, run through the
command line; the commit status ci-change-reviewed (only the head commit's
own counts; the latest one decides; a bot's does not count); the --github
path with a stand-in GitHub API that keeps statuses per commit, as GitHub
does, for a pull request (an approval on an older commit, a fast-forward
after the approval, a force-push back to the parent and forth again, a run
of a commit that is no longer the head) and a merge group (a group of two,
a guarded file no approved pull request accounts for, a truncated list, a
failed lookup); and the check's own workflow step. Nothing built, no network.
Standard library only.
"""
import importlib.util
import json
import os
import subprocess
import sys
import tempfile
import urllib.error

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CHECK = os.path.join(ROOT, "tools", "check-ci-change-label.py")
spec = importlib.util.spec_from_file_location("ccl", CHECK)
ccl = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ccl)
CONTEXT = LABEL = "ci-change-reviewed"
failures = []


def expect(what, cond, detail=""):
    print(("ok   " if cond else "FAIL ") + what + ("" if cond else ": " + detail))
    if not cond:
        failures.append(what)


def cli(files, *args):
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as f:
        f.write("\n".join(files) + "\n")
    try:
        env = {k: v for k, v in os.environ.items() if k != "GITHUB_ACTIONS"}
        r = subprocess.run([sys.executable, "-I", CHECK, "--files", f.name] + list(args),
                           capture_output=True, text=True, env=env)
        return r.returncode, r.stdout + r.stderr
    finally:
        os.unlink(f.name)


# 1. The command line: a fake changed-files list, with and without an approved head.
H, OLD = "e" * 40, "d" * 40
GUARDED = [
    ".github/actions/gz-build/action.yml",      # M-R6's one-file edit
    ".github/workflows/ci.yml",
    ".github/workflows/new.yml",
    ".github/CODEOWNERS",
    "build/CTestCustom.cmake",
    "CTestCustom.ctest.in",
    "tests/hostile/ctest-manifest.json",
    "tests/hostile/expected-red.txt",
    "tests/hostile/hh_claim.py",
    "tools/check-hostile-cases.py",
    "tools/check-ci-change-label.py",
    "tests/tools/test_check_ci_change_label.py",
]
PLAIN = ["core/tree/payout.c", "docs/TESTING.md", "tests/hostile/hh.py", "tools/ci-changes.py",
         "docs/github/notes.md", "tests/hostile/expected-red.txt.orig/x"]
for p in GUARDED:
    rc, out = cli(["core/x.c", p], "--head", H)
    expect("without an approval, %s is refused" % p, rc == 1 and p in out and CONTEXT in out, "rc %d: %s" % (rc, out))
    rc, out = cli(["core/x.c", p], "--head", H, "--reviewed", OLD, "--reviewed", H)
    expect("with the head approved, %s is allowed" % p, rc == 0, "rc %d: %s" % (rc, out))
for p in PLAIN:
    expect("%s is not guarded" % p, ccl.guarded(p) is None, str(ccl.guarded(p)))
rc, out = cli(PLAIN)
expect("a change of unguarded files passes without an approval", rc == 0, "rc %d: %s" % (rc, out))
# The triage of signing and key-handling mutants and what honours it (review A of #383, H1): guarded; a new
# feature file of mutants beside a triage file, or the main lists, are not (check-mutant-lists.py refuses a
# triage line there, and the allow list is required anyway).
TRIAGE_GUARDED = ["tools/mutant-triage-allowed.txt", "tools/signing-mutants.d/harmless.txt",
                  "tools/signing-mutants.d/new.txt", "tools/mutants-s5s6.d/harmless.txt",
                  "tests/program/keys_mutants.d/harmless.txt", "tools/mutant_lists.py", "tools/check-mutant-lists.py",
                  "tools/signing-mutants.py", "tools/mutate-signer.py", "tools/mutate-keys.py", "tools/mutate-s5s6.py",
                  "tools/deep-checks.py", "tests/tools/test_mutant_lists.py", "tests/tools/test_check_mutant_lists.py"]
TRIAGE_PLAIN = ["tools/mutants-s5s6.txt", "tools/mutants-s5s6.d/j9.txt", "tests/program/keys_mutants.txt",
                "tests/program/keys_mutants.d/k2.txt", "tools/mutant-triage-allowed.txt.orig",
                "tools/signing-mutants.d/sub/x.txt", "tools/mutate-net.py", "signer/tests/mutants.txt"]
for p in TRIAGE_GUARDED:
    rc, out = cli(["core/x.c", p], "--head", H)
    expect("triage guard: without an approval, %s is refused" % p, rc == 1 and p in out, "rc %d: %s" % (rc, out))
    rc, out = cli(["core/x.c", p], "--head", H, "--reviewed", H)
    expect("triage guard: with the head approved, %s is allowed" % p, rc == 0, "rc %d: %s" % (rc, out))
for p in TRIAGE_PLAIN:
    expect("triage guard: %s is not guarded here" % p,
           ccl.guarded(p) is None or not ccl.guarded(p).startswith("the triage"), str(ccl.guarded(p)))
rc, out = cli(["core/x.c", ".github/workflows/ci.yml"], "--head", H, "--reviewed", OLD)
expect("command line: an approval of an older commit does not count", rc == 1 and H in out, "rc %d: %s" % (rc, out))
rc, out = cli(["core/x.c", ".github/workflows/ci.yml"], "--reviewed", H)
expect("command line: no head named, nothing approved", rc == 1, "rc %d: %s" % (rc, out))
for old in ("--label", "--label-at", "--head-at"):
    rc, out = cli(["core/x.c"], old, LABEL)
    expect("the round-6 option %s is gone (usage error)" % old, rc == 2, "rc %d: %s" % (rc, out))
rc, out = cli(["core/x.c"], "--bogus")
expect("an unknown option is a usage error", rc == 2, "rc %d: %s" % (rc, out))


# 2. approval(): the head commit's own statuses; the latest of the context decides; a person sets it.
def status(i, state="success", context=CONTEXT, login="8144225309", kind="User"):
    return {"id": i, "state": state, "context": context, "creator": {"login": login, "type": kind}}


ok = lambda sts: ccl.approval(H, sts)[0]
expect("approval: success by a person: approved", ok([status(1)]))
expect("approval: none: not approved", not ok([]))
expect("approval: another context's success: not approved",
       not ok([status(1, context="ci/other"), status(2, context=CONTEXT + "-not")]))
for st in ("failure", "error", "pending"):
    expect("approval: state %s: not approved" % st, not ok([status(1, st)]))
expect("approval: success, then failure (withdrawn): not approved", not ok([status(2, "failure"), status(1)]))
expect("approval: withdrawn, then success again: approved, in any listing order",
       ok([status(1), status(3), status(2, "failure")]))
expect("approval: set by a workflow's token (github-actions[bot]): not approved",
       not ok([status(1, login="github-actions[bot]", kind="Bot")]))
expect("approval: set by an app: not approved", not ok([status(1, login="some-app[bot]", kind="Bot")]))
expect("approval: a creator of type Bot, whatever its login: not approved", not ok([status(1, login="app", kind="Bot")]))
expect("approval: a login ending [bot], whatever its type: not approved",
       not ok([status(1, login="x[bot]", kind="User")]))
expect("approval: no creator: not approved", not ok([{"id": 1, "state": "success", "context": CONTEXT}]))
expect("approval: a later bot success does not replace a person's failure",
       not ok([status(1), status(2, "failure"), status(3, login="github-actions[bot]", kind="Bot")]))
expect("approval: the label alone (no status) is not an approval",
       ccl.pr_errors({"number": 1, "files": [".github/x.yml"], "labels": [LABEL], "head": H,
                      "approved": ccl.approval(H, [])}) != [])


# 3. --github with a stand-in API that keeps commit statuses per commit, as GitHub does.
class FakeApi(ccl.Api):
    def __init__(self, data, statuses):
        self.data, self.statuses = data, statuses
        self.asked = []

    def get(self, path):
        self.asked.append(path)
        key = path.split("?")[0]
        if key.startswith("commits/") and key.endswith("/statuses") and key not in self.data:
            v = self.statuses.get(key.split("/")[1], [])
        elif key not in self.data:
            raise urllib.error.URLError("no such path in the fake: " + path)
        else:
            v = self.data[key]
        if isinstance(v, list):
            page = int(path.rsplit("page=", 1)[1])
            return v[(page - 1) * 100:page * 100]
        return v


def sha_of(c):
    return c * 40


def pr_data(n, files, sha=None, changed=None, repo="gazpacho-wallet/gazpacho", branch="b"):
    sha = sha or "%040x" % n
    return {
        "pulls/%d" % n: {"number": n, "changed_files": len(files) if changed is None else changed,
                         "labels": [{"name": LABEL}],      # a label is no approval
                         "head": {"sha": sha, "ref": branch, "repo": {"full_name": repo}}},
        "pulls/%d/files" % n: [{"filename": f} for f in files],
    }


def gh(name, event, data, statuses=None, changed=None):
    api = FakeApi(data, statuses or {})
    try:
        return ccl.github_errors(name, event, api, changed or (lambda b, h: [])), api
    except (RuntimeError, urllib.error.URLError, KeyError) as e:
        return ["fail closed: %s" % e], api


def ev(n, sha=None):
    return {"pull_request": {"number": n, "head": {"sha": sha or "%040x" % n}}}


OK = [status(1)]
X, W, Y = sha_of("1"), sha_of("2"), sha_of("3")      # W the parent, X its child, Y another commit
CIX = [".github/actions/gz-build/action.yml"]
errs, _ = gh("pull_request", ev(7), pr_data(7, ["core/a.c"]))
expect("pull_request: no guarded file, no approval: allowed", errs == [], str(errs))
errs, api = gh("pull_request", ev(7), pr_data(7, ["core/a.c"]))
expect("pull_request: no guarded file: no status is read", not any("statuses" in a for a in api.asked), str(api.asked))
errs, _ = gh("pull_request", ev(7), pr_data(7, ["core/a.c"] + CIX))
expect("pull_request: M-R6's action edit with no status (the label on): refused",
       len(errs) == 1 and CONTEXT in errs[0] and "no commit status" in errs[0], str(errs))
errs, _ = gh("pull_request", ev(7, X), pr_data(7, CIX, sha=X), {X: OK})
expect("pull_request: the status on the current head: allowed", errs == [], str(errs))
errs, _ = gh("pull_request", ev(7, X), pr_data(7, CIX, sha=X), {W: OK})
expect("pull_request: the status on an older commit only: refused",
       len(errs) == 1 and X in errs[0] and "no commit status" in errs[0], str(errs))
errs, _ = gh("pull_request", ev(7, W), pr_data(7, CIX, sha=W), {W: OK})
expect("pull_request: fast-forward, step 1: W approved is allowed", errs == [], str(errs))
errs, _ = gh("pull_request", ev(7, X), pr_data(7, CIX, sha=X), {W: OK})
expect("pull_request: fast-forward after the approval (W approved, then X pushed): refused",
       len(errs) == 1 and X in errs[0], str(errs))
# M-R8 / R6-M1: X pushed (and run), force-pushed back to its parent W, W approved, X fast-forwarded again.
for step, head in (("X pushed", X), ("force-push back to W", W), ("fast-forward forth to X", X)):
    errs, _ = gh("pull_request", ev(7, head), pr_data(7, CIX, sha=head), {W: OK})
    want = head == W
    expect("pull_request: back and forth, %s with W approved: %s" % (step, "allowed" if want else "refused"),
           (errs == []) == want, str(errs))
# The same with force-pushes both ways, and with X's earlier statuses from a bot or withdrawn.
errs, _ = gh("pull_request", ev(7, X), pr_data(7, CIX, sha=X),
             {W: OK, X: [status(5, login="github-actions[bot]", kind="Bot")]})
expect("pull_request: force-push back and forth, X carrying only a bot's success: refused", len(errs) == 1, str(errs))
errs, _ = gh("pull_request", ev(7, X), pr_data(7, CIX, sha=X), {W: OK, X: [status(1), status(2, "failure")]})
expect("pull_request: force-push back and forth, X's approval withdrawn meanwhile: refused",
       len(errs) == 1 and "failure" in errs[0], str(errs))
# Back to a commit that was itself approved: that exact content was read, so it passes.
errs, _ = gh("pull_request", ev(7, X), pr_data(7, CIX, sha=X), {X: OK})
expect("pull_request: X approved, Y pushed, force-push back to exactly X: allowed (the reviewed commit)",
       errs == [], str(errs))
errs, _ = gh("pull_request", ev(7, Y), pr_data(7, CIX, sha=Y), {X: OK})
expect("pull_request: X approved, then Y pushed: refused", len(errs) == 1 and Y in errs[0], str(errs))
# R6-L1: the run tests a commit that is no longer the head.
errs, _ = gh("pull_request", ev(7, X), pr_data(7, CIX, sha=Y), {X: OK, Y: OK})
expect("pull_request: a run of X while the head is now Y: refused (Y's own run decides)",
       len(errs) == 1 and "head is now" in errs[0], str(errs))
errs, _ = gh("pull_request", {"pull_request": {"number": 7}}, pr_data(7, CIX, sha=X), {X: OK})
expect("pull_request: an event without its head commit fails closed", len(errs) == 1 and "fail closed" in errs[0],
       str(errs))
d = pr_data(7, CIX, sha=X)
d["pulls/7"]["head"]["sha"] = "main"
errs, _ = gh("pull_request", ev(7, "main"), d, {"main": OK})
expect("pull_request: a head that is not a full commit id fails closed", len(errs) == 1 and "fail closed" in errs[0],
       str(errs))
many_st = [status(i, context="ci/other") for i in range(10, 260)] + [status(1)]
errs, api = gh("pull_request", ev(7, X), pr_data(7, CIX, sha=X), {X: many_st})
expect("pull_request: an approval on the third page of statuses is found",
       errs == [] and any("statuses" in a and "page=3" in a for a in api.asked), str(errs))
many_st = [status(300, "failure")] + [status(i, context="ci/other") for i in range(10, 260)] + [status(1)]
errs, _ = gh("pull_request", ev(7, X), pr_data(7, CIX, sha=X), {X: many_st})
expect("pull_request: a withdrawal on page 1 beats an approval on page 3", len(errs) == 1, str(errs))
d = pr_data(7, CIX, sha=X)


class Broken(FakeApi):
    def get(self, path):
        if "/statuses" in path:
            raise urllib.error.URLError("statuses unavailable")
        return FakeApi.get(self, path)


try:
    errs = ccl.github_errors("pull_request", ev(7, X), Broken(d, {X: OK}), lambda b, h: [])
except urllib.error.URLError as e:
    errs = ["fail closed: %s" % e]
expect("pull_request: a failed status lookup fails closed", len(errs) == 1 and "fail closed" in errs[0], str(errs))
errs, _ = gh("pull_request", ev(7), pr_data(7, ["core/a.c"], changed=5))
expect("pull_request: GitHub lists fewer files than the pull request changes: fail closed",
       len(errs) == 1 and "fail closed" in errs[0], str(errs))
many = ["core/f%03d.c" % i for i in range(250)] + ["tests/hostile/ctest-manifest.json"]
errs, api = gh("pull_request", ev(7), pr_data(7, many))
expect("pull_request: a guarded file on the third page of files is found",
       len(errs) == 1 and "ctest-manifest.json" in errs[0] and any("files" in a and "page=3" in a for a in api.asked),
       str(errs))
d = pr_data(7, ["core/a.c"])
d["pulls/7/files"] = [{"filename": "tests/hostile/feemarket.py", "previous_filename": "tests/hostile/hh_claim.py"}]
errs, _ = gh("pull_request", ev(7), d)
expect("pull_request: a guarded file renamed away counts by its old name", len(errs) == 1 and "hh_claim" in errs[0],
       str(errs))
d = pr_data(7, ["core/a.c"])
del d["pulls/7/files"]
errs, _ = gh("pull_request", ev(7), d)
expect("pull_request: a failed lookup fails closed", len(errs) == 1 and "fail closed" in errs[0], str(errs))
fork = pr_data(7, CIX, sha=X, repo="someone/gazpacho")
errs, _ = gh("pull_request", ev(7, X), fork, {X: OK})
expect("pull_request: a fork's pull request, its head approved: allowed", errs == [], str(errs))

# Merge groups: base..head, the pull requests found from the head ref and the merge commits; each one's head commit.
BASE, HEAD = "a" * 40, "b" * 40
MG = {"merge_group": {"base_sha": BASE, "head_sha": HEAD,
                      "head_ref": "refs/heads/gh-readonly-queue/main/pr-9-" + "c" * 40}}


def group(prs, commits, total=None):
    d = {}
    for p in prs:
        d.update(p)
    d["compare/%s...%s" % (BASE, HEAD)] = {
        "total_commits": len(commits) if total is None else total,
        "commits": [{"commit": {"message": m}} for m in commits]}
    return d


TWO = ["Merge pull request #8 from gazpacho-wallet/a\n\nx", "Merge pull request #9 from gazpacho-wallet/b\n\ny"]
plain8 = pr_data(8, ["core/a.c"])
ci9 = pr_data(9, [".github/workflows/ci.yml"], sha=X)
S9 = {X: OK}
errs, api = gh("merge_group", MG, group([plain8, ci9], TWO), S9, lambda b, h: ["core/a.c"])
expect("merge_group: no guarded file in the group's diff: allowed with no lookup", errs == [] and api.asked == [],
       str(errs) + str(api.asked))
errs, _ = gh("merge_group", MG, group([plain8, ci9], TWO), S9, lambda b, h: ["core/a.c", ".github/workflows/ci.yml"])
expect("merge_group: the CI change's pull request has its head approved: allowed", errs == [], str(errs))
errs, _ = gh("merge_group", MG, group([plain8, ci9], TWO), {}, lambda b, h: ["core/a.c", ".github/workflows/ci.yml"])
expect("merge_group: the CI change's pull request is not approved: refused",
       any("#9" in e and CONTEXT in e for e in errs), str(errs))
errs, _ = gh("merge_group", MG, group([plain8, ci9], TWO), {W: OK}, lambda b, h: ["core/a.c", ".github/workflows/ci.yml"])
expect("merge_group: the CI change's pull request approved on an older commit (W) only: refused",
       any("#9" in e and X in e for e in errs) and any("no approved pull request" in e for e in errs), str(errs))
plain9 = pr_data(9, ["core/b.c"], sha=X)
errs, _ = gh("merge_group", MG, group([plain8, plain9], TWO), S9,
             lambda b, h: ["core/a.c", ".github/actions/gz-build/action.yml"])
expect("merge_group: a guarded file in the diff that no approved pull request changes: refused",
       len(errs) == 1 and "action.yml" in errs[0] and "no approved pull request" in errs[0], str(errs))
ci8 = pr_data(8, [".github/CODEOWNERS"], sha=Y)
errs, _ = gh("merge_group", MG, group([ci8, ci9], TWO), S9, lambda b, h: [".github/CODEOWNERS", ".github/workflows/ci.yml"])
expect("merge_group: the earlier pull request of the group (found by its merge commit) not approved: refused",
       any("#8" in e for e in errs), str(errs))
errs, _ = gh("merge_group", MG, group([ci8, ci9], TWO), {X: OK, Y: OK},
             lambda b, h: [".github/CODEOWNERS", ".github/workflows/ci.yml"])
expect("merge_group: both pull requests' heads approved: allowed", errs == [], str(errs))
errs, _ = gh("merge_group", MG, group([ci8, ci9], TWO[1:]), {X: OK, Y: OK},
             lambda b, h: [".github/CODEOWNERS", ".github/workflows/ci.yml"])
expect("merge_group: a guarded file from a pull request the group does not name: refused",
       any("CODEOWNERS" in e and "no approved" in e for e in errs), str(errs))
errs, _ = gh("merge_group", MG, group([ci8, ci9], ["Fix the build action (#8)", TWO[1]]), S9,
             lambda b, h: [".github/CODEOWNERS", ".github/workflows/ci.yml"])
expect("merge_group: a squashed pull request (#8) of the group is found and its missing approval refused",
       any("#8" in e and CONTEXT in e for e in errs), str(errs))
errs, _ = gh("merge_group", MG, group([plain8, ci9], TWO, total=300), S9, lambda b, h: [".github/workflows/ci.yml"])
expect("merge_group: a truncated commit list fails closed", len(errs) == 1 and "fail closed" in errs[0], str(errs))
errs, _ = gh("merge_group", MG, group([plain8, ci9], TWO), S9, lambda b, h: [])
expect("merge_group: an empty diff fails closed", len(errs) == 1 and "fail closed" in errs[0], str(errs))
errs, _ = gh("schedule", {}, {})
expect("schedule: nothing to guard", errs == [], str(errs))

# 4. --github end to end through main(): a missing token or event fails closed.
env = {k: v for k, v in os.environ.items() if not k.startswith("GITHUB_") and k != "GH_TOKEN"}
env["GITHUB_EVENT_NAME"] = "pull_request"
r = subprocess.run([sys.executable, "-I", CHECK, "--github"], capture_output=True, text=True, env=env)
expect("--github without an event file or token fails closed", r.returncode == 1 and "fail closed" in r.stdout,
       "rc %d: %s" % (r.returncode, r.stdout + r.stderr))

# 5. The step in ci.yml: in the required job "no addresses or local paths", run with the job's
#    read-only token, without continue-on-error or an if:.
ci = open(os.path.join(ROOT, ".github", "workflows", "ci.yml"), encoding="utf-8").read()
job = ci.split("\n  no-addresses:\n", 1)[1].split("\n\n  ", 1)[0] if "\n  no-addresses:\n" in ci else ""
expect("the step runs in the job named \"no addresses or local paths\"",
       "    name: no addresses or local paths\n" in job, job[:200])
expect("the step runs the check with --github", "tools/check-ci-change-label.py --github" in job, "")
expect("the job asks for read-only scopes only",
       "permissions:" in job and "write" not in job.split("steps:")[0], job.split("steps:")[0])
expect("neither the job nor the step may fail without failing CI", "continue-on-error" not in job, "")
step = job.split("tools/check-ci-change-label.py --github")[0].rsplit("- name:", 1)[-1] if job else ""
expect("the step has no if:", "if:" not in step, step)
expect("the job may read commit statuses", "      statuses: read\n" in job.split("steps:")[0], job.split("steps:")[0])
expect("the step's test runs in the same job", "tests/tools/test_check_ci_change_label.py" in job, "")

print("%d failure(s)" % len(failures))
sys.exit(1 if failures else 0)
