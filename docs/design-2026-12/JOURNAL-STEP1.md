# Journal step 1: sparse snapshots, so a signet run can make thousands of payments

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Design note, 2026-12-17 (job jcompact, fix rounds 1 and 2 after review revjca and its re-check). **Proposed, for two SAFE reviews; reviewable and buildable alone.** Lane: **SAFE** (the journal). Docs only: nothing here changes code yet. The field numbers below are proposals, checked free on 2026-12-17, to be checked again by the code PR that takes them.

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

**The codec** (`core/gazpacho`, pure, no allocation). A sparse snapshot is, in this order, with nothing implied (revjca re-check H3, D-revjca-4):
1. `layout` (8 bytes): the layout tag of the struct it holds (below);
2. `size` (BigSize): the struct's length in bytes;
3. `runs` (BigSize): the number of runs that follow;
4. `runs` times: `skip` (BigSize, zero bytes), `len` (BigSize, at least 1), then `len` literal bytes;
5. `tail` (BigSize): the zero bytes after the last run, always present (0 when the last run ends the struct).

The caller passes the expected tag and `sizeof` of the struct it loads into. The decoder writes into a zeroed buffer of exactly that size, and returns `GZ_ERR_CORRUPT`, before writing a byte, for:
- a `layout` other than the expected tag;
- a `size` other than the expected `sizeof` (smaller or larger);
- a run, or the `tail`, that passes `size`;
- a `len` of 0;
- runs plus `tail` that do not end exactly at `size`;
- any byte left over after `tail`;
- a BigSize that is not minimally encoded.

So a record written by a binary with a different struct (grown, shrunk, or reordered at the same size) is refused at the start, fail closed, instead of decoding into a shifted layout. The whole-snapshot fields (channel field 6, payment field 4) keep today's guard: `fix(…, sizeof)` refuses any other length.

**How the layout tag is derived, so no struct change can forget it.** The tag is not a hand-raised constant.
- It is the first 8 bytes of SHA-256 over a canonical description of the struct: the target (`x86_64` or `aarch64`, pointer size, byte order), then for the struct and, recursively, every member struct and array: the member's name, type, offset, size and element count.
- `tools/gen-layout-tags.py` makes that description from clang's own record layout (`clang -Xclang -fdump-record-layouts`, over a small file that includes the two headers) and writes `core/gazpacho/include/gazpacho/layout_tags.h`: the two tags, and beside each `_Static_assert(sizeof(gz_che_persist_t) == 18200, …)` (and 129,272 for `gz_pay_persist_t`).
- **A size change** fails the build at once, on any compiler, until the header is regenerated (which changes the tag).
- **A change at the same size** (a member renamed, retyped, reordered, or an array resized against another) fails CI: a new check, `tools/check-layout-tags.py`, runs the generator in the gcc-13 and clang-18 jobs and fails when the committed header differs. It runs in PR CI whenever a file under `core/` changes, and in the merge queue.
- The generator is the only writer of the header, so the tag changes whenever the layout does and never otherwise. A struct change therefore also makes older sparse records refuse to load, as whole records of another size do today (D-jcompact-10): the change must carry a migration or accept the refusal, and that is decided in its own PR.

**Field order** (revjca re-check L6). `gz_rec_find` refuses fields that do not strictly ascend (`core/gazpacho/envelope.c:152`), so every writer emits fields in ascending order.

**Channel records** (the types `rec_type` gives in `core/node/chanpart.c`: `commit0`, S1 to S4, `local_secret`, `channel_status`): exactly one of
- field 6, the whole snapshot (as written today, still read);
- **new field 16**, the sparse snapshot.

Fields 2, 4, 8, 10, 12 and 14 are unchanged. A sparse record is written 2, 4, then 8 to 14 where present, **then 16 last**: field 16 does not take field 6's place. With W2-0 in the same PR (section 6), an S3 then ends with field 22 after field 16.

**Payment records** (`0x00060002` to `0x0006001c`, written by `pay_save_record`): exactly one of
- field 4, whole (still read);
- **new field 6**, sparse.

A sparse payment record is written field 2, then field 6 (field 4 absent), which ascends.

**Writing.** Always the sparse field from this step on, with the build's tag and `sizeof`. **Writer self-check:** before the save action is handed to the runner, the writer decodes what it encoded (through the same tag and length checks) and compares it with the snapshot. A mismatch is a bug (`gz_c_bug`): nothing is saved or sent, and the node stops (fail closed).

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
- **Struct layout:** the snapshots remain C structs as bytes (`JOURNAL-COMPACTION.md` D-jcompact-10). A whole record is refused at any other length; a sparse record carries its length and layout tag and is refused on either mismatch (section 3), which also catches a same-size reordering that today's whole records would accept. (The fix-round-1 text said sparse encoding "neither fixes nor worsens" this; without the length it would have removed the only guard: revjca re-check H3.)

## 5. Tests to write first

All of these fail before the change and pass after it.
- **T1.1 `sparse_codec` (unit).**
  - Round trips of random buffers, all-zero and all-nonzero buffers, and the two real structs.
  - Every malformed input refused `GZ_ERR_CORRUPT`: a run past the end, `len` 0, trailing bytes, a short fill.
- **T1.2 `chanpart_sparse_replay` (simulator).**
  - The same payment run journaled whole and sparse.
  - At every batch boundary, and after a cut at every byte of the tail, these are byte-identical between the two: each channel's restored `gz_che_persist_t`, the `gz_pay_persist_t`, the penalty table and `revoked_high`.
- **T1.3 Rule off (mutant list entries).** Each of these must fail T1.1, T1.2 or T1.6:
  - the decoder not zeroing its buffer first;
  - the writer self-check skipped while the encoder drops the last run;
  - the decoder's `size` check removed (T1.6 must fail);
  - the decoder's `layout` check removed (T1.6 must fail);
  - the `tail` end check removed (T1.1's short fill must fail).
- **T1.6 Another struct's record is refused (unit and simulator; revjca re-check H3).**
  - Codec: a valid encoding with `size` = `sizeof - 8`, and one with `sizeof + 8`, are refused `GZ_ERR_CORRUPT`, and the output buffer is untouched. So is one with the right size and a tag with one bit flipped.
  - Records: a journal whose newest S3 carries such a field 16, and one whose newest payment record carries such a field 6, are refused at the start (`GZ_ERR_CORRUPT`, no state loaded, no batch sent).
  - Tag: `tools/check-layout-tags.py` run on a copy of the header with one member of `gz_pay_persist_t` moved (same size) reports a mismatch; the tag of the real headers equals the committed one.
- **T1.4 Mixed journal.** A journal written before this step (whole snapshots), followed by sparse records from a later incarnation, loads.
- **T1.5 `program_resource_pay` ratchets** (rev300a D-rev300a-1).
  - Member at most 64 KB a payment; host at most 56 KB a routed payment. These fail today at 617 KB and 1,654 KB.
  - The long run (nightly, after LP-2) goes past 2,000 payments and stops at the member's penalty file (`409 not_live`, `chan-watch-full`), with all four channel ends exact to the sat.

## 6. Build plan

**One PR, three commits, SAFE lane** (the re-check allows W2-0 to join).
1. The codec, the layout tags (generator, header, CI check), T1.1 and T1.6's codec and tag parts.
2. The channel part's writers and loaders, T1.2 to T1.5, T1.6's record part, and `spec/journal.md` 9.2 and 9.3.
3. W2-0 (`JOURNAL-COMPACTION.md` 4.2): S3 writes field 22, the counterparty's secret for the revoked number, after field 16; checked at load against the snapshot's `their_last_secret`; T2.0 and its rule-off; `spec/journal.md` 9.2.

**Gates:** the SAFE lane's, with mutants of `save_batch`, `load_batch`, `pay_save_record`, `load_pay`, the codec and the field-22 check.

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
- `[CRITICAL] D-jstep1-3 A sparse snapshot carries its length and a layout tag, refused on any mismatch (revjca re-check H3, D-revjca-4) — today whole fields are refused at any other length; a sparse decoder filling a zeroed buffer would silently accept a smaller struct's record into a shifted layout — options: length only; length plus a hand-raised version constant; length plus a tag hashed from the compiler's record layout — chose length plus the generated tag, with a sizeof static assert that fails the build and a CI check that fails on any same-size change, so no struct change can forget it; fail closed at load — revisit when the versioned snapshot encoding (D-jcompact-10) replaces the raw structs, or if clang's layout dump changes format (then the generator, not the rule, changes).`
- `[OPTIONS] D-jstep1-2 A writer self-check before every save — options: trust the encoder, or decode and compare before handing the save over — chose the self-check: a codec bug then stops the node before anything is saved or sent, instead of making a journal its own start refuses — revisit if it is measured to cost more than 1 ms a save.`
