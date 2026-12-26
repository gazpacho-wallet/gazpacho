# The tower's two numbers, measured: the cost of a check and of a send (T-7 measurements)

Measurement note, 2026-12-24, job `towermeas`. **SAFE lane** (it measures the tower's blob logic and send path). It adds a benchmark under `tests/tower/bench/`, built only with `-DGZ_TOWER_BENCH=ON` and never run by CTest or CI, and this note. **No product behaviour changes.** It reports numbers and recomputes the bounds of the tower scheduling design (draft PR #406, `TOWER-SCHEDULING.md` draft 2, sections 4, 5, 6.2, 6.3 and 10). It does not redesign anything. Decisions D-towermeas-1 to D-towermeas-8 (section 9).

**Marks.** [M] measured here (the tables of sections 2 to 5). [R] arithmetic from measured figures. [U] not measured or not checked at a primary source. [C] code or spec on main at `37c028c1`.

---

## 0. The answer in plain words

**Per check, on one core of this machine** (AMD EPYC 7571, 2017's Zen 1 cores, with the steal time shown in every row) [M]:

| What | Median | 95th percentile |
|---|---|---|
| Cheapest rejection: a wrong outpoint seen in the raw bytes, before any parse | 0.004 µs | 0.006 µs |
| Rejection after the full parse (wrong outpoint, or an output above the spent amount) | 1.6 µs | 2.1 µs |
| One BIP 340 signature check | 76 to 91 µs | 100 to 117 µs |
| A full key-path rung (parse, BIP 341 sighash, one signature): penalty targets 1 and 2, payouts | 78 µs | 106 µs |
| A full script-path rung (the same plus the taproot commitment): penalty target 0 (`to_local`), claims, late rungs | 160 to 193 µs | 214 to 231 µs |
| A decoy (right outpoint and shape, signed over another amount) | 77 µs: it costs a full check | 100 µs |
| Batch verification of k = 4 to 256 signatures | **no gain**: the pinned secp256k1-zkp has no batch API (D-towermeas-2) | |
| A whole 17-ladder state blob (9,216 bytes, 44 rungs: open, parse, check all) | 4.1 ms [R] (4.3 ms measured all key-path) | 5.5 ms [R] |
| A whole 49-ladder blob (24 HTLCs, 124 rungs) | 10.7 ms [R] (11.8 ms measured all key-path) | 14.7 ms [R] |

**Per send, to a local node through the tower's own node port** (`program/tower/twrpc.c`, one HTTP connection per call), regtest with the node's debug checks off [M]: **510 sends a second sustained over 10,000** (762 over 1,000) from one thread; **1,079 a second** from 4 threads, where the container's 1.5-CPU quota stops it; packages (zero-fee TRUC parent and child) 696 a second (1,393 transactions a second) from one thread, 1,011 (2,022) from 4.

**Steal time** during the runs: 1.7% to 17% per row, most rows 3% to 10% (each row carries its own figure). Rows above 10% are pessimistic by up to about 20% (1 / (1 − 0.17)); the min columns are the closest to a quiet machine.

**Which of the design's bounds survive** [R], section 6 in full:

| Bound (`TOWER-SCHEDULING.md`) | Design's figure | Measured or recomputed | Survives? |
|---|---|---|---|
| A3: a check takes at most 100 µs | 100 µs [U] | key path 78 µs (p95 106); script path 160 to 193 µs (p95 231) | **No** for script-path rungs; key path only on the median (D-towermeas-6) |
| Class A: 23,255 outputs a block served at once (TS-1) | checks 2.3 s, sends 58 s at 400 a second | checks 2.9 to 5.6 s; sends 45.6 s at 510 a second (21.6 s at 1,079) | **Yes**, toward the own node; public servers not measured |
| K for rung 0 | K = 1 for 91% of blocks, else 2 | K = 1 for 92% (one thread) to 96% (4 threads) of blocks; K ≤ 2 for 99.7% | **Yes** (own node) |
| C_req = 59,159 sends a path a block; more than 9,009 beyond class A | 148 s a block | 116 s (one thread), 55 s (4 threads); 9,009 needs only 54 sends a second | **Yes** (own node) |
| Background checks keep up (the reviewers' line: 380 µs a check on 2 cores, 760 on 4) | 316 s a block at 100 µs on one core | worst block (all script-path rungs): 610 s on one core, 305 s on two; key path 247 s on one | **Yes on the design's two cores** (2× margin on the median, 1.6× on the p95); **no on one core** for script-path rungs |
| Host decoys on the member's `to_local`: rung 0 within 14 minutes, K ≤ 4 with probability 0.95 | 839 s on one core | 1,393 to 1,678 s (23 to 28 minutes) on one core, P(K ≤ 4) = 0.69 to 0.80; on two cores 696 to 839 s, P(K ≤ 4) = 0.95 | **Only on two cores**; on a key-path outpoint yes on one core (705 s, 0.97) |
| Decoys: nothing lost (rung 0 stays right until c + 39) | yes | P(39 blocks in the decoy delay) below 10⁻¹² (host), below 10⁻¹⁰ (colluder, K ≤ 26 at 0.9998) | **Yes** |
| Main today: about 600,000 strangers' ladders make one tick last a block | 1 ms a send [U] | 1.96 ms a send sustained: **306,000** ladders; one session's quota (20,000 blobs of 17 ladders) makes a tick last 1.1 blocks, of 49 ladders 3.2 blocks | **Worse than stated** (half the ladders); the interim recommendation (keep the gate shut) stands |

---

## 1. Method, and how to re-run it

**One command**, from the repository's root, with `bitcoind` and `bitcoin-cli` on the PATH:

```
tests/tower/bench/run.sh [BUILD_DIR] [OUT_FILE]
```

It configures a Release build with `-DGZ_TOWER_BENCH=ON` (default `build-bench/`), builds the two benchmarks, waits while the one-minute load is at or above 9, and writes one Markdown file of tables (default `build-bench/tower-measurements.md`). It takes about 6 minutes here. Knobs, all optional: `REPS` (31), `THREADS` (1,2,4), `SEND_N` (10,000), `MEM_BIG` (1,000,000), `SKIP_CHECK`, `SKIP_SEND`, `SKIP_MEM`, `MAX_LOAD`.

**Never in CI.** The option `GZ_TOWER_BENCH` is OFF by default (root `CMakeLists.txt`), no CI configuration sets it, and `tests/tower/bench/CMakeLists.txt` has no `add_test`: CTest never sees the benchmarks. Nothing in them is linked into a product. Their test signatures come from `signer/tests/bench_keys.c` (TEST KEYS ONLY), beside the other test signing under `signer/`, so the signer boundary check is unchanged (D-towermeas-5).

**What is measured.**
- **Each row:** 31 repetitions of a batch sized to take about 20 ms; the median, the 95th percentile (nearest rank), min and max of the time per operation over the repetitions, and the spread (max − min) / median. Every row also reports the machine's **steal time** over the row (from `/proc/stat`, machine-wide) and the container's CPU throttling (`cpu.stat`).
- **(1) Checking** (`bench_tower_check`): the tower library as on main (`core/tower`: the engine's locator lookup, `gz_tw_state_open`, `gz_tw_blob_parse`, `gz_tw_tx_parse_rung`), plus a stand-in for T-1's verifier: a BIP 341 signature hash (SIGHASH_DEFAULT, one input) and BIP 340 verification with the pinned secp256k1-zkp, and on the script path the taproot commitment (`secp256k1_xonly_pubkey_tweak_add_check`). Rungs have the real shapes: version 2 or 3, one input, one P2TR output; key-path rungs are 162 bytes (`channel.md` 11.2's V_1 is 162), script-path rungs 231 bytes (a depth-0 control block; the real `to_local` rung has a 65-byte control block, one more TapBranch hash, about 1 µs [R]). The 17-ladder blob is the ladder profile's (`channel.md` 7.5, 10.3a: `to_local` with 4 rungs, 4 + 4 payment outputs with 1 rung each, 8 second-stage ladders with 4 rungs each; 9,216 bytes). The 49-ladder blob is the old parse bound (24 HTLCs, 23,552 bytes).
- **(2) Sending** (`bench_tower_send`): a throw-away regtest node is started with its own data folder; coinbases pay the bench's key; fan-out transactions (themselves signed by the bench's sighash) make 42,000 confirmed outputs; then each run sends independent one-input, one-output key-path rungs at 2 sat/vB with `gz_twrpc_send`, exactly as `program/tower/main.c` sends today: one new HTTP connection per call, the cookie read each call. Packages are a zero-fee version-3 parent and its child, sent with `submitpackage` through `gz_twrpc_call`. Each run reports calls a second, transactions a second, latency per call (median, p95, max), the client's own CPU time per call, and whether the node accepted everything (its mempool count after the run). The node accepted every one of the 42,000 rungs, packages and fan-outs, so the bench's key-path sighash is right.
- **(3) Memory** (`bench_tower_check --mem N SIZE`, `--arm M`): the engine as on main loaded with N blobs by `gz_tw_engine_replay` (as at a restart), 20,000 blobs a session (the per-session quota); heap from `mallinfo2` and resident memory from `/proc/self/statm`. Then the scheduler as on main arming M state blobs, one trigger each.
- **Where a send's time goes** is separated by four calls through the same port: a bare TCP connect; `getblockcount` (the whole RPC round trip with no validation); `testmempoolaccept` (validation without entering the mempool); `sendrawtransaction` (validation, entry, notifications).

**This machine.** AMD EPYC 7571 (Zen 1, 2017; AWS m5a class), 8 logical CPUs visible, flags `sha_ni avx2 bmi2 adx`, no AVX-512. **The job's container is capped at 1.5 CPUs (`cpu.max` 150000/100000) and 6 GiB**, so rows with 2 and 4 threads are throttled (their throttled-ms column) and the N-core figures beyond 1.5 cores are not this machine's cores (D-towermeas-3). Bitcoin Core 29.2.0. Release build (`-O2`), secp256k1-zkp at `6152622` with its x86_64 assembly.

**Scaling to a typical small server** [U]: BIP 340 verification dominates every check (76 to 91 µs of a 78 to 93 µs key-path rung). A current core (Zen 3 or 4, or Ice Lake and later, at 3 GHz or more) is commonly quoted at about 35 to 50 µs a verification, so divide the check figures by about 1.5 to 2. Hashing is about 5% of a check: libsodium's portable SHA-256 and OpenSSL's (which can use SHA-NI) differ by about 1 µs a sighash here, inside the noise. Sends are bound by the node and the RPC round trip, not by the CPU's instruction set.

---

## 2. Checking a candidate rung (measured)

Rows: per operation, one core unless stated. Fixture line as printed by the benchmark.

#### (1a) Each step of checking one candidate rung, one core

| step | median µs | p95 µs | min µs | max µs | spread (max-min)/median | ops per rep | steal % | throttled ms |
|---|---|---|---|---|---|---|---|---|
| locate: engine match by locator (100,000 blobs held) | 0.094 | 0.131 | 0.077 | 0.133 | 59% | 249236 | 10.1 | 0.0 |
| decrypt: open a 1,024-byte state blob (key = SHA256(T), ChaCha20-Poly1305) | 5.426 | 6.697 | 4.456 | 7.030 | 47% | 4000 | 6.1 | 0.0 |
| decrypt: open a 9,216-byte state blob (the ladder profile) | 35.907 | 48.344 | 33.143 | 50.191 | 47% | 581 | 4.3 | 0.0 |
| decrypt: open the 49-ladder blob | 97.957 | 123.028 | 85.854 | 124.686 | 40% | 238 | 4.6 | 0.0 |
| decode: parse the 17-ladder plaintext (gz_tw_blob_parse) | 1.994 | 2.352 | 1.647 | 2.544 | 45% | 11877 | 8.5 | 0.0 |
| decode: parse the 49-ladder plaintext | 3.828 | 5.339 | 3.314 | 5.564 | 59% | 5159 | 8.1 | 0.0 |
| parse one rung (gz_tw_tx_parse_rung, txid included, libsodium SHA-256) | 1.660 | 2.272 | 1.374 | 2.314 | 57% | 14687 | 7.3 | 0.0 |
| locate the witness and sighash fields | 0.040 | 0.061 | 0.033 | 0.074 | 103% | 626598 | 12.4 | 0.0 |
| sighash, key path, libsodium SHA-256 | 3.903 | 5.169 | 3.179 | 5.336 | 55% | 6233 | 6.2 | 0.0 |
| sighash, script path (with leaf hash), libsodium SHA-256 | 4.880 | 7.608 | 3.881 | 11.084 | 148% | 3978 | 12.2 | 0.0 |
| sighash, key path, OpenSSL SHA-256 (SHA-NI) | 4.935 | 5.628 | 4.597 | 5.695 | 22% | 4082 | 6.1 | 0.0 |
| sighash, script path, OpenSSL SHA-256 (SHA-NI) | 5.462 | 6.668 | 4.845 | 6.947 | 38% | 3860 | 5.7 | 0.0 |
| parse X's output key (x-only lift, once per outpoint) | 9.988 | 17.226 | 8.922 | 18.965 | 101% | 1418 | 12.7 | 0.0 |
| verify one BIP 340 signature (valid) | 90.808 | 117.459 | 69.107 | 117.975 | 54% | 190 | 7.1 | 0.0 |
| verify one BIP 340 signature (invalid) | 75.478 | 103.405 | 66.883 | 103.451 | 48% | 280 | 5.2 | 0.0 |
| script path only: taproot commitment check (tweak_add_check) | 69.475 | 95.842 | 63.419 | 98.767 | 51% | 315 | 6.8 | 0.0 |

#### (1b) Batch verification: k signatures, cost per signature (no batch API in the pinned library: k single verifications)

| step | median µs | p95 µs | min µs | max µs | spread (max-min)/median | ops per rep | steal % | throttled ms |
|---|---|---|---|---|---|---|---|---|
| k = 1, per signature | 76.324 | 99.685 | 70.866 | 121.981 | 67% | 245 | 3.1 | 11.9 |
| k = 4, per signature | 72.110 | 100.080 | 68.788 | 129.267 | 84% | 73 | 7.7 | 0.0 |
| k = 16, per signature | 85.170 | 116.787 | 70.505 | 152.658 | 96% | 18 | 13.7 | 0.0 |
| k = 64, per signature | 89.061 | 139.666 | 73.475 | 151.189 | 87% | 4 | 13.8 | 0.0 |
| k = 256, per signature | 81.525 | 95.074 | 71.691 | 97.277 | 31% | 1 | 6.9 | 1.8 |

#### (1c) Rejecting an invalid candidate, cheapest first

| step | median µs | p95 µs | min µs | max µs | spread (max-min)/median | ops per rep | steal % | throttled ms |
|---|---|---|---|---|---|---|---|---|
| wrong prevout, seen in the raw bytes before any parse | 0.004 | 0.006 | 0.004 | 0.008 | 110% | 3824067 | 7.2 | 0.0 |
| wrong prevout, after the full parse | 1.622 | 2.102 | 1.380 | 2.378 | 62% | 12728 | 6.8 | 0.0 |
| output above the spent amount, after the parse | 1.608 | 2.154 | 1.378 | 2.272 | 56% | 13225 | 5.0 | 0.0 |
| malformed (truncated), parse fails | 0.170 | 0.238 | 0.155 | 0.243 | 52% | 92864 | 5.4 | 0.0 |
| decoy: right outpoint and shape, signed over another amount (full check, fails) | 77.149 | 100.104 | 73.770 | 101.871 | 36% | 261 | 2.8 | 0.0 |

#### (1d) A full check: one rung, one blob

| step | median µs | p95 µs | min µs | max µs | spread (max-min)/median | ops per rep | steal % | throttled ms |
|---|---|---|---|---|---|---|---|---|
| full rung, key path, libsodium (X's key cached) | 77.681 | 106.379 | 72.746 | 109.074 | 47% | 255 | 1.7 | 0.0 |
| full rung, key path, libsodium, X's key parsed each time | 92.696 | 116.322 | 81.687 | 116.795 | 38% | 186 | 5.1 | 0.0 |
| full rung, key path, OpenSSL SHA-256 | 91.816 | 124.466 | 75.922 | 152.137 | 83% | 199 | 5.3 | 0.0 |
| full rung, script path, OpenSSL SHA-256 | 160.264 | 213.536 | 149.088 | 220.590 | 45% | 119 | 5.2 | 0.0 |
| full rung, script path, libsodium | 192.651 | 230.841 | 151.186 | 233.675 | 43% | 103 | 6.9 | 0.0 |
| whole blob: 17 ladders, 44 key-path rungs (open, parse, check all) | 4271.682 | 5475.697 | 3595.783 | 5739.754 | 50% | 4 | 9.3 | 0.0 |
| whole blob: 17 ladders, 44 script-path rungs | 7022.375 | 9010.019 | 6729.131 | 10006.167 | 47% | 3 | 4.8 | 0.0 |
| whole blob: 49 ladders, 124 key-path rungs | 11756.091 | 15963.621 | 10225.619 | 18685.995 | 72% | 2 | 5.7 | 0.0 |

#### (1e) N cores: threads at once, aggregate throughput (ops/s) and per-op latency

| op | threads | ops/s median | ops/s min | ops/s max | latency median µs | latency p95 µs | steal % | throttled ms |
|---|---|---|---|---|---|---|---|---|
| verify one signature | 1 | 12087 | 8709 | 13971 | 82.736 | 112.457 | 9.8 | 0.0 |
| verify one signature | 2 | 19632 | 10073 | 26231 | 98.410 | 178.676 | 6.4 | 333.5 |
| verify one signature | 4 | 11148 | 8309 | 39983 | 228.374 | 384.000 | 9.3 | 2503.4 |
| full rung, key path, libsodium | 1 | 11483 | 3757 | 13587 | 87.086 | 146.096 | 9.6 | 33.8 |
| full rung, key path, libsodium | 2 | 20291 | 6971 | 26375 | 90.348 | 164.208 | 4.5 | 0.0 |
| full rung, key path, libsodium | 4 | 11818 | 9709 | 48469 | 306.734 | 354.069 | 7.6 | 3962.5 |
| whole 17-ladder blob (44 rungs) | 1 | 279 | 72 | 292 | 3580.138 | 4667.051 | 2.0 | 29.8 |
| whole 17-ladder blob (44 rungs) | 2 | 383 | 185 | 552 | 5028.014 | 9177.668 | 4.1 | 190.0 |
| whole 17-ladder blob (44 rungs) | 4 | 733 | 196 | 1061 | 4414.744 | 19271.759 | 2.5 | 2556.6 |

**Reading the rows.**
- The signature check is 85% to 95% of a full check. Everything before it is cheap: locating the blob 0.1 µs, opening a 9,216-byte blob 36 µs (once per blob, not per rung), parsing the plaintext 2 µs, parsing a rung 1.7 µs, the sighash 4 to 5 µs, lifting X's key 10 µs (once per outpoint).
- **The cheapest structural rejection** is a byte compare of the input's outpoint at bytes 7 to 42 of a one-input segwit rung, before any parse: 0.004 µs. After the full parse, a wrong outpoint or an output above the spent amount costs 1.6 µs; a malformed rung 0.17 µs.
- **What no structural check can reject**: a rung signed over a different amount, script or key. Its outpoint, shape and fee can be perfect, so it costs a full check (the decoy row, 77 µs). The host's decoys (section 4 of the design) are of this kind, so the decoy bound must use the full-check cost.
- **The invalid-signature row** (75 µs) costs the same as a valid one: BIP 340 has no early exit.
- **Batch verification** (1b): the pinned library has no batch API, so these rows are k single verifications, and the cost per signature stays 72 to 89 µs for every k. The gain is none (D-towermeas-2).
- **N cores** (1e): two threads give about 1.6 times one thread's throughput (19,632 verifications a second against 12,087); four threads are throttled by the container's quota, so their figures say nothing about four real cores.

### 2.1 Totals per rung and per ladder, for the pre-signing map's sizes [R]

From the medians above (95th percentiles in brackets): opening a 9,216-byte blob 35.9 µs (48.3), a 23,552-byte one 98.0 (123.0), parsing 2.0 (2.4) and 3.8 (5.3), X's key 10.0 (17.2) per ladder, a key-path rung 77.7 (106.4), a script-path rung 192.7 (230.8) with libsodium's SHA-256 as `core/tower` uses today.

| Ladder or blob (`PRESIGN-MAP.md` rows) | Rungs | One core, median | One core, p95 |
|---|---|---|---|
| Class A round 1, one candidate on a `to_local` (open, parse, key, rung 0 by the revoke leaf) | 1 script path | 241 µs | 299 µs |
| Class A round 1, one candidate on a payment or second-stage output | 1 key path | 126 µs | 174 µs |
| Penalty state blob, ladder profile (row 12: `to_local` 4 rungs, 8 × 1, 8 × 4) | 4 script + 40 key path | 4.1 ms | 5.5 ms |
| A 24-HTLC breach (the old parse bound, 49 ladders) | 4 script + 120 key path | 10.7 ms | 14.7 ms |
| Claim ladder (row 14, 13 to 34 rungs, offered-success leaf; a 13,312-byte claim blob opened, about 52 µs) | 13 to 34 script path | 2.6 to 6.6 ms | 3.1 to 7.9 ms |
| LH-1 late ladders (row 20, 5 ladders of 12 rungs, late leaf) | 60 script path | 11.6 ms | 13.9 ms |
| One payout (rows 2, 5: one plaintext transaction, key path; nothing to open) | 1 key path | 89 µs | 126 µs |
| A factory's whole payout set at its end date (170, `exit.md` 3.1) | 170 key path | 15 ms | 21 ms |
| 1,000 factories ending at one height: usually 1,000 payouts; at most 170,000 | 1,000 to 170,000 | 0.09 s to 15 s | 0.13 s to 21 s |
| Tree exit steps | none: a free tower never publishes them (`TOWER-SCHEDULING.md` 1b, `PRESIGN-MAP.md` 4.2) | 0 | 0 |

The reviewer's estimate of "about 3 ms per 49-ladder blob" was low by about 3.5 times on this machine: 10.7 to 11.8 ms. The later reviewer's line (the invariant holds below about 0.4 to 0.8 ms a check) is met with room: 0.08 to 0.19 ms a check, 0.23 ms at the 95th percentile.

---

## 3. Sending (measured)

Node: Bitcoin Core 29.2.0 on regtest, `-rpcthreads=16 -checkmempool=0 -checkblockindex=0`, no peers, mempool empty at the start of each run (each run's transactions are mined before the next). Client and node share the container's 1.5-CPU quota.

| call | count | client threads | wall s | calls/s | txs/s | latency median µs | p95 µs | max µs | client CPU µs per call (our code) | build+sign µs per call (not the tower's work) | refused | steal % | throttled ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| TCP connect and close only | 1000 | 1 | 1.12 | 895 | 895 | 61 | 140 | 1034060 | 83 | 0.0 | 0 | 2.8 | 0.0 |
| getblockcount (the RPC round trip, no validation) | 1000 | 1 | 0.57 | 1742 | 1742 | 511 | 898 | 3511 | 250 | 0.0 | 0 | 2.6 | 0.0 |
| testmempoolaccept (one rung, not sent) | 1000 | 1 | 1.14 | 874 | 874 | 938 | 2249 | 7569 | 355 | 222.0 | 0 | 8.1 | 0.0 |
| sendrawtransaction (one rung) | 1000 | 1 | 1.31 | 762 | 762 | 1104 | 2550 | 6992 | 313 | 177.7 | 0 | 5.8 | 0.0 |
| (node's mempool after the run above: 1000 transactions accepted) | | | | | | | | | | | | | |
| sendrawtransaction (one rung) | 10000 | 1 | 19.60 | 510 | 510 | 1433 | 4700 | 28256 | 457 | 162.3 | 0 | 15.1 | 0.0 |
| (node's mempool after the run above: 10000 transactions accepted) | | | | | | | | | | | | | |
| sendrawtransaction (one rung) | 10000 | 4 | 9.27 | 1079 | 1079 | 2138 | 9439 | 47318 | 370 | 181.8 | 0 | 14.5 | 4533.6 |
| (node's mempool after the run above: 10000 transactions accepted) | | | | | | | | | | | | | |
| submitpackage (parent + child) | 1000 | 1 | 2.11 | 474 | 948 | 1641 | 4979 | 11449 | 475 | 344.3 | 0 | 16.2 | 0.0 |
| (node's mempool after the run above: 2000 transactions accepted) | | | | | | | | | | | | | |
| submitpackage (parent + child) | 10000 | 1 | 14.36 | 696 | 1393 | 1271 | 2560 | 19928 | 326 | 352.1 | 0 | 5.0 | 0.0 |
| (node's mempool after the run above: 20000 transactions accepted) | | | | | | | | | | | | | |
| submitpackage (parent + child) | 10000 | 4 | 9.89 | 1011 | 2022 | 2448 | 8695 | 48294 | 317 | 356.5 | 0 | 6.1 | 5257.9 |
| (node's mempool after the run above: 20000 transactions accepted) | | | | | | | | | | | | | |

- Steal over 1 s at the end: 5.6%; load 4.52 4.74 4.71

**Where a send's time goes** (one thread, medians) [M, R]:
- **TCP connect:** 0.06 ms.
- **The rest of the RPC round trip** (HTTP, the node's dispatch, our request and reply handling), from `getblockcount`: about 0.45 ms. **Our client's own CPU is 250 µs of a trivial call** and 310 to 460 µs of a send: `twrpc` resolves the host name, reads the cookie file and opens a new connection on every call (`program/tower/twrpc.c`). That is roughly a third of a send.
- **The node's validation** (policy and script checks, no mempool entry), `testmempoolaccept` less `getblockcount`: about 0.4 ms.
- **Mempool entry, notifications and relay** (`sendrawtransaction` less `testmempoolaccept`): about 0.2 to 0.5 ms.
- **Sustained rate:** 510 a second over 10,000 (1.96 ms a send), a little below the 1,000-send run (762 a second), as the mempool fills. Four threads reach 1,079 a second while the container throttles (4.5 s of throttling in 9.3 s): client and node together are CPU-bound at 1.5 CPUs.
- **Packages** cost about the same per call as a single send and carry two transactions: 696 calls (1,393 transactions) a second from one thread.
- **Caution for any regtest test that asserts a rate.** Regtest turns on `-checkmempool` and `-checkblockindex` by default (signet and testnet nodes do not). With them the first run here measured 131 sends a second over 1,000 and about 9 a second once 7,800 transactions were in the mempool: the node re-checks the whole mempool after every accept. T-7's CI test must set both off (D-towermeas-4).
- **Not measured:** public servers (Esplora `POST /tx`), which D-towersched-15 leaves open; a node with peers (relay to peers adds work); a node whose mempool is already full.
- **A gap found:** the tower's JSON reader (`ports/chain/json.h`, depth 6, which `twrpc` uses) cannot read Bitcoin Core's `submitpackage` answer, which nests 7 levels deep. Every package call here returned "the node's answer is not the expected JSON" although the node accepted every package (its mempool count). Section 7 of the design sends payouts as packages, so T-3 must handle it (D-towermeas-7).

---

## 4. Memory of the store (measured)

#### (3a) The engine: blobs held, as on main (loaded by replay, as at a restart)

| blobs | bytes each (sealed) | heap MiB | heap bytes per blob | overhead per blob beyond its bytes | RSS bytes per blob | load s | steal % |
|---|---|---|---|---|---|---|---|
| 100000 | 1040 | 117.7 | 1234.5 | 194.5 | 1207.7 | 0.84 | 3.4 |
| 1000000 | 1040 | 1143.1 | 1198.6 | 158.6 | 1194.4 | 9.00 | 7.7 |
| 100000 | 9232 | 899.0 | 9426.5 | 194.5 | 9400.2 | 7.52 | 16.2 |
| 300000 | 9232 | 2713.9 | 9485.7 | 253.7 | 9420.3 | 22.17 | 11.4 |

#### (3b) Armed ladders (the scheduler as on main): M blobs of 17 ladders each, one trigger each

| blobs armed | ladders armed | heap MiB | heap bytes per ladder | RSS bytes per ladder | arm time, first half s | second half s | steal % |
|---|---|---|---|---|---|---|---|
| 2000 | 34000 | 123.3 | 3803 | 2240 | 0.26 | 0.26 | 4.5 |
| 10000 | 170000 | 511.6 | 3155 | 2237 | 1.26 | 1.44 | 5.8 |
| 20000 | 340000 | 1023.1 | 3155 | 2237 | 2.98 | 3.06 | 8.5 |

**Reading the rows.**
- **The engine** holds every blob in memory: its bytes plus about **160 to 250 bytes** of overhead each (the blob record, 88 bytes in an array that doubles; two to four 24-byte slots of the locator map, which stays at most half full; allocator rounding). At 1,000,000 blobs of 1,040 bytes that is 1.12 GiB of heap; at 300,000 blobs of 9,232 bytes, 2.65 GiB. So the 8 GiB storage budget of `watchtower.md` 11 is 8 GiB of RAM plus 2% to 15%: about 10 GB at 1 KiB blobs [R].
- **There is no outpoint index on main.** The engine indexes blobs by locator (16 bytes of the trigger's txid), one map slot per blob. An outpoint enters the tower's memory only when its blob is armed.
- **An armed ladder costs 3,155 bytes of heap** (2,237 resident) on main's scheduler: each ladder's record keeps room for 32 rung txids and locks, about 1,700 bytes, whatever its rung count, plus its share of the kept plaintext (9,216 bytes per blob of 17 ladders, 542 bytes per ladder). Arming the whole 8 GiB budget of 9,232-byte blobs (15.8 million ladders) would take about 50 GB [R]. T-2's scheduled set (at most Q = 4 ladders per outpoint) needs its own measurement when built.
- Arming is linear here: 20,000 blobs took 3.0 s for each half.

---

## 5. Steal time and other noise

- **Machine-wide steal** (all 8 vCPUs, from `/proc/stat`), per row: 1.7% to 13.8% in the check rows, 3.4% to 16.2% in the memory rows, 2.6% to 16.2% in the send rows; at the start of the runs 3.8%, at the end 5.6%. Rows above 10%: the locator lookup (10.1%), the script-path sighash (12.2%), the key lift (12.7%), batch rows k = 16 and 64 (13.7%, 13.8%), the 9,232-byte memory loads (16.2%, 11.4%; load times only), the 10,000-send runs (15.1%, 14.5%) and the 1,000-package run (16.2%). Those rows are pessimistic by up to about 20% (1 / (1 − 0.16)).
- **Spread.** Per-row spread (max − min) / median is 20% to 100%: other jobs share the machine. The minimum column is the nearest to a quiet machine (a key-path rung's minimum is 73 µs against a median of 78 µs).
- **The container's quota** (1.5 CPUs): one-thread rows are not throttled (0 ms, or a few ms); two- and four-thread rows are, so their throughput is capped by the quota, not by the cores.

---

## 6. The design's key bounds, recomputed [R]

Figures: the medians of sections 2 and 3, with 95th percentiles where they change a conclusion. "One core" and "two cores" are the design's counts (A3 gives checks two cores).

### 6.1 The 23,255-outputs-per-block service claim (TS-1, class A)

- **Checks.** Round 1 checks one candidate per outpoint born: 23,255 × 126 µs (payment outputs) to 241 µs (`to_local`) = **2.9 to 5.6 s on one core** (p95 4.0 to 7.0 s), against the design's 2.3 s. Far inside a block.
- **Sends.** T_A = 23,255 / r. At the measured r = 510 a second (one thread, 10,000 sustained) **T_A = 45.6 s**; at 1,079 a second (4 threads, quota-bound) 21.6 s; the design assumed 400 a second, 58 s.
- **K for rung 0.** K = 1 unless a block arrives within the checks plus the sends: T = 48.5 to 51 s (one thread), so P(K = 1) = e^(−T/600) = **0.92**, P(K ≤ 2) = 0.997; with 4 threads T = 24.5 to 27 s, P(K = 1) = 0.96. The design's 91% and "K = 2 otherwise" **survive**, toward the tower's own node.
- **Capacity.** C_req = 59,159 sends a path a block takes 116 s at 510 a second and 55 s at 1,079: **survives**. The cost argument's condition (more than 9,009 sends a block beyond class A) needs only r ≥ 54 a second.
- **Not covered:** the counted servers (TR-4 sends every rung to every path). If a public server takes fewer than 400 a second, T_A for that path follows 23,255 / r (D-towersched-15 stays open).

### 6.2 The background-check backlog (the reviewers' 380 to 800 µs line)

The design's worst block needs 23,255 × 4 × 34 = **3,162,680** background checks. They keep up while 3,162,680 × t ≤ 600 s × cores, so the line is t ≤ **190 µs** (one core), 285 µs (1.5 cores, this container), **379 µs** (two cores, the design), **759 µs** (four): the reviewers' 380 to 800 µs is the two- and four-core line.
- **Key-path rungs:** 78 µs (p95 106): 247 s a block on one core. **Survives on one core.**
- **Script-path rungs** (the worst block's 34-rung ladders are claim ladders, script path): 160 to 193 µs (p95 214 to 231): **610 s a block on one core, which does not keep up**; 253 to 305 s on two cores (p95 365 s), **which does**, with a margin of 2 on the median and 1.6 on the 95th percentile.
- So the design's "two cores for checks" (A3) is necessary, not a margin, on hardware like this.

### 6.3 A3, "a check takes at most 100 µs"

Holds for key-path rungs at the median (78 µs) and just fails at their 95th percentile (106 µs). **Fails for script-path rungs** (160 to 193 µs median): the `to_local` penalty rung, every claim rung and every late rung. On a current core [U] (about 1.5 to 2 times faster) the script-path figure would be about 80 to 130 µs: still at or above 100. D-towermeas-6.

### 6.4 The host's decoys (section 4 of the design)

Each decoy is a 1,024-byte state blob under the host's own T with a structurally perfect candidate on the member's X and a bad signature: open (5.4 µs) + parse (about 1 µs) + a full check that fails. On a key-path X that is 84 µs; on the member's `to_local` (script path) 166 to 200 µs (p95 about 238). With 8,388,608 decoys (8 GiB of 1,024-byte blobs) and blocks Poisson at 600 s:

| Member's outpoint | Cores | Worst delay | Blocks expected | P(K ≤ 4) | K at 0.999 | P(39 blocks) |
|---|---|---|---|---|---|---|
| Design (100 µs) | 1 | 839 s (14 min) | 1.40 | 0.947 | 7 | below 10⁻¹² |
| Key path (84 µs) | 1 | 705 s (11.7 min) | 1.17 | 0.968 | 7 | below 10⁻¹² |
| `to_local`, script path (166 to 200 µs) | 1 | 1,393 to 1,678 s (23 to 28 min) | 2.32 to 2.80 | **0.80 to 0.69** | 9 to 10 | below 10⁻¹² |
| `to_local`, script path | 2 | 696 to 839 s (11.6 to 14 min) | 1.16 to 1.40 | 0.97 to 0.947 | 7 | below 10⁻¹² |

- **"Nothing lost" survives** everywhere: a penalty's rung 0 stays the right rung until c + 39, and 39 blocks in the decoy delay has probability below 10⁻¹².
- **"Rung 0 within 14 minutes, K ≤ 4 with probability 0.95" survives only with two cores** for the `to_local` outpoint, the one a breach most needs; on one core it is 23 to 28 minutes and K ≤ 4 with probability 0.69 to 0.80.
- **The colluder** (33,554,432 candidates, design section 4): 2,819 s (key path) to 6,711 s (script path) on one core; K ≤ 26 with probability 0.9998 (design: 16); 39 blocks with probability below 10⁻¹⁰. "No rung changes" **survives**.

### 6.5 Strangers' ladders on main's scheduler (section 10's "main today" row; pins)

On main every armed ladder is sent every tick, and pins hold the blobs. At the measured 1.96 ms a send (510 a second sustained) rather than 1 ms [U]:
- **306,000** strangers' ladders make one tick last a block (design: about 600,000). One session's quota is enough: 20,000 blobs of 17 ladders is 340,000 ladders, a tick of **1.1 blocks**; with 49 ladders a blob (main still parses 49), 980,000 ladders, **3.2 blocks** a tick.
- The draft-1 split's "11.4 million ladders outlast the 19-block window" becomes **5.8 million** (19 × 600 s × 510).
- Before that, memory: 5.8 million armed ladders take about 18 GB of scheduler heap on main (section 4).
- The design's recommendation (keep main's scheduler best effort and the gate shut until T-1 to T-7) is unchanged by this; the numbers make main's row worse, not better.

### 6.6 Summary

Survive: the 23,255 class-A claim and K for rung 0 (toward the own node), C_req and the 9,009 condition, background checks on two cores, "nothing lost" under decoys and colluders. Do not survive as stated: A3's 100 µs for script-path rungs; background checks on one core for script-path ladders; the decoy figure (14 minutes, K ≤ 4 at 0.95) on one core for `to_local`; main's "600,000 ladders a block" (it is 306,000). Not measured: public servers' send rate, a node with peers, two and four real cores (this container has 1.5).

---

## 7. What the benchmark is not

- **Not T-1.** Its verifier is a measuring stand-in: one input, SIGHASH_DEFAULT, a depth-0 control block, the leaf `<key> OP_CHECKSIG`; it executes no other script. T-1 must cover every spend shape a tower holds and be cross-checked against the node (checklist 30). The bench's key-path sighash is proven by the node accepting all 42,000 of its spends; its script-path sighash is checked only against itself (sign, then verify) (D-towermeas-8). The cost of the work does not depend on that.
- **Not a test.** Nothing asserts a threshold; T-7's outcome test ("fails if class A of 23,255 takes more than T_A at the measured r") is still to be built.
- **Not the reference hardware.** This is a shared, throttled cloud machine with a 1.5-CPU container. Re-run `run.sh` on the reference hardware and on a GitHub runner for the 2- and 4-core rows.

---

## 8. Files

- `tests/tower/bench/bench_tower_check.c`: the check, batch, rejection, N-core and memory benchmarks.
- `tests/tower/bench/bench_tower_send.c`: the send benchmarks through `program/tower/twrpc.c` (regtest only: it refuses any other chain).
- `tests/tower/bench/bench_common.h`: timing, statistics, steal and throttling, the BIP 341 sighash stand-in, the rung builder.
- `tests/tower/bench/run.sh`: the one command.
- `tests/tower/bench/CMakeLists.txt`, the option `GZ_TOWER_BENCH` (OFF) in the root `CMakeLists.txt`.
- `signer/tests/bench_keys.c`, `.h`: test-only BIP 340 signing for the benchmarks.

---

## 9. Decisions

- **D-towermeas-1 [DEVIATION] The send path measured is the tower's node port, not `ports/chain`.** — Position: the task says "through the chain port"; `ports/chain` speaks Esplora HTTP to servers and has no Bitcoin Core backend, while the tower program sends through `program/tower/twrpc.c` (JSON-RPC to its own node). — Options: `twrpc` as the program does today; add a Core backend to `ports/chain` (a product change, out of scope); Esplora against a local electrs (none on this server). — Choice: `twrpc`, the code that sends today. — Revisit when T-3 fixes the tower's send path and when public servers are measured (D-towersched-15).
- **D-towermeas-2 [UNCLEAR] Batch verification.** — Position: the pinned secp256k1-zkp (`6152622`) has no batch-verification API; its half-aggregation module needs the signers' cooperation and does not apply to pre-signed on-chain signatures. — Options: measure k single verifications (done: no gain); vendor an unmerged batch module (unreviewed cryptography in a SAFE path: no); wait for upstream [U: none merged as far as checked]. — Choice: no batching; every bound here assumes none. — Revisit if libsecp256k1 or secp256k1-zkp ships batch verification.
- **D-towermeas-3 [DEVIATION] What this server can measure.** — Position: the job's container is capped at 1.5 CPUs and 6 GiB (the machine notes say 10 GB). — Options: measure what fits and say so; skip the large cases. — Choice: 1,000,000 blobs measured at 1,040 bytes, 9,232-byte blobs at 100,000 and 300,000 (the overhead per blob is constant, so the rest is linear); 2- and 4-thread rows reported with their throttling. — Revisit: re-run `run.sh` on the reference hardware or a 4-vCPU GitHub runner for real 2- and 4-core figures.
- **D-towermeas-4 [UNCLEAR] Regtest's debug checks in rate tests.** — Position: regtest turns on `-checkmempool` and `-checkblockindex` by default, which make each accept cost O(mempool) (131 sends a second at 1,000, about 9 at 7,800 here). — Options: turn both off in any test that asserts a rate (done here); measure on signet (no signet runs on this machine). — Choice: both off, stated in the method. — Revisit when T-7's CI test is written: it must set both off.
- **D-towermeas-5 [OPTIONS] Where the benchmark's test signing lives.** — Options: `signer/tests/bench_keys.c` beside `tw_test_keys.c`, built only with the option; signing in `tests/` (a signer-boundary growth finding); signatures from the node (no node in the check benchmark). — Choice: `signer/tests/`, TEST KEYS ONLY, never in a product. — Revisit if the boundary rules change.
- **D-towermeas-6 [CRITICAL] A3's 100 µs does not hold for script-path rungs.** — Position: report, not redesign. Script-path checks (`to_local` penalty rungs, claim and late rungs) cost 160 to 193 µs here (p95 214 to 231); key-path 78 µs (p95 106). Consequences: background checks need the design's two cores (one core: 610 s for a worst block); the host-decoy figure for `to_local` (14 minutes, K ≤ 4 at 0.95) holds only on two cores; nothing is lost in either case. — Options: state two cores as a requirement rather than a margin; measure on the reference hardware (a current core is about 1.5 to 2 times faster [U]); a faster T-1. — Choice: report; the design's owner decides at T-1 and T-4. — Revisit with T-1's measured t_check on the reference hardware.
- **D-towermeas-7 [UNCLEAR] The tower cannot read `submitpackage`'s answer.** — Position: `ports/chain/json.h` stops at depth 6; Core 29's `submitpackage` answer is 7 deep, so `twrpc` reports every package call as a bad answer although the node accepts it. Section 7 of the design sends payouts as packages. — Options: a deeper limit for this one reply; a reader that skips subtrees it does not need; judge acceptance from the mempool (as this bench does). — Choice: none here (no product change); measured by the node's mempool count. — Revisit in T-3.
- **D-towermeas-8 [UNCLEAR] The stand-in verifier's script-path sighash.** — Position: the key-path sighash is proven by the node (42,000 accepted spends); the script-path one only by signing and verifying with the same code. — Options: as is, for a cost measurement; a node cross-check now (a funded script-path output and `testmempoolaccept`). — Choice: as is; T-1 must cross-check every shape against the node (checklist 30). — Revisit at T-1.

**Numbers taken:** none (no wire, journal, record, rule or marker number). No `[MILESTONE-ONLY]` marker: nothing here is milestone-only.

**Blanks to fill.** Re-run on the reference hardware and a 4-vCPU runner; measure the counted public servers' broadcast limits (D-towersched-15); `twrpc` opens a connection, resolves the host and reads the cookie on every call (about a third of a send here), for T-3 to weigh; main's scheduler keeps room for 32 rungs in every ladder record (3,155 bytes per armed ladder), for T-2 to weigh.
