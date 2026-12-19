#!/bin/sh
# Check the test oracle's files byte for byte against the SHA-256 sums in
# tests/oracle/IMPORT.md: the files vendored from upstream draft #508 at
# 6e79b537 (tests/oracle/upstream/) and the units the oracle takes from
# core/superscalar/ because they are byte-identical at 6e79b537.
#
# Fails if a listed file is missing or differs, if a file under
# tests/oracle/upstream/ is not listed, if the table cannot be read, or if
# its rows for tests/oracle/upstream/ are not exactly the boundary check's
# own list (ORACLE_PINS in tools/check-signer-boundary.sh). The
# vendored files are never edited; a new pin rewrites the table.
#
# usage: tests/oracle/check-oracle-import.sh      (from anywhere)
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
table=$root/tests/oracle/IMPORT.md
[ -f "$table" ] || { echo "FAIL: tests/oracle/IMPORT.md not found"; exit 1; }

sums=$(mktemp)
trap 'rm -f "$sums" "$sums.script" "$sums.table"' EXIT

# Rows look like: | path from the repository root | upstream path | <64 hex> |
awk -F'|' 'NF >= 5 {
    p = $2; h = $4
    gsub(/^[ \t`]+|[ \t`]+$/, "", p); gsub(/^[ \t`]+|[ \t`]+$/, "", h)
    if (h ~ /^[0-9a-f]{64}$/) print h "  " p
}' "$table" > "$sums"

listed=$(wc -l < "$sums" | tr -d ' ')
[ "$listed" -gt 0 ] || { echo "FAIL: no SHA-256 rows in tests/oracle/IMPORT.md"; exit 1; }

fail=0
if ! (cd "$root" && sha256sum --check --strict --quiet "$sums"); then
    fail=1
fi

present=$(cd "$root" && find tests/oracle/upstream -type f | sort)
known=$(awk '{ print $2 }' "$sums" | sort)
for f in $present; do
    printf '%s\n' "$known" | grep -qxF "$f" || { echo "FOUND unlisted file: $f"; fail=1; }
done

# The boundary check's own list of the vendored files (ORACLE_PINS in
# tools/check-signer-boundary.sh, the list that counts) and this table's rows
# for tests/oracle/upstream/ must be the same (path, SHA-256) pairs.
script=$root/tools/check-signer-boundary.sh
awk '/^ORACLE_PINS=/ { on = 1; next } on && /^'"'"'/ { exit } on && NF == 2 { print $1 "  " $2 }' "$script" | sort > "$sums.script"
grep '  tests/oracle/upstream/' "$sums" | sort > "$sums.table"
if [ ! -s "$sums.script" ]; then
    echo "FAIL: no ORACLE_PINS list in tools/check-signer-boundary.sh"; fail=1
elif ! cmp -s "$sums.script" "$sums.table"; then
    echo "FAIL: tests/oracle/IMPORT.md and ORACLE_PINS in tools/check-signer-boundary.sh differ:"
    diff "$sums.table" "$sums.script" | sed 's/^/    /' || true
    fail=1
fi

if [ "$fail" -ne 0 ]; then
    echo "FAIL: the test oracle does not match tests/oracle/IMPORT.md"
    exit 1
fi
echo "PASS: $listed files of the test oracle match the SHA-256 sums in tests/oracle/IMPORT.md"
