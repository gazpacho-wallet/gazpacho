# Keeping the journal from filling up: change records, compaction, and the other growth limits

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Design note, 2026-12-17 (job jcompact). **Proposed, for two SAFE reviews before any code.** Lane: **SAFE** (the journal, storage and backups, the penalty file, the tower's blob logic). Docs only: nothing here changes code, a record or a rule yet; the record numbers named below are proposals, checked free on 2026-12-17 and to be checked again by the code PR that takes them.

This note answers one question: **why does one payment write over half a megabyte of journal, and what must change so that a host and its members can make tens of thousands of payments without stopping?** It starts from the limits PR #300 (branch `resource-limits-tests`) measured and its first review (rev300a), measures the journal by record type, and orders the fixes from the smallest one that lets a small signet run make thousands of payments.

Marks: **[M]** measured for this note (method in the appendix); **[C]** read from the code or a constant; **[I]** inferred or estimated; **[P]** proposed here; **[V]** checked against the designer's posts.

## 0. Summary

1. **Why a payment writes 0.6 MB (member) and 1.65 MB (host): whole-state snapshots** [M]. Every save writes the channel engine's whole state (`gz_che_persist_t`, 18,244 bytes) and, when the payment state changed, the payment engine's whole state (`gz_pay_persist_t`, 129,272 bytes, mostly empty slots). A member makes about 4 payment saves and 5 channel saves a payment; the host about 11 of each a routed payment, because it saves its payment state with every batch. 85 % of a member's journal and 88 % of the host's is the payment snapshot.
2. **Step 1, writing each save as a change to the last one, is the smallest fix and the biggest** [M]. Encoded as the bytes that differ from the previous snapshot of the same channel or engine (an XOR delta, sections 3.1 to 3.3), the same run writes **5.8 KB a member payment (106 times less) and 7.1 KB a routed payment (233 times less)**. The engines' restore code does not change: a start rebuilds the same snapshot bytes. With the payment engine's invoice fix (LP-2, owned elsewhere), a member channel then reaches its penalty file's 2,048 payments with a 12 MB journal, and a host routes about 150,000 payments before its hard limit.
3. **Step 2, compaction** (section 4): at a start, the journal is copied into a new file holding only what a start reads (the newest snapshot of each channel and of the payment engine, every penalty, and every other record byte for byte), and the files switch at one rename, crash-safe at every byte. Nothing outside the two snapshot families is dropped in this step, so every record a safety rule names stays. A lineage record keeps the anti-rollback mark, the penalty file and the bundle consistent without rewriting them.
4. **Then** (sections 5 to 8): a start that streams the journal instead of reading it whole (start memory from up to 1.03 GiB to about 24 MiB); the penalty file as an index in memory and the penalties on disk (no 2,048 cap; the designer's leaves allow "practically unlimited" updates [V]); the tower's blobs on disk with an index in memory (1.5 GiB to about 33 MB at 64 members and 1,000 payments each); and, last, retention rules for the per-factory records.

| Order | Work | Lane | What it lifts |
|---|---|---|---|
| (prerequisite, not this note) | LP-2: a paid invoice frees its slot (`core/payment/pay_payee.c`) | SAFE | A member receives more than 16 payments |
| W1 | Saves as changes: XOR deltas of the two snapshot records | SAFE | Member journal: 617 KB to 5.8 KB a payment; host: 1,654 KB to 7.1 KB a routed payment |
| W2 | Compaction at a start: checkpoint plus tail, a new file and a switch | SAFE | The journal stays near what a start needs, at any number of payments |
| W3 | Streaming start | SAFE | Start memory bounded (about 24 MiB) |
| W4 | Penalty file: index in memory, penalties on disk | SAFE | The 2,048-payment channel cap |
| W5 | Tower: blobs on disk, index in memory | SAFE | Tower memory (LM-3) |
| W6 | Compaction while running (an in-process restart at a quiet point) | SAFE | Long runs without a restart |
| W7 | Retention of per-factory records (lobbies, finished rounds, activity), the guard's supersession | SAFE | Growth with the number of factories |

## 1. What PR #300 found, checked again

| Finding of #300 | Checked here | Where |
|---|---|---|
| Host stops after about 660 routed payments, 1.6 MB each, at any factory size | **True**; measured 1,654 KB a routed payment, so the hard limit (1 GiB) after **649** routed payments and the soft limit (768 MiB) after 487 [M] | 2 |
| Member stops after about 1,760 payments | **True** to within the run: measured 617 KB (member a, 10 sent, 10 received) and 656 KB (member b, the same plus 6 unpaid invoices) a payment; at their mean, 636 KB, the hard limit after about 1,690 [M] | 2 |
| Channel stops at 2,048 payments (penalty file) | **True**: 4,096 revoked host states (`GZ_CHW_MAX_ENTRIES`), two a payment; 2.0 revocations and 1.03 penalties a revocation in this run [M, C] | 7 |
| A start reads the journal twice (2.1 GB at the limit) | **Overstated**, as rev300a M2 found: the file is read whole once (`read_device`, `ports/storage/journal.c`), decrypted entry by entry into a buffer of at most 8 MiB, and freed before the node starts; peak about 1 × journal + 8 MiB. But the program then walks the journal **five times** from disk, each walk reading and decrypting every entry again: the keys (`keys_from_storage`, two walks), the penalty file's reconciliation (`pf_from_journal`, two walks) and the node's start (one) [C] | 5 |
| #285 raised member writes 357 KB to 612 KB | **True**: `gz_pay_persist_t` grew from 65,528 to 129,272 bytes (the host-only `quote`, `ext` and `xhold` arrays, zero in a member's records) [C] | 2 |
| A tower keeps every blob in memory | **True**: `add_blob` copies each blob into the heap (`core/tower/engine.c`); the log on disk (`tower.log`) is replayed into memory at every start and compacted there [C] | 8 |

## 2. Why one payment writes 0.6 to 1.65 MB: the journal by record type [M]

One run of `program_resource_pay` (three real programs: a host and members a and b; 20 payments of 1,000 sat alternating a to b and b to a; no chain; gcc 13 Release; branch `resource-limits-tests` at 61d257b0, which includes #285), each data folder then dumped with the test build's `--test-dump-journal`.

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
- **Every channel and payment record is a whole snapshot** [C]. `save_batch` (`core/node/chanpart.c`) writes the channel id, the record flags and `gz_che_persist_t` whole, plus, for S3, the penalties of the revoked state and, for S4, the released payment's id. `pay_save_record` writes the flags and `gz_pay_persist_t` whole. The record's type only says which P- or S-record the call made; the bytes are the engine's entire state.
- **The payment snapshot is 129,272 bytes of mostly empty slots** [M]: 16 invoices with a 1,024-byte string each, 16 payments out and 24 payments in with a 1,366-byte onion each, 24 forwards, and the host's 8 quotes, 8 external payments and 8 hold invoices. The newest snapshot, zero bytes skipped, is 17.5 KB for a member and 180 bytes for the host at the end of the run.
- **The host saves its payment snapshot with every batch** [C]: `pay_apply` skips an unchanged payment record only for a member, because the host's restore guard (H22, `safety-rule.md`) counts the engine's batches (`seq`).
- **What actually changes in a save is small** [M]: between two consecutive snapshots of the same stream, a few hundred bytes to 1.5 KB change (an update added, a commitment number, two signatures, a revoked txid; a slot of the payment engine and, once, its onion).
- **The irreducible part is the penalties** [M]: 41 penalties for 40 revocations, signed transactions of 290 bytes on average, stored as 512-byte `gz_ch_penalty_signed_t` structs. These must be kept for the channel's life (Poon-Dryja: a revoked state never expires).

## 3. W1: saves as changes (the first step)

### 3.1 The choice

| Option | Member a payment | Host a routed payment | Restore code | Notes |
|---|---|---|---|---|
| Today: whole snapshots | 617 KB | 1,654 KB | — | |
| (a) Drop the host-only arrays from a member's record (rev300a's "cheapest real gain") | about 360 KB | 1,654 KB | changes the struct | Undoes #285 for members only |
| (b) Sparse whole snapshots (zero bytes skipped) | 53 KB | 45 KB | unchanged | [M] |
| **(c) XOR delta against the previous snapshot of the same stream, sparse** | **5.8 KB** | **7.1 KB** | **unchanged** | [M]: 116,298 and 142,263 bytes for the run |
| (d) Field-level change records (a true event log) | about 3 to 4 KB [I] | about 5 KB [I] | rewritten in both engines | The portable format `journal.md` open point 3 wants; a large SAFE change |

**[P] (c)**, D-jcompact-1. It is byte-exact by construction: a start rebuilds exactly the snapshot bytes it rebuilds today and hands them to the unchanged `gz_che_restore` and `gz_pay_restore`; only the record encoding changes. It needs no field-by-field knowledge of either struct, so the next struct change (as #285 was) needs no new encoder.

### 3.2 The format [P]

- **The codec** (core, pure, no allocation; `core/gazpacho`): a delta is a sequence of runs, each `skip` (BigSize: bytes unchanged), `len` (BigSize, at least 1) and `len` bytes XORed into the base at that point. The runs must stay inside the snapshot's length; a run past it, a `len` of 0, or trailing bytes is `GZ_ERR_CORRUPT`. Against an all-zero base the same encoding is the sparse snapshot (option b).
- **Channel records** (the types `save_batch` writes, `rec_type` in `core/node/chanpart.c`: `commit0`, S1 to S4, `local_secret` and `channel_status`): exactly one of field 6 (the whole snapshot, as today), new field 16 (the delta against the channel's previous snapshot) and new field 20 (the sparse whole snapshot: the delta against an all-zero base). With 16 or 20, new field 18: the first 16 bytes of SHA-256 over the resulting snapshot. Fields 8, 10, 12 and 14 (S3's revoked number, penalties and high mark; S4's payment id) are unchanged.
- **Payment records** (`0x00060002` to `0x0006001c`, written by `pay_save_record`): exactly one of field 4 (whole, as today), new field 6 (delta against the engine's previous snapshot) and new field 10 (sparse whole); with 6 or 10, new field 8 (the digest).
- **The base** is the previous snapshot of the same stream (the same `channel_id`; the payment engine) **in the same incarnation**. The first save of each stream in each incarnation is a sparse whole snapshot (field 20 or 10). D-jcompact-12: a start already reads the whole journal; one whole save per stream per start costs 2 to 18 KB and keeps every delta chain inside one incarnation, so a restore, an import or a compaction can never meet a delta whose base it does not hold. The writer also writes the sparse whole form whenever it is shorter than the delta.
- **Loading**: the delta is applied in place to the channel's held snapshot (`chp_chan_t.snap`) or the payment part's (`psnap`), then the digest is checked; a delta with no base in this incarnation, a run out of bounds or a digest mismatch is `GZ_ERR_CORRUPT` (the start stops; fail closed). Applying a delta costs its own length, not the snapshot's.
- **Field numbers**: 16, 18 and 20 are free on the channel records (2 to 14 used), 6, 8 and 10 on the payment records (2 and 4 used) [C]; all even, so an older binary meeting one refuses the record (`GZ_ERR_CORRUPT`, the start stops): a downgrade is unsupported, as for every recent record change. `tools/check-field-numbers.py` takes the new numbers.
- **Writing**: `chanpart.c` keeps, per stream, the last snapshot it put into a save action (`psaved` exists for the payment engine already; one per channel is new, 18 KB each). A save action is handed to the runner in order and a storage failure stops the node, so the in-memory base always equals the last record handed over; a torn tail cuts only later records, never a base.

### 3.3 What it does not change

- The **batches**, their order, the anchoring (S1 to S5, P1 to P4 stay anchored batches), the mark file, the guard, the penalty file and the save-before-send rules: one save is still one batch, written and synced as today.
- The **number of syncs** (31 write calls a member payment, LW-2): W1 is a byte fix, not a sync fix. Group syncing already covers it.
- The member's "unchanged payment record is skipped" rule, and the host's save with every batch (H22's `seq`): the host's every-batch record becomes a delta of about 10 bytes when nothing but `seq` changed.
- **Readers outside the node**: `gzp_lwatch_entry_of` (`program/lwatch.c`) reads S3's fields 2, 8 and 10 only, which W1 keeps. Tests that parse channel or payment records from a dump (`gzp_harness.parse_journal`) must apply the delta: the code PR updates them.

### 3.4 Sizes after W1 [M, I]

From the same run, re-encoded: member 5.8 KB a payment, host 7.1 KB a routed payment. A routed payment touches two channel streams and the payment stream, so the host's figure does not grow with the number of members [I]. Projections are in section 9.

What then binds first, after LP-2: a member channel's penalty file at 2,048 payments (W4), with a member journal of about 12 MB. The host's journal binds at about 151,000 routed payments (a 64-member factory at about 4,700 payments a member). That is enough for a small signet run of thousands of payments; W2 is needed before a large host runs for long.

## 4. W2: compaction (checkpoint plus tail)

### 4.1 The central argument

A start rebuilds every channel and the payment engine from **the newest snapshot only** [C]: `load_batch` copies field 6 over `chp_chan_t.snap` at every record and `load_pay` copies field 4 over `psnap`; nothing reads an older snapshot. What accumulates is the penalties of S3 (field 10, added to the penalty table at each record) and the highest revoked number (field 12). So a journal in which every superseded snapshot is gone, and every penalty is kept, rebuilds the same state; the start of a node from it is the same start. W2's first form drops **nothing else**.

### 4.2 What a compaction keeps [P]

The compactor is a pure core function over the record stream (`core/node`, it knows the record types): two passes over the journal's reader, the first noting the newest snapshot record of each stream, the second writing the checkpoint.

| Record | In the checkpoint |
|---|---|
| The newest channel record of each channel (any of S1 to S5, `local_secret`, `channel_status`) | Kept, its snapshot written whole (sparse) |
| Every earlier channel record | Dropped, except: `channel_open` (`0x00050002`), `channel_index` (`0x0005001c`), `commit0` (`0x00050006`), `refused` (`0x00050012`), `chan_spend` (`0x00050016`) and `locked_claim` (`0x00050018`), kept byte for byte; and each S3's penalties, kept as a new record `revocation_kept` (`0x0005001e` [P]: field 2 `channel_id`, 4 the revoked number, 6 the high mark, 8 the penalties at their own length, in order) |
| The newest payment record | Kept, its snapshot written whole (sparse), as type `payment_state` with flags 0 (so not a P-record whose order rules would ask for a dropped partner) |
| Every earlier payment record | Dropped |
| Every other record (Node, Lobby, Round, Funding, Exit, Watch, Local API, the test areas) | **Kept byte for byte, in order** |
| First, a new record `journal_lineage` (`0x00040012` [P]) | The journal it was made from: its `file_id`, its newest sync mark (incarnation, offset), the mark file's newest entry as read, the start counter, and the lineage that journal held (newest first, at most 16 generations) |

**The safety rules' records, one by one** (the task's list; `journal.md` 13 point 2):

| Must never be dropped while needed | Where it is in W2 |
|---|---|
| Revoked-state penalties (CH-19, CH-5) | Every S3's penalties, as `revocation_kept`, in order; the newest S3 whole |
| The highest revoked number (R6's `revoked_high`) | In the newest S3 or `revocation_kept`, and in every `guard` record (kept) |
| Bound signatures and the C7 record (`exposure`, `round_signed`, `round_started`) | Kept byte for byte (not a snapshot family) |
| Nonces | Never journaled (`journal.md` 10); nothing to keep |
| Release records (S4, CH-10) | A superseded S4 is dropped: its only extra field (14, the released id) is not read at a start [C]; the preimage of every payment still in a commitment is in the newest snapshot (`gz_che_upd_t.preimage`, the payee's invoice slot). The equivalence test (T2.1) proves the start identical |
| Unfinished rounds, lobbies, funding, exits, `payouts_held`, `tree_profile`, `funding_guard`, `exit_hold`, `close_basis` | Kept byte for byte |
| The newest `guard`, `key_epoch`, `key_index`, `payout_index` | Kept byte for byte (all of them, not only the newest) |
| Activity entries and request ids | Kept byte for byte |

A record type the compactor does not know is kept byte for byte (an unknown even type already stops the start before any compaction).

**Order rules.** The checkpoint is a journal of its own and must pass every order rule of `journal.md` 3.4, 9.1 and 9.2 under the unchanged reader. Where a rule names a partner the compaction drops, it is restated for the checkpoint: `revocation_kept` needs a `channel_open` of its channel in an earlier batch or its own, and its numbers, with those of the kept S3, strictly increase; it does not need the `signed_other` that covered it (dropped as superseded; the spec rule "`revocation_in` for n needs a `signed_other` covering n + 1" is not enforced by today's reader [C], and stays for `revocation_in` only). The program's other readers of S3 learn `revocation_kept`: the penalty file's reconciliation (`gzp_lwatch_entry_of`, `pf_from_journal`) and the dump tool.

### 4.3 The file switch [P]

Compaction writes a **new journal file** with a new `file_id`, as an import, a restore and a rekey already do (storage 4.8, 11), then switches to it. In order, under `journal.lock` and the lock on `journal.gzj`:

0. **Preconditions.** The wallet is unlocked; the start rule (storage 6.3) passed on the current journal F1; the start is not a restore (no restore marker newest in the mark file, no unanswered `restore.gzr`); no `.newer` file is waiting to be looked at; F1's torn tail, if any, is cut and the guard file settled (as every start does). Otherwise no compaction this start.
1. **The start counter** is raised to C, one above the larger of F1's highest incarnation and the counter (as for any start).
2. **Write `journal.gzj.new`**: created exclusively, owner-only; header with a new random `file_id` F2 (same `vault_id`, the storage key's recovery copy sealed again); the incarnation entry C; the checkpoint as batches of incarnation C, sequences 1 to k, each at most 8 MiB, `journal_lineage` first; a sync mark; sync; a second sync mark; sync.
3. **Write `mark.gzm.new`** for F2: its set-up entry (0, 0), then one entry naming (C, the offset of F2's last sync mark); sync.
4. **Rename `journal.gzj.new` over `journal.gzj`**; sync the folder. This is the commit point.
5. **Rename `mark.gzm.new` over `mark.gzm`**; sync the folder.
6. **Open F2 as at any start** (its scan, the start rule, a new incarnation C + 1, the incarnation entry). The runner starts on C + 1; the node starts from F2.

**Not rewritten:** the guard file (sealed under a key from the seed; its counter equals the newest `guard` record's, which F2 holds); the start counter (already above C); the penalty file and the bundle. The penalty file's entries and the bundle's B1 name journal positions (`file_id`, sync-mark offset) of F1; the start rule's step 3 learns the lineage instead of these files being rewritten (D-jcompact-3):

> **A position (`file_id` X, offset o) is reached by the journal** if X is the journal's own `file_id` and o is a valid sync mark in it (as today), **or** X names a generation in the journal's `journal_lineage` and o is at most that generation's newest sync mark. A position naming a generation past its recorded end, or a `file_id` neither the journal nor its lineage names, is **newer**: kept as `.newer`, start as at 6.3 step 4.

They name F2 from their next write on. A rekey (storage 4.8) rewrites every position, as it does today, and starts the lineage again.

### 4.4 Crash at every step

| Crash after | On disk | The next start |
|---|---|---|
| 1 | F1, mark F1; counter at C | Ordinary start of F1; the next incarnation is above C, so C is never reused |
| 2 or 3, any byte | F1, mark F1; partial `.new` files | `.new` files are deleted (they are never opened as a journal); ordinary start of F1; compaction tried again |
| 4, before the folder sync reached the disk | Either F1 or F2 under `journal.gzj`; mark F1 | F1: as above. F2: the rule below |
| 4 (folder synced), before 5 | F2, mark F1, `mark.gzm.new` for F2 | **Completion rule** (below): the switch is finished, then an ordinary start of F2 |
| 5, before its folder sync | F2, mark F1 or F2 | The completion rule, or an ordinary start |
| 5 | F2, mark F2 | Ordinary start of F2 |
| 6 | As after any start | |

**The completion rule** (D-jcompact-4). Today a mark file naming another `file_id` is "behind" (storage 6.3 step 2), which would send a sound start after a crash in this window to "start as a restore", with new keys. The rule: when the mark file names F1, **and** the journal is F2 whose first batch is a `journal_lineage` naming F1, **and** the mark file's newest valid entry equals the entry that lineage recorded as read, **and** F2 holds nothing after its checkpoint's sync marks, **and** `mark.gzm.new` opens for F2 with exactly its two entries, the start renames `mark.gzm.new` over `mark.gzm`, syncs the folder and goes on. Any other combination is "behind", as today (fail closed).

**What the rule cannot be fooled into.** Every input to it is sealed: F2 and its lineage under KJ, both mark files under KH. The program writes nothing to F2 before step 5 completes, so a real crash always meets "nothing after the checkpoint". An attacker who can write the folder and kept an old `mark.gzm` (F1) and an old `mark.gzm.new` could put them back with F2 cut back to its checkpoint and pass the rule, losing what F2 recorded since; the same attacker can already do that with an old copy of the F2 mark file alone, which storage 6.4 says is not detected locally. So the rule adds no new rollback; the further anchors of storage 6.4 (open point 7) cover both.

### 4.5 Old backups and copies

- **An old backup cannot bring back a dropped state.** A backup is a copy of a journal. Restoring any backup, from before or after a compaction, is a restore (`journal.md` 8.2): a new epoch, so no key from after the backup is derived again; the guard file, outside the backup set, is merged as the larger (its `revoked_high` per channel included, so the node knows every revocation the backup lacks and fails closed below it, `exit.md` 6.7 item 3); and a restored wallet broadcasts no commitment of a pre-restore channel (CN-9). Compaction drops only snapshots that a later snapshot supersedes in the same file; a backup made from F2 rebuilds the same node as a backup of F1 made at the same moment would (T2.1, T2.6).
- **Exports and the host's copy** (storage 11): an export of F2 holds its entries and the lineage; an import makes a new journal and mark file as it does today. An export of F1 made earlier stays a valid restore source.
- **The second copies.** The tower's blobs and the member's folder copy (row 151; `payouts_held` and the penalty ladders) are written from the batches that make them, which W2 does not change; `payouts_held` is kept byte for byte. The host's own tower copy for H22 (`watchtower.md` 7.3) compares the engine's `seq` and the channels' `own_n`, which the newest snapshots hold.
- **The encryption.** F2's entries are sealed under the same KJ, bound to F2's `file_id` and their new offsets; the header's recovery copy lets the 24 words open F2 as they open F1 (storage 5.3, 9.3).

### 4.6 When it runs and how long it blocks [P]

- **At a start** (W2), after the scan and before the node starts, when the journal is at least 32 MiB and at least four times the size the last compaction left (the lineage records it), or past the soft limit. Never on a restore, while locked, or with `.newer` evidence waiting (4.3 step 0). A program option forces or forbids it, for tests and for a person who wants a smaller backup now.
- **It blocks the start** for two walks of the journal and one write of the checkpoint: after W1 a journal of 32 to 100 MB is read twice and decrypted (about 0.1 s a pass at the journal's AEAD speed [I]), and the checkpoint (1 to 50 MB, section 9) is written with four syncs and two folder syncs: about a second on a phone's flash [I]. On a journal written before W1 (up to 1 GiB), the two walks take a few seconds [I].
- **While running** (W6): when the journal passes the threshold, the program waits for a quiet point (no unconfirmed batch, no channel waiting for a revocation, no signing round past its start) and restarts the node in process, compacting on the way. Peers see a reconnection. D-jcompact-7: an online switch with batches in flight is never done.
- The soft limit (new lobbies refused) and the hard limit stay as the backstop; with W1 and W2 they are not reached in normal use.

## 5. W3: start-up memory

Today a start holds the whole journal (up to 1 GiB) while scanning it, then walks it five times from disk [C]. After W1 and W2 the journal itself is small, which bounds both. W3 makes the bound independent of the file: the device read of `journal.md` 5 step 2 is done in windows (two maximum entries, 16 MiB, aligned for `O_DIRECT`), the scan carrying its state across windows, and the torn-tail search (the scan for a valid sync mark after the last valid entry) reading the tail the same way. Peak memory: about 24 MiB [I] (two windows and the reader's batch buffer). The five walks are merged into fewer where the code allows (the penalty file's two walks need the keys' walk first); it is time, not memory, and small after W2.

## 6. The penalty file in the journal: what compaction keeps

The penalties are the one part of a channel's records that grows with every payment and can never be dropped while the channel output is unspent. W2 keeps them signed, as `revocation_kept`, at their own length (the signed transaction and its fixed fields, about 360 bytes a revocation instead of 512 for the struct) [M, I].

| Option for the penalties a compaction keeps | A revocation | 1,000 member payments | Notes |
|---|---|---|---|
| **Signed penalties, compact** | about 360 B | 0.72 MB | What the node broadcasts is kept as it was signed; a backup carries it |
| Shachain secrets plus each revoked state's details, penalties signed again when needed | about 60 B, plus 49 secrets for all | 0.12 MB | BOLT 3's storage; needs the member unlocked to sign again; a restore rebuilds the penalty file from it |
| The penalty file as the only copy (the journal drops them) | 0 | 0 | The penalty file is outside the backup set: a restore would lose them. Refused |

**[P] signed penalties** (D-jcompact-6): fail closed and simplest; the cost is linear but small. Revisit when the host's penalties against members (`channel.md` 10.4, not built) land: four revocations a routed payment, 46 MB at 64 members and 1,000 payments each, 460 MB at 10,000; then the shachain form, which is what Lightning nodes keep [I].

## 7. W4: the penalty file without the 2,048 cap

**Today** [C]: the core holds each channel's penalties in a fixed table, `gz_chw_file_t` (`core/channel/include/gazpacho/channel_watch.h`): 4,096 revoked states, 5,120 penalties, 1 MiB of signed bytes, about 1.82 MB per channel slot whatever its use (also on the host, which keeps no penalties in it yet). The program's `watch.gzp` holds the same penalties on disk for the locked watcher. A full table refuses the next revocation, and the channel stops (`chan-watch-full`), fail closed.

**The designer's position** [V]: "Poon-Dryja can theoretically have an infinite number of state changes (practical deployments, as in the BOLT specification of the Lightning Network, have a limit on number of state changes, but the limit is in the billions, thus practically unlimited)" (Delving 1143/1 and 1242/1). The cap is a departure from it (D-bigtest-4); W4 removes it.

**[P] W4** (D-jcompact-8): the core keeps an **index** (per revoked state: its number, its commitment txid, and where its penalties are: 48 bytes), and the penalties' bytes come from a **penalty source port** when a watched output is spent by a revoked state (rare): the program's source reads them from `watch.gzp` (an offset per entry, kept in the index), the simulators' from memory. The index lives in memory the program allocates (the core stays allocation-free: the port answers "which revoked state is this txid" and "give me state n's penalties"). The locked watcher builds the same index from `watch.gzp` at its start. Memory: about 96 KB per 1,000 payments per channel; the fixed 1.82 MB tables go. A cap remains, set by disk and stated (for example 1,000,000 revoked states a channel, 500,000 payments), with the same fail-closed stop.

Alternatives: raising the constants (memory grows with the cap on every channel slot, the host's included); shachain and signing again at a breach (needs the member unlocked; the locked watcher could not answer). Both refused for the reasons given.

## 8. W5: the tower's store on disk

**Today** [C]: the tower keeps an append-only log (`tower.log`, `program/tower/twstore.c`), replays it into memory at every start, and compacts it then (live records written to `tower.log.compact`, synced, renamed). Every blob's bytes stay in the heap (`add_blob`), 11,432 bytes of heap per 11,280-byte state blob [M in #300], so memory equals the store: 1.5 GiB for a 64-member factory at 1,000 payments each, and the default budget (8 GiB) would need 8 GiB of memory.

**[P] W5** (D-jcompact-9): the engine keeps per blob its metadata and the blob's offset and length in the log (about 130 bytes with the locator map [I]) and reads the bytes through a read callback when a blob is matched (a trial decryption at a spend, rare) or served back (a payout backup, a member's readback). The compaction at a start keeps working as it does: it writes the live records to the new log and the index is rebuilt from the new offsets by the replay. Memory: about 0.5 MB per member at 1,000 payments [I]; 33 MB for 64 members. The storage budget becomes a disk budget only.

## 9. Sizes per 1,000 payments, before and after

Each member makes 1,000 payments (sent or received, member to member through the host), so the host routes 500 n. Today's figures are measured per payment and projected; **"stops"** means the program reaches its journal's hard limit before the 1,000th payment. After W2, the journal is between the retained size and that plus the compaction threshold (32 MiB or four times the retained size).

**Member** (one channel; the same at any factory size):

| What | Today | After W1 | After W2 (retained) | After W4, W5 |
|---|---|---|---|---|
| Journal | 636 MB [M]; **stops** at about 1,690 payments | 5.8 MB [M] | about 1.4 MB [I]: factory records 0.5 MB, newest snapshots 0.02 MB, penalties 0.72 MB | as W2 |
| Penalty file on disk | about 1.2 MB [I]; **stops** at 2,048 payments | same | same | same, no cap |
| Penalty table in memory | 1.82 MB fixed [C] | same | same | about 0.1 MB [I] |
| Start memory | journal + 8 MiB: up to 1.03 GiB [C] | journal + 8 MiB: 14 MB | about 10 MB | about 24 MiB at any size (W3) |

**Host** (journal), and **tower** (one factory's blobs, 24,608 bytes a member payment [M in #300]):

| n members | Host routes | Host journal today | After W1 | After W2 (retained) | After W2, with the host's own penalties (10.4, not built) | Tower memory today | Tower memory after W5 | Tower on disk |
|---|---|---|---|---|---|---|---|---|
| 4 | 2,000 | 3.3 GB: **stops** after 649 routed | 14 MB | about 0.3 MB | about 3.2 MB | 100 MB | 2 MB | 98 MB |
| 23 | 11,500 | 19 GB: **stops** | 82 MB | about 0.8 MB | about 17 MB | 573 MB | 12 MB | 566 MB |
| 64 | 32,000 | 53 GB: **stops** | 228 MB | about 1.8 MB | about 48 MB | 1.6 GB | 33 MB | 1.57 GB |

Notes: the host's per-routed figures are measured with two channels in a four-slot host; the delta of a routed payment touches only the two channels and the payment engine's changed slots, so it does not grow with n [I]. The host's retained per-factory records (nonces, proposals) are [I] from SIGNING-64 3 at 64 and scaled down. After W1 alone the host reaches its hard limit at about 151,000 routed payments (64 members at about 4,700 each), which W2 removes. The tower's disk figure is its store; its log is compacted at each start (today and after W5).

## 10. Tests to write first

Every test is written failing first; the fix flips it. Lanes and gates as the project's rules set them. Sizes and counts are asserted exactly where the run is deterministic, and as ratchets (rev300a D-rev300a-1: measured value plus a margin, raised only in a PR that says why) where they are measured.

**W1**
- T1.1 `delta_codec` (unit): round trips of random snapshots and random edits, and against a zero base; every malformed delta (a run past the end, `len` 0, trailing bytes, a wrong digest) refused `GZ_ERR_CORRUPT`.
- T1.2 `chanpart_delta_replay` (unit, simulator): the same payment run journaled whole and as deltas; at every batch boundary, and after a cut at every byte of the tail, the restored `gz_che_persist_t` of each channel, `gz_pay_persist_t`, the penalty table and `revoked_high` are byte-identical between the two.
- T1.3 Rule off: a delta written against another channel's snapshot, or with the digest check skipped, must make T1.2 fail (a mutant list entry each).
- T1.4 A journal written before W1 (whole snapshots), then deltas from a later incarnation: loads.
- T1.5 `program_resource_pay` ratchets: member journal at most 8 KB a payment, host at most 10 KB a routed payment (fails today at 617 KB and 1,654 KB); the long run (nightly) goes past 2,000 payments, after LP-2, and stops at the penalty file with `409 not_live`, all four ends exact to the sat.

**W2**
- T2.1 Equivalence: for every journal the program tests produce (resource, payment, reorg, breach and exit tests), the node state after a start from F1 equals the state after a start from its compaction: every channel snapshot, the payment snapshot, the penalty table entry by entry, `revoked_high`, and every record outside the two snapshot families identical and in order.
- T2.2 Breach after compaction (regtest): 50 payments, compaction, a restart, then the host broadcasts its **oldest** revoked state: the member's penalty from `revocation_kept` confirms, and the member ends with the channel's capacity less the penalty's fee, to the sat. The same with the member locked (the locked watcher's penalty file).
- T2.3 Crash at every step of 4.3 (each write, sync, rename and folder sync; the memfs crash model's LOSE, KEEP and REORDER): the next start is F1 with its mark or F2 with its mark, never refused, never a restore, and every confirmed batch's effect is present (T2.1's state).
- T2.4 Rollback still detected: F2 cut back after an anchored batch, with the real mark file: behind. An old F1 put back after the switch: behind. A mark file of F1 whose newest entry differs from the lineage's: behind. F2 with batches after its checkpoint and a mark file of F1: behind.
- T2.5 Positions: a penalty file and a bundle naming F1 positions up to its final mark are accepted after the switch; one naming a position past it is kept `.newer` and the start goes to 6.3 step 4.
- T2.6 Old backup: an export before a compaction, more payments, then its import: a restore (new epoch), the guard file ahead (stale told), and no commitment at or below the guard's `revoked_high` signed or broadcast.
- T2.7 No compaction on a restore start, while locked, with `.newer` waiting, or when the start rule refuses.
- T2.8 The never-drop table (4.2): a synthetic journal with every family `journal.md` 13 point 2 lists, compacted: each kept byte for byte.
- T2.9 Rule off: dropping the oldest `revocation_kept` must fail T2.2; omitting the lineage must fail T2.5; swapping steps 4 and 5 must fail T2.3.

**W3, W4, W5**
- T3.1 Start peak memory with a 512 MiB journal (nightly): at most 64 MiB (fails today at about 520 MiB).
- T4.1 A channel carries 10,000 payments (nightly, LP-1): fails today at 2,048. T4.2 Breach of revoked state 1 after 10,000 payments: the penalty read from disk, amounts to the sat. T4.3 The locked watcher answers revoked state 9,999.
- T5.1 Tower memory with 64 sessions × 1,000 payments of blobs at most 256 MiB (fails today at about 1.5 GiB, LM-3). T5.2 A matched blob read from disk byte for byte. T5.3 A crash during the tower's compaction: the old or the new log, each complete.

## 11. Build plan, in small PRs

| # | PR | Depends on | Lane | Gates beyond the build | What it changes |
|---|---|---|---|---|---|
| 1 | W1a: the delta codec, T1.1 | — | SAFE | sanitizers, valgrind of T1.1, mutants of the codec | `core/gazpacho` (new), no record change |
| 2 | W1b: channel and payment records as deltas, T1.2 to T1.5; `journal.md` 9.2 and 9.3 fields 16, 18 and 6, 8 | 1; LP-2 for T1.5's long run | SAFE | as above, mutants of `save_batch`, `load_batch`, `pay_save_record`, `load_pay` | **The first step**: a small signet run of thousands of payments |
| 3 | W2a: the compactor as a pure core function, `revocation_kept` and `journal_lineage` (numbers re-checked), T2.1, T2.8 | — (works with or without W1) | SAFE | as above | `core/node`, `gz_journal_type_known` |
| 4 | W2b: the switch at a start, the completion rule, the lineage in the start rule and in the penalty file's reconciliation, T2.2 to T2.7, T2.9 | 3 | SAFE | as above, the regtest breach | `ports/storage`, `program`; `journal.md` 5, 8.3, 13; storage 6.3, 7, 10.2 |
| 5 | W3: streaming start, T3.1 | — | SAFE | as above | `ports/storage/journal.c` |
| 6 | W4: penalty index and source port, compact penalty encoding, T4.1 to T4.3 | 4 for the compact encoding in `revocation_kept` | SAFE | as above, nightly long run | `core/channel`, `program/pfile.c`, `program/lwatch.c` |
| 7 | W5: tower blobs on disk, T5.1 to T5.3 | — | SAFE | as above | `core/tower/engine.c`, `program/tower/twstore.c` |
| 8 | W6: compaction while running | 4 | SAFE | as above | `program` |
| 9 | W7: per-factory retention (lobbies, finished rounds, `round_proposal` after its factory ends, activity under `local-api.md` 7.4), the guard's supersession | 4 | SAFE, with a spec review first | as above | `journal.md` 13 point 2 made code |

Pieces 1 and 2 may be one PR with a commit each (the stack rule); so may 3 and 4. 5 and 7 are independent of the rest and may run in parallel.

## 12. Decisions

- `[OPTIONS] D-jcompact-1 How a save gets smaller — the spec (journal.md 9.2, 9.3) says each record holds its P- or S-content; the code saves the engines' whole state (as built, #285 L-2) — options: drop the host-only arrays (2x for members only), sparse snapshots (12x and 37x), XOR deltas against the previous snapshot (106x and 233x, measured), field-level change records (largest change) — chose XOR deltas: byte-exact by construction, the restore code unchanged, no per-field encoder to maintain — revisit when open point 3's portable encoding is built (field-level records then), or if a delta ever costs more than the sparse snapshot (the writer then writes the sparse whole).`
- `[OPTIONS] D-jcompact-2 The form of compaction — journal.md open point 2: snapshots and compaction, form open — options: a new file with a new file_id and a switch (as import, restore and rekey already do), a journal split into segment files, holes punched into the file in place — chose the new file: it keeps the format, the AEAD binding and the scan unchanged, reuses a tested pattern, and works on every file system — revisit if a compaction's time at a start is ever measured above a few seconds.`
- `[DEVIATION] D-jcompact-3 Positions of an earlier journal are accepted through a lineage record — storage 4.8 rewrites every file that names a journal position when the file_id changes — options: rewrite the penalty file and the bundle at each compaction (they are under KB, which may be unavailable; more crash states), or a sealed lineage in the new journal — chose the lineage: two files switch instead of four, and the start rule keeps its meaning (a position is behind or reached) — revisit if a rekey and a compaction are merged into one switch.`
- `[UNCLEAR] D-jcompact-4 A crash between the journal's rename and the mark file's — storage 6.3 step 2: a mark file naming another file_id means behind — options: keep that (a sound start would be pushed to a restore with new keys), or a completion rule on sealed evidence — chose the completion rule, only when the old mark file's newest entry equals the one the lineage recorded and the new journal holds nothing after its checkpoint; its residual equals storage 6.4's older-mark-file case — revisit with storage 6.4's further anchors (open point 7).`
- `[OPTIONS] D-jcompact-5 What the first compaction drops — journal.md 13 point 2 lists what must be kept, family by family — options: implement every family's retention at once, or drop only superseded channel and payment snapshots and keep every other record byte for byte — chose the second: it removes all of the per-payment growth, and its safety argument is one line (a start reads only the newest snapshot); the per-factory families follow in W7 with their own review — revisit when the number of factories, not of payments, drives the size.`
- `[OPTIONS] D-jcompact-6 The penalties a compaction keeps — CH-19 keeps the (n, secret) entries and the ladders for the channel's life — options: signed penalties at their own length (about 360 B a revocation), shachain plus each state's details and signing again (about 60 B), or the penalty file as the only copy — chose signed penalties: what is broadcast is kept as signed, a backup carries it, and no signing path is added; the penalty file alone is refused (outside the backup set) — revisit when the host's own penalties (channel.md 10.4) land, or when kept penalties pass half a checkpoint.`
- `[OPTIONS] D-jcompact-7 When compaction runs — the spec says "a later compaction tool (open)" — options: at a start only, while running through an in-process restart at a quiet point, while running by an online switch — chose a start first (W2) and an in-process restart second (W6); an online switch with batches in flight is refused (more crash states, little gain) — revisit if a host must run for weeks with no quiet point.`
- `[DEVIATION] D-jcompact-8 The penalty file's cap — the designer: Poon-Dryja allows practically unlimited state changes (Delving 1143/1, 1242/1); today 2,048 payments a channel (D-bigtest-4) — options: raise the constants, an index in memory with penalties on disk through a port, shachain with signing again — chose the index and the port: memory about 48 B a revoked state, the locked watcher still holds signed penalties, a disk-sized cap with the same fail-closed stop — revisit if the index's memory is measured above 10 MB for a member.`
- `[OPTIONS] D-jcompact-9 The tower's store — watchtower.md leaves its storage to the build — options: blobs on disk with an index in memory, a memory-mapped store, an embedded database — chose blobs on disk read by offset: the log and its compaction exist and are tested; only the in-memory copy goes — revisit if the matching rate (reads at a spend) is measured to matter.`
- `[UNCLEAR] D-jcompact-10 Snapshot records are the engines' C structs as bytes — journal.md 9 says each record is a TLV stream with fields fixed with the code tables (open point 3) — options: keep the structs (a struct change such as #285's makes older journals refuse to load, and the bytes depend on the compiler's layout), or a versioned encoding of both snapshots — chose to keep them for the test networks and to record it; W2's compaction is the natural point to migrate a journal when the encoding comes — revisit before any non-test network, or at the next struct change.`
- `[UNCLEAR] D-jcompact-11 The guard record at every revocation (R6, format 3) is not yet written by the channel part — safety-rule.md R6: a guard record with every channel's revoked_high in each revocation's batch — options: whole guard records (up to 1,024 channels x 16 B, about 16 KB a revocation on a large host), or the guard as a delta or per-channel entries — chose to flag it: when it is built it is written as a change, and the compactor keeps only the newest guard (journal.md 13 point 2 allows it) — revisit when R6's record is built in core/node.`
- `[OPTIONS] D-jcompact-12 The base of a delta — options: the previous snapshot of the stream anywhere earlier in the journal, or only within the same incarnation — chose the same incarnation: one whole save per stream per start (2 to 18 KB) keeps every chain inside one incarnation, so a restore, an import or a compaction never meets a delta without its base — revisit never, unless starts become very frequent on a large host.`
- `[UNCLEAR] D-jcompact-13 The first step needs LP-2 — the payment engine keeps a paid invoice's slot for good, so a member receives at most 16 payments (rev300a rank 1) — options: fold the fix into W1, or keep it with the payment engine's owner — chose to keep it apart (a payment-engine rule, its own SAFE review) and to make T1.5's long run depend on it — revisit if LP-2 has no owner when W1 lands.`

## 13. What this note does not settle

- The **compaction threshold** (32 MiB and four times the last retained size) is a guess to be measured on a phone's flash with W2's test (start time against size).
- The **host's journal at 64 members** is projected from a two-channel host; the 64-member regtest (Slice 2b piece 5) should record it per process.
- The **sync count per payment** (31 a member, 49 a routed payment; LW-2) is untouched; group syncing (`journal.md` 4) is the lever if it is measured too slow.
- **Backups' size**: an export after W2 is the retained journal; carrying the host's copy within the peer-storage message limit stays the backup specification's (`journal.md` open point 4).

## Appendix: how the measurement was made

1. Build `gazpacho-test` (Release, gcc 13, `GZ_WERROR=ON`) from branch `resource-limits-tests` at 61d257b0; run `tests/program/resource_pay.py <exe> <work> --payments 20`.
2. For each data folder (host, a, b), run `gazpacho-test --data-dir <folder> --role <role> --test-dump-journal --no-chain` with the test passphrase file and the test KDF floor, which prints every record's type, length and bytes.
3. Sum the bytes by type. For the delta figures, decode each channel record's field 6 and each payment record's field 4 (BigSize TLV), XOR it with the previous snapshot of the same stream (by `channel_id`; the payment engine), and cost the result as runs (3 bytes for each of `skip` and `len`, merging zero gaps shorter than 4 bytes), plus 4 bytes; take the smaller of that and the sparse whole snapshot, plus a 1-byte flag; keep every other field and record at its length. Penalties: field 10's 512-byte structs, each with its signed length at byte 104.
