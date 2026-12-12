# Leaving a factory: exits, end-date payouts and watching

**Specification draft 4, 2026-12-03. This draft is not itself reviewed.** Draft 4 applies the signing checks to draft 3 (2026-11-16, also not reviewed): section "Changes in draft 4". It will get a review round before anything is built from its new parts. Draft 2 (2026-11-12) is kept unchanged at `docs/specs-history/exit-d2.md`, draft 1 at `docs/specs-history/exit-d1.md`.

It specifies how a member's money leaves a 1.0.0 factory on every path, what the member's wallet and the host's software must do, by when, and who pays the fees. It rewrites draft 2 around the end-date design the owner has settled: **ZmnSCPxj's design 2** (Delving Bitcoin topic 1242, "SuperScalar: Laddered Timeout-Tree-Structured Decker-Wattenhofer Factories With Pseudo-Spilman Leaves", 2024-11-04), with its "inversion of timeout default". At the end date, pre-signed lock-time transactions on every shared output pay each member at least its full channel capacity, and pay the host nothing. The host gains nothing from the end date: before it, the host must move each member to another factory or push a silent member on chain at its own cost. A member that does nothing is paid.

Design 1 (topic 1143, first post, 2024-09-16: the host alone takes every output at the timeout, so members must leave first) is **not** Gazpacho's design. Draft 2 built its deadlines on design 1's host-only timeouts and said "1.0.0: no end-date payout". Both were wrong for 1.0.0; they were right only for the code we import today. This draft keeps those rules where they are still needed and marks each one **INTERIM**.

**INTERIM.** A rule marked INTERIM holds only while the imported SuperScalar code still carries host-only timeout leaves on tree and channel outputs (Gazpacho's pin `e6573950`, and `50f7fa13` of the re-import in draft pull request #46). Each INTERIM rule names what replaces it. An INTERIM rule MUST NOT be relied on with real funds. Section 1.2 says which slices run under which rules.

Companion documents: `safety-rule.md`, `watchtower.md` (the tower, 2026-12-07), `signing-round.md`, `terms.md`, `messages.md`, `journal.md`, `storage-encryption.md`, `local-api.md`, `docs/MULTI-FACTORY.md`, `docs/THREAT-MODEL.md`, `docs/handoff/2026-11-12-tree-fees.md`, `docs/handoff/2026-11-11-end-date-payout.md`, `docs/handoff/2026-11-11-review-of-end-date-payout-draft.md`. The channel specification (`channel.md`) does not exist; section 10.1 lists what it must give this one. Section 10 lists every change this draft needs elsewhere; none of those documents is changed by this draft, except by the host-paid tree fee rate of 5.9 (2026-11-16), which changes `terms.md`, `safety-rule.md` and `signing-round.md` in the same commit.

**Marks.** **[C]** read in the imported code (file and line at the named pin); **[PR]** taken from a pull request's own text, not checked in code; **[S]** checked in a primary source (a design post, Bitcoin Core, a BIP); **[R]** reasoning, not checked by a source or a test; **[M]** a value to measure; **[X]** computed by `tools/spec-vectors.py` section X. A formula marked [R] has no vector yet (open point 15).

**Requirement words.** MUST, MUST NOT, SHOULD, SHOULD NOT and MAY are used as in BOLT 0 (RFC 2119). "The writer" is the party that builds, signs or sends something; "the reader" is the party that receives, checks or watches it. Each section ends with its **rationale**.

## Changes, 2026-12-11: the idle lock (B0-4, B0-13; `local-api.md` 4.10)

Spec only, not reviewed; SAFE lane, two reviews before any code.

| Change | Where |
|---|---|
| The idle lock waits for the deadline-bound actions that need the key, until each outcome is settled; a manual lock is then refused until Q11 exists | 6.6, 10.2 |
| The design-2 `unlock_by`, the minimum over those actions, read from bundle item B10 (fix round 1 of #233) | 4.4 |

## Changes, 2026-12-09: the cooperative close (`close.md`)

**Built on tentative owner decisions (2026-12-07) and decision register row 252; not itself reviewed.** A marked, dated exception to the frozen proto specs, as S1's below (D2B-19). SAFE lane.

| Change | Where | Source |
|---|---|---|
| E-1, the friendly close, is now specified in `close.md`: its transaction, checks (`safety-rule.md` C40), messages, records, restart rules and tests. E-1 keeps a summary | 7.2 E-1 | `close.md` |
| `round_unfinished` for a close under design 2: an offer (leave now or wait), not an automatic exit | 6.1 | `close.md` 7.1, D9 |
| S6 names the close and its burial | 8 | `close.md` 8 |
| Open point 12 points to `close.md` open point 1 | 12 | `close.md` 14 |

## Changes, 2026-12-08: the signer's tree after a start (P5 build step 5; TENTATIVE)

The coordinator's decision of 2026-12-08, pending the owner's answer; not reviewed. A new host record `exit_hold` holds the tree's build inputs, saved when the check before funding passes, ahead of the funding's signature and broadcast (second review of #181, M1; it was first saved at live, which left a factory unplanned after a restart before live with its lobby closed); at every start the signer rebuilds and holds the tree from it (6.8, "The signer's tree after a start"; 3.4's record table).

## Changes, 2026-12-08: design-2 outcomes, the bundle and the node policy (DESIGN-2-BUILD S4)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed as specification text. A marked, dated exception to the frozen proto specs, as S1's below (D2B-19).

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| `ended_how` an enumeration (6.8's `exit_ended` row, values 6 to 15 added, 1 to 5 kept), recorded by 6.3 step 8 and 6.4 step 4 with the amount per output; `exit_step` gains its kind and the spent outpoint | 6.3, 6.4, 6.8 | EX-5, JR-3, JR-4 |
| The bundle holds the leaf transaction too, written from `payouts_held` before `round_ack` (fix round 1: it said at C11) | 6.6 | EX-6, JR-1 |
| H6 and path H-1 use the proposal's S_spare, not 144 | 7.4, 9 | EX-7 |
| The node policy named: package RBF (Core 28) and a 0.1 sat/vB relay floor for a step sent alone (default from Core 29.1) | 5.8 | NODE-1 |

**Fix round 1** (reviews revd2sa, revd2sb, 2026-12-08). Fixes of S1 to S3's text are made here, in S4, so that the acknowledged heads of #164 to #166 stay unchanged.

| Fix | Where | Review |
|---|---|---|
| The payouts and the leaf transaction are journaled and in the bundle before `round_ack`, not at C11 | 6.6 | revd2sa M1 |
| S_spare, not 144, in 3.2's spare row and H15 | 3.2, 9 | revd2sa L1 |
| 3.3's payout refusal keyed on the profile, as `safety-rule.md` 12 value 1 | 3.3 | revd2sb L1 |
| The distribution's amount branch fixed: the capacity branch only | 3.1 | revd2sa N2, revd2sb L3 |
| 5.10: C_E is the most a member must pay; the spare payout left out on purpose; C_E needs a wallet coin | 5.10 | revd2sb L6, revd2sa N4 |
| X11 gains a tree payout whose division leaves a remainder | 11.5 | revd2sb L4 |
| "before the design-2 build" | 1.2 | revd2sa N3 |

- [UNCLEAR] When the payouts reach the bundle — DESIGN-2-BUILD EX-6 says at C11; its 2.5, G2 and 3.3 here say before `round_ack` — chose before the ack (fail closed) — revisit never (revd2sa M1).

## Changes, 2026-12-08: the member's worst-case exit cost (DESIGN-2-BUILD S3)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed as specification text. A marked, dated exception to the frozen proto specs, as S1's below (D2B-19).

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| New 5.10: C_E (paid at E when the host left after publishing the path to the leaf kickoff) and C_leave (leaving alone), their formula, the T1-4 figures, and the wallet's duty to show them before joining and to refuse a lobby above `max_exit_cost` or below its floor on R | 5.10 | EX-4, TM-3, TM-4 |

## Changes, 2026-12-08: the payout rules and the builder's end height (DESIGN-2-BUILD S2)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed as specification text. A marked, dated exception to the frozen proto specs, as S1's below (D2B-19). Each edit is marked "(S2, 2026-12-08)".

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| The distribution transaction's and the tree payouts' exact amount rules, as `safety-rule.md` C8's new payouts and distribution rows: the remainder of a tree payout's division to its fee, of the distribution's to the first member | 3.1 | EX-2 |
| Gazpacho builds its payouts itself, paying the payout script; open point 5 closed for Gazpacho and kept as a request upstream | 3.4 rationale, 12 point 5 | EX-3, EX-8 |
| Vectors X10 to X14 named for the build, keeping 11.5's letters | 11.5 | S2 "vectors named" |

## Changes, 2026-12-08: design 2 from Slice 2 (DESIGN-2-BUILD S1)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed as specification text.

**A marked, dated exception to the frozen proto specs (2026-12-08).** The owner keeps `spec/` as the proto specs while a new set is written (owner, 2026-12-07); whether design 2's edits go here or only into the new set is open (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19). This pass follows that note's recommendation, edits `spec/`, which governs the code design 2 changes, and is to be carried into the new set. Each edit is marked "(S1, 2026-12-08)".

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| Slice 2's design 2 is built by Gazpacho on the pin `50f7fa13` with the builder's end height 0, Gazpacho's own payout builder and nSequence 1 (or a later pin that builds the same bytes), not by a re-import of #508. Slice 3's row follows | 1.2 | EX-1 (2.4 (c), D2B-1) |
| The INTERIM formulas, H17 and M_locked are marked "INTERIM factories only; they hold no balance"; their text is unchanged | 4.3, 4.5, 9 | EX-9 |

## Changes, 2026-12-07: P1 to P8 decided by option C, and the watchtower

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** The owner tentatively chose option C of the chain re-check (two-stage payment outputs, fixed second-stage txids, one penalty per output, no anchor on penalties, P2A + TRUC on the HTLC transactions), option C of CH-20 with a tower as the default independent copy, and a key-less watchtower that ships before Slice 2. Every "PENDING OWNER DECISION" of this specification is replaced by the chosen rule, marked "(tentative owner decision 2026-12-07)". Not itself reviewed as specification text.

| Change | Where |
|---|---|
| P1: penalties keep the ladder; an unlocked member may also re-sign live and bump by a child from the penalty's own output | 5.4, CH-17 |
| P2: no P2A on penalties; P2A on tree, payout, commitment and HTLC transactions (departs from 16h item 6 for penalties only) | 5.4, CH-17 |
| P3: two-stage payment outputs with fixed second-stage txids (option C); W floor unchanged | CH-OP-2, 4.4 |
| P4: one penalty per output, plus a pre-signed second-stage penalty per payment output | 7.5 O-1, H14 |
| P5: the "no other spender" rationale restated for `to_local` and second-stage outputs | 5.4 |
| P6: the tower blob holds every penalty of the state, second stages included | CH-19, `watchtower.md` |
| P7: CH-20 option C; a tower is the default independent copy; the joining wording | CH-20, CH-19, 10.2, open point 38, `safety-rule.md` R8 |
| P8: payment formulas unchanged (Q3 point 1 is single-stage only) | H14, 4.4 |
| The second-stage unlock (`second_stage_unlock_by`, the locked headline, S10) now arises only when a second-stage penalty is not held, after a restore | 4.4, 6.6, 7.5, 8 |
| CH-OP-5 points to the new `watchtower.md` | 10.1.1 |
| 10.1.2 records the eight decisions | 10.1.2 |
| Review of #145, A-H1: a restore merges every copy and counts a record complete only against the device guard's per-channel `revoked_high` (`safety-rule.md` R6, format 3); fails closed without it | 6.7 |
| Review of #145, A-M1: every penalty rung k carries a BIP 68 relative lock `⌊k · L / (R − 1)⌋`, so no holder of the ladder can skip to the top rung | 5.4, CH-17, O-1 |
| Review of #145, A-M3: folder copies carry each state's ladders; the restore loss no longer rests on `max_htlc_value_in_flight`, whose default is the capacity | CH-19, CH-OP-4, 6.6, O-1 |
| Review of #145, B-M1: the HTLC transaction's anchor: 330 sat, keyed to the broadcaster, funded by the host, anchor-only child pre-signed, Bitcoin Core 28 floor, the coinless consequence and the trim threshold `htlc_min` | CH-25, P-1 via CH-25 |
| Review of #145, B-M2: the HTLC shape recorded as a [DEVIATION] from BOLT 3 and the designer; exactly one HTLC transaction per payment output per commitment number, its txid journaled | CH-OP-2, CH-24, 10.1.2 |
| Review of #145, Lows: P5's cost statement; target 1 best effort; TRUC relay wording | 5.4, CH-OP-2 |
| Review of #145, round 2: the trim threshold at rung 0 and fixed reference rates; shorter ladders for small outputs; one budget, `UNPROTECTED_MAX`, for trimmed, unprotected and coinless payments (R2-M1, B-L7); the anchor's settlement (R2-L2); CH-14's anchor floor and reader rule (B-L8); CH-20 points to CH-OP-4 (R2-L1) | CH-14, CH-20, CH-24, CH-25 |

## Changes, 2026-12-06: the host's recovery in the program (Slice 1.5, P5)

From the P5 design, after two reviews of it. INTERIM throughout: every rule below exists only while 3.2's host-only leaves do (1.2). Not itself reviewed as specification text.

| Change | Where |
|---|---|
| The host-side profile check of the held tree's bytes (INTERIM or refused `payout_tree`), saved in the plan and tested before every start and every sweep, the spare included | 6.8 "The host's profile check" |
| A channel output's host-leaf height from its own script, else 0 | 6.8 "The host's profile check" |
| The plan checked before the funding is signed; the exit-slot invariant over open hosted lobbies and unended factories | 6.8 "Slots and the plan before funding" |
| The automatic start (`host_auto`): E − 5 − A, or a tree transaction counted confirmed; the planned engine's funding watch, its failed-watch and B-depth rules; ending a plan that never started in one batch | 6.8 "The automatic start" |
| The owed snapshot fails closed; fixed at `exit_started` | 6.8 "The owed snapshot" |
| The root kickoff alone first; the sweep's version 3, one output, the fee rate saved in `exit_started`; the sweep's output not spent unconfirmed | 6.8 "The host's transactions" |
| The sweep destination taken lazily (`exit_destination`), handed back when never paid (`exit_dest_returned`), reused only by later recoveries; S, and 2S in the restore gap | 6.8 "The sweep destination", 3.4 |
| The per-outpoint fee hold, the refusal classes and the release at a saved rate (`exit_release`) | 6.8 "A sweep below every server's floor" |
| The preview function; the reorganisation assumptions; the host judges by the view's tip; the recovery runs only while unlocked | 6.8 |
| H15: fails closed when owed is unknown; the profile refusal | 9 |
| Open point 40: the spare sweep and H20 at #508 | 12 |
| Reviews of #144: the recovery floor in `storage-encryption.md` 10.5 and its rollback test; the take and the preview use the lowest handed-back index; a sweep input's failed watch settled by the sweep's txid watch; a failed watch is at least B deep; a release never offers a sweep the signer refuses (`fee_share`); the crash-leak residual | 3.4, 6.8, 12 |

## Changes in draft 4 (2026-12-03): the signing checks

From the signing-checks catalogue and the owner's decisions of 2026-12-03. Not itself reviewed.

| Change | Where |
|---|---|
| The member's E check is `messages.md` record 24's lower bound, and (review of #138) an upper bound from the frozen terms; placement is the host's (H6); F defined | 3.3, 4.3, 4.4, C-6 |
| One creation tier; nothing final released before commitment 0 is stored; the ack waits for commitment 0 and the leaf transaction | 3.3, 10.3, open point 23 |
| Payouts pay at least the member's own channel output, the capacity check of 5.9 included; spare payouts as #508, 546 sat | 3.1, 3.3, 5.9, 6.4, 10.4 |
| nSequence = 1 (owner decision 3) on the tree transactions of every design-2 factory, the only kind that can hold a balance; the free pin removed there; the rate cap removed; regtest test and vector X14 restated for nSequence = 1 | 1.2, 3.1, 5.5, 5.9, 7.2 E-1, 7.7, CH-11, 11.4, 11.5, open points 15, 19 and 26, 13 |
| No payout on the leaf kickoff's output into the leaf transaction (owner decision, withdrawing the earlier "add it") | 3.1, 3.3, 6.4, open point 3, 13 |
| The zero-balance gate: no INTERIM factory holds a balance, in any slice (Slice 2 included); fail closed on a factory that holds one | 1.2 |
| CH-22, the channel-size rule; CH-23, commitments as upstream with three departures | 10.1 |
| One payout index per lobby (per seat, after the reviews of #138); restore gap | 3.4, open points 32 and 35 |
| Watches on input 0 of the lobby's funding transactions; `watch_dropped`, `watch_budget_full`, `lobby_two_live` | 7.1, 10.2 |
| No key handover in 1.0.0; the conditions for a later version | 1.1 |
| Spare auto-claim | 6.4 |
| Burial evidence and operators | 4.6 |
| The penalty record follows upstream's random secrets; complete copy writes; CH-OP-3 decided | CH-18, CH-19, 6.7, 10.1.1, 13 |
| H21 listed | 9 |
| Reviews of #138: no INTERIM factory holds a balance, Slice 2's payments need design 2, nSequence 1 required only (and always) in design-2 factories | 0, 1.2, 4.5, 5.5, 5.9, 7.7, 8 |
| Reviews of #138: the reader refuses a design-2 tree whose leaf kickoff's output into the leaf has a script path, or with any host-alone absolute-height path; test 5a | 3.3, 8, 10.4, 11.1 |
| Reviews of #138: payout indexes free once the seat is closed with no partial signature out, reused lowest first; the pool bound P and the restore gap 20 + 2P; open point 32 reopened with its residual | 3.4, 12 |
| Second confirmation of #138: a duplicate claim on a script only this host has seen is a host fault (leave, avoid the host); at most 2 retirements per host key; the person clears the claim count without coins and the guard carries `payout_high`; host-alone paths with no time lock refused; C-5 spend-back before `cancel` | 3.3, 3.4, C-5, 12 |
| Confirmation reviews of #138: reason 130 and index retirement, R in the restore gap (20 + 2P + R), no rejoin while a closed seat is followed; relative-delay host paths refused except the spare liquidity; C-5 and S22 funded, not live after `cancel`; 3.4's privacy note | 3.3, 3.4, C-5, 12 |
| Reviews of #138: E's upper bound; F defined; the spare payout conditional in 3.1 and the writer rule; attention codes `funded_not_live` and `gate_failed` | 3.1, 3.3, 4.3, 4.4, 10.2 |

## Changes from draft 2

| Change | Where |
|---|---|
| The 1.0.0 end date follows design 2: a pre-signed payout on **every** shared output (funding, every output into a child tree transaction, every channel output, every spare-liquidity output), lock time E, paying members at least their capacity and the host nothing. Required from Slice 3 and before any real funds; taken from upstream draft #508 when it lands | 0, 1, 3, 4 |
| Deadlines are derived from design 2: the binding dates are the **host's** (`host_force_by`, the placement of E after the wind-down); a member's balance has no loss deadline at the end date | 4.1 to 4.4 |
| Draft 2's deadline system (H_leaf as a loss deadline, `leave_by` as the main trigger, `unlock_by` for the commitment, H15's timeout sweeps, H17, the host-wins race) kept and marked INTERIM, each with its replacement | 4.5, 6, 7, 9 |
| Fees stated as pre-signed at the agreed minimum tree rate (default 0.1 sat/vB) plus a keyless P2A anchor, the beneficiary paying the real fee by a TRUC one-parent-one-child package; no reserve; no rate in code. What is enforced and what is assumed is listed separately | 5 |
| Trees are TRUC (version 3) everywhere, as in the re-import of #46; the version-2 cases are gone | 4.2, 5 |
| Section 7 is now 35 paths, each with numbered steps: who acts, which transaction, lock time or deadline, who pays and how, what the member's wallet watches for, what happens if a step fails | 7 |
| The locked watcher holds the payouts (fully signed, never revoked), so under design 2 a locked or switched-off wallet is paid at E without an unlock | 6.6 |
| New host rules H19 (a commitment the member co-signed) and H20 (no end-date gain); H6 replaces H17 | 9 |
| Requirements written BOLT style, with writer and reader and a rationale per section; open points with owners | Throughout, 12 |
| 2026-11-16: **host-paid tree fee rate.** The host may choose a tree rate at or above 0.1 sat/vB and pays every pre-signed fee and anchor from the funding (the import already does this at any rate); under design 2 every channel output carries the channel payout's fee and anchor, P(r), above the capacity. Open point 4 closed; new open points 18 to 20. Not itself reviewed | 0, 3.1, 3.3, 5.1, 5.8, **5.9**, 7, 10.1, 12, 13 |
| 2026-11-17: **confirmation of the review of PR #48** (accept after fixes). N1: every payout pays a script the member names from its own BIP 86 receive chain, found after a restore by the normal gap-limit scan; the recovery keys are withdrawn and R3 stands (decision pending the owner, open point 5 closed). N2: the free-pin rate bound is floor(175,000 / V_occ) sat/kvB, 1,047 in T1, valid on Core 28.x and 29.0, and a member refuses a proposal above it. N3: a watcher that finds a revoked commitment runs until the penalty is buried. N4: `host_spare_by` counts the spare sweep's own allowance and uses the proposal's spare-liquidity delay: placement 178, 184, 190. N5: S18, X-2, the reader rule. Not itself reviewed | 3.3, 4.4, 5.5, 5.8, 5.9, 6.4, 6.7, 7, 10, 11, 12 |
| 2026-11-17: **penalty fixes**, from the independent penalty check (`docs/reviews/penalty-check.md`; sources: topics 1143, 1242, 2705 and upstream `src/channel.c` at `50f7fa13`). P1: a restore from a backup older than the newest revocation can lose a channel (T3). Proposed: keep H19, since no channel shape without a host-held state meets design 2 (penalty check 8.2). The channel uses shachain, so the penalty data is a constant-size record written at every revocation (CH-19). Whether a copy the host does not control is required before any balance (option A) or only warned about (option B) is the owner's choice (CH-20); a restored wallet assumes every channel stale and closes it without revealing that it is behind (6.7). Section 6.7 gives the window in which a restored member without the data is still protected: none once the channel output exists. P2: `safety-rule.md` C12 gains one narrow exception, revocation-basepoint secrets used only to sign a penalty against a confirmed host commitment (CH-18). P3: open point 34 moved to the channel open points (10.1.1) and reworded: penalty rungs pay the factory's `payout_script`; the poison is 1.1.0. P4: penalties bump only by replacement and carry no keyless anchor (CH-17). P5: the two-stage payment-output assumption is marked pending `channel.md` (CH-OP-2). P6: the other mismatches, fixed or listed. **Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.** Review of #59 to #63 (2026-11-18): the penalty record names its epoch (CH-19, H1); `close_request` claims less and the host must answer (CH-21, M1); CH-18 fixes the key branch first and owes a test (M2); C12's text is #59's, with the exception as a separate bullet (M3); rungs must satisfy the replacement rules (CH-17, L3); vectors owed (open point 15, L5); eight points against the chain re-check of 2026-11-18 marked **PENDING OWNER DECISION**, P1 to P8 (10.1.2) | 1.1, 4.4, 5.4, 5.8, 6.6, 6.7, 7.5, 8, 9, 10.1, 10.2, 12 |
| 2026-11-17: **review of PR #48** (`docs/reviews/review-pr48.md`, accept after fixes). H1: no member is safe while doing nothing; a watcher holding the penalty file runs at least once per watch interval, W long. H2: E placed `host_spare_by` after the wind-down (184 blocks at D = 3), forcing starts there; decision taken pending the owner. H3: no funding acknowledgement before the payouts are held. M1, M2: the reserve P(r) checked against `channel_sat`, and in R(leaf). M3: the member enforces the balance cap. M4: INTERIM `host_force_by` corrected. M5: the free pin by the next level, the rate bound. M6: payout keys after a restore. M7: one fee rule. L1 to L6. Open points 21 to 31. Not itself reviewed | 0, 1.3, 3.3, 4.4, 4.5, 5.5, 5.8, 5.9, 6.1, 6.6, 6.7, 7, 9, 10, 12, 13 |
| 2026-11-25: **the exit engine's tree half** (Slice 1.5 plan item P3): what the engine publishes and sweeps, when it decides, its classes without the spender's bytes, its start, and the Slice 1.5 fields of its records; new record `exit_sweep` (`journal.md` 9.1). Reviews A and B of #104: failed watches fail closed and are resolved by a txid watch; an end only at B confirmations; the plan saved at live and replaced until the exit starts; the owed list a required snapshot; the signature verifier; the `not_tree_half` gate; the sweep port's checks, sweep lifetime and `exit_sweep_done`; `funding_spent_elsewhere`. Not itself reviewed | 6.8 |

Draft 2's long change tables (draft 1 findings F1 to F15, cross-specification review 1) are in `docs/specs-history/exit-d2.md`; every change they record is still in force unless this table says otherwise.

## Changes, 2026-12-08: CH-23, P-1 in Slice 2, the fee source, 5.6 withdrawn (SL2-A5e)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. SAFE lane (the exit engine). **A marked, dated exception to the frozen proto specs (2026-12-08):** the owner keeps `spec/` as the proto specs while a new set is written; whether new rules go here or only into the new set is open (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19, register row 227), and this pass follows D2B-19's recommendation to edit `spec/`, which governs the code, and to carry each edit into the new set. Source: `docs/SLICE-2-PLAN.md` piece SL2-A5e. DESIGN-2-BUILD's own edits here (EX-1 to EX-9: 3.1 to 3.3, 5.8, 5.10, 6.3, 6.4, 6.6, 6.8, H6, H-1; pull request #167, the S1 to S4 stack) are not touched.

| Change | Where | Source |
|---|---|---|
| CH-23 amended: commitments follow `channel.md` 4 (simple taproot channels' scripts, CN-D1), with the departures named there; open point 33 closed by the key-path `to_remote` (CN-D4); CH-14's host floor includes the commitment fee (EXIT-FEES 9) | 10.1 CH-23, CH-14; 12 point 33 | `channel.md` CN-OP-3 |
| P-1 retagged: its on-chain claims are Slice 2, not Slice 3; the coinless cap is permanent | 7.6 P-1 | Decision S2-D3 (register row 206) |
| The fee source for the member's channel claims: anchor-only children, then wallet coins in row 186's order, one coin per concurrent child | 5.1; 7.6 P-1 | Decision S2-D15; register row 186 |
| **5.6's pre-signed child ladder withdrawn** | 5.6; 12 point 9 | Owner decision 3 and row 193; decision S2-D18 |
| `spend_seen` classes S10m and S10p (first named S14; renamed in fix round 1, since S14 is a scenario of 11); `ended_how` 16 `payment_on_chain` | 8 | SL2-A7; register row 185 |
| Fix round 1: **CH-21 amended**: the host answers `close_request` only by publishing; no cooperative close of the channel output in 1.0.0, and the member co-signs no spend of it other than a commitment. 6.7 step 2 and its summary follow | 10.1 CH-21; 6.7 | `channel.md` 1.3 CN-OP-3 and 13.1 (#176); review rev178a M-2 |
| Fix round 1: P-1 step 1's payment allowance is a minimum, with the payee's `FINAL_SLACK` added (`payment.md` PM-2) | 7.6 P-1 | Review rev178b M1 |

- `[UNCLEAR] Row 186's order puts the penalty first, yet a penalty never takes a wallet coin — row 186: "penalty, then payment claim, then payout, then exit step" — CH-17 and 5.4: a penalty pays from the value it sweeps and is bumped only by its rungs or, when unlocked, by a child spending its own output — options: (a) keep the order, with the penalty's slot meaning "no coin is spent on anything else while a penalty is unconfirmed"; (b) drop the penalty from the order — (a): it keeps the owner-facing rule as written and gives it a meaning that costs nothing (a wallet child for a payment claim never competes with a live penalty's rebroadcast for the person's attention or fee budget) — revisit with the MULTI-FACTORY G1 rewrite row 186 names.`

## Contents

0. The design in brief
1. Scope and which rules apply when
2. Terms
3. The transactions of a 1.0.0 factory
4. Deadlines
5. Fees at exit: what is enforced and what is assumed
6. The member's wallet: automatic actions
7. Every path: 35 paths, step by step
8. What is watched, and what a spend means
9. The host's side
10. Requirements on other specifications
11. Tests
12. Open points, with owners
13. Review checklist

---

## 0. The design in brief

- **At the end height E, members are paid; the host is not.** Every shared output of the tree has a pre-signed transaction with lock time E (the distribution transaction on the funding output; one payout on each other shared output). Each is signed by everyone in the creation round, pays every member under it at least its channel capacity on a key it controls, pays the host nothing, and carries a keyless pay-to-anchor (P2A) output. No shared output has a path the host can use alone at an absolute height [PR #508; S: topic 1242 post 1].
- **The host carries the end date.** Before E it moves each member to another factory (rotation), closes cooperatively, or forces a silent member out by publishing that member's path and **its own latest commitment, which the member co-signed** (H19). That pays the member its real balance. If the host is late, the member is paid its capacity at E and the host loses the difference and its spare liquidity under that member. This is the host's risk, not the member's.
- **The end date is safe for a member; doing nothing at all is not.** From E its wallet, or anything holding the payouts (a locked watcher, the host itself), publishes the payouts on its path. With one member per leaf and no sales, a member's balance never exceeds its capacity (the member's wallet enforces this, CH-14), so the payout covers it (the channel output carries the channel payout's own fee and anchor above the capacity, funded by the host: 5.9). But the host holds a commitment of its own for every channel (H19), and **every revoked host commitment stays a valid spend of the channel output, before and after E**. So something holding the member's penalty file (the wallet, its locked watcher, or a tower) MUST run at least once in every **watch interval** W − B − A − M blocks until the channel output is spent by a payout or by a current commitment (4.4, O-1). W, the member's revocation window for the host's commitments, is a long channel term (CH-4).
- **What needs a running wallet or watcher**, before and after E: answering a revoked host commitment (penalty; O-1), at least once per watch interval; and, before E, claiming an incoming payment whose secret was released before its expiry, and finishing what the host started. Only the first continues after E.
- **Fees.** Every tree transaction and payout is pre-signed at the agreed minimum tree fee rate (a term, default 0.1 sat/vB, never a constant in code) and carries a 240-sat P2A anchor. Whoever benefits from a transaction confirming pays the real fee at exit, by a child on that anchor (or, for a payout, on its own output), sent as a TRUC one-parent-one-child package (`submitpackage`) where a server refuses the parent alone. There is no fee reserve on the member's side. The rate is the host's choice, at or above 0.1 sat/vB, and the host pays every pre-signed fee and anchor from the funding, at any rate (5.9); at a rate at or above a server's relay floor a step is accepted alone, with no package.
- **Enforced versus assumed.** Who can spend what, and from when, is enforced by script and lock time. That a transaction **confirms in time** is assumed: it depends on fees, on pinning (bounded, not removed, by TRUC), on package relay being available (today only mempool.space offers a public package endpoint; Gazpacho runs its own signet node), and on the chain view. Section 5.8 lists both.
- **Today's import is half-way** (INTERIM). It has one payout from the funding output, which Slice 1 refuses, and design 1's host-only timeouts on every output below the root: a tree output at depth j times out at E − 5·(2j − 1), the leaf transaction's input and the channel output at **H_leaf = E − 10·d** [C]. Until the re-import of #508, no member holds a balance in such a factory (owner decision 1; the zero-balance gate, 1.2): draft 2's rules for a balance (section 4.5) and H17 describe the import only. INTERIM factories owe nobody anything, so these rules cost nothing there.
- **The tree.** Advanceless (every interior level fixed), one member per pseudo-Spilman leaf (K = 1), TRUC transactions, P2A anchors, path-only exits: a member publishes only its own path, d + 3 transactions at depth d, one level per block.

[MILESTONE-ONLY] MT-01, INTERIM trees (design 1's host-only timeouts). Here: the INTERIM import of the second bullet above (host-only timeouts, H_leaf). Real 1.0: none; design 2 only (already the first milestone's money-holding design). Designed: `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4.

[MILESTONE-ONLY] MT-02, Advanceless tree. Here: the advanceless, K = 1 tree of this bullet. Real 1.0: shared leaves (K > 1) whose sales chain new pseudo-Spilman states, and at most one timed layer if signet shows stock running out. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

## 1. Scope and which rules apply when

### 1.1 Scope

**In.** 1.0.0 as decided: advanceless trees (owner decision 9), one member per pseudo-Spilman leaf, no sales, no leaf advances, rotation as the only way to extend a life, the end-date payout on every shared output (owner decision of 2026-11-14 on the end date: design 2), the channel inside the leaf a taproot channel in Lightning's message flow with the departures `channel.md` must state (CH-2, CH-3, CH-11). Members only send and receive; they do not forward. Every path a 1.0.0 factory can take, from creation to the last sweep (section 7).

[MILESTONE-ONLY] MT-03, Release names: "1.0.0" is the first milestone, "1.1.0" holds real-1.0 features. Here: "1.0.0" in this scope is the first milestone: advanceless, K = 1, no sales, no leaf advances. Real 1.0: the full set of `docs/full-scope/README.md` 1.1; the milestone renamed by the owner's choice (README 5). Designed: `docs/full-scope/README.md` 1.1.

**Out.** Timed layers, leaf links, poison, sales, sub-factories (1.1.0): their rounds create new shared outputs, and each will need its own payouts signed in that round (#508 leaves them out for the same reason [PR]). The channel engine itself (section 10.1). Key handover: Gazpacho never hands over a key. This departs from the design, which offers "private key handover" as one of two cooperative exits, beside cooperative signing (topic 1242 post 1 [S]); Gazpacho uses cooperative signing only. A handed-over key is useful to the host because, once it holds every key under a node, it can spend that node's output by key path **before E**, ahead of the payouts ("the LSP can generate the signatures for an arbitrary spend of the funding outpoint or tree node outpoint", topic 1242 post 1 [S]). The payout script plays no part in that, so handover could be added later without changing 3.4 (open point 41). *Corrected 2026-12-10 after the independent verification (`docs/reviews/verifyscope-2026-12-09.md`, M1). This sentence said: "Since every payout pays the member's `payout_script` (3.4), a handed-over tree key would not move the payouts anyway, so handover could not be added later without changing 3.4" (penalty check M10). The decision to hand over no key in 1.0.0 is unchanged.* Owner decision 4 (keys only after payment) is met by handing over none in 1.0.0 (owner decision, 2026-12-03). A later version that adds handover MUST hand over only the factory key, never the contribution key, and only when every factory and record under that key is Dead or closed with the member paid and buried (4.6's proof), the channel output is spent paying the member at least its balance plus every pending incoming amount, no incoming HTLC is in flight, and no old channel output from a rotation is unspent; after it, the member refuses C11 and any credit under that key.

[MILESTONE-ONLY] MT-04, No key handover. Here: "Gazpacho never hands over a key" in this paragraph. Real 1.0: still excluded until revisited at the rotation build (owner Q17 (a), choice EL-C2), with the stateless leaf release (b') added beside cooperative signing. Designed: `docs/full-scope/01-early-leave.md` 4.3; `docs/full-scope/01-early-leave.md` 10.

**No penalty on the tree in 1.0.0** (penalty check, proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed). With no leaf advances and one tree per funding output (O-3), no tree or leaf state is ever superseded, so SuperScalar's old-state poison (topic 1242 post 1 [S]; `factory_build_l_stock_poison_*` [C at `50f7fa13`: `factory.h:576-735`]) has nothing to act on, and pseudo-Spilman leaves are "non-revocable" anyway, guarded by refusal to co-sign a conflicting spend (topic 2705 post 1 [S]; C7 here). The only penalties in 1.0.0 are the channel's: Lightning's penalty on a revoked commitment, in both directions (O-1, O-2).

[MILESTONE-ONLY] MT-05, No penalty or poison on the tree. Here: no penalty on the tree. Real 1.0: no poison on chained sale steps under the current state (02 C-2); with the timed layer, a single-input poison for every output descended from a replaced state (03 TLV-3). Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

### 1.2 Which rules apply when

| Period | Import | End date | Member's protection at the end date | Rules |
|---|---|---|---|---|
| Slice 1, Slice 1.5 | `e6573950`, then `50f7fa13` (#46) | INTERIM: host-only timeouts; no payout signed (a member refuses one, `safety-rule.md` 12 value 1) | None needed: nobody is owed anything | INTERIM rules; the host recovers its signet coins by timeout (E-5). Zero-balance gate: the profile is derived from the member's held tree and payouts by re-running the design-2 checks, never from a slice flag or from payout presence alone (`safety-rule.md` 12) |
| Slice 2 (a payment on signet) | Design 2 as built by `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4 (c): the pin `50f7fa13` built with end height 0, Gazpacho's payout builder, nSequence 1; or a later pin that builds the same bytes (S1, 2026-12-08). Before that build lands, only the Slice 1.5 import | Design 2 once built; before that INTERIM, with nothing credited | Design 2's. A factory built before the design-2 build holds no balance (the zero-balance gate), so it has nothing to protect | A payment needs a design-2 factory: design-2 rules, nSequence 1 on the tree transactions (`safety-rule.md` C8 nSequence row; 5.5), and a member MUST refuse a proposal that lacks the payouts. A factory under INTERIM rules runs as in Slice 1.5 and credits nothing (zero-balance gate, `safety-rule.md` 12); no member holds a balance in it |
| Slice 3 (leaving alone with a balance) and every later slice; any use with real funds | As Slice 2 (S1, 2026-12-08; it said "re-import including #508") | **Design 2**: payout on every shared output | Payouts from E; the host's forced exit before E | Design-2 rules. A member MUST refuse a proposal that lacks the payouts |

**No balance under INTERIM rules** (owner decision 1, 2026-12-03). A member holds a balance only in a design-2 factory; the zero-balance gate (`safety-rule.md` 12) credits nothing in any other, in every slice, and on a factory that already holds a balance and fails the gate the wallet fails closed (stops payments, never lowers what it is owed, raises `gate_failed`, and leaves by its held path). The INTERIM rules below that speak of a member's balance (4.5, 5.6, H17, X-3) describe what the import would do; they never protect a balance, because none exists under them.

[MILESTONE-ONLY] MT-06, The zero-balance gate's INTERIM parts. Here: the INTERIM rows of 1.2's table and the gate's INTERIM branch. Real 1.0: the INTERIM branch retired; the design-2 re-run stays. Designed: `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4.

The re-import that brings #508 changes every tree transaction id, adds payout signatures to the creation round and adds the member's co-signature of the host's commitment to every channel update (section 10). Upstream draft #508 (head `6e79b537`, 2026-11-14) was open, unreviewed and unmerged when this draft was written [PR]; this draft follows its text where it is specific and says so.

### 1.3 Rationale

The owner's Slice 1 decision was to leave the payout out of Slice 1, where nobody is owed anything, and to add it later and get it right. Draft 2 turned that into "no payout in 1.0.0", which the owner never decided. Design 2 is what the designer says "actual implementations" should use (topic 1242 post 1 [S]), it is the only option where the end date costs a member nothing whether the host is honest, gone or hostile (provided a watcher answers revoked host commitments within W, O-1), and our shape (one member per leaf, no sales) avoids the one weakness the designer names, a balance above the capacity (topic 1242 post 2 [S]).

## 2. Terms

| Term | Meaning |
|---|---|
| **E** | The end height, the import's `cltv_timeout` (`messages.md` 7.2 record 24). Under design 2 it is the lock time of every payout and of the distribution transaction: one date for the whole tree [PR #508] |
| **E_life** | The end of the factory's lifetime: the funding's confirmation height plus `lifetime_blocks` (`terms.md` record 26). The move window opens here |
| **E_wd** | The end of the wind-down: E_life plus `winddown_blocks` (record 28) |
| **d** | The depth of the member's leaf (root = 0). Read from the member's own held tree, never from the member count [X2]. D is `fixed_levels`, the deepest d |
| **Shared output** | An output that more than one key must sign for: the funding output, every tree output into a child tree transaction, every channel output (host and member), every spare-liquidity output. P2A anchors are not shared outputs |
| **Payout** | A pre-signed transaction spending one shared output, lock time E, paying the members under that output and never the host, with a P2A anchor last. On the funding output it is the **distribution transaction** |
| **Path** | The member's held exit transactions in order: the fixed kickoffs at depths 0 to d − 1, the leaf kickoff (depth d), the leaf transaction (depth d), then a commitment of the member's channel. n = d + 3 transactions |
| **Payout path** | The payouts of the shared outputs on the member's path, top to bottom, plus the payout of its leaf's spare-liquidity output |
| **Step** | One transaction of a path with its fee child and its state; states and kinds are `local-api.md` 16.3's list, with kind `payout` added (section 10.2) |
| **Missing** | Not confirmed in the trusted chain view |
| **Host's commitment** | The host's own commitment of the member's channel, **co-signed by the member** at channel open and at every update (H19, CH-11). It pays the member its full balance on an output only the member can spend |
| **Forced exit** | The host publishing a member's path and then its own latest commitment, at its own cost (H6) |
| **H_leaf** | INTERIM. The height in the host-only timeout leaf of the leaf transaction's input and of the channel output: E − 10·d [C] |
| **Tip estimate** | T_dl, the height the engines judge every deadline by (section 4.6) |
| **Anchor-only child** | The keyless 65-byte child of section 5.2 |
| **Bundle** | The watch-and-exit bundle `watch.gzw` (`storage-encryption.md` 8.7), records in section 6.6 |
| **Watcher** | The loop that runs from the bundle while the wallet is locked |
| **Beneficiary** | The party that gains if a transaction confirms. It pays that transaction's real fee |

## 3. The transactions of a 1.0.0 factory

### 3.1 Spend rules, design 2

Amounts below use T1 (channel 100,000 sat, tree rate 0.1 sat/vB). Every tree transaction is version 3 (TRUC, BIP 431) with lock time 0 and input nSequence 1, so it is valid in a block after its parent's (owner decision 3, 2026-12-03; the import's 0xFFFFFFFE [C at `50f7fa13`: `src/factory.c:217-230`] changes with the #508 re-import). Every payout is version 3 with lock time E, one key-path input, nSequence 1, one output per member paying that member's **payout script** (3.4), no host output and one P2A anchor last, its fee at the agreed tree rate for its exact size [PR #508; the payout script is Gazpacho's requirement, open point 5].

| Output | Spent with all signers (key path) by | From E, also by | Anyone alone |
|---|---|---|---|
| Funding output 0 | The root kickoff; the cooperative close (E-1, `close.md`); a rotation close (E-3) | **The distribution transaction**: amounts from the import's `factory_compute_distribution_outputs_balanced` with member capacities set to each channel output, its capacity branch only, the equal-split branch refused (fix round 1; `safety-rule.md` C8 distribution row) (each member its payout capacity, its leaf's stock share and an equal share of the rest, the remainder of the division to the first member), each paid to its payout script; lock time E; nSequence 0xFFFFFFFE; never less than the member's payout capacity, which the member checks independently of the import [C at `50f7fa13`: `factory.h:1466-1480`; `src/factory.c:5446-5510`]; at most 230 members [C at `50f7fa13`: `factory.h:858-864`] (S2, 2026-12-08: `safety-rule.md` C8 distribution row) | — |
| A kickoff output into a child kickoff | The child kickoff | **Its payout** to the members under it: each its payout capacity (its channel output) plus an equal share of the rest, the remainder of the division to the payout's fee [PR #508; S2, 2026-12-08: `safety-rule.md` C8 payouts row] | — |
| The leaf kickoff's output into the leaf transaction | The leaf transaction | None (as #508): the output is key-path only, and the member holds the leaf transaction fully signed before it acknowledges (3.3) | — |
| Leaf output 0, the channel | Either side's commitment, both co-signed; a cooperative close of the channel | **Its payout** to the one member: the output's value less the payout's fee and anchor [PR], at least the capacity because the output carries the payout reserve P(r) above it (5.9) | — |
| Leaf output 1, spare liquidity | Everyone in the leaf (host and member) | **Its payout** to the leaf's member (K = 1) [PR], its fee and anchor from the host's stock (5.9), only when the output covers its fee, its anchor and 546 sat (#508); otherwise none | The host, 144 blocks after the leaf transaction confirms (relative delay, unchanged) [C] |
| Every P2A anchor (240 sat) | — | — | Anyone, no key, empty witness |

So, under design 2, the host can take an output alone only through the spare liquidity's relative delay, and only after the leaf transaction is on chain. Everything else needs the member's co-signature or pays the member.

### 3.2 Spend rules, INTERIM (the current import)

| Output | Spent with all signers by | Host alone |
|---|---|---|
| Funding output 0 | Root kickoff; closes; the distribution transaction (refused in Slice 1) | Never (key path only, C1) |
| Output into a fixed kickoff at depth j ≥ 1 | That kickoff | From block E − 5·(2j − 1) + 1 [C at `50f7fa13`: `src/factory.c:1803`, `:2053-2070`] |
| Output into the leaf kickoff at depth d | The leaf kickoff | From block E − 5·(2d − 1) + 1 |
| Output into the leaf transaction | The leaf transaction | From block H_leaf + 1, H_leaf = E − 10·d |
| The channel output | Either commitment (today the host holds none of its own [PR #508]) | From block H_leaf + 1 (it copies the leaf transaction's script [C at `50f7fa13`: `src/factory.c:1630-1633`]) |
| Spare liquidity | Everyone | S_spare blocks (the proposal's value, 144 by default) after the leaf transaction confirms (fix round 1) |

A host timeout spend has lock time h and can first be mined in block h + 1. **Replaced by** 3.1 at the re-import of #508.

[MILESTONE-ONLY] MT-07, INTERIM trees (design 1's host-only timeouts). Here: 3.2's INTERIM spend rules. Real 1.0: none; design 2 only (already the first milestone's money-holding design). Designed: `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4.

### 3.3 Requirements

The writer (the host, building a proposal):
- MUST, under design 2, include in the creation round the distribution transaction and a payout for every shared output of 3.1 that has one (not the leaf kickoff's output into the leaf transaction; a spare-liquidity output only as #508), each with lock time E, built from the proposal's own values, and MUST NOT include any host output in them.
- MUST, under design 2, fund every payout's fee and anchor as 5.9 requires: each channel output at least its member's capacity plus P(r), each spare-liquidity output at least 546 sat; a spare-liquidity payout exists only when the output covers its fee, its anchor and 546 sat per member (#508).
- MUST NOT release any final signature of the creation tier (the tree, the payouts and the distribution transaction, signed as one tier, `signing-round.md` 5) before the channel engine reports commitment 0 stored for every member's channel (`safety-rule.md` 4.3; #508 releases the payouts and the distribution in `FACTORY_PAYOUTS` only after commitment 0 is co-signed [PR]); if any member does not co-sign, the opening MUST be aborted and no final signature released.
- MUST send every member its aggregated payouts before asking for, or waiting on, its funding acknowledgement (the reader's rule below), and MUST NOT fund without every acknowledgement (H1).
- MUST NOT create a factory with E = 0, or while it cannot read the chain tip.

The reader (the member's wallet, at signing):
- MUST, under design 2, rebuild the distribution transaction and every payout on its payout path from the proposal and its own keys, and MUST refuse unless each verifies, has lock time exactly E, pays the member's own payout script (3.4, C2) at least its capacity (tree payouts and the distribution: at least its own channel output, with #508's exact split rebuilt and compared byte for byte; channel: the channel output less fee and anchor, at least the capacity because it carries the payout reserve of 5.9; the spare-liquidity payout, which exists only when the output covers its fee, its anchor and 546 sat per member as #508, is excluded from this bound), and pays the host nothing.
- MUST, under design 2, refuse (reason 9) a proposal in which the leaf kickoff's output into the leaf transaction (the one shared output on its path that has no payout, 3.1) can be spent by any script path: it MUST be a P2TR output whose key is the BIP 86 key (no script tree) of the MuSig2 aggregate of the leaf's signers, the host and the member, so that only the leaf's signers together can spend it. More generally it MUST refuse a design-2 tree in which any shared output carries a path the host can use alone, with or without a time lock (the INTERIM timeout leaf of 3.2, a relative delay, or a hash and the host's signature alone), except the spare-liquidity output's relative delay (3.1); that leaf is allowed only in an INTERIM factory, which holds no balance (1.2). The check is made on the bytes, not inferred from the builder's version, and it is part of the zero-balance gate (`safety-rule.md` C5, C8 and 12).
- MUST refuse a proposal whose E fails `messages.md` record 24's design-2 bounds (E > T + X + 6, T its counted tip; and E no later than the frozen terms' lifetime and wind-down allow, after the member's funding deadline F and the placement below). The placement rule of 4.4, as a lower limit, binds the host (H6), not the member.
- MUST NOT send its funding acknowledgement (`round_ack`, H1) under design 2 until it holds every payout of its payout path, the distribution transaction and the tree transactions of its path (the leaf transaction included, 3.1) **fully signed**, has verified each against the transactions it built, and has journaled them and written them to the bundle, and its channel engine reports commitment 0 stored for its own channel (`safety-rule.md` 4.3). A missing or invalid payout message is handled as C-4: no acknowledgement, the creation is abandoned on the member's side, and the host cannot fund without it.
- MUST refuse an INTERIM-profile proposal that carries a payout, and a design-2 proposal that lacks the distribution transaction or any payout of its payout path (`safety-rule.md` 12 value 1; fix round 1, revd2sb L1: it keyed the refusal on the slice).
- MUST keep every payout on its payout path, fully signed, in its journal and in the bundle (6.6), and MUST NOT treat a payout as owed to the host.

### 3.4 The payout script (decision taken 2026-11-17, pending the owner's confirmation)

Every payout and the distribution transaction pay each member to a **payout script the member names**, taken from the member's own on-chain wallet's BIP 86 receive chain, m/86'/coin'/0'/0/i (coin 1 on signet and test networks, 0 on mainnet). A restored wallet finds those outputs by the wallet's normal gap-limit scan of that chain; no old factory key, epoch or lobby index is ever needed, and `safety-rule.md` R3 ("a restored node never derives a key it may have used before") stands unchanged.

The member (writer):
- MUST take, for each seat it opens in a lobby, one index i of its receive chain, used by every attempt of that lobby under that seat, journaled before the first `ready` carrying it (`journal.md` record `payout_index`). The indexes ever taken this way are the wallet's **payout pool**. It MUST take the lowest free index of the pool, and a new index of the receive chain only when none is free. It MUST NOT give a pool index to an invoice or an address request, or to two seats at once; the `payout_index` record and the on-chain wallet's receive counter are saved in one batch, so a crash cannot hand one index to both. A later join of the same lobby is a new seat and takes an index of its own; the member MUST NOT join a lobby again while a closed seat of it is still followed under the watch budget (`safety-rule.md` C7), so a lobby holds at most one closed seat's index. A lobby dropped under the watch budget is no longer followed: its attempts are archived in the drop's write (`journal.md` record `exposure_archived`), and the person may join it again.
- MUST handle a **duplicate claim** (reason 130: the host refuses its `ready` because another seat of the lobby already sent the same script, `lobby_status` reason 130, `messages.md` 6.4; or a proposal carries its script for another member) by where that script has been seen. It knows this from its own records: a script is seen by the host of every lobby whose `ready` carried it, and by the participants of every proposal that carried it (`payout_index` and `slot_opened` records, kept while the index can be reused, `journal.md` 13 point 2). When that history is incomplete for any reason, it treats the claim as seen by someone else (a retirement), never as a host fault.
  - **Seen only in lobbies of this same host key** (a fresh index, or one used before only with this host): nobody but this host can have sent it first, so the claim is a host fault at once. The member leaves the lobby (`leave` reason 3), retires nothing, raises `host_fault_payout_script` (`local-api.md` 11.4), and adds the host key to its conditions' `hosts_avoided`, so it joins no further lobby of that host key.
  - **Seen by someone else** (a participant of another host's proposal, or another host): the member **retires** that index for good (it never returns to the pool) and the seat takes a fresh index of the receive chain, never sent to anyone, journaled before the next `ready` (`journal.md` record `payout_index`, field 8). Leaving and joining again therefore never repeats the refusal. A later claim on the fresh index is the first case.
  - **At most 2 retirements per host key.** A third claim in lobbies of a host key that already caused 2 is treated as the first case (leave, attention, the host key avoided).
- MUST count its **outstanding retired indexes**, those above the highest index recorded in the guard as passed (below), and MUST NOT ready in a new lobby while they number R = 2 × `max_joined` (16 with D22) or more; it tells the person (`payout_scripts_claimed`). Any later use of a higher index on chain clears the count. The person can also clear it without coins (`POST /api/v1/payout-indexes/clear`, `local-api.md` 14.2): the wallet then saves the highest payout index it has handed out in the guard's field `payout_high` and in record `payout_claims_cleared` (`journal.md` 8.3, 9), counts the retired indexes as passed, and tells the person how far a restore from the 24 words alone, without the guard or an export, must scan: up to that index plus 20 + 2P + R + 2S (S: 3.4, INTERIM). Wherever the interface asks the person to keep the 24 words or an export, it shows `words_only_scan` while that exceeds the default scan (`local-api.md` 11.4). **Accepted liveness costs** (reviews of #138): several host keys of one operator can each cause their 2 retirements, so the count can reach R again, and each clearing raises `payout_high` and `words_only_scan`, which a restore from the words alone must then use (a restore with the guard or an export needs nothing from the person); and an honest host whose correct claim falls in the first case is left and avoided, which costs that host's lobbies only. Each retirement needs a script seen by someone other than the claiming host and costs the claimer a seat in a lobby the member chose to join; with 2 per host key and the cap R, the retired indexes stay inside the restore gap below.
- MUST treat an index as free again only when its seat is closed (`safety-rule.md` C7, "Closed seat") and one of these holds:
  - no partial signature was ever released under that seat, in any attempt: no transaction the member signed can pay that script, so the index is free at once (a lobby cancelled after the ready check, a seat the host removed, a lobby the person left, a failed nonce step);
  - every attempt in which a partial signature was released is Dead, or funded but not live for the member (`safety-rule.md` section 2);
  - the member stopped following the lobby under C7's watch budget (it left the lobby, C7). A late funding then pays the same script as a later lobby's factory, which links the two but loses nothing.
  While the seat is open the index stays taken, Dead attempts or not, because the host's next attempt uses the same script (`messages.md` 6.4); otherwise two factories could pay one script. The freeing rules above can still let two factories pay one script, privacy only: a dropped lobby funded late, and a funded-not-live attempt, whose factory can still pay the script at E.
  A freed index may have been seen by others (in a `ready` or a proposal). Reusing it is safe for money; the only harm is a duplicate claim by someone who saw it, which the retirement rule above answers.
- MUST send the script as the record `payout_script` of its contribution in the creation round (in its `ready`, beside its contribution key; `messages.md` 6.4 record 64): exactly 34 bytes, `51 20` followed by the 32-byte x-only output key of BIP 86 at index i (P2TR, key path only). Any other length or form is not allowed.
- SHOULD use the same script for its sweeps of that factory's other outputs (6.3 step 7).

The host (writer of the proposal) MUST carry each member's `payout_script` unchanged in the proposal (one per member, in member order) and MUST build the distribution transaction and every payout paying each member to it. The reader's C1 rebuild uses the scripts from the proposal; each member MUST refuse unless the script carried for itself equals the one it sent, and refuse any `payout_script` that is not 34 bytes of the form above.

**How many indexes can be unused at once.** Every pool index that is not free is held by one of: an open seat (at most `max_joined` lobbies at once, `local-api.md` 14.4, D22); the one closed seat of a lobby the member still follows under the watch budget (at most 24, `safety-rule.md` C7; no rejoin while it is followed, except that a lobby dropped under the watch budget is no longer followed once its Abandoned attempts are archived: at most 16 are; a lobby with more is not archived, and its join waits until they are Dead); or a factory that is live, or funded and not yet paid (at most F_open, the most factories the wallet allows open at once, `MULTI-FACTORY.md`). A free index is reused before any new one is taken. So the pool's unused indexes number at most **P = F_open + `max_joined` + 24**, and the retired indexes not yet passed by a used one at most **R = 2 × `max_joined`**, whatever any host does [R]: a host that makes lobbies end after partial signatures holds an index only while the member follows that lobby, and the watch budget drops the oldest Abandoned lobby, freeing its index, before it follows a 25th; a lobby that ends before any partial signature frees its index at once; the 16-attempt limit and the funding and unfinished deadlines bound each followed lobby (C7).

**One allocator.** Payout indexes are taken from the wallet's receive mark (`storage-encryption.md` 10.5), the single allocator of the receive chain, which `POST /api/v1/wallet/address` also uses: the mark is raised and kept before the `payout_index` record is journaled, and after a lost mark or a restore the next index is above the highest of every index found holding or having held a coin by a read with the gap limit, every payout index recorded in the journal, and the guard's `payout_high`. The host's sweep destinations (6.8, `exit_destination`) are taken from the same mark; an index handed back unpaid (`exit_dest_returned`) is reused only by a later sweep destination, never by `POST /api/v1/wallet/address` or a payout index (6.8).

**How many recovery indexes can be unused at once (INTERIM).** Let **S** be the host's exit slot count (6.8, "Slots"). A recovery index is unused while its recovery has not ended (at most one per slot) or after it was handed back and before a later recovery takes it again; a new take reuses a handed-back index first. So at most S recovery indexes are unused at any time. A restore from an older journal forgets the hand-backs and the takes made after that journal, so up to S old unused indexes can sit below up to S new ones, by the same reasoning that doubles P below. **Residual, not counted in 2S:** a crash after the mark is raised and before the `exit_destination` batch is durable leaves one index never used, as for a payout index; one per crash at that exact point (open point 40).

**Finding them after a restore.** The payout indexes stay unused on chain until E, so a wallet with open factories leaves runs of unused indexes, each at most 20 (ordinary addresses) + P + R long. The guard (`safety-rule.md` R6, `journal.md` 8.3) carries `payout_high`, the highest payout index ever handed out, saved in the same batch as every `payout_index` record; a restored wallet that has the guard or an export scans at least up to `payout_high` + 20 + 2P + R + 2S. Without either (the 24 words alone), a restore from a backup older than the newest payout allocation does not know the indexes taken after the backup: those of them that end burned (their lobbies Dead or dropped, never paid) stay unused below the restored wallet's counter, which can put another P beside a current run. So a restored wallet MUST scan its receive chain with a gap limit of **20 + 2P + R + 2S** (P and R computed with its own `max_joined` and F_open, S its exit slot count; the 2S term is INTERIM and goes with the host's timeout sweep at #508), and MUST keep that limit while any factory may still pay or any recovery may still sweep. A wallet restored several times, each time from a backup older than its newest allocation, can in theory leave longer runs; a restore with the guard or an export avoids this through `payout_high` (open point 32). The member's output on a host's commitment needs the same property from `channel.md` (CH-16).

**Rationale for 3.4.** A payout to the factory key (as #508 builds it) is spendable after a restore only by deriving a key of an earlier restore epoch, which R3 forbids and which a restored wallet cannot even find, since epochs are random (R2). An address from the wallet's own receive chain is found by the scan every wallet already does, and 34 bytes keeps P(r)'s size assumption (5.9). Gazpacho builds its payouts itself (`docs/design-2026-12/DESIGN-2-BUILD.md` 2.4), paying the payout script; open point 5 is closed for Gazpacho and stays a request upstream (S2, 2026-12-08; it said "until it does, Gazpacho cannot sign #508's payouts as they are"). Upstream accepting a caller's payout script per member, as it already accepts a caller's channel script (`factory_set_leaf_channel_spk`), would let a later pin build the same bytes.

**Rationale.** Design 2 puts the cost of the end date on the party that has coins and gains from service, the host (topic 1143 post 26 [S]: "we can instead have the signatories sign an `nLockTime`d transaction that sends the funds to the clients"). A member that checks every payout it needs at signing can later be paid without the host, with nothing to sign. Releasing payouts only after the host holds its first co-signed commitment means a member can never hold a payout for a channel the host cannot close; otherwise the host could be made to lose capacity it never had a chance to recover.

## 4. Deadlines

### 4.1 The end height and when a payout is valid

A payout with lock time E is final in block E + 1 and later (`IsFinalTx`: a height lock time is final when it is below the block's height) [S: Core]. A node accepts it into its mempool once the tip is E. So:

```
payout_first_block = E + 1          (broadcast from tip E)
```

There is one date for the whole tree [PR]. Section 4.5 keeps the INTERIM heights.

### 4.2 The path and its length

n = d + 3 transactions: d fixed kickoffs, the leaf kickoff, the leaf transaction, the commitment [X2]. In T1: at 3 members depths 1, 2, 2; at 4 all 2; at 5 to 7 a mix of 1 and 2; at 8 all 2; at 9 to 15 a mix of 2 and 3; at 16 all 3 [X2]. Signed sizes: a kickoff with k outputs and its anchor is 81 + 43·k vbytes (167 for two outputs, 253 for four, 124 for the leaf kickoff); each pays the terms' rate for its own size: 13, 17 and 26 sat at 0.1 sat/vB [X2]. A payout with one member output is 124 vbytes (496 weight units) with a 64-byte signature (`SIGHASH_DEFAULT`), a key-path input, one P2TR member output and one P2A, and 125 vbytes with a 65-byte signature; it pays 13 sat at 0.1 sat/vB [R; review recompute]; the distribution transaction is 81 + 43·m vbytes for m members [R], which stays under TRUC's 10,000-vbyte parent limit up to m = 230, the import's limit [R; C at `50f7fa13`: `factory.h:858-864`].

Under TRUC a transaction may have one unconfirmed parent and one unconfirmed child of at most 1,000 vbytes [S: BIP 431]. A level's fee child takes the parent's only child slot, so **each level must confirm before the next is sent: an exit takes at least one block per missing step**, plus burial of the last. Payouts on one path spend different outputs and can all be sent in the same block, each with its own child, once their parents are confirmed.

### 4.3 The constants

| Name | Signet | Meaning | Mainnet |
|---|---|---|---|
| **B** | 3 | Burial depth counted before a competing claim opens | Open (proposed 6) |
| **A** | 6 [M] | Confirmation allowance per transaction: one block, plus time to notice, rebroadcast and climb two fee steps. Measured by S2 | Open |
| **M_safe** | 6 | General margin: a restart, a slow save, a repeated broadcast | Open |
| **M_lag** | 2 [M] | Chain-view lag | 2 |
| **M_spike** | 6 [M] | Blocks a fee spike may outlast the allowance. Signet cannot produce one | Open (proposed 144) |
| **M** | 14 | M_safe + M_lag + M_spike (member side) | — |
| **M_host** | 8 | M_safe + M_lag (the host holds fee coins, H7) | Open |
| **W** | 144, minimum | The member's revocation window for the host's commitments (CH-4): a channel term with the member's own minimum in its conditions. Arithmetic floor B + A + M + 1 = 24 on signet; proposed 144 so that the watch interval is 121 blocks (about 20 hours) | Proposed at least 2,016 (two weeks); open point 21 |
| **Watch interval** | W − B − A − M | The longest time the wallet and every watcher holding its penalty file may all be off: 121 blocks with W = 144 on signet | W − B − A − M |
| S_spare | 144 | The spare liquidity's relative delay: a proposal parameter (the import's `l_stock_csv`, default 144 [C]); every formula uses the proposal's value | From the proposal |
| **F** | 36 | The member's funding deadline: blocks after the tip at its `round_ack` by which the funding must be buried (`safety-rule.md` 12 value 4). The host's placement takes E_wd as tip + F + lifetime + wind-down (4.4) | Open |
| `PAY_STOP` | 6 (= A) | No new payment within this of the date that stops payments | = A |
| `BLOCK_FAST_S` | 300 s | Clock floor of the tip estimate (4.6) | 300 s |
| `GRACE_S` | 1,800 s | Wait for the view after a start or wake (4.6) | 1,800 s |
| `WARN_LEAD` | 36 | Heads-up before a date | Proposed 432 |
| `OPEN_MARGIN` | 36 | `open_app_by` lead | Proposed 144 |
| `HOST_SILENT_OFFER` | 1,008 | Host silence before the wallet offers leaving early (6.1) | 1,008, proposed |
| `HOST_SILENT_WD` | 36 | Host silence during the wind-down before the same offer | 36, proposed |
| `CLIMB` | 2 | Blocks between fee steps of one child | 1 near a deadline, else 2 |
| **M_locked** | 0 | INTERIM factories only; they hold no balance (S1, 2026-12-08). Extra lead for the locked watcher (4.5). **Replaced by** nothing: under design 2 the watcher has no lead date for the balance, only the payment and penalty dates, which carry M | Proposed n·A |

Every value except S_spare (a proposal parameter) is **proposed, owner to confirm**. The values in force for a factory are copied into its `exit_plan` when it goes live and never loosened for that factory.

### 4.4 Design-2 formulas

All heights. n_host(m) is the number of transactions the host must still get confirmed to force member m out: m's missing tree steps plus the host's commitment (at most d + 3).

```
payout_first_block       = E + 1
host_last_safe(m)        = E − (B − 1)                            the host's commitment for m buried by tip E
host_spare_by(m)         = E − (B − 1) − S_spare − (n_tree(m) + 1)·A − M_host
                                                                    n_tree(m): m's missing tree steps (at most d + 2);
                                                                    S_spare: the proposal's spare-liquidity delay (the
                                                                    import's l_stock_csv, 144 by default); the + 1 is the
                                                                    spare sweep's own confirmation allowance. The host
                                                                    starts forcing m out here (H6)
host_force_by(m)         = E − (B − 1) − n_host(m)·A − M_host      the last start that still recovers the balance
                                                                    (the spare liquidity is then lost to m at E)
host_stop_credit(m)      = host_force_by(m) − PAY_STOP              no new payment toward m after it
placement (signing)      E − E_wd ≥ (B − 1) + S_spare + (D + 3)·A + M_host
                                                                    forcing can start at host_spare_by after the wind-down
                                                                    (host rule H6; E_wd = tip + F + lifetime + wind-down at
                                                                    proposal, the real confirmation height at funding)
move_by(m)               ≤ host_spare_by(m) − (route allowance)     a move must settle before the host starts forcing
```

With the signet constants and S_spare = 144, whole path missing [R; vectors owed, open point 15]. Started at `host_spare_by`, the leaf transaction is confirmed by E − 160 at d = 3, the spare sweep is valid from E − 16 and confirmed by E − 10, leaving (B − 1) + M_host = 10 blocks before the payout can be mined in block E + 1:

| d | `host_spare_by` (forcing starts) | `host_force_by` (last start) | `host_stop_credit` | Placement E − E_wd, D = d |
|---|---|---|---|---|
| 1 | E − 178 | E − 34 | E − 40 | 178 |
| 2 | E − 184 | E − 40 | E − 46 | 184 |
| 3 | E − 190 | E − 46 | E − 52 | 190 |

#508 states a shorter rule, "`--cltv-timeout >= EXPIRED + exit time + 6`" [PR], which leaves no room for the spare-liquidity delay.

**Decision (taken 2026-11-17 on the review's recommended option, pending the owner's confirmation): E is placed at least `host_spare_by` after the wind-down, and forcing starts at `host_spare_by`.** The host may then force every silent member out from E_wd and still have each leaf transaction confirmed S_spare blocks, plus one allowance for the sweep and the margins, before E + 1, so it sweeps the spare liquidity before the spare-liquidity payout is valid, and a forced member never receives its leaf's spare liquidity. **Rationale.** The alternative, letting E sit only the forced-exit time after the wind-down (46 blocks at D = 3), means every member the host forces out also collects its leaf's spare liquidity at E (in T1 100,000 sat less P(r) per leaf). One silent member that blocks the friendly close then forces the host to force out every member, and each of them gains its spare by going silent or being forced: the protocol would pay members for silence and double the free-seat cost (open point 7). The cost of the decision is a longer life for the host's capital: about 144 more blocks on signet (190 against 46 at D = 3), proportionally less at mainnet's longer wind-down.

**The member has no end-date deadline for its balance, but it has a watch interval.** After E every shared output still unspent on its path has a payout; the other transactions that can spend those outputs are the pre-signed tree transactions (which lead to further payouts below), the host's **current** co-signed commitment (which pays the member its balance) and **any revoked host commitment** (which pays the host what it had in that older state). A revoked one can appear at any time, before or after E, and only the penalty answers it (O-1). So the member's balance is not lost to the end date, but it is lost if nothing holding its penalty file runs within the watch interval after a revoked host commitment confirms [R]. What remains for the member is unchanged Lightning, plus that interval:

```
accept an incoming payment only if  h ≥ tip + (n + 1)·A + (B − 1) + M   and  tip < payments_stop_at
go_on_chain_by(h)       = h − (B − 1) − (n + 1)·A − M          once its secret is released and the host has not removed it
min_final_cltv_delta    ≥ (n + 1)·A + (B − 1) + M
penalty_send_by         = c + W − B − A − M                      for a revoked host commitment confirmed at height c
second_stage_unlock_by  = s + W − B − A − M                      for a host second-stage transaction confirmed at s;
                                                                    two-stage payment outputs with fixed txids (CH-OP-2,
                                                                    option C, tentative owner decision 2026-12-07): the
                                                                    second-stage penalty is pre-signed, so this is its send-by
                                                                    date and needs an unlock only when that penalty is not held
unlock_by (design 2)    = min over the deadline-bound actions:   go_on_chain_by(h) of each released, unremoved incoming payment;
                                                                    the date of each exit step that needs the key; penalty_send_by of a
                                                                    revoked host commitment whose top held rung is below the needed rate;
                                                                    second_stage_unlock_by(s) with no penalty held. null when none.
                                                                    The watcher reads it from bundle item B10 and B6 (2026-12-11,
                                                                    local-api.md 4.10 IL-8); the INTERIM unlock_by of 4.5 is not used
watch_interval          = W − B − A − M                          the wallet or a watcher holding the penalty file runs at least once per interval,
                                                                    until the channel output is spent by a payout or a current commitment;
                                                                    once it finds a revoked host commitment it keeps running,
                                                                    rebroadcasting and climbing the penalty ladder, until the penalty is buried
```

Under design 2 the member needs no stop date of its own: the acceptance rule above and the host's `host_stop_credit(m)` bound payments, and a channel output still unspent at E pays the member everything, payments in flight included. INTERIM: `payments_stop_at = leave_by − PAY_STOP`.

In T1 at d = 2 the payment allowance is 52 blocks [X4]. The `+ 1` is the claim on the commitment's payment output. These hold under both rule sets; draft 2's text on outgoing payments, coinless members (`UNPROTECTED_MAX`) and second-stage penalties is unchanged (`docs/specs-history/exit-d2.md` 4.4).

**Requirements.** The host MUST compute `host_spare_by(m)`, `host_force_by(m)` and `host_stop_credit(m)` for every member from its own constants and the member's held depth, and MUST NOT offer m a payment after `host_stop_credit(m)` unless m has been moved. The member's wallet MUST refuse a proposal that fails `messages.md` record 24's design-2 bounds (3.3), MUST compute the payment and penalty dates above, MUST refuse a channel whose W is below its own minimum, and MUST tell the person the watch interval: the longest the wallet and every watcher may all be off. The wallet MUST NOT start an exit merely because E is near.

**Rationale.** Design 2 turns the end date into the host's deadline: "If the blockheight approaches the `nLockTime` of the tree, the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds still locked in that part of the sub-tree" (topic 1143 post 26 [S]). The placement rule gives the host room to do that after the wind-down, including the spare liquidity's delay and the sweep's own allowance, so moving members in the wind-down and forcing the rest do not overlap and forcing costs the host only fees. The watch interval exists because H19 gives the host a commitment of its own: every revoked one is a valid spend for ever, and only a penalty answers it. The payment rules stay because a host's forced exit can put an unsettled payment on chain before E, and Lightning's own deadlines then apply.

### 4.5 INTERIM formulas (the current import)

[MILESTONE-ONLY] MT-08, INTERIM trees (design 1's host-only timeouts). Here: 4.5's INTERIM formulas, H17 and M_locked. Real 1.0: none; design 2 only (already the first milestone's money-holding design). Designed: `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4.

**INTERIM factories only; they hold no balance** (`safety-rule.md` H17 and section 12; S1, 2026-12-08). The text below is unchanged; where it says "at the re-import of #508", read "by design 2 as 1.2 builds it".

**Replaced by** 4.4 at the re-import of #508. They are draft 2's, and they hold for the trees of `e6573950` and `50f7fa13`. **H_leaf = E − 10·d** (settled): a fixed kickoff at depth j times out at E − 5·(2j − 1), the leaf kickoff at E − 5·(2d − 1), the leaf transaction's input and the channel output at E − 10·d [C at `50f7fa13`: `src/factory.c:1803`, `:2053-2070`, `:1630-1633`]; it is the smallest timeout on the path.

```
H_leaf             = E − 10·d
last_safe_confirm  = H_leaf − (B − 1)
leave_by           = last_safe_confirm − n·A − M            n = steps still missing
step_due(i)        = last_safe_confirm − (n − i)·A − M
leave_by_locked    = leave_by − M_locked
unlock_commit      = last_safe_confirm − A − M               watcher running and no tree step late
                   = leave_by                                otherwise
unlock_by          = min(unlock_commit, go_on_chain_by(h), second_stage_unlock_by(s))
payments_stop_at   = leave_by − PAY_STOP
open_app_by        = min(leave_by, safe_absence_date) − OPEN_MARGIN
host_force_by      = last_safe_confirm − n_host·A − M_host  (H17)
```

T1 at the signet constants [X3]:

| d | H_leaf | `leave_by` | Commitment due | INTERIM `host_force_by`, whole path missing |
|---|---|---|---|---|
| 1 | E − 10 | E − 50 | E − 26 | E − 44 [R] |
| 2 | E − 20 | E − 66 | E − 36 | E − 60 |
| 3 | E − 30 | E − 82 | E − 46 | E − 76 [R] |

The INTERIM `host_force_by` falls M − M_host = 6 blocks after the member's `leave_by` at every depth (E − 44 against E − 50, E − 60 against E − 66, E − 76 against E − 82), so a running member leaves first; draft 3 as first published had E − 54 and E − 66 at d = 1 and 3, computed with H_leaf fixed at E − 20 (review of PR #48, M4). No host date falls before the member's `leave_by` [R]. T1's 36-block wind-down is shorter than these leads, so under INTERIM rules a member with a balance starts leaving before the move window opens. That is acceptable only because INTERIM factories owe nothing (zero-balance gate, 1.2; open point 1). Under design 2 the member's `leave_by` disappears and the wind-down needs only to fit moves before `host_force_by`.

**Requirements (INTERIM).** While its slice runs under INTERIM rules, the member's wallet MUST start leaving alone by `leave_by` for every channel with something to take out (6.1), MUST compute `unlock_by` for the locked page, and the host MUST follow H17. A member MUST be told, in its own words, that its balance is not protected while the wallet is off (`local-api.md`).

**Rationale.** In the current import the host can take a channel output alone from H_leaf + 1. Until that path is removed, the only protections are the member's own exit and an honest host's policy, so the dates that drive them must stay exact.

### 4.6 The tip estimate and the chain view

Unchanged from draft 2 4.5, under both rule sets. The engines judge every deadline by

```
T_dl = max( T_view,  T_a + ⌊ (now − t_a) / BLOCK_FAST_S ⌋ )
```

where T_view is the highest **counted** tip (agreed by a second right-network server, or with checked headers) and (T_a, t_a) is the highest counted tip with the earlier of when it was first seen and its header's timestamp. The estimate advances with the clock when no new block is counted, so hidden blocks, silent servers and a chosen offline period make actions start early, never late. A claim by one server without checked headers is not counted. A burial (C11, C4(d), every exit step and payout) counts only when the transaction is proven in a block (its bytes, the block's header with its proof of work, a Merkle branch to that header's root, the coinbase pinning the depth) with B linked, checked headers above it, and either servers of two different operators agree or the member's own node answers. A server counts toward the two only if it comes from the wallet's shipped list or was entered by the user, and its operator is the one named there; a server, or an operator name, that the host supplied, suggested or is listed as running never counts, and neither does a label a server gives itself. On mainnet the headers must also meet an expected-difficulty rule (retargeting or shipped checkpoints). On test networks the work is nominal, so depth rests on the operators (`docs/notes/chain-port.md`). This is required before any member holds a balance. For `GRACE_S` after a start, a wake or a reconnection, a trigger fired by the clock term alone waits for the view. Progress (a step `confirmed`, `buried`) is recorded only from the trusted view. The full case analysis (hiding servers, stale agreement, a lone liar after a long sleep, natural gaps) is draft 2's section 4.5 and vector X5.

Under design 2 the estimate matters less for the member: its only hard dates are payment and penalty dates. A clock-floor overshoot can at worst make it publish payouts a few blocks before E + 1, where they are refused as not final and simply rebroadcast.

**Requirements.** Both programs MUST judge every date of section 4 by T_dl, never by one server. A reader MUST NOT count a tip that one server claims without checked headers. A reader MUST NOT count toward the two operators a server, or an operator name, that came from the host. A writer of a payout broadcast MUST rebroadcast every block until it confirms, whatever earlier refusals said.

**Rationale.** A deadline judged by a view the adversary controls is not a deadline. Erring early costs a few blocks of fees or a refused broadcast; erring late costs money.

## 5. Fees at exit: what is enforced and what is assumed

### 5.1 The principle

- Every tree transaction and every payout is **pre-signed at the agreed tree fee rate** for its own exact size: at least 0.1 sat/vB, chosen by the host and paid by the host from the funding (5.9). The rate is a term (`round_propose` record 30, sat/kvB; default 100, that is 0.1 sat/vB; a member refuses unless it equals the frozen terms' rate and is under its own ceiling) [PR #46]. **No fee rate is a constant in code.**
- Every such transaction carries a **keyless 240-sat P2A anchor** as its last output.
- **The beneficiary pays the real fee at exit**, by a child on the anchor (or, for a payout, a child spending its own output), sent as a TRUC one-parent-one-child package with `submitpackage` where a server refuses the parent alone.
- **No reserve.** A member holds no coins for fees (owner decision 6). The 240-sat anchor of each step is funded by the host at funding, inside R(root), and so is every pre-signed fee, at whatever rate the host chose (5.9).

Who benefits, and so pays:

| Transaction | Beneficiary, pays the fee |
|---|---|
| A member's path when it leaves alone | The member |
| A member's path and the host's commitment in a forced exit (H-1) | The host |
| Payouts and the distribution transaction | The members paid by them (each member bumps its own; one bump confirms the shared payout for everyone under it) |
| Friendly close, rotation close | The host (it recovers or redeploys its capital early; members could wait for E). Paid from the host's share |
| Penalty | The member, from the swept value |
| Spend-back of the funding (C-5) | The host |
| Host's sweeps (spare liquidity, its own outputs) | The host |

**The fee source for the member's channel claims** (SL2-A5e, 2026-12-08; decision S2-D15; register row 186). For its own commitment, its HTLC transactions (HTLC-success) and its direct claims on the host's commitment, the member's wallet pays:
1. first through the **anchor-only children**, pre-signed at every update (`channel.md` 4.4, 5.3): no coin, no key, so a locked watcher can send them;
2. then from **wallet coins**, in row 186's order across all its factories: penalty, then payment claim, then payout, then exit step. **One coin per concurrent child**: a coin in one unconfirmed child is never offered to another, since TRUC lets each parent have one child and a coin spent twice makes one child invalid. A penalty itself takes no coin (CH-17); its place first in the order means that while a penalty is unconfirmed, no coin is spent on a later claim that would leave less for the unlocked member's own-output bump (5.4, P1);
3. a member **with no coin** keeps P-1's cap: its released-but-unremoved payments count toward `UNPROTECTED_MAX` (`channel.md` 7.3 L6, L7 (a)). The cap is permanent, not a stop-gap: a coinless member can confirm a claim only at the anchor-only rate.

How many coins the wallet should hold before joining another factory is `terms.md` 9's join check (row 186, SL2-A5f).

### 5.2 The anchor-only child

For every step with an anchor the program builds once, at plan time:

```
version   = 3 (the parent's; BIP 431 requires a TRUC parent's child to be TRUC)
input     = the parent's anchor outpoint, empty scriptSig, nSequence 0xFFFFFFFD, no witness
output    = 0 sat, script 6a 03 00 00 00 (OP_RETURN, three zero bytes)
lock time = 0
```

It is 65 bytes and pays its whole input, 240 sat, as fee: a package rate of about 0.84 to 1.34 sat/vB over T1's tree transactions [X6], about 1.34 sat/vB over a one-member payout [R]. The same bytes for every member, so siblings publishing a shared level or a shared payout send the same child. It needs no key and no coin, so a locked watcher can send it.

### 5.3 A wallet-funded child, and a child on the payout's own output

When a step needs more than the anchor-only rate, the exit engine builds a child spending the anchor and the member's own coins (153 vbytes with one P2TR coin [X7]) at `child_fee = ⌈ r · (V_p + V_child) / 1000 ⌉ − f_p`, where r is the estimate for the blocks left before the step's date. It replaces the child already there and MUST meet: (a) at least the replaced child's fee plus the incremental relay fee on its own size; (b) its own rate above the replaced child's; (c) the package rate above the replaced package's [S: Core; hand-off F1, F2, F14]. The first wallet child must pay at least 565 sat on T1's leaf transaction [X7].

**A payout can be bumped from its own output** (topic 1143 post 26 [S]: "they can trivially fee-bump this alternate timeout transaction"): a child spending the member's output of the payout, signed with the member's key, needs no other coin. It is the normal bump for a coinless member under design 2. It needs an unlocked wallet. Under TRUC it competes with any child already on the anchor, and must evict it by paying more (sibling eviction, BIP 431 [S]).

### 5.4 Re-bump rules

Unchanged from draft 2 6.4: rebroadcast every block; replace the child after `CLIMB` blocks unconfirmed when below the estimate or within A/2 of the step's date, at max(estimate, 1.25 × previous); within A/2 of the date `CLIMB` is 1; never above the fee budget (default 25% of the expected recovered amount, 90% once late; open point 8); never replace a pre-signed transaction; a foreign child on an anchor is left alone if it confirms the step in time, else out-paid, or shown as `exit_step_held_back`. Under design 2 a payout has no deadline for the member: its budget clause uses "late" only when a payment or penalty date depends on it, otherwise the wallet waits for cheap blocks.

**Penalties bump only by replacement** (CH-17; penalty check T7, proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed). A penalty (O-1 for the member, O-2 for the host) MUST NOT carry a keyless pay-to-anchor output or any output another party can spend, and MUST NOT be bumped by a child. Its fee comes from the value it sweeps, and it is bumped only by broadcasting the next rung of its pre-signed ladder (CH-5), each rung a replacement (full RBF: same inputs, higher fee and rate) of the one below. Each rung's absolute fee MUST exceed the rung below by at least the incremental relay fee times the rung's virtual size, and its rate MUST be higher (replacement rules 3 and 4, which Core 31 keeps). The sender rebroadcasts every block and moves up to each rung as soon as its relative lock (below) allows; its budget is the whole swept value, since the alternative is losing it. **Rungs are time-locked (2026-12-07, review of #145 M1).** Rung k of a ladder of R rungs MUST carry, on its one input, a BIP 68 relative lock (block-based, input `nSequence`, transaction version 2 or 3) of `lock_k = ⌊k · L / (R − 1)⌋` blocks, where `L = send_by_delta − ⌈A/2⌉` and `send_by_delta` is W − B − A − M (4.4); rung 0 has no lock, and a one-rung ladder has none. The lock counts from the confirmation of the transaction whose output the rung spends (the commitment, or the HTLC transaction for a second-stage ladder). So the honest schedule is enforced by consensus: whoever holds the ladder (the member's watcher, a tower, or a thief with the OS key store) can send rung k no earlier than its lock, and cannot jump to the top rung and give the swept value to miners at once. The top rung unlocks ⌈A/2⌉ blocks before the send-by date, where the old schedule climbed every block. A live rung signed by the unlocked member (P1) needs no lock. **Rationale for locks over other means:** a tower is not trusted to follow a schedule, and a schedule the tower merely promises cannot be checked; relative locks need no new key, keep every rung complete, and cost only that a fee spike early in the window cannot be met before the next rung unlocks. "Never replace a pre-signed transaction" above does not apply to penalty rungs, which are pre-signed precisely to replace each other. **Rationale.** Upstream's penalty is TRUC with an optional keyless anchor [C at `50f7fa13`: upstream `src/channel.c:1256-1290`, not imported]. A keyless anchor lets anyone take the penalty's only TRUC child slot with up to 1,000 vbytes, so every later rung must also out-pay that child (replacement rule 3). Without an anchor, the inputs of the `to_local` penalty and of every second-stage penalty have no other spender before their delay ends (the cheater's own paths wait `to_self_delay` [C: upstream `src/channel.c:2376`, `:2525`]), so the only race is against the delay, and replacement by the member alone answers it. **P5 (tentative owner decision 2026-12-07; option C).** Under two-stage payment outputs (CH-OP-2) a payment output of the commitment has another spender at once: the host's pre-signed HTLC transaction (with the payment's secret, or after its expiry). So each payment output has its own penalty (O-1 step 2), which may lose that race; if it does, the HTLC transaction's fixed txid is known, and the second-stage penalty, pre-signed at revocation against its output, has no other spender before that output's `to_self_delay` ends. Losing the first race costs the member the second-stage penalty's fee, and nothing of the payment itself: the HTLC transaction's anchor (CH-25) is funded by the host, and its fee is the host's child. The payment-output penalty (target 1 in `watchtower.md`) is therefore best effort; the second-stage penalty is the guarantee.

**P1 and P2 (tentative owner decision 2026-12-07; option C of the chain re-check).** **P1.** Penalties carry no anchor. A locked wallet, its watcher and a tower bump a penalty only by its pre-signed ladder. **When unlocked**, the member's wallet MAY also re-sign a rung live, at any rate, as a replacement under the same rules, and MAY bump a penalty by a child spending the penalty's own output. That output pays the member's `payout_script` (CH-OP-1), so only the member can spend it, and the child cannot be pinned by anyone else. Both MUST stay above the ladder: a live rung MUST out-pay the top pre-signed rung, and a child MUST spend only the top rung's output (or a live rung's). Otherwise the next pre-signed rung would have to out-pay the bumped rung and its child (replacement rule 3), would be refused, and the ladder held by the watcher or a tower would stall once the member locks or goes offline. Having bumped, the member keeps rebroadcasting its own transaction while running; if it falls out of mempools, the pre-signed rungs become valid again. "MUST NOT be bumped by a child" above applies to every party except the unlocked member spending that output. **P2.** P2A goes on tree, payout and commitment transactions, an anchor keyed to its broadcaster on HTLC transactions (CH-25), and no anchor on a penalty. This departs from owner decision 16h item 6 ("P2A anchors on everything a tower might publish") for penalties only: a keyless anchor on a penalty is the pin surface described above (the same conflict as X1 of `docs/DECISIONS-WITHOUT-OWNER.md`). A tower publishes only penalties and old-state responses (`watchtower.md`), and each pays its fee from the value it sweeps.

### 5.5 Pinning

Anyone can spend a keyless anchor first. On a TRUC parent the attacker's child is at most 1,000 vB; paying F ≥ **234 sat** in it defeats the fixed 240-sat anchor-only child, since 240 < F + ⌈0.1 · 65⌉ [X8]; a member with a coin out-pays it for at least 250 sat. Sibling eviction does not help a member without a coin. **This is a stated, unprotected gap** (`safety-rule.md` 11): a member without a coin confirms in calm conditions unless someone pays to stop it.

What changes under design 2: **the host has nothing to gain from stalling a member at the end date**, since a stalled payout is still valid later and the host's own commitment pays the member its balance; pinning becomes griefing at the attacker's cost, not a way to take funds [R]. Before E, a stalled leave-alone exit matters only for payment claims. Under INTERIM rules the host gains everything at H_leaf and could stall a coinless member for about 234 sat a step (draft 2 6.5).

**The free pin by the next pre-signed level** (review of PR #48, M5). With fees prepaid, anyone holding the tree (the host or any member) can broadcast the next pre-signed level as the one TRUC child of an unconfirmed step. It costs the attacker nothing (its fee is already in the funding), and it takes the child slot the member's anchor-only child needs. TRUC sibling eviction lets a new child replace it only by paying at least the occupant's fee plus the incremental relay fee on its own size [S: BIP 431; Core]: 65 sat on 65 bytes at Bitcoin Core 28.x's and 29.0's 1 sat/vB incremental fee, 7 sat at 29.1's 0.1 sat/vB. Members must expect 28.x and 29.0 servers (5.9), so the 240-sat anchor-only child evicts an occupant of V_occ vbytes at rate r only while V_occ · r + 65 ≤ 240, that is r ≤ 175 / V_occ sat/vB: about **1.047 sat/vB** for a 167-vB occupant (T1's two-output kickoffs and leaf transactions), 1.411 sat/vB for the 124-vB leaf kickoff. On servers that are all 29.1 or later the bound would be 233 / V_occ (1.395 and 1.879 sat/vB). Above it the occupant's fee is 334 sat at 2 sat/vB and 1,670 at 10 sat/vB, and a coinless member can neither attach a child nor evict the occupant while the market is above r. Before E that can make a payment claim miss its date (P-1); under INTERIM rules it could run past H_leaf. The 234-sat bound above does **not** hold for this pin: it is free. **Removed by nSequence = 1 in every design-2 factory**, the only kind that can hold a balance (owner decisions 1 and 3; `safety-rule.md` C8 nSequence row and the zero-balance gate of its section 12): no pre-signed transaction can be the child of an unconfirmed tree transaction. It remains only in INTERIM factories, where nobody is owed anything. A fresh child signed by a coalition on its own output remains, bounded by sibling eviction (test, 13).

Mitigations for the free pin, in order: (1) **nSequence = 1** on every tree transaction and every pre-signed transaction spending a tree output that someone other than the member can complete (`safety-rule.md` C8 nSequence row; owner decision 3). No multiple presigned fee rates; (2) **TRUC sibling eviction with a spare coin**: a wallet child spending the anchor and one coin, paying at least the occupant's fee plus 153 sat (incremental relay on 153 vbytes at 1 sat/vB; 16 sat on 29.1) and a better package rate; (3) the wallet's **spare-coin guidance**: while a factory without nSequence 1 on its tree transactions (INTERIM factories only, which hold no balance) has a tree rate above ⌊175,000 / V_occ⌋ sat/kvB (1,047 in T1), the wallet asks the person to keep one confirmed coin of at least ⌈V_occ · r⌉ + 450 sat (the occupant's fee, the incremental fee and the child's own weight) and shows `exit_needs_fee_coin` until it does.

Mitigations: the member's commitment is TRUC with a **member-keyed anchor** whose child is pre-signed at update time (CH-2), so nobody else can attach a child to it; a payout can be bumped from its own output (5.3), which only the member can spend; the strip names a held-back step.

### 5.6 The pre-signed ladder (locked watcher only)

**Withdrawn (SL2-A5e, 2026-12-08; decision S2-D18).** This section specified a pre-signed ladder of CPFP children for tree steps (rung 0 the anchor-only child, then 2 to 200 sat/vB, each spending a set-aside fee coin), and the same ladder for payouts under design 2. That is several pre-signed fee rates per transaction, which owner decision 3 (2026-12-03) forbids, and which the owner restated on 2026-12-07 with register row 193 ("No multiple pre-signed rates"; `docs/design-2026-12/EXIT-FEES.md` D1 and D2 rejected both ladders). Nothing builds it. What it was for is covered by row 193's principle: above R, whoever wants the coins out bumps through the P2A anchor with a live child (5.3), the host before E and the payee from its own payout from E. A locked watcher sends only the anchor-only child (5.2). The penalty ladders of CH-5 are a separate matter: the owner's question Q2 (`docs/SLICE-2-PLAN.md`; `channel.md` 10.3a).

### 5.7 Never replace the funding

The funding's txid is fixed before the round (H1). Replacing it by fee kills the signed tree, payouts included. **H16**: the host bumps a stuck funding only by a child on its speed-up handle, never by replacement, except the deliberate spend-back of C-5. The handle is a host-keyed P2TR output only the host can spend, so that nobody can pin it; on a version-2 funding it is the change, when the change can pay a child (owner decision 17c, P9; built on tentative owner decisions, 2026-12-07). `safety-rule.md` H16 has the setting (Auto, Always, Never) and the warning that never blocks. A funding with no change, and so no handle, is allowed. Members do not check the change or its absence (`safety-rule.md` C1). The member never bumps the funding. Not a keyless P2A: A keyless P2A on a version-2 funding would let anyone pin it with a large, low-fee child, griefing the host's bump and its deadline spend-back (review B of #108, M-1). A TRUC funding with a P2A is the alternative to consider before mainnet.

### 5.8 Enforced versus assumed

**Enforced** (by script, lock time and signatures, under design 2):

| What | By |
|---|---|
| No party alone spends the funding, a tree output or a channel output before E | Key-path-only outputs needing every signer [PR #508; C1] |
| No payout confirms before block E + 1 | Its lock time E [S: Core `IsFinalTx`] |
| A payout's amounts and recipients | Fixed at signing, checked by every member (3.3) |
| From E, every shared output still unspent can go to the members | The payouts, held by every member and by the host |
| The host's commitment pays the member its real balance | The member's co-signature on it (H19) |
| A revoked host commitment loses the channel to the member | The penalty, if the member answers within W (watching is assumed, below) |
| The host's spare liquidity is the host's only after 144 blocks of the leaf transaction | The relative delay |
| A fee child needs no key on an anchor | P2A [S: Core, from 28.0] |
| Every pre-signed fee and anchor is the host's; no member output pays one, and every payout pays its member at least its capacity | The amounts, fixed at signing and checked by every member (5.9; `safety-rule.md` C8) |

**Assumed** (not enforced; each is a risk the member or host carries):

| Assumption | Who bears it if it fails | Bound or mitigation |
|---|---|---|
| A transaction confirms in time: the host's forced exit before E | The host (the member is paid capacity instead) | H7 fee coins; `host_force_by` margins |
| A transaction confirms in time: a payment claim before h, a penalty before c + W | The member | The dates of 4.4; a coin in the wallet; the payment cap `UNPROTECTED_MAX` |
| A transaction confirms in time: INTERIM, the member's commitment before H_leaf | The member | `leave_by`; H17 (policy, not protection) |
| Fee spikes last no longer than M_spike | Whoever has a date | Anchors let the beneficiary pay; a coinless member is limited to the 240-sat child and, for a payout, a child on its own output |
| Pinning through a keyless anchor | The member without a coin | TRUC caps the attacker's child at 1,000 vB (about 234 sat to defeat the anchor-only child); member-keyed anchor on commitments; own-output bump on payouts |
| Package relay is available: a server accepts `submitpackage` (one parent, one child) for a parent below its floor | Every party | Today **only mempool.space offers a public package endpoint**; public Electrum servers offer none (`THREAT-MODEL.md` 2.4). Gazpacho runs its own signet node. The chain port needs `gz_chain_broadcast_package` (10.5). Bitcoin Core 29.1 or later relays 0.1 sat/vB alone [S: F1, F2], so in calm conditions a step needs no package; at a host-paid rate at or above a server's floor (1 sat/vB on Core 28.x and 29.0) neither does it there (5.9) |
| **The node policy the exit relies on** (S4, 2026-12-08): one-parent-one-child package RBF, so that a payout's package can replace the host's unconfirmed commitment at E (6.4), from Bitcoin Core 28.0; and a minimum relay rate of at most 100 sat/kvB for a transaction sent alone at R = 0.1 sat/vB, the default only from Core 29.1 (`-minrelaytxfee` on older nodes) | Every party | Gazpacho's own signet node runs 29.1 or later; a server that refuses below 1 sat/vB is sent the package of 5.2; one that refuses TRUC or P2A is unusable (5.9) |
| Miners do not censor; reorganisations are shallower than B | Every party | B; `safety-rule.md` 11 excludes both |
| The chain view is not a full eclipse | The member | 4.6's estimate; one broadcast-only route |
| The wallet, its locked watcher or a tower holding the penalty file runs at least once per watch interval (W − B − A − M blocks), before and after E, until the channel output is spent by a payout or a current commitment, and once it finds a revoked host commitment keeps running until the penalty is buried; and before each payment date | The member: a revoked host commitment not answered within W takes what the host held in that state, up to the whole channel (O-1) | W a long term (CH-4, open point 21); a tower holding only the penalty file (harmless in any copy, 6.6) |
| The wallet is never switched off, with no watcher or tower, for longer than the watch interval | The member | Stated to the person at joining and in the strip (10.2); `safety-rule.md` 11 |
| After a restore, the wallet still holds the penalty for every revoked host commitment: a copy of the penalty data the host does not control survived (the device's own penalty file, an export, a tower) | The member: a host that returns an old backup and then publishes a commitment revoked after it takes what it held in that state, up to the whole channel (6.7) | `safety-rule.md` R8: the host's copy is never presented as the only backup of the penalty data; option A requires an independent copy before any balance, option B warns until one exists (CH-20, owner to choose); the restored wallet treats a channel without the data as `at_risk` (6.7). Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed |

**Rationale.** The owner's fee position (`docs/handoff/2026-11-12-tree-fees.md` 4.4, 4.5) and design 2 fit together: pre-signed transactions carry only the minimum, so nobody overpays in calm times, and the party that gains pays the rest when it needs it. Saying plainly which properties are enforced and which are assumed is what lets a member and a reviewer judge the remaining risk; draft 2's "never a stall" was stronger than its sources.

### 5.9 The host-paid tree fee rate

Added 2026-11-16 from the owner's proposal: the host may pre-pay a higher fee on the pre-signed transactions, from its own coins, so that a step can be sent alone, without a fee package. Checked against the re-import of draft pull request #46 (branch `reimport-superscalar`, upstream `50f7fa13`) on the build server. **Not itself reviewed.**

**What the import does today.** No output of a tree transaction pays that transaction's fee. With member capacities the builder sizes the tree bottom-up: a leaf's outputs are the member's capacity and the host's spare liquidity, and every node's input is its outputs plus its own fee (the rate for its exact size) plus its anchor [C at `50f7fa13`: `src/factory.c:586-594`, `:1928-1984`]. The funding output must be exactly the root's requirement, or the builder refuses [C: `src/factory.c:2427-2437`], and the funding is the host's own coins (`safety-rule.md` C11). So **every pre-signed tree fee and anchor is already the host's, at any rate**: a higher rate makes the funding larger and no member output smaller. The rate is one field, `tree_fee_rate`, which Gazpacho's engine sets from record 30 [C at `50f7fa13`: `factory.h:379-386`, `:833-837`; Gazpacho glue on #46: `core/tree/include/gazpacho/tree.h:211`, `core/tree/include/gazpacho/tree_import.h:14`]; a rate whose fee cannot be paid is refused by the builder [C: `src/factory.c:2389-2394`]. Choosing a higher rate needs **no change to the imported code** and no adaptation beyond the term's value. Under the pin `e6573950` (top-down, one `fee_per_tx` on every transaction) the result is the same through `terms.md` 4.2: the host funds R(root), which grows with the fee, and every channel stays at least `channel_sat`.

**Where a fee could fall on a member: the payouts.** A design-2 payout (#508, not imported yet) pays its own fee at the tree rate and a 240-sat anchor out of the one output it spends [PR]. On the funding output and on tree outputs that output already holds the host's spare liquidity and every fee and anchor of the subtree below, far more than the payout needs (in T1 at 10 sat/vB, the 16-member distribution transaction is 769 vbytes and pays 7,690 sat out of a surplus above the capacities of more than 1,600,000 sat) [R]. On the leaf kickoff's output into the leaf transaction it holds the leaf transaction's fee and anchor, more than a one-member payout's (167 against 124 vbytes) [R]. On the **channel output** it holds only the capacity, so without a rule the payout pays the member its capacity less the payout's fee and anchor: 253 sat at 0.1 sat/vB, 365 at 1, 490 at 2, 865 at 5 and 1,490 at 10 sat/vB (125 vbytes, 4.2). A higher host-chosen rate alone would make open point 4 worse. On the **spare-liquidity output** the fee comes from the host's stock, which must leave the member an output above dust.

The host's prepaid tree fees in T1 (sizes as measured on regtest with #46: 167 vbytes for a two-output kickoff, 124 for the leaf kickoff, 167 for the leaf transaction; 81 + 43·k for a kickoff with k outputs, so 253 for the four-output root; each fee rounded up per transaction) [R; vectors owed, open point 15]:

| Members | Tree transactions | Total vbytes | D | Deepest path, tree transactions | Prepaid by the host at 0.1 / 1 / 2 / 5 / 10 sat/vB | Of it, on the deepest path |
|---|---|---|---|---|---|---|
| 3 | 8 | 1,207 | 2 | 625 vB | 124 / 1,207 / 2,414 / 6,035 / 12,070 | 64 / 625 / 1,250 / 3,125 / 6,250 |
| 4 | 11 | 1,665 | 2 | 625 vB | 171 / 1,665 / 3,330 / 8,325 / 16,650 | 64 / 625 / 1,250 / 3,125 / 6,250 |
| 8 | 21 | 3,249 | 2 | 711 vB | 334 / 3,249 / 6,498 / 16,245 / 32,490 | 73 / 711 / 1,422 / 3,555 / 7,110 |
| 16 | 45 | 6,913 | 3 | 878 vB | 710 / 6,913 / 13,826 / 34,565 / 69,130 | 90 / 878 / 1,756 / 4,390 / 8,780 |

Every column rounds the fee up per transaction (the last column at 0.1 sat/vB was first published rounded on the path's total: 63, 63, 72, 88; review of PR #48, L1). The anchors (240 sat on each of those transactions) are on top and do not change with the rate.

**The payout reserve.** For a rate r in sat/kvB, `P(r) = ⌈r × 125 / 1000⌉ + 240` sat: the fee and anchor of a one-member payout, sized at 125 vbytes so that a 65-byte signature (any sighash other than `SIGHASH_DEFAULT`) still fits (124 vbytes with a 64-byte one; 4.2; the exact size is owed by #508). It also assumes a key-path input, one P2TR member output and one P2A: if open point 5 lets a member name its payout address, that output's script MUST be at most 34 bytes (P2TR or P2WSH; 43 bytes with its value and length). In T1: 253, 365, 490, 865 and 1,490 sat at 0.1, 1, 2, 5 and 10 sat/vB.

**The check, and what "capacity" means** (review of PR #48, M1, M2). The member's promise is the term `channel_sat` (record 30), and its own minimum. Under design 2 the reader checks **channel output ≥ max(`channel_sat`, its own minimum) + P(r)**; only after that check is the member's **capacity** defined as the channel output less P(r) (decision 5, CH-14). The host's builder receives `channel_sat` + P(r) as every member's capacity (the per-member capacity of #46's open point 1, or the leaf amount of `terms.md` 4.2 on the old pin), so the funding rule R(leaf) of `terms.md` 4.2 gains P(r) on the channel and on the spare liquidity (the import splits a leaf in two equal halves). The tree payouts and the distribution transaction pay each member at least its own channel output, by #508's split, which the reader rebuilds and compares byte for byte (3.3); since every channel output is at least `channel_sat` + P(r), so is each of those payouts. In T1 at 4 members and 0.1 sat/vB, R(root) becomes 804,835 sat against 802,811 without the reserve [R; X-vector owed, open point 24].

The writer (the host):
- MUST propose a tree fee rate (`terms.md` term 32, record 30) of at least 100 sat/kvB (0.1 sat/vB) and at most the term's ceiling; it MAY choose any value in between.
- MUST pay every pre-signed fee and anchor from the funding: the funding output equals the root's requirement at that rate, and no fee reduces any member output.
- MUST, under design 2, make every channel output at least max(`channel_sat`, the member's minimum) + P(r), and every spare-liquidity output at least 546 sat, so that every channel and tree payout pays its member at least its capacity; no payout output is below 546 sat (#508's dust limit).
- MUST keep, under design 2, its own side of every channel at or above P(r) plus its commitment anchors, so it never offers an HTLC that would take the member's balance above its capacity (CH-14).
- SHOULD keep the default rate of 0.1 sat/vB; the ceiling is term 32's maximum. (Draft 3's cap of ⌊175,000 / V_occ⌋ sat/kvB is removed: in every design-2 factory, the only kind that can hold a balance, nSequence = 1 keeps a pre-signed next level from being the child of an unconfirmed tree transaction, 5.5; owner decision 3, 2026-12-03.)
- MUST keep the P2A anchor on every tree transaction and payout, and version 3.
- SHOULD choose a rate at or above the relay floor of the servers it and its members broadcast to: 0.1 sat/vB on Bitcoin Core 29.1 or later, 1 sat/vB on 28.x and 29.0.
- SHOULD weigh, before raising the rate, that a member leaving alone now spends the host's prepaid fees on its path (the last column above) instead of its own.

The reader (the member's wallet, at signing):
- MUST refuse unless the rate equals the frozen terms' rate (C8a) and is at least 100 sat/kvB; every tree transaction pays exactly ⌈rate × its own signed size / 1000⌉ (the one fee rule, matching the builder of #46 and later; on the pin `e6573950` only, before #46 merges, the builder pays one `fee_per_tx` = ⌈rate × the largest signed size / 1000⌉ on every transaction, INTERIM, `terms.md` 4.2); and, under design 2, every channel output is at least max(`channel_sat`, its own minimum) + P(r), every channel payout pays the member at least its capacity and every tree payout and the distribution transaction at least its own channel output (rebuilt byte for byte, 3.3), a spare-liquidity payout only where #508 builds one (546 sat per member), and no payout output is below 546 sat (`safety-rule.md` C8).
- SHOULD treat its own fee-rate ceiling as a sanity bound only, by default the term's ceiling (1,000 sat/vB): the rate costs the member nothing. A chain-cost joining fee (term 70, reserved) is where a higher rate would reach the member, and it has its own ceiling.
- MUST NOT rely on a step being accepted alone: when every server refuses it alone, it sends the package of 5.2 and 5.3 as before.

**Sent alone.** A version-3 transaction whose own rate meets a server's relay floor and its current mempool minimum is accepted alone. The regtest run of #46 (Bitcoin Core 29.1 binaries, T1 at 4 members, rate 0.1 sat/vB) showed both sides of that rule: with the node's floor at 1 sat/vB each of the 11 tree transactions was refused alone and accepted in a package with its anchor-only child; with the floor at 0.1 sat/vB each was accepted alone [M: `reimport/regtest-run1.log`, 2026-11-17]. It was not repeated at higher rates for this change: the regtest node was stopped, and this review did not start it. That a rate at or above the floor is accepted alone at any rate follows from the same rule [R]. When mempools are full the mempool minimum rises above any fixed rate, so the anchor stays the backstop; and being accepted is not confirming in time, so 5.8's assumptions are unchanged. A higher rate also raises the anchor-only child's package rate: over a 167-vbyte step about 1.1, 1.8, 2.5, 4.6 and 8.2 sat/vB at 0.1, 1, 2, 5 and 10 sat/vB [R].

**Servers that relay version 3 and P2A, whatever the fee.** Every tree transaction and payout is version 3. Releases before Bitcoin Core 28.0 do not relay version-3 transactions or spends of P2A outputs [S: BIP 431; Core 28.0 release notes]. A wallet cannot verify a server's version, so the rule is a reader rule on refusals: a party MUST treat a server that refuses a version-3 transaction or a P2A spend as non-standard (as opposed to a fee refusal) as unusable for exits and payouts, MUST stop sending exit steps to it, and MUST keep at least one endpoint known to accept TRUC and P2A (Gazpacho's own signet node, or a server that accepted a version-3 package before), raising `chain_no_truc_server` when none is left (open point 30). No rate changes this. Servers on Core 28.x and 29.0 still need a package at 0.1 sat/vB; a floor of 100 sat/kvB for term 32 also rules out a later zero-fee tree design with ephemeral anchors without a new term version (L6).

**TRUC limits and dust are unaffected.** Sizes do not depend on amounts. Tree transactions are 124 to 253 vbytes and the largest T1 payout 769, under the 10,000-vbyte limit; the children (65-vbyte anchor-only, 153-vbyte wallet) stay under 1,000. Output values (channels, spare liquidity, anchors) do not change with the rate; only inputs grow, so no output moves toward dust [R]. With prepaid fees a tree transaction can be sent as the one TRUC child of its unconfirmed parent, two levels at once [R]. Nothing here relies on it for progress, but an adversary can use it to pin the member's step for free (5.5): in every design-2 factory, the only kind that can hold a balance, nSequence = 1 prevents it (`safety-rule.md` C8).

**Abuse by the host.** (a) A rate so high that some node cannot pay its fee: not possible, because each node's fee is reserved in its parent's output by the builder and the funding must match; a host that under-funds is refused by the builder and by every member's rebuild (C1). The payout reserve and the dust rule catch the payouts: with T1's 100,000-sat spare liquidity they hold up to about 800 sat/vB, and a host asking more is refused. (b) A rate that makes a member's exit depend on the host: not possible; every fee is in the signed bytes, no output pays it, and no output becomes the host's alone. (c) A real trade-off, not an abuse: a member can push its own path on chain at the host's prepaid cost (up to 8,780 sat at 10 sat/vB in a 16-member tree), where today it pays its own children; and under design 2 any prepaid fee of an unpublished transaction goes to the members at E. Both are the host's cost of its choice.

**Not in 1.0.0.** A fee ladder (several pre-signed copies of each tree transaction at rising rates) is left for after 1.0.0; it multiplies signatures and stored transactions.

**Rationale.** The import already makes the host pay every tree fee from the funding, so letting the host choose a higher rate changes no member output and no check's shape, only the value checked. The one place a fee would fall on a member is the channel payout; funding its fee and anchor above the capacity, from the host, is what lets C8's "at least its capacity" hold on every payout, and closes open point 4. Prepaying at or above the servers' floor removes the dependence on package relay (5.8, open point 14) in calm conditions; it removes neither the anchor nor the need for Core 28.

### 5.10 The member's worst-case exit cost

(S3, 2026-12-08; owner, register row 193: R is a lobby term, a member may require a floor, and the wallet shows the worst-case exit cost before joining. `docs/design-2026-12/DESIGN-2-BUILD.md` TM-3, TM-4. Built on tentative owner decisions (2026-12-07). Not itself reviewed.)

**What it measures.** What the member itself may have to pay above the pre-signed fees, at a planning rate r, to get what it is owed. Two cases bound it:
- **C_E, paid at E when the host is gone** (path D2-5 of DESIGN-2-BUILD 1.5): the host published the member's path down to the leaf kickoff and left, so the member must publish its leaf transaction, then its channel payout. This is the most a member that never leaves **must** pay to be paid (fix round 1, revd2sb L6): in a race with the host's commitment at E (6.4 step 2) it may choose to pay more, bounded by its gain, capacity less balance. C_E leaves out the spare payout (124 vB, a further 2,337 sat at r = 10 sat/vB): the spare is a windfall above what the member is owed, which it may leave unclaimed (revd2sa N4). **C_E needs a wallet coin of at least C_E** for its keyed child: the leaf transaction's outputs are two-key, and nSequence 1 keeps the payout out of a package with the leaf transaction, so a coinless member has only the 240-sat anchor-only child and waits for calm fees. Its money is delayed, never lost: nobody else can spend the leaf kickoff's output into the leaf transaction.
- **C_leave, leaving alone before E** (U-1): every tree step of its path missing, d fixed kickoffs, the leaf kickoff and the leaf transaction. The commitment's own cost is `channel.md`'s and is added once that is fixed.

**The formula.** For a transaction t of signed size V_t vbytes with its pre-signed fee f_t = ⌈R × V_t / 1000⌉ (R in sat/kvB), confirmed by a keyed child of V_c = 111 vbytes (EXIT-FEES 1.2's V_h) at a rate r in sat/kvB:

```
c_t(r)     = max(0, ⌈r × (V_t + V_c) / 1000⌉ − f_t)
C_E(r)     = c_leaf(r) + c_channel_payout(r)            leaf transaction 167 vB, channel payout 124 vB
C_leave(r) = Σ c_t(r) over the d + 2 tree steps of the path
```

d is the depth of the deepest leaf the terms' shape table allows for the lobby's member counts (`terms.md` 4.1): the member's own depth is known only at the proposal. A pin raises each c_t to the evicting child of EXIT-FEES 1.2's "worst pin" column; the wallet shows that figure too.

**Worked, T1-4 (d = 2) at R = 100 and r = 10,000 sat/kvB** [R; agrees with EXIT-FEES 1.2's "No pin" column; vector owed with X11]:

| Case | Steps | No pin | Worst pin |
|---|---|---|---|
| C_E | leaf transaction 2,763 + channel payout 2,337 | **5,100 sat** | 11,763 + 11,337 = 23,100 sat |
| C_leave, without the commitment | root 2,763 + depth-1 kickoff 2,763 + leaf kickoff 2,337 + leaf transaction 2,763 | **10,626 sat** | 46,626 sat |

**Requirements.** The member's wallet (reader):
- MUST, before the person joins a lobby, show the member's capacity (`channel_sat`; "at least `channel_sat`" at E), R, what the host prepays on the deepest path (5.9's table), and C_E and C_leave at its `planning_feerate`, with and without the worst pin, with whether its wallet holds a coin of at least C_E (`local-api.md` 16.3 `fee_cover`), and say: "If the host does its duty (moves you, or closes your channel itself before the end date), this costs you nothing." (`local-api.md` 14.1, `exit_cost`).
- MUST treat terms whose R is below its floor `max(100, min_tree_feerate)` as not fitting, and refuse at signing a proposal below it (`terms.md` 9; `safety-rule.md` C8).
- MUST treat terms whose `max(C_E, C_leave)` without a pin, at `planning_feerate`, exceeds its `max_exit_cost` as not fitting, and never ready in such a lobby (`terms.md` 9).

**Rationale.** R is the one fee every pre-signed transaction carries, chosen by the host and paid from its funding; above R the member pays only on the paths it starts itself or where the host left it to (D2-5). A member cannot check at joining what a host will do, but it can bound what that costs it, and decide before it joins. The figures use the no-pin column for the refusal because a pin costs its maker and ends at the first block that clears the pinned rate (EXIT-FEES 1.2); the worst-pin column is shown so that the person sees the bound. `DESIGN-2-BUILD.md` D2B-21 proposes, as `channel.md` CH-14's host reserve (S4), that the host carry C_E instead of the member.

## 6. The member's wallet: automatic actions

### 6.1 When it acts on its own

"Something to take out" means the latest commitment has an output for the member above dust, or an incoming payment it can claim. Watching runs in every case.

| Code | Trigger | Under design 2 | INTERIM |
|---|---|---|---|
| `payout` | T_dl ≥ E, and a shared output on the member's payout path is unspent (or spent only in a mempool) | **Publish the payouts (6.4), whatever the balance**, including a member owed nothing | Not used: no payouts are signed |
| `deadline` | T_dl ≥ `leave_by` (watcher: `leave_by_locked`) | Not used | Leave alone (6.3) |
| `payment_on_chain` | T_dl ≥ `go_on_chain_by(h)` for a released, unremoved incoming payment | Leave alone | Leave alone |
| `host_fault` | The channel ends by Lightning's rules (invalid signature, refused revocation, `error`) | Leave alone, unless T_dl is within the path's length of E, where waiting for the payouts costs less (6.3 step 0) | Leave alone |
| `round_unfinished` | A move or close round touching the channel stayed Unfinished past its deadline, or a co-signed close was withheld past it (C13) | Leave alone; for a cooperative close, **offer** leaving now or waiting (`close.md` 7.1; 2026-12-09) | Leave alone (a close: wait, nothing is owed) |
| `host_forcing` | The host published part of the member's path and its commitment did not follow within A blocks of the leaf transaction's confirmation | Nothing automatic: payouts at E cover what is left; leave alone only if a payment date needs it | Finish the path (6.3) |
| `host_silent` | No valid message from the host for `HOST_SILENT_OFFER` blocks (or `HOST_SILENT_WD` in the wind-down) | **Offer** leaving now at a fee, or waiting for E at no fee beyond anchors (open point 6). Waiting is safe only if the wallet or a watcher keeps running at least once per watch interval (O-1); the offer says so | Leave alone |
| `left_behind` | The group rotated without this member | Show it; wait for the host's forced exit or E | Leave alone by `leave_by` |
| `user` | The person asked (`local-api.md` 16.3) | Leave alone | Leave alone |

A breach is not a trigger: the watch engine answers it (section 8).

**Requirements.** The member's wallet MUST start the `payout` action at E without waiting for the host, the person, an unlock (when a bundle is armed), a fee estimate, a trusted view (broadcasts go to every right-network server) or any planner rule. It MUST NOT publish the root kickoff for the purpose of being paid while the funding output is unspent: the distribution transaction is that exit [PR #508]. It MUST NOT, under design 2, start leaving alone for the end date alone. While INTERIM rules apply, it MUST start leaving alone by `leave_by`.

**Rationale.** Under design 2 a member that leaves alone before E pays fees to get what the payouts give it for free, and spends the host's money on nothing. Leaving alone stays for the cases a payout does not cover: a payment that must be claimed on chain, a host that broke the channel, a round left half-done, and the person's wish. Publishing the payouts even when owed nothing is what makes the host's risk real; honest wallets that skip it would hand the host design 1 back.

### 6.2 What it never waits for

The host (no step needs it); the person (no confirmation, no fresh sign-in for automatic actions); a trusted chain view (only progress records wait for it); a fee estimate (with none, children are anchor-only); burial of intermediate steps (one confirmation of a parent is enough to send the next); the planner (1.1.0) or any rule (a rule's own dates are always earlier); a signing round touching the channel (the exit or payout and the round's transaction may conflict, and the watch engine accepts whichever confirms). Pause never stops, delays or alters an exit, a payout or the watcher.

### 6.3 Leaving alone (the member's own path)

For one channel, once a leave-alone trigger fires:

0. **Under design 2, if T_dl + n·A ≥ E** and no payment date requires a commitment on chain before E, the wallet SHOULD wait for E and publish payouts instead (cheaper, nothing at risk). Otherwise go on.
1. **Before the freeze (optional, bounded).** Only unlocked, host connected, trigger not `host_fault`, and no payment or INTERIM date due: fail back unfulfilled incoming payments in one update, waiting at most `PREFREEZE_S` (60 s, proposed).
2. **Freeze.** Save `exit_started`: the channel decides no new signature and no new revocation (X-I3). Unfulfilled incoming payments are left to resolve on chain.
3. **Choose the commitment**: the highest-numbered own commitment the member holds the host's signature for and has not revoked, counting journaled revocations (X-I5).
4. **For each missing step in order** (the first has a confirmed parent, or is the root kickoff on a confirmed funding): save `exit_step sent` (and `fee_child`, `coin_reserved`); broadcast the step, as a package with its child if every server refuses it alone; broadcast its anchor-only child or the current wallet child; every block until confirmed, rebroadcast both and apply 5.4; on confirmation by any server, go on; on trusted confirmation, save `exit_step confirmed`. A step whose input another expected transaction already spent is skipped.
5. **The commitment** is completed with the member's key and broadcast once the leaf transaction is confirmed (needs the wallet unlocked; CH-1). **Under design 2, if T_dl ≥ E before it is sent**, the wallet MUST NOT send it unless a payment claim needs it, and publishes the channel's payout instead; if it was already sent, it is kept: either outcome pays the member at least its balance.
6. **Commitment buried** (B confirmations, trusted): claim incoming payments whose secret the member holds, each before h; reclaim outgoing ones after expiry.
7. **Sweep** the member's delayed output after its delay and the claimed payment outputs after theirs, to the payout destination, at the cheapest rate that confirms within a day, fee from the swept value. No deadline.
8. Save `exit_ended`, with the `ended_how` of 6.8's enumeration that matches what confirmed (`left_alone`, or `mixed` when payouts paid part of it) and per output the amount received (S4, 2026-12-08).

What a step's failure means: a step that does not confirm by its date (INTERIM `step_due`, or a payment date) raises `exit_step_late` and climbs fees within the budget; a step whose input is spent by an unexpected transaction is handed to section 8; a crash resumes from the records at the next start (3.5 of draft 2: the start step rebroadcasts every `sent` step and its child before anything else).

### 6.4 The payout procedure (design 2)

From T_dl ≥ E, for each factory in which the member's payout path has an unspent shared output:

1. **Funding output unspent**: broadcast the distribution transaction and its anchor-only child. Do not publish the root kickoff.
2. **Funding output spent by the root kickoff**: walk the path from the top. For each shared output on the payout path:
   - spent by a confirmed transaction of the path: go down to that transaction's output on the path;
   - unspent: broadcast **its payout** with its anchor-only child (or a child on the payout's own output, 5.3, when unlocked and the anchor-only rate does not confirm);
   - spent only in a mempool (for example the host's next tree transaction or its commitment, unconfirmed at E): broadcast the payout as a package whose child pays enough to replace that spend [PR #508], within a fee budget computed on the **gain** over what the competitor pays the member (for the host's current commitment, capacity less balance), not on the whole amount; if the competitor confirms first, go down (a tree transaction) or record the result (the host's commitment pays the balance, section 8 S4).
   - Where an output on the path has no payout (the leaf kickoff's output into the leaf transaction, 3.1), publish the next path transaction (pre-signed, no lock time) and continue below it.
3. Also broadcast the payout of the leaf's spare-liquidity output if it has one and is unspent. From T_dl ≥ E (4.6), with its anchor-only child only: no wallet coin, and no child on the member's own output unless that output exceeds ten times that child's fee. Stop when a spend of the spare output by the host's CSV path is seen in a mempool or a block.
4. Rebroadcast every block until each payout is confirmed and buried; then record the amounts from the confirmed transactions (`exit_ended`, with the `ended_how` of 6.8's enumeration that matches what confirmed: `paid_at_end_date`, `distribution_paid`, `host_commitment_after_end`, `penalty_taken` or `mixed`, and per output the amount received; S4, 2026-12-08).
5. Sweep the member's payout outputs to its payout destination when unlocked, at no deadline (they pay the member's own payout script, 3.4).

The member checks every 10 seconds or every block, whichever it has, whatever the distribution transaction's state, so a payout goes out at E even if the distribution transaction was voided by a published root [PR #508 does the same].

**Requirements.** The writer (member's wallet or watcher) MUST broadcast only payouts it rebuilt and verified at signing, MUST rebroadcast every block until buried, and MUST NOT publish the root kickoff while the funding output is unspent. It SHOULD use one child per payout and SHOULD prefer the anchor-only child while no payment or penalty date depends on the payout. The reader (the host) MUST NOT treat a member's payout as a fault.

**Rationale.** The payouts are the design's enforcement: a member that publishes them at E proves the end date was the host's to manage. Walking from the top, and publishing only what is unspent, is the cheapest way to be paid; voiding the distribution transaction by publishing the root would cost the member and its siblings fees for nothing.

### 6.5 Pause and the planner

Pause stops payments, nothing else. The 1.1.0 planner may move funds out before any date; it never disables, postpones or re-times an exit or a payout (`MULTI-FACTORY.md` 4.6).

### 6.6 A locked wallet

**Two facts** from draft 2 (`docs/specs-history/exit-d2.md` 5.6) remain: the member never holds a final signature on its own commitment (it completes it at broadcast, which needs its key), and a completed own commitment must never enter any file outside the encrypted journal, because every commitment is later revoked and old copies of files survive outside the program's control. So **the bundle and the penalty file never hold a commitment of the member's own** (W2).

**What design 2 changes.** Payouts are signed once at creation, never revoked, never superseded in 1.0.0 (one tree version per funding output, X-I7), and from E they pay the member exactly what the design owes it. They satisfy invariant T of `storage-encryption.md` 8.7.2: no copy can move value away from its rightful owner, since from E the rightful owner of a shared output's value is the member set the payout names [R]. So:

- the bundle MUST hold, under design 2, the distribution transaction and every payout on the member's payout path, each with its anchor-only child, **and the member's leaf transaction**, written from `journal.md` record `payouts_held` before the member sends `round_ack` (3.3), not at C11 (S4, 2026-12-08; fix round 1, revd2sa M1);
- the watcher MUST publish them from E by 6.4, without an unlock;
- the balance of a member whose wallet stays locked (or is switched off and later started locked) is therefore paid at E, with no `unlock_by` for it. The idle lock (`local-api.md` 4.10, 2026-12-11) does not fire while one of the unlocked-only actions below is pending with a date, and a manual lock is then refused until the Q11 notification exists (10.2). For such actions the design-2 `unlock_by` of 4.4 applies, read from bundle item B10. An unlock is still needed for: claiming an incoming payment whose secret was released (`go_on_chain_by(h)`), a host second-stage transaction after a breach, only when its second-stage penalty is not held pre-signed (`second_stage_unlock_by`; under option C of CH-OP-2, tentative owner decision 2026-12-07, the HTLC transactions' txids are fixed, so every second-stage penalty is pre-signed at revocation and the watcher or a tower sends it without an unlock; the case remains only after a restore with no copy holding the state's ladders: the penalty record alone cannot rebuild payment-output penalties of either stage, since their scripts need that state's payment hashes and expiries; every counting copy holds the ladders (CH-19); a member that never had one held at most `UNPROTECTED_MAX` (CH-20 (a)); losing every copy too is `safety-rule.md` 11's exclusion, CH-OP-4), sweeping the member's outputs (no deadline), and bumping from a payout's own output.

**INTERIM.** With no payouts, the watcher publishes the tree path and answers revoked host states, and the person must unlock by `unlock_by` for the commitment; after H_leaf a dishonest host takes the balance. Draft 2's section 5.6 is in force for those slices, unchanged: the unlock_by formula (4.5 here), the headline table, W1 to W5, the bundle and penalty-entry records, fee coins for a locked exit, and locking with payments in flight. Slice 1 builds no watcher (`nobody_locked`, reason `no_bundle`).

**Rules W1 to W5** (both rule sets): W1 the node and the watcher never run at once, and the watcher keeps running until the unlock has opened the key file; W2 no bundle or penalty file holds a commitment of the member's own or anything from which one could be completed; W3 at unlock the node merges `watch.gzl` as untrusted input and takes its decisions from the chain; W4 after a restore the bundle is rebuilt from the restored journal; W5 "maximum privacy" (no bundle) is refused while a factory has something to take out unless confirmed with the date it puts at risk (under design 2: the payment and penalty dates; E itself is not at risk, but nobody will publish the payouts while the wallet is locked without a bundle).

**Bundle records, design 2 additions** (the rest is draft 2 5.6): in a factory block's B4 path list, step kinds 4 `payout` (a payout on a shared output; field 12, the shared output it spends, 36 bytes) and 5 `distribution` (the distribution transaction); field 14 of B5 gains `E` (`u32`). A payout entry with a lock time other than the factory's E is refused at write and at read. `constants_version` becomes 3.

**Locked headlines, design 2.** First match wins; always no amounts.

| Case | Headline | Tier |
|---|---|---|
| The host closed the channel with its own commitment (S4) | "The host closed this channel. Your balance waits for you; unlock to collect it." | `important` |
| A released incoming payment is unsettled | "Unlock with your passphrase before block `unlock_by`, or a payment you received may be lost. Gazpacho stays locked after a restart, and claims nothing until you unlock it." (second sentence 2026-12-12, `local-api.md` 4.10) | `at_risk` |
| A host second-stage transaction after a breach whose second-stage penalty is not held pre-signed (option C of CH-OP-2: only after a restore with no counting copy, 6.7; unlocking then answers it only if the wallet can rebuild the payment's script, CH-20) | "Unlock before block `unlock_by`. The host published an old state and moved payments out of it; answering that needs your passphrase." | `at_risk` |
| A revoked host state appeared and the penalty went out | "Locked. The host published an old state and Gazpacho answered it. Unlock to see." | `at_risk` until seen |
| T_dl ≥ E, payouts going out | "Locked. A factory has ended and Gazpacho is collecting what it owes you. Unlock any time to see it." | `important` |
| Something to take out, before E | "Locked. Gazpacho is still watching. If nothing else happens, your share of this factory is paid to you from block E (about …), as long as Gazpacho or your tower keeps running at least every <watch interval> blocks to answer old states." | — |
| No bundle ("maximum privacy") and something to take out | "Locked. Nothing is watched. Unlock after block E to be paid, and before any payment you received is due." | `at_risk` |
| Nothing to take out anywhere | "Locked. Gazpacho is still watching. Nothing needs you now." | — |

**Rationale.** Under design 2 the property the locked watcher could not give in draft 2, finishing an exit without the passphrase, comes from the payouts: they need no key and are never revoked, so they are safe to keep where a keyless program can use them. The commitment stays out of every file for the reason it always did.

### 6.7 After a restore

A restored wallet never publishes its own commitment automatically (`DESIGN.md` 6). Under design 2:
1. The payouts and the tree path are armed as usual: neither can be stale [R]. **The penalty data can be** (below).
2. **Assume stale.** *(Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.)* Before it reconnects, the wallet looks for the penalty record of every channel it knows, and of every channel the restore guard lists (`safety-rule.md` R6), in every host-independent copy (CH-19: the device's own record, every folder, every tower it knows) and **merges them**: the union of their entries and ladders, its highest revoked number the largest any copy holds. No single copy's answer is taken alone, so one copy that withholds its newest entries cannot shorten the record. On reconnecting it MUST NOT send `channel_reestablish` or anything else that states its commitment or revocation numbers. For every channel it sends only the close request `close_request` (CH-21), which is the same message a wallet that is not restored sends when it leaves, so the message alone does not say the wallet is behind (the pattern may: CH-21). The request asks the host to publish its current commitment (which pays the member its balance, H19); there is no cooperative close of the channel output in 1.0.0 (CH-21, amended 2026-12-08). The wallet stops payments on every channel at once.
3. *(Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.)* Until a close of the channel is confirmed and buried (B), the channel's funds are `at_risk` with the attention code `restored_channel_at_risk`, unless **all** of these hold: the merged penalty record is complete (CH-19: an entry for every commitment number from 0 to its highest); the restore guard read is the device's own guard file, not a copy in an export and not one `journal.md` 8.3 calls possibly old; that guard lists the channel; and the merged record's highest revoked number is at least the guard's `revoked_high` for it (`safety-rule.md` R6, R8; review of #145 H1). In that case the channel is protected as usual (O-1), and the code is `restored_channel_closing`, `important`. **Fails closed:** with no guard count for the channel (no device guard, a guard from an export, a channel the guard does not list), a record found in towers or folders never earns `restored_channel_closing`; the channel stays `at_risk`, and the person is told that completeness after losing the device rests on at least one honest copy, which Gazpacho cannot prove. A tower's state blobs still answer a breach whatever the restore concludes (`watchtower.md` 4).
4. If the host does not close, the wallet waits for E and is paid by the payouts, which pay its payout scripts (3.4): the restored wallet finds and spends them by its normal gap-limit scan. No "publish an old commitment" choice is offered unless a payment date needs one, and then only as the person's choice with the exact risk (*`restored_commitment_choice`*).
5. Factories the backup does not know are found only from a newer bundle on the device or from the host handing back the signed tree and payouts (`safety-rule.md` R7; open point 10).

**Keys after a restore.** No old factory key is ever derived (`safety-rule.md` R3, C12). The one exception is a channel's revocation basepoint secret, used only to sign a penalty against a host commitment already confirmed (C12's exception, CH-18; proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed). The payouts pay scripts from the wallet's BIP 86 receive chain (3.4), found by the gap-limit scan; the member's output on a host's commitment and its sweeps follow CH-16 and 3.4. A factory whose payouts were never seen by the restored wallet (joined after the backup, with no newer bundle) still pays it at E: the scan finds the outputs once they confirm, and anyone holding the payouts (the host, a sibling's payout above) can publish them (R7, open point 10).

**INTERIM.** Without payouts, the choice of item 4 is offered at `host_force_by`, as draft 2 5.7.

**Losing a channel after restoring an older backup** (T3 of the penalty check, `docs/reviews/penalty-check.md` section 8; proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed). H19 gives the host a commitment of its own for every channel state, and every revoked one stays a valid spend of the channel output. A restored wallet can answer one only if it holds the penalty data for that state: the host's revealed secret, and the member's revocation basepoint secret. That data changes at every payment, and it cannot be re-derived from the seed. The host keeps a copy of the member's backup (`DESIGN.md` 9) and chooses which version it returns. **So a host can return an old backup and then publish a commitment revoked after it, and the member loses what it held in that state above what it holds now, up to its whole balance.** This is plain Lightning's data-loss risk, made deliberate by the host holding the backup. The defence is that the penalty data always has a copy the host does not control (CH-19, `safety-rule.md` R8).

**Whether a restored member without the penalty data can still be protected.** *(Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.)* Without that data it has no answer to a revoked host commitment at all, so the watch interval (W − B − A − M, 121 blocks on signet) does not help it: the interval bounds how late an answer may go out, and there is none. Its only unilateral spends are its own commitment, which may be revoked and then loses everything (`DESIGN.md` 6), and the payouts from E. Signet constants, one level per block under TRUC (4.2) [R; vectors owed, open point 15]:

| At the restore (tip t) | What the host needs to put a revoked commitment on chain | Protected without the host's cooperation? |
|---|---|---|
| The channel output exists (the leaf transaction is confirmed) | One block | **No** |
| The path is not on chain, k of its tree steps missing (k = d + 2 when the whole path is missing) | k + 1 blocks: confirmed by block t + k + 1 at the earliest | Only if t + k + 1 > E. Then the payout of the first missing shared output becomes valid in block E + 1 against the host's next step. That is a fee race in block E + 1 (5.8), not a guarantee. Whole path missing: from tip E − 3, E − 4, E − 5 at d = 1, 2, 3 |
| The member publishes its own path to leave at once | It only creates the channel output sooner | Worse: the host then needs one block |

So **"close or leave at once" protects only through the host's cooperation**: its current commitment, which it publishes. Leaving alone is never used for that reason. Outside the last d + 2 blocks before E, a restored member without the penalty data is protected only by that cooperation, and by deterrence: the host cannot tell whether a tower or an independent copy holds the data (CH-21's request does not say whether, though the pattern of a restore may show that it is one). The wallet tells the person so (10.2).

**Rationale.** A restored wallet cannot know whether its latest commitment is current; publishing a revoked one loses everything to the host's penalty. Payouts remove the dilemma for the tree: they cannot be out of date. They do not remove it for the channel. The host's revoked commitments stay valid spends until a payout or a current commitment spends the channel output, and only penalty data answers them. Lightning's own restore (BOLT 2, `channel_reestablish`, and static channel backups) asks the peer to close, but it does so by telling the peer the node is behind ("A fallen-behind node must know it cannot broadcast its current commitment transaction"). A dishonest peer can use that knowledge. Gazpacho's close request therefore does not say so, and the real protection is a copy of the penalty data the host does not hold. Removing H19 would remove the attack, but every channel shape in which the host cannot force a silent member out with its real balance hands that member the host's liquidity at E (penalty check 8.2), so H19 stays.

### 6.8 The exit engine's tree half (Slice 1.5)

Slice 1.5 builds the part of the exit engine that needs no channel: publishing a member's tree path (U-1, U-2; signet tests S2, S3) and the host's INTERIM timeout recovery of untouched subtrees (E-5, H-2, H-3, H15; S1, S4). It is a pure core engine (`core/exit`, `gazpacho/exit_engine.h`): it takes events (`event.h`) and returns actions (`action.h`) through the runner, does no input or output, reads no clock and holds no randomness, so the same events give the same actions. One engine instance follows one factory. Wiring it into the composite node, the local API and the chain port's package call is plan item P4 (member) and P5 (host); until then it runs in its unit tests only. INTERIM throughout: the host's sweep exists only while 3.2's host-only leaves do.

**The plan.** The engine is given the held, signed tree: the tree rebuilt from the proposal (`gz_tree_t`, already checked by C1 at signing), one 64-byte final signature per tree transaction, the members' factory keys in tree order, E, the constants of 4.3, and the program's **signature verifier**, a required callback. From it the engine's plan functions (`gz_xe_plan_member`, `gz_xe_plan_host`) keep, for every tree transaction they need, its txid, its parent and the output of the parent it spends, its kind and depth, the members below it, the host-only timeout height on its input (3.2; none for the root kickoff), the input's value, and for a leaf transaction its channel and spare-liquidity values and the spare's delay. The member's plan keeps its own path only (d + 2 tree transactions, root first); the host's keeps every tree transaction. Publishable steps carry their signed bytes: the unsigned transaction with a one-item witness, the signature. The engine has no curve code: the plan functions hand every publishable step's signed bytes, with the value and script it spends, to the verifier, and refuse the plan (`bad_signature`) on any failure.

A member's plan MUST be refused (`not_ours`) unless the member's own factory key equals the key at its position in the members' list and the leaf transaction at that position is a one-member leaf of that member; the engine never publishes another member's leaf. A member's plan MUST be refused (`not_tree_half`) when the hand-over says the member holds a channel or a balance in the factory: the classes below are sound only while the member has signed nothing but the tree on these outputs (no closes, no channel). `signing-round.md` keeps that true for the tree itself: one funding outpoint carries at most one tree the member signed (section 7: Aborted only before any partial signature; section 11 and H11: a new funding outpoint after any release; C7: no other tree on an outpoint with an exposure record). Before Slice 2 gives the member a channel, the chain contract MUST give the spender's bytes (10.5), and the classes MUST use them. Both plans MUST be refused (`bad_tree`) unless every kept transaction parses as version 3 with one input and its txid is the tree's; the root kickoff spends the funding outpoint and every other transaction spends output `parent_vout` of its parent; its last output is a 240-sat P2A (`51 02 4e 73`); and every publishable step's signed bytes, with the witness removed, are its unsigned transaction. A plan read back from the journal is checked again: its structure, and every publishable step's bytes. The host's other transactions are checked from their bytes at plan time only; the record keeps their metadata, not their bytes, and the journal's integrity is storage's (`storage-encryption.md`). A plan that fails at load is a corrupt journal.

**When the plan is saved** (`journal.md` 9.1). `exit_plan` is saved when the factory goes live (`gz_xe_set_plan`, in the batch that makes it live, P4 and P5), and again whenever it changes before the exit starts (a later slice's dates; the host's owed list). A later `exit_plan` replaces the earlier one. `exit_started` is saved when the exit starts (`gz_xe_begin`, with the plan held or a newer one); from then on the plan is fixed, and an `exit_plan` after `exit_started` is a corrupt journal. An exit does not start before the engine knows a tip (`chain_in_doubt`). **The host's owed list is a snapshot** taken when the plan is saved: in Slice 1.5 it is empty; from the slices with channels, the channel engine saves a new `exit_plan` whenever a member's owed state changes, before the exit starts, and the host's recovery runs only on the plan in force at `exit_started`.

**Watches.** By outpoint (section 8), at depth B. The member watches the input of each step of its path and each step's anchor until the step is buried. The host watches the funding outpoint and the root kickoff's anchor, and, as each tree transaction confirms, the inputs of its children, and for a confirmed leaf transaction its channel output (0) and spare-liquidity output (1); and every input of a sweep it has sent. A step is **confirmed** when its input is reported spent by the step's own txid with at least one confirmation, **buried** with B, and **missing** otherwise. A step journaled `confirmed` or `buried` is made missing again only by a report of its own txid with 0 confirmations (a reorganisation, R3), never by absence alone. Facts are memory only and come back through the watches after a start (`action.h`, SYNCED). A spend seen only in a mempool for `STALE` (6) tips is asked about again, by setting the watch again, since a spender that vanishes is not reported.

**A failed watch** (`GZ_CHAIN_WATCH_FAILED`, `action.h`): the output was spent, by a transaction confirmed deeper than the chain view follows, and nobody can say by which. It is never treated as unspent: the output is never swept, and its step is not sent as if the output were there, except as an S8 spend below sends it (rebroadcast as a member's response to an unknown spend: free and harmless, and right if the view was wrong). To learn whether the spender is the tree transaction itself, the engine watches that transaction's txid (`WATCH_TX`, depth B): a confirmation, or a failed txid watch (confirmed deeper still), confirms the step or node, and the host's frontier goes on below it; a txid watch synced with no confirmation means something else spent the output long ago, at least B blocks deep, since the chain port follows every watch at least B blocks before it reports one failed, so it is acted on at once. Below the funding output the only other spend the member signed for is the host's timeout leaf, valid only in a block above its timeout height: once the tip is above that output's timeout height the member classes it S2, the host's lawful sweep, and the exit ends (`host_timeout`); at or below it the spend cannot be the host's leaf and is S8 (`at_risk`, below, the step still sent); the funding output has no host path, so its spend is S8 as well. The host takes it as a spent output it will never sweep. Each failed watch gives one log notice `exit_watch_failed`.

**When the engine decides.** A decision that rests on something being absent (a step not yet on chain, an output not yet spent) is taken only at a tip whose `GZ_CHAIN_TIP_SYNCED` has come, for the block `GZ_CHAIN_NEW_TIP` named, and only once every watch the engine holds has had its `GZ_CHAIN_WATCH_SYNCED` (or `GZ_CHAIN_WATCH_FAILED`) since it was set. A watch told pending (`GZ_CHAIN_WATCH_PENDING`) holds this factory's decisions until it syncs. Anchor watches are the exception: an anchor's spend only classifies (S9a, S9b) and decides nothing, so its watch, pending or not yet answered, never holds a decision. The tip is the chain view's (`GZ_CHAIN_NEW_TIP`); the tip estimate of 4.6 is the program's to feed in (P4), and until then the engine's dates are the view's heights. Each decision on the host's whole tree costs O(N²) in its N ≤ 800 transactions (a parent's children are found by scanning); bounded, and noted for P5.

**The member's path (U-1, U-2).** After `exit_started`, at each decision, in path order: a confirmed step is skipped; the first step that is not confirmed is **due** if it is the root kickoff or its parent is confirmed, and **waiting** otherwise; nothing past the first unconfirmed step is sent (TRUC, 4.2: one level per block). A due step not yet sent is saved as `exit_step` `sent`, then broadcast with its anchor-only child (5.2) as one `BROADCAST_PACKAGE` action (`action.h`, PACKAGES): the program sends the pair as a package (P2), and where no server has a package endpoint falls back to the two one after the other, the parent first (6.3 step 4; review of #104, M6). A step already sent is rebroadcast with its child the same way once per new tip until it is confirmed (5.4; no wallet child in Slice 1.5). Every refusal of a step's broadcast (`GZ_CHAIN_BROADCAST_RESULT`) is counted, and at A refusals the engine logs `exit_step_held_back` once. A step first seen confirmed is saved `confirmed`, a step reaching B confirmations `buried`, and a step that leaves the chain is saved `sent` again and rebroadcast. When the leaf transaction is buried the tree half is done: `exit_ended`, `ended_how` `tree_path_done`, every watch dropped. A step whose input is spent by another transaction is classified at one confirmation (S2 or S8 below), and at B confirmations an S2 spender ends the exit (`host_timeout`) while an S8 spender marks it `at_risk` (below) and the exit goes on; until then the step stays missing and is rebroadcast, so a reorganisation of one block does not stop it. A step past its INTERIM date (4.5: `step_due` with n = d + 3, i the step's position on the path) gives one log notice `exit_step_late` per step and start; it changes no action (there is no fee to climb without a coin).

**The host's recovery (E-5, H-2, H-3, H15, INTERIM).** After `exit_started` the host's one step is the root kickoff, published as a member's step is, only while the funding outpoint is unspent; if the funding output is spent by anything else and that spend has B confirmations, the recovery ends (`funding_spent_elsewhere`) with a log notice. At each decision every output below is **due for the sweep** when it is not spent (or is spent only in a mempool, by neither its own tree transaction nor a live sweep), its watch has not failed, its timeout has passed and no member below it is owed in the plan's snapshot (H15):
- the input of a tree transaction that is not on chain, whose parent is confirmed: from tip `cltv` (its lock time; mined from block `cltv` + 1, 3.2). Sweeping it takes the whole untouched subtree below;
- a confirmed leaf transaction's channel output, from tip H_leaf, its own timeout, only when its own script carries the host leaf ("The host's profile check", below);
- a confirmed leaf transaction's spare-liquidity output, once the leaf transaction has `spare_csv` confirmations (BIP 68: mined from the block after that), only under the INTERIM profile.

Every output above is due only while the plan's derived profile is INTERIM; the engine tests the profile before any `cltv`.

The funding output has no host-only path and is never due. The sweep port is asked at most once per tip: every due output not already in a live sweep goes into one new sweep, at one fee rate (a sweep has one rate: due outputs at another rate, a release's ("Release" below), wait for the next tip), which the engine asks of the program's **sweep port** (the host's signer: inputs in the engine's order, lock time the largest timeout among them, each spare input's sequence its delay, paid to the factory's sweep destination, "The sweep destination" below). The engine refuses what the port returns unless it parses as one transaction of version 2 or more, spends exactly those outpoints in that order with empty scriptSigs, gives each spare input its delay as its sequence and every other input a sequence below `0xffffffff` (so the lock time binds) with bit 31 set (no relative lock), has exactly that lock time, and carries a witness of at least one item on every input; a refusal or a port failure is an outcome, retried at the next tip, never an error. It saves the sweep (`exit_sweep`), then broadcasts it, and rebroadcasts it once per new tip until every input is spent by it with B confirmations: then it is **settled**. Sweeps in flight never share an input, so no sweep replaces another. A sweep one of whose inputs is spent by anything else with B confirmations is **dead**: its other inputs become due again. A sweep seen neither in a block nor in a mempool for `SWEEP_LIFE` (6) tips, counted from the last tip it was seen (or from the tip it was made, if never), is **retired** and its inputs become due again: the likely cause is a fee below a server's relay floor, and every refusal of its broadcast is logged (`host_sweep_refused`); an outpoint retired twice after fee refusals is held ("A sweep below every server's floor", below). Settling, death and retirement are saved (`exit_sweep_done`) before the inputs are offered again. The engine remembers the txids of its last 16 done sweeps: a spend by one of them is still the host's own (S2, S3), and a mempool spend by one is not a stranger's to race. At most 16 sweeps are live at once; while no slot is free no sweep is made, with one log notice `host_sweep_no_slot` per tip. The recovery ends (`exit_ended`, `ended_how` `host_timeout_recovered`) when the root kickoff is buried and every output the host watches is spent with B confirmations or failed.

**Classes (section 8).** Each spend of a watched output with at least one confirmation is classified once and saved as `spend_seen` before any response:
- S1: a path or tree input spent by its own tree transaction (the member's or a sibling's publication; the host sees members' paths this way);
- S2: a tree input or channel output spent by the host's sweep (host: by txid, any live sweep or one of its last 16 done ones), or, on the member's side, by any other transaction confirmed in a block above that output's timeout height. Without the spender's bytes (not in the contract yet, 10.5), the member relies on this: on its path only the next tree transaction (S1) and the host's timeout leaf can spend an output in Slice 1.5, because the member signed nothing else (above, `not_tree_half`), and the timeout leaf is valid only above its height;
- S3: a spare-liquidity output spent (host: its sweep; member: never watched in Slice 1.5);
- S8: any other spend: on the member's side, an output on its path spent at or below its timeout height by anything but its step; the member logs `unexplained_spend` (`at_risk`) once per step and start, and keeps rebroadcasting the step once per new tip: rebroadcasting a transaction that double-spends an already spent output is free and harmless, and it wins if the view was wrong (audit A of P3, M1; this replaces the earlier end at once, review B of #104, L-3). The exit does not end on it. On the host's side, an output spent by anything but its tree transaction or its own sweep;
- S9a: an anchor spent by the step's own anchor-only child (the same bytes whoever sent it); S9b: by anything else. Neither stops the exit or is ever `at_risk`; the engine keeps rebroadcasting the step and its child.

A spend seen with 0 confirmations is not classified (section 8), except that a step it spends is still rebroadcast.

**A sweep buried beyond the view** (review A of #104, N3; audit A of P3, M1). When the host's lawful timeout sweep of an output on the member's path is buried deeper than the chain view follows, the member's input watch fails and the txid watch shows the step's own transaction is not on chain. There is no height for the spend, but in Slice 1.5 the member signed nothing else that spends a tree output, so, when the tip is above that output's timeout height, the spend is the host's timeout leaf: S2, `host_timeout`, no alarm. At or below the timeout height it cannot be (the leaf is not yet valid), so it is S8: `at_risk`, and the step is still sent (reviews of P4, M1). The funding output, which has no host path, always gives S8 this way. The spender's bytes (10.5) will let the member check this rather than infer it.

`exit_ended` `ended_how` 3 (`unexplained_spend`) is kept in the record's codes but the member's exit no longer ends with it.

#### The host's recovery in the program (P5, INTERIM)

[MILESTONE-ONLY] MT-09, The host's INTERIM recovery (P5) by host-only timeout. Here: this subsection. Real 1.0: the design-2 host recovery: closes, rotation and forced exits, then sweeping its commitment outputs and the spare before E (E-5, open point 40). Designed: `spec/exit.md` 7.4.

The rules below wire the host's half of the engine into the program: one engine per hosted factory, planned from the batch that makes it live, started by the host's call (`local-api.md` 15.6) or by itself. Every one is INTERIM: it exists only while the tree carries 3.2's host-only leaves, and is deleted or re-decided at the re-import of #508 (open point 40).

**The host's profile check.** `gz_xe_plan_host` derives the tree's profile from the held tree's bytes, by the rule of `safety-rule.md` 12 (never from a slice flag, from the member's `tree_profile` record, which the host does not have, or from a balance report): the tree is **INTERIM** when every tree input below the root carries the host-only timeout leaf (`cltv ≠ 0`, with the Merkle root the leaf rebuilt from `cltv` and the host's factory key gives) and no output is a payout. Every output kind `tree.h` defines today is an INTERIM tree's, so the second half refuses only a kind the tree code does not define; a payout kind (#508) MUST be classified when it is added, and the engine's build fails until it is. A design-2 tree is refused by the first half, since its inputs carry no host leaf. The fields this rests on are tied to bytes a txid covers: each node's spent script MUST be its parent's output script, and every output a tree child spends MUST be the script in the node's own transaction (a channel output's script is not tied: a false one either holds the output or gives a sweep the chain refuses); the internal key's tweak is checked when the tree is verified. Anything else MUST be refused with `payout_tree`, and no plan is made. The profile is saved in `exit_plan` (field 18) and covered by the plan's digest; the channel outputs' host-leaf heights below in field 20.
- The engine MUST test `profile == INTERIM` before every start, manual or automatic, and before offering any output for a sweep, the spare-liquidity output included, and only then look at `cltv`. A field reused at #508 (a payout lock time stored in the node's `cltv`) can then never turn the sweep on.
- A channel output's host-leaf height is taken from **its own script**: the height of its host-only leaf when the output's Merkle root matches that leaf rebuilt from the node's `cltv` and the host's factory key, else 0, and an output with 0 is never offered. Slice 1.5's trees come from the pseudo-Spilman leaf builder, whose channel output copies the leaf transaction's script (3.2) [C at `50f7fa13`: `src/factory.c:1630-1633`]; once a caller's channel script is set, the output has no host leaf and is never swept.

Rationale: the engine sweeps the spare with no owed check, so without this check a design-2 tree, whose spare pays the leaf's member from E (3.1, H20), would be swept by the host. The signer derives the same profile from its own copy of the tree (`docs/notes/signer.md`, `host_sweep` check 2), so the program's word on the profile is never taken. Copying the input's height for a channel output would make the engine ask for a sweep the signer refuses, every tip.

**Slots and the plan before funding.** The program keeps one engine per hosted factory in a fixed table of **S exit slots**, S a build constant of the program allocated at start (each engine is large, about 1 MB at 800 transactions [R]). The host MUST keep, at every moment, (open hosted lobbies) + (hosted factories funded or live whose `exit_ended` is not saved) ≤ S.
- It MUST check this when the host opens a hosted lobby (`POST /api/v1/host/lobbies` answers `409 exit_slots_full`, `local-api.md` 14.4) and again before it signs any funding.
- A lobby's slot is held until no attempt of the lobby can go live: every funded attempt's funding is Dead (its input 0 spent by another transaction and buried, or the spend-back of H16 or H21 buried, `safety-rule.md` section 2), or the factory's `exit_ended` is saved. A lobby cancelled or out of its budget with a funding already broadcast keeps its slot. One slot per lobby covers all its attempts because H11's common input 0 lets at most one of them be funded, under H11's assumption of no reorganisation deeper than B.
- Before it signs the funding, the host MUST run `gz_xe_plan_host` on the held tree and the final signatures. If it refuses (`bad_tree`, `bad_signature`, `payout_tree`), the host MUST NOT sign or broadcast the funding, and the lobby fails with that reason.
- In the batch that makes the factory live, the composite runs `gz_xe_plan_host` again on the same bytes and saves `exit_plan` (`gz_xe_set_plan`). A refusal there (which the check before funding makes impossible) MUST still save the live record, with a durable attention item `host_recovery_unplanned`.

Rationale: a funding on chain with the members' coins in it and no plan could never be recovered by the program, and a factory made before P5 is given no plan later (the call answers `no_recovery_plan`). The invariant counts what can still go live, so a broadcast funding that may still confirm always has its slot.

**The automatic start.** The host's engine starts by itself. While planned and not started it holds one watch, on the funding outpoint, and receives the factory's tips. On a synced tip (as in "When the engine decides"), an engine holding a host plan with profile INTERIM that has not started MUST call the begin with reason `host_auto` when either holds:
- the tip is at least `auto_begin` = (the smallest `cltv` among the root kickoff's outputs) − A, that is E − 5 − A (E − 11 at A = 6);
- a transaction of the plan is counted confirmed: the funding outpoint's watch reports it spent by the root kickoff with at least one confirmation.

There is no setting to turn it off. An automatic start saves the same `exit_started` as the call, with reason 4 and the rate; it takes no destination index.
- **The planned engine's funding watch.** Spent by the root kickoff with one counted confirmation: the second rule starts the engine; a reorganisation after that is the started engine's business, and `exit_started` stays (harmless under INTERIM, since the started engine sends the kickoff itself). Spent by anything else: the plan MUST end only when that spender has B confirmations, as for a started engine. **A failed watch** (the spend is deeper than the view follows) MUST NOT be read as unspent: the engine sets a txid watch on the root kickoff (depth B); confirmed, or failed, starts the engine; synced with no confirmation means another spender. A failed watch already means the spend is deeper than the view follows, and the chain port MUST follow every watch at least B blocks deep before it reports one failed (watches are set at depth B, "Watches" above), so that spender has at least B confirmations and the plan ends at once, without waiting for a depth it cannot observe. The plan never ends without the txid watch's answer.
- **Ending a plan that never started.** It is saved as `exit_started` (reason `host_auto`) and `exit_ended` (`funding_spent_elsewhere`) **in one batch**, so the journal never holds an end without a start. No destination index is taken.

Rationale: before E − 5 nothing can be swept unless a member has published, and then the root kickoff is on chain and the second rule starts the engine at once, so no H_leaf or deeper sweep is delayed; when nobody has published, the factory stays off chain until E − 5 − A. The failed-watch and depth rules are the started engine's, so a planned engine never ends on a spend a reorganisation could undo and never stalls.

**The owed snapshot.** "No member below is owed" (H15) is the plan's owed bitmap, saved in `exit_plan` and fixed at `exit_started`.
- The composite builds it through one hook on the channel side. The hook MUST fail closed: from the slice that adds channels, a member with a channel record whose balance is unknown counts as owed. Until a channel engine exists the hook answers "no channels", so in Slice 1.5 the snapshot is empty, and under the zero-balance gate it stays empty for every INTERIM factory.
- A member's bit is never cleared after `exit_started`, and never set after it either: the plan is fixed then. A member whose owed state changes after the start is invisible to the engine. That is safe **only** because the member-side zero-balance gate (1.2; `safety-rule.md` 12) stops any member of an INTERIM factory accepting a balance; any INTERIM factory accepting a channel MUST reopen this rule first.
- The snapshot is INTERIM-only. No other code reads it; design 2 needs no owed list for the host.
- The spare-liquidity output has no owed check (H15). That is right for INTERIM only, where the spare is the host's liquidity and a member's balance would sit in the channel output, which is held; it is re-decided at #508 (open point 40).

**The host's transactions.**
- **The root kickoff** is sent **alone first**: the engine's `BROADCAST_PACKAGE` action carries the flag "parent alone first", and the program sends the parent alone to each server, and the package (P2) only to a server that refused the parent alone for its fee. This keeps the 240-sat anchor on chain. A server that needs the package can relay the child to the others, so the anchor may still be spent; that outcome is accepted. The kickoff MUST NOT be sent before the funding is buried (a TRUC transaction cannot have an unconfirmed version-2 parent).
- **A sweep** is built by the program's sweep port and signed by the signer's typed operation `host_sweep` (`docs/notes/signer.md`), never by a raw key. It MUST be version 3; spend exactly the engine's inputs in its order through the host-only leaf, or the spare's CSV leaf with sequence `spare_csv`; give every CLTV-leaf input sequence `0xfffffffd`; carry lock time equal to the largest `cltv` among its CLTV-leaf inputs (0 for a spare-only sweep); carry 64-byte `SIGHASH_DEFAULT` signatures; have **exactly one output**, paying the factory's sweep destination; and pay `ceil(rate × vsize / 1000)` where `rate` is the rate saved in `exit_started` (or in a later `exit_release` for released outpoints) and vsize is computed with 64-byte signatures. It has no anchor. A sweep whose output would fall below the P2TR dust limit (330 sat) is not made.
- The rate is the wallet's on-chain fee setting at the start (100 sat/kvB in Slice 1, `local-api.md` 18), not the tree rate; it is saved in `exit_started` (field 8).
- **The sweep's output.** Under BIP 431 a non-TRUC transaction cannot spend an unconfirmed TRUC output. The wallet MUST NOT spend a sweep's output until it is confirmed; a child of a sweep, if ever added, MUST be version 3 and at most 1,000 vbytes.
- No fee child is made for the host's steps in Slice 1.5, and the anchors are left on chain.

Rationale: version 3 lets a sweep below a server's floor be helped by a package later, at no cost, since its inputs are confirmed and it is far under the size limit. The fixed witness size makes the preview's vsize, fee and txid exact. The host pays its own sweeps at its wallet's rate, not at the rate it chose to spare members a package.

**The signer's tree after a start (TENTATIVE, 2026-12-08).** The signer signs a sweep only from a tree it holds (`docs/notes/signer.md` 2.3, `gz_sg_sweep_hold`), and it holds nothing across a restart. So the host saves the tree's build inputs in `exit_hold` when the check before funding passes, ahead of everything the funding's signature and broadcast save or send, and at every start, before the engine's first sweep, the composite rebuilds the tree from them by the tree rules, checks that the rebuilt tree has exactly the plan's transactions (count and every txid), and hands the inputs and the tree to the signer, which rebuilds the tree again with its own key aggregation and refuses unless the two agree byte for byte. A program that changed the record would give the signer another tree, which it refuses, or a tree whose host key is not the slot's own, which it refuses too (check 4). A factory whose `exit_hold` is missing, does not rebuild to the plan, or is refused by the signer is logged `host_recovery_unheld`; its engine still broadcasts the tree transactions it holds signed, but every sweep is refused (fail closed) until a start holds the tree. The record is never dropped while the factory's `exit_plan` is kept. The plan at live is built from those same inputs (kept in the factory's waiting exit slot, and loaded back into it from `exit_hold` at a start), so the plan and the signer's tree come from one source even when the lobby has closed and the program restarted before live (TENTATIVE, 2026-12-08). A factory checked by an older build, with no `exit_hold` yet, gets it in the batch of `exit_plan` that makes it live. An `exit_hold` with no plan after it, of a funding that never went live, keeps a waiting slot only while D33 counts its scope; a later check of the same lobby replaces it. The signer's room for trees is bounded (`GZ_SG_SWEEP_MAX_TREES`) and its signer lives for the whole run, so the composite gives a tree back (the port's `release`) when the factory's engine ends and when its slot is reused. At every start, before any sweep, the composite gives the wallet's receive allocator one past the highest index any `exit_destination` names, as a floor (the port's `dest_floor`). In this build `exit_destination` is saved in the batch of the factory's first `exit_sweep`, ahead of it, not in a batch of its own: the destination is taken while the engine builds that sweep, the receive mark is kept before the index is given, and the signer's pin lives only in its memory, so a crash before that batch costs one unused receive index and nothing else (TENTATIVE, 2026-12-08). The hand-back (`exit_dest_returned`) is not built yet.

**The sweep destination.** Every sweep of a factory pays one BIP 86 receive address of the host wallet (m/86'/coin'/0'/0/i), the factory's **sweep destination**.
- It is taken **lazily**: in its own batch, just before the factory's first sweep is signed. The index taken is the lowest handed-back index (below) when there is one, else the receive mark's next index (3.4, "One allocator"; `storage-encryption.md` 10.5), and the mark is then raised past it and kept before `exit_destination` is journaled, as for a payout index. A preview, a confirm and an automatic start take nothing; a preview shows the index this rule would take now (`local-api.md` 15.6). After a rollback of the mark file, the recovery floor of `storage-encryption.md` 10.5 keeps every taken or handed-back index below the next index.
- Every later sweep of the factory, a restart and a sweep made again reuse the saved index. A crash after the `exit_destination` batch reuses it, so the signer's per-scope pin and the journal agree.
- The wallet adds the index to its watch list when it is taken.
- A restore from a journal without the factory's `exit_destination` takes a new index at its first sweep; if the signer still holds a pin for the scope, the program reads that index from the signer and saves it instead.
- **Handing an unpaid index back.** At the factory's `exit_ended`, the index MUST be handed back (`exit_dest_returned`, in the `exit_ended` batch) when both hold: no sweep paying it was ever seen confirmed; and **every** sweep ever saved for the factory (`exit_sweep`), live, dead **or retired**, has at least one input known to be spent, with B confirmations, by a transaction other than that sweep. A retired sweep is neither dead nor settled, and only a conflicting spend B deep stops it confirming later. If an input of such a sweep has a failed watch, so that its spender is unknown, the engine MUST set a txid watch on that sweep (`WATCH_TX`, depth B), as for a step: synced with no confirmation means the sweep is not on chain and the input was spent by another transaction deeper than the view follows, so the sweep counts as conflicted; confirmed, or failed, means the index may have been paid, and it MUST NOT be handed back. The hand-back waits for that answer.
- A handed-back index MUST be reused only by a later sweep destination, lowest first, before any new index is taken; it MUST NOT be given to `POST /api/v1/wallet/address` or to a payout index.

Rationale: an index is taken only when a payment to it is about to be signed, so a plan that ends `funding_spent_elsewhere`, or whose every output is held, takes none; the hand-back closes the one case left (every sweep of the index dies with nothing left to sweep), so at most S recovery indexes are unused at once (3.4). **Privacy trade-off:** a handed-back index appeared in broadcast sweeps that never confirmed, so reusing it links the later factory's recovery to the first factory's tree in any mempool record. The tree already links every sweep of one factory, and no coin is at risk; keeping reuse to recoveries keeps the index out of addresses the person gives to others. A failed watch is not proof of a conflict, so it is settled by the sweep's own txid watch; an index that may have been paid is never handed out again, and is then a used index found by the scan.

**A sweep below every server's floor.** The engine would retire such a sweep after 6 tips and make it again at the same rate, for ever. Instead:
- The program classes each server's refusal of a broadcast as `fee` (Core's `min relay fee not met`, `mempool min fee not met`, `insufficient fee`, and each server kind's wording for the same), `non_final`, `missing_inputs` or `other`, and passes the class with the broadcast result. A retirement counts as a **fee retirement** only if, at the sweep's last broadcast, every server that answered refused it with class `fee`; it is saved with `exit_sweep_done` field 8 (`fee_refused`).
- `non_final` (an early sweep, or a reorganisation below the lock time), `missing_inputs`, every other class and an unreachable server MUST NOT count.
- `insufficient fee` also comes from a replacement refused against an older sweep of the host's still in that server's mempool (after a release, or with a new grouping). Counting it can hold an outpoint whose older sweep then confirms; that is harmless, since the older txid is among the 16 done sweeps and settles the outpoint.
- The engine keeps a count per **sweepable outpoint** (a leaf node has three: its tree input, its channel output and its spare), not per input set, rebuilt at a start from `exit_sweep_done` and `exit_release`. An outpoint that has been in two fee-retired sweeps is **held**: never offered again until released. The retirement that holds an outpoint is saved with how 4 (`held_below_floor`), and the program raises `host_sweep_below_floor`.
- **Release.** After a start, the recover preview lists held outpoints under `releases` (`local-api.md` 15.6); the preview applies the signer's fee-share and dust rules (`host_sweep` check 10: at most 5% of the value swept, an output of at least 330 sat) to every re-made sweep, and an outpoint whose sweep would break them stays held and is listed under `held` with `why: "fee_share"`, never under `releases`; its confirm saves `exit_release` with the outpoints it lists and the rate, in one batch with the spent preview id, and resets their counts. The engine offers them at the next synced tip at that rate. A restart MUST rebuild a released outpoint's sweep at the rate saved in `exit_release`, not the `exit_started` rate.
- No same-txid claim is made for released outpoints. A lower-rate sweep still held by a server is replaced only if the new one pays a higher rate and at least the old fee plus the incremental relay fee on its own size (Core's replacement rules); otherwise the old one may confirm. The engine MUST accept either (the old txid is among its 16 done sweeps). A release at the same rate holds again after two more fee retirements, so when the hold came from a server's floor above the wallet rate the interface offers a higher one.
- No rate rises automatically.

Rationale: a loop that signs one sweep per 6 tips and puts nothing on chain helps nobody. Counting per outpoint lets the hold fire although grouping changes the input set; counting only fee refusals keeps an early or reorganised sweep from holding good inputs. On today's servers 0.1 sat/vB is accepted alone, so the hold is not expected to fire in Slice 1.5.

**The preview.** `gz_xe_preview_host(x, tip, out)` is a pure core function beside the engine. It walks heights from `tip` assuming no new spends and applies the **same due test** the engine applies at each tip (one function, shared with the sweep step), modelling the 32-input cap, the 16 live sweep slots, the spare's delay and the automatic start's rules. The program fills each sweep's txid by asking the sweep port to build it **unsigned**: the txid does not cover the witness, so a sweep signed later with the same inputs, output, rate and lock time has the same txid. The schedule is a forecast: it holds while the chain does what it assumed and the program runs unlocked, with a free sweep slot, at each due height.

**Which tip the host judges by.** The host's engine decides by the chain view's counted tip, not by the tip estimate of 4.6 (a deviation from 4.6's MUST for the host's sweeps only). Consensus enforces each lock time, so a sweep sent early is refused as not final and sent again, and nothing is lost when nobody is owed. A test build may make the engine broadcast a correct sweep K tips early (`--test-sweep-early K`); it is saved as `exit_sweep` before its first broadcast, and its `non_final` refusals never count as fee refusals.

**Reorganisations** (the engine's rules, kept).
- A step or sweep journaled `confirmed` is made missing again only by a report of its own txid at 0 confirmations, then rebroadcast.
- A sweep whose input's parent leaves the chain is unseen for 6 tips and retired; its inputs are offered again once the parent is back and the height reached. A reorganisation below a sweep's lock time makes nodes drop it as not final, and that refusal never counts as a fee refusal.
- A sweep is settled only at B confirmations. **Assumption: no reorganisation deeper than B** (as `safety-rule.md` H11). Nothing is owed in these factories, so the worst case of a deeper one is coins the host must sweep again.
- The automatic start's second rule fires at one confirmation; a one-block reorganisation afterwards leaves `exit_started` in place, which is harmless under INTERIM.

**While the program is locked.** A locked Slice 1 program runs no engine (`local-api.md` 4.7): no automatic start, no sweep, no attention item. The recovery runs whenever the program is unlocked, signed out included, and resumes from the journal at the first unlock after each start. Nothing is lost by waiting: nobody else can take a timed-out output except by publishing the next pre-signed tree level, which keeps the coins in the tree. A headless host MUST be unlocked after every start for its recovery to run.

**A start.** From the journal the engine reads its `exit_plan`, `exit_started`, `exit_step`, `exit_sweep`, `exit_sweep_done`, `spend_seen` and `exit_ended`, and on the host `exit_destination`, `exit_release` and `exit_dest_returned`. A `spend_seen` for an outpoint the plan does not name is ignored. The host's engine rebuilds each sweepable outpoint's fee count from `exit_sweep_done` and `exit_release`, and each released outpoint's rate from its latest `exit_release`. An `exit_ended` with no `exit_started` before it, or in its own batch, is a corrupt journal; an `exit_started` and an `exit_ended` in one batch are accepted (a plan that never started, "The automatic start"). An automatic start whose batch was not durable before a crash simply starts again at the next synced tip. Its start first rebroadcasts every step whose last `exit_step` is `sent`, each with its child, and every sweep not done, then sets its watches again (6.3: "the start step rebroadcasts every sent step and its child before anything else"); a step `sent` or a sweep whose save was stored but whose broadcast was lost in the crash is therefore sent at the start. More than 16 sweeps not done is a corrupt journal. Every other decision waits for the watches, as above. An exit that has ended sets no watch and sends nothing.

**Records (Slice 1.5's fields).** TLV streams (`messages.md` 4.2), big-endian integers, every field required unless marked. Types from `journal.md` 9.1, plus `exit_sweep` (`0x00070010`) and `exit_sweep_done` (`0x00070012`), new here, and (P5) `exit_destination` (`0x00070014`), `exit_release` (`0x00070016`) and `exit_dest_returned` (`0x00070018`). "Host only" fields and records are required for the host and absent for a member.

| Record | Fields |
|---|---|
| `exit_plan` | 0 scope (32); 2 role (1: 0 member, 1 host); 4 funding outpoint (36: txid, then the index as u32); 6 E (u32); 8 member position (u32; host: 0); 10 A, B, M, M_host (4 × u32); 12 the transactions (count × 74 bytes, each: txid 32, parent u16 (0xffff the funding), parent_vout 1, kind 1, depth 1, n_out 1, first u16, count u16, cltv u32, input value u64, channel value u64, spare value u64, spare delay u32); 14 the steps (per step: transaction index u16, signed length u16, signed bytes); 16 owed members (32 bytes, one bit per member, member 0 the low bit of the first byte): required for the host, absent for a member; 18 the derived tree profile (1: 1 INTERIM; any other value refused at load, since a plan is made only for an INTERIM tree): host only; 20 the channel outputs' own host-leaf heights (count × u32, one per transaction in field 12's order: a leaf transaction's is its `cltv` when its channel output's script carries the host leaf, else 0; every other transaction's is 0; any other value refused at load): host only. Field 12's `cltv` stays the height on the transaction's input, which a leaf transaction's input sweep needs |
| `exit_started` | 0 scope; 2 reason (1: 1 `user`, 2 `deadline`, 3 `host_recover`, 4 `host_auto`); 4 tip (u32); 6 unassigned; 8 the sweeps' fee rate in sat/kvB (u32): host only |
| `exit_destination` | Host only. 0 scope; 2 the sweep destination's receive index (u32). Saved in its own batch before the factory's first sweep is signed, after the receive mark is raised past the index and kept; at most one per factory |
| `exit_release` | Host only. 0 scope; 2 the rate in sat/kvB (u32); 4 the released outpoints (count × 36, at least one). Saved in one batch with the spent preview id and the `request_id` of the confirm |
| `exit_dest_returned` | Host only. 0 scope; 2 the receive index handed back (u32). Saved in the `exit_ended` batch, only under the hand-back rule |
| `exit_hold` | Host only, TENTATIVE (2026-12-08). 0 scope; 2 the signer slot's epoch (u32); 4 its key index (u32: the host factory key is at key index + 1); 6 the level list (`interior || leaf_kind`, 1 byte each); 8 fixed levels (u8); 10 the host's factory key (33 bytes); 12 the members' factory keys in tree order (33 bytes each; their number is the member count); 14 the end height (u32); 16 the tree fee rate, sat/kvB (u64); 18 the spare's delay (u32); 20 the funding outpoint (txid then index, 36 bytes); 22 the funding amount (u64); 24 the funding script (34 bytes). Saved when the check before funding passes, ahead of the funding's signature (a factory checked by an older build: in the batch of `exit_plan` that makes it live); once the factory has a plan, at most one, never changed; before it, a later check of the same lobby saves a new one that replaces it |
| `exit_step` | 0 scope; 2 step index (u16); 4 txid (32); 6 state (1: 4 `sent`, 5 `confirmed`, 6 `buried`, the `local-api.md` 16.3 list counted from `pending` = 1); 8 height (u32: the tip when sent, the block when confirmed or buried); design 2 (S4, 2026-12-08): 10 kind (1: the bundle's step kinds, 4 `payout`, 5 `distribution`), 12 for a payout the shared outpoint it spends (36) |
| `exit_sweep` | 0 scope; 2 txid (32); 4 the signed sweep (at most 8,192 bytes); 6 tip (u32) |
| `exit_sweep_done` | 0 scope; 2 txid (32); 4 how (1: 1 settled, 2 dead, 3 retired, 4 `held_below_floor`: retired after fee refusals, and at least one of its inputs is now held); 6 tip (u32); 8 `fee_refused` (u8: 1 when, at the sweep's last broadcast, every server that answered refused it with class `fee`, else 0; always 1 with how 4): host only |
| `exit_ended` | 0 scope; 2 `ended_how` (1: 1 `tree_path_done`, 2 `host_timeout`, 3 `unexplained_spend`, 4 `host_timeout_recovered`, 5 `funding_spent_elsewhere`; design 2, S4 2026-12-08: 6 `all_signed_close` (closed by a close every signer signed), 7 `moved` (rotated into a new factory), 8 `left_alone`, 9 `forced_by_host` (the host's current commitment, before E), 10 `paid_at_end_date` (tree, channel or spare payouts), 11 `distribution_paid`, 12 `host_commitment_after_end` (the host's current commitment won the race after E), 13 `penalty_taken`, 14 `void_funding` (C4(d)), 15 `mixed` (several outputs ended differently)); 4 height (u32); 6, design 2: per output the member received, its outpoint (36), amount (u64) and which of values 6 to 14 paid it. Values 1 to 5 keep their numbers. May share one batch with `exit_started` only for a host plan that ends `funding_spent_elsewhere` without having started |
| `spend_seen` | 0 scope; 2 outpoint (36); 4 spender txid (32); 6 class (1: 1 S1, 2 S2, 3 S3, 8 S8, 9 S9a, 10 S9b); 8 height (u32) |

**Requirements.** The engine MUST save `exit_step sent` before the step's first broadcast and `exit_sweep` before the sweep's, MUST NOT broadcast a step whose parent is not confirmed, MUST NOT broadcast a step it has seen confirmed, MUST NOT treat a failed watch as unspent, MUST NOT end on another spender before B confirmations, MUST NOT offer an output for the sweep before its timeout or with an owed member below it, MUST NOT publish any leaf but the member's own, and MUST classify a spend before acting on it. The program MUST supply the signature verifier, MUST carry out a `BROADCAST_PACKAGE` as `action.h` says (a package, or the fallback), and MUST give the engine the tip estimate of 4.6 once it has one (P4).

On the host (P5, INTERIM), the engine MUST NOT plan, start or offer any output (the spare included) unless the profile derived from the held tree's bytes is INTERIM; MUST start by itself under the two rules of "The automatic start"; MUST NOT end a planned engine on another spender before B confirmations or read a failed funding watch as unspent; and MUST hold an outpoint after two fee retirements and count no other refusal. The host's program MUST keep the slot invariant, MUST plan before it signs a funding and sign none it cannot plan, MUST build the owed snapshot fail closed, MUST take the sweep destination only in its own batch before the first sweep is signed and hand it back only under the hand-back rule, MUST have every sweep signed by the signer's `host_sweep` operation, MUST class each server's refusal, and MUST NOT spend a sweep's output before it is confirmed.

**Rationale.** Watching inputs rather than txids gives one report per edge that says both "this step is on chain" and "something else took this output", so the engine needs no second watch per step and sees a reorganisation as the same report with 0 confirmations; a txid watch is added only where an input's watch cannot answer. Deciding only on synced views is what makes "publish only what is missing" true after a restart: a step a sibling already confirmed is never sent again. Disjoint sweeps avoid replacing the host's own transactions, which would need a fee policy the INTERIM path does not deserve; retiring a sweep nobody has seen gives a stuck one back without a replacement.

## 7. Every path: 35 paths, step by step

Each path: **status** (S specified, G specified with gaps, N not yet specified), the rule set it runs under, then numbered steps. Every step says who acts, which transaction, its lock time or deadline, who pays the fee and how. **Watches** says what the member's wallet watches for (by outpoint and txid, section 8). **If a step fails** says what follows. Transactions are those of section 3; T1 numbers at the signet constants. "Pre-signed at the tree rate" means the host has already paid that rate and the anchor (5.9); "who pays" names who pays any fee beyond it.

### 7.1 Creation

**C-1. Creation refused or aborted before any signature.** S · both · Slice 1
1. The member rebuilds the tree (and, under design 2, every payout on its payout path) from the proposal and checks C1, C5, C8, C8a and 3.3. Deadline: the step timeout (60 s) inside the signing budget (10 min).
2. On a failed check, or a broken nonce step, the member sends `round_abort` with its reason. Nothing is signed. No transaction, no fee.
3. The host starts another attempt; the same funding outpoint may be reused, because no partial signature exists.
- Watches: nothing on chain.
- If a step fails: an `round_abort` that never arrives ends at the step timeout; the lobby returns to waiting.
- Ends with: nothing owed, nothing lost.

**C-2. Creation aborted after partial signatures.** S · both · Slice 1; test S9
1. Before sending partial signatures (tree and, under design 2, payouts), the member saves its exposure record (C7).
2. The round breaks. The member asks `round_status_request` at every reconnect.
3. After one signing budget on its own clock it marks the creation Abandoned.
4. The host's next attempt builds a **new funding transaction with the same input 0 as the old one** (H11); the host pays its fee. Members refuse any other tree on the old outpoint (reason 11).
5. When a spend of funding input 0 is buried, the old record is Dead, unless that spend is its own funding (C4(d)).
- Watches: input 0 of the lobby's funding transactions (outpoint spent), once per lobby within the watch budget (`safety-rule.md` C7); the old funding txid.
- If a step fails: if the host funds the old attempt anyway, it is C-6: live only if C11's re-check passes. Payouts in the exposure set pay the member and cannot hurt it.
- Ends with: nothing owed, nothing lost.

**C-3. Understudy and several attempts under one ready check.** G · both · 1.0.0; tests S23 to S25
1. The host's lobby replaces seats that did not answer, or that dropped mid-signing, with standby seats in join order, and checks each seat's minimum member count against the new set.
2. If enough remain and the budget allows, the host sends a new signed `start` naming attempt n + 1 under the same check.
3. If any partial signature of attempt n was released, the new attempt uses a new funding plan under H11 (host pays).
4. Everyone makes fresh nonces; every member rebuilds the new tree and payouts and re-checks C8.
5. A late outcome of attempt n changes nothing.
- Watches: as C-2 for any attempt in which it released partial signatures.
- If a step fails: fewer than the minimum remain, or the budget is spent: the lobby ends Failed (reason 3).
- Gaps: lives only in `docs/notes/composite-node.md` 9.6; `messages.md`, `journal.md` and `signing-round.md` do not yet carry the attempt number or standby seats (open point 13).

**C-4. The host never funds, a member withholds its acknowledgement, or the host withholds the payouts.** S · both · Slice 1; tests S5, S10, S35
1. Without every `round_ack` the host does not fund (H1); it starts again without that member on a new outpoint.
2. A member that acknowledged watches the funding txid and funding input 0 (C4(d)).
3. 36 blocks after its acknowledgement: Abandoned (`creation_abandoned`, still watched).
4. Funding input 0 spent elsewhere and buried: Dead (`creation_dead`).
5. Design 2: the host collects the partial payout signatures and the co-signed commitments 0 but never sends the aggregated payouts. The member does not send its acknowledgement (3.3), so the host cannot fund (H1); the member treats it as step 1 (`round_abort`, reason "payouts missing") and the creation ends Abandoned, then Dead as above.
- Fee: none, or the host's own spend of its coins.
- If a step fails: a funding that appears later is C-6.

**C-5. The funding does not confirm; the host abandons it (spend-back).** G · both · test S21, S22
1. Before its deadline (the latest member deadline plus burial) the host may bump the funding only by a child on its own change output (H16); it pays.
2. At the deadline the host broadcasts the **spend-back**: funding input 0 back to its own wallet, with other host coins added for its fee when needed, at the smallest fee that replaces the funding and its child. The host pays. The lobby is shown Failed, without a `cancel` yet.
3. When the spend-back is buried, every member's record ends Dead (C4(d)), and `cancel` goes to every seat. The spend-back comes first so that a funding mined before it still finds every seat open and goes live for each member whose C11 re-check passes (H1).
- Watches: funding txid and input 0.
- If a step fails: the funding is mined first. No `cancel` has been sent, so every seat is still open: the factory is live for each member whose C11 re-check passes, and funded, not live for the others (`safety-rule.md` section 2) (S22). A host that sends `cancel` before the spend-back is buried makes it funded, not live for every member (H1). **Accepted liveness cost** (reviews of #138): until the spend-back is buried, at 0.1 sat/vB possibly for many blocks, each member's seat stays open and counts toward its `max_joined`; a member may leave, at the price of a funding that wins the race being funded, not live for it.
- Gaps: H16 lacks the spend-back exception; no member wording for "the host gave up"; no vector for the spend-back's fee.

**C-6. The funding is buried after the member's deadline.** S · both · test S6
1. The member, still holding the whole signed tree and payouts, re-runs the time checks of C5 and C8 (and, under design 2, `messages.md` record 24's bounds at the counted tip) at that moment.
2. If they pass, the factory becomes live and its plan is armed; otherwise it stays Abandoned and watched.
- Fee: none.
- Watches: the funding txid to B and funding input 0, as before.
- If a step fails: a check that fails leaves the creation Abandoned and watched; a funding input spent elsewhere later makes it Dead.

**C-7. The host replaces the funding by fee.** S · both · test S8 (negative)
1. The replacement has another txid; the signed tree and every payout can never be used.
2. The member reaches Dead when the replacement is buried: `creation_dead`, cause `funding_replaced`, "Nothing was owed."
- Fee: the host. Rules: H16, C4(d).
- Watches: funding input 0 (a replacement that does not spend it leaves the creation Abandoned until input 0 is spent, which is fail-safe); the replacement's txid to B.
- If a step fails: the original funding is mined after all: the tree is valid again and C-6 applies.

**C-8. The funding is reorganised out before burial.** S · both · later (own node)
1. Nothing was live. The member returns to awaiting funding.
2. The same txid confirming again keeps the tree and payouts valid; anything else spending a funding input is C-4 step 4.
- Fee: none. Watches: block disconnected events; the funding txid and inputs.
- If a step fails: the funding never returns: C-4 (Abandoned, then Dead).

**C-9. The funding is reorganised out after burial, or double-spent.** S (detection only; not defended) · both · later
1. Payments stop (not live, C11). Dates are kept; any exit step or payout is rebroadcast if the funding returns.
2. If a funding input is buried in another transaction, the tree and every payout are void: `ended_how = void_funding`, `funding_double_spent`, the amount lost recorded.
- Ends with: the member loses what it received in that factory. Listed in `safety-rule.md` 11.
- Fee: rebroadcasts only. Watches: block disconnected; every funding input.
- If a step fails: nothing defends it; the loss is recorded and shown.

**C-10. Restore during creation.** S · both · Slice 1; test S11
1. A restored wallet draws a new restore epoch and never derives an old key.
2. A replayed proposal naming the old key is refused (reason 12). The member loses its seat and joins again.
- Fee: none. Watches: any funding it acknowledged before the backup, if the backup records it (C-4).
- If a step fails: the old seat's funding confirms anyway: the member cannot sign with the old key, so it is X-5's case for a factory the backup does not know.

### 7.2 Normal ends

**E-1. The cooperative close (all signers).** G · both · **Slice 1.5** (owner, 2026-12-09: Slice 1.5 graduates only with it), zero-balance form, S14 (`close.md` 3.1, 12.2); with balances from Slice 2. **Specified in `close.md`** (2026-12-09), which replaces this entry's former text.
1. The host checks that every member can sign (`close_check`): every channel quiet, no HTLC in flight; each member pauses its channel (C9).
2. One tier, one item: one transaction spending the funding output, version 3, nSequence 1, lock time 0, paying each member exactly its balance b (its current commitment's main output, `channel.md` 4.5) to its `payout_script`, the host the rest, and a P2A anchor last; fee at a rate at least R, from the host's share (`close.md` 3).
3. Each member runs `safety-rule.md` C40, records the exposure, then signs; its channel stays paused until the funding output is spent and buried (C13). The host combines and broadcasts; every member that holds the close broadcasts it too.
4. At burial: `ended_how = all_signed_close`, the amount recorded; every pre-signed transaction on the funding output is dead; the watches end (`close.md` 8).
- Who and when: the host proposes, while Live and before E; a member's wallet signs on its own from E_life, before that only with the person's approval (`close.md` 4).
- Watches: the funding output (class S6 when spent by the close); the close's txid to B; every earlier duty until then.
- If a step fails: a silent or refusing member means no close, and nothing changes; the host moves or forces members one by one (E-2, H-1). A close left Unfinished is an offer under design 2 (6.1; `close.md` 7.1); a held close is broadcast by the member itself.
- Design 2 note: a member gives up nothing of value by co-signing a close that pays its balance, but it would be paid its capacity if it waited for E. Honest wallets MUST co-sign a close that passes the safety rule (`close.md` 4); the design relies on cooperation here (topic 1143 posts 12 and 15, topic 1242 post 1 [S]).
- Gaps: one missing member (open point 12; `close.md` open point 1).

**E-2. Rotation by paying across.** G · both · later (M4)
1. From E_life the host offers the next factory.
2. The member joins, signs and waits for burial of the new factory (C11).
3. It pays its balance from the old channel to the new one through the host, before `move_by` (design 2: before the host's `host_spare_by` for it, less the route's allowance).
4. Design 2: the old factory still holds a payout of the member's capacity. The host recovers it only with every member's signature (E-1, E-3) or by forcing the member out (H-1, a zero-balance commitment) before E. This is the host's main cost path, so **open point 11** (a release the member can co-sign alone) MUST be settled before rotation is built, not with it.
5. INTERIM: the host recovers by its timeouts once nobody below is owed (E-5).
- Fee: the routing fee is the member's; the host's recovery is the host's.
- Watches: the new factory as usual; the old one until it ends.
- If a step fails: the payment does not arrive by `move_by`: the member stays (E-4).
- Gaps: `move_by` under design 2 depends on the host's constants, which the member cannot check (open point 2); successor lobbies are not designed.

**E-3. Rotation by closing into the new factory.** G · both · later (M4)
1. Tier 1: the whole new tree, its payouts (design 2) and opening channel states.
2. Tier 2: one transaction from the old funding output to the new one, signed by every signer of the old root, with a P2A anchor; the host pays (5.1).
3. The host broadcasts; members refuse payments in the old factory from signing (C13).
- If a step fails: any signer missing: fall back to E-2 for the members present.
- Gaps: opening channel states inside a round (`signing-round.md` 14.2); no anchor or fee rule in upstream's rotation drafts (#471) [PR].

**E-4. Left behind at rotation.** S · both · Slice 3 / M4
1. The move window passes; the old factory still holds a balance for the member. The wallet shows `left_behind`.
2. Design 2: the member waits, with its wallet or a watcher running at least once per watch interval (O-1). Either the host forces it out (H-1: the balance arrives on the host's commitment, the member sweeps it) or, from E, the member's wallet publishes the payouts (6.4). The host's cost is open point 11.
3. INTERIM: the automatic exit runs by `leave_by` (6.3); the member pays its path's fees.
- Watches: the path and the channel output; payouts from E.
- If a step fails: design 2 has no failing step for the balance; INTERIM, a late exit loses to the host's timeout from H_leaf + 1 (H-2).

**E-5. The host recovers an emptied factory.** S · both · Slice 1.5 (S1, S4) INTERIM
- **Design 2**: there is no timeout to recover by. The host recovers the funding only by a friendly close (E-1) or a rotation close (E-3) with every member's signature, or, member by member, by forcing out (H-1) and then sweeping its own outputs and the spare liquidity (CSV 144). Whatever is still unspent at E goes to the members.
- **INTERIM** (how Slice 1's host gets its signet coins back): 1. the host publishes the root kickoff from its held tree; 2. from block E − 5 + 1 it sweeps each root output alone through its timeout leaf, one transaction for several; 3. deeper outputs, if a branch was published, at their own heights. Never an output with an owed member below (H15). The host pays (H7).
- Watches (member): class S2 (INTERIM) on its path's outputs; nothing to do when owed nothing.
- If a step fails (INTERIM): a member below an output turns out to be owed something: the host MUST NOT sweep it (H15) and forces that member out instead (H-1).
- Replaced by: the design-2 bullet, at the re-import of #508.

**E-6. End-date payout, with the host.** S · design 2 · Slice 3; test S34
1. The host has moved or forced out everyone it could; for any member still in the factory at E it has lost capacity minus balance and the spare liquidity under that member (H20).
2. At tip E, the host MAY broadcast the distribution transaction (funding unspent) or the payouts it holds; it pays nothing for them and gains nothing.
3. Each member's wallet (or watcher) runs 6.4 from tip E: distribution transaction if the funding is unspent, else the payouts down its path, each with an anchor-only child; the host prepaid each payout's fee at the tree rate and its anchor (5.9); the member pays any further fee (5.3).
4. Payouts confirm from block E + 1; the wallet records `paid_at_end_date` with the amounts.
- Watches: every shared output on the payout path, the payouts' txids, their anchors (S9).
- If a step fails: a payout not confirming is rebroadcast and bumped; no one else can take the output alone, so the only cost is waiting. A competing mempool spend (the host's late tree transaction or commitment) is replaced by a package (6.4 step 2) or, if it confirms, followed (it pays the balance, or leads to further payouts).

**E-7. End-date payout, without the host.** S · design 2 · Slice 3; test S34
1. The host is gone (or hostile and silent). Nothing it can do changes any member's payout after signing.
2. Same as E-6 steps 3 and 4, with no host action. Shared payouts deduplicate: the same bytes for every member under the output, the same anchor-only child.
3. If the host published the root kickoff (voiding the distribution transaction) and left, members publish the payouts of the root's outputs and below [PR #508 test "kickoff"].
- Fee: the tree rate and the anchors, prepaid by the host (5.9); anything above them, the members, through anchors or their own payout outputs.
- If a step fails: as E-6. A member whose wallet never runs again is paid when anyone publishes its payouts (a sibling's payout above it pays it too).

### 7.3 Leaving alone

**U-1. One member leaves alone.** G · both · tree half in 1.5 (S2); with a balance in Slice 3
1. A trigger of 6.1 fires (design 2: a payment date, a host fault, an unfinished round, the person; INTERIM also `deadline`, `host_silent`, `left_behind`, `host_forcing`).
2. The member runs 6.3: freeze, choose the commitment, then for each missing step: the root kickoff (if not on chain), each fixed kickoff to depth d − 1, the leaf kickoff, the leaf transaction, one level per block, each pre-signed at the tree rate, which the host prepaid (5.9), sent alone or, where every server refuses it alone, with its anchor-only child (or a wallet child). The member pays every child.
3. The member completes its signature on its latest commitment and broadcasts it (unlocked). Design 2: not after E unless a payment needs it (6.3 step 5).
4. At B confirmations: claim incoming payments before h; later sweep its outputs. No deadline for the sweep.
- Deadlines: design 2: only payment dates; INTERIM: `leave_by`, `step_due(i)`, commitment buried by `last_safe_confirm`.
- Watches: every path output and anchor, the channel output, then the commitment's outputs.
- If a step fails: design 2: a step stuck past E is overtaken by the payouts of the outputs still unspent; INTERIM: from H_leaf + 1 the host can take the channel output alone (H-2), shown as `exit_missed`.
- Ends with: the member its balance less fees; the host its side and, 144 blocks after the leaf transaction, the spare liquidity (design 2: unless E comes first, then the member); neighbours untouched.
- Gaps: steps 3 and 4 wait for `channel.md` (CH-1 to CH-13); package broadcast is missing from the chain port.

**U-2. Several members leave.** S · both · tests S3, S4
1. A later member publishes only what is missing: shared levels are the same bytes with the same anchor-only child, so nothing conflicts.
2. Each level already confirmed shortens the next member's path (INTERIM: its `leave_by` moves A later per step).
- A neighbour who stays: funds, channel and dates untouched. Once the root kickoff is buried it can no longer take part in a friendly close or rotation close; it moves by paying across, waits for E (design 2), or leaves alone. Shown as `branch_partly_on_chain`, `important`, never `at_risk`.
- Watches: S1 on path outputs; S9 on shared anchors.

**U-3. Every member leaves (the host vanished after funding).** S · both · Slice 3; 128 and 512 members on regtest later
- **Design 2**: 1. each wallet shows `host_not_answering` and, after `HOST_SILENT_OFFER`, offers leaving now (6.1); 2. by default every member waits for E, its wallet or a watcher running at least once per watch interval (O-1); 3. from tip E each runs 6.4; the distribution transaction (or the root's payouts) pays everyone at once. Fees: one shared payout per output, its tree-rate fee and anchor prepaid by the host (5.9), bumped further by whichever member needs it first.
- **INTERIM**: each member leaves alone on `host_silent` (1,008 blocks) or `leave_by`. With the host gone nobody holds the timeout key; a host that returns can still sweep what is left after its timeouts.
- If a step fails: design 2, a member that waits and never comes back is still paid when any sibling publishes a payout above it.

### 7.4 The host's actions

**H-1. The host forces a silent member out.** G · both · Slice 3 (S18)
1. Trigger (host side): member m, still owed something or still covered by a payout, has not moved or left by `host_spare_by(m)` (design 2, H6; at the latest `host_force_by(m)`, losing the spare liquidity) or, INTERIM, by draft 2's date (H17).
2. The host publishes m's missing path steps, one level per block, paying each child from its own wallet (H7).
3. Once the leaf transaction is confirmed, the host publishes **its own latest commitment** of m's channel, co-signed by m (H19), with its child; the host pays.
4. Its commitment MUST be confirmed by block E − (B − 1), so that it has B confirmations at tip E, before any payout can be mined (block E + 1); then the channel's payout can no longer be used. m's balance sits in an output only m can spend, with no deadline.
5. After the leaf transaction has S_spare confirmations (the proposal's value, 144 by default) the host sweeps the spare liquidity; started at `host_spare_by(m)` this is before E + 1, so the spare-liquidity payout never pays m (decision of 4.4). After W the host sweeps its own side.
- Member's wallet: watches the path outputs (S1), the channel output (S4: the host's current commitment), and the commitment's outputs; on S4 it claims released incoming payments before h and sweeps its output when unlocked; `ended_how = forced_by_host`.
- If a step fails: the host stops halfway or is late: design 2, the payouts of every unspent output pay m from E (the host's loss); INTERIM, m's trigger `host_forcing` finishes the path before H_leaf.
- Gaps: the host's commitment needs `channel.md` (CH-11); until then this path exists only as H17, a policy.

**H-2. The end-date race.** S · both
- **Design 2 (who wins at E)**: the competing spends of the channel output after E are the host's co-signed commitment (pays m its balance) and the channel payout (pays m its output less fee and anchor, at least its capacity: 5.9). Whichever confirms, m gets at least its balance. A **revoked** host commitment is a third competitor, before and after E: it pays the host its older share, and only m's penalty within W answers it (O-1). For tree outputs the competitors are the next pre-signed tree transaction and the payout; both lead to m being paid. Nobody can take m's balance [R].
  1. The host's current commitment confirmed by block E − (B − 1) (B confirmations at tip E): the host has won its own balance back.
  2. Otherwise, from block E + 1, whichever of the two the miners take. The host bumps its commitment's anchor; the member bumps its payout; the member is indifferent.
- **INTERIM (H_leaf)**: 1. the member wins if its commitment is confirmed by block H_leaf − (B − 1); 2. the host wins if the channel output (or an output above it at its own later height) is unspent at block H_leaf + 1: one host signature, lock time h; 3. published early, the host's spend is not final; 4. both in one mempool at H_leaf + 1: a miner's choice. The host's win takes m's balance (`host_timeout`, `exit_missed`, amount recorded); honest host software never does this to an owed member (H17). **Replaced by** the design-2 race at the re-import of #508.
- Watches: S2 (INTERIM), S4, S12.

**H-3. The host takes the spare liquidity.** S · both · 1.5 (part of S2)
1. 144 blocks after a leaf transaction confirms, the host alone spends output 1; it pays.
2. Design 2: if the leaf transaction was confirmed later than E − 144, the spare-liquidity payout is valid first (from E + 1) and pays the leaf's member; the host can still race it from 144 blocks after the leaf transaction.
- Member's wallet: records S3; nothing shown as a problem. Under design 2 it publishes the spare-liquidity payout at E if the output is unspent.

### 7.5 Old states

**O-1. The host publishes an old channel state.** G · both · Slice 3 (S17)
1. The watch engine sees the channel output spent by a revoked host commitment (S5), before or after E.
2. It broadcasts the penalty, pre-signed at revocation as a ladder of fee rates (CH-5), each rung sent when its relative lock allows (5.4), each rung replacing the last, with no anchor (5.4, CH-17); the fee comes from the swept value. **P4 (tentative owner decision 2026-12-07; option C): one penalty per output.** One penalty ladder sweeps the commitment's `to_local` output, and one ladder per payment output sweeps that output; each pays the factory's `payout_script` (CH-OP-1). They are never combined, because under two-stage payment outputs the cheater's HTLC transaction can spend a payment output first and would invalidate a combined penalty, `to_local` included. Deadline: `penalty_send_by` = c + W − B − A − M. After a restore, if only the penalty record survived (CH-19), the wallet builds and signs the ladder then, under C12's exception (CH-18). *(Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.)*
3. **Two-stage payment outputs with fixed second-stage txids (CH-OP-2, option C; tentative owner decision 2026-12-07).** If the host's HTLC transaction spends a payment output before that output's penalty confirms, the watch engine broadcasts the second-stage penalty, pre-signed at revocation against the HTLC transaction's known txid, as a ladder with no anchor, by `second_stage_unlock_by` = s + W − B − A − M. Upstream's single-stage outputs (the cheater's own claim waits `to_self_delay` [C: upstream `src/channel.c:2376`, `:2525`]) are not used. *(Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.)*
- Locked: the watcher sends the pre-signed ladders from `watch.gzp`, second-stage penalties included; a tower holding the state's blob does the same (`watchtower.md`). When no copy holds the ladders (a restore with no counting copy, 6.7), an unlocked wallet can sign the `to_local` penalty from the penalty record (CH-18) but not the payment-output penalties of either stage; those outputs are lost: at most `UNPROTECTED_MAX` for a member that never had a counting copy (CH-20 (a)), otherwise `safety-rule.md` 11's exclusion (CH-OP-4).
- If a step fails: the penalty not confirmed by c + W: the host sweeps its delayed output; the member loses the difference. A revoked commitment after E voids the channel payout, so it must still be answered after E. This is why the wallet, its watcher or a tower MUST run at least once per watch interval W − B − A − M (4.4) until the channel output is spent by a payout or a current commitment; a member off for longer, with nothing watching, can lose up to the whole channel.
- Ends with: the member takes the whole channel.
- Gaps: W, the penalty form and the second stage are `channel.md`'s.

**O-2. A member publishes an old state.** G · both · Slice 3
1. The honest wallet cannot (X-I5). A modified one can.
2. The host answers with its penalty by its own `penalty_send_by` (H14) and takes the channel; it pays from the swept value.
- Gap: H14 is proposed; the host's W is not yet a term.

**O-3. An old or second tree.** S · both · Slice 1
- Cannot exist in 1.0.0: one tree per funding output, ever (C7); no timed layers, no leaf advances (X-I7). So "the host publishes an old tree state" is not a path, and every payout stays valid for the life of the factory. This is what makes stale copies of the bundle harmless.
- Steps: none. Watches: the funding output; a second tree on it would be S8. Fee: none.
- If a step fails: a member asked to sign a second tree on a live funding output refuses it (C7).

### 7.6 Payments in flight

**P-1. Payments in flight when a channel goes on chain.** G · both · Slice 2, acceptance and on chain (retagged SL2-A5e, 2026-12-08: decision S2-D3, register row 206, moves the on-chain claims from Slice 3 into Slice 2, pieces SL2-D1 to SL2-D3)
1. Before: an incoming payment is accepted only under 4.4's rule (at least 52 blocks in T1 at d = 2; invoices add the payee's `FINAL_SLACK`, `payment.md` PM-2); the host offers none after `host_stop_credit` (design 2); INTERIM, the member accepts none after `payments_stop_at`.
2. A channel goes on chain (the member's exit, the host's forced exit, a breach).
3. Incoming payments not yet fulfilled: left; the host takes them back after expiry (never owed).
4. Incoming payments whose secret the member released: claimed on chain before h; if the host has not removed one by `go_on_chain_by(h)`, that alone starts U-1. The member pays the claim's fee (CH-6), from the sources of 5.1 in their order: the anchor-only children, then its wallet coins in row 186's order, one coin per concurrent child (SL2-A5e).
5. Outgoing payments: reclaimed after expiry; no deadline for the member.
6. Design 2: if no commitment is on chain at E, the channel payout pays the member the whole output: payments in flight are resolved in the member's favour.
- Host side (H18): its expiry delta toward a member covers that member's whole path.
- If a step fails: a coinless member may not afford a claim; such payments are capped (`UNPROTECTED_MAX`, 1% of the channel, at most 10,000 sat) and shown as "not protected on chain". The cap is permanent for coinless members (S2-D3, S2-D15). Under option C the cap is one budget with trimmed and unprotected payment outputs (CH-25 (iv)).
- Gaps: the claim transactions are `channel.md`'s (CH-6).

### 7.7 Trouble on the way

**X-1. A reorganisation during an exit or a payout.** G · both · later (regtest)
1. A step or payout reorganised out counts as missing again; dates are recomputed; anything due is sent at once.
2. Steps and payouts are rebroadcast every block; burial of B is the only depth counted.
3. Design 2: a host's commitment reorganised out after E lets the payout compete again (H-2); the member is indifferent.
- Gaps: a reorganisation that removes a commitment after burial (INTERIM: lets the host's timeout in); a penalty reorganised out; B = 3 is a signet figure.

**X-2. Fees spike and pre-signed transactions are stuck; pinning.** G · both · test S12, regtest
1. With a coin: a wallet child on the step's anchor, replaced upward every `CLIMB` blocks within the budget.
2. Without a coin: the anchor-only child; under design 2, for a payout, a child on the payout's own output once unlocked (5.3). Shown early as `exit_needs_fee_coin`, when late as `exit_step_late`.
3. Pinning: a foreign child on an anchor (S9b) is out-paid if the member can, otherwise `exit_step_held_back` (5.5).
4. **The free pin by the next level** (5.5): someone broadcasts the next pre-signed level as the only child of an unconfirmed step. In every design-2 factory, the only kind that can hold a balance, nSequence = 1 (C8) makes this impossible: a pre-signed next level cannot be the child of an unconfirmed step. In an INTERIM factory, where nobody is owed anything (zero-balance gate), a member needs a spare coin for a wallet child that evicts it (5.5), else `exit_step_held_back`.
- If a step fails: design 2, a stuck payout only waits; a stuck payment claim or penalty can lose that payment or the penalty's gain. INTERIM, a stuck path can lose the balance at H_leaf.
- Gaps: package broadcast in the chain port; public package endpoints (only mempool.space); M_spike unmeasured.

**X-3. The wallet is locked through a date.** S · both · Slice 3 (S15)
- **Design 2**: 1. the watcher holds the payouts (6.6); 2. from tip E it publishes them with anchor-only children; 3. the balance is paid without an unlock; 4. the person must unlock only for released payment claims, the `to_local` penalty when its ladder is not held (after a restore; option C, tentative owner decision 2026-12-07), sweeps and own-output bumps.
- **INTERIM**: the watcher publishes the tree path by `leave_by_locked`; the person must unlock by `unlock_by` (E − 42 at d = 2 with the tree steps on time); after H_leaf a dishonest host takes the balance; an honest host closes with its commitment (H17) and the balance waits.
- Watches: as 6.6.

**X-4. The wallet is not running through a date.** S · both · Slice 3
- **Design 2**: the end date costs the member nothing: the host forces it out before E (the balance waits on the host's commitment) or, at E, anyone holding the payouts publishes them (the host may; a sibling's payout above pays the member too), and if nobody does the outputs stay unspent until the member publishes them. **But a switched-off wallet with no watcher or tower answers no revoked host commitment**: if the host publishes one (before or after E) and nobody penalises it within W, the host takes its share of that older state, up to the whole channel (O-1). So the wallet, or a watcher or tower holding the penalty file, MUST run at least once per watch interval until the channel output is spent by a payout or a current commitment. Off for longer than that is a stated loss case (5.8, `safety-rule.md` 11).
- **INTERIM**: nothing is published; an honest host forces the member out (H17); a dishonest host takes the balance from H_leaf + 1. `open_app_by` warns while the app runs.

**X-5. Restore from backup in the middle of a factory.** G · both · Slice 3 (S20)
1. New restore epoch; nothing signed with old keys.
2. The tree path and payouts are armed (never stale).
3. The commitment is never published automatically; the member asks the host to close with its own commitment.
4. Design 2: if the host does not, the wallet waits for E and the payouts pay it; it publishes them from its bundle or from the host's copy (R7), and finds and spends the outputs by its normal gap-limit scan, since they pay its payout scripts (3.4, 6.7). INTERIM: at `host_force_by` the person is offered the choice with the exact risk.
- Gaps: factories joined after the backup (R7; open point 10).

**X-6. A withheld close is published later.** S · both · later; test S28
1. A co-signed friendly close or rotation close the host kept back confirms later (class S6).
2. It is in the member's exposed set; payments were refused from signing (C13); it pays the member what it was owed. Recorded; nothing to sweep.
- Fee: the host, through the close's anchor. Watches: the funding output, the close's known txid (B9).
- Design 2: if it confirms after E, it competes with the distribution transaction; either pays the member at least its balance.
- If a step fails: a member that kept accepting payments after signing would be paid only the close's amount; C13 is what prevents it.

**X-7. A member owed nothing goes silent.** S · both · test S29
- **Design 2**: the member's payouts still pay it its capacity at E. The host must get its signature (E-1, E-3) or force it out before E (H-1), at its own cost: the free-seat problem (`safety-rule.md` 14 point 2; open point 7). The member's wallet, when it runs at or after E, publishes the payouts (6.1 `payout`).
- **INTERIM**: no automatic exit (publishing would end its place for nothing); the host recovers by timeout (E-5). Every Slice 1 member is in this case.
- Fee: design 2, the host's forced exit, or the member's anchor children at E. Watches: as any live factory.
- If a step fails: design 2, a host that neither forces nor closes loses the capacity; INTERIM, nothing is owed, nothing lost.

**X-8. A spend nobody can explain.** S · both · Slice 3
1. Any spend of a watched output that fits no class of section 8: `unexplained_spend`, `at_risk`.
2. Payments stop; the exit or payout goes on by whatever path remains.
- Fee: as the remaining path. Watches: everything, unchanged.
- If a step fails: the spend cannot be explained after review: the amount is recorded as lost and the factory ended (`ended_how` as `local-api.md` decides).

### 7.8 Vanishing, by stage

| Stage | The host vanishes | A member vanishes |
|---|---|---|
| Lobby, before the ready check | The lobby ends; nothing signed | Its seat is dropped; a standby takes it (C-3) |
| Signing, before partial signatures | C-1 | C-1 |
| Signing, after partial signatures | C-2 | C-2, C-3 |
| After every acknowledgement, before funding | C-4 | Nothing changes |
| Funding broadcast, not buried | C-4 or C-6 | Nothing changes |
| Live, owed nothing | Design 2: paid capacity at E (E-7); INTERIM: nothing to lose | Design 2: X-7 (host forces or pays at E); INTERIM: E-5 |
| Live, with a balance | Design 2: E-7; INTERIM: U-3 | Design 2: H-1 or E-6; INTERIM: U-1 (running), X-3 (locked), X-4 (off) |
| During a payment | P-1 | The host goes on chain under H18 |
| During a close or rotation round | `round_unfinished`; design 2 then waits for E unless a payment date needs an exit | The round fails; E-2 for the others, H-1 for it |
| Wind-down | Design 2: wait for E (offer at `HOST_SILENT_WD`); INTERIM: leave alone | E-4 |
| During a member's exit | No effect | — |
| During the host's forcing | Design 2: payouts from E for what is unspent; INTERIM: `host_forcing` | — |

**Rationale for section 7.** A path is only safe if every step names who acts, what they need (a key, a coin, the chain) and what happens when they do not. Draft 2 had one row per path; the audit of 2026-11-14 found the steps scattered over four documents and two paths unspecified (E-6, E-7). Each path above can be checked against the transactions of section 3 alone.

## 8. What is watched, and what a spend means

From the moment the factory is live (and, for creations, from the round), the watch engine watches **by outpoint and by txid, never by script** (every P2A has the same script, and a leaf transaction's input and the channel output share one): the funding txid to B and every funding input; every output on the member's path; every step's anchor while its step is unconfirmed; the leaf's channel and spare-liquidity outputs; under design 2 every payout's txid and anchor once sent; and, after a commitment confirms, each of its outputs. A spend is classified from the spender's bytes, fetched and checked:

| Class | The spend | Meaning | Response |
|---|---|---|---|
| S1 | A path output spent by the expected next path transaction | A sibling's or the host's publication | Mark the step confirmed |
| S2 | INTERIM. A path output or the channel output spent through the host's timeout leaf | The host's timeout sweep (H-2) | Record; loss if anything was owed below (under the zero-balance gate nothing is owed in an INTERIM factory, 1.2). **Cannot occur** under design 2: the member refuses a design-2 tree that has such a leaf on any shared output (3.3) |
| S3 | The spare-liquidity output spent by the host after its delay | The host's liquidity (H-3) | Record |
| S4 | The channel output spent by the host's current commitment | The host closed (H-1) | Claim released payments before h; sweep when unlocked. Locked: `host_closed` |
| S5 | The channel output spent by a revoked host commitment | Breach (O-1) | Penalty ladder; then watch its second stage (S10) |
| S6 | An output on or above the path spent by a transaction in the member's exposed set (a cooperative close of the factory, `close.md`; a rotation close) | Owed under that transaction | Record; nothing to sweep. For the cooperative close: at burial `exit_ended` `all_signed_close` and the factory's watches end (`close.md` 8) |
| S7 | The channel output spent by the member's own commitment | Our exit | Continue 6.3 |
| S9 | An anchor spent: S9a by a child the member built (or a sibling's identical anchor-only child), S9b by anything else | A bump, or pre-emption | S9a nothing; S9b 5.4 rule for foreign children. Never stops payments |
| S10 | A payment output of a confirmed commitment spent (secret, timeout, or the host's HTLC transaction, CH-OP-2) | On-chain resolution of a payment | Extract and record any secret. On a revoked commitment: if the spender is neither the member's own penalty nor its own claim of the payment, it is the host's HTLC transaction with a fixed txid (option C of CH-OP-2, tentative owner decision 2026-12-07): answer it by its pre-signed second-stage penalty; any other spender is S8. *(Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.)* |
| S11 | A confirmed commitment's non-payment outputs swept | Ordinary sweeps | Record |
| **S12** | Design 2. A shared output on or above the member's payout path spent by its **payout** (lock time E, a known txid) | The end date paid the members under it, the member included | Record the member's output; sweep when unlocked; `paid_at_end_date` when nothing is left on the path |
| **S13** | Design 2. The funding output spent by the **distribution transaction** | The end date paid every member | As S12 |
| **S10m** | Slice 2 (SL2-A7). A payment output spent by the member's own claim: its HTLC-success through its own HTLC transaction, or its direct claim on the host's commitment | The member's payment claimed on chain | Record the amount; sweep the second-stage output after `W_host`. When the channel's claims are done: `exit_ended`, `ended_how` 16 `payment_on_chain` (`journal.md` 9.2) |
| **S10p** | Slice 2 (SL2-A7). A second-stage output of a host HTLC transaction (S10) spent: by the member's second-stage penalty, or by the host after its delay | The penalty's result, or a late penalty | Record; by the host after its delay: the loss, with the amount, never `unexplained_spend` |
| S8 | Anything else | Needs the member's signature: every remaining spend of a watched output | `at_risk` `unexplained_spend`; stop payments; continue by any remaining path |

A spend seen only in one server's mempool is acted on only for S5 (answer at once) and for a competitor of a payout at E (6.4 step 2); the rest is recorded once confirmed in the trusted view.

**Requirements.** The member's wallet MUST arm every watch above when a factory goes live and re-arm them at every start, MUST classify every spend before acting, and MUST NOT arm a watch by script. It MUST treat S12 and S13 as payment to itself, never as `at_risk`.

**Rationale.** Classifying by outpoint and known txids is what lets the wallet tell a sibling's harmless exit, the end-date payout and a real attack apart; under design 2 the set of spends that can hurt the member shrinks to S5 and S8.

## 9. The host's side

The host runs the same engines with the roles exchanged, plus these rules (for `safety-rule.md` section 10; proposed unless marked).

- **H6. A deadline for forcing out** (design 2; replaces H17). For every member m the host computes `host_spare_by(m)` and `host_force_by(m)` (4.4). From `host_spare_by(m)`, if m has not moved, left or co-signed a close, the host publishes m's path and then its own latest co-signed commitment, paying from its wallet, so that the leaf transaction has S_spare confirmations (the proposal's value; S4, 2026-12-08: it said 144) and the commitment is confirmed by block E − (B − 1), before any payout can be mined. It MUST start no later than `host_force_by(m)`. It stops extending credit to m at `host_stop_credit(m)`. The host MUST NOT start forcing before E_wd unless m asked to leave or the channel failed; the placement rule of 4.4 makes `host_spare_by(m)` fall at or after E_wd.
- **H7. A fee reserve.** The host holds on-chain coins enough to add fees to every path it may have to publish, one coin per concurrent TRUC child.
- **H14. Answering old states.** The host watches every member's channel output and answers a revoked member commitment with its penalty by its own `penalty_send_by`; under two-stage payment outputs with fixed txids (option C of CH-OP-2) it pre-signs, at each revocation it receives, one penalty per output of the member's commitment and one per second-stage output, as the member does (O-1). Its penalties follow CH-17 (replacement only, no keyless anchor). **The host's window** is the `to_self_delay` the host sets on the member's commitments; it becomes a channel term, `W_host`, published in the host's terms so a member can see it (open point 37; penalty check M9). SuperScalar's designer assumes the host has "watchtowers with uptime uncorrelated with their actual LN node" (topic 1242 post 2 [S]); the host SHOULD run one. **P8 (tentative owner decision 2026-12-07; option C): the formulas stay as written.** The chain re-check's Q3 point 1 (incoming-HTLC dates add `W_host`, the host's delta toward members adds W) applies only to single-stage outputs, where a party's own HTLC claim waits `to_self_delay`. Under two stages the HTLC transaction confirms without that wait and only its output is delayed, so 4.4's `go_on_chain_by`, `min_final_cltv_delta` and H18 are unchanged. *(Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.)*
- **H15. The sweep schedule.** The host sweeps only what it may take alone: a leaf's spare liquidity S_spare blocks (the proposal's value, 144 by default; fix round 1) after the leaf transaction confirms; its own outputs on commitments after their delays. INTERIM: also an unpublished tree output whose every member below is owed nothing, from its timeout height + 1, never one with an owed member below. Under design 2 there is no timeout sweep: the host recovers the funding by a close all members sign (E-1, E-3). **The INTERIM gate** (P5, 6.8): the host's software sweeps a tree input, a channel output or a spare-liquidity output by this rule only when the profile it derived from the held tree's bytes is INTERIM (otherwise it refuses with `payout_tree` and plans nothing), and "owed nothing" is read from a snapshot that **fails closed**: a member whose owed state is unknown counts as owed. The snapshot is fixed when the recovery starts, which is safe only while the zero-balance gate keeps every INTERIM factory free of balances (1.2).
- **H16. Never replace the funding** (5.7), except the deliberate spend-back of C-5. A stuck funding is bumped only by a child on its speed-up handle, the host's change when it can pay a child; a funding without one is allowed and warned about (decision 17c, P9: the Auto/Always/Never setting, changeless fundings and the warning; not a keyless P2A, which anyone could pin). Members do not check it.
- **H17.** INTERIM factories only; they hold no balance (`safety-rule.md` H17; S1, 2026-12-08). **Replaced by H6**. With no end-date payout, the host's software never takes a member's balance through a timeout: it forces a silent owed member out with its own latest commitment by draft 2's `host_force_by` (4.5). This is the policy of honest host software, not a protection.
- **H18. Payment delta.** The host's expiry delta toward member m is at least (n + 1)·A + (B − 1) + M_host with n = d + 3 for m's depth (40, 46, 52 blocks at d = 1, 2, 3 with the signet constants [X4]).
- **H19. A commitment the member co-signed** (design 2; new). Every member co-signs the host's commitment at channel open and at every update; the host takes no update without that co-signature, keeps its latest co-signed commitment fully signed and durable, and revokes the previous one only after it holds the next, so the commitment it holds is never revoked [PR #508]. The commitment's anchor is paid from the funder's (the host's) balance [PR].
- **H20. No end-date gain** (design 2; new). The host's software MUST NOT count on anything a payout pays: from E every shared output still unspent is the members'. It MUST record, for every member still in a factory at `host_force_by`, the capacity it stands to lose, and SHOULD force that member out rather than lose it.
- **H21** (`safety-rule.md`): a lobby that ends with none Live is spent back.

**Requirements.** The host MUST follow H6, H7, H14, H16, H18 and H19 under design 2, and H15 and H17 while INTERIM rules apply. A member cannot check these rules; its safety MUST NOT depend on them.

**Rationale.** Design 2 makes the honest host's duties self-enforcing: a host that does not force a silent member out loses that member's capacity, so H6 is in its own interest. H17 was the best available stand-in while the code still lets the host take a balance by timeout; it rests on honesty and is retired with that code.

## 10. Requirements on other specifications

### 10.1 `channel.md` (draft 1, 2026-12-07)

**`channel.md` draft 1.1 now specifies these rows (built on tentative owner decisions, 2026-12-07; reviewed once, fix round 1 applied).** It proposes three changes here, pending its review: CH-23's "upstream's format" becomes simple taproot channels' scripts with CH-23's three departures kept (`channel.md` CN-D1); open point 33 is closed by a key-path-only `to_remote` (CN-D4); and CH-14's host floor gains the commitment fee at `commit_feerate`, as `EXIT-FEES.md` section 9 asks (`channel.md` 7.1, CN-OP-3). The HTLC signatures follow CH-24 and CH-19 as written (`SIGHASH_ALL`). Until the coordinator accepts them, the rows below stand as written.

CH-1 to CH-10 of draft 2 (section 10.1 there) stand: the member completes its own commitment at any later time while unlocked and never writes a completed one outside the journal (CH-1); a TRUC member commitment with a member-keyed anchor whose child is pre-signed at update time, a 240-sat P2A the fallback (CH-2); the channel's funding output is the leaf's output 0 (CH-3; under design 2 key path only, no timeout leaf); the member's revocation window W for the host's commitments is a channel term (CH-4); penalties as a ladder of fee rates stored at each revocation (CH-5); second-stage claims and coinless members (CH-6); a fully signed first commitment before funding (CH-7); the engine stops at `exit_started` (CH-8); invoices' `min_final_cltv_expiry_delta` (CH-9); anchored families for secrets and commitments (CH-10). New:

| # | Requirement | Why |
|---|---|---|
| CH-11 | The member co-signs the host's commitment at channel open and in every update; an update without it is refused; the member revokes nothing and the host takes no revocation without it (H19). The host's commitment carries input nSequence 1 (C8) | The host's forced exit (H-1) |
| CH-12 | The member releases no payment secret while any host commitment below the current number is unrevoked [PR #508] | Otherwise the host could close with an older commitment that lacks the payment |
| CH-13 | The host's commitment 0 is co-signed before the payouts are released (3.3) | A member never holds a payout for a channel the host cannot close |
| CH-14 | Under design 2 the member's capacity is the channel output less the payout reserve P(r) (5.9), after the check of 5.9. **The member's wallet (reader) MUST refuse** an incoming HTLC, or a fee change, that would make its balance plus its pending incoming HTLCs exceed that capacity; **the host (writer) MUST** keep its own side at or above P(r) plus its commitment anchors plus 330 sat per untrimmed payment output (CH-25's HTLC anchors), so it never offers such an HTLC; **the member's wallet (reader) MUST refuse** an update after which the host's output on either commitment cannot fund those anchors (round 2 of the review of #145, B-L8). The reserve stays on the host's side and is never paid to the member over the channel. **Amended (SL2-A5e, 2026-12-08; `channel.md` CN-OP-3, 7.1; `docs/design-2026-12/EXIT-FEES.md` 9):** the host's floor also includes its commitment's fee at `commit_feerate`, and L10 is the member's check of it | With BOLT-style reserves the balance could otherwise exceed the capacity by up to about 480 sat at 10 sat/vB in T1, and a host that let E pass would then pay less than the balance (topic 1242 post 2 [S]) |
| CH-15 | CH-4's W is long: at least the member's own minimum, which defaults to 144 on signet and at least 2,016 on mainnet (open point 21); the member's wallet refuses a channel below it | The watch interval (4.4, O-1) |
| CH-16 | The member's output on the host's commitment (`to_remote`) is built from a key of the member's BIP 86 receive chain (the payout script's key, or the next unused index, given at channel open), so that a restored wallet finds it by its gap-limit scan | 3.4; R3 |
| CH-17 | **Penalties bump only by replacement** (both sides). A penalty carries no keyless anchor and no output another party can spend; its fee comes from the swept value; it is bumped only by the next pre-signed rung of its ladder, a replacement (full RBF) of the rung below, never by a child (5.4). Each rung's absolute fee MUST exceed the rung below by at least the incremental relay fee times the rung's virtual size, and its rate MUST be higher (replacement rules 3 and 4, which Core 31 keeps). **P1 and P2 (tentative owner decision 2026-12-07; 5.4):** the unlocked member may also re-sign a rung live above the top rung and bump the top rung by a child spending its own output; P2A never goes on a penalty. **Rung k carries a BIP 68 relative lock of `⌊k · L / (R − 1)⌋` blocks, L = `send_by_delta` − ⌈A/2⌉ (5.4; review of #145 M1)**, so no holder of the ladder can skip ahead. Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed | A keyless anchor lets anyone take the penalty's only TRUC child slot (penalty check T7) |
| CH-18 | **Revocation basepoints are derived, in a key family of their own.** The member derives each channel's revocation basepoint secret from its seed under (restore epoch, channel index) in a hardened family used for nothing else, and journals the index. Upstream's random, unjournaled basepoint secrets [C: upstream `src/client.c:2818-2823`] MUST NOT be copied. This family is the subject of C12's one exception (`safety-rule.md` C12): after a restore, a secret of an earlier epoch may be derived, at the epoch and index its penalty record names (CH-19), only to sign a penalty spending outputs of a host commitment already confirmed, paying the member's current `payout_script`. Its derivation branch is fixed in `docs/notes/keys.md` before any code, apart from every factory and contribution key. A test MUST show that the exception's code path cannot derive or use a key of the factory or contribution branches, and cannot produce a MuSig2 nonce or partial. Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed | A restored wallet can sign a penalty from the penalty record (CH-19); a penalty spends nothing a second tree or round could reuse, so it cannot cause the double signing R3 prevents |
| CH-19 | **The penalty record, written where the host cannot choose the copy.** The host draws its per-commitment secrets as upstream does, at random [C: upstream `src/channel.c`, `channel_generate_local_pcs`], so the member stores every secret it receives, one (commitment number, secret) entry per revocation, appended, after checking it against the committed point (CH-23). Per channel the record holds: the secrets store; the revocation basepoint's index (CH-18) and the restore epoch it was derived under (`u32`); the host's delayed-payment and payment basepoints; upstream's `use_revocation_leaf` flag; `to_self_delay`; the channel output; the `payout_script`; the highest commitment number revoked. That is a few hundred bytes per channel plus 40 bytes per update; a channel ends with its factory, which bounds it. At every revocation it receives, the member appends the entry to its journal. **It also writes it to a host-independent copy, under CH-20's option C (tentative owner decision 2026-12-07).** That copy is a tower's acknowledged state blob and backup blob (the default, `watchtower.md`) or an automatic encrypted write to storage the person chose; **a folder write carries the state's penalty-file entry too (every ladder of that state, safe under invariant T), not only the record**, so a restore from any counting copy can answer every output (review of #145 M3). Above `UNPROTECTED_MAX` the member treats the update as done (it releases no payment secret and counts no received payment, CH-12) only after that write is acknowledged; at or below it, it writes the copy but does not wait. Under every option, each write to a copy carries every entry since the last write that copy acknowledged (all of them when it has acknowledged none), and a tower is sent every blob it has not acknowledged, so a lost write is repaired by the next one. A record is complete when it holds an entry for every commitment number from 0 to its highest; a restore treats an incomplete one as missing (6.7 item 3). The tower, if any, gets one encrypted blob per revoked host commitment, keyed by that commitment's txid as in BOLT 13's draft: the full pre-signed ladders (CH-5) of that state, one per output (O-1): the `to_local` penalty, one penalty per payment output, and one second-stage penalty per payment output against the HTLC transaction's fixed txid. **P6 (tentative owner decision 2026-12-07; option C):** the tower holds every penalty, which is possible because option C fixes the second-stage txids (HTLC transactions signed with SIGHASH_ALL, never SINGLE\|ACP). LND's towers cover `to_local` only, so Gazpacho uses its own blob format (`watchtower.md`). An export counts only as of its date, and the host's peer storage never counts (`safety-rule.md` R8). Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed | T3: a host that returns an old backup can otherwise publish a commitment revoked after it (6.7) |
| CH-20 | **An independent copy: option C, softened (P7; tentative owner decision 2026-12-07).** The chain re-check's Q4, model 4. (a) **Before any independent copy** has acknowledged a write for a channel, the member's wallet refuses an incoming payment, or a fee change, that would make its balance in that channel plus its pending incoming payments exceed `UNPROTECTED_MAX` (5.8, 7.6: 1% of the channel, at most 10,000 sat). (b) **Above that cap**, each update counts only after an independent copy has acknowledged it: the member releases no payment secret and counts no received payment (CH-12) until a host-independent copy (CH-19) has acknowledged every entry up to that update. At or below the cap it writes the copy but does not wait. (c) **After a restore** the wallet assumes every channel stale (6.7, CH-21). **The default copy is a tower** (`watchtower.md`): offered at joining, with the Gazpacho public tower preselected and the person free to choose another tower, their own, or a folder they control; a tower's acknowledgement of a state's blobs (the penalty blob and the backup blob) counts as the copy's acknowledgement for that update. The host's copy (`DESIGN.md` 9) is kept for convenience and never counts (`safety-rule.md` R8). While no independent copy is set up, the wallet shows the standing attention code `no_independent_copy` (`important`) with T3's risk in plain words (10.2). **Not chosen:** option A (balance zero until a copy acknowledges, waiting at every update), which the penalty check recommended (`docs/reviews/penalty-check.md` 8.6); option B (warn only), which leaves a member who ignores the warning exposed to T3 up to its whole balance. Outcome tests owed: `watchtower.md` 16. What a restore can lose to payment outputs, and the default `max_htlc_value_in_flight`, are settled in CH-OP-4: every counting copy holds the ladders (CH-19); value in no output is bounded by CH-25's budget (round 2 of the review of #145, R2-L1). Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed | Refuse the balance, not the channel |
| CH-21 | **`close_request` reveals nothing.** A member that wants a channel closed, for any reason, sends `close_request` with the channel id and nothing about its commitment or revocation numbers. The host answers by publishing the member's path and its current commitment, and pays for it (register row 184). There is no cooperative close of the channel output in 1.0.0: the member (reader) MUST NOT co-sign any spend of the channel output other than a commitment (`channel.md` 13.1, CN-OP-3; amended 2026-12-08, SL2-A5e fix round 1). A restored wallet uses only this message for every channel and MUST NOT send `channel_reestablish` (6.7). A wallet that is not restored uses the same message whenever it leaves, so the message alone does not say the wallet is behind; the pattern (every channel at once, no reestablish) may, and the deterrence of 6.7 does not rely on hiding it. The host (reader) MUST answer a `close_request` within `close_answer_blocks` (open) by publishing the member's path and its current commitment. A host that does not is treated as silent (6.1). Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed | BOLT 2's data-loss flow tells the peer that the node is behind (6.7 rationale) |
| CH-22 | **The channel's size is fixed after setup.** A channel's output value MUST NOT change unless every payout above it on the member's path that pays a capacity is re-signed at the new value, held and journaled before the old state is revoked; otherwise only while the member's balance stays at or below the smaller of the old and new capacity (owner decision 2a, `safety-rule.md` C8 channel row). No 1.0.0 operation changes a channel output | A payout signed for the old capacity would otherwise pay less than the balance at E |
| CH-23 | **Amended (SL2-A5e, 2026-12-08; `channel.md` CN-OP-3, CN-D1; in force with `channel.md`'s further review round, #176): commitments follow `channel.md` 4, simple taproot channels' scripts with the departures `channel.md` 15 names; the rest of this row stands for what it says of txid identification, the revocation check and restore. As first written:** **Commitments follow upstream, with three named departures.** Every commitment follows upstream's format [C: upstream `src/channel.c` commitment builder, `:977-979`]: version 3, lock time 0, no obscured commitment number, input nSequence 0xFFFFFFFE, `to_local` at output 0, **except**: the member's own commitment carries the member-keyed anchor of CH-2; the member's output on the host's commitment is the receive-chain script of CH-16, the same in every state, in place of upstream's per-commitment `to_remote` key; and the host's commitment carries input nSequence 0x00000001 (`safety-rule.md` C8 nSequence row, owner decision 3). Both sides build and sign the same bytes, so none of these values is a party's choice. Revoked host commitments are identified by txid, as upstream's watchtower [C: upstream `src/watchtower.c`]. A received revocation secret is accepted only when it matches the per-commitment point the host committed to, as upstream [C: upstream `src/channel.c`, `channel_verify_revocation_secret`]; the member then appends it to the penalty record (CH-19) and writes it to the host-independent copy (CH-19, CH-20) before CH-12's release. After a restore from that record, a published commitment's number is found by deriving, for each revoked number, its keys from the stored secret and matching the commitment's `to_local` output; nothing else identifies the state, since CH-16's output is the same in every state. Upstream always builds `to_local`, so a confirmed host commitment whose `to_local` matches no stored entry is one the member holds no revocation for: the current one, which pays the member its balance (H19), or, only when the record has a gap or holds fewer entries than the restore guard counts (a stale copy), a revoked one, for both of which 6.7 item 3 already counts the channel `at_risk`. The member publishes no penalty for it; its payment outputs are bounded by CH-20. There is no cap on the number of updates | Upstream's format, so both sides build the same bytes; the departures are the ones safety needs |
| CH-24 | **One HTLC transaction per payment output** (option C; 2026-12-07, review of #145 B-M2, B-L4). For each commitment number, each party MUST sign exactly one HTLC transaction per payment output of the other party's commitment, with SIGHASH_ALL only, never SIGHASH_SINGLE\|ANYONECANPAY, and MUST journal its txid with the commitment's signatures before sending them. A re-sent `commitment_signed` for a number already signed MUST carry byte-identical HTLC transactions, or it is refused and the channel fails (CH-21). The member's penalty file, folder copy and tower blob take each second-stage `spent_txid` from that journal record. Payment outputs below `htlc_min` (CH-25) are trimmed as `channel.md` states, as BOLT 3 trims dust, and count toward CH-25's budget for unprotected value | Fixed txids are what let second-stage penalties be pre-signed (P6); a second signed variant would make one of them useless |
| CH-25 | **The HTLC transaction's anchor** (option C; 2026-12-07, review of #145 B-M1). Each HTLC transaction carries one anchor output of **330 sat**, a P2TR output **keyed to its broadcaster** (the member's own HTLC transactions: a member key, as CH-2's commitment anchor; the host's: a host key), never a keyless P2A. **The host funds it**: on both commitments each untrimmed payment output carries its amount plus 330 sat, taken from the host's output, and CH-14's host side covers it (the host pays, tentative owner decision 2026-12-07). The broadcaster pre-signs, at each update, an anchor-only child spending the anchor alone (the txid is fixed, CH-24), as CH-2 does. **Relay floor:** Bitcoin Core 28.0 (TRUC, one-parent-one-child packages, a zero-fee parent); a non-zero keyed anchor needs no ephemeral-dust policy (Core 29). **A member with no coin** confirms its own HTLC transaction only through the anchor-only child, a package rate of about 330 / (V_htlc + V_child) sat/vB, about 1 sat/vB; above that it needs a coin, since the HTLC transaction's other output is delayed by `to_self_delay` and cannot carry a child. So P-1's cap stays: a coinless member's incoming payments whose claim needs its own HTLC transaction count toward the budget of (iv) below and are shown as "not protected on chain" when the estimate for the blocks before their date is above the anchor-only rate. **Trim (round 2 of the review of #145: R2-M1, B-L7).** Thresholds use fixed reference rates, never the value-dependent cut of CH-5's ladder. Let V(1) and V(2) be the virtual sizes of the payment-output penalty and the second-stage penalty, and F(k, r) = ⌈r · V(k)⌉. (i) A payment output is untrimmed only when its amount is at least `htlc_min = 330 + max(F(1, r_min), F(2, r_min))`, with r_min the channel's minimum rate, rung 0 of CH-5 (about 346 sat at 0.1 sat/vB): every untrimmed output gets rung 0 of both ladders. (ii) **Shorter ladders for small outputs:** a rung that would leave the member less than 330 sat, or whose fee would exceed half the swept value (CH-5), is dropped, and the relative locks of CH-17 are computed over the rungs that remain. (iii) A payment output is **protected** when both its ladders keep a rung at `htlc_protect_rate` or above, that is when its amount is at least `htlc_safe = max over k of max(330 + F(k, htlc_protect_rate), 2 · F(k, htlc_protect_rate))`; proposed `htlc_protect_rate` = 10 sat/vB (owner to confirm), about 3,000 sat. (iv) **One budget for unprotected value:** on each commitment, the sum of (a) its trimmed pending payments, incoming and outgoing, (b) its untrimmed but unprotected pending payments, and (c) P-1's coinless payments counted below, MUST stay at or below `UNPROTECTED_MAX`. The member's wallet (reader) MUST refuse an `update_add_htlc` and MUST NOT send one that would exceed it; the host (writer) MUST NOT offer one. So value no output can enforce is bounded by `UNPROTECTED_MAX` per channel, as option C promises (tests: `watchtower.md` WT-T25, WT-T26). **The anchor's settlement (R2-L2).** The 330 sat are neither party's balance: they move from the host's output into the payment output when the payment is added, and back to the host's output when it is settled or failed off chain. On chain they go to the anchor and are spent by its child. CH-14 counts them on the host's side; the member's balance never includes them | A keyless anchor on the member's own HTLC-success transaction lets the host pin it until the payment's expiry and then take the payment by its timeout path; a keyed anchor has no other spender. Host funding keeps the member's coinless claims possible |

### 10.1.1 Open points for `channel.md`

Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed. These belong to the channel specification when it is written; until then they are listed here.

| # | Point | Owner | Recommendation |
|---|---|---|---|
| CH-OP-1 | (Was open point 34 of this spec, reworded after the penalty check.) The penalty's destination. The channel penalties are signed by the member alone, at revocation, so the member chooses where they pay, with no host agreement and no round record. Upstream pays a random per-channel basepoint, `P2TR(local_payment_basepoint)` [C: upstream `src/channel.c` 1233-1240], not the factory key. The poison's outputs, which do pay the factory key and are fixed in a pre-signed transaction, are 1.1.0 (open point 36) | `channel.md` | Every penalty rung pays the factory's existing `payout_script` (3.4), so a restored wallet finds it by its gap-limit scan with no new index per revocation; no message needed |
| CH-OP-2 | **Single-stage or two-stage payment outputs.** Upstream's payment outputs are single-stage: success and timeout claims spend the output directly, the broadcaster's own claim waits `to_self_delay`, and the penalty spends the payment outputs of a revoked commitment directly [C: upstream `src/channel.c:2376`, `:2525`; `channel.h:573-585`]. BOLT 3 and simple taproot channels use second-stage transactions. Pending this choice: O-1 step 3, S10, `second_stage_unlock_by` (4.4), the locked headline of 6.6 and `safety-rule.md` 11's "second-stage" exclusion | `channel.md`; owner | Single-stage: every penalty is then pre-signed at revocation, the locked watcher answers every breach without an unlock, and the second-stage exclusion goes away. Check the costs: a CSV on the member's own claims too, and it couples HTLC deadlines to W; see CH-15. **P3, decided (tentative owner decision 2026-12-07): option C of the chain re-check.** BOLT 3's two-stage structure, **departing from BOLT 3 in the HTLC transactions' signing and fee shape** ([DEVIATION], 10.1.2), with **fixed second-stage txids**: each HTLC transaction is version 3 (TRUC), zero fee, signed by both sides with SIGHASH_ALL, exactly one per payment output per commitment number (CH-24), and carries one anchor for its fee (CH-25), so its txid is known when the state is signed. **One penalty per output** (O-1 step 2), second-stage penalties pre-signed at revocation, **no anchor on penalties** (CH-17), and **TRUC with an anchor on the HTLC transactions**: the owner's option C names a keyless P2A there; CH-25 keys it to the broadcaster instead (review of #145, B-M1), and departs from option C in that one respect. The re-check's reason: single-stage with W ≥ 2,016 (CH-15's mainnet floor) is unsafe for the host's forwarding, since every HTLC claim then waits W. B' (its fallback for a W of about 144 to 432) is not used; CH-15's W floor is unchanged. The `second_stage_unlock_by` date, S10, 6.6 and `safety-rule.md` 11's second-stage exclusion now apply only when a second-stage penalty is not held (a restore). Still for `channel.md`: the HTLC transactions' exact scripts. Their TRUC topology is fixed by policy: a zero-fee HTLC transaction needs a child of its own, and TRUC limits an unconfirmed cluster to a parent and one child, so an HTLC transaction can only be relayed after the commitment confirms |
| CH-OP-3 | **Decided 2026-12-03 (signing checks): flat secrets, as upstream; the record grows by one entry per update.** Shachain would need an upstream change to the host's secret generation and a member check of our own. Was: shachain for the host's per-commitment secrets, where upstream uses flat secrets on ZmnSCPxj's advice (topic 1143 post 34 [S]) | `channel.md` | — |
| CH-OP-4 | **Bounded (2026-12-07, review of #145 M3).** What a restore can lose to payment outputs of an old state is no longer bounded by `max_htlc_value_in_flight`: every counting copy holds the state's ladders (CH-19), so with any counting copy that survives nothing is lost; a member that never had one held at most `UNPROTECTED_MAX` (CH-20 (a)); and a member whose every counting copy is lost as well as its device is the stated exclusion of `safety-rule.md` 11, up to its balance. **Default:** the member sets `max_htlc_value_in_flight` toward the host to its capacity (CH-14), with no further limit for restore safety; a member MAY set it lower. Value in no enforceable output (trimmed, unprotected, or a coinless member's uncovered claims) shares one budget, `UNPROTECTED_MAX` per channel (CH-25 (iv)) | `channel.md`; owner | Revisit if a copy without the ladders is ever allowed to count |
| CH-OP-5 | **Specified in `watchtower.md`** (tentative owner decisions 2026-12-07): a key-less tower holding pre-signed transactions only, keyed as in BOLT 13's draft, with Gazpacho's own blob format; the Gazpacho public tower is offered by default at joining and is the default independent copy (CH-20); anyone may run a public or self-hosted tower; several towers per member; the key-less tower ships before Slice 2 | Owner; `watchtower.md` | Message numbers, the session key family and quotas: `watchtower.md` open points |

### 10.1.2 The chain re-check's eight points, decided by option C

The re-check of 2026-11-18 (the chain re-check of 2026-11-18, which the spec review of #59 to #63 summarises) disagreed with this proposal on eight points, P1 to P8, each marked PENDING OWNER DECISION until 2026-12-07. **All eight are now decided by the owner's tentative choice of the re-check's option C (tentative owner decision 2026-12-07)**: two-stage payment outputs, fixed second-stage txids, one penalty per output, no anchor on penalties, P2A + TRUC on the HTLC transactions. Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. The text above is changed at each place.

| # | Where | Was | The re-check concluded | Decided (tentative, 2026-12-07) |
|---|---|---|---|---|
| P1 | 5.4; CH-17 | Penalties bump by the pre-signed ladder only | Q2: no anchor (agrees), and when unlocked also re-sign live and bump by a child from the penalty's own output, which is unpinnable | As the re-check: ladder only while locked and at a tower; when unlocked, also live re-signing and a child from the penalty's own output |
| P2 | CH-17, 5.4, against owner decision 16h item 6 | No keyless anchor on penalties | Q2: P2A on tree, payout and commitment transactions only; on penalties it adds a pin surface. Same conflict as X1 of `docs/DECISIONS-WITHOUT-OWNER.md` | No anchor on penalties; P2A on tree, payout and commitment transactions; a broadcaster-keyed 330-sat anchor on HTLC transactions (CH-25). Departs from 16h item 6 for penalties and HTLC transactions |
| P3 | CH-OP-2 | Leans to single-stage payment outputs | Q3: decide W first; recommends two stages with fixed second-stage txids (option C), B' as the fallback for a W of about 144 to 432 | Option C. CH-15's W floor unchanged; B' not used. HTLC transactions: CH-24 and CH-25 |
| P4 | O-1 step 2 | One combined penalty | Combine only under single-stage; under two stages, one penalty for `to_local` and one per HTLC | One penalty per output, plus one second-stage penalty per payment output |
| P5 | 5.4 rationale | The penalty's inputs have no other spender before the delay ends | True for `to_local`, or under single-stage only | Restated: true for `to_local` and second-stage outputs; a payment output's own penalty may lose to the HTLC transaction, which the second-stage penalty then answers |
| P6 | CH-19, tower blob | The tower holds every penalty | Only under single-stage or option C; LND towers cover `to_local` only | The tower holds every penalty of the state, second stages included; Gazpacho's own blob format (`watchtower.md`) |
| P7 | CH-20; `safety-rule.md` R8 | Option A or B | Q4: model 4, a softened rule, listed here as option C | Option C, with a tower as the default independent copy |
| P8 | 4.4 `go_on_chain_by`, `min_final_cltv_delta`; H14 `W_host` | Formulas unchanged | Q3 point 1: under single-stage, incoming-HTLC dates add `W_host`, and the host's delta toward members adds W | Formulas unchanged: Q3 point 1 applies to single-stage only. P-1's coinless cap still applies, with CH-25's trigger |

**[DEVIATION] The HTLC transactions' shape (review of #145, B-M2).** BOLT 3: the remote party signs HTLC transactions SIGHASH_SINGLE\|ANYONECANPAY at zero fee with no anchor (`option_anchors`; `zero_fee_commitments`, version 3), or SIGHASH_ALL paying their own fee (legacy). The designer expects standard Poon-Dryja channels inside the factory, run by Lightning node software with BOLT extensions (topic 1242 post 1, topic 1143 post 1 [S]). Options: BOLT's SINGLE\|ACP (txids unknown, so second-stage penalties need an unlock and towers cover `to_local` only); SIGHASH_ALL with fixed txids, zero fee and an anchor of their own (this choice, option C); single-stage (upstream). Chosen: SIGHASH_ALL, exactly one per output (CH-24), with a broadcaster-keyed, host-funded anchor (CH-25), because only fixed txids let every second-stage penalty be pre-signed and held by a key-less tower. Costs: no batching of HTLC claims or attached fee inputs, one extra output per HTLC transaction, no interoperation with stock Lightning implementations' HTLC signing or with BOLT 13 and LND towers. Revisit if a tower protocol covers SINGLE\|ACP second stages, or if interoperation with stock Lightning implementations becomes a goal.

### 10.2 `local-api.md`

New values: step kind `payout`; `ended_how = paid_at_end_date`; date kind `end_date_payout` (E + 1) shown in place of `start_leaving_by` under design 2; the design-2 locked headlines of 6.6; the `host_silent` offer (6.1) as a choice, not an attention code at `at_risk`. The member's wording, one line per factory: "This factory ends at block E (about <date>). Before then the host should move you to a new one. If nothing happens, from that date your wallet collects at least <capacity> sats for you, with no help from the host, as long as Gazpacho or your tower runs at least every <watch interval> blocks (about <time>) to answer old states, and you unlock within that time if it asks you to (a host's old state with payments moved out of it needs your passphrase)." The watch interval is also shown at joining and as a date in the strip (`watch_by`: the latest height by which the wallet or a watcher must next run). What it does not cover is stated too: fees above the anchors when a coin is missing; a payout lost by the wallet that the host will not resend.

**Backups and restore** (proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed). At joining, and until a host-independent copy is set up (CH-20). Under option C (tentative owner decision 2026-12-07), at joining, with the Gazpacho public tower preselected: "Gazpacho keeps a copy of your channel safety data with a tower, which answers for you if the host ever cheats while you are away. You can choose another tower, your own, or a folder you control. Without one you can hold at most <UNPROTECTED_MAX> sats here." While none is set up, `no_independent_copy`: "Your channel safety data is kept only on this device and in the backup the host keeps for you, so this channel holds at most <UNPROTECTED_MAX> sats. Choose a tower or a folder you control to receive more." The setting also lists each tower's state (`watchtower.md` 6). After a restore, per channel, attention code `restored_channel_at_risk` (`at_risk`): "You restored from a backup that may be out of date. Gazpacho has asked the host to close this channel and stopped payments. Until the close confirms, a dishonest host could take up to <balance> sats from this channel, and nothing Gazpacho can do alone prevents it. If you have a newer copy of your Gazpacho data, or a tower, connect it now." With the penalty record found complete (6.7 item 3), `restored_channel_closing` (`important`): "You restored from a backup. Gazpacho is closing this channel and can still answer an old state if the host publishes one." New values: these two codes; the setting `independent_copy` (tower or folder) and its state, shown in the strip while missing.

**Watch budget** (`safety-rule.md` C7, C11). The attention code `watch_dropped` (`important`): "Gazpacho stopped watching an unfinished factory with <host> and left it. If <host> funds it later, you are owed nothing in it, and anything it pays you still reaches your wallet." The attention code `watch_budget_full` (`important`), when a proposal is refused with reason 129: "Gazpacho is already watching as many unfinished factories as it can, so it did not join this one. Room frees up as their deadlines pass; you can join again then." The attention code `funded_not_live` (`important`): "A factory with <host> was funded, but Gazpacho will not use it (it does not hold everything it needs, or you had left). You are owed nothing in it, and anything it pays you still reaches your wallet." The attention code `gate_failed` (`at_risk`): "A safety check on a factory with <host> no longer passes. Gazpacho has stopped payments there and is taking your balance out by itself." The attention code `lobby_two_live` (`important`), when two attempts of one lobby are both live: "Two factories from the same group with <host> both started. Gazpacho follows both; nothing is lost, but tell the host." All five are listed in `local-api.md` 11.4.

INTERIM: draft 2's values (`leave_by`, `unlock_by`, `exit_missed`) stay for slices under INTERIM rules, with the line "not protected while the wallet is off".

**The idle lock and deadline-bound actions** (2026-12-11, B0-4 and B0-13; spec only, not reviewed). `local-api.md` 4.10 holds the idle lock while one of these actions is pending, because each needs the key, so the locked watcher cannot carry it out:
- the on-chain claim of a released, unremoved incoming payment, by `go_on_chain_by(h)` (4.4; P-1 step 4);
- an exit step that needs the key and has a payment date: the commitment (6.3 step 5), and the claims of 6.3 step 6;
- a pre-signed penalty whose top rung is below the needed rate (5.4), or a host second-stage output with no penalty held.

INTERIM factories hold no balance (4.5), so they raise no hold.

Each hold ends only when its outcome is settled: the payment is removed, or the spend of the protected output (by either party) is buried B deep. Passing h does not end it. Both locks fire through `local-api.md` 4.10 IL-5: payments are frozen, the holds are checked, then the keys are dropped or the lock waits. A manual lock with such an action pending is refused until the Q11 notification exists; from then, it locks only on a second confirmation naming the amount, the deadline and the items (OD-37). The `held_for_payment` hold of draft 2's 5.6 is withdrawn for the manual lock. The locked wallet reads the design-2 `unlock_by` (4.4) from bundle item B10 and the penalty file, which are written with `release` and `exit_started`. Q11's notification, once built, starts at `unlock_by − WAKE_LEAD`; until then nothing promises a reminder.

### 10.3 `signing-round.md` and `messages.md`

- The creation round carries payout nonces and partial signatures for the distribution transaction and every shared output's payout (item kind "payout"); the final signatures are released, in the creation tier's result, only after every commitment 0 is stored (3.3, CH-13; `messages.md` 7).
- `safety-rule.md` 12 value 1 and the Slice 1 profile ("refuse a proposal that carries a payout") become, from the design-2 slices, "refuse a proposal that lacks one".
- Purposes 4 (cooperative close, specified in `close.md`) and 5 (rotation): a P2A anchor on the close and its fee from the host's share (5.1).
- The understudy fields of C-3.
- The member's `payout_script` record (3.4): 34 bytes, sent in its `ready` beside its contribution key; the proposal carries one per member, in member order, and each member refuses a proposal whose script for itself differs from the one it sent.

### 10.4 `safety-rule.md`

- Section 6 and section 12: state the design-2 target; mark value 1 and value 2 (timeout recovery) INTERIM.
- C5 (done in this branch): under design 2 a host-alone absolute-height path on any shared output is an unrecognised way and fails the check, and the leaf kickoff's output into the leaf transaction is key-path only (3.3); the spare liquidity is the members' at E, not simply the host's.
- C8 (done in this branch): the channel row checks channel output ≥ max(`channel_sat`, own minimum) + P(r) and every spare-liquidity output at least 546 sat; tree payouts and the distribution transaction pay at least the member's own channel output; the spare-liquidity payout is excluded from the capacity bound by name; one fee rule (5.9) and the nSequence row (no rate cap); `messages.md` record 24's design-2 bounds on the end-height row (the placement of 4.4 is the host's, H6).
- Section 10: H6 as above; H17 INTERIM (done in this branch); H19, H20 new.
- Section 11: "a wallet left locked past `unlock_by`" and "the host takes a silent member's balance by timeout" INTERIM; "switched off longer than the watch interval" and "the free pin above the rate bound" added (done in this branch).
- C2: the member's own outputs include its payout scripts (3.4). C12 and R3 unchanged.
- Section 14 point 2 (free seats) now applies in full (open point 7).

### 10.5 `terms.md`, `journal.md`, `storage-encryption.md`, the chain port, the core contract

- `terms.md`: E's placement (4.4) for the design-2 slices: E = E_wd + (B − 1) + (D + 3)·A + M_host at least; per-factory limit of 230 members while a distribution transaction is signed; recompute T1-long (open point 1).
- `journal.md`: `exit_plan` gains E and the payout txids; record for payouts sent.
- `storage-encryption.md`: invariant T admits payouts (6.6); bundle step kinds 4 and 5.
- **Chain port**: `gz_chain_broadcast_package` (one parent, one child); per-server broadcast results; mempool spends of watched outpoints (6.4 step 2); one broadcast-only endpoint. The port must say which servers accept packages; today that is mempool.space among public servers and Gazpacho's own signet node.
- **Core contract** (`event.h`, `action.h`): the changes listed in draft 2 10.5 (time on every event; outpoint-spent and transaction-status events; block connected and disconnected; chain state; broadcast result; fee estimate; mempool floor; wallet coins; watch by outpoint and by txid; broadcast package).

**Rationale for section 10.** This draft changes only `exit.md`; every other document keeps its current text until its own pass, and this list is what that pass must do. Nothing here should be implemented from this list alone.

## 11. Tests

### 11.1 Simulator first

Every path of section 7 as a scenario, honest and adversarial, with independent accounting from the confirmed transactions alone (X-I6), under both rule sets where the path has both. In particular, under design 2:
1. E-6 and E-7 at every depth, with nothing published, with the root published (distribution transaction void), with each prefix of the path published, and with the host's next tree transaction or commitment in the mempool at E: every member paid at least its capacity (tree) or output less fee and anchor (channel).
2. H-1 completed before E (the member's balance on the host's commitment), stopped halfway (payouts at E cover the rest), and late (the host's commitment and the payout racing after E: the member gets at least its balance either way).
3. A payout broadcast at tip E − 1 is refused as not final; at tip E accepted.
4. A locked wallet through E: the watcher publishes the payouts; no unlock needed for the balance.
5. A member owed nothing publishes its payouts at E (X-7).
5a. A design-2 proposal whose leaf kickoff's output into the leaf transaction keeps the INTERIM host timeout leaf (or any script path), or whose any other shared output has a host-alone absolute-height path: refused by every member (3.3); with the check switched off, the host's sweep at H_leaf + 1 takes the member's channel before E.
6. Every INTERIM test of draft 2 11.1 while its slices run.
7. Crash at every save point; chain-view cases of 4.6; pinning on a payout's anchor and the own-output bump.

### 11.2 Signet, Slice 1.5

The 27 tests S1 to S13 and S21 to S34 of the exit-path audit (2026-11-14), adopted as written: S1 to S13 (timeout recovery, one path, a second path, untouched branches swept, never funded, funded late, funding below the floor with a host child, funding replaced, abort after partial signatures, abort in the nonce step, restore and replay, a step bumped through its anchor with package submission, two servers disagreeing), S21 to S25 (spend-back, spend-back losing the race, understudy at the ready check, understudy mid-signing, attempts until the budget ends), S26 to S28 (friendly close of an empty factory, with one member silent, withheld then published; if the owner agrees), S29 (a member owed nothing stays away), S30 (locked Slice 1 wallet), S31 (the host's sweep cannot jump the queue), S32 (a stranger's child on an anchor), S33 (S1, S2, S3, S12 again on the TRUC trees of the re-import) and S34 (the end-date payout, after the re-import of #508). S1, S4 and S31 test INTERIM paths and are rerun as their design-2 counterparts after #508: S1 and S4 become "the host recovers by a friendly close or forced exits; whatever is unspent at E pays the members", S31 becomes "the host's commitment and the payout after E" (H-2).

**Release blocker for Slice 1.5** (review A of the re-import, M1): tree transactions are version 3, which Bitcoin Core before 28.0 refuses as non-standard, and at 0.1 sat/vB a server whose floor is higher refuses each step alone. Slice 1.5 is not done until (1) the chain port has `gz_chain_broadcast_package`; (2) the program checks that each configured server accepts a version-3 tree step, alone or as a package; and (3) the strip warns when none does. The regtest run of #46 (`tools/regtest-tree.py`; the paragraph **Sent alone** above) shows the node's side.

### 11.3 Signet, Slice 3 (needs `channel.md` and #508)

| # | Test | Pass when |
|---|---|---|
| S14 | A member with a balance, every rule off, host stopped, app running | Paid at E by the payouts; amounts ≥ balance less fees |
| S15 | The same, the member's program restarted and left locked through E | The watcher publishes the payouts; no unlock needed |
| S16 | A member with no on-chain coin | Paid with anchor-only children; a payout bumped from its own output after unlock |
| S17 | Host breach while the member is locked, before and after E | The penalty confirms by `penalty_send_by` |
| S18 | H6: a silent member with a balance | The host starts forcing it out at `host_spare_by`, its commitment confirmed by E − (B − 1) and the leaf's spare liquidity swept before E + 1; the balance sits on the host's commitment; no channel or spare-liquidity payout confirms for that leaf |
| S19 | An incoming payment pending at `payments_stop_at` | Settled or failed back; none accepted after |
| S20 | Restore from an old backup | No automatic commitment; at E the payouts confirm to the member's payout scripts and the restored wallet finds and spends them by its gap-limit scan |
| S35 | The host withholds the aggregated payouts | No member acknowledges; no funding; every member Abandoned, then Dead (C-4 step 5) |
| S36 | A revoked host commitment published after E while the member's wallet is off and only its watcher (or tower) runs once per watch interval | The penalty confirms by `penalty_send_by`; without the watcher the loss is recorded (the stated case) |

### 11.4 Regtest (M5)

Every member paid at once at E with full mempools at 128 and 230 members (the distribution transaction's limit) and at 512 members with the root published; a reorganisation of depth B − 1 and B across the host's forced commitment near E; a fee spike lasting M_spike + 1 blocks; pinning on a payout's anchor at the 234-sat threshold and its own-output bump; the free pin by the next pre-signed level with nSequence = 1 on every tree transaction, on Core 29.0 and 29.1 nodes, at the default tree rate and at higher host-chosen rates: the next level must not enter a block with its unconfirmed parent at any rate (the regtest comparison `design-compare-2026-12-02` found no such block at any rate), and a fresh child on a step's anchor must stay evictable by sibling eviction; forcing every member of a 230-member factory in one window after E_wd (block space and H7's coin count, open point 31); package submission against a node below and above 29.1.

### 11.5 Vectors

Section X of `tools/spec-vectors.py` (X1 to X9) is unchanged and still checks the INTERIM numbers. **Owed** (open point 15): X10, the design-2 dates of 4.4 (`host_spare_by`, `host_force_by`, `host_stop_credit`, the placement rule of 178, 184 and 190 with S_spare 144) for T1 and T1-long; X13, R(root) with the payout reserve (804,835 at 4 members, 0.1 sat/vB) and P(r) at 125 vbytes; X14, the nSequence = 1 check (a tree transaction is not valid in its parent's block; the member's refusal of a design-2 tree without nSequence 1), values not yet written; X11, the payout's size, fee and the anchor-only package rate; X12, the distribution transaction's size at 3 to 230 members against the TRUC limit.

**Named for design 2's build** (S2, 2026-12-08; `docs/design-2026-12/DESIGN-2-BUILD.md` pieces B6 and its section 1.4). The letters above keep their meaning; each gains the bytes the build needs, at T1-4 and T1-16, R = 100, 1,000 and 10,000 sat/kvB:
- **X10** also: the design-2 dates with the proposal's S_spare, as above;
- **X11** also: every **tree, channel and spare payout** of the tree, its unsigned bytes, txid, sighash and amounts to the satoshi (T1-4 at 100 sat/kvB: the root output's payout 201,016 to each of two members, the depth-1 output's payout 200,763, the channel payout 100,000, the spare payout 100,000; fee 17, 13, 13, 13 and anchor 240); and at least one tree payout whose division leaves a remainder other than 0, its fee ⌈R × size / 1000⌉ plus that remainder (fix round 1, revd2sb L4);
- **X12** also: the **distribution transaction**'s unsigned bytes, txid, sighash and amounts (T1-4 at 100 sat/kvB: 201,142 to each member and 201,143 to the first, fee 26, anchor 240), with the branch of the import's amount function named (`safety-rule.md` C8 distribution row);
- **X13** also: the funding (804,835 at T1-4, 100 sat/kvB) and every channel output (100,253) and spare output of the design-2 tree;
- **X14** also: the **design-2 tree**'s unsigned bytes and txids, built with the builder's end height 0 and nSequence 1, and the same after the top-down rebuild of the import's tree (`DESIGN-2-BUILD.md` 2.4 (c)): every byte, txid and sighash equal.

Every figure above is computed by hand in `DESIGN-2-BUILD.md` 1.4 [R]; the vectors fix them, and a vector that disagrees wins over this text.

## 12. Open points, with owners

"Owner" is the project owner; "upstream" is SuperScalar's maintainer, asked by hand-off only, never in public.

| # | Point | Owner | Recommendation |
|---|---|---|---|
| 1 | Terms for the design-2 slices: E placed `host_spare_by` after the wind-down (4.4), and T1-long recomputed now that a member's `leave_by` is gone (draft 2's 252-block wind-down was sized for INTERIM `move_by`) | Owner; `terms.md` | Place E = E_wd + 190 at D ≤ 3 on signet (S_spare 144) (decision of 4.4, pending the owner); recompute T1-long with X10 |
| 2 | `move_by` under design 2 depends on the host's `host_force_by`, which the member cannot check | Owner; `MULTI-FACTORY.md` | Publish the host's A, B and M_host in the terms, so the member can compute it |
| 3 | **Closed 2026-12-03 (owner decision): no payout on the leaf kickoff's output into the leaf transaction**, as #508 and the designer; the output is key-path only and the member holds the leaf transaction fully signed before it acknowledges (3.1, 3.3). The earlier decision to add one is withdrawn, and it is not asked of #508. Was: whether #508 gives that output a payout | — | — |
| 4 | **Closed 2026-11-16 by 5.9**, owner to confirm. Was: the channel payout pays the output less its fee and anchor (253 sat in T1 at 0.1 sat/vB, 1,480 at 10), below a full balance. Now the host funds that fee and anchor as the reserve P(r) above the capacity, so every payout pays at least the capacity (C8) | Owner; `safety-rule.md`; upstream (#508) | Adopt 5.9; ask upstream (#508) only for the one-member payout's exact size, and to size the channel output as capacity plus P(r) when it builds payouts |
| 5 | **Closed 2026-11-17 by 3.4, pending the owner's confirmation; closed for Gazpacho's build by 3.4's rationale (S2, 2026-12-08): Gazpacho builds its payouts itself.** Was: the payout's destination. Now: a 34-byte P2TR script from the member's BIP 86 receive chain, a fresh index per factory, named in the round | Owner; upstream (#508) | Still ask upstream, by hand-off, to accept a payout script per member, as for the channel script; nothing waits on it |
| 6 | `host_silent` under design 2: an offer, not an automatic exit | Owner | Adopt: an exit costs fees the payouts avoid |
| 7 | Free seats: a silent member owed nothing still costs the host a forced exit or its capacity at E | Owner; upstream | Land the proof-of-coin step with the payouts (`safety-rule.md` 14) |
| 8 | Fee budget: 25% of the recovered amount, 90% once late | Owner | Adopt |
| 9 | **Closed (SL2-A5e, 2026-12-08)** with 5.6's withdrawal: no pre-signed child ladder, so no coins set aside for one. Was: fee coins set aside for a locked exit or payout | Owner | — |
| 10 | Factories joined after a backup: the host hands back the signed tree and payouts (R7) | `safety-rule.md`; upstream | Specify with the restore pass; ask whether upstream's recovery data includes payout signatures |
| 11 | A release the member can co-sign alone after paying across, so the host recovers without forcing | Owner; upstream | Design it with rotation (M4); until then the host forces or closes with everyone |
| 12 | A cooperative close with one member missing: one funding output needs every signer, so no close of the rest exists. The close itself is specified in `close.md` (2026-12-09) | `close.md` open point 1; owner | Specify the fallback: the others move by paying across (E-2), the missing member is forced out (H-1) or paid at E; partial cooperation with rotation (M4) |
| 13 | Understudies in `messages.md`, `journal.md`, `signing-round.md` | `signing-round.md` | Bring in with the next pass |
| 14 | Package relay: only mempool.space offers a public package endpoint; our own signet node otherwise | Owner; chain port | Build `gz_chain_broadcast_package`; S12 records which servers accept packages |
| 15 | Vectors X10 to X14 for the design-2 formulas and the nSequence = 1 check (X14 owed: no vector exists yet); vectors for the CH-19 penalty record and for `close_request` (CH-21) once their formats are fixed | This spec | Add with the review round's fixes |
| 16 | When #508 lands, and the commit to import; whether the 230-member limit stays | Upstream | Ask by hand-off; re-import once it merges |
| 17 | Mainnet constants (B, A, M_spike, `WARN_LEAD`, `OPEN_MARGIN`, M_host) | Owner | From signet and regtest measurements, before any mainnet build |
| 18 | The member's default fee-rate ceiling now that the host pays (5.9) | Owner; `safety-rule.md` C8 | The term's ceiling, 1,000 sat/vB, as a sanity bound; the member's real fee limit belongs on the chain-cost joining fee (term 70) |
| 19 | Which rate a host should choose, given that a member leaving alone spends the host's prepaid path fees | Owner | 0.1 sat/vB by default; measure on regtest with the #46 helper before adopting |
| 20 | A fee ladder of pre-signed tree transactions | Owner | After 1.0.0 |
| 21 | The watch interval: W as a long channel term (CH-4, CH-15), its defaults, a tower for host commitments under H19, after E included (H1 of the review) | Owner; `channel.md` | W ≥ 144 on signet, ≥ 2,016 on mainnet; tower holding only the penalty file |
| 22 | Placement against `host_spare_by` (decided, pending the owner), or accepting that forced members keep the spare liquidity | Owner | Keep the decision of 4.4 |
| 23 | **Closed 2026-12-03:** the payouts arrive in the creation tier's result, before `round_ack` (`messages.md` 7; `signing-round.md` 5). Was: the member withholds its funding acknowledgement until it holds the payouts (3.3) | — | — |
| 24 | Which capacity the builder and the tree payouts use (`channel_sat` + P(r)), and R(leaf) under design 2 (`terms.md` 4.2, 4.4) | `terms.md`; upstream (#508) | As 5.9; vector X13 |
| 25 | Who enforces CH-14's balance cap | `channel.md` | Both: the member refuses, the host keeps its side above P(r) |
| 26 | **Closed 2026-12-03 (owner decision 3): nSequence = 1** on every tree transaction and every pre-signed transaction spending a tree output that someone other than the member can complete (`safety-rule.md` C8); the rate cap is removed (5.5, 5.9). Was: the free pin by the next pre-signed level at host-chosen rates | — | — |
| 27 | **Withdrawn 2026-11-17**: recovery keys contradict R2 and R3; replaced by the payout script of 3.4 (open point 5) | — | — |
| 28 | Which fee rule is in force on which import: one `fee_per_tx` on `e6573950` (INTERIM), own size from #46 on | `terms.md`, `safety-rule.md` | As 5.9 |
| 29 | The payout's sighash and output-size assumptions behind P(r) (125 vbytes) | Upstream (#508) | Ask with open point 4's remainder |
| 30 | Detecting servers that refuse version 3 or P2A (5.9) | Chain port | `chain_no_truc_server`; keep one known TRUC endpoint |
| 31 | Mass forcing at E_wd in a 230-member factory: block space and H7's coin count when every member is forced in one window | Owner (host side) | Measure on regtest; host terms state how many it can force per block |
| 32 | **Mostly closed 2026-12-03 (owner decision Q3, and the reviews of #138): one payout index per seat**, reused by every attempt of the lobby; free once the seat is closed and no partial signature was ever released under it, or every such attempt is Dead (or funded but not live), or the lobby was dropped under the watch budget; the lowest free index reused first; so at most P = F_open + `max_joined` + 24 pool indexes are unused at once, and a restored wallet scans with a gap of 20 + 2P + R (+ 2S while INTERIM recoveries run, 3.4), R = 2 × `max_joined` retired indexes (3.4). **Residual:** (1) closed for a restore that has the guard or an export: the guard carries `payout_high` and a restored wallet scans at least up to it plus the gap; a restore from the 24 words alone after several stale restores can still need a longer scan, and the person is told how far when they clear the claim count; (2) closed by the confirmation reviews of #138: an index freed after its script was seen can be claimed first by someone who saw it; the host then refuses with reason 130, and the member retires the index and takes a fresh one (3.4), at most two per seat and at most R outstanding; past R the member readies in no new lobby until a higher index is used on chain (liveness only). Was: receive indexes burned by aborted creations could outrun a restored wallet's gap limit | `journal.md` 8.3; this spec | Done: `payout_high` in the guard; test the H-2 steps of the review (60 lobbies cancelled after the ready check, then an honest one; a restore finds the honest payout) |
| 33 | **Closed (SL2-A5e, 2026-12-08)** by `channel.md` 4.3 and CN-D4: the member's `to_remote` on the host's commitment is a key-path-only BIP 86 output of a receive-chain key, which the ordinary gap-limit scan finds. Was: CH-16's `to_remote` had a CSV-1 script | `channel.md` | — |
| 34 | **Moved** to CH-OP-1 (10.1.1) *(Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.)*, reworded: penalty rungs pay the factory's existing `payout_script`; the poison builder is 1.1.0 (open point 36) | — | — |
| 35 | **Closed 2026-12-03:** `payout_script` is record 64 of `ready` and `payout_scripts` record 64 of `round_propose` (numbered in `PROTOCOL.md` 4.1's application range after the review of #138) (`messages.md` 6.4, 7.2) | — | — |
| 36 | 1.1.0, when leaf states advance: the poison. The design poisons both the channel outputs and the spare liquidity of a superseded state (topic 1242 post 1 [S]); the import poisons the spare liquidity only, behind a revealed secret [C at `50f7fa13`: `factory.h:576-735`]. Its outputs are fixed in a pre-signed transaction and pay each member's factory key, `f->pubkeys[i]` [C: `src/factory.c:4609-4630`, `:4855-4867`], which R3 makes unspendable after a restore. Penalty check M5, M6. Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed | Upstream, by hand-off only; the 1.1.0 specification | Ask upstream, with open point 5, for a payout script per member in `factory_build_l_stock_poison_*`; the member's `payout_script` from `ready` (3.4) then covers it. Ask why the channel outputs are not poisoned |
| 37 | `W_host`, the host's penalty window (H14): the `to_self_delay` it sets on members' commitments, as a published channel term. Penalty check M9. Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed | `terms.md`; `channel.md` | A term in the host's published terms; the member refuses one above its own maximum (its exit time grows with it) |
| 38 | T3 storage: where the host-independent copy of CH-19 lives (**decided, tentative owner decision 2026-12-07:** a tower by default, a folder the person chooses as an alternative or addition; CH-20, `watchtower.md`); still open: a revocation count per channel in the restore guard (`safety-rule.md` R6), so a restored wallet can tell whether a record it found is complete; `DESIGN.md` 9's "one copy with the host" to say that copy never holds the only penalty data. Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed | `storage-encryption.md`, `journal.md` 8.3, owner | As CH-19 and `safety-rule.md` R8 |
| 39 | `close_request` (CH-21) is not yet in `messages.md`, nor is `close_answer_blocks`, the host's deadline to answer it. *(Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed.)* | `messages.md` | Add it with the next messages pass |
| 40 | (P5.) The host's spare-liquidity sweep and H20: under design 2 the spare pays the leaf's member from E (3.1), so P5's spare sweep, INTERIM-only, cannot survive #508 unchanged. Also at #508: delete the CLTV branch of the signer's `host_sweep`, the automatic start and the owed snapshot; the 2S term of 3.4's restore gap goes with them. Residual until then: an index leaked by a crash between raising the mark and the `exit_destination` batch is not counted in 2S | This spec; `docs/notes/signer.md` | Keep a spare sweep only so that it confirms by E (`host_spare_by`, 4.4), never after E; or count the leaf's member as owed |
| 41 | (Independent verification 2026-12-09, `docs/reviews/verifyscope-2026-12-09.md` M1, Medium; item 15.) Key handover, revisited with the correct reasoning: 1.1's old rationale ("a handed-over key would not move the payouts") was wrong and is corrected there. A handed-over key lets the host spend a tree node by key path before E. Handover is the designer's main cooperative exit, and its absence is the main cost in laddering (the host can recover from drained members only by a close with everyone, a cut plus forcing, or losing capacity at E) | Owner (Q4); the laddering specification | Keep no handover for 1.0 (owner decision Q4). Revisit with laddering, under 1.1's conditions plus a fresh factory key per factory, never shared with the channel, handed over only after the member's payment is final |
| 42 | (Verification M2, Medium; item 13.) The leaf kickoff's output into the leaf transaction has no payout (open point 3). If the host publishes the leaf kickoff and stops, a coinless member can push the leaf transaction only through the 240-sat anchor-only child (5.2), so in a fee spike its funds are frozen until fees fall. A freeze the host can cause at a cost to itself, not a theft | The kickoff-payout work (a separate change), which re-specifies it under open point 3; owner | Follow open point 3. The leaf-kickoff sections of this spec are left to that work |
| 43 | (Verification M4, Medium; item 11.) The watch interval (0, 4.4, O-1; 121 blocks on signet) against the designer's promise that a client need "come online at least once in the lifetime of the factory" (topic 1143 post 3 [S]). Only a tower meets the designer's promise for a member that is rarely online | Owner; release requirements (`docs/design-2026-12/ROADMAP.md`); open point 21 | The release discloses the watch interval to the person, and a tower is the default (open points 21 and 38) |
| 44 | (Verification item 16.) R = 0.1 sat/vB is right for the test networks but is in effect a zero fee on mainnet, and a coinless member can then be stalled (open point 42) | Owner; `terms.md` 9 (`min_tree_feerate`, `max_exit_cost`) | Before any mainnet build: a default member floor on R (`min_tree_feerate`) high enough for mainnet, and the worst-case exit cost (5.10) on the join screen. No change on signet |
| 45 | (Verification H1, High; item 2.) Liquidity sales (1.1.0) must not be specified or built with the pseudo-Spilman stock's host path `L & CSV` (topic 1242 post 1 [S]): it lets the host sweep stock S_k by its relative delay once its parent confirms, so every channel sold after step k depends on the buyer confirming step k + 1 in time (`specs/02-paths.md` PA-PS4, CRITICAL). A coinless buyer can push a step only through the anchor-only child, so in a fee spike it loses the channel it paid for and any balance in it. Also from item 2: "the poison" (open point 36) is not what protects a sale; in topic 1143 post 16 the protection is the burn transaction together with a stock whose host path is CLTV at the tree's timeout, and the poison applies only to replaced Decker-Wattenhofer states. A K = 1 leaf is not a pseudo-Spilman factory in the designer's sense (topic 1242 post 1 [S]) | The 1.1.0 specification; owner | Specify sales only for K > 1. Under design 2 the sold stock carries no host-alone path, only its lock-time payout to members at E; if one is kept, CLTV ≥ E, never CSV. Build the burn only if a step pays 0 fee. Drop K = 1 sales (a bigger first channel does the same). Until then, no sale (fail closed), as today |
| 46 | (Verification item 3.) Timed Decker-Wattenhofer levels: each layer adds its nSequence ladder to every hosted payment's expiry, and needs the poison on every replaced state and a P2A design that blocks the old-state race (topic 1143 post 13 [S]) | The 1.1.0 specification; owner | At most one timed layer (the leaf state transaction that hosts K > 1 sub-factories), introduced together with sales (open point 45), never alone. Its expiry cost shown on the join screen with the account limit |
| 47 | (Verification item 5.) Raising the 23-member cap (`docs/notes/big-factory.md`): 127 is superscalar.win's figure, not the designer's ("several dozen clients", topic 1242 post 1 [S]). The stated bounds disagree: `docs/DESIGN.md` said 512, design 2's distribution transaction caps at 230 (3.1; open point 16), `GZ_TREE_MAX_MEMBERS` is 256 | Owner; the signing engine and wire format (SAFE lane) | Stage it: 64 members first. Reconcile 512, 256 and 230 to one stated maximum (230 while the distribution transaction is TRUC) |

## 13. Review checklist

1. Section 3.1: does every shared output of a 1.0.0 tree have a payout with lock time E, and no host-alone absolute-height path, in the code being imported? Which outputs have none (the leaf kickoff's output into the leaf transaction, 3.1)?
2. Section 4.1: is a payout with lock time E final in block E + 1 and accepted into a mempool at tip E?
3. Section 4.4: is `host_force_by` enough for the host to bury its commitment before E + 1? Is the placement rule enough for every member of a factory, forced in parallel?
4. Is it true that after E every spend of a shared output on a member's payout path pays the member at least its balance (the channel payout paying at least the capacity, 5.9), **except a revoked host commitment, which only a penalty within W answers** (O-1)? List every competing spend.
5. Can any INTERIM rule be mistaken for a design-2 rule, or be relied on with real funds?
6. Section 5.8: is any property listed as enforced actually assumed?
7. Section 6.6: can a payout in the bundle, in any old copy, move value away from its rightful owner?
8. Section 6.4: can a member ever void its own or a sibling's payout by what it publishes?
9. Section 7: does every one of the 35 paths name, for every step, who acts, which transaction, the lock time or deadline, who pays and how, what is watched, and what follows a failure?
10. Section 8: does it classify every possible spend? Is S8 truly impossible without the member's key?
11. Section 9: do H6, H19 and H20 contradict H1 to H18?
12. Is any safety claim here stated without a mark, or stronger than its source?

13. Section 4.4: does the placement of 190 blocks at D = 3 let the host sweep every forced member's spare liquidity before E + 1? Section 5.5: does nSequence = 1 remove the free pin on every pre-signed transaction someone other than the member can complete? Section 3.4: can a payout script ever be reused across factories, or be missed by a restored wallet's scan?

14. Penalty fixes (proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`); not itself reviewed). Section 6.7: is the window table right, and is there any unilateral move a restored member without penalty data has that the table misses? CH-19: is the record enough to rebuild and sign the penalty for a revoked host commitment's own output, with CH-18's key? C12's exception: can it ever be used to sign anything but a penalty against a confirmed commitment? CH-21: can the host still tell a restored wallet from one that is leaving?
