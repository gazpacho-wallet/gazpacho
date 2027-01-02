# Milestone plan: from today's `main` to 1.0

**Built on tentative owner decisions (2026-12-07 onward); to be compared with the owner's final answers.**

Docs only, 2026-12-22 (job msplan; fix round 1 answers the two reviews rev375a and rev375b). **SAFE lane, docs only: it changes no spec rule, amount, bound or check.** It orders work, states when each milestone is done, says how far the work can go on assumptions and where it stops, and names the owner rulings each milestone needs. Where this file and a specification differ, the specification wins and this file is corrected.

**Why this file exists.** The owner, 2026-12-22: "don't skip ahead, but make sure we have a solid plan to get from here to clearing all milestones", and: how far can we get on assumptions, and when are we blocked (answered in section 19). **1.0 is the whole of SuperScalar** (`docs/ROADMAP-1.0.md` 1); today's build is a milestone on the way, named by the owner **0.9 "Timeout tree"**. There is no release between 0.9 and 1.0 that carries a version name of its own; builds between them are signet test builds.

**What it is built on.** `docs/ROADMAP-1.0.md` (the phases Payments, Safe exits, Renewal, Receiving room, Shared leaves and sales, Release; gates (a) to (d); the ten-step plan to Slice 2 on signet, P-1 to P-10; the owner's build order of 2026-12-17; 0.9's done-when in the roadmap's section on 0.9). **Refreshed against** `main` at `89e2fb8c` (2026-12-22, after #366 and #334 merged) and every open pull request of that day, each read on GitHub; sections 0, 2 and 3 again at `8961ccf3` (2026-12-23, after #354 and #361 merged), by M1's docs pull request under section 23 rule 7, and section 2 again at `f4f7377e` (2026-12-23, after #373 and #379 merged). **Slice-audit pass, 2026-12-23** (job slicehomes, against `main` at `87e131e0`): section 27 gives every item of the old slices a home (a DONE-WHEN line and a work item, an AF row, or an owner ruling), and the sizes, totals and rulings below changed with it. **The owner's chat decisions of 2026-12-21/22** are not in the repository; this file records them where they are used (section 22 lists each, marked DECIDED or ASSUMED). Where a roadmap row and today's `main` disagree, this file follows `main` and says so.

**Sizes.** One unit, defined once in section 0.1; every size says where it comes from. **This file gives no calendar date.** Section 20 gives calendar ranges in weeks from today and what they depend on.

## Contents

0. In one screen (0.1 the size unit)
1. How to read a milestone
2. Where `main` stands today (2026-12-23)
3. M1 Claim safety merged
4. M2 The release gates
5. M2a The rest of the balance gate (added)
6. M3 LH-1, the late-host rule
7. M3a The separate signer's creation slice, S1-A (added)
8. M4 Finish end-date design 2, and the exit engine's part 2
9. M5 Balances unlocked in test builds, and the full regtest run
10. M6 The owner's final OK for design 2
11. M7 Slice 2 on signet, "S1 lands", and the public signet build 0.9 (M7a to M7f)
12. M8 In-flight host cover and the member's protection screens (M8, M8b)
13. M9 Griefing fixes
14. M10 Renewal
15. M11 Receiving room: JIT channels
16. M12 Shared leaves and liquidity sales
17. M13 Many factories, 64 members, phone wake-up (host side), the screens and the usability test
18. M14 Release
19. How far we get on assumptions, and when we are blocked
20. What the ranges depend on, and the calendar ranges
21. The critical path
22. Every owner ruling: DECIDED, ASSUMED, OPEN
23. Rules for not skipping ahead
24. The measurement plan
25. Deferrals: `docs/AFTER-1.0.md`
26. Decisions (D-msplan-n; 26.1 D-m1close-n; 26.2 D-slicehomes-n)
27. The slice audit's homes (2026-12-23)

## 0. In one screen

Sizes are builder-days as defined in 0.1 (build only; reviews and fix rounds are a separate factor). "On assumptions" is section 19's answer: **A** proceeds on assumptions, **T** needs tentative merges (listed per milestone, awaiting a ruling), **H** a hard stop at the point named.

| # | Milestone | A person can, when it is done | Size, builder-days | Needs first | On assumptions |
|---|---|---|---|---|---|
| M1 | Claim safety merged (**merged, not closed**: section 3) | the code is in place so that the host cannot keep a payment by withholding the claim (balances stay at zero until M5) | took about 1 (planned 1.5 to 4); 1 to 2 owed (the routing harness) | — | T |
| M2 | The release gates | be sure every payment released to them is laddered, tower-acknowledged and one at a time, with a way out of a stalled hold | 21.5 to 46.5 | M1 | T |
| M2a | The rest of the balance gate (added) | hold a balance in a test build knowing every listed protection is in code | 61.5 to 121 | M1 for B0-17; M2's G3 for blob acknowledgements | T |
| M3 | LH-1, the late-host rule | be paid even when the host publishes its state too late | 25 to 51 | M1 (CE-1); M2 (same files); **LH-1's rulings for the code** | spec A; **code stops until the rulings** |
| M3a | The separate signer's creation slice S1-A (added) | know a hacked wallet program cannot get a bad factory signed | 27.5 to 38 (quoted) | — | A |
| M4 | End-date design 2, the exit engine's part 2, payout posting, the join rule's R check | have a solo-tree factory pay them at its end date through the real program, a tower posting the payout if they are away | 43.5 to 87.5 | M3 for the late-host timing (one part); M2 (claim-gates) for the claim delay term | T |
| M5 | Balances unlocked in test builds, full regtest run | hold and move balances in a regtest factory, with every hostile case due before balances green | 28.5 to 56.5, plus run time | M1 to M4 | T |
| M6 | The owner's final OK (gate (d)) | join a design-2 factory from a release build | 1 to 3 | M5 | **H** (the owner's final OK) |
| M7a | Slice 2 on signet (P-10) | pay, be paid, be killed mid-payment and leave without the host, on signet; form a factory through the interface | 16 to 34, plus at least one factory term per run | M5 for the runs (test builds); M6 to close | runs A; close after M6 |
| M7b | Safe exits, Slice 3 (added) | ask the host to close, or leave by force, and be paid exactly | 13 to 25 | M4 to build; M7a (SN-5) to close | T |
| M7c | Bigger factories and the wider network (added) | join a factory of up to the proven size, pay across Lightning, swap out | 42.5 to 61.5 | M5 | T |
| M7d | The public signet binary's tracks (added) | find a host, join a public lobby, use their own chain source, run a host, plan ahead with 9a's preview, see and speed up a stuck funding | 92.5 to 152 | — (beside everything from today) | build A; **H** for our public host |
| M7e | The public signet build 0.9 | download 0.9.x and do everything in 0.9's done-when on signet | 5 to 10, plus signet time | M6, M7a to M7d | **H** (public) |
| M7f | "S1 lands": the rest of the separate signer, S1-B (added) | have every key, confirmation and passphrase only in a signer the program cannot read | 42.5 to 60.5 (quoted) | M3a | A |
| M8 | In-flight host cover, the setting, the join rule's cover term, the fee monitor and actionable alerts, the tower status line, the deadline calendar | receive a payment the host covers up to F, choose what happens without cover, see every deadline and alert | 29.5 to 63.5 | M2; M7a | T; **H** to publish the cover claim |
| M8b | Fee-paying towers (added) | have a tower that is not the host publish and pay for their payout | 15 to 30 | M7a | T |
| M9 | Griefing fixes | use a factory that a free-riding stranger cannot cheaply attack | 16 to 35 | the owner's choices on #370 | **H** (building griefing fixes) |
| M10 | Renewal | have their factory renewed into the next one with their balance, at a stated fee, and leave early | 140 to 192 | M7e; **M7f** | T |
| M11 | Receiving room: JIT channels | receive more than their factory's room through an on-chain channel the host opens | 40 to 65 | M10 (4b); M7c (Slice 5) | T |
| M12 | Shared leaves and liquidity sales | share a leaf and buy receiving room from the host's stock | 76 to 101 (140 to 181 with the timed layer) | M10; **M7f**; gate (c); gate (b) if the timed layer is in | T |
| M13 | Many factories, 64 members, phone wake-up (host side), the screens, the usability test | hold factories with several hosts, rolling forward; join a 64-member factory; use finished screens | 74 to 121 | M10, M12, M7c | T |
| M14 | Release | download a reproducible, signed, audited 1.0 for the main network | 103 to 124, plus the auditor's time | everything above | **H** (real money) |

**M1 (2026-12-23):** #354 and #361 are merged, but M1 is **not closed**. The regtests and the decoder's lock-program mutants have since run green in CI on the merged head; one DONE-WHEN line is owed, no provisional merge left. Ruling 4 is OPEN (section 3).

**Total:** about **915 to 1,479 builder-days** from today to 1.0 without the timed layer (the owner took it out tentatively, OD-4 of 2026-12-14; ruling 87), about **979 to 1,559** with it. **M1 to M5: 208.5 to 402.5.** **The slice audit's homes (2026-12-23, section 27) changed them, and so did the upstream comparison's item in M4 (#387).** M2a +16.5 / +31 (45 to 90 → 61.5 to 121); M4 +3 / +6 (→ 37.5 to 75.5, before the upstream comparison's item); M5 +3.5 / +6.5 (→ 28.5 to 56.5, with G14's 0.5); M7a +3 / +6 (→ 16 to 34); M7b +1 / +1 (→ 13 to 25: −1 / −2 since H-4's wiring moved to M4, +2 / +3 for S3-7, named in fix round 1); M7c +19.5 / +15.5 (→ 42.5 to 61.5, Signing-64 recounted, D-slicehomes-10); M7d +5 / +10 (→ 92.5 to 152, with the dedication's 0.5 to 1); M14 +1 / +2 (→ 103 to 124). That is +52.5 at the low end and +78 at the high end (+49.5 and +73.5 before fix round 1 added G14, S3-7 and the dedication, rev386). So 856.5 + 52.5 = 909 and 1,389 + 78 = 1,467; 920.5 + 52.5 = 973 and 1,469 + 78 = 1,547; M1 to M5 179.5 + 16.5 + 3 + 3.5 = 202.5 and 347 + 31 + 6 + 6.5 = 390.5. **The upstream comparison's item** (D-upcmp-3 and D-upcmp-8 of `docs/design-2026-12/UPSTREAM-COMPARE.md`; 2 to 4 before its fix round 1) adds 6 to 12 to M4 (→ 43.5 to 87.5): 909 + 6 = 915 and 1,467 + 12 = 1,479; 973 + 6 = 979 and 1,547 + 12 = 1,559; M1 to M5 202.5 + 6 = 208.5 and 390.5 + 12 = 402.5. Before the slice audit the totals were 856.5 to 1,389, 920.5 to 1,469 and 179.5 to 347 (862.5 to 1,401, 926.5 to 1,481 and 185.5 to 359 with the upstream comparison's item alone). Summed by rows, the table now gives 914.5 to 1,480, the same offset of 0.5 and 1 that D-m1close-11 records, carried forward. (Those earlier figures came about as follows: M1 counts only its 1 to 2 still owed, 0.5 and 2 below its planned 1.5 to 4; M4 carries #379's claim delay term, 2 to 4 more. The totals were 855 to 1,387, 919 to 1,467 and 178 to 345 on 2026-12-22, and 857 to 1,391, 921 to 1,471 and 180 to 349 after #379.) Review and fix rounds add about one to two job-days per SAFE builder-day (0.1), so the whole is roughly **1,800 to 4,400 job-days** of builders and reviewers together (915 × 2 and 1,479 × 3, rounded; 1,700 to 4,200 before the slice audit). `docs/full-scope/README.md` 1 quotes "about **365 builder-days** without the timed layer, about **425** with it" (quoted) for its files 01 to 11 only, excluding many factories (12), JIT (13), and the claim-safety, cover, LH-1, design-2 and signer work of 2026-12 that M1 to M8 and M7f carry; that work is the difference.

**Critical path in one line** (section 21): **M1 → M2 → M3 → M4's late-host part → M5 → M7a's runs, with M6 → M7e (0.9) → M10 → M11 → M12 → M13 → M14**, with **M3a → M7f ("S1 lands") before M10 and M12**, and beside the path: M2a, M3a, M4's rest, M7b, M7c, M7d and M14's release track from today; M8, M8b and M9 after M7a. M2 and M3 rewrite the same files (the channel engine, the signer's purposes, the tower blob), so they are serial, not parallel.

**Calendar** (section 20; ranges, not dates): **M5 closes about 6 to 24 weeks from today**; **the first signet run with balances (M7a, test builds) starts about 7 to 27 weeks from today** (6 to 23 and 7 to 26 before the slice audit added 3 to 6 days to M5 on the spine); owner waiting time is excluded from both. The reviewers' independent M1 to M5 estimates: rev375a 110 to 230 builder-days (fix rounds included), about 8 to 16 weeks; rev375b 205 to 415 (build only), about 6 to 20 weeks.

**Rulings** (section 22): **123 rows: 11 DECIDED, 19 ASSUMED, 93 OPEN** (rows 102 to 122 added by the slice audit, 2026-12-23; row 123 by its fix round 1). **The first stop on the path** is M3's code: LH-1's ten rulings are assumed for the spec only. **The first hard stop** is M6, the owner's final OK (gate (d)). Rulings to ask first: section 22.1.

### 0.1 The size unit (defined once)

- **One builder-day** is one working day of one builder job, with that job's own gates (Release and Debug builds, ctest, the sanitizers, valgrind and mutants of the changed lines where its lane asks) **inside** it. **Reviewer jobs and the fix rounds that answer reviews are not inside it.** This is the unit of `docs/full-scope/` and of `docs/notes/signer-process.md` 11.2 ("build-server working days of one builder, gates included, reviews not").
- **Reviews and fix rounds, separately:** each SAFE builder-day brings about **one to two more job-days** of reviews and fix rounds (two reviews, then 2 to 6 fix rounds: #354 at round 4, #360 at round 5, #361 at round 2, #369 at round 6); each FAST builder-day about a third to a half of one. Section 20 uses this factor; no size in a table carries it.
- **Every size carries its source:**
  - **(Q) quoted** from `docs/full-scope/` or `docs/notes/signer-process.md` 11.2. A quoted range is carried as it stands; a quoted "about N" is carried as N to 1.25 N (rounded to a half day), never below the quote.
  - **(T) traced** from a line count a pull request gives, at **400 to 600 changed lines per builder-day**, code and tests together. Calibration: A1a was estimated at 11 to 15.5 builder-days (`signer-process.md` 11.2) and landed as #316 and #329 with 6,710 added lines, which is 430 to 610 lines per estimated builder-day. A traced range divides the low line count by 600 and the high one by 400.
  - **(E) this plan's estimate**, with no source figure: build only, judged against the nearest quoted or traced piece, with the high end about twice the low end.
- **Estimates here have grown** 1.5 to 2.7 times between drafts (S1: 22-33, 27-38, 45-63, 58-81, 60-83, then 81-114 days in `signer-process.md`), so the upper ends are more likely than the lower ones. The fix round of this plan re-derived every range on this unit; the first draft's ranges were "widened for fix rounds" and are superseded.

## 1. How to read a milestone

Each milestone has the same eight parts:

1. **What a person can do** when it is done, in one plain line.
2. **DONE-WHEN:** a checkable list. A milestone **closes** only when every line holds, its reviews are recorded and its owner rulings are given (section 23). Every SAFE milestone's list ends with the line **"no provisional merge left: each has its second review, mutants of the changed lines and attacker runs recorded, findings fixed"**; it is written out where a build reaches balances, signet or the public (M5, M6, M7a, M7e, M14).
3. **Work items** in dependency order, each with its pull request (or "not started"), its lane (SAFE or FAST) and its size with its source mark (0.1).
4. **Owner rulings** needed before it can close, by their number in section 22.
5. **Assumed today without owner review.**
6. **Merged tentatively, awaiting ruling N:** what has merged (or will merge) behind the test-build switch before the ruling it rests on (section 23 rule 2). The milestone's closing pull request clears or carries this list.
7. **Measurements owed** (section 24).
8. **Risks**, and what would move it.

**Ids used.** *B0-n*: balance-gate items (`docs/SLICE-2-PLAN.md` 0.1). *P-n*: the ten-step plan (`docs/ROADMAP-1.0.md` 4.2). *CE-n, SG-n, T-n, J-1, I-n, CS-n*: pieces and tests of `docs/design-2026-12/CLAIM-SAFETY.md` 9.7. *G1 to G5*: #359's release gates (not the roadmap's gaps, which are written "roadmap G-n" here). *HH-n*: hostile cases (`docs/design-2026-12/THREAT-MODEL-2.md` 5). *LHR-n, LS-n, MP-1 to MP-12*: LH-1's rules, tests and measurements (#374, #360). *MP-21*: #369's measurement of the delay. *SN-n, R2-n*: Slice 2's signet and regtest sets. *MT-n*: `docs/MILESTONE-TEMPORARY.md` rows. *A1a to A5, S1-n*: the separate signer's pieces (`docs/notes/signer-process.md` 11.2). *Ruling n*: a row of section 22.

## 2. Where `main` stands today (2026-12-23, `f4f7377e`)

- **Merged since the plan's first refresh** (`89e2fb8c`, 2026-12-22):
  - #375, this plan (`43e6726d`);
  - #371, the after-1.0 register `docs/AFTER-1.0.md` (`da50d7dd`);
  - #354, claim safety part 1 (`89c497f7`, 2026-12-23);
  - #361, claim safety part 2, I-2 (`8961ccf3`, 2026-12-23);
  - #373, the pre-signing map (`docs/design-2026-12/PRESIGN-MAP.md` and its model, `9347b308`, 2026-12-23);
  - #379, the after-1.0 register's missing reference for D-354-9: the claim delay as a signed channel term, now an M4 work item (`f4f7377e`, 2026-12-23).

  So M1's code is on `main`; M1 itself is not closed (section 3).
- **Merged before that, since the roadmap's refresh of 2026-12-21:**
  - #329, the separate signer, A1a part 2: the program signs through the signer. With #316, A1a is done.
  - #315, journal step 1.
  - #319, the locked watcher on a version mismatch.
  - #349, B9b: the signer's tree hold fed by the node (TH-3, TH-4).
  - #350, the solo tree's piece solo-4 part 1: the end-date payout procedure as library code, `payout_hold`.
  - #352, a memory fix; the program's ceiling is 23 members.
  - #356, claim-floor proposals.
  - #358, the hostile suite: HH-12 to HH-16, the coverage check, the fee-market driver.
  - #365, cap banners after #359.
  - #334, the solo tree's regtests RS-2, RS-2b and RS-2c, so **P-3 is complete**.
  - #366, real failures from the flake audit.
- **Every member balance is still held at zero:** switch S-A, `cc->design2 = 0`, the stand-in stop, and `UNPROTECTED_MAX`. #354, #361, #373 and #379 change none of them.
- **Open pull requests, and where each lands** (`gh pr list`, 2026-12-23):

| PR | What | Milestone |
|---|---|---|
| #359 | no refusals, the release gates G1 to G5 | M2 |
| #376 | the release gates' spec pass: no refusals, G1 to G5 and the hold (tentative; M2's first work item) | M2 |
| #347 | claim safety: prior art, the reserve question and the ways out | M2 (the hold with a way out; its reserve question with ruling 12) |
| #355 | the protected floor | M2 (ruling 10 decided at 50,000; its 31-to-90-day rows are ruling 11) |
| #378 | the no-refusals spec pass (the rules of #359 in the specs) | M2 (#359's spec pass, item 1) |
| #382 | the automatic pre-signed spends as labelled exceptions (on #373's map) | M2 (item 2) |
| #360, #374 | LH-1 study and spec (#374 carries the four changes owed after #361, D-lh1spec-19) | M3 |
| #367 | host economics: working capital and overhead | M3 (the fee-budget reserve #360 says is owed there); M10 (the monthly fee) |
| #363, #344 | R; the payout fee study | M4 |
| #362 | deterministic clocks for timing tests | M5 (flaky runs block the seven green nights) |
| #380, #381, #383 | deep checks: build every test target the mutant lists name; tests that kill the tower's, and the s5s6 and signing rules', surviving mutants | M5 (the nightly deep checks fail on `main`; the seven green nights need them green) |
| #40 | release engineering | M7d (verification spec for 0.9), M14 |
| #188, #208, #211 | the diagnostic trace (DG-2) | M7d; its launch note in M14 |
| #369 | host cover for 1.0 | M8 |
| #368, #353 | fee timing (the fee monitor); UX: payout fee help, hold alerts, payment protection | M8 |
| #348 | fee-paying towers | M8b |
| #370 | griefing audit | M9 |
| #372 | LSP viability | M9 (decision 7), M10 (exit rates) |
| #8, #14 | screens prototype; interface concepts | M13 (the screens) |
| #377 | M1: what is still owed (this section's M1 record) | M1 (section 23 rule 7) |
| #219, #105, #31 | the decision-ID body check; the tree builder above 256 members; the Slice 1 attempt ("do not merge") | none (project tooling; beyond 1.0's member sizes; not for merging) |

- **Expected-red hostile cases:** one, HH-12 (`tests/hostile/expected-red.txt`). Its F1 is #354; F2 to F5 are owed. HH-13 to HH-15 are owed. HH-16 is partial: #361 adds HH-16e (`hostile_hh16e_payer_forced_close`, green), and its program half (P6x) is owed. #358's gap table: 140 attacks, 59 covered, 31 partial, 50 with no case.

## 3. M1 Claim safety merged (#354, #361)

**Status (2026-12-23, `main` at `8961ccf3`): NOT CLOSED.** Both pull requests are merged, and five of the six DONE-WHEN lines are met on `main`: the CI regtests and the decoder's mutants were met by two deep-checks runs dispatched on the merged head. One is not (no provisional merge left), and ruling 4 is still OPEN, so under section 23 rule 1 M1 stays open ("partly" is not closed). What is owed is listed under the DONE-WHEN lines.

**1. A person can:** once balances are unlocked (M5), receive a payment from another member or from the wider network that the host cannot keep by withholding the claim: the host's timeout waits D blocks and the member holds a claim ladder. M1 puts the code in place; balances stay at zero until M5.

**2. DONE-WHEN** (each line read on `main` at `8961ccf3`; each review pointer names the section of the pull request's body where that review and its answer are recorded)
- [x] #354 merged: CE-1 + SG-1 (the host's HTLC-timeout carries nSequence D), CE-4 + SG-2 (the claim ladder, `gz_sg_ch_claims`), I-1 (the routing check), the decoder of the pre-CE-1 layout (D-354-2).
  - **Met.** Merged 2026-12-23 00:38 UTC as `89c497f7` (https://github.com/gazpacho-wallet/gazpacho/pull/354), through the merge queue; that run's CI is green (https://github.com/gazpacho-wallet/gazpacho/actions/runs/51195547347). On `main`: `GZ_CH_CLAIM_DELAY_DEFAULT` 144, `core/channel/chan_rungs.c`, `gz_sg_ch_claims`, `tests/payment/test_payment_route.c`, and the decoder `old_layout()` in `core/node/chanpart.c`.
  - **Reviews**, in #354's body: "Changes, round 1" (reviews A and B); "Merge of main, 2026-12-22" (rev354g-a and rev354g-b, ACK at `e6e52799`, after the critic round); "Fix of the decoder" (rev354d-a); "Fix round 3" and "Fix round 4" (rev354d-b, re-checks 1 and 2); "Changes, round (critic)" (the lock triage LT-01 to LT-05, and critic-b).
- [x] #361 merged: I-2 (receiving from the wider network), with L8a = W + `M_host` + A and HH-16e green.
  - **Met.** Merged 2026-12-23 04:25 UTC as `8961ccf3` (https://github.com/gazpacho-wallet/gazpacho/pull/361), through the merge queue. L8a = W + `M_host` + A is fix round 1 (`2dbbb277`). `hostile_hh16e_payer_forced_close` passed in every CI build of the merge-queue run (https://github.com/gazpacho-wallet/gazpacho/actions/runs/51233707684): Release with the switch off and on, clang plain, clang ASan+UBSan, and clang MemorySanitizer.
  - **Reviews**, in #361's body: "Changes, round 1" (reviews A and B, both NACK); "Changes, round 2" (review A re-check 1, NACK on M-1 only; review B ACK).
- [x] Tests green in CI on the merged head: CS-11a, CS-13 (regtest), CS-15, V-CH-15, `hold_claim_delay`, `test_payment_deadline`, `program_slice2_regtest`, `hostile_hh16e_payer_forced_close`, `hostile_hh16_external_timing`.
  - **Met, on two CI runs at `8961ccf3`, #361's merged head.** Deep checks, regtest job, dispatched on `main` (https://github.com/gazpacho-wallet/gazpacho/actions/runs/51253603752): conclusion success, head `8961ccf3`. Its regtest job (Bitcoin Core 29.2), which fails the run if any regtest test skips, passed 61 of 61, among them CS-11a (`exit_force_regtest`), CS-13 (`channel_claim_regtest`) and `program_slice2_regtest`, none skipped. Its hostile step passed 14 of 14, among them `hostile_hh16e_payer_forced_close` and `hostile_hh16_external_timing`.
  - The rest passed in every build of the merge-queue run on the same head (https://github.com/gazpacho-wallet/gazpacho/actions/runs/51233707684): CS-15 and V-CH-15 (`channel_rungs`, `channel_vectors_py`, `test_signer_chan_sign`), `hold_claim_delay` (in `test_payment_extpay`), `test_payment_deadline`, and both HH-16 ctests. The merge-queue CI has no node, so the three regtests were skipped there; the deep-checks run is what covers them (D-m1close-9).
- [x] Mutants of the changed lines killed or triaged (`claim1.txt`, `claim2.txt`, `claim1-decoder.txt`); valgrind and both sanitizers clean in CI.
  - **Met.** Deep checks, the claim mutant lists, dispatched on `main` (https://github.com/gazpacho-wallet/gazpacho/actions/runs/51253631648): conclusion success, head `8961ccf3`, 82 named entries:
    - signer runner, `signer/tests/mutants.d/claim1.txt`: 48 mutants, 44 killed, 4 triaged, 0 survived untriaged;
    - node runner, `tests/node/mutants.d/claim1.txt` and `claim2.txt`: 26 mutants, 20 killed, 6 survived, all 6 triaged;
    - lock-program runner, `tests/lock/lock_program_mutants.d/claim1-decoder.txt`: 8 mutants, 0 survived; all 8 `cd-*` entries killed by `program_journal_sparse`.
  - valgrind (6 shards), clang ASan+UBSan and clang MemorySanitizer are green in the merge-queue CI of both merges (https://github.com/gazpacho-wallet/gazpacho/actions/runs/51195547347 and https://github.com/gazpacho-wallet/gazpacho/actions/runs/51233707684).
- [x] The four matching changes LH-1 asks of #361 (D-lh1spec-19) either made in #361 or recorded as M3 work items.
  - **Met, as M3 work items.** They are not in #361. Its body and diff have no `H_host` cap, PM-2 writer cap, `expiry_too_far` above `H_host`, or PM-13 date min. They are recorded in M3 (section 6): the DONE-WHEN line "The four matching changes in the payment code (D-lh1spec-19)", and the work item "Payments: H_host cap, `expiry_too_far`, PM-2 cap, PM-13 date (with #361's four changes)". D-lh1spec-19 itself is in #374 (open), which applies them to #361's text now that #361 has merged.
  - **Reviews:** this file's two reviews, rev375a and rev375b, recorded in #375's body (https://github.com/gazpacho-wallet/gazpacho/pull/375, merged as `43e6726d`).
- [ ] No provisional merge left (section 1).
  - **Not met.** #354 and #361 are SAFE merges made under section 23 rule 2. **Still owed:**
    - **#354's open Lows:** rev354d-b L2 (a restart in the middle of an exchange across the upgrade fails the channel: fail-closed, but not documented or tested) and Nit 1 (`journal_sparse.py` step 5 flaky under ASan). Both are "left for later" in #354's body ("Gates, fix round 3") and open in rev354d-b's own record. The optional hardening of rev354d-b re-check 2 (resolving D again in `build_state`) is also "left for later" in #354's body; it was offered as an alternative fix, not a finding, so it is not owed for M1.
    - **#361's open Lows:** review A's L-1 to L-3 and Nit-1 (#361's body, "Blanks to fill").
    - **#361's merged body:** M-1, its "Merge of main after #354" section is inaccurate. Review B's re-check of `d3b03f3d` leaves M-1 open ("does not block; the body can be fixed without a new sha"). The body was edited at 05:24 UTC, after the merge and that re-check, and no reviewer has re-read it. Still wrong on GitHub: the heading's date (the merge `925a0fef` is 2026-12-23), it names only #354 among what came in through `main`, "a reviewer has to set it; this job did not" (the status was set at 02:55 UTC), and "CI runs them" for the regtests (the pull-request and merge-queue CI skip them).
    - **"Attacker runs"** are not defined (D-m1close-4 [UNCLEAR]). The coordinator has recommended to the owner that the pull requests' hostile ctests and the critic round count for M1; the owner has not answered (coordinator's record).
    - **Ruling 4** stays OPEN (part 4 below).
  - **The review trail, verified** (this list reads each line of the coordinator's record of 2026-12-22 and 2026-12-23 against GitHub and the reviewers' own records; review records not on GitHub are kept by the coordinator):
    - **#354** (https://github.com/gazpacho-wallet/gazpacho/pull/354), merged as `89c497f7`, final head `5a780be5`. Merge re-checks of `e6e52799..5a780be5`, the two merges of `main` and the text commit `9ba93f5b`, by both reviewers: rev354h-a and rev354h-b, each **ACK `5a780be5`, CI-CHANGE clean** (verified in the reviewers' records). Still open from review: rev354d-b L2 and Nit 1 (verified, above).
    - **#354 needed no `ci-change-reviewed` status:** its 57 files touch no path the label check guards (`tools/check-ci-change-label.py`, `PROTECTED`: `.github/`, `CTestCustom*`, `tests/hostile/ctest-manifest.json`, `expected-red.txt`, `hh_claim.py`, `tools/check-hostile-cases.py`, the check and its test), and the required job "no addresses or local paths" on `5a780be5` (https://github.com/gazpacho-wallet/gazpacho/actions/runs/51179646393) and in the merge queue (https://github.com/gazpacho-wallet/gazpacho/actions/runs/51195547347) reports "ci-change review check: allowed" with no status set. GitHub shows none on `5a780be5`; the coordinator's record that one was set there is wrong (verified, GitHub).
    - **#361** (https://github.com/gazpacho-wallet/gazpacho/pull/361), merged as `8961ccf3`, final head `d3b03f3d`. The merge of `main` after #354 is `925a0fef` (verified, #361's body). Review B's merge re-check (rev361h-b) found the two conflict resolutions right and NACKed on H-1 (the two HH-16 ctests missing from the hostile manifest) and M-1 (the body's merge section) (verified). The fixes `942274c7` (the node runner's three I-2 mutant targets) and `d3b03f3d` (the hostile manifest) are on `main` and described in #361's body (verified). Review B's re-check of `d3b03f3d`: **ACK `d3b03f3d`, CI-CHANGE clean** (verified). The commit status `ci-change-reviewed` on `d3b03f3d` is success, "Two reviewers: CI-CHANGE clean", 2026-12-23 02:55 UTC (verified, GitHub).
    - **#361's long gates** are now in its body ("Gates, merge of main"; verified): Release WERROR pass; claim and payment ctest 119 of 119; full ctest 552 of 555 on `925a0fef`, the 3 failures being the two gaps fixed by `942274c7` and `d3b03f3d` (each passes after its fix); Debug 119 of 119; gcc ASan+UBSan 0 sanitizer reports (118 of 119 at -O0, the slow `test_payment_slots_1000` timing out, and passing in CI's Release+ASan shape); valgrind 10 clean; mutants 26: 20 killed, 6 survived, all triaged.
    - **D-361-1 `[DEVIATION]`** is in #361's body (verified) and carried in part 6.
    - **Coordinator's record, not verified here:** review A's merge re-check of `925a0fef` and its re-check of `d3b03f3d` (rev361h-a, rev361i-a: no record of either was found; only review B's are verified); the long gates on `5a780be5` (Debug and ASan builds 0 warnings; regtests 73 of 73; exit mutants passed; signer list 48: 44 killed, 4 triaged; node list 11: 9 killed, 2 triaged), which #354's body still announces as "results added here when done" and which the reviewers' records do not hold (they ran no regtest, for want of a node); the build-server runs on `8961ccf3`, recorded in M1's docs pull request (#377) but not CI runs.

**Owed before M1 can close** (rule 1), in one list:
1. #354: rev354d-b L2 (a failing test first, then the fix or the documented refusal) and Nit 1.
2. #361: review A's L-1 to L-3 and Nit-1.
3. #361's merged body: M-1, the "Merge of main after #354" section corrected.
4. "Attacker runs": defined by the owner (D-m1close-4), then recorded for both pull requests if they ask for more than the hostile ctests and the critic round.
5. **Ruling 4 given** (OPEN today; section 22), or the owner's assumption allowed for M1.

The coordinator decides where the records of items 1 to 4 go, now that both pull requests are merged (D-m1close-2). The two deep-checks runs that were items 1 and 2 of this list until 2026-12-23 are done (above).

**3. Work items: what M1 took** (review and fix rounds are outside these sizes, 0.1)

| Item | PR | Lane | Planned (2026-12-22) | Took |
|---|---|---|---|---|
| #354: the decoder fix's last changes, merge | #354, merged `89c497f7` | SAFE | 0 to 1 (E) | **about 0.5**. Two merges of `main` and one text commit (`739973b7`, `9ba93f5b`, `5a780be5`), 2026-12-22 18:07 to 21:36 UTC; queued 23:15; merged 2026-12-23 00:38 |
| #361: re-base on `main` after #354, merge | #361, merged `8961ccf3` | SAFE | 0.5 to 1 (E) | **about 0.5**. A merge of `main` and two follow-ups (`925a0fef`, `942274c7`, `d3b03f3d`), 2026-12-23 01:00 to 02:24 UTC; merged 04:25 |
| The harness for a live multi-implementation routing run (LDK, LND, Core Lightning, Eclair; Phoenix's trampoline) in place of I-1's arithmetic (D-claim1-9: "owed ... before signet") | not started (carried) | SAFE | 1 to 2 (E) | **not started**; still 1 to 2 (E). It is not a DONE-WHEN line; the run itself belongs to M7a |
| **M1** | | | **1.5 to 4** | **about 1 taken; 1 to 2 still owed** (the harness), plus the review, gate and fix work owed above |

"Took" is read from the pull requests' commit timelines, as builder time between the first and last commit of each step; one job session counts as about half a builder-day (D-m1close-3).

**M1 from its first commit to its last merge**, for section 24's last row:
- **#354:** 2026-12-21 06:10 to 2026-12-23 00:38 UTC, about 42 hours elapsed. 14 commits: 3 pieces, 7 fix-round commits (round 1, the decoder after journal step 1, the decoder fix, rounds 3 and 4, two critic-round commits), 3 merges of `main`, and 1 text commit. +3,490 / −175 lines. Review passes: A, B, rev354g-a, rev354g-b, rev354d-a, rev354d-b (twice), the lock triage and critic-b.
- **#361:** 2026-12-21 11:05 to 2026-12-23 04:25 UTC, about 41 hours elapsed. 6 commits: 1 piece, 2 fix rounds, 1 merge of `main` and 2 follow-ups. +886 / −96 lines. Review passes: A, B, and A's re-check 1.
- **By 0.1's line rule:** 4,647 changed lines trace to about 8 to 11.5 builder-days. Most of that work came before this plan, which sized only what remained on 2026-12-22.

**4. Owner rulings:** ruling 4 (the host's patience on real factories under I-2, 153 → 15 blocks). D on signet is **decided at 144** (ruling 1); D on the main network and `C_EXT_MAX` (rulings 2, 3) move to M14 and no longer block M1.

**5. Assumed today:** every rung TRUC (D-claim1-3); the top rung at p − 330 (D-claim1-5); "both ends upgrade together" with no capability bit (D-354-4).

**6. Merged tentatively, awaiting ruling N:** carried; nothing is cleared:
- **#354** (`89c497f7`) and **#361** (`8961ccf3`), merged 2026-12-23, await **ruling 4**. Their D = 144 is decided for signet (ruling 1) and awaits ruling 2 for the main network.
- **D-361-1 `[DEVIATION]`, awaiting the owner:** #354's LT-04 `c` vectors are restated under I-2 in `tests/payment/test_payment_route.c`: `gz_pay_invoice_c(6, 6, 5, 0)` = 58 and `(6, 6, 5, 152)` = 210, with `gz_pay_accept_delta(6, 6, 5, 8)` = 60 and `gz_pay_invoice_c(6, 6, 5, 8)` = 66. They were 52 and 204, PM-2's shape before I-2. Revisit if the owner picks (b′) (`c` = 52) over D-claim2-1.

**7. Measurements owed:** the live routing run (D-claim1-9; section 24).

**8. Risks:** the deep checks have failed on `main` every night since 2026-12-16 (in jobs outside M1), and run the regtest and lock-program jobs only one night in three each; M1's two runs were dispatched by hand. LH-1's ruling 1 option 3 would withdraw #374 but not M1. A main-network D of 288 refuses all external receive until `C_EXT_MAX` is raised (rulings 2, 3), now an M14 question.

## 4. M2 The release gates

The gates are #359's round 5 "hard gate": **no refusal is removed, and the balance gate is not lifted, until G1 to G5 are in code, merged and tested in that build.** The owner's brief adds the hold with a way out (#369 0W.1 to 0W.4). Under section 23 rule 2, G1 to G5 merge behind the locks; only the change that lifts the balance gate waits for them.

**1. A person can:** know that a payment released to them is the only one in flight on that channel, that its claim ladder is signed and saved at release, that a tower acknowledged it before release, and that a host stalling a hold cannot freeze their balance to the end date.

**2. DONE-WHEN**
- [ ] #359's spec pass merged (SAFE, two reviews): the no-refusals rules in `spec/payment.md`, `channel.md`, `exit.md`, `safety-rule.md`, with #365's left-over texts, the one-of-two-towers rule and towers down at their recommended options (rulings 7, 8, assumed), and the floor at **50,000 for the 33-day factory** (ruling 10, decided).
- [ ] **Automatic pre-signed spends as a labelled exception** (ruling 9, decided): every automatic family of #373's map registered as a labelled decision-3 exception in the spec, each with its label in the code and a test that an unregistered family is refused.
- [ ] **G1 one unsettled payment at a time** (C2): CS-22, CS-14, HH-17b green.
- [ ] **G2 the ladder signed and journaled at release** (CE-2, CE-4, SG-2, J-1), with #369's rungs signed at release (0W.6, D-cover10-41): the new message carrying the host's rung signatures, G2-checked, G3-sealed, journaled.
- [ ] **G3 a tower acknowledgement of blob and seal before release** (L11, C3, CE-3): CS-16, CS-24, HH-17f, HH-17k green.
- [ ] **G4 the release budget counts the payment being released** (in #354; asserted again in the merged build).
- [ ] **G5 the climb on non-inclusion:** HH-17j green.
- [ ] **The hold with a way out** (0W.1 to 0W.4, with 0W.4a after a restore; #347's ways out): HH-W1 to HH-W9 green; the delay stays out until MP-21 passes (#369: "1.0 is planned, built and claimed as option (iv)").
- [ ] The ladder broadcaster (T-1 to T-3), p_min and E_rel (CE-5, on the 50,000 floor), the hostile switch P6q: **HH-12 turns from red to green** in the same pull request as its last feature (checklist 38), its rows 9 and 10 checked against 50,000 and ruled by ruling 6 (A8 against A9).
- [ ] CS-11 in full (tower process, member stopped), CS-12 at the engine, CS-14, CS-16 to CS-19.
- [ ] Two reviews per pull request; mutants of the changed lines; valgrind; both sanitizers. No provisional merge left.

**3. Work items** (in order; serial, because they share the channel engine, the signer, the tower and the journal)

| Item | PR | Lane | Size |
|---|---|---|---|
| #359's spec pass (rules, inventory R24/R25, 2.5b's sum with LH-1's terms per D-lh1spec-20) | #359 is the study; the spec pass is not started | SAFE | 2 to 4 (E) |
| Registering the automatic families as labelled exceptions (#373's map) | not started | SAFE | 1 to 2 (E) |
| J-1, the release journaled | not started | SAFE | 2 to 4 (E; journal step 1, #315, was 2,947 lines, J-1 is a small part of that) |
| CE-2, the ladder signed at release, and the rung message (D-cover10-41) | not started | SAFE | 3 to 6 (E) |
| G1, one unsettled payment at a time | not started | SAFE | 2 to 4 (E) |
| CE-3 with L11 and C3, the tower acknowledgement and seal | not started | SAFE | 3 to 6 (E) |
| The hold with a way out inside CE-3: "about 300–700 lines" and the restore way out "100–200 lines" (quoted from #369) | not started | SAFE | 0.5 to 2.5 (T: 400 to 900 lines) |
| T-1 to T-3: towers and the watcher hold and broadcast the rungs (`maxfeerate=0` for top rungs) | not started | SAFE | 4 to 8 (E) |
| G5, the climb on non-inclusion | not started | SAFE | 2 to 4 (E) |
| CE-5, p_min and E_rel on the 50,000 floor | not started | SAFE | 1 to 3 (E) |
| The chain-fact alerts for host timeouts and ladder events (D-claim1-11), each saying what to do | not started | SAFE | 1 to 3 (E) |
| **M2** | | | **21.5 to 46.5** |

**4. Owner rulings:** 5 (P-4 closed by claim safety and no refusals), 6 (A8 against A9; HH-12 cannot turn green without it), 12 (Q-hold). Decided: 9 (automatic spends as a labelled exception), 10 (floor 50,000 for the 33-day factory). Assumed: 7, 8 (one of two towers; towers down).

**5. Assumed today:** the owner's 2026-12-21 "I don't want refusals of payments" as #359 packages it (D-norefuse-pkg); "one counting tower is enough to release" (#365); option (iv), the way out without the delay; #373's standard scheme of three classes and two schedules.

**6. Merged tentatively, awaiting ruling N:** none yet. Each G-piece that merges before rulings 5, 6 and 12 is listed here as "awaiting ruling 5 / 6 / 12".

**7. Measurements owed:** MP-21; #359's measured rates re-run on regtest; #373's PSM-M1 to PSM-M7 (section 24).

**8. Risks:** the gates touch the channel engine, the signer, the tower and the journal at once, so their pull requests collide (serialize them in the order above; M3 follows on the same files). A tower acknowledgement makes the tower's uptime part of every release: the alert and the amber Home of #359 Q1 must exist before a member sees it. Moved by: rulings 6 and 12; the review rounds of CE-3.

## 5. M2a The rest of the balance gate (added)

Added because the brief's list has no milestone for P-5's items other than claim safety, and `docs/ROADMAP-1.0.md` 4.2 makes them a step of the plan (D-msplan-1).

**1. A person can:** hold a balance in a test build knowing that every protection the balance gate lists is in code: penalties, tower backups, the idle lock, keys for one lobby only, the fee caps, the climb and the secret scan.

**2. DONE-WHEN**
- [ ] Every item B0-1 to B0-19 of `docs/SLICE-2-PLAN.md` 0.1 is **merged** (not "partly"), or withdrawn in writing by the coordinator (B0-12, B0-18, B0-19; owed item O-1). B0-7 and B0-11 read as recorded there (D-planfix-2). **B0-8** (the channel's terms and dates from the factory) is built in M4 as B9c and ticked here when B9c merges. **B0-14's member side** is replaced by #310's pieces and counted in M1 and M2 (D-cycle-3).
- [ ] **The gate's unnumbered conditions, all eleven** of `docs/SLICE-2-PLAN.md` 0.1's second table. Each closes where it is named here (slice audit E9, D-slicehomes-16; this line used to restate four of them):
  1. Design 2 and the zero-balance gate on the held set, with row 178's watcher-or-tower check: M4 (B9b to B9d).
  2. The member's on-chain responders, SL2-D1 to SL2-D3: here (below).
  3. A tower or an off-device copy acknowledging before the cap lifts: here (blob sending), with M2's G3.
  4. B9-3's signer conditions (MT-69, MT-70): M3a.
  5. P-6's creation checks: M3a.
  6. The signet cap: M7a (ruling 42).
  7. MT-54 and MT-58 removed: M4.
  8. MT-72, the host program's wiring of H-4: M4, before M5's lift (ruling 112, [CRITICAL] D-slicehomes-12).
  9. G43: M4.
  10. SL2-A6, BUG-10 and the restore rules' review: here (below).
  11. The restore gap scan (roadmap G5): here, if ruling 14 places it here.

  Beside them, as before: the locked watcher (#319, merged), SL2-F3's commitment cost, and the watchtower-readiness requirements (16h, "checked at B5").
- [ ] **BUG-10 fixed** (register row 163, at Medium; `docs/design-2026-12/THREAT-MODEL-2.md` B-17). REORG and OUTPOINT_UNSPENT become core events instead of log lines, with a test in which a vanished spend reaches the watch engine and is acted on (ruling 109).
- [ ] **The restore rules' independent review** (register row 165, "before Slice 2"): a review by a reviewer outside the builder's line of work, before any balance, with its findings written as failing tests first. Ruling 110 asks whether the outside audit may take its place ([OPTIONS][CRITICAL] D-slicehomes-2).
- [ ] **SL2-B6d, the poisoned-host marker** (register row 114; GAP 27; `spec/exit.md` 6.1). It is set on a detected breach, kept across a restart and shown, and the wallet refuses to rejoin or reconnect to that host. Each of these has a test (ruling 111).
- [ ] **CN-OP-14, the member's channel limits in the node** (`spec/channel.md` CN-OP-14; register row 264): `fee_ceiling` is not the absolute spend cap; `min_expiry_delta` comes from the held tree; the tip is the counted tip, failing closed. Each has a test.
- [ ] **Slice 2's remaining track pieces, by name** (`docs/SLICE-2-PLAN.md` tracks A to E):
  - SL2-B8 (restore: `close_request` only, and the merge of copies) and SL2-C3c (the host's restore guard, row 183), with SIM-CH-11, SIM-CH-12 and SIM-CH-23. Their regtest R2-13 is M5's.
  - SL2-D1's watching past E; SL2-D2's folder copy, acknowledged like a tower blob; and SL2-D3a to SL2-D3c, with the test of two concurrent claims and one coin.
  - SL2-E1a's channel cases in `tests/program/composite.py`, and SL2-E1b's chain watches, with the revoked-commitment test that fails once the watch is removed.
  - SL2-A7's `ended_how` 16 `payment_on_chain`, coded.
  - The spec passes SL2-A5b, A5c, A5d, A5f and A5g: each merged, or its owed part named in the closing pull request. A5a (`spec/payment.md`) and A5e (`spec/exit.md`, changes of 2026-12-08) are merged.
- [ ] The wallet sends SL2-B7's blobs and handles acknowledgements, with V-CH-8 and V-CH-11.
- [ ] Regtests R-B0-5 (the idle lock), the solo-tree payout under B0-1 (RD2-15d, RD2-15g, D-b012-11), `terms.md` 12 tests 26, 27 and 30 to 32 (B0-3). Tests 33 to 39, the opt-in host reserve's, are M4's, on its host-reserve line (rev386 M-2).
- [ ] HH-1, HH-2, HH-3, HH-5, HH-8 (payouts), HH-9, HH-11, HH-15 (and HH-15f) **green**; a case that cannot turn green here names the milestone that turns it (M5 at the latest for every case due before balances).
- [ ] **Journal compaction** (`docs/design-2026-12/JOURNAL-COMPACTION.md`, proposed; step 1 merged in #315): the note's two SAFE reviews. Then pieces 3 and 4 of its build plan (W2a, W2b), 11 (W1h), 12 (WB), 5 (W3), 6 (W4) and 7 (W5) are merged, with T2.1 to T2.10, T1h.1 to T1h.3, T3.1, T4.1 to T4.3 and T5.1 to T5.3 green. Pieces 13, 14, 9 and 10 are M7c's (D-slicehomes-11).
- [ ] The storage and transport hardening (`docs/PLAN.md` M5; roadmap 4.6, step 2) merged.
- [ ] No provisional merge left.

**3. Work items**

| Item | PR | Lane | Size |
|---|---|---|---|
| B0-1 owed parts (solo-tree payout tests) | not started | SAFE | 2 to 4 (E) |
| B0-3 owed tests | not started | SAFE | 2 to 4 (E) |
| B0-4 R-B0-5 regtests; B0-13's B0-13b, re-scoped or dropped first as D-presign-4 [CRITICAL] asks | not started | SAFE | 3 to 6 (E) |
| B0-5 keys for one lobby only (reading (b), ruling 13) | #241 merged in part; rest not started | SAFE | 3 to 6 (E) |
| B0-7 the rung comparison | not started | SAFE | 1 to 2 (E) |
| B0-8 | counted in M4 (B9c) | SAFE | — |
| B0-9 the onion differential's live cross-check | not started (#242 merged) | SAFE | 3 to 6 (E) |
| B0-10 owed parts | not started | SAFE | 2 to 4 (E) |
| B0-11 the forcing notice (`force_warning`, kind 257 wired) | not started | SAFE | 3 to 6 (E) |
| B0-14's member side | counted in M1 and M2 (#310's pieces) | SAFE | — |
| B0-15 the wallet child port; B0-16 the node plumbing | not started (#260 merged) | SAFE | 4 to 8 (E) |
| B0-17: closed by M1 and M2 (CLAIM-SAFETY) | #354, #361 | SAFE | counted in M1, M2 |
| The wallet's blob sending (SL2-B7, program side) | not started (#327 merged) | SAFE | 4 to 8 (E) |
| The restore gap scan (roadmap G5) | not started | SAFE | 4 to 8 (E) |
| SL2-F3, the commitment's cost and row 186's join check | not started | SAFE | 2 to 4 (E) |
| HH cases owed before balances (P6h, P6i, P6l, P6p, P6u to P6w; HH-8's payout side, HH-9) | not started | SAFE | 6 to 12 (E) |
| Journal compaction, pieces 3 to 7, 11 and 12 (the note gives no estimate) | not started (step 1, #315, merged) | SAFE (WB: FAST) | 4 to 8 (E) |
| Storage and transport hardening | not started | SAFE | 2 to 4 (E) |
| BUG-10: REORG and OUTPOINT_UNSPENT as core events | not started | SAFE | 1 to 2 (E) |
| The restore rules' independent review (row 165) | not started | SAFE | — (a reviewer's pass, outside 0.1's unit) |
| SL2-B6d, the poisoned-host marker | not started | SAFE | 2 to 4 (E) |
| CN-OP-14, the member's channel limits in the node | not started | SAFE | 2 to 4 (E) |
| SL2-B8 and SL2-C3c | not started | SAFE | 3 to 6 (E) |
| SL2-D1's watching past E, SL2-D2, SL2-D3a to SL2-D3c (the folder copy shares SL2-B7's blob code) | partly (`program/lwatch.c`, `core/channel/chan_claim.c`) | SAFE | 3 to 6 (E) |
| SL2-E1a's channel cases; SL2-E1b's chain watches | partly | FAST (E1a), SAFE (E1b) | 2 to 4 (E) |
| SL2-A7's `ended_how` 16 | not started (its spec value merged) | SAFE | 1 to 2 (E) |
| SL2-A5b, A5c, A5d, A5f, A5g ("each half a day", `SLICE-2-PLAN.md` SL2-A5) | not checked one by one | SAFE | 2.5 to 3 (Q) |
| **M2a** | | | **61.5 to 121** |

**4. Owner rulings:** 14 (the restore gap scan's place); 109 (BUG-10 at Medium, fixed before balances); 110 (the restore review, or the outside audit); 111 (the marker's place). Assumed: 13 (keys for one lobby only, reading (b), taken tentatively 2026-12-14). Coordinator, not owner: define or withdraw B0-12, B0-18, B0-19 (O-1), confirm B0-7's and B0-11's readings (O-2, O-3).

**5. Assumed today:** the 10,000-sat absolute fee cap (D-feecap-1, tentative); B0-17 as closed by the claim-safety pieces (D-msplan-8).

**6. Merged tentatively, awaiting ruling N:** #241 (in part): awaiting ruling 13.

**7. Measurements owed:** EXP-3 (block delays on signet) feeds B and A, which every deadline here uses (section 24).

**8. Risks:** B0-12, B0-18, B0-19 are numbers with no meaning anywhere; the gate cannot close until someone withdraws or defines them. Tower blob sending also needs M2's G3.

## 6. M3 LH-1, the late-host rule

**1. A person can:** be paid in full even when the host publishes its channel state too late before the end date: a late host's balance goes to the member through a member-only late leaf.

**2. DONE-WHEN**
- [ ] Study #360 approved by its two reviewers; **the owner's rulings 15 to 24 given for the code** (the owner assumed the recommended options **for the spec only**, 2026-12-22).
- [ ] Spec #374 merged; tentative while rulings 15 to 24 are assumed, final once they are given, with LHR-1 to LHR-14, LC-1 to LC-4, the C12 exception (a labelled exception under ruling 9's rule), records 38 and 42, journal field 24, key branch 10', vectors LH-1 to LH-7.
- [ ] Code: the late leaf on `to_local` and on every host-offered payment output of every unrevoked host commitment; the late key; the late ladder; `host_late_buffer` (S_host) in the terms with the members' cap; H_host and `expiry_too_far`; the second live host signer (if ruling 19 makes it a MUST); the fee-budget floor and reserve (ruling 20; #367); late blobs on the default non-host tower (ruling 24).
- [ ] Tests LS-1 to LS-17 green, asserting amounts; HH-7l.1 to HH-7l.6 written and green (HH-7's second half, HH-14e).
- [ ] The four matching changes in the payment code (D-lh1spec-19) and #368's level 3 and 4 rows changed (ruling 21).
- [ ] Measurements MP-1 to MP-7, MP-9 to MP-12 run on regtest and recorded; MP-8 is owed to M7a (signet).
- [ ] Two reviews per pull request, mutants of the changed lines, valgrind, both sanitizers. No provisional merge left.
- [ ] **Or**, if the owner takes ruling 15 option 3 (today's design): #374 and every pointer to it withdrawn together, #359's floors marked conditional as #360 says, and M3 closed as "withdrawn" with that answer cited.

**3. Work items**

| Item | PR | Lane | Size |
|---|---|---|---|
| #360: the owner packet for rulings 15 to 24 | #360 (draft, round 5) | SAFE | 0 to 1 (E) |
| #374: the changes after the rulings, merge | #374 (draft) | SAFE | 1 to 2 (E) |
| Channel: late leaf, late key, LC-1 to LC-4, CN-D4 (b), D27 | not started | SAFE | 6 to 12 (E) |
| Signer: late ladder, the C12 exception, the key branch | not started | SAFE | 4 to 8 (E) |
| Terms and lobby: record 42, the S_host floor and maximum, the join-time check | not started | SAFE | 2 to 4 (E) |
| Payments: H_host cap, `expiry_too_far`, PM-2 cap, PM-13 date (with #361's four changes) | not started | SAFE | 2 to 4 (E) |
| Tower: late blobs, soft gate | not started | SAFE | 2 to 4 (E) |
| Host operations: the second live signer, the fee-budget floor and reserve (#367) | not started | SAFE | 4 to 8 (E) |
| LS-1 to LS-17, HH-7l.1 to HH-7l.6, MP regtests | not started | SAFE | 4 to 8 (E) |
| **M3** | | | **25 to 51** |

No builder-day figure for LH-1 exists in `docs/full-scope/`; these are this plan's estimates.

**4. Owner rulings:** 15 to 24, for the code (ruling 15 decides whether M3 exists at all). #348's D-towerfee-15 asks the same question as ruling 15.

**5. Assumed today (spec only):** LH-1 (b) with every ruling at its recommended option (owner, 2026-12-22, for the spec only); S_host 72, D_late 144 (D-lh1spec-2); LH-1 only for new channels with record 38 in solo-tree factories (D-lh1spec-14).

**6. Merged tentatively, awaiting ruling N:** #374 may merge as a tentative spec, awaiting rulings 15 to 24. **No M3 code merges, even tentatively, until those rulings are given**: the owner limited the assumption to the spec.

**7. Measurements owed:** MP-1 to MP-12 (section 24).

**8. Risks:** LH-1 changes the commitment's bytes, so channels opened before it are never migrated (D-lh1spec-14); every regtest and signet run after it must use the new format, which is why M3 sits before M5 (D-msplan-7). S_host's size waits on MP-8, which only signet can give. M3 follows M2 on the same files. Moved by: the owner's ten answers; rulings 18 (decision-3 exception) and 19 (a second signer as a MUST) carry most of the build.

## 7. M3a The separate signer's creation slice, S1-A (added)

Added because step P-6 is in the ten-step plan and in no milestone of the brief (D-msplan-1). It is slice S1-A of `docs/notes/signer-process.md` 11.2, plus A1b (see 5).

**1. A person can:** know that a hacked wallet program cannot get a factory signed that the member never agreed to: the signer, in its own process, rebuilds and checks the creation round itself, and the program's memory holds no seed and no signing key.

**2. DONE-WHEN**
- [ ] A5, A2, A3a, A3b and A4 merged (A1a is done: #316, #329). P-6 is met only when **A3b and A4 have both merged** (`signer-process.md` 11.2's notes).
- [ ] **MT-67 removed at A3b** (`GZ_SIGNER_PROCESS` on in every build; `program_release_build` asserts the client link). MT-69 removed at A4.
- [ ] A1b merged (MT-70 removed; cooperative closes signed again with C40), because the balance gate's "B9-3 host proposal condition" keeps every member balance at zero until MT-70 is removed, unless the owner moves it (ruling 26).
- [ ] SP-10 green: a program that hands the signer a tree whose leaf pays the host gets no nonce or partial signature, the member's output unchanged to the satoshi; SP-1, SP-10b to SP-10h, SP-14, SP-15 as the S1-A table lists them, run both ways.
- [ ] Mutants `sg-c1-skip`, `sg-purpose-default-allow`, `sg-close-before-a1b` and the creation-check mutants of `signer-process.md` 10.4 killed.
- [ ] No provisional merge left.

**3. Work items** (all quoted from `signer-process.md` 11.2; build only, "gates included, reviews not")

| Item | PR | Lane | Size |
|---|---|---|---|
| A1a | #316, #329 merged | SAFE | done (11 to 15.5) |
| A5 the member's balance in the signer | built, in review (2026-12-28); binds across restarts only from A4 (MT-85) | SAFE | 2 to 3 (Q) |
| A2 every key out of the program's code paths | not started | SAFE | 5.5 to 8 (Q) |
| A3a the codec and the process | not started | SAFE | 8.5 to 10.5 (Q) |
| A3b the keys of storage in the signer (MT-67 removed) | not started | SAFE | 4.5 to 6.5 (Q) |
| A4 the signer's records (MT-69 removed) | not started | SAFE | 4 to 6 (Q) |
| A1b the host's creation steps and the close (MT-70 removed), taken from S1-B | not started | SAFE | 3 to 4 (Q) |
| **M3a** | | | **27.5 to 38** |

The first draft's separate rows for S1-9a and S1-9b were a double count: S1-9 is split inside A1a (member part, done) and A1b (host part and close).

**4. Owner rulings:** 26 (may the first test-build balances come before A1b; if yes, A1b moves back to M7f). Ruling 25 (what "a separate signer process, before 1.0.0" meant) does not block M3a.

**5. Assumed today:** the order of the note (builder 1: A5 then A4; builder 2: A3a, then A2, then A3b); with two builders about 21 to 27 working days for S1-A (quoted), plus review rounds.

**6. Merged tentatively, awaiting ruling N:** none.

**7. Measurements owed:** S1-5's process measurement (`signer-process.md` 4.3).

**8. Risks:** A2 and A3b touch `program/keys.c`, `net.c`, `executor.c` and storage, which M2a's B0-5 and M3's signer pieces also touch: the coordinator orders them. The signer's rebuild must follow LH-1's and design 2's final tree, so a change to M3 or M4 can reopen it. **[UNCLEAR] D-msplan-16:** the roadmap removes MT-70 in P-6, while the newer `signer-process.md` moves A1b to S1-B; this plan follows the newer note's content but keeps A1b before M5 because of B9-3.

## 8. M4 Finish end-date design 2, the exit engine's part 2, payout posting and the join rule's R check

**Reading** (D-msplan-2): "end-date design 2" is B9b's rest, B9c and B9d of `docs/notes/d2-open.md` 10, with the payout cross-check G43 and the host's design-2 recovery (roadmap G4); "the exit engine's part 2" is solo-4 part 2, the wiring #350 left owed (D-solo4-1, D-solo4-12). Payout posting by towers and the join rule's R check are added by the owner's decisions of 2026-12-21/22 (rulings 36, 37).

**1. A person can:** have a solo-tree factory pay them at its end date, through the real program, at a fee rate R the host signed in the terms, with a tower posting the payout if they are away, the payout hold and alerts on their screen; and their wallet joins only factories whose host covers exits up to the minimum R.

**2. DONE-WHEN**
- [ ] B9b's rest merged: openings O1 to O4 at R5 (retiring MT-54), the host's R4 and K-H3 resume, OF-1, OF-2, OF-5 (`round_abort` 131), retirement at Dead, D-b92-10; regtests T1 to T5 and T-S. **Switch S-A stays off** (it turns at M6). *Part one (2026-12-28): O1 to O4, OF-1, OF-2, OF-5 and T1's opening. Part two: the rest; its T1 to T5 need the host's design-2 recovery first (`docs/notes/d2-open.md` D-b9b3-9).*
- [ ] B9c merged (section 8's terms and dates; the stop-date stand-in and `path_seq1 = 0` removed; this is B0-8). B9d merged (switches S-B and S-C, with MT-58 removed in the same change).
- [ ] G43, the payout cross-check, in the wallet, against the merged oracle (#221). Built for today's terms (rule 180, `core/tree/crosscheck.c`; the oracle's payouts against it in ctest `oracle_member_check`); left: the solo tree's round (solo-6) and B9c's terms. "No member balance above the cap before #215 (the leaf-kickoff payout) and G43 are merged" is then met for the solo tree as `docs/SLICE-2-PLAN.md` 0.1 reads B0-3.
- [ ] solo-4 part 2 merged: the end-date walk in `exit_engine.c` (events, `exit_spend` what 5, the held child's bytes pushed again and a new txid only with a raise (D-350-9, D-solo4b-1), `payout_hold` batches), the load-refusal flip, `exit_force.c` placement, the `zbgate.c` gate, `exit_bundle.c`, the program's handlers, setting storage, events and screens; RS-3c, RS-4's forcing branch, RS-3i on a real saved factory. In six parts (`docs/design-2026-12/SOLO-TREE.md` 6, 2a to 2f); 2a, the walk in the engine, is library code behind a switch no program calls, and the load refusal stands until 2f.
- [ ] R wired into T1 (D-solo4-6) at the recommended option (ruling 28, assumed); `gz_xso_r_term`'s range per network (D-rrec-4).
- [ ] **The claim delay D as a signed channel term with a per-network floor** (D-354-9, D-fixaf-2): a `claim_delay` term in `spec/terms.md` (CLAIM-SAFETY 6.6, 9.2), signed by the host in the terms record and carried into the channel by B9c; CE-1's HTLC-timeout and the member's check (CN-14, and the signer's refusal of an HTLC-timeout whose nSequence is not D, CLAIM-SAFETY 6.6) take D from the term, not from a program setting (D-claim1-2 retired); a per-network floor (on signet 36, CLAIM-SAFETY 9.5, or ruling 1's 144, settled in the item's spec pass, D-fixaf-3; at least 144 on real factories, the main network's value set by ruling 2 at M14) and a cap (such as 1,008); each with a member refusal test (a term below the floor or above the cap refused at join and at signing, the reason shown) and new vectors. Built (`spec/terms.md` 9 "The claim delay"; HH-38); signet's floor is decided, 144 (the owner, 2026-12-22: D-chat-22, D-chat-60; D-cdelay-1); left: the main network's (ruling 2, M14).
- [ ] **Payout posting by towers, ON by default** (ruling 36, decided): the member's pre-signed payouts go to its towers, which post them at E; a regtest with the member away at E paid to the satoshi through a tower; EXP-12's trigger set specified and tested.
- [ ] **The join rule, first part** (ruling 37, decided): the wallet refuses to join a factory whose host does not cover exits up to the minimum R, with a refusal test that shows the reason on the join screen. Built (`spec/terms.md` 9 "The join rule"; HH-32); left: the owner's yes to signet's value (D-joinr-1 [CRITICAL]).
- [ ] The host's design-2 recovery with a regtest that accounts for every satoshi (roadmap G4). This is also where `spec/exit.md` open point 40's INTERIM host engine is deleted or re-decided, since its trigger, "the re-import of #508", is withdrawn (section 27, A2).
- [ ] **The opt-in host reserve** (built 2026-12-29 for leaf-pair factories, up to the channel's opening: the setting, `join` record 10, the cap, the seat's value in the channel, L2a, the figures; `terms.md` 12 tests 33 and 36 to 39, and of tests 34 and 35 the engine and two-node parts. **Left: tests 34 and 35 on regtest between separate programs**, the payments at the line and the abandoned member's net of 97,663 on chain, which need balances (the channel's opening between programs is built since, `docs/notes/d2-open.md` 6; a solo tree's channel carries the reserve at C_leaf, D-fix450m-4); D-hostres-1 to D-hostres-8, `docs/design-2026-12/SPARE-LIQUIDITY.md` 11) (`docs/SLICES.md` "The spare"; `spec/terms.md` 4.2a, 9 and tests 33 to 39; `spec/messages.md` 6.3; `spec/exit.md` 5.10). It needs the member's `require_host_reserve` setting (off by default); `host_reserve` declared in `join` record 10 and refused by the host above ⌊`channel_sat` / 2⌋ before any seat exists (reason 20); and the join screen's C_leaf, C_factory, C_leave and receiving room, with and without the reserve. The channel engine's L2a check and `accept_channel` record 34 were merged before. Its size under the solo tree is ruling 122 (D-solospec-6) (D-slicehomes-3).
- [ ] **MT-72 removed: the host program's wiring of H-4** (`docs/SLICE-3-PLAN.md` 7.1's four rules and its done-when: a request answered with S3-T1's amounts and txids; a request naming another member's channel refused with nothing saved; kills after the receipt and after the save resumed as K-H1 and K-H2). It must be done **before M5 lifts `UNPROTECTED_MAX` in test builds**, as MT-72's row says ("before any member balance above `UNPROTECTED_MAX`"). It is placed here tentatively, at the safer option, and taken out of M7b's S3-4 ([OPTIONS][CRITICAL] D-slicehomes-12, ruling 112). The member's request, save and resend are S3-3, which stays in M7b, so here the regtest driver plays the member: it sends `close_request`, and resends it at the reconnection for K-H1. M7b runs K-H1's resend assertion again with the member program (rev386 M-1, [OPTIONS] D-slicehomes-22).
- [ ] The owed `[MILESTONE-ONLY]` markers in `spec/exit.md` and `spec/safety-rule.md` and the payout-at-E label (roadmap 4.6) done in a reviewed spec pass, which also closes or re-scopes `spec/exit.md` open point 42 (leaving alone with a balance; `docs/SLICES.md` "Verification") for both trees: the solo leaf's end-date payout for new trees, and #215's kickoff payout for saved leaf-pair factories (MT-78).
- [ ] **The upstream comparison** (`docs/design-2026-12/UPSTREAM-COMPARE.md`, owner D-chat-29): the comparison reviewed; each class (ii) row fixed or ruled. Here, before balances unlock in test builds, because three of its rows are safety defects: X-9 (no code sweeps the member's own `to_local` after it leaves on its own commitment, against `spec/exit.md` 6.3 step 7), X-10 (no code sweeps a second-stage HTLC output) and X-2 (a member's timed-out outgoing payment is never reclaimed on chain, against `spec/exit.md` P-1 step 5) (D-upcmp-1, D-upcmp-2, D-upcmp-7).
- [ ] No provisional merge left.

**3. Work items**

| Item | PR | Lane | Size |
|---|---|---|---|
| B9b's rest | #349 merged TH-3, TH-4; rest not started | SAFE | 6 to 12 (E) |
| B9c (B0-8) | built, in review (2026-12-28) | SAFE | 4 to 8 (E) |
| B9d | not started | SAFE | 3 to 6 (E) |
| G43 in the wallet | built for today's terms (rule 180); the solo tree's round waits for solo-6, the end date's own term for B9c | SAFE | 2 to 4 (E) |
| solo-4 part 2 | not started (#350 merged part 1) | SAFE | 8.5 to 17.5 (T: assumed 5,000 to 7,000 lines, part 1's size (#350 added 5,024) to 1.4 times it) |
| R: #363 adopted, term 32 wired | #363 (draft) | SAFE | 1 to 2 (E) |
| The claim delay D as a signed channel term with a per-network floor (after B9c and M2's claim-gates; D-fixaf-2 [OPTIONS]) | built (HH-38); signet's floor decided, 144 (D-cdelay-1; D-chat-22, D-chat-60) | SAFE | 2 to 4 (E; judged against R's term 32 and the join rule's minimum-R check, plus the signer's refusal and CE-1's input) |
| Payout posting by towers, ON by default (EXP-12, the member-away regtest) | not started | SAFE | 3 to 6 (E) |
| The join rule's minimum-R check | built (HH-32), signet's value to confirm (D-joinr-1) | SAFE | 1 to 2 (E) |
| Host's design-2 recovery (`docs/design-2026-12/HOST-RECOVERY.md`: six parts) | part 1, the engine, #443, and part 2, the node, #449 (drafts); part 3, the sweeps, waits for signer purpose 0x0615 (D-hostrec-1) | SAFE | 3 to 6 (E) |
| Spec markers and labels | not started | SAFE | 1 to 2 (E) |
| The opt-in host reserve: the setting, `join` record 10, the host's refusal, the join screen | not started (L2a and record 34 merged) | SAFE | 2 to 4 (E) |
| H-4's wiring in the host program (MT-72; `SLICE-3-PLAN.md` 7.1), after solo-4 part 2 settles `exit_force.c`'s placement | not started (S3-2, #266, merged) | SAFE | 1 to 2 (E; `SLICE-3-PLAN.md` 7 gives "+ 1") |
| The upstream comparison reviewed; each class (ii) row fixed or ruled: the member's `to_local` and second-stage sweeps (X-9, X-10: signer purpose 0x0612, builders, a caller, regtests with exact amounts; 3 to 6), X-2's timeout package and direct leaf spend (0x0613; 2 to 4), the tower's stored scan floor and pruned-node check and the exit plan's signature check at load (1 to 2); D-upcmp-2, D-upcmp-8 | #387 (this comparison, draft) | SAFE | 6 to 12 (E) |
| **M4** | | | **43.5 to 87.5** |

**4. Owner rulings:** 29 ((b) against (b′), #363), 30 to 34 (#350's questions), 35 (no automatic outbidding of a hold, re-read under ruling 9's rule), 122 (the host reserve's size under the solo tree); 112 (MT-72's order) decides whether H-4's wiring stays here. Assumed: 28 (R at the recommended option). Decided: 36 (payout posting on), 37 (the join rule).

**5. Assumed today:** R at #363's recommended option (D-rrec-1's default min(5, max(2, ⌈q90⌉)) and D-rrec-2's ceiling, option B at 10 until fee-paying towers exist); the Normal preset 10% / 10,000 (owner, 2026-12-21; the other presets tentative); end-date decisions of 2026-12-03 and 2026-12-17 ("fine i say yes").

**6. Merged tentatively, awaiting ruling N:** #350 (solo-4 part 1, merged 2026-12-21, built on R default 2 and the presets): awaiting rulings 28 and 30 to 34.

**7. Measurements owed:** #363's backtest re-run on signet payouts; measured tower coverage of away members; EXP-12 (section 24).

**8. Risks:** R's ceiling option D needs fee-paying towers (M8b), LH-1 (M3) and tower retention; until those, the ceiling is option B. solo-4 part 2 and Slice 3's S3-3/S3-4 share `exit_engine.c`: serialize them. Moved by: B9c's dates, which every earlier test depends on.

## 9. M5 Balances unlocked in test builds, and the full regtest run (plan step P-8)

**1. A person can:** in a test build on regtest, hold, send and receive balances above zero, through every kill point, with every hostile case listed "before balances" green.

**2. DONE-WHEN**
- [ ] M1, M2, M2a, M3 (or its withdrawal), M3a and M4 closed.
- [ ] `UNPROTECTED_MAX` lifted **in test builds only**; release builds unchanged.
- [ ] **No member balance above the present cap (`UNPROTECTED_MAX`) is unlocked, in test or release builds, until both sweeps exist and are tested on regtest with exact amounts:** the member's own `to_local` sweep and the sweeps of its second-stage HTLC outputs (success and timeout), from its own commitment, each paying the payout script exactly the output's value less its fee, across a restart (`docs/design-2026-12/UPSTREAM-COMPARE.md` X-9, X-10, section 3a; D-upcmp-7 [CRITICAL], tentative, for the owner). SL2-D3a, which first publishes the member's own commitment, lands with or after them.
- [ ] **No member balance above the present cap (`UNPROTECTED_MAX`) is unlocked, in test or release builds, until both conditions on a breach's queues hold** (reviews g and i of #427; tentative, for the owner). Owed by part 2 of the chain guards (#441; `docs/notes/chain-port.md` 18.1, "What is not cured"):
  1. **D-fix427r-2 [CRITICAL], a breach in a block that one chain source denies or lags** (`spec/channel.md` 10.3b rule 9). True today: its second-stage penalties are sent again in a pass of the last lane, one to four hours with 880 waiting; what makes that acceptable up to the cap is that the first stage goes out at every one-source report and that the host can sweep a second-stage output only W blocks after it confirms: the commitment's own delay, 144 (`GZ_CT_DELAY`, CH-15). The claim delay D (D-cdelay-1) is no part of it: it is further room before the host's HTLC-timeout of a payment to the member, and before no other transaction. Must be true: they are sent again at the confirmed breaches' pace, or a test shows the longest pass, with the slowest servers allowed, inside the smallest claim delay the network allows.
  2. **D-fix427r-3 [CRITICAL], the answers' lane lets its oldest go for the newest** (`program/pchain.c` `submit()`, beside D-guard-4). True today: one server that names four spenders an output can push a confirmed breach's first stage out of that lane; the honest server's guard keeps its copies and the next tip asks again. Must be true: a confirmed breach's penalty never leaves that lane for an answer to a spender no agreeing report confirmed, with a test in which one server names four spenders on every channel.
- [ ] R2-1 to R2-16 and the kill matrix (`docs/SLICE-2-PLAN.md` 4.1 to 4.3) green. By name: R2-13 (the restored host: SL2-C3c and SL2-B8) and R2-14 (SL2-A4). SL2-E4's test switches exist in test builds only and are absent from the release build (`tests/program/release_build.py`).
- [ ] **Slice 1.5's R1 to R8 run** (`docs/SLICE-1.5-PLAN.md` 2.14). Here "run" means: each is a regtest ctest in the deep checks' regtest job and asserts its "pass when" column. R4 also records how long a coinless step waits, and R8 records the table of what each Core version accepts. Each is green on two runs. It runs on a design-2 tree where its path exists there, and otherwise on a saved INTERIM or leaf-pair factory. A row whose path exists nowhere any more is withdrawn in writing in the closing pull request. R6 runs today (`regtest-mass-exit.yml`).
- [ ] **R1 and R2 in the regtest suite's required set** (`SLICE-1.5-PLAN.md` 6.4, owner 2026-11-26), named in the set the owner makes required (ruling 38; AF-54 is 1.0 work, D-slicehomes-14).
- [ ] **D-fix453-2 closed, or no balance above the present cap is unlocked in a leaf-pair factory, in test builds too:** the leaf-pair zero-balance gate (`core/node/signslot.c`, `sg_build_in`) holds the saved rate, fixed levels and funding amount to the frozen terms, with a test and a mutant for each comparison (`docs/design-2026-12/SOLO-TREE.md` 8).
- [ ] **MT-72 already removed** (M4's line; ruling 112) when `UNPROTECTED_MAX` is lifted.
- [ ] **The close gate before balances: no member balance above zero is unlocked, in test or release builds, while the cooperative close is checked against fixed values and signed outside the signer** (second-opinion audit of #382, M-3; of the exit engine, F-cl-1 and F-xs-1 to F-xs-3; `spec/close.md` 5, "The gate before balances"; D-axfix-4 [CRITICAL], tentative, for the owner). Until every line below is merged and tested, the fail-closed gate stays: a member whose wallet records any balance, any payment in flight on a channel of the factory, or a saved channel it cannot read, answers `close_check` not ready (reason 9) and refuses the proposal first (`core/close/close.c`, `GZ_CLOSE_A_BALANCE_HELD` and `GZ_CCL_BALANCE`; `core/node/closeslot.c`, `recorded_balance`; `core/node/chanpart.c`, `gz_chp_close_held`), and `tools/check-milestone-marks.py` holds those lines to MT-26's marker. The gate is removed in the same change as MT-26, and only when:
  1. **b is read, twice.** `closeslot.c` `view_of` sets `m->b` to the member's balance on the latest state both sides signed, read from the channel part at the check and again at signing (`gz_cl_may_sign` already rebuilds the view); regtest with exact amounts, across a restart.
  2. **The channel is really quiet.** `channel_quiet` means no HTLC in flight and updates stopped for the scope, and the pause (CCL-14) stops the channel part from signing a new state while a partial signature of a close is out, so b cannot move after the close was signed. The member gains no balance while a close holding its partial signature is unresolved (the withheld close has lock time 0: D-lblexc-10).
  3. **The profile is derived.** `interim` and `profile_ok` come from the tree actually held (INTERIM host-only against design 2), not from fixed values; with `interim` 0, `close.c` already refuses a close without payout scripts.
  4. **The payout scripts and the real end of life.** `payout_scripts` is each member's payout script from the tree (member view and host plan), and `e_life` the real end of life.
  5. **The host's record.** `host_record` returns the host's own commitment pair for member j; today it is 0 for every member, so the host would plan 0 and cancel on every honest answer.
  6. **The close is signed inside the signer** (A1b; register row AX-21, `GZ_AX_HELD_CLOSE`): the member's amount is guarded data of the signer's own check, so the guard sees the same b the signature covers; `core/signing/signing.c` `sign_item` no longer signs a close with the key port's raw key.
  7. **The same fixed values elsewhere in the exit paths read the channel:** `exitslot.c` `gz_c_channel_state` (since 2026-12-30 the channel part's own, both sides' commitments and payments in flight; before, "no channel, balance 0" in every product build; it feeds the leave gate and the member's plan, F-xs-1); `signslot.c`, where the plan's design-2 flag was never set (F-xs-1; set since 2026-12-30); a caller for `gz_xe_set_payouts`, so that a wallet that runs from signing past the end date starts its payouts without a restart (F-xs-2), and for `gz_xe_set_owed` (F-xs-3; a solo tree's member has it since 2026-12-30, a leaf pair's not yet); the default owed hook of the host's recovery sweeps ("nobody is owed", right only while INTERIM).
  8. **The tests turn with it.** `test_close` `test_balance_held_at_proposal` and `test_node_close` `test_balance_held_*` are changed knowingly in that pull request (they assert today's refusal), with a regtest in which a member holding a balance closes and is paid exactly b, and one in which a host proposing less is refused.
  9. **The signer derives the script its penalties and claims pay** (second-opinion audit of #382, M-4; the proposal `spec/channel.md` 10.3c, D-axfix-5 [CRITICAL], for the owner): today the script is the caller's, given at bind, and the signer signs AX-1 and AX-2 paying it unchecked; before a member holds a balance the signer derives it from the wallet's own receive chain inside the boundary and refuses any other, and `test_signer_chan_sign` `payout_script_as_bound_today` turns into that refusal.
- [ ] **Every HH case and every gap-table row whose earliest milestone is "before balances"** (#358's table: about 35 rows) green or registered red with its owning milestone; by name at least HH-1 penalties, HH-2, HH-3, HH-4 (its regtest form), HH-5 (its first-milestone form), HH-7, HH-8 (payouts), HH-9, HH-10, HH-11, HH-12, HH-13, HH-14, HH-15, HH-16; none left in `expected-red.txt` with "before balances".
- [ ] The first **gap-hunt review** (checklist 40: balances), its findings written as cases, red until fixed.
- [ ] The regtest suite green seven runs in a row, so the owner can make it a required check (rulings 38, 39; the CI change is the owner's).
- [ ] The gate owner's call on whether the nightly onion differential is enough (B0-9).
- [ ] **Roadmap G14:** `docs/TESTING.md`'s "No regtest" line and its Part 1 brought up to date with the regtest suite this milestone runs (ruling 105: a FAST docs pull request outside the order, so it may merge any time before M5 closes; rev386 L-1).
- [ ] **No provisional merge left in the build that holds balances:** every SAFE merge of M1 to M4 has its second review, mutants of the changed lines and attacker runs recorded, findings fixed (failing test first).

**3. Work items:** the scenarios R2-1 to R2-16 not yet scripted, with SL2-E4's switches; the kill matrix's missing points; the owed HH switches and cases (about 35 gap-table rows); the gap-hunt review; and the flaky-test fixes (#362). Together these are 25 to 50 (E). Slice 1.5's R1 to R5, R7 and R8 scripted (R6 exists): 3 to 6 (E), SAFE. G14's `docs/TESTING.md` pass: 0.5 (E), FAST. **28.5 to 56.5 builder-days (E)**, plus regtest run time on GitHub's runners (heavy runs stay off the build server).

**4. Owner rulings:** 38 (the regtest suite as a required check, R1 and R2 in it), 39 (the code-owners setting, D-hostile2-14), 26 (if A1b may follow the first balances), 112 (MT-72's order against this lift), 105 (G14, `docs/TESTING.md`).

**5. Assumed today:** that test builds may hold balances on regtest once the gate's items are merged, before gate (d). Regtest holds no real money.

**6. Merged tentatively, awaiting ruling N:** none yet.

**7. Measurements owed:** the regtest halves of MP-2, MP-3, MP-6, MP-9 to MP-11; MP-21; EXP-5, EXP-6; EXP-13 (the build server's bitcoind provenance) before the regtest gate (section 24).

**8. Risks:** the first run with balances finds what unit tests missed; budget one more fix round per engine. #358 found 50 attacks with no case and 31 partial. Seven green nights in a row take at least a week after the last fix. Moved by: runner capacity for the nightly deep checks; flaky tests.

## 10. M6 The owner's final OK for design 2 (plan step P-9, gate (d))

**1. A person can:** join a design-2 factory from a release build (switch S-A turned).

**2. DONE-WHEN**
- [ ] The owner confirms in writing, as final, the decisions design 2 rests on (end-date design, payouts and payout posting, the exit-fee rule, R, claim safety, LH-1's answer, the release gates), and every ASSUMED ruling on the path to M5 (section 22: rulings 7, 8, 13, 15 to 24, 28) is DECIDED or explicitly carried by the owner.
- [ ] The B9b pull request that turns S-A cites that confirmation in its body, and merges after it.
- [ ] **D-fix453-2 closed, or S-A does not turn:** the leaf-pair zero-balance gate (`core/node/signslot.c`, `sg_build_in`) holds the saved rate, fixed levels and funding amount to the frozen terms, as the solo gate does, with a test and a mutant for each comparison. Until then S-A is what keeps the gap closed in a release (`docs/design-2026-12/SOLO-TREE.md` 8).
- [ ] Every [CRITICAL] decision of M1 to M5 is answered or explicitly carried by the owner.
- [ ] No provisional merge left in the release build.

**3. Work items:** an owner packet: one page per decision, with what was built and tested (**1 to 3 builder-days (E)**); the S-A pull request (SAFE by "when unsure", its code being one switch).

**4. Owner rulings:** 40, gate (d) itself (D-roadmap-7 reads it as S-A at B9b). **This is the first hard stop: only the owner can give it.**

**5. Assumed today:** that S-A is the point meant (D-roadmap-7).

**6. Merged tentatively, awaiting ruling N:** none; M6 is where the tentative lists of M1 to M5 are settled.

**7. Measurements owed:** none new.

**8. Risks:** the owner sends back a decision; then the milestone that built it reopens, not M6 alone.

## 11. M7 Slice 2 on signet, "S1 lands", and the public signet build 0.9

The brief's M7 is the signet run (P-10) and the public signet build 0.9. 0.9's done-when (`docs/ROADMAP-1.0.md`, the section on 0.9) also needs Slice 3, Slice 2b, Slice 5 and the public binary's tracks, which the brief's list does not name; they are added as M7b, M7c and M7d (D-msplan-1). M7f, "S1 lands", is added because renewal and shared leaves wait for it (roadmap 4.1, 4.4 step 2). **No signet run happens on the build server** (a project rule); where they run is the coordinator's (D-msplan-9).

### M7a Slice 2 on signet (P-10)

**1. A person can:** on signet, through the screens, form a factory, pay and be paid, be killed mid-payment and recover, leave a factory to its end date, and leave with the host gone, paid exactly what was owed.

**2. DONE-WHEN**
- [ ] **Slice 1's done-when, run as written** (`docs/SLICES.md` Slice 1; `docs/ROADMAP-1.0.md` section 1.1 item 1, corrected to "partly"; D-slicehomes-1). One host and at least three members, on separate processes, form a factory on signet from a clean start, **twice in a row**, by following the walkthrough **in the interface**. The automated run does the same **through the same local API**, with the release program `gazpacho` (`docs/notes/integration.md` 8, the owner's next milestone of 2026-12-01). A member whose conditions are not met **is seen to refuse, on the screen**. The walkthrough document is written and every txid published. The run holds no balance, so it may start as soon as a signet machine is named, before M5. Until it passes, 0.9's item 1 is not met.
- [ ] Slice 1.5's signet set re-run on design 2 first (`SLICE-1.5-PLAN.md` 6.3: S1 in two runs, S2 at depths 2 and 3, S3, S12 as their design-2 counterparts, S5, and a full life whose host sweeps the spare liquidity after 144 blocks, with a ledger showing every output spent once), every txid published.
- [ ] SN-1 to SN-5 (`docs/SLICE-2-PLAN.md` 4.4) through the interface (SL2-E2, SL2-E3, on interface concept H with the critique's fixes), **twice**, at D = 144 (ruling 1). While the signet cap holds (ruling 42), SN-1's and SN-3's above-cap assertions are recorded as owed and P-10 as partly done (D-planfix-12).
- [ ] SN-5 asserts a payment claimed on chain as `ended_how` 16 `payment_on_chain` (SL2-A7, coded in M2a). SL2-E5's off-chain ledger check runs in every SN run: every channel's outputs sum to its funding output, and every payment's three balance changes agree (#343 in part).
- [ ] B0-5 (keys for one lobby only) closed before the run.
- [ ] Screens SC-18 (the watch interval at join) and the join screen's fixed receiving room (MT-43).
- [ ] MP-8 (LH-1 on signet) measured; the live routing run (D-claim1-9).
- [ ] Every HH case and gap-table row due "before Slice 2" or "before signet" green (HH-0, HH-9 and HH-6's tree half by name).
- [ ] The second gap-hunt review (the signet run).
- [ ] **No provisional merge in the signet build:** every SAFE merge in it has its second review, mutants and attacker runs recorded before the run starts.
- [ ] M6 given; if M6 changed a rule, the runs repeated on the build it approved.

**3. Work items**

| Item | PR | Lane | Size |
|---|---|---|---|
| SL2-E2 (the API) and SL2-E3 (the screens: pay, receive, the protection strip), built from interface concept H with the 2026-11-12 critique's fixes and the owner's answers applied (`docs/PLAN.md` work list; `ROADMAP-1.0.md` "track L and SL2-E3"; rev386 M-5) | not started | FAST (SAFE where a screen states protection) | 8 to 16 (E) |
| Signet drivers for SN-1 to SN-5, with retries and failover (checklist 33, 34) | not started | FAST | 2 to 4 (E) |
| Fixes from what the runs find | — | SAFE | 3 to 8 (E) |
| The Slice 1 run: a multi-process harness that opens, joins and readies through the local API and unlocks through its sign-in, with the release program; the walkthrough document; the screen check of a member's refusal | partly (`tests/web/multiprocess.spec.mjs` drives `gazpacho-test` to the ready check, with no chain) | FAST | 2 to 4 (E) |
| SL2-E5's ledger check, the rest | partly (#343) | FAST | 1 to 2 (E) |
| The runs themselves | — | — | at least one factory term per run, twice |
| **M7a** | | | **16 to 34** |

**4. Owner rulings:** decided: 41 (a signet run on test builds on assumptions; the final OK is the owner's). Open: 42 (the signet cap condition, (i), (ii) or (iii)), 43 (more signet coins, OD-17), 27 (what S1-A means for signet balances, D-signerspec-10), 49 (the design freeze until Slice 2 is on signet). To close: 40 (M6).

**5. Assumed today:** at least two chain servers of different operators (checklist 33); the payments harness's ledger as "owed" for SN-5 (D-planfix-10).

**6. Merged tentatively, awaiting ruling N:** none; nothing provisional may be in a signet build (section 23 rule 3).

**7. Measurements owed:** MP-8; EXP-3's signet half; EXP-7; #369's signet burn and fail-back counts; #372's and #370's signet counts (section 24).

**8. Risks:** public chain servers rate-limiting (the 2026-12-09 and 12-10 stops); a spot-machine stop mid-run (runs must resume); signet coins. Moved by: rulings 42 and 43; the factory term chosen for signet; the place the coordinator names.

### M7b Safe exits, Slice 3 (added)

**1. A person can:** ask the host to close and be paid exactly, or leave by force, with the right screens.

**2. DONE-WHEN:** `docs/SLICE-3-PLAN.md` 10 (S3-T1 to S3-T13, S37, S38, the screens) plus SN-5, with 7.1's wiring of H-4 (MT-72) already merged in M4 (D-slicehomes-12), and S3-T8's K-H1 and K-H2 run again with S3-3's member program sending and resending the request (M4 drove that side from the regtest driver, D-slicehomes-22); row 184 (the host publishes and pays a requested close, D-s3spec-12) confirmed by the owner (ruling 113); G19 (the test MuSig calls out of the signer allow list, S3-6); ruling 44 (OD-33) answered or its fail-closed default (b) confirmed; S3-5 (the watch duty's end); **S3-7** merged (below); no provisional merge left.

**3. Work items:** S3-3, and S3-4 without 7.1's wiring, which M4 now carries (not started, SAFE, 7 to 14 (E), the old 8 to 16 less M4's 1 to 2); S3-5 (not started, SAFE, 2 to 4 (E)); S3-6 / G19 (not started, SAFE, 1 to 2 (E)); the screens (FAST, 1 to 2 (E)); **S3-7** (not started, SAFE, 2 to 3 (Q), `SLICE-3-PLAN.md` 7): the regtests S3-T1 to S3-T14 and S3-T4b; first, on the simulator, `SLICE-3-PLAN.md` 6's "simulator first" set (S3-T7's and S3-T8's kill points; `close_ask_by` and `close_answer_due` at their edges, one block either side; the cooperative close against a request); S3-T15's mutant list, each mutant killed by a named test; the signet runs S37 and S38, logged in FUNDS.md with every coin recovered; G24 closed in the register (D-s3spec-7). **13 to 25** (11 + 2 and 22 + 3; rev386 L-2).

**4. Owner rulings:** 44 (OD-33); 113 (row 184, D-s3spec-12). The cooperative close needs A1b (M3a).

**5. Assumed today:** OD-33's default (b).

**6. Merged tentatively, awaiting ruling N:** none yet; S3 pieces merged before ruling 44 are listed here.

**7. Measurements owed:** none with an id.

**8. Risks:** S3-3 and S3-4 share `exit_engine.c` with M4's solo-4 part 2: serialize them.

### M7c Bigger factories and the wider network (added)

**1. A person can:** join a factory of up to the largest size proven on signet, pay and be paid across Lightning through the host's node, swap out through an outside service, then drain out and walk away.

**2. DONE-WHEN:** Slice 2b's done-when, piece by piece (`docs/design-2026-12/SIGNING-64.md` 12; pieces 1 to 3 merged):
- [ ] piece 4: M2's limits and the channel reservation (M2-64, M2-CH);
- [ ] piece 5: seats 32 to 80, connections 64 to 96, exit watches 191 to about 830, channels 4 to 64, and the node's list constants (MEM's budget asserts);
- [ ] piece 6: the commitment-0 deadline `commit0_due_ms` and the blamed-key bar (E-C0, E-BAR);
- [ ] piece 7: parking a failed attempt's channels (M2-CH at 64, M2-CH-M, CH-PARK, CH-SWAP, CH-FULL, CH-ABANDON);
- [ ] piece 8: the release option `GZ_MAX_MEMBERS` (REL-CAP);
- [ ] piece 9: the simulator's kill points and the 64-process regtest (SIZES);
- [ ] piece 10: the spec edits of its section 9;
- [ ] the member maximum held at the largest size proven on signet (MT-62; D-bigfac-1);
- [ ] **journal compaction's later pieces** (`JOURNAL-COMPACTION.md` 11: 13 W2p, 14 WV, 9 W6, 10 W7), merged before the bigger factories whose host journal that note projects (its 13; D-slicehomes-11).

The rest of the DONE-WHEN: Slice 5's done-when (B7) with the LND adapter; **README Q11, the demo wallet** (ruling 47): no demo wallet is released before B7 merges here (Q11's recommendation, "after"); the demo wallet is `spec/discovery.md`'s design C, built in M7d's track D, and ships as M7e's public signet build, so it adds no work of its own (rev386 L-1, [OPTIONS] D-slicehomes-24); HH-16 green through the program; roadmap G10, early leave to an outside swap service over B7 (OD-11, taken tentatively); no provisional merge left.

**3. Work items:** 2b's pieces 4 to 10 (not started, SAFE, **24.5 to 25.5 (Q)**, sized piece by piece below; the old row was "2b's rest, 8 to 16 (E)"); the LND adapter and its regtest (not started, SAFE, 12 to 24 (E); `06-wider-lightning.md` is "about 37" builder-days (quoted) for the whole, of which the engine side is merged); the swap-out over B7 (SAFE, 3 to 6 (E)); journal compaction's pieces 13, 14, 9 and 10 (SAFE, 3 to 6 (E)). **42.5 to 61.5** (24.5 + 12 + 3 + 3 and 25.5 + 24 + 6 + 6).

**Slice 2b's pieces 4 to 10, sized from `SIGNING-64.md` 12's own figures** (D-slicehomes-10). That document estimates the whole of Slice 2b at "about 33-34 builder-days" [I]. It builds that figure from a base of 19.5 (`05-member-cap.md` 13's stage A, less 2 days of spec) plus additions it names. Each named addition is put here on the piece it names, and the base is split by `05-member-cap.md` 13's rows:
- piece 4: 1.5 (05's M2 counting row) + 1 (the channel reservation) = **2.5**;
- piece 5: 2 (05's seats, connections and exit watches row) + 1 (05's journal record bounds) + 2 to 3 (the role-sized channel table) + 1.5 (the node's uses re-keyed and the list constants, counted whole here, although merged piece 2 did part of it) = **6.5 to 7.5**;
- piece 6: 1 (the commitment-0 deadline and the bar) + 0.5 (the bar's own list and the member's deadline) = **1.5**;
- piece 7: **4.5** (parking and restoring a failed attempt's channels);
- piece 8: **1.5** (the release build option and its check);
- piece 9: 2 (05's regtest-as-processes row) + 1.5 (K4b, K6b and K6c) = **3.5**;
- piece 10: **1.5**, the rest of the base (19.5 − 8.5 − 1.5 − 3 − 2 − 3);
- the gates of pieces 4 to 10: **3** (05's reviews, mutants and fixes row, carried as quoted).

Pieces 4 to 10 together: 2.5 + 6.5 + 1.5 + 4.5 + 1.5 + 3.5 + 1.5 + 3 = **24.5**, and **25.5** with piece 5's high end. Pieces 1 to 3, which are merged, took 05's signing-engine row (6) and its tests row (2.5), so 8.5. Then 8.5 + 24.5 = 33 and 8.5 + 25.5 = 34, which is the document's total. The old 8 to 16 was about a third to two thirds of this (slice audit E5).

**4. Owner rulings:** 47 (README Q11, the demo wallet).

**5. Assumed today:** LND as the first host node.

**6. Merged tentatively, awaiting ruling N:** none yet.

**7. Measurements owed:** D-bigfac-3 (a node restarting in place peaks at about 110 MB, "not measured").

**8. Risks:** memory: the 10 GB slice and the 56 MiB idle bound (#352).

### M7d The public signet binary's tracks (added)

**1. A person can:** find a host without being given an address, join a public lobby safely, use their own chain source or Electrum, run a host with the local web interface, and see 9a's planner as a preview.

**2. DONE-WHEN:** 0.9's done-when item 8: discovery (B9, track D, Nostr); lobby completeness (B11, track L: signed seat receipts and removals, signing modes A to C, understudies, invitation-only lobbies, limits, many strangers at once, proof of control, and the four rule profiles Safety, Standard, Starter and Circle, of which `docs/LOBBY.md` "Profiles" says "All four ship in the first release"); chain sources S2a (Electrum-protocol servers), S2b (the person's own node over RPC, pruned included) and S3 (the one Tor setting) (B12; labels defined in `PLAN.md`'s order, D-slicehomes-9). For S2a, S2b **and the Esplora path** (today's two compared operators), a test shows that one server hiding a used address cannot make the host wallet miss its coin (the single-server scan gap, `docs/SLICES.md` "Chain sources"). On the Esplora path this means the host wallet's scan goes through the comparing backend over two operators, "the same fix the Esplora path needs before mainnet", placed here, before the public signet binary (rev386 M-3, [OPTIONS] D-slicehomes-25); `PLAN.md` M6's host service, full local web interface, and our public host (D-planfix-8, ruling 46); release engineering's verification spec (#40) in place of track R's missing criteria (D-planfix-3); 9a's simulator and planner as a preview (roadmap 4.4 step 2), with 9a's planner compiled out of the public binary as `12-many-factories.md` 9.6 says (D-p9adesign-12 (b)) and a build check that its entry points are absent, and OD-12a to OD-12g answered before 9a's spec is accepted (rulings 114 to 120); **the stuck-funding pieces** (`docs/SLICES.md` "A stuck funding"; `spec/local-api.md` 15.7): the host's "Speed up" call and its preview, by a child only and never a replacement (H16), the no-handle warning in the host's funding preview (today only a log line, `program/wport.c`), and the waiting status for the host (amber, red) and for members (no button), each with a test (D-slicehomes-6); **testnet4 refused** by `--network` in the public binary until a milestone plans and tests it (`program/options.c` accepts it today; D-slicehomes-4); the diagnostic trace DG-2 (#188, #208, #211; owner 2026-12-08: "spec first, two reviews, then build"); proof of work against a Tor flood (README Q12, ruling 48).

**3. Work items:** track D (FAST, `07-discovery.md` "about 17.5" (Q): 17.5 to 22); track L (SAFE, 10 to 20 (E)); S2a, S2b, S3 (SAFE, 10 to 20 (E)); the host service and web interface (FAST, 10 to 20 (E)); #40 to merge (FAST, open, 3 to 6 (E)); 9a's preview (SAFE, "31–42" for the whole of 9a (Q), placed here; M10 carries only its live wiring); DG-2 (#188, #208, #211; FAST, 4 to 8 (E)); README Q12 (SAFE, 2 to 4 (E)); the three rule profiles beyond Standard (SAFE, 1 to 2 (E)); the Speed up call and its child (SAFE, 2 to 4 (E)); the stuck-funding status lines and the warning (FAST, 1 to 2 (E)); testnet4 refused (FAST, 0.5 to 1 (E)); the dedication (`docs/PLAN.md` work list, owner decision 7: About > Dedication, Credits, Licences; one line on the last first-run screen; one line under `gazpacho --version`), built once the owner confirms decision 7 (FAST, 0.5 to 1 (E); rev386 M-5, [OPTIONS] D-slicehomes-26). **92.5 to 152** (87.5 + 1 + 2 + 1 + 0.5 + 0.5 and 142 + 2 + 4 + 2 + 1 + 1).

**4. Owner rulings:** 46 (our public host: public, so a hard stop for that item); 45 (track R's criteria); 48 (Q12); 114 to 120 (OD-12a to OD-12g); D-planfix-7 if the owner wants Windows testers on signet (ruling 90).

**5. Assumed today:** these can run beside M1 to M7a, since they touch other files (roadmap 5), except the lobby's files during 2b.

**6. Merged tentatively, awaiting ruling N:** none yet.

**7. Measurements owed:** none with an id.

**8. Risks:** they are off the critical path today but join it at M7e; start them early.

### M7e The public signet build 0.9

**1. A person can:** download 0.9.x and, on signet, do everything 0.9's done-when lists.

**2. DONE-WHEN:** all nine items of 0.9's done-when (`docs/ROADMAP-1.0.md`), on signet (item 1 needs M7a's Slice 1 run), through the interface (walkthrough) and the local API (automated); every walkthrough written (slice rule 5), S1 to S13 included; the main network still refused (`program/options.c`); M6 given; **no provisional merge in the public binary**; M7f too if ruling 25 is answered "before the public binary".

**3. Work items:** the walkthroughs and the done-when check (FAST, 5 to 10 (E)); the binary built and signed under #40's verification spec.

**4. Owner rulings:** 45 (track R's criteria); 25 (which part of S1 must be in before the first public binary); 72 (whether the invitation-only default of M9 is a condition, D-msplan-10). **A public binary is a hard stop: the owner's final OK.**

**5. Assumed today:** 0.9 holds no renewal, shared leaf, sale or JIT channel (D-planfix-3).

**6. Merged tentatively, awaiting ruling N:** none; nothing provisional in a public build.

**7. Measurements owed:** none new.

**8. Risks:** M7d's tracks, if left late.

### M7f "S1 lands": the rest of the separate signer, S1-B (added)

Added because the roadmap builds S1 in step 2 and ends that step with the gate "S1 lands", and 4b (M10) and 6a (M12) wait for it (`docs/ROADMAP-1.0.md` 4.1, F1, 4.4 step 2; `signer-process.md`: "Slices 4b and 6a wait for it"). The first draft put this work in M14, after the milestones that need it (rev375a H1, rev375b H1).

**1. A person can:** have every passphrase entry and confirmation on the signer's own page, every key in a signer the program cannot read, penalties and receipts built by the signer, and (on a host server) the signer as a separate service.

**2. DONE-WHEN:** S1-B's pieces merged in the note's order (S1-11 first; S1-14 beside it; then S1-10's rest and S1-15; then S1-16; then S1-3; then S1-7's and S1-6's rests; then S1-13 and S1-8); MT-76, MT-77 removed; MT-66 removed for host servers (S1-13), unless the owner defers S1-13 (ruling 25); SP-1 to SP-25 run both ways; the mutants of `signer-process.md` 10.4 killed; no provisional merge left. Gate (a)'s audit phase A covering `signer/` stays in M14.

**3. Work items** (quoted from `signer-process.md` 11.2; A1b moved to M3a)

| Item | Lane | Size |
|---|---|---|
| S1-11 the signer's page | SAFE | 9 to 11 (Q) |
| S1-14 burial proofs | SAFE | 5 to 7 (Q) |
| S1-10's rest | SAFE | 3 to 5 (Q) |
| S1-15 signer-built state blobs and the receipt gate | SAFE | 4 to 6 (Q) |
| S1-16 the host's penalties and receipt gate | SAFE | 4 to 6 (Q) |
| S1-3 the funding wallet | SAFE | 3.5 to 5.5 (Q) |
| S1-6's and S1-7's rests | SAFE | 3 to 4 (Q) |
| S1-13 the separated mode (deferrable past "S1 lands" at the owner's option) | SAFE | 7 to 11 (Q) |
| S1-8 SP-1 to SP-25 both ways, the mutants | SAFE | 4 to 5 (Q) |
| **M7f** | | **42.5 to 60.5** |

**Size check:** the note's 11.2 table gives the whole of S1 as **81 to 114** builder-days (83 to 117 with the solo tree's rows). A1a is done (11 to 15.5), so **70 to 98.5 remain: M3a's 27.5 to 38 plus M7f's 42.5 to 60.5.** The "60 to 83" of the note's draft-4 paragraph is superseded by its own table (D-msplan-17).

**4. Owner rulings:** 25 (what "a separate signer process, before 1.0.0" meant: whether M7f precedes the public binary, and whether S1-13 may follow "S1 lands"). It does not decide whether S1-B precedes 4b: the roadmap already fixes that.

**5. Assumed today:** M7f after M3a, beside M5 to M7e, closed before M10 and M12 start their carried-balance and shared-leaf code. The note's checkpoint for "S1 lands" is 2027-04-10 at the latest (quoted; this plan sets no date). With two builders the note gives about 25 to 35 working days for S1-B plus review rounds; the checkpoint is at risk unless S1-A starts now on two builders and S1-B follows at once.

**6. Merged tentatively, awaiting ruling N:** none yet.

**7. Measurements owed:** none new.

**8. Risks:** S1-B's builders compete with the M1 to M5 spine for the signer's files (M2's CE-2, M3's late ladder). Moved by: ruling 25; the number of builders.

## 12. M8 In-flight host cover and the member's protection screens

**The owner's words** (chat of 2026-12-21/22; they replace the first draft's readings, D-msplan-3):
- **Capped in-flight host cover, F = 20,000, allowance first, in 1.0** (tentative: rulings 50, 51), **with the three-mode "payment without host cover" setting** (#369's Smart, Always, Never; ruling 52, decided) **and per-seat terms the member can check** (ruling 53, decided).
- **The join rule:** the wallet joins only factories whose host covers exits up to a minimum R; later a cover term (ruling 37, decided). Its R part is built in M4; its cover term is built here.
- **A tower status line, actionable alerts and a deadline calendar** (ruling 54, decided). The status line builds on J14 ("Protected by 2 towers", `docs/ux/SLICE-1.5-2-UX.md`) and #353's P-screens; "actionable" means every alert says what the person can do; the calendar builds on `deadline_summary` (E-3, `docs/design-2026-12/COMPATIBILITY.md`, "for both roles") and the owner's Q10 of 2026-12-08 ("Home shows what the app will do by itself, dates first"), and needs a short design note.

**1. A person can:** receive a payment that the host covers up to F, choose what happens to a payment without cover, check each seat's cover terms before joining, see the fee level and every alert with what to do about it, see their towers' state in one line and every deadline on one calendar.

**2. DONE-WHEN**
- [ ] #369's spec pass merged (SAFE, two reviews), numbering the rung message, the leave-decision record and the terms N_s and k_c; F = 20,000 allowance first; #371's AF-1 corrected (B2 in 1.0).
- [ ] Capped cover (B2) built: HH-C1 to HH-C15, HH-S (S1 to S4), HH-W (W1 to W13), HH-O1 to HH-O6, HH-N15, HH-R1 green in CI **before the claim of 0R.6 is published anywhere** (publishing it is public: a hard stop for the owner).
- [ ] Settle-later built.
- [ ] The three-mode setting (Smart default, trimmed payments outside it), with HH-W cases for each mode.
- [ ] The per-seat cover terms checkable by the member, and the join rule's cover term: each check with a refusal test that shows the reason on the join screen.
- [ ] The fee monitor (#368 D-feetime-1, five levels, fail closed) and the actionable alerts (D-feetime-7, -9; TF-1 to TF-17 where #348 is in), each alert with its action; #353's S1 to S8 and S13 spec edits.
- [ ] The tower status line, screens and API (J14; #353 P-screens; towers_down tier, D-uxfee-24).
- [ ] The deadline calendar's design note, screen and API, with a test that every deadline the engines hold appears in it.
- [ ] Owner strings OA-1 to OA-11 (#353) answered (rulings 55 to 65).
- [ ] No provisional merge left.

**3. Work items**

| Item | PR | Lane | Size |
|---|---|---|---|
| #369: the spec pass | #369 (draft 4) | SAFE | 3 to 6 (E) |
| Capped cover B2: "5,000–8,000 lines and 3 PRs + a spec pass, with 3–6 weeks of delay to 1.0 [E]" (quoted from #369 0R.7) | not started (3 PRs) | SAFE | 8.5 to 20 (T: 5,000 to 8,000 lines) |
| Settle-later: "1,700–3,000 lines, 1–2 PRs, and 0–1 week of delay [E]" (quoted) | not started | SAFE | 3 to 7.5 (T) |
| The three-mode setting | not started | SAFE | 2 to 4 (E) |
| The per-seat cover terms and the join rule's cover term | not started | SAFE | 1 to 2 (E) |
| The fee monitor and actionable alerts (#368; the mempool histogram port, D-feetime-2) | #368 (study) | SAFE | 6 to 12 (E) |
| The tower status line | #353 (design) | FAST | 2 to 4 (E) |
| The deadline calendar: design note and build | not started | FAST (SAFE where it drives an action) | 4 to 8 (E) |
| **M8** | | | **29.5 to 63.5** |

The CLAIM-FUTURE host-funded allowance (roadmap 4.6) is superseded by #369's cover F and is not sized (section 25).

**4. Owner rulings:** assumed: 50 (F = 20,000 allowance first), 51 (B2 in 1.0). Decided: 37, 52, 53, 54. Open: 12 (Q-hold, shared with M2), 55 to 65 (OA-1 to OA-11), 107 (the PROPOSED claim allowance, superseded by F).

**5. Assumed today:** S = 1, N_s = 0, k_c = 100 per 4,320 blocks (D-cover10-42); covered payments untrimmed (D-cover10-33); option (iv) without the delay.

**6. Merged tentatively, awaiting ruling N:** none yet; cover pieces merged before rulings 50 and 51 are final are listed here.

**7. Measurements owed:** MP-21; the silent-phone rate (D-cover10-15); signet burn and fail-back counts; per-block fee data; #368's full block fetch (D-feetime-8) before any threshold is set; a baseline for the alerts (section 24).

**8. Risks:** #369 itself says B2 could exceed 6 weeks; its fallback (1.0 without cover) would need an AFTER-1.0 row and the owner's word, because 1.0 is the whole. Moved by: rulings 50 and 51; review rounds (#369 needed six).

**Where M8 sits** (D-msplan-5): after M2 (it builds inside CE-3 and on the rung message) and after M7a (the payments signet run), beside M7b to M7d; it is not a condition of 0.9's done-when, which stays as written.

### M8b Fee-paying towers (added)

**1. A person can:** have a tower that is not the host publish and pay the fee of their payout and claims, so an away member is paid within a day even in a spike.

**2. DONE-WHEN:** #348's FT-0 to FT-9 merged; TF-T1, TF-T2, TF-T6b, TF-T13 green; payout blobs (#348 2.6); tower retention until the output is spent (D-rrec-9); no provisional merge left.

**3. Work items:** #348's spec pass (SAFE, 3 to 6 (E)); FT-0 to FT-9 (SAFE, 12 to 24 (E)). **15 to 30.**

**4. Owner rulings:** 66 (fee-paying towers in 1.0: owner direction 4 of 2026-12-20, "day one, after the payments signet run", as #363 quotes it, against `docs/ROADMAP-1.0.md` 1's "watchtower services (mode D) after 1.0" and #371's AF-32); 67 to 71 (#348's D-towerfee-3, -7, -10, -19, -26); the withheld-release fund (A) only after D-wayout-3's regtest (ruling 108, AF-3).

**5. Assumed today:** fee-paying towers are in 1.0 (D-msplan-6).

**6. Merged tentatively, awaiting ruling N:** none yet.

**7. Measurements owed:** measured tower coverage of away members (#363).

**8. Risks:** #363's R ceiling option D depends on it; without M8b, R's ceiling stays at option B.

## 13. M9 Griefing fixes (after the owner chooses; #370)

**1. A person can:** use a factory that a stranger who has paid nothing cannot cheaply force into on-chain closes or jam.

**2. DONE-WHEN**
- [ ] The owner's choices on #370 recorded (rulings 72 to 76, 78). **Building the fixes waits for them: a hard stop by the owner's rule.**
- [ ] The chosen mitigations built, each with its HH-G case (HH-G1 to HH-G9) registered in `THREAT-MODEL-2.md` 5.2 and green; at least #370's M1 (invitation-only design-2 lobbies until a seat price exists), M12 (trimmed payments exempt from PM-13's forced close, D-grief-12), M3 (a cap on pending incoming payments to unseasoned seats, D-grief-3) and M10 (a per-seat update rate, D-grief-8) if taken.
- [ ] The seat price or up-front joining payment's SAFE lobby pass, if the owner reverses decision 7 (seats free).
- [ ] `grief_model`'s numbers re-run on signet counts.
- [ ] No provisional merge left.

**3. Work items** (#370's mitigation names M1 to M12 are not this plan's milestones)

| Item | PR | Lane | Size |
|---|---|---|---|
| #370: owner packet | #370 (draft) | FAST | 0 to 1 (E) |
| #370's M1, invitation-only lobbies by default | not started | SAFE | 2 to 4 (E) |
| #370's M12, the PM-13 trimmed exemption (in the `payment.md` SAFE pass) | not started | SAFE | 2 to 4 (E) |
| #370's M3, the pending cap (needs M8's fee monitor) | not started | SAFE | 2 to 4 (E) |
| #370's M10, the per-seat update rate | not started | SAFE | 2 to 4 (E) |
| #370's M2, seat price / joining payment (lobby pass) | not started | SAFE | 5 to 10 (E) |
| HH-G1 to HH-G9 | not started | SAFE | 3 to 8 (E) |
| **M9** | | | **16 to 35** |

**4. Owner rulings:** 72 (free seats and invitation-only; #372's D-lspbiz-17 proposes reversing decision 7), 73 (D-grief-12), 74 (D-grief-3), 75 (D-grief-8), 76 (D-grief-5), 78 (the joining fee, D-lspbiz-6); ruling 4 (I-2's patience, D-grief-4).

**5. Assumed today:** seats stay free (decision 7); host write-off off by default (D-grief-2).

**6. Merged tentatively, awaiting ruling N:** none; griefing fixes are not built before the owner's choices.

**7. Measurements owed:** signet stall counts, straggler rates, update rates; the model constants (D-grief-11).

**8. Risks:** if seats stay free and lobbies public, the withholding attack costs the host 2,793 to 194,470 sat per stall at 1 to 100 sat/vB and the attacker nothing (#370); placing the invitation-only default before the public binary (M7e) is proposed (D-msplan-10).

## 14. M10 Renewal (rotation, laddering, fees, fresh payout addresses, leaving early)

**1. A person can:** have their factory renewed into the next one on a fixed cadence, their balance carried over at a stated fee, without going on chain; leave early cooperatively; and be paid out to a fresh address per factory.

**2. DONE-WHEN**
- [ ] 4a's spec accepted (LADDERING PR 1 to 4, `move.md`), written for K ≥ 1 (it may be written from step 2 on, beside M7, roadmap 4.4); and, if the owner takes D-roadmap-3 (ruling 81), `spec/sale.md`, `close.md` and LADDERING for K > 1, the (b′) release and the timed layer's spec (if in) reviewed first.
- [ ] 4a: rotation at zero balance under its guard, with its regtest set.
- [ ] **M7f closed ("S1 lands")** before 4b's carried balances merge (`signer-process.md`: "Slices 4b and 6a wait for it").
- [ ] 4b: carried balances; early leave (b′), re-scoped for the solo slot, and (c2). Under the solo tree the release spends the channel outpoint at b = 0 with nothing in flight (`docs/notes/solo-leaf.md`, the leaf-release row); `01-early-leave.md` 4.3's spend into the leaf kickoff holds only for saved leaf-pair factories (MT-78). (b′)'s spec is written for both (slice audit E4, D-slicehomes-15); the life-cycle notices (kinds 256 to 319) and `force_warning`; F9 fresh payout addresses (two factories' payouts go to two addresses); the move fee (F11, roadmap G9); the observed-hours record (roadmap G1, D-planfix-5).
- [ ] 9a's planner live with renewal (its preview built in M7d).
- [ ] 4b's signet set run; HH cases for renewal (stale tier 2, R5 of #373) written and green.
- [ ] No provisional merge left.

**3. Work items**

| Item | PR | Lane | Size |
|---|---|---|---|
| Specs (4a; the K > 1 specs if ruling 81) | not started (LADDERING-DESIGN draft 2) | SAFE | 10 to 20 (E) |
| BIP 327 `DeterministicSign` in `signer/` ("+6 days, shared with 04") | not started | SAFE | 6 to 7.5 (Q) |
| 4a and 4b, rotation and laddering ("about 71") | not started | SAFE | 71 to 89 (Q) |
| Early leave (b′), (c2) ("about 25") | not started | SAFE | 25 to 31 (Q) |
| Notices and `force_warning` ("about 16") | not started | SAFE/FAST | 16 to 20 (Q) |
| F9 design note and build | not started (not designed) | SAFE | 5 to 10 (E) |
| 9a live wiring (the preview's 31–42 is counted in M7d) | not started | SAFE | 3 to 6 (E) |
| The move fee (F11, roadmap G9) | not started | SAFE | 2 to 4 (E) |
| The observed-hours record (roadmap G1) | not started | SAFE | 2 to 4 (E) |
| **M10** | | | **140 to 191.5** |

**4. Owner rulings:** 79 (the rotation cadence, README Q5), 80 (exit open point 11, Q6), 81 (D-roadmap-3, specify first), 77 (the monthly fee, D-lspbiz-7); key handover stays out until revisited at rotation (Q17 (a)): the owner says whether rotation reopens it.

**5. Assumed today:** a cadence of k ≤ D days as a host term (README's recommendation); LH-1 inert for members who renew (#360 4.4).

**6. Merged tentatively, awaiting ruling N:** none yet.

**7. Measurements owed:** exit rates: "2% stragglers per renewal" is "unsourced; the largest lever" (D-hostecon-3); "65% of the total rests on exit rates nobody has measured" (#372) (section 24).

**8. Risks:** the largest single block of work; rotation's member checks are extended again at M12 if not written for K ≥ 1. Moved by: the cadence answer and M7f.

## 15. M11 Receiving room: JIT channels

**1. A person can:** receive more than their factory's room through an on-chain channel the host opens on demand, credited once buried, folded into their next factory at renewal; the wallet shows it as a rare fallback.

**2. DONE-WHEN:** its slice's regtest set (open, pay into it, fold at rotation, the end-date payout when not folded); every wallet and host supports it and the wallet shows it (owner, 2026-12-17); local multipath across one member's channels if placed here (roadmap G8, ruling 84). MT-71's own row still says "Slice 6a", which is late under the owner's order (JIT before shared leaves): JIT is the first point where a member holds two channels. Until ruling 84, this is the milestone where MT-71 must go (D-slicehomes-13); the channel engine, funding guard, exit engine and tower on a stand-alone channel; no provisional merge left.

**3. Work items:** the F13 spec (SAFE, 5 to 10 (E)); the build ("about 30-45 builder-days [I]", quoted from `13-receiving-room.md`: 30 to 45 (Q)); local multipath (SAFE, 5 to 10 (E)). **40 to 65.**

**4. Owner rulings:** 83 (the JIT price, D-liqplan-4); 84 (local multipath's place, D-roadmap-5); 106 (G15 removed as placed here).

**5. Assumed today:** JIT after renewal, before shared leaves (owner, 2026-12-17; D-roadmap-11); splicing a JIT channel after 1.0 (proposed, D-liqplan-9).

**6. Merged tentatively, awaiting ruling N:** none yet.

**7. Measurements owed:** how often a member's room runs out between renewals (signet).

**8. Risks:** it needs 4b's fold and Slice 5; if either slips, so does M11.

## 16. M12 Shared leaves and liquidity sales (and the timed layer if in)

**1. A person can:** share a leaf with other members and a real spare, see a covered amount, and buy receiving room from the host's stock as a new channel.

**2. DONE-WHEN**
- [ ] **M7f closed** before 6a's code merges.
- [ ] Gate (c) passed before 6a signs any K ≥ 2 tree: OD-40 (I1 + I2 in place of #215's invariant), OD-41 / F-2 (the uncovered frontier), C-1 and C-15 in `spec/sale.md`; RP-11, R-SA-6 and a member refusing credit above its coverage, amounts asserted.
- [ ] 6a: shared leaves on the solo-leaf slot, no sales; a K = 2 close paying each member to the satoshi.
- [ ] 6b: sales; its done-when.
- [ ] If the timed layer is in: gate (b) passed (REAL-PAYOUT question A, with C and D) before any timed leaf is signed; its own done-when.
- [ ] Roadmap G3 (the burn) and G6 (per-member capacities) settled in 6a's spec.
- [ ] **Cut-through and chaining: an OWNER decision, ruling 123** ([UNCLEAR] D-slicehomes-23), answered before 6a's and 6b's specs. The texts disagree: `SLICE-2-PLAN.md` 7.3 and `spec/channel.md` D22 say "never in 1.0.0"; `SLICE-2-PLAN.md` 7.5 says "later in 1.0". If the owner keeps 7.3, 7.5's line is corrected and the deferral is recorded where the register's rules put it; if the owner takes 7.5, the work is specified and sized here, beside the timed layer it needs (`02-liquidity-sales.md` C-11, feature 3). This plan decides neither (rev386 M-4).
- [ ] No provisional merge left.

**3. Work items:** the 6a and 6b specs (SAFE, 8 to 16 (E)); 6a and 6b ("about 68 builder-days for 02" (Q): 68 to 85); the timed layer if in ("about 64" (Q): 64 to 80). **76 to 101; 140 to 181 with the timed layer.**

**4. Owner rulings:** 85, 86 (gate (c): OD-40, OD-41); 87 (the timed layer in or out; assumed out, OD-4 of 2026-12-14); 88 (gate (b), if in); 89 (the sale price, README Q9); 123 (cut-through and chaining, D-slicehomes-23).

**5. Assumed today:** one leaf slot holds either kind, fixed at creation (#309; D-roadmap-10); the timed layer out of 1.0 (OD-4, taken tentatively 2026-12-14), which the roadmap recommends in.

**6. Merged tentatively, awaiting ruling N:** none yet.

**7. Measurements owed:** whether the stock runs short between renewals (signet; it decides the timed layer).

**8. Risks:** the exit and payment engines' one-channel-per-member assumption (MT-57, MT-71) reopens here; SIGNING-64's counts are redone for K > 1 (MT-61). Moved by: ruling 87.

## 17. M13 Many factories, 64 members on signet, the host side of phone wake-up, the screens and the usability test

**1. A person can:** hold factories with several hosts, with a standing rule that moves their balance out of an ending factory before its end; join a 64-member factory; have a host that will wake their phone when a phone client exists; and use finished, tested screens.

**2. DONE-WHEN:** 9b's signet run (paths across hosts, roadmap G11); Slice 7's signet run at 64 members, lifting the interim maximum (MT-62); the host's wake-up registrations served (Slice 7); the UI/UX review pass (16f) done, with #8's and #14's concepts settled; a usability test with people outside the project, its findings filed and the blocking ones fixed; no provisional merge left.

**3. Work items:** 9b ("34-48" (Q); SAFE); 64 members (`05-member-cap.md` "about 21 (+5.5 for 127)" (quoted), of which some is merged in 2b; SAFE, 10 to 20 (E)); phone wake-up, host side ("about 10 (27 with a phone)" (Q): 10 to 12.5; FAST/SAFE); the screens (#8, #14; FAST, 15 to 30 (E)); the usability test (FAST, 5 to 10 (E)). **74 to 120.5.**

**4. Owner rulings:** 82 (where 9b sits, D-planfix-4); 103 (G11, a member moved to another host's factory, in 9b). Assumed: desktop first (OD-5, taken tentatively 2026-12-14).

**5. Assumed today:** the 127-member stage and the phone client after 1.0.

**6. Merged tentatively, awaiting ruling N:** none yet.

**7. Measurements owed:** memory and signing time at 64 members on signet (EXP-11's held-set size).

**8. Risks:** 64-member signing within the build server's memory slice; the usability test may send screens back.

## 18. M14 Release

**1. A person can:** download a reproducible, signed, audited 1.0 and use it on the main network with a host that has had legal advice.

**2. DONE-WHEN**
- [ ] **Gate (a):** M3a and M7f closed (S1-A, S1-B); audit phase A covering `signer/`.
- [ ] `docs/full-scope/11-release.md` 5.3, RG1 to RG20: the outside audit (two phases), reproducible builds (pinned image, then Guix), signed builds (the OpenPGP quorum of #40), the update policy and the security-fix promise (ruling 95), the bug bounty, legal advice before anyone hosts on the main network, the watch-interval disclosure (which also answers `SLICE-2-PLAN.md` 7.4's CONFLICT 25, superscalar.win's monthly liveness, rev386 L-8) and a default tower, tower operations.
- [ ] D on the main network (ruling 2) and `C_EXT_MAX` (ruling 3) decided; the floor for terms other than 33 days (ruling 11).
- [ ] The G17 soak; native Windows if placed here (ruling 90); MT-80 on other platforms.
- [ ] Chain source S2c (compact block filters) as the default private light mode (`docs/SLICES.md` "Chain sources"); the TLV number for `channel_factory_identifier` (roadmap G13, which said "now") reserved in the next `spec/messages.md` pass and checked here under the compatibility rules (rev386 L-3, L-8).
- [ ] **Version 3 (TRUC) funding reconsidered** (`docs/SLICES.md` "A stuck funding", "Version 3"; `spec/safety-rule.md` H16): a TRUC funding with a P2A, against today's host-keyed handle on a version-2 funding, decided and recorded (ruling 121). If it is taken: a SAFE spec pass and its build, with AF-29 (members bumping through a keyless anchor) read again (D-slicehomes-7).
- [ ] **testnet4 decided** before the main network: planned and tested as a second test network, or kept refused, and recorded (D-slicehomes-4).
- [ ] The diagnostic trace's default turned OFF for main-network release builds (the DG-2 launch note).
- [ ] Every HH case and gap-table row due "before mainnet" (22 rows; HH-4 in full and HH-6's live estimates by name) or "before release" (8 rows) green.
- [ ] The final gap-hunt reviews (mainnet; the end of 1.0).
- [ ] **No provisional merge in the release build.**
- [ ] The owner's switch to the main network (ruling 97). **Real money: a hard stop.**

**3. Work items:** the release requirements ("about 92 to 102" (Q): 92 to 102; SAFE/FAST); native Windows (FAST, 10 to 20 (E)); TRUC funding reconsidered (SAFE, 1 to 2 (E); a build, if taken, is sized then). **103 to 124.** The auditor's own time and the fixes it finds are in no figure. S1's rest moved to M7f.

**4. Owner rulings:** 2, 3, 11, 90 to 97: the main-network D and `C_EXT_MAX`; native Windows; the audit request and budget (OD-9) and its scope and dates (OD-34), which have a long lead time and should be asked early; the release manager and builders (OD-7); a second maintainer (OD-8); the security-fix promise (D-331-7); legal advice; the main-network switch. Confirmations, rows since 2026-12-23: splicing inside a factory out (D-roadmap-6, ruling 102) and PTLCs after 1.0 (roadmap G12, ruling 104); TRUC funding (ruling 121).

**5. Assumed today:** an outside auditor is available when M13 ends (ruling 91 decides it).

**6. Merged tentatively, awaiting ruling N:** none; nothing provisional in a release build.

**7. Measurements owed:** EXP-13 (before the regtest gate, M5); the release benchmark of #40.

**8. Risks:** audit findings in code audited once already (rotation's K > 1 extensions); the auditor's calendar, which this plan cannot estimate.

## 19. How far we get on assumptions, and when we are blocked

The owner asked: how far can we get on assumptions, and when are we blocked. **The owner's working mode** (2026-12-07, 2026-12-08): build it, run it and test it first; build forward, review alongside; SAFE pieces merge provisionally behind the test-build switch, and the milestone gate holds. **The owner's hard stops** (2026-12-22): the owner's final OK; anything public or with real money; building griefing fixes.

Three states, per milestone:
- **A, proceeds on assumptions:** built, merged and closed on DECIDED or ASSUMED rulings.
- **T, needs tentative merges:** the code is built and merged behind the test-build switch, listed "merged tentatively, awaiting ruling N"; the milestone **closes** only when ruling N is given.
- **H, hard stop:** past the point named, nothing proceeds without the owner.

| Milestone | State | What proceeds | Where it stops, and on what |
|---|---|---|---|
| M1 | T | everything | closing: ruling 4 (I-2's patience) |
| M2 | T | everything, on rulings 7, 8 (assumed), 9, 10 (decided), option (iv) | closing: rulings 5, 6 (A8/A9, needed for HH-12 green), 12 (Q-hold) |
| M2a | T | everything, on ruling 13 (assumed) | closing: rulings 14, 109 to 111; the coordinator's O-1 |
| **M3** | spec A; **code stops** | #360 and #374 as a tentative spec | **building the code: rulings 15 to 24** (assumed for the spec only). Not one of the owner's three hard-stop kinds, but **the first stop on the path to M5**, so it is asked first |
| M3a | A | everything | — (ruling 26 only moves A1b) |
| M4 | T | everything, on ruling 28 (R, assumed), 36, 37 (decided) | closing: rulings 29 to 35, 122 |
| M5 | T | the full regtest run in test builds (regtest holds no real money) | closing: rulings 38, 39 (owner actions on CI settings), 105, 112 ([CRITICAL]: MT-72 before the lift) |
| **M6** | **H** | the owner packet | **the owner's final OK (ruling 40): the first hard stop** |
| M7a | runs A; close after M6 | the signet runs on test builds, on assumptions (ruling 41, decided) | starting: a signet machine (the coordinator) and coins (ruling 43); closing: M6, ruling 42 (the cap), 27, 49 |
| M7b | T | everything, on OD-33's default | closing: rulings 44, 113 |
| M7c | T | everything | closing: ruling 47 |
| M7d | A; H for one item | every track | **our public host on signet (ruling 46): public**; closing: rulings 114 to 120 |
| M7e | **H** | the walkthroughs and the binary's build | **publishing 0.9 (public): M6, rulings 25, 45, 72** |
| M7f | A | everything (S1-B) | closing: ruling 25 only if S1-13 is deferred |
| M8 | T; H for one item | everything, on rulings 50, 51 (assumed) | closing: rulings 12, 55 to 65, 107; **publishing the cover claim of 0R.6 (public)** |
| M8b | T | spec and build, on ruling 66 (direction 4) | closing: rulings 66 to 71, 108 |
| **M9** | **H** | the owner packet | **building griefing fixes: rulings 72 to 76, 78** |
| M10 | T | specs now; code after M7e and M7f | closing: rulings 77, 79 to 81 |
| M11 | T | everything | closing: rulings 83, 84, 106 |
| M12 | T | specs now; code after M10 and M7f | closing: rulings 85 to 89 (gate (c); gate (b) if the timed layer is in) |
| M13 | T | everything | closing: rulings 82, 103 |
| **M14** | **H** | the release track from today | **the main network (real money): rulings 2, 3, 90 to 97, 102, 104, 121, legal advice, the audit, the switch** |

**In short:** on today's decided and assumed answers the work can be **built and merged** through M2, M2a, M3a, M4 and M5's regtest run, and the M7d tracks, M7f and the specs of M10 to M13 can run beside them. **The first stop on the path is M3's code**, which waits for LH-1's ten rulings (assumed for the spec only); because M3 sits before M5 (D-msplan-7), M5 cannot close without them. **The first hard stop is M6**, the owner's final OK; the first signet run does not wait for it (ruling 41), but M7a's close, the public build 0.9 (M7e) and everything after it do. Griefing fixes (M9) wait for the owner's choices whenever they are reached.

## 20. What the ranges depend on, and the calendar ranges

**What moves every range:**
- **Server capacity.** One spot machine; every build at most -j3 through the heavy runner, only while the one-minute load is under 6, inside a 10 GB memory slice; it may be stopped at any time. Heavy runs (full mutation, long fuzzing, full valgrind, regtest suites) are on GitHub's runners, whose queue is the other limit (`docs/notes/ci.md`).
- **Reviews and fix rounds:** about one to two job-days per SAFE builder-day (0.1).
- **The weekly usage limit** of the builder and reviewer jobs: about 5 useful days in 7.
- **Owner answers:** section 22; a milestone cannot close behind an OPEN ruling. Owner waiting time is in no range below.
- **Exit rates, unmeasured.** Host costs, R, cover sizing and griefing exposure all rest on them (#372; D-hostecon-3).
- **Signet time.** SN-4 and the 0.9 runs need factories to reach their end dates; LH-1's S_host needs MP-8.
- **Shared files.** The channel engine, the signer, the tower, the journal and `exit_engine.c` are touched by M2, M2a, M3, M3a, M4, M7b and M7f; only 2 or 3 SAFE streams can run at once without colliding (section 21).

**How builder-days become weeks.** One stream on the spine (one builder at a time on the same files, with its reviews and fix rounds) has delivered between about 1.5 and 3 builder-days of estimate per calendar day: A1a's 11 to 15.5 landed in about three to four calendar days (#316, #329), while #354, #360 and #369 needed 4 to 6 rounds over a week or more. Weeks = builder-days ÷ (1.5 to 3) × 7/5 for the weekly limit.

**M5.** The spine to M5 is M1 → M2 → M3 → M4's late-host part → M5: about **80 to 166 builder-days** (M1 1.5 to 4; M2 21.5 to 46.5; M3 25 to 51; M4's part that needs M3 about 4 to 8; M5 28 to 56, which was 25 to 50 before the slice audit added R1 to R8's scripts; G14's 0.5 is off the spine, outside the order under ruling 105). That is about 5 to 22 weeks of spine time (80 ÷ 3 × 7/5 = 37 days; 166 ÷ 1.5 × 7/5 = 155 days), plus one to two weeks for seven green nights after the last fix. M2a (61.5 to 121), M3a (27.5 to 38) and M4's rest (with the host reserve and H-4's wiring) run beside the spine on two more streams and fit inside it. **M5: about 6 to 24 weeks from today** (6 to 23 before the slice audit), plus the owner's time to give LH-1's ten rulings for the code (M3 cannot start its code before them) and the rulings that close M1, M2 and M4.

**The first signet run with balances (M7a, test builds).** It needs: M5 closed (the build that held balances on regtest, on LH-1's commitment format); SL2-E2, SL2-E3 and the signet drivers (built beside M5); every provisional merge in the build fully reviewed (second reviews, mutants, attacker runs; one to two weeks, mostly beside M5); a signet machine named by the coordinator (none runs here); enough signet coins (ruling 43); D = 144 (decided). It does not need M6 (ruling 41). **First signet run: starts about 7 to 27 weeks from today** (7 to 26 before the slice audit); M7a closes no sooner than two runs of at least one factory term each after that, and after M6. A zero-balance re-run of Slice 1.5's set on design 2 can start earlier, once M4 has merged.

**Beside the reviewers' independent estimates:**

| Span | This plan (build only) | rev375a | rev375b |
|---|---|---|---|
| M1 to M5, builder-days | **203 to 392.5** (180 to 349 before the slice audit; + 23 / + 43.5 for M2a, M4 and M5, G14 included) | 110 to 230 (fix rounds included) | 205 to 415 (build only) |
| M1 to M5, calendar | **about 6 to 24 weeks** | about 8 to 16 weeks | about 6 to 20 weeks |
| M1 to M7a, builder-days | **220 to 429.5** (194 to 380; + 26 / + 49.5 with M7a's) | 130 to 275 | 215 to 440 |
| M1 to M7a, calendar | **first run starts about 7 to 27 weeks; M7a closes at least two factory terms later** | about 12 to 24 weeks | about 9 to 28 weeks |
| To 1.0, builder-days | **909.5 to 1,469** (973.5 to 1,549 with the timed layer; 857 to 1,391 and 921 to 1,471 before the slice audit's + 52.5 / + 78, fix round 1 included) | 780 to 1,375 plausible, plus S1-B and 9a | about 850 to 1,500 |
| To 1.0, calendar | not estimated: the auditor's calendar is unknown | well over a year at 6 jobs | not estimated |

The three M5 ranges overlap from 8 to 16 weeks; this plan's wider range comes from counting LH-1's code on the spine at its full size (rulings 18 and 19 can make it large) and from the slower fix-round pace of #354 and #369.

## 21. The critical path

**What must close first, what can run beside it, and which files are shared:**

| Milestone | Needs closed first | Can run in parallel with | Shares files with (serialize) |
|---|---|---|---|
| M1 | — | M2a's B0 items, M3's spec, M3a, M4, M7d | M2 (channel, signer) |
| M2 | M1 (#354's CE-1 and CE-4) | M2a, M3a, M4, M7d | **M3** (channel engine, signer purposes, tower blob); M2a (journal, tower) |
| M2a | M1 for B0-17; M2's G3 for blob acknowledgements | M2, M3, M3a, M4 | M2 (tower, journal); M3a (`program/keys.c`, storage) |
| M3 | M1 (CE-1); M2 on the shared files; **LH-1's rulings for the code** | M2a, M3a, M4's rest | **M2** (same files) |
| M3a | — | everything up to M5 | M2a (keys, storage); M2 and M3 (signer purposes) |
| M4 | M3 for the late-host timing only | M2, M2a, M3, M3a | M7b (`exit_engine.c`) |
| M5 | M1, M2, M2a, M3, M3a, M4 | M7d, M7f | — |
| M6 | M5 | M7a's runs, M7d, M7f | — |
| M7a | M5 for the runs; M6 to close | M6, M7c's build, M7d, M7f | — |
| M7b | M4 to build; M7a (SN-5) to close | M7c, M7d, M7f, M8, M8b, M9 | M4 (`exit_engine.c`) |
| M7c | M5 | M7b, M7d, M7f, M8 | lobby files with track L |
| M7d | — | everything up to M7e | lobby files with M7c (2b) |
| M7e | M6, M7a, M7b, M7c, M7d (M7f if ruling 25 says so) | M8, M8b, M9 | — |
| M7f | M3a | M5 to M7e, M8 | signer files with M2, M3 |
| M8 | M2; M7a | M7b to M7f, M9 | channel engine with M2 |
| M8b | M7a | M7b to M7f, M8 | tower |
| M9 | the owner's choices; M8's fee monitor for #370's M3 | M7b to M7f, M8 | lobby |
| M10 | M7e; **M7f**; the cadence answer | M14's release track | — |
| M11 | M10 (4b), M7c | M12's specs | — |
| M12 | M10; **M7f**; gate (c); gate (b) if the timed layer is in | M13's 9b, M14 | — |
| M13 | M10, M12 (6a for 64 members), M7c | M14 | — |
| M14 | all of the above for its gate; its release track runs from today | — | — |

**In one line:** **M1 → M2 → M3 → M4's late-host part → M5 → M7a's runs, with M6 → M7e (0.9) → M10 → M11 → M12 → M13 → M14**; **M3a → M7f ("S1 lands") must close before M10's 4b and M12's 6a**. Beside the path: M2a, M3a, M4's rest, M7b, M7c, M7d and M14's release track from today; M8, M8b and M9 after M7a, off the 0.9 path.

**Why M2 and M3 are serial:** M2 (CE-2, CE-3, T-1 to T-3, J-1) and M3 (the late leaf on the commitment, the late ladder in the signer, late blobs on the tower, the payment caps) both rewrite `core/channel`, the signer's purposes and the tower blob. The first draft drew them in parallel; they are not. The longest chain is therefore M1 → M2 → M3 → M5, about 15 to 25 SAFE pull requests in series.

**The cheapest ways to shorten it:** LH-1's ten rulings for the code first (they gate M3's code and so M5); then rulings 5, 6 and 12, which close M2; and two builders on S1-A now, so M7f is ready before M10.

## 22. Every owner ruling: DECIDED, ASSUMED, OPEN

**Counting rule** (D-msplan-14): one row per question put to the owner; a ruling of several questions has a row per question; coordinator-only items are not counted. **DECIDED:** the owner answered (2026-12-21/22 chat answers are recorded here; they are not in the repository). **ASSUMED:** taken on a recommended or tentative answer the owner authorised as an assumption; it must be confirmed by M6 or the milestone named. **OPEN:** no answer and no authorised assumption. "Blocks" is the first milestone that cannot close without it; **B** marks rulings that stop building, not only closing.

| # | Ruling | Where it is asked | Status | Blocks |
|---|---|---|---|---|
| 1 | D on signet | D-claim1-1; D-lh1spec-13 | **DECIDED** 144 (owner, 2026-12-21/22) | — |
| 2 | D on the main network, 144 or 288 | D-claim1-1; AF-7 | OPEN | M14 |
| 3 | `C_EXT_MAX` raised or kept at 288 (matters only at D = 288) | D-claim1-10; D-claim2-2 | OPEN | M14 |
| 4 | The host's patience on real factories under I-2, 153 → 15 blocks | D-claim2-7; D-grief-4 | OPEN | M1 |
| 5 | The payment-rescue limit (P-4): closed by claim safety and no refusals | D-roadmap-12; D-msplan-8 | OPEN (confirm) | M2 |
| 6 | A8 against A9 (HH-12's rows 9 and 10) | D-norefuse-14; D-hostile2-3 | OPEN | M2 |
| 7 | The one-of-two-towers cap | #359 Q1; D-norefuse-24 | **ASSUMED** at the recommended option (owner, 2026-12-22) | M6 (confirm) |
| 8 | Towers down | D-norefuse-4 | **ASSUMED** at the recommended option (owner, 2026-12-22) | M6 (confirm) |
| 9 | Automatic pre-signed spends | #359 Q5; D-norefuse-26; D-presign-12 | **DECIDED**: a labelled exception, each family registered (owner, 2026-12-21/22) | — |
| 10 | The protected floor for the 33-day factory | #359; #355 | **DECIDED** 50,000, fixed (owner, 2026-12-21/22) | — |
| 11 | Whether 50,000 holds for terms other than 33 days (#355 offered 78,000 or 134,000 for 31 to 90 days) | D-claimfloor-13 | OPEN | M14 (any other term offered) |
| 12 | Q-hold: the hold with a way out, the delay after MP-21 | D-cover10-38, -40, -48, -49 | OPEN | M2 |
| 13 | Keys for one lobby only, reading (b) | D-lobbykeys-1 | **ASSUMED** (taken tentatively 2026-12-14) | M6 (confirm) |
| 14 | The restore gap scan's place | D-planfix-6 | OPEN | M2a |
| 15 | LH-1 ruling 1: a late host loses its balance (option 3 withdraws M3) | #360 section 9; D-lh1spec-1; D-towerfee-15 | **ASSUMED for the spec only**; OPEN for the code | M3 **B** |
| 16 | LH-1 ruling 2: a payer above the bound | #360 section 9 | **ASSUMED for the spec only** | M3 **B** |
| 17 | LH-1 ruling 3: the last late step | #360 section 9 | **ASSUMED for the spec only** | M3 **B** |
| 18 | LH-1 ruling 4: height-stepped steps (a labelled exception under ruling 9's rule) | #360 section 9 | **ASSUMED for the spec only** | M3 **B** |
| 19 | LH-1 ruling 5: a second live host signer as a MUST | #360 section 9 | **ASSUMED for the spec only** | M3 **B** |
| 20 | LH-1 ruling 6: the fee-budget floor | #360 section 9 | **ASSUMED for the spec only** | M3 **B** |
| 21 | LH-1 ruling 7: #368's level 3 | #360 section 9 | **ASSUMED for the spec only** | M3 **B** |
| 22 | LH-1 ruling 8: CN-D4 (b), the commitment's bytes | #360 section 9 | **ASSUMED for the spec only** | M3 **B** |
| 23 | LH-1 ruling 9: the C12 exception (labelled, under ruling 9's rule) | #360 section 9 | **ASSUMED for the spec only** | M3 **B** |
| 24 | LH-1 ruling 10: late blobs on the default tower | #360 section 9 | **ASSUMED for the spec only** | M3 **B** |
| 25 | What "a separate signer process, before 1.0.0" meant: M7f before the public binary; S1-13 after "S1 lands" | D-roadmap-13; `signer-process.md` | OPEN | M7e (only if "before the public binary"); M7f |
| 26 | May the first test-build balances come before A1b (the B9-3 host proposal condition) | D-signerspec-23 | OPEN | M5 (until answered, A1b is in M3a) |
| 27 | What S1-A means for signet balances | D-signerspec-10 | OPEN | M7a |
| 28 | R: term 32's default and ceiling | #363 D-rrec-1, -2 | **ASSUMED** at the recommended option (owner, 2026-12-22) | M6 (confirm) |
| 29 | (b) against (b′) | #363 | OPEN | M4 |
| 30 | #350 Q1: the presets other than Normal (Normal 10% / 10,000 decided 2026-12-21) | D-solo4-2, -5 | OPEN | M4 |
| 31 | #350 Q2: the 10,000 absolute cap binding before Normal | D-solo4-9 | OPEN | M4 |
| 32 | #350 Q3: one server reporting a hold | D-solo4-3 | OPEN | M4 |
| 33 | #350 Q4: the host's commitment with b not told | D-solo4-8 | OPEN | M4 |
| 34 | #350 Q5: one raise or many (the automatic total against rebroadcast children) | D-solospec-13 | OPEN | M4 |
| 35 | No automatic outbidding of a hold (to re-read under ruling 9's rule) | D-feestudy-6 | OPEN | M4 |
| 36 | Payout posting by towers | D-presign-3; `DESIGN-2-BUILD.md` 5.3 question 3 | **DECIDED**: ON by default (owner, 2026-12-21/22) | — |
| 37 | The join rule | owner, 2026-12-21/22 | **DECIDED**: the wallet joins only factories whose host covers exits up to a minimum R; later a cover term | — |
| 38 | The regtest suite as a required check (an owner action) | D-planfix-9 | OPEN | M5 |
| 39 | The code-owners setting, or a ruleset-required workflow (an owner action) | D-hostile2-14 | OPEN | M5 |
| 40 | Gate (d), the owner's final OK for design 2 | `docs/ROADMAP-1.0.md` 6.4; D-roadmap-7 | OPEN | M6 **B (hard stop)** |
| 41 | A signet run on test builds | owner, 2026-12-21/22 | **DECIDED**: allowed on assumptions; the final OK is the owner's | — |
| 42 | The signet cap condition, (i), (ii) or (iii) | `docs/SLICE-2-PLAN.md` 0 | OPEN | M7a |
| 43 | More signet coins | OD-17 (owner decisions of 2026-12-14: "need the owner, no safe default") | OPEN | M7a **B** at scale |
| 44 | OD-33, the held set after an old host backup | `docs/SLICE-3-PLAN.md` 8 | OPEN | M7b |
| 45 | Track R's binary criteria | D-planfix-3 | OPEN | M7e |
| 46 | Our public host on signet | D-planfix-8 | OPEN | M7d **B (public)** |
| 47 | The demo wallet | README Q11 | OPEN | M7c |
| 48 | Proof of work against a Tor flood | README Q12 | OPEN | M7d |
| 49 | A design freeze until Slice 2 is on signet (proposed by the coordinator 2026-12-17, not answered) | owner decisions of 2026-12-17 | OPEN | M7a |
| 50 | Q11: capped in-flight host cover F = 20,000, allowance first | #369; D-cover10-35 | **ASSUMED** (owner, tentative, 2026-12-21/22) | M8 (confirm) |
| 51 | B2 in 1.0 (#371's AF-1 to change) | D-presign-18 | **ASSUMED** in (owner, tentative, 2026-12-21/22) | M8 (confirm) |
| 52 | Q-setting: the three-mode "payment without host cover" setting | D-cover10-43 | **DECIDED** (owner, 2026-12-21/22) | — |
| 53 | Per-seat cover terms the member can check | D-cover10-42 | **DECIDED** (owner, 2026-12-21/22) | — |
| 54 | A tower status line, actionable alerts and a deadline calendar in 1.0 | owner, 2026-12-21/22 | **DECIDED** | — |
| 55 to 65 | Owner strings OA-1 to OA-11, one row each | #353 | OPEN (11 rows) | M8 |
| 66 | Fee-paying towers in 1.0 (direction 4) against "mode D after 1.0" | D-towerfee-21; D-after10-3 | OPEN | M8b |
| 67 to 71 | #348's D-towerfee-3, -7, -10, -19, -26, one row each | #348 | OPEN (5 rows) | M8b |
| 72 | Free seats and invitation-only lobbies; the reversal of decision 7 | D-grief-1; D-lspbiz-17 | OPEN | M9 **B (griefing fixes)** |
| 73 | Trimmed payments exempt from PM-13 | D-grief-12 | OPEN | M9 **B** |
| 74 | A cap on pending payments to unseasoned seats | D-grief-3 | OPEN | M9 **B** |
| 75 | A per-seat update rate | D-grief-8 | OPEN | M9 **B** |
| 76 | The exit fee inside the host's commitment for 1.0 or later | D-grief-5 | OPEN | M9 **B** |
| 77 | The monthly fee | D-lspbiz-7 | OPEN | M10 |
| 78 | The joining fee | D-lspbiz-6 | OPEN | M9 |
| 79 | The rotation cadence | README Q5 | OPEN | M10 |
| 80 | Exit open point 11 | README Q6 | OPEN | M10 |
| 81 | Specify the whole once, before 4a's spec | D-roadmap-3 | OPEN | M10 |
| 82 | Where 9b sits (also the slice audit's (B) and E6) | D-planfix-4 | OPEN | M13 |
| 83 | The JIT price | D-liqplan-4 | OPEN | M11 |
| 84 | Local multipath's place | D-roadmap-5 | OPEN | M11 |
| 85 | Gate (c): OD-40 | `docs/ROADMAP-1.0.md` 6.3 | OPEN | M12 |
| 86 | Gate (c): OD-41 | `docs/ROADMAP-1.0.md` 6.3 | OPEN | M12 |
| 87 | The timed layer in or out of 1.0 | D-roadmap-4; OD-4 | **ASSUMED** out (taken tentatively 2026-12-14) | M12 (confirm) |
| 88 | Gate (b), REAL-PAYOUT A, C, D (only if the timed layer is in) | `docs/ROADMAP-1.0.md` 6.2 | OPEN | M12 if in |
| 89 | The sale price | README Q9 | OPEN | M12 |
| 90 | Native Windows' place (and macOS, OD-18) (also the slice audit's (B)) | D-planfix-7; OD-18 | OPEN | M14 |
| 91 | The audit request and budget | OD-9 | OPEN | M14 (long lead: ask early) |
| 92 | The audit's scope and dates | OD-34 | OPEN | M14 (long lead) |
| 93 | The release manager and builders | OD-7 | OPEN | M14 |
| 94 | A second maintainer | OD-8 | OPEN | M14 |
| 95 | May a security fix override a person's setting or skip the notice | D-331-7 | OPEN | M14 |
| 96 | Legal advice before anyone hosts on the main network | `11-release.md` 5.3 | OPEN | M14 **B (real money)** |
| 97 | The switch to the main network | `docs/ROADMAP-1.0.md` | OPEN | M14 **B (real money)** |
| 98 | Everything deferred goes in `docs/AFTER-1.0.md` | owner, 2026-12-22 | **DECIDED** | — |
| 99 | A measurement plan | owner, 2026-12-22 | **DECIDED** (section 24) | — |
| 100 | Desktop first | Q16 (a); OD-5 | **ASSUMED** (taken tentatively 2026-12-14) | M13 (confirm) |
| 101 | Swap-out through an outside service in 1.0 (roadmap G10; also the slice audit's (B)) | OD-11; roadmap G10 | **ASSUMED** (taken tentatively 2026-12-14) | M7c (confirm) |
| 102 | Roadmap G2: splicing inside a factory out of 1.0 (AF-66; a confirmation, counted since 2026-12-23) | D-roadmap-6 | OPEN | M14 |
| 103 | Roadmap G11: moving a member to another host's factory, placed in 9b | `docs/ROADMAP-1.0.md` 3 | OPEN | M13 |
| 104 | Roadmap G12: PTLCs after 1.0 (AF-64; a confirmation, counted since 2026-12-23) | `docs/ROADMAP-1.0.md` 3 | OPEN | M14 |
| 105 | Roadmap G14: `docs/TESTING.md` out of date ("No regtest", its Part 1), fixed by a FAST docs pull request outside the order | `docs/ROADMAP-1.0.md` 3; `SLICE-1.5-PLAN.md` 4 | OPEN | M5 |
| 106 | Roadmap G15: other ways to get receiving room, removed from "placed nowhere" as placed by F13 (JIT) | `docs/ROADMAP-1.0.md` 3 | OPEN | M11 |
| 107 | The PROPOSED host-funded claim allowance (roadmap 4.6): superseded by #369's capped cover F (rulings 50, 51) | `docs/ROADMAP-1.0.md` 4.6; D-claimfuture-5 to -9 | OPEN (confirm superseded) | M8 |
| 108 | The PROPOSED withheld-release fund (A): after the fee-paying tower, not in 1.0 (AF-3) | `docs/ROADMAP-1.0.md` 4.6; D-claimfuture-2 to -4 | OPEN | M8b |
| 109 | BUG-10 at Medium, fixed before balances | register row 163; `THREAT-MODEL-2.md` B-17 | OPEN (confirm) | M2a |
| 110 | The restore rules' independent review before balances, or left to the outside audit ([CRITICAL] D-slicehomes-2) | register row 165 | OPEN | M2a |
| 111 | The poisoned-host marker (SL2-B6d) built before balances, not "later (Slice 3)" | register row 114; D-slicehomes-2 | OPEN (confirm) | M2a |
| 112 | MT-72's order: the host program's wiring of H-4 before M5 lifts `UNPROTECTED_MAX` in test builds, or the test-build lift exempt ([CRITICAL] D-slicehomes-12) | MT-72; `SLICE-3-PLAN.md` 7.1 | OPEN | M5 **B** |
| 113 | Row 184: the host publishes and pays for a requested close | D-s3spec-12; `SLICE-3-PLAN.md` 8 | OPEN | M7b |
| 114 to 120 | OD-12a to OD-12g (9a's open owner decisions: splicing and on-demand channels; stack limits; a rule's confirmation expiry; moves to another host by default; the spread rule's default; STK-1; the planner's last resort under design 2), one row each | `docs/full-scope/12-many-factories.md` 9 | OPEN (7 rows) | M7d (9a's spec) |
| 121 | Version 3 (TRUC) funding with a P2A, or the host-keyed handle kept | `docs/SLICES.md` "A stuck funding"; `safety-rule.md` H16 | OPEN | M14 |
| 122 | The opt-in host reserve's size under the solo tree: C_leaf or C_factory | D-solospec-6; D-sololeaf-5 | OPEN | M4 |
| 123 | Cut-through and chaining: the two texts disagree. `SLICE-2-PLAN.md` 7.3 (with `spec/channel.md` D22, rows 116 and 124, owner decision 9): "kept for 1.0.0 — code: never in 1.0.0". `SLICE-2-PLAN.md` 7.5: "cut-through and chaining (later in 1.0)". Not decided here ([UNCLEAR] D-slicehomes-23) | `SLICE-2-PLAN.md` 7.3, 7.5; `channel.md` D22 | OPEN | M12 (before its specs) |

**Count: 123 rows. 11 DECIDED** (1, 9, 10, 36, 37, 41, 52, 53, 54, 98, 99). **19 ASSUMED** (7, 8, 13, 15 to 24, 28, 50, 51, 87, 100, 101), of which LH-1's ten (15 to 24) are assumed for the spec only and still stop M3's code. **93 OPEN** (every other row; 71 before the slice audit added rows 102 to 122, all OPEN; row 123 added by fix round 1). Decided parts inside open rows (the Normal preset in row 30) are not counted separately. Confirmation not counted: key handover at rotation (M10). Splicing out and PTLCs after 1.0 are rows 102 and 104 since 2026-12-23, so that no item of the slice audit's (B) rests only on a roadmap proposal.

### 22.1 The rulings on the path to M5, to ask first

1. **LH-1's rulings 15 to 24 for the code** (assumed for the spec only): ruling 15 first (does M3 exist), then 19 (the second signer as a MUST, the largest build driver), 20 (the climb floor), 22 (CN-D4 (b), the commitment bytes M5 runs on), 18 and 23 (confirm as labelled exceptions under ruling 9).
2. **Ruling 6**, A8 against A9: HH-12 cannot turn green without it.
3. **Ruling 12**, Q-hold: it shapes CE-3, the largest M2 item.
4. **Ruling 4**, I-2's patience on real factories.
5. **Rulings 29 to 35**: (b) against (b′) and #350's five questions, which close M4.
6. **Ruling 26**, whether the first balances may come before A1b.
7. **Ruling 5**, P-4 confirmed as closed.
8. **Rulings 38 and 39**, the owner's CI settings, needed for M5's required check.
9. **Ruling 112** [CRITICAL], MT-72's order against M5's lift; then **rulings 109 to 111** (BUG-10, the restore review, the marker) and **122** (the host reserve's size), which close M2a and M4.

Then, off the M5 path but with long leads: 43 (signet coins), 42 (the signet cap), 91 and 92 (the audit).

## 23. Rules for not skipping ahead

1. **A milestone CLOSES only when its DONE-WHEN is met and reviewed, and its owner rulings are given.** Every box ticked on merged code; the reviews its lane needs recorded (FAST: one; SAFE: two, mutants of the changed lines, valgrind, both sanitizers); every ruling it lists DECIDED, or ASSUMED where the owner allowed the assumption for that milestone (for example ruling 41, the signet run). "Partly" is not closed (D-planfix-13).
2. **Build forward, review alongside (owner, 2026-12-08): tentative merges are allowed.** Code may merge before its milestone closes and before the ruling it rests on, **behind the test-build switch and its fail-closed locks** (S-A, `cc->design2 = 0`, `UNPROTECTED_MAX`, S-B, S-C, the signer's purpose-table refusals, no K ≥ 2 tree signed, no timed leaf signed): a SAFE piece after its outcome tests, green CI and one independent read with no High, labelled provisional. **Each such merge is listed in its milestone as "merged tentatively, awaiting ruling N"** (part 6 of each milestone). **Only the change that removes or loosens a lock waits** for the milestone that owns the lock. Gates are passed by code merged behind the locks, so the rule is not circular. Studies and specs for M10 to M13 may be written now (roadmap 4.3). One exception by the owner's own limit: LH-1's code (M3) waits for rulings 15 to 24, because the owner assumed them for the spec only.
3. **Nothing provisional reaches signet, an outside build or real value.** Before a signet run, a public binary or the main network, every provisional SAFE merge in that build has its second review, mutants of the changed lines and attacker runs recorded, and its findings fixed (each a failing test first). M5, M6, M7a, M7e and M14 carry this line.
4. **Every deferral goes in `docs/AFTER-1.0.md`** (owner, 2026-12-22; #371 creates it), in the same pull request, with the owner's word where the owner placed it. 1.0 is the whole of SuperScalar, so a deferral of a 1.0 feature needs the owner.
5. **A failing hostile case is never loosened to pass.** An expected-red case turns green only in the pull request that lands its last feature (checklist 38).
6. **Nothing is called done because it is on a branch.** Status is read from `main`.
7. **Each milestone closes by a docs pull request** that ticks its DONE-WHEN with links to the merged pull requests and recorded reviews, clears or carries its "merged tentatively" list, replaces its sizes with what it actually took, and refreshes this file against `main` and the open pull requests. The coordinator merges it; a reviewer can check every tick.
8. **The slice rules carry over** (`docs/SLICES.md`, rules 1 to 5; carried 2026-12-23 by the slice audit, so that the rules have a checkable home): a milestone a person can use ends in a run through the interface (rule 1: M7a, M7e); no milestone grows a parallel path, so a second way to do the same thing is refused in review (rule 2); tests are added in the pull request of the feature that needs them (rule 3, with checklist 38's hostile-first rule); a walkthrough is written for each milestone that ends in a run (rule 4: M7a's Slice 1 run, M7e's every walkthrough); limits stay listed in `docs/MILESTONE-TEMPORARY.md` (rule 5).

## 24. The measurement plan

The owner asked for a measurement plan (ruling 99). Every number a default rests on is either measured here or marked ASSUMED until it is. Each row names where it is measured, the milestone that owes it and what it sets.

| Measurement | Where | Owed by | What it sets |
|---|---|---|---|
| MP-1 to MP-7, MP-9 to MP-12 (LH-1: sweep weights, the cliff with a reorg of B − 1, the stall, the own copy near E, the withheld partial signature, a host outage of S_host − 16 blocks, record 24's bounds, the parked balance, forced paths missing the hard deadline, the host's cap) | regtest | M3 (and their regtest halves in M5) | S_host, D_late, the fee-budget floor |
| MP-8 (restart-to-sweep, tower publish and failover latency, an outage drill) | signet | M7a | S_host's final size |
| MP-21 (HH-W10 to HH-W13 on multi-node regtest, two Core versions) | regtest | M2, M5 | whether the hold's delay may be added |
| #359's release rates (7.55% / 6.23% against 1.87% / 2.37%) | regtest | M2 | the release gates' cost |
| PSM-M1 to PSM-M7 (#373) | regtest | M2 | the pre-signing schedules |
| The live routing run (D-claim1-9) | signet, against LDK, LND, Core Lightning, Eclair, Phoenix | M7a | I-1's bounds |
| EXP-3 (block delays) | signet | M2a (regtest model), M7a | B and A in every deadline |
| EXP-5, EXP-6 | regtest | M5 | `THREAT-MODEL-2.md` 6 |
| EXP-7 (v3 packages relayed at 0.1 sat/vB) | signet | M7a | the ladder's lowest rung |
| EXP-12 (payout posting's trigger set) | regtest | M4 | towers posting payouts (ruling 36) |
| EXP-13 (the build server's bitcoind provenance) | build server | M5 | the regtest gate |
| #363's backtest on signet payouts; tower coverage of away members | signet | M4, M8b | R's default and ceiling (ruling 28) |
| The silent-phone rate (D-cover10-15) | signet | M8 | F and cover sizing |
| Burn and fail-back counts (D-cover10-31, -32, -34, -42); per-block fee data (D-cover10-29, -36, -39); #368's full block fetch (D-feetime-8); an alert baseline (D-feetime-7) | signet | M8 | the fee monitor's thresholds; the alerts |
| Exit rates: stragglers per renewal (D-hostecon-3; #372) | signet | M10 | host costs, R, cover sizing, griefing exposure |
| Stall counts, straggler rates, update rates; `grief_model` constants (D-grief-11) | signet | M9 | the griefing mitigations |
| A node restarting in place, about 110 MB (D-bigfac-3) | regtest | M7c | the 2b node caps |
| How often a member's room runs out between renewals | signet | M11 | JIT's place |
| Whether the stock runs short between renewals | signet | M12 | the timed layer (ruling 87) |
| Memory and signing time at 64 members (EXP-11's held-set size) | signet | M13 | the member maximum |
| S1-5's process measurement (`signer-process.md` 4.3) | build server | M3a | the signer process's limits |
| The release benchmark (#40) | GitHub's runners | M14 | the release gate |
| **The plan's own sizes against what each milestone took** | the closing PR (rule 7) | every milestone | this file's ranges |

## 25. Deferrals: `docs/AFTER-1.0.md`

The owner (2026-12-22): everything deferred goes in `docs/AFTER-1.0.md`. #371 creates it (not yet on `main`); until it merges, this table lists the rows owed, citing #371's row where it has one.

| Item | Placed by | AF row |
|---|---|---|
| The 127-member stage, the phone client, the discovery overlay, built-in Tor, covenant backends | owner (`docs/ROADMAP-1.0.md` 1) | in #371 |
| Watchtower services (mode D) beyond fee-paying towers | ROADMAP 1; conflicts with D-towerfee-21 (ruling 66) | AF-32 (#371) |
| N, cover beyond B2 | #369 D-cover10-8 | owed |
| The hooked twin | D-wayout-3 | owed |
| #370's M9, an exit fee inside the host's commitment | D-grief-5 (ruling 76) | owed |
| #370's M7, endorsement and upfront fees | D-grief-6 | owed |
| Tower copies for the restore way out | D-cover10-47 | owed |
| Splicing a JIT channel (proposed) | D-liqplan-9 | owed |
| Splicing inside a factory (proposed out) | D-roadmap-6 | owed |
| PTLCs (proposed) | roadmap G12 | owed |
| The assisted account closure | OD-11 | owed |
| A built-in swap (the outside service is in 1.0) | OD-11; roadmap G10 | owed |
| Key handover (until revisited at rotation) | Q17 (a) | owed |
| The timed layer (assumed out, ruling 87) | D-roadmap-4; OD-4 | AF-62 (#371) |
| Local multipath, if placed after 1.0 | D-roadmap-5 | AF-63 (#371) |
| D = 288, revisited after I-2 | D-after10-11 | AF-7 (#371) |
| The CLAIM-FUTURE host-funded allowance | superseded by #369's cover F (M8) | owed (as superseded) |
| B2 out of 1.0 | **withdrawn**: the owner put B2 in 1.0 (ruling 51); #371's AF-1 must change | AF-1 (#371), to correct |

## 26. Decisions (D-msplan-n)

- **D-msplan-1 [OPTIONS] Added milestones keep the brief's numbers.** — position: the brief lists M1 to M14 and asks for any roadmap milestone it misses; P-5's rest, P-6, Slice 3, Slices 2b and 5, the public binary's tracks, "S1 lands" and fee-paying towers have none — options: renumber everything; insert lettered milestones (M2a, M3a, M7a to M7f, M8b) — choice: lettered, so the owner's and coordinator's names M1 to M14 stay valid — revisit if the coordinator wants a flat list.
- **D-msplan-2 [UNCLEAR] "Finish end-date design 2 and exit engine part 2."** — position: neither phrase is written in the repository or the pull requests — options: (a) B9b's rest, B9c, B9d, G43 and roadmap G4 for the first, and solo-4 part 2 (#350's owed list) for the second; (b) Slice 3's exit work for the second — choice: (a), since #350 calls its owed wiring "part 2" and "needs R" fits `gz_xso_r_term` not wired into T1 (D-solo4-6), while Slice 3 does not depend on R; both reviewers agreed — revisit when the coordinator confirms.
- **D-msplan-3 [OPTIONS] "The join rule", "tower status" and "the deadline calendar".** — position: fix round 1 replaces the first draft's readings with the owner's own words of 2026-12-21/22 (rulings 37, 54) — options: the owner's words alone; the owner's words built on the nearest existing texts (J14, #353's P-screens, `deadline_summary` E-3, Q10) — choice: the latter, with the join rule split between M4 (minimum R) and M8 (the cover term) and a design note owed for the calendar — revisit when the calendar's note is reviewed.
- **D-msplan-4 [OPTIONS] Size unit.** — position: the first draft defined the unit two incompatible ways (both reviewers, M1) — options: build only, with reviews and fix rounds as a separate factor; fix rounds inside the unit — choice: build only (section 0.1), the unit of `docs/full-scope/` and `signer-process.md` 11.2, so quoted and own figures use one rule; the review factor is stated once (one to two job-days per SAFE builder-day) and used only in section 20 — revisit when closed milestones give real figures (rule 7).
- **D-msplan-5 [OPTIONS] M8's place against 0.9.** — options: (a) a condition of 0.9; (b) after M7a, beside M7b to M7d, not a condition of 0.9 — choice: (b): 0.9's done-when has no cover, and changing it is the owner's; the owner's decision to put cover in 1.0 (ruling 51) does not put it in 0.9 — revisit if the owner wants cover on the public signet build.
- **D-msplan-6 [OPTIONS] Fee-paying towers in 1.0.** — position: owner direction 4 (2026-12-20, as #363 quotes it) against ROADMAP 1 and #371's AF-32 — options: in 1.0 (M8b); after 1.0 — choice: in 1.0, following the owner's newest direction; ruling 66 for confirmation — revisit at the owner's answer.
- **D-msplan-7 [OPTIONS] LH-1 before the full regtest run.** — options: before M5 (P-8); before M6 (P-9, as D-towerfee-15 asks); after 0.9 — choice: before M5, because LH-1 changes the commitment's bytes and saved channels are not migrated (D-lh1spec-14), so the balance run must use the format signet will carry; the cost is that M5 waits for rulings 15 to 24 — revisit if the owner takes ruling 15 option 3 (M3 then closes as withdrawn) or prefers an earlier first signet run on today's format.
- **D-msplan-8 [UNCLEAR] P-4 and B0-17.** — position: the payment-rescue decision is still open in ROADMAP 4.2, while the claim-safety pieces and #359 answer its substance — options: treat P-4 as closed by M1 and M2; keep it open — choice: closed by M1 and M2 once the owner confirms (ruling 5) — revisit at that answer.
- **D-msplan-9 [OPTIONS] Where signet runs happen.** — position: the project's rules forbid signet runs on the build server; the owner allows a signet run on test builds on assumptions (ruling 41) — options: another machine chosen by the coordinator; GitHub runners — choice: left to the coordinator; M7a's sizes exclude the runs' elapsed time, and the first-run range in section 20 assumes a machine is named by the time M5 closes — revisit when the coordinator names the place.
- **D-msplan-10 [OPTIONS] Invitation-only lobbies before the public signet binary.** — position: #370's M1 is cheap and matters once strangers can join — options: a condition of M7e; with the rest of M9 — choice: proposed as a condition of M7e, for the owner (ruling 72) — revisit at the owner's answer on #370.
- **D-msplan-11 [OPTIONS] Specify first (D-roadmap-3) inside M10.** — options: the K > 1 specs before 4a's spec is accepted; each spec with its slice — choice: shown as a DONE-WHEN line conditional on the owner's answer (ruling 81); M10's spec row covers both — revisit at that answer.
- **D-msplan-12 [UNCLEAR] 0.9's binary criteria.** — position: track R is not in the repository (D-planfix-3) — options: wait; use #40 — choice: #40 stands in, as the roadmap says — revisit when track R is written.
- **D-msplan-13 [OPTIONS] The gap-hunt reviews.** — position: checklist 40 names balances, the signet run, mainnet and the end of 1.0 — choice: M5, M7a and M14 (two at M14) — revisit if the owner wants one per lettered milestone.
- **D-msplan-14 [OPTIONS] How rulings are counted.** — position: the first draft counted LH-1's ten as ten but #350's five, OA-1 to OA-11, #348's five and the two fees as one each (rev375a M2) — options: per decision id; per question put to the owner — choice: per question, everywhere, with coordinator-only items left out; 101 rows — revisit if the coordinator keeps the register differently.
- **D-msplan-15 [UNCLEAR] Sizes for work with no estimate anywhere** (LH-1, the release gates, the balance gate's rest, design 2's finish, the screens) — options: leave blank; give this plan's ranges — choice: this plan's ranges, marked (E), build only, judged against the nearest quoted or traced piece (0.1); the first draft's widening for fix rounds is removed — revisit at each milestone close (rule 7).
- **D-msplan-16 [UNCLEAR] Where MT-70 (A1b) goes.** — position: the roadmap's P-6 removes MT-70; `signer-process.md` (fix round 2) moves A1b to S1-B with cooperative closes refused until it merges, but its own note says the balance gate's B9-3 item keeps balances at zero until MT-70 is removed — options: A1b in M7f (S1-B) and ask the owner to move B9-3 (D-signerspec-23); A1b in M3a, before M5 — choice: A1b in M3a, so M5 does not wait on an owner answer; ruling 26 can move it back — revisit at ruling 26.
- **D-msplan-17 [UNCLEAR] S1's size.** — position: the brief cites 60 to 83 builder-days for S1; that is the note's draft-4 re-estimate, which its own 11.2 table supersedes with 81 to 114 (83 to 117 with the solo tree's rows) — options: 60 to 83; the 11.2 table — choice: the 11.2 table, piece by piece: 70 to 98.5 remain after A1a (M3a 27.5 to 38, M7f 42.5 to 60.5) — revisit if the note is re-estimated.
- **D-msplan-18 [OPTIONS] The first signet run before M6.** — position: the roadmap orders P-9 (gate (d)) before P-10; the owner now allows a signet run on test builds on assumptions (ruling 41) — options: keep P-9 first; run on test builds after M5 and close M7a after M6 — choice: the latter, with every provisional merge in the run's build fully reviewed first (rule 3) and the runs repeated if M6 changes a rule — revisit if the owner wants gate (d) first.
- **D-msplan-19 [OPTIONS] The calendar conversion.** — position: the brief asks for one honest calendar range with no dates — options: the reviewers' throughput models; one spine stream at 1.5 to 3 estimated builder-days per calendar day with 5 useful days in 7 — choice: the latter, calibrated on A1a (#316, #329) at the fast end and on #354 and #369 at the slow end, giving M5 at about 6 to 23 weeks and the first signet run at about 7 to 26 weeks, owner waiting time excluded — revisit at M2's close with the real pace.
- **D-fixaf-2 [OPTIONS] Where the claim delay term lands.** — position: D-354-9 defers D as a channel term with a per-network floor "to the D-as-a-term PR after claim-gates"; CLAIM-SAFETY 6.6 and 9.2 list a `claim_delay` term in `terms.md` (not yet written) as part of the claim-safety design, so it is 1.0 work, and no milestone held it — options: (a) M4, beside R's term 32 and its per-network range, after B9c; (b) M2, beside CE-5; (c) M14, beside ruling 2; (d) an AF row tagged [CRITICAL], awaiting the owner — choice: (a): B9c (M4) is what carries the channel's terms from the factory, so the term has nowhere to come from in M2 without pulling B9c into it, and M2's list is #359's gates; M4 closes before M5, so the term and its floor are in the build that first holds balances (test builds) and in the format the first signet run carries, as D-msplan-7 argues for LH-1; M14 is after M5 and M7a, so balances and signet runs would rest on an unsigned program setting with no floor, and M14 only decides the main-network value; an AF row would defer what no source takes out of 1.0. The item waits for M2's close (claim-gates) as D-354-9 says; it is beside the spine, so the calendar ranges of section 20 do not move — revisit if the coordinator or the owner moves it, or takes it out of 1.0 (then (d)).
- **D-fixaf-3 [UNCLEAR] The claim delay's floor on signet.** — position: CLAIM-SAFETY 9.5 proposes D = 36 on signet; ruling 1 decided D = 144 on signet as the value, not as a floor; D-claim1-13 keeps 36 as the floor on every network until the owner picks — options: floor 36 on signet (the value 144 by default); floor 144 on signet — choice: none here; the item's spec pass settles it, two reviews — revisit in that spec pass. **Settled 2026-12-29 by D-cdelay-1 (`docs/notes/d2-open.md` 15): 144 on signet, for the owner to confirm.**

### 26.1 Decisions of M1's docs pull request (D-m1close-n)

- **D-m1close-1 [CRITICAL] M1 is not closed.** Position: #354 and #361 are merged, and three DONE-WHEN lines hold. Three do not: (a) the CI regtests, (b) the decoder's lock-program mutants in CI, (c) no provisional merge left. Ruling 4 is OPEN. Options: (1) tick (a) and (b) on the build-server runs recorded in the pull-request bodies, or on CI's skipped runs; (2) leave them unticked and list what is owed. Choice: (2). The line says "in CI on the merged head"; a skipped test is not green; and rule 6 reads status from `main`. Revisit when section 3's owed items 1 to 5 are done; a second docs pull request then closes M1. (Later on 2026-12-23: (a) and (b) are met by two CI runs on the merged head and ticked, D-m1close-9; (c) and ruling 4 stand.)
- **D-m1close-2 [UNCLEAR] Where the owed review records go.** Position: both pull requests are merged, and their bodies belong to their authors. Options: edit the merged bodies; a follow-up pull request per piece; this file. Choice: left to the coordinator; section 3 names each missing record. Revisit at the coordinator's answer.
- **D-m1close-3 [OPTIONS] How "what it took" is measured.** Options: elapsed time; commit timelines, at about half a builder-day per job session; 0.1's line rule. Choice: the timelines for the two steps this plan sized (it sized only what remained on 2026-12-22). For the whole of M1, the elapsed time, commits, rounds and the line trace are given as data for section 24. Revisit at M2's close, with more data.
- **D-m1close-4 [UNCLEAR] "Attacker runs" in the provisional-merge line.** Position: section 1 and rule 3 name them, but nothing defines them. Options: the pull request's own hostile ctests count; a separate recorded attacker pass is needed. Choice: a separate pass, since HH-16 and HH-16e are already among M1's own tests. Revisit at the owner's answer to the coordinator's recommendation.
- **D-m1close-5 [OPTIONS] Section 0's totals.** Options: keep the totals of 2026-12-22; recompute them with M1's 1 to 2 still owed. Choice: recompute, with the old values stated beside the new ones. Section 20's calendar ranges are left as they are. Revisit at the next full refresh.
- **D-m1close-6 [UNCLEAR] What this pull request leaves stale.** Position: the brief limits the changes to M1, section 2 and section 0, so the following are left for the next full refresh: section 25, which still says `docs/AFTER-1.0.md` is "not yet on `main`" although #371 has merged; and the header line's "Docs only, 2026-12-22 (job msplan ...)". Choice: left. Revisit at the next refresh.
- **D-m1close-7 [UNCLEAR] Merge dates.** Position: GitHub records both merges on 2026-12-23 UTC (#354 at 00:38, #361 at 04:25); the merge commits' own dates are 2026-12-22 23:15 and 2026-12-23 03:01, the times each was queued. Choice: GitHub's merge times in UTC. Revisit never.
- **D-m1close-8 [DEVIATION] Opened as a draft.** Choice: draft; the coordinator marks it ready. Revisit at the coordinator's word.
- **D-m1close-9 [OPTIONS] Ticking the CI lines on two runs at one head.** Position: the regtest line names nine tests; the dispatched deep-checks run (51253603752) covers the three node regtests and both HH-16 ctests, and the merge-queue run (51233707684) the other four, both at `8961ccf3`. The mutant line names three lists; run 51253631648 covers all 82 entries, and the memory checks are in the merge-queue runs. Options: tick on CI runs at the merged head taken together; wait for one run with everything. Choice: tick: each named item passed in CI at `8961ccf3`, each run's head and conclusion read on GitHub, and a skipped test was counted for nothing. Revisit if the coordinator asks for a single run.
- **D-m1close-10 [UNCLEAR] The `ci-change-reviewed` status on `5a780be5`.** Position: the coordinator's record says it was set on #354's final head; GitHub shows no status there, and none was needed: #354's diff touches no guarded path, and the label check on `5a780be5` and in the merge queue reports "allowed". The check "re-run the CI-change review check" on `89c497f7` is the status workflow fired by #361's status on `d3b03f3d` (02:55 UTC), not #354's. Choice: record "none needed, none set" as verified, and correct the coordinator's record. Revisit never.
- **D-m1close-11 [OPTIONS] The totals after merging #379.** Position: #379 added 2 to 4 to M4 and to section 0's and section 20's totals; this pull request took 0.5 and 2 off them for M1. Options: recompute both changes in section 0; also change section 20's table. Choice: section 0 carries both (855 + 2 − 0.5 = 856.5, 1,387 + 4 − 2 = 1,389; 919 + 2 − 0.5 = 920.5, 1,467 + 4 − 2 = 1,469; M1 to M5 178 + 2 − 0.5 = 179.5, 345 + 4 − 2 = 347); section 20 keeps #379's values, as it kept the old ones before (D-m1close-5), so it differs from section 0 by M1's 0.5 and 2. The totals are carried by difference; summed by rows the table gives 856 to 1,390 (920 to 1,470), an offset inherited from #375's totals, for the next full refresh. Revisit at the next full refresh.
- **D-m1close-12 [UNCLEAR] Citing review records that are not on GitHub.** Position: the merge re-checks of #354 (rev354h-a, rev354h-b) and #361 (rev361h-b and its re-check of `d3b03f3d`) are in the reviewers' own records, not in any pull-request body; rule 7 asks for links to recorded reviews, and no server path may go in the repository. Options: name the review and its verdict, marked verified; copy the reviews in; leave them out. Choice: the name and verdict, with where each is kept said in words; the missing ones are marked as the coordinator's record. Revisit with D-m1close-2.
- **D-m1close-13 [UNCLEAR] #361's ASan figure.** Position: the coordinator's record says gcc ASan+UBSan had "no reports" on `d3b03f3d`; #361's body gives 118 of 119 with 0 reports, the slow `test_payment_slots_1000` timing out at -O0 and passing in CI's shape, and gives the full ctest on `925a0fef`. Choice: the body's words, which are what can be checked. Revisit never.

### 26.2 Decisions of the slice-audit pull request (D-slicehomes-n)

- **D-slicehomes-1 [OPTIONS] Slice 1 is "partly met", and its missing run goes in M7a.** Position: `docs/ROADMAP-1.0.md` section 1.1 item 1 and B1 said "(met)". On `main` there are only the two command-line signet runs (`integration.md` 6 and 8) and a browser test that stops at the ready check with no chain. Options: (a) put the run in M7a, beside the first signet runs; (b) put it in M7e, with every walkthrough. Choice: (a). The run holds no balance and needs only a signet machine and the interface, both of which M7a already needs. `integration.md` 8 has named it the next milestone since 2026-12-01. Every later run forms a factory first, so the proof of forming one goes first, and in M7e it would be the last thing checked before a public binary. The claim is not softened: until the run passes, 0.9's item 1 is not met. Revisit when the coordinator names the signet machine.
- **D-slicehomes-2 [OPTIONS][CRITICAL] BUG-10, the restore review and the poisoned-host marker go in M2a, before balances.** Position: register rows 163 and 165 say "before Slice 2" and are owner-to-confirm. Row 114 says "code: later (Slice 3)". The audit proposes M2a. Options: (a) all three in M2a, before M5's balances; (b) the restore review left to the outside audit in M14, which takes a safety review out from before balances, so the owner must decide it; (c) the marker in M7b, with Slice 3. Choice: (a), the earlier and safer option, awaiting the owner on rulings 109 to 111. A vanished spend only logged, unreviewed restore rules and a host that can be rejoined after a breach all matter as soon as a balance exists. Revisit at the owner's answers.
- **D-slicehomes-3 [OPTIONS] The opt-in host reserve goes in M4, not M5.** Position: the audit proposes M5 because "it has no code". The channel engine's L2a check and record 34 are on `main`; the setting, `join` record 10, the host's refusal and the join screen are not. Options: M2a, with B0-3 as `SLICES.md` placed it; M4; M5. Choice: M4. Its size waits on the solo tree's D-solospec-6 (ruling 122), which M4's solo-tree work settles. It changes the join screen and join-time refusals, beside M4's minimum-R join rule. M4 closes before M5, so the first build that holds balances has it. M5 holds runs, not features. Revisit at ruling 122.
- **D-slicehomes-4 [OPTIONS] testnet4: refused in the public binary, decided before mainnet.** Position: `--network testnet4` is accepted (`program/options.c`), and no milestone tests it. Options: (a) an AF row that refuses it until it is planned; (b) M7d refuses it in the public signet binary and M14 decides it; (c) leave it accepted. Choice: (b). A public binary should not accept a network nothing tests. Option (a) could not be written: AF-85 is held by the open #378, and the register allows no gap. Testnet4 is not a 1.0 feature, so this needs no owner row. Revisit if a milestone plans testnet4 runs.
- **D-slicehomes-5 [OPTIONS] The re-import of #508 is withdrawn, and the compare already exists.** Position: the owner's rule of 2026-12-10 is that we never import or copy code from #508 or #512, and Gazpacho builds its own design-2 payouts (`DESIGN-2-BUILD.md` 2.4a). #508 is compiled only into test targets, as the oracle our payouts are checked against (`tests/oracle/`, #221), and M4's G43 uses it. Options: an M7a work item for a compare; a recorded withdrawal. Choice: a recorded withdrawal (`docs/AFTER-1.0.md` 8; M4's G4 line takes over `spec/exit.md` open point 40's dead trigger). The compare is the merged oracle. Revisit if #508 changes upstream; then the oracle is re-pinned.
- **D-slicehomes-6 [OPTIONS] The stuck-funding pieces go in M7d, not M7e.** These are the Speed up call, the host's and members' status lines, and the no-handle warning, which today is only a log line. Options: M7a; M7d; M7e (the audit's proposal). Choice: M7d. They are host and web-interface features, the track that feeds M7e. M7e holds only the walkthroughs and the done-when check, and M7d runs from today, which is earlier. Revisit if the signet runs need them sooner.
- **D-slicehomes-7 [OPTIONS] Version 3 (TRUC) funding is reconsidered as an M14 line** (ruling 121). Options: M14; an AF row. Choice: M14, because `SLICES.md` and `safety-rule.md` H16 both say "before mainnet". Revisit at the ruling.
- **D-slicehomes-8 [UNCLEAR] The audit's (A10) is half wrong.** P5 is built (`program/api_recover.c`, ctest `program_recover_api`), and `SLICE-1.5-PLAN.md` 6.4 puts only R1 and R2 in the required set. Choice: R1 and R2 go in M5, and P5 is dropped from the item. Revisit never.
- **D-slicehomes-9 [OPTIONS] Where S2a and S2b are defined.** Options: `PLAN.md` "Chain sources"; this plan (M7d) and the roadmap (B12). Choice: the latter. This pull request edits only the plan, the roadmap, the register and the stale lines the audit names. The labels follow `PLAN.md`'s order (S2a Electrum, S2b own node, S2c filters; S3 the Tor setting from "Privacy"). Revisit at `PLAN.md`'s next pass.
- **D-slicehomes-10 [OPTIONS] Signing-64's pieces 4 to 10 recounted from its own figures.** Position: M7c gave "8 to 16" for "2b's rest", while `SIGNING-64.md` 12 gives about 33 to 34 for the whole. Options: carry 33 to 34 whole; subtract the merged pieces 1 to 3 by 05's rows. Choice: subtract, with each named figure put on its piece (M7c), giving 24.5 to 25.5 (Q) for pieces 4 to 10. Piece 5's "list constants" figure is counted whole, so the remainder is not undercounted. Section 0's total becomes 906 to 1,462.5, with the arithmetic there. Revisit when piece 4 merges and its time is known (rule 7).
- **D-slicehomes-11 [OPTIONS] Journal compaction is split between M2a and M7c.** Options: all of it before balances; the first part before balances and the rest before the bigger factories. Choice: pieces 3 to 7, 11 and 12 go in M2a (compaction, start-up memory, the penalty file and the tower store, which every balance writes to). Pieces 13, 14, 9 and 10 go in M7c, because the note projects the 64-member host from them. M2a's old row of 6 to 12 is split 4 to 8 and 2 to 4, so the sum is unchanged, and M7c adds 3 to 6 (E). Revisit at the note's two reviews.
- **D-slicehomes-12 [OPTIONS][CRITICAL] MT-72's order against M5's lift (E2).** Position: MT-72 must go "before any member balance above `UNPROTECTED_MAX`", but M5 lifts that value in test builds while S3-4's wiring sat in M7b, after M5. Options: (a) build 7.1's wiring of H-4 in M4, before M5; (b) the owner rules that the regtest test-build lift is exempt and MT-72 goes before M7a's signet balances; (c) amend MT-72's row. Option (c) changes a register condition, which this pull request does not do. Choice: (a), the safer and earlier option, awaiting the owner on ruling 112. It is 1 to 2 (E), moved out of M7b. It serializes after M4's solo-4 part 2 on `exit_force.c`, beside the spine, so the calendar does not move. Revisit at ruling 112.
- **D-slicehomes-13 [OPTIONS] MT-71 (E1) is a real choice.** It is already ruling 84. MT-71's "Slice 6a" is late under the owner's order, so M11 is named as the point where MT-71 must go unless ruling 84 says otherwise. MT's own row is left for its next pass, since this pull request does not edit `docs/MILESTONE-TEMPORARY.md`. Revisit at ruling 84.
- **D-slicehomes-14 [OPTIONS] AF-54 is 1.0 work, not a deferral (E8).** The audit's E8 is real only in that AF-54 sat in the register as if deferred, while M5 already holds it. Choice: AF-54 says so and retires when the check is required, as the register's rule says. Revisit never.
- **D-slicehomes-15 [UNCLEAR] (b′) under the solo tree (E4).** M10's line follows `docs/notes/solo-leaf.md`, whose leaf-release row has the release spend the channel outpoint. `01-early-leave.md` 4.3 is the leaf-pair form (MT-78). (b′)'s spec, still to be written, settles it. Revisit at that spec.
- **D-slicehomes-16 [OPTIONS] M2a now lists all eleven unnumbered gate conditions (E9),** each with the milestone that closes it, instead of four. Revisit never.
- **D-slicehomes-17 [OPTIONS] The (B) items as rulings.** Options: one row per (B) item; rows only for the items with none. Choice: new rows 102 to 108. G10, D-planfix-4 and D-planfix-7 already had rows (101, 82, 90), which are annotated. Splicing out and PTLCs become counted rows. The allowance and the fund get a row each, because they are two questions. Revisit if the coordinator keeps the register differently.
- **D-slicehomes-18 [UNCLEAR] Sizes for the slice items that had none** (BUG-10, the marker, CN-OP-14, SL2-B8 and SL2-C3c, the responders, SL2-E1a and SL2-E1b, SL2-A7, the host reserve, R1 to R8, the Slice 1 harness, the stuck-funding pieces, the profiles, testnet4, TRUC). Choice: this plan's (E) ranges, judged against the nearest sized piece (0.1). SL2-A5b to A5g use `SLICE-2-PLAN.md`'s "each half a day" (Q). The restore review is a reviewer's pass, outside the unit. Revisit at each milestone's close.
- **D-slicehomes-19 [DEVIATION] Opened as a draft.** The brief says "ready for review", but the project's rules allow draft pull requests only. Choice: draft; the coordinator marks it ready. Revisit at the coordinator's word.
- **D-slicehomes-20 [UNCLEAR] Section 20's totals are updated this time.** D-m1close-5 and -11 left section 20 behind section 0. The brief asks for every total the edits change, so section 20 carries the same deltas on its own base (it still differs from section 0 by M1's 0.5 and 2, as D-m1close-11 records). D-msplan-19's figures are left as the record of that decision. Revisit at the next full refresh.
- **D-slicehomes-21 [UNCLEAR] The lane.** The brief calls this a FAST docs job and this file's header says "SAFE lane, docs only". Choice: FAST for this pull request, as briefed, since it changes no rule, amount, bound or check. The two [CRITICAL] placements are proposals for the owner, not rules. Revisit if the coordinator wants SAFE's two reviews. **Fix round 1 (rev386 L-9):** the review notes the two [CRITICAL] placements and this file's SAFE header, and the rule is "when unsure, the SAFE lane". The pull request now states SAFE (docs only) and asks for a second review; mutants, valgrind and the sanitizers have no code to run on.
- **D-slicehomes-22 [OPTIONS] MT-72's test in M4 drives the member from the regtest driver (rev386 M-1).** Position: 7.1's done-when needs a member that sends and resends `close_request` (K-H1), which is S3-3, in M7b. Options: (a) move S3-3's send and resend into M4 and re-size both; (b) let the regtest driver play the member in M4, and run K-H1's resend again with the member program in M7b. Choice: (b). It keeps the host's wiring before M5's lift, which is what MT-72 needs, without pulling member-side SAFE work forward or changing sizes. Revisit if ruling 112 exempts the test-build lift.
- **D-slicehomes-23 [UNCLEAR] Cut-through and chaining (rev386 M-4).** Position: `SLICE-2-PLAN.md` 7.3 and `spec/channel.md` D22 say "never in 1.0.0"; `SLICE-2-PLAN.md` 7.5 says "later in 1.0". Options: (a) never in 1.0.0, recorded as a deferral; (b) later in 1.0, specified and sized in M12. Choice: none. It is the owner's (ruling 123), homed in M12 before its specs, and 7.5's line carries a note pointing here. Nothing is added to `docs/AFTER-1.0.md`, whose text does not defer it today. Revisit at ruling 123.
- **D-slicehomes-24 [OPTIONS] The demo wallet (README Q11) ships as M7e's build (rev386 L-1).** Options: (a) a separate signet release right after M7c's B7; (b) M7e's public signet build, which follows B7. Choice: (b). The demo wallet is `spec/discovery.md`'s design C, built in M7d's track D, and a second public binary would need the owner's final OK twice. Revisit at ruling 47.
- **D-slicehomes-25 [OPTIONS] The Esplora path's scan-gap fix goes in M7d (rev386 M-3).** Options: M7d, with S2a's and S2b's test; M14, "before mainnet" as `SLICES.md` says. Choice: M7d. It is the same fix as S2a's comparing backend, so one test covers both, and the public signet binary should not carry a known gap that mainnet would not. It rides in S2a, S2b and S3's 10 to 20 (E). Revisit if it turns out to be separate work.
- **D-slicehomes-26 [OPTIONS] The dedication goes in M7d (rev386 M-5).** Options: M7d (beside the host service and web interface); M7e (with the walkthroughs). Choice: M7d, at 0.5 to 1 (E), built only once the owner confirms decision 7 (it is "proposed, owner to confirm" in `docs/PLAN.md`). Revisit at decision 7.

## 27. The slice audit's homes (2026-12-23)

A read-only audit of `main` at `87e131e0` listed 250 items of the old slices (`docs/SLICES.md`, `SLICE-1.5-PLAN.md`, `SLICE-2-PLAN.md`, `SLICE-3-PLAN.md`, `design-2026-12/SIGNING-64.md`). Five lists came out of it: (A) items with no home, (B) items homed only in a proposal, (C) items carried by a vague reference, (D) items called done whose done-when was not met, and (E) contradictions. This section records what was verified and where each item now lives. The audit's text stays with the coordinator, not in the repository.

### 27.1 What the audit got wrong, checked on `main`

- **(D2) is wrong.** The audit said `spec/exit.md` 5.6 "still stands". In fact its body begins "**Withdrawn** (SL2-A5e, 2026-12-08; decision S2-D18)" (line 1097), as its changes rows (lines 492 and 501) say. Only the heading lacked the word, and the heading now carries "withdrawn" as a header note; no rule changed. (D) keeps one entry, D1.
- **(E3) is not a contradiction.** `docs/LOBBY.md` "Profiles" ships four rule profiles (Safety, Standard, Starter, Circle) in the first release, which is the roadmap's track L. AF-44 places only the Merchant and Long-term profiles after 1.0 (`LOBBY-research.md`). What was missing is that M7d did not name the four, and now it does.
- **(A2) is half wrong.** The compare with #508 exists: `tests/oracle/` compiles #508 at a pinned commit into test targets only (#221), and M4's G43 uses it. Only the re-import lacked a recorded end. That end is the owner's rule of 2026-12-10 (D-slicehomes-5).
- **(A5)'s "no code" is wrong in part.** `host_reserve` is in the channel engine (L2a, `core/channel/chan_engine.c`) and carried in `accept_channel` record 34 (`core/node/chanpart.c`). The member's opt-in, `join` record 10, the host's refusal and the screen are not built (`program/api_lobby.c`: "the opt-in is not built"). It stays in (A).
- **(A10) is half wrong.** P5 is built. Only R1 and R2 in the required set are owed (D-slicehomes-8).
- **(C)'s "MT-54 and MT-58, and G43" were already checkable** in M4's lines (B9b's rest retires MT-54; B9d removes MT-58; the G43 line). Nothing was added.
- **Missing from (A):** the audit's own table rows 44 (the host's stuck-funding warning, today only a log line) and 189 (CN-OP-14) also had no home. Both have one now (M7d, M2a).
- **(B) in part:** G10 already had ruling 101 and a line in M7c, and G11 a line in M13. Both are now also listed among the rulings.
- **Line numbers.** The audit's citations checked here are right: ROADMAP 76 and 102; `integration.md` 216, 261 and 285; `exit.md` 492, 501 and 1095; `options.c` 119 and 572.

### 27.2 Every item and its home

Kinds: **line**, a DONE-WHEN line with a work item, lane and size; **owner**, a row of section 22; **text**, a stale text corrected; **AF**, `docs/AFTER-1.0.md`.

| Audit item | Home | Kind |
|---|---|---|
| D1 Slice 1 "(met)" | `ROADMAP-1.0.md` section 1.1 item 1 and B1 now say "partly", naming what was run and what was not; M7a's Slice 1 run (FAST, 2 to 4 (E)) | text, line |
| D2 `exit.md` 5.6 | wrong (27.1); heading note "withdrawn", as its changes rows say | text |
| A1 testnet4 | M7d: refused in the public binary (FAST, 0.5 to 1 (E)); M14: decided | line |
| A2 #508 re-import and compare | withdrawn by the owner's rule of 2026-12-10 (`AFTER-1.0.md` 8); the compare is the merged oracle (#221) used by G43 (M4) | text |
| A3 BUG-10; row 165's restore review | M2a lines (SAFE, 1 to 2 (E); a reviewer's pass); rulings 109, 110 [CRITICAL] | line, owner |
| A4 SL2-B6d poisoned-host marker | M2a (SAFE, 2 to 4 (E)); ruling 111 | line, owner |
| A5 the opt-in host reserve | M4 (SAFE, 2 to 4 (E)), with `terms.md` 12 tests 33 to 39 moved there from M2a (fix round 1); ruling 122; the audit proposed M5 (D-slicehomes-3) | line, owner |
| A6 "Speed up" button and API | M7d (SAFE, 2 to 4 (E)); the audit proposed M7e (D-slicehomes-6) | line |
| A7 host status, amber and red | M7d (FAST, 1 to 2 (E), with A8 and table row 44) | line |
| A8 member status | M7d (as A7) | line |
| A9 TRUC funding before mainnet | M14 (SAFE, 1 to 2 (E)); ruling 121 | line, owner |
| A10 R1 and R2 in the required set (P5 is built) | M5 line; ruling 38 | line |
| Table row 44, the host's warning | M7d (as A7) | line |
| Table row 189, CN-OP-14 | M2a (SAFE, 2 to 4 (E)) | line |
| B G2 splicing out | ruling 102 (AF-66) | owner |
| B G10 swap-out | ruling 101 (existing) | owner |
| B G11 moves across hosts | ruling 103 (M13's line exists) | owner |
| B G12 PTLCs | ruling 104 (AF-64) | owner |
| B G14 `TESTING.md` | ruling 105; M5 line (FAST, 0.5 (E); fix round 1) | owner, line |
| B G15 other receiving room | ruling 106 | owner |
| B D-planfix-4 (9b) | ruling 82 (existing) | owner |
| B D-planfix-7 (native Windows) | ruling 90 (existing) | owner |
| B the PROPOSED allowance and fund | rulings 107, 108 (AF-3) | owner |
| C journal compaction | M2a (pieces 3 to 7, 11, 12) and M7c (13, 14, 9, 10) | line |
| C Signing-64 pieces 4, 6 to 10 | M7c, by number, 24.5 to 25.5 (Q) with piece 5 | line |
| C R1 to R8 "run" | M5, with "run" defined | line |
| C SL2-C3c, SL2-B8 | M2a (build); M5 (R2-13 by name) | line |
| C SL2-D1 to D3 | M2a | line |
| C SL2-A7, SL2-E5 | M2a (A7 coded); M7a (SN-5 asserts it; E5 in every run) | line |
| C SL2-E1a, E1b, E4 | M2a (E1a, E1b); M5 (E4's switches) | line |
| C SL2-A5b to A5g | M2a (2.5 to 3 (Q)) | line |
| C MT-72 and 7.1's done-when | M4 (moved from M7b; the regtest driver plays the member, D-slicehomes-22); M5 checks it; M7b re-runs K-H1 and K-H2 with the member program; ruling 112 | line, owner |
| C row 184 / D-s3spec-12 | ruling 113; M7b's line | owner, line |
| C open point 42 | M4's spec pass | line |
| C the single-server scan gap | M7d's S2a, S2b and Esplora-path test (fix round 1: the Esplora path added, D-slicehomes-25) | line |
| C S2a, S2b undefined | defined in M7d and `ROADMAP-1.0.md` B12 | text, line |
| C 9a's compile-out | M7d | line |
| C OD-12a to OD-12f (and g) | rulings 114 to 120; M7d's line | owner, line |
| C MT-54, MT-58, G43 | M4 (already checkable; 27.1) | line |
| E1 MT-71 | ruling 84 (existing); M11 named | owner, line |
| E2 MT-72's order | [CRITICAL] ruling 112; M4 and M5 lines | owner, line |
| E3 rule profiles | not a contradiction (27.1); M7d names the four | line |
| E4 (b′) | M10's line re-scoped for the solo slot (the stale side) | text |
| E5 Signing-64's effort | M7c recounted (the stale side) | text, line |
| E6 9b's placement | ruling 82 (existing; a real choice) | owner |
| E7 the speed-up handle | `SLICES.md`'s row marked superseded by `safety-rule.md` H16 (the stale side) | text |
| E8 the regtest suite required | AF-54 now says 1.0 work at M5 (the stale side) | AF |
| E9 the unnumbered gate conditions | M2a lists all eleven (the stale side) | line |
| Stale status lines | `SLICE-1.5-PLAN.md`'s piece status refreshed; `SLICE-2-PLAN.md`'s WT-8 line marked done (B0-6) | text |
| The slice rules 1 to 5 | section 23 rule 8 | text |
| Fix round 1: cut-through and chaining ("never in 1.0.0" against "later in 1.0") | ruling 123, an OWNER decision; M12's line (D-slicehomes-23) | owner, line |
| Fix round 1: interface concept H and the dedication | M7a's SL2-E3 line (concept H with the critique's fixes); M7d (the dedication, FAST, 0.5 to 1 (E), D-slicehomes-26) | line |
| Fix round 1: README Q11, the demo wallet | M7c's line (after B7), shipped as M7e's build; ruling 47 (D-slicehomes-24) | line, owner |
| Fix round 1: S3-7 and the "simulator first" set | M7b's S3-7 (SAFE, 2 to 3 (Q)), naming the set, S3-T4b, S3-T15's mutants, S37, S38 and G24 | line |
| `SLICE-2-PLAN.md` Q1 to Q7 | settled or superseded: Q1 by M2's G3 and M2a's blob sending; Q2 answered 2026-12-17; Q3 taken in `exit.md`'s changes of 2026-12-08; Q4 and Q5 followed by M7a's runs (T1 at 100,000, fee 0 on signet); Q6 in M10; Q7 is D2B-1, built | text |

**Count:** 33 audit items got a milestone line. 22 of them have a new work item with a lane and size; the other 11 rest on work items already sized. 21 owner rows were added (102 to 122), and 3 existing rows were annotated. One AF row changed (AF-54), and one item joins `AFTER-1.0.md` 8 as out for good (the #508 re-import). No AF row was added. Two audit entries were wrong (D2, E3), and three were half wrong (A2, A5, A10). **Fix round 1 (rev386)** added four rows above, gave G14 a line, three new work items (G14, S3-7, the dedication: +3 / +4.5 in total) and one owner row (123); still no AF row.
