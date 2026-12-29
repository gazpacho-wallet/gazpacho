#!/usr/bin/env bash
# Install Ubuntu packages. Every apt step of CI goes through this script.
#
# A slow mirror is not a failed one, so apt never leaves it: on 2026-12-28 one
# job's packages took 25 minutes instead of seconds, the job ran out of its
# time and a whole merge-queue run was lost. So each try has a hard limit:
#   - 4 tries, with 15, 30 and 60 seconds between them;
#   - in each, 3 minutes to read the lists and download, then 3 minutes to
#     unpack what was downloaded (nothing is fetched then);
#   - from the second try on, the runner's own mirror (azure.archive.ubuntu.com)
#     is out of apt's lists and archive.ubuntu.com serves the same archive. A
#     download cut short resumes.
# apt checks every list's signature and every package against the signed lists,
# on every mirror; no option here changes that. Packages that are all installed
# already are left as they are. On failure the last line says what failed.
#
# usage: apt.sh PACKAGE...
#        apt.sh --playwright BROWSER   the packages the Playwright of the
#          current folder names for BROWSER, without recommended ones, as
#          "playwright install --with-deps" installs them
# For the test only: GZ_APT_LIMIT (seconds), GZ_APT_DELAYS, GZ_APT_ETC.
set -u
limit=${GZ_APT_LIMIT-180}
delays=${GZ_APT_DELAYS-15 30 60}
etc=${GZ_APT_ETC-/etc/apt}
fail() { echo "::error::apt.sh: $*" >&2; exit 1; }
[ $# -gt 0 ] || { echo "usage: apt.sh PACKAGE... | --playwright BROWSER" >&2; exit 2; }
options=(-y -o Dpkg::Use-Pty=0 -o DPkg::Lock::Timeout=60)
if [ "$1" = --playwright ]; then
  [ $# -eq 2 ] || { echo "usage: apt.sh --playwright BROWSER" >&2; exit 2; }
  names=$(npx playwright install-deps --dry-run "$2" |
    sed -n 's/.*apt-get install -y --no-install-recommends \([a-z0-9][a-z0-9.+ -]*\).*/\1/p')
  [ -n "$names" ] || fail "cannot read the packages Playwright needs for $2"
  read -r -a names <<< "$names"
  set -- "${names[@]}"
  options+=(--no-install-recommends)
fi
for p in "$@"; do
  [[ "$p" =~ ^[a-z0-9][a-z0-9.+-]*$ ]] || fail "not a package name: $p"
done

installed() {
  local p
  for p in "$@"; do
    [ "$(dpkg-query -W -f='${db:Status-Status}' "$p" 2>/dev/null)" = installed ] || return 1
  done
}
if installed "$@"; then echo "apt.sh: already installed: $*"; exit 0; fi

# As root, so that the limit can stop it, and with every child in its group.
limited() { sudo timeout -k 10 "$limit" env DEBIAN_FRONTEND=noninteractive "$@" < /dev/null; }
next_mirror() {
  local f list=$etc/apt-mirrors.txt
  if [ -f "$list" ]; then
    sudo sed -i '/azure\.archive\.ubuntu\.com/d' "$list"
    grep -q '^[^#]*://' "$list" || echo 'https://archive.ubuntu.com/ubuntu/' | sudo tee "$list" > /dev/null
  fi
  for f in "$etc/sources.list" "$etc"/sources.list.d/ubuntu.sources; do
    [ ! -f "$f" ] || sudo sed -i 's/azure\.archive\.ubuntu\.com/archive.ubuntu.com/g' "$f"
  done
}
attempt() {   # sets $what, the part that failed
  local rc
  # A try stopped while unpacking leaves dpkg to be finished first.
  what="finishing an interrupted install"
  if [ -n "$unpacking" ]; then limited dpkg --configure -a || return; fi
  what="reading the package lists"
  start=$SECONDS
  limited apt-get update || return
  # The lists and the download share one limit.
  what="downloading the packages"
  local whole=$limit left=$((limit - (SECONDS - start)))
  [ "$left" -gt 0 ] || return 124
  limit=$left
  limited apt-get install "${options[@]}" --download-only "$@"; rc=$?
  limit=$whole
  [ "$rc" -eq 0 ] || return "$rc"
  what="unpacking the packages"
  unpacking=1
  limited apt-get install "${options[@]}" --no-download "$@"
}

# The runner image's extra list; no job installs anything from it.
sudo rm -f "$etc"/sources.list.d/microsoft-prod.*
unpacking=
n=1
for pause in $delays last; do
  attempt "$@"; rc=$?
  [ "$rc" -ne 0 ] || exit 0
  case "$rc" in 124|137) why="stopped at its limit of $limit s" ;; *) why="status $rc" ;; esac
  [ "$pause" != last ] || break
  echo "::warning::apt.sh: try $n failed $what ($why); again in $pause s from the next mirror"
  next_mirror
  sleep "$pause"
  n=$((n + 1))
done
fail "all $n tries failed, the last one $what ($why); not installed: $*"
