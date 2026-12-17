# Journal step 1: sparse snapshots, so a signet run can make thousands of payments

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Design note, 2026-12-17 (job jcompact, fix round 1 after review revjca). **Proposed, for two SAFE reviews; reviewable and buildable alone.** Lane: **SAFE** (the journal). Docs only: nothing here changes code yet. The field numbers below are proposals, checked free on 2026-12-17, to be checked again by the code PR that takes them.

This note is the first step of `JOURNAL-COMPACTION.md` (W1 there), split out so it can be reviewed and built without the rest. It needs nothing from that note, and that note's later steps work with or without it.

Marks: **[M]** measured (method in `JOURNAL-COMPACTION.md`, appendix); **[C]** read from the code; **[I]** inferred; **[P]** proposed.

## 1. The problem

Every channel record and every payment record holds its engine's **whole state** as raw bytes [C]:
- `save_batch` (`core/node/chanpart.c`) writes `gz_che_persist_t`, 18,200 bytes (an 18,244-byte record with its TLV);
- `pay_save_record` writes `gz_pay_persist_t`, 129,272 bytes (a 129,284-byte record).

Most of both is zero: empty update slots, empty payment slots, and on a member the host-only arrays. A member makes about 4 payment saves and 5 channel saves a payment. The host makes about 11 of each a routed payment, because it saves its payment state with every batch (H22's `seq`).

Measured on PR #300's 20-payment run [M]: **617 KB a member payment and 1,654 KB a routed payment.** The host stops at its hard limit (1 GiB) after **649** routed payments.

## 2. The candidates, measured on the same records

Each figure re-encodes the same 20-payment journal [M]. Limits are the 1 GiB hard limit divided by the per-payment figure.

| First step | Member a payment | Host routed payment | Member hard limit | Host hard limit | Records independent | Restore byte-identical | Struct knowledge in the encoder |
|---|---|---|---|---|---|---|---|
| Today: whole snapshots | 617 KB | 1,654 KB | about 1,740 | 649 | yes | yes | none |
| Do not save #285's host-only arrays on a member | about 358 KB | 1,654 KB | about 3,000 | 649 | yes | yes | changes the struct; older journals refuse to load |
| **Do not save unused slots or host-only arrays at all** (each array's used slots only; the channel's update log cut to its count) | 125 KB | 141 KB | about 8,550 | about 7,600 | yes | only if every unused slot is all zero | a per-array encoder for both structs, kept in step with every struct change |
| **Sparse whole snapshots** (zero bytes skipped, generic) | **53 KB** | **45 KB** | **about 20,200** | **about 23,600** | **yes** | **yes, by construction** | **none** |
| XOR delta against the previous snapshot | 5.8 KB | 7.1 KB | about 185,000 | about 151,000 | no: each record needs the one before | yes, if the chain is intact | none |

**What each costs, honestly.**
- *Host-only arrays dropped:* half the member's bytes, nothing for the host, and a struct change. Rejected (revjca M1).
- *Used slots only:* simple to explain and independent. But it saves 2.4 to 3 times more than the sparse form, because a used slot keeps its zero padding (a 1,024-byte invoice string, a 1,366-byte onion). It needs an encoder that knows every array of both structs, and must change with them. It is also exact only if an unused slot is all zero. The payment engine clears a slot when it is reused (`memset` in `pay_payer.c`, `pay_forward.c`, `pay_extpay.c`, `pay_state.c`), but a slot freed and not yet reused is not promised to be zero. A restore could then differ from the state that was saved.
- *Sparse whole snapshots:* the same independence, smaller, no struct knowledge. Every record still carries its engine's whole state, so a bad record heals at the next save, exactly as today.
- *Deltas:* 9 and 6 times smaller again, but every record depends on the one before. One writer bug (a base not reset, a base advanced for a step later rolled back) becomes a digest mismatch and a refused start (revjca M1). Deferred to W1c in `JOURNAL-COMPACTION.md`, with keyframes and a writer self-check.

**[P] Sparse whole snapshots** (D-jstep1-1). It is the smallest safe step that reaches thousands of payments. A member channel reaches its penalty file's 2,048 payments first, with a journal of about 110 MB. A host routes about 23,600 payments before its hard limit: for example a 4-member factory at about 11,800 payments a member, or a 23-member one at about 2,000.

## 3. The format [P]

**The codec** (`core/gazpacho`, pure, no allocation): a sparse snapshot is a sequence of runs. Each run is:
- `skip` (BigSize: zero bytes);
- `len` (BigSize, at least 1);
- `len` literal bytes.

The decoder writes into a zeroed buffer of the snapshot's exact size. It returns `GZ_ERR_CORRUPT` for:
- a run that passes the end of the buffer;
- a `len` of 0;
- bytes left over after the last run;
- runs that do not fill the buffer to exactly its size (a final `skip` may cover the tail).

**Channel records** (the types `rec_type` gives in `core/node/chanpart.c`: `commit0`, S1 to S4, `local_secret`, `channel_status`): exactly one of
- field 6, the whole snapshot (as written today, still read);
- **new field 16**, the sparse snapshot.

Fields 2, 4, 8, 10, 12 and 14 are unchanged.

**Payment records** (`0x00060002` to `0x0006001c`, written by `pay_save_record`): exactly one of
- field 4, whole (still read);
- **new field 6**, sparse.

**Writing.** Always the sparse field from this step on. **Writer self-check:** before the save action is handed to the runner, the writer decodes what it encoded and compares it with the snapshot. A mismatch is a bug (`gz_c_bug`): nothing is saved or sent, and the node stops (fail closed).

**Reading.** `load_batch` and `load_pay` decode into the held snapshot (`chp_chan_t.snap`, `psnap`). Old journals with field 6 or 4 load unchanged, and a journal may mix the two.

**Numbers.**
- Fields 16 (channel) and 6 (payment) are free on the records' only writers, on main and every branch (revjca "Numbers").
- Both are even: a binary that predates this step refuses such a record at its start (`GZ_ERR_CORRUPT`), which is closed. That downgrade is unsupported, as for every recent record change.
- Fields 18 and 20 (channel), and 8 and 10 (payment), are left for W1c's deltas.
- `tools/check-field-numbers.py` learns the new fields; `spec/journal.md` 9.2 and 9.3 gain them.

## 4. What it does not change

- **Batches and anchoring:** batches, their order, anchoring (S1 to S5, P1 to P4), the mark file, the guard, the penalty file, save-before-send, and the number of syncs are all unchanged.
- **What a record means:** every record still holds the engine's whole state, so a start still reads only the newest snapshot of each stream.
- **The penalty file's reconciliation:** `gzp_lwatch_entry_of` (`program/lwatch.c`) reads S3's fields 2, 8 and 10, which stay.
- **Readers of the old fields:** tests that read a channel's or the payment engine's snapshot from a dump (`gzp_harness.parse_journal`) learn the sparse fields; the code PR lists them.
- **Struct layout:** the snapshots remain C structs as bytes (`JOURNAL-COMPACTION.md` D-jcompact-10): sparse encoding neither fixes nor worsens that.

## 5. Tests to write first

All of these fail before the change and pass after it.
- **T1.1 `sparse_codec` (unit).**
  - Round trips of random buffers, all-zero and all-nonzero buffers, and the two real structs.
  - Every malformed input refused `GZ_ERR_CORRUPT`: a run past the end, `len` 0, trailing bytes, a short fill.
- **T1.2 `chanpart_sparse_replay` (simulator).**
  - The same payment run journaled whole and sparse.
  - At every batch boundary, and after a cut at every byte of the tail, these are byte-identical between the two: each channel's restored `gz_che_persist_t`, the `gz_pay_persist_t`, the penalty table and `revoked_high`.
- **T1.3 Rule off (mutant list entries).** Each of these must fail T1.1 or T1.2:
  - the decoder not zeroing its buffer first;
  - the writer self-check skipped while the encoder drops the last run.
- **T1.4 Mixed journal.** A journal written before this step (whole snapshots), followed by sparse records from a later incarnation, loads.
- **T1.5 `program_resource_pay` ratchets** (rev300a D-rev300a-1).
  - Member at most 64 KB a payment; host at most 56 KB a routed payment. These fail today at 617 KB and 1,654 KB.
  - The long run (nightly, after LP-2) goes past 2,000 payments and stops at the member's penalty file (`409 not_live`, `chan-watch-full`), with all four channel ends exact to the sat.

## 6. Build plan

**One PR, two commits, SAFE lane.**
1. The codec and T1.1.
2. The channel part's writers and loaders, T1.2 to T1.5, and `spec/journal.md` 9.2 and 9.3.

**Gates:** the SAFE lane's, with mutants of `save_batch`, `load_batch`, `pay_save_record`, `load_pay` and the codec.

**LP-2** (a paid invoice frees its slot, `core/payment/pay_payee.c`) is a separate payment-engine PR. Only T1.5's long run needs it (D-jcompact-13).

## 7. Sizes per 1,000 payments each (after this step alone)

Each member makes 1,000 payments, sent or received; the host routes 500 n.

| | Today | After step 1 |
|---|---|---|
| Member journal | 636 MB: stops at about 1,690 | 54 MB |
| Host journal, 4 members (2,000 routed) | 3.3 GB: stops at 649 routed | 91 MB |
| Host journal, 23 members (11,500 routed) | 19 GB: stops | 522 MB, below the soft limit |
| Host journal, 64 members (32,000 routed) | 53 GB: stops | 1.45 GB: **stops at about 23,600 routed** (about 740 payments a member); needs W2 |
| Start memory (member) | up to 1.03 GiB | about 62 MB |

## 8. Decisions

- `[OPTIONS] D-jstep1-1 The first step — the spec (journal.md 9.2, 9.3) has each record hold its P- or S-content; the code saves whole engine states — options:`
  - `drop the host-only arrays on a member (358 KB, host unchanged);`
  - `save only used slots (125 KB and 141 KB; struct-aware; exact only if unused slots are zero);`
  - `sparse whole snapshots (53 KB and 45 KB; generic; byte-exact);`
  - `XOR deltas (5.8 KB and 7.1 KB; chained) —`
  - `chose sparse whole snapshots: the smallest safe step that reaches thousands of payments, independent records, no struct knowledge, restore unchanged — revisit when a host needs more than about 23,000 routed payments before W2's compaction is built (then W1c's deltas, with keyframes and a writer self-check).`
- `[OPTIONS] D-jstep1-2 A writer self-check before every save — options: trust the encoder, or decode and compare before handing the save over — chose the self-check: a codec bug then stops the node before anything is saved or sent, instead of making a journal its own start refuses — revisit if it is measured to cost more than 1 ms a save.`
