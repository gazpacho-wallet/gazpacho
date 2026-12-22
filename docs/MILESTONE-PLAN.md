# Milestone plan: from today's `main` to 1.0

**Built on tentative owner decisions (2026-12-07 onward); to be compared with the owner's final answers.**

Docs only, 2026-12-22 (job msplan). **SAFE lane, docs only: it changes no spec rule, amount, bound or check.** It orders work, states when each milestone is done, and names the owner rulings each one needs. Where this file and a specification differ, the specification wins and this file is corrected.

**Why this file exists.** The owner, 2026-12-22: "don't skip ahead, but make sure we have a solid plan to get from here to clearing all milestones." **1.0 is the whole of SuperScalar** (`docs/ROADMAP-1.0.md` 1); today's build is a milestone on the way, named by the owner **0.9 "Timeout tree"**. There is no release between 0.9 and 1.0 that carries a version name of its own; builds between them are signet test builds.

**What it is built on.** `docs/ROADMAP-1.0.md` (the phases Payments, Safe exits, Renewal, Receiving room, Shared leaves and sales, Release; gates (a) to (d); the ten-step plan to Slice 2 on signet, P-1 to P-10; the owner's build order of 2026-12-17; 0.9's done-when in its 1.1). **Refreshed against** `main` at `89e2fb8c` (2026-12-22, after #366 and #334 merged) and every open pull request of that day, each read on GitHub. Where a roadmap row and today's `main` disagree, this file follows `main` and says so.

**Sizes.** Every size is a **range in builder-days, marked [estimate]**: one builder-day is one day of one builder job on the build server, before reviews and fix rounds. Figures from `docs/full-scope/README.md` 1 are **quoted** and marked "(quoted)"; the line and week figures of #369 are quoted with its own [E] mark. **This file gives no calendar date.** Section 18 says what the ranges depend on.

## Contents

0. In one screen
1. How to read a milestone
2. Where `main` stands today (2026-12-22)
3. M1 Claim safety merged
4. M2 The release gates
5. M2a The rest of the balance gate (added)
6. M3 LH-1, the late-host rule
7. M3a The separate signer's creation checks (added)
8. M4 Finish end-date design 2, and the exit engine's part 2
9. M5 Balances unlocked in test builds, and the full regtest run
10. M6 The owner's final OK for design 2
11. M7 Slice 2 on signet, and the public signet build 0.9 (M7a to M7e)
12. M8 In-flight host cover and the member's protection screens (M8, M8b)
13. M9 Griefing fixes
14. M10 Renewal
15. M11 Receiving room: JIT channels
16. M12 Shared leaves and liquidity sales
17. M13 Many factories, 64 members, phone wake-up (host side), the screens and the usability test
18. M14 Release
19. What the ranges depend on
20. The critical path
21. Every owner ruling still open
22. Rules for not skipping ahead
23. Deferrals, and their AFTER-1.0 rows
24. Decisions (D-msplan-n)

## 0. In one screen

| # | Milestone | A person can, when it is done | Size [estimate], builder-days | Blocked by |
|---|---|---|---|---|
| M1 | Claim safety merged | receive a payment that the host cannot keep by withholding the claim (in test builds) | 3 to 8 | owner: D |
| M2 | The release gates | be sure every payment released to them is laddered, tower-acknowledged and one at a time, with a way out of a stalled hold | 35 to 70 | M1; #359's spec pass; owner rulings |
| M2a | The rest of the balance gate (added) | hold a balance in a test build knowing every listed protection is in code | 45 to 90 | M1 for B0-17 |
| M3 | LH-1, the late-host rule | be paid even when the host publishes its state too late | 30 to 65 | owner: the ten rulings; M1 (CE-1) |
| M3a | The signer's creation checks (added) | know a hacked wallet program cannot get a bad factory signed | 15 to 30 | — |
| M4 | End-date design 2, and the exit engine's part 2 | have a solo-tree factory pay them at its end date through the real program | 35 to 70 | owner: R; M3 for the late-host timing |
| M5 | Balances unlocked in test builds, full regtest run | hold and move real balances in a regtest factory, with every hostile case before balances green | 20 to 40, plus run time | M1 to M4 |
| M6 | The owner's final OK (gate (d)) | join a design-2 factory from a release build | 1 to 3 | M5 |
| M7a | Slice 2 on signet (P-10) | pay, be paid, be killed mid-payment and leave without the host, on signet | 10 to 20, plus at least one factory term on signet | M6; owner: the signet cap |
| M7b | Safe exits, Slice 3 (added) | ask the host to close, or leave by force, and be paid exactly | 12 to 25 | M7a for SN-5 |
| M7c | Bigger factories and the wider network (added) | join a factory of up to the proven size, and pay across Lightning | 20 to 40 | M5 |
| M7d | The public signet binary's tracks (added) | find a host, join a public lobby, use their own chain source, run a host | 50 to 90 | — (runs beside M1 to M7a) |
| M7e | The public signet build 0.9 | download 0.9.x and do everything in 0.9's done-when on signet | 5 to 10, plus signet time | M7a to M7d |
| M8 | In-flight host cover, the setting, the join rule, the fee monitor and alerts, tower status, the deadline calendar | receive a payment the host covers, choose what happens without cover, and see every deadline and alert | 45 to 95 | M2; owner: Q11, Q-setting |
| M8b | Fee-paying towers (added) | have a tower that is not the host publish and pay for their payout | 15 to 30 | M7a; owner direction 4 confirmed |
| M9 | Griefing fixes | use a factory that a free-riding stranger cannot cheaply attack | 15 to 35 | owner choices on #370 |
| M10 | Renewal | have their factory renewed into the next one with their balance, at a stated fee, and leave early | 125 to 200 | M7e; gate (a)'s creation checks; owner: cadence, exit open point 11 |
| M11 | Receiving room: JIT channels | receive more than their factory's room through an on-chain channel the host opens | 40 to 65 | M10 (4b); M7c (Slice 5) |
| M12 | Shared leaves and liquidity sales (and the timed layer if in) | share a leaf and buy receiving room from the host's stock | 70 to 100; 130 to 180 with the timed layer | M10; gate (c); gate (b) if the timed layer is in |
| M13 | Many factories, 64 members, phone wake-up (host side), the screens, the usability test | hold factories with several hosts, rolling forward; join a 64-member factory; use finished screens | 70 to 120 | M10, M12, M7c |
| M14 | Release | download a reproducible, signed, audited 1.0 for the main network | 120 to 170 | everything above |

**Total:** about **780 to 1,375 builder-days [estimate]** from today to 1.0, without the timed layer; about **840 to 1,455** with it. `docs/full-scope/README.md` quotes "about **365 builder-days** without the timed layer, about **425** with it" (quoted) for the features of its files 01 to 11, excluding many factories (12) and JIT (13), and before the claim-safety, cover, LH-1 and design-2 work of 2026-12 that rows M1 to M8 carry. The difference is that work, plus ranges that include fix rounds of the kind recent SAFE pull requests needed (2 to 6 rounds each: #354, #360, #361, #369).

**Critical path in one line:** M1 → M2 → {M2a, M3, M3a, M4} → M5 → M6 → M7a → {M7b, M7c, M7d, M8, M8b, M9} → M7e (0.9) → M10 → M11 → M12 → M13 → M14, with M7d and the release track of M14 running beside everything from today.

**Open owner rulings:** 52 (section 21), of which 35 block a milestone on the way to 0.9 (M1 to M7e).

## 1. How to read a milestone

Each milestone has the same seven parts:

1. **What a person can do** when it is done, in one plain line.
2. **DONE-WHEN:** a checkable list. A milestone closes only when every line holds and its reviews are recorded (section 22).
3. **Work items** in dependency order, each with its pull request (or "not started"), its lane (the project's lanes: SAFE or FAST) and its size as a range marked [estimate].
4. **Owner gates and rulings** needed before it can close.
5. **Assumed today without owner review:** what the work is built on that the owner has not yet read and accepted.
6. **Measurements owed** (MP items and others), with their ids where a document gives them.
7. **Risks**, and what would move it.

**Ids used.** *B0-n*: balance-gate items (`docs/SLICE-2-PLAN.md` 0.1). *P-n*: the ten-step plan (`docs/ROADMAP-1.0.md` 4.2). *CE-n, SG-n, T-n, J-1, I-n, CS-n*: pieces and tests of `docs/design-2026-12/CLAIM-SAFETY.md` 9.7. *G1 to G5*: #359's release gates (not the roadmap's gaps G1 to G15, which are written "roadmap G-n" here). *HH-n*: hostile cases (`docs/design-2026-12/THREAT-MODEL-2.md` 5). *LHR-n, LS-n, MP-1 to MP-12*: LH-1's rules, tests and measurements (#374, #360). *MP-21*: #369's measurement of the delay. *SN-n, R2-n*: Slice 2's signet and regtest sets. *MT-n*: `docs/MILESTONE-TEMPORARY.md` rows.

## 2. Where `main` stands today (2026-12-22, `89e2fb8c`)

- **Merged since the roadmap's refresh of 2026-12-21:** #329 (the separate signer, A1a part 2: the program signs through the signer), #315 (journal step 1), #319 (the locked watcher on a version mismatch), #349 (B9b: the signer's tree hold fed by the node, TH-3, TH-4), #350 (the solo tree's piece solo-4 part 1: the end-date payout procedure as library code, `payout_hold`), #352 (memory fix; the program's ceiling is 23 members), #356 (claim-floor proposals), #358 (the hostile suite: HH-12 to HH-16, the coverage check, the fee-market driver), #365 (cap banners after #359), #334 (the solo tree's regtests RS-2, RS-2b, RS-2c, so **P-3 is complete**), #366 (real failures from the flake audit).
- **Every member balance is still held at zero** (switch S-A, `cc->design2 = 0`, the stand-in stop, `UNPROTECTED_MAX`).
- **Open pull requests that this plan rests on:** #354 (claim safety part 1, open, not draft), #361 (part 2, I-2, draft, on top of #354), #359 (no refusals, the release gates G1 to G5), #360 (LH-1 study, round 5), #374 (LH-1 spec, tentative), #369 (host cover for 1.0), #370 (griefing audit), #371 (the AFTER-1.0 register), #372 (LSP viability), #373 (pre-signing map), #368 (fee timing: the fee monitor), #367 (host economics), #363 (R), #355 (the protected floor), #353 (UX: payout fee help, hold alerts, payment protection), #348 (fee-paying towers), #347 (claim way out), #344 (payout fee study), #362 (deterministic clocks), #40 (release engineering).
- **Expected-red hostile cases:** one, HH-12 (`tests/hostile/expected-red.txt`). HH-13 to HH-15 are owed; HH-16 is partial. #358's gap table: 140 attacks, 59 covered, 31 partial, 50 with no case.

## 3. M1 Claim safety merged (#354, #361)

**1. A person can:** receive a payment from another member or from the wider network, in a test build, that the host cannot keep by withholding the claim: the host's timeout waits D blocks and the member holds a claim ladder.

**2. DONE-WHEN**
- [ ] #354 merged: CE-1 + SG-1 (the host's HTLC-timeout carries nSequence D), CE-4 + SG-2 (the claim ladder, `gz_sg_ch_claims`), I-1 (the routing check), the decoder of the pre-CE-1 layout (D-354-2).
- [ ] #361 merged: I-2 (receiving from the wider network), with L8a = W + `M_host` + A and HH-16e green.
- [ ] Tests green in CI on the merged head: CS-11a, CS-13 (regtest), CS-15, V-CH-15, `hold_claim_delay`, `test_payment_deadline`, `program_slice2_regtest`, `hostile_hh16e_payer_forced_close`, `hostile_hh16_external_timing`.
- [ ] Mutants of the changed lines killed or triaged (`claim1.txt`, `claim2.txt`, `claim1-decoder.txt`); valgrind and both sanitizers clean in CI.
- [ ] Two reviews each (SAFE), with every finding a failing test first.
- [ ] The four matching changes LH-1 asks of #361 (D-lh1spec-19) either made in #361 or recorded as M3 work items.

**3. Work items**

| Item | PR | Lane | Size [estimate] |
|---|---|---|---|
| #354: reviews of the decoder fix, merge | #354 (open) | SAFE | 1 to 3 |
| #361: re-base on `main` after #354, re-review, merge | #361 (draft) | SAFE | 1 to 3 |
| A live multi-implementation routing run (LDK, LND, Core Lightning, Eclair; Phoenix's trampoline) in place of I-1's arithmetic (D-claim1-9: "owed ... before signet") | not started | SAFE | 1 to 2 (here); the run belongs to M7a |

**4. Owner gates and rulings:** D's default, 144 or 288 (D-claim1-1; it moves L_h, H_host and PM-2's cap, D-lh1spec-13). `C_EXT_MAX` stays 288 unless the owner raises the bound (D-claim1-10, D-claim2-2: at D = 288 no tree fits). The host's patience on real factories under I-2, 153 → 15 blocks (D-claim2-7).

**5. Assumed today:** D = 144 everywhere, signet included (D-claim1-13); every rung TRUC (D-claim1-3); the top rung at p − 330 (D-claim1-5); "both ends upgrade together" with no capability bit (D-354-4).

**6. Measurements owed:** the live routing run (D-claim1-9). None has an MP id.

**7. Risks:** the owner choosing D = 288 refuses all external receive on real factories until `C_EXT_MAX` is raised, which is the owner's bound to move. A third review round on #354's decoder. LH-1's ruling 1 option 3 would withdraw #374 but not M1.

## 4. M2 The release gates

The gates are #359's round 5 "hard gate": **no refusal is removed, and the balance gate is not lifted, until G1 to G5 are in code, merged and tested in that build.** The owner's brief adds the hold with a way out (#369 0W.1 to 0W.4).

**1. A person can:** know that a payment released to them is the only one in flight on that channel, that its claim ladder is signed and saved at release, that a tower acknowledged it before release, and that a host stalling a hold cannot freeze their balance to the end date.

**2. DONE-WHEN**
- [ ] #359's spec pass merged (SAFE, two reviews): the no-refusals rules in `spec/payment.md`, `channel.md`, `exit.md`, `safety-rule.md`, with #365's left-over texts and the two-tower rule after Q1.
- [ ] **G1 one unsettled payment at a time** (C2): CS-22, CS-14, HH-17b green.
- [ ] **G2 the ladder signed and journaled at release** (CE-2, CE-4, SG-2, J-1), with #369's rungs signed at release (0W.6, D-cover10-41): the new message carrying the host's rung signatures, G2-checked, G3-sealed, journaled.
- [ ] **G3 a tower acknowledgement of blob and seal before release** (L11, C3, CE-3): CS-16, CS-24, HH-17f, HH-17k green.
- [ ] **G4 the release budget counts the payment being released** (in #354; asserted again in the merged build).
- [ ] **G5 the climb on non-inclusion:** HH-17j green.
- [ ] **The hold with a way out** (0W.1 to 0W.4, with 0W.4a after a restore): HH-W1 to HH-W9 green; the delay stays out until MP-21 passes (#369: "1.0 is planned, built and claimed as option (iv)").
- [ ] The ladder broadcaster (T-1 to T-3), p_min and E_rel (CE-5), the hostile switch P6q: **HH-12 turns from red to green** in the same pull request as its last feature (checklist 38), its rows 9 and 10 ruled by the owner.
- [ ] CS-11 in full (tower process, member stopped), CS-12 at the engine, CS-14, CS-16 to CS-19.
- [ ] Two reviews per pull request; mutants of the changed lines; valgrind; both sanitizers.

**3. Work items** (in order)

| Item | PR | Lane | Size [estimate] |
|---|---|---|---|
| #359's spec pass (rules, inventory R24/R25, 2.5b's sum with LH-1's terms per D-lh1spec-20) | #359 is the study; the spec pass is not started | SAFE | 3 to 6 |
| J-1, the release journaled | not started | SAFE | 3 to 6 |
| CE-2, the ladder signed at release, and the rung message (D-cover10-41) | not started | SAFE | 4 to 8 |
| G1, one unsettled payment at a time | not started | SAFE | 4 to 8 |
| CE-3 with L11 and C3, the tower acknowledgement and seal; the hold with a way out inside it ("about 300–700 lines", quoted from #369; the restore way out "100–200 lines in CE-3", quoted) | not started | SAFE | 8 to 15 |
| T-1 to T-3: towers and the watcher hold and broadcast the rungs (`maxfeerate=0` for top rungs) | not started | SAFE | 6 to 12 |
| G5, the climb on non-inclusion | not started | SAFE | 3 to 6 |
| CE-5, p_min and E_rel (with #355's floor once ruled) | not started | SAFE | 2 to 4 |
| The chain-fact alerts for host timeouts and ladder events (D-claim1-11) | not started | SAFE | 2 to 5 |

**4. Owner gates and rulings:** D-norefuse-14 (A8 against A9; HH-12 cannot turn green without it, D-hostile2-3); #359 Q1, the one-of-two-towers cap (D-norefuse-24); #359 Q5, automatic spends (D-norefuse-26); D-norefuse-4, towers down; the protected floor (67,000 recommended; 50,000 or 78,000; #355's D-claimfloor-13: 78,000 or 134,000 for 31 to 90 days); Q-hold (D-cover10-38, -40, -48, -49); D-presign-12, a registered decision-3 exception for each claim-schedule family (#373).

**5. Assumed today:** the owner's 2026-12-21 "I don't want refusals of payments" as #359 packages it (D-norefuse-pkg); "one counting tower is enough to release" (#365); option (iv), the way out without the delay; #373's standard scheme of three classes and two schedules.

**6. Measurements owed:** MP-21 (#369 0W.5b: HH-W10 to HH-W13 on multi-node regtest, two Core versions; only then may the delay be added); #359's measured rates (7.55% / 6.23% against 1.87% / 2.37%) re-run on regtest; #373's PSM-M1 to PSM-M7.

**7. Risks:** the gates touch the channel engine, the signer, the tower and the journal at once, so their pull requests collide on the same files (serialize them in the order above). A tower acknowledgement makes the tower's uptime part of every release: the alert and amber Home of #359 Q1 must exist before a member sees it. Moved by: Q1 and D-norefuse-14 answers; the review rounds of CE-3.

## 5. M2a The rest of the balance gate (added)

Added because the brief's list has no milestone for P-5's items other than claim safety, and `docs/ROADMAP-1.0.md` 4.2 makes them a step of the plan (D-msplan-1).

**1. A person can:** hold a balance in a test build knowing that every protection the balance gate lists is in code: penalties, tower backups, the idle lock, keys for one lobby only, the fee caps, the climb and the secret scan.

**2. DONE-WHEN**
- [ ] Every item B0-1 to B0-19 of `docs/SLICE-2-PLAN.md` 0.1 is **merged** (not "partly"), or withdrawn in writing by the coordinator (B0-12, B0-18, B0-19; owed item O-1). B0-7 and B0-11 read as recorded there (D-planfix-2).
- [ ] The gate's unnumbered conditions: the locked watcher (#319, merged), the restore gap scan (roadmap G5, if the owner places it here, D-planfix-6), SL2-F3's commitment cost.
- [ ] The wallet sends SL2-B7's blobs and handles acknowledgements, with V-CH-8 and V-CH-11.
- [ ] Regtests R-B0-5 (the idle lock), the solo-tree payout under B0-1 (RD2-15d, RD2-15g, D-b012-11), `terms.md` 12 tests 26, 27, 30 to 39 (B0-3).
- [ ] HH-1, HH-2, HH-3, HH-5, HH-11, HH-15 (and HH-15f) green or partial with their owed asserts named.

**3. Work items**

| Item | PR | Lane | Size [estimate] |
|---|---|---|---|
| B0-1 owed parts (solo-tree payout tests) | not started | SAFE | 2 to 4 |
| B0-3 owed tests | not started | SAFE | 2 to 4 |
| B0-4 R-B0-5 regtests; B0-13's B0-13b | not started | SAFE | 3 to 6 |
| B0-5 keys for one lobby only (after D-lobbykeys-1) | #241 merged in part; rest not started | SAFE | 3 to 6 |
| B0-7 the rung comparison | not started | SAFE | 1 to 3 |
| B0-9 the onion differential's live cross-check | not started (#242 merged) | SAFE | 3 to 6 |
| B0-10 owed parts | not started | SAFE | 2 to 4 |
| B0-11 the forcing notice (`force_warning`, kind 257 wired) | not started | SAFE | 3 to 6 |
| B0-14 the member side of the climb; B0-15 the wallet child port; B0-16 the node plumbing | not started (#260 merged) | SAFE | 9 to 18 |
| B0-17: closed by M1 and M2 (CLAIM-SAFETY) | #354, #361 | SAFE | counted in M1, M2 |
| The wallet's blob sending (SL2-B7, program side) | not started (#327 merged) | SAFE | 4 to 8 |
| The restore gap scan (roadmap G5) | not started | SAFE | 4 to 8 |
| SL2-F3, the commitment's cost and row 186's join check | not started | SAFE | 2 to 4 |
| HH cases owed before balances (P6h, P6i, P6l, P6p, P6u to P6w) | not started | SAFE | 6 to 12 |

**4. Owner gates and rulings:** D-lobbykeys-1 (before P-10); the place of the restore gap scan (D-planfix-6). Coordinator, not owner: define or withdraw B0-12, B0-18, B0-19 (O-1), confirm B0-7's and B0-11's readings (O-2, O-3).

**5. Assumed today:** the 10,000-sat absolute fee cap (D-feecap-1, tentative); B0-17 as closed by the claim-safety pieces (D-msplan-8).

**6. Measurements owed:** none with an id; EXP-3 (block delays on signet, `THREAT-MODEL-2.md` 6) feeds B and A, which every deadline here uses.

**7. Risks:** B0-12, B0-18, B0-19 are numbers with no meaning anywhere; the gate cannot close until someone withdraws or defines them. Moved by: that answer, and by tower blob sending, which also needs M2's G3.

## 6. M3 LH-1, the late-host rule

**1. A person can:** be paid in full even when the host publishes its channel state too late before the end date: a late host's balance goes to the member through a member-only late leaf.

**2. DONE-WHEN**
- [ ] Study #360 approved by its two reviewers and **accepted by the owner** (ruling 1 and the other nine rulings, section 21).
- [ ] Spec #374 merged as accepted (no longer "tentative"), with LHR-1 to LHR-14, LC-1 to LC-4, the C12 exception, records 38 and 42, journal field 24, key branch 10', vectors LH-1 to LH-7.
- [ ] Code: the late leaf on `to_local` and on every host-offered payment output of every unrevoked host commitment; the late key; the late ladder; `host_late_buffer` (S_host) in the terms with the members' cap; H_host and `expiry_too_far`; the second live host signer (if ruling 5 is a MUST); the fee-budget floor (ruling 6); late blobs on the default non-host tower (ruling 10).
- [ ] Tests LS-1 to LS-17 green, asserting amounts; HH-7l.1 to HH-7l.6 written and green (HH-7's second half, HH-14e).
- [ ] The four matching changes in the payment code (D-lh1spec-19) and #368's level 3 and 4 rows changed (ruling 7).
- [ ] Measurements MP-1 to MP-7, MP-9 to MP-12 run on regtest and recorded; MP-8 is owed to M7a (signet).
- [ ] Two reviews per pull request, mutants of the changed lines, valgrind, both sanitizers.
- [ ] **Or**, if the owner takes ruling 1 option 3 (today's design): #374 and every pointer to it withdrawn together, #359's floors marked conditional as #360 says, and M3 closed as "withdrawn" with that answer cited.

**3. Work items**

| Item | PR | Lane | Size [estimate] |
|---|---|---|---|
| #360: owner reading of the ten rulings | #360 (draft, round 5) | SAFE | 0 to 1 (packet) |
| #374: reviews, fix rounds, merge | #374 (draft) | SAFE | 3 to 8 |
| Channel: late leaf, late key, LC-1 to LC-4, CN-D4 (b), D27 | not started | SAFE | 8 to 15 |
| Signer: late ladder, the C12 exception, the key branch | not started | SAFE | 5 to 10 |
| Terms and lobby: record 42, the S_host floor and maximum, the join-time check | not started | SAFE | 2 to 4 |
| Payments: H_host cap, `expiry_too_far`, PM-2 cap, PM-13 date (with #361's four changes) | not started | SAFE | 3 to 6 |
| Tower: late blobs, soft gate | not started | SAFE | 3 to 6 |
| Host operations: the second live signer, the fee-budget floor and reserve | not started | SAFE | 4 to 8 |
| LS-1 to LS-17, HH-7l.1 to HH-7l.6, MP regtests | not started | SAFE | 4 to 8 |

No builder-day figure for LH-1 exists in `docs/full-scope/`; these are this plan's [estimate].

**4. Owner gates and rulings:** the ten rulings of #360 section 9 (ruling 1 decides whether M3 exists at all); D (from M1). #348's D-towerfee-15 asks the owner to decide before P-9: it is the same question as ruling 1.

**5. Assumed today:** the owner's working assumption 5 of 2026-12-22 (D-chat-20, -25, -26): LH-1 (b) with every ruling at its recommended option; S_host 72, D_late 144 (D-lh1spec-2); LH-1 only for new channels with record 38 in solo-tree factories (D-lh1spec-14).

**6. Measurements owed:** **MP-1** (sweep weights), **MP-2** (the cliff, with a reorg of B − 1), **MP-3** (the stall), **MP-4** (the member's own copy near E), **MP-5** (withheld partial signature until a non-host tower acknowledges), **MP-6** (a host outage of S_host − 16 blocks with and without the second signer, 64 stragglers), **MP-7** (record 24's bounds), **MP-8** (on signet: restart-to-sweep latency, tower publish latency, failover latency, an outage drill), **MP-9** (the parked balance), **MP-10** (the own-copy stall), **MP-11** (forced paths missing the hard deadline, by year), **MP-12** (how often the host's cap acts; non-conforming payers failed back).

**7. Risks:** LH-1 changes the commitment's bytes, so channels opened before it are never migrated (D-lh1spec-14); every regtest and signet run after it must use the new format, which is why M3 sits before M5 (D-msplan-7). S_host's size waits on MP-8, which only signet can give. Moved by: the owner's ten answers; ruling 4 (decision-3 exception) and ruling 5 (a second signer as a MUST) carry most of the build.

## 7. M3a The separate signer's creation checks (added)

Added because step P-6 is in the ten-step plan and in no milestone of the brief (D-msplan-1).

**1. A person can:** know that a hacked wallet program cannot get a factory signed that the member never agreed to: the signer rebuilds and checks the creation round itself.

**2. DONE-WHEN**
- [ ] A3, A4, A5 of `docs/SLICE-2-PLAN.md` 0 ("P-6 creation-checks condition") merged; S1-9a and S1-9b merged.
- [ ] MT-69 removed (the signer records the `round_id` it signed); MT-70 removed (the host signer signs only a proposal it rebuilt from its own terms).
- [ ] SP-10 green: a program that hands the signer a tree whose leaf pays the host gets no nonce or partial signature, the member's output unchanged to the satoshi; the SP tests that apply to the creation checks run both ways.
- [ ] Mutants `sg-c1-skip`, `sg-purpose-default-allow` and the creation-check mutants of `signer-process.md` 10.4 killed.

**3. Work items**

| Item | PR | Lane | Size [estimate] |
|---|---|---|---|
| A1a part 2 | #329 merged 2026-12-21 | SAFE | done |
| A3, A4, A5 | not started | SAFE | 6 to 12 |
| S1-9a (INTERIM creation, the close, record decoding) | not started | SAFE | 4 to 8 |
| S1-9b (design-2 creation rebuild in the signer, on TH-1) | not started | SAFE | 5 to 10 |

**4. Owner gates and rulings:** D-roadmap-13 (what "a separate signer process, before 1.0.0" meant) does not block M3a, but decides how much of S1 M7e needs.

**5. Assumed today:** the signer stays a library linked into every build (MT-67) until M14; only its creation checks come here.

**6. Measurements owed:** none.

**7. Risks:** S1-9b's rebuild must follow LH-1's and design 2's final tree, so a change to M3 or M4 can reopen it.

## 8. M4 Finish end-date design 2, and the exit engine's part 2 (needs R)

**Reading** (D-msplan-2): "end-date design 2" is B9b's rest, B9c and B9d of `docs/notes/d2-open.md` 10, with the payout cross-check G43 and the host's design-2 recovery (roadmap G4); "the exit engine's part 2" is solo-4 part 2, the wiring #350 left owed (D-solo4-1, D-solo4-12).

**1. A person can:** have a solo-tree factory pay them at its end date, through the real program, at a fee rate R the host signed in the terms, with the payout hold and alerts on their screen.

**2. DONE-WHEN**
- [ ] B9b's rest merged: openings O1 to O4 at R5 (retiring MT-54), the host's R4 and K-H3 resume, OF-1, OF-2, OF-5 (`round_abort` 131), retirement at Dead, D-b92-10; regtests T1 to T5 and T-S. **Switch S-A stays off** (it turns at M6).
- [ ] B9c merged (section 8's terms and dates; the stop-date stand-in and `path_seq1 = 0` removed). B9d merged (switches S-B and S-C, with MT-58 removed in the same change).
- [ ] G43, the payout cross-check, in the wallet, against the merged oracle (#221). "No member balance above the cap before #215 (the leaf-kickoff payout) and G43 are merged" is then met for the solo tree as `docs/SLICE-2-PLAN.md` 0.1 reads B0-3.
- [ ] solo-4 part 2 merged: the end-date walk in `exit_engine.c` (events, `exit_spend` what 5, fresh txid per push, `payout_hold` batches), the load-refusal flip, `exit_force.c` placement, the `zbgate.c` gate, `exit_bundle.c`, the program's handlers, setting storage, events and screens; RS-3c, RS-4's forcing branch, RS-3i on a real saved factory.
- [ ] R wired into T1 (D-solo4-6) at the owner's term-32 answer; `gz_xso_r_term`'s range per network (D-rrec-4).
- [ ] The host's design-2 recovery with a regtest that accounts for every satoshi (roadmap G4).
- [ ] The owed `[MILESTONE-ONLY]` markers in `spec/exit.md` and `spec/safety-rule.md` and the payout-at-E label (roadmap 4.6) done in a reviewed spec pass.

**3. Work items**

| Item | PR | Lane | Size [estimate] |
|---|---|---|---|
| B9b's rest | #349 merged TH-3, TH-4; rest not started | SAFE | 8 to 15 |
| B9c | not started | SAFE | 6 to 12 |
| B9d | not started | SAFE | 4 to 8 |
| G43 in the wallet | not started (oracle #221 merged) | SAFE | 3 to 6 |
| solo-4 part 2 | not started (#350 merged part 1) | SAFE | 8 to 15 |
| R: #363 adopted, term 32 wired | #363 (draft) | SAFE | 2 to 4 |
| Host's design-2 recovery | not started | SAFE | 4 to 8 |
| Spec markers and labels | not started | SAFE | 1 to 2 |

**4. Owner gates and rulings:** **R** (term 32's final answer; #363's D-rrec-1 default min(5, max(2, ⌈q90⌉)) and D-rrec-2's ceiling, option D with fee-paying towers or option B at 10); (b) against (b′) as #363 names it; #350's questions 1 to 5 (presets D-solo4-2, -5; the 10,000 cap D-solo4-9; D-solo4-3; D-solo4-8; one raise or many, D-solospec-13); D-feestudy-6 (no automatic outbidding of a hold).

**5. Assumed today:** R default 2, range 2 to 5 (#344, #350); Normal preset 10% / 10,000 (owner, 2026-12-21; the other presets tentative); end-date decisions of 2026-12-03 and 2026-12-17 ("fine i say yes").

**6. Measurements owed:** #363's backtest re-run on signet payouts; measured tower coverage of away members (#363).

**7. Risks:** R's ceiling option D needs fee-paying towers (M8b), LH-1 (M3) and tower retention; if the owner takes option D, M4's R wiring is final only after those, and the interim is option B. Moved by: the R answer; B9c's dates, which every earlier test depends on.

## 9. M5 Balances unlocked in test builds, and the full regtest run (plan step P-8)

**1. A person can:** in a test build on regtest, hold, send and receive real balances above zero, through every kill point, with every hostile case listed "before balances" green.

**2. DONE-WHEN**
- [ ] M1, M2, M2a, M3 (or its withdrawal), M3a and M4 closed.
- [ ] `UNPROTECTED_MAX` lifted **in test builds only**; release builds unchanged.
- [ ] R2-1 to R2-16 and the kill matrix (`docs/SLICE-2-PLAN.md` 4.1 to 4.3) green; Slice 1.5's R1 to R8 run.
- [ ] Every HH case whose earliest milestone is "before balances" (HH-1 penalties, HH-2, HH-3, HH-4, HH-5, HH-7, HH-10, HH-11, HH-12, HH-13, HH-14, HH-15, HH-16) green; none left in `expected-red.txt` with "before balances".
- [ ] The first **gap-hunt review** (checklist 40: balances), its findings written as cases, red until fixed.
- [ ] The regtest suite green seven runs in a row, so the owner or coordinator can make it a required check (D-planfix-9; the CI change is theirs).
- [ ] The gate owner's call on whether the nightly onion differential is enough (B0-9).

**3. Work items:** the scenarios R2-1 to R2-16 not yet scripted, the kill matrix's missing points, the owed HH switches and cases, the gap-hunt review. **20 to 40 builder-days [estimate]**, plus regtest run time on GitHub's runners (heavy runs stay off this server).

**4. Owner gates and rulings:** the regtest suite as a required check (owner's earlier Q3 (A); the CI change pending); D-hostile2-14 (the repository setting "Require review from Code Owners", or a ruleset-required workflow).

**5. Assumed today:** that test builds may hold balances once the gate's items are merged, before gate (d).

**6. Measurements owed:** the regtest halves of MP-2, MP-3, MP-6, MP-9 to MP-11 (from M3), MP-21 (from M2), EXP-5 and EXP-6 (`THREAT-MODEL-2.md` 6).

**7. Risks:** the first run with real balances finds what unit tests missed; budget one more fix round per engine. Moved by: runner capacity for the nightly deep checks; flaky tests (#362's audit).

## 10. M6 The owner's final OK for design 2 (plan step P-9, gate (d))

**1. A person can:** join a design-2 factory from a release build (switch S-A turned).

**2. DONE-WHEN**
- [ ] The owner confirms in writing, as final, the tentative decisions design 2 rests on (end-date design, payouts, the exit-fee rule, R, claim safety, LH-1's answer, the release gates).
- [ ] The B9b pull request that turns S-A cites that confirmation in its body, and merges after it.
- [ ] Every [CRITICAL] decision of M1 to M5 is answered or explicitly carried by the owner.

**3. Work items:** an owner packet: one page per decision, with what was built and tested (**1 to 3 builder-days [estimate]**); the S-A pull request (FAST once confirmed, its code being one switch, but SAFE by "when unsure").

**4. Owner gates and rulings:** gate (d) itself (D-roadmap-7 reads it as S-A at B9b).

**5. Assumed today:** that S-A is the point meant (D-roadmap-7).

**6. Measurements owed:** none new.

**7. Risks:** the owner sends back a decision; then the milestone that built it reopens, not M6 alone.

## 11. M7 Slice 2 on signet, and the public signet build 0.9

The brief's M7 is the signet run (P-10) and the public signet build 0.9. 0.9's done-when (`docs/ROADMAP-1.0.md` 1.1) also needs Slice 3, Slice 2b, Slice 5 and the public binary's tracks, which the brief's list does not name; they are added as M7b, M7c and M7d (D-msplan-1). **No signet run happens on the build server** (a project rule); where they run is the coordinator's (D-msplan-9).

### M7a Slice 2 on signet (P-10)

**1. A person can:** on signet, through the screens, pay and be paid, be killed mid-payment and recover, leave a factory to its end date, and leave with the host gone, paid exactly what was owed.

**2. DONE-WHEN**
- [ ] Slice 1.5's signet set re-run on design 2 first (S1, S2, S3, S12 as their design-2 counterparts, S5, a full life), every txid published.
- [ ] SN-1 to SN-5 (`docs/SLICE-2-PLAN.md` 4.4) through the interface (SL2-E2, SL2-E3), **twice**. While the signet cap holds, SN-1's and SN-3's above-cap assertions are recorded as owed and P-10 as partly done (D-planfix-12).
- [ ] B0-5 (keys for one lobby only) closed before the run.
- [ ] Screens SC-18 (the watch interval at join) and the join screen's fixed receiving room (MT-43).
- [ ] MP-8 (LH-1 on signet) measured; the live routing run (D-claim1-9).
- [ ] The second gap-hunt review (the signet run).

**3. Work items**

| Item | PR | Lane | Size [estimate] |
|---|---|---|---|
| SL2-E2 (the API) and SL2-E3 (the screens: pay, receive, the protection strip) | not started | FAST (SAFE where a screen states protection) | 8 to 15 |
| Signet drivers for SN-1 to SN-5, with retries and failover (checklist 33, 34) | not started | FAST | 2 to 5 |
| The runs themselves | — | — | at least one factory term per run, twice |

**4. Owner gates and rulings:** the signet cap condition, options (i), (ii), (iii) (`docs/SLICE-2-PLAN.md` 0).

**5. Assumed today:** at least two chain servers of different operators (checklist 33); the payments harness's ledger as "owed" for SN-5 (D-planfix-10).

**6. Measurements owed:** MP-8; EXP-3's signet half; EXP-7 (v3 packages relayed at 0.1 sat/vB); #369's signet burn and fail-back counts; #372's and #370's signet counts (stalls, stragglers, late against vanished members).

**7. Risks:** public chain servers rate-limiting (the 2026-12-09 and 12-10 stops); a spot-machine stop mid-run (runs must resume). Moved by: the signet cap answer; the factory term chosen for signet.

### M7b Safe exits, Slice 3 (added)

**1. A person can:** ask the host to close and be paid exactly, or leave by force, with the right screens.

**2. DONE-WHEN:** `docs/SLICE-3-PLAN.md` 10 (S3-T1 to S3-T13, S37, S38, the screens) plus SN-5; G19 (the test MuSig calls out of the signer allow list, S3-6); OD-33 answered or its fail-closed default (b) confirmed; S3-5 (the watch duty's end).

**3. Work items:** S3-3, S3-4 (not started, SAFE, 8 to 15 [estimate]); S3-5 (not started, SAFE, 2 to 5); S3-6 / G19 (not started, SAFE, 1 to 3); the screens (FAST, 1 to 2).

**4. Owner gates:** OD-33.

**5. Assumed today:** OD-33's default (b).

**6. Measurements owed:** none with an id.

**7. Risks:** S3-3 and S3-4 share `exit_engine.c` with M4's solo-4 part 2: serialize them.

### M7c Bigger factories and the wider network (added)

**1. A person can:** join a factory of up to the largest size proven on signet, and pay and be paid across Lightning through the host's node, then drain out and walk away.

**2. DONE-WHEN:** Slice 2b's done-when (the member maximum held at the largest size proven on signet, MT-62; the node caps raised by 2b piece 5, D-bigfac-1); Slice 5's done-when (B7) with the LND adapter; HH-16 green through the program.

**3. Work items:** 2b's rest, piece 5 included (not started, SAFE, 8 to 15 [estimate]); the LND adapter and its regtest (not started, SAFE, 12 to 25; `06-wider-lightning.md` is "about 37" builder-days (quoted) for the whole, of which the engine side is merged); README Q11's demo wallet decision.

**4. Owner gates:** none new beyond D (M1).

**5. Assumed today:** LND as the first host node.

**6. Measurements owed:** D-bigfac-3 (a node restarting in place peaks at about 110 MB, "not measured").

**7. Risks:** memory: the 10 GB slice and the 56 MiB idle bound (#352).

### M7d The public signet binary's tracks (added)

**1. A person can:** find a host without being given an address, join a public lobby safely, use their own chain source or Electrum, and run a host with the local web interface.

**2. DONE-WHEN:** 0.9's done-when item 8: discovery (B9, track D, Nostr); lobby completeness (B11, track L: seat receipts, signing modes A to C, understudies, invitation-only lobbies, limits, many strangers at once, proof of control); chain sources S2a, S2b, S3 (B12); `PLAN.md` M6's host service, full local web interface, and our public host (D-planfix-8); release engineering's verification spec (#40) in place of track R's missing criteria (D-planfix-3).

**3. Work items:** track D (FAST, `07-discovery.md` "about 17.5" builder-days, quoted); track L (SAFE, 10 to 25 [estimate]); S2a, S2b, S3 (SAFE, 10 to 20); the host service and web interface (FAST, 10 to 20); #40 to merge (FAST, open, 3 to 8); README Q12 (proof of work against a Tor flood).

**4. Owner gates:** D-planfix-8 (our public host); track R's criteria (D-planfix-3); D-planfix-7 if the owner wants Windows testers on signet.

**5. Assumed today:** these can run beside M1 to M7a, since they touch other files (roadmap 5), except the lobby's files during 2b.

**6. Measurements owed:** none with an id.

**7. Risks:** they are not on the critical path today but become it at M7e; start them early.

### M7e The public signet build 0.9

**1. A person can:** download 0.9.x and, on signet, do everything 0.9's done-when lists.

**2. DONE-WHEN:** all nine items of `docs/ROADMAP-1.0.md` 1.1, on signet, through the interface (walkthrough) and the local API (automated); every walkthrough written (slice rule 5), S1 to S13 included; the main network still refused (`program/options.c`).

**3. Work items:** the walkthroughs and the done-when check (FAST, 5 to 10 [estimate]); the binary built and signed under #40's verification spec.

**4. Owner gates:** track R's criteria; which part of S1 must be in before the first public binary (D-roadmap-13); whether the invitation-only default of M9 is a condition (D-msplan-10).

**5. Assumed today:** 0.9 holds no renewal, shared leaf, sale or JIT channel (D-planfix-3).

**6. Measurements owed:** none new.

**7. Risks:** M7d's tracks, if left late.

## 12. M8 In-flight host cover and the member's protection screens

**Readings** (D-msplan-3): "the three-mode setting" is #369's "payment without host cover" (Smart, Always, Never; D-cover10-43, -44). "The join rule" has no text of that name; it is read as the join-time checks the open pull requests add: the cover terms per seat and any disclosed host cap (D-cover10-42), the join line of #353 (A9), the S_host check (LH-1 amendment 11), R's member demand range (D-rrec-3) and #368's join warning (D-feetime-6). "Tower status" is #353's P-screens (towers, one of two enough, towers down, "rests on this phone"). "The deadline calendar" has no text anywhere; it is read as one screen and API listing every dated duty of the member and the host (`go_on_chain_by(h)`, `host_force_by(m)`, E and the end-date hold, renewal windows), driven by #368's timing rule (D-feetime-3).

**1. A person can:** receive a payment that the host covers up to F, choose what happens to a payment without cover, see the fee level and every alert that shows a host misbehaving, see their towers' state and every deadline on one calendar.

**2. DONE-WHEN**
- [ ] #369 accepted by the owner (Q11 cover in 1.0 at F = 20,000 and Q-setting); its spec pass merged (SAFE, two reviews), numbering the rung message, the leave-decision record and the terms N_s and k_c.
- [ ] Capped cover (B2) built: HH-C1 to HH-C15, HH-S (S1 to S4), HH-W (W1 to W13), HH-O1 to HH-O6, HH-N15, HH-R1 green in CI **before the claim of 0R.6 is published anywhere**.
- [ ] Settle-later built.
- [ ] The three-mode setting (Smart default, trimmed payments outside it), with HH-W cases for each mode.
- [ ] The join rule's checks, each with a refusal test that shows the reason on the join screen.
- [ ] The fee monitor (#368 D-feetime-1, five levels, fail closed), the alerts (D-feetime-7, -9; TF-1 to TF-17 where #348 is in), and #353's S1 to S8 and S13 spec edits.
- [ ] Tower status screens and API (#353 P-screens; towers_down tier, D-uxfee-24).
- [ ] The deadline calendar screen and API, with a test that every deadline the engines hold appears in it.
- [ ] Owner strings OA-1 to OA-11 (#353) answered.

**3. Work items**

| Item | PR | Lane | Size [estimate] |
|---|---|---|---|
| #369: owner reading; spec pass | #369 (draft 4) | SAFE | 4 to 8 |
| Capped cover B2: "5,000–8,000 lines and 3 PRs + a spec pass, with 3–6 weeks of delay to 1.0 [E]" (quoted from #369 0R.7) | not started (3 PRs) | SAFE | 20 to 40 |
| Settle-later: "1,700–3,000 lines, 1–2 PRs, and 0–1 week of delay [E]" (quoted) | not started | SAFE | 6 to 12 |
| The three-mode setting | not started | SAFE | 2 to 5 |
| The join rule's checks | not started | SAFE | 2 to 5 |
| The fee monitor and alerts (#368; the mempool histogram port, D-feetime-2) | #368 (study) | SAFE | 6 to 12 |
| Tower status | #353 (design) | FAST | 2 to 5 |
| The deadline calendar | not started (no design) | FAST (SAFE where it drives an action) | 3 to 6 |

**4. Owner gates and rulings:** Q11 (cover in 1.0 at F = 20,000: taken tentatively, D-chat-15, -16; to confirm); Q-setting (D-cover10-43); Q-hold (shared with M2); D-presign-18 (#371's AF-1 says B2 is not in 1.0, against COVER-1.0 0R); OA-1 to OA-11.

**5. Assumed today:** F = 20,000, S = 1, N_s = 0, k_c = 100 per 4,320 blocks (D-cover10-42, owner D-chat-17); "allowance first" (D-cover10-30); covered payments untrimmed (D-cover10-33); option (iv) without the delay.

**6. Measurements owed:** MP-21; the silent-phone rate, 1e-5 to 1e-3, "nobody has measured" (D-cover10-15); signet burn counts (D-cover10-31, -32, -42); fail-back counts (D-cover10-34); per-block fee data (D-cover10-29, -36, -39); #368's full block fetch (D-feetime-8) before any threshold is set; a baseline for the alerts (D-feetime-7).

**7. Risks:** #369 itself says B2 could exceed 6 weeks, in which case its fallback is 1.0 without cover and cover as a later addition, which would need an AFTER-1.0 row and the owner's word, because 1.0 is the whole. Moved by: Q11; review rounds (#369 needed six).

**Where M8 sits** (D-msplan-5): after M2 (it builds inside CE-3 and on the rung message) and after M7a (the payments signet run), beside M7b to M7d; it is not a condition of 0.9's done-when, which stays as written.

### M8b Fee-paying towers (added)

**1. A person can:** have a tower that is not the host publish and pay the fee of their payout and claims, so an away member is paid within a day even in a spike.

**2. DONE-WHEN:** #348's FT-0 to FT-9 merged; TF-T1, TF-T2, TF-T6b, TF-T13 green; payout blobs (#348 2.6); tower retention until the output is spent (D-rrec-9).

**3. Work items:** #348's owner reading and spec pass (SAFE, 3 to 6 [estimate]); FT-0 to FT-9 (SAFE, 12 to 24).

**4. Owner gates:** owner direction 4 of 2026-12-20 ("day one, after the payments signet run", as #363 quotes it) against `docs/ROADMAP-1.0.md` 1's "watchtower services (mode D) after 1.0" and #371's AF-32 (D-towerfee-21, D-after10-3); #348's D-towerfee-3, -7, -10, -19, -26; the withheld-release fund (A) if wanted, only after D-wayout-3's regtest.

**5. Assumed today:** fee-paying towers are in 1.0 (D-msplan-6).

**6. Measurements owed:** measured tower coverage of away members (#363).

**7. Risks:** #363's R ceiling option D depends on it; without M8b, R's ceiling falls back to option B.

## 13. M9 Griefing fixes (after the owner chooses; #370)

**1. A person can:** use a factory that a stranger who has paid nothing cannot cheaply force into on-chain closes or jam.

**2. DONE-WHEN**
- [ ] The owner's choices on #370 recorded.
- [ ] The chosen mitigations built, each with its HH-G case (HH-G1 to HH-G9) registered in `THREAT-MODEL-2.md` 5.2 and green; at least M1 (invitation-only design-2 lobbies until a seat price exists), M12 (trimmed payments exempt from PM-13's forced close, D-grief-12), M3 (a cap on pending incoming payments to unseasoned seats, D-grief-3) and M10 (a per-seat update rate, D-grief-8) if taken.
- [ ] The seat price or up-front joining payment's SAFE lobby pass, if the owner reverses decision 7 (seats free).
- [ ] `grief_model`'s numbers re-run on signet counts.

**3. Work items**

| Item | PR | Lane | Size [estimate] |
|---|---|---|---|
| #370: owner reading | #370 (draft) | FAST | 0 to 1 |
| M1 invitation-only lobbies by default | not started | SAFE | 2 to 4 |
| M12 PM-13 trimmed exemption (in the `payment.md` SAFE pass) | not started | SAFE | 2 to 4 |
| M3 the pending cap (needs M8's fee monitor) | not started | SAFE | 2 to 4 |
| M10 per-seat update rate | not started | SAFE | 2 to 4 |
| M2 seat price / joining payment (lobby pass) | not started | SAFE | 5 to 10 |
| HH-G1 to HH-G9 | not started | SAFE | 3 to 8 |

**4. Owner gates and rulings:** D-grief-1 (free seats and invitation-only), with #372's D-lspbiz-17 (a proposed reversal of decision 7), D-lspbiz-7 (monthly fee) and D-lspbiz-6 (joining fee); D-grief-12; D-grief-3; D-grief-5 (M8 for 1.0, M9 later); D-grief-8; D-grief-4 (I-2's patience, tied to D-claim2-7).

**5. Assumed today:** seats stay free (decision 7); host write-off off by default (D-grief-2).

**6. Measurements owed:** signet stall counts, straggler rates, update rates; the model constants (D-grief-11). None has an MP id.

**7. Risks:** if seats stay free and lobbies public, the withholding attack costs the host 2,793 to 194,470 sat per stall at 1 to 100 sat/vB and the attacker nothing (#370); placing M1's invitation-only default before the public binary (M7e) is proposed (D-msplan-10).

## 14. M10 Renewal (rotation, laddering, fees, fresh payout addresses, leaving early)

**1. A person can:** have their factory renewed into the next one on a fixed cadence, their balance carried over at a stated fee, without going on chain; leave early cooperatively; and be paid out to a fresh address per factory.

**2. DONE-WHEN**
- [ ] 4a's spec accepted (LADDERING PR 1 to 4, `move.md`), written for K ≥ 1; and, if the owner takes D-roadmap-3, `spec/sale.md`, `close.md` and LADDERING for K > 1, the (b′) release and the timed layer's spec (if in) reviewed first.
- [ ] 4a: rotation at zero balance under its guard, with its regtest set.
- [ ] Gate (a)'s creation checks in place for the new round purposes ("S1 lands" for 4b, `signer-process.md` 5.10).
- [ ] 4b: carried balances; early leave (b′) and (c2); the life-cycle notices (kinds 256 to 319) and `force_warning`; F9 fresh payout addresses (two factories' payouts go to two addresses); the move fee (F11, roadmap G9); the observed-hours record (roadmap G1, D-planfix-5).
- [ ] 9a's planner live with renewal (preview until 4a).
- [ ] 4b's signet set run; HH cases for renewal (stale tier 2, R5 of #373) written and green.

**3. Work items**

| Item | PR | Lane | Size [estimate] |
|---|---|---|---|
| Specs (4a; the K > 1 specs if D-roadmap-3) | not started (LADDERING-DESIGN draft 2) | SAFE | 10 to 20 |
| BIP 327 `DeterministicSign` in `signer/` ("+6 days, shared with 04", quoted) | not started | SAFE | 5 to 8 |
| 4a and 4b, rotation and laddering ("about 71", quoted) | not started | SAFE | 70 to 100 |
| Early leave (b′), (c2) ("about 25", quoted) | not started | SAFE | 20 to 30 |
| Notices and `force_warning` ("about 16", quoted) | not started | SAFE/FAST | 12 to 18 |
| F9 design note and build | not started (not designed) | SAFE | 5 to 10 |
| 9a live (31–42 for 9a, quoted, of which the simulator and planner may be built earlier as preview) | not started | SAFE | 5 to 15 here |

**4. Owner gates and rulings:** the rotation cadence (README Q5); exit open point 11 (Q6); D-roadmap-3 (specify first); D-planfix-4 (9b's step); D-lspbiz-7 (monthly fee) and the move fee; key handover stays out until revisited at rotation (Q17 (a)): the owner says whether rotation reopens it.

**5. Assumed today:** a cadence of k ≤ D days as a host term (README's recommendation); LH-1 inert for members who renew (#360 4.4).

**6. Measurements owed:** exit rates: "2% stragglers per renewal" is "unsourced; the largest lever" (D-hostecon-3); "65% of the total rests on exit rates nobody has measured" (#372).

**7. Risks:** the largest single block of work; rotation's member checks are extended again at M12 if not written for K ≥ 1. Moved by: the cadence answer and the S1 work of M14 that 4b waits for.

## 15. M11 Receiving room: JIT channels

**1. A person can:** receive more than their factory's room through an on-chain channel the host opens on demand, credited once buried, folded into their next factory at renewal; the wallet shows it as a rare fallback.

**2. DONE-WHEN:** its slice's regtest set (open, pay into it, fold at rotation, the end-date payout when not folded); every wallet and host supports it and the wallet shows it (owner, 2026-12-17); local multipath across one member's channels if placed here (roadmap G8, D-roadmap-5); the channel engine, funding guard, exit engine and tower on a stand-alone channel.

**3. Work items:** the F13 spec (SAFE, 5 to 10 [estimate]); the build ("about 30-45 builder-days [I]", quoted from `13-receiving-room.md`; 30 to 45); local multipath (SAFE, 5 to 10).

**4. Owner gates:** the JIT price (D-liqplan-4); local multipath's place (D-roadmap-5).

**5. Assumed today:** JIT after renewal, before shared leaves (owner, 2026-12-17; D-roadmap-11); splicing a JIT channel after 1.0 (proposed, D-liqplan-9).

**6. Measurements owed:** how often a member's room runs out between renewals (signet).

**7. Risks:** it needs 4b's fold and Slice 5; if either slips, so does M11.

## 16. M12 Shared leaves and liquidity sales (and the timed layer if in)

**1. A person can:** share a leaf with other members and a real spare, see a covered amount, and buy receiving room from the host's stock as a new channel.

**2. DONE-WHEN**
- [ ] Gate (c) passed before 6a signs any K ≥ 2 tree: OD-40 (I1 + I2 in place of #215's invariant), OD-41 / F-2 (the uncovered frontier), C-1 and C-15 in `spec/sale.md`; RP-11, R-SA-6 and a member refusing credit above its coverage, amounts asserted.
- [ ] 6a: shared leaves on the solo-leaf slot, no sales; a K = 2 close paying each member to the satoshi.
- [ ] 6b: sales; its done-when.
- [ ] If the timed layer is in: gate (b) passed (REAL-PAYOUT question A, with C and D) before any timed leaf is signed; its own done-when.
- [ ] Roadmap G3 (the burn) and G6 (per-member capacities) settled in 6a's spec.

**3. Work items:** the 6a and 6b specs (SAFE, 8 to 15 [estimate]); 6a and 6b ("about 68 builder-days for 02", quoted; 60 to 85); the timed layer if in ("about 64", quoted; 60 to 80).

**4. Owner gates:** gate (c) (OD-40, OD-41); the timed layer in or out (D-roadmap-4); gate (b) if in; the sale price (README Q9).

**5. Assumed today:** one leaf slot holds either kind, fixed at creation (#309; D-roadmap-10); the timed layer "recommended in, built after 6b" by the roadmap, for the owner to decide.

**6. Measurements owed:** whether the stock runs short between renewals (signet; it decides the timed layer, README 1.1).

**7. Risks:** the exit and payment engines' one-channel-per-member assumption (MT-57, MT-71) reopens here; SIGNING-64's counts are redone for K > 1 (MT-61). Moved by: D-roadmap-4 (two to three months by plan draft 5's quoted estimate if built before 6b).

## 17. M13 Many factories, 64 members on signet, the host side of phone wake-up, the screens and the usability test

**1. A person can:** hold factories with several hosts, with a standing rule that moves their balance out of an ending factory before its end; join a 64-member factory; have a host that will wake their phone when a phone client exists; and use finished, tested screens.

**2. DONE-WHEN:** 9b's signet run (paths across hosts, roadmap G11); Slice 7's signet run at 64 members, lifting the interim maximum (MT-62); the host's wake-up registrations served (Slice 7); the UI/UX review pass (16f) done; a usability test with people outside the project, its findings filed and the blocking ones fixed.

**3. Work items:** 9b ("34-48", quoted; SAFE); 64 members (`05-member-cap.md` "about 21 (+5.5 for 127)", quoted, of which some is merged in 2b; SAFE, 10 to 20 [estimate]); phone wake-up, host side ("about 10 (27 with a phone)", quoted; FAST/SAFE, 8 to 12); the screens (FAST, 15 to 30 [estimate]); the usability test (FAST, 5 to 10 [estimate]).

**4. Owner gates:** Q16 (a), desktop first, to confirm; D-planfix-4.

**5. Assumed today:** the 127-member stage and the phone client after 1.0.

**6. Measurements owed:** memory and signing time at 64 members on signet (EXP-11's held-set size).

**7. Risks:** 64-member signing on the build server's memory slice; the usability test may send screens back.

## 18. M14 Release

**1. A person can:** download a reproducible, signed, audited 1.0 and use it on the main network with a host that has had legal advice.

**2. DONE-WHEN**
- [ ] **Gate (a):** S1-0 to S1-13 merged; MT-67 removed (the release build links only the client, asserted by `program_release_build`); MT-66 removed for host servers (the signer service); SP-1 to SP-23 run both ways; the mutants of `signer-process.md` 10.4 killed; audit phase A covering `signer/`.
- [ ] `docs/full-scope/11-release.md` 5.3, RG1 to RG20: the outside audit (two phases), reproducible builds (pinned image, then Guix), signed builds (the OpenPGP quorum of #40), the update policy, the bug bounty, legal advice before anyone hosts on the main network, the watch-interval disclosure and a default tower, tower operations.
- [ ] The G17 soak; native Windows if placed here (D-planfix-7); MT-80 on other platforms.
- [ ] Chain source S2c; the TLV number reserved for `channel_factory_identifier` (roadmap G13) under the compatibility rules.
- [ ] The final gap-hunt reviews (mainnet; the end of 1.0).
- [ ] The owner's switch to the main network.

**3. Work items:** S1's rest (SAFE, 20 to 40 [estimate]); the release requirements ("about 92 to 102", quoted; SAFE/FAST, 90 to 110); native Windows (FAST, 10 to 20); auditor's own time and fixes are not in any figure.

**4. Owner gates:** D-roadmap-13; D-planfix-7; legal advice; the main-network switch; splicing inside a factory out (D-roadmap-6) and PTLCs after 1.0 (roadmap G12) confirmed.

**5. Assumed today:** an outside auditor is available when M13 ends.

**6. Measurements owed:** EXP-13 (the build server's bitcoind provenance) before the regtest gate; the release benchmark of #40.

**7. Risks:** audit findings in code audited once already (rotation's K > 1 extensions); the auditor's calendar, which this plan cannot estimate.

## 19. What the ranges depend on

No calendar date is given because each of these moves every range:

- **Server capacity.** One spot machine (8 CPUs, 32 GB), every build at most -j6 through the heavy runner, a 10 GB memory slice, and Amazon may stop it at any time. Heavy runs (full mutation, long fuzzing, full valgrind, regtest suites) are on GitHub's runners, whose queue is the other limit (`docs/notes/ci.md`).
- **The weekly usage limit** of the builder and reviewer jobs: SAFE work needs two reviews and mutants of the changed lines, so each SAFE builder-day costs about two more of review and fix rounds.
- **Owner answers.** 52 rulings are open (section 21); a milestone cannot close behind one.
- **Review rounds.** Recent SAFE pull requests took 2 to 6 fix rounds (#354, #360, #361, #369).
- **Exit rates, unmeasured.** Host costs, R, cover sizing and griefing exposure all rest on them (#372: "65% of the total rests on exit rates nobody has measured"; D-hostecon-3).
- **Signet time.** SN-4 and the 0.9 runs need factories to reach their end dates; LH-1's S_host needs MP-8; several defaults wait on signet counts.
- **Parallelism.** Two builders on disjoint files can roughly halve the elapsed time of the parallel blocks (section 20); the serialized chain M1 → M7a cannot be split that way.

## 20. The critical path

**Blocks (must close first) and runs in parallel:**

| Milestone | Needs closed first | Can run in parallel with |
|---|---|---|
| M1 | — | M3's study and spec, M3a, M4, M7d |
| M2 | M1 (#354's CE-1 and CE-4) | M2a, M3, M3a, M4, M7d |
| M2a | M1 for B0-17; M2's G3 for blob acknowledgement | M2, M3, M3a, M4 |
| M3 | owner's ruling 1; M1 (CE-1) | M2, M2a, M3a, M4 |
| M3a | — | everything up to M5 |
| M4 | owner's R; M3 for the late-host timing | M2, M2a, M3, M3a |
| M5 | M1, M2, M2a, M3, M3a, M4 | M7d |
| M6 | M5 | M7d |
| M7a | M6; the signet cap answer | M7d; M7c's build |
| M7b | M7a (SN-5) for its done-when; build can start after M4 | M7c, M7d, M8, M8b, M9 |
| M7c | M5 | M7b, M7d, M8 |
| M7d | — | everything up to M7e |
| M7e | M7a, M7b, M7c, M7d | M8, M8b, M9 |
| M8 | M2; M7a | M7b to M7e, M9 |
| M8b | M7a | M7b to M7e, M8 |
| M9 | owner's choices; M8's fee monitor for M3 | M7b to M7e, M8 |
| M10 | M7e; gate (a)'s creation checks; the cadence answer | M14's release track |
| M11 | M10 (4b), M7c | M12's specs |
| M12 | M10; gate (c); gate (b) if the timed layer is in | M13's 9b, M14 |
| M13 | M10, M12 (6a for 64 members), M7c | M14 |
| M14 | all of the above for its gate; its release track runs from today | — |

**In one line:** M1 → M2 → {M2a, M3, M3a, M4} → M5 → M6 → M7a → {M7b, M7c, M7d, M8, M8b, M9} → M7e (0.9) → M10 → M11 → M12 → M13 → M14.

**The longest chain today** runs through the owner's answers on D, R and LH-1's ruling 1, then M2's CE-3. The cheapest way to shorten it is to get those three answers first.

## 21. Every owner ruling still open

One row per question as it is put to the owner; coordinator-only items are not counted (D-msplan-14). "Blocks" is the first milestone that cannot close without it.

| # | Ruling | Where it is asked | Blocks |
|---|---|---|---|
| 1 | D's default, 144 or 288 | D-claim1-1; D-lh1spec-13 | M1 |
| 2 | `C_EXT_MAX` raised or kept at 288 | D-claim1-10; D-claim2-2 | M1 |
| 3 | The host's patience on real factories under I-2 | D-claim2-7; D-grief-4 | M1 |
| 4 | The payment-rescue limit (P-4): closed by claim safety and no refusals, or still open | D-roadmap-12; D-msplan-8 | M2 |
| 5 | A8 against A9 | D-norefuse-14; D-hostile2-3 | M2 |
| 6 | The one-of-two-towers cap | #359 Q1; D-norefuse-24 | M2 |
| 7 | Automatic spends | #359 Q5; D-norefuse-26 | M2 |
| 8 | Towers down | D-norefuse-4 | M2 |
| 9 | The protected floor (67,000; 50,000; 78,000) and HH-12's rows 9 and 10 | #359; D-hostile2-3 | M2 |
| 10 | The floor for 31 to 90 days, 78,000 or 134,000 | D-claimfloor-13 | M2 |
| 11 | Q-hold: the hold with a way out, the delay after MP-21 | D-cover10-38, -40, -48, -49 | M2 |
| 12 | Decision-3 exceptions for the claim-schedule families | D-presign-12 | M2 |
| 13 | Keys for one lobby only | D-lobbykeys-1 | M2a |
| 14 | The restore gap scan's place | D-planfix-6 | M2a |
| 15 to 24 | LH-1 rulings 1 to 10 (late host loses its balance; payer above the bound; last late step; height-stepped steps; a second live signer; the fee-budget floor; #368's level 3; CN-D4 (b); the C12 exception; late blobs on the default tower) | #360 section 9; D-lh1spec-1 to -11; D-towerfee-15 | M3 |
| 25 | What "a separate signer process, before 1.0.0" meant | D-roadmap-13 | M7e (part); M14 |
| 26 | R: term 32's final answer, the default and the ceiling | #363 D-rrec-1, -2 | M4 |
| 27 | (b) against (b′) | #363 | M4 |
| 28 | #350's questions 1 to 5 (presets, the 10,000 cap, D-solo4-3, D-solo4-8, one raise or many) | #350; D-solospec-13 | M4 |
| 29 | No automatic outbidding of a hold | D-feestudy-6 | M4 |
| 30 | The regtest suite as a required check, and the code-owners setting | D-planfix-9; D-hostile2-14 | M5 |
| 31 | Gate (d) | ROADMAP 6.4; D-roadmap-7 | M6 |
| 32 | The signet cap condition, (i), (ii) or (iii) | `docs/SLICE-2-PLAN.md` 0 | M7a |
| 33 | OD-33, the held set after an old host backup | `docs/SLICE-3-PLAN.md` 8 | M7b |
| 34 | Track R's binary criteria | D-planfix-3 | M7e |
| 35 | Our public host on signet | D-planfix-8 | M7d |
| 36 | Q11: cover in 1.0 at F = 20,000 (taken tentatively) | #369; D-cover10-35 | M8 |
| 37 | Q-setting: the three-mode setting | D-cover10-43 | M8 |
| 38 | B2 in or out of 1.0 (AF-1 against COVER-1.0) | D-presign-18 | M8 |
| 39 | Owner strings OA-1 to OA-11 | #353 | M8 |
| 40 | Fee-paying towers in 1.0 (direction 4) against "mode D after 1.0" | D-towerfee-21; D-after10-3 | M8b |
| 41 | Free seats and invitation-only lobbies; the reversal of decision 7 | D-grief-1; D-lspbiz-17 | M9 |
| 42 | Trimmed payments exempt from PM-13 | D-grief-12 | M9 |
| 43 | Monthly fee and joining fee | D-lspbiz-7, -6; D-grief-5 | M9 |
| 44 | The rotation cadence, and exit open point 11 | README Q5, Q6 | M10 |
| 45 | Specify the whole once, before 4a's spec | D-roadmap-3 | M10 |
| 46 | Where 9b sits | D-planfix-4 | M13 |
| 47 | The JIT price | D-liqplan-4 | M11 |
| 48 | Local multipath's place | D-roadmap-5 | M11 |
| 49 | Gate (c): OD-40 and OD-41 | ROADMAP 6.3 | M12 |
| 50 | The timed layer in or out, and gate (b) (REAL-PAYOUT A, C, D) | D-roadmap-4; ROADMAP 6.2 | M12 |
| 51 | The sale price | README Q9 | M12 |
| 52 | Native Windows' place | D-planfix-7 | M14 |

**Count: 52 open rulings** (rows 15 to 24 count as ten). **35 block a milestone on the way to 0.9** (rows 1 to 35: M1 to M7e); rows 36 to 52 (17) block M8 and later. Confirmations the owner may also want to give, not counted: Q16 (a) desktop first (M13); splicing out and PTLCs after 1.0 (M14); key handover at rotation (M10).

## 22. Rules for not skipping ahead

1. **A milestone closes only when its DONE-WHEN is met and reviewed.** Every box ticked on merged code, the reviews its lane needs recorded (FAST: one; SAFE: two, mutants of the changed lines, valgrind, both sanitizers), and the owner rulings it lists answered. "Partly" is not closed (D-planfix-13).
2. **Later-phase work may be designed, but not merged, behind an open gate.** Studies and specs for M10 to M13 may be written and reviewed now (roadmap 4.3); code that depends on an open gate ((a), (b), (c), (d), the balance gate, the release gates, the signet cap) stays on its branch until the gate passes. Code that removes a lock merges only in the milestone that owns the lock (switches S-A, S-B, S-C; `UNPROTECTED_MAX`; `cc->design2 = 0`).
3. **Every deferral gets an AFTER-1.0 row.** Anything moved past 1.0 gets a row in the AFTER-1.0 register (#371's `docs/AFTER-1.0.md` once merged; until then section 23 here) in the same pull request, with the owner's word where the owner placed it. 1.0 is the whole of SuperScalar, so a deferral of a 1.0 feature needs the owner.
4. **A failing hostile case is never loosened to pass.** An expected-red case turns green only in the pull request that lands its last feature (checklist 38).
5. **Nothing is called done because it is on a branch.** Status is read from `main`.
6. **This plan is refreshed at every milestone close**, against `main` and the open pull requests, and its sizes replaced by what the closed milestone actually took.

## 23. Deferrals, and their AFTER-1.0 rows

Rows owed to the AFTER-1.0 register (#371) for what this plan names as after 1.0. Where #371 already has a row, it is cited.

| Item | Placed by | AF row |
|---|---|---|
| The 127-member stage, the phone client, the discovery overlay, built-in Tor, covenant backends | owner (ROADMAP 1) | in #371 |
| Watchtower services (mode D) beyond fee-paying towers | ROADMAP 1; conflicts with D-towerfee-21 | AF-32 (#371) |
| N, cover beyond B2 | #369 D-cover10-8 | owed |
| The hooked twin | D-wayout-3 | owed |
| M9, an exit fee inside the host's commitment | D-grief-5 | owed |
| M7, endorsement and upfront fees | D-grief-6 | owed |
| Tower copies for the restore way out | D-cover10-47 | owed |
| Splicing a JIT channel (proposed) | D-liqplan-9 | owed |
| Splicing inside a factory (proposed out) | D-roadmap-6 | owed |
| PTLCs (proposed) | roadmap G12 | owed |
| The assisted account closure | OD-11 | owed |
| Key handover (until revisited at rotation) | Q17 (a) | owed |
| The timed layer, if the owner keeps it out | D-roadmap-4 | AF-62 (#371) |
| Local multipath, if placed after 1.0 | D-roadmap-5 | AF-63 (#371) |
| D = 288, revisited after I-2 | D-after10-11 | AF-7 (#371) |

## 24. Decisions (D-msplan-n)

- **D-msplan-1 [OPTIONS] Added milestones keep the brief's numbers.** — position: the brief lists M1 to M14 and asks for any roadmap milestone it misses; P-5's rest, P-6, Slice 3, Slices 2b and 5, the public binary's tracks and fee-paying towers have none — options: renumber everything; insert lettered milestones (M2a, M3a, M7a to M7e, M8b) — choice: lettered, so the owner's and coordinator's names M1 to M14 stay valid — revisit if the coordinator wants a flat list.
- **D-msplan-2 [UNCLEAR] "Finish end-date design 2 and exit engine part 2."** — position: neither phrase is written in the repository or the pull requests — options: (a) B9b's rest, B9c, B9d, G43 and roadmap G4 for the first, and solo-4 part 2 (#350's owed list) for the second; (b) Slice 3's exit work for the second — choice: (a), since #350 calls its owed wiring "part 2" and "needs R" fits `gz_xso_r_term` not wired into T1 (D-solo4-6), while Slice 3 does not depend on R — revisit when the coordinator confirms.
- **D-msplan-3 [UNCLEAR] "The join rule", "tower status" and "the deadline calendar".** — position: none is defined in any document or pull request (checked in #353, #359, #363, #367 to #373) — options: read each from the nearest text; leave them unplaced — choice: readings in section 12 (join-time checks; #353's P-screens; a new screen listing every dated duty), each marked not designed — revisit when the owner or the coordinator names what was meant.
- **D-msplan-4 [OPTIONS] Size unit.** — options: builder-days; lines; weeks — choice: builder-days ranges marked [estimate], because `docs/full-scope/` uses them; #369's line and week figures quoted as written — revisit when closed milestones give real figures (rule 6).
- **D-msplan-5 [OPTIONS] M8's place against 0.9.** — options: (a) a condition of 0.9; (b) after M7a, beside M7b to M7d, not a condition of 0.9 — choice: (b): 0.9's done-when (ROADMAP 1.1) has no cover, and changing it is the owner's — revisit if the owner wants cover on the public signet build.
- **D-msplan-6 [OPTIONS] Fee-paying towers in 1.0.** — position: owner direction 4 (2026-12-20, "day one, after the payments signet run", as #363 quotes it) against ROADMAP 1 and #371's AF-32 — options: in 1.0 (M8b); after 1.0 — choice: in 1.0, following the owner's newest direction; listed as ruling 40 for confirmation — revisit at the owner's answer.
- **D-msplan-7 [OPTIONS] LH-1 before the full regtest run.** — options: before M5 (P-8); before M6 (P-9, as D-towerfee-15 asks); after 0.9 — choice: before M5, because LH-1 changes the commitment's bytes and saved channels are not migrated (D-lh1spec-14), so the balance run must use the format signet will carry — revisit if the owner takes ruling 1 option 3 (M3 then closes as withdrawn).
- **D-msplan-8 [UNCLEAR] P-4 and B0-17.** — position: the payment-rescue decision is still open in ROADMAP 4.2, while the claim-safety pieces and #359 answer its substance — options: treat P-4 as closed by M1 and M2; keep it open — choice: closed by M1 and M2 once the owner confirms (ruling 4) — revisit at that answer.
- **D-msplan-9 [OPTIONS] Where signet runs happen.** — position: the project's rules forbid signet runs on the build server — options: another machine chosen by the coordinator; GitHub runners — choice: left to the coordinator; M7a's sizes exclude the runs' elapsed time — revisit when the coordinator names the place.
- **D-msplan-10 [OPTIONS] Invitation-only lobbies before the public signet binary.** — position: #370's M1 is cheap and matters once strangers can join — options: a condition of M7e; with the rest of M9 — choice: proposed as a condition of M7e, for the owner (ruling 41) — revisit at the owner's answer on #370.
- **D-msplan-11 [OPTIONS] Specify first (D-roadmap-3) inside M10.** — options: the K > 1 specs before 4a's spec is accepted; each spec with its slice — choice: shown as a DONE-WHEN line conditional on the owner's answer (ruling 45); the plan's ranges include both specs in M10 — revisit at that answer.
- **D-msplan-12 [UNCLEAR] 0.9's binary criteria.** — position: track R is not in the repository (D-planfix-3) — options: wait; use #40 — choice: #40 stands in, as the roadmap says — revisit when track R is written.
- **D-msplan-13 [OPTIONS] The gap-hunt reviews.** — position: checklist 40 names balances, the signet run, mainnet and the end of 1.0 — choice: M5, M7a and M14 (two at M14) — revisit if the owner wants one per lettered milestone.
- **D-msplan-14 [OPTIONS] How rulings are counted.** — options: per decision id; per question put to the owner — choice: per question, with LH-1's ten rulings counted as ten and coordinator-only items left out — revisit if the coordinator keeps the register differently.
- **D-msplan-15 [UNCLEAR] Sizes for work with no estimate anywhere** (LH-1, the release gates, the balance gate's rest, design 2's finish) — options: leave blank; give this plan's ranges — choice: this plan's ranges, marked [estimate], widened by the fix rounds recent SAFE pull requests needed — revisit at each milestone close (rule 6).
