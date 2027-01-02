#!/bin/sh
# Signer purpose 0x0612 is OFF (signer/chan_sweep.c; D-sweeps-1): the shipped
# signer library holds the refusing entry and nothing of the operation.
#   PROD  libgazpacho_signer.a: defines gz_sg_ch_sweep; defines no gzst_*
#         symbol (the operation's test-only names); and the object that
#         defines gz_sg_ch_sweep calls no signing function at all.
#   HOOK  libgazpacho_signer_sweep_test_hook.a (tests only, never shipped):
#         defines gzst_sg_ch_sweep and not gz_sg_ch_sweep, so it cannot stand
#         in for the shipped entry.
# usage: msweep_off_guard.sh PROD HOOK
#        msweep_off_guard.sh --expect-fail PROD HOOK   the check's own test: a
#                                                      library pair that must fail
set -eu
expect=0
if [ "${1:-}" = --expect-fail ]; then expect=1; shift; fi
prod=$1 hook=$2
fail=0
defined() { nm -g --defined-only "$1" 2>/dev/null | awk 'NF >= 3 {print $NF}' | sort -u; }
p=$(defined "$prod"); h=$(defined "$hook")
[ -n "$p" ] && [ -n "$h" ] || { echo "FAIL: nm found no symbols"; exit 1; }
echo "$p" | grep -qx gz_sg_ch_sweep || { echo "FAIL: the shipped signer lacks the refusing entry gz_sg_ch_sweep"; fail=1; }
if echo "$p" | grep -q '^gzst_'; then
    echo "FAIL: the shipped signer holds test-only symbols:"; echo "$p" | grep '^gzst_'; fail=1
fi
# the object of the shipped entry: no signing call among what it needs from elsewhere
obj=$(nm -A -g --defined-only "$prod" 2>/dev/null | awk '$NF == "gz_sg_ch_sweep" {print $1}' | sed 's/:$//' | head -1)
member=${obj##*:}
[ -n "$member" ] || { echo "FAIL: no object defines gz_sg_ch_sweep"; fail=1; }
if [ -n "$member" ]; then
    und=$(nm -A -u "$prod" 2>/dev/null | awk -v m="$member" 'index($1, m ":") {print $NF}' | sort -u)
    if echo "$und" | grep -q -e 'sign' -e 'keypair' -e 'seckey' -e 'sg_ch_secret' -e 'sg_ch_derive'; then
        echo "FAIL: the shipped entry's object reaches signing code:"
        echo "$und" | grep -e 'sign' -e 'keypair' -e 'seckey' -e 'sg_ch_secret' -e 'sg_ch_derive'; fail=1
    fi
fi
echo "$h" | grep -qx gzst_sg_ch_sweep || { echo "FAIL: the test hook lacks gzst_sg_ch_sweep"; fail=1; }
if echo "$h" | grep -qx gz_sg_ch_sweep; then echo "FAIL: the test hook defines the shipped entry's name"; fail=1; fi
if [ $expect -eq 1 ]; then
    [ $fail -ne 0 ] && { echo "signer 0x0612 guard: the bad pair is refused"; exit 0; }
    echo "FAIL: the guard passed a pair it must refuse"; exit 1
fi
[ $fail -eq 0 ] && echo "signer 0x0612 guard: the shipped signer refuses and holds no sweep operation"
exit $fail
