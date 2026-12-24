# The storage journal, first cut

Specification draft 4, 2026-12-03. **Draft 4 adds the record `payout_index` and notes a snapshot rollback for the signing checks (section "Changes in draft 4"); it is not itself reviewed.** Draft 3, 2026-11-12. Draft 3 folds in `spec/storage-encryption.md` draft 3: from the first build every file is encrypted (owner decision 13), so the header, the entry framing, the limits and the guard file below are storage's, and a mark file holds the journal's high-water mark. The write, sync, mark and confirm rules, the order rules, the torn-tail rule and the restore rules are unchanged. Draft 2 corrected draft 1 after the third, joint review of the five Slice 1 specifications (`docs/reviews/spec-review-3.md`), which found its torn-tail rule and its restore section wrong. Neither draft 2 nor draft 3 has itself been reviewed. The file-based journal that slice 1 needs (`docs/SLICES.md`: "A file-based journal"). It implements the storage side of the runner contract in `core/gazpacho/include/gazpacho/runner.h`. Items marked **(open)** are listed at the end. Draft 1's "(prov.)" marks are gone: `safety-rule.md` and `signing-round.md` draft 4 settle them.

## Changes, 2026-12-24: CE-2, the host's rung signatures journaled; M-1, no release without its ladder (job ce2)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane; not itself reviewed. `release_ladder` (9.2a) gains field **18**, a covered payment's host rung signatures and the cover key (`channel.md` 5.5a, CE-2); field 18 was unused on `main` and every open branch on 2026-12-24 (#376 numbers no field of this record). 9.2a gains rule 5 (M-1 of J-1's read): a release a ladder must cover no longer loads without it, and CN-18's keep is told by the channel record's new flag bit **`0x80`** (`GZ_CHE_REC_KEPT`, unused on `main` and every open branch on 2026-12-24). No type, layout tag or anchoring rule changes; no lock changes.

## Changes, 2026-12-23: the release journaled, J-1 (claim safety; job j1)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane; not itself reviewed. Builds piece **J-1** of `docs/design-2026-12/CLAIM-SAFETY.md` 9.7 ("records for the ladder, the seal and the acknowledgements, saved before what they cover is sent; added to `gz_journal_type_known`"), the journal half of release gate G2 (`docs/MILESTONE-PLAN.md` 4). New Channel record **`release_ladder` (`0x00050020`)**, anchored, written by the member in the batch that releases a payment, immediately before that batch's channel record, whose flags then carry the new bit `0x40` ("a ladder precedes", `GZ_CHE_REC_J1`). Rules, fields and checks: new section 9.2a; vector J7 (section 11). `0x00050020` is the number #376's tentative release-gates spec gives this same record; it was unused on `main` and on every other open branch on 2026-12-23 (D-j1-1). The code adds it to `gz_journal_type_known`; a journal holding it, opened by an older binary, stops with `unknown_record` (closed; that downgrade is unsupported). No field of an older record, no layout tag, no anchoring rule and no lock changes: `UNPROTECTED_MAX`, S-A, `design2` = 0, S-B, S-C and the signer's purpose table stay as they are, and nothing here lifts the balance gate.

## Changes, 2026-12-18: sparse snapshots and the version mismatch (journal step 1)

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. SAFE lane (the journal). Source: `docs/design-2026-12/JOURNAL-STEP1.md` (PR #302, accepted at 1dd0a08d). A channel record (9.2, `commit0` to `channel_status`) and a payment record (9.2, 9.3) still hold their engine's whole state, but from this step on as a **sparse snapshot**: its zero bytes skipped, with the struct's layout tag and length (new section 9.5; numbered 9.4 before main's solo-tree 9.4 was merged). New channel field **16** and payment field **6** (even); the whole fields 6 and 4 are still read, and a journal may mix the two. A record of another layout or length is **not corruption** but a record another version of Gazpacho wrote: the start stops with the new outcome **`version_mismatch`** (section 5 step 7), found before anything the journal feeds is written, and the version that wrote the journal still opens it. A whole field of any length but the struct's is now that outcome too, not `GZ_ERR_CORRUPT`. What is saved and when is unchanged: the batches, their order, the anchoring, the number of syncs. An older binary opening a journal with field 16 or 6 refuses the record at its start as `GZ_ERR_CORRUPT` (its whole field is missing), which is closed; that downgrade is unsupported, and its "corrupt" is not one: **do not restore** (a restore costs a new epoch and the restored path's channels, `channel.md` CN-9); run this version again (review A of #315, L5). Fields 16 (channel) and 6 (payment) were free on main and every open branch on 2026-12-18. **W2-0** (`docs/design-2026-12/JOURNAL-COMPACTION.md` 4.2, in the same change): `revocation_in` (S3) gains field **22**, the counterparty's per-commitment secret for the revoked number n (field 8), the one its revocation carried, so CH-19's `(n, secret)` entry is a field of its own and not only inside the snapshot. Both sides write it (a member the host's secret, the host the member's). It is written last, after field 16, and checked at load against the same record's snapshot (`their_last_secret`, and its `other_revoked` equal to field 8's n): a mismatch, or a length other than 32, is `GZ_ERR_CORRUPT`; the writer checks the same before the save is handed over. A whole S3 (written before W2-0) has no field 22 and still loads; a sparse S3 without it, or field 22 on any record but S3, is `GZ_ERR_CORRUPT`. Field 22 is even. Channel and payment records follow "it's OK to be odd" from this step on: an even field the reader does not know is `GZ_ERR_VERSION` (D-jstep1-16). Before this step they did not (only fields were looked up), so a binary older than step 1 does not refuse field 22 for being even: it refuses every step-1 record because its whole field (6 or 4) is missing (review B of #315, M5). It was free on main and every open branch on 2026-12-18.

## Changes, 2026-12-17: the solo tree's records and backups (job solospec)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane; not itself reviewed; the code is not yet built (`docs/design-2026-12/SOLO-TREE.md` 6, pieces solo-1 to solo-4). New section **9.4**: `tree_profile` builder version **3** for a solo-tree factory (`terms.md` 4.2b), what `payouts_held`, `channel_index`, `channel_open` and the bundle hold for it, and what every backup copy carries. No new field number in an existing record. **Update 2026-12-17 (owner question 7 decided, rule (iv)):** one new Member record, **`0x0007002e` `payout_hold`** (9.1), the held payout's contest history, the holder's highest rate, the highest automatic fee signed (H) and the highest confirmed choice; `exit_spend` field 2 gains value 5. `gz_journal_type_known` gains `0x0007002e` in solo-4, or a restart fails `unknown_record`.

## Changes, 2026-12-15: `round_ended`'s blamed participants as a set (Slice 2b, piece 1)

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. SAFE lane (the journal). Source: `docs/design-2026-12/SIGNING-64.md` 7.1 and 7.6 (reviewed in #246). The host's `round_ended` field 8, the blamed participants, was a `u32` with bit j for participant j. It is now a participant set of 256 bits, in one of two forms. While no blamed participant is at or above 32, the field is the old `u32`, byte for byte, so every journal written so far, and every journal of 32 participants or fewer, keeps its bytes. Otherwise it is 32 bytes: participant j at byte j / 8, bit j mod 8, the layout of `exit_plan`'s owed bitmap. A start reads either form. Any other length fails the start (`GZ_ERR_CORRUPT`), and so does a 32-byte form with no member at or above 32, which the engine never writes. An older binary opening a journal with the 32-byte form refuses the record, which fails closed; that downgrade is unsupported. No record type or field number changes.

## Changes, 2026-12-12: the channel index reserved before use (SL2-B9 spec pass)

Built on tentative owner decisions (2026-12-07); not itself reviewed; SAFE lane (keys). Source: `docs/notes/d2-open.md` 4.1 (planning review sl2b9plan, M-1). New Channel record **`channel_index` (`0x0005001c`)**: the channel index c, reserved before any key of it is derived. The member saves it in its `round_signed` batch, the host in the batch that saves the tier result. It is never reused and is retired with a failed attempt. `channel_open` is saved later, once both openings are known, and gains the funding outpoint. `commit0` (S5) is saved before `funding_signed`. `0x0005001c` was free on main and every open branch on 2026-12-12. `0x0005001a` is skipped: it is the first-unknown sentinel of `tests/journal/test_journal_edges.c`. The code adds `0x0005001c` to `gz_journal_type_known` (`ports/storage/journal.c`). A journal holding it, opened by an older binary, fails to load with `unknown_record`, which is closed; that downgrade is unsupported. **Fix round 1 of #243** (2026-12-13; reviews revbsa and revbsb): one allocator under concurrency (revbsb M-1); retired only at Dead (revbsa M-2); field 20, the depth (revbsb M-2); reuse keyed on (`channel_id`, `round_id`) (revbsa L-3); `commit0` anchored by the channel engine (revbsa L-5); the order rule keyed on `channel_open`'s funding-outpoint field (revbsa L-7).

## Changes, 2026-12-12: automatic spends recorded under the absolute fee cap (B0-10)

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed. SAFE lane. Register rows 234 and 239 (`local-api.md` 19.2).

- **New Exit record `0x0007002c` `exit_spend`** (9.1): each automatic spend of an exit engine (a tree step, a design-2 payout, a W2 fee bump, a host sweep) with its txid, amount, fee, the cap and the verdict, saved before its first broadcast, or alone when the cap refuses it (a bump or a sweep only: a step's or a payout's fee was fixed at signing, so the cap never refuses it; review revfcb M-1). The activity ledger's entry is written from it in the same batch.
- **`chan_spend` field 9** (odd, so a reader that predates it passes over it): each penalty as the cap judged it.

## Changes, 2026-12-12: the builder version of a rule-1 factory (B0-3, #234 fix round 1)

Built on tentative owner decisions (OD-16, 2026-12-07); not itself reviewed. SAFE lane. `tree_profile` field 10, the builder's version, is 2 for a factory whose saved proposal names spare rule 1 (`terms.md` 4.2a), and 1 otherwise. A version above the software's own is refused with "this factory needs newer software", writing nothing (D-b03spec-10). No new record or field number.

## Changes, 2026-12-10: the channel part's two records of its own (SL2-E2b)

- **Registry rows for `chan_spend` (`0x00050016`) and `payment_state` (`0x00060010`).** The channel part (`core/node/chanpart.c`) has written both since SL2-E2b, and the reader knows them, but 9.2 had no rows for them. They are added as written: `chan_spend` is anchored and saved before the broadcast it records (register row 234); `payment_state` is a payment-engine batch with none of P1 to P7, not anchored. No number changes; neither code was used by anything else (C365).

## Changes, 2026-12-09: `funding_status` field numbers (C428)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. Two branches each gave `funding_status` field 42 a meaning: `why` (the hostile suite's `fund_late`, merged first) and the member's profile (piece C4). Field 42 stays `why`; the profile moves to the next even field free on every branch.

| Change | Where |
|---|---|
| `funding_status` field 44: the profile the zero-balance gate derived at the ack (`u8`: 1 INTERIM, 2 design 2), on a member's first status only; it was 42 before C428, never on a released build. No two fields of one record type share a number: `tools/check-field-numbers.py`, test `journal_fields_unique` | 9 |

## Changes, 2026-12-09: the cooperative close (`close.md`)

**Built on tentative owner decisions (2026-12-07) and decision register row 252; not itself reviewed.** A marked, dated exception to the frozen proto specs (D2B-19). SAFE lane (the journal).

| Change | Where |
|---|---|
| New Exit records `0x00070026` `close_plan` (host) and `0x00070028` `close_status` (both); new Local API record `0x000d0028` `close_approval` (member) | 9.1 |
| `exposure` and `round_signed` under purpose 4: the close in place of the tree and the funding transaction | 9.1, round records |
| Numbering fix (coordinator decision C435): `close_plan` is `0x00070026` and `close_status` `0x00070028` (draft 2's `0x00070022` and `0x00070024` belong to others: #181's `exit_hold`, and main's journal test's unused type); `close_approval` is `0x000d0028` | 9.1 |
| `exit_ended` `ended_how` 6 `all_signed_close` written at the close's burial, with the member's amount | 9.1 |
| New Exit record `0x0007002a` `close_basis` (both; the node's own, beside `exit_live` or `exit_hold`): what a party holds of a Live factory for its close, since the lobby and the creation round leave memory | 9.1 |

## Changes, 2026-12-08: the signer's tree inputs (Slice 1.5, P5 build step 5; TENTATIVE)

**Tentative**: the coordinator's decision of 2026-12-08, pending the owner's answer. Not reviewed.

| Change | Where |
|---|---|
| New Exit record `exit_hold` (`0x00070024`; first `0x0007001a`, renumbered because the design-2 spec #167 gives that code to `payouts_held`, and `0x00070020` and `0x00070022` are taken by `exit_live` and an unknown-type test on open branches), host only: the build inputs of the factory's tree, from which the signer rebuilds and holds it again at every start (`spec/exit.md` 6.8, "The signer's tree after a start"); saved when the check before funding passes, ahead of the funding's signature (second review of #181, M1) | 9.1 |

## Changes, 2026-12-08: the activity ledger (ledger edit)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed.

| Change | Where |
|---|---|
| The field numbers of `activity_entry` (`0x000d0012`), saved in the same save as the act it describes; one entry per act, by its key | 9.1 |

## Changes, 2026-12-08: records that can hold design-2 outcomes (DESIGN-2-BUILD S4)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. **A marked, dated exception to the frozen proto specs (2026-12-08):** the owner keeps `spec/` as the proto specs while a new set is written; whether design 2's edits go here or only into the new set is open (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19), and this pass follows the note's recommendation to edit `spec/`, which governs the code, and carry each edit into the new set.

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| New member record `payouts_held` (`0x0007001a`): every payout of the payout path, the distribution transaction, their anchor-only children and the leaf transaction; part of row 151's independent copy | 9.1 | JR-1 |
| `tree_profile` value 2 now reachable | 9 | JR-2 |
| `exit_step` gains kinds `payout` and `distribution` | 9.1 | JR-3 |
| `exit_ended.ended_how` an enumeration, values 1 to 15, extending Slice 1.5's 1 to 5 (`spec/exit.md` 6.8) | 9.1 | JR-4 |
| Fix round 1 (revd2sa M1): `payouts_held` is saved in the member's round-outcome batch, before `round_ack`, as `spec/exit.md` 3.3 requires; C11's batch only re-checks it | 9.1 | JR-1 |

- [DEVIATION] `ended_how` numbering — DESIGN-2-BUILD JR-4 numbers 1 `closed_coop` to 10 `mixed` — `spec/exit.md` 6.8 and the code already use 1 to 5 — options: renumber, or keep 1 to 5 and add 6 to 15 with `local-api.md` 16.1's names (`all_signed_close`, `moved`, `void_funding` for the note's `closed_coop`, `rotated`, `funding_void`) — chose the second: a renumbering would misread journals Slice 1.5 already wrote — revisit never (revd2sa N1).
- [UNCLEAR] When `payouts_held` is written — DESIGN-2-BUILD JR-1 and EX-6 say "the batch that makes the factory live (C11)"; its own 2.5 (`core/node`), piece G2 and `spec/exit.md` 3.3 say before `round_ack` — options: C11, or the round-outcome batch before the ack — chose before the ack, which the other three require and which fails closed (no ack without the payouts durable) — revisit never (revd2sa M1).
| New host records `force_plan` (`0x0007001c`) and `end_loss` (`0x0007001e`) | 9.1 | JR-5, JR-6 |

## Changes, 2026-12-06: the host's recovery (Slice 1.5, P5)

Not itself reviewed. From the P5 design and `spec/exit.md` 6.8 ("The host's recovery in the program").

| Change | Where |
|---|---|
| New Exit records, numbered in order: `exit_destination` (`0x00070014`), `exit_release` (`0x00070016`), `exit_dest_returned` (`0x00070018`), host only | 9.1 |
| New fields: `exit_plan` 18 (the derived profile) and 20 (the channel outputs' host-leaf heights), `exit_started` 8 (the sweeps' rate), `exit_sweep_done` 8 (`fee_refused`), all host only; values `exit_started` reason 4 `host_auto` and `exit_sweep_done` how 4 `held_below_floor` | 9.1, `spec/exit.md` 6.8 |
| The one-batch `exit_started` + `exit_ended` of a plan that never started; never an end without a start | 9.1 |
| `review_id_spent` written from Slice 1.5, for the host's recover preview | 9.1 |

## Changes in draft 4 (2026-12-03): the signing checks

Not itself reviewed.

| Change | Where |
|---|---|
| Record `payout_index` (`0x0001001e`), the lobby's payout index and script, saved before the first `ready` carrying it | 9.1 |
| A snapshot rollback can roll back C7's exposure records | 13, point 10 |
| `round_proposal` is not compacted while its factory is live or a check reads it (the zero-balance gate) | 9, 13 point 2 |
| Last round of #138: the history of who has seen a payout script is kept while its index can be reused, else a duplicate claim is a retirement; guard format 2 in `storage-encryption.md` 10.1 | 8.3, 9.1, 13 point 2 |
| Second confirmation of #138: guard field `payout_high`; record `payout_claims_cleared` (`0x00040010`); field 8 covers both retirement cases; `ready_sent` keeps `unready` reason 4 | 8.3, 9, 9.1 |
| Reviews of #138: record `watch_dropped` (`0x00010020`), saved in one batch with the `leave` it causes; record `tree_profile` (`0x00030008`), the gate's profile and builder pin at C11; `round_ended` outcome funded-not-live; `payout_index` freed only once its seat is closed, saved with the receive counter; lobby records kept while an exposure record of the lobby is not archived; record 52 renumbered 64 | 9, 9.1, 13 point 2 |
| Re-reviews of #137, round 4: `funding_status` field 40 (the tree digest acked) and member state 9 (dropped under the watch budget) | 9 |
| The hostile suite's `fund_late` (built on tentative owner decisions, 2026-12-07; to be compared with the owner's final answers): `funding_status` member state 10, funded, not live (`safety-rule.md` section 2, C11), with field 42, why (`u8`: 1 not held, 2 left, 3 late), on state 10 only and required there; a member's late Live is saved state 8, live late; `round_ended` outcome 6, funded, not live | 9 |
| Reviews of #141, round 2: record `exposure_archived` (`0x00020010`), a watch-budget drop's archive of the lobby's Abandoned attempts, per attempt, in the drop's batch | 9, 13 point 2 |

## Changes, 2026-11-17: BD, the seat's factory key

**Naming.** BD is the binding decision of 2026-11-17, and BD1 to BD6 are its rules. The binding check called them K1 and K1-1 to K1-6; they were renamed so as not to clash with K1 of `docs/DECISIONS-WITHOUT-OWNER.md` (the chain lag limits) or with the journal's vectors J1 to J6.

**Not itself reviewed.** Follows `messages.md` 6.4 as amended for BD (`docs/notes/k1-join-binding-check.md`). One record type is assigned; the host's `seat` record loses `bind_by_factory`. No format of section 2 to 8 changes.

| Change | Where |
|---|---|
| **Record type number assigned**: `seat_key` (`0x0001001c`, member), the seat's factory public key with its epoch and index, and the `bind_by_contribution` of its first `ready`, saved before that `ready` is sent and never replaced (BD3). `0x0001001a` is reserved for tests | 9, 9.1 |
| Review of 2026-11-18 (H1, L3): `seat_key` gains field 10, the first `bind_by_contribution`; `0x0001001a` stays reserved for tests | 9.1 |
| `seat` (host): the factory key and `bind_by_contribution` come from the seat's first `ready` (the host keeps the first `bind_by_contribution` it saved), and are absent while the seat has only joined. `bind_by_factory` removed. Seat records are kept for the lobby's whole life (BD1) | 9 |

## Changes after the code review of the journal (PR 29, review A)

Corrections found by reviewing the code against this text. No new draft number: the formats are unchanged; the start and failure rules are stated as they must be on Linux.

| Finding | Change | Where |
|---|---|---|
| R1 a failed sync, then a start in the same boot | Section 4 said the next start "reads the file from disk". On Linux an ordinary read returns the page cache, which after a failed writeback still holds the bytes that never reached the disk (ext4, XFS). Every start now syncs the file and reads it **from the device** (`posix_fadvise(POSIX_FADV_DONTNEED)`, then `O_DIRECT` where the file system takes it); an in-process restart takes the same path, as there is no other | Sections 4, 5 step 2 |
| R2 import order | An import writes the restore marker **first**, then renames the backup over `journal.gzj`; a crash at either point is safe | Section 8.2 |
| R3 lock | The lock is on `journal.lock`, a file in the data folder that is never replaced or removed, taken before the journal is created, imported or marked | Sections 2, 5 step 1 |
| R4 start counter; no journal | Section 5 step 5 takes contract v2 section 8's text: the start counter on every start, written before the incarnation entry, 2^63 refused. A key file with no journal is marked before the first open | Sections 5, 8.2 |
| R7e hard links | Creation uses `link` and, on file systems without hard links, `rename` under the lock | Section 2.1 |
| Crash model | A power-cut job on a real file system is described, not yet in CI | Section 12, test 34 |

Review B of the same code:

| Finding | Change | Where |
|---|---|---|
| B1 import while `journal.lock` is gone | An import and a restore mark lock `journal.gzj` itself too, as the start does, so they are refused while a program runs even if `journal.lock` was removed or replaced by hand | Sections 2, 8.2 |
| B2 the floor of an import | A journal to replace that cannot be read refuses the import; one the scan refuses still gives the highest incarnation of its valid prefix, or of the newest valid sync mark after damage (never what a rejected entry names) | Section 8.2 |
| B3 the journal's name | Every start syncs the folder once before writing, not only the start that created the file | Section 5 step 1 |
| B4 the first start after an unseen writeback error | Stated: it is refused with an I/O error, and the program opens once more before reporting a failure | Section 5 step 2 |
| H1 (confirmation review) a sync mark forged in a record | The clear format's check was unkeyed SHA-256 truncated to 8 bytes, and only a mark named its offset, so peer-chosen bytes inside a batch could form a valid sync mark; a tear after it made the start refuse a torn tail as corruption, and an import took its floor from it. The clear format now has a random 32-byte salt in the header and a 16-byte check SHA-256(salt, offset, frame) on every entry. An order refusal gives the import only the valid prefix's highest incarnation. An import over a journal past the hard limit is refused: the person moves it aside first | Sections 8.2, 11 |
| N1 (re-confirmation review) a check that could fail | The salted check copied salt, offset and frame into allocated memory; without memory it returned a made-up value, so a save could write an entry its own reader refuses and an open could call a good journal corrupt. The check is now hashed incrementally, in place, and allocates nothing | Section 11 |
| B5 limits of the device read | Stated: where `O_DIRECT` falls back the `fadvise` alone acts and keeps pages another process maps; macOS unverified; the stale-block residual | Sections 4, 5 step 2 |

## Changes after cross-spec review 1

Alignment fixes from `docs/reviews/review-cross-spec-1.md`, made in one pass with `spec/exit.md`, `spec/storage-encryption.md`, `spec/local-api.md` and `spec/safety-rule.md`. No new draft number: the formats and rules of draft 3 are unchanged.

| Item | Change | Where |
|---|---|---|
| D13 | **Record type numbers assigned** for `spec/exit.md` 3.4's records: area 0x0007 (Exit) for `exit_plan`, `exit_started`, `exit_step`, `coin_reserved`, `fee_child`, `exit_ended` and `bundle_written`; area 0x0008 (Watch) for `spend_seen` and `response_sent`. All even. Slice 3 | Section 9.1 |
| The API's saved state | **Record type numbers assigned** for every row of `spec/local-api.md` 7.5, in a new area 0x000d (Local API), all even. Slice 1 for the S1 rows, 1.0.0 for the rest. This closes Slice 1 input W3 for the type numbers; the field numbers inside each record stay with the code tables (open point 3) | Section 9.1, open point 9 |
| The lobby engine's records | **Record type number assigned** for `lobby_state` (0x00010018), the one record the lobby engine adds to section 9. Its layouts are in `docs/notes/lobby.md`. After review A of PR 30, `start_sent` also holds the time the signing budget began; after review B, the member keeps `lobby_state` too (its round's outcome) | Section 9.1 |
| D3 | Every batch that changes the watch bundle or appends a penalty entry is an anchored batch (storage 6.2), whatever records it holds | Section 4 step 4 |

## Changes in draft 3

| Source | Change | Where |
|---|---|---|
| Owner decision 13; `spec/storage-encryption.md` draft 3 (its "What it changes elsewhere") | Encrypted from Slice 1 on: the 185-byte authenticated header of storage 5.3; entries sealed with XChaCha20-Poly1305 under associated data binding file id, offset, kind, incarnation and sequence (storage 5.4), the 16-byte tag replacing the 8-byte checksum; lengths 61 to 8,388,665, exactly 65 for kinds 1 and 3, so incarnation entries and sync marks are 69 bytes | Sections 2, 2.1, 3, 5, 7 |
| Storage 6.2, 7, 10 | Every **anchored batch** (`guard`, `exposure`, `round_signed`, `funding_signed`, `start_sent`, and the channel engine's commitment, revocation and payment-secret records) appends an entry to the mark file before it is confirmed; the guard file is sealed, created at set-up and replaced only for batches with a `guard` record | Sections 4, 8.3 |
| Storage 6.3 | The start rule: a journal behind its mark file, guard, bundle or penalty file, or possibly old, is not started; it may be started as a restore. A key file with no journal always starts as a restore | Sections 5, 8.2 |
| Vectors | J1 to J6 describe draft 2's clear format and are kept for history only; the encrypted equivalents are storage's E5, E6, E7f (J4) and E7a (J6) | Section 11 |

## Changes after review 3

| Finding | How it was handled | Where |
|---|---|---|
| F2 torn tail cuts confirmed records | A **sync mark** entry after every successful sync is mandatory, and a batch is confirmed only once its mark is synced. On start, an invalid entry before any valid sync mark is **corruption**: the start is refused and the user told. Only bytes after the last sync mark may be cut. The 16 MiB bound no longer decides anything | Sections 3.3, 4, 5; vectors J4 to J6; tests 7 to 10, 25 |
| F3 restore | Section 8 now follows `safety-rule.md` section 9: a 31-bit epoch, 0 at installation, drawn **without** the secret tag at the first start after a restore; no `fresh_start` record; the guard is a record plus a guard file with a stated storage duty | Sections 8, 9 |
| F6 names | `round_ended` has the outcome **dead**; Dead records stay and are no longer consulted | Section 9 |
| F7 C7 record | `exposure` holds the funding transaction and the tree digest; `round_started` holds the tier and item indices; compaction keeps all of them | Sections 9, 13 |
| F9 `start` | New records `start_sent` (host) and `start_received` (member) | Section 9 |
| F13 forced writes | A seat is saved only when its state changes; a member saves a current version only before readying for it | Section 9 |
| F21 minimum entry length | 21, then a length per kind | Section 3 |
| F22 the first batch after a restore | Issued by the runner, as sequence 1 of the first new incarnation, in answer to a restore marker | Section 8 |
| F16 "never confirmed" | Restated: only bytes after the last sync mark are known never to have been confirmed | Section 5 |

## Changes, 2026-12-08: channel and payment records (SL2-A5d)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. SAFE lane (the journal). **A marked, dated exception to the frozen proto specs (2026-12-08):** the owner keeps `spec/` as the proto specs while a new set is written; whether new rules go here or only into the new set is open (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19, register row 227), and this pass follows D2B-19's recommendation to edit `spec/`, which governs the code, and to carry each edit into the new set. Source: `docs/SLICE-2-PLAN.md` piece SL2-A5d. DESIGN-2-BUILD S4's records (`payouts_held`, `force_plan`, `end_loss` and `ended_how` 6 to 15, pull request #167) are not touched here.

| Change | Where | Source |
|---|---|---|
| The Channel area: S1 to S5 of `channel.md` 9.4 as records, with the penalty record's header, the channel's opening and the host's random secrets | 9.2 | `channel.md` 9.4, CN-OP-1; `exit.md` CH-19 |
| The Payment area: the payee's invoice, the payer's payment, the host's forwarding record **before the outgoing add** and its learned preimage **on receipt of `update_fulfill_htlc`** | 9.2 | `payment.md` 8; decision S2-D4 (register row 207) |
| Which batches are anchored: S1 to S5, P1 to P4 | 9.2; 4 step 4 | `channel.md` 9.4; `payment.md` 8 |
| SL2-A7's additions: `ended_how` 16 `payment_on_chain`; `spend_seen` classes S10m and S10p | 9.2 | Register row 185 |

- `[DEVIATION] S1 anchored — channel.md 9.4 (draft 1.3, #176) marks S2, S3 and S4 as anchored batches — options: (a) as channel.md; (b) S1 and S5 anchored as well — (b): an undetected rollback that loses S1 lets the member co-sign a second host commitment of the same number, the case CN-13 forbids, and one sync per commitment_signed is what BOLT 2 already asks — revisit if the mark file's write per update is measured as too slow on phones.`

## 1. What the runner needs from storage

From `runner.h`, `action.h` and `types.h`:

| Duty | Where it is met here |
|---|---|
| A save is one batch of typed records, stored all or nothing | Section 3: one batch is one sealed entry with one authentication tag |
| Batches become durable in the order they were handed over | Section 4: one file, appended in order, by one writer |
| A confirmation is given only for a batch that is safely stored, and in order | Section 4: confirm only after a successful sync covering the batch, and a second one covering the sync mark after it |
| Batch identifiers are {incarnation, sequence}, issued by the runner, never reused | Section 3: the identifier is written in the entry and checked on reading |
| The incarnation is strictly greater than any before, and durable before the runner is used | Section 5: an incarnation entry, synced at every start |
| A storage failure stops the node | Section 4: any write or sync error calls `gz_runner_storage_failed` |
| On start, the node gets every stored record, oldest first (`gz_node_start`) | Section 6: the reader |

The journal belongs to the outer layer (`DESIGN.md` section 3, L4 ports). It may use operating-system calls; the core may not.

## 2. The file

- **One append-only file per node**, `journal.gzj` in the node's data folder. Bytes are only ever added at the end. The one exception is cutting off a torn tail at start (section 5), which removes only bytes after the last sync mark, which were never confirmed.
- **One writer.** The program takes an exclusive lock (`flock` on POSIX, `LockFileEx` on Windows) on `journal.lock` in the data folder for as long as it runs, and refuses to start if the lock is held. Everything that writes the folder (the start, an import, a restore mark) then also locks `journal.gzj` itself, so that a `journal.lock` removed or replaced by hand while a program runs still lets no one replace the journal under it. The lock file is created if missing and is never replaced or removed: a lock on `journal.gzj` itself would stay on the old file when the name is replaced (an import, a person's copy, a sync tool), and a second program could lock the new one. It is taken before the journal is created, imported or marked; the journal file is locked too. Two processes appending to one journal would interleave batches, and two live copies of one node is a hazard of its own (`safety-rule.md` section 10, "the same key running on two devices").
- Permissions: readable and writable by the owner only (0600 on POSIX).
- **Encrypted from the first build**, on test networks too (owner decision 13; `spec/storage-encryption.md`, "storage" below). The header is authenticated and every entry is sealed under the journal key KJ, a subkey of the storage key, which is unlocked by the wallet passphrase (storage 4, 5). A locked program cannot read or write the journal.

### 2.1 Header

Written once, when the file is created, then never changed. 185 bytes, storage 5.3's format (draft 2's 48-byte clear header with an 8-byte checksum is withdrawn):

| Offset | Field | Size | Value |
|---|---|---|---|
| 0 | `magic` | 8 | ASCII `GZJOURNE` |
| 8 | `format` | 1 | 1 |
| 9 | `chain` | 32 | The chain hash of the network (signet: `f61eee3b…08000000`, internal order, as in `terms.md`) |
| 41 | `vault_id` | 16 | The key file's |
| 57 | `file_id` | 16 | Random; bound into every entry's associated data |
| 73 | recovery | 72 | The storage key, sealed under a key from the BIP 39 seed, so the 24 words alone reopen the journal (storage 5.3, 9.3) |
| 145 | header tag | 40 | Sealed empty plaintext under KJ over bytes 0 to 144 |

A program refuses a journal whose `magic` or `format` is wrong, or whose `chain` is not its own network, before asking for anything, so a signet journal can never be opened by a mainnet build, and the other way round (`SLICES.md` rule 3). After unlock it checks the header tag; a failure there is "this journal is not this wallet's", distinct from damage.

Creating the file, under the lock: write the header to a temporary name, sync it, give it the name `journal.gzj` with `link` (which never replaces a file that appeared meanwhile) and remove the temporary name, or, on a file system without hard links (FAT, exFAT, some FUSE and SMB mounts, where `link` fails with `EPERM` or `ENOTSUP`), `rename` it, which the lock makes safe; then sync the folder (POSIX). Without the folder sync the file itself may not survive a power cut.

## 3. Entries

After the header the file is a sequence of entries. ("Entry" is the framed unit in the file. "Record" is the core's `gz_record_t`, a type and bytes, several of which may sit in one batch entry.) The framing is storage 5.4's:

| Offset | Field | Size | Meaning |
|---|---|---|---|
| 0 | `length` | `u32` | 57 + the payload's length. At least 61, at most 8,388,665 (section 7); exactly 65 for kinds 1 and 3, at least 61 for kind 2 (review 3, F21: no kind has an empty payload) |
| 4 | `kind` | `u8` | 1 incarnation, 2 batch, 3 sync mark. Any other value: the entry is invalid |
| 5 | `incarnation` | `u64` | |
| 13 | `sequence` | `u64` | 0 in an incarnation entry and a sync mark; the runner's sequence, from 1, in a batch entry |
| 21 | `nonce` | 24 | Storage 5.2's hedged nonce |
| 45 | ciphertext | `length` − 57 | The payload of section 3.1, 3.2 or 3.3, encrypted |
| 4 + `length` − 16 | `tag` | 16 | XChaCha20-Poly1305's tag |

All integers big-endian. The **associated data** of every entry is the header's `file_id`, the entry's own offset in the file as a `u64`, and bytes 0 to 20 of the entry, so an entry is valid only where it was written, only in this journal, and with its clear kind, incarnation and sequence exactly as written (storage 5.4).

**The clear stand-in format** the code builds until the encrypted codec lands has the same framing with a clear payload and a salted, offset-bound 16-byte check instead of the nonce and tag (section 11).

**The tag replaces draft 2's checksum.** Draft 2 used the first 8 bytes of SHA-256, which caught a torn write but not an attacker, who could rewrite the checksum too. The tag catches both: a torn or half-written entry fails it, and so does any change by someone without the storage key. What it cannot catch is a whole entry cut off at an entry boundary, or an older copy of the file; section 8.3's mark file and storage 6 cover those where it matters.

### 3.1 Incarnation entry (kind 1)

| Field | Size | Meaning |
|---|---|---|
| `clock_ms` | `u64` | The clock port's time at start, for diagnosis only |

`incarnation` is the new incarnation; `sequence` is 0, a value the runner never issues.

### 3.2 Batch entry (kind 2)

The identifier is the runner's {incarnation, sequence} for this save. The payload is the batch:

| Field | Size | Meaning |
|---|---|---|
| `n_records` | `u32` | 0 or more. A batch with no records is still a batch (`action.h`) |
| per record: `type` | `u32` | `gz_record_t.type` |
| per record: `len` | `u32` | |
| per record: `bytes` | `len` | |

The records must fill the payload exactly; a gap or an overrun makes the entry invalid.

### 3.3 Sync mark (kind 3)

| Field | Size | Meaning |
|---|---|---|
| `offset` | `u64` | The offset in the file at which this mark entry itself begins |

A sync mark is written only **after a sync returned success**, and says: every byte before me reached the disk. Its decrypted `offset` must equal its own position; a mark whose `offset` is anything else is invalid. That makes a mark self-locating: a reader can recognise one anywhere in the file, even past a damaged entry whose length it cannot trust (section 5). `incarnation` is the current incarnation, `sequence` 0. A mark yields no records. It is 69 bytes in the file.

### 3.4 Order rules checked on reading

1. The first entry after the header is an incarnation entry.
2. Incarnation entries have strictly increasing `incarnation`.
3. A batch entry's and a sync mark's `incarnation` equals that of the latest incarnation entry before it.
4. Within one incarnation, batch sequences are 1, 2, 3 … with no gap and no repeat.

A valid entry (tag correct) that breaks one of these is **corruption**, not a torn tail, and the program refuses to start (section 5). The writer checks rules 3 and 4 before it writes, and treats a violation as a storage failure: it means the program around the runner handed over batches wrongly.

## 4. Writing and confirming

One writer, fed in the order the runner's executor receives save actions.

1. **Append** the batch entry, sealed whole in memory first (storage 7 step 1), with ordinary writes. A short write, or any error, is a storage failure.
2. **Sync.** POSIX: `fsync` on the file (on macOS, `fcntl(F_FULLFSYNC)`, because plain `fsync` there does not flush the drive's cache). Windows: `FlushFileBuffers`. The sync must cover every entry appended so far.
3. **Mark**, after the sync returned success: append a sync mark (section 3.3) at the current end of the file, and **sync again**.
4. **Anchor**, for an **anchored batch** (storage 6.2: one holding a `guard`, `exposure`, `round_signed`, `funding_signed` or `start_sent` record, or a channel or payment record that 9.2 marks as anchored (S1 to S5, P1 to P4; SL2-A5d, 2026-12-08), and, in 1.0.0, **any batch that changes the watch bundle or appends a penalty entry**, for example a `funding_status` or an `exit_plan` date change), after that second sync: append and sync the mark file's entry (section 8.3); replace the guard file if the batch holds a `guard` record; and, in 1.0.0, replace the watch bundle and append the penalty entry where the batch changes them (storage 7 step 2, 8.7.4). A failure of any of these is a storage failure.
5. **Confirm**, after all of that returned success: `gz_runner_confirm` for each batch the first sync covered, oldest first. Only a confirmation the runner accepts (`GZ_OK`) becomes a `GZ_EVENT_STORAGE_CONFIRMED` event for the node.

**Why two syncs.** A batch is confirmed only when a synced mark after it proves it reached the disk. So every confirmed batch lies before a durable sync mark, and the reader can tell damage to a confirmed entry (before a mark: corruption) from a write that never finished (after the last mark: a torn tail) exactly, whatever the file's size (review 3, F2). Draft 1 inferred this from a size bound, which classified any damage in a small journal, such as every Slice 1 journal, as a torn tail and silently cut confirmed records. The cost is a second small sync per group; the journal writes kilobytes per user action, and group syncing amortises it.

**Group sync.** The writer may append several batch entries and run steps 2 to 5 once for all of them (one mark-file entry covers them all), confirming them in order. The bytes appended since the last successful sync stay below **16 MiB**, unless a single entry is larger by itself, which section 7 forbids; this now only bounds memory and loss on a crash, and the reader no longer relies on it. The runner allows 32 unconfirmed batches.

**Failures.** If a write or a sync fails, the writer calls `gz_runner_storage_failed`, confirms nothing more, writes nothing more, and the program stops the node. It never retries a failed sync and carries on: after a failed `fsync`, ext4 and XFS mark the unwritten pages clean and keep them, with the new bytes, in the page cache, so a second `fsync` succeeds without writing them and an ordinary read still returns them (PostgreSQL's "fsyncgate", 2018; Rebello et al., "Can Applications Recover from fsync Failures?", USENIX ATC 2020). Since Linux 4.13 the error is reported once per open file description, so a later program's `fsync` usually returns 0. The next start, in another process or in the same one (a restart from storage after this failure), therefore must not trust the page cache: it syncs the file, then reads it **from the device** (section 5 step 2), and finds out what survived. Reading the cache instead would give the node a batch that was never durable and append a sync mark after it, which a later power cut turns into corruption (XFS, ext4 `data=journal`) or, on ext4 `data=ordered`, into the silent loss of later confirmed batches (review B, measured with device-mapper write errors). One residual is outside the clear format's reach: a file system that can expose stale blocks after a failed or lost write (ext4 `data=writeback`) can show an earlier, freed journal's bytes, sync mark included, at the same offset; the encrypted format binds every entry to `file_id` and its offset, which closes it.

**Nothing is confirmed early.** A confirmation means the batch, and a sync mark after it, have passed a successful sync. Everything the runner releases after a confirmation (sends, broadcasts, notices) therefore rests on durable data. This is "save before send" at the storage end.

## 5. Starting

In this order. Every step that writes syncs before the next step.

1. Take the lock (`journal.lock`, then `journal.gzj`, section 2). Open the file, and sync the folder once (POSIX), so that a name the creating start never made durable (it failed or was stopped before its folder sync) is durable before anything rests on it. A data folder with a key file and no journal starts **as a restore** (storage 6.3 step 0; section 8.2): the restore marker is written, the journal is created (section 2.1) and the restore's first batch follows step 5.
2. **Read what the device holds.** Sync the file (refuse to start if that fails), then read it bypassing the page cache: on Linux, `posix_fadvise(POSIX_FADV_DONTNEED)` over the file, which drops clean cached pages and so the pages a failed writeback left, then `O_DIRECT` reads where the file system takes them (a direct read never returns a cached page; ext4 with `data=journal` silently falls back to buffered reads, which is why the `fadvise` comes first; a file system that refuses `O_DIRECT` gets the `fadvise` and an ordinary read). macOS: `F_NOCACHE`. Windows: `FILE_FLAG_NO_BUFFERING` **(open: the Windows port)**. Limits: where `O_DIRECT` falls back silently (ext4 `data=journal`, inline-data files, fscrypt without inline encryption, compressed btrfs, ZFS before 2.3) or is refused, the `fadvise` is the only defence, and it does not drop pages another process has mapped, so nothing may map `journal.gzj` while the wallet runs; the macOS path is **unverified** (Apple's `fcntl(2)` does not say `F_NOCACHE` bypasses a page already cached). The sync here also returns a writeback error that no program saw (the earlier one was stopped before its own sync): that first start is then refused with an I/O error although nothing is damaged, and the next start reads what survived. The program opens once more before telling the person anything more than "trying again". Check the header (section 2.1), after the wallet was unlocked (storage 8.2).
3. **Scan** entries from the start. An entry is **invalid** if its `length` is below 61, above the maximum or wrong for its kind, if fewer bytes remain in the file than it claims, if its `kind` is unknown, if its tag does not verify under KJ with its own offset in the associated data, or if it is a sync mark whose decrypted `offset` is not its own position (storage 5.5). Stop at the first invalid entry, or at the end of the file. Check the order rules (section 3.4) on every valid entry; a violation stops the start (corruption).
4. **Torn tail or corruption.** Let V be the offset just after the last valid entry, and E the end of the file.
   - V = E: the file is clean.
   - V < E: search the bytes from V + 1 to E for a **valid sync mark**: at any offset p, a 69-byte entry with `length` 65, `kind` 3, a tag that verifies at offset p, and a decrypted `offset` = p. A false match would need a forged authentication tag.
     - **None found: a torn tail.** The bytes from V on were appended after the last durable sync mark, so no batch in them was ever confirmed and nothing outside the node depended on them. Cut the file to V and sync.
     - **One found: corruption.** The damaged entry at V lies before a mark that proves it was synced, so it may hold a confirmed batch, a `round_started` or an `exposure` record that a peer has seen. **Refuse to start and tell the user**; never cut it away. The remedy is a restore (section 8), whose new epoch makes it safe (`safety-rule.md` section 9).

   Valid-looking entries after an invalid one, in a torn tail, are dropped with it. A group sync can reach the disk out of order, so a later entry may survive while an earlier one is torn. Keeping the later one would break the order the runner relies on, and it was never confirmed: its mark, if written at all, did not survive.
5. **Incarnation.** Read the start counter (storage 10.3; `docs/notes/contract-v2.md` section 8). New incarnation = 1 + the larger of the highest found in the journal and the counter (the journal alone if the file is missing or damaged), and, while a restore is unanswered, above the restore marker's floor; refuse to start if the result would reach 2^63. Write the counter with it, then append the incarnation entry, sync, append a sync mark, sync. Only then may the runner be created with `gz_runner_init(…, incarnation, …)`. This meets the runner's duty: strictly greater than any before, durable before use. Writing the counter first keeps a restored journal, whose counter is older, from reusing a number used on this device since its backup; it does not defend a snapshot of the whole folder (storage 6.4). An incarnation is consumed even if the program then stops without saving anything; that is harmless.
6. **The start rule** (storage 6.3): the journal is compared with its mark file and guard (section 8.3) and, in 1.0.0, with the watch bundle and the penalty file. A journal **behind** any of them, or **possibly old** (a guard or mark file missing or damaged), is not started: the person may start it as a restore (section 8.2) or put the newer files back (`local-api.md` 4.7). A mark file whose newest entry is the restore marker (storage 6.3 step 0, 10.2) makes the start a restore, never "behind" or "possibly old": a restore whose first batch was not yet anchored (step 1's, a start as a restore, or one interrupted) is started again, and its first batch follows step 5.
7. **Read** the records with the reader (section 6) and pass them to `gz_node_start`. A record another version of Gazpacho wrote (section 9.5: a snapshot of another layout tag or length, or an even field the reader does not know) stops the start here with **`version_mismatch`** (`GZ_ERR_VERSION`; journal step 1, 2026-12-18). It is not corruption, and step 4's remedy, a restore, would cost a new epoch and every channel on the restored path (`channel.md` CN-9), so none is offered or started. The program finds it with a read-only pass over every channel and payment record (`gz_node_version_scan`) before it writes anything the journal feeds: the penalty file and its store record, the watch bundle and the key routing come after that pass. Steps 5's two writes, the start counter and the incarnation entry with its sync mark, have happened as at any start and are harmless: the older binary reads them, and an incarnation consumed without a save is allowed. Nothing else is written, sent or renamed by the start: no batch, no restore marker, no new epoch, no change to the mark file, guard, watch bundle, penalty file or its store record, and the program does not restart into it. The keys are then dropped as at a lock (the seed, MSK, the transport key), and **the locked watcher runs** (`local-api.md` 4.7; SL2-D1), sending nothing to any peer. Exactly what it watches (follow-up of #315, 2026-12-18; built on tentative owner decisions (2026-12-07), to be compared with the owner's final answers):

   - **A member with a key store** (today only the test build's stand-in, `--test-key-store`): from the penalty file and the watch bundle, as at any lock. It answers every revoked host commitment the file holds with its penalties, runs the bundle's exits (W1's payout procedure at E) and its deadline list (B10, `unlock_by`), and writes its claims to its log (`watch.gzl`). The journal's S3 records are not read here: the start stops before the penalty file is merged with them, so an S3 the file lacks (a crash between the save and its append to the file) is not answered while stopped (reviews A and B of #319, L3; D-jwatch-6).
   - **A member with no key store** (**every release build today**, which writes no penalty file and no bundle): from the **journal's penalties**. Before the keys drop, while the journal is still open, the program reads each `revocation_in` (S3) record's fields 2 (the channel), 8 (n) and 10 (the signed penalties), the same fields the penalty file is built from (`gzp_lwatch_entry_of`), never the snapshot, and writes nothing. The record that stopped the start may itself be an S3, so an S3 is **refused** when it carries an even field this build does not know (9.5: it is another version's to read, and that field may change what field 10 means), when its penalty fields do not read, or when any of its penalties fails the penalty file's own checks (`gz_chpf_entry_check`: target 0 first, targets 0 and 1 spending the revoked commitment, and each penalty's bytes the transaction it names, `gz_chpf_penalty_check`); each refused S3 is counted missed (reviews A and B of #319, M1). The watcher then watches each channel's output and answers a revoked host commitment with its penalties, and a second stage with its penalty. **Penalties only**: there is no bundle, so no exit is published at E and no deadline (`unlock_by`) is known; its claims are not logged (the log is sealed under the bundle key), so the version used before learns of a penalty from the chain at its next unlock. Anything missed is said (`penalty_file_short`), and the watcher runs from the rest. Its status: `watcher_locked` with reason `penalty_file_short` when anything was missed, otherwise `penalties_only` (no exit, no `unlock_by`; 4.7, D-jwatch-4), `unlock_by` absent; `nobody_locked`, `no_chain` with no chain server.
   - **A host**: nothing. A host has no penalty file and no locked watcher in any build, so nothing answers a member's revoked commitment and the host's forwarded payments are not claimed while it is stopped (D-jstep1-11, an owner question: unchanged here). With no interface it exits at once.

   Nothing else runs: no channel, payment, lobby or host duty, no exit of the node. The person is told that the journal was written by another version of Gazpacho, that this version changed nothing in it and offers no restore, what still watches, said once the penalties are read (a member with a key store: the locked watcher, from the penalty file and the bundle; a member with none: the locked watcher from the journal's penalties it can read, saying that some are missing if any was refused, that it publishes no exit and that this version does not know the `unlock_by` deadline, or that nothing is watched when it holds no penalty; a host: nothing), and to go back to the version used before promptly, before any `unlock_by` deadline; with the layout tag found and this build's (each release's notes list its tags). The local API reports the wallet `node_stopped` with reason `version_mismatch` (`local-api.md` 4.7), refuses an unlock with the same answer (`503`, no session), and reports the locked watcher's facts, until the program is stopped; it then exits with its own code. With no interface it stays up while the watcher holds anything to watch (a channel's penalties, or the bundle's exits or deadlines; review A of #315, L8; review B, L-R1), and otherwise exits at once.

A crash anywhere in steps 4 and 5 is safe. Cutting a torn tail twice cuts nothing the second time. An incarnation entry that was torn is itself cut on the next start (no mark follows it), and the next start writes the same number again; since nothing was issued under it, nothing is reused. An incarnation entry that was synced but whose mark was lost is kept, and the next start uses the next number.

## 6. Reading back

The **reader** walks the valid entries in file order and yields, for each batch entry, its records in the order they were written. Incarnation entries yield nothing. The result is the list `gz_node_start` takes: "the records found in storage, oldest first".

- A record's type follows the odd/even rule of `messages.md` section 4.1 (bit 0 of the 32-bit type): **an unknown even type stops the start**, because a newer program wrote something this one cannot interpret; **an unknown odd type is skipped**. The placeholder test types (`0x7e57xxxx`, `node.h`) and the signing stand-in's records (`0x7e5axxxx`, test builds only, `core/node/lobbyslot.c`) are outside this rule and disappear with the placeholder and the stand-in: a journal a test build wrote is a test build's.
- **The test engine's records** (test builds only, `core/node/test_engine.c`). Their low 16 bits are record numbers inside the test engine's own area (`0x7e57`, or `0x7e58` for the second engine), not areas: `0x0008` here is the test engine's watch record and has nothing to do with the Watch area 0x0008 below. `0x0001` ping (a reply owed), `0x0002` and `0x0003` retired (contract v1), `0x0004` acknowledged pings, `0x0005` a CONNECT target, `0x0006` and `0x0007` the hand-off, `0x0008` a watch asked for (41 bytes: 1 for a transaction or 0 for an outpoint, the txid, the vout, the depth; P7). Bounds: at most 16 distinct watches (a load past that is refused as corrupt), and a watch record is written only when a command adds a watch or raises its depth, so repeating a command does not grow the journal. A start sets every saved watch again (contract v2, rule 4).
- Batch boundaries are not passed to `gz_node_start` today; the records of one batch arrive together and in order, which is all a node needs to rebuild. If a later engine needs the boundaries, the reader can give them without a format change.
- Slice 1 loads every record into memory before `gz_node_start`. At slice 1's sizes (a host and a few members) that is kilobytes to a few megabytes. Snapshots, which bound start-up time and memory, come later (`DESIGN.md` section 9) **(open)**.

## 7. Limits

| Limit | Value | Why |
|---|---|---|
| Largest entry | 8 MiB payload (`length` ≤ 8,388,665 = 8 MiB + 57) | The host's largest slice 1 batch is the signed tree with each member's saved `round_tier_result` and `round_complete` (kept for `round_status_request`, `messages.md` 7.10): at 1,000 members about 2 KB per member, 2 MB, plus a proposal under 400 KB. 8 MiB is three times that. A node never needs a larger batch; a larger `length` on reading is invalid |
| Unsynced bytes | 16 MiB | Two maximum entries. Bounds memory and what a crash can lose; the reader does not rely on it (section 4) |
| File, soft | 768 MiB | The program tells the user and stops opening or joining new lobbies, so a factory under way can finish |
| File, hard | 1 GiB | Below 2^31, so offsets fit in a signed 32-bit `long` on every platform the program targets (Windows `ftell` returns a 32-bit `long`). An append that would pass it is not written: the writer reports a storage failure, and the node stops with "storage full" |

Use per factory, estimated: a host at 1,000 members about 3 MB per signing attempt; a member about 0.5 MB (dominated by the saved proposal). At slice 1's size, a few tens of kilobytes. The hard limit is therefore far away for slice 1; compaction and snapshots are needed before large hosts run for long **(open)**.

When full: nothing is lost, because nothing unconfirmed was released. The node cannot act until space is freed by a later compaction tool **(open)**, or until the user moves to a new journal after the node's factories are closed.

## 8. Restores and the record of rounds started

### 8.1 On one device

The journal is a monotonic record: every round identifier a node ever saved is in it, in order, and is never removed. On start the node builds from it the set of refused round identifiers and the set of funding outpoints with an exposure record (and their tree digests). These two sets are what stop a node contributing twice to one identifier (`signing-round.md` section 3) and signing two trees on one outpoint (`safety-rule.md` C7). Section 5's sync marks make sure damage to them stops the start instead of removing them (review 3, F2).

### 8.2 Across a restore

The backup is a copy of this journal, and the host keeps one. A copy dated before a round lacks that round's records, so a restored node must not rely on them. The rules are `safety-rule.md` section 9; this section says what the journal stores for them.

1. **Epoch 0 at installation.** At the first start of a new journal the node saves `key_epoch` with epoch 0.
2. **A new epoch at the first start after a restore.** The node draws 8 bytes from the randomness port with the **ordinary, untagged** request and takes as the epoch 31 bits of a bijective mix of them with its incarnation (`safety-rule.md` R2), retrying while it is 0, and saves it in `key_epoch`. Mixing in the incarnation, which a restore cannot rewind, keeps a port that repeats after a restore from repeating the epoch. The epoch is saved and backed up, so it is not secret and must not use the secret tag, whose bytes are never journaled (`signing-round.md` section 8; review 3, F3). Every per-lobby key (contribution key, factory key) is derived from the seed, the current epoch and an index (`key_index`), so no key used after the backup can come back. A replayed proposal names a key of the old epoch; the restored node's current key for that lobby is not in it (or it has none), and it refuses with `round_abort` reason 12 (`messages.md` 7.2). A second tree on an old outpoint would need the old aggregate key in its funding script, which C1's check refuses.
3. **No fresh-start confirmation.** Draft 1's `fresh_start` record and its "no creation until the user confirms" rule are withdrawn; the new epoch is the protection. The `restored` record lets the app tell the user, once, that it was restored and which seats were lost.

The index within an epoch is recorded too (`key_index`), so that an ordinary restart never derives the same key twice.

**How a restore is recognised and who writes the first batch.** A restore is an explicit program action: importing a backup file (storage 11), the person starting files found behind as a restore (storage 6.3 step 4; `local-api.md` `start-as-restore`), or the program finding a key file with no journal (storage 6.3 step 0). The program then starts normally (section 5), creating the runner under the new incarnation, and tells the node, **before any other event and before connecting to anyone**, that this start follows a restore (`signing-round.md` section 12.1). The node answers with one save batch, `key_epoch`, `restored` and `guard`, which the runner issues as sequence 1 of that incarnation like any other batch; nothing else is sent until it is confirmed (review 3, F22). A copy of the data folder made by other means is not recognised; that is the "copy of a running program" limit of `signing-round.md` section 8 and is not defended.

**The restore marker and its order.** The program marks a restore in `restore.gzr` beside the journal (outside the backup set), holding the imported journal's highest incarnation (`base`) and the highest the replaced one had used (`floor`). Every start is restored until a batch with sequence 1 of an incarnation above `base` is durable (the restore's first batch); the marker is then removed before that batch is confirmed. **An import writes the marker first, then the file**: under the lock, read the backup (copied first to a temporary name in the data folder), take the floor from the journal it replaces, write and sync the marker, then rename the backup over `journal.gzj` and sync the folder. A journal to replace that cannot be read refuses the import, and one past the hard limit (section 7) is refused too: the person moves it aside first. A crash before the rename leaves the old journal with a marker whose `base` it is already above, so the next start finds the marker answered and removes it (the import did not happen); a crash after it is a marked restore. The other order (file first) has a window in which the backup starts as an ordinary journal and reuses an incarnation. A key file with no journal is marked with `base` 0 before the first start. The new incarnation is taken from the start counter as at every start (section 5 step 5), so it is above every incarnation this device used since the backup. A restore that finds no counter tells the person.

### 8.3 The guard file and the mark file

`safety-rule.md` R6's guard, which detects a stale backup, and the journal's high-water mark, which detects a journal cut back or rolled back (storage 6, 10).

- **Where.** `guard.gzg` and `mark.gzm`, in the program's own data folder **outside** the journal's backup set: a restore replaces `journal.gzj` and never these. The user's export carries a copy of the guard.
- **The guard file's format** is storage 10.1's: a 41-byte clear head (`GZGUARDE`, format, chain), then the contents sealed under a key from the seed (KG), so the guard stays readable across a restore that makes a new key file. Contents:

| Field | Size | Meaning |
|---|---|---|
| `counter` | `u64` | Incremented at every write |
| `n_epochs` | `u16` | Epochs used, oldest first |
| per epoch: `epoch`, `highest_index` | `u32`, `u32` | The highest key index allocated under it |
| `rounds_started` | `u64` | Rounds this node ever started |
| `payout_high` | `u32` | The highest payout index ever handed out (`exit.md` 3.4); 0 when none. Written in the same batch as every `payout_index` record and `payout_claims_cleared`; merged as the larger of the two on a restore. Appended at the end of the contents, the guard's format 2 (`storage-encryption.md` 10.1, the authoritative byte format): a format 1 guard, without it, reads as 0 |
| `n_channels` | `u16` | Format 3 (2026-12-07; `safety-rule.md` R6, review of #145 H1): open channels listed, at most 1,024; a node refuses to open a channel beyond that |
| per channel: `epoch`, `channel_index`, `revoked_high` | `u32`, `u32`, `u64` | The channel's CH-18 pair and the highest host commitment number it has revoked (`exit.md` CH-19). Written in the same batch as every revocation entry; on a restore merged per channel as the larger of the file's and the backup's; a channel leaves the table when its output is spent by a close or payout buried B deep. A format 1 or 2 guard reads as listing no channel, which `exit.md` 6.7 item 3 treats as no count (fails closed) |

- **The mark file's format** is storage 10.2's: a 57-byte clear head naming this journal's `file_id`, then appended 56-byte entries, each the incarnation and the sync-mark offset of one anchored batch, sealed under a key from the storage key (KH). Its first entry, written at set-up, means "no mark yet".
- **Created at set-up**, before the journal (storage 7.4), so a missing file always means something was removed.
- **How the core orders the guard.** The core puts a `guard` record (section 9), holding the guard's contents, in the same save batch as every `key_index` and every `round_started` record, and as every revocation entry of a channel's penalty record (format 3). The runner rule then holds every send behind that batch's confirmation, so no new action or port is needed.
- **The storage duty.** For every anchored batch (section 4, step 4), after the batch and its sync mark are synced and before the batch is confirmed, the writer appends and syncs the mark file's entry; for a batch that holds a `guard` record it also replaces the guard file (write `guard.gzg.tmp`, sync it, rename it over `guard.gzg`, sync the folder). A failure of any step is a storage failure (section 4).
- **At start** (section 5, step 6): the journal is **behind** if the mark file names another journal, or its newest entry names a sync mark the journal does not have under that incarnation, or the guard's `counter` is above the newest `guard` record's; it is **possibly old** if either file is missing or damaged while a key file exists. A legitimate torn-tail cut never trips this, because a mark entry is written only after its sync mark was synced. Storage's E9m shows a cut journal refused.
- **On a restore.** Before importing, the program reads `guard.gzg` (or the user's exported copy) and the newest `guard` record in the backup. If the file's `counter` is higher, the backup is stale and the user is told; the restored node keeps the file's epoch list, so keys of later factories can still be derived for the recovery procedure (R7). If there is no guard file, the backup is treated as possibly stale. Either way the restore goes ahead under a new epoch: the guard only detects.
- **Who merges: the node** (reviews of PR 41: A F7, B 4). On a restored start storage does not settle the guard file; it reads it (a missing, damaged or other-chain file gives nothing) and hands its contents to the node with the restore marker (the reader's `guard`, `ports.h`). The node's restore batch carries a guard record that holds **no less than the file did**: the counter is one above the larger of the file's and the backup's newest; the epoch list is the union of the two, in the order of the list with the higher counter, the epochs only the other list has before it, each epoch with the larger of its two highest indexes, and the new epoch last; `rounds_started` and `payout_high` are each the larger of the two. Storage then writes that record over the file as for any batch. So a stale backup never moves the counter back or drops an epoch used since it was made. The new epoch is drawn again while it is 0 or one the node already knows.
- **The newest 16 epochs.** The guard lists at most 16 epochs, the current one and the 15 before it; past that the oldest is forgotten (the node holds a fixed table). An epoch forgotten from the guard is at least 15 restores old, and every backup made since holds its `key_epoch` record, so only a backup older than 15 restores could lack it. A restore starts a new mark file for the journal it produces.
- **What neither detects**: an older copy of the whole data folder, or of the mark file alone, put back by someone who can write the folder (storage 6.4).

## 9. What slice 1 stores

Record types are `u32`. The high 16 bits name an area, the low 16 bits a kind. Every slice 1 type is even (must be understood). Each record's bytes are a TLV stream under the rules of `messages.md` section 4.2, so fields can be added as odd types later; the type numbers inside each record are fixed with the engine's code tables **(open)**. "Saved before" names the outward action that waits for it. Saved message bytes are always the native envelope (`messages.md` section 4: tag, `kind`, `scope`, records). The carrier, type 52791 or the bLIP-56 adapter of `messages.md` section 10, is added when sending, so "resent byte for byte" holds in either carrier.

**Node (0x0004)**

| Type | Record | Contents | Saved before |
|---|---|---|---|
| `0x00040002` | `key_epoch` | The epoch, `u32` below 2^31: 0 at installation, random and non-zero after a restore (section 8.2) | Any key of the epoch is derived |
| `0x00040004` | `key_index` | Highest per-lobby key index allocated in the epoch | The key is used, including in a BOLT 8 handshake (`messages.md` section 2) |
| `0x00040006` | `restored` | Clock, the backup's newest incarnation, whether a guard file was found and whether it was ahead | Anything else after a restore (section 8.2) |
| `0x00040008` | — | Not used (draft 1's `fresh_start`, withdrawn) | — |
| `0x0004000a` | `guard` | The guard contents of section 8.3, without `check` | Same batch as each `key_index` and `round_started`; the guard file is replaced before the batch is confirmed |
| `0x0004000c` | `slot_opened` | One lobby this wallet takes part in (`docs/notes/composite-node.md` 2.4): its serial, the lobby's scope, the role, the key epoch and the first index of its key pair; for a member the host's key and address, its conditions and whether it joins by itself; for a host whether the lobby is listed and its standby seats | The slot's first batch, with `key_index` and `guard` (and, on the host, `lobby_opened`). A member's connection to the host waits for it |
| `0x0004000e` | `slot_closed` | Serial, final state (0 never joined, 4 Funding, 5 Active, 6 Cancelled, 7 Failed), reason. A member's seat of an older epoch, given up when the person joins the lobby again (BD2), closes with state 6 and reason `0x0bd2` (stale epoch) | Nothing. In the batch that ends the lobby, with `lobby_ended` |
| `0x00040010` | `payout_claims_cleared` | The person cleared the count of outstanding retired payout indexes (`exit.md` 3.4; `local-api.md` 14.2). Fields: 2 time (`u64` ms), 4 the count cleared (`u16`), 6 `payout_high` at that moment (`u32`), 8 the scan length told to the person for a restore from the words alone (`u32`) | The call's answer; with a `guard` record |

Fields of the Node records (TLV streams, settled with the code in P4.2; open point 3 for this area): `key_epoch` 2 epoch (`u32`); `key_index` 2 highest index (`u32`); `restored` 2 clock (`u64`), 4 the newest incarnation of the restored journal (`u64`); `slot_opened` 2 serial (`u32`), 4 scope (32), 6 role (`u8`: 1 host, 0 member), 8 host key (33) and 10 host address (member), 12 key epoch (`u32`), 14 key index (`u32`, the pair's first: the contribution key; the factory key is the next), 16 listed (`u8`) and 18 standbys (`u16`) (host), 20 conditions, 22 auto-join (`u8`) and 24 the version of the saved conditions when it joined (`u32`, absent if none) (member); `slot_closed` 2 serial, 4 final state (`u8`), 6 reason (`u16`). `guard` is not a TLV stream: it is the guard file's contents (section 8.3). The first `key_index` of a journal is saved with `key_epoch` 0 (section 8.2 step 1) in the same batch. After a restore the node allocates indexes above the highest the guard file lists for the epoch (the union of section 8.3).

**Lobby (0x0001)**

Every Lobby record is a TLV stream whose **field 2 is the lobby's scope** (32 bytes): several lobbies run at once per wallet, and a record belongs to its lobby by that field, never by its position (`docs/notes/composite-node.md` 7.3). The other fields are even types from 4, per record; `docs/notes/lobby.md` section 1 lists them (open point 3, settled for this area in P4.2). At load a record is refused if it has an even field its type does not have, or is larger than its type's largest size (one table, `lobby.h`), and a record whose scope has no open slot is passed over. A saved message is the native envelope.

| Type | Record | Kept by | Contents | Saved before |
|---|---|---|---|---|
| `0x00010002` | `lobby_opened` | Host | Outer record, its signature; current values version 1, its signature | The first `terms_offer` |
| `0x00010004` | `terms_version` | Host | A new current record and signature | The `terms_offer` carrying it |
| `0x00010006` | `seat` | Host | Contribution key; factory key and `bind_by_contribution` from the seat's first `ready` (absent while the seat has only joined); seat state; the seat's latest signed `ready` bytes. Kept for the lobby's whole life, also after the seat left or was removed (`messages.md` 6.4, BD1) | The `lobby_status` that confirms the change. Saved only when the seat's state changes, within the limits of `messages.md` section 6 (review 3, F13) |
| `0x00010008` | `freeze` | Both | `check_id`, version, current digest, the signed `ready_check` bytes | Host: the first `ready_check`. Member: its `ready` answering it |
| `0x0001000a` | `lobby_ended` | Both | Final state, reason, the signed `cancel` bytes if any. Member: state 0 when no cancel ended it: its own leave, or (field `how`) its removal by the host, its join refused as invalid, or the host's terms refused before any seat | Nothing; for history, for the host's answer to a late `hello` (the node part reads it), and so that a restarted member does not join again |
| `0x0001000c` | `terms_received` | Member | Host address and key; outer record and signature; a current record and signature | `join` (the first, with the outer record), and `ready` for a version (that version). A version the member does not ready for is not saved (`terms.md` section 7) |
| `0x0001000e` | `joined` | Member | The `join` bytes (the lobby is the record's scope; the key epoch and index are in the Node record `slot_opened`) | `join` |
| `0x00010010` | `ready_sent` | Member | The signed `ready` bytes; or, for an `unready`, its reason (1 conditions, 2 the user's choice, 3 locked, 4 watch budget) | `ready` (resent byte for byte), `unready` |
| `0x00010012` | `host_fault` | Member | Evidence: two current records under one version, a version after the freeze, or two proposals under one round identifier | `leave`, or nothing (for a proposal) |
| `0x00010014` | `start_sent` | Host | `check_id`, the time the lobby's signing budget began (its first `start`), the chosen seats, the signed `start` bytes for each seat | The first `start` of the check; resent from it after `hello` (`messages.md` 6.9); the signing budget's timer is set again from it after a restart (`terms.md` 3) |
| `0x00010016` | `start_received` | Member | The signed `start` bytes | Nothing; consulted when `round_propose` arrives |

**Round (0x0002)**

| Type | Record | Kept by | Contents | Saved before |
|---|---|---|---|---|
| `0x00020002` | `round_started` | Both | Round id, funding outpoint, purpose, attempt, and the tier and item indices the party is about to send nonces for (`signing-round.md` rule S1). Small, never removed: the monotonic record of rounds started | Member: `round_nonces`. Host: `round_propose` (its own nonces are in `round_all_nonces`, which comes later). Same batch as a `guard` record |
| `0x00020004` | `round_proposal` | Both | The signed `round_propose` bytes, as sent or received | Same batch as `round_started`. Kept for evidence and for the rebuild; MUST NOT be compacted away while its factory is live or any check still reads it: the zero-balance gate re-reads record 64 (`payout_scripts`) from it (`safety-rule.md` 12; record `payout_index`). Once the round is resolved and its factory is not live (aborted, abandoned and archived, or dead), it may be dropped, because `exposure` keeps what C7 and C4(d) need |
| `0x00020006` | `exposure` | Member | (Purpose 4, a cooperative close, 2026-12-09: round id, tier 0, the funding outpoint, **the close's unsigned bytes and txid** in place of the funding transaction and the tree digest, the member's own amount and script, the `check_id`, then the fields below from the time on. It is the durable start of the close's pause, `safety-rule.md` C13; `close.md` 6.4.) Round id, tier, funding outpoint, **the funding transaction** (as in `round_propose`, without witnesses), **the tree digest** (`messages.md` 7.12), for each item it signs: index, spent outpoint, signature digest; the time it was saved, in ms on the engine's keep clock (wall time, never back: the unfinished deadline counts from it, across starts); and, last, the signed `round_partial_sigs` bytes (whose scope is the round's lobby: what keeps a leave refused, `local-api.md`), so that the record ends in a signature | `round_partial_sigs`. **This is the C7 record, written before the first partial signature for that outpoint.** One batch: the record and the bytes it releases. Never compacted away: C7 compares tree digests with it, and C4(d) watches the funding transaction's inputs from it (review 3, F7) |
| `0x00020008` | `round_signed` | Both | (Purpose 4: the close's final signature, so the member holds the close fully signed and can broadcast it, `close.md` 6.4 step 6; in the batch with `close_status` 1.) Member: final signatures for its items. Host: final signatures for every item, and the signed `round_tier_result` bytes for each member | Member: `round_ack`. Host: the `round_tier_result` messages |
| `0x0002000a` | `round_completed` | Both | Member: the signed `round_complete` and `round_ack` bytes, field 8 the tip it acked at (`u32`), field 12 its own leaf depth the ack was judged with (`u8`, below 32; absent: none known, and the acked factory is not followed from this record but brought to the person's attention), and, saved again when the host gives the acked attempt up, field 10: the host's signed `round_abort` (`messages.md` 7.9; acted on once). Host: the signed `round_complete` bytes | Member: `round_ack`. Host: `round_complete` |
| `0x0002000c` | `ack_received` | Host | Member's contribution key, the signed `round_ack` bytes | Signing the funding (H1) |
| `0x0002000e` | `round_ended` | Both | Outcome: aborted, failed, **abandoned** (a funding or unfinished deadline passed, or, reason 12, the seat's epoch was replaced by a restore while the round was unresolved: `messages.md` 6.4 BD2), **dead** (a funding input spent by another buried transaction), **funded, not live** (its own funding buried, but not live for this member, `safety-rule.md` section 2), or live; reason; evidence if any; for the host, the blamed participants (field 8, a participant set: the old `u32` while none is at or above 32, else 32 bytes; see the changes of 2026-12-15). A later record may move abandoned to live, dead or funded, not live | Nothing; the identifier is already refused by `round_started`. A dead round's records stay in the journal and are no longer consulted (review 3, F6) |
| `0x00020010` | `exposure_archived` | Member | Field 2 the lobby (32); field 4 the round ids (32 each, 1 to 16) of its attempts that are Abandoned when the wallet drops the lobby under the watch budget (`safety-rule.md` C7). Those attempts are archived: kept, no longer consulted by the closed-seat refusal of a join (`closed_seat_followed`) or by "No attempt after an abandonment", and no longer followed. An attempt of the lobby saved later is not named, so it is followed and checked as usual. A lobby with more than 16 such attempts is not archived (fail closed: its join stays refused). Never compacted while an exposure record of the lobby exists | Nothing; saved in the drop's batch (its `watch_dropped`, `lobby_ended` and `slot_closed`, or the funding engine's `funding_status` "dropped" alone when the seat was already closed), so a restart never keeps the drop and forgets the archive |

**Funding (0x0003)**

| Type | Record | Kept by | Contents | Saved before |
|---|---|---|---|---|
| `0x00030002` | `funding_plan` | Host | The unsigned funding transaction and the coins it spends, which the wallet now holds back from any other use | `round_started` of the attempt that uses it (the outpoint is in the identifier) |
| `0x00030004` | `funding_signed` | Host | The signed funding transaction | Its broadcast; rebroadcast from it after a restart |
| `0x00030006` | `funding_status` | Both | Txid, state (broadcast, seen, confirmed at height h with n confirmations, buried, reorganised away, input spent elsewhere), height; for the member also the height at which it sent its ack (the start of the funding deadline), and, in its first status, the tree digest of the round acked (field 40: one factory per outpoint and tree; another ack of the same outpoint is refused, never judged by this one's deadline). Member state 9, dropped: an Abandoned factory no longer followed under the watch budget (`safety-rule.md` C7), saved in the batch of its lobby's `watch_dropped` where the lobby is still held; a start does not follow it again | Telling the user; C11's "live" decision is taken from it |

The host keeps the per-member results while a member can still need them: until the creation is live, dead, or past the members' deadlines and a grace after a failed lobby (`messages.md` 7.6, `safety-rule.md` H12 as rewritten in P4.5).

**Funding (0x0003), numbered now for the zero-balance gate** (`safety-rule.md` 12)

| Type | Record | Kept by | Contents | Saved before | Release |
|---|---|---|---|---|---|
| `0x00030008` | `tree_profile` | Member | The factory's profile as the zero-balance gate derived it at C11, and what it was derived under. Fields: 2 scope, 4 funding outpoint (36), 6 profile (`u8`: 1 INTERIM, 2 design 2; value 2 is reachable from the first design-2 build, Slice 2: a tree built on the pin with the builder's end height 0, nSequence 1 and the payouts, `safety-rule.md` C8 builder end height row; S4, 2026-12-08), 8 the builder pin (the import's commit id, 20 bytes) and 10 the builder's version number (`u32`) under which the byte comparison was made, written as 2 for a factory whose saved proposal names spare rule 1 (`terms.md` 4.2a; #234 fix round 1, D-b03spec-10) and 1 otherwise; a version above the software's own is refused with "this factory needs newer software", writing nothing, 12 the tip (`u32`). One per live factory, never replaced: a later start derives the profile again, comparing bytes under this pin and only the semantic checks under a later builder; a profile that no longer passes is acted on as `safety-rule.md` 12 says (fail closed), not written over. Never compacted while its factory is not ended or dead | Anything credited in the factory; in the batch that makes it live (its live `funding_status`) | With the gate's code (piece C4): written by the member's funding engine at Live, with the profile derived from the held round at its ack and Gazpacho's builder pin (version 1); none when the profile was neither. Until the node holds design-2 rounds (pieces H1, G2) it derives INTERIM or nothing, so it writes 1 or none. The member still derives the profile from its held round's bytes at every check (`safety-rule.md` 12, "The gate in code") |
| `0x0003000a` | `funding_guard` | Both | The live-funding guard's entry for one live factory (`exit.md` C-8, C-9; register row 232; built on tentative owner decisions, 2026-12-07). Fields: 2 scope, 4 funding outpoint (36), 6 state (`u8`: 1 live, 2 reorganised (payments stopped), 3 void, 4 final, 5 unguarded (payments stopped for good)), 8 the watched funding inputs (36 each, one or two), 10 the burial depth (`u32`), 12 the tip (`u32`), 14 the amount lost (`u64`, state 3 only). State 1 first, in the batch of the live `funding_status`; then 2 when the funding falls below its burial, 1 when it is buried again, 3 when a watched input is spent by another transaction buried at the depth while the funding is unconfirmed (terminal: the payments stay stopped, `ended_how = void_funding`), 4 when the funding is 100 blocks deep, or when a full table (16 entries) lets go of its oldest live entry (never a reorganised or void one); 5 alone, in the batch of the live `funding_status`, for a factory that found every entry reorganised (fail closed). A void entry, read back or made, leaves the table for the stopped list (up to 32, with the unguarded ones). A start reads them back in order; the chain facts come back through the guard's watches before anything is decided | The payments it stops or lets run; the person's `funding_reorganised`, `funding_double_spent` and `funding_unguarded`; at a start, the exit engine of a void factory still armed is ended `void_funding` | Never compacted while state 2, 3 or 5 |

`funding_status` is written by the **funding engine only** (on both roles; the signing engine no longer writes it). **The member's first `funding_status`**, saved in its outcome batch with `round_completed`, is the anchored batch that starts its watches: it carries the funding transaction and every input C11 and C4(d) need, so the funding engine reads its own area only. A status is saved at each decision (acked, awaiting confirmation, broadcast, live, abandoned with the spend-back, dead, failed, live late), not at each confirmation; the chain facts are reported again by the watches at every start. Fields (TLV, every type even; open point 3 settled for this area): `funding_plan` 2 scope, 4 check, 6 attempt (`u16`), 8 mode (`u8`), 10 fee rate (`u64`, sat/kvB), 12 the unsigned transaction, 14 the spent outputs (per input: amount `u64`, script length `u8`, script), 16 the factory output's index (`u32`), 18 the tip when it was planned (`u32`, when known), 20 released (`u8`, H11); `funding_signed` 2 scope, 4 txid, 6 the signed transaction; `funding_status` 2 scope, 4 txid, 6 state (`u8`: 1 acked, 2 awaiting confirmation, 3 broadcast, 4 live, 5 abandoned, 6 dead, 7 failed, 8 live late (the host's funded late; the member's Live by C11's late branch), 9 dropped, 10 funded, not live (member, terminal)), 8 tip (`u32`), 10 deadline (`u32`), the member's first write 12 to 30 (funding transaction, vout, amount, script, ack tip, end height, own depth, whole tree, exit constants, funding deadline), a host's abandoned status 32 to 38 (the spend-back, its fee, its level, its input), a member's funded-not-live status 42 (why, `u8`: 1 not held, 2 left, 3 late: `local-api.md` 11.4 `funded_not_live`; required on state 10, refused on any other), a member's first status 44 (the profile the zero-balance gate derived at the ack, `u8`: 1 INTERIM, 2 design 2; absent when neither; refused on any later status). `docs/notes/funding.md` 3 has the table.

### 9.1 Records numbered now for the exit engine and the local API

Numbered after cross-spec review 1, under the same rules: `u32`, the high 16 bits the area of `PROTOCOL.md` 10.4 (0x0007 Exit and 0x0008 Watch are reserved there; 0x000d Local API is new and is to be added to that table), the low 16 bits the kind, numbered 2, 4, 6 … in the order below. **Every one is even** (must be understood): misreading any of them would change what the node signs, publishes, answers or shows, so a program that does not know one stops the start (section 6). Fields are TLV streams under `messages.md` section 4.2; their numbers are fixed with the code tables (open point 3). "Release" is the slice that writes them.

**Exit (0x0007)** (`spec/exit.md` 3.4, which gives each record's fields and the batch it belongs to)

| Type | Record | Contents | Saved before | Release |
|---|---|---|---|---|
| `0x00070002` | `exit_plan` | d; the path's txids in order, which output of each the next spends, anchor output per step; H_leaf; the constants in force; the dates of `spec/exit.md` 4.4; the tip estimate's anchor | The bundle's B4 and B5 are written from it; in the batch that makes the factory live, and again on every change (a date; the host's owed list) until `exit_started`, each replacing the last; fixed from `exit_started` on (`spec/exit.md` 6.8) | Slice 1.5 for the tree half (`spec/exit.md` 6.8 gives its fields), Slice 3 in full |
| `0x00070004` | `exit_started` | Reason; tip estimate, its anchor and the counted view; chain state; the commitment number chosen | The exit's first broadcast; same batch as the channel engine's stop | Slice 1.5 for the tree half (`spec/exit.md` 6.8 gives its fields), Slice 3 in full |
| `0x00070006` | `exit_step` | Step index; txid; `sent`, `confirmed` or `buried` with height, time or block hash; the server results. Under design 2 also the step's kind, `payout` or `distribution` among `local-api.md` 16.3's, and for a payout the shared outpoint it spends (S4, 2026-12-08) | Each step's first broadcast (`sent`) | Slice 1.5 for the tree half (`spec/exit.md` 6.8 gives its fields), Slice 3 in full |
| `0x00070008` | `coin_reserved` | Wallet outpoints used by a child | That child's broadcast | Slice 3 |
| `0x0007000a` | `fee_child` | Parent txid; child bytes; package rate; fee; which child it replaces | That child's broadcast | Slice 3 |
| `0x0007000c` | `exit_ended` | `ended_how` (the enumeration of `spec/exit.md` 6.8's `exit_ended` row, values 1 to 15; S4, 2026-12-08; value 6 `all_signed_close` is written when the cooperative close is buried at depth B, in the batch with `close_status` 5, `close.md` 8, 2026-12-09); amounts recovered from the confirmed transactions, per output the member received | Nothing | Slice 1.5 for the tree half (`spec/exit.md` 6.8 gives its fields), Slice 3 in full |
| `0x0007000e` | `bundle_written` | The bundle counter (storage 8.7.4 rule 4) | Nothing; in the batch that rewrites the bundle | Slice 3 |
| `0x00070010` | `exit_sweep` | The host's INTERIM timeout sweep as built: its txid, the signed bytes, the tip (`spec/exit.md` 6.8) | Its first broadcast | Slice 1.5 |
| `0x00070012` | `exit_sweep_done` | A sweep settled, dead, retired or retired and held below the floor: its txid, how, the tip; on the host whether its last broadcast was refused for its fee by every server that answered (`spec/exit.md` 6.8) | Its inputs are offered again | Slice 1.5 |
| `0x00070014` | `exit_destination` | Host only: the factory's sweep destination, a receive index of the wallet's BIP 86 receive chain (`spec/exit.md` 6.8) | The factory's first sweep is signed; in its own batch, after the receive mark is raised past the index and kept (`storage-encryption.md` 10.5) | Slice 1.5 (INTERIM) |
| `0x00070016` | `exit_release` | Host only: outpoints released from the fee hold and the rate they are released at (`spec/exit.md` 6.8) | The released outpoints are offered again; in one batch with the spent preview id (`review_id_spent`) and the confirm's `request_id` | Slice 1.5 (INTERIM) |
| `0x00070018` | `exit_dest_returned` | Host only: a sweep destination handed back unpaid, to be reused only by a later sweep destination, lowest first (`spec/exit.md` 6.8) | Nothing; in the `exit_ended` batch | Slice 1.5 (INTERIM) |
| `0x0007001a` | `payouts_held` | Member, design 2 (S4, 2026-12-08). For each payout of the payout path and for the distribution transaction: the spent outpoint, the kind (tree, channel, spare, distribution), the full signed bytes, the txid, the member's own output index and amount, and its pre-built anchor-only child; **and the member's leaf transaction**, fully signed (the spend of the leaf kickoff's output into it for leaving alone before E; from E, in a one-member leaf, that output's own payout, the kickoff payout, is held among the payouts and sent instead, B0-1, `spec/exit.md` 3.1). One per acked design-2 attempt, never replaced. **Part of the member's independent copy** (register row 151): the same contents go to a counting tower as a payout backup (`watchtower.md` 2.6) or to the member's folder copy, and the wallet credits nothing above `UNPROTECTED_MAX` in that factory until that copy acknowledges them. Without it a member whose device is lost before E, while the host is gone after publishing its path to the leaf kickoff, cannot spend its channel or spare output: only it held those payouts and its leaf transaction | The `round_ack` (`spec/exit.md` 3.3): saved in the member's round-outcome batch, with `round_completed`, and written to the bundle (`spec/exit.md` 6.6) before the ack is sent. The batch that makes the factory live (C11) does not write it; it re-checks it (the zero-balance gate, `safety-rule.md` 12) and saves `tree_profile` (fix round 1, revd2sa M1) | Slice 2 |
| `0x0007001c` | `force_plan` | Host, design 2 (S4, 2026-12-08). For each member m: m, its depth d, its missing tree steps, `host_notice_at(m)`, `host_spare_by(m)`, `host_force_by(m)`, `host_stop_credit(m)`, and the constants they were computed with (B, A, M_host, S_spare, PAY_STOP, `FORCE_NOTICE_LEAD`); once the host has told a member it will be forced out, each such member and the height of its notice (`spec/exit.md` 4.4, H6; 2026-12-09); appended at the end (Slice 3, 2026-12-12, proposed): each member whose `close_request` the host accepted and the tip T_recv it arrived at, saved before the host's first broadcast for that member (`spec/exit.md` CH-21, H-4) | Any credit offered to m; the notice to m (saved before it is sent; forcing m out waits on it); in the batch that makes the factory live, and again on every change, each replacing the last | Slice 2 |
| `0x0007001e` | `end_loss` | Host, design 2 (S4, 2026-12-08; `spec/exit.md` H20). For each member m still in the factory at `host_force_by(m)`: m, the channel's capacity, m's balance on the host's latest co-signed commitment (at most the capacity) and the spare liquidity under m, and the height; the host stands to lose capacity minus balance, and the spare, to m at E (`spec/exit.md` 7.2 item 1; 2026-12-09: the capacity alone was recorded before) | Nothing; written at `host_force_by(m)` | Slice 2 |
| `0x00070020` | `exit_live` | The node's own (`core/node/exitslot.c`): a member's factory Live. Field 0 the scope (32 bytes); field 2 the funding outpoint that went Live (txid, u32 vout), when known; field 4 why no exit is offered (1 host's factory, 2 not tree half), when so. A plan whose funding is not field 2's is never offered (reviews of P4, H1) | Nothing; in the batch that makes the factory Live, again for a new funding outpoint, and with field 4 when the plan is refused at the M5 gate | Slice 1.5 |
| `0x00070024` | `exit_hold` | Host only: the tree's build inputs (the signer slot, the terms' tree parameters, every participant's factory key, the funding outpoint, amount and script; `spec/exit.md` 6.8). TENTATIVE | The funding's signature and broadcast: saved when the check before funding passes, ahead of them (a factory checked by an older build: in the batch of `exit_plan` that makes it live). Kept for the factory's life: compaction never drops it while the factory's `exit_plan` is kept, or, before a plan, while its funding can still go live | Slice 1.5 (INTERIM) |
| `0x00070026` | `close_plan` | Host (`close.md` 9, H40). The close check's `check_id`; for each member its amount b and the commitment number it was read at; the host's receive index and script; `close_feerate`; the tip. One record per close check, replaced only by a new check | The first `round_propose` of the check; in the same batch as the host's `round_started` | The cooperative close piece |
| `0x00070028` | `close_status` | Both (`close.md` 7, 8). The funding outpoint; the close's txid; the round id; the member's amount (0 if none); state: 1 held, 2 sent, 3 seen, 4 confirmed at height h, 5 buried, 6 dead (the funding output spent otherwise and buried), with height and block hash | Member: the close's first broadcast (state 1 in the batch with `round_signed`); the host likewise. The member's burial batch also holds `exit_ended` and the bundle's removal of the factory | The cooperative close piece |
| `0x0007002a` | `close_basis` | Both (the node's own; `close.md` 9). What a party holds of a Live factory for its cooperative close, since its lobby and creation round leave memory: the scope; the role; the funding outpoint, amount and script; every participant's factory key, contribution key and binding (host first); this party's index; E; the terms' version and frozen digest; the chain; the close's rate floor and ceiling; the host's key and this party's lobby key pair (epoch, index); a member's host address. One per factory, replaced by a later attempt's check before funding (host) | Member: in the batch of `exit_live` that marks the factory Live. Host: in the batch of `exit_hold` at the check before funding | The cooperative close piece |
| `0x0007002c` | `exit_spend` | Both (B0-10, register rows 234 and 239; 2026-12-12; `local-api.md` 19.2). One automatic spend of an exit engine judged by the absolute fee cap (`gazpacho/feecap.h`): field 0 the scope (32); 2 what (u8: 1 a tree step with its anchor-only child, 2 a design-2 payout, 3 a W2 fee bump, 4 a host sweep, 5 a solo-tree payout's child the person chose, `local-api.md` 16.3a, with field 10 the confirmed amount; 2026-12-17; 6 a step's wallet child (B0-15, 2026-12-15, reworked 2026-12-19; `exit.md` 5.4: at the estimate, never a climb; 5 when #260 began, renumbered at its merge of main): one per push, each a fresh txid; the host's path's children are the caller's, the same what); 4 the txid (32); 6 the amount (u64: a step's or a sweep's, all it pays out; a payout's, the member's own output; a bump's, the child's output); 8 the fee in sat, the whole package's (u64: a bump's, the payout's fixed fee plus the bid); 10 the cap (u64); 12 the verdict (u8: 0 within the cap, 1 over it and sent: a fee fixed at signing (a step, a payout), or a bump's bid below the gain; 2 refused and asked); 14 the value at risk (u64: a step's or a payout's, the input it spends; a bump's, the gain; against the host's leaf transaction, what waiting can lose, the kickoff payout less b, B0-1 fix round 4; a sweep's 0); 16 the tip (u32); 18 for a fee bump, the payout it carries (32), and for a step's wallet child (what 6) the step it carries (32), field 8 then being the step's own fee plus the child's, field 14 0 (the child's fee is from another wallet coin: no gain, so over the cap it is asked, never sent; #260 fix round 1); 21 (odd, B0-1 fix round 2, 2026-12-14) for a fee bump sent (verdict 0 or 1), the child's signed bytes; 23 (odd, B0-1 fix round 3, 2026-12-14) for a fee bump, sent or refused, how many of the payout's earlier bids the node refused for their fee (u32; each bid counted once; no bid climbs past a refused one once the plan's A are counted). The activity ledger writes its entry from it in the same batch; the engine's load reads a refused one back, so it is not saved again, and from a payout's last bump its last child and bid (the payout's own amount less field 6; the child must still spend the payout's own output and pay its script, and pass the program's signature check against that output: otherwise the child and its bid are dropped and the payout bids anew from its anchor-only child, the journal still loading; B0-1 fix round 4), the highest field 23 of its bumps (an ask's above its bid's own meaning that bid's refusal is counted already), and from a refused one the cap it was asked at, so a start neither bids past the member's own child, nor climbs more than one run would, nor asks again at the same cap | Within or over the cap: in the batch of the step's `sent` (or the sweep's `exit_sweep`), before its first broadcast. Refused (a bump or a sweep only): a batch of its own, and nothing is broadcast; a sweep's once per txid (the engine's last 32 refusals, kept across restarts), a bump's once per payout and cap (B0-1 fix round 3: a cap raised too little is asked again, though the child is the same) | B0-10 |
| `0x0007002e` | `payout_hold` | Member only, solo tree (`spec/exit.md` 6.4a step 3, rule (iv), owner 2026-12-17; job solospec). One per held payout: field 0 the scope (32); 2 the payout's txid (32); 4 the first contest seen (u8: 1 competitor, 2 occupant; a competitor once seen stays 1; history for the screen only, it never makes a hold live); 6 the tip it was first seen at (u32); 8 the highest package rate of the holder seen, sat/kvB (u64; never lowered; Z of the screen); 10 **H**, the highest fee any automatic child the wallet ever signed on this payout takes from the member's output (u64; never lowered; each at most the fee help preset's L of its moment, at most 25% (2026-12-20, [TENTATIVE, owner to confirm]; until then min(o(r), 25%)); raised in the batch of that child's `exit_spend`, before its first broadcast, so the record is first written by the first automatic child when no contest came before it, fields 4, 6 and 8 then absent until a contest (D-solo4-4); the wallet never signs an automatic child below it); 12 the highest amount the person confirmed (u64; 0 none; never lowered); 14 the latest confirm's `request_id` (16); **16** (fix round 1 of #350) the txid of every child the wallet signed on this payout, automatic or chosen, n x 32 bytes, n from 1 to 256, absent while none, in the order signed (fix round 3 of #350, D-350-9: the wallet never signs a second child at the same fee, a push at the same fee sending the held child's bytes again, and each new child takes at least the relay increment more than the one before, so the order signed is the order of fees; a new child on a full list drops the first, the cheapest, which the held child replaces wherever it is pushed, so it is never taken for a hold (`exit.md` 6.4a step 3), and no child is ever refused for room): the wallet never takes its own child for a conflict, after a restart too; **18** (fix round 1 of #350) present only while a hold is live: the contest (u8, 1 or 2), the tip it began at (u32) and whether its raised alert was given (u8, 0 or 1), so that a restart neither alerts a continuing hold again nor loses its resolved event. A record whose H or choice is above 25% of the member's output is refused as corrupt. Unknown fields: odd skipped, even refused, as for every record | First seen: a batch of its own before the first bid against it. Raised Z: a batch of its own. A hold's start, its raised alert and its end: field 18 written or cleared in a batch of its own, before the event is shown. Each child's txid (field 16): in that child's `exit_spend` batch, before its first broadcast. The person's choice: in one batch with that child's `exit_spend` (field 2 = 5) before its first broadcast, and with the spent preview id. Dropped in the batch that records the payout buried | The solo tree's code (solo-4) |

**Watch (0x0008)**

| Type | Record | Contents | Saved before | Release |
|---|---|---|---|---|
| `0x00080002` | `spend_seen` | Outpoint; spender txid; classification (`spec/exit.md` section 8) | Any response | Slice 3 (Slice 1.5 for the tree's outputs) |
| `0x00080004` | `response_sent` | Trigger txid; response bytes; deadline | The response's broadcast | Slice 3 |

`exit_plan`, `exit_started`, `exit_step`, `exit_sweep`, `exit_sweep_done`, `exit_release`, `exit_ended`, `coin_reserved`, `fee_child`, `spend_seen`, `response_sent`, `payouts_held`, `force_plan` and `end_loss` are never compacted while their factory is not `ended` or `dead` (`spec/exit.md` 10.3; the last three S4, 2026-12-08). `exit_destination` and `exit_dest_returned` are never compacted: they are small, and the receive pool's handed-back indexes are computed from them.

**Order rules for the Exit records** (checked on reading, as section 3.4's). An `exit_ended` needs an `exit_started` of the same scope in an earlier batch or in its own batch; the two share a batch only when a host plan ends `funding_spent_elsewhere` without having started (`spec/exit.md` 6.8, "The automatic start"). An `exit_plan` after `exit_started`, an `exit_ended` with no `exit_started`, a second `exit_destination` for one scope, or an `exit_dest_returned` whose index is not the scope's `exit_destination` is a corrupt journal.

**Local API (0x000d)** (`spec/local-api.md` 7.5, which gives each record's contents and the batch it is saved with)

| Type | Record | `local-api.md` 7.5 row | Release |
|---|---|---|---|
| `0x000d0002` | `setup_state` | Setup state | S1 |
| `0x000d0004` | `words_checked` | Words checked | S1 |
| `0x000d0006` | `words_check_attempts` | Words-check attempts | S1 |
| `0x000d0008` | `conditions` | Conditions | S1 |
| `0x000d000a` | `conditions_copy` | Conditions copied at joining (same batch as `joined`). Reserved, not written in S1: the copy is `slot_opened` fields 20 and 24, in the slot's first batch | S1 |
| `0x000d000c` | `pause` | Pause | S1 |
| `0x000d000e` | `local_ids` | Local ids | S1 |
| `0x000d0010` | `known_host` | Known hosts | S1 |
| `0x000d0012` | `activity_entry` | Activity entries | S1 |
| `0x000d0014` | `request_id` | Request ids | S1 |
| `0x000d0016` | `set_aside` | Set-aside funds. Reserved, not written in S1: the amount follows from the terms in `lobby_opened` | 1.0.0 |
| `0x000d0018` | `sign_out_setting` | Sign-out setting | 1.0.0 |
| `0x000d001a` | `settings` | Settings | 1.0.0 |
| `0x000d001c` | `review_id_spent` | Review and preview ids spent | 1.0.0; Slice 1.5 for the host's recover preview (`local-api.md` 15.6) |
| `0x000d001e` | `host_node` | Host-node setting | 1.0.0 |
| `0x000d0020` | `chain_server_added` | User-added chain servers | 1.0.0 |
| `0x000d0022` | `while_closed_report` | While-closed reports | 1.0.0 |
| `0x000d0024` | `signing_setting` | Signing setting (draft 5) | S1 |
| `0x000d0028` | `close_approval` | Member: the person approved (1) or declined (2) a cooperative close of one factory, or withdrew either (0), with the time (`local-api.md` 16.5; `close.md` 4). Holds no secret: the close gate it opens is memory only | The cooperative close piece |

The fields of the records the API engine writes in P6a (`core/gazpacho/include/gazpacho/view.h`; `docs/notes/view-objects.md`). Each refuses an even field it does not know, as every record does:

| Record | Fields |
|---|---|
| `pause` | 2 state (`u8`: 0 off, 1 on, 2 held for signing), 4 since (`u64` ms), 6 the held lobbies' scopes (32 bytes each, at most 8; present exactly when the state is 2), 8 version (`u32`: the person's pauses and resumes) |
| `local_ids` | 2 scope (32), 4 local id (`lob_` and 1 to 60 of `[A-Za-z0-9_-]`; one scope per id); saved with the slot's `slot_opened`, in one batch, or alone at the start that finds a slot without one |
| `request_id` | 2 request id (16 to 64 of `[A-Za-z0-9_-]`), 4 method, 6 path (printable ASCII without `"` or `\`), 8 body digest (32), 10 answer status (`u16`), 12 the acted-on lobby's local id, 14 created (`u64` ms), 15 the answer's error code (odd: optional); saved right after the action's first save, in one batch |
| `settings` (2026-12-12, B0-4; built on tentative owner decisions of 2026-12-07) | 2 `wallet_lock_after_idle_s` (`u32` seconds: 300, 900 or 3600; 0 for `null`, never, on test networks only; absent: 900, the default), `local-api.md` 4.10 IL-2. 1.0.0's other fields of 20.4 join it with their own numbers. Saved alone, before the PATCH is answered |
| `signing_setting` | 2 `member_signing` (`u8`: 0 at_join, 1 auto, 2 when_unlocked), 4 `host_funding` (`u8`), 6 version (`u32`); in force from the next start |
| `activity_entry` (ledger edit 2026-12-08; built on tentative owner decisions of 2026-12-07) | 2 number (`u64`, from 1, never reused: the id is `act_` and the number), 4 at (`u64` ms), 6 kind (`u8`, `GZ_ACT_*`), 8 who decided (`u8`: 1 you, 2 the app, 3 the host, 4 the chain; a kind or a who this build does not know is still read at a start, numbered and its key kept, and the program does not list it: second review of #186, L2), 10 rule (`u8`, `GZ_RULE_*`; absent: none), 12 the lobby's local id (absent: none), 14 key (8 bytes: a digest of the kind, the scope and the act's identity. For an act whose record may be saved again unchanged in what it decides (a funding status: its status and txid, or the spend-back's bytes; a round's release: its round id; a start: its check id; a values version; a pause: its version), a second entry with a key already saved is never written. Every other act (a join, each ready or unready sent, a refusal, a leave or end, a drop, host fault evidence, a lobby opened) is saved once, for that act only: its key is made from its own number and matches no other, so the same act done again, byte for byte, is a second entry (fix round 1, review qr186 H1). The keys of the first kind are kept for the newest 2048 such entries: a record saved again after more of them writes a second entry for its act, one too many and never one missing), 16 facts (records of their own, types increasing: 2 txid (32, internal order), 4 amount, 6 fee, 8 fee rate per kvB (`u64` each), 10 the spent outpoint (36), 12 the replaced txid (32), 14 level (`u8`: 0 to 2, the spend-back's fee steps), 16 fit (18: class, term, yours `u64`, offered `u64`), 18 reason (`u16`), 20 conditions version (`u32`), 22 `member_signing` (`u8`), 24 height (`u32`), 26 fault (`u8`), 28 how (`u8`), 30 signed before (`u8`, a member's refusal: 1 if a partial signature was ever sent in the lobby, 0 if never, computed at the refusal from the member's own rounds and `signed` entries; absent when not known, second review of #186, L1)), 18 and 20 the terms as saved (the outer and current terms records' bytes), 22 the conditions as saved (`conditions`' encoding). Fields 16 to 22 are the saved copy: written once, never rewritten. Saved **in the same save as the record of the act it describes**; if it cannot be made, that save fails and the act is not done |

**Lobby (0x0001)** (the lobby engine, `core/lobby/`; layouts in `docs/notes/lobby.md` section 1. The other Lobby records are in section 9; the host's new current versions use `terms_version` there)

| Type | Record | Contents | Saved before | Release |
|---|---|---|---|---|
| `0x00010018` | `lobby_state` | Host: the lobby's state after a signing attempt, `u8`: 1 Open (a retry without the named seats), 4 Funding, 5 Active; Funding or Active may follow `lobby_ended` (a creation the signing engine completed stands). Member: its round's outcome: 1 a retry, then the spent start's `check_id` (32; the start is spent, and the member's answer too if it is to that check: an answer to a later check stands), or 4 Funding, 5 Active (the `u8` alone) | Host: the `lobby_status` that shows it. Member: anything that shows it; a restart then never hands the finished check to the signing engine again | S1 |
| `0x0001001c` | `seat_key` | Member: the seat's factory public key (33), the key epoch (`u32`) and the key index (`u32`) it was derived at (the pair's second index, `messages.md` 2). Fields: 2 scope, 4 factory key, 6 epoch, 8 index, 10 `bind_by_contribution` (64), the signature sent in the first `ready`. Every later `ready` of the seat sends field 10's bytes; neither the seed nor the contribution key's fresh signature is needed for it (`messages.md` 6.4, BD3). Type `0x0001001a` is skipped on purpose: it is reserved for tests, which use it as "not a lobby record" (`tests/lobby/test_lobby_v2.c`, `tests/lobby/fuzz_lobby.c`) | The seat's first `ready`: in the same batch as its `ready_sent`, or an earlier one, confirmed before that `ready` is sent (`messages.md` 6.4, BD3). Never replaced; at signing the derived key is compared with it (`signing-round.md` section 2, BD5) | S1 |
| `0x0001001e` | `payout_index` | Member: the lobby's payout index on the BIP 86 receive chain and its script. Fields: 2 scope, 4 index i (`u32`), 6 the 34-byte `payout_script`, 8 the index it replaces (`u32`, present when the earlier index was retired after a duplicate claim, reason 130, by the host's `lobby_status` or in a proposal: that index never returns to the pool, `exit.md` 3.4); at most three per seat, the newest in force. One per seat, used by every attempt of the lobby; the index is free for another seat only once this seat is closed and no partial signature was ever released under it, or every attempt that released one is Dead (or funded but not live), or the member left the lobby under the watch budget (`exit.md` 3.4; `safety-rule.md` C7). Saved in the same batch as the on-chain wallet's receive counter, so one index never goes both to a seat and to an address. Record 64 of `round_propose` needs no record of its own: it is kept within the proposal's saved bytes (`round_proposal`, saved with `round_started`), which the zero-balance gate re-reads (`safety-rule.md` 12) | The first `ready` carrying it (`messages.md` 6.4 record 64) | Slice 3 (design 2) |
| `0x00010020` | `watch_dropped` | Member: the wallet stopped following this lobby under the watch budget (`safety-rule.md` C7). Fields: 2 scope, 4 host key (33), 6 time (`u64` ms), 8 the round ids of the attempts it covered (32 each, at most 16), 10 the freed payout index (`u32`, absent if none). With it, the lobby's exposure records are archived: kept, not consulted (record `exposure_archived`, in the same batch, names them). Never compacted while an exposure record of the lobby exists | The `leave` it sends (reason 1), in one batch with that `leave`'s `lobby_ended` and `slot_closed`; the `watch_dropped` attention item is raised only after the batch is confirmed. So a restart never keeps the `leave` and forgets the drop, or the reverse | 1.0.0 (with the watch budget) |

### 9.2 Channel and payment records (Slice 2; SL2-A5d, 2026-12-08)

Built on tentative owner decisions (2026-12-07); not itself reviewed; SAFE lane. Numbered under 9.1's rules, in the areas `PROTOCOL.md` 10.4 reserved: **0x0005 Channel** and **0x0006 Payment**. Every type is even. Field 2 of every Channel record is the `channel_id` (`messages.md` 14.1), and field 2 of every Payment record is the payment's own id (the payer's `request_id`, the payee's `payment_hash`, the host's `ch_in` and HTLC id). Field numbers are fixed with the code tables (open point 3). "Anchored" means the batch holding the record is an anchored batch (section 4 step 4), so a journal rolled back without a restore is detected (`storage-encryption.md`; `channel.md` CN-9). Where both roles keep a record, the host keeps it for its own commitments and penalties as the mirror (`channel.md` 9.4, last paragraph).

**Channel (0x0005)** (`channel.md` 9.4 names S1 to S5)

| Type | Record | Kept by | Contents | Saved before | Anchored |
|---|---|---|---|---|---|
| `0x00050002` | `channel_open` | Both | The channel index c (`docs/notes/keys.md` 12.2), as reserved in its `channel_index` record, and the epoch; the role; `channel_id`; the funding outpoint and amount (CN-1); every record of both opening messages (`messages.md` 14.2); K's receive index (member); the alias once received | `accept_channel` (member); `funding_created` (host), once both openings are known (SL2-B9 spec pass, 2026-12-12; it said the opening message that carries a key derived from c, which the host cannot meet before it has the member's keys) | Yes |
| `0x00050004` | `penalty_record` | Both | The header of `exit.md` CH-19's penalty record: the revocation basepoint's (epoch, c), the other side's delayed-payment and payment basepoints, `use_revocation_leaf` = 1, `to_self_delay`, the channel output, the `payout_script` | In `channel_open`'s batch | Yes |
| `0x00050006` | `commit0` | Both | **S5**: commitment 0 of both sides, the own one completed and fully signed (CN-8) | `funding_signed` (member); counting the channel as stored for the `commit0` hook (host) (SL2-B9 spec pass, 2026-12-12; it said "the first partial signature in the creation round", which `channel.md` 8.1 contradicts) | Yes: the channel engine marks S5's batch anchored itself |
| `0x00050008` | `signed_other` | Both | **S1**: the update set it covers, the other side's commitment number, that commitment's txid and every HTLC transaction's txid with the signatures sent (CN-13, CH-24) | `commitment_signed` | **Yes** (below) |
| `0x0005000a` | `own_commitment` | Both | **S2**: the own commitment n + 1 fully signed (CN-8); n marked revoked, its signed form erased and its txid kept; the other side's HTLC signatures; every payment output's hash, amount, expiry and direction; the signed anchor-only children | `revoke_and_ack` for n | Yes |
| `0x0005000c` | `revocation_in` | Both | **S3**: the `(n, secret)` entry of the penalty record; the penalty ladders of the other side's commitment n; the penalty-file entry; the backup counter and the tower blobs' ciphertexts (`watchtower.md` 2.4). Same batch as a `guard` record with this channel's `revoked_high` = n (`safety-rule.md` R6) | Anything that depends on the revocation: a fulfil, a credit, a tower send | Yes |
| `0x0005000e` | `release` | Member (the payee) | **S4**: the payment's channel HTLC id, `payment_hash` and preimage (CH-10); for a payment, the invoice it matched (PM-14's checks passed) | `update_fulfill_htlc` | Yes |
| `0x00050010` | `local_secret` | Host | Its random per-commitment secrets for the numbers whose points it has sent or is about to send (`exit.md` CH-OP-3) | The message carrying the point (`open_channel`, `channel_ready`, `revoke_and_ack`) | No |
| `0x00050012` | `refused` | Member | An `update_refused` sent: the update, its id and the limit (`messages.md` 14.8) | `update_refused` | No |
| `0x00050014` | `channel_status` | Both | Frozen (CN-18, `exit_started`), failed (13.3) or closing (`close_request` sent or received), with the reason and the tip. Slice 3 (2026-12-12, proposed): a member's request writes two closing entries, reason `request_saved` (tip T_req, before the person is told it is accepted) and reason `request_delivered` (tip T_sent, once, before the first send on a live connection); the reasons' encoding comes with CN-OP-1 (`spec/exit.md` CH-21, 4.4) | `close_request`; the first action of the new status | No |
| `0x00050016` | `chan_spend` | Member | An automatic spend of the channel (its penalties, register row 234): the channel's spend count after it, whether the channel is on chain, and the txids broadcast; field 9 (odd, B0-10, 2026-12-12) each penalty as the absolute fee cap judged it, 101 bytes each: its txid, the outpoint it spends (txid, u32 vout), what it pays the member, its fee, its input's value, the cap and the verdict (u8, as `exit_spend`'s field 12; a refused one is not among the txids broadcast). The activity ledger writes one entry per item | The broadcast it records | Yes |
| `0x00050018` | `locked_claim` | Member | One claim of the locked watcher's log `watch.gzl`, recorded at the next unlocked start (`storage-encryption.md` 8.7.4 rule 6; owner Q10): field 4 the claim's 117 bytes (`written_while_locked` = 1), field 6 `chain_checked` (0 when recorded; a second record with 1 once the chain shows the penalty spending the outpoint the node's **own** penalty spends). Recorded only for a penalty the node's own penalty file holds; shown as fact only with `chain_checked` = 1. The log is started again once this batch is durable | Contacting the host (the claims are recorded before any peer message) | Yes |
| `0x0005001c` | `channel_index` | Both | The channel index reserved before any key of it is derived (`docs/notes/d2-open.md` 4.1). Fields: 2 `channel_id` (the leaf txid of the proposal's tree); 4 epoch; 6 c; 8 role; 10 `scope`; 12 `round_id`; 14 the slot's key index, under which the node records c with the signer at every start (B9-4, D-b94-1); 16 the member's participant position (host); 18 state (1 reserved, 2 used, 3 retired when the attempt is Dead, never at Abandoned; states only rise); 20 the member's leaf depth d. c comes from one in-memory allocator per (epoch, role), seeded at start from the epoch's `channel_index` and `channel_open` records for the role and advanced when a reservation enters a batch, never lowered (fix round 1 of #243). Reused only for the same (`channel_id`, `round_id`). Two reservations of one (epoch, role, c) with different `channel_id`s are a corrupt journal | Any derivation of a key of c: in the member's `round_signed` batch (before its first partial signature); in the host's tier-result batch (before its first `open_channel`) | Yes |
| `0x00050020` | `release_ladder` | Member (the payee) | **J-1**: the claim ladder signed at release on the host commitment that carries the payment, with what re-derives the seal (section 9.2a) | `update_fulfill_htlc`: in the release (S4) batch, immediately before its channel record | Yes |

**The snapshot fields** of `commit0` to `channel_status` and of every Payment record: section 9.5 (journal step 1, 2026-12-18).

**S1 is anchored too** (2026-12-08; a [DEVIATION], stricter than `channel.md` 9.4, which marks S2 to S4 in draft 1.3). A rollback that loses S1 lets the member co-sign a second host commitment of the same number, which CN-13 exists to prevent: one secret would then revoke both, and the tower would know only one. S5 is anchored as a batch of its own: the channel engine marks it so (fix round 1 of #243, 2026-12-13, revbsa L-5; it said S5 sat in the creation round's `round_signed` batch, which is no longer so).

**Payment (0x0006)** (`payment.md` 8: P1 to P7)

| Type | Record | Kept by | Contents | Saved before | Anchored |
|---|---|---|---|---|---|
| `0x00060002` | `invoice` | Payee | **P1**: preimage, `payment_secret`, amount, `c`, expiry, the channel, the invoice string | The invoice is returned (`POST /invoices`) | Yes |
| `0x00060004` | `payment_out` | Payer | **P2**: `request_id`, the invoice, `payment_hash`, `amt_in`, `h_in`, the channel and HTLC id | `update_add_htlc` | Yes |
| `0x00060006` | `payment_in` | Payee | A committed incoming payment: the channel HTLC id, `payment_hash`, amount and expiry only. PM-14's checks 2 to 6 run only once the payment is irrevocably committed, after S3. Their result goes in `release` (S4) when they pass, or in `payment_result` when the payment is failed back (fix round 1) | In the S2 batch that commits it | (S2's) |
| `0x00060008` | `forward` | Host | **P3**: `ch_in` and its HTLC id → `ch_out` and its HTLC id; `payment_hash`, `amt_in`, `amt_out`, `h_in`, `h_out` | The outgoing `update_add_htlc` | Yes |
| `0x0006000a` | `forward_preimage` | Host | **P4**: the `forward` it belongs to, the preimage | The host's record of any commitment containing the fulfil's removal (its S2 mirror on `ch_out`), in an earlier batch or the same one. So also before its next `revoke_and_ack` or `commitment_signed` on `ch_out`, and any message on `ch_in` (decision S2-D4; `payment.md` PM-11 step 3, fix round 1) | Yes |
| `0x0006000c` | `forward_resolved` | Host | **P7**: the `forward`, how it ended (fulfilled upstream, failed back with its code) | Failing back on `ch_in` | No |
| `0x0006000e` | `payment_result` | Payer, payee | **P6**: `done` (with the preimage, for the payer) or `failed` (with the reason), once the removal is irrevocably committed | Showing `done` or `failed` | No |
| `0x00060010` | `payment_state` | Payer, payee, host | The payment engine's whole state after a call that saves but writes none of P1 to P7 (the channel part's; its fields stay with the code tables, open point 3) | The actions of the call that saved it | No |

**Order rules** (checked on reading, as 3.4's). A Channel record other than `channel_open` and `channel_index` needs a `channel_open` of its `channel_id` in an earlier batch or its own. A `channel_open` that carries the funding-outpoint field (field 30, 36 bytes: the txid, then the output index as a big-endian u32; every channel opened inside a creation round) needs a `channel_index` of its `channel_id`, epoch and c, at state 2 (used) or above, in an earlier batch or its own: the node saves state 2 in the `channel_open`'s own batch (B9-5). A `channel_open` without that field (a test-build `CHP_CMD_OPEN` channel opened without a reservation) needs none (SL2-B9 spec pass, 2026-12-12; keyed on the field in fix round 1, revbsa L-7). `revocation_in` for n needs a `signed_other` covering n + 1, and its numbers strictly increase. `release` needs a `payment_in` with the same HTLC id. `forward_preimage` and `forward_resolved` need their `forward`. A `forward_preimage` in a later batch than the host's S2 mirror of a commitment that removes its payment by a fulfil is a corrupt journal. A second `forward` for one (`ch_in`, HTLC id), or a second `payment_out` for one `request_id`, is a corrupt journal. `release_ladder` and its channel record follow 9.2a's rule 3.

**Compaction.** Channel records are never compacted while the channel output is unspent, or while any penalty of the channel may still be needed: until the output is spent by a payout or a current commitment and buried, or a revoked one is answered and its penalties buried (`exit.md` 4.4, the watch interval does not end at E). `invoice` is kept until it has expired and is not pending. The payee's live record may drop an invoice earlier, when its slot is taken under `payment.md` PM-3a (paid, or expired unpaid, and no payment for its hash on record; job invslots, 2026-12-17): the batches before keep it until compaction, which may then drop it. `forward`, `forward_preimage` and `payment_out` are kept until both channels' payments are resolved and every claim is buried.

**SL2-A7's additions to the Exit and Watch records** (register row 185). They follow DESIGN-2-BUILD S4's numbering of `exit_ended.ended_how` (values 1 to 15, pull request #167) and add one value: **16 `payment_on_chain`**, an exit that ended with the member's payment claimed on chain. If #167's numbering changes before merging, this is the next free value after it. `spend_seen` gains the classes **S10m** (the member's own claim of a payment output: its HTLC-success, or its direct claim on the host's commitment) and **S10p** (a second-stage output of a host HTLC transaction spent by the member's second-stage penalty, or by the host after its delay), as `exit.md` 8 defines them (SL2-A5e). S10p was first named S14; fix round 1 renamed it, since S14 is a scenario in `exit.md`'s test table (review rev178a N-3). The record layouts are unchanged.

### 9.2a The release journaled: `release_ladder` (J-1, 2026-12-23)

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. SAFE lane; not itself reviewed. Source: `CLAIM-SAFETY.md` 6.1 step 3 ("sign the ladder for host commitment n ... journal it ... before anything is sent"), 6.6 (`journal.md`: "the ladder and the acknowledgements saved before `update_fulfill_htlc`") and 9.7 J-1.

**When it is written.** At a release (`channel.md` CH-12; the engine's `gz_che_fulfill`), once every release check has passed and before anything is saved or sent, the member's channel engine has its signer sign the claim ladder (CE-4, SG-2) of the payment on the host's latest commitment n. CH-12 already asks that no earlier host commitment be unrevoked, so n is the only one that carries the payment. The batch that releases the payment then holds, in this order: this record; the channel record with S4, its flags carrying bit `0x40`; the payment record (P5). A batch is stored whole or not at all (3.2) and nothing it covers is sent before it is confirmed (4), so after a crash at any point the restarted program finds either neither record (not released: no fulfil left, the secret stayed; the release runs again, with a new ladder for the n current then) or both (released, with its ladder journaled). No state holds a released payment without its ladder. A batch holds one `release_ladder` at most: the payment engine releases one payment a ladder covers per call, and another waits for its next call (D-j1-9).

**Which releases carry it.** Every first release of a payment the host offered the member whose state is claim-safe (its `claim_delay` a D, CE-1) and whose output is on n. None for: a state of the layout before CE-1 (`GZ_CH_CLAIM_DELAY_LEGACY`: its host HTLC-timeouts carry nSequence 1, the signer refuses a ladder for it (SG-1), and it is claimed as before CE-1); a payment trimmed on n (no output to claim; it counts under `UNPROTECTED_MAX` as before); CN-18's keep (nothing is sent and the member claims on chain from its own commitment); a fulfil sent again (its ladder went with the first release).

**When it cannot be written, the payment is not released.** The signer refusing the ladder, an answer the engine refuses (no rung, more than 80, a rung longer than 384 bytes), or the node's own check of it failing (below, as at reading): nothing is saved or sent, and the payment stays committed and unreleased. No refusal is added: the engine answers `GZ_CHE_E_SIGNER`, the payment engine leaves the payment as it was and tries again at its next step, and the existing release deadline fails it back (`channel.md` 7.4: L8 at release sets `fail_back`, then `update_fail_htlc`), as for any release that cannot happen. A write or sync that fails is a storage failure (section 4): the node stops and sends nothing more, and the next start reads what the device holds (a torn batch is cut, 5 step 4), so the payment is not released. A node-side check failing on a ladder the engine took is a bug: the node stops before the batch is handed over.

**Fields**, ascending (an unknown even field is another version's: `version_mismatch`, 9.5's rule; an odd one is skipped):

| Field | Size | Meaning |
|---|---|---|
| 2 | 32 | `channel_id` |
| 4 | 1 | The entry kind: **1** the ladder. 2 (a tower's verified `stored` for the claim blob) and 3 (its `sealed`) are reserved for the hand-off to the towers (`CLAIM-SAFETY.md` 6.1 steps 4 and 5); no build writes them yet, and this one stops on them as another version's (`version_mismatch`) |
| 6 | 8 | The payment's channel HTLC id (the host's `update_add_htlc` id), as S4's field 14 |
| 8 | 32 | `payment_hash` |
| 10 | 8 | n, the host commitment the ladder spends |
| 12 | 32 | n's txid |
| 14 | 1 | The payment's index in n's state |
| 16 | 1 + the rungs | The rung count L (1 to 80), then each rung, lowest first: a big-endian u16 length (1 to 384), then the signed transaction with its witness, `<sig> <secret> <leaf> <control block>` (CE-4) |
| 18 | 33 + 64 × L | **CE-2** (`channel.md` 5.5a), a covered payment only: the host's cover key (x-only, 32), the count (u8, equal to L, at most 40), then the host's BIP 340 signature on each rung, lowest first (`claim_rung_sigs`, #376 `messages.md` 14.12). Absent for an uncovered payment. Checked on reading: its size exact, the count L, and each signature verifying by that key over its rung's sighash (rule 4's rungs) |

The seal s (`CLAIM-SAFETY.md` 6.1 step 3) is not stored; what it is derived from is: the channel (field 2), the payment hash (field 8) and n (field 10). Its key and derivation come with the claim blob, as does the blob's hash, which has no field yet (D-j1-4).

**Checked on reading** (each failure is a corrupt journal unless it says otherwise):
1. Every field present once, of its size; L and every length within the bounds above, the rungs filling field 16 exactly. An unknown kind or an unknown even field: `version_mismatch`.
2. A `channel_open` of its `channel_id` earlier in the journal, of role member.
3. The next channel or payment record is the channel record of the same channel with S4 and bit `0x40` (its field 14 is not compared with field 6: a batch that merges several payments' steps carries the last S4 id only). Any other record first, or the end of the batch, is corrupt; so is a channel record with bit `0x40` not preceded by a `release_ladder`, and a second `release_ladder` before its channel record.
4. Against that channel record's snapshot: n is the latest host commitment signed (`other_n`) and field 12 its txid; the host's payment of id field 6 has hash field 8, is released in this snapshot and was not in the channel's snapshot before it (so a record duplicated or replayed later is corrupt); the member's fulfil of it carries a preimage of field 8; state index field 14 of n is that payment, offered by the host; n's commitment, built from that state, has that txid; and the rungs are exactly the ladder CE-4 builds for that payment (`gz_ch_claim_ladder`: the count, and every byte but each signature), each carrying the preimage and a BIP 340 signature by the leaf's key that verifies.
5. **No release a ladder must cover loads without it** (M-1 of J-1's read, 2026-12-24; pre-launch, so no journal written before J-1 is honoured). In every channel record of the member, each payment of the host that the snapshot shows released and the channel's snapshot before it did not is the batch's `release_ladder` payment, or one no ladder covers: a state of the layout before CE-1, or a payment trimmed on n. A claim-safe state whose n does not carry the payment at all needs one too (the engine releases nothing there). CN-18's keep is told by the channel record's bit **`0x80`** (`GZ_CHE_REC_KEPT`: with S4 only; the fulfil kept in the member's own log, never sent); a record with `0x80` and no S4 is corrupt. Anything else is corrupt: a release whose ladder and bit `0x40` were both dropped no longer loads (until this rule it did, as a journal before J-1).

**What a start does with it.** The engine's restored state already holds the payment as released, so nothing is signed again for it, and its fulfil is sent again on reestablish as before (12.1). The node keeps each checked ladder's summary with its channel (the payment's id, n, L, the top rung's txid; logged `chan-ladder` at the start) for the holders that will take it from the journal: the towers' claim blob and the locked watcher's bundle (D-j1-5). Compaction: as 9.2's Channel records.

### 9.3 Wider-network payment records (Slice 5; `payment.md` Part 2, 2026-12-15)

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Specified with `payment.md` Part 2 draft 1, not itself reviewed; SAFE lane. Numbered in the Payment area 0x0006 after 9.2's last type (0x00060010). **`0x00060012` is skipped** (fix round 1, review rev264 M-1): it is the first-unknown sentinel of `tests/journal/test_journal_edges.c` (it asserts `gz_journal_type_known(0x00060012) == 0`), as #243 skipped `0x0005001a`. `0x00060014` to `0x0006001c` were checked unused on `main` and every open branch on 2026-12-15. The code piece adds them to `gz_journal_type_known` (`ports/storage/journal.c`) and leaves the sentinel where it is. A journal holding them, opened by an older binary, fails to load with `unknown_record`, which is closed; that downgrade is unsupported. Field numbers are fixed with the code tables, as 9.2's. Field 2 is the payment's own id, as 9.2's.

| Type | Record | Kept by | Contents | Saved before | Anchored |
|---|---|---|---|---|---|
| `0x00060014` | `ext_pay` | Host | **P8**: the member's channel and HTLC id; the signed quote (`payment.md` PW-3); the invoice string; `payment_hash`; `node_cltv_limit` | Calling the node's `pay` (`host-node.md` HN-1) | Yes |
| `0x00060016` | `ext_pay_result` | Host | **P9**: the `ext_pay` it ends; the preimage and the actual route fee, or the failure class (`host-node.md` 3) | Any message on the member's channel about that payment | Yes with a preimage; no for a failure |
| `0x00060018` | `ext_hold` | Host | **P10**: the member's channel; `payment_hash`; `amt_ext`; `fee_in`; `c_m`; `c_ext`; the member's `payment_secret`; the expiry; once made, the hold invoice string | Calling the node's `hold_invoice` (HN-3) | Yes |
| `0x0006001a` | `ext_hold_add` | Host | **P11**: the `ext_hold`; `h_ext`; the member's HTLC id; `h_out` | The `update_add_htlc` toward the member | Yes |
| `0x0006001c` | `ext_hold_end` | Host | **P12**: the `ext_hold`; the preimage (settled) or the cancel reason | With a preimage: the host's record of any commitment containing the fulfil's removal, so also the node's `settle`; with a cancel: the node's `cancel` | Yes with a preimage; no for a cancel |

**Fields added to 9.2's records** (odd, so an older reader ignores them): `invoice` gains `kind` (0 member-to-member, 1 external) and, for kind 1, the host's checked hold invoice string, `c_ext` and `fee_in`; `payment_out` gains the signed quote for a payment out (`payment.md` P2 of section 25).

**Order rules.** `ext_pay_result` needs its `ext_pay`; `ext_hold_add` and `ext_hold_end` need their `ext_hold`. A second `ext_pay` for one `payment_hash`, or for one quote id, is a corrupt journal. An `ext_hold_end` with a preimage in a later batch than the host's S2 mirror of a commitment that removes its payment by a fulfil is a corrupt journal.

**Compaction.** As 9.2's `forward` records: kept until the member's payment is resolved and every claim buried, and, for holds, until the node reports the invoice settled or cancelled.

**As built (Slice 5 piece 3).** Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. The engine saves its whole state (`gz_pay_persist_t`) on every SAVE. The record flags `GZ_PAY_REC_EXT_PAY`, `EXT_RESULT`, `EXT_HOLD`, `EXT_HOLD_ADD` and `EXT_HOLD_END` (`gazpacho/payment.h`) give the batch its type (`core/node/chanpart.c`), from `0x00060014` to `0x0006001c` in the order above. The fields live in `gz_pay_ext_t` (P8, P9) and `gz_pay_xhold_t` (P10 to P12). P8 also holds the invoice's expiry, `sent_at` and `sent_tip`, which give the bound of `host-node.md` HN-B1 L-1. The host's issued quotes (`gz_pay_quote_t`, PW-3) are saved before the quote is returned, in an untyped batch: they are not a 9.3 record. They are honoured until `quote_expiry` plus the host's grace and then dropped. `test_journal_edges` asserts that the five types are known and anchored, and that `0x00060012` and `0x0006001e` are unknown.

*Fix round 1 (review A of #285).* L-1: one engine call can save P8 to P12 together with a forward's `payment_in` or `resolved` (P7). The batch then takes the 9.3 type, so it is anchored. Batches without them map as before, so earlier journals still load (`gz_pay_record_type`; `test_payment_extpay` `record_types` checks every combination). L-2: the whole save is now 129,272 bytes (65,528 on main before piece 3). The host's tables (about 42 KB) and the members' `ext_str` (16 × 1,024) are in every member's record too, which is about 0.5 to 0.8 MB of journal per payment per side, with no compaction yet. Acceptable for signet and the milestone. Revisit before phones: encode per record, or leave the host's tables out of a member's record (D-s5p3-6).

### 9.4 The solo tree (2026-12-17)

Built on tentative owner decisions (2026-12-07). For a factory whose saved proposal carries `round_propose` record 54 = 1 (`terms.md` 4.2b). Every field below exists in the record's first format version; nothing here needs a migration.

- **`tree_profile`, field 10, the builder version: 3** for a solo-tree factory; 2 for a factory whose saved proposal names spare rule 1; 1 otherwise. It is written once, at Live, from the saved proposal's records. On every start the records are read again and the version they give is compared with the saved one: a difference refuses the factory (not loaded, nothing signed or written, the person told), and so does a version above the software's own ("this factory needs newer software"). Software built before this tree refuses record 54 in a restored proposal as an unknown even record and cannot load the factory; it fails closed and moves no money (`docs/design-2026-12/SOLO-TREE.md` 2; test RS-7).
- **`round_proposal`** keeps records 54 and 56 (when present) with the rest; the tree form is read from it, never from a flag, and checked against the byte profile of the held tree (`docs/design-2026-12/SOLO-TREE.md` 2). It is kept while its factory is live (13 point 2, unchanged).
- **`payouts_held`:** the kinds tree, channel and distribution only (no spare; no kickoff payout). Its "and the member's leaf transaction" clause does not apply: a solo-tree member holds the tree transactions of its path among its held tree, and from E it sends payouts only (`exit.md` 6.4a).
- **`channel_index`:** field 2 `channel_id` is BOLT 2's channel id of `channel.md` CN-1a's outpoint (the last tree transaction's txid XOR the output index); field 20 is the member's channel depth d (`terms.md` 4.2b). **`channel_open`:** the funding outpoint and amount of CN-1a (exactly c).
- **Several channels per member** (reservation 12): every Channel record, the tower's blobs (`watchtower.md` 2, keyed by (epoch, channel index)), the payout backup and the folder copy already key a channel by its index c, and a factory's records may name more than one c for one member. A solo-tree factory uses one c per member.
- **`payout_hold`** (`0x0007002e`, 9.1): a held payout at E under rule (iv) (`exit.md` 6.4a step 3). A start reads it back: Z and H are not lowered, a recorded choice is neither asked again nor spent twice, and no automatic child above the fee help preset's L (2026-12-20; until then min(o(r), 25%)) or below H is signed; every own child (field 16) is known again, and a hold live at the stop (field 18) stays live: no second alert, and one resolved event at its end. Saved leaf-pair factories never write it.
- **The bundle** (`exit.md` 6.6): step kinds 2 (leaf kickoff) and 3 (leaf transaction) never appear for a solo-tree factory; a B4 path list holding one for it is refused at write and at read. Step kinds 4 (`payout`) and 5 (`distribution`) are as today. A step kind for a sale step stays free (reservation 16).

**Backups** (`docs/design-2026-12/BACKUPS.md`, option C; `watchtower.md` 2.6). Each copy of a solo-tree factory, the folder copy and the tower's payout backup, carries the same three things as for any design-2 factory: the saved proposal with its records (54 included), `payouts_held` as above, and the channel's penalty material keyed by (epoch, channel index). A restore rebuilds the tree from the copy's proposal alone, applies the version check above, and refuses a copy whose records match no tree. It also requires the rebuilt payouts' txids and inputs to equal the copy's `payouts_held` exactly, and the profile derived from the rebuilt bytes to equal the records' (`safety-rule.md` 3a); a copy whose parts disagree is refused whole, never half-loaded (revssb L7). The wallet credits nothing above `UNPROTECTED_MAX` in the factory until a copy acknowledges its payouts (as today, register row 151).

### 9.5 The snapshot fields: sparse, with a layout tag (journal step 1, 2026-12-18)

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. SAFE lane. Source: `docs/design-2026-12/JOURNAL-STEP1.md` 3. A stop-gap (D-jstep1-6): per-payment records and a versioned encoding replace it later (`JOURNAL-COMPACTION.md`).

**Channel records** (`commit0` `0x00050006` to `channel_status` `0x00050014`, written by `core/node/chanpart.c` `save_batch`). Fields, ascending (`gz_rec_find` refuses any other order): 2 `channel_id`; 4 the engine's record flags (u32); then exactly one snapshot field: **6** the whole `gz_che_persist_t` (written before this step; still read), in its place, or **16** the sparse snapshot (written from this step on), after field 14; with S3, 8 the revoked number n (u64), 10 the penalty-file entries (the member's), 12 the guard's `revoked_high` (u64); with S4, 14 the release's update id (u64); with S3, last, **22** the counterparty's per-commitment secret for n (32 bytes; W2-0: equal to the snapshot's `their_last_secret`, else `GZ_ERR_CORRUPT`; absent in records written before W2-0). Fields 18 and 20 stay unused.

**Payment records** (`0x00060002` to `0x0006001c` and `payment_state` `0x00060010`, written by `pay_save_record`). Fields: 2 the record flags (u32); then exactly one of **4** the whole `gz_pay_persist_t` (still read) or **6** sparse. Fields 8 and 10 stay unused.

**A sparse snapshot** (`core/gazpacho/sparse.c`, `gazpacho/sparse.h`), in this order with nothing implied: `layout`, 8 bytes, big-endian, the struct's layout tag; `size`, BigSize, the struct's length; `runs`, BigSize; `runs` times a `skip` (BigSize, zero bytes), a `len` (BigSize, at least 1) and `len` literal bytes; then `tail` (BigSize, the zero bytes after the last run, always present). Every BigSize minimal. The writer encodes, then checks the encoding against the snapshot before the save is handed over; a mismatch is a bug and the node stops (fail closed, D-jstep1-2). A reader checks the whole encoding before it writes a byte, then zeroes the struct and fills it.

**Refusals.** `GZ_ERR_VERSION` (section 5 step 7's `version_mismatch`): a `layout` other than the reader's tag and other than an older tag it holds a decoder of (below), or a `size` other than its struct's (smaller or larger); a whole field (6 or 4) of any length but its struct's; an even field the reader does not know (channel: 2, 4, 6, 8, 10, 12, 14, 16, 22; payment: 2, 4, 6; odd fields are skipped). A whole field carries no tag and is read as having the **base tag**, the tag of its struct when this step was built (`GZ_LAYOUT_*_BASE`). `GZ_ERR_CORRUPT`: both snapshot fields or neither; a run or the tail past `size`; a `len` of 0; runs and tail not ending exactly at `size`; a byte after `tail`; a BigSize not minimal. Encodings the writer never makes but that describe the struct exactly (a `skip` of 0 between runs, zero literal bytes, gaps shorter than the writer's) are accepted: they cannot truncate or misplace a byte (review B of #315, N2). The record is sealed (AEAD), so a wrong tag or length cannot be disk damage: only another build writes it.

**The layout tag** (`gazpacho/layout_tags.h`, generated by `tools/gen-layout-tags.py`; D-jstep1-3, D-jstep1-4). The struct flattened into its leaves from clang's own record layout: each leaf's offset, size, element count, scalar class (unsigned, signed, byte array) and member path, arrays of structs expanded once with their count and stride, padding left out. The tag is the first 8 bytes of SHA-256 over the struct's size and its leaves in offset order (tag scheme v2): no type spellings and no target, so a journal moves between x86_64 and aarch64 builds as before. The member path is hashed so that two members of one type and size swapped change the tag (review B of #315, M2); a rename that keeps the meaning is listed in the generator's `RENAMES` (new path to old) and leaves the tag equal, and a rename not listed changes it (fail closed). The tag covers the layout, not the meaning: an enum renumbered, a flag bit or unit changed, or a member reused for another meaning keeps it, and is a change review must catch (review A of #315, L4). The header asserts `sizeof` and every leaf's `offsetof` and size, so a compiler or platform whose layout differs fails to build, never at a start. `tools/check-layout-tags.py` fails when the committed header is not the generated one (ctest `layout_tags_current`), and in CI against the base branch when a tag changes without a decoder of the old layout (marked `LAYOUT-DECODER 0x<tag>` under `core/`, with its round-trip test marked `LAYOUT-DECODER-TEST 0x<tag>` under `tests/`; for the base tag also on a journal of whole records) or without the `layout-break` label and a linked owner decision accepting that older journals stop with `version_mismatch` until a migration exists. A base tag never changes.

**Tags at this step** (scheme v2): `gz_che_persist_t` (18,200 bytes) `54b92bdf05501937` (with solo-3's `leaf_form`, #332, merged before this step; `f78f2ecf4f094bb6` without it, never released); `gz_pay_persist_t` (129,272 bytes) `10aaf9c2a3280118`; each is also its base tag.

**Tags since.** `gz_che_persist_t` `a5f3e7d937c62588` (claim safety CE-1, #354: the channel state's `claim_delay`, two bytes of what was padding before `member_balance`; size and every other leaf unchanged). Its decoder of `54b92bdf05501937` (the base tag, whole or sparse) reads the record byte for byte into the new struct, and its fix-up is what was signed: a channel saved before CE-1 had no D, its host HTLC-timeouts were co-signed with nSequence 1, so `gz_che_restore` marks every saved state `GZ_CH_CLAIM_DELAY_LEGACY` (1), whatever the old padding held. A legacy state's host HTLC-timeouts are rebuilt with nSequence 1; neither the claim ladder's builder nor the member's signer (SG-1, SG-2) treats it as claim-safe, so the member claims such a payment as before CE-1; states built after the restore take this build's D. A record of the new tag keeps each state's saved `claim_delay` (the D it was signed under), never the configuration's. Every state is built and saved with its resolved D, never 0 ("the default"): `gz_che_init` resolves a configured 0 once, so a later change of the default D (144 or 288, D-claim1-1) re-times no saved state. A saved value that is neither legacy nor a D (`gz_ch_claim_delay`), 0 included, stops the restore; `test_channel_engine`'s `ce1_default_change` restores under another D and rebuilds the signed transactions byte for byte. Only a build of the new tag holds that decoder. Tested by `tests/program/journal_sparse.py` steps 4 (whole) and 9 (sparse, written by `--test-layout-skew base` with the old padding filled; a build of another channel tag, `--test-layout-skew chantag`, refuses it), asserting each restored state's `claim_delay`, and by `test_channel_engine`'s `ce1_restore`.

## 10. What is never stored

- **Secret nonces**, MuSig2 secret session state, and the randomness they were made from (`signing-round.md` section 8). Not in any record, not in a payload "for debugging", not in the clear and not encrypted. A node rebuilt from its journal can therefore never recreate one, and a round found in progress is never resumed: it becomes Aborted, or Unfinished if partial signatures were sent (`signing-round.md` section 7).
- **The state of any random generator.** The randomness port reads the operating system at the moment of use in release builds.
- **Private keys and the seed.** They live in the wallet's key file, outside the journal; the journal holds key epochs and indexes, from which keys are derived again. A journal leak therefore reveals the user's history, not their keys.
- **BOLT 8 session keys** and handshake ephemerals.
- **Parts of a split message** (`messages.md` section 5): only whole messages are saved.

A test checks this directly: the simulator records every secret nonce it creates, and after each run the journal file is searched for those exact byte strings. No match is allowed.

## 11. Test vectors

Computed by `tools/spec-vectors.py`. **J1 to J6 are the clear format the code builds now** (`ports/storage/journal.c`), a stand-in that will not ship: the encrypted journal's vectors are storage's E5 (header), E6 (entries), E7 (tampering; E7f is J4's torn tail and E7a is J6's corruption) and E9m (the mark file). Their framing logic (marks, torn tails, order rules) is the same as the encrypted format's.

**The clear format** (salted after the confirmation review of PR 29, finding H1). The header is 88 bytes: `magic` ASCII `GZJOURNS` (8), `chain` (32), `salt` (32 random bytes, drawn once when the file is created), then a check (16): the first 16 bytes of SHA-256 over the 72 bytes before it. Every entry is framed as in section 3 up to `sequence`, then the clear payload, then a 16-byte check in place of the nonce and tag: the first 16 bytes of SHA-256(`salt` || the entry's own offset in the file as a `u64` || the entry's bytes from `length` to the end of the payload). `length` is 17 + the payload's length, at least 21, at most 8,388,625, exactly 25 for kinds 1 and 3, so incarnation entries and sync marks are 45 bytes. The check is computed incrementally over the three parts where they lie, with no copy and no allocation, so it cannot fail: want of memory must never turn into a wrong check on disk or a verdict of corruption (N1). The salt and the offset bind every entry to its file and its place, as the associated data does in the encrypted format: bytes a peer chose, written inside a record, cannot form an entry or a sync mark the scan accepts, because the peer does not know the salt. Draft 2's unsalted 8-byte check could be forged that way, and a forged mark inside a torn batch made the start refuse a torn tail as corruption (H1). The vectors use the salt `00 01 .. 1f`.

**J1. Header, signet, salt 000102..1f.** 88 bytes:

```
475a4a4f55524e53 f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e973988108000000
000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f
598cbcfdcc7c3d3b1a1eab6adac61dac
```

**J2. Incarnation 1, clock 1,794,000,000,000 ms,** at offset 88. 45 bytes:

```
00000019 01 0000000000000001 0000000000000000 000001a1b2bb9400
d0742bb1d178d951a10a23fc4da6e5dd
```

**J5. Sync mark** of incarnation 1 at offset 133, just after J2. 45 bytes:

```
00000019 03 0000000000000001 0000000000000000 0000000000000085
67591b2f763b7489609793e88e380adc
```

**J3. Batch (1, 1) with one record of type `0x7e570001` and bytes `ping`,** at offset 178, just after J5. 53 bytes:

```
00000021 02 0000000000000001 0000000000000001
00000001 7e570001 00000004 70696e67
ddde3c927fd591a41118a5ec813fcd5a
```

**J4. Torn tail.** The header, J2, J5, then J3 without its last 3 bytes: 228 bytes in all. No sync mark follows the damage at offset 178, so the reader cuts the file to 178, keeping J2 and J5, and the next incarnation is 2.

**J6. Corruption.** The header, J2, J5, J3 with bit 0 of its byte 25 flipped (the first byte of the record type), then a sync mark at offset 231: 276 bytes. The damaged entry at 178 lies before a valid mark that names its own offset, so the start is **refused**, nothing cut. The second mark is:

```
00000019 03 0000000000000001 0000000000000000 00000000000000e7
8e9c126043c3bea83a91d7802d2d4c10
```

**H1 check** (printed by the tool, not a byte vector). A batch at 178 whose record carries a well-formed sync mark naming the offset where it lands, sealed with a salt other than the file's (all zeros, as a peer would have to guess), cut 10 bytes short: a torn tail, cut at 178, never corruption.

**J7. A `release_ladder` record's bytes** (9.2a, J-1; an encoding vector, not a ladder that verifies): `channel_id` 32 × `11`, kind 1, payment id 3, `payment_hash` 32 × `33`, n 5, n's txid 32 × `44`, index 0, one rung of the 4 bytes `deadbeef`. Each field is a BigSize type, a BigSize length and the value, as every channel record's (9.5). 137 bytes:

```
0220 1111111111111111111111111111111111111111111111111111111111111111
0401 01
0608 0000000000000003
0820 3333333333333333333333333333333333333333333333333333333333333333
0a08 0000000000000005
0c20 4444444444444444444444444444444444444444444444444444444444444444
0e01 00
1007 01 0004 deadbeef
```

## 12. Tests

**Format**
1. Storage's E5 to E7 and E9m reproduce exactly (J1 to J6 for the tool's history only).
2. Header with a wrong magic or format, the mainnet chain hash, another wallet's `vault_id` or a damaged header tag: refused, with the stated reasons.
3. Every field of an entry altered in turn: `length` 60, 56, 0, the maximum + 1; an incarnation or sync mark with `length` other than 65; unknown `kind`; a sync mark whose decrypted `offset` is not its own; a flipped bit in each region, the clear fields and the nonce included: the entry is invalid.
4. A batch whose records under- or overrun the payload: invalid.
5. Order rules: a batch before any incarnation; an incarnation that does not increase; a batch under an older incarnation; a sequence gap; a repeated sequence. Each, with valid tags: refuses to start.
6. An empty batch is written, synced, confirmed and read back as no records.

**Torn tails and corruption**
7. For every byte offset inside the last entry after the last sync mark, the file cut there: the start cuts the tail, keeps every earlier entry, and the next incarnation is one higher. E7f reproduces.
8. Zero bytes appended after the last sync mark (a file grown but never written): cut as a torn tail.
9. A group of entries after the last mark in which an earlier one is torn and a later one is intact: both dropped.
10. An invalid entry anywhere before a valid sync mark, however close to the end of the file: refused as corruption, nothing cut. E7a reproduces.
25. **Review 3, F2.** A Slice 1 member journal of about 40 KB with a flipped bit in a confirmed `exposure` entry: the start is refused and the user is told; the entry and everything after it are untouched. The same with the bit flipped in the last batch after the last mark: cut as a torn tail.
26. A crash after the first sync and before the mark's sync: the batch is not confirmed, nothing it held back was sent, and on restart the batch is either kept (its mark survived, or no damage) or cut as a torn tail.
27. Rule removed: with the mark written but batches confirmed after the first sync only, test 25 combined with a crash before the mark's sync must show a confirmed record cut. That test must fail.
11. A crash between cutting the tail and writing the incarnation, and in the middle of writing the incarnation: the next start is correct and never repeats an incarnation under which a batch was issued.

**Durability (fault injection in the storage layer)**
12. A failing sync: no confirmation, `gz_runner_storage_failed`, nothing written after it; restart reads only what was synced.
13. A short write and a full disk: as test 12.
14. A crash at every point of a run (after each write, after each sync, after each confirm), with unsynced bytes either lost, kept, or kept out of order: on restart no confirmed batch is missing, and nothing the runner released depends on a missing batch. This is checked by the simulator's invariant "nothing is sent before it is saved".
15. A confirmation from before a restart arrives late: the runner reports `GZ_ERR_STALE_BATCH` and releases nothing (existing runner test, run against the real journal).
16. A second process tries to open a locked journal: refused.
17. Soft and hard limits: at the soft limit the user is told and new lobbies are refused; at the hard limit the append is not written and the node stops; nothing confirmed is lost.

**Records**
18. An unknown even record type: the start stops. An unknown odd type: skipped.
19. Every slice 1 record round-trips through save, crash, restart and reader, and the node rebuilds the same lobby and round state.
20. The member restarts after `round_started` and before `round_nonces`: the identifier is refused, reason 3 is sent. After `exposure` and before `round_partial_sigs` left: the saved bytes are sent, byte for byte, never re-signed.
21. A member with an `exposure` record for an outpoint receives a different round on that outpoint: refused (C7, review 2 N6).
22. Secret nonces: the byte search of section 10 over the journal after every simulator run.
23. Restore (review 2, N1, test 4b): a journal copy from before a creation round is restored; the host replays that round's proposal and proposes a second tree on the same outpoint. Both are refused with reason 12; no key from after the backup is derived again; the first batch of the restored node is `key_epoch` (non-zero), `restored` and `guard`, issued by the runner as sequence 1; nothing is sent before it is confirmed. The epoch is drawn with the untagged request (the simulator's port records the tag).
28. Guard and mark file: with a guard file ahead of the backup, the restore tells the user the backup is stale and keeps the file's epochs; with none, it says "possibly stale". A batch with a `guard` record is not confirmed until the guard file is replaced and synced, and an anchored batch not until its mark-file entry is synced; a failure there is a storage failure. The journal cut back after an anchored batch is not started (storage test 8).
24. Rule removed: with the `exposure` record written after `round_partial_sigs` is sent instead of before, test 21 combined with a crash at that point must show a second tree signed on one outpoint. That test must fail.

**Failed syncs, imports and the folder (code review of PR 29)**
29. A failed sync modelled as Linux fails one (the bytes readable, never durable; a later sync does not write them), for the batch's sync and for its mark's: the next start in the same boot, or the same process restarting, does not give the node the batch that failed, and after a power cut the start after that is not refused. The older model (failed bytes vanish from view) passes too.
30. An import crashed at every point, every settle: the next start is the old journal, not restored, or the backup, restored, and never reuses an incarnation. With the counter, a backup put in place without a marker does not reuse one either.
31. A copy renamed over `journal.gzj` while a program runs does not let a second program in; two first starts at once: the second finds the folder locked; marking or importing while the journal is open is refused.
32. The start counter: above the journal, handed out before the incarnation entry, a failure to write it appends nothing; contract v2's test T8 on the journal alone (backup at 2, five starts, restore: 6); a counter, floor or journal at 2^63 - 1 or above refuses the start. A key file with no journal starts restored.
33. The hard limit with the unsynced bound's extra mark; a guard batch kept across a kill reaches the guard file (not on a restored start, not over a newer or damaged one); a flush with no runner attached refuses and keeps its batches; a flush from the confirmation callback confirms in order; a file system without hard links.

**Writeback failures on a real file system (nightly, not in CI).** Review B's device-mapper harness (a loop file under `dm-flakey` with `error_writes` over the journal's last blocks, ext4 `data=ordered` and `data=journal`, XFS with an external log; restarts in the same process, in a new one, after an unseen error, and with the log device failing) is the only test of the POSIX table under the failure of section 4; it needs root and runs in under a minute.

**Power cuts on a real file system (34, not yet in CI).** The memfs crash model settles a crash as LOSE, KEEP or REORDER, and test 29 adds Linux's failed sync; the real-process kill sweep keeps the page cache. Neither cuts the power under a real file system. The job that would: LazyFS (`github.com/dsrhaslab/lazyfs`, a FUSE file system that keeps unsynced writes in its own cache and drops them on command, used to find such bugs in etcd and PostgreSQL), mounted over an ext4 folder: run the kill sweep's workload in it, tell LazyFS to clear its cache at random points instead of a SIGKILL, remount, open, and run the harness's check that no confirmed batch is missing. Or `dm-log-writes` under ext4 and XFS, replaying the log to every flush and FUA and opening the journal at each. Neither fits the existing CI cleanly: both need root, FUSE or device-mapper on the runner, and LazyFS a build from source, so this is meant as a nightly job on the build server rather than a check on every push. Its expected result is test 14's.

## 13. Open points

1. Closed: **encryption at rest** is in from Slice 1 (owner decision 13; open point 10).
2. **Snapshots and compaction**, to bound start-up time, memory and file size. Rule to keep: `round_started`, `exposure` (with its funding transaction and tree digest), `key_epoch`, `key_index` and the newest `guard` records are never compacted away; a lobby's records (`slot_opened`, `slot_closed`, `round_ended`, `watch_dropped`, `exposure_archived`, `payout_index`) are not compacted while an exposure record of that lobby is not archived, so that an exposure record always has a known lobby (`safety-rule.md` C10), and whether it is archived is read from them: archived when `round_ended` says Dead or funded-not-live, or `exposure_archived` names the attempt (a drop under the watch budget; `watch_dropped` names the lobby), or `slot_closed` shows the seat closed **and** the lobby is resolved (`safety-rule.md` section 2); a closed seat of a lobby still followed is not archived; `tree_profile` is kept while its factory is not ended or dead; the `payout_index` records of a pool or retired index, and the `slot_opened` records of their lobbies, are kept while that index can be reused or claimed (the duplicate-claim rule of `exit.md` 3.4 reads who has seen the script from them); `round_proposal` is kept while its factory is live or any check still reads it (the zero-balance gate reads its record 64, section 9); and neither are sync marks after the newest compaction point.
3. **TLV field numbers inside each record type**, fixed with the engine's code tables.
4. **Backups.** The journal is also the backup (`DESIGN.md` section 9). How it is exported and how a restore is triggered belongs to the backup specification; section 8 states only what a restore must write.
5. Closed: section 8 follows `safety-rule.md` draft 4 section 9.
6. Closed: an unfunded creation is **Abandoned** at the member's funding or unfinished deadline (36 blocks and one signing budget in Slice 1, **proposed, owner to confirm**, `safety-rule.md` section 12) and **Dead** when a funding input is spent elsewhere and buried. Its records stay; neither blocks the member.
7. Closed: the sync mark is mandatory (sections 3.3 to 5).
8. **Linux `fdatasync`** would do instead of `fsync` for appends (it flushes the size change too); `fsync` is specified for simplicity until measured.
9. **API needs** (from `spec/local-api.md` draft 2, section 7.5, after its review found the API's state had no home here, review F11). The local API needs records that are not protocol bytes, in an area of their own. **Their record type numbers are now assigned** (section 9.1, area 0x000d; cross-spec review 1); only their field numbers wait for open point 3 (`OPEN-QUESTIONS.md` W3). What each must hold, and the batch it belongs to:

| Record (working name) | Contents | Saved with, before | Release |
|---|---|---|---|
| Setup state | `created_not_finished` or `ready`; the preset and finding choice | Before `create` and `finish-setup` answer | S1 |
| Words checked | `checked_at` | Before a successful words check answers | S1 |
| Words-check attempts | Time of each check started in the last 24 hours | Before `check-start` answers, so a restart does not reset the limit | S1 |
| Conditions | The member's conditions, preset, version | Before `PUT /conditions` answers; same batch as any `leave` it causes | S1 |
| Conditions copy | Per joined lobby: the conditions, their version and `compare_with` at joining. Reserved, not written in S1: `slot_opened` fields 20 and 24, in the slot's first batch, before `joined` | **Same batch as `joined`**: the ready check and the signing check compare against this copy after a restart | S1 |
| Pause | On or off, since when, the lobby a pause is held for | Before the pause call answers and before any `leave` or `round_abort` it sends; applied on start before any connection | S1 |
| Local ids | Local lobby and factory ids with their fingerprints | With the lobby's first record (`terms_received` or `lobby_opened`), and with the factory's first round record | S1 |
| Known hosts | Key, address, source, time added | Before a discovery query that adds a host answers | S1 |
| Activity entry | Id, time, kind, who decided, rule, params, and an immutable saved copy of terms, fit and conditions | Same batch as the record of the event it describes, where there is one | S1 |
| Request id | Id, method, path, body digest, answer status, the object acted on, time | Same batch as the action's first save | S1 |
| Set-aside funds | Per hosted lobby: amount set aside and the echoed confirmation. Reserved, not written in S1 (the amount follows from the terms in `lobby_opened`) | Before opening the lobby answers; superseded by `funding_plan` | 1.0.0 |
| Settings, review and preview ids spent, host-node setting, user-added chain servers, while-closed reports | As `spec/local-api.md` 7.5 | Before each call answers | 1.0.0 |

None of these holds a key, the seed or the 24 words (section 10). The rule of open point 2 adds: request ids may be compacted only under the lifetime rule of `spec/local-api.md` 7.4, and pause, conditions copies and activity entries never while their lobby or factory is unresolved.
10. **Encryption** (owner decision 13, 2026-11-12: every file encrypted from the start, on test networks too). Folded in with draft 3 from `spec/storage-encryption.md` draft 3 (sections 2, 2.1, 3, 4, 5, 7, 8.3 here): the authenticated header, the sealed entries, the lengths, the mark file and the sealed guard, and the start rule. Still open there and bearing on this document: the measured cost of anchored batches (its point 16), padding (its point 6), a rollback anchor for the journal outside the data folder (its point 7), and libsodium's confirmation of the vectors (its point 12). A rollback, by a snapshot of a running program or of its folder, can also roll back C7's exposure records, after which the member could sign a second tree on an outpoint it already signed one for, or a second attempt of a lobby beside a live one; nothing in software prevents this (`safety-rule.md` 11).
