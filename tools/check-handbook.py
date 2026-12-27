#!/usr/bin/env python3
"""CI's "handbook up to date" check (docs/notes/ci.md, "handbook up to date").

    python tools/check-handbook.py [--event EVENT] [--out FILE]

Run it with the interpreter that has the pinned renderer
(tools/handbook-requirements.txt). EVENT is the workflow's event name.

1. Every event: build the page from the tree into FILE (the committed page is
   not touched). The check fails if generation fails: a chapter that cannot be
   read, has no title or no text, or leaves a code fence open, or a link in the
   page that leads nowhere. It does NOT fail when the committed page is behind
   the documents; it says so in a notice. Two queued pull requests that change
   different documents therefore pass together, and neither carries the page.

2. A pull request only (EVENT pull_request): the committed page is refreshed by
   the "Handbook refresh" workflow in a pull request of its own, never by hand
   and never together with other files. So if the pull request changes
   docs/handbook.html:
     a. it must change nothing else, and
     b. the page must be byte for byte what the pull request's own generator
        builds from the pull request's own tree (its head, not its merge with
        main, so main moving on does not fail it).
   The changed files are the merge commit against its first parent. If they
   cannot be listed the check fails (fail closed). A merge group is not judged
   here: each of its pull requests already was.

Exit status: 0 pass, 1 fail, 2 usage. Standard library only.
"""
import filecmp
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PAGE = "docs/handbook.html"
BUILD = ["tools/build-handbook.py", "--as-committed"]
REFRESH = ('it is refreshed only by the "Handbook refresh" workflow, in a pull request of its own '
           '(docs/notes/ci.md, "The handbook")')


def git(*args, cwd=ROOT):
    return subprocess.run(["git", "-C", cwd] + list(args), capture_output=True, text=True)


def fail(msg):
    print("::error::" + msg)
    return 1


def build(out):
    r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, BUILD[0]), BUILD[1], "--out", out],
                       capture_output=True, text=True)
    sys.stdout.write(r.stdout)
    if r.returncode != 0:
        last = (r.stderr.strip().split("\n") or [""])[-1]
        sys.stderr.write(r.stderr)
        return fail("the handbook cannot be generated from this tree: " + last)
    committed = os.path.join(ROOT, PAGE)
    if os.path.isfile(committed) and filecmp.cmp(committed, out, shallow=False):
        print(PAGE + " is the generator's output")
    else:
        print("::notice::%s is behind the documents. That does not fail this check, and this change must not "
              "commit the page: %s." % (PAGE, REFRESH))
    return 0


def page_rule():
    """Rule 2: a pull request that changes the page."""
    parents = git("rev-list", "--parents", "-n", "1", "HEAD")
    if parents.returncode != 0 or len(parents.stdout.split()) != 3:
        return fail("this pull request's changed files cannot be listed: the commit checked out is not "
                    "its merge commit (fail closed)")
    diff = git("diff", "--no-renames", "--name-only", "HEAD^1", "HEAD")
    if diff.returncode != 0:
        return fail("this pull request's changed files cannot be listed: git diff failed (fail closed)")
    changed = [f for f in diff.stdout.split("\n") if f]
    if PAGE not in changed:
        print("this pull request does not change " + PAGE)
        return 0
    others = [f for f in changed if f != PAGE]
    if others:
        return fail("this pull request changes %s together with %d other file(s) (%s). Take the page out "
                    "(git checkout origin/main -- %s): %s." % (PAGE, len(others), " ".join(others[:5]), PAGE, REFRESH))
    with tempfile.TemporaryDirectory() as d:
        tree = os.path.join(d, "head")
        if git("worktree", "add", "--detach", "--force", tree, "HEAD^2").returncode != 0:
            return fail("the pull request's head cannot be checked out to rebuild its page (fail closed)")
        try:
            if not os.path.isfile(os.path.join(tree, PAGE)):
                return fail("this pull request removes " + PAGE)
            r = subprocess.run([sys.executable, "-I", os.path.join(tree, BUILD[0]), BUILD[1]],
                               capture_output=True, text=True)
            same = r.returncode == 0 and git("diff", "--quiet", "--", PAGE, cwd=tree).returncode == 0
        finally:
            git("worktree", "remove", "--force", tree)
    if not same:
        return fail("this pull request changes %s, and the page is not what the generator builds from the "
                    "pull request's own tree: it was edited by hand or built from other documents; %s." % (PAGE, REFRESH))
    print("this pull request changes only %s, and it is the generator's output for its tree" % PAGE)
    return 0


def main(argv):
    event, out = "", None
    while argv:
        if len(argv) >= 2 and argv[0] == "--event":
            event = argv[1]
        elif len(argv) >= 2 and argv[0] == "--out" and argv[1]:
            out = argv[1]
        else:
            sys.stderr.write("usage: check-handbook.py [--event EVENT] [--out FILE]\n")
            return 2
        argv = argv[2:]
    with tempfile.TemporaryDirectory() as d:
        st = build(out or os.path.join(d, "handbook.html"))
    if st == 0 and event == "pull_request":
        st = page_rule()
    return st


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
