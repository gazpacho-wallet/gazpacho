#!/usr/bin/env bash
# The third-party sources every build needs, fetched once per run and checked
# in every job (docs/notes/ci.md, "Shared sources"):
#   secp256k1-zkp at the commit CMakeLists.txt pins, as one git pack;
#   the libsodium and utf8proc tarballs ports/storage/crypto/CMakeLists.txt
#   pins by SHA-256.
#
# usage: sources.sh pack TREE DIR    fetch what TREE pins into DIR (one job)
#        sources.sh use TREE DIR     take them from DIR, or fetch them if DIR is
#                                    missing or empty (with a ::warning::), and
#                                    point git and CMake at them for the rest
#                                    of the job
#        sources.sh check TREE BUILD the secp256k1-zkp a configure put in BUILD
#                                    is the pinned commit, unchanged
#
# TREE's own files say what is pinned, never DIR. A DIR that is present and
# not exactly what TREE pins is refused (exit 1), not fetched again: a shared
# copy that is wrong is a fault to look at. git computes every object's name
# from its content when it reads a pack, so a pack cannot hold other content
# under the pinned commit's name.
#
# "use" leaves a local git repository holding that one commit and tells git to
# read it wherever secp256k1-zkp's URL is cloned (url.<local>.insteadOf). CMake
# clones it and checks out its GIT_TAG as always, in the job's own build and in
# every tree a mutation tool configures; no tool has to know. The tarballs go
# through GZ_DEPS_DIR, and CMake checks their SHA-256 again.
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
retry() { "$BASH" "$here/retry.sh" "$@"; }
die() { echo "::error::shared sources: $*" >&2; exit 1; }
[ $# -eq 3 ] || { echo "usage: sources.sh pack|use|check TREE DIR" >&2; exit 2; }
mode=$1; tree=$2; dir=$3

one() {   # FILE SED-EXPRESSION: the one value it prints
  local v
  v=$(sed -n "$2" "$tree/$1") || die "cannot read $1"
  [ -n "$v" ] && [ "$(printf '%s\n' "$v" | wc -l)" -eq 1 ] || die "no single pin in $1"
  printf '%s\n' "$v"
}
top=CMakeLists.txt
decl='/^FetchContent_Declare(secp256k1-zkp$/,/^)$/'
url=$(one "$top" "$decl s/^ *GIT_REPOSITORY  *\([^ ]*\)\$/\1/p")
pin=$(one "$top" "$decl s/^ *GIT_TAG  *\([0-9a-f]\{40\}\)\$/\1/p")
packname=secp256k1-zkp-$pin.pack

# A ref older than the storage layer has no tarballs.
crypto=ports/storage/crypto/CMakeLists.txt
names=("$packname")
if [ -f "$tree/$crypto" ]; then
  sv=$(one "$crypto" 's/^set(GZ_SODIUM_VERSION \([0-9.]*\))$/\1/p')
  ss=$(one "$crypto" 's/^set(GZ_SODIUM_SHA256 \([0-9a-f]\{64\}\))$/\1/p')
  uv=$(one "$crypto" 's/^set(GZ_UTF8PROC_VERSION \([0-9.]*\))$/\1/p')
  us=$(one "$crypto" 's/^set(GZ_UTF8PROC_SHA256 \([0-9a-f]\{64\}\))$/\1/p')
  st=libsodium-$sv.tar.gz; ut=utf8proc-$uv.tar.gz
  names+=("$st" "$ut")
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export GIT_TERMINAL_PROMPT=0

clean_at_pin() {   # CHECKOUT: HEAD is the pin, and the files are the commit's
  local head dirty
  head=$(git -C "$1" rev-parse --verify HEAD) || die "no commit in $1"
  [ "$head" = "$pin" ] || die "secp256k1-zkp is at $head, not the pinned $pin"
  # Read every file again, whatever the index remembers of it.
  rm -f "$1/.git/index"
  git -C "$1" -c core.fsmonitor=false read-tree HEAD || die "cannot read the pinned tree"
  dirty=$(git -C "$1" -c core.fsmonitor=false -c core.fileMode=true status --porcelain --ignored --untracked-files=all) ||
    die "git status failed in $1"
  [ -z "$dirty" ] || die "secp256k1-zkp differs from the pinned commit: $(printf '%s\n' "$dirty" | head -n 5 | tr '\n' ';')"
}

if [ "$mode" = check ]; then
  src=$dir/_deps/secp256k1-zkp-src
  [ -e "$src/.git" ] || die "no secp256k1-zkp checkout in $dir/_deps"
  clean_at_pin "$src"
  echo "secp256k1-zkp in this build: $pin, clean"
  exit 0
fi

tarball() {   # SHA256 FILE URL...: the first URL that serves the pinned file
  local sum=$1 out=$2 u; shift 2
  for u in "$@"; do
    # Within one try's limit (retry.sh), so that a second host gets its turn.
    curl -fsSL --max-time 80 --proto '=https' -o "$out" "$u" &&
      printf '%s  %s\n' "$sum" "$out" | sha256sum --check --strict --quiet && return 0
  done
  return 1
}
fetch() {   # into the empty folder $1
  local g=$work/fetch
  git init -q --bare "$g"
  # Straight from its URL, whatever this machine's git configuration says.
  retry env GIT_CONFIG_GLOBAL=/dev/null git -C "$g" fetch -q --no-tags --depth=1 "$url" "$pin" ||
    die "cannot fetch secp256k1-zkp"
  printf '%s\n' "$pin" | git -C "$g" pack-objects -q --revs --stdout > "$1/$packname"
  if [ -f "$tree/$crypto" ]; then
    export -f tarball
    retry "$BASH" -c 'tarball "$@"' tarball "$ss" "$1/$st" \
      "https://download.libsodium.org/libsodium/releases/$st" \
      "https://github.com/jedisct1/libsodium/releases/download/$sv-RELEASE/$st" || die "cannot fetch $st"
    retry "$BASH" -c 'tarball "$@"' tarball "$us" "$1/$ut" \
      "https://github.com/JuliaStrings/utf8proc/releases/download/v$uv/$ut" || die "cannot fetch $ut"
  fi
}
verify() {   # the folder $1; leaves the checked repository in $work/repo
  local have want probe=$work/probe r=$work/repo
  have=$(cd "$1" && find . -mindepth 1 | sort)
  want=$(printf './%s\n' "${names[@]}" | sort)
  [ "$have" = "$want" ] || die "the folder holds other files than the pinned ones: $(printf '%s' "$have" | tr '\n' ' ')"
  for n in "${names[@]}"; do
    [ -f "$1/$n" ] && [ ! -L "$1/$n" ] || die "$n is not a regular file"
  done
  if [ -f "$tree/$crypto" ]; then
    (cd "$1" && printf '%s  %s\n%s  %s\n' "$ss" "$st" "$us" "$ut" | sha256sum --check --strict --quiet) ||
      die "a tarball does not have its pinned SHA-256"
  fi
  # index-pack names each object by its content; the pinned commit must be there,
  # and complete (fsck, and the checkout below, need every tree and file of it).
  git init -q --bare "$r"
  git -C "$r" index-pack --stdin < "$1/$packname" > /dev/null || die "not a sound git pack"
  [ "$(git -C "$r" cat-file -t "$pin" 2>/dev/null)" = commit ] || die "the pinned commit $pin is not in the pack"
  printf '%s\n' "$pin" > "$r/shallow"
  git -C "$r" update-ref refs/heads/pinned "$pin"
  git -C "$r" symbolic-ref HEAD refs/heads/pinned
  git -C "$r" fsck --full --no-dangling > /dev/null || die "the pack does not hold the whole pinned commit"
  git clone -q --no-checkout "file://$r" "$probe" || die "cannot clone the shared copy"
  git -C "$probe" -c advice.detachedHead=false checkout -q "$pin" -- || die "cannot check out the pinned commit"
  clean_at_pin "$probe"
}

case "$mode" in
pack)
  [ ! -e "$dir" ] || die "$dir exists already"
  mkdir -p "$work/new"
  fetch "$work/new"
  verify "$work/new"
  mkdir -p "$(dirname "$dir")"
  mv "$work/new" "$dir"
  echo "packed: ${names[*]}"
  ;;
use)
  if [ -n "$(ls -A "$dir" 2>/dev/null)" ]; then
    from="this run's shared copy"
  else
    [ ! -e "$dir" ] || [ -d "$dir" ] || die "$dir is not a folder"
    from="their own hosts (no shared copy in this run)"
    dir=$work/new; mkdir "$dir"
    echo "::warning::shared sources: no copy to use (this run has none, or its download failed or did not match its digest: see the step before); fetching them from their own hosts"
    fetch "$dir"
  fi
  verify "$dir"
  keep=${GZ_SOURCES_HOME:-$HOME/.gz-sources}
  rm -rf "$keep"; mkdir -p "$keep/tarballs"
  mv "$work/repo" "$keep/secp256k1-zkp.git"
  git config --global "url.file://$keep/secp256k1-zkp.git.insteadOf" "$url"
  # What a clone of the usual URL now gives.
  [ "$(git ls-remote "$url" HEAD | cut -f1)" = "$pin" ] || die "git does not read the local copy"
  if [ -f "$tree/$crypto" ]; then
    cp "$dir/$st" "$dir/$ut" "$keep/tarballs/"
    if [ -n "${GITHUB_ENV:-}" ]; then echo "GZ_DEPS_DIR=$keep/tarballs" >> "$GITHUB_ENV"; fi
  fi
  echo "secp256k1-zkp $pin${st:+, $st, $ut}: checked, from $from"
  ;;
*) echo "usage: sources.sh pack|use|check TREE DIR" >&2; exit 2 ;;
esac
