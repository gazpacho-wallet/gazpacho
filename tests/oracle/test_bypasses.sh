#!/bin/sh
# CTest oracle_bypasses: every way round the test oracle's guards that the
# reviews of #221 found (an ALIAS, link options, an imported library, a copied
# source) and a few more (the raw objects, a copy of the archive, a copy of
# factory.c alone, with or without stubs for its payout calls) must fail:
#   1. at configure time, tests/oracle/oracle_guard.cmake refuses each
#      (tests/oracle/bypass/guard, one configure per variant; the control
#      must configure);
#   2. built for real from the oracle's archive (tests/oracle/bypass/
#      artefacts), tests/oracle/never_linked.sh fails on each program and
#      passes on the control.
#
# usage: test_bypasses.sh CMAKE CC WORKDIR ORACLE_ARCHIVE ORACLE_INC SECP_INC
set -eu
[ $# -eq 6 ] || { echo "usage: $0 CMAKE CC WORKDIR ORACLE_ARCHIVE ORACLE_INC SECP_INC"; exit 2; }
cmake=$1; cc=$2; work=$3; archive=$4; oinc=$5; secp=$6
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
rm -rf "$work"
mkdir -p "$work"
fail=0
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; fail=1; }

# 1. The configure-time guard.
for v in none direct alias alias_link_only link_options imported copied_source objects; do
    if "$cmake" -S "$here/bypass/guard" -B "$work/guard-$v" -DCMAKE_C_COMPILER="$cc" -DGZ_BYPASS=$v \
            > "$work/guard-$v.log" 2>&1; then
        if [ $v = none ]; then ok "guard: the control configures"; else bad "guard: $v configured"; sed 's/^/    /' "$work/guard-$v.log" | tail -5; fi
    else
        if [ $v = none ]; then bad "guard: the control does not configure"; sed 's/^/    /' "$work/guard-$v.log" | tail -20
        elif grep -q "oracle_guard.cmake" "$work/guard-$v.log"; then ok "guard: $v refused ($(grep -o '[A-Za-z_-]* \(links\|compiles\|names\|is an imported\|has the\)[a-z ]*' "$work/guard-$v.log" | head -1))"
        else bad "guard: $v failed, but not in the guard"; sed 's/^/    /' "$work/guard-$v.log" | tail -20; fi
    fi
done

# 2. The linked-file check, on programs built from the real archive.
mkdir -p "$work/obj"
(cd "$work/obj" && ar x "$archive" factory.c.o) || { bad "artefacts: no factory.c.o in $archive"; exit 1; }
if ! "$cmake" -S "$here/bypass/artefacts" -B "$work/art" -DCMAKE_C_COMPILER="$cc" -DCMAKE_BUILD_TYPE=Release \
        -DORACLE_ARCHIVE="$archive" -DORACLE_FACTORY_OBJ="$work/obj/factory.c.o" -DORACLE_INC="$oinc" \
        -DSS_SRC="$root/core/superscalar/src" -DSECP_INC="$secp" > "$work/art-configure.log" 2>&1 ||
   ! "$cmake" --build "$work/art" > "$work/art-build.log" 2>&1; then
    bad "artefacts: the bypass programs do not build"
    tail -30 "$work/art-configure.log" "$work/art-build.log" | sed 's/^/    /'
    exit 1
fi
check() { # program, expected substring of the failure (empty: must pass)
    p=$1; want=$2
    if out=$(sh "$here/never_linked.sh" --oracle "$archive" "$work/art/$p" 2>&1); then
        if [ -z "$want" ]; then ok "artefacts: $p passes"; else bad "artefacts: $p passes"; printf '%s\n' "$out" | sed 's/^/    /'; fi
    else
        if [ -n "$want" ] && printf '%s\n' "$out" | grep -q "$want"; then
            ok "artefacts: $p found ($(printf '%s\n' "$out" | grep -o "$want" | head -1))"
        else bad "artefacts: $p: unexpected result"; printf '%s\n' "$out" | sed 's/^/    /'; fi
    fi
}
check bp_control ""
check bp_alias "defined by #508's factory.c"
check bp_link_options "defined by #508's factory_payout.c"
check bp_imported "defined by #508's factory.c"
check bp_archive_copy "defined by #508's factory.c"
check bp_objects "defined by #508's factory.c"
check bp_copied_sources "factory_payout.c functions under their upstream names"
check bp_copied_factory_c "the text of #508.s factory.c"
check bp_copied_factory_c_stubs "factory_payout.c functions under their upstream names"

if [ $fail -ne 0 ]; then echo "FAIL: a way round the test oracle's guards is not refused"; exit 1; fi
echo "PASS: every known way round the test oracle's guards is refused"
