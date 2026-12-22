# The safe-to-sign rule

Specification draft 5, 2026-12-03. **Draft 5 applies the signing checks (section "Changes in draft 5") and is not itself reviewed.** Draft 4, 2026-11-12, amended 2026-11-17 (BD, C7 and C12; the amendment is not itself reviewed). Status of draft 4: draft 3 brought in line with the four companion specifications after a third, joint review (`docs/reviews/spec-review-3.md`, findings F1 to F28), which judged draft 3 "ready after listed changes" and found that no finding needs a different cryptographic design. Draft 4 has not itself been reviewed. Nothing here has been reviewed outside this project. Values marked **proposed, owner to confirm** are Slice 1 choices the owner has not objected to and has not yet confirmed.

This document defines the check a member's software runs before it contributes to any signature, the matching rules for the host, and what the rule cannot protect against. The code that implements it is one module, the only place where "is this safe to sign?" is decided.

Companion documents: `signing-round.md` (draft 5), `messages.md` (draft 3), `terms.md` (draft 3) and `journal.md` (draft 4), all brought in line with this draft; `exit.md` (draft 4; draft 3 replaced draft 2's "no end-date payout in 1.0.0" with design 2's payouts on every shared output; draft 2 rules this document still cites are INTERIM there), `storage-encryption.md` (draft 3) and `local-api.md` (draft 6), which the alignment section below uses; `THREAT-MODEL.md` (`docs/`).

## Changes, 2026-12-22: automatic pre-signed spends registered as a labelled exception; the release gates (spec pass; TENTATIVE)

**[TENTATIVE] Built on the owner's decisions and working assumptions of 2026-12-21 and 2026-12-22, not reviewed by the owner as written.** SAFE lane; job gatespec. New **3b**: the register of automatic pre-signed spend families under the owner's decision of 2026-12-22 (ruling 9, DECIDED: automatic pre-signed spends are a labelled exception to owner decision 3, confirmed once at join, only to win the member's own claim or payout, within the member's caps, every spend logged and shown), AX-1 to AX-7, with a label in code per family and a test that an unregistered family is refused (AX-T1, `channel.md` 7.6.15). R6 gains `own_high` (`exit.md` 6.9). Fix round 1: AX-R1 defines "registered tentatively" and AX-6 names its decision; the pin line of 12 gains its pending text (R61). Option C gains its pending text under the release gates (`channel.md` RG-0, RG-5). **No refusal is removed in code by this text.**

## Changes, 2026-12-17: the solo tree (job solospec; owner question 1)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane; not itself reviewed; the code is not yet built (`docs/design-2026-12/SOLO-TREE.md` 6). New section **3a**: C1 to C11 for a solo-tree factory (`terms.md` 4.2b), and the zero-balance gate's condition for it. Section 3's rows for the leaf kickoff, the leaf transaction, the spare, the kickoff payout and spare rule 1 stay for INTERIM and for design-2 factories saved under spare rule 0 or 1 (MT-78, `terms.md` 4.2b). Decisions D-solospec-2, -3, -8.

## Changes, 2026-12-13: the kickoff payout decided (OD-1 (a)) and restated under spare rule 1

**The owner adopted option (a) on 2026-12-12 (OD-1).** SAFE lane. The KP rows below are decided; main merged into #215 after #234.

| Change | Where |
|---|---|
| The kickoff payout's amount under spare rule 1: 101,056 in T1-4 at R = 100 (rule 0: 200,510); the invariant's rule-1 vectors (`tools/spec-vectors.py` section AS) | C8, payouts row |
| The B0-3 gate's M2 fix is named: the kickoff payout of C8 (#215). The gate is unchanged: no credit in a rule-1 factory until the member holds it, fully signed | 12, "The gate in code" |

## Changes, 2026-12-12: the opening inside the creation round (SL2-B9 spec pass)

**SAFE lane. Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed.** Source: `docs/notes/d2-open.md` (planning review sl2b9plan, H-2, M-3, M-4). Same exception to the frozen proto specs as the changes below (D2B-19).

| Change | Where |
|---|---|
| 4.3 is no longer "not specified yet": the opening inside the creation round, its failure rule for a host with several channels, the kill points of both roles and the host's resume are specified in `docs/notes/d2-open.md` 3, 5 and 6, and `channel.md` 8 | 4.1, 4.3 |
| The profile a member signs is taken from the lobby's outer term 40 (`terms.md` 3), never from a flag; what it credits is still derived from the held set | 12, "The gate in code" |
| H9 names reason 131 and the `missing` bitmap; the host's opening timeout | 10, H9 |
| Fix round 1 of #243 (2026-12-13; reviews revbsa and revbsb): an opening interrupted after `open_channel` aborts the attempt, since verification nonces live in memory only (`channel.md` CN-7; revbsa H-1). The bullets kept in 4.3 were checked against the new texts and agree (revbsb N-3). Term 40 governs purpose-1 proposals only (revbsa L-8) | 4.3, 12 |

## Changes, 2026-12-12: the minimum spare (balance gate B0-3)

**Built on tentative owner decisions (OD-16, 2026-12-07); to be compared with the owner's final answers. Not itself reviewed.** SAFE lane. A marked, dated exception to the frozen proto specs (D2B-19). Source: `terms.md` 4.2a, spare rule 1, with decisions D-b03spec-1 to 7 at the top of `terms.md`.

| Change | Where |
|---|---|
| The leaf split row: rule 0 (half each, the import's equal split) for INTERIM trees and design-2 factories saved before rule 1; rule 1 for every new design-2 tree: channel exactly c, spare exactly S_min(R) = P(R) + 546, the tree sized bottom-up. The member checks it with two rebuilds (Gazpacho's builder and the import in capacity mode) and on the bytes, and refuses anything else (reason 9) | C8, split row |
| The channel row: under rule 1 every channel output is exactly c and every spare exactly S_min(R); the spare's payout always exists and pays exactly S_min(R) − fee(1) − 240 | C8, channel amount and payouts rows |
| A design-2 proposal must name rule 1 in `round_propose` record 52; without it, refused (reason 9) | C8, split row; `messages.md` 7.2 |
| Fix round 1 (revspa, revspb): the B0-3 gate condition. No credit in a rule-1 factory until the member holds the M2 fix's payout (#215 or an equivalent) for its leaf (`terms.md` D-b03spec-8) | 12, "The gate in code" |

## Changes, 2026-12-10: the kickoff payout (KP; owner OD-1 (a), 2026-12-12, reverses owner Q1)

**Decided by the owner on 2026-12-12 (OD-1 (a)), after two reviews (revkicka, revkickb, both ACK on draft 3).** Was: PROPOSED, pending the owner's decision. From `verifyscope` M2 and `docs/design-2026-12/KICKOFF-PAYOUT.md`, option (a): the leaf kickoff's output into the leaf transaction gets a payout, so that a coinless member whose host stopped after the leaf kickoff can be paid at E at any fee rate.

| Change | Where |
|---|---|
| The C8 payouts row loses its exception for the leaf kickoff's output | C8 |
| C5's key-path-only rule on that output kept, with its reason restated | C5 |
| The refusal test for a missing or wrong kickoff payout | 13 |
| Draft 2 (reviews revkicka, revkickb): one-member leaves only; the payout invariant; the kickoff payout's input checked against the channel outpoint; wider refusal tests | C8, 13 |
| Draft 3 (revkicka R2-M1): the payout invariant's direction corrected, with three vectors | C8 |

## Changes, 2026-12-09: the cooperative close (`close.md`)

**Built on tentative owner decisions (2026-12-07) and decision register row 252; not itself reviewed.** A marked, dated exception to the frozen proto specs (D2B-19). SAFE lane. Source: `close.md` draft 3 (draft 1 at first; drafts 2 and 3 after review).

| Change | Where |
|---|---|
| Numbering (coordinator decision C435): the close's check is **C40** and the host's rule **H40**, a block clear of C14 and H23, which later specs may take in sequence; the member's checks are CCL-1 to CCL-14 | C40, H40 |
| New check **C40**, the cooperative close: the member's checks CCL-1 to CCL-14 of `close.md` 5 (draft 3: C40 now names CCL-14, which draft 2 added; reviews A-L1, B-N1) | 3, C40 |
| C7's "one tree per funding output" is a rule of creation rounds (purpose 1); a close round on a Live factory's funding outpoint is judged by C40 | C7 |
| C10: attempts of one close check whose member output is identical do not block each other (`close.md` 6.5) | C10 |
| C13 restated: the pause runs from the first partial signature on a close until the funding output is spent and buried | C13 |
| Section 5's close row: exactly b, the current commitment's main output | 5 |
| H40, the host's close rule | 10 |
| Section 11's withheld close: under design 2 an offer, not a forced exit | 11 |

## Changes, 2026-12-10: replacement cycling (CYC; PROPOSED)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. PROPOSED: not itself reviewed**, and to be reviewed twice before code (SAFE lane). A marked, dated exception to the frozen proto specs (D2B-19). The same change as `exit.md`'s "Changes, 2026-12-10: replacement cycling", from the validation of owner decision 3 (pinval round 2, M-1 and M-3). Placed after the 2026-12-09 section so that it does not collide with the open kickoff-payout change (#215).

| Change | Where |
|---|---|
| Replacement cycling is named as a gap, with `exit.md` 5.4's push and climb as its bound. Under 5.4 as first written it was a theft vector against a coin-holding member's payment claims and the host's forced exit | 11 |
| The free pin's entry restated: nSequence 1 removes the free pin, not every pin; the keyless-anchor pin is the same class for a coinless member | 11 |
| Named test scenarios for cycling (`exit.md` 11.4 CYC-1 to CYC-3) | 13 |
| **Fix round 1** (2026-12-10; reviews revcyca and revcycb of #225): the climb is carried across the dated path (H-1), with one budget split per step and a reserved coin; the windows and S_max are given at the floor rate; the host's HTLC transactions as a router are covered, with secrets read from the mempool; the claim cap is required. The tests are now CYC-1 to CYC-6 | 11, 13 |
| **Fix round 2** (2026-12-10; pinval round 3, measured on regtest): no fee rule defends every stake. One shared budget was drained on regtest (stolen for 0.44 and 0.60 × S); the split T / n per step held at 100,000 and 1,000,000 sat. The claim cap defaults to the measured-safe L × (e_floor + 29), about 13,000 to 16,000 sat, for every member, coin or not; the split's larger S_max and the host's exposure are owner options (`exit.md` open points 48 and 50) | 11 |
| **Fix round 3** (2026-12-10; revcyca, revcycb round 2): e_floor is the path's cheapest step, so the default cap is about 12,000 sat; below it claims are an accepted loss against cycling and the pin alike. The router's tree steps and commitment carry the forwarded payment's stake and date, since the payee can cycle them without revealing the secret; the host's exposure gains a `max_htlc` option (`exit.md` open point 50 (e)) | 11 |
| **Owner decision C542** (2026-12-10): no 1 sat/vB floor; a dated climb starts at max(estimate, 0.11 sat/vB). The default claim cap falls to about 2,000 sat, below today's 10,000-sat `UNPROTECTED_MAX` ceiling; the climb factor waits for pinval round 4 (`exit.md` D-cyclefix-14) | 11 |
| **Schedule C** (2026-12-10; pinval round 4): ×2 per block lost from max(estimate, 0.11 sat/vB), with the split budget. The claim cap is S* of the tightest accepted cell, about 390,000 sat for a coin-holder with a reserved coin, not the flat cost (a shared-budget bound only); `UNPROTECTED_MAX` is unchanged | 11 |
| **Fix round 4** (2026-12-10; revcyca, revcycb round 4): a dated step's limit is its share (the balance's undated budget no longer raises it); protection against the keyless-anchor pin starts at A5_min, tested at acceptance at `htlc_protect_rate`; griefing is cheap under schedule C | 11 |

## Changes, 2026-12-08: a restored host (DESIGN-2-BUILD S4)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. A marked, dated exception to the frozen proto specs, as S1's below (D2B-19).

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| New host rule H22: a restored host publishes no commitment it cannot show to be its latest co-signed one; members never depend on it (D2B-16) | 10, H22 | SR-10 |

**Fix round 1** (reviews revd2sa, revd2sb, 2026-12-08), made in S4 so that the acknowledged heads of #164 and #165 stay unchanged:

| Fix | Where | Review |
|---|---|---|
| Value 1's last sentence is the INTERIM case; C5's "neither bullet" and open point 4 point at the INTERIM bullets | 3 C5, 12 | revd2sa L6, revd2sb L2 |
| A tree payout's fee is ⌈R × size / 1000⌉ plus the remainder of its division | C8 payouts row | revd2sb L4 |
| The distribution's amount branch fixed (capacity branch); the stock-split difference recorded as a DEVIATION | C8 distribution row | revd2sa N2, revd2sb L3, L5 |
| SR-11: the design-2 named tests | 13 | revd2sa L5 |

## Changes, 2026-12-08: the payout rules and the builder's end height (DESIGN-2-BUILD S2)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. A marked, dated exception to the frozen proto specs, as S1's below (D2B-19). Each edit is marked "(S2, 2026-12-08)".

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| Tree fee rate: at least the member's own floor `max(100, min_tree_feerate)`, at most its ceiling; the floor binds the host's commitments through `channel.md` CN-15 (register row 193). The condition `min_tree_feerate` is defined in `terms.md` 9 by S3 | C8 tree fee rate row | SR-5 |
| A new row: the payouts of design 2, their shape, amounts and scripts; "payout capacity" and "capacity" defined once | C8 payouts row | SR-6 |
| The distribution transaction: required under design 2, forbidden under INTERIM; the import's amount function with payout scripts; its two branches named | C8 distribution row | SR-7 |
| A new row: a design-2 tree is built with the builder's end height 0, and any script path on a shared output other than the spare's CSV leaf is refused whatever the builder was given (D2B-2) | C8 builder end height row | SR-8 |

## Changes, 2026-12-08: design 2 from Slice 2 (DESIGN-2-BUILD S1)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed.

**A marked, dated exception to the frozen proto specs (2026-12-08).** The owner keeps `spec/` as the proto specs while a new set is written (owner, 2026-12-07). Whether design 2's edits go into `spec/` or only into the new set is still open (`docs/design-2026-12/DESIGN-2-BUILD.md` decision D2B-19). This change follows that note's recommendation: it edits `spec/`, because `spec/` governs the code that design 2 changes, and each edit is to be carried into the new set. Every edit of this pass is marked "(S1, 2026-12-08)" where it stands.

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| Slice 1 value 1 is the INTERIM profile's rule only; from Slice 2 a design-2 proposal without the distribution transaction or any payout of the payout path is refused. This removes the "from Slice 3" that contradicted `exit.md` 1.2 (D2B-14) | 12, value 1 | SR-1 |
| H6 applies to every design-2 factory from Slice 2 | 10, H6 | SR-2 |
| H17 is for INTERIM factories only, which hold no balance in any slice | 10, H17 | SR-3 |
| C5's competing claims under design 2: the payouts' lock time E (harmless while the balance is at most the capacity) and any revoked host commitment (answered only by the penalty); the two old bullets are INTERIM | 3, C5 | SR-4 |
| The zero-balance gate stays for design-2 factories as the re-run of `exit.md` 3.3's checks at C11, at every start and after a restore; only its INTERIM branch retires, later (D2B-15) | 12 | SR-9 |

## Changes, 2026-12-07: the zero-balance gate in code (row 17)

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed.

| Change | Where |
|---|---|
| "The gate in code": where the member checks the zero-balance gate (the opening split at signing, every later change through the composite), the profile derived from the held bytes on every call, fail closed; the held design-2 set checked and `tree_profile` written at Live (piece C4) | 12 |
| The gate's named tests, required by CI for every channel change | 13 |
| The CI check runs the gate's tests and counts their checks; channel code found by words and prefixes in `core/`, `ports/` and `program/`; the check's limits stated. What a DESIGN2 answer on the bytes leaves to the payouts' verifier (amounts, byte equality to the rebuild) | 12 |

## Changes, 2026-12-07: option C for P7 and the second stage

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed.

| Change | Where |
|---|---|
| R8: option C of `exit.md` CH-20 chosen (P7), with a tower (`watchtower.md`) as the default copy the host does not choose; options A and B recorded as not chosen | Section 9 |
| The restore exclusion restated under option C: `UNPROTECTED_MAX` without a copy, nothing while any counting copy survives | Section 11 |
| The second-stage exclusion narrowed to a wallet restored without its penalty file and without a tower, since option C of `exit.md` CH-OP-2 fixes the HTLC transactions' txids | Section 11 |
| Review of #145: R6's guard gains a per-channel `revoked_high`, written with every revocation (H1); a restore merges every copy and fails closed without the device guard's count; every counting copy holds the ladders, so the restore bounds no longer rest on `max_htlc_value_in_flight` (M3) | R6, R8, section 11 |

## Changes, 2026-12-06: the INTERIM gate on the host's sweeps (Slice 1.5, P5)

Not itself reviewed. From the P5 design; the rules are `exit.md` 6.8's.

| Change | Where |
|---|---|
| H15 gains the INTERIM gate: no host timeout sweep unless the profile derived from the held tree's bytes is INTERIM (`payout_tree` otherwise), the spare included; the owed snapshot fails closed and is fixed at the start, which rests on the zero-balance gate | 10 |
| The host plans the recovery before it signs a funding, and signs no funding it cannot plan | 10 (H15) |

## Changes in draft 5 (2026-12-03): the signing checks

From the signing-checks catalogue and the owner's decisions of 2026-12-03 (design 2 with members paid at the end date; nSequence = 1; one payout index per lobby; a per-lobby watch budget; no key handover in 1.0.0; the kickoff-output payout withdrawn). Not itself reviewed.

| Change | Where |
|---|---|
| End height: under design 2 the member checks `messages.md` record 24's lower bound and (review of #138) an upper bound from the frozen terms; the placement of `terms.md` 4.5 is the host's (H6) | C8 end-height row, H6 |
| The distribution transaction is rebuilt, lock time exactly E, nSequence 0xFFFFFFFE, at most 230 members; its test | C8 distribution row, 13 |
| One creation tier holding the tree, every payout and the distribution transaction; its results released only after commitment 0 is stored; the first channel exchange inside the creation round; H9 aborts the opening | C6, 4.3, H9 |
| Payouts pay at least the member's own channel output; spare-liquidity outputs at least 546 sat, a spare payout only as #508 | C8 channel row |
| nSequence = 1 on everything someone other than the member can complete; on the tree transactions of every design-2 factory, the only kind that can hold a balance; the tree-rate cap removed | C8 nSequence and fee rows, 11 |
| The zero-balance gate, binding every slice: no INTERIM factory holds a balance (Slice 2 included); fail closed on a factory that holds one | 12 |
| C11: the whole signed tree and payouts held, burial proven, the counted tip | C11 |
| A snapshot can roll back C7's records | 11 |
| The channel's size is fixed after setup (owner decision 2a) | C8 channel row |
| At most 230 members under design 2 | C8 member-count row |
| The payout index is the seat's; distinct payout scripts; reason 128 | C2 |
| Closed seats, compact records, the per-lobby watch budget with leave-on-drop, reason 129 and the codes `watch_dropped`, `watch_budget_full` and `lobby_two_live`; C4(d) on input 0; the spend-back on input 0 | C4(d), C7, H16 |
| H11: input 0 common to every attempt of a lobby, checked by the member while its seat is open; C10 and C11 follow | H11, C10, C11 |
| Commitments without BOLT 3's obscured number | 4.3 |
| The penalty record grows by one entry per update | C12 exception |
| H21: a failed lobby is spent back (SHOULD) | 10, 12, 13 |
| Reviews of #138: the zero-balance gate is its own rule for every slice, no INTERIM factory holds a balance, and a gate failure on a factory with a balance fails closed (`gate_failed`) | C8 nSequence row, 4.3, 11, H17, 12 |
| Reviews of #138: under design 2 a host-alone absolute-height path is unrecognised, and the leaf kickoff's output into the leaf transaction is key-path only | C5, C8 |
| Reviews of #138: one meaning of "unresolved", and "in progress", in section 2; the state "funded, not live"; watches per input-0 outpoint; no attempt after an abandonment; what a host can still pin; the person may always leave; a closed seat's creation is never live; archived records never count | 2, C1, C4(d), C7, C10, C11 |
| Second confirmation of #138: host-alone paths with no time lock refused; `unready` reason 4; stopping a closed seat's lobby by hand; `payout_high` in the guard | C5, C7, C8, R6, 13 |
| Confirmation reviews of #138: reason 130 and index retirement; relative-delay host paths banned under design 2 except the spare liquidity; H1 after a leave or `cancel`; the abandonment rule lapses when every attempt is Dead; no rejoin while a closed seat is followed; E's upper bound's liveness cost | C2, C5, C7, C8, H1 |
| Reviews of #138: an upper bound on E; reasons renumbered 128 and 129; C2's `at` removed; the payout index is the seat's; named tests | C2, C8, 12, 13 |
| The hostile suite's `fund_late` (built on tentative owner decisions, 2026-12-07; to be compared with the owner's final answers): for tree transactions, "the whole signed tree" a member holds is the final signature of every tree transaction it signs, which is all `round_tier_result` gives it and everything its exit relies on (`messages.md` 7.6, 7.7); C11's late branch checks the seat first, then the tree, then the time checks, and names the first that fails in `funded_not_live` | C11 |

## Changes, 2026-11-17: BD, the member's own pair

**Naming.** BD is the binding decision of 2026-11-17, and BD1 to BD6 are its rules. The binding check called them K1 and K1-1 to K1-6; they were renamed so as not to clash with K1 of `docs/DECISIONS-WITHOUT-OWNER.md` (the chain lag limits) or with the journal's vectors J1 to J6.

**Not itself reviewed.** Follows the owner's decision on `docs/notes/k1-join-binding-check.md` (option c): the factory key signs no binding, and the seat's factory key is fixed at its first `ready` (`messages.md` 6.4), not at `join`. The member's own check therefore carries what the factory key's signature used to give.

| Change | Where |
|---|---|
| BD4: the member's own (factory key, contribution key) pair is in the list exactly once, and neither of its keys appears beside another key | C7 |
| "Bound at `join`" becomes "fixed at the seat's first `ready`", under the seat's saved epoch; a seat of an older epoch sends no `ready` | C7, C12 |
| BD5 (`signing-round.md` section 2): the factory key is derived again before the first nonce and compared with the one saved at Ready | C7 |

## Changes, 2026-11-17: review of PR #48

Not itself reviewed. From `docs/reviews/review-pr48.md`.

| Finding | Change | Where |
|---|---|---|
| M8 | H17 and section 12 values 1 and 2 marked INTERIM, replaced under design 2 by H6 and the payouts (`exit.md` draft 3) | Section 10, 12 |
| M1, L3 | Channel row against `channel_sat` + P(r); tree payouts and the distribution transaction at least `channel_sat` + P(r); the spare-liquidity payout excluded from the capacity bound | C8 |
| M7 | One fee rule: own signed size; one `fee_per_tx` only on the pin `e6573950`, INTERIM | C8 |
| H1, M5 | New exclusions: switched off longer than the watch interval; the free pin above the rate bound | Section 11 |
| M6 (as confirmed, N1) | Payouts pay a script the member names from its BIP 86 receive chain (`exit.md` 3.4), found after a restore by the gap-limit scan; C12 and R3 unchanged | C2 |

## Changes, 2026-11-17: penalty fixes

Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed. From the penalty check (`docs/reviews/penalty-check.md`), with `exit.md`'s penalty fixes. Nothing here is decided.

| Finding | Change | Where |
|---|---|---|
| Review of #59 to #63 (2026-11-18), H1, M3, L4 | C12 keeps #59's single text; the exception is a separate bullet, names the epoch and index of the penalty record, and says "MAY derive", not "derive or read" | C12 |
| Same review, M2 | The exception may not derive or use a factory or contribution key, nor produce a MuSig2 nonce or partial; a test is owed (`exit.md` CH-18) | C12 |
| T4, M8 | C12 gains one narrow exception: a channel's revocation basepoint secret of an earlier epoch, only to sign a penalty against a host commitment already confirmed, paying the member's current `payout_script` (`exit.md` CH-18) | C12 |
| T3, M7 | New R8: the penalty data has a copy the host does not choose; option A requires it before any balance, option B warns, option C caps the balance before one (owner to choose; P7); a restored wallet assumes every channel stale | Section 9 |
| T3 | New exclusion: a restore from a backup older than the newest revocation, with no independent copy of the penalty data | Section 11 |
| M3 | The second-stage exclusion marked pending `exit.md` CH-OP-2 | Section 11 |

## Changes, 2026-11-16: the host-paid tree fee rate

Not itself reviewed. C8 is brought in line with `exit.md` 5.9 and `terms.md` 4.4. C1 (byte-for-byte rebuild) and C8a (rate equal to the frozen terms) are unchanged; no H-rule changes, since the host's duty is a C8 check every member runs.

| Change | Where |
|---|---|
| Tree fee rate at least 100 sat/kvB; the member's ceiling is a sanity bound, by default the term's maximum, because the host pays the fee | C8, fee row |
| Under design 2, every channel output at least its member's capacity plus the payout reserve P(r), and every spare-liquidity output at least P(r) + 330 sat, so every payout pays at least the capacity | C8, channel row |

## Changes after cross-spec review 1

Alignment fixes from `docs/reviews/review-cross-spec-1.md`, made in one pass with `exit.md`, `storage-encryption.md`, `local-api.md` and `journal.md`. No new draft number: no check changes.

| Item | Change | Where |
|---|---|---|
| D1, review 1.1 | New exclusion: **a penalty file cut while locked**, past the revocation window (`storage-encryption.md` 8.7.5) | Section 11 |
| Locked-member gap | Section 11's "left locked past `unlock_by`" says what an honest host's H17 close leaves: the balance waits, with no deadline | Section 11 |
| Stale references | The companion line names the current drafts and the exit, storage and local API specifications; C12 and R4 say that `exit.md` 5.7 now specifies the 1.0.0 part of the recovery procedure | Header, C12, R4 |

Marks used where it matters: **[C]** read in the imported code (file and line); **[S]** checked in a primary source; **[R]** reasoning, not yet checked by a source or a test. Line citations into the import are at the pin `e6573950` unless they name `50f7fa13`, the pin of the re-import of 2026-11-16 (`core/superscalar/IMPORT.md`); passages that re-import changed cite the new pin.

## Alignment with `exit.md` draft 2 (2026-11-12)

Draft 4 is brought in line with `spec/exit.md` draft 2 and its review (`docs/reviews/review-exit-d1.md`, section 4 items 1 to 3, finding F15). The checks keep their shape, but C8's end-height test becomes stricter: it is judged against the leaf's timeout, not the end height, with `exit.md`'s margins. The timeouts, the exit time and its margins now say exactly what the import builds and what the exit engine computes; a Slice 1 build that coded draft 4's numbers must change them.

| Point | Change | Where |
|---|---|---|
| Timeout heights | A fixed kickoff at depth j spends an output timing out at E − 5·(2j − 1); the leaf transaction and the channel output at **H_leaf = E − 10·d**, the binding one. Draft 4's "5 blocks per tree transaction" fitted kickoff-and-state pairs only | C5, section 12 value 2 |
| Exit time and margins | 1.0.0's exit time is n·A plus burial (B − 1), with n = d + 3 and no relative delays, judged against H_leaf; the margin is `exit.md`'s M (M_safe + M_lag + M_spike, 14 on signet), not 6 | Section 7, C8, section 12 value 6 |
| Host rules | H14 to H18 of `exit.md` section 9 listed; H6 noted as payout-only | Section 10 |
| Exclusions | Locked past `unlock_by`; no bundle; fees above the anchors and the pinning of keyless anchors; second-stage payments after a breach while locked; an eclipse | Section 11 |

## Changes after review 3

| Finding | How it was handled | Where |
|---|---|---|
| F1 one-member pseudo-Spilman leaves | New explicit C8 row: every leaf is a pseudo-Spilman leaf with exactly one member; shape and fixed levels follow `terms.md` section 4 | C8 |
| F3 restore specified three ways | One scheme, here, copied by the others: a 31-bit epoch, 0 at installation, drawn **without** the secret tag at the first start after a restore; no "fresh start" confirmation; R4's recognition step dropped, protection rests on C7's fresh-key rule; reason 12 has one meaning (the proposal lacks the member's current key for this lobby); the guard is a real record whose storage duty is stated in `journal.md` section 8 | Section 2, C7, C12, section 9 |
| F4 leaf amount, funding amount | C8 rows tie the funding amount and the fee per transaction to the terms (`terms.md` 4.2); every channel at least `channel_sat` | C8 |
| F6 C10 against H11; creation states | A creation round touches only its funding outpoint and its tree; an unresolved attempt of the same lobby does not block the next one; one name per state: **Abandoned** (a deadline passed), **Dead** (a funding input spent elsewhere and buried); Dead records are no longer consulted, never removed; late funding re-runs the time checks | Section 2, C4(d), C10, C11 |
| F7 the C7 record | It holds the funding outpoint, the funding transaction and the tree digest of `messages.md` 7.12; "the same tree" means the same tree digest | C7 |
| F8 chain actions | C11 and C4(d) need "watch this txid" and "watch this outpoint"; stated as requirements on the core contract in `signing-round.md` section 12.1 | C4(d), C11 |
| F15 secret tag | R2 draws the epoch with the ordinary (untagged) request; the tag itself is a core-contract requirement (`signing-round.md` 12.1) | Section 9 |
| F16 stale backup | Section 11 now says a stale backup also lacks the held set of later factories, which is a loss of funds in 1.0.0, not only a denial of service | Section 11 |
| F18 512 limit | One wording: a node with index 512 or more that carries a spare-liquidity hash; Slice 1 carries no hashes | C8 |
| F23 layer delay overflow | Noted under C8 for timed layers | C8 |
| F24 anchors | Tree anchors are always on in 1.0.0 (owner decision 6) | C8 |
| F19 stale text | Companion line and open point 10 updated | Header, section 14 |
| L6 other documents | `KNOWLEDGE-BASE.md` and `DESIGN.md` corrected; open point 9 closed | Section 14 |
| Slice 1 decisions | No distribution transaction; the host recovers its coins through a short life and its timeouts; burial 3 blocks; funding deadline 36 blocks; unfinished deadline one signing budget (all **proposed, owner to confirm**) | Section 12 |

## Changes from draft 2

| Finding | What changed | Where |
|---|---|---|
| N1 restore reopens two trees and the restart frame | Restore epochs: keys are never derived again after a restore; old keys become recovery-only; a creation round is joined only for a funding output that commits to a fresh key; a restore guard record detects stale backups | C7, C12, section 9 |
| N2 leaf change is not the decided operation | Draft 2's leaf-change order and owed row withdrawn; requirement for the sale (receiving-room phase of 1.0) stated; K = 1 in C8 | Section 4.2, section 5, C8 |
| N3 timed-layer race overstated | Restated from the code, marked as reasoning; old states classified by capacity; race fee needed only when the balance exceeds old capacity; open point 1 restated | Sections 7, 8, 14 |
| N4 no acknowledgement, no reconnect request | H1 triggered by `round_ack`; `round_status_request`; results kept by the host | H1, H12; `signing-round.md` section 4 |
| N5 parameters not listed | C8 lists every setting that changes the tree's bytes; the full table is in `signing-round.md` section 4.1; funding script checked | C1, C8 |
| N6 retries against one tree per output | The exposure record is written before the first partial signature, not at nonce time; a retry after any release uses a new funding outpoint | C7, H11 |
| N7 state contradictions | Handled in `signing-round.md` sections 3 and 7 | — |
| N8 nonce function | Handled in `signing-round.md` section 8 | — |
| N9 channel states in tiers | Marked not specified in draft 3; requirement stated | Section 4.3 |
| N10 layer-update identifiers | Handled in `signing-round.md` section 14 | — |
| N11 frozen terms | New check C8a; values do not move between attempts | C8a |
| N12 C5 refuses real trees; distribution transaction | Anchors recognised and valued at zero; every exposed pre-signed transaction with a lock time is a competing claim; C8 bounds the distribution transaction | C5, C8, section 6 item 7 |
| N13 import hazards | Handled in `signing-round.md` section 12; the 512-node limit enters C8 | C8 |
| N14 pause against "keep both current" | An Unfinished member stays paused and exits after a stated time; withheld results listed as a limit | Section 4.1 rule 5, section 11 |
| N15 fault table | Handled in `signing-round.md` section 9 | — |
| N16 unfunded creation | The funding transaction is known before signing; records end when a funding input is spent elsewhere; abandonment deadline | C4(d), C7, section 2 |
| N17 contribution key | Handled in `signing-round.md` section 2 | — |
| N18 nonces at the ready check | Handled in `signing-round.md` section 11 | — |
| N19 payout review items | H10 caps HTLCs; C3 notes transactions without anchors; partial rotation falls back to paying across | H10, C3, section 5 |
| N20 TESTING invariant 3 | Invariant rewritten to match C7 and section 4.1 rule 1 | `docs/TESTING.md` |
| L1 recovery close undefined | Marked not specified; Slice 1 signs nothing with old keys | C12, section 9 |
| L2 withheld close | Listed as a limit | Section 11 |
| L3 funding malleation | H1: segwit inputs only, txid fixed before the round | H1 |
| L4 timeout order | Settled from the import; former open point 4 closed | C5 |
| L5 delay functions | Confirmed and kept | Section 7 |
| L6 other documents | Recorded as an editorial open point | Section 14 |
| L7 leaf-link reorganisation | Listed as a limit | Section 11 |
| L8 deterministic last-signer nonce | Open point in `signing-round.md` | — |

Review 1's residuals as review 2 lists them: F1 and F7 (restore) by N1; F2 by N2, N3, N9, N14; F3 by N3; F4 by N7 and N9; F5 by N1, N7, N11; F6 by N8; F7 (retries) by N6; F10 by N15 and N17; F11 by N5, N12, N13; F14 by N13; F15 by L7.

## 1. The rule in one sentence

A member's software signs only if, once the signature exists, the member can still leave alone, in time, with at least what they are owed, whatever the host and every other member do.

## 2. Terms

| Term | Meaning |
|---|---|
| **Held set** | Every fully signed transaction the member holds, plus the secrets and signed penalty transactions it holds for cancelling old states |
| **Exposed set** | Every transaction for which the member has ever released a partial signature or a channel signature, whether or not it ever saw the result. The record is written durably before the signature is sent (C7) |
| **Adversary** | The host together with all other members. It may publish any transaction in the member's exposed set, in any consistent combination, at any time. The member may publish only from its held set |
| **Request** | A proposal to create new signatures |
| **Live anchor** | An output that the member's channel could end up funded by: the channel output of any leaf transaction that could still reach the chain |
| **Owed** | What the member is entitled to, from the member's own records. Section 5 |
| **Exit value** | What the member can bring under its sole control from its held set, against the adversary's best choice from the exposed set. Section 6 |
| **Exit time** | Blocks needed to complete an exit. Section 7 |
| **Maximum safe absence** | The longest the member's software can be away, or blind to the chain, without being able to lose funds. Section 7 |
| **Buried** | Confirmed to the depth set in the member's own conditions |
| **Funding transaction** | The host's unsigned transaction that creates a factory's funding output. The member receives it before it contributes (`signing-round.md` section 4.1), so the funding outpoint is its txid and an output index |
| **Restore** | Loading the node's state from a backup instead of from the live journal on the device. Section 9 |
| **Restore epoch** | A 31-bit number under which every new key is derived: 0 for the original installation, a fresh random non-zero value at each restore. Section 9 |
| **Recovery-only key** | A key derived under an earlier restore epoch. The node never derives one again for signing; only the recovery procedure may (C12) |
| **Tree digest** | `TH("gazpacho/tree", …)` over the funding outpoint and amount, the participants and every item of a creation round, without the host's random value (`messages.md` section 7.12). Two trees are the same if and only if their tree digests are equal |
| **Abandoned creation** | A creation round whose factory was not funded and buried by the member's funding deadline, that stayed Unfinished past the unfinished deadline, or that was Active or Unfinished when its seat was found stale after a restore from the words (`round_ended` reason 12; `messages.md` 6.4 BD2; `signing-round.md` section 7, "Names"). Its records are kept, but it no longer blocks the member (C10). It can still become live (C11), except one of a closed seat, which can only be funded, not live |
| **Dead creation** | A creation round one of whose funding inputs was spent by another transaction that is buried, so its funding output can never exist (C4(d)). Its records are no longer consulted for any decision; they are never removed from the journal |
| **Funded, not live** | A creation whose own funding transaction is buried, but which is not live for this member (C11): it does not hold the whole signed tree (and, under design 2, every payout of its payout path and the distribution transaction), or its seat was closed (C7) before the funding was buried, or C11's time checks failed at a late funding. Terminal. Nothing is ever credited in it; C7 and C10 count it as Dead; the person is told (`funded_not_live`, `local-api.md` 11.4). It arises only when the host funds without this member's ack (breaking H1), after the member's deadline, or after the member left |
| **Unresolved** | A creation for which the member released partial signatures is unresolved while it is neither Live, Dead nor funded-not-live: Abandoned ones included. A lobby is unresolved while any of its creations is. C4(d), C7 and C10 use this one meaning |
| **In progress** | A round is in progress from the member's first nonce until it is Aborted, Live, Abandoned, Dead or funded-not-live: Unfinished, Complete and Awaiting funding included. C10's blocking and C7's drop rule use it |

## 3. The checks

A request is safe to sign only if all of these hold. Each is evaluated on data the member's software built or stored itself.

**C1. Rebuilt, not received.** The member's software constructs every transaction in the request itself, from its own stored state, the host's terms and the proposal's parameters, and signs only digests it computed. Every setting that changes the transactions' bytes is set explicitly, never left to a default of the imported code (`signing-round.md` section 4.1). Every item is signed in one fixed way: a 64-byte signature, the default hash type, no annex, and a stated mode (key path with a stated tweak, or script path with a stated leaf). No item uses a hash type that lets inputs be added. A participant list containing the same key twice is refused. **The funding output's script is checked:** it must be the BIP 86 key of the MuSig2 aggregate of the participant keys in order, read from the output of the funding transaction that the outpoint names. The first import's `factory_set_funding` took the script on trust [C: `src/factory.c:1214-1228`]; at `50f7fa13` the import refuses one that is not the root's key [C: `src/factory.c:2415-2425`], and this check stays the member's own.

**Only that output is the member's concern** (owner decision 17c, 2026-11-26). The member's checks read three things from the funding transaction:
- its txid;
- the one output the funding outpoint names (its index, amount and script);
- the outpoint of its input 0, which it watches for C4(d), and of its input 1, which it may also watch (`GZ_FUND_WATCH_INPUTS`).

Nothing else in it is judged [C: `core/tree/checks.c`, `check_funding`; `core/funding/funding.c`]. Any other output, whether the host's change, a planned host-keyed speed-up anchor or none at all, is the host's business. It never changes the member's verdict under this rule, and a member never refuses a funding because of it.

This rests on two assumptions, both enforced elsewhere in this rule:
- the member's money enters only once that exact txid is buried (C11);
- any other spend of a watched input ends the creation as Dead (C4(d)).

**C2. Own outputs are recognised by own keys.** The member's software identifies its outputs by deriving the scripts from its own keys, never from labels, indexes or positions in the request. This includes any output of the distribution transaction, which the import pays to the member's factory key [C at `50f7fa13`: `factory.h:1456-1465`]; under design 2 every payout and the distribution transaction pay instead the member's own payout script, a 34-byte P2TR script from its BIP 86 receive chain at an index given to that seat only, used by every attempt of its lobby (`exit.md` 3.4), and the member refuses a proposal carrying any other script for itself. Under design 2 the proposal's payout scripts are pairwise distinct and the one at the member's own position is the one it sent; else reason 130 (a duplicate) or 128; on reason 130 the member retires the index (`exit.md` 3.4).

**C3. Value.** The exit value after the request is at least the amount owed after the request. The adversary draws from the exposed set; the member draws from the held set, and may rely only on responses it can make within its maximum safe absence and with fee funds it actually has. In 1.0.0 a member is not expected to hold on-chain coins (owner decision 6, `docs/ux/decisions.md`), so a response that needs a fee beyond what is built into the transaction counts as unavailable unless the member has the coins. Two import facts bear on this: the leaf chain transactions after the first carry no anchor output [C: `src/factory.c:2776-2779`], so they confirm only at their built-in fee; and the distribution transaction gets no anchor when the fee estimator reports below 1 sat/vB [C: `src/fee.c:90-97`, `src/factory.c:4532-4539`].

**C4. Every exposed transaction is accounted for.** For every transaction in the exposed set after the request, the module names which of these applies, and refuses if none does:
- **(a) Harmless:** if it is published, the member still reaches at least what it is owed from its held set.
- **(b) Revoked:** the member holds a secret or a signed transaction that lets it take the funds if this appears, within a stated window W.
- **(c) Outraced:** the member must get a specific transaction buried within R blocks of a specific on-chain event, and has the means to. The module states R.
- **(d) Dead:** an input it spends has been spent by a different transaction that is buried. For a creation round this includes any input of the funding transaction: once one is spent by another buried transaction, the funding output can never exist. Seeing this needs a watch on input 0 of the funding transaction (H11), and optionally on input 1, whose scripts the member does not know (`signing-round.md` section 12.1). The member keeps these watches for every creation it released partial signatures for and that is unresolved (section 2), acked or not: from its ack, or, for an attempt it never acked (Unfinished, then Abandoned), from the inputs its exposure record keeps [C: `core/funding/funding.c`, `gz_fund_member_exposed`; `core/node/fundslot.c`]. How many lobbies the member follows is bounded by C7's watch budget. Dead rests on the spend being buried to the member's depth B (the same as for its acked creations), against a reorganisation; and, as for every chain fact here, on the chain view: one that forged a buried spend would make the member drop that C7 record. Under H11, input 0 is the same outpoint in every attempt of a lobby, so the member watches it once per input-0 outpoint of the lobby (normally one; a second when it joined the lobby again as a new seat, or when the host moved to a new input 0 after every attempt on the old one was Dead), with its spender followed to the burial depth, and may also watch input 1 (`GZ_FUND_WATCH_INPUTS` [C: `core/funding/include/gazpacho/funding.h`]). One buried spender of input 0 resolves every attempt of the lobby: if it is the funding transaction of one attempt, that attempt is Live by C11 or else funded, not live (section 2), and every other attempt is Dead; any other spender makes every attempt Dead. The spend-back always spends input 0, adding other host coins for its fee when input 0 is small, so an honest host's failed creation reaches Dead. A creation stays Abandoned until input 0's spender is buried, or until the member stops following its lobby under C7's watch budget, leaves it and tells the person; a host that never spends input 0 holds a place in that budget until then. A dead record stays in the journal and is no longer consulted.

**C5. Time, from the scripts.** For every output on the member's exit path, the module lists every way that output can be spent, from the script of the transaction it built. The recognised ways are:

| Way | Where the import builds it |
|---|---|
| Everyone on the node signs: key path, or a script path under the untweaked aggregate key | Every tree output; the penalty leaf [C: `src/factory.c:97-118`, `musig.h:186-195`] |
| Host alone after an absolute height | **INTERIM only.** The timeout leaf of each node and of the channel output [C: `src/factory.c:199-214`, `:541-548`]. Under design 2 it is not a recognised way on any shared output: a design-2 tree that carries one fails this check (`exit.md` 3.3) |
| Host alone, with no time lock (a hash and the host's signature, or the host's key alone) | Not recognised under design 2 on any shared output (`exit.md` 3.3) |
| Host alone after a relative delay | Only the spare-liquidity output, under design 2 as under INTERIM: on any other shared output of a design-2 tree it fails this check (`exit.md` 3.1, 3.3). The spare-liquidity output (default 144 blocks) [C at `50f7fa13`: `factory.h:59`, `:464`] |
| Member alone | The member's own outputs |
| Behind a hash, with the signatures the script names | The hash-gated penalty path of the spare-liquidity output [C: `factory.h:379-387`] |
| **Anyone, for the anchor value only** | The keyless pay-to-anchor output on tree transactions and on the distribution transaction, last, 240 satoshis at any fee rate above 0 [C at `50f7fa13`: `src/factory.c:581-635`, `:600`; `channel.h:19-23`] |

A way it does not recognise fails the check. The anchor way is valued at zero: spending it takes no value from the member. **Under design 2** the leaf kickoff's output into the leaf transaction, the one shared output on the path with no payout (`exit.md` 3.1), MUST be key-path only: a P2TR output whose key is the BIP 86 key (no script tree) of the MuSig2 aggregate of the leaf's signers. A script path on it of any kind fails this check (reason 9), because nothing at E would pay the member if the host could spend that output alone before E. (KP, 2026-12-10; owner OD-1 (a), 2026-12-12, reverses owner Q1: that output gets the **kickoff payout** of `exit.md` 3.1. The key-path-only rule stays, because a host path would let the host spend the output before E and so void the kickoff payout.) The member holds the leaf transaction fully signed before it acknowledges (C11; `exit.md` 3.3), so it can always spend that output itself.

The exit must be complete, with a margin, before the earliest **competing claim** on any output on the path or above it. A competing claim is any moment from which someone else can take or replace that output:

- each host-only timeout on the path. In the import every tree transaction below the root kickoff spends an output that carries one, and the root kickoff has none [C: `src/factory.c:1475`, `:1632-1644`]. A fixed kickoff (and a leaf's kickoff) at depth j ≥ 1 spends an output timing out at E − 5·(2j − 1); a leaf transaction at depth d spends one timing out at E − 10·d, and the leaf's channel output copies that script, so it carries the same height [C: `src/factory.c:1312-1316`, `:1635-1644`, `:1749-1754`]. Deeper outputs expire **earlier**, by 10 blocks per level of depth (the import's step of 5 was written for kickoff-and-state pairs; with fixed levels each level is one transaction but still steps by 10). So the binding one is the leaf's, **H_leaf = E − 10·d**, where d is the depth of the member's leaf (`spec/exit.md` 4.1, vectors X1). An end height of 0 builds no timeouts at all [C: `src/factory.c:185`, `:541`, `:1636-1644`];
- the lock time of **every pre-signed transaction in the exposed set** that spends an output on the path or above it, whenever the member's balance exceeds what that transaction pays the member. Today that is the **distribution transaction**, which already exists in the import: a key-path spend of the funding output, locked to a chosen height, co-signed by every participant at creation [C: `factory.h:471-486`, `:1237-1256`; `src/factory.c:4430-4624`]. Once its lock time passes, anyone holding it can publish it and void the whole tree, unless the root kickoff is already buried, in which case it is dead under C4(d).

The two bullets above are **INTERIM** (S1, 2026-12-08). Under design 2 the competing claims on a member's path are:

- **the payouts' lock time E.** From block E + 1 every shared output still unspent on the path can be spent by its payout (`exit.md` 3.1, 4.1). A payout pays the member at least its capacity, so it is harmless (C4(a)) while the member's balance is at most its capacity: `channel.md` CH-14 and owner decision 2a (2026-12-03) keep it there;
- **any revoked host commitment,** before or after E. Only the penalty answers it, within W (`exit.md` O-1, 4.4's watch interval).

There is no host-only timeout on any shared output of a design-2 tree (the table above), so neither INTERIM bullet applies to one.

Former open point 4 (which way the timeouts are staggered) is settled by the first INTERIM bullet.

**C6. Children before parents.** A round is divided into ordered tiers (`signing-round.md` section 5). The member releases its partial signatures for a tier only after it holds and has verified the final signatures of the tier below. So the member never helps create an output without already holding its own signed exit from it. Creation may use one tier, because of C11. Under design 2 that tier holds the tree transactions, every payout and the distribution transaction (`exit.md` 3.3); C11 requires the payouts held before the factory is live. For tree transactions, "holds" means holds the fully signed transaction. For a channel commitment, "holds" means holds the peer's verified partial signature and nonce and can complete its own (section 4.3; `channel.md` 8; SL2-B9 spec pass, 2026-12-12).

**C7. Exposure is recorded before it happens.**
- **When.** The exposure record for a transaction is written durably **before the member's first partial signature or channel signature for it is sent**, in the same atomic write as the bytes to be sent. It is not written at nonce time: a public nonce exposes nothing. So a failure in the nonce step leaves no record, and a retry may use the same funding outpoint.
- **Two spends of one output.** Two different transactions that spend the same output may both be signed only if C3 to C5 hold with both in the exposed set. Two cooperative closes that pay the member the same amount pass. Two close attempts of one close check pass exactly when the member's own output (script and amount) is the same in both (`close.md` 6.5; 2026-12-09).
- **One tree per funding output, ever.** (This bullet binds creation rounds, purpose 1. A cooperative close round, purpose 4, on a Live factory's funding outpoint is judged by C40 instead; its exposure record names the close, not a tree: `journal.md` record `exposure`, `close.md` 6; 2026-12-09.) The record for a creation round (`journal.md` record `exposure`) holds the funding outpoint, the funding transaction and the **tree digest** (section 2; `messages.md` section 7.12). The member refuses a round on an outpoint it holds a record for unless the round's tree digest equals the recorded one (`round_abort` reason 11). So a retry after any partial signature was released must use a new funding outpoint (H11). The host builds a new funding transaction for it, unbroadcast, which costs nothing. The funding transaction is kept in the record because C4(d) needs its inputs for as long as the record lasts, and compaction never drops it.
- **Fresh funding output.** The member contributes to a creation round only if the funding output's script (C1) is the aggregate over a participant list that contains, exactly once, **the member's current key for this lobby**: the factory key and contribution key it derived under its current restore epoch for this lobby, as fixed at the seat's first `ready` (`messages.md` 6.4) and saved in `seat_key`. Otherwise it refuses with `round_abort` reason 12. This needs no recognition of old keys: the member compares the list with the one key it holds for the lobby now. A tree the member signed with any other key spends an output that commits to that other key, so it cannot spend this one [R]. This is what makes C7 survive a restore (section 9).
- **BD4. Its own pair, exactly once** (BD, 2026-11-17). The member MUST refuse (`round_abort` reason 12) a participant list in which its pair (factory key, contribution key) is not present exactly once, its factory key stands beside another contribution key, or its contribution key stands beside another factory key. Before its first nonce it MUST also derive its factory key again and compare it with `seat_key` (`signing-round.md` section 2, BD5). Rationale: since BD no factory-key signature ties the factory key to its seat. Only the key's owner can lose by a wrong pairing, and this check is the owner's own. Any other seat that claims the factory key cannot make its partial signatures, and the blame falls on the contribution key that claimed it (`docs/notes/k1-join-binding-check.md` section 3).
- **Leaving the record.** A record leaves the exposed set only by C4(d), or, for an Abandoned creation, by archiving under the watch budget below. The transactions of an Abandoned creation are C4 class (a), harmless: nothing is owed in a creation that is not live (C11), and every pre-signed transaction of it that can pay the member pays a script of its own receive chain (C2; `exit.md` CH-16).
- **Closed seat.** The member's seat in a lobby is closed when it sent `leave` for it (`messages.md` 6.6; the person may always leave, `local-api.md`), the host removed it, the lobby ended (Cancelled or Failed), or the seat is stale after a restore (`messages.md` 6.4 BD2). From then on the member answers nothing for that seat and never derives its factory key again; a later join of the lobby is a new seat with a new key pair, whose trees cannot spend an outpoint of the old seat (this rule's fresh funding output). The member does not join a lobby again while a closed seat of it is still followed (`exit.md` 3.4): while an attempt of the closed seat is unresolved, or Abandoned and not yet Dead, a join of the lobby is refused at once (`closed_seat_followed`, `local-api.md`), a stale seat after a restore included. An attempt archived under the watch budget (below) is no longer followed and does not count, so the person may join a dropped lobby again (at most 16 attempts of a lobby are archived: a lobby with more is not, fail closed, and its join waits until they are Dead). A creation of a closed seat never becomes Live (C11): if its funding is buried it is funded, not live (section 2).
- **Stopping by hand.** The person may stop following a lobby whose seat is closed and none of whose creations is in progress (`local-api.md`, `POST /lobbies/{id}/stop-following`). It is the same act as a budget drop, without the `leave` (the seat is already closed): record `watch_dropped`, the records archived, the payout index free, the notice `watch_dropped`. The person can then join the lobby again.
- **Compact records.** A record of an Abandoned creation moves out of memory into a compact form (outpoint, tree digest, the funding transaction's inputs, lobby, host key, deadlines); the `exposure` record itself stays in the journal (`journal.md` 9), and whether it is archived is read from records that are not compacted while it is not (`round_ended`, `watch_dropped`, `exposure_archived`, `slot_closed`; `journal.md` 13 point 2). This rule and H11's member check consult it while the member's seat in its lobby is open; C11 consults it while the member follows the lobby. Once neither holds, it is archived at once: kept, not consulted, since that seat's factory key never signs again (`signing-round.md` 2). A Dead record is archived.
- **Watch budget.** It applies to creation rounds (`purpose` 1), whose funding transaction the member does not sign; no other purpose is counted or dropped by it. It counts unresolved lobbies (section 2). The member follows an unresolved lobby by one watch per input-0 outpoint of its funding transactions, normally the same outpoint in every attempt (H11), with the spender followed to the burial depth (C4(d)); the budget counts the lobby once. It follows at most 6 unresolved lobbies of one host and 24 in all, and at most 16 creations with partial signatures out in one lobby that are not Dead (Dead ones do not count: once input 0's spender is buried every attempt of the lobby is Dead, and a later one on a new input 0 starts a new count). When a proposal would exceed 6 or 24, it first stops following the oldest lobby of that host (or of any host, for 24) in which no creation is in progress (section 2: every one Abandoned, Dead or funded-not-live; none held Active, none Unfinished or Complete with partial signatures out, none acked and waiting for a place to be followed), records that it did (`journal.md` record `watch_dropped`), **leaves that lobby** (`leave`, reason 1, saved in the same write), and tells the person, naming the host and the lobby (`watch_dropped`, `local-api.md` 11.4); it never stops following one without telling the person and leaving it. The lobby's records are then archived, in the same write: every attempt of it that is Abandoned is named in record `exposure_archived` (`journal.md` 9), so a restart keeps them archived (a lobby with more than 16 such attempts is not archived: fail closed, its join stays refused until they are Dead); and its payout index is free (`exit.md` 3.4). Archiving is per attempt, never per lobby: an attempt the member signs in that lobby later, under a new seat, is a new record, followed and checked as usual. Only when no such lobby exists, or for a lobby's 17th creation, does it refuse the proposal (reason 129), and it tells the person once per lobby (`watch_budget_full`, `local-api.md` 11.4). This is safe: nothing is credited in a creation that is not live (C11), and every pre-signed transaction of a design-2 factory that can pay the member pays a script of its own receive chain (C2; `exit.md` CH-16). A funding transaction can spend an output the member co-owns only if the member signed it, in a close or rotation round (`purpose` 4 or 5), which the old factory's exit engine follows (`exit.md` section 8, spend class S6) and this budget never drops. A coalition of free seats can fail 16 creations of one lobby (at most 4 × `target` seats, `messages.md` 6 "Seats and reconnects"); the refusal then only ends the member's part in a lobby already being disrupted.
- **No attempt after an abandonment.** Once any attempt of a lobby in which the member released partial signatures is Abandoned (its funding or unfinished deadline passed, or its seat was stale after a restore from the words: `round_ended` reason 12, section 2), or once it refused that lobby's 17th creation, the member takes part in no further attempt of that lobby: it refuses a later proposal of it (reason 129) and follows only what it already signed. While it refuses for this cause it answers every `ready_check` of the lobby with `unready` (reason 4, watch budget), so the host does not choose it and does not read it as a refusal of its terms. An attempt archived under the watch budget (above) does not count. The rule lapses once every attempt of the lobby in which it released partial signatures is Dead (or funded, not live): the host's next attempt then has a new input 0 (H11, H21) and is judged afresh. An honest host's retries are not affected: they come within the lobby's signing budget, before any of those deadlines; an acked attempt it gives up becomes Dead once its next attempt's funding, or its spend-back (H21), is buried.
- **What a hostile host can still pin, and for how long.** A followed lobby can be dropped once no creation of it is in progress. By the rule above, the last attempt that can be in progress is one started before the lobby's first abandonment, so a lobby holds a place in the budget, undroppable, for at most two of the longer of the member's deadlines after its first partial signature in it: two unfinished deadlines (one signing budget each, at most a day by `terms.md` term 20, less under the member's own conditions) or two funding deadlines (2 × 36 blocks in Slice 1, about 12 hours). A party that can get the member to join 24 lobbies (with at least four host keys, six lobbies each) and to release partial signatures in each can make the member refuse every other proposal (reason 129) for that long, and for longer only by getting it to join new lobbies. Dropping never runs out: the member drops a lobby whole, and its memory of the lobbies it dropped is a cache of the journal's records, which a full cache never stops (re-reviews of #137, round 6). It gains nothing else: nothing is owed in a creation that is not live. The person can always leave a lobby (`local-api.md`, `POST /lobbies/{id}/leave`); that stops further attempts in it at once, and its place in the budget then lasts at most until the deadlines of the attempts already signed.

**C8. Parameters inside the member's own limits.** Every setting that affects who can spend an output, or when, or how much it holds, is inside a range set by the member's own conditions. Matching the host's published terms is necessary and proves nothing about safety. The settings, each with its source and encoding in `signing-round.md` section 4.1:

| Setting | Member's limit, or rule |
|---|---|
| End height (every host-only timeout derives from it) | Not past; not 0; the member's `leave_by` with every step of its path missing, H_leaf − (B − 1) − n·A − M (`spec/exit.md` 4.4, with H_leaf = E − 10·d and n = d + 3), is at least the funding deadline plus B plus one block of being live (C5, section 7) (INTERIM). Under design 2: `messages.md` record 24's design-2 bounds at the member's counted tip, the lower bound and an upper bound from the frozen terms' lifetime and wind-down (the placement of `terms.md` 4.5 is the host's, H6) |
| Spare-liquidity delay | Inside its conditions |
| Step and number of states of each timed layer | Inside its conditions. All levels are fixed in Slice 1 |
| Shape | The level arity is the terms' shape entry for the member count, interior widths then the leaf kind 3 (`terms.md` section 4.1); inside its conditions |
| **Leaf kind** | **Every leaf of the built tree is a pseudo-Spilman leaf with exactly one member** (the import's `is_ps_leaf`, two signers: the host and that member), and the member's own factory key is on exactly one leaf. A non-pseudo-Spilman one-member leaf and a multi-member leaf are both refused (reason 9): sections 6 and 7 analyse no other kind, and a non-pseudo-Spilman leaf under fixed levels would read a layer the import never set [C: `src/factory.c:148`, `:1651-1652`] (review 3, F1, F17) |
| Number of fixed levels | Exactly D, the depth of the deepest leaf (`terms.md` section 4.2), so every interior node is fixed. All levels are fixed in 1.0.0 |
| Members per sub-factory, K | **1** in 1.0.0 (owner decision 5). K = 1 alone does not give one member per leaf; the leaf kind row does |
| Member count | Inside its conditions (its own minimum, at least). Under design 2 at most 230 (one TRUC payout must pay every member under an output; #508) |
| Tree fee rate | The proposal's rate (record 30) is exactly the frozen terms' `tree_feerate`; every tree transaction pays exactly ⌈rate × its own signed size / 1000⌉ (`terms.md` 4.2, the builder of #46 and later), which the rebuild and the import's own audit (`factory_check_tree_fees`) check. The rate at least `max(100, min_tree_feerate)` sat/kvB, the member's own floor (its conditions, `terms.md` 9; default 100 sat/kvB, 0.1 sat/vB), else refuse (reason 9); and at most its ceiling, by default the term's maximum, a sanity bound because the host pays every tree fee from the funding (`terms.md` 4.4; `exit.md` 5.9). The same floor binds the host's commitments through `channel.md` CN-15 (`commit_feerate` ≥ R). (S2, 2026-12-08; owner, register row 193: R is a lobby term and a member may require a floor. It said "at least 100 sat/kvB ... at most the member's ceiling, a sanity bound only") |
| **nSequence** | **On the tree transactions of every design-2 factory** exactly 0x00000001, with version 3: a member refuses a design-2 tree without it. Only a design-2 factory can hold a balance (owner decision 1; the zero-balance gate, section 12); an INTERIM factory, in any slice, credits nothing, so its tree may carry the import's 0xFFFFFFFE. Under design 2, exactly 0x00000001, with version 3, on the input of every transaction the member partially signs that is a tree transaction or spends a tree output and that someone other than the member can complete and broadcast: the tree transactions (root and fixed kickoffs, the leaf kickoff, the leaf transaction), every payout, the host's commitment, every cooperative close, and, from the receiving-room phase of 1.0, every splice, leaf change and pseudo-Spilman chain step. Not required on the member's own commitment, which only the member can complete and which carries the channel format's 0xFFFFFFFE (upstream; both sides build the same bytes, so no other value is signed), on the distribution transaction (it spends the funding output; 0xFFFFFFFE), or on a timed layer's state (its delay). No payout or distribution with 0xFFFFFFFF (owner decision 3, 2026-12-03; regtest evidence `design-compare-2026-12-02`) |
| Tree anchors | On, always, in 1.0.0 (owner decision 6: pay-to-anchor outputs so anyone can raise a fee) |
| Split of the leaf between channel and spare liquidity | **By the spare rule the proposal names** (`terms.md` 4.2a; `messages.md` 7.2 record 52). **Rule 0** (INTERIM trees, and design-2 factories saved before rule 1, whose saved proposal has no record 52): half each by the import [C: `src/factory.c:1299-1323`]; checked by rebuilding. **Rule 1** (every new design-2 tree; record 52 = 1, else refused, reason 9; record 52 in an INTERIM proposal: refused, reason 9): every leaf transaction pays exactly c = `channel_sat` + P(R) to the channel, exactly S_min(R) = P(R) + 546 to the spare and 240 to the anchor; every fixed node's output j is exactly R1(child j) and `funding_amount` exactly R1(root) (`terms.md` 4.2a). Checked three ways, each refusing on its own (reason 9): Gazpacho's rebuild; the import's rebuild in capacity mode (every capacity c, leaf stock S_min), compared by `gz_tree_import_compare`; and these amounts recomputed from the terms and compared with the bytes the member signs. A saved factory is always rebuilt and checked under the rule its saved proposal names, never under the software's default. A rule-1 factory holds no balance until the B0-3 gate condition of section 12 is met |
| Channel amount | **Every** leaf's channel output at least the terms' `channel_sat` (a host that pays one member less than its terms promise is refused by all); the member's own channel at least its own minimum. Under design 2, every channel output at least max(`channel_sat`, that member's minimum where it is the member's own) + P(r), and every spare-liquidity output at least 546 sat (`terms.md` 4.4); under spare rule 1 every channel output is exactly c and every spare exactly S_min(R) (split row; a member whose own minimum is above `channel_sat` does not fit, `terms.md` 9); the member's capacity is defined as output − P(r) only after this check. Every channel and tree payout and the distribution transaction pays the member at least its capacity (tree payouts and the distribution transaction: at least the member's own channel output, which is its capacity plus P(r); amounts are rebuilt exactly, `exit.md` 3.3, the remainder of a tree payout's division going to its fee); a spare-liquidity output has a payout only when it can pay each member under it at least 546 sat after the payout's fee and anchor, as #508; that payout is excluded from the capacity bound. After setup a channel's output value MUST NOT change unless every payout above it on the member's path that pays a capacity is re-signed at the new value, held and journaled before the old state is revoked; otherwise only while the member's balance stays at or below the smaller of the old and new capacity (owner decision 2a). No 1.0.0 operation changes a channel output |
| **Script paths on shared outputs (design 2)** | None that the host can use alone, with or without a time lock (after an absolute height, after a relative delay, or behind a hash and its signature alone), except the spare-liquidity output's relative delay (`exit.md` 3.1); the leaf kickoff's output into the leaf transaction key-path only (C5; `exit.md` 3.3). The INTERIM timeout leaf is allowed only in an INTERIM factory, which holds no balance (section 12) |
| Placement | Sequential only |
| Hash path on spare-liquidity outputs, and one hash per node | Each hash used for one state only; the same hash for two states is refused. A tree in which any node with index 512 or more carries such a hash is refused, because the import's member copy ignores it there [C: `src/factory.c:393`]. Slice 1 carries no hashes (no penalties in Slice 1, `signing-round.md` section 15) |
| **Payouts (design 2)** | (S2, 2026-12-08.) Exactly one payout on every shared output of `exit.md` 3.1 except the leaf kickoff's output into the leaf transaction (KP, 2026-12-10; owner OD-1 (a), 2026-12-12, reverses owner Q1; draft 2: the exception holds only where more than one member is under that output. In a one-member leaf, that output's **kickoff payout** is a tree payout under this row, 101,056 to the member in T1-4 at R = 100 under spare rule 1 (200,510 under rule 0), and a proposal without it is refused as a missing payout, section 12 value 1. A member MUST refuse a kickoff payout on a leaf kickoff's output with more than one member under it, and MUST refuse a payout that pays a member under its output less than that member would be paid at E under any state that can later spend that output: the **payout invariant** of `exit.md` 3.1 (draft 3: draft 2 had the comparison the wrong way round). The three vectors of `tools/spec-vectors.py` AC6 fix it: the K = 1 kickoff payout (200,510 against 200,000) and the root output's payout (201,016 against 200,763) are accepted (spare rule 0; under rule 1, section AS of the same file: 101,056 against 100,546, and the depth-1 output's payout 101,562 against 101,309), and a K = 2 kickoff payout after a sale (200,255 against 274,616) is refused. A kickoff payout's input MUST be the leaf kickoff's output 0 rebuilt from the member's held tree, never the channel outpoint that shares its key (`channel.md` CN-3a)); version 3, lock time E, one key-path input with nSequence 1, one output per member under the spent output to its payout script in member order, no host output, a 240-sat P2A last, fee ⌈R × its own signed size / 1000⌉, plus, on a tree payout, the remainder of its division (fewer satoshis than members under the output; fix round 1, revd2sb L4). Amounts: a **tree payout** pays each member under the spent output its **payout capacity** (its channel output, max(`channel_sat`, its minimum) + P(R); #508's `member_capacity`) plus an equal share of the rest, the remainder of the division to the fee; a **channel payout** pays the channel output less its fee and anchor; a **spare payout** pays an equal split, and exists only when each share is at least 546 sat after the payout's fee and anchor (under spare rule 1 it always exists and pays exactly S_min(R) − fee(1) − 240, 546 sat at 0.1 sat/vB; its absence is refused, reason 1). Each is rebuilt and compared byte for byte (C1). Every payout script is exactly `OP_1 0x20 <32 bytes>` (P2TR), else refuse (reason 128): P(R) and the 124-vbyte channel payout assume it. Two words, defined once: the **payout capacity** is the channel output; the member's **capacity** is the channel output less P(R), which is what the channel payout pays (`terms.md` 4.4) |
| Distribution transaction | (S2, 2026-12-08; it said "if signed ... Not signed in Slice 1".) **Required in a design-2 factory, forbidden in an INTERIM one.** Rebuilt by the member, not received (C1): outputs from the import's `factory_compute_distribution_outputs_balanced` amounts with each member's payout script (each member its channel output, its leaf-stock share and an equal share of the rest, the remainder to the first member, `exit.md` 3.3); lock time exactly E; input nSequence 0xFFFFFFFE; at most 230 members; rebuilt byte for byte. The member also checks, independently of the import, that its own output is at least its payout capacity. Which branch of that function runs depends on whether member capacities are set: with none (today's `tree_import.c`) it falls back to an equal split [C at `50f7fa13`: `src/factory.c:5532-5536`]; `factory_build_distribution_tx_unsigned` takes the anchor out of output 0 only when output 0 exceeds it (`:5246-5252`) and takes the lock time as an argument without reading `cltv_timeout` (`:5224-5262`). **The branch is fixed** (fix round 1, revd2sa N2, revd2sb L3): the capacity branch (`distribution_outputs_capacity`, member capacities set to each member's channel output) is the rule; a distribution whose amounts are the equal-split branch's is refused (reason 1) unless both give the same bytes. **[DEVIATION] The stock split differs from the tree payouts'** (revd2sb L5): the designer splits the host's stock "evenly among all clients" (Delving 1143/26); the tree payouts give each member under the output an equal share of the rest (#508), while the distribution gives each its own leaf's stock share and then an equal share of the rest (the import). Both pay at least the payout capacity, and they agree while every channel output is equal, as in 1.0.0 (`terms.md` 4.4); revisit when channel sizes can differ |
| **Builder end height (design 2)** | (S2, 2026-12-08.) A design-2 tree is built with the builder's end height 0: no timeout leaf exists to place. E enters only `messages.md` record 24, the payouts, the distribution transaction and the dates. A tree whose bytes carry any script path on a shared output other than the spare-liquidity output's CSV leaf is refused (reason 9), whatever the builder was given (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-2) |
| Funding amount and script | The amount equals the terms' funding rule, R(root) of `terms.md` section 4.2, and the funding transaction's output; script as C1 |

When timed layers arrive, C8 must also bound step × (states − 1) to at most 65,535 per layer, because the import's delay is a `uint16_t` [C: `src/dw_state.c:9-12`] (review 3, F23).

A timeout that is already past, or closer than the exit time plus margin, is refused. Concretely for 1.0.0: the check of the end-height row above, at the member's own constants (`spec/exit.md` 4.3).

**C8a. The frozen terms.** Every proposal parameter that the terms fix equals the frozen current value, and the proposal's terms digests (outer and current) equal the ones named in the member's own `ready` (owner decision 1; `terms.md` section 8). Attempts within one round's time budget reuse the same frozen values.

**C9. Nothing in flight is stranded, and the channel is quiet.** A request that touches a channel's anchor is refused unless the channel has been paused by agreement of both sides, and stays paused until the request is resolved. A request that closes or replaces a channel is refused while a payment is in flight on it, unless the resulting sets still let the member claim or reclaim that payment.

**C10. One open round per output.** The member takes part in at most one round in progress (section 2) touching any given output it has an interest in. A second proposal touching such an output is refused (reason 6). What a round touches: a **creation round touches only its own funding outpoint and the outputs of its own tree**, not the inputs of its funding transaction. An attempt of the same lobby that is in progress (Unfinished, Complete or Awaiting funding) does not block that lobby's next attempt, which H11 puts on a new outpoint whose funding transaction has the same input 0 as the old one; at most one of the two can ever be funded, and C7 keeps both records. An Abandoned creation is no longer in progress and blocks no round on its outpoint, but it stays unresolved (section 2): it still counts for H11's member check (H11), and its lobby stays watched within the member's watch budget (C7) until resolved or until the member stops following it there, leaves it and tells the person; H11's member check consults it only while the member's seat in that lobby is open (C7). **The member checks H11 itself** against every creation attempt of the lobby in which it released partial signatures and that is not Dead (acked or not, Abandoned included), whether the round is still in memory or only in its exposure record, which keeps the funding transaction: the next attempt's funding must have the same input 0, or it is refused, reason 6. So, while the member's seat in the lobby is open (C7), "at most one can be funded" does not rest on the host. Once the seat is closed the member takes no further part in that lobby; a late funding of an Abandoned attempt is then followed only as C11 says. An exposure record that is not archived and whose lobby the member cannot identify counts as this lobby's (fail closed); an archived record never counts (C7), except that a proposal on another output of an archived attempt's funding transaction is still refused (H11), and another tree on the archived attempt's own outpoint is still refused (C7, reason 11). A lobby's records are not compacted while an exposure record of that lobby is not archived (`journal.md` 13 point 2), so only a damaged journal can produce such a record. (Review 3, F6: without this rule every retry after a partial-signature failure would be refused.) **Close attempts** (2026-12-09): a cooperative close round touches the funding output. While a close attempt with the member's partial signature out is unresolved, a further close proposal on that output is refused (reason 6) unless it is an attempt of the same close check whose member output, script and amount, is identical (`close.md` 6.5, CCL-12); creation rounds of other factories are not touched by it.

**C11. A factory is live only when its funding is buried.** The member treats a factory as live, and accepts any payment in it, only when it holds the whole signed tree (and, under design 2, every payout of its payout path and the distribution transaction, `exit.md` 3.3), its seat in the lobby is still open (C7), and the exact funding output of that tree, with the exact amount and script, is buried, the burial proven as `exit.md` 4.6 requires; while the view is in doubt it waits. Every tip a signing check uses is the view's current counted tip, re-derived at each new tip and reorganisation. The funding is the host's own coins and can be spent elsewhere until then. If the funding is not buried by the member's funding deadline, the creation is abandoned. Funding buried later makes an abandoned creation live only if its seat is still open, the member still holds the whole signed tree (for tree transactions: the final signature of every one it signs, all that `round_tier_result` gives a member and everything its exit relies on, `messages.md` 7.6 and 7.7; and, under design 2, those payouts) **and** C5's and C8's time checks pass again at that moment (under design 2: `messages.md` record 24's bounds at the counted tip), since the margin was judged at signing. A creation whose own funding is buried and that fails any of these is **funded, not live** (section 2), its `why` the first that fails in the order seat (`left`), tree (`not_held`), time checks (`late`): terminal, nothing is ever credited in it, it no longer counts in C7's budget, and the member raises `funded_not_live` (`local-api.md` 11.4). Watching for this needs a "watch this txid to a depth" action (`signing-round.md` section 12.1). The member keeps following every lobby in which it released partial signatures until it is resolved (C4(d)), within its watch budget (C7); when it stops following an Abandoned one to make room it leaves that lobby and tells the person, and a funding of that lobby buried later is not followed. Nothing is ever credited in it: its seat is closed, so if the member sees it at all, it is funded, not live. If two attempts of one lobby are both live, it raises attention (`lobby_two_live`, `local-api.md` 11.4); both stay followed for exit. In 1.0.0 no key is handed over (`exit.md` 1.1).

**C12. After a restore, sign nothing with old keys.** A restored node signs only with keys of its current restore epoch, and contributes to a request only through C7's fresh-key rule: its own entry must be its current key for that lobby, the pair fixed at the seat's first `ready` under the current epoch. A seat whose saved epoch is not the current one sends no `ready` (`messages.md` 6.4, BD2), so it never gets a factory key under an old epoch. It never derives a key of an earlier epoch in order to sign, so it cannot sign with one, whatever the request names, and whether or not the backup knew of the factory or round. This is how C12 is implemented; no step tries to recognise an old key in a request (review 3, F3: a restored node does not know the epochs and indexes used after the backup, so it could not). The recovery procedure (a recovery close or exit after the host proves the latest state, `DESIGN.md` sections 6 and 9) belongs with the exit engine (Slice 3), and it alone may ever derive old keys. Its 1.0.0 part is now `exit.md` 5.7: the restored member asks the host to close with its own commitment, never publishes its own automatically, and at `host_force_by` is offered the choice; recovering the keys of factories joined after the backup (R7) is not yet specified. Section 9 gives the rules.

- **C12 exception (proposed).** *Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.* A restored node MAY derive a channel's revocation basepoint secret of an earlier epoch, at the epoch and index named in that channel's penalty record (`exit.md` CH-19) (the key family of `exit.md` CH-18, used for nothing else), solely to sign a penalty transaction, and only when (a) the transaction it spends is a commitment of the host already confirmed on the node's trusted chain view, (b) that commitment is one the node holds the revocation secret for, and (c) every output of the penalty pays the member's current `payout_script` for that factory. The secret is used for nothing else and never leaves the signing module. It MUST NOT be used to derive or use a key of the factory or contribution branches, or to produce a MuSig2 nonce or partial signature (`exit.md` CH-18). **Rationale for the exception:** a penalty is a one-key spend of an output that is already on chain; no round, tree or nonce is involved, so it cannot cause the double signing R3 prevents. Without it, a restored wallet holding only the penalty record (`exit.md` CH-19) could see a breach and not answer it. The alternative, signing every penalty at revocation and keeping only signed data, would store a ladder of signed transactions per revoked commitment instead of one 40-byte secret.

**C13. A payment is a signature.** Accepting or making a payment signs new channel states, so it runs this module like any other request. A member with an unbroadcast cooperative close in its exposed set therefore refuses further payments on that channel. Restated for `close.md` (2026-12-09): from the batch that saves the member's first partial signature on a cooperative close (its exposure record) until the funding output is spent by a transaction buried at depth B, or that close is Dead (C4(d)), the member accepts and makes no payment, adds no HTLC and takes no fee change on that channel, whether or not the close was broadcast and whatever the host says (`close_cancel` included). Before that batch the pause of a `close_answer` is in memory only: a change of balance then makes C40's CCL-7 fail, so nothing is signed.

**C40. The cooperative close** (2026-12-09; `close.md` 5, which this check is). A member signs a close round (purpose 4) only if every check CCL-1 to CCL-14 of `close.md` 5 holds, run on the proposal and again on `round_all_nonces` before the exposure record is saved. In short: the factory is Live with a current-epoch key and its gate still passes; the participants and funding equal the held tree's; T_dl < E, the funding output unspent and buried, no tree transaction seen, the person's approval recorded before E_life; the channel quiet; the close rebuilt by the member, version 3, lock time 0, one input with nSequence 1, the outputs in order with a 240-sat P2A last; **its own output exactly b** (the current commitment's main output, `channel.md` 4.5; 0 under the zero-balance gate, then no output) **to its own `payout_script`, once**, and no other output to a script of its own; every other output a P2TR of at least 330 sat to a held payout script or the host's script; the fee exactly at `close_feerate`, which is between max(R, its floor) and its ceiling; at most 10,000 vbytes; no other close attempt in progress unless its own output is identical; its gate open; and (draft 2 of `close.md`, CCL-14) **every** member's amount equal to that member's own signed `close_answer`, carried in the proposal, so a close underpaying any member is refused by every member. The close is then C4(a): it pays exactly what is owed to a key only the member holds, and leaves every held transaction valid while the funding output is unspent.

If any check fails, the member's software sends nothing for that request, tells the host it refused, and keeps its sets unchanged.

## 3a. The checks for the solo tree (every new design-2 factory; 2026-12-17)

Built on tentative owner decisions (2026-12-07). A request on a factory whose saved proposal carries `round_propose` record 54 = 1 (`terms.md` 4.2b) is safe to sign only if section 3's checks hold as restated here. Any failure is reason 9 unless named, before any nonce. Which tree a saved factory is comes from its saved records alone; records that match no tree refuse the factory (fail closed, nothing signed; `docs/design-2026-12/SOLO-TREE.md` 2, D-solospec-8).

- **C1. Rebuilt, not received.** The member builds the tree, the distribution transaction, every tree payout and every channel payout itself, from the frozen terms, the proposal and its keys, and signs only digests it computed. Its rebuild is compared byte for byte with **the import's prefix build** (`signing-round.md` 13a; `terms.md` 4.2b step 3) and checked on the bytes (step 4). The cut keeps every assertion of E1: each dropped node is a two-signer leaf kickoff under a kept node, or a leaf state under one; exactly n kickoffs are dropped; each spends exactly the solo tree's channel output at that position, with the same member, script and amount.
- **C2. Own outputs by own keys.** The member's channel output is recognised by CN-2's script from its own factory key and the host's, at the position the split rule gives; every payout pays its own payout script (`exit.md` 3.4).
- **C3. Value.** The exit value is at least the owed amount: every output on the path has a payout paying the member at least its capacity, and every competitor at E pays it at least b once it confirms (`docs/notes/solo-leaf.md` 3.2). No response needs a wallet coin: each payout is bumped from the member's own output (5.3).
- **C4. Every exposed transaction accounted for.** The tree transactions, payouts and distribution are (a) harmless; a sibling's commitment and a sibling's exit are (a) (they put the member's channel on chain early, `channel.md` 2a); revoked host commitments are (b), as before.
- **C5. Time, from the scripts.** On every output of the path the recognised ways are: everyone on the node signs (key path); the member alone on its own outputs; anyone, for a P2A's 240 sat. **No output carries any other way**, so the spare-liquidity row of C5's table does not apply: a host-alone path of any kind, with or without a time lock, on any output of a solo tree fails this check. The competing claims are the payouts' lock time E and any revoked host commitment, as under design 2.
- **C6. Children before parents.** One creation tier: the tree, the distribution, every tree payout and every channel payout (10 items in T1-4; `exit.md` 3.1a).
- **C7. Exposure recorded first.** Unchanged.
- **C8. Parameters.** Section 3's C8 rows apply, with these replacing the leaf rows:

| Setting | Rule |
|---|---|
| Tree form | Record 54 = 1; record 52 absent; record 56 absent (`messages.md` 7.2) |
| **Leaf kind** | Every member's position under the split rule is a **channel output of its parent node**: a P2TR output with CN-2's key of the host and that member, BIP 86, no script path, of exactly c. The member's own factory key is in exactly one channel output. A leaf kickoff, a leaf transaction, a spare output or a stock output anywhere in the tree: refused |
| Amounts | Every channel output exactly c; every output into a node exactly that node's R_S; funding R_S(root) (`terms.md` 4.2b) |
| Spare records | Record 32 = 144, record 34 empty |
| **nSequence** | 0x00000001 with version 3 on every tree transaction and every payout; the distribution 0xFFFFFFFE; **on every commitment of the member's channel, the member's own included, and on the release: 0x00000001** (`channel.md` CN-1b), derived from the saved record 54 by the signer itself and refused when a request carries another value |
| Payouts | Exactly one payout on every output into a node and on every channel output, and the distribution; none on anything else (`exit.md` 3.1a) |
| End height | `messages.md` record 24's solo bounds (X = (B − 1) + (D + 1)·A + M) |
| Terms | `terms.md` 4.2b's receipt floor holds for this member count (it was checked on receipt for every count) |

- **C8a. The frozen terms.** Unchanged.
- **C9, C10.** Unchanged.
- **C11. Live only when the funding is buried,** and the member holds, fully signed, every tree transaction of its path, the distribution, every tree payout of its path and its channel payout.

**The zero-balance gate (12) for a solo-tree factory.** It credits a member only when the member holds, fully signed and verified, every tree transaction of its path, the distribution, every tree payout on its path and its channel payout (C11; `payouts_held`; revssb L3), and the held tree passes the checks above when re-run from the saved proposal. There is no kickoff-payout condition (B0-3's condition is for leaf-pair factories). It reads the tree form from the saved records and from the held bytes (`gz_tree_profile`'s SOLO profile), never from a software flag; the two must agree, else it credits nothing (revssb M5).

## 3b. Automatic pre-signed spends: the labelled-exception register (AX; ruling 9; TENTATIVE)

(Owner decision of 2026-12-22, A16, register row D-chat-24, `docs/MILESTONE-PLAN.md` 22 ruling 9, DECIDED; `docs/design-2026-12/PRESIGN-MAP.md` on branch `presign-map`, 2.4 and 4; `channel.md` 7.6. D-gatespec-10, -16.)

**The rule.** Owner decision 3 allows one pre-signed rate per transaction. An **automatic pre-signed spend** is a pre-signed transaction, or a series of them at rising fees, that a tower, the locked watcher or the wallet broadcasts **without the person's action at that moment** and that spends, or pays fees from, value the member would otherwise receive. Every such spend belongs to exactly one **family** of the register below, and:
- **AX-R1. Registered or refused.** The member's signer MUST NOT sign, and the wallet MUST NOT hand to a tower or the watcher, any automatic pre-signed spend whose family is not registered with status **registered** or **registered tentatively**. *Registered tentatively* means registered on an owner decision that is itself tentative (ASSUMED in `docs/MILESTONE-PLAN.md` 22): the family is in the compiled register and bounded and tested like any other, and it leaves the register, in the same pull request, if the owner rules against that decision. A tower MUST NOT broadcast one whose blob kind and record name no registered family. Each family has a **label in code** (a constant named below), carried in the signer's request and checked against the register compiled into the signer; an unknown or unregistered label is refused before anything is signed (`RULE-SG:AX_REGISTERED`, its rule number given with the code after a `git grep` of `main` and every open branch). Test AX-T1: a test family label is refused by the signer and the tower's checks, nothing signed or sent.
- **AX-R2. Confirmed once at join.** One screen at join names every registered family the person's settings use, each with its bound (its act numbers in `SLICE-1.5-2-UX.md` 1.2 are owed with the join-screen piece, as `PRESIGN-MAP.md` PSM-1 asks); a member who declines a family gets no rungs of it and is shown its exposure. A later change that would raise a family's bound above what was confirmed (a larger backing share, the "to the floor" opt-in, a coin reserve) needs the person's new confirmation for that family; a lower bound needs none (D-gatespec-16).
- **AX-R3. Only to win the member's own claim or payout.** Every output of every transaction of a registered family pays the member's own key or `payout_script` (or a fee anchor), and the signer's family rule refuses anything else.
- **AX-R4. Within the member's caps.** Each family's bound below is a cap the signer enforces at signing: no rung pays more fee than the bound. Whether "the member's caps" also means a member-set fee cap that truncates a ladder is [UNCLEAR] (D-presign-24); until it is ruled, the bounds below are the caps.
- **AX-R5. Every spend logged and shown.** The wallet reads each confirmed spend of a registered family from the chain (never from a tower's report), journals it (`chan_spend`, `journal.md` 9.2, or the claim's `release_ladder` entry) and shows it in the activity: the payment or payout, the rung, the fee, the family.

| Id | Family | Label in code | Bound | Chooser | Status |
|---|---|---|---|---|---|
| AX-1 | The member's penalty ladders (`channel.md` 10.3a) | `GZ_AX_PENALTY` | the profile's four rates; a rung leaves ≥ 330 and pays at most half the swept value (CH-5) | by lock, every matured rung (`watchtower.md` 4.3) | **Registered** (the owner's exception of 2026-12-17) |
| AX-2 | The claim ladder (`channel.md` 5.5 on #354; `PRESIGN-MAP.md` row 14) | `GZ_AX_CLAIM` | p − 330 per claim | the pre-signing map's claim procedure, by reference (`channel.md` RG-16, `watchtower.md` 4.4): never above the height's rung | **Registered** (ruling 9) |
| AX-3 | Backed rungs (#347 4.3; row 15) | `GZ_AX_BACKED` | X − 330 more, X = min(p, 50,000, ½ of the balance) by default; up to 4 × p by the opt-in, same caps | as AX-2, only on a confirmed height after the coinless top went 2 confirmed blocks unmined; never first; never from a lone tower | **Registered** (ruling 9; backing on by default, `channel.md` RG-19) |
| AX-4 | Coin rungs (#347 D-wayout-2; row 16) | `GZ_AX_COIN` | the coin part, at most min(coin, 4 × p) | as AX-3 | **Registered**, opt-in naming the coin |
| AX-5 | Payout posting by a key-less tower (`watchtower.md` 2.6; ruling 36) | `GZ_AX_PAYOUT` | one rate R and the anchor-only child (no added fee) | at E + 1 | **Registered** (ruling 36 DECIDED: on by default) |
| AX-6 | Cover rungs (`COVER-1.0.md` 0W.6; row 18) | `GZ_AX_COVER` | p − 330 + F, F ≤ 20,000 host-funded | as AX-2 | **Registered tentatively** (AX-R1) on the owner's tentative decision of 2026-12-21/22: in-flight host cover, F = 20,000, allowance first (`docs/MILESTONE-PLAN.md` 22 ruling 50, ASSUMED, to confirm at M8); host-signed (`messages.md` 14.12); D-cover10-6 [CRITICAL] stands |
| AX-7 | LH-1's late ladder (#374 LHR-4; row 20) | `GZ_AX_LATE` | #374's schedule, last rung V − 330 | by height (TR-1); the last rung only on a confirmed height | **Not registered**: rulings 17 and 18 (LH-1 rulings 3 and 4; assumed for the spec only). Refused until registered |

**Not registered, and so refused:** the hooked twin (#347; row 17), the host's sweep ladder (#374 ruling 5 (c); row 30), and any family not listed. A family enters the register only by an owner ruling (decided, or tentative and so marked) and a change of this table; its label then enters the signer's compiled register in the same pull request as its test.

**Rationale.** The owner approved automatic spends as an exception, not as a default: a register makes every exception visible, bounded and tested, and the signer's refusal of an unregistered label means a new automatic spend cannot appear by accident in a build. The cost is a table to keep and one check per signature.

## 4. Tree changes and the channel

A channel is funded by an output of a leaf transaction. When the tree under a channel changes, that output changes. In the first milestone trees are advanceless (owner decision 9, 2026-11-12: fixed levels only), so it happens only through rotation, which creates a new factory and a new funding output. From the receiving-room phase of 1.0, **a state update in a timed layer** also changes it: it rebuilds every transaction below it, so every channel below gains a new anchor. Leaf changes belong to the receiving-room phase of 1.0 (section 4.2).

[MILESTONE-ONLY] MT-15, Advanceless tree. Here: "in 1.0.0 trees are advanceless": a channel's funding output moves only by rotation. Real 1.0: shared leaves (K > 1) whose sales chain new pseudo-Spilman states, and at most one timed layer if signet shows stock running out. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

### 4.1 Rules for the channel engine

These are requirements on the channel engine (`channel.md`; the opening inside the creation round: section 4.3).

1. **Commitments are kept in step on every live anchor.** Every channel update is signed for every live anchor with the same number and the same revocation secret. One revocation covers all anchors.
2. **An anchor that can no longer reach the chain is retired.** Its commitments are dropped from the update.
3. **An anchor under an old state of a timed layer cannot be retired.** That state can reach the chain if it wins the race (section 8). Its commitments are kept current for the factory's whole life. Section 8 explains why this rule carries the safety of a member below a timed layer.
4. **Pause.** No payment update on a channel while a round that touches its anchor is between "partial signatures sent" and "resolved".
5. **Unfinished rounds.** A member that has sent partial signatures and lacks the result stays paused on every affected channel. It asks for the result on every reconnect (`round_status_request`). If the round is not resolved within the unfinished deadline set in its conditions, it exits; a creation round, which has nothing to exit, becomes Abandoned instead (section 2). It never behaves as if only the old state exists. (Draft 2 also said "keeps both anchors current"; while paused nothing changes, so there was nothing to keep current. Review 2, N14.)

### 4.2 Not specified yet: the leaf change (to be specified with the sales of the receiving-room phase of 1.0)

[MILESTONE-ONLY] MT-16, No liquidity sales; receiving room fixed for the factory's life. Here: "not specified yet": no sale or leaf change exists. Real 1.0: liquidity sales in K > 1 leaves: chained pseudo-Spilman steps, no host-alone path on any stock output (C-1), one successor txid per stock output (C-15). Designed: `docs/full-scope/02-liquidity-sales.md` 4.

Draft 2's rule 6 (the order of a leaf change), its owed row for "a liquidity change on the member's leaf", and its tier "Leaf change" in the signing round described an operation that the first milestone does not have and the receiving-room phase will not use. They are withdrawn. Nobody should build from them.

What is known, for whoever specifies it:

- The imported K = 1 leaf advance spends output 0 of the previous chain transaction, has one output, adds no liquidity, and makes the channel smaller by the fee [C: `src/factory.c:2769-2782`]. Draft 2's open point 3 is settled for K = 1: no value moves from the spare liquidity.
- Owner decision 5: in the receiving-room phase of 1.0, "every sale spends only the spare liquidity and creates a new channel for the buyer; existing channels stay where they are". So in that phase a sale is a transaction spending the shared spare-liquidity output into a new channel plus the remaining stock, and a member can hold several channels in one factory.
- Requirements the specification must meet: the second-spend guard on the shared stock; the stale-chain penalty must not fire on honest exits (`KNOWLEDGE-BASE.md` section 3); the owed and exit-value rules for a member with several channels; the coverage figure and the on-chain coin a member above coverage needs (decision 5); and, if any channel ever moves, rules 1 to 5 above.

### 4.3 Channel commitments inside rounds

**Specified** (SL2-B9 spec pass, 2026-12-12). This section was titled "Not specified yet". The opening inside the creation round is now specified in `channel.md` 8, `messages.md` 14.2 and `docs/notes/d2-open.md`:
- the round step by step for host and member, with who may fund when (3.2);
- the channel index reserved before any key of it is derived (4.1);
- the opening messages (5);
- the failure rule for a host with several channels and the kill points of both roles (6);
- the signer's tree hold (7).

The requirements below stand, and those texts meet them. Each bullet was checked against them in fix round 1 (2026-12-13, revbsb N-3) and agrees; none is superseded. One addition: "holds" a commitment 0 means it is journaled fully signed (CN-8), so a restart after it needs no nonce, and an opening interrupted before it is aborted, never resumed (`docs/notes/d2-open.md` 6, OF-5).

Draft 2 put channel states inside round tiers. That conflicts with the standard taproot channel format, where a party never holds a final signature on its own commitment: it holds the peer's partial signature and signing nonce, and completes its own partial signature at broadcast with a verification nonce that must be reproducible weeks later (`docs/research/channel-groundwork.md`, Part 1.1, "Nonces"). The round engine's nonce rules forbid exactly that (`signing-round.md` section 8).

The requirement, for the channel engine's specification:

- Channel commitments are signed by the channel engine under the channel format's own nonce rules, not the round's.
- The host releases the results of a tier that creates a new channel output only after the channel engine reports "commitment stored for the new outpoint" for every such output; a member acknowledges a creation only after its own channel engine reports it for its channel (`exit.md` 3.3). Both bind from the slice whose creation tier opens channels (Slice 2); Slice 1 and 1.5 trees have a channel output but no channel engine, and no exchange.
- For C6, "holds" a commitment means: holds the peer's verified partial signature and nonce, and can complete its own.
- The first channel exchange takes place inside the creation round, by the channel engine's own messages: the host starts it once it has verified every member's partial signatures (`signing-round.md` section 6, step 6), and releases the creation tier's results only after it (the second bullet). A member takes part in it only for the channel output of a proposal it accepted, which fixes every channel outpoint. The opening messages after `round_complete` are not used for it. C9 does not apply to this exchange: the channel it opens has no earlier state. This binds every creation tier that opens a channel, whatever its tree's profile; a channel in an INTERIM factory still holds no balance (the zero-balance gate, section 12).
- The commitment does not carry BOLT 3's obscured commitment number (upstream's format, `exit.md` CH-23).

## 5. What the member is owed

Always from the member's own records, never from the request. Stated after the channel reserve and the fees the member has agreed to.

| Operation | Owed after the request |
|---|---|
| Creating a factory | Zero. Nothing is owed until funding is buried |
| A payment received | The previous balance plus the amount, once the member can claim it |
| A payment sent | The previous balance less the amount and fee; if it fails, the amount is owed back |
| A payment in flight, incoming | Counted only if the member knows the secret and the deadline leaves room (section 7) |
| A payment in flight, outgoing | Owed back if it fails or times out; counted as owed back in the exit value |
| A sale of receiving room (the receiving-room phase of 1.0) | Not specified yet (section 4.2) |
| A change to a layer above the leaf | Unchanged |
| Rotation by paying across | The same total across both factories, less agreed fees; a payment in flight between them counts as in flight, not as arrived |
| Rotation by closing into the new factory | The same balance, carried as the opening balance in the new tree. Needs every signer of the old root. If some members do not rotate, it falls back to paying across |
| A cooperative close | Exactly b, the main output of the current commitment pair (`channel.md` 4.5: 0, or the balance raised to 330), paid to the factory's `payout_script` (`close.md` 3, CCL-7; 2026-12-09) |
| Another member's leaf | Unchanged, and the member is not a signer |
| After a restore | Unknown to the member until the host proves the latest state; see C12 and section 9 |

## 6. Exit value

1. Find the member's exit path in the held set. For a leaf with a chain it is the whole chain of leaf transactions, not only the newest, and each link carries a fee.
2. Add up the final outputs only the member controls.
3. Subtract fees. Value that can be reached only with on-chain coins the member does not have counts as zero.
4. Payments in flight: each needs a further transaction with its own fee, and one too small to claim on chain counts as zero. Count an incoming one only if claimable in time.
5. For each transaction in the exposed set, take the adversary's best choice, then the member's best response within its maximum safe absence and fee means. Use the lowest result.
6. A penalty the member could collect from the host's liquidity is a deterrent. It is not counted in exit value.
7. **Pre-signed payouts** are members of both sets. The distribution transaction exists in the import today (C5); later end-date payouts will add more. From its lock time any party holding one can publish it, and it pays the member a fixed share. If that share is below the member's balance, the member must have exited first; C5 enforces this. In 1.0.0 a member's balance never exceeds its channel capacity (decision 5), so C8's bound, share at least capacity, makes the distribution transaction harmless for the member.

## 7. Exit time and maximum safe absence

**Exit time.** Sum, from the transactions themselves, every relative timelock on the path plus a confirmation allowance per transaction set by the member's conditions. **In 1.0.0** the path has no relative timelock [C at `50f7fa13`: `src/factory.c:217-230`, `tx_builder.c:80-110`], so the exit time is n·A for the n = d + 3 transactions still missing (d fixed kickoffs, the leaf's kickoff, the leaf transaction, the commitment), plus B − 1 blocks of burial, and it is judged against the leaf's timeout H_leaf = E − 10·d, with the margin M = M_safe + M_lag + M_spike of `spec/exit.md` 4.3 (14 blocks on signet). The resulting date is `spec/exit.md` 4.4's `leave_by`, the date `docs/MULTI-FACTORY.md` 4.1 calls `start_leaving_by`. Where a timed layer has more than one live state, use the **slowest** live state (the oldest), since the adversary chooses which state is published (section 8). The imported delay functions are not used: `factory_early_warning_time` sums step × (states − 1) per layer, then subtracts one layer whenever any leaf is pseudo-Spilman, although such leaves have no layer of their own, and it has no confirmation allowance [C: `src/factory.c:4900-4927`]. An output on the path is safe once the member's transaction spending it is buried. The exit is complete, for C5, when the member's channel transaction is buried and every payment in flight has met its own deadline. The member's own delayed output is outside C5: nobody else has a claim on it.

**Accepting a payment.** Only if its deadline is later than now plus exit time plus the time to claim it on chain, plus margin. The schedule must also state the largest exit time at which ordinary senders can still pay the member, since senders limit total timelock.

**Maximum safe absence.** The smallest of all W and R values named under C4 on the member's path, less a margin, and never later than the moment the member must start leaving to meet C5. The schedule engine shows it to the user.

- With fixed levels and one-member pseudo-Spilman leaves it is the channel's revocation window, which the terms set (the design's figure is about two weeks; not measured).
- With a timed layer above the member (none in the first milestone, owner decision 9; from the receiving-room phase of 1.0), it is the same as long as no balance exceeds its capacity, provided section 4.1 rule 3 holds, because every old state is then C4(a) (section 8) [R].
- A member whose balance exceeds its capacity under some live old state (possible only with sales, in the receiving-room phase of 1.0) has R = one step of that layer, about a day at a 144-block step.

## 8. Timed layers

**Owner decision 9 (2026-11-12): the first milestone's trees have no timed layers.** This section applies from the receiving-room phase of 1.0; its "In 1.0.0" paragraph is kept as the reasoning behind that decision.

[MILESTONE-ONLY] MT-17, Advanceless tree. Here: no timed layers; this section's "In 1.0.0" reasoning. Real 1.0: shared leaves (K > 1) whose sales chain new pseudo-Spilman states, and at most one timed layer if signet shows stock running out. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

**This section is reasoning from the imported code. It has not been checked against the design posts (ZmnSCPxj, Delving topics 1143 and 1242) or by a simulator test.** It replaces draft 2's statement that losing the race is "loss, not delay" for every member, which review 2 (N3) showed to be overstated once rule 3 is applied.

**What the code does.**
- A timed layer orders its states by relative timelock: the delay of state i is step × (states − 1 − i), so the newest state has no delay and can confirm one step before the next older one [C: `src/dw_state.c:9-12`]. Nothing else stops an older state. 144 blocks per step is a setting used so far, not a constant in the code.
- A layer advance moves the state counter, rewrites the spare-liquidity output scripts, and rebuilds every transaction from the same outputs; no output amount changes [C: `src/factory.c:2437-2448` calling `update_l_stock_outputs` at `:431-490`, which rewrites only the spare-liquidity script at `:486`, and `build_all_unsigned_txs` at `:586-620`, which recomputes only the sequence number at `:604`]. So, without sales, a channel's capacity is the same under every state of a layer.

**What an older state that wins costs the member,** when rule 3 holds and the channel on the old anchor carries the current balance:

- max(0, balance − the channel's capacity in that state), plus
- the longer delay of the older state, at most step × (states − 1) for that layer, plus
- the fees of the path it ends up on.

**How C4 classifies an old layer state.** As (a), harmless, when its capacity covers the balance. Otherwise as (c), outraced, with R = one step of that layer.

**In 1.0.0** (no sales), the capacity under an old state equals the capacity under the new one, and a balance never exceeds capacity. So every old layer state is (a). Consequences:

[MILESTONE-ONLY] MT-18, No on-chain reserve; old-state window equal to the revocation window. Here: "every old layer state is (a)" and the needless race fee. Real 1.0: a member above its coverage keeps a small on-chain coin (decision 5); under a timed layer such a member may have about a day (03). Designed: `docs/full-scope/02-liquidity-sales.md` 6.3; `docs/full-scope/03-timed-levels.md` 7.

- The race does not set the maximum safe absence (section 7).
- Draft 2's requirement that the member fund the race fee from its own coins is not needed. That removes the collision with owner decision 6 (no on-chain reserve in 1.0.0).
- The exit time must use the slowest live state (section 7).
- **Rule 3 becomes safety-critical.** If the channel engine fails to keep a commitment current on an old anchor and that state wins, the loss is the balance change since the commitment was last updated there. The watch engine must watch every old anchor.
- The cost of rule 3 is one more commitment signature per live anchor on every channel update. The live anchors on a path are one per layer epoch signed so far, bounded by the product of the states per layer on the path [C: `src/dw_state.c:41-43`].
- No 1.0.0 operation that updates a timed layer is yet specified. In the design, layer updates move the host's spare liquidity between members (`KNOWLEDGE-BASE.md` section 3), which is sales work. If 1.0.0 has no such operation, no old layer state ever exists in 1.0.0 and the race does not arise; a timed layer then only lengthens the exit [R].

**In the receiving-room phase of 1.0** (sales), a member's balance can exceed its capacity under an older state. For that member the old state is (c), and draft 2's analysis applies: being away, being shown a false chain, or being unable to pay the fee for one step can each cost it the difference. The member then needs the race fee from its own coins (C3), the watch engine and the chain view are safety-critical within hours, and its maximum safe absence is under a day. This matches decision 5's "a member holding more than its coverage keeps a small on-chain coin".

**What stays true in every case.** The host's spare liquidity in an old state is a deterrent only: the member can take it if the host publishes that state, and it is not counted in exit value. An older state that wins delays the exit.

## 9. Restore

The host keeps a copy of each member's backup and chooses which version to return; the user may also keep an export of their own (`DESIGN.md` sections 8 and 9). A backup may be older than rounds the member took part in. Draft 2's C12 protected only factories that existed at the backup's date. These rules replace it.

**R1. Every load from a backup is a restore.** The node knows it is restoring; nothing it reads tells it how old the backup is.

**R2. A new restore epoch at every restore.** The original installation uses epoch 0, written in a `key_epoch` record at the journal's first start. At the first start after a restore, before any key is derived and before any message is sent, the node draws 8 bytes from the randomness port with the **ordinary, untagged** request and takes as the epoch 31 bits of a bijective mix of those bytes with its incarnation (the SplitMix64 finaliser of the bytes XOR the incarnation times an odd constant; the placeholder in `core/gazpacho/node.c` shows it), retrying while it is 0, and saves it at once in a `key_epoch` record, so later backups carry it (`journal.md` section 8). The epoch is not a secret: it is stored and backed up, so it must not be drawn with the secret tag, whose bytes are never journaled (`signing-round.md` section 8; review 3, F3). Every per-lobby key, factory key and contribution key alike, is derived under (epoch, index); 31 bits fit a hardened BIP 32 index. The incarnation never repeats on one device, and a restore of the journal alone cannot rewind it (`runner.h`; the start counter, `docs/notes/contract-v2.md` section 8), so a port that repeats its draws after such a restore does not repeat the epoch (PR 9 review round 4, N3). A snapshot of the whole data folder or of the machine rolls the incarnation back too and is not defended (`storage-encryption.md` 6.4); there only the 31-bit random draw protects the epoch. Two restores drawing the same epoch is the only way a key could repeat; for n restores the chance is about n² in 2^32, under one in forty million for ten restores [R].

**R3. Old keys are recovery-only.** Every key derived under an earlier epoch is recovery-only. The key index is never restored backwards into use: a restored node never derives a key it may have used before. A member restored while in an open lobby loses its seat there and must join again with a new key. There is no separate "fresh start" confirmation: the new epoch is enough, and the app simply tells the user that it was restored and which seats were lost.

**R4. Nothing is signed with a recovery-only key** except the recovery procedure (C12; its 1.0.0 part is `exit.md` 5.7). R4 is a consequence of C7's fresh-key rule and needs no step of its own: a replayed proposal names the member's old key, the member's current key for that lobby is absent from it (or the member has no current key for that lobby at all), and the member refuses with `round_abort` reason 12 (`messages.md` section 7.9). It signs no nonce for it. This closes the restart frame of review 2, N1, step 4a.

**R5. A creation round needs a fresh funding output** (C7, "Fresh funding output"). This closes the second tree on an old outpoint, review 2, N1, step 4b: every tree signed before the restore commits to an old key, so it cannot spend an output whose script commits to the new one [R].

**R6. A restore guard record detects stale backups.** A small record holding a write counter, the epochs used, the highest key index allocated under each, the count of rounds ever started, `payout_high`, the highest payout index ever handed out (`exit.md` 3.4), and, **per open channel, its (restore epoch, channel index) and `revoked_high`, the highest host commitment number it has revoked** (2026-12-07, review of #145 H1; format in `journal.md` section 8.3), **and `own_high`, the number of its latest completed own commitment** (2026-12-22, TENTATIVE; format 4; the hold's restore proof, `exit.md` 6.9 WO-7). The core puts a `guard` record in the same save batch as **every revocation entry** of a channel's penalty record (`exit.md` CH-19), so the guard file is replaced before the revocation counts; a channel leaves the table only when its output is spent by a close or payout buried B deep. The core puts a `guard` record, with the complete new contents, **in the same save batch** as each `key_index` record (before a key is used) and each `round_started` record (before a round's first contribution). The storage program stores the batch in the journal **and** replaces the guard file, which lives on the device outside the journal in a place a restore never overwrites, and confirms the batch only when both are synced (`journal.md` section 8.3). So the existing runner rule (nothing outward before the save is confirmed) orders the guard before the key's first use and before the first nonce; no new action or port is needed. The guard is also in every export the user holds; it is never only in the host's copy. On a restore, if a guard is found whose counter is ahead of the backup's newest `guard` record, the backup is known to be stale and the app tells the user. If no guard is found, the backup is treated as possibly stale. **The guard only detects; R2 to R5 are what protect.**

**R8. Penalty data the host does not choose** (Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.). The backup the host keeps (`DESIGN.md` 9) is a version the host chooses when it returns it. A host that returns one older than the newest revocation, and then publishes a commitment revoked after it, takes what the member held in that state above what it holds now (`exit.md` 6.7, T3). So:
- the wallet MUST NOT present the host's copy as the member's only backup of the penalty data (`exit.md` CH-19), and MUST offer a copy the host does not control: a tower, or an automatic encrypted write to a folder the person chooses;
- **option C (softened, the chain re-check's Q4; P7, tentative owner decision 2026-12-07):** the wallet keeps each channel's balance plus pending incoming payments at or below `UNPROTECTED_MAX` until such a copy has acknowledged a write; above that cap, each update counts only after the copy or a tower acknowledges it; it assumes stale on restore. The default copy is a tower (`watchtower.md`). Options A (require before any balance) and B (warn only) were not chosen (`exit.md` CH-20, 10.1.2). **Pending under the release gates** (`channel.md` RG-0, RG-5; `exit.md` 6.10): with a copy configured the wallet commits incoming payments and waits to release them until the copy acknowledges; with none configured it refuses those that would take balance plus pending incoming above the cap, as now;
- a restore merges the penalty records of every copy it finds and counts a channel's record complete only against the device's own guard's `revoked_high` for it; with no such count it fails closed (`exit.md` 6.7 item 3);
- after any restore the wallet assumes every channel stale: it publishes nothing of its own, stops payments, sends only `close_request` (which alone does not say that it is behind; `exit.md` CH-21), and treats each channel's funds as `at_risk` until its close is buried or a complete penalty record is found (`exit.md` 6.7). "Complete" needs a revocation count per channel in the restore guard (R6; `exit.md` open point 38).

**R7. Recovering keys.** The keys of factories joined after the backup can be found again only if the guard, or a later export, holds their epoch. Without one, those keys cannot be re-derived from the seed, and funds in those factories depend on the recovery procedure the host must support. That is listed in section 11.

## 10. The host's side

The host's software runs the same module with the roles exchanged, plus:

**H1. Funding last.** The host signs funding only after every tree transaction is fully signed and verified, and it holds a valid `round_ack` from every chosen member (`signing-round.md` section 4). It does not fund, or broadcast again, an attempt once a chosen seat has left or been removed after its ack, or once it has sent `cancel` for the lobby: that member's factory would be funded, not live (section 2; `exit.md` C-5). It signs exactly the funding transaction it sent in the proposal. That transaction spends only segwit inputs, so its txid cannot change between the round and the broadcast.

**H2. Every partial signature is verified** as it arrives, against its sender's key and nonce.

**H3. No credit before it is covered.** The host does not act on an operation for a member until the transactions protecting the host in the new state are fully signed. It gives no channel credit before funding is buried.

**H4. The host always holds its own signed channel state** for every channel on every live anchor, kept current through every update.

**H5. Secrets after, not before.** The host does not reveal an old state's liquidity secret, or revoke its own old channel state, until it holds the new state fully signed.

**H6. A deadline for forcing out.** For every member, the host knows the date by which it must start publishing that member's path so that it resolves by real balances before any pre-signed payout becomes valid: under design 2, from `host_spare_by` and at the latest `host_force_by` (`exit.md` 4.4, section 9). It stops extending credit to a non-cooperating member before that date. H6 applies to every design-2 factory, from Slice 2 (S1, 2026-12-08; it said "from Slice 3", which contradicted `exit.md` 1.2). In an INTERIM factory, which holds no balance (section 12), H17 below takes its place. Under design 2 the host also places E at least `host_spare_by` after the wind-down (`terms.md` 4.5), with E_wd taken from tip + F at proposal and re-checked at funding. Members do not enforce this (owner notice, 2026-12-03: 2b's enforcement moved to the host).

**H7. A fee reserve.** The host holds on-chain coins sufficient to add fees to every path it may have to publish.

**H8. Rounds one at a time per subtree.**

**H9. A member who never completes the first channel exchange** makes the opening abort: the host releases no result of the creation tier (4.3); a new attempt without that member follows H11. "Never completes" means its opening is refused (reason 131 either way, `messages.md` 7.9) or one of its opening messages does not arrive within `step_timeout_ms` of the previous one. The host blames the members whose bit is set in the `commit0` hook's `missing` bitmap. That blame rests on the host's word only (`signing-round.md` 9) (SL2-B9 spec pass, 2026-12-12; `docs/notes/d2-open.md` 6, OF-1).

**H10. A cap on HTLCs.** The host refuses an HTLC that would take its commitment beyond the relay size limit for its transaction version. Otherwise a member can fill the commitment with small HTLCs, go silent, and leave the host with a commitment it cannot relay (review 2, N19, from the SuperScalar payout review).

**H11. A new funding outpoint after any release.** An attempt that follows one in which any partial signature was released uses a new funding transaction. **Input 0 of the new funding transaction MUST be the same outpoint as input 0 of every earlier attempt of the lobby in which any partial signature was released and that is not Dead** (the host counts every attempt for which it sent `round_all_nonces`), so that at most one of them can ever be funded and, once one spend of that outpoint is buried, every member's records for the others end under C4(d). A member checks this itself and refuses otherwise (reason 6), counting Abandoned attempts and Live ones too, at the proposal and again before its partial signatures, for as long as its seat in the lobby is open (C7): every attempt of a lobby uses the same factory key (`signing-round.md` 2). An attempt archived under the watch budget (C7) is a closed seat's and is not consulted for input 0, but another output of its funding transaction is not used: while the archived attempt is not Dead, a new attempt on another output of that funding transaction is refused (reason 6), since the funding engine follows a factory's later records by txid. The archived attempt's own outpoint is not H11's but C7's (one tree per funding output): another tree on it is refused (reason 11). **Assumption: no reorganisation deeper than B.** H11, C7's rule against an attempt after an abandonment and the watch budget pass over a Dead attempt once the spend that killed it is buried B deep (C4(d)). A reorganisation deeper than B that took that spend away would make the Dead attempt fundable again beside a later one; like C4(d) itself, this rule assumes none (re-review B of #137, round 4, L5).

**H12. Results are kept and answered.** The host keeps, for each member and round, the bytes of every `round_tier_result` and `round_complete` it sent, while a member can still need them: until the creation is live (its funding buried), dead under C4(d), or, after a failed or cancelled lobby, past the latest member deadline (the unfinished deadline, and the funding deadline plus the burial depth) and a grace (`docs/notes/composite-node.md` 2.4, F1). It answers `round_status_request` with them. After that a status request for the round is ignored, as for an unknown round (`messages.md` 7.10). (Rewritten in step P4.5: "until the funding output is spent" kept results for a factory's whole life, which no member needs once its creation is resolved.)

**H13. A restored host never resumes a round.** A host loaded from a backup starts new attempts only, with new random values; it never contributes again to a round identifier found in its records.

**H14 to H18** are specified in `spec/exit.md` section 9 (proposed, owner to confirm), and listed here so that this section names every host rule:

- **H14.** The host watches every member's channel output and answers a member's revoked commitment with the penalty by `penalty_send_by`, at its own constants.
- **H15.** The host's sweeps of outputs it may take alone follow a schedule; it never sweeps an unpublished tree output with an owed member below it.
  **The INTERIM gate** (Slice 1.5, P5; `exit.md` 6.8 and 9). The host's software:
  - MUST derive the tree's profile from the held tree's bytes, by the rule of section 12 (every tree input below the root carries the host-only timeout leaf whose Merkle root matches, and no output is a payout), never from a slice flag, a member's `tree_profile` record or a balance report; and MUST refuse to plan (`payout_tree`), start or sweep, the spare-liquidity output included, unless that profile is INTERIM. The signer derives the same profile from its own copy of the tree and refuses otherwise (`docs/notes/signer.md`, `host_sweep`);
  - MUST plan the recovery on the held tree and final signatures before it signs the funding, and MUST NOT sign or broadcast a funding it cannot plan;
  - MUST read "owed" from a snapshot that **fails closed**: a member whose owed state is unknown (a channel record whose balance is unknown) counts as owed. The snapshot is fixed when the recovery starts, so a member who became owed after the start would be invisible; that is safe only because the zero-balance gate (section 12) stops every member of an INTERIM factory from accepting a balance. Any change that lets an INTERIM factory accept a channel MUST reopen this rule first.

  Rationale: the host's software is the only thing that stops its own timeout sweep, the spare's in particular, from running on a design-2 tree whose outputs pay members from E; the check is made on bytes so that a field reused at #508 cannot turn it on. A member cannot check H15 and its safety does not depend on it (`exit.md` 9).
- **H16.** The host never replaces the funding transaction by fee. A stuck funding is helped only by a child (CPFP) on its **speed-up handle**: a host-keyed P2TR output of the funding, spendable only by the host's wallet, so that nobody else can pin it (owner decision 17c, Slice 1.5 piece P9; **built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers**). Not a keyless P2A: a keyless P2A on a version-2 funding would let anyone pin it with a large, low-fee child, griefing the host's bump and its deadline spend-back (review B of #108, M-1). The alternative, a TRUC (version 3) funding with a P2A, is to be considered before mainnet.
  - On a version-2 funding the handle is the **change**: a separate host-keyed output could be no smaller than the change's dust floor (330 sat), so it fits exactly when change does (`docs/notes/stuck-funding.md`). The funding is the factory's output 0 alone, or with the change as output 1, a P2TR output; the funding engine refuses any other shape [C: `core/funding/funding.c`, `plan_ok`].
  - The change is a handle only when a child spending it whole (one input, one P2TR output, 111 vB) can lift the funding and itself to the funding's fee ceiling (ten times its rate) and keep 330 sat: change of at least 330 + max(0, ⌈ceiling × (funding vsize + 111) / 1000⌉ − funding fee) (`local-api.md` 15.7; [C: `wallet/tx/src/funding.c`, `gzt_funding_handle_min`]; review B of #156, M-1). Smaller change is the host's change, not a handle.
  - Coin selection prefers to leave change, taking another coin for it when one can; when a handle is wanted, change of at least that amount first.
  - The host's setting "Speed-up output on fundings" (`auto`, the default: a handle wanted at rates up to 1 sat/vB; `always`; `never`; an unknown value as `always`) says when a handle is wanted. It never refuses a plan: a funding without a handle is warned about, never blocked (owner decision 17c; review B of #156, M-2).
  - The warning: the funding has no handle, and one was wanted or its rate is within twice the higher of the relay floor and the chain servers' current minimum fee (`local-api.md` 15.7).

  Members do not check the change, the handle or their absence (C1): their verdict is the same for every funding shape.

  **The one exception to "never replaces" is abandoning** (`docs/notes/composite-node.md` 14.3; `exit.md` C-5): at the host's funding deadline, a funding not yet buried is replaced on purpose by the **spend-back**, which spends funding input 0 back to the host's own wallet, with other host coins added for its fee when needed (C4(d)), pays nothing to the factory, and pays the smallest fee that replaces the funding and any child of it (the evicted package's fee plus the incremental relay fee on its own size). Once it is buried every member's records for the factory end under C4(d).
- **H17.** **INTERIM factories only.** No INTERIM factory holds a balance (section 12), in any slice (S1, 2026-12-08). Replaced by H6 under design 2. The host's software never takes a member's balance through a timeout: it forces a silent owed member out with its own latest commitment by `host_force_by` (`exit.md` 4.5). A policy of honest host software, not a protection. Under the zero-balance gate (section 12) no member of an INTERIM factory is owed anything, so H17 has nothing to act on there.
- **H18.** The host's expiry delta toward a factory member, and its go-on-chain height for each payment it offers that member, cover that member's whole path, its own commitment and its HTLC-timeout transaction: (n + 1)·A + (B − 1) + M_host with n = d + 3.

**H21. A failed lobby is spent back.** When a lobby ends (cancelled, or out of its signing budget) with no attempt Live and no funding broadcast, and the host sent `round_all_nonces` for any attempt of it, the host SHOULD spend funding input 0, which H11 makes common to every such attempt, back to its own wallet as the spend-back of H16 does: at once, and no later than the latest unfinished deadline of those attempts. Once it is buried, every member's records of every attempt of that lobby end under C4(d) and the lobby leaves the member's watch budget (C7). Without it the members' wallets stop following the lobby only when their budget is full, leave it and tell their people; nothing is lost either way, so this rule is hygiene. Once input 0 is spent and buried, by this rule or otherwise, every earlier attempt of the lobby is Dead, and the host's next attempt uses a new input 0. A funding already broadcast keeps the deadline spend-back of H16. The trigger is the host's own act (`round_all_nonces`), so it is one the host knows; a partial signature may have been sent without reaching it.

**H22. A restored host** (S4, 2026-12-08; proposed, a host rule; `docs/design-2026-12/DESIGN-2-BUILD.md` D2B-16, path audit gap 6). A host that restores from a backup, or lost its journal, MUST NOT publish any commitment it cannot show to be its latest co-signed one, from its journal or from a copy it keeps in its own tower (`watchtower.md` 7.3); a revoked one is penalised by the member (`exit.md` O-1). It recovers by a close the member signs, by forcing the member out with a commitment shown to be latest (H6), or it loses that member's capacity at E (H20). **A member's safety does not depend on H22.**

**H40. The cooperative close** (2026-12-09; proposed, a host rule; `close.md` 9). The host proposes a close only after every member answered `close_answer` ready to one close check; takes each member's amount from its record of that member's current commitment pair, saved in `close_plan` before the proposal, the same in every attempt of the check; stops forwarding on every paused channel; pays the fee from its own share at a rate at least R; broadcasts as soon as it holds the final signature; retries after partial signatures only with identical member outputs, and never resumes payments on a channel whose member has a partial signature out on an unresolved close. **A member's safety does not depend on H40** (C40 is the member's protection).

## 11. What this rule does not protect against

- **Being ignored.** A host can refuse service. The remedy is to leave.
- **A withheld or lost round result.** The member stays paused on the affected channels and must exit after its unfinished deadline, at its own cost in fees and time (section 4.1 rule 5).
- **A withheld cooperative close.** It stays in the exposed set, so by C13 the member refuses further payments on that channel. This is a cheap lever for a host. Under design 2 it costs the member no money: the close, if it ever confirms, pays exactly b, the payouts from E at least the capacity, and the paused channel cannot grow b; the member is offered leaving now or waiting (`close.md` 7.1). A close the member holds fully signed is not withheld: the member broadcasts it itself (`close.md` 8).
- **Losing a race in a timed layer,** for a member whose balance exceeds its capacity in an older state (the receiving-room phase of 1.0), through absence, fees or a hidden transaction. And, for every member below a timed layer, a channel engine that fails to keep an old anchor current (section 8).
- **A false view of the chain** for longer than the maximum safe absence. The exit's tip estimate never freezes (`spec/exit.md` 4.5: it advances with the clock), so a hidden chain makes the exit start early, not late; but a member whose every server is hostile (an eclipse) cannot broadcast through them either. A broadcast-only route independent of the view's servers is recommended, not guaranteed.
- **Fees far above what the member can fund**, including fees above what the tree's anchors pay when the member holds no on-chain coin (`spec/exit.md` 6.5).
- **Pinning of a keyless anchor.** Anyone, the host in particular, can spend a tree transaction's pay-to-anchor output first with a large low-rate child, for about 234 sat a step: tree transactions are TRUC since the re-import of `50f7fa13`, which caps the child at 1,000 vbytes (a version-2 tree allowed a pin of about 10,000 sat). A member without on-chain coins then cannot replace it, and its step can be held back while blocks clear above about 0.2 sat/vB. A member without coins confirms in calm conditions unless someone pays to stop it (`spec/exit.md` 6.5).
- **A wallet switched off, with no locked watcher or tower holding its penalty file, for longer than the watch interval** (W − B − A − M blocks, `exit.md` 4.4), before or after the end height: a revoked host commitment published in that time and not penalised within W takes the host's share of that older state, up to the whole channel. Design 2's payouts do not cover this.
- **The free pin by a pre-signed next level**, only in an INTERIM factory, where no member can hold a balance (the zero-balance gate, section 12; nSequence = 1 on the tree transactions of every design-2 factory, C8, removes it wherever a balance can exist; `exit.md` 5.5): anyone holding the tree can occupy a step's only child slot at no cost; a member without a spare coin cannot evict it (`exit.md` 5.5). (CYC, 2026-12-10, PROPOSED.) nSequence = 1 removes the free pin, which costs nothing, needs no coin, and imposes a premium of up to R × 1,000 vB on members with coins. It removes no other pin. For a coinless member the keyless-anchor pin above is the same class, and it remains.
- **Replacement cycling** (CYC, 2026-12-10, PROPOSED; fix rounds 1 to 3, owner decision C542; `exit.md` 5.4, 5.5). Anyone can evict a step's fee child, then double-spend the evicting transaction's other input, before every block. It works wherever another party can spend an output of the unconfirmed step: the P2A anchor, the member's output on the host's commitment, an own-output bump, or the counterparty's own spend of a payment output. A coin does not help, and neither TRUC nor nSequence 1 bounds it. **No fee rule defends every stake**: the attacker's floor is the flat cost of stalling the path's slack at the estimate, about L × (e_floor + 29) sat. **Bound:** `exit.md` 5.4. Each block it pushes a fresh child txid to several operators. It climbs ×2 per block lost against the path's plan, carried across all its steps, from max(estimate, 0.11 sat/vB) (schedule C: owner decision C542, pinval round 4; no 1 sat/vB floor). There is one budget per path, split T / n per step, and a router reads payment secrets from conflicting mempool spends it sees; that covers only a cycle of the payment output itself. A router's tree steps and commitment toward the payee carry the payment's stake and date (`exit.md` 5.4), and the host's exposure there is `exit.md` open point 50 (e), a host-side `max_htlc`. **The cap, required:** by default a member with a reserved coin is protected up to S* of the tightest accepted cell (5 steps in 34 blocks), about 390,000 sat (`exit.md` open point 48 (a)); claims above it, and every coinless or locked member's claim, count toward `UNPROTECTED_MAX`, whose 10,000-sat ceiling is unchanged. A claim below A5_min, the size whose first-step share can evict a keyless-anchor occupant at `htlc_protect_rate` (203,080 sat at n = 5), counts toward `UNPROTECTED_MAX` too, so a coin-holder is protected from about 203,000 to about 390,000 sat at d = 1. Larger protected claims, up to S* for each claim's remaining slack, are an owner option (b) that waits for the project's own regtest test (CYC-5). **Not protected:**
  - claims above the cap: Lightning's inherited replacement-cycling risk. It is worst in an empty mempool at the 0.1 sat/vB floor and for a path started late (30 blocks, 5 steps: S* 30,755); the cap is S* of the tightest accepted cell (`docs/THREAT-MODEL.md` 2.9);
  - the host's own balance and spare under a forced exit, beyond what the split defends (`exit.md` open point 50; no member's money);
  - a miner colluding with the attacker (censorship, excluded above), and a mining attacker's hash-share discount on its cost;
  - griefing up to the path's budget, now cheap: under schedule C it costs the attacker only about 0.3 to 0.4 × that budget;
  - the keyless-anchor pin on a claim below A5_min (about 203,000 sat at d = 1, tested at acceptance at `htlc_protect_rate`; `exit.md` 5.4 rule 4): such a claim counts toward `UNPROTECTED_MAX`. *Pending under the release gates* (`channel.md` RG-0; #359 8.4; R61): "such a claim counts as unprotected (an incoming payment: E_rel, `channel.md` RG-6), never refused."

  The split's figures are a model's, confirmed on regtest at two stakes, until `exit.md` 11.4's tests measure them. **Exposure today: none.** There are no channels, and no wallet child is built.
- **INTERIM: a wallet left locked past `unlock_by`** with a factory balance (kept to describe the import; under the zero-balance gate, section 12, no INTERIM factory holds a balance, so this cannot arise): the locked watcher publishes the tree path but cannot publish the member's own commitment (`spec/exit.md` 5.6). After H_leaf a dishonest host takes the balance. An honest host closes with its own commitment by `host_force_by` (H17), and the balance then waits in the member's output, with no deadline, until the unlock.
- **A penalty file cut while locked** (or replaced by an older copy) by anyone who can write the data folder, which needs no key: the locked watcher detects it, reports it (`penalty_file_short`, `at_risk`) and keeps answering with the penalties it still holds, but a host that publishes one of the newest revoked states while the person stays locked past that state's revocation window takes that channel's balance (`storage-encryption.md` 8.7.4 rule 7, 8.7.5). Not detected at all if the OS key store is rolled back with it.
- **A locked wallet with no watch-and-exit bundle** ("maximum privacy", no OS key store, or Slice 1): nothing is published while locked.
- **A restore from a backup older than the newest revocation, with no copy of the penalty data the host does not control** (Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.). A host that returns such a backup and publishes a commitment revoked after it takes up to the member's balance in that channel. The restored wallet cannot prevent it alone, unless it was restored at most d + 2 blocks before the end height with its path still off chain, and even then only through a fee race in block E + 1 (`exit.md` 6.7). Under option C of R8 (tentative owner decision 2026-12-07), with no independent copy the balance never exceeded `UNPROTECTED_MAX`, so that bounds the loss. Every counting copy, folder or tower, holds each state's ladders as well as the record (`exit.md` CH-19), so a surviving copy answers every output; a tower holding the state's blob answers whatever the restore found (`watchtower.md`). What remains is the loss of the device and of every counting copy, up to the balance.
- **A breach while locked, for the payment outputs, after a restore only** (option C of `exit.md` CH-OP-2, tentative owner decision 2026-12-07). The HTLC transactions' txids are fixed, so every second-stage penalty is pre-signed at revocation and the locked watcher or a tower sends it. A wallet restored without its penalty file, and with no tower holding the state's blob, cannot rebuild payment-output penalties of either stage from the penalty record (their scripts need that state's payment hashes and expiries), locked or not: it loses those payment outputs. Every counting copy holds the ladders (`spec/exit.md` CH-19), so this needs every copy lost too, or a member that never had one and so held at most `UNPROTECTED_MAX` (`spec/exit.md` 4.4, CH-20, CH-OP-4).
- **Loss of the held set or the exposed set.** Losing the record of what was signed is as serious as losing the transactions.
- **A host that returns an old backup.** Section 9 stops it from getting a second tree or a second nonce. It does not stop the member losing sight of factories joined after the backup, whose keys it may not be able to re-derive (R7). Nor does the backup hold the **held set** of those factories, the signed tree the member needs to leave alone: in 1.0.0 that is a loss of funds unless the host or another member hands the signed tree back, not only a denial of service (review 3, F16). Not relevant in Slice 1, where nothing is owed.
- **The same key running on two devices.**
- **A copy of a running program** (a snapshot or a fork) that repeats a one-time signing secret. It can also roll back C7's exposure records, after which the member could sign a second tree on an outpoint it already signed one for, or a second attempt of a lobby beside a live one; nothing in software prevents this.
- **Funding that is reorganised away** after it was buried to the member's chosen depth.
- **A chain reorganisation that changes which leaf link confirmed** (the receiving-room phase of 1.0, if leaf chains are used).
- **Relay rules** that keep a pre-signed transaction from spreading, or let someone obstruct it (pinning, above, is the known case).
- **A fixed pre-signed payout that is smaller than the member's balance,** if the member did not exit first.
- **Bugs in the imported tree builder** that make two honest parties build different trees.
- **Someone tying up the member's receiving capacity.**
- **Privacy.** The host sees its members' payments, membership and network addresses.

## 12. Slice 1 profile

Slice 1 (`docs/SLICES.md`): one host and at least three members, on separate processes on signet, form a factory; the host funds last; the funding confirms; a member whose conditions are not met refuses. No payments, liquidity changes, rotation, exits, Lightning node or Nostr. This follows review 2, section 5.

| Part | In Slice 1 | How |
|---|---|---|
| Section 2 terms, held and exposed sets | Yes | The exposed-set store is real and durable from the start, although nothing is owed |
| C1 | Yes | Including duplicate keys, explicit settings and the funding-script check |
| C2 | Yes | The member's leaf; the distribution output only if the distribution transaction is signed |
| C3, C4 | Degenerate | Owed is zero, so both pass. The code still records which branch applies to each exposed transaction, and C4(d) is used to end records |
| C5 | Reduced | Enumerate every script, anchors included. The real test is C8's "timeout past or too close", using the summed timelocks |
| C6 | One tier | — |
| C7 | Yes | Record before the first partial signature; one tree per outpoint; fresh funding output |
| C8, C8a | Yes | The "member whose conditions are not met refuses" test. Every row of the table; K = 1; every leaf a one-member pseudo-Spilman leaf; all levels fixed (D); anchors on; no hashes |
| C9, C13 | No | No channels or payments. The zero-balance gate below binds every slice |
| C10 | Yes | One open round per output; a creation touches only its funding outpoint and tree; abandonment and death release it |
| C11 | Yes | Exact output, amount and script buried, through the chain port comparing two servers; funding deadline; time checks again on late funding |
| C12, section 9 | Yes | Restore epochs, the fresh-key rule, the guard record and guard file. The recovery procedure is not needed: a restored Slice 1 node never derives an old key |
| Sections 4, 6, 8 | No | — |
| Section 7 | Exit-time sum only | For C8's "closer than exit time plus margin" |
| H1, H2, H8, H11, H12, H13, H21 | Yes | H1 triggered by `round_ack`; H21 a SHOULD (hygiene) |
| H3 to H7, H9, H10 | No | No credit and no channels; the zero-balance gate below applies |
| Section 13 tests | For C1, C2, C5, C7, C8, C8a, C10, C11, C12, H1, H2, H8, H11, H12, and H21 (a liveness test) | Including "two trees on one funding output", with and without a restore |

**The zero-balance gate** (every slice, not only Slice 1; owner decision 1, 2026-12-03: design 2 before any member holds a balance). A member's wallet credits nothing to a factory, on any path (the opening split, an HTLC added, a fee credit, a rotation, a splice or swap-in, a close paying more than 0), unless the tree and payouts it holds pass every design-2 check of `exit.md` 3.3 again: scripts (the key-path-only output of 3.1 included), nSequence, amounts, lock time, and byte equality to the rebuild. The profile is derived from the held set, never from a slice flag or from the presence of payouts alone. It is derived at C11 and saved, with the builder pin it was derived under, in record `tree_profile` (`journal.md` 9) in the batch that makes the factory live; it is derived again after every start or restore, with the byte comparison under the builder pin of that record, and only the semantic checks under a later builder. An INTERIM tree has no payouts and never passes, so **no INTERIM factory holds a balance, in any slice** (Slice 2 included: a payment needs a design-2 factory, `exit.md` 1.2).

**For a design-2 factory the gate is the re-run of `exit.md` 3.3's checks on the held set** (S1, 2026-12-08): at C11, at every start and after a restore. It never retires while the factory holds a balance: it is what makes a builder change, a damaged or wrongly compacted record, or a restore fail closed. Its INTERIM branch (an INTERIM profile never passes) is removed only by a later spec pass, once no supported build can hold an INTERIM factory open. Until then INTERIM factories run as in Slice 1.5 (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-15).

**The gate in code** (row 17 of the design decisions; trust audit G-1). The member checks the gate at every point where what it is owed could change, and nowhere takes the profile from a flag, a slice, a saved value or the host's word:
- **the opening split, at signing.** `gz_tree_member_check` (C1 to C11 above) ends with the gate on what the member would credit itself at the opening (`opening_credit_sat`, 0 until a channel engine exists): refused unless the tree just checked is design 2 (`zb_balance`, reason 1). Every tree a member can sign today is INTERIM, so any opening credit is refused;
- **every later change** (an HTLC added, a fee credit, a rotation, a splice or swap-in, a close paying more than 0, and the channel's own opening if it is made after the round): the composite's `gz_c_zb_credit`, called with what is owed now and what would be owed after, before the change is made. It derives the profile again on every call from the member's held round for that factory (the unsigned tree transactions it signed and their signers, which a start or restore rebuilds from the saved `round_propose`), so after a start or a restore the profile is derived again from what is held. A round not held, or held in another state than acked or live, gives no profile and is refused;
- **the profile a member signs** (SL2-B9 spec pass, 2026-12-12; `docs/notes/d2-open.md` 2): `gz_tree_member_profile` answers DESIGN2 exactly when the lobby's signed outer terms carry `tree_design` = 2 (`terms.md` 3, type 40), and INTERIM otherwise. That decides what the member checks and signs in a purpose-1 (creation) proposal (one of the other profile is refused, reason 9). Later rounds on a held factory, and a purpose-4 close, take the profile from the held set (fix round 1, revbsa L-8). It never decides what is credited: the gate below still derives that from the held set;
- **the profile rule on the bytes** (`gz_tree_profile`): INTERIM when every output a tree transaction spends is the P2TR key of the host and its signers tweaked with the one leaf `<h> CLTV DROP <host> CHECKSIG` at the INTERIM height of its place (E − 5·(2j − 1) or E − 10·(j − 1)) and no payout is held; design 2 when every such output is key path only, every input's nSequence is 1, every other output is an anchor, a key-path output of its signers or one spare-liquidity output on a one-member node, and the held payouts pass `exit.md` 3.3's reader checks; anything else is neither, and is refused like INTERIM;
- **the decision**: design 2, allowed; otherwise a factory already holding a balance fails closed (below), any other credit is refused, and only owed zero stays zero;
- **the B0-3 gate condition** (`terms.md` 4.2a; fix round 1 of #234, D-b03spec-8): in a factory whose saved proposal names spare rule 1 (`messages.md` 7.2 record 52), design 2 is allowed only if the member's held set also contains, fully signed, the M2 fix's payout for its own leaf (the kickoff payout of C8 and `exit.md` 3.1: #215, owner OD-1 (a), 2026-12-12; it pays at least the member's capacity at E without a wallet coin); otherwise every credit is refused, and owed zero stays zero. The rule is read from the saved proposal and the payout from the held set, never from a flag. A rule-0 factory is not affected;
- **the held set** (piece C4, DESIGN-2-BUILD.md 4.1; tentative owner decisions 2026-12-07): Gazpacho's own payout builder (`core/tree/payout.c`) supplies the `design2_payouts` callback, `gz_tree_held_d2_payouts`, which passes only when the held tree and every held payout are byte for byte what the rules build again (one more byte, one payout fewer or more, two swapped, another own script refused) and `exit.md` 3.3's reader checks pass. At signing, `gz_tree_member_check` gives the gate the payouts it has just verified. The `tree_profile` record (`journal.md` 9) is written by the member's funding engine in the batch that makes the factory live, with the profile derived at the ack (none when it was neither) and the builder pin. A start derives the profile again from the held bytes on every call, as above; the record is read and checked, never used in place of that derivation. The composite still holds INTERIM rounds only (no member payout script in the lobby), so there every credit is refused until the node holds design-2 rounds (pieces H1, G2);
- **what DESIGN2 on the bytes leaves out**: `gz_tree_profile` checks scripts, nSequence and lock time, and the anchors' amounts. The other amounts and the byte equality to the rebuild are not checked there; a DESIGN2 answer is valid only when the `design2_payouts` callback also checks them (with the payouts of `exit.md` 3.3). The #508 re-import must supply a callback that does, with a test where one amount changes and the answer is UNKNOWN;
- **CI**: `tools/check-zero-balance-gate.py`, as the ctest `zero_balance_gate_guard` on every build and as a CI job of its own without a build. It requires the gate's tests: `tree_zero_balance_gate` exactly as `COMMAND test_tree_gate` on the executable built from `tests/tree/test_tree_gate.c`; each required test function makes CHECKs, holds no `return`, and is run from `main` as a top-level `RUN_COUNTED(fn);`; and, run from the build, each reports at least its floor of checks with none failed (`interim_nonzero_balance_refused` 154, `design2_balance_not_refused` 112, `zero_balance_at_signing` 39, `test_zero_balance_gate_composite` 50). It fails any change that adds channel code without a live call of `gz_c_zb_credit` whose answer is used, or without the channel engine's own test `channel_interim_zero_balance` on an executable the build makes and that passes (an INTERIM factory's channel holds no balance on every path that credits). Channel code is found in `core/`, `ports/` and `program/` by words in paths and function names (htlc, channel, chan, commit, commitment, splice, swap_in, fee_credit, balance, owed) and by the prefixes `gz_chan_`, `gz_ch_`, `gz_htlc_`, `gz_ln_`, `gz_pay_`, `gz_splice_` and `gz_lsp_`. Functions and files reviewed as crediting no member are listed in the check, with the SuperScalar import's files pinned by their hash. **Its limits:** it reads names and text, not meaning. Channel code under other words passes it. So does a gate call that is live in the text but whose answer is ignored in a way the text does not show. The reviews of each channel change remain the gate's real guard.

**When the gate fails on a factory that already holds a balance** (a builder change, a damaged or wrongly compacted record, a restore), the member fails closed:
- it credits nothing more in that factory and stops payments on it;
- it never lowers the owed amount that C3 and C4 use, so it signs no close, rotation or other request that pays it less than that amount;
- it raises `gate_failed` (`at_risk`, `local-api.md` 11.4);
- it treats the factory as one it must leave by the safe path: it starts leaving alone at once by its held path (`exit.md` 6.3), and a cooperative close the host offers that pays at least the owed amount, buried before that path completes, ends the exit.

**Slice 1 values** (each **proposed, owner to confirm**; the owner has not objected to any):

1. **INTERIM profile only: a member refuses a proposal that carries a payout** (`messages.md` record 44). An INTERIM creation round signs tree transactions only. **From the first design-2 build (Slice 2), a member refuses a design-2 proposal that lacks the distribution transaction or any payout of its payout path** (`exit.md` 1.2, 3.3) (S1, 2026-12-08; it said "from Slice 3", which contradicted `exit.md` 1.2's Slice 2 row). For an INTERIM proposal (fix round 1): nothing pre-signed can overtake the host's timeout recovery (point 2), and C2 and C5 have no payout to cover.
2. **INTERIM. The host recovers its signet coins through a short factory life and the existing host timeout** (replaced under design 2 by closes all members sign and forced exits, `exit.md` E-5). The terms give a short life (T1: 144 blocks plus 36 of wind-down, about a day and a half on signet), so the end height is near. Every tree output carries the host-only timeout leaf [C: `src/factory.c:1632-1644`, `:199-214`]: an output feeding a kickoff at depth j times out at E − 5·(2j − 1), and a leaf transaction's input and channel output at E − 10·d (C5); the root kickoff, which spends the funding output on its key path, has none. The root's own outputs feed depth 1, so they time out at E − 5. After a factory, the host publishes the root kickoff from its held tree and, once the end height less 5 blocks has passed, sweeps each of the root's outputs alone through its timeout leaf: for up to 4 members that is the root plus one sweep of two outputs, a few hundred vbytes at 0.1 sat/vB. Members, owed zero, lose nothing. No cooperative close is added to Slice 1. An end height of 0 is still not an option: the import then builds no timeouts (C5).
3. **Burial depth: 3 blocks on signet** for C11, as seen by both chain servers of the chain view (`docs/CHAIN-SERVERS.md`). Signet is mined by a fixed signer set, so a reorganisation deeper than a block or two is not expected, and 3 keeps a Slice 1 run to about half an hour after broadcast.
4. **Funding deadline: 36 blocks** after the block that was the member's chain tip when it sent `round_ack`. The host broadcasts as soon as it holds every ack; at 0.1 sat/vB, on signet, the funding may wait several blocks, and 36 (about six hours) leaves room for that and for a host restart and rebroadcast, while staying far inside T1's life: funding buried at the deadline still leaves over 100 blocks before the leaves' timeouts, so the C11 re-check passes.
5. **Unfinished deadline: one signing budget** (the terms' `signing_budget_ms`, 10 minutes in T1) on the member's own clock, counted from when the member sent its partial signatures. Within the budget the host may legitimately still be collecting, combining or resending results (`round_status_request`); past it the host's own terms say the round is over. A creation round still Unfinished then becomes **Abandoned** (there is nothing to exit, since nothing is owed until funding is buried); its records stay, and it becomes Dead if a funding input is spent elsewhere.
6. Confirmation allowance per transaction for the exit-time sum (section 7, open point 7): A = 6 blocks, with burial B = 3 and the margin M = 14 blocks of `spec/exit.md` 4.3 (M_safe 6, M_lag 2, M_spike 6), judged against H_leaf = E − 10·d. For Slice 1's C8 check this gives `leave_by` at E − 50, E − 66 and E − 82 at depths 1, 2 and 3, which T1 passes with room to spare (vectors X3). Draft 4 said a margin of 6 against the end height; both were too loose.

[MILESTONE-ONLY] MT-19, The zero-balance gate's INTERIM parts. Here: Slice 1 values 1 and 2 (the INTERIM profile's refusal of a payout; the host's recovery by timeout). Real 1.0: the INTERIM branch retired; the design-2 re-run stays. Designed: `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4.

## 13. How it is tested

For every check C1 to C13, C8a, H1 to H13 and H21:

1. A simulator scenario where the other side sends a request that violates the check. The software must refuse and its sets must be unchanged.
2. The same scenario with the check switched off. The simulator's independent accounting, which replays what each party could actually publish, must then show a loss, or for a liveness rule the failure it exists to prevent.
3. Honest scenarios for each operation, which must still succeed.

Named attack scenarios that must each be a test:

- two trees on one funding output;
- **the same after a restore from a backup older than the first tree** (review 2, N1): a replayed proposal and a second tree on the same outpoint are both refused (reason 12), and no second nonce is signed for the old identifier;
- the same with the backup's journal damaged instead: a flipped bit in a confirmed `exposure` entry stops the start (`journal.md` section 5), rather than being cut away;
- a tree whose shape gives a multi-member leaf, or a one-member leaf that is not pseudo-Spilman: refused by every member (C8 leaf kind);
- a host that pays one member's channel below `channel_sat`, or proposes a funding amount or fee other than the terms' rule: refused;
- a retry after a partial-signature failure, on a new outpoint whose funding transaction has the same input 0 as the old one: accepted, not refused by C10;
- funding buried after the funding deadline: live only if the time checks pass again;
- a funding script that is not the aggregate of the participants;
- a retry after a failure in the partial-signature step: refused on the old outpoint, accepted on a new one; a retry after a failure in the nonce step: accepted on the same outpoint;
- a proposal whose values differ from the frozen terms;
- a tree with anchors (accepted) and a tree with an unrecognised spending path (refused);
- a design-2 tree whose leaf kickoff's output into the leaf transaction keeps the host's timeout leaf, or has any script path: refused (C5, reason 9); with the check off, the host's sweep before E takes the member's channel;
- (KP, 2026-12-10; owner OD-1 (a), 2026-12-12; draft 2.) a design-2 proposal whose kickoff payout, in a one-member leaf, is missing, 1 sat short or 1 sat over, pays the host, has lock time E − 1 or E + 1, nSequence 0 or 0xFFFFFFFE, pays the factory key, or spends the channel outpoint or the wrong vout; and a kickoff payout on a leaf kickoff's output with two members under it: each refused, nothing signed (`exit.md` 11.4 RD2-15e);
- a distribution transaction whose lock time is not exactly E, or whose bytes differ from the member's rebuild, or whose output for the member is below its channel output;
- a withheld cooperative close published later;
- a stale channel state on an old anchor;
- an old layer state against an absent member, with rule 3 kept (no loss in 1.0.0) and with rule 3 broken (loss): the test that checks section 8's reasoning;
- two overlapping rounds on one subtree;
- a timeout in the past; a reused penalty hash; a node hash at index 512 or more;
- a host that never funds: the record ends when a funding input is spent elsewhere;
- a design-2 tree without nSequence 1 on a tree transaction: refused; an INTERIM tree with the import's 0xFFFFFFFE: signed, and nothing credited in it (the zero-balance gate);
- record 64 of `round_propose` with two equal scripts (reason 130; the member's own index retired when one of them is its own, or the host left and avoided when only this host had seen it) or a wrong script for the member (reason 128); a host's false `lobby_status` reason 130 on a fresh script: host fault, no index retired;
- the watch budget: 6 lobbies of one host all in progress, a 7th refused (reason 129); one of them Abandoned, dropped with `leave` and `watch_dropped`, the 7th accepted; a lobby's 17th creation refused; an attempt after an earlier one of the lobby was Abandoned refused; a dropped lobby funded late: nothing credited (funded, not live);
- an attempt funded without the member holding its tree, and one funded after the member left: funded, not live, nothing credited, `funded_not_live`;
- an H11 retry on a different input 0: refused (reason 6);
- the zero-balance gate on an INTERIM factory and on a design-2 factory whose held set no longer passes: nothing credited; with a balance, fail closed (`gate_failed`, no close below the owed amount, leaving alone);
  the tests that CI requires for it (`tools/check-zero-balance-gate.py`): `tree_zero_balance_gate` (an INTERIM tree with any nonzero balance refused, a held balance failing closed; a design-2 tree not refused; every condition of the profile broken once), `zero_balance_at_signing` (the opening credit), `test_zero_balance_gate_composite` (the composite's path, a round not held refused), and, from the first channel change, `channel_interim_zero_balance`;
- a design-2 proposal whose E is above record 24's upper bound: refused (reason 9);
- payout indexes: 60 lobbies cancelled after the ready check, then an honest factory: every index of the 60 free again, and a restore's scan finds the honest payout;
- H21 (liveness): a failed lobby spent back on input 0; every attempt Dead and the lobby out of the budget with no `watch_dropped`;
- a silent member at the end date; a member exiting on the first day.
- design 2 (SR-11; fix round 1, revd2sa L5): the scenarios RD2-1 to RD2-13 of `docs/design-2026-12/DESIGN-2-BUILD.md` 4.2, each with its asserted amounts; and a design-2 proposal with a payout paying the factory key instead of the payout script: refused (reason 128).
- replacement cycling (CYC, 2026-12-10, PROPOSED; fix round 1): `exit.md` 11.4 CYC-1 to CYC-6. They cover:
  - the host's forced exit, with the spare asserted against E − S_spare and the balance against `host_last_safe`;
  - a claim with two payments, and with a coin below the budget;
  - the push at the step's share;
  - the cap;
  - **hold and release on consecutive steps**;
  - the host as router, with the secret read from the mempool.

  Each asserts that the attacker's mined spend exceeds the stake before the date, or that the path confirms by its date. Each also asserts that the honest fees stay within the budget, and the exact amounts once the attacker stops. With the step-keyed climb restored, each shows the loss.

The simulator's accounting computes exit value independently of this module, from the transactions alone.

## 14. Open points

**For the owner**

1. Closed by owner decision 9 (2026-11-12, `docs/ux/decisions.md`): no timed layers in the first milestone; they arrive with liquidity sales, in the receiving-room phase of 1.0. Still to do: a simulator test that no 1.0.0 operation advances a layer. The reasoning that led there, kept for the receiving-room phase: **Timed layers and absence** (restated after review 2, N3). If section 8's reasoning holds, in 1.0.0 an old layer state never costs a member its balance, provided the channel engine keeps every old anchor current. Then the trade-off is not draft 2's "watched within a day, or a much longer step, or no timed layers". It is:
   - timed layers cost a longer worst-case exit (up to step × (states − 1) per timed layer), one more commitment signature per live anchor on every channel update, and a watch engine that watches every old anchor;
   - fixed levels only cost nothing of that, and keep one anchor per channel, which makes the channel engine simpler;
   - no 1.0.0 operation that updates a timed layer is specified yet; without one, a timed layer only lengthens the exit.

   Before deciding: check the reasoning against ZmnSCPxj's text and the named simulator test. For members above their coverage, in the receiving-room phase, draft 2's options return.
2. **Free seats and the end-date payout.** Owner decision 10 (2026-11-12): seats are free in 1.0.0, then a proof of a coin or channel, then a per-lobby choice. The concern below stands for the proof step, which should land with the end-date payout. Once members are paid their channel's capacity at the end date, a seat that costs nothing and stays silent takes the host's capital unless the host forces it out on chain, at the host's expense. A deposit or another cost per seat becomes a precondition for that payout, not an extra.
3. **The Slice 1 decisions** in section 12.

**To settle by reading or measuring**

4. ZmnSCPxj's own text on channel states across a tree change, and on the penalty for a one-member leaf. Both reviews worked from summaries.
5. Relay rules for the pre-signed transactions, and whether they can be obstructed.
6. Whether senders' limit on total timelock leaves room for a payment to a member whose exit takes six to nine days.
7. The confirmation allowance per transaction, which is the largest unknown in exit time.
8. Whether the restore guard can live somewhere a lost phone does not take with it, beyond the user's own export.
9. Closed: `THREAT-MODEL.md` now says the journal is not encrypted in Slice 1 and lists the missing tests for two trees on one output (review 3, F16).

Closed since draft 3: former open point 9 (`KNOWLEDGE-BASE.md` section 5 and `DESIGN.md` section 6 corrected after review 3, L6) and former open point 10 (`messages.md`, `terms.md` and `journal.md` draft 2 follow this draft). The Slice 1 decisions of section 12 are now proposed values.

Closed since draft 2: former open point 3 (how value moves into a one-member leaf: it does not, section 4.2) and former open point 4 (timeout order: C5).
