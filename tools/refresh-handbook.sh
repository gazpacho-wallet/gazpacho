#!/usr/bin/env bash
# Refresh docs/handbook.html on the branch handbook-regenerated (the "Handbook
# refresh" workflow, nightly and on a dispatch; docs/notes/ci.md, "The handbook").
#
#   tools/refresh-handbook.sh PYTHON
#
# Run in a full clone with main checked out; PYTHON has the pinned renderer
# (tools/handbook-requirements.txt). Pushes to the remote "origin" only when
# there is something new, and never forces:
#
#   - the committed page is the generator's output: nothing to do (state=current);
#   - the branch already holds the page main's documents build: nothing to do
#     (state=waiting; its pull request waits to be merged);
#   - otherwise one commit that changes only the page, on top of main. If the
#     branch exists, main's commit first takes it in as a second parent with
#     main's tree kept ("merge -s ours"), so the push is a fast-forward and the
#     branch against main still differs in the page only (state=pushed).
#
# Prints state=..., and appends it to $GITHUB_OUTPUT when that is set. The
# workflow opens the pull request; this script only moves the branch.
set -euo pipefail

py=${1:?usage: refresh-handbook.sh PYTHON}
branch=handbook-regenerated
page=docs/handbook.html
cd "$(dirname "$0")/.."

state() {
  echo "state=$1"
  if [ -n "${GITHUB_OUTPUT:-}" ]; then echo "state=$1" >>"$GITHUB_OUTPUT"; fi
}

[ -z "$(git status --porcelain)" ] || { echo "refresh-handbook: the tree is not clean" >&2; exit 1; }

"$py" -I tools/build-handbook.py --as-committed
if git diff --quiet -- "$page"; then
  echo "$page is the generator's output"
  state current
  exit 0
fi
git checkout -q -- "$page"

have=false
if git fetch -q origin "+refs/heads/$branch:refs/remotes/origin/$branch" 2>/dev/null; then
  have=true
  # Does the branch already hold the page main's documents build (with the date it carries)?
  git show "origin/$branch:$page" >"$page"
  "$py" -I tools/build-handbook.py --as-committed
  if git diff --quiet "origin/$branch" -- "$page"; then
    git checkout -q -- "$page"
    echo "$branch already holds the page built from main's documents"
    state waiting
    exit 0
  fi
  git checkout -q -- "$page"
fi

git checkout -q --detach HEAD
if [ "$have" = true ] && ! git merge-base --is-ancestor "origin/$branch" HEAD; then
  git merge -q -s ours --no-edit -m "Merge the earlier regenerated handbook (main's tree kept)" "origin/$branch"
fi
"$py" -I tools/build-handbook.py
git add -- "$page"
git commit -q -m "docs: regenerate the handbook from its documents"
git push -q origin "HEAD:refs/heads/$branch"
echo "$branch pushed: $(git rev-parse HEAD)"
state pushed
