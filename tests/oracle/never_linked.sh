#!/bin/sh
# The test oracle is in no file given (tests/oracle/oracle_guard.cmake): nm
# must find, defined, none of the functions only upstream draft #508's
# factory_payout.c defines (neither core/superscalar/ nor any Gazpacho code
# has them).
#
# usage: never_linked.sh FILE...          every FILE must be free of them
#        never_linked.sh --expect FILE    FILE must define them all (the
#                                         check's own test: oracle_508)
set -eu
expect=0
if [ "${1:-}" = --expect ]; then expect=1; shift; fi
[ $# -gt 0 ] || { echo "FAIL: no files given"; exit 1; }
ORACLE_ONLY='factory_build_payouts factory_payout_fee factory_member_payout_spk factory_find_payout factory_payout_session_init'
fail=0
n=0
for f in "$@"; do
    syms=$(nm --defined-only "$f" 2>/dev/null | awk '{print $NF}') || { echo "FAIL: nm cannot read $f"; fail=1; continue; }
    [ -n "$syms" ] || { echo "FAIL: nm found no symbols in $f (stripped?)"; fail=1; continue; }
    n=$((n + 1))
    for s in $ORACLE_ONLY; do
        if printf '%s\n' "$syms" | grep -qx "$s"; then
            [ $expect -eq 1 ] || { echo "FAIL: $f defines $s: the test oracle is linked in"; fail=1; }
        elif [ $expect -eq 1 ]; then
            echo "FAIL: $f lacks $s: the check would not see the oracle"; fail=1
        fi
    done
done
[ $fail -eq 0 ] && echo "oracle never linked: $n files checked"
exit $fail
