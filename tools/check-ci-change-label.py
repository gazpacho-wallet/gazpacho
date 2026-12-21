#!/usr/bin/env python3
"""Fail when a change touches CI or the hostile suite's guards without the label ci-change-reviewed.

Any pull request can rewrite the CI it is tested by: a workflow, the build
action, a CTestCustom file or the hostile check itself (review B of #358,
re-check 4, M-R6: one edit to .github/actions/gz-build/action.yml silenced
HH-12 with CI green). No check inside the tree can refuse that, because the
change edits the check's own surroundings. So such a change needs a human
read of the CI change itself, and this check makes that read visible: it
fails unless the pull request carries the label ci-change-reviewed, which
the coordinator applies only after both reviewers have checked the CI change
for tampering (docs/TESTING.md, "CI changes"; CONTRIBUTING.md).

The guarded paths (PROTECTED below):
  - everything under .github/ (workflows, the build action, CODEOWNERS);
  - any CTestCustom file, anywhere;
  - the hostile manifest, the list of expected reds, the claim oracle and
    the coverage check (tests/hostile/ctest-manifest.json,
    tests/hostile/expected-red.txt, tests/hostile/hh_claim.py,
    tools/check-hostile-cases.py);
  - this check and its test.
A rename counts by its old path and by its new one.

The label counts only when it was added after the latest arrival of the
pull request's head commit on this pull request: a push after the review
needs the label again (remove it and add it), so a label cannot bless a
later, unread CI change. The arrival is read from this pull request alone,
never from runs of the same commit elsewhere (review A of #358, R5-M1;
review B, M-R7: a force-push back to an older, unreviewed head, or a head
whose first run came from another pull request, passed when the earliest
run of the commit from any pull request counted):
  - T, the latest event of the pull request's timeline that changes its
    head: head_ref_force_pushed, reopened, head_ref_restored or
    head_ref_deleted (GitHub's own time of the push);
  - the arrival is the later of T and the earliest ci.yml pull_request run
    of the head commit that belongs to this pull request (by number, or for
    a fork by head repository and branch) and was created at T or after
    (less SLACK, for the clock; the arrival is never before T). A plain push
    leaves no timed timeline event, so its run is its time; a plain push
    cannot bring back an older head, only a force-push, a reopen or a
    restored branch can, and those are in T. Marking a draft ready starts a
    run but changes no head, so it needs no new label.
No such run (none of this pull request at or after T) means refused.

In CI (job "no addresses or local paths" of ci.yml, a required check):

    python3 -I tools/check-ci-change-label.py --github

reads the event from GITHUB_EVENT_NAME and GITHUB_EVENT_PATH and the rest
through the GitHub API with the job's read-only token (GH_TOKEN):
  - pull_request: the pull request's changed files (and the count GitHub
    gives, which must match), its labels, when the label was last added,
    and when its head commit last arrived (its timeline and its runs);
  - merge_group: the group's changed files (git diff --no-renames between
    the queue's base_sha, fetched beforehand, and HEAD), the pull requests
    in the group (the one the queue's head ref names, and every commit
    between base and head whose first line is "Merge pull request #N ..."
    or ends "(#N)"), and each one's files and
    label as above. Every guarded file in the group's diff must be among
    the guarded files of a labelled pull request of the group;
  - any other event (schedule, workflow_dispatch): nothing to guard.
Every lookup that fails, is truncated, or cannot be matched fails closed.

Offline, for tests and by hand:

    python3 -I tools/check-ci-change-label.py --files LIST [--label NAME ...]
        [--label-at TIME --head-at TIME]

LIST holds one changed path a line. Without --label-at and --head-at the
label's timing is not checked. Exit 0: allowed; 1: refused (one line per
reason); 2: usage. Standard library only.
"""
import datetime
import json
import os
import re
import subprocess
import sys
import urllib.error
import urllib.request

LABEL = "ci-change-reviewed"
# Timeline events after which the head may be another commit, or an older one again.
HEAD_EVENTS = ("head_ref_force_pushed", "reopened", "head_ref_restored", "head_ref_deleted")
SLACK = datetime.timedelta(minutes=5)
PROTECTED = (
    (re.compile(r"^\.github/"), "CI (.github/)"),
    (re.compile(r"(^|/)CTestCustom[^/]*$"), "a CTestCustom file"),
    (re.compile(r"^tests/hostile/(ctest-manifest\.json|expected-red\.txt|hh_claim\.py)$"),
     "the hostile suite's manifest, expected reds or claim oracle"),
    (re.compile(r"^tools/check-hostile-cases\.py$"), "the hostile coverage check"),
    (re.compile(r"^(tools/check-ci-change-label\.py|tests/tools/test_check_ci_change_label\.py)$"),
     "this label check"),
)
API = "https://api.github.com"
SHOWN = 20


def guarded(path):
    """Why PATH is guarded, or None."""
    for rx, why in PROTECTED:
        if rx.search(path):
            return why
    return None


def when(t):
    """An ISO 8601 time from GitHub (or a test) as an aware datetime."""
    if t is None:
        return None
    return datetime.datetime.fromisoformat(t.replace("Z", "+00:00"))


def pr_errors(pr):
    """Errors for one pull request: a dict with number, files (every path,
    old and new names), labels, and label_at and head_at (ISO times, or None
    when unknown; the key absent means timing is not checked)."""
    hits = sorted({p for p in pr["files"] if guarded(p)})
    if not hits:
        return []
    what = "; ".join("%s (%s)" % (p, guarded(p)) for p in hits[:SHOWN])
    if len(hits) > SHOWN:
        what += "; and %d more" % (len(hits) - SHOWN)
    who = "pull request #%s" % pr["number"]
    if LABEL not in pr["labels"]:
        return ["%s changes CI or the hostile suite's guards without the label %s: %s. The coordinator adds the "
                "label only after both reviewers have checked the CI change itself (docs/TESTING.md, \"CI changes\")"
                % (who, LABEL, what)]
    if "label_at" not in pr and "head_at" not in pr:
        return []
    la, ha = when(pr.get("label_at")), when(pr.get("head_at"))
    if la is None or ha is None:
        return ["%s: cannot tell whether the label %s was added after its head commit arrived (label added: %s, "
                "head commit arrived: %s): refused" % (who, LABEL, pr.get("label_at"), pr.get("head_at"))]
    if la <= ha:
        return ["%s: the label %s was added at %s, before its head commit arrived at %s: the change since was not "
                "reviewed. Remove the label and add it again once both reviewers have checked the new head: %s"
                % (who, LABEL, pr["label_at"], pr["head_at"], what)]
    return []


def group_errors(changed, prs):
    """Errors for a merge group whose diff changes CHANGED and which holds
    the pull requests PRS (as for pr_errors)."""
    errs = []
    for pr in prs:
        errs += pr_errors(pr)
    covered = set()
    for pr in prs:
        if not pr_errors(pr):
            covered |= {p for p in pr["files"] if guarded(p)}
    for p in sorted({p for p in changed if guarded(p)}):
        if p not in covered:
            errs.append("merge group: %s (%s) is changed, and no labelled pull request of the group (%s) changes it"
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


def pr_record(api, number):
    """What pr_errors needs, read through the API."""
    pr = api.get("pulls/%d" % number)
    files = api.pages("pulls/%d/files" % number)
    if len(files) != pr["changed_files"]:
        raise RuntimeError("pull request #%d: GitHub lists %d of its %d changed files"
                           % (number, len(files), pr["changed_files"]))
    paths = set()
    for f in files:
        paths.add(f["filename"])
        if f.get("previous_filename"):
            paths.add(f["previous_filename"])
    labels = [x["name"] for x in pr["labels"]]
    rec = {"number": number, "files": sorted(paths), "labels": labels}
    if LABEL in labels and any(guarded(p) for p in paths):
        events = api.pages("issues/%d/events" % number)
        added = [e["created_at"] for e in events
                 if e.get("event") == "labeled" and (e.get("label") or {}).get("name") == LABEL]
        rec["label_at"] = max(added, key=when) if added else None
        timeline = api.pages("issues/%d/timeline" % number)
        runs = api.pages("actions/workflows/ci.yml/runs?event=pull_request&head_sha=%s" % pr["head"]["sha"],
                         key="workflow_runs")
        rec["head_at"] = head_arrived(pr, timeline, runs)
    return rec


def run_of(pr, run):
    """Whether the workflow run RUN is a run of pull request PR's head."""
    if run.get("head_sha") != pr["head"]["sha"]:
        return False
    nums = [p.get("number") for p in run.get("pull_requests") or []]
    if nums:
        return pr["number"] in nums
    # A fork's pull request: GitHub lists no pull request on its runs.
    repo = (pr["head"].get("repo") or {}).get("full_name")
    return (repo is not None and (run.get("head_repository") or {}).get("full_name") == repo
            and run.get("head_branch") == pr["head"].get("ref"))


def head_arrived(pr, timeline, runs):
    """When PR's head commit last arrived on PR (ISO time), or None: the
    later of T, its timeline's latest head-changing event, and the earliest
    run of the head of this pull request created at T (less SLACK) or after."""
    changes = [e["created_at"] for e in timeline if e.get("event") in HEAD_EVENTS]
    t = max(changes, key=when) if changes else None
    mine = [r["created_at"] for r in runs if run_of(pr, r)
            and (t is None or when(r["created_at"]) >= when(t) - SLACK)]
    if not mine:
        return None
    first = min(mine, key=when)
    return first if t is None or when(first) >= when(t) else t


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
        return pr_errors(pr_record(api, int(event["pull_request"]["number"])))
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
            errs = ["could not read the change or its labels (%s: %s): refused, fail closed"
                    % (type(e).__name__, e)]
    else:
        files, labels, times, i = None, [], {}, 0
        while i < len(argv):
            a = argv[i]
            if a in ("--files", "--label", "--label-at", "--head-at") and i + 1 < len(argv):
                v = argv[i + 1]
                if a == "--files":
                    with open(v, encoding="utf-8") as f:
                        files = [x.strip() for x in f if x.strip()]
                elif a == "--label":
                    labels.append(v)
                else:
                    times[a[2:].replace("-", "_")] = v
                i += 2
            else:
                files = None
                break
        if files is None or len(times) == 1:
            print("usage: --files LIST [--label NAME ...] [--label-at TIME --head-at TIME] | --github",
                  file=sys.stderr)
            return 2
        errs = pr_errors(dict({"number": "(offline)", "files": files, "labels": labels}, **times))
    for e in errs:
        print("::error::" + e if os.environ.get("GITHUB_ACTIONS") == "true" else "error: " + e)
    if not errs:
        print("ci-change label check: allowed")
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
