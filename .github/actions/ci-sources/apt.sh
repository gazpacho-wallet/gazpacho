#!/usr/bin/env bash
# Install Ubuntu packages, reading the lists again before each new try
# (retry.sh). apt checks every package against the archive's signed lists.
#
# usage: apt.sh PACKAGE...
set -eu
here=$(cd "$(dirname "$0")" && pwd)
[ $# -gt 0 ] || { echo "usage: apt.sh PACKAGE..." >&2; exit 2; }
# The runner image's extra list; no job installs anything from it.
sudo rm -f /etc/apt/sources.list.d/microsoft-prod.*
"$BASH" "$here/retry.sh" sudo sh -c 'apt-get update && apt-get install -y "$@"' apt "$@"
