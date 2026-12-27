#!/usr/bin/env python3
"""Test for the handbook's generator, its CI check and its refresh.

    PYTHON -I tests/tools/test_build_handbook.py

PYTHON has the pinned renderer (tools/handbook-requirements.txt): pages are
really built here, in throwaway repositories that hold copies of the handbook's
inputs. No network. It runs as a step of ci.yml's job "handbook", not under ctest.

1. tools/build-handbook.py: its inputs, the committed build date, --out, and
   every way generation fails (a missing chapter, no title, no text, an open
   code fence, a dead anchor, a dead file link). The links GitHub accepts are
   accepted and work in the page (both reviews of #405, M1): a relative link
   from a chapter outside docs/ or in a subfolder, an anchor to the file's own
   heading, a link to a repository file that is no chapter; with a dead link
   of each form.
2. tools/check-handbook.py, the merge-queue case that dequeued #405: two
   changes to different handbook inputs pass, each as a pull request and both
   together as a merge group, with the committed page behind; a change that
   breaks generation fails, alone and in a group.
3. tools/check-handbook.py, the page rule on a pull request: the page with
   other files fails; a hand-edited page fails; the refresh's page passes, also
   after main moved on; no merge commit fails closed.
4. tools/refresh-handbook.sh against a bare remote: nothing when current; one
   page-only commit when behind; nothing again; a fast-forward when main moved.
5. The workflows' use of them.
"""
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "build-handbook.py")
spec = importlib.util.spec_from_file_location("hb", TOOL)
hb = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hb)
PAGE = "docs/handbook.html"
BRANCH = "handbook-regenerated"
failures = []


def expect(what, cond, detail=""):
    print(("ok   " if cond else "FAIL ") + what + ("" if cond else ": " + str(detail)[-600:]))
    if not cond:
        failures.append(what)


def run(cmd, cwd):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def git(repo, *args):
    rc, out = run(["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", "-c", "commit.gpgsign=false",
                   "-c", "advice.detachedHead=false", "-c", "init.defaultBranch=main"] + list(args), repo)
    if rc != 0:
        raise RuntimeError("git %s: %s" % (" ".join(args), out))
    return out.strip()


def build(repo, *args):
    return run([sys.executable, "-I", "tools/build-handbook.py"] + list(args), repo)


def check(repo, event):
    return run([sys.executable, "-I", "tools/check-handbook.py", "--event", event], repo)


def write(repo, rel, text, mode="w"):
    with open(os.path.join(repo, rel), mode, encoding="utf-8", newline="\n") as f:
        f.write(text)


def change(repo, branch, base, edits, msg):
    """A branch off `base` with one commit; edits: {file: text to append, or None to delete}."""
    git(repo, "checkout", "-q", "-B", branch, base)
    for rel, text in edits.items():
        if text is None:
            git(repo, "rm", "-q", rel)
        else:
            write(repo, rel, text, "a")
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "-m", msg)


def merged(repo, base, *branches):
    """What CI checks out: `base` with each branch merged in turn (a pull request's merge
    commit for one branch, a merge group's head for several)."""
    git(repo, "checkout", "-q", "--detach", base)
    for b in branches:
        git(repo, "merge", "-q", "--no-ff", "--no-edit", b)


try:
    import markdown  # noqa: F401
except ImportError:
    sys.exit("FAIL: this test builds pages; run it with the interpreter that has the pinned renderer "
             "(tools/handbook-requirements.txt)")

# --- 1. the generator -----------------------------------------------------------------
CH1, CH2 = "docs/PLAN.md", "docs/TESTING.md"
# Chapters in a subfolder of docs/ and outside docs/, two of each (M1's links).
SUB, SUB2 = "docs/handoff/README.md", "docs/handoff/2026-11-11-to-superscalar.md"
OUTSIDE, OUTSIDE2 = "spec/safety-rule.md", "spec/signing-round.md"
expect("inputs: two different chapters, the generator and its pin",
       {CH1, CH2, "tools/build-handbook.py", "tools/handbook-requirements.txt"} <= set(hb.inputs()))
expect("inputs: the page is not one", PAGE not in hb.inputs())
expect("inputs: every one is a file in the tree", all(os.path.isfile(os.path.join(ROOT, f)) for f in hb.inputs()))
rc, out = run([sys.executable, "-I", TOOL, "--inputs"], ROOT)
expect("cli: --inputs lists them", rc == 0 and out.split() == hb.inputs(), out)
for bad in (["--bogus"], ["--out"], ["--as-committed", "--inputs"], ["--classify", "x"]):
    rc, out = run([sys.executable, "-I", TOOL] + bad, ROOT)
    expect("cli: %s is a usage error" % " ".join(bad), rc != 0 and "usage" in out, out)
saved = hb.OUT
with tempfile.TemporaryDirectory() as d:
    hb.OUT = os.path.join(d, "handbook.html")
    write(d, "handbook.html", '<script>\n{\n "built": "2026-12-01",\n}\n')
    expect("date: the committed page's date is used", hb.committed_date() == "2026-12-01")
    write(d, "handbook.html", ' "built": "2026-13-45",\n')
    expect("date: an invalid date falls back to today", hb.committed_date() == hb.datetime.date.today().isoformat())
    os.unlink(hb.OUT)
    expect("date: no page falls back to today", hb.committed_date() == hb.datetime.date.today().isoformat())
hb.OUT = saved
expect("links: an anchor in the page and a file in docs/ are alive; others are dead",
       hb.dead_links('<p id="a">x</p><a href="#a">1</a><a class="c" href="#b">2</a><a href="design.html#x">3</a>'
                     '<a href="no-such-file.md">4</a><a href="https://example.invalid/">5</a>'
                     '<a href="../../outside">6</a><code>&lt;a href=&quot;#c&quot;&gt;</code>')
       == ["#b", "../../outside", "no-such-file.md"])
expect("anchors: a file's headings as GitHub names them, each with the part of the page that holds it",
       hb.own_anchors("# The Title\n\n### Before, any section\n\n## One `code` & more\n\n### Twice\n\n```\n## not a heading\n"
                      "```\n\n## Two\n\n### Twice\n", "c7", ["c7-one", "c7-two"])
       == {"the-title": "c7", "before-any-section": "c7", "one-code--more": "c7-one", "twice": "c7-one",
           "two": "c7-two", "twice-1": "c7-two"})

top = tempfile.mkdtemp(prefix="hb-test-")
try:
    # The throwaway repository: the handbook's inputs, what its links lead to, and the tools.
    repo = os.path.join(top, "repo")
    files = set(hb.inputs()) | {"tools/check-handbook.py", "tools/refresh-handbook.sh", "docs/design.html"}
    for rel in sorted(files):
        os.makedirs(os.path.dirname(os.path.join(repo, rel)), exist_ok=True)
        shutil.copy(os.path.join(ROOT, rel), os.path.join(repo, rel))
    git(repo, "init", "-q", "-b", "main")
    rc, out = build(repo)
    expect("build: the page builds from the tree's documents", rc == 0 and os.path.isfile(os.path.join(repo, PAGE)), out)
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "-m", "base")
    rc, out = build(repo, "--as-committed", "--out", os.path.join(top, "out.html"))
    expect("build: --as-committed --out writes the same bytes elsewhere and leaves the page alone",
           rc == 0 and open(os.path.join(top, "out.html"), "rb").read() == open(os.path.join(repo, PAGE), "rb").read()
           and git(repo, "status", "--porcelain") == "", out)

    def no_title(text):
        return "\n".join(text.split("\n")[1:])

    # (what, file, its new text from its old text or None to delete it, a word of the message)
    BREAKS = [
        ("a chapter is deleted", CH1, None, "cannot be read"),
        ("a chapter loses its title", CH1, no_title, "title"),
        ("a chapter has no text", CH2, lambda t: "# A title and nothing else\n", "no text"),
        ("a code fence is left open", CH1, lambda t: t + "\n```\nnever closed\n", "code fence"),
        ("a link to an anchor that is not in the page", CH2, lambda t: t + "\n[there](#no-such-anchor)\n",
         CH2 + ": #no-such-anchor"),
        ("a link to a file that is not in the repository", CH2, lambda t: t + "\n[there](no-such-file.md)\n",
         CH2 + ": no-such-file.md"),
    ]
    for n, (what, rel, edit, _) in enumerate(BREAKS):
        git(repo, "checkout", "-q", "-B", "break%d" % n, "main")
        if edit is None:
            git(repo, "rm", "-q", rel)
        else:
            write(repo, rel, edit(open(os.path.join(repo, rel), encoding="utf-8").read()))
        git(repo, "commit", "-q", "-am", what)
    for n, (what, _, _, word) in enumerate(BREAKS):
        git(repo, "checkout", "-q", "--detach", "break%d" % n)
        rc, out = build(repo, "--out", os.path.join(top, "broken.html"))
        expect("build fails: %s (and names it)" % what, rc != 0 and word in out and "Traceback" not in out, out)

    # The links GitHub accepts (M1): each is read from the chapter's own file and directory, and the page
    # gets a link that works from docs/. One commit with all three forms builds; then one dead link of each.
    cid = {rel: "c%d" % i for i, (_, rel, _) in enumerate(hb.CHAPTERS, 1)}
    change(repo, "links", "main", {
        "NOTES.txt": "a repository file that is no chapter\n",
        SUB: "\n## Links from a subfolder\n\n[plan](../PLAN.md) [sibling](%s) [root](/docs/PLAN.md#x)\n" % os.path.basename(SUB2),
        OUTSIDE: "\n## Links from outside docs\n\n[testing](../docs/TESTING.md) [beside](%s)\n" % os.path.basename(OUTSIDE2),
        CH2: "\n## Links to itself\n\n### A sub heading, `here`\n\n[sub](#a-sub-heading-here) [section](#links-to-itself) "
             "[named](TESTING.md#links-to-itself) [itself](TESTING.md) [page](#%s)\n" % cid[CH1],
        CH1: "\n## Links to other files\n\n[notes](../NOTES.txt) [folder](../tools/) [tool](../tools/build-handbook.py?plain=1#L1)\n",
    }, "links GitHub accepts")
    git(repo, "branch", "-f", "linkbase", "HEAD")
    rc, out = build(repo, "--out", os.path.join(top, "links.html"))
    page = open(os.path.join(top, "links.html"), encoding="utf-8").read() if rc == 0 else ""

    def link(text):
        m = re.search(r'<a href="([^"]*)">%s</a>' % text, page)
        return m.group(1) if m else None
    expect("links: the three forms GitHub accepts build", rc == 0, out)
    expect("links: from a chapter in a subfolder, read from its own directory and rewritten for the page",
           (link("plan"), link("sibling"), link("root")) == ("PLAN.md", SUB2[len("docs/"):], "PLAN.md#x"),
           (link("plan"), link("sibling"), link("root")))
    expect("links: from a chapter outside docs/, read from its own directory and rewritten for the page",
           link("testing") == "TESTING.md" and '<a href="../%s">beside</a>' % OUTSIDE2 in page, link("testing"))
    sid = cid[CH2] + "-links-to-itself"
    expect("links: an anchor to the file's own heading leads to the part of the page that holds it",
           (link("sub"), link("section"), link("named"), link("itself"), link("page"))
           == ("#" + sid, "#" + sid, "#" + sid, "TESTING.md", "#" + cid[CH1]) and '<details id="%s">' % sid in page,
           (link("sub"), link("section"), link("named"), link("itself"), link("page")))
    expect("links: a repository file that is no chapter, a directory and a query are accepted",
           (link("notes"), link("folder"), link("tool"))
           == ("../NOTES.txt", "../tools", "../tools/build-handbook.py?plain=1#L1"),
           (link("notes"), link("folder"), link("tool")))
    # (what, file, the dead link: it names something that exists, but not from where GitHub reads it)
    DEAD = [
        ("a subfolder's link that only resolves from docs/", SUB, "PLAN.md"),
        ("a link from outside docs/ that only resolves from docs/", OUTSIDE, "TESTING.md"),
        ("an anchor that is a heading of another file only", CH1, "#links-to-itself"),
        ("the file's own name with an anchor it does not have", CH2, "TESTING.md#links-to-other-files"),
        ("a link to a file that is in no directory of the repository", CH1, "../NO-SUCH-NOTES.txt"),
        ("a link that leaves the repository", CH1, "../../NOTES.txt"),
    ]
    for what, rel, href in DEAD:
        git(repo, "checkout", "-q", "--detach", "linkbase")
        write(repo, rel, "\n[dead](%s)\n" % href, "a")
        rc, out = build(repo, "--out", os.path.join(top, "broken.html"))
        expect("build fails: %s (and names the file and the link)" % what,
               rc != 0 and "%s: %s" % (rel, href) in out and "1 link(s)" in out and "Traceback" not in out, out)
        git(repo, "checkout", "-q", "--", rel)
    git(repo, "checkout", "-q", "--detach", "main")

    # --- 2. the merge-queue case --------------------------------------------------------
    change(repo, "pr-a", "main", {CH1: "\n## Added by A\n\nText from A.\n"}, "A changes one document")
    change(repo, "pr-b", "main", {CH2: "\n## Added by B\n\nText from B.\n"}, "B changes another document")
    for b in ("pr-a", "pr-b"):
        merged(repo, "main", b)
        rc, out = check(repo, "pull_request")
        expect("queue: %s alone, as a pull request, passes without the page" % b,
               rc == 0 and "::notice::" in out and "behind" in out and "::error::" not in out, out)
    merged(repo, "main", "pr-a", "pr-b")
    rc, out = check(repo, "merge_group")
    expect("queue: A and B together, as a merge group, pass", rc == 0 and "::error::" not in out, out)
    expect("queue: and the committed page is behind them (the comparison that dequeued #405 would fail here)",
           "::notice::" in out and "behind" in out, out)
    rc, built = build(repo, "--out", os.path.join(top, "group.html"))
    text = open(os.path.join(top, "group.html"), encoding="utf-8").read() if rc == 0 else ""
    expect("queue: the group's page holds both changes", "Text from A." in text and "Text from B." in text, built)
    expect("queue: the check leaves the tree as it was", git(repo, "status", "--porcelain") == "")
    for ev in ("schedule", "workflow_dispatch", ""):
        rc, out = check(repo, ev)
        expect("queue: a page behind its documents passes on %s too" % (ev or "no event"), rc == 0, out)

    for n, (what, _, _, word) in enumerate(BREAKS):
        merged(repo, "main", "break%d" % n)
        rc, out = check(repo, "pull_request")
        expect("broken: %s fails as a pull request" % what, rc == 1 and "::error::" in out and word in out, out)
    merged(repo, "main", "pr-a", "break4")
    rc, out = check(repo, "merge_group")
    expect("broken: a merge group of A and a change that breaks generation fails", rc == 1 and "::error::" in out, out)
    merged(repo, "main", "break0", "pr-b")
    rc, out = check(repo, "merge_group")
    expect("broken: so does one whose first entry deleted a chapter", rc == 1 and "cannot be read" in out, out)

    # --- 3. the page rule on a pull request --------------------------------------------
    git(repo, "checkout", "-q", "-B", "pr-both", "pr-a")
    build(repo)
    git(repo, "commit", "-q", "-am", "A regenerates the page too")
    merged(repo, "main", "pr-both")
    rc, out = check(repo, "pull_request")
    expect("page: a pull request that changes a document and the page fails",
           rc == 1 and "together with 1 other file" in out and CH1 in out, out)
    rc, out = check(repo, "merge_group")
    expect("page: (a merge group is not judged by the page rule)", rc == 0, out)

    git(repo, "checkout", "-q", "-B", "pr-hand", "main")
    page = open(os.path.join(repo, PAGE), encoding="utf-8").read()
    write(repo, PAGE, page.replace("Gazpacho Handbook", "Gazpacho Handbook, edited", 1))
    git(repo, "commit", "-q", "-am", "a hand edit")
    merged(repo, "main", "pr-hand")
    rc, out = check(repo, "pull_request")
    expect("page: a hand-edited page fails", rc == 1 and "edited by hand" in out, out)
    git(repo, "checkout", "-q", "-B", "pr-date", "main")
    write(repo, PAGE, page.replace("Built on 20", "Built on 19", 1))
    git(repo, "commit", "-q", "-am", "a hand edit in a date line")
    merged(repo, "main", "pr-date")
    rc, out = check(repo, "pull_request")
    expect("page: a hand edit inside a date line fails", rc == 1 and "edited by hand" in out, out)
    change(repo, "pr-gone", "main", {PAGE: None}, "the page removed")
    merged(repo, "main", "pr-gone")
    rc, out = check(repo, "pull_request")
    expect("page: a pull request that removes the page fails", rc == 1 and "removes" in out, out)

    git(repo, "checkout", "-q", "--detach", "pr-a")
    rc, out = check(repo, "pull_request")
    expect("page: no merge commit fails closed on a pull request", rc == 1 and "fail closed" in out, out)
    expect("page: the rule leaves no worktree behind", git(repo, "worktree", "list").count("\n") == 0)

    # --- 4. the refresh, and its pull request under the page rule ----------------------
    bare = os.path.join(top, "origin.git")
    git(top, "clone", "-q", "--bare", repo, bare)
    work = os.path.join(top, "work")

    def refresh():
        shutil.rmtree(work, ignore_errors=True)
        git(top, "clone", "-q", "--branch", "main", bare, work)
        env = dict(os.environ, GIT_AUTHOR_NAME="t", GIT_AUTHOR_EMAIL="t@example.invalid",
                   GIT_COMMITTER_NAME="t", GIT_COMMITTER_EMAIL="t@example.invalid",
                   GITHUB_OUTPUT=os.path.join(top, "gh-output"))
        r = subprocess.run(["bash", "tools/refresh-handbook.sh", sys.executable], cwd=work, env=env,
                           capture_output=True, text=True)
        git(repo, "fetch", "-q", bare, "+refs/heads/*:refs/remotes/o/*")
        m = re.search(r"^state=(\w+)$", r.stdout, re.M)
        return r.returncode, m.group(1) if m else "", r.stdout + r.stderr

    def head():
        rc, out = run(["git", "rev-parse", "--verify", "--quiet", "refs/heads/" + BRANCH], bare)
        return out.strip()

    def land(branch):
        """The merge queue lands a pull request: main takes it as a merge commit."""
        merged(repo, "main", branch)
        git(repo, "branch", "-f", "main", "HEAD")
        git(repo, "push", "-q", bare, "main")

    rc, state, out = refresh()
    expect("refresh: a current page pushes nothing", rc == 0 and state == "current" and head() == "", out)
    land("pr-a")
    rc, state, out = refresh()
    h1 = head()
    expect("refresh: a page behind main pushes the branch", rc == 0 and state == "pushed" and h1 != "", out)
    expect("refresh: the state reaches the workflow", open(os.path.join(top, "gh-output")).read().split() ==
           ["state=current", "state=pushed"])
    expect("refresh: the branch differs from main in the page only",
           git(repo, "diff", "--name-only", "main", "o/" + BRANCH) == PAGE)
    expect("refresh: the pushed page holds A's text", "Text from A." in git(repo, "show", "o/%s:%s" % (BRANCH, PAGE)))
    merged(repo, "main", "o/" + BRANCH)
    rc, out = check(repo, "pull_request")
    expect("refresh: its pull request passes the page rule",
           rc == 0 and "is the generator's output for its tree" in out, out)
    rc, state, out = refresh()
    expect("refresh: a second run pushes nothing", rc == 0 and state == "waiting" and head() == h1, out)

    land("pr-b")
    merged(repo, "main", "o/" + BRANCH)
    rc, out = check(repo, "pull_request")
    expect("refresh: its pull request still passes after main's documents moved on (page behind: a notice)",
           rc == 0 and "::notice::" in out and "::error::" not in out, out)
    rc, state, out = refresh()
    h2 = head()
    expect("refresh: main moved, so the branch moves", rc == 0 and state == "pushed" and h2 not in ("", h1), out)
    expect("refresh: by a fast-forward (nothing forced)",
           run(["git", "merge-base", "--is-ancestor", h1, h2], bare)[0] == 0)
    expect("refresh: the branch still differs from main in the page only",
           git(repo, "diff", "--name-only", "main", "o/" + BRANCH) == PAGE)
    text = git(repo, "show", "o/%s:%s" % (BRANCH, PAGE))
    expect("refresh: the page holds A's and B's text", "Text from A." in text and "Text from B." in text)
    merged(repo, "main", "o/" + BRANCH)
    rc, out = check(repo, "pull_request")
    expect("refresh: the moved branch passes the page rule, and the page is current",
           rc == 0 and "::notice::" not in out, out)
    land("o/" + BRANCH)
    rc, state, out = refresh()
    expect("refresh: once it landed, the page is current and nothing is pushed",
           rc == 0 and state == "current" and head() == h2, out)
finally:
    shutil.rmtree(top, ignore_errors=True)

# --- 5. the workflows -----------------------------------------------------------------
WF = os.path.join(ROOT, ".github", "workflows")
ci = open(os.path.join(WF, "ci.yml")).read()
job = re.search(r"^  handbook:\n((?:(?!^  \S).*\n)*)", ci, re.M)
expect("ci.yml: the job handbook exists", job is not None)
if job:
    j = job.group(1)
    expect("ci.yml: the job keeps its name (branch protection requires it)", "    name: handbook up to date\n" in j)
    expect("ci.yml: it runs the check script with the event",
           re.search(r'tools/check-handbook\.py --event "\$EVENT"', j) is not None
           and "EVENT: ${{ github.event_name }}" in j)
    expect("ci.yml: it compares nothing itself", "git diff" not in j and "exit 1" not in j and "--classify" not in j)
    expect("ci.yml: a pull request's merge commit comes with both parents",
           "fetch-depth: ${{ github.event_name == 'pull_request' && 2 || 1 }}" in j)
    expect("ci.yml: this test runs in the job, with the renderer",
           '"$RUNNER_TEMP/hb/bin/python" -I tests/tools/test_build_handbook.py' in j)
    expect("ci.yml: the built page is uploaded", "actions/upload-artifact@" in j and "handbook.html" in j)
    expect("ci.yml: the job can write nothing", "permissions:" not in j)
rf = open(os.path.join(WF, "handbook-refresh.yml")).read()
expect("refresh workflow: nightly and on a dispatch only",
       re.search(r"^on:\n  schedule:\n    - cron: .*\n  workflow_dispatch:\n\n", rf, re.M) is not None
       and "pull_request" not in rf.split("\njobs:\n")[0])
expect("refresh workflow: reads by default; its one job may push a branch and open a pull request",
       re.search(r"^permissions:\n  contents: read\n", rf, re.M) is not None
       and re.search(r"^    permissions:\n      contents: write\n      pull-requests: write\n", rf, re.M) is not None)
expect("refresh workflow: main only", "github.ref == 'refs/heads/main'" in rf)
expect("refresh workflow: it runs the refresh script", "tools/refresh-handbook.sh" in rf)
expect("refresh workflow: one draft pull request, by its title",
       'gh pr create --draft' in rf and '"Handbook: regenerated"' in rf and "--head handbook-regenerated" in rf)
expect("refresh workflow: nothing is forced or merged", "--force" not in rf and "gh pr merge" not in rf and "--admin" not in rf)

print("%d failure(s)" % len(failures) if failures else "all ok")
sys.exit(1 if failures else 0)
