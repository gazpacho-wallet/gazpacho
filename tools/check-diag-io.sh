#!/bin/sh
# No raw I/O outside a boundary (spec/diagnostics.md 6.3, DG-R12, DG-T15).
#
#   sh tools/check-diag-io.sh SOURCE_ROOT BUILD_DIR [--allowed FILE]
#   sh tools/check-diag-io.sh SOURCE_ROOT --self-test
#
# Lists, with nm -u, the undefined symbols of every object of the program's
# own libraries (the gazpacho_* archives on the link lines of gazpacho and
# gazpacho-test, and their main.c objects) built from program/, ports/,
# wallet/ and signer/ (core/ is held to more by check-core-isolation.sh;
# third-party code, llhttp included, is not scanned: 6.3), keeps the raw I/O, process, time,
# randomness and curl symbols of 6.3 and the two POSIX storage tables, and
# compares them with tools/diag-io-allowed.txt, one use per line:
#
#   OBJECT<TAB>SYMBOL<TAB>BOUNDARY
#
# OBJECT is the source file the object is built from (program/executor.c),
# SYMBOL the name with glibc's fortify and large-file spellings folded
# (__read_chk, open64 and __open_2 are read and open), BOUNDARY one of
# B1..B20 (B15a, B15b), test-only, log, diag, wake_pipe, peer_check, anon_memory (an
# anonymous mapping: memory, no file), or pending-6.3 for a use 6.3 says moves
# behind a tracing boundary and has not moved yet.
# A use not on the list fails (growth); a line naming no use fails (stale);
# a line with another BOUNDARY fails.
set -eu

# sort and comm must collate alike: "diag_cli.c" and "diag.c" order
# differently under a language locale, which made comm misreport both.
LC_ALL=C
export LC_ALL

die() { echo "check-diag-io: $*" >&2; exit 2; }

SYMS='socket connect accept accept4 bind listen getaddrinfo send sendto sendmsg sendfile recv recvfrom recvmsg
read pread write pwrite writev pwritev fwrite splice copy_file_range open openat creat fopen fdopen dup2 mmap
rename renameat link linkat symlink unlink unlinkat mkdir mkdirat truncate ftruncate fsync fdatasync
sync_file_range fork vfork execve execv execl execvp posix_spawn posix_spawnp popen system syscall getrandom
getentropy clock_gettime time gettimeofday gz_sc_os_posix gz_journal_os_posix'

# objects BUILD_DIR: "SOURCE<TAB>OBJECT_PATH" for the program's own objects
objects() {
    b=$1
    for t in gazpacho gazpacho-test; do
        l="$b/program/CMakeFiles/$t.dir/link.txt"
        [ -f "$l" ] || continue
        for o in "$b/program/CMakeFiles/$t.dir"/*.o; do
            [ -f "$o" ] && printf 'program/%s\t%s\n' "$(basename "$o" .o)" "$o"
        done
        tr ' ' '\n' < "$l" | grep '\.a$' || true
    done | while IFS= read -r line; do
        case $line in
        *"	"*) printf '%s\n' "$line"; continue ;;
        esac
        a=$(realpath -m --relative-to="$b" "$b/program/$line")
        n=$(basename "$a" .a); n=${n#lib}; d=$(dirname "$a")
        case $n in gazpacho_llhttp) continue ;; gazpacho*) ;; *) continue ;; esac
        dir="$b/$d/CMakeFiles/$n.dir"
        [ -d "$dir" ] || continue
        find "$dir" -name '*.o' | while IFS= read -r o; do
            r=${o#"$dir"/}; r=${r%.o}
            s=$(printf '%s' "/$d/$r" | awk '{n=split($0,p,"/"); k=0; for(i=1;i<=n;i++){ if(p[i]==""||p[i]==".") continue; if(p[i]==".."||p[i]=="__"){ if(k>0)k--; continue } q[++k]=p[i] } o=""; for(i=1;i<=k;i++) o=o (i>1?"/":"") q[i]; print o}')
            case $s in program/* | ports/* | wallet/* | signer/*) printf '%s\t%s\n' "$s" "$o" ;; esac
        done
    done | sort -u
}

# uses BUILD_DIR: "SOURCE<TAB>SYMBOL", sorted, unique
uses() {
    objects "$1" | while IFS='	' read -r src obj; do
        # an object nm cannot read is a use no line can allow: fail closed
        syms_u=$(nm -u "$obj") || { printf '%s\tnm-cannot-read-%s\n' "$src" "$(basename "$obj")"; continue; }
        printf '%s\n' "$syms_u" | awk -v src="$src" -v syms="$SYMS" '
            BEGIN { n = split(syms, a, /[ \n]+/); for (i = 1; i <= n; i++) if (a[i] != "") want[a[i]] = 1 }
            { s = $NF; sub(/@.*/, "", s); t = s
              sub(/^__/, "", t); sub(/_chk$/, "", t); sub(/_2$/, "", t); sub(/64$/, "", t)
              if (t in want) print src "\t" t
              else if (s ~ /^curl_/) print src "\t" s }'
    done | sort -u
}

# check BUILD_DIR ALLOWED: prints failures, returns 1 on any
check() {
    b=$1; allowed=$2
    [ -f "$allowed" ] || { echo "FAIL: allow-list $allowed not found"; return 1; }
    tmp=$(mktemp -d)
    uses "$b" > "$tmp/uses"
    if [ ! -s "$tmp/uses" ] && [ -z "$(objects "$b")" ]; then
        echo "FAIL: no objects of the program found under $b (is it built?)"; rm -rf "$tmp"; return 1
    fi
    rc=0
    awk -F'\t' '!/^[ \t]*(#|$)/ {
        if (NF != 3 || $1 == "" || $2 == "" ||
            $3 !~ /^(B([1-9]|1[0-9]|20)[ab]?|test-only|log|diag|wake_pipe|peer_check|anon_memory|pending-6\.3)$/) {
            print "FAIL: allow-list line " NR " is not OBJECT<TAB>SYMBOL<TAB>BOUNDARY with a known boundary: " $0
            bad = 1; next }
        print $1 "\t" $2 > "/dev/stderr" } END { exit bad }' "$allowed" 2> "$tmp/list.raw" > "$tmp/bad" || rc=1
    cat "$tmp/bad"
    sort -u "$tmp/list.raw" > "$tmp/list"
    comm -23 "$tmp/uses" "$tmp/list" | while IFS='	' read -r o s; do
        echo "FAIL: $o uses $s, which is not on the allow-list (6.3: put it behind its boundary, or list it)"
    done > "$tmp/growth"
    # A line whose source exists but is not built in this configuration (http_curl.c with no
    # libcurl) cannot be judged here: it is skipped and counted. A line whose source is gone,
    # or is built and no longer uses the symbol, is stale.
    objects "$b" | cut -f1 | sort -u > "$tmp/built"
    comm -13 "$tmp/uses" "$tmp/list" | while IFS='	' read -r o s; do
        if ! grep -qxF -- "$o" "$tmp/built" && [ -f "$src/$o" ]; then
            printf '%s\n' "$o" >> "$tmp/unbuilt"
            continue
        fi
        echo "FAIL: allow-list names $o $s, which is no longer used (remove the line)"
    done > "$tmp/stale"
    if [ -s "$tmp/unbuilt" ]; then
        echo "check-diag-io: $(wc -l < "$tmp/unbuilt") line(s) of sources not built here skipped: $(sort -u "$tmp/unbuilt" | tr '\n' ' ')"
    fi
    cat "$tmp/growth" "$tmp/stale"
    [ -s "$tmp/growth" ] && rc=1
    [ -s "$tmp/stale" ] && rc=1
    n=$(wc -l < "$tmp/uses"); p=$(grep -c '	pending-6\.3$' "$allowed" || true)
    echo "check-diag-io: $n uses, $p pending-6.3"
    rm -rf "$tmp"
    return $rc
}

self_test() {
    cc=${CC:-cc}
    command -v "$cc" >/dev/null 2>&1 || cc=gcc
    t=$(mktemp -d)
    trap 'rm -rf "$t"' EXIT
    ok=0
    mk() { # mk NAME C-SOURCE: a build tree whose program library holds the one object
        b="$t/$1"; mkdir -p "$b/program/CMakeFiles/gazpacho.dir" "$b/program/CMakeFiles/gazpacho_program.dir"
        echo "cc CMakeFiles/gazpacho.dir/main.c.o -o gazpacho libgazpacho_program.a" > "$b/program/CMakeFiles/gazpacho.dir/link.txt"
        printf 'int main(void) { return 0; }\n' > "$t/main.c"
        "$cc" -c -o "$b/program/CMakeFiles/gazpacho.dir/main.c.o" "$t/main.c"
        printf '%s\n' "$2" > "$t/$1.c"
        "$cc" -O0 -c -o "$b/program/CMakeFiles/gazpacho_program.dir/planted.c.o" "$t/$1.c"
    }
    expect() { # expect NAME LIST-CONTENT WANT(pass|fail) GREP what
        printf '%b' "$2" > "$t/$1.list"
        if out=$(check "$t/$1" "$t/$1.list" 2>&1); then got=pass; else got=fail; fi
        if [ "$got" != "$3" ] || ! printf '%s\n' "$out" | grep -q -- "$4"; then
            echo "self-test: $5: expected $3 matching '$4', got $got:"; printf '%s\n' "$out"; ok=1
        else
            echo "self-test: $5: $got as expected"
        fi
    }
    mk clean 'int planted(int x) { return x + 1; }'
    mk send '#include <sys/socket.h>
long planted(int fd, const void *b, unsigned long n) { return send(fd, b, n, 0); }'
    mk fsync '#include <unistd.h>
int planted(int fd) { return fsync(fd); }'
    mk posix 'extern const struct gz_sc_os gz_sc_os_posix;
const void *planted(void) { return &gz_sc_os_posix; }'
    mk read '#define _FORTIFY_SOURCE 2
#include <unistd.h>
long planted(int fd) { char b[8]; return read(fd, b, sizeof b); }'
    expect clean '' pass 'check-diag-io: 0 uses' 'a clean object with an empty list'
    expect send '' fail 'program/planted.c uses send' 'a planted send()'
    expect fsync '' fail 'program/planted.c uses fsync' 'a planted fsync()'
    expect posix '' fail 'program/planted.c uses gz_sc_os_posix' 'a planted gz_sc_os_posix reference'
    expect read '' fail 'program/planted.c uses read' 'a planted (fortified) read()'
    expect send 'program/planted.c\tsend\tB15\n' pass 'check-diag-io: 1 uses' 'a listed send()'
    expect clean 'program/planted.c\tsend\tB15\n' fail 'no longer used' 'a stale line'
    expect clean 'ports/chain/http_curl.c\tcurl_easy_init\tB16\n' pass 'sources not built here skipped: ports/chain/http_curl.c' 'a line of a source that exists but is not built'
    expect clean 'ports/chain/planted_gone.c\tcurl_easy_init\tB16\n' fail 'no longer used' 'a line of a source that is gone'
    expect send 'program/planted.c\tsend\tB99\n' fail 'known boundary' 'an unknown boundary'
    expect send 'program/planted.c send B15\n' fail 'known boundary' 'a line not tab-separated'
    if [ $ok = 0 ]; then echo "self-test: PASS"; else echo "self-test: FAIL"; fi
    return $ok
}

[ $# -ge 2 ] || die "usage: check-diag-io.sh SOURCE_ROOT BUILD_DIR [--allowed FILE] | SOURCE_ROOT --self-test"
command -v nm >/dev/null 2>&1 || die "nm not found"
src=$1
if [ "$2" = "--self-test" ]; then
    self_test
    exit $?
fi
build=$2
allowed="$src/tools/diag-io-allowed.txt"
if [ $# -ge 4 ] && [ "$3" = "--allowed" ]; then allowed=$4; fi
check "$build" "$allowed"
