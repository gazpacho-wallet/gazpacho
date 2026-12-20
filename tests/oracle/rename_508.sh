#!/bin/sh
# Gives every symbol the test oracle's vendored files define a name of its
# own, gz_oracle508_<name>, in the compiled objects themselves (before the
# archive is made), so that tests/oracle/never_linked.sh can find any of them
# in a linked file, factory.c's included: #508's factory.c otherwise defines
# exactly the names the pinned core/superscalar/src/factory.c defines, which
# shipped programs link. The source files are not touched.
#
# usage: rename_508.sh lib MAP NM OBJCOPY OBJECT...
#            the library's objects (PRE_LINK of gazpacho_oracle_508): the
#            objects of upstream/src/factory.c and factory_payout.c must be
#            among them; every symbol they define (global or local, but the
#            assembler's .L labels and the names C reserves to the
#            implementation) goes into MAP, and every object is
#            rewritten with it (definitions and references alike)
#        rename_508.sh use MAP OBJCOPY OBJECT...
#            a user of the library (PRE_LINK of oracle_508): its references
#            are rewritten with MAP
# Both are idempotent: a name already renamed is mapped from its base name,
# and objcopy -p keeps each object's time, so make does not rebuild.
set -eu
P=gz_oracle508_
mode=${1:-}
case "$mode" in
lib)
    [ $# -ge 5 ] || { echo "usage: $0 lib MAP NM OBJCOPY OBJECT..." >&2; exit 2; }
    map=$2; nm=$3; objcopy=$4; shift 4
    vend=""
    for o in "$@"; do
        case "$o" in
            */upstream/src/factory.c.o|*/upstream/src/factory.c.obj|*/upstream/src/factory_payout.c.o|*/upstream/src/factory_payout.c.obj)
                vend="$vend $o" ;;
        esac
    done
    [ "$(printf '%s\n' $vend | grep -c .)" -eq 2 ] || { echo "rename_508: the two vendored objects are not among the library's objects" >&2; exit 1; }
    tmpmap=$map.tmp
    # A name C reserves to the implementation (two underscores, or one and a
    # capital) is the compiler's, not the source's, and keeps its name: under
    # clang's ASan every object defines ___asan_globals_registered, the one
    # flag that registers the program's globals once; renamed in some objects
    # it made two flags, and every global was registered twice (an ODR
    # violation in oracle_508). One renamed by an older build is named back.
    # shellcheck disable=SC2086
    "$nm" --defined-only $vend | awk -v P="$P" 'NF >= 2 && $NF !~ /^\./ && $NF !~ /:$/ {
            n = $NF; r = index(n, P) == 1; if (r) n = substr(n, length(P) + 1)
            if (n ~ /^_[_A-Z]/) { if (r) print P n " " n; next }
            print n " " P n }' |
        LC_ALL=C sort -u > "$tmpmap"
    [ -s "$tmpmap" ] || { echo "rename_508: no symbols in the vendored objects" >&2; rm -f "$tmpmap"; exit 1; }
    if [ -f "$map" ] && cmp -s "$tmpmap" "$map"; then rm -f "$tmpmap"; else mv "$tmpmap" "$map"; fi
    ;;
use)
    [ $# -ge 4 ] || { echo "usage: $0 use MAP OBJCOPY OBJECT..." >&2; exit 2; }
    map=$2; objcopy=$3; shift 3
    [ -s "$map" ] || { echo "rename_508: no map $map" >&2; exit 1; }
    ;;
*)
    echo "usage: $0 lib MAP NM OBJCOPY OBJECT... | use MAP OBJCOPY OBJECT..." >&2; exit 2 ;;
esac
for o in "$@"; do
    "$objcopy" -p --redefine-syms="$map" "$o"
done
