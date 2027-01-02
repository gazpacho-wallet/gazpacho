# Keeping the journal from filling up: compaction and the other growth limits

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Design note, 2026-12-17 (job jcompact), **fix rounds 1 to 4** after review revjca, its three re-checks, and PR #308's prior-art verdict. **Proposed, for two SAFE reviews before any code.**
- Lane: **SAFE** (the journal, storage and backups, the penalty file, the tower's blob logic).
- Docs only: nothing here changes code, a record or a rule yet.
- The record and field numbers named below are proposals, checked free on 2026-12-17 (`journal_lineage` moved to `0x00040018` on 2026-12-31, D-fix463-5 in `spec/payment.md`). The code PR that takes one checks it again first.

**Step 1 is a separate note.** `JOURNAL-STEP1.md` (W1 here) is the first step and can be reviewed and built alone: sparse whole snapshots, 53 KB a member payment and 45 KB a routed payment. This note covers everything after it. Each later step works with or without step 1.

This note answers one question: **why does one payment write over half a megabyte of journal, and what must change so that a host and its members can make tens of thousands of payments without stopping?** It starts from the limits PR #300 (branch `resource-limits-tests`) measured and from its first review (rev300a).

Marks: **[M]** measured for this note (method in the appendix); **[C]** read from the code or a constant; **[I]** inferred or estimated; **[P]** proposed here; **[V]** checked against the designer's posts.

## Changes, fix round 4 (revjca re-check 3)

| Finding | Change | Where |
|---|---|---|
| M6: a whole record of the wrong length was still reported as corruption | It returns `GZ_ERR_VERSION` too (the AEAD rules out disk damage); whole records read as the base tag, so an old-layout decoder covers them; T1.6 whole-record case and a rule-off | `JOURNAL-STEP1.md` 3, 5 (D-jstep1-7) |
| L8: the incarnation entry holds no program version | The message shows the found and expected layout tags, not a version; no new record | `JOURNAL-STEP1.md` 3 (D-jstep1-8) |
| L9: decoding comes after step 5's writes | The claim is relaxed: only the start counter and the incarnation entry are written, as at any start; T1.6 asserts that and every other file unchanged. `local-api.md` added to commit 2 | `JOURNAL-STEP1.md` 3, 5, 6 |

## Changes, fix round 3 (revjca re-check 2; PR #308's verdict)

| Source | Change | Where |
|---|---|---|
| revjca M4: the tag hashed names, type spellings and the target | The tag hashes only leaf offsets, sizes, counts and scalar classes; the generated header asserts every leaf's `offsetof` and `sizeof`, so any platform whose layout differs fails at build. A rename leaves the tag equal (T1.6) | `JOURNAL-STEP1.md` 3, 5 (D-jstep1-4) |
| revjca M5: a tag mismatch was reported as corruption, whose remedy is a restore | New `GZ_ERR_VERSION` and start outcome `version_mismatch`: "written by another version", no file touched, no restore offered. CI refuses a tag change without an old-tag decoder or a labelled owner decision | `JOURNAL-STEP1.md` 3, 5 (D-jstep1-5) |
| #308: order after step 1 | Step 1 (with W2-0), then **W1h, the host's H22 counter as its own small record**, then W2 compaction, then **W2p, typed per-payment records**, then **WV, a versioned encoding** (a gate before any phone build or restore on another device) | 0, 3.1 to 3.4, 11 |
| #308: drop deltas | W1c is dropped; its tests, PR and D-jcompact-12 are withdrawn | 3, 10, 11, 12 |
| #308: a CI budget | **WB**: bytes and syncs per payment as ratchets in `program_resource_pay` | 3.4, 10, 11 |
| #308: prior art | New short section pointing to #308 | "Prior art" |
| Step 1 kept small | `JOURNAL-STEP1.md` 8 lists what of it is later thrown away (about two thirds, as read-only legacy) | `JOURNAL-STEP1.md` 8 (D-jstep1-6) |

## Changes, revjca re-check (fix round 2)

| Finding | Change | Where |
|---|---|---|
| H3: a sparse record carried no length, so after a struct change it would decode silently into a shifted layout | Every sparse snapshot begins with a layout tag and its length; the grammar is pinned (run count, explicit tail); any mismatch is refused `GZ_ERR_CORRUPT` at load. The tag is generated from clang's record layout, with a `sizeof` static assert (build fails) and a CI check (same-size changes fail), so a struct change cannot forget it. New test T1.6 and rule-off entries | `JOURNAL-STEP1.md` 3, 4, 5, 8 (D-jstep1-3) |
| L6: TLV fields must ascend (`envelope.c:152`) | Field 16 is written after fields 8 to 14, and field 22 after field 16 | `JOURNAL-STEP1.md` 3; 4.2 |
| L7: on the host, S3 records the member's revocation | Field 22 is the **counterparty's** secret for n, on both sides: on a member the host's, on the host the member's. Both sides write it | 4.2, D-jcompact-15 |
| W2-0 may join step 1 | Step 1's PR has three commits, the third W2-0 | `JOURNAL-STEP1.md` 6; 0; 11 |
| Nit: 32 or 40 bytes a lineage generation | 40 bytes, everywhere | this table, below |

## Changes, revjca (fix round 1)

| Finding | Change | Where |
|---|---|---|
| H1: the CH-19 `(n, secret)` entries exist only inside superseded snapshots, so W2 would destroy them; `penalty_record` was missing from the keep list | **New first piece W2-0: S3 writes the secret as field 22.** `revocation_kept` carries it. For journals written before W2-0 the compactor takes it from that record's snapshot and cross-checks it, refusing the compaction on a mismatch. `penalty_record` (`0x00050004`) is kept byte for byte. A new table walks `exit.md` 10.1's CH rows one by one. New test T2.1b compares the CH-19 record, not the start state | 4.2, 4.3, 10 |
| H2: no folder sync between writing `mark.gzm.new` and the journal's rename | Folder sync after both `.new` files are written, before the commit rename. T2.3 gains a REORDER case that drops a `.new` name | 4.4, 4.5, 10 |
| M1: deltas are not the smallest safe first step | Step 1 is now **sparse whole snapshots**, compared honestly with "save only used slots and no host-only arrays" on the same records (125 KB and 141 KB, against sparse's 53 KB and 45 KB). It is split into `JOURNAL-STEP1.md`. Deltas become a later step, W1c, with keyframes and a writer self-check | 0, 3, `JOURNAL-STEP1.md` |
| M2: a full disk was not designed | New 4.7. A write or sync error while compacting abandons it and starts on F1. A free-space check runs first. A reserve file can be released to make room. Compaction runs before F1's incarnation entry, so a journal at its hard limit can still compact. ENOSPC tests | 4.7, 10 |
| M3: a lineage window of 16 generations could make a false "behind" | Every generation is kept (40 bytes each). Test across 40 compactions | 4.3, 4.4, 10 |
| L1: positions of kept records; the newest S3's penalties counted twice | Kept and replacement records stay at their source positions. The newest S3 is never also a `revocation_kept` | 4.3 |
| L2: the lock stays on F1's inode after the rename | `journal.gzj.new` is locked before the rename | 4.5 |
| L3: the completion rule changed evidence before the rest of the start rule passed | It renames only after the rest of storage 6.3 passes against F2 | 4.6 |
| L4: settled payments' preimages are dropped; `revocation_kept` priced at its compact size while the plan deferred the compact encoding; the member's retained sum | The loss of proof of payment is stated, with its option (D-jcompact-14). The compact penalty encoding moves into W2. Retained sizes are recomputed (member about 1.4 MB with secrets) | 4.3, 6, 9 |
| L5: 18,244 bytes for both the struct and the record | `gz_che_persist_t` is 18,200 bytes; the record is 18,244 with its TLV (probed) | 2 |
| Found while fixing | Section 6 offered shachain for the host's secrets. CH-19 says the host draws its per-commitment secrets **at random**, so shachain does not apply; the option is corrected | 6, D-jcompact-6 |

## 0. Summary

1. **Why a payment writes 0.6 MB (member) and 1.65 MB (host): whole-state snapshots** [M].
   - Every save writes the channel engine's whole state (`gz_che_persist_t`, 18,200 bytes). When the payment state changed, it also writes the payment engine's whole state (`gz_pay_persist_t`, 129,272 bytes, mostly empty slots).
   - A member makes about 4 payment saves and 5 channel saves a payment. The host makes about 11 of each a routed payment, because it saves its payment state with every batch.
   - 85 % of a member's journal and 88 % of the host's is the payment snapshot.
2. **Step 1 (`JOURNAL-STEP1.md`): sparse whole snapshots** [M].
   - Zero bytes are skipped, and every record still holds its engine's whole state.
   - Result: 53 KB a member payment and 45 KB a routed payment. A host then routes about 23,600 payments before its hard limit, and a member reaches its 2,048-payment penalty cap first.
3. **W2, compaction** (section 4). At a start, the journal is copied into a new file holding only:
   - the newest snapshot of each channel and of the payment engine;
   - every CH-19 entry with its penalties;
   - every other record, byte for byte.

   The files then switch at one rename, crash-safe at every byte, and a full disk is handled. A lineage record keeps the anti-rollback mark, the penalty file and the bundle consistent without rewriting them.
4. **Between step 1 and W2, and after W2** (section 3, after PR #308's prior-art study): the host's H22 counter as its own small record (W1h); typed per-payment records (W2p); a versioned snapshot encoding (WV); a CI budget for bytes and syncs per payment (WB). XOR deltas (W1c) are dropped.
5. **Then** (sections 5 to 8):
   - a start that streams the journal (start memory from up to 1.03 GiB to about 24 MiB);
   - the penalty file as an index in memory with the penalties on disk (no 2,048 cap; the designer's leaves allow "practically unlimited" updates [V]);
   - the tower's blobs on disk with an index in memory;
   - compaction while running;
   - retention rules for per-factory records.

| Order | Work | Lane | What it lifts |
|---|---|---|---|
| (built: #304, `payment.md` PM-3a; not this note) | LP-2: a paid or expired invoice's slot is freed for a new invoice (`core/payment/pay_payee.c`) | SAFE | A member receives more than 16 payments |
| **W1** (`JOURNAL-STEP1.md`) | Sparse whole snapshots: a stop-gap, mostly thrown away later (`JOURNAL-STEP1.md` 8) | SAFE | Member: 617 KB to 53 KB a payment. Host: 1,654 KB to 45 KB a routed payment |
| W2-0 (in step 1's PR) | S3 writes CH-19's secret as its own field | SAFE | What compaction must keep exists as a field |
| W1h | The host's H22 batch counter as its own small record (3.1) | SAFE | The host stops rewriting the payment snapshot at every batch only to carry the counter |
| W2 | Compaction at a start: checkpoint plus tail, a new file and a switch | SAFE | The journal stays near what a start needs, at any number of payments |
| W2p | Typed per-payment records, as `journal.md` 9.3 already says (3.2) | SAFE | The payment snapshot (85-88 % of the journal) goes; a payment writes its own small records |
| WV | A versioned snapshot encoding for the channel state (3.3) | SAFE, spec review first | Portable journals: a **gate before any phone build and before any restore on another device** |
| WB | A CI budget: bytes and syncs per payment (3.4) | FAST (a test) | Growth caught in review, not at "storage full" |
| W3 | Streaming start | SAFE | Start memory bounded (about 24 MiB) |
| W4 | Penalty file: index in memory, penalties on disk | SAFE | The 2,048-payment channel cap |
| W5 | Tower: blobs on disk, index in memory | SAFE | Tower memory (LM-3) |
| ~~W1c~~ | XOR deltas: **dropped** (PR #308) | — | — |
| W6 | Compaction while running (an in-process restart at a quiet point) | SAFE | Long runs without a restart |
| W7 | Retention of per-factory records (lobbies, finished rounds, activity); the guard's supersession | SAFE | Growth with the number of factories |

## Prior art (PR #308)

This note was first designed from our own code alone. PR #308 (`docs/design-2026-12/STORAGE-PRIOR-ART.md`, job storeprior) compares it with LDK, LND, Core Lightning and Eclair, pinned to their current releases, and with general storage practice. In short:
- **Nobody else saves the whole payment state at every save.** Payments are small per-payment rows or records everywhere. Ours is a 129 KB snapshot, 85-88 % of our journal. Hence W2p.
- **Whole channel state per update has one precedent, Eclair**, but versioned and overwriting one row. Ours is a raw C struct appended forever. Hence WV and W2.
- **What is kept per old state is small and explicit** (LND about 100 B, LDK 40-150 B, secrets about 2 KB a channel). Ours, about 400 B a revocation with signed penalties, is by design and stays (section 6).
- **The textbook shape** (small records in a log, a periodic checkpoint, a new file switched in atomically, must-keep records carried forward) is W2's shape. None of the four seals its store against rollback; ours is stricter, and W2 keeps that.
- **Syncs per payment**: ours 31 to 49, against about 8 for LDK and LND. Hence WB's budget.
- **Verdict:** this note's architecture is right; the record content is what is wrong. Build order: step 1 with W2-0, then W1h, then W2, then W2p, then WV. Drop W1c. Encrypted SQLite is deferred, not refused (#308's decisions D-storeprior-1 to -7).

## 1. What PR #300 found, checked again

| Finding of #300 | Checked here | Where |
|---|---|---|
| Host stops after about 660 routed payments, 1.6 MB each, at any factory size | **True.** Measured 1,654 KB a routed payment: the hard limit (1 GiB) after **649** routed payments, the soft limit (768 MiB) after 487 [M] | 2 |
| Member stops after about 1,760 payments | **True** to within the run. Measured 617 KB (member a: 10 sent, 10 received) and 656 KB (member b: the same plus 6 unpaid invoices) a payment. At their mean, 636 KB, the hard limit comes after about 1,690 [M] | 2 |
| Channel stops at 2,048 payments (penalty file) | **True.** 4,096 revoked host states (`GZ_CHW_MAX_ENTRIES`), two a payment. In this run, 2.0 revocations a payment and 1.03 penalties a revocation [M, C] | 7 |
| A start reads the journal twice (2.1 GB at the limit) | **Overstated** (rev300a M2). The file is read whole once (`read_device`, `ports/storage/journal.c`), decrypted entry by entry into a buffer of at most 8 MiB, and freed before the node starts. Peak is about 1 × journal + 8 MiB. **But** the program then walks the journal **five times** from disk, each walk reading and decrypting every entry again: the keys (`keys_from_storage`, two walks), the penalty file's reconciliation (`pf_from_journal`, two walks), and the node's start (one) [C] | 5 |
| #285 raised member writes from 357 KB to 612 KB | **True.** `gz_pay_persist_t` grew from 65,528 to 129,272 bytes (the host-only `quote`, `ext` and `xhold` arrays, which are zero in a member's records) [C] | 2 |
| A tower keeps every blob in memory | **True.** `add_blob` copies each blob into the heap (`core/tower/engine.c`). The log on disk (`tower.log`) is replayed into memory at every start and compacted then [C] | 8 |

## 2. Why one payment writes 0.6 to 1.65 MB: the journal by record type [M]

**The run.** One run of `program_resource_pay`:
- three real programs: a host, and members a and b;
- 20 payments of 1,000 sat, alternating a to b and b to a;
- no chain; gcc 13 Release;
- branch `resource-limits-tests` at 61d257b0, which includes #285.

Each data folder was then dumped with the test build's `--test-dump-journal`.

**Member a** (12,337,067 bytes of records for 20 payments; 124 batches):

| Type | Record | Count | Bytes | Each | A payment |
|---|---|---|---|---|---|
| `0x00060010` | `payment_state` (the payment snapshot, no P-record) | 31 | 4,007,804 | 129,284 | 1.55 |
| `0x00060004` | `payment_out` (P2) | 20 | 2,585,680 | 129,284 | 1.00 |
| `0x00060006` | `payment_in` | 20 | 2,585,680 | 129,284 | 1.00 |
| `0x00060002` | `invoice` (P1) | 10 | 1,292,840 | 129,284 | 0.50 |
| `0x0005000c` | `revocation_in` (S3, with its penalties) | 40 | 751,300 | 18,782 | 2.00 |
| `0x0005000a` | `own_commitment` (S2) | 40 | 729,760 | 18,244 | 2.00 |
| `0x00050008` | `signed_other` (S1) | 20 | 364,880 | 18,244 | 1.00 |
| others | `commit0`, `channel_open`, test and API records | 4 | 19,123 | | |

**Host** (33,086,124 bytes for 20 routed payments; 228 batches):

| Type | Record | Count | Bytes | A routed payment |
|---|---|---|---|---|
| `0x00060010` | `payment_state` | 164 | 21,202,576 | 8.2 |
| `0x00060008`, `0x0006000a`, `0x0006000c` | `forward` (P3), `forward_preimage` (P4), `forward_resolved` (P7) | 60 | 7,757,040 | 3.0 |
| `0x0005000c`, `0x0005000a`, `0x00050008`, `0x0005000e` | S3, S2, S1, S4 (two channels) | 222 | 4,051,968 | 11.1 |
| others | `commit0`, `local_secret`, `channel_open` | 6 | 74,540 | |

**What this shows.**
- **Every channel and payment record is a whole snapshot** [C].
  - `save_batch` (`core/node/chanpart.c`) writes the channel id, the record flags and `gz_che_persist_t` (18,200 bytes; the record is 18,244 with its TLV). For S3 it adds the revoked state's number, penalties and high mark; for S4 the released payment's id.
  - `pay_save_record` writes the flags and `gz_pay_persist_t` (129,272 bytes; a 129,284-byte record).
  - The record's type only says which P- or S-record the call made. The bytes are the engine's entire state.
- **The payment snapshot is 129,272 bytes of mostly empty slots** [M, C]:
  - 16 invoices of 1,256 bytes, each with a 1,024-byte string;
  - 16 payments out of 1,848 bytes and 24 payments in of 1,432 bytes, each with a 1,366-byte onion;
  - 24 forwards of 128 bytes;
  - the host's 8 quotes, 8 external payments and 8 hold invoices (41,112 bytes together).
- **The host saves its payment snapshot with every batch** [C]. `pay_apply` skips an unchanged payment record only for a member, because the host's restore guard (H22, `safety-rule.md`) counts the engine's batches (`seq`).
- **What changes in a save is small** [M]: a few hundred bytes to 1.5 KB between two consecutive snapshots of the same stream.
- **What must be kept for a channel's life** [M, C] (Poon-Dryja: a revoked state never expires):
  - the penalties: 41 for 40 revocations, signed transactions of 290 bytes on average, stored as 512-byte `gz_ch_penalty_signed_t` structs;
  - the host's revoked secret for each state. It is held only as `their_last_secret` inside each S3's snapshot. `save_batch` never writes it as a field, although `spec/journal.md` 9.2 says S3 holds "the `(n, secret)` entry of the penalty record" (revjca H1).

## 3. Step 1, then the record changes

**Step 1 (W1) is `JOURNAL-STEP1.md`: sparse whole snapshots.** Its section 2 compares four first steps on the same records:

| First step | Member payment | Routed payment |
|---|---|---|
| Drop the host-only arrays | 358 KB | 1,654 KB |
| Save only used slots, with no host-only arrays | 125 KB | 141 KB |
| **Sparse whole snapshots** | **53 KB** | **45 KB** |
| XOR deltas | 5.8 KB | 7.1 KB |

It chooses sparse whole snapshots: the smallest safe step that reaches thousands of payments. Records stay independent, as today, and the encoder needs no struct knowledge. It is a stop-gap: `JOURNAL-STEP1.md` 8 lists what of it is later thrown away (the sparse writer, and later the decoder and the layout tags; W2-0 and `GZ_ERR_VERSION` stay).

**W1c, deltas: dropped** (PR #308, D-storeprior-3; D-jcompact-1). XOR deltas would cost 9 and 6 times less again (5.8 KB and 7.1 KB [M]), but chain every record to the one before. W1h and W2p remove the big snapshot writes at their source instead, with independent records, and W2 bounds the journal. Channel fields 18 and 20 and payment fields 8 and 10 stay unused.

### 3.1 W1h: the host's H22 counter as its own record [P]

- **Why.** `pay_apply` (`core/node/chanpart.c`, the "1. the saves" block) skips an unchanged payment snapshot only on a member. The host writes the whole payment snapshot with **every** batch, because its restore guard (H22, `safety-rule.md`) counts the engine's batches in `gz_pay_persist_t.seq`. About 11 payment snapshots a routed payment, against about 4 on a member [M].
- **The record.** `pay_seq` (`0x00060020` [P], to be checked again by its PR): field 2, `seq` (u64). Anchored as the payment record it replaces, in the same batch.
- **Writing.** The host makes the member's comparison too (the snapshot with `seq` masked). When only `seq` changed, it writes `pay_seq` instead of the snapshot.
- **Reading.** `load_pay` takes the newest payment snapshot, then the `seq` of the newest `pay_seq` after it, if any. A `pay_seq` whose `seq` is below the snapshot's is `GZ_ERR_CORRUPT` (it can only go up).
- **Compaction (W2)** keeps only the newest `pay_seq` after the kept snapshot.
- **Gain** [I]: the host's payment snapshots fall from about 11 to about 4 a routed payment; T1h.1 measures it and sets the ratchet. Alone, without step 1, it would lift the host from 649 to only about 1,800 routed payments (#308), which is why step 1 comes first.

### 3.2 W2p: typed per-payment records [P]

- `journal.md` 9.3 already describes per-payment records (P1 to P12). The build saves the whole engine instead (an unmarked stand-in since 2026-12-09, #308 "Why nobody saw it").
- W2p writes each payment's own slot as its own record, keyed by payment, with the engine's small head (counters, `seq`) in its own record. A start rebuilds the engine from the newest record of each payment. Ended payments drop out at W2's compaction (proof of payment: D-jcompact-14).
- It comes after W2, so the compactor exists to carry and drop per-payment records, and it replaces step 1's payment field 6. Its own design note, with a SAFE review before code.

### 3.3 WV: a versioned snapshot encoding [P]

- Raw C structs are not portable between compilers and platforms (D-jcompact-10). Step 1's layout tag makes a mismatch refuse safely (`version_mismatch`), but does not make the bytes portable.
- WV encodes the channel state (and W2p's records) as versioned TLV, field by field. A start reads every version it knows; an unknown one stops with `version_mismatch`, as in step 1.
- **Gate:** no phone build and no restore on another device (an export or the host's tower copy read by another build) before WV. Until then, step 1's offset asserts make any differing platform fail to build.
- W2's compaction is where a journal migrates: it reads the old form and writes WV.

### 3.4 WB: a CI budget for bytes and syncs per payment [P]

- `program_resource_pay` (PR #300) reports, per member payment and per routed payment: journal bytes, records by type, and syncs (`fsync` and folder syncs).
- Each is a ratchet (rev300a D-rev300a-1; #308 P-1): the measured value times about 1.2, raised only in a PR that says why. Bytes after step 1: 64 KB and 56 KB (T1.5). Syncs today: 31 and 49 (LW-2); the target, measured on a phone first, is #308's comparison of about 8.
- A maximum size per record type (#308 P-2), checked in the same test; W2's checkpoint is exempt.

## 4. W2: compaction (checkpoint plus tail)

### 4.1 What a start reads, and what the rules need besides

**A start rebuilds every channel and the payment engine from the newest snapshot only** [C]:
- `load_batch` copies the snapshot over `chp_chan_t.snap` at every record, and `load_pay` copies it over `psnap`. Nothing reads an older snapshot.
- What accumulates is S3's penalties (field 10, added to the penalty table) and the highest revoked number (field 12).

**But the start is not the only reader the rules name** (revjca H1).
- **CH-19's record** (`exit.md` 10.1) holds one `(n, secret)` entry per revocation for the channel's life. A restore judges it complete only with an entry for every number up to `revoked_high` (6.7 item 3; `watchtower.md`). The secrets also let the member sign penalties again (P1, SL2-B6c) and rebuild a `to_local` penalty from the record (`channel.md` 10.2).
- Today that entry exists only inside superseded snapshots. So a compaction must keep it explicitly, and W2-0 makes it a field first.

### 4.2 W2-0: the secret as its own field [P]

- **S3 adds field 22:** the **counterparty's** per-commitment secret for the revoked number n (32 bytes; n is field 8), the one its revocation carried (revjca re-check L7). S3 records the revocation a side *receives*, so:
  - on a member, field 22 is the host's secret for the host's commitment n;
  - on the host, field 22 is that member's secret for the member's commitment n.
  - Both sides write it: each needs the other's secrets to punish the other's old commitments (CH-19 on each side). The channel engine already returns it (`gz_che_out_t.s3_secret`, copied from the received revocation, `chan_engine.c:1066`).
- **Field order** (revjca re-check L6): `gz_rec_find` refuses fields that do not strictly ascend (`core/gazpacho/envelope.c:152`), so field 22 is written last, after fields 8 to 14 and step 1's field 16.
- **Field 22 is even:** a binary that predates it refuses such a record (fail closed; the downgrade is unsupported).
- **It is checked at load** against the snapshot's `their_last_secret` of the same record. A mismatch is `GZ_ERR_CORRUPT`.
- **In step 1's PR, as its third commit** (`JOURNAL-STEP1.md` 6; the re-check allows it). It needs nothing from step 1 and nothing from W2.
- **Test T2.0:** every S3 record of a payment run, on the member and on the host, carries field 22, equal to the secret the counterparty's revocation carried.

### 4.3 What a compaction keeps [P]

**How it runs.** The compactor is a pure core function over the record stream (in `core/node`, which knows the record types). It makes two passes over the journal's reader:
1. the first notes the newest snapshot record of each stream;
2. the second writes the checkpoint, **in source order**.

Each kept or replacement record stands where its source record stood (revjca L1). Two consequences:
- a `locked_claim` always follows the `revocation_kept` whose penalty it names, so `load_lwc` finds the penalty in the table;
- the newest S3 of a channel is kept whole and is **never also** written as a `revocation_kept`, so no penalty is added twice (`gz_chw_add` refuses a second add).

| Record | In the checkpoint |
|---|---|
| The newest channel record of each channel (any of `commit0`, S1 to S4, `local_secret`, `channel_status`) | Kept, its snapshot written sparse (step 1's field 16), all other fields as they were |
| Every earlier S3 (`revocation_in`) of the channel | Replaced, at its position, by **`revocation_kept`** (`0x0005001e` [P]). Fields: 2 `channel_id`; 4 the revoked number n; 6 the high mark; 8 CH-19's secret for n (32 bytes: field 22 of the S3, or, for an S3 written before W2-0, its snapshot's `their_last_secret`, which must equal any field 22 present; a mismatch, or a secret missing from both, refuses the compaction and the journal is kept as it is); 10 the penalties, compact (each signed transaction at its own length with its fixed fields, about 360 bytes) |
| Every other earlier channel record (S1, S2, S4, `local_secret`, `channel_status`) | Dropped |
| `channel_open` (`0x00050002`), `penalty_record` (`0x00050004`), `commit0` (`0x00050006`), `refused` (`0x00050012`), `chan_spend` (`0x00050016`), `locked_claim` (`0x00050018`), `channel_index` (`0x0005001c`) | Kept byte for byte (the first `commit0` too) |
| The newest payment record | Kept, its snapshot sparse, as type `payment_state` with flags 0, so it is not a P-record whose order rules would ask for a dropped partner |
| Every earlier payment record | Dropped. This meets `journal.md` 9.2's compaction rule as #304 words it: an invoice still in the table is in the newest snapshot, and one whose slot was taken under `payment.md` PM-3a may be dropped at compaction |
| Every other record (Node, Lobby, Round, Funding, Exit, Watch, Local API, the test areas) | **Kept byte for byte, in order** |
| First, a new record **`journal_lineage`** (`0x00040018` [P]; it was `0x00040012`, which `restore_dated` took, 2026-12-31) | **Every** journal this one descends from, newest first (revjca M3). Each entry gives the `file_id`, its newest sync mark (incarnation, offset) and the mark file's newest entry as read: 40 bytes a generation. Also the start counter, and this journal's retained size (for the next threshold) |

A record type the compactor does not know is kept byte for byte. An unknown even type already stops the start before any compaction.

**`exit.md` 10.1, row by row** (revjca H1):

| Row | What the journal must keep | In the checkpoint |
|---|---|---|
| CH-1, CH-2 | The own commitment completed and its pre-signed anchor child | The newest snapshot (`own_state`, `own_sig`, `own_htlc_sig`) |
| CH-5, CH-17 | The penalty ladders of every revoked host state | `revocation_kept` field 10, and the newest S3's field 10 |
| CH-6, CH-24 | Second-stage claims; the fixed HTLC txids of signed host commitments | The newest snapshot (`other_htlc_txid`, `prev_htlc_txid`); every revoked state's second-stage penalties, each naming its HTLC txid, in `revocation_kept` |
| CH-7, CH-13 | Commitment 0 fully signed before funding | `commit0`, kept byte for byte |
| CH-10 | The anchored families: secrets and commitments | The checkpoint is covered by F2's mark-file entry (4.5), so every kept record is anchored |
| CH-12 | No secret released while an older host commitment is unrevoked | Behaviour; its state is in the newest snapshot |
| CH-16, CH-18 | The receive index of `to_remote`; the revocation basepoint's (epoch, index) | `channel_open`, `channel_index` and `penalty_record`, kept byte for byte |
| **CH-19** | **One `(n, secret)` entry per revocation, appended, complete from 0 to the highest; the record's header** | **`revocation_kept` field 8 for every earlier n, the newest S3's field 22 (or its snapshot) for the newest, `penalty_record` byte for byte. T2.1b checks the record entry by entry** |
| CH-20 | The independent copy: every entry since the copy's last acknowledgement | The entries are all kept (CH-19's row). The backup counter and unacknowledged blob ciphertexts that `watchtower.md` 2.4 puts in S3 are not built yet. When they are, the newest counter and every unacknowledged blob are kept until acknowledged |
| CH-22 | Payouts at the channel's size | `payouts_held`, kept byte for byte |
| CH-23 | The revocation check against the committed point | Done at receipt. Nothing to keep beyond CH-19 |
| CH-25 | HTLC transactions' anchors | Built from the newest snapshot |

**The rest of `journal.md` 13 point 2** (rounds, `exposure`, `round_signed`, lobbies, funding, exits, `tree_profile`, `funding_guard`, the guard, keys, payout indexes, activity, request ids) is kept byte for byte, all of it.

**What is lost** (revjca L4; D-jcompact-14):
- **The preimages of payments already settled.** They lived in superseded S4 records and payment snapshots, and are not needed for funds: a payment still in any commitment has its preimage in the newest snapshot.
- **This is proof of payment.** The wallet shows none today once a payment's slot is reused (16 slots), but the journal still holds it. After a compaction it does not.

**Order rules.** The checkpoint must pass every order rule of `journal.md` 3.4, 9.1 and 9.2 under the unchanged reader. Where a rule names a partner the compaction drops, it is restated:
- `revocation_kept` needs a `channel_open` of its channel in an earlier batch.
- Its numbers, together with the kept S3's, strictly increase.
- It does not need the dropped `signed_other` that covered it. The spec's "`revocation_in` for n needs a `signed_other` covering n + 1" is not enforced by today's reader [C], and stays for `revocation_in` only.

The program's other readers of S3 learn `revocation_kept`: the penalty file's reconciliation (`gzp_lwatch_entry_of`, `pf_from_journal`) and the dump tool.

### 4.4 Positions of earlier journals: the lineage [P]

The penalty file's entries and the bundle's B1 name journal positions: a `file_id` and a sync-mark offset. These files are not rewritten at a compaction (D-jcompact-3). Instead, storage 6.3 step 3 reads the lineage:

> **A position (`file_id` X, offset o) is reached by the journal** if either:
> - X is the journal's own `file_id` and o is a valid sync mark in it (as today); or
> - X names a generation in the journal's `journal_lineage` and o is at most that generation's newest sync mark.
>
> A position past its generation's recorded end, or naming a `file_id` that neither the journal nor its lineage names, is **newer**. It is kept as `.newer`, and the start goes on as at 6.3 step 4.

**Every generation is kept** (revjca M3), at 40 bytes each: 1,000 compactions take 40 KB. So no position can fall out of a window.

These files name F2 from their next write on. A rekey (storage 4.8) rewrites every position, as it does today, and starts the lineage again.

### 4.5 The file switch [P]

Compaction writes a **new journal file** with a new `file_id`, as an import, a restore and a rekey already do (storage 4.8, 11), then switches to it. It holds `journal.lock` throughout.

It runs **inside the start**, after F1's scan, the start rule (storage 6.3, steps 0 to 3) and the torn-tail cut, and after the guard file is settled. It runs **before F1's own incarnation entry** is written (4.7).

0. **Preconditions.** All of these must hold, otherwise there is no compaction this start:
   - the wallet is unlocked;
   - the start rule passed on F1;
   - the start is not a restore: no restore marker newest in the mark file, no unanswered `restore.gzr`;
   - no `.newer` file is waiting to be looked at;
   - there is room (4.7).
1. **Raise the start counter** to C, one above the larger of F1's highest incarnation and the counter (as for any start).
2. **Write `journal.gzj.new`**, created exclusively, owner-only, and **locked** (as `journal.gzj` is; revjca L2):
   - a header with a new random `file_id` F2: the same `vault_id`, and the storage key's recovery copy sealed again;
   - the incarnation entry C;
   - the checkpoint, as batches of incarnation C with sequences 1 to k, each at most 8 MiB, `journal_lineage` first;
   - a sync mark; sync; a second sync mark; sync.
3. **Write `mark.gzm.new`** for F2: its set-up entry (0, 0), then one entry naming (C, the offset of F2's last sync mark). Sync it.
4. **Sync the folder** (revjca H2). Both `.new` names are now durable before any rename, as storage 7.3 does for every atomic replace.
5. **Rename `journal.gzj.new` over `journal.gzj`**; sync the folder. **This is the commit point.** The lock taken in step 2 now holds `journal.gzj` itself.
6. **Rename `mark.gzm.new` over `mark.gzm`**; sync the folder.
7. **Open F2 as at any start**: its scan, the start rule, a new incarnation C + 1, the incarnation entry. The runner starts on C + 1, and the node starts from F2.

**Not rewritten:**
- the guard file (sealed under a key from the seed). Its counter equals the newest `guard` record's, which F2 holds;
- the start counter, which is already above C;
- the penalty file and the bundle (4.4);
- the store record's counters (penalty count, bundle counter).

### 4.6 Crash at every step, and the completion rule

| Crash after | On disk | The next start |
|---|---|---|
| 1 | F1, mark F1; counter at C | Ordinary start of F1. Its incarnation is above C, so C is never reused |
| 2 or 3, any byte | F1, mark F1; partial `.new` files, or none | `.new` files are deleted (they are never opened as a journal). Ordinary start of F1; compaction is tried again |
| 4 | F1, mark F1, both `.new` files durable | As above |
| 5, before its folder sync reached the disk | `journal.gzj` is F1 or F2; mark F1; `mark.gzm.new` durable (step 4) | F1: as above. F2: the completion rule |
| 5 (folder synced), before 6 | F2, mark F1, `mark.gzm.new` | The completion rule |
| 6, before its folder sync | F2; `mark.gzm` is F1 or F2 | The completion rule, or an ordinary start |
| 6 | F2, mark F2 | Ordinary start of F2 |

**The completion rule** (D-jcompact-4). Today a mark file naming another `file_id` is "behind" (storage 6.3 step 2), which would send a sound start after a crash in this window to "start as a restore", with new keys. The rule finishes the switch instead, when **all** of these hold:
1. the mark file names F1;
2. the journal is F2, whose first batch is a `journal_lineage` naming F1;
3. the mark file's newest valid entry equals the entry that lineage recorded as read;
4. F2 holds nothing after its checkpoint's sync marks;
5. `mark.gzm.new` opens for F2 with exactly its two entries;
6. the **rest of storage 6.3** (the guard file, the bundle and penalty positions through the lineage, the store record's counters) passes against F2 (revjca L3).

Only then does the start rename `mark.gzm.new` over `mark.gzm`, sync the folder and go on. Any other combination is "behind", as today (fail closed), and nothing has been changed on disk.

With step 4's folder sync, no crash can leave F2 under `journal.gzj` without a durable `mark.gzm.new`.

**What the rule cannot be fooled into.**
- Every input to it is sealed: F2 and its lineage under KJ, both mark files under KH.
- The program writes nothing to F2 before step 6 completes, so a real crash always meets condition 4.
- An attacker who can write the folder could put back an old `mark.gzm` (F1) and an old `mark.gzm.new` with F2 cut back to its checkpoint, and pass the rule, losing what F2 recorded since. But the same attacker can already do that today with an old copy of the F2 mark file alone, which storage 6.4 says is not detected locally.
- So the rule adds no new rollback. The further anchors of storage 6.4 (open point 7) cover both cases.

### 4.7 Room, and a full disk [P] (revjca M2)

- **Where it runs.** Compaction runs before F1's incarnation entry is written. Today a start refuses when F1 has no room for that entry (`GZ_JOURNAL_ERR_FULL`); the compaction check comes before that refusal. So a journal at its 1 GiB hard limit, on a disk with room, compacts and starts on F2: this is the main way out of "storage full".
- **A free-space check first.** The first pass knows the checkpoint's size S. Compaction goes ahead only if the free space is at least 2 × S + 16 MiB (`statvfs`; `GetDiskFreeSpaceEx` on Windows). The margin covers F2, the mark file and the sync marks.
- **A reserve file.** Set-up creates `reserve.gzr`: 64 MiB of zeros, owner-only, outside the backup set. A start recreates it when it is missing and there is room.
  - When the free-space check fails and the checkpoint fits in the reserve, the start deletes `reserve.gzr`, syncs the folder, and compacts.
  - After a successful switch it recreates the reserve if F1's freed space allows.
  - The reserve never holds data. Deleting it loses nothing.
- **A write or sync error while compacting** (ENOSPC or EIO at steps 1 to 4) **abandons the compaction**: the `.new` files are deleted and the start goes on with F1. It is not a storage failure, because nothing confirmed rests on the `.new` files and F1 is untouched.
  - The start then needs room for F1's incarnation entry. If there is none, it fails with "storage full" as today, telling the person how much room compaction needs.
  - An error at step 5 or later follows storage 7.3: the rename is the commit point, and a failure after it is a storage failure. The next start meets the completion rule or F2.
- **The soft limit** (new lobbies refused) stays, as the warning before the hard one.

### 4.8 Old backups and copies

- **An old backup cannot bring back a dropped state.** Restoring any backup, from before or after a compaction, is a restore (`journal.md` 8.2):
  - a new epoch, so no key from after the backup is derived again;
  - the guard file, outside the backup set, is merged as the larger, including each channel's `revoked_high`, so the node knows every revocation the backup lacks and fails closed below it (`exit.md` 6.7 item 3);
  - a restored wallet broadcasts no commitment of a pre-restore channel (CN-9).

  Compaction drops only snapshots that a later snapshot supersedes in the same file, and keeps every CH-19 entry. A backup made from F2 therefore holds the same channel records, entry for entry, as a backup of F1 made at the same moment (T2.1b, T2.6).
- **Exports and the host's copy** (storage 11). An export of F2 holds its entries and the lineage. An import makes a new journal and mark file as it does today. An export of F1 made earlier stays a valid restore source.
- **The second copies.** The tower's blobs and the member's folder copy (row 151: `payouts_held` and the penalty ladders) are written from the batches that make them, which W2 does not change. `payouts_held` is kept byte for byte. The host's own tower copy for H22 (`watchtower.md` 7.3) compares the engine's `seq` and the channels' `own_n`, which the newest snapshots hold.
- **The encryption.** F2's entries are sealed under the same KJ, bound to F2's `file_id` and their new offsets. The header's recovery copy lets the 24 words open F2 as they open F1 (storage 5.3, 9.3).

### 4.9 When it runs and how long it blocks [P]

**When.** At a start, if **either** of these holds:
- the journal is at least 32 MiB **and** at least four times the retained size the lineage records;
- the journal is past the soft limit.

Never under the preconditions of 4.5 step 0. A program option forces or forbids it, for tests and for a person who wants a smaller backup now.

**How long it blocks.** Two walks of the journal and one write of the checkpoint:
- After step 1, a journal of 32 to 500 MB is read and decrypted twice, at about 1 GB/s [I], so well under a second up to about 1 s.
- The checkpoint (1 to 50 MB, section 9) is written with four syncs and three folder syncs: about a second on a phone's flash [I].
- On a journal written before step 1 (up to 1 GiB), the two walks take a few seconds [I].

**While running** (W6). When the journal passes the threshold, the program waits for a quiet point: no unconfirmed batch, no channel waiting for a revocation, no signing round past its start. It then restarts the node in process, compacting on the way, and peers see a reconnection. An online switch with batches in flight is never done (D-jcompact-7).

## 5. W3: start-up memory

**Today** [C]: a start holds the whole journal (up to 1 GiB) while scanning it, then walks it five times from disk. Step 1 and W2 make the journal small, which bounds both.

**W3** makes the bound independent of the file:
- The device read of `journal.md` 5 step 2 is done in windows: two maximum entries, 16 MiB, aligned for `O_DIRECT`.
- The scan carries its state across windows.
- The torn-tail search reads the tail the same way.

Peak memory is about 24 MiB [I]: two windows and the reader's batch buffer.

The five walks are merged where the code allows (the penalty file's two walks need the keys' walk first). That saves time, not memory, and matters little after W2.

## 6. The penalties and secrets a compaction keeps

The CH-19 entries and the penalties are the one part of a channel's records that grows with every payment and can never be dropped while the channel output is unspent.

W2 keeps them as `revocation_kept`, **with the compact encoding** (revjca L4):
- each signed transaction at its own length (290 bytes on average [M]) plus its fixed fields;
- the 32-byte secret.

That is about 400 bytes a revocation, instead of 512 for the penalty struct alone.

| Option for what a compaction keeps | A revocation | 1,000 member payments | Notes |
|---|---|---|---|
| **Secret plus signed penalties, compact** | about 400 B | 0.8 MB | What the node broadcasts is kept as it was signed, and CH-19's record is complete; a backup carries both |
| Secret plus each revoked state's details (amounts, HTLC outputs); penalties signed again when needed | about 100 B | 0.2 MB | The member must be unlocked to sign again; a restore rebuilds the penalty file from it |
| Shachain | — | — | **Does not apply:** CH-19 has the host draw its per-commitment secrets at random, as upstream does, so they cannot be compressed (corrected in this round) |
| The penalty file as the only copy | 0 | 0 | The penalty file is outside the backup set: a restore would lose the penalties. Refused |

**[P] Secret plus signed penalties** (D-jcompact-6): fail closed, simplest, linear but small.

**Revisit** when the host's own penalties against members (`channel.md` 10.4, not built) land. They come to four revocations a routed payment: about 51 MB at 64 members and 1,000 payments each, and 510 MB at 10,000. Then the second option. Members' secrets toward the host may be derivable, which would shrink the host's part; that is for 10.4 to settle.

## 7. W4: the penalty file without the 2,048 cap

**Today** [C]:
- The core holds each channel's penalties in a fixed table, `gz_chw_file_t` (`core/channel/include/gazpacho/channel_watch.h`): 4,096 revoked states, 5,120 penalties and 1 MiB of signed bytes.
- That is about 1.82 MB per channel slot whatever its use, including on the host, which keeps no penalties in it yet.
- The program's `watch.gzp` holds the same penalties on disk for the locked watcher.
- A full table refuses the next revocation, and the channel stops (`chan-watch-full`), fail closed.

**The designer's position** [V]: "Poon-Dryja can theoretically have an infinite number of state changes (practical deployments, as in the BOLT specification of the Lightning Network, have a limit on number of state changes, but the limit is in the billions, thus practically unlimited)" (Delving 1143/1 and 1242/1). The cap departs from it (D-bigtest-4); W4 removes it.

**[P] W4** (D-jcompact-8):
- **An index in the core.** For each revoked state the core keeps its number, its commitment txid, and where its penalties are: 48 bytes.
- **A penalty source port** supplies the penalties' bytes when a watched output is spent by a revoked state (rare). The program's source reads them from `watch.gzp` (the index keeps an offset per entry); the simulators' source holds them in memory.
- **The core stays allocation-free.** The index lives in memory the program allocates. The port answers two questions: which revoked state this txid is, and what state n's penalties are.
- **The locked watcher** builds the same index from `watch.gzp` at its start.
- **Memory** is about 96 KB per 1,000 payments per channel, and the fixed 1.82 MB tables go.
- **A cap remains,** set by disk and stated (for example 1,000,000 revoked states a channel, which is 500,000 payments), with the same fail-closed stop.

**Alternatives refused:**
- raising the constants: memory grows with the cap on every channel slot, the host's included;
- signing again at a breach: it needs the member unlocked, so the locked watcher could not answer.

## 8. W5: the tower's store on disk

**Today** [C]:
- The tower keeps an append-only log (`tower.log`, `program/tower/twstore.c`), replays it into memory at every start, and compacts it then: live records are written to `tower.log.compact`, synced, and renamed.
- Every blob's bytes stay in the heap (`add_blob`): 11,432 bytes of heap per 11,280-byte state blob [M in #300].
- So memory equals the store: 1.6 GB for a 64-member factory at 1,000 payments each. The default budget (8 GiB) would need 8 GiB of memory.

**[P] W5** (D-jcompact-9):
- **What stays in memory:** per blob, its metadata and the blob's offset and length in the log, about 130 bytes with the locator map [I].
- **Reading the bytes:** through a read callback, when a blob is matched (a trial decryption at a spend, rare) or served back (a payout backup, a member's readback).
- **Compaction at a start keeps working** as it does: it writes the live records to the new log, and the replay rebuilds the index from the new offsets.
- **Memory** is about 0.5 MB per member at 1,000 payments [I]; 33 MB for 64 members.
- **The storage budget** becomes a disk budget only.

## 9. Sizes per 1,000 payments, before and after

Each member makes 1,000 payments (sent or received, member to member through the host), so the host routes 500 n.
- Today's figures are measured per payment and projected. **"Stops"** means the program reaches its journal's hard limit before the 1,000th payment.
- After W2, the journal moves between the retained size and that plus the compaction threshold (32 MiB, or four times the retained size).

**Member** (one channel; the same at any factory size):

| What | Today | After step 1 | After W2 (retained) | After W4, W5 |
|---|---|---|---|---|
| Journal | 636 MB [M]; **stops** at about 1,690 payments | 54 MB [M] | about 1.4 MB [I]: factory records 0.5 MB, newest snapshots 0.02 MB, penalties and secrets 0.8 MB, the lineage and the rest about 0.1 MB | as W2 |
| Penalty file on disk | about 1.2 MB [I]; **stops** at 2,048 payments | same | same | same, no cap |
| Penalty table in memory | 1.82 MB fixed [C] | same | same | about 0.1 MB [I] |
| Start memory | journal + 8 MiB: up to 1.03 GiB [C] | about 62 MB | about 10 MB | about 24 MiB at any size (W3) |

**Host** (journal), and **tower** (one factory's blobs at 24,608 bytes a member payment [M in #300]):

| n members | Host routes | Host journal today | After step 1 | After W1c (deltas; dropped, for comparison) | After W2 (retained) | After W2, with the host's own penalties (10.4, not built) | Tower memory today | Tower memory after W5 | Tower on disk |
|---|---|---|---|---|---|---|---|---|---|
| 4 | 2,000 | 3.3 GB: **stops** after 649 routed | 91 MB | 14 MB | about 0.3 MB | about 3.5 MB | 100 MB | 2 MB | 98 MB |
| 23 | 11,500 | 19 GB: **stops** | 522 MB | 82 MB | about 0.8 MB | about 19 MB | 573 MB | 12 MB | 566 MB |
| 64 | 32,000 | 53 GB: **stops** | 1.45 GB: **stops** after about 23,600 routed | 228 MB | about 1.8 MB | about 53 MB | 1.6 GB | 33 MB | 1.57 GB |

Notes:
- **Host per-routed figures** are measured with two channels in a four-slot host. The sparse snapshot of the payment engine does not grow with n while its slot tables are fixed (`GZ_PAY_MAX_CH` 4). When 64-member factories widen them, the sparse size grows only with the slots in use [I].
- **The host's retained per-factory records** (nonces, proposals) are [I], from SIGNING-64 3 at 64 and scaled down.
- **The host's own penalties** are four revocations of about 400 bytes a routed payment [I].
- **The tower's disk figure** is its store. Its log is compacted at each start, today and after W5.

## 10. Tests to write first

Every test is written failing first; the fix flips it. Sizes and counts are asserted exactly where the run is deterministic, and as ratchets where they are measured (rev300a D-rev300a-1: the measured value plus a margin, raised only in a PR that says why).

**Step 1:** T1.1 to T1.6 are in `JOURNAL-STEP1.md` 5.

**W1c (deltas):** dropped with W1c (PR #308); T1c.1 to T1c.3 are withdrawn.

**W1h (the H22 counter record)**
- T1h.1 On a host routing 20 payments, the payment snapshots written a routed payment fall to the member's count (about 4 [I]); every other batch carries a `pay_seq` instead. Ratchet set from the run.
- T1h.2 After a restart at every batch boundary, the host's `seq` equals the one before the cut, and H22's guard check (`pay_engine.c`, `g->seq > p->p.seq`) reports nothing behind.
- T1h.3 Rule off: `load_pay` ignoring `pay_seq` must fail T1h.2 (the guard then reports the records behind); a `pay_seq` below the snapshot's `seq` must be refused.

**W2p, WV, WB:** their tests are written in their own notes. WB's first test is T1.5's ratchets extended to syncs per payment and a maximum size per record type.

**W2-0 and W2**
- T2.0 Every S3, on each side, carries field 22, equal to the secret the counterparty's revocation carried. Rule off: field 22 from the wrong number must fail.
- T2.1 Equivalence of the start. For every journal the program tests produce (resource, payment, reorg, breach and exit tests), the node state after a start from F1 equals the state after a start from its compaction:
  - every channel snapshot;
  - the payment snapshot;
  - the penalty table, entry by entry;
  - `revoked_high`;
  - every record outside the two snapshot families, identical and in order.
- **T2.1b Equivalence of CH-19's record** (revjca H1). For each channel, the `(n, secret)` entries read from F1 (each S3's field 22 or snapshot) equal those read from F2 (`revocation_kept` and the newest S3), and both are complete from the channel's first revocation to `revoked_high`. The same for a journal written before W2-0. A restore from an export of F2 judges every channel's record complete (no `restored_channel_at_risk`).
- T2.2 Breach after compaction (regtest):
  - 50 payments, a compaction, a restart; then the host broadcasts its **oldest** revoked state;
  - the member's penalty from `revocation_kept` confirms, and the member ends with the channel's capacity less the penalty's fee, to the sat;
  - the same with the member locked (the locked watcher's penalty file);
  - the same after a restore from F2's export, the penalty rebuilt from `revocation_kept`.
- T2.3 Crash at every step of 4.5 (each write, sync, rename and folder sync), under the memfs crash model's LOSE, KEEP and REORDER:
  - **REORDER includes dropping either `.new` name** whose folder sync did not complete (revjca H2);
  - the next start is F1 with its mark or F2 with its mark, never refused and never a restore;
  - every confirmed batch's effect is present (T2.1's state).
- T2.4 Rollback is still detected, each case giving "behind":
  - F2 cut back after an anchored batch, with the real mark file;
  - an old F1 put back after the switch;
  - a mark file of F1 whose newest entry differs from the lineage's;
  - F2 with batches after its checkpoint and a mark file of F1;
  - in the completion window, a guard file ahead of F2 (L3), with nothing renamed.
- T2.5 Positions:
  - a penalty file and a bundle naming F1 positions up to its final mark are accepted after the switch;
  - one naming a position past it is kept `.newer`, and the start goes to 6.3 step 4;
  - **after 40 compactions, a position naming the first generation is still judged correctly** (revjca M3).
- T2.6 Old backup:
  - an export before a compaction, more payments, then its import;
  - the result is a restore (new epoch), the guard file is ahead (stale is told), and no commitment at or below the guard's `revoked_high` is signed or broadcast.
- T2.7 No compaction on a restore start, while locked, with `.newer` waiting, or when the start rule refuses.
- T2.8 The keep tables (4.3): a synthetic journal with every family `journal.md` 13 point 2 lists, and every channel record type, is compacted; each is kept or replaced as the tables say.
- **T2.10 Room** (revjca M2):
  - ENOSPC injected at each write and sync of steps 1 to 4: the `.new` files are gone and the start goes on with F1, nothing refused where F1 has room;
  - a journal at its hard limit, on a disk with room, compacts and starts;
  - a full disk with the reserve file compacts after releasing it, and the reserve comes back after the switch;
  - a full disk without room is "storage full" with the room needed told.
- T2.9 Rule off. Each of these must fail the test named:
  - dropping the oldest `revocation_kept` (T2.2);
  - dropping field 8 of `revocation_kept` (T2.1b);
  - omitting the lineage (T2.5);
  - skipping step 4's folder sync (T2.3);
  - running the completion rule before the rest of 6.3 (T2.4);
  - treating an ENOSPC at step 2 as a storage failure (T2.10).

**W3, W4, W5**
- T3.1 Start peak memory with a 512 MiB journal (nightly): at most 64 MiB. Today it fails at about 520 MiB.
- T4.1 A channel carries 10,000 payments (nightly, LP-1). Today it fails at 2,048.
- T4.2 Breach of revoked state 1 after 10,000 payments: the penalty is read from disk, and the amounts are exact to the sat.
- T4.3 The locked watcher answers revoked state 9,999.
- T5.1 Tower memory with 64 sessions × 1,000 payments of blobs: at most 256 MiB. Today it fails at about 1.5 GiB (LM-3).
- T5.2 A matched blob is read from disk byte for byte.
- T5.3 A crash during the tower's compaction leaves the old or the new log, each complete.

## 11. Build plan, in small PRs

| # | PR | Depends on | Lane | Gates beyond the build | What it changes |
|---|---|---|---|---|---|
| 1 | **Step 1** (`JOURNAL-STEP1.md` 6), three commits: the sparse codec with its length and layout tag; the records; W2-0 (S3 field 22). T1.1 to T1.6, T2.0 | — (T1.5's long run needed LP-2, built by #304) | SAFE | sanitizers, valgrind of T1.1 and T1.2, mutants of the codec, `save_batch`, `load_batch`, `pay_save_record`, `load_pay` and the field-22 check | **The first step**: a signet run of thousands of payments; CH-19's secret as a field |
| 2 | (merged into PR 1: W2-0) | — | — | — | — |
| 3 | W2a: the compactor as a pure core function; `revocation_kept` and `journal_lineage` (numbers re-checked); T2.1, T2.1b, T2.8 | 1 | SAFE | as above | `core/node`, `gz_journal_type_known` |
| 4 | W2b: the switch at a start, room, the completion rule, and the lineage in the start rule and in the penalty file's reconciliation; T2.2 to T2.7, T2.9, T2.10 | 3 | SAFE | as above, plus the regtest breach | `ports/storage`, `program`; `journal.md` 5, 7, 8.3, 13; storage 6.3, 7, 10.2 |
| 5 | W3: streaming start; T3.1 | — | SAFE | as above | `ports/storage/journal.c` |
| 6 | W4: penalty index and source port; T4.1 to T4.3 | 4 | SAFE | as above, plus the nightly long run | `core/channel`, `program/pfile.c`, `program/lwatch.c` |
| 7 | W5: tower blobs on disk; T5.1 to T5.3 | — | SAFE | as above | `core/tower/engine.c`, `program/tower/twstore.c` |
| 8 | ~~W1c~~: dropped (PR #308) | — | — | — | — |
| 11 | W1h: the `pay_seq` record; T1h.1 to T1h.3 | 1 | SAFE | as above | `core/node/chanpart.c`, `gz_journal_type_known`; `journal.md` 9.3 |
| 12 | WB: bytes and syncs per payment as ratchets; record size caps | 1 (bytes), #300 | FAST (a test) | build, the test | `tests/program/resource_pay.py` |
| 13 | W2p: typed per-payment records (own note and review first) | 4 | SAFE | as above | `core/payment`, `core/node/chanpart.c`; `journal.md` 9.3 |
| 14 | WV: versioned snapshot encoding (own note and review first); a gate before phones and restores on another device | 4 | SAFE | as above | `core/node`; `journal.md` 9; D-jcompact-10 closed |
| 9 | W6: compaction while running | 4 | SAFE | as above | `program` |
| 10 | W7: per-factory retention (lobbies, finished rounds, `round_proposal` after its factory ends, activity under `local-api.md` 7.4); the guard's supersession | 4 | SAFE, with a spec review first | as above | `journal.md` 13 point 2 made code |

**Order** (PR #308): 1, then 11 (W1h) and 12 (WB), then 3 and 4 (W2), then 13 (W2p), then 14 (WV). Pieces 3 and 4 may be one PR with a commit each (the stack rule). Pieces 5 and 7 are independent of the rest and may run in parallel. The table keeps its earlier numbers so reviews can refer to them.

## 12. Decisions

Each decision is written as: position — options — choice and reasoning — revisit.

**`[OPTIONS] D-jcompact-1` How much smaller each save gets, and when.**
- Position: the spec (`journal.md` 9.2, 9.3) has each record hold its P- or S-content; the code saves the engines' whole state (as built, #285 L-2).
- Options:
  - drop the host-only arrays: 358 KB, host unchanged;
  - save only used slots: 125 KB and 141 KB;
  - sparse whole snapshots: 53 KB and 45 KB;
  - XOR deltas: 5.8 KB and 7.1 KB;
  - field-level change records.
- Choice: sparse whole snapshots as step 1 (`JOURNAL-STEP1.md`, D-jstep1-1), a stop-gap; then the H22 counter record (W1h), compaction (W2) and typed per-payment records (W2p), as PR #308 recommends. Deltas (W1c) are dropped: they chain records, and W1h and W2p remove the big writes at their source.
- Revisit: when the portable encoding of open point 3 is built (field-level records then).

**`[OPTIONS] D-jcompact-2` The form of compaction.**
- Position: `journal.md` open point 2 wants snapshots and compaction but leaves the form open.
- Options:
  - a new file with a new `file_id` and a switch, as import, restore and rekey already do;
  - a journal split into segment files;
  - holes punched into the file in place.
- Choice: the new file. It keeps the format, the AEAD binding and the scan unchanged, reuses a tested pattern, and works on every file system.
- Revisit: if a compaction's time at a start is ever measured above a few seconds.

**`[DEVIATION] D-jcompact-3` Positions of an earlier journal are accepted through a lineage record.**
- Position: storage 4.8 rewrites every file that names a journal position when the `file_id` changes.
- Options:
  - rewrite the penalty file and the bundle at each compaction (they are under KB, which may be unavailable, and it adds crash states);
  - a sealed lineage of every generation in the new journal.
- Choice: the lineage, with every generation kept (revjca M3). Two files switch instead of four, and the start rule keeps its meaning: a position is either behind or reached.
- Revisit: if a rekey and a compaction are merged into one switch.

**`[UNCLEAR] D-jcompact-4` A crash between the journal's rename and the mark file's.**
- Position: storage 6.3 step 2 says a mark file naming another `file_id` means behind.
- Options:
  - keep that, which would push a sound start to a restore with new keys;
  - a completion rule on sealed evidence.
- Choice: the completion rule, only when all of these hold:
  - the old mark file's newest entry equals the one the lineage recorded;
  - the new journal holds nothing after its checkpoint;
  - `mark.gzm.new` was made durable by a folder sync before the commit rename (revjca H2);
  - the rest of storage 6.3 passes against the new journal first (revjca L3).

  Its residual equals storage 6.4's older-mark-file case.
- Revisit: with storage 6.4's further anchors (open point 7).

**`[OPTIONS] D-jcompact-5` What the first compaction drops.**
- Position: `journal.md` 13 point 2 lists what must be kept, family by family.
- Options:
  - implement every family's retention at once;
  - drop only superseded channel and payment snapshots, and keep every other record (CH-19's entries included, as `revocation_kept`) byte for byte or entry for entry.
- Choice: the second. It removes the per-payment growth, and each kept item is checked row by row against `exit.md` 10.1 (4.3).
- Revisit: when the number of factories, not of payments, drives the size (W7).

**`[OPTIONS] D-jcompact-6` What a compaction keeps of each revocation.**
- Position: CH-19 keeps one `(n, secret)` entry per revocation and the ladders for the channel's life; the host's secrets are random, so shachain does not apply.
- Options:
  - the secret plus the signed penalties at their own length (about 400 B);
  - the secret plus each state's details, signing again when needed (about 100 B);
  - the penalty file as the only copy.
- Choice: the secret and the signed penalties. What is broadcast is kept as it was signed, and a backup carries it. The penalty file alone is refused, because it is outside the backup set.
- Revisit: when the host's own penalties (`channel.md` 10.4) land, or when kept penalties pass half a checkpoint.

**`[OPTIONS] D-jcompact-7` When compaction runs.**
- Position: the spec says only "a later compaction tool (open)".
- Options:
  - at a start only;
  - while running, through an in-process restart at a quiet point;
  - while running, by an online switch.
- Choice: at a start first (W2), then an in-process restart (W6). An online switch with batches in flight is refused: more crash states, little gain.
- Revisit: if a host must run for weeks with no quiet point.

**`[DEVIATION] D-jcompact-8` The penalty file's cap.**
- Position: the designer says Poon-Dryja allows practically unlimited state changes (Delving 1143/1, 1242/1); today a channel stops at 2,048 payments (D-bigtest-4).
- Options:
  - raise the constants;
  - an index in memory, with penalties on disk through a port;
  - sign again at a breach.
- Choice: the index and the port. Memory is about 48 B a revoked state, the locked watcher still holds signed penalties, and a cap set by disk keeps the same fail-closed stop.
- Revisit: if the index's memory is measured above 10 MB for a member.

**`[OPTIONS] D-jcompact-9` The tower's store.**
- Position: `watchtower.md` leaves its storage to the build.
- Options:
  - blobs on disk with an index in memory;
  - a memory-mapped store;
  - an embedded database.
- Choice: blobs on disk read by offset. The log and its compaction exist and are tested; only the in-memory copy goes.
- Revisit: if the matching rate (reads at a spend) is measured to matter.

**`[UNCLEAR] D-jcompact-10` Snapshot records are the engines' C structs as bytes.**
- Position: `journal.md` 9 says each record is a TLV stream, with fields fixed with the code tables (open point 3).
- Options:
  - keep the structs, though a struct change such as #285's makes older journals refuse to load, and the bytes depend on the compiler's layout;
  - a versioned encoding of both snapshots.
- Choice: keep them for the test networks and record the gap, with a hard gate (PR #308, D-storeprior-5): **no phone build and no restore on another device before WV** (3.3). From step 1 on, a sparse record carries its length and a generated layout tag and is refused on a mismatch (D-jstep1-3), so a struct change refuses older records instead of misreading them, even at the same size. W2's compaction is the natural point to migrate a journal when the encoding comes.
- Revisit: before any non-test network, or at the next struct change.

**`[UNCLEAR] D-jcompact-11` The guard record at every revocation (R6, format 3) is not yet written by the channel part.**
- Position: `safety-rule.md` R6 puts a guard record, with every channel's `revoked_high`, in each revocation's batch.
- Options:
  - whole guard records: up to 1,024 channels × 16 B, about 16 KB a revocation on a large host;
  - the guard as a change, or as per-channel entries.
- Choice: flag it now. When it is built, it is written as a change, and the compactor keeps only the newest guard (`journal.md` 13 point 2 allows it).
- Revisit: when R6's record is built in `core/node`.

**`[OPTIONS] D-jcompact-12` The base of a W1c delta. Withdrawn with W1c (PR #308); kept for the record.**
- Options:
  - any earlier snapshot of the stream;
  - the previous one in the same incarnation, with keyframes.
- Choice: the same incarnation, with a keyframe first and every 64 saves. Every chain then stays short and inside one incarnation, so a restore, an import or a compaction never meets a delta without its base.
- Revisit: never, unless starts become very frequent on a large host.

**`[UNCLEAR] D-jcompact-13` The first step's long run needs LP-2. Closed: LP-2 is built (#304).**
- Position: the payment engine kept a paid invoice's slot for good, so a member received at most 16 payments (rev300a rank 1). Since #304 (`payment.md` PM-3a), a paid or expired unpaid invoice's slot is taken for a new invoice when no payment for its hash is on record, so a member is no longer limited to 16 payments.
- Options:
  - fold the fix into step 1;
  - keep it with the payment engine's owner.
- Choice: kept apart (a payment-engine rule, with its own SAFE review); #304 built it, so T1.5's long run has nothing left to wait for.
- Revisit: never; PM-3a's own revisit (`payment.md` PM-D13) covers the rule.

**`[OPTIONS] D-jcompact-14` Proof of payment after a compaction** (revjca L4).
- Position: the preimages of settled payments live only in superseded records. They are not needed for funds, and the wallet already stops showing them once a slot is reused.
- Options:
  - accept the loss;
  - the compactor extracts a small proof record per settled payment;
  - the activity ledger keeps the preimage in the settled payment's entry when it is written.
- Choice: the ledger, a fact field added by the ledger's owner, because that is where a lasting record of an act belongs. Until it exists, compaction states the loss in the person's activity view.
- Revisit: if the owner wants proofs kept without the ledger.

**`[OPTIONS] D-jcompact-15` Where the CH-19 secret is written** (revjca H1; D-revjca-1).
- Options:
  - an explicit S3 field (field 22);
  - extracted from each snapshot by the compactor;
  - every S3 kept whole.
- Choice: the explicit field, holding the counterparty's secret on each side (the host's on a member, the member's on the host), written last in S3 from W2-0 on (in step 1's PR) and checked against the snapshot at load. For journals written before W2-0, the compactor extracts and cross-checks it, refusing the compaction on a mismatch. This matches `journal.md` 9.2 and fails closed.
- Revisit: never, while Poon-Dryja revocations exist.

**`[OPTIONS] D-jcompact-16` The host's H22 counter as its own record (W1h; PR #308).**
- Position: `safety-rule.md` H22 counts the payment engine's batches; the code carries the count inside the whole payment snapshot, so the host writes that snapshot at every batch.
- Options:
  - keep it in the snapshot (about 11 payment snapshots a routed payment);
  - a small `pay_seq` record when only the counter changed;
  - fold it into W2p's head record.
- Choice: `pay_seq` now, right after step 1: small, independent, and it removes most of the host's extra snapshot writes before W2p exists. W2p later carries the counter in its head record, and `pay_seq` stays readable.
- Revisit: if W2p is ready before W1h is built (then skip W1h).

**`[OPTIONS] D-jcompact-17` The order after step 1 (PR #308).**
- Options: W2 first; per-payment records first; #308's order.
- Choice: #308's order: W1h, then W2, then W2p, then WV, with WB alongside. Each step is small and lifts a measured limit; compaction comes before per-payment records so they have a carrier and a migration point.
- Revisit: if the owner's answers to D-storeprior-1 choose another long-term store (encrypted SQLite), which would replace W2p and WV.

## 13. What this note does not settle

- **The compaction threshold** (32 MiB, and four times the last retained size) and the reserve's size (64 MiB) are guesses. W2's tests should measure them on a phone's flash (start time against size).
- **The host's journal at 64 members** is projected from a two-channel host. The 64-member regtest (Slice 2b piece 5) should record it per process.
- **The sync count per payment** (31 for a member payment, 49 for a routed payment; LW-2) is untouched by W1 to W2. WB makes it a ratchet; group syncing (`journal.md` 4) is the lever if it is measured too slow on a phone.
- **Backups' size.** An export after W2 is the retained journal. Carrying the host's copy within the peer-storage message limit stays with the backup specification (`journal.md` open point 4).

## Appendix: how the measurement was made

1. **Build and run.** Build `gazpacho-test` (Release, gcc 13, `GZ_WERROR=ON`) from branch `resource-limits-tests` at 61d257b0. Run `tests/program/resource_pay.py <exe> <work> --payments 20`.
2. **Dump.** For each data folder (host, a, b), run `gazpacho-test --data-dir <folder> --role <role> --test-dump-journal --no-chain`, with the test passphrase file and the test KDF floor. It prints every record's type, length and bytes.
3. **Sum by type.** Add up the bytes of each record type.
4. **Re-encode the two snapshot fields.** Decode each channel record's field 6 and each payment record's field 4 (BigSize TLV). Every other field and record keeps its length.
   - **Sparse:** the snapshot's nonzero bytes as runs: 3 bytes for each of `skip` and `len`, zero gaps shorter than 4 bytes merged, plus 4 bytes.
   - **Delta:** the same costing of the XOR with the previous snapshot of the same stream (by `channel_id`; the payment engine), taking the smaller of that and the sparse form, plus a 1-byte flag.
   - **Used slots:** the struct's head, plus each array's slots whose first byte (`used`) is nonzero, at their full size. On a member the host-only arrays are left out. The channel's update log is cut to `n_upd`. Offsets come from a probe of the structs (gcc 13, x86-64): `gz_pay_persist_t` 129,272 bytes, `gz_che_persist_t` 18,200 bytes, update slots 112 bytes at offset 208.
5. **Penalties.** Field 10's 512-byte structs, each with its signed length at byte 104.
