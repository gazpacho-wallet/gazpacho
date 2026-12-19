# Penalty ladders and tower storage: the pensize study (reconstructed)

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

**This is a reconstruction.** The original study was written on the old build server on 2026-12-17 and was lost with it before it reached any branch. `spec/channel.md` 10.3a and `docs/SLICE-2-PLAN.md` cite it, so fix round 1 of #306 (review rev306a M1) rebuilds it here from two sources only:

- the figures `spec/channel.md` 10.3a and 11.2 already state (the sizes, the rates, the locks, the risk); and
- what this branch measures: `gz_ch_state_blob_size`, `tests/channel/test_channel_ladder.c` (the fullest state, 1,000 payments, the chain race), `tests/channel/test_rev2nd200.c` (the penalty file) and `tests/node/test_node_sizing.c` (memory).

Every number below is recomputed from the formula of `channel.md` 11.2 or measured by those tests; none is copied from memory of the original. The original's numbering of options is lost except for the two numbers the specs cite: **option 7** (the profile built) and **option 12** (a tower closing a finished session, owed). The other options carry letters here.

## 1. The question

The owner refused the 8-level design on 2026-12-17 because a tower would store about 137 MB per 1,000 payments. The register row of that day asks for smaller designs, and names one: "3 levels with at most 4 pending payments each way computes to about 20 MB, below today's 23" (today's 23: the one-rung profile at 12 pending each way). The owner then decided ("yes if it's that small its fine"): several penalty fee levels **if** the size is about 20 MB per 1,000 payments, with storage checks in the large-factory tests; otherwise back to the owner.

## 2. The size of one revoked state

`channel.md` 11.2: a tower's state blob holds the header, the `to_local` ladder (target 0), and for each payment output a first-stage ladder (target 1) and a second-stage ladder (target 2). Each record has 5 bytes of kind and length, the header body 7 bytes, a ladder body 38 bytes before its rungs and 4 bytes per rung. A `to_local` rung is V_0 = 297 bytes (script path), a key-path rung V_1 = 162 bytes (both measured by `rung_bytes` in `core/channel/chan_penalty.c`). With R_0, R_1, R_2 rungs and N payment outputs:

```
raw  = 12 + (43 + R_0·(4 + V_0)) + N·((43 + R_1·(4 + V_1)) + (43 + R_2·(4 + V_1)))
blob = 1,024 · ⌈raw / 1,024⌉            stored with a 16-byte tag
```

An ordinary payment revokes two host states (measured in the simulator over 20 payments: 40 revocations), so 1,000 payments store 2,000 blobs. Each revocation also stores one backup blob (`watchtower.md` 2.4): 1,024 bytes plus its tag while the tower acknowledges (sealed by the tower client's code in the test).

## 3. The options

R_0 / R_1 / R_2 are the rungs on targets 0, 1 and 2; "pending" is the most untrimmed payments on one commitment, each way.

| Option | Rungs R_0 / R_1 / R_2 | Pending | raw bytes | `state_blob_size` | State blobs per 1,000 payments | With backup blobs |
|---|---|---|---|---|---|---|
| today (one-rung profile) | 1 / 1 / 1 | 12 + 12 | 10,388 | 11,264 | 22.56 MB | 24.64 MB |
| the refused design | 8 / 8 / 8 | 12 + 12 | 68,271 | 68,608 | 137.25 MB | 139.33 MB |
| A (the owner's example) | 3 / 3 / 3 | 4 + 4 | 9,614 | 10,240 | 20.51 MB | 22.59 MB |
| B | 3 / 1 / 3 | 4 + 4 | 6,958 | 7,168 | 14.37 MB | 16.45 MB |
| C | 4 / 4 / 4 | 4 + 4 | 12,571 | 13,312 | 26.66 MB | 28.74 MB |
| **7 (built)** | **4 / 1 / 4** | **4 + 4** | **8,587** | **9,216** | **18.46 MB** | **20.54 MB** |
| D | 4 / 1 / 4 | 12 + 12 | 23,243 | 23,552 | 47.14 MB | 49.22 MB |
| E | 2 / 1 / 2 | 4 + 4 | 5,329 | 6,144 | 12.32 MB | 14.40 MB |

MB here is 10^6 bytes. Option 7's figures are measured on this branch (`test_channel_ladder`: `fullest` and `thousand`); the others come from the same formula with the same measured V_0 and V_1.

## 4. Findings

1. **Pending payments drive the size, not levels alone.** Going from 12 to 4 pending each way divides the payment part by three; that, not fewer levels, is what brings any ladder near 20 MB (options 7 and D differ only in pending payments: 18.46 against 47.14 MB).
2. **The owner's example (option A) is at the line.** Three levels on every target with 4 pending each way is 20.51 MB of state blobs, 22.59 MB with backup blobs.
3. **One rung is enough on target 1** (the payment output on the revoked commitment). The host can take that output only through its HTLC transaction, whose txid is fixed and whose output then waits W against the full target-2 ladder. So a target-1 ladder buys only speed. Checked adversarially by the chain race in `tests/channel/test_channel_ladder.c` (markets of 5, 15, 40, 150 and 250 sat/vB, the host winning or losing the first race, a late watcher, fee spikes): one rung never loses a payment that a full target-1 ladder would have recovered; it costs at most the HTLC transaction's 330-sat anchor per payment output (2,640 sat a state), when the host publishes late in a market above 10 sat/vB. Taking target 1 to one rung is what lets four levels on targets 0 and 2 fit (option 7 against C).
4. **Option 7 is smaller than the owner's example under either count**: 18.46 against 20.51 MB of state blobs, 20.54 against 22.59 MB with backup blobs; its blob, 9,216 bytes, is under the 10,240-byte hard limit.
5. **The rates.** 10 sat/vB is `htlc_protect_rate` (CH-25 (iii)), rung 0. 200 sat/vB is the top: its fee on the largest rung is 200 × 145 vB = 29,000 sat, and an output keeps that rung only from 58,000 sat (the half rule, finding 7). Between them, 20 and 50 make each step at most 2.5 times the one below, so a market between two rungs overpays by at most that factor once a rung unlocks. With three levels (option B) the steps would be 10, 50, 200 (five and four times).
6. **The locks.** Rung k waits ⌊k · L / (R − 1)⌋ blocks, L = W − 26 on signet (W = 144: 0, 39, 78, 118). For the real network the study proposed W = 2,016 with its own constants, L = 1,849: 0, 616, 1,232 and 1,849 blocks, about 4.3 days a step with four rungs and 6.4 days with three.
7. **No fee above half the output** (owner, 2026-12-17): a rung whose fee would exceed half the swept value, or leave less than 330 sat, is dropped with every rung above it; the locks spread over the rungs kept.

## 5. Recommendation: option 7

Four rungs at 10, 20, 50 and 200 sat/vB on targets 0 and 2, one rung at 10 sat/vB on target 1, at most 4 pending payments each way. It is the largest protection under the owner's example's size: more levels where the guarantee is (targets 0 and 2) and a single rung where a rung only buys speed (target 1, finding 3).

What this costs and what it leaves, in `channel.md` 10.3a: the plain risk (a locked member loses a large output only if the market stays above each rung for the whole wait before the next), the 4-pending limit (`too_many_pending`), and the penalty file's bound (324 revocations with 4 payments pending each way, D-penladder-11).

## 6. Owed, from the study

- **Option 12**: a tower closing a finished session, so that it can drop the blobs of a channel whose output is spent (`channel.md` 10.3a "Owed").
- The tower blobs and the backup blobs themselves (SL2-B7).
- Waking the person when a breach meets a market above the highest unlocked rung (`docs/notes/presigned-safety.md` D-presign-9 (b)).

## 7. Decisions for the owner

- **D-penladder-10 [DEVIATION] Four levels where the owner's condition named three.** The owner's condition: "3 levels, at most 4 pending payments each way … about 20 MB". Built: 4 rungs on targets 0 and 2 (10/20/50/200 sat/vB), 1 on target 1. Options: (A) 3 rungs on every target, 20.51 MB, the owner's words; (B) 3 rungs on targets 0 and 2, 1 on target 1, 14.37 MB (16.45 MB with backup blobs, the only one here under 20 MB counted either way); (7) 4 / 1 / 4, 18.46 MB. Chosen: 7, because it is smaller than the owner's own example under either count and gives the guaranteed targets one level more; the condition's purpose (size) is met, its letter (3 levels) is not. Revisit at the owner's review; B is the fallback if the owner holds to 3 levels or wants under 20 MB with backup blobs counted.
- **D-penladder-4 [UNCLEAR] Which bytes the owner's "about 20 MB" counts.** State blobs only: 18.46 MB, under the 20.5 MB line. Everything a tower stores (backup blobs too): 20.54 MB, **above the line by 44,000 bytes**. The test keeps the line on state blobs and holds the total exactly. Revisit at the owner's answer; if the total must be under the line, option B fits, or a smaller padding step (state blobs to a multiple of 256 bytes: 8,704 bytes, 19.52 MB in all) would.
