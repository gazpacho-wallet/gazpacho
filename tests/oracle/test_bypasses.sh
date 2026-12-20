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

# 3. The names C reserves to the implementation are the compiler's, not the
# source's: clang's ASan defines ___asan_globals_registered in every object,
# the one flag that registers the program's globals once. rename_508.sh must
# leave such names (and name back one an older build renamed), and
# never_linked.sh must not take them for upstream names, or every
# instrumented file would match. Small objects in the oracle's form, renamed
# by rename_508.sh itself: a file defining the reserved names passes, one
# defining the source's name fails.
n="$work/names"
mkdir -p "$n/upstream/src"
printf 'int factory_build_payouts(void) { return 0; }\nint _gz_lower_src = 1;\nint __gz_reserved_probe = 1;\nint _Gz_reserved_probe = 1;\nint gz_oracle508___gz_old_probe = 1;\n' \
    > "$n/upstream/src/factory_payout.c"
printf 'int factory_init(void) { return 0; }\n' > "$n/upstream/src/factory.c"
printf 'int __gz_reserved_probe = 1;\nint _Gz_reserved_probe = 1;\nint __gz_old_probe = 1;\n' > "$n/reserved.c"
printf 'int factory_build_payouts(void) { return 0; }\n' > "$n/copy.c"
if (cd "$n" && for c in upstream/src/factory_payout upstream/src/factory reserved copy; do "$cc" -c -o "$c.c.o" "$c.c" || exit 1; done &&
        sh "$here/rename_508.sh" lib "$n/names.map" nm objcopy "$n/upstream/src/factory.c.o" "$n/upstream/src/factory_payout.c.o" &&
        cd upstream/src && ar rc ../../names.a factory.c.o factory_payout.c.o); then
    nm --defined-only "$n/upstream/src/factory_payout.c.o" | awk '{ print $NF }' | LC_ALL=C sort > "$n/defined"
    if [ "$(tr '\n' ' ' < "$n/defined")" = "_Gz_reserved_probe __gz_old_probe __gz_reserved_probe gz_oracle508__gz_lower_src gz_oracle508_factory_build_payouts " ]; then
        ok "names: rename_508.sh renames the source's names only, and names back an old renaming"
    else bad "names: rename_508.sh left: $(tr '\n' ' ' < "$n/defined")"; fi
    for p in reserved copy; do
        if out=$(sh "$here/never_linked.sh" --oracle "$n/names.a" "$n/$p.c.o" 2>&1); then r=pass; else r=fail; fi
        case "$p:$r" in
        reserved:pass) ok "names: the names C reserves are not taken for the source's" ;;
        copy:fail) if printf '%s\n' "$out" | grep -q "factory_payout.c functions under their upstream names (a copy of the source): factory_build_payouts"; then
                       ok "names: the source's own name is found"
                   else bad "names: copy: unexpected failure"; printf '%s\n' "$out" | sed 's/^/    /'; fi ;;
        *) bad "names: $p: $r"; printf '%s\n' "$out" | sed 's/^/    /' ;;
        esac
    done
    # Only those names are left: an underscore and a small letter is the
    # source's, and left under its upstream name the rename is incomplete.
    mkdir -p "$n/half"
    printf 'int gz_oracle508_factory_build_payouts(void) { return 0; }\nint _gz_lower_probe = 1;\n' > "$n/half/factory_payout.c"
    if (cd "$n/half" && "$cc" -c -o factory_payout.c.o factory_payout.c && cp ../upstream/src/factory.c.o . &&
            ar rc half.a factory.c.o factory_payout.c.o) &&
       out=$(sh "$here/never_linked.sh" --oracle "$n/half/half.a" "$n/copy.c.o" 2>&1); then
        bad "names: _gz_lower_probe left unrenamed passes"
    elif printf '%s\n' "$out" | grep -q "defines _gz_lower_probe under its upstream name: the rename is incomplete"; then
        ok "names: a name with an underscore and a small letter is the source's"
    else bad "names: half: unexpected result"; printf '%s\n' "$out" | sed 's/^/    /'; fi
else
    bad "names: the small objects do not build or rename"
fi

if [ $fail -ne 0 ]; then echo "FAIL: a way round the test oracle's guards is not refused"; exit 1; fi
echo "PASS: every known way round the test oracle's guards is refused"
