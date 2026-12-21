# The large factory: how big, and where it stops

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

The test is `program_big_factory` (`tests/program/big_factory.py`). It runs on Bitcoin Core 29.2 regtest (the floor since 2026-12-12, CVE-2025-62861: mempool corruption on reorg), in the nightly deep checks (label `slow`), and not per pull request. Every fee is 0.1 sat/vB. The numbers below come from one run on the build server on 2026-12-09, on Core 29.1 (`big-factory.json` in the run's folder).

## The answer in one paragraph

**The program forms, funds and runs a factory of at most 23 members.** At 24 members and above, including 32, 64 and 127, the host refuses the terms when the lobby opens (`400 bad_terms`), before any member joins and before any coin moves. The refusal comes from check M2 (`gz_terms_check_tree_size`, `core/lobby/fit.c`): the tree would need more signed transactions than the node signs (`GZ_NODE_MAX_TREE` = 64, `core/node/internal.h`). Slice 2b piece 3 (#281) raised the engine's own limits to 512 items and 65 participants, and kept the node's at 64 transactions and 32 participants until piece 5 sizes the node's exit budgets and list constants; the test reads both from the headers (fixed 2026-12-21: until then it read only the engine's, took 32 for the ceiling and failed there). Behind it sit two more caps of 32: participants per round (`GZ_SIGN_MAX_PARTICIPANTS`, which is also a wire-format bound, `GZ_RMSG_MAX_PARTICIPANTS`) and lobby seats (`GZ_LOBBY_MAX_SEATS`). The refusal is clean, and the test asserts that. **The tree itself scales to 127 members:** built by the rules and the import byte for byte, signed with every key in one process, funded, two exits at the deepest leaves, the host's sweeps, and a ledger exact to the satoshi. This test weakens nothing. Raising the program's limits is a product decision, listed at the end.

## What runs

| Part | Members | Processes | What happens |
|---|---|---|---|
| Program | 16, 23 (the ceiling) | host + every member a separate `gazpacho-test` | Lobby, signing round, funding, Live; host stopped; two members at the deepest leaves leave alone through the node's commands (S2, then S3); host's timeout spends of the other root outputs (S4, `--test-sweep`); ledger |
| Program | 32, 64, 127 | host only | The open is refused (`bad_terms`, M2); the test checks that nothing was broadcast and the host's coin is unspent; no member is started |
| One process | 64, 127 | `tree_massexit` holds every key (test keys) | The tree signed in one process, funded; the two deepest members' paths published step by step; the host's timeout spends of the other root outputs; ledger |

The ramp follows the owner's rule of 2026-12-09: the sizes run one after another. Before each size the run needs a 1-minute load below 6, more than 4 GB available and swap not growing, and otherwise waits. Members start in batches of 8, and a watchdog stops everything if available memory falls below 2 GB. The lowest available memory seen in the run was 11,829 MB.

## Results

| | Program 16 | Program 23 | Program 32 | Program 64 | Program 127 | One process 64 | One process 127 |
|---|---|---|---|---|---|---|---|
| Shape (interior, leaf) | [4], 3 | [8], 3 | [8], 3 | [8], 3 | [8, 4], 3 | [8], 3 | [8, 4], 3 |
| Depth D / path length | 3 / 5 | 3 / 5 | 3 / – | 4 / – | 4 / – | 4 / 6 | 4 / 6 |
| Tree transactions | 45 | 62 | 89 | 185 | 358 | 185 | 358 |
| Outcome | Live, exits, sweeps | Live, exits, sweeps | **refused at open** | **refused at open** | **refused at open** | funded, exits, sweeps | funded, exits, sweeps |
| Factory output (sat) | 3,211,510 | 6,422,771 | – | – | – | 12,847,315 | 25,692,363 |
| Funding fee (sat, vB) | 16, 154 | 16, 154 | nothing sent | nothing sent | nothing sent | 210, 2,019 (test wallet) | 153, 1,477 (test wallet) |
| Signing round | 2.6 s | 1.8 s | – | – | – | 0.34 s wall, 0.19 s CPU | 0.35 s wall, 0.34 s CPU |
| Memory | host 43 MB; member 42 MB avg, 44 MB peak; all 17 processes 719 MB | host 43 MB; member 42 MB avg, 44 MB peak; all 24 processes 1,015 MB | host 41 MB | host 41 MB | host 41 MB | peak 29 MB | peak 29 MB |
| Path fees (two paths, sat) | 120 (7 steps) | 137 (7 steps) | – | – | – | 154 (8 steps) | 163 (8 steps) |
| Anchors | 7 × 240, each spent by the engine's anchor-only child (fee 1,680) | 7 × 240, likewise | – | – | – | 8 × 240, left unspent | 8 × 240, left unspent |
| Host sweeps (count, fees, back) | 3, 39, 2,408,394 | 7, 91, 5,619,586 | – | – | – | 7, 91, 11,241,062 | 7, 91, 22,480,479 |
| Ledger: fees + left | 1,839 + 3,209,671 | 1,908 + 6,420,863 | – | – | – | 245 + 12,847,070 | 254 + 25,692,109 |
| Slowest exit (blocks) | 42 | 43 | – | – | – | 8 (harness pace) | 8 (harness pace) |

Notes on the table:

- **Depth D** is the number of fixed levels (terms.md 4.2). A path is D + 2 tree transactions in Slice 1.5, which has no commitment yet.
- **Signing round.** For the program, this is the time from `sign-begin` to Funding on the host, with every member on one machine. For one process, it is the wall time and CPU time of `tree_massexit build`, which signs every transaction with every key, and its peak RSS.
- **Fees.** Funding is the funding transaction's fee. Path fees are the fees of the tree transactions on chain (the two paths). Each step carries a 240-sat anchor. The program's exit engine sent every step as a package with a 65-byte anchor-only child, so the 240 sat went to fees and the child's one output is a zero-value OP_RETURN. The test checks both and finds every child on chain. The one-process steps went alone at the node's 0.1 sat/vB floor, leaving their anchors unspent. Either way the anchors are in the ledger. The funding in the one-process part comes from the node's test wallet, so its fee is not the host's. Sweeps are the host's timeout spends at 0.1 sat/vB.
- **Ledger.** The factory output equals every fee plus every output left unspent, to the satoshi, from the chain alone. Every output left is named, and every one except the children's zero-value OP_RETURNs is unspent on chain: anchors not spent by a child, the two members' channel and spare outputs, the tree outputs under the exited branch that wait for the host's deeper sweeps, and the host's sweep outputs. Every output of the root kickoff is spent exactly once, by a path step or a host sweep.

## Exit delay against the bounds

In the program runs, the first member's whole path (5 steps) took 42 and 43 blocks from its confirm to its exit's end, with steps confirming 7 to 10 blocks apart. The second member (S3) needed only its own 2 steps: about 30 blocks. The least possible is D + 2 steps + B = 8 blocks. The allowance (D + 2)·A + B, with A = 6, is 33 blocks, and the measured exits exceed it; see finding 2.

- **Placement need** (exit.md 4.4, signet constants): E − E_wd ≥ (B − 1) + S_spare + (D + 3)·A + M_host. That is 190 blocks at D = 3 and 196 at D = 4, far below BOLT's 2,016-block ceiling. The terms in the test (lifetime 4,320) clear it.
- **Timeouts.** The host's per-level timeouts (`cltv`) span 25 (D = 3) and 35 (D = 4) blocks below the root outputs' height L, and every exit ended well before the first timeout on its path. The test asserts this.
- The one-process exits run at the harness's own pace (one block a step, no exit engine), so they show only the least number of blocks, not a measurement.

## Signing messages against the limits

Computed from `signing.h`'s formulas, with this tree's items and signers in place of the engine's maxima. These are not captured from the wire.

| Bytes | 16 | 23 | 64 | 127 | Limit |
|---|---|---|---|---|---|
| Signers of the root | 17 | 24 | 65 | 128 | 32 (`GZ_SIGN_MAX_SIGNERS`, `GZ_RMSG_MAX_PARTICIPANTS`) |
| Proposal (bound, with the 8,192-byte funding cap) | 11,464 | 12,374 | 17,704 | 25,894 | 65,533 unsplit |
| A member's nonces | 772 | 772 | 906 | 906 | 65,533 unsplit |
| The host's nonces to one member (its path) | 3,902 | 4,682 | 11,318 | 20,548 | 65,533 unsplit |
| Every item's nonces at once | 16,622 | 22,314 | **75,182** | **147,720** | 65,533 unsplit; 1,048,576 split |

At 64 members and above, the host's message carrying every item's nonces no longer fits one unsplit envelope (65,533 bytes). It needs the split form, which goes up to 1 MiB (`GZ_RMSG_MAX_WHOLE`). The engine's own static bound (`GZ_SIGN_MAX_MSG`, 266,726 bytes) assumes at most 32 signers on at most 64 items, so it would have to grow with any raised limit.

## Memory

A member process held 42 MB RSS on average after Live (peak 44 MB, the same at 16 and 23 members), and the host 43 MB. The 23-member factory took about 1 GB for its 24 processes. Memory hardly depends on the factory's size at 16 to 23 members, so a 127-member factory as separate processes would need about 127 × 42 MB ≈ 5.3 GB for its members on one machine. That fits this server's 15 GB but leaves little room beside other work. It was not run, because the program refuses that size. The one-process build peaked at 29 MB at both 64 and 127 members (0.2 to 0.35 s of CPU to sign every transaction with every key).

### Each process's peak, bounded (2026-12-21)

The test bounds every process's peak (VmHWM) at 64 MiB and the factory's sum at 64 MiB a process (rev306a L3). On main of 2026-12-20 every process peaked at 88 MB at 16 seats, idle or not: 85 MB was there before any lobby. Two blocks the program keeps for its whole run were made resident in full, used or not: the locked watcher's channel files (19.3 MB under the ladder profile, cleared in full at the stop every node makes at its unlock) and the exit engines' table (19.9 MB, zeroed in full at the first start). The growth came in steps over 2026-12-10 to 12-18 (a member just after start: 42 MB, then 48, 58 with the payment engine #201, 66 with the locked watcher #203, 67, 78 by 12-16, 85 with the ladder's larger files #306), and the bound came in with #306 itself (its fix round, 12-18), when a process already started at 78 MB: the nightly regtest job first ran it on 12-20. Now the watcher clears only the entries it filled, and the engines' blocks come from zeroed pages that take memory only where the node writes. Measured on Core 29.2 regtest (Release, gcc 13):

| | before | after |
|---|---|---|
| a member just after start | 85 MB | 46 MB |
| 16 seats after signing, largest process | 88.4 MB | 51.0 MB |
| 16 seats, all 17 processes | 1,496 MB | 836 MB |

`program_idle_memory` (per pull request, seconds, no node) holds an idle host and member to 56 MiB, so a block made resident again fails there and not only at night. The wipe at an incarnation's end (a lock or a restart) still overwrites every block in full, so a node that restarts in place peaks higher; that is left for its own change (it is the path that scrubs secrets).

### The signing engine's memory (Slice 2b piece 3)

Measured with `docs/notes/s2b-measure/sizes.c` (gcc 13, x86-64), as `SIGNING-64.md` 7.3 asks. Built on tentative owner decisions (2026-12-07).

| Structure | Piece 2 (P = 65, I = 64, dense) | Dense at I = 512 (2.2, measured before piece 1's sets) | Piece 3 (I = 512, S = 2,048, slot pool) | Transaction pool (D-s2b-3-1) |
|---|---|---|---|---|
| `gz_sign_t` | 11,598,784 | 72,603,056 | 16,909,864 | **15,822,968** |
| `struct gz_sign_round` | 850,128 | 6,530,232 | 1,144,272 | 1,035,368 |
| `gz_sign_def_t` | 64,512 | 455,168 | 455,168 | 346,264 |
| `gz_sign_kept_t` | 8,848 | 37,888 | 52,304 | 52,304 |
| `GZ_SIGN_MAX_MSG` | 541,286 | 4,329,574 | 270,694 | 270,694 |

Peak RSS of `test_signing_wide participants` (65 engines in one process): 748 MB on piece 2, 1,086 MB on piece 3, about 5.2 MB more an engine, as the `sizeof` says (measured before check_def's 16,896-byte per-item txid cache, about 1.1 MB more for 65 engines). `test_signing_wide items` (E-64 at 498 and 510 items and E-SLOTS at 2,048 slots, 65 engines) peaks at 1,116 MB. `test_signing_wb` asserts the engine at most 15,830,000 bytes, a round at most 1,040,000 and a definition at most 350,000 (MEM).

The transaction pool (D-s2b-3-1, built on tentative owner decisions, 2026-12-07) replaced each item's fixed 720-byte buffer. An item's unsigned transaction is now `tx_len` bytes at `tx_off` in its definition's pool, placed by `gz_sign_item_set_tx`. One item may be up to `GZ_SIGN_MAX_TX` = 66 + 43 P = 2,861 bytes, enough for a design-2 payout or a cooperative close that pays every participant. The pool holds `GZ_SIGN_MAX_TX_BYTES` = T_max × 720 + 64 I + 43 P I_m = 259,728 bytes at N = 64. The real 64-member design-2 rounds use 67,304 bytes (shape [8]) and 73,834 bytes (binary) of it. A definition past the pool is refused before any nonce with reason 9. The engine is 1,086,896 bytes smaller (about 1 MB), because nine definitions each hold 259,728 pool bytes instead of 512 × 720 = 368,640.

The signing tests keep their harnesses and worlds on the stack. A test builder no longer holds a 455 KB definition. Before that change, clang's ASan gave `test_signing_wb`'s `main` a 21.6 MB frame, past the default 8 MiB stack. Static asserts in `tests/signing` now bound these structures, and every signing test target is built with an error past a 4 MiB frame.

The signer process's hold ceiling follows `GZ_SIGN_MAX_ITEMS` (`signer/hold.c`), so it rose from 64 to 512 items with this piece. Each hold's txid arrays grew from 4 KB to 32 KB. This is memory-safe, because one constant bounds both the check and the arrays. It cannot be reached yet, because the node refuses design-2 rounds (D-s2b-3-8).

## Findings

1. **[CRITICAL] The program stops at 23 members; SuperScalar's exhibition runs 127.** The binding check is M2 at the lobby's open: the tree must fit the signing engine's 64 items. After that come 32 participants (an engine and wire-format bound) and 32 seats. All of them fail closed, at the open, with no coin moved. Reaching 64 or 127 members needs, together: `GZ_SIGN_MAX_ITEMS` ≥ 358 (127 members, shape [8, 4]); `GZ_SIGN_MAX_PARTICIPANTS`, `GZ_SIGN_MAX_SIGNERS` and the wire's `GZ_RMSG_MAX_PARTICIPANTS` ≥ 128 (a messages.md change); `GZ_LOBBY_MAX_SEATS` ≥ 127 plus standbys; `GZ_NODE_MAX_CONNS` (64) above the member count; and messages that use the split form. That is the signing engine (SAFE lane) and the specs, not this test. The tree code already handles it (the one-process part).
2. **The exit engine's pace on regtest is about 8 to 9 blocks per step.** Blocks were mined every 2 s here, and the engine's waits are counted in time, so this overstates what a 10-minute chain would show. It is still more than A = 6 (exit.md 4.3, "measured by S2"). S2 on signet should measure A. The test records the figure and does not assert it.
3. **The host's deeper sweeps are not on main** (P5's recover call, #181). The host sweeps only root outputs. The tree outputs under an exited member's branch stay on chain, named in the ledger, for the deeper sweeps to collect.

## How to run it

```
GZ_BITCOIN_BIN=<folder with bitcoind and bitcoin-cli> ctest --test-dir build -R '^program_big_factory$' --output-on-failure
```

Options for a direct run: `--sizes 16,32,64,127` (the program's ramp; the ceiling is added) and `--tree-sizes 64,127` (one process). The run takes about 23 minutes on the build server.
