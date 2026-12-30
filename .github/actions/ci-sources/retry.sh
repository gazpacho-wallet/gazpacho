#!/usr/bin/env bash
# Run a command that downloads something, again if it fails: 5 tries, with
# 15, 30, 45 and 90 seconds between them (3 minutes). A host that refuses a
# download often refuses the next ones of the same second too: on 2026-12-28 a
# merge-queue run was lost to three refusals within a second. A try that takes
# 3 minutes is stopped and counts as failed (status 124): a host that hangs or
# trickles would otherwise hold the job until its own limit. The last try's
# status is the command's. Only for commands that may be run twice.
#
# usage: retry.sh COMMAND [ARGUMENT...]
# GZ_RETRY_DELAYS: other pauses (the test's), as "0 0 0 0"; GZ_RETRY_LIMIT:
# another limit for a try, in seconds (the test's).
set -u
[ $# -gt 0 ] || { echo "usage: retry.sh COMMAND [ARGUMENT...]" >&2; exit 2; }
limit=${GZ_RETRY_LIMIT-180}
n=1
for pause in ${GZ_RETRY_DELAYS-15 30 45 90}; do
  timeout -k 10 "$limit" "$@" && exit 0
  echo "retry: try $n failed (${1##*/}); again in $pause s" >&2
  sleep "$pause"
  n=$((n + 1))
done
timeout -k 10 "$limit" "$@"; rc=$?
[ "$rc" -eq 0 ] || echo "::error::a download failed $n times, the last with status $rc: ${1##*/}" >&2
exit "$rc"
