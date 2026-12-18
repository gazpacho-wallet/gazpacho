# Journal step 1: sparse snapshots, so a signet run can make thousands of payments

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Design note, 2026-12-17 (job jcompact, fix rounds 1 to 4 after review revjca, its three re-checks, and PR #308's prior-art verdict). **Proposed, for two SAFE reviews; reviewable and buildable alone.** Lane: **SAFE** (the journal). Docs only: nothing here changes code yet. The field numbers below are proposals, checked free on 2026-12-17, to be checked again by the code PR that takes them.

This note is the first step of `JOURNAL-COMPACTION.md` (W1 there), split out so it can be reviewed and built without the rest. It is a **stop-gap, kept as small as possible**: PR #308 (`STORAGE-PRIOR-ART.md`) finds that no other Lightning store saves whole payment states, and that the lasting fix is typed per-payment records and a versioned encoding. Step 1 is built for urgency and low cost, not for reuse; section 8 says which of its parts are later thrown away. It needs nothing from that note, and that note's later steps work with or without it.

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
- *Deltas:* 9 and 6 times smaller again, but every record depends on the one before. One writer bug (a base not reset, a base advanced for a step later rolled back) becomes a digest mismatch and a refused start (revjca M1). Not taken: W1c is dropped (PR #308, D-storeprior-3); per-payment records and compaction give the same reach without chaining records.

**[P] Sparse whole snapshots** (D-jstep1-1). It is the smallest safe step that reaches thousands of payments. A member channel reaches its penalty file's 2,048 payments first, with a journal of about 110 MB. A host routes about 23,600 payments before its hard limit: for example a 4-member factory at about 11,800 payments a member, or a 23-member one at about 2,000.

## 3. The format [P]

**The codec** (`core/gazpacho`, pure, no allocation). A sparse snapshot is, in this order, with nothing implied (revjca re-check H3, D-revjca-4):
1. `layout` (8 bytes): the layout tag of the struct it holds (below);
2. `size` (BigSize): the struct's length in bytes;
3. `runs` (BigSize): the number of runs that follow;
4. `runs` times: `skip` (BigSize, zero bytes), `len` (BigSize, at least 1), then `len` literal bytes;
5. `tail` (BigSize): the zero bytes after the last run, always present (0 when the last run ends the struct).

The caller passes the expected tag and `sizeof` of the struct it loads into. The decoder writes into a zeroed buffer of exactly that size, and refuses before writing a byte. It returns two different statuses, because they need different remedies (revjca re-check 2, M5; D-jstep1-5):

**`GZ_ERR_VERSION` (new status), "written by another version":**
- a `layout` other than the expected tag;
- a `size` other than the expected `sizeof` (smaller or larger).

**`GZ_ERR_CORRUPT`, for a malformed encoding:**
- a run, or the `tail`, that passes `size`;
- a `len` of 0;
- runs plus `tail` that do not end exactly at `size`;
- any byte left over after `tail`;
- a BigSize that is not minimally encoded.

So a record written by a binary with a different struct (grown, shrunk, or reordered at the same size) is refused at the start, fail closed, instead of decoding into a shifted layout. **Whole records too** (revjca re-check 3, M6; D-jstep1-7). The whole-snapshot fields (channel field 6, payment field 4) are still read with `fix(…, sizeof)`, but a field of any other length now returns **`GZ_ERR_VERSION`**, not `GZ_ERR_CORRUPT` (today `chanpart.c:868` and `1734`). The record is sealed (AEAD), so a wrong length cannot be disk damage: only another build writes it. This matters because `load_batch` decodes every record, and every signet journal today is whole records until W2 rewrites it. Without it, the first struct change after step 1 (W1h, W2p or any other) would stop every existing wallet as corrupt and steer it to a restore.
- Whole records carry no tag. They are read as having **the base tag**: the tag of the struct as it is when step 1 merges, which `layout_tags.h` keeps as a named constant beside the current one. (A same-size change made before step 1 cannot be detected in whole records; none is known, and #285's change altered the size.)

**What a person sees on `GZ_ERR_VERSION`.** It is not corruption: `journal.md` 5 step 4's remedy for corruption is a restore, which would mean a new epoch and every channel on the restored path (CN-9). So:
- **where it stops** (revjca re-check 3, L9): records are decoded at `journal.md` 5 step 7, after step 5 has written the start counter and the incarnation entry. Those two writes happen as at any start, and are harmless: an older binary reads them, and an incarnation consumed without a save is allowed (`journal.md` 5 step 5). Nothing else is written, sent or renamed: no batch, no restore marker, no new epoch, no change to the mark file, guard, watch bundle or penalty file, no compaction;
- **what it says** (L8; D-jstep1-8): the journal was written by another version of Gazpacho, the version used before still opens it, and nothing is lost. It shows the layout tag found and this build's tag (each release's notes list its tags), so support can tell which release wrote it. It does **not** name the program version: the incarnation entry holds only `clock_ms` (`journal.md` 3.1, a fixed 65 bytes), and step 1 adds no record for it;
- it never offers or starts a restore. Going back to the older binary works, because that binary still matches the old tag;
- the local API reports it as its own start state (`version_mismatch`), not as `corrupt`.
- A bit flipped in a tag cannot come from the disk: the record is sealed (AEAD), so a damaged record fails its tag before decoding. A tag mismatch is therefore always another build.

**How the layout tag is derived, so no struct change can forget it** (revjca re-check 2, M4; D-jstep1-4). The tag is not a hand-raised constant, and it hashes **only what changes the bytes' meaning**.
- **The leaves.** Flatten the struct recursively (member structs and arrays expanded) into its leaves. Each leaf is: its offset, its size, its element count, and its scalar class: unsigned integer of n bytes, signed integer of n bytes, or byte array. Padding is not a leaf.
- **The tag** is the first 8 bytes of SHA-256 over `sizeof` and the leaves in offset order. **No member names, no type spellings, no target.** A rename (`seq` to `batch_seq`), or `uint64_t` spelt `unsigned long long`, leaves the tag unchanged. A journal therefore moves between x86_64 and aarch64 builds as it does today, because their layouts are the same.
- **The generator.** `tools/gen-layout-tags.py` reads the leaves from clang's own record layout (`clang -Xclang -fdump-record-layouts`, over a small file that includes the two headers). It writes `core/gazpacho/include/gazpacho/layout_tags.h` with the two tags and, beside each:
  - `_Static_assert(sizeof(gz_che_persist_t) == 18200, …)` (and 129,272 for `gz_pay_persist_t`);
  - **one `_Static_assert(offsetof(…) == …)` and one `sizeof` assert for every leaf** (a leaf inside an array asserted at its first element and its count).
- **Every platform is covered at build time.** A compiler or platform whose layout differs (a 32-bit target where `uint64_t` aligns to 4, an ABI that pads differently) fails to build, never at a person's start. The tag only stays valid where every assert holds.
- **A change in the code** to a leaf's offset or size fails the build until the header is regenerated, which changes the tag. A new member that fits in padding at the same size changes the leaf list: `tools/check-layout-tags.py` runs the generator in the gcc-13 and clang-18 jobs and fails when the committed header differs. It runs in PR CI whenever a file under `core/` changes, and in the merge queue.
- **A tag change needs a migration or an owner decision** (M5). `check-layout-tags.py` refuses a PR whose tag differs from `main`'s unless the same PR either:
  - adds a decoder for the old tag (old layout to new struct, with its own round-trip test). When the old tag is the base tag, the same decoder also reads whole records of the base size (M6), tested on a journal of whole records; or
  - carries the label `layout-break` with a linked owner decision that accepts "older journals stop with `version_mismatch` until a migration exists".
- The generator is the only writer of the header, so the tag changes exactly when the bytes' meaning does.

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
- Fields 18 and 20 (channel), and 8 and 10 (payment), were left for W1c's deltas. W1c is dropped (PR #308); they stay unused.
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
  - a `size` or `layout` mismatch returned as `GZ_ERR_CORRUPT` (T1.6 must fail on the status and on the restore marker);
  - a whole field 6 or 4 of the wrong length returned as `GZ_ERR_CORRUPT`, as today (T1.6's whole-record case must fail);
  - the `tail` end check removed (T1.1's short fill must fail).
- **T1.6 Another struct's record is refused (unit and simulator; revjca re-check H3).**
  - Codec: a valid encoding with `size` = `sizeof - 8`, and one with `sizeof + 8`, are refused **`GZ_ERR_VERSION`** (not `GZ_ERR_CORRUPT`), and the output buffer is untouched. So is one with the right size and a tag with one bit flipped. A malformed run is still `GZ_ERR_CORRUPT`.
  - Records: a journal whose newest S3 carries such a field 16, and one whose newest payment record carries such a field 6, stop the start with `version_mismatch`: no state loaded, no batch sent, **no restore marker, no new epoch; the journal differs from before only by the start counter and one incarnation entry with its sync mark (L9), and the mark file, guard, watch bundle and penalty file are byte-identical before and after**.
  - Whole records (M6): a journal of whole records only (as every journal today), loaded by a build whose `gz_pay_persist_t` is 8 bytes larger, stops with `version_mismatch` and the same files untouched; the same for a whole S3 field 6 of `sizeof - 8`. Neither is `GZ_ERR_CORRUPT`. The same journal then opens with the binary whose tag matches.
  - Tag, unchanged where the bytes mean the same (M4): renaming a member of `gz_pay_persist_t`, and respelling a `uint64_t` member as `unsigned long long`, leave the generated tag equal.
  - Tag, changed where they do not: moving one member (same size) changes the tag, and `check-layout-tags.py` then fails, and passes only with an old-tag decoder or the `layout-break` label.
  - Build: a copy of the header with one leaf's `offsetof` assert off by 8 fails to compile.
- **T1.4 Mixed journal.** A journal written before this step (whole snapshots), followed by sparse records from a later incarnation, loads.
- **T1.5 `program_resource_pay` ratchets** (rev300a D-rev300a-1).
  - Member at most 64 KB a payment; host at most 56 KB a routed payment. These fail today at 617 KB and 1,654 KB.
  - The long run (nightly; LP-2 is built, #304) goes past 2,000 payments and stops at the member's penalty file (`409 not_live`, `chan-watch-full`), with all four channel ends exact to the sat.

## 6. Build plan

**One PR, three commits, SAFE lane** (the re-check allows W2-0 to join).
1. The codec, `GZ_ERR_VERSION`, the layout tags (generator, header with its offset asserts, CI check), T1.1 and T1.6's codec, tag and build parts.
2. The channel part's writers and loaders, the start's `version_mismatch` path, T1.2 to T1.5, T1.6's record part, `spec/journal.md` 5 (the new start outcome, and where it stops), 9.2 and 9.3, and `spec/local-api.md` (the start state `version_mismatch`).
3. W2-0 (`JOURNAL-COMPACTION.md` 4.2): S3 writes field 22, the counterparty's secret for the revoked number, after field 16; checked at load against the snapshot's `their_last_secret`; T2.0 and its rule-off; `spec/journal.md` 9.2.

**Gates:** the SAFE lane's, with mutants of `save_batch`, `load_batch`, `pay_save_record`, `load_pay`, the codec and the field-22 check.

**Not in step 1, on purpose:** the H22 counter record, per-payment records, a versioned encoding and any delta. They are later steps (`JOURNAL-COMPACTION.md` 0), and keeping them out keeps this PR small.

**LP-2** (a paid or expired invoice's slot is freed for a new invoice, `core/payment/pay_payee.c`) was a separate payment-engine PR, now merged as #304 (`payment.md` PM-3a). Only T1.5's long run needed it (D-jcompact-13, closed).

## 7. Sizes per 1,000 payments each (after this step alone)

Each member makes 1,000 payments, sent or received; the host routes 500 n.

| | Today | After step 1 |
|---|---|---|
| Member journal | 636 MB: stops at about 1,690 | 54 MB |
| Host journal, 4 members (2,000 routed) | 3.3 GB: stops at 649 routed | 91 MB |
| Host journal, 23 members (11,500 routed) | 19 GB: stops | 522 MB, below the soft limit |
| Host journal, 64 members (32,000 routed) | 53 GB: stops | 1.45 GB: **stops at about 23,600 routed** (about 740 payments a member); needs W2 |
| Start memory (member) | up to 1.03 GiB | about 62 MB |

## 8. What of step 1 is later thrown away

Step 1 is a stop-gap (PR #308, D-storeprior-2). When the later steps land (`JOURNAL-COMPACTION.md` 0):

| Part | Fate |
|---|---|
| W2-0, S3 field 22 (the CH-19 secret) | **Kept.** Compaction and the per-payment records both need it as a field |
| `GZ_ERR_VERSION` and the `version_mismatch` start outcome | **Kept.** The versioned encoding refuses an unknown version the same way |
| The sparse writer (channel field 16, payment field 6) | **Replaced.** Per-payment records replace the payment snapshot; the versioned encoding replaces the channel snapshot. The writer is then deleted |
| The sparse decoder, the layout tags, `gen-layout-tags.py`, `check-layout-tags.py` | **Read-only legacy.** Needed only to read journals written before the versioned encoding, and only until a compaction has rewritten them. Deleted after the owner decides that such journals need no longer open (D-jcompact-10) |
| T1.1 to T1.6 | T1.1, T1.4 and T1.6 stay while the decoder stays; T1.2's replay becomes the versioned encoding's replay; T1.5's ratchets stay and tighten |

About two thirds of step 1's code is therefore temporary. That is accepted: it is small (a pure codec of about 150 lines, two call sites, a generator), and without it the host stops at 649 routed payments until compaction lands. Fixing only the H22 counter would leave the host at about 1,800 (PR #308).

## 9. Decisions

- `[OPTIONS] D-jstep1-1 The first step — the spec (journal.md 9.2, 9.3) has each record hold its P- or S-content; the code saves whole engine states — options:`
  - `drop the host-only arrays on a member (358 KB, host unchanged);`
  - `save only used slots (125 KB and 141 KB; struct-aware; exact only if unused slots are zero);`
  - `sparse whole snapshots (53 KB and 45 KB; generic; byte-exact);`
  - `XOR deltas (5.8 KB and 7.1 KB; chained) —`
  - `chose sparse whole snapshots: the smallest safe step that reaches thousands of payments, independent records, no struct knowledge, restore unchanged — revisit when a host needs more than about 23,000 routed payments before W2's compaction is built (then the H22 counter record and compaction come first; deltas are dropped).`
- `[CRITICAL] D-jstep1-3 A sparse snapshot carries its length and a layout tag, refused on any mismatch (revjca re-check H3, D-revjca-4) — today whole fields are refused at any other length; a sparse decoder filling a zeroed buffer would silently accept a smaller struct's record into a shifted layout — options: length only; length plus a hand-raised version constant; length plus a tag hashed from the compiler's record layout — chose length plus the generated tag, with a sizeof static assert that fails the build and a CI check that fails on any same-size change, so no struct change can forget it; fail closed at load — revisit when the versioned snapshot encoding (D-jcompact-10) replaces the raw structs, or if clang's layout dump changes format (then the generator, not the rule, changes).`
- `[OPTIONS] D-jstep1-4 What the layout tag hashes (revjca re-check 2 M4, D-revjca-5) — options: the full clang dump with names, type spellings and target; leaf offsets, sizes, counts and scalar classes only — chose the leaves only, plus an offsetof and sizeof static assert for every leaf: the tag changes exactly when the bytes' meaning does, a rename changes nothing, journals still move between x86_64 and aarch64, and any platform whose layout differs fails at build, never at a start — revisit when the versioned encoding replaces the raw structs.`
- `[CRITICAL] D-jstep1-5 A layout mismatch is not corruption (revjca re-check 2 M5, D-revjca-6) — journal.md 5: corruption is remedied by a restore — options: GZ_ERR_CORRUPT; a distinct GZ_ERR_VERSION that stops the start without touching any file or offering a restore — chose the distinct status, the version_mismatch start outcome, and a CI rule that a tag change needs an old-tag decoder or a labelled owner decision — revisit when journals migrate automatically (the versioned encoding).`
- `[OPTIONS] D-jstep1-6 Step 1 is a stop-gap (PR #308) — options: skip step 1 and go straight to per-payment records; build step 1 now; fix only the H22 counter (host about 1,800 routed) — chose step 1 now, as small as possible, with what is thrown away stated (section 8): it lifts the host from 649 to about 23,600 routed payments at low cost while the lasting steps are built — revisit if per-payment records turn out to be ready before step 1 merges.`
- `[DEVIATION] D-jstep1-7 A whole record of the wrong length is a version mismatch (revjca re-check 3 M6, D-revjca-7) — today fix(…, sizeof) reports corruption, whose remedy is a restore — options: keep corrupt; GZ_ERR_VERSION as for sparse — chose GZ_ERR_VERSION: the AEAD rules out disk damage, and whole records read as the base tag, so an old-layout decoder covers them — revisit when WV migrates every journal.`
- `[OPTIONS] D-jstep1-8 Naming the version that wrote a journal (revjca re-check 3 L8) — the incarnation entry holds only clock_ms — options: an odd Node record program_version written at each start; show the found and expected layout tags only — chose the tags only: no new record in step 1, and release notes map tags to releases — revisit if support needs the version itself (then the odd record, a FAST change).`
- `[OPTIONS] D-jstep1-2 A writer self-check before every save — options: trust the encoder, or decode and compare before handing the save over — chose the self-check: a codec bug then stops the node before anything is saved or sent, instead of making a journal its own start refuses — revisit if it is measured to cost more than 1 ms a save.`
