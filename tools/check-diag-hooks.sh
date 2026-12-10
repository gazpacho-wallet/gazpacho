#!/bin/sh
# One place per boundary (spec/diagnostics.md 6.2, DG-6).
#   sh tools/check-diag-hooks.sh SOURCE_ROOT [--self-test]
# The rules and their self-test are in check-diag-hooks.py: source-level,
# comments and strings blanked first, as check-signer-boundary.sh does.
set -eu
here=$(dirname "$0")
exec python3 -I "$here/check-diag-hooks.py" "$@"
