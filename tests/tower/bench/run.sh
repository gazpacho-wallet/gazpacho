#!/bin/sh
# The tower's T-7 measurements, one command (docs/design-2026-12/TOWER-MEASUREMENTS.md):
#
#   tests/tower/bench/run.sh [BUILD_DIR] [OUT_FILE]
#
# Builds the benchmarks (-DGZ_TOWER_BENCH=ON, Release), then measures on this
# machine: (1) the cost of each step of checking a candidate rung; (2) sends to
# a throw-away regtest node through the tower's node port; (3) the store's
# memory. Every table row carries the machine's steal time. Needs bitcoind
# and bitcoin-cli on PATH (or BITCOIND / BITCOIN_CLI set). Regtest only: the
# node is started here with its own data folder, deleted at the end.
#
# Knobs (environment): REPS (31), THREADS (1,2,4), JOBS (2), SEND_N (10000),
# MEM_BIG (1000000), SKIP_CHECK=1, SKIP_VERIFY=1, VERIFY_CALLS (20000), SKIP_SEND=1, SKIP_MEM=1, MAX_LOAD (9: wait while the
# 1-minute load is at or above it).
# Never run by CTest or CI: the option is OFF by default and nothing here is
# an add_test.
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
BUILD=${1:-$ROOT/build-bench}
OUT=${2:-$BUILD/tower-measurements.md}
REPS=${REPS:-31}
THREADS=${THREADS:-1,2,4}
JOBS=${JOBS:-2}
SEND_N=${SEND_N:-10000}
MEM_BIG=${MEM_BIG:-1000000}
MAX_LOAD=${MAX_LOAD:-9}
BITCOIND=${BITCOIND:-bitcoind}
BITCOIN_CLI=${BITCOIN_CLI:-bitcoin-cli}

wait_load() {
  while :; do
    l=$(cut -d' ' -f1 /proc/loadavg)
    if awk -v l="$l" -v m="$MAX_LOAD" 'BEGIN{exit !(l < m)}'; then return 0; fi
    echo "load $l, waiting" >&2
    sleep 30
  done
}

steal_now() {   # steal % over one second, machine-wide
  set -- $(head -1 /proc/stat)
  t1=$(( $2 + $3 + $4 + $5 + $6 + $7 + $8 + $9 )); s1=$9
  sleep 1
  set -- $(head -1 /proc/stat)
  t2=$(( $2 + $3 + $4 + $5 + $6 + $7 + $8 + $9 )); s2=$9
  awk -v a=$((s2 - s1)) -v b=$((t2 - t1)) 'BEGIN{printf "%.1f", b ? 100*a/b : 0}'
}

wait_load
mkdir -p "$BUILD"
cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DGZ_TOWER_BENCH=ON >/dev/null 2>&1
cmake --build "$BUILD" -j "$JOBS" --target bench_tower_check bench_tower_send bench_tower_verify >/dev/null
CHECK=$BUILD/tests/tower/bench/bench_tower_check
SEND=$BUILD/tests/tower/bench/bench_tower_send

{
  echo "# Tower measurements, $(date -u +%Y-%m-%dT%H:%MZ)"
  echo
  echo "## Machine"
  echo
  echo "- CPU: $(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2- | sed 's/^ //'), $(nproc) logical CPUs visible"
  echo "- Flags: $(for f in sha_ni avx2 bmi2 adx avx512f; do grep -qw $f /proc/cpuinfo && printf '%s ' $f || printf 'no-%s ' $f; done)"
  echo "- Container CPU quota (cpu.max): $(cat /sys/fs/cgroup/cpu.max 2>/dev/null || echo none); memory cap: $(cat /sys/fs/cgroup/memory.max 2>/dev/null || echo none)"
  echo "- Kernel $(uname -r); $($BITCOIND -version | head -1)"
  echo "- Load at start: $(cut -d' ' -f1-3 /proc/loadavg); steal over 1 s at start: $(steal_now)%"
  echo
  echo "## (1) Checking a candidate rung"
  echo
} > "$OUT"

if [ "${SKIP_CHECK:-0}" != 1 ]; then
  wait_load
  "$CHECK" --reps "$REPS" --threads "$THREADS" >> "$OUT"
fi

# T-1, the rung verifier (gazpacho/tower_verify.h): worst case per call by class.
if [ "${SKIP_VERIFY:-0}" != 1 ]; then
  wait_load
  { echo; echo "## (1b) The rung verifier (T-1), per class"; echo; } >> "$OUT"
  "$BUILD/tests/tower/bench/bench_tower_verify" --calls "${VERIFY_CALLS:-20000}" >> "$OUT"
fi

if [ "${SKIP_MEM:-0}" != 1 ]; then
  {
    echo
    echo "## (3) Memory of the store (engine as on main, loaded by replay)"
    echo
    echo "| blobs | bytes each (sealed) | heap MiB | heap bytes per blob | overhead per blob beyond its bytes | RSS bytes per blob | load s | steal % |"
    echo "|---|---|---|---|---|---|---|---|"
  } >> "$OUT"
  for spec in "100000 1040" "$MEM_BIG 1040" "100000 9232" "300000 9232"; do
    wait_load
    # shellcheck disable=SC2086
    "$CHECK" --mem $spec >> "$OUT"
  done
  {
    echo
    echo "### Armed ladders (the scheduler as on main): M blobs of 17 ladders each, one trigger each"
    echo
    echo "| blobs armed | ladders armed | heap MiB | heap bytes per ladder | RSS bytes per ladder | arm time, first half s | second half s | steal % |"
    echo "|---|---|---|---|---|---|---|---|"
  } >> "$OUT"
  for m in 2000 10000 20000; do
    wait_load
    "$CHECK" --arm $m >> "$OUT"
  done
fi

if [ "${SKIP_SEND:-0}" != 1 ]; then
  DATA=$(mktemp -d "$BUILD/regtest.XXXXXX")
  PORT=$(( 20000 + $$ % 20000 ))
  CLI="$BITCOIN_CLI -regtest -datadir=$DATA -rpcport=$PORT"
  "$BITCOIND" -regtest -datadir="$DATA" -rpcport="$PORT" -port=$((PORT + 1)) -listen=0 -server -disablewallet \
    -rpcthreads=16 -rpcworkqueue=1024 -maxmempool=2000 -checkmempool=0 -checkblockindex=0 -printtoconsole=0 -daemon=0 &
  NODE=$!
  trap 'kill $NODE 2>/dev/null; wait $NODE 2>/dev/null; rm -rf "$DATA"' EXIT INT TERM
  i=0
  until $CLI getblockcount >/dev/null 2>&1; do i=$((i + 1)); [ $i -lt 120 ] || exit 1; sleep 1; done
  COOKIE=$DATA/regtest/.cookie
  KEY=$("$SEND" key)
  DESC=$($CLI getdescriptorinfo "tr($KEY)" | sed -n 's/.*"descriptor": "\(.*\)".*/\1/p')
  ADDR=$($CLI deriveaddresses "$DESC" | sed -n 's/.*"\(bcrt1[a-z0-9]*\)".*/\1/p')
  # coinbases to the bench key; 6 sets of SEND_N or 1,000 rungs need this many 50-BTC coinbases at 2,000 outputs each
  NEED=$(( (SEND_N * 4 + 2000 + 1999) / 2000 ))
  $CLI generatetoaddress $((NEED + 101)) "$ADDR" >/dev/null
  : > "$DATA/coinbase.txt"
  h=1
  while [ $h -le $NEED ]; do
    b=$($CLI getblockhash $h)
    t=$($CLI getblock "$b" 1 | tr -d ' \n' | sed 's/.*"tx":\["\([0-9a-f]*\)".*/\1/')
    echo "$t 0 5000000000" >> "$DATA/coinbase.txt"
    h=$((h + 1))
  done
  "$SEND" fanout "$PORT" "$COOKIE" "$DATA/coinbase.txt" "$NEED" 2000 > "$DATA/utxos.txt"
  in_mempool() { $CLI getmempoolinfo | sed -n 's/.*"size": \([0-9]*\).*/\1/p'; }
  accepted() {   # what the node took from the last run, as its mempool shows it
    echo "| (node's mempool after the run above: $(in_mempool) transactions accepted) | | | | | | | | | | | | | |" >> "$OUT"
  }
  mine_out() {   # mine until the mempool is empty
    n=0
    while [ "$($CLI getmempoolinfo | sed -n 's/.*"size": \([0-9]*\).*/\1/p')" != 0 ] && [ $n -lt 20 ]; do
      $CLI generatetoaddress 1 "$ADDR" >/dev/null
      n=$((n + 1))
    done
  }
  mine_out
  take() {   # take N lines off the pool into a set file
    head -n "$2" "$DATA/utxos.txt" > "$DATA/$1"
    tail -n +"$(( $2 + 1 ))" "$DATA/utxos.txt" > "$DATA/rest" && mv "$DATA/rest" "$DATA/utxos.txt"
  }
  take a 1000; take b "$SEND_N"; take c "$SEND_N"; take d 1000; take e "$SEND_N"; take f "$SEND_N"
  {
    echo
    echo "## (2) Sending: the tower's node port (twrpc, one HTTP connection per call) to a local regtest node"
    echo
    echo "Node: $($BITCOIND -version | head -1), -rpcthreads=16, -checkmempool=0 -checkblockindex=0 (regtest turns both on by default; signet and testnet nodes do not), no peers, empty chain apart from the bench's coins. Client and node share the container's CPU quota."
    echo
    echo "| call | count | client threads | wall s | calls/s | txs/s | latency median µs | p95 µs | max µs | client CPU µs per call (our code) | build+sign µs per call (not the tower's work) | refused | steal % | throttled ms |"
    echo "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|"
  } >> "$OUT"
  wait_load
  "$SEND" floor "$PORT" "$COOKIE" 1000 >> "$OUT"
  "$SEND" tma "$PORT" "$COOKIE" "$DATA/a" 1000 >> "$OUT"
  wait_load
  "$SEND" single "$PORT" "$COOKIE" "$DATA/a" 1000 1 >> "$OUT"; accepted; mine_out
  wait_load
  "$SEND" single "$PORT" "$COOKIE" "$DATA/b" "$SEND_N" 1 >> "$OUT"; accepted; mine_out
  wait_load
  "$SEND" single "$PORT" "$COOKIE" "$DATA/c" "$SEND_N" 4 >> "$OUT"; accepted; mine_out
  wait_load
  "$SEND" package "$PORT" "$COOKIE" "$DATA/d" 1000 1 >> "$OUT"; accepted; mine_out
  wait_load
  "$SEND" package "$PORT" "$COOKIE" "$DATA/e" "$SEND_N" 1 >> "$OUT"; accepted; mine_out
  wait_load
  "$SEND" package "$PORT" "$COOKIE" "$DATA/f" "$SEND_N" 4 >> "$OUT"; accepted; mine_out
  echo >> "$OUT"
  echo "- Steal over 1 s at the end: $(steal_now)%; load $(cut -d' ' -f1-3 /proc/loadavg)" >> "$OUT"
fi
echo "results: $OUT"
