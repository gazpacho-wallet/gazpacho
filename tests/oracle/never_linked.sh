#!/bin/sh
# The test oracle is in no file given (DESIGN-2-BUILD.md 2.4 (c)). This reads
# the linked files themselves, so no build trick hides the oracle from it: an
# ALIAS, link options, an imported library, the raw objects, a copy of the
# archive. tests/oracle/rename_508.sh gave every symbol #508's factory.c and
# factory_payout.c define a name of its own (gz_oracle508_<name>) in the
# compiled objects, so it finds factory.c too, whose upstream names equal
# the pinned factory.c's.
#
# Taken from the oracle's own archive (ORACLE), so the list is always
# complete: every symbol its members factory.c.o and factory_payout.c.o
# define. The archive must show them all renamed, or the check refuses to
# run (it would not see what kept its upstream name).
#
# A FILE fails if nm finds in it:
#   - any symbol named gz_oracle508_*, defined or referenced (every symbol,
#     global or local, of both vendored files, however linked);
#   - defined or referenced under its upstream name, any global
#     factory_payout.c defines but the names C reserves to the compiler
#     (none of them exists in core/superscalar/ or
#     any Gazpacho code): a copy of the source compiled into the file. A copy
#     of factory.c alone calls three of them (factory_build_payouts,
#     factory_free_payouts, factory_sign_payouts_local), so it is found
#     too, and so is any stub written to satisfy those calls.
#   - the text of one message only #508's factory.c has (FACTORY_TEXT,
#     upstream/src/factory.c:1325-1326; neither core/superscalar/ nor any
#     Gazpacho code has it): #508's factory.c compiled into the file under
#     any names, even copied with its payout calls left unresolved.
#
# usage: never_linked.sh --oracle ORACLE FILE...         every FILE must be free of them
#        never_linked.sh --oracle ORACLE --expect FILE   FILE must define every global of
#                                                        both vendored files, renamed (the
#                                                        check's own test: oracle_508)
set -eu
P=gz_oracle508_
FACTORY_TEXT='factory_set_leaf_channel_spk: script of participant %u is not the key-path P2TR of MuSig2(member, LSP)'
[ "${1:-}" = --oracle ] && [ $# -ge 2 ] || { echo "FAIL: usage: $0 --oracle ORACLE [--expect] FILE..."; exit 1; }
oracle=$2; shift 2
expect=0
if [ "${1:-}" = --expect ]; then expect=1; shift; fi
[ $# -gt 0 ] || { echo "FAIL: no files given"; exit 1; }

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT INT TERM

# The archive's vendored members, as "member type name" lines.
nm -A --defined-only "$oracle" > "$tmp/oracle.nm" 2>/dev/null || { echo "FAIL: nm cannot read $oracle"; exit 1; }
awk -v P="$P" '{
        split($1, a, ":"); m = a[2]
        if (m != "factory.c.o" && m != "factory_payout.c.o" && m != "factory.c.obj" && m != "factory_payout.c.obj") next
        if (NF < 3 || $NF ~ /^\./) next
        # a name C reserves to the implementation (two underscores, or one and
        # a capital) belongs to the compiler, not to the source: rename_508.sh
        # leaves it (clang ASan defines ___asan_globals_registered in every object)
        if ($NF ~ /^_[_A-Z]/) next
        print m " " $(NF-1) " " $NF
    }' "$tmp/oracle.nm" > "$tmp/vend"
for m in factory.c factory_payout.c; do
    grep -q "^$m\.o\(bj\)\? " "$tmp/vend" || { echo "FAIL: $oracle has no $m object"; exit 1; }
done
if awk -v P="$P" 'index($3, P) != 1 { print "FAIL: " $1 " in " FILENAME " defines " $3 " under its upstream name: the rename is incomplete"; bad = 1 }
        END { exit bad }' "$tmp/vend"; then :; else exit 1; fi
awk '$2 ~ /^[A-Z]$/ { print $3 }' "$tmp/vend" | LC_ALL=C sort -u > "$tmp/globals"
awk -v P="$P" '$1 ~ /^factory_payout\.c/ && $2 ~ /^[A-Z]$/ { print substr($3, length(P) + 1) }' "$tmp/vend" |
    LC_ALL=C sort -u > "$tmp/payout.upstream"
nv=$(wc -l < "$tmp/vend" | tr -d ' ')
ng=$(wc -l < "$tmp/globals" | tr -d ' ')
[ "$ng" -gt 0 ] && [ -s "$tmp/payout.upstream" ] || { echo "FAIL: no global symbols in the vendored objects of $oracle"; exit 1; }

fail=0
n=0
for f in "$@"; do
    if ! nm "$f" > "$tmp/f.nm" 2>/dev/null; then echo "FAIL: nm cannot read $f"; fail=1; continue; fi
    awk 'NF >= 2 { print $(NF-1) " " $NF }' "$tmp/f.nm" > "$tmp/f.syms"
    [ -s "$tmp/f.syms" ] || { echo "FAIL: nm found no symbols in $f (stripped?)"; fail=1; continue; }
    n=$((n + 1))
    if [ $expect -eq 1 ]; then
        awk '$1 ~ /^[A-Z]$/ && $1 != "U" { print $2 }' "$tmp/f.syms" | LC_ALL=C sort -u > "$tmp/f.def"
        LC_ALL=C comm -23 "$tmp/globals" "$tmp/f.def" > "$tmp/missing"
        if [ -s "$tmp/missing" ]; then
            echo "FAIL: $f lacks $(wc -l < "$tmp/missing" | tr -d ' ') of the oracle's $ng renamed globals (first: $(head -1 "$tmp/missing")): the check would not see the oracle"
            fail=1
        fi
        if ! LC_ALL=C grep -q -a -F "$FACTORY_TEXT" "$f"; then
            echo "FAIL: $f lacks the text of #508's factory.c: the check would not see a copy of it"
            fail=1
        fi
        continue
    fi
    awk -v P="$P" 'index($2, P) == 1 { print $2 }' "$tmp/f.syms" | LC_ALL=C sort -u > "$tmp/hit.renamed"
    awk '{ print $2 }' "$tmp/f.syms" | LC_ALL=C sort -u |
        LC_ALL=C comm -12 - "$tmp/payout.upstream" > "$tmp/hit.copy"
    if [ -s "$tmp/hit.renamed" ]; then
        echo "FAIL: $f has $(wc -l < "$tmp/hit.renamed" | tr -d ' ') of the test oracle's symbols: $(head -5 "$tmp/hit.renamed" | tr '\n' ' ')"
        for m in factory.c factory_payout.c; do
            k=$(awk -v m="$m" '$1 == m ".o" || $1 == m ".obj" { print $3 }' "$tmp/vend" | LC_ALL=C sort -u | LC_ALL=C comm -12 - "$tmp/hit.renamed" | wc -l | tr -d ' ')
            [ "$k" -eq 0 ] || echo "      $k of them defined by #508's $m"
        done
        fail=1
    fi
    if LC_ALL=C grep -q -a -F "$FACTORY_TEXT" "$f"; then
        echo "FAIL: $f holds the text of #508's factory.c (\"$FACTORY_TEXT\"): #508's factory.c is compiled into it"
        fail=1
    fi
    if [ -s "$tmp/hit.copy" ]; then
        echo "FAIL: $f defines or calls $(wc -l < "$tmp/hit.copy" | tr -d ' ') of #508's factory_payout.c functions under their upstream names (a copy of the source): $(head -5 "$tmp/hit.copy" | tr '\n' ' ')"
        fail=1
    fi
done
if [ $fail -eq 0 ]; then
    if [ $expect -eq 1 ]; then echo "oracle seen: $n files define all $ng renamed globals of the oracle's vendored files and hold the text of its factory.c"
    else echo "oracle never linked: $n files checked against the $nv symbols of the oracle's vendored files"; fi
fi
exit $fail
