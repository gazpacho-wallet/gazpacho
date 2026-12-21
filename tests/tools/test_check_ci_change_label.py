#!/usr/bin/env python3
"""Test for tools/check-ci-change-label.py (review B of #358, M-R6).

    python3 -I tests/tools/test_check_ci_change_label.py

A fake changed-files list with and without the label ci-change-reviewed, run
through the command line; the label's timing (added before the head commit
arrived means not reviewed); the --github path with a stand-in GitHub API
for a pull request and a merge group (a group of two, a guarded file no
labelled pull request accounts for, a truncated file list, a failed lookup);
and the check's own workflow step. Nothing built, no network. Standard
library only.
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
LABEL = "ci-change-reviewed"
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


# 1. The command line: a fake changed-files list, with and without the label.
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
    rc, out = cli(["core/x.c", p])
    expect("without the label, %s is refused" % p, rc == 1 and p in out and LABEL in out, "rc %d: %s" % (rc, out))
    rc, out = cli(["core/x.c", p], "--label", "full-ci", "--label", LABEL)
    expect("with the label, %s is allowed" % p, rc == 0, "rc %d: %s" % (rc, out))
for p in PLAIN:
    expect("%s is not guarded" % p, ccl.guarded(p) is None, str(ccl.guarded(p)))
rc, out = cli(PLAIN)
expect("a change of unguarded files passes without the label", rc == 0, "rc %d: %s" % (rc, out))
rc, out = cli(["core/x.c", ".github/workflows/ci.yml"], "--label", "ci-change-reviewed-not")
expect("a label that merely starts with the name does not count", rc == 1, "rc %d: %s" % (rc, out))
rc, out = cli(["core/x.c"], "--label-at", "2026-12-21T10:00:00Z")
expect("--label-at without --head-at is a usage error", rc == 2, "rc %d: %s" % (rc, out))
rc, out = cli(["core/x.c"], "--bogus")
expect("an unknown option is a usage error", rc == 2, "rc %d: %s" % (rc, out))

# 2. The label's timing: it must postdate the head commit.
CI_EDIT = [".github/actions/gz-build/action.yml"]
rc, out = cli(CI_EDIT, "--label", LABEL, "--label-at", "2026-12-21T10:00:00Z", "--head-at", "2026-12-21T09:00:00Z")
expect("a label added after the head commit arrived counts", rc == 0, "rc %d: %s" % (rc, out))
rc, out = cli(CI_EDIT, "--label", LABEL, "--label-at", "2026-12-21T09:00:00Z", "--head-at", "2026-12-21T10:00:00Z")
expect("a label added before a later push does not count", rc == 1 and "before its head commit" in out,
       "rc %d: %s" % (rc, out))
rc, out = cli(CI_EDIT, "--label", LABEL, "--label-at", "2026-12-21T10:00:00Z", "--head-at", "2026-12-21T10:00:00Z")
expect("a label added in the same second as the push does not count", rc == 1, "rc %d: %s" % (rc, out))
errs = ccl.pr_errors({"number": 1, "files": CI_EDIT, "labels": [LABEL], "label_at": None,
                      "head_at": "2026-12-21T10:00:00Z"})
expect("an unknown label time is refused", len(errs) == 1 and "cannot tell" in errs[0], str(errs))
errs = ccl.pr_errors({"number": 1, "files": CI_EDIT, "labels": [LABEL], "label_at": "2026-12-21T10:00:00Z",
                      "head_at": None})
expect("an unknown head time is refused", len(errs) == 1 and "cannot tell" in errs[0], str(errs))


# 3. --github with a stand-in API.
class FakeApi(ccl.Api):
    def __init__(self, data):
        self.data = data
        self.asked = []

    def get(self, path):
        self.asked.append(path)
        key = path.split("?")[0]
        if key not in self.data:
            raise urllib.error.URLError("no such path in the fake: " + path)
        v = self.data[key]
        if isinstance(v, list) or (isinstance(v, dict) and "workflow_runs" in v):
            page = int(path.rsplit("page=", 1)[1])
            items = v if isinstance(v, list) else v["workflow_runs"]
            if "head_sha=" in path:
                # As GitHub does: only the runs of the commit asked for, from every pull request.
                sha = path.split("head_sha=", 1)[1].split("&", 1)[0]
                items = [r for r in items if r["head_sha"] == sha]
            chunk = items[(page - 1) * 100:page * 100]
            return chunk if isinstance(v, list) else {"workflow_runs": chunk}
        return v


def run(sha, at, pr=None, repo="gazpacho-wallet/gazpacho", branch="b"):
    """A ci.yml pull_request run of SHA created AT, listed for pull request PR (None: a fork's run, none listed)."""
    return {"head_sha": sha, "created_at": at, "pull_requests": [{"number": pr}] if pr else [],
            "head_repository": {"full_name": repo}, "head_branch": branch}


def sha_of(c):
    return c * 40


def pr_data(n, files, labels, label_at=None, head_at="2026-12-21T09:00:00Z", changed=None, sha=None, runs=None,
            timeline=None, repo="gazpacho-wallet/gazpacho", branch="b"):
    sha = sha or "%040x" % n
    d = {
        "pulls/%d" % n: {"number": n, "changed_files": len(files) if changed is None else changed,
                         "labels": [{"name": x} for x in labels],
                         "head": {"sha": sha, "ref": branch, "repo": {"full_name": repo}}},
        "pulls/%d/files" % n: [{"filename": f} for f in files],
        "issues/%d/events" % n: ([{"event": "labeled", "label": {"name": "full-ci"}, "created_at": "2026-12-21T12:00:00Z"}]
                                 + ([{"event": "labeled", "label": {"name": LABEL}, "created_at": label_at}]
                                    if label_at else [])),
        # A committed event carries no time of its own; a label event is not a head change.
        "issues/%d/timeline" % n: (timeline if timeline is not None else
                                   [{"event": "committed", "sha": sha},
                                    {"event": "labeled", "created_at": "2026-12-21T12:30:00Z"}]),
        # The head's run, and a later run of another commit that must not count.
        "actions/workflows/ci.yml/runs": {"workflow_runs": runs if runs is not None else
                                          [run(sha, head_at, n), run("f" * 40, "2026-12-21T11:30:00Z", n)]},
    }
    return d


def gh(name, event, data, changed=None):
    api = FakeApi(data)
    try:
        return ccl.github_errors(name, event, api, changed or (lambda b, h: [])), api
    except (RuntimeError, urllib.error.URLError, KeyError) as e:
        return ["fail closed: %s" % e], api


PR_EVENT = {"pull_request": {"number": 7}}
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, ["core/a.c"], []))
expect("pull_request: no guarded file, no label: allowed", errs == [], str(errs))
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, ["core/a.c", ".github/actions/gz-build/action.yml"], []))
expect("pull_request: M-R6's action edit without the label: refused", len(errs) == 1 and LABEL in errs[0], str(errs))
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, [".github/actions/gz-build/action.yml"], [LABEL],
                                               label_at="2026-12-21T10:00:00Z"))
expect("pull_request: labelled after the head arrived: allowed", errs == [], str(errs))
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, [".github/actions/gz-build/action.yml"], [LABEL],
                                               label_at="2026-12-21T08:00:00Z"))
expect("pull_request: labelled before the head arrived: refused", len(errs) == 1 and "before" in errs[0], str(errs))
d = pr_data(7, [".github/actions/gz-build/action.yml"], [LABEL])
errs, _ = gh("pull_request", PR_EVENT, d)
expect("pull_request: labelled, but no labeled event found: refused", len(errs) == 1 and "cannot tell" in errs[0],
       str(errs))
d = pr_data(7, [".github/x.yml"], [LABEL], label_at="2026-12-21T10:00:00Z")
d["actions/workflows/ci.yml/runs"] = {"workflow_runs": []}
errs, _ = gh("pull_request", PR_EVENT, d)
expect("pull_request: labelled, but no CI run of the head found: refused", len(errs) == 1 and "cannot tell" in errs[0],
       str(errs))
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, ["core/a.c"], [], changed=5))
expect("pull_request: GitHub lists fewer files than the pull request changes: fail closed",
       len(errs) == 1 and "fail closed" in errs[0], str(errs))
many = ["core/f%03d.c" % i for i in range(250)] + ["tests/hostile/ctest-manifest.json"]
errs, api = gh("pull_request", PR_EVENT, pr_data(7, many, []))
expect("pull_request: a guarded file on the third page of files is found",
       len(errs) == 1 and "ctest-manifest.json" in errs[0] and any("page=3" in a for a in api.asked), str(errs))
d = pr_data(7, ["core/a.c"], [])
d["pulls/7/files"] = [{"filename": "tests/hostile/feemarket.py", "previous_filename": "tests/hostile/hh_claim.py"}]
errs, _ = gh("pull_request", PR_EVENT, d)
expect("pull_request: a guarded file renamed away counts by its old name", len(errs) == 1 and "hh_claim" in errs[0],
       str(errs))
d = pr_data(7, ["core/a.c"], [])
del d["pulls/7/files"]
errs, _ = gh("pull_request", PR_EVENT, d)
expect("pull_request: a failed lookup fails closed", len(errs) == 1 and "fail closed" in errs[0], str(errs))

# R5-M1 / M-R7: the head's latest arrival on this pull request, not the earliest run of the commit anywhere.
X, W = sha_of("1"), sha_of("2")
CIX = [".github/actions/gz-build/action.yml"]
FP = {"event": "head_ref_force_pushed", "created_at": "2026-12-21T13:00:00Z"}
back = [run(X, "2026-12-21T10:00:00Z", 7), run(W, "2026-12-21T11:00:00Z", 7), run(X, "2026-12-21T13:00:00Z", 7)]
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, CIX, [LABEL], label_at="2026-12-21T12:00:00Z", sha=X, runs=back,
                                               timeline=[FP]))
expect("pull_request: X pushed, W pushed and labelled, force-push back to X: refused",
       len(errs) == 1 and "before its head commit" in errs[0] and "13:00" in errs[0], str(errs))
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, CIX, [LABEL], label_at="2026-12-21T12:00:00Z", sha=X, runs=back,
                                               timeline=[FP, {"event": "committed", "sha": X}]))
expect("pull_request: the force-push back counts by the timeline whatever the committed events say",
       len(errs) == 1 and "before its head commit" in errs[0], str(errs))
early = [run(X, "2026-12-21T10:00:00Z", 7), run(W, "2026-12-21T11:00:00Z", 7), run(X, "2026-12-21T12:59:58Z", 7)]
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, CIX, [LABEL], label_at="2026-12-21T12:59:59Z", sha=X, runs=early,
                                               timeline=[FP]))
expect("pull_request: force-push back, the run stamped a moment before the push event: the push's time counts",
       len(errs) == 1 and "13:00" in errs[0], str(errs))
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, CIX, [LABEL], label_at="2026-12-21T12:00:00Z", sha=X,
                                               runs=back[:2], timeline=[FP]))
expect("pull_request: force-push back, no run of X since: refused",
       len(errs) == 1 and "cannot tell" in errs[0], str(errs))
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, CIX, [LABEL], label_at="2026-12-21T13:30:00Z", sha=X, runs=back,
                                               timeline=[FP]))
expect("pull_request: force-push back, labelled again after it: allowed", errs == [], str(errs))
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, CIX, [LABEL], label_at="2026-12-21T12:00:00Z", sha=X, runs=back,
                                               timeline=[{"event": "reopened", "created_at": "2026-12-21T13:00:00Z"}]))
expect("pull_request: reopened after the label (the head may have changed while closed): refused",
       len(errs) == 1 and "before its head commit" in errs[0], str(errs))
elsewhere = [run(X, "2026-12-21T09:00:00Z", 999), run(X, "2026-12-21T13:00:00Z", 7)]
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, CIX, [LABEL], label_at="2026-12-21T12:00:00Z", sha=X,
                                               runs=elsewhere, timeline=[]))
expect("pull_request: re-push of a commit whose first run was another pull request's (#999): refused",
       len(errs) == 1 and "before its head commit" in errs[0] and "13:00" in errs[0], str(errs))
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, CIX, [LABEL], label_at="2026-12-21T12:00:00Z", sha=X,
                                               runs=elsewhere[:1], timeline=[]))
expect("pull_request: only another pull request's run of the head: refused",
       len(errs) == 1 and "cannot tell" in errs[0], str(errs))
ready = [run(X, "2026-12-21T10:00:00Z", 7), run(X, "2026-12-21T14:00:00Z", 7)]
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, CIX, [LABEL], label_at="2026-12-21T12:00:00Z", sha=X, runs=ready,
                                               timeline=[{"event": "ready_for_review",
                                                          "created_at": "2026-12-21T14:00:00Z"}]))
expect("pull_request: a draft marked ready (a new run, the same head): the label still counts", errs == [], str(errs))
fork = [run(X, "2026-12-21T10:00:00Z", None, repo="someone/gazpacho", branch="b")]
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, CIX, [LABEL], label_at="2026-12-21T12:00:00Z", sha=X, runs=fork,
                                               timeline=[], repo="someone/gazpacho"))
expect("pull_request: a fork's run (no pull request listed) matched by repository and branch: allowed",
       errs == [], str(errs))
fork2 = [run(X, "2026-12-21T09:00:00Z", None, repo="other/gazpacho", branch="b"),
         run(X, "2026-12-21T13:00:00Z", None, repo="someone/gazpacho", branch="b")]
errs, _ = gh("pull_request", PR_EVENT, pr_data(7, CIX, [LABEL], label_at="2026-12-21T12:00:00Z", sha=X, runs=fork2,
                                               timeline=[], repo="someone/gazpacho"))
expect("pull_request: a fork's head whose first run came from another fork: refused",
       len(errs) == 1 and "13:00" in errs[0], str(errs))
d = pr_data(7, CIX, [LABEL], label_at="2026-12-21T12:00:00Z", sha=X, runs=back, timeline=[FP])
del d["issues/7/timeline"]
errs, _ = gh("pull_request", PR_EVENT, d)
expect("pull_request: a failed timeline lookup fails closed", len(errs) == 1 and "fail closed" in errs[0], str(errs))

# Merge groups: base..head, the pull requests found from the head ref and the merge commits.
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
plain8 = pr_data(8, ["core/a.c"], [])
ci9 = pr_data(9, [".github/workflows/ci.yml"], [LABEL], label_at="2026-12-21T10:00:00Z")
ci9bare = pr_data(9, [".github/workflows/ci.yml"], [])
errs, api = gh("merge_group", MG, group([plain8, ci9], TWO), lambda b, h: ["core/a.c"])
expect("merge_group: no guarded file in the group's diff: allowed with no lookup", errs == [] and api.asked == [],
       str(errs) + str(api.asked))
errs, _ = gh("merge_group", MG, group([plain8, ci9], TWO), lambda b, h: ["core/a.c", ".github/workflows/ci.yml"])
expect("merge_group: the CI change's pull request is labelled: allowed", errs == [], str(errs))
errs, _ = gh("merge_group", MG, group([plain8, ci9bare], TWO), lambda b, h: ["core/a.c", ".github/workflows/ci.yml"])
expect("merge_group: the CI change's pull request is not labelled: refused",
       any("#9" in e and LABEL in e for e in errs), str(errs))
plain9 = pr_data(9, ["core/b.c"], [LABEL], label_at="2026-12-21T10:00:00Z")
errs, _ = gh("merge_group", MG, group([plain8, plain9], TWO),
             lambda b, h: ["core/a.c", ".github/actions/gz-build/action.yml"])
expect("merge_group: a guarded file in the diff that no labelled pull request changes: refused",
       len(errs) == 1 and "action.yml" in errs[0] and "no labelled pull request" in errs[0], str(errs))
ci8bare = pr_data(8, [".github/CODEOWNERS"], [])
errs, _ = gh("merge_group", MG, group([ci8bare, ci9], TWO),
             lambda b, h: [".github/CODEOWNERS", ".github/workflows/ci.yml"])
expect("merge_group: the earlier pull request of the group (found by its merge commit) unlabelled: refused",
       any("#8" in e for e in errs), str(errs))
errs, _ = gh("merge_group", MG, group([ci8bare, ci9], TWO[1:]),
             lambda b, h: [".github/CODEOWNERS", ".github/workflows/ci.yml"])
expect("merge_group: a guarded file from a pull request the group does not name: refused",
       any("CODEOWNERS" in e and "no labelled" in e for e in errs), str(errs))
errs, _ = gh("merge_group", MG, group([ci8bare, ci9], ["Fix the build action (#8)", TWO[1]]),
             lambda b, h: [".github/CODEOWNERS", ".github/workflows/ci.yml"])
expect("merge_group: a squashed pull request (#8) of the group is found and its missing label refused",
       any("#8" in e and LABEL in e for e in errs), str(errs))
ci9back = pr_data(9, [".github/workflows/ci.yml"], [LABEL], label_at="2026-12-21T12:00:00Z", sha=X,
                  runs=[run(X, "2026-12-21T10:00:00Z", 9), run(W, "2026-12-21T11:00:00Z", 9),
                        run(X, "2026-12-21T13:00:00Z", 9)], timeline=[FP])
errs, _ = gh("merge_group", MG, group([plain8, ci9back], TWO), lambda b, h: ["core/a.c", ".github/workflows/ci.yml"])
expect("merge_group: a pull request of the group force-pushed back to an older head after its label: refused",
       any("#9" in e and "before its head commit" in e for e in errs)
       and any("no labelled pull request" in e for e in errs), str(errs))
ci9re = pr_data(9, [".github/workflows/ci.yml"], [LABEL], label_at="2026-12-21T12:00:00Z", sha=X,
                runs=[run(X, "2026-12-21T09:00:00Z", 999), run(X, "2026-12-21T13:00:00Z", 9)], timeline=[])
errs, _ = gh("merge_group", MG, group([plain8, ci9re], TWO), lambda b, h: ["core/a.c", ".github/workflows/ci.yml"])
expect("merge_group: a pull request of the group re-pushed a commit first run elsewhere: refused",
       any("#9" in e and "before its head commit" in e for e in errs), str(errs))
errs, _ = gh("merge_group", MG, group([plain8, ci9], TWO, total=300), lambda b, h: [".github/workflows/ci.yml"])
expect("merge_group: a truncated commit list fails closed", len(errs) == 1 and "fail closed" in errs[0], str(errs))
errs, _ = gh("merge_group", MG, group([plain8, ci9], TWO), lambda b, h: [])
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
expect("the step's test runs in the same job", "tests/tools/test_check_ci_change_label.py" in job, "")

print("%d failure(s)" % len(failures))
sys.exit(1 if failures else 0)
