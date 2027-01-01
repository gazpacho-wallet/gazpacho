# Payments through the host

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Specification draft 1, 2026-12-08, with fix round 1 of the same day** (reviews rev178a and rev178b; `docs/SLICE-2-PLAN.md` piece SL2-A5a; `channel.md` open point CN-OP-10). Not itself reviewed. It moves money, so it is SAFE-lane work: two reviews before any code is built from it.

**A marked, dated exception to the frozen proto specs (2026-12-08).** The owner keeps `spec/` as the proto specs while a new set is written (owner, 2026-12-07). Whether new rules go here or only into the new set is the owner's open call (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19, register row 227). This document follows D2B-19's recommendation: write it in `spec/`, which governs the code, and carry it into the new set.

**What it builds on, and what it does not redo.** The channel between the host and one member is `channel.md` (draft 1.2 on `main`; draft 1.3 in its further review round, piece SL2-A5g, pull request #176). The design-2 records, the host's restore rule (`safety-rule.md` H22) and the tower's payout backup are DESIGN-2-BUILD's spec piece S4 (pull request #167). This document cites both and restates neither. Its rule numbers carry the prefix PM-.

**Sources.** The designer's posts are the authority: Delving Bitcoin topic 1143 posts 1, 16 and 26, and topic 1242 post 1, read first-hand on 2026-12-08 as raw Markdown [S]. Topic 1242 post 1 came back only in part verbatim. Quotes from its later sections are taken through `channel.md`, which read it in full on 2026-12-07, and are marked so. superscalar.win (the copy of 2026-12-06), upstream SuperScalar at the pinned `50f7fa13`, and the BOLTs are evidence only. Where a BOLT 4 failure code or requirement is cited from memory and not re-read against the merged text, it is marked [U]. Each [U] is re-checked by piece SL2-C4a, the read-only review of the onion against BOLT 4.

**Marks.** As `exit.md`: **[S]** checked in a primary source; **[C]** read in code (file:line); **[R]** reasoning; **[U]** from a source, not re-verified.

**Requirement words.** MUST, MUST NOT, SHOULD and MAY as in BOLT 0. "The payer", "the payee" and "the host" are the three programs. Two members of one host pay each other through it (Part 1, sections 1 to 15). Payments to and from the wider Lightning network through the host's own node are Part 2 (sections 16 to 28, Slice 5, 2026-12-15).

## Changes, 2026-12-31: a member never pays one invoice twice (PM-4a; job payonce)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane; not itself reviewed. PM-4 refused an invoice whose payment was on record, but the member's 16 records were taken again by age: after 16 more payments the first invoice was on no record, and given again it was sent again. Whoever knew its secret (the payee, the host) kept the money. **PM-4a** is the cure, for payments through the host and to the wider network (Part 2): the host's rule of HP-7, by the same code. With it: a bound on an invoice's expiry, what a person is told when no record is free, what a restored wallet refuses, and the signature check of PM-4 inside the node. HP-4, HP-7, HP-10, HP-D5 and HP-D7 follow. No message, no record code, no layout change. Payments stay off outside test builds. **Fix round 1 (job fix463, the same day):** the restore is dated by the clock and the chain together, saved (`journal.md` 9, `restore_dated`), with two hours of slack, and nothing is paid until it is; a pending payment is never forgotten, its channel ended or not; an invoice a mark refuses is `maybe_paid`, no longer `expired`; an invoice that carries payment metadata is refused.

## Changes, 2026-12-30: the host pays a member's invoice (section 15a; job hostpay, plan piece P7)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane. A member of a real factory opens at zero: an opening balance is refused by the signer's rule and stays refused (D-chat-63). Its first balance is a payment that **starts at the host**, from the host's own side of the member's channel, for an invoice the member made. Section 15a (HP-1 to HP-10) is that payment. It adds no rule to a member, no signer purpose, no journal record code and no message: the member receives an ordinary `update_add_htlc` with an ordinary final onion layer and applies PM-14 and `channel.md` 7.3 as for any payment. The cap (`UNPROTECTED_MAX`), the zero-balance gate and every signer rule stand. It is reachable in test builds only, like every payment (HP-2).

## Changes, 2026-12-21: claim safety part 2, I-2, receiving from the wider network (CLAIM-SAFETY.md 9.6, 9.7 I-2; job claim2; fix round 1)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane. The owner's decision of 2026-12-21 (no refusals of incoming payments) applies: this change adds no refusal against `main`, and every case it cannot fit is a decision row below, not a silent refusal.

**Fix round 1** (reviews A and B of #361, both NACK). Round 0 set the member's floor L8a at the tree window and the host's outgoing check at its own H18 line. The member could then commit and release up to 8 blocks **after** the date at which the honest host must start forcing it (PM-13), and a payer writing the least expiry the host forwarded put the host's date in the offer block itself, so any payer could make the host force a member's channel. Round 1 ties the three dates together with one stated margin, below.

**The three dates.** For an incoming payment of expiry `h` to a member whose tree window is `W = (n + 1)·A + (B − 1)`:
- the host's forced-exit date toward the member, unchanged: `go_on_chain_by(h)` at `M_host`, that is `h − W − M_host` (PM-13, `exit.md` H18);
- the member's last commit or release (L8a): `h − W − M_host − R`;
- the **release margin** `R = A` (6 blocks, about an hour) between them. It covers the member's fulfil and the removal round (seconds) and the same order of grace the member gives the host before its drop (CLAIM-SAFETY 1.5: 3 blocks and 30 minutes, then a failed reestablish).

**The rule.**
- **L8 splits** (`channel.md` 7.3). **L8a, the acceptance floor:** `h ≥ tip + W + M_host + A`, and the tip before `host_stop_credit`. It is checked at commit, at the final hop (PM-14 step 6) and again at release (PM-16); a payment under it is failed back, as L8's was. So **a member never commits or releases a payment at or after the block where the honest host starts forcing it**: its last block is A blocks earlier. The designer asks for "at minimum, a timelock that is the current blockheight plus the total Decker-Wattenhofer `nSequence` locktimes" (1242/1, read first-hand 2026-12-21 [S]): L8a is that total, `W`, plus the host's margin and A. **L8b, the own route:** `h ≥ tip + W + M`. It gates no payment. It only says whether the member's own route is still open (`go_on_chain_by(h)` at M not passed). A payment between L8a and L8b is taken with no own route and waits for the host to go first (CLAIM-SAFETY 1.4; 9.6 (b′): "becomes the test for that route, not a refusal"). At signet's constants `M = M_host + A` = 14, so L8a and L8b are the same 52 blocks in T1 at d = 2, as L8 was; on a real factory (M = 152) L8a is 138 blocks below L8b. Counting toward `UNPROTECTED_MAX` stays L7's, unchanged (D-claim2-3).
- **PM-10 step 7, the host's outgoing check:** `h_out ≥ tip + W(payee) + M_host + A` (`expiry_too_soon`), the payee's own L8a at the host's tip. Whatever expiry a payer writes in its onion, the host forwards only when its own date for `ch_out` is at least A blocks after the offer, and the payee, answering, settles or fails the payment back by its L8a date, A blocks before the host's. **So no payer can make the host force an answering member's channel.** It still spares the payee a payment it would fail.
- **PM-2, `c`:** `c = L8a + FINAL_SLACK = W + M_host + A + FINAL_SLACK` (`FINAL_SLACK` = A). The member's `M_spike` is not in `c`: it covers only the member's own route, which a payment no longer needs since the host goes first (`channel.md` 5.1 CE-1, CLAIM-SAFETY 1.4). The same `c` is the member's `c_m` in Part 2 (PW-11, PW-12).
- **The person's view and the lock** (review A M-1, review B M-1). A released payment shows `stuck` with `may_need_chain`, and the lock's H3 date is `go_on_chain_by(h)` at M, **only while the payee's own route is open**, that is while L8b holds (`h ≥ tip + W + M`, the tip at or before that date; fix round 2). Once the tip has passed that date, or when it is 0, the payee's own commitment would lose the payment to the host's direct timeout, so nothing tells the person to go on chain: the payment shows `pending`, waiting for the host to go first, with `back_by` and the lock's date `h − A` (CE-3's release deadline; `gz_pay_claim_date`). The hold itself (CE-3: the member's commitment never published for such a payment) is still not built, and the program wires neither on-chain start (D-claim2-3, D-claim2-5). **The boundary** (review A of #361, re-check 1, M-1; fix round 2): the own route is open at tip t exactly when `h − t ≥ W + M` (L8b, inclusive like every L8 bound), that is `t ≤ go_on_chain_by(h)`. At t = `go_on_chain_by(h)` = h − W − M the payee starts its first missing step at t, its path's W blocks are spent by t + W = h − M, and the whole margin M (`M_safe` + `M_lag` + `M_spike`) is left before h: the same budget L8 grants a payment accepted at equality, and the block at which `gz_chcl_released` marks it due and 4.4's `unlock_by` falls. At t + 1 the path ends at h − M + 1, one block into the margin L8b reserves, so from then on the route is closed. Signet, n = 8: h = t₀ + 61, `go_on_chain_by` = t₀ + 9: open (`stuck`, date t₀ + 9) at t₀ + 8 and t₀ + 9; closed (`pending`, date h − A = t₀ + 55) from t₀ + 10.
- **Nothing else moves.** `fwd_delta` (PM-7), `Δ_ext` (PW-12), `C_EXT_MAX` (PW-13), D (`channel.md` 5.1) and every refusal of #354 are unchanged.

**The host's patience, before and after** (blocks after the offer, at the host's tip t; honest payer: `h = t + c + PAY_PAD`):

| | Before I-2, signet | Before I-2, real factory | Round 0 (both) | **Round 1 (both)** |
|---|---|---|---|---|
| Honest `h_out`, T1-4 | t + 61 | t + 199 | t + 55 | **t + 61** |
| The host's forced-exit date | t + 15 | t + 153 | t + 9 | **t + 15** |
| The member's last commit or release | t + 9 | t + 9 | t + 17 | **t + 9** |
| Margin between them | 6 | 144 | −8 (the member after the host) | **6 = A** |
| Least `h_out` the host forwards (step 7) | t + W + 14 | t + W + 152 | t + W + 8 | **t + W + 14** |
| The host's date at that least | t + 6 | t + 144 | t (the offer block) | **t + 6** |
| External receive at the least `c_ext`: host's date / member's last | t + 12 / t + 6 | refused | t + 6 / t + 14 | **t + 12 / t + 6** |

On signet round 1 is exactly the code before I-2. On a real factory the member's own window is unchanged (9 blocks from an honest offer) and the host's patience falls from 153 blocks to 15 (from 144 to 6 at the least expiry a payer may write): the price of taking `M_spike` out of `c`, which is what lets a real factory receive from the wider network at all. Owner question D-claim2-7.

**Worked values.** Real factory: A = 6, B = 3, M = 152 (`M_spike` 144), `M_host` = 8, `K_node` = 10 (placeholder), so `Δ_ext` = 26 + D. Signet (this code): M = 14. T1-4: n = 5 (d = 2). Solo tree (`exit.md` 4.4a): n = d + 1 = 3. Hint: PM-7 at `D_max` = 2, `52 + D`.

| | T1-4, real | Solo, real | Deepest tree the program takes (d = 8, n = 11), real | T1-4, signet (this code) |
|---|---|---|---|---|
| Tree window `W` | 38 | 26 | 74 | 38 |
| The host's H18 line `W + M_host` | 46 | 34 | 82 | 46 |
| **L8a = `W + M_host + A`** | **52** | **40** | **88** | **52** |
| Own route L8b = `W + M` | 190 | 178 | 226 | 52 |
| `c` before I-2 (`W + M + A`) | 196 | 184 | 232 | 58 |
| **`c` = `c_m` with I-2 (L8a + A)** (round 0) | **58** (52) | **46** (40) | **94** (88) | **58** (52) |
| Last two hops, hint + `c`, D = 144 (before) | 254 (392) | 242 (380) | — | 254 (254) |
| Last two hops, D = 288 (before) | 398 (536) | 386 (524) | — | 398 (398) |
| **`c_ext`, D = 144** (before) | **228 ≤ 288: taken** (366 refused) | **216: taken** (354 refused) | **264: taken** (402 refused) | **228: taken** (228 taken) |
| **`c_ext`, D = 288** | **372 > 288: refused** | **360: refused** | **408: refused** | **372: refused** |

**`C_EXT_MAX` and the margin.** At D = 144, `c_ext ≤ 288` holds for every `c_m` up to 118, so the margin R could grow to 30 blocks before the deepest tree the program takes (d = 8) stops fitting (24 blocks of room at R = A; 60 in T1-4). At D = 288 no margin fits any tree: `Δ_ext` alone is 314. Every tree the program takes would fit at D = 288 with `C_EXT_MAX` ≥ 408 (T1-4 needs 372, solo 360). **Not changed here** (D-claim2-2 [CRITICAL]).

**Tests.** `test_payment_deadline` (fix round 1): `payer_at_floor` (a payer at the least expiry the host forwards, `h_out` = tip + 52: the host's date is tip + 6; an honest payee is paid, an unknown hash failed back, a payee back one block late fails it back; the host never forces, at any tip up to `h_in`), `late_payee` (the payee stops between commit and release: back at tip + 9, its last block, it releases and is paid; back at tip + 10, tip + 15 (the host's date) or tip + 17 (where round 0 released) it fails the payment back and is never credited) and `hh16e_scan` (below); `test_payment_forward` (one block under L8a refused, at L8a paid and never forced); `test_payment_payee` (`c` = 58; with the real factory's M, a payment at L8a exactly, 138 blocks short of the own route, paid to the satoshi; one block under, failed back); `test_payment_states` (a released payment with no own route: `pending`, `back_by` h − A, no `may_need_chain`, the lock's date h − A; at signet's M, `stuck` while the own route is open and near, `pending` again once it has closed); `test_channel_limits` `i2_floor` and `standin` (the engine at the floor, under it, at release, with no floor set; L8a = L8b at signet's constants, 138 below at the real M); `test_payment_extpay` `hold_claim_delay` (`c_ext` per tree at D = 144 taken, 118 the largest `c_m` that fits, D = 288 refused); `test_payment_route` (the built hint + `c` per tree); `program_slice2` and `program_slice2_regtest` (two hops, payer → host → payee, `c` = 94 at the stand-in depth; the payment at the least expiry the host forwards, and one block under it).

**HH-16** (THREAT-MODEL-2 5.2, #358), engine half, ctest `hostile_hh16_external_timing` (label `hostile`), sub-cases by 5.2's letters: **HH-16b** at the member's edge: a public payer one block late (`h_ext` = tip + `c_ext` − 1) is never offered, cancelled at the node, nothing moves, and at `c_ext` it is settled; a host that ignores the member's `c_m` and offers one block under L8a (tip + 51) is failed back, cancelled, the payer refunded, and at L8a (tip + 52) settled. HH-16a is `hold_claim_delay`'s, HH-16c `hold_stop_credit`'s, both unchanged. Two sub-cases are new, **proposed for 5.2** (D-claim2-6): **HH-16d**, the honest external receive with no own route (the real factory's M = 152, offered at tip + 61): taken and settled, member +29,970 sat, host +30, payer −30,000; **HH-16e**, a payer forcing the host's close (the attack review B found in round 0): ctest `hostile_hh16e_payer_forced_close` (label `hostile`) runs `test_payment_deadline hh16e`: for every `h_out` from tip + 44 to tip + 53, with an honest payee and with an unknown hash, the host either refuses it (`expiry_too_soon`, under 52) or forwards it and never forces the payee's channel at any tip up to `h_in`; with it, `payer_at_floor` and `late_payee`. It is red on round 0's code (it forwards from tip + 46, where the host's date is the offer block itself and it forces at once) and green here; every external run of HH-16 also asserts that the host never forced the member.

**Decisions** (also in the PR body).
- **D-claim2-1 [DEVIATION] `c` is L8a + `FINAL_SLACK`, with `M_host` and the release margin: neither 9.6's (b′) nor (b) exactly.** Position: CLAIM-SAFETY 9.6 recommends (b′), `c` = window + `FINAL_SLACK`; round 0 built (b), window + `M_host` + `FINAL_SLACK`. Options: (b′) / (b) / window + `M_host` + A + `FINAL_SLACK` / keep M. Choice: the third (fix round 1). Under (b′) the host's PM-13 date falls 1 block after an honest offer; under (b) 9 blocks, but the member's own last block falls after it (reviews of #361, H-1). With the release margin A in L8a and in `c`, the member's last move is A blocks before the host's date and an honest offer leaves the host 15 blocks, as on signet before I-2. Payers lock 6 blocks more than round 0 (T1-4: 254 on the last two hops at D = 144). Revisit with D-claim2-7.
- **D-claim2-2 [CRITICAL] `C_EXT_MAX` at D = 288.** Position: at D = 144 I-2 fits every tree under 288 with 24 blocks to spare at d = 8; at D = 288 `Δ_ext` alone is 314, so every external receive is still refused (#354's refusal, kept, not new). Options: raise `C_EXT_MAX` to 408 (owner only; bounds public payers' locks, PW-D6) / D = 144 / a smaller `Δ_ext` (`K_node` measured). Choice: unchanged, the owner's. THREAT-MODEL-2's HH-16a (#358) says the D = 288 refusal is "fixed by I-2": it is not, and #358 should read "unchanged by I-2 (D-claim2-2)". Revisit with the owner's 144/288 choice.
- **D-claim2-3 [CRITICAL] A payment with no own route counts as L7 says, no more.** Position: 9.7 says such a payment below `p_min` counts in `UNPROTECTED_MAX` and one above is protected by the ladder; neither `p_min` (CE-5) nor the ladder at release (CE-2), the towers (T-1 to T-3) or the hold (CE-3) is built. Options: count every no-own-route payment toward L6 (it refuses every payment above the remaining budget once the package check passes: a new refusal) / L7 unchanged / keep M in `c` (no external receive on real factories). Choice: L7 unchanged. P-1's own claim (`gz_chcl_package`) has no caller in the program, and a released payment still on the host's commitment already counts in L6 (rev2nd203 M-5). Member balances stay behind the balance gate (B0-17) until CE-2, CE-3 and T-1 to T-3 land. The designer's MUST to drop when a pending payment's time runs short (1143/16) is read as CLAIM-SAFETY's D-claimsafe-20 reads it (released payments, after the grace), which this change depends on (review B L-3). Revisit at CE-3 and CE-5.
- **D-claim2-4 [DEVIATION] The floor L8a is the host's H18 line plus A.** Position: 9.7 names the band "between `c` and L8's window" but no floor; round 0 used the tree window. Options: the window (round 0: the member releases after the host forces) / the window + `M_host` (the member's last block is the host's date itself) / the window + `M_host` + A / `c` itself (fails a payment after one block). Choice: the window + `M_host` + A (fix round 1, reviews of #361 H-1). It is the designer's nSequence total plus margin, never above L8b at any M ≥ `M_host` + A, and asked again at release. Revisit with CE-3's release deadline (h − A).
- **D-claim2-5 [DEVIATION] The view of a released payment with no own route** (revised in fix round 1). Position: round 0 kept `stuck` with `may_need_chain` for every such payment, steering the person into the forced close that loses it. Options: (a) `pending` with no `may_need_chain` once the own route has closed, `back_by` and the lock's date h − A / (b) stack I-2 on CE-3 / (c) keep the view and block the person's leave or force while such a payment is unsettled. Choice: (a), review B's recommendation: a view change, no refusal. A payment whose own route is open still shows `stuck` near its date, as before. Revisit at CE-3 (`payment_unsettled`, the drop's grace).
- **D-claim2-6 [DEVIATION] HH-16's sub-cases.** Position: THREAT-MODEL-2 (#358, branch hostile-2) is not on this branch and defines HH-16a to HH-16c. Options: merge hostile-2 here / use 5.2's letters here and propose the new ones to #358. Choice: the latter. The ctests use 5.2's letters (HH-16b at the member's edge); HH-16d (the honest receive with no own route) and HH-16e (a payer forcing the host's close, `hostile_hh16e_payer_forced_close`) are proposed for 5.2 and its 5.5 row once both merge. The program half (P6x) is still owed. Revisit when #358 merges.
- **D-claim2-7 [CRITICAL] The host's patience on a real factory: 15 blocks from an honest offer, 6 at the least expiry, against 153 and 144 before I-2.** Position: the member's window and the host's date are now ordered with a margin of A everywhere, and on signet nothing changes; but on a real factory an honest host now force-exits a member that stalls between commit and release for more than 9 blocks (about 90 minutes), where before it waited about a day. Options: R = A (built; equal to signet's before) / a larger R, up to 30 blocks at D = 144 (each block adds one to `c`, `c_ext` and every payer's lock; 30 is where d = 8 reaches `C_EXT_MAX` = 288) / give PM-13's outgoing date a grace like the member's drop (3 blocks, 30 minutes and a failed reestablish), a PM-13 change for the host's own money (PM-D10) / keep M in `c` (no external receive on real factories). Choice: R = A, tentatively. Nothing here refuses a payment for it. Revisit with the owner, and with signet's measured stall times.
- **D-claim2-8 [DEVIATION] Round 1 raises round 0's floors, not `main`'s.** Position: L8a rises from the window to the window + 14 and PM-10 step 7 from the window + 8 to the window + 14, so payments round 0 took between those are failed back. Against `main` both are at or below what `main` asks (signet: equal; real: 138 lower), so no refusal is added against `main`. Options: flag / keep round 0's floors (the attack and the late release). Choice: flag, keep the fix. Revisit never, unless the owner reads "no refusals" against round 0.

## Changes, 2026-12-21: the host's deltas grow by D (CLAIM-SAFETY.md CE-1, I-1; job claim1)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane.
- **PM-6, PM-7, PM-10 step 7.** With CE-1 (`channel.md` 5.1) the host's HTLC-timeout toward a member waits D blocks after the host's commitment, so the member can claim with the secret up to D blocks later than before. The host's incoming delta toward a member, and so `fwd_delta` and the payer's `h_in`, grow by D: 58 + 144 = 202 blocks on signet at `D_max` = 3 and D = 144. It is the host's own protection (PM-12); without it CE-1 would expose the host's money (CLAIM-SAFETY 1.4). The payer and the host compute D from their own channel's setting; a D the channel refuses fails closed.
- **I-1, the routing check (CLAIM-SAFETY 9.1 item 11).** Whether payers on other implementations still reach a member through 3 or more hops, with the host's hint carrying D: the arithmetic over each implementation's default `max_total_cltv_expiry_delta` (LDK 1008, Eclair 2016, LND 2016, CLN 2016) and per-node deltas (144, 80, 72, 34) is `tests/payment/test_payment_route.c`. With this code's constants (invoice `c` = 58, hint 58 + D), every payer reaches at least 3 hops at D = 144 and at D = 288. With the real factory's constants, under (a) (`c` = 204): at D = 144 every payer reaches at least 3 hops; at **D = 288 an LDK payer through Eclair-default nodes (144 each) reaches only 2**. Under the recommended (b′) (`c` = 52) every payer reaches at least 3 at both. A live run across implementations is owed, and Phoenix is not checked (D-claim1-9). The invoice's `c` itself (PM-2, without M under (b′)) is I-2's, not changed here (D-claim1-8).
- **PW-12, PW-14, `Δ_ext` (fix round 1 of #354, M-1).** The external incoming delta toward a member grows by D too: `Δ_ext = A + (B − 1) + M_host + K_node + D`, D the claim delay of the member's channel. The member may claim the payment the host offered it until D blocks after the host's commitment confirms, so without D a colluding public payer and member keep the payment open past the node's cancel and the host pays the member while the payer is refunded (SIM-W8). It is the host's own money (PW-D5). Signet worked values at D = 144: `Δ_ext` = 26 + 144 = 170 and `c_ext` = 58 + 170 = 228 (were 26 and 84). A D the channel refuses gives no `Δ_ext`, and the host refuses the hold request (fail closed).
- **D-claim1-10 [CRITICAL] External receive under `C_EXT_MAX` = 288 once `Δ_ext` carries D (fix round 1 of #354, M-2).** Position: `Δ_ext` must carry D (the host's money, above) and PW-13 caps `c_ext = c_m + Δ_ext` at `C_EXT_MAX` = 288, a bound only the owner moves. The arithmetic, with `Δ_ext` = 26 + D (`K_node` = 10, a placeholder):

  | `c_m` | D = 144 | D = 288 |
  |---|---|---|
  | 58, this code's signet constants | 58 + 26 + 144 = **228 ≤ 288: taken** | 58 + 26 + 288 = **372 > 288: refused** |
  | 204, the real factory under (a), PM-2 as on main (CLAIM-SAFETY 9.6) | 204 + 26 + 144 = **374 > 288: refused** | 204 + 26 + 288 = **518 > 288: refused** |
  | 52, the real factory under (b′), after I-2 (CLAIM-SAFETY 9.6) | 52 + 26 + 144 = **222 ≤ 288: taken** | 52 + 26 + 288 = **366 > 288: refused** |

  So on real factories **every external receive is refused at D = 144 too** until I-2 brings (b′); I-2 is a prerequisite of external receive at either D. At D = 288, `Δ_ext` alone is 314 > 288: every external receive is refused whatever `c_m`, I-2 or not. Each refusal is the host's `GZ_PW_REFUSE_AMOUNT` at the hold request (PW-12 step 4): nothing is sent and the node is asked for no hold; the host never takes a hold with a delta short of D. Options: raise `C_EXT_MAX` (owner only: it bounds public payers' locks, PW-D6); D = 144 and I-2 before external receive on real factories; a shorter `c_m`. Choice (tentative): **cap kept, fail closed**; D's default stays 144 (D-claim1-1); I-2 is the next piece. Tested by `test_payment_extpay.c` `hold_claim_delay` (each cell above, the edge D = 204 taken at 288 and D = 205 refused, and a refused D). Revisit with the owner's 144/288 choice and at I-2. **2026-12-29:** D is now the signed term `claim_delay` (`terms.md` 9), 144 to 1,008 blocks. A longer D changes nothing here before I-2; after it, an external receive needs D ≤ 288 − 26 − `c_m`, which is 210 at `c_m` = 52 (D-cdelay-8).

## Contents

1. Scope and terms
2. Invoices
3. The route and the onion
4. The payer
5. The host forwarding
6. The payee
7. Failure codes
8. What is saved before what is sent
9. Restart rules, by role
10. Payment states
11. Who publishes a requested close; the host's restore rule
12. The designer, the docs and our code, point by point
13. Design decisions
14. Open points
15. Tests
15a. The host pays a member's invoice
16 to 28. Part 2, the wider network (its own contents below)

## 1. Scope and terms

### 1.1 Scope

In: a payment from one member of a host to another member of the same host, through the host as the single hop. It covers the invoice, the route, the onion, every party's checks, the records each journals, and the restart rules, for all three roles.

Out:
- the channel's own transactions, messages and limits: `channel.md`;
- message numbers and encodings: `messages.md` 14 (SL2-A5b);
- record types: `journal.md` 9.2 (SL2-A5d);
- on-chain claims of a payment: `exit.md` P-1 and 5.1 (SL2-A5e; moved into Slice 2 by decision S2-D3, register row 206);
- payments to or from the wider Lightning network: Part 2 of this document (Slice 5);
- multipath, keysend, BOLT 12 offers, trampoline, blinded paths, PTLCs: not in Slice 2.

### 1.2 Terms

| Term | Meaning |
|---|---|
| Payer, payee | Members of the same host. The payer's channel is `ch_in`, the payee's `ch_out` |
| `h_in`, `h_out` | The `cltv_expiry` of the payer's payment on `ch_in` and of the host's payment on `ch_out` |
| `c` | The invoice's `min_final_cltv_expiry_delta` (BOLT 11 tagged field `c`) |
| `fwd_delta` | The host's forwarding delta, sent to each member at channel opening (`messages.md` 14, `open_channel` record 32) and written by the payee in the route hint |
| `n(m)` | For member m at depth d: d + 3, the transactions on m's path plus the commitment (`exit.md` 4.4, H18) |
| `D_max` | The depth of the deepest leaf in any live factory of the host |
| `alias(ch)` | An 8-byte short channel id the host assigns at random to each member channel. The member learns it in `channel_ready` (`messages.md` 14). The channel is never announced (`channel.md` CN-6). As built (2026-12-30, D-openpart2-2): drawn when the factory is Live, saved (`journal.md` 9.2 `channel_live`) before it is sent, never 0 and never one the host uses for another channel; a member has no address, and makes no invoice, before the first `channel_ready` it takes |
| `node_key(ch)` | The member's per-channel node key, which signs its invoices and decrypts its onions (`docs/notes/keys.md` 12) |
| A, B, M, `M_host`, `PAY_STOP` | `exit.md` 4.3 |
| `host_stop_credit(m)`, `host_force_by(m)`, `go_on_chain_by(h)` | `exit.md` 4.4 |
| L1 to L10, S1 to S5 | `channel.md` 7.3 and 9.4 |

## 2. Invoices

**PM-1. One BOLT 11 codec: the imported `bolt11.c`.** Invoices are encoded and decoded by the import's `bolt11_encode` and `bolt11_decode` [C: `core/superscalar/include/superscalar/bolt11.h:72-87`; `core/superscalar/src/bolt11.c`]. No second codec is written. Three facts of that code bind the rules below:
- the decoder fills `min_final_cltv_expiry` with 18 when field `c` is absent [C: `bolt11.c:303`], and the encoder omits `c` when it equals 18 [C: `bolt11.c:609`];
- the decoder accepts an invoice without `payment_secret` and only reports `has_payment_secret` [C: `bolt11.c:422`];
- the decoder accepts the network prefixes `bc`, `bs`, `tb`, `tbs`, `tb4` and `bcrt` [C: `bolt11.c:209`]. It tries them in that order and takes the first that is followed by a digit or the end [C: `bolt11.c:211-224`]. So `lntb4…` with an amount decodes as `tb` with an amount starting with 4, and the string alone does not say the network.

So the payer's checks of PM-4 are Gazpacho's, outside the import.

**PM-2. The payee's invoice.** The payee's wallet (writer) builds every invoice as follows:
- **the preimage**: 32 bytes from the randomness port's **secret** class; `payment_hash` = SHA256(preimage);
- **`payment_secret`** (field `s`): 32 further secret random bytes, a different value for every invoice;
- **the amount**: present. An invoice without an amount is not issued in Slice 2 (PM-D5);
- **`c`**: at least `(n(payee) + 1)·A + (B − 1) + M_host + A + FINAL_SLACK`, that is the payee's L8a plus `FINAL_SLACK`, at the payee's own depth and constants (`exit.md` 4.4; `channel.md` L8a). Since I-2 (2026-12-21) the member's `M_spike` is not in it (it served only the member's own route, L8b); `M_host` and the release margin A keep the member's last release A blocks before the host's PM-13 date (D-claim2-1, D-claim2-4). `FINAL_SLACK` = A, proposed (fix round 1): it lets blocks arrive between the payer reading its tip and the payee's release, since L8a is checked at commit and again at release (PM-16). That gives at least 58 blocks in T1 at d = 2 on signet (the same before I-2, since signet's M = `M_host` + A), always above 18, so the encoder always writes `c`. The payee (writer) MUST check after encoding that decoding the string gives back its own `c`, and refuses to return the invoice otherwise;
- **only on a path with nSequence 1.** L8 and `c` count each transaction on the path as one confirmation (A). That holds because every design-2 tree transaction carries nSequence 1 (`safety-rule.md` C8, nSequence row). The designer asks for "the total Decker-Wattenhofer `nSequence` locktimes, plus margin" (1242/1). The payee (writer) MUST NOT issue an invoice, and MUST fail back every payment, on a channel whose path holds any larger relative delay, until a spec adds those delays to `c` (fail closed);
- **expiry** (field `x`): the request's `expires_in_s` (`local-api.md` 17);
- **features** (field `9`): `var_onion_optin` and `payment_secret` set as required (bits 8 and 14); `basic_mpp` not set (decision S2-D8: no multipath);
- **route hint** (field `r`): exactly one hint of one hop: the host's node id (its long-term key, `docs/notes/keys.md` 1), `short_channel_id` = `alias(ch_out)`, `fee_base_msat` and `fee_proportional_millionths` = the frozen terms' values (`terms.md` types 66 and 68; decision S2-D7: 0 on signet), and `cltv_expiry_delta` = `fwd_delta`;
- **network**: the BOLT 11 prefix of the wallet's own network: `lntbs` on signet, `lntb` on testnet (testnet3 and testnet4 share it [U]), `lnbcrt` on regtest; never `lnbs`, and never `tb4` as a network;
- **signed** with `node_key(ch_out)`. The payee's node id is that key, not the member's BOLT 8 key, so invoices from two of its channels cannot be linked by node id.

**PM-3. Before the invoice is returned.** The payee journals the `invoice` record (`journal.md` 9.2: preimage, `payment_secret`, amount, `c`, expiry, channel) in an anchored batch, and only then returns the string. An invoice lost in a crash before that batch is confirmed was never shown, so it cannot be paid. One issued after it can always be fulfilled, whatever restarts follow.

The payee MUST NOT issue an invoice for a channel that fails L1 (not a design-2 factory, `channel.md` 14) or when the amount plus its balance and pending incoming payments would break L2, L2a or L5 at the time of issue (`local-api.md` 17 `above_receivable`). These checks are repeated when the payment arrives (PM-14); the early one only spares the payer a failure.

**PM-3a. The invoice table, and when an invoice leaves it** (job invslots, 2026-12-17; #300's LP-2; decision PM-D13). The payee keeps at most `GZ_PAY_MAX_INV` = 16 invoices per wallet. A new invoice takes the slot of one whose payment is over for good, and only then:
- an invoice that **expired unpaid**, or one that is **paid**: credited under PM-17, its fulfil's removal irrevocably committed on both sides; and
- **no payment for its hash is on record** (`payment_in`, any state). Such a payment may still need the invoice: its secret for a fulfil sent again after a reconnection (section 9), PM-14's checks, its failure's count, its state shown.

An invoice that is open and not yet expired, or held (a payment of it released or about to be, CN-18's kept payment included), is never taken. With every slot open or held, `POST /invoices` is refused (`503 node_busy`) and nothing is saved. Of the invoices that may be taken, an expired unpaid one goes first (the earliest expiry first), then a paid one (the oldest payment first, by the channel's HTLC id), so the newest stay shown. A payment that arrives later for a taken invoice's hash finds no invoice. PM-14 check 3 fails it back `incorrect_or_unknown_payment_details`, the code a paid or expired invoice gets: it is never credited, and the secret is never sent again. The taking is saved in the same whole-record batch as the new invoice (P1), so a restart finds the old invoice or the new one, never a mix. The old `invoice` record stays in the journal's earlier batches until the journal is compacted (`journal.md` 9.2, compaction). The secret a claim on chain needs is in the channel's own release record (S4), not in the invoice. The person's view of a taken invoice is withdrawn when its slot is taken, so the program's view store stays bounded. A durable record of every payment received is the activity ledger's `received` entry (`local-api.md` 19, release 1.0.0), not built yet (PM-OP-6).

**Rationale.** The import's codec is already pinned and fuzzed with the tree code. The two facts that would bite are a missing `payment_secret`, which BOLT 11 makes mandatory, and the silent default of 18 blocks for `c`, far below L8. Both are closed at the edges: the payer refuses the first (PM-4), and the payee checks its own `c` (PM-2). The per-channel node key keeps the factory-level BOLT 8 key out of invoices, which a payer may pass on.

## 3. The route and the onion

**PM-5. The host is the single hop.** Every Slice 2 payment has exactly two hops: the payer → the host over `ch_in`, and the host → the payee over `ch_out`. The payer finds `ch_out` only through the invoice's route hint (PM-2). There is no gossip and no path finding.

**PM-6. The onion is BOLT 4's** (decision S2-D6, option (a)). The payer builds a BOLT 4 onion with 1,300-byte `hop_payloads` (a 1,366-byte packet, `messages.md` 14.4) for two hops, with TLV payloads [U: BOLT 4 "Packet Structure", "Payload Format"]:

| Hop | Node id the layer is encrypted to | Payload |
|---|---|---|
| 1, the host | the host's long-term key | `amt_to_forward` = the amount the payee receives; `outgoing_cltv_value` = `h_out`; `short_channel_id` = `alias(ch_out)` |
| 2, the payee | `node_key(ch_out)`, the invoice's payee | `amt_to_forward` = the invoice amount; `outgoing_cltv_value` = `h_out`; `payment_data` = (`payment_secret`, `total_msat` = the invoice amount, so `total_msat` = `amt_to_forward`) |

The amounts: the payer offers `amt_in = amt_out + fee`, with `fee = fee_base_msat + ⌊amt_out · fee_proportional_millionths / 10^6⌋` from the hint. The expiries:
- `h_out = tip + c + PAY_PAD` at the payer's tip, with `PAY_PAD` = 3 blocks, proposed (fix round 1). It covers a payer whose view lags by up to `M_lag` = 2, plus one block. Common implementations pad likewise [U: lnd adds 3 blocks];
- `h_in = h_out + max(fwd_delta, (n(payer) + 2)·A + (B − 1) + M_host + D)`, D the claim delay (`channel.md` 5.1 CE-1; 2026-12-21). The second term is the host's incoming delta for this payer (PM-10 step 7), which the payer computes from its own depth. A payer in a factory deeper than the one `fwd_delta` was set for still pays.

The payer adds no "shadow" delay in Slice 2: there is one possible route, so a shadow hides nothing from the host.

**The code.** There is no onion code in Gazpacho or in the import: upstream's `onion.c` and `onion_last_hop.c` are not taken [C: `core/superscalar/IMPORT.md:62` lists the parts not taken; no file outside the import mentions an onion]. Pieces SL2-C4a (read-only review of upstream's onion against BOLT 4) and SL2-C4b (the pinned import and its glue, with BOLT 4's test vectors) supply it.

**PM-7. `fwd_delta`.** The host (writer) MUST send, in every `open_channel`, a `fwd_delta` of at least `(D_max + 5)·A + (B − 1) + M_host + D`. That is PM-10 step 7's incoming delta for the deepest payer it forwards from at opening (n = `D_max` + 3), so 58 + D blocks on signet with `D_max` = 3: 202 at D = 144 (2026-12-21, CE-1). It MUST NOT change it for the channel. It is a floor written into the payee's invoices. A later, deeper factory does not make it stale: the payer takes the larger of `fwd_delta` and its own depth's delta (PM-6), and the host checks the payer's actual depth (PM-10 step 7). It is the host's own protection (PM-12).

**Rationale.** BOLT 4's onion keeps the payee's identity and the amount it receives from the payer's own view of the route, and it is what a later "wider network" slice needs in any case (S2-D6). Two hops is what Lightning already does for a private channel with a route hint. `fwd_delta` sits in the channel, not in the lobby terms, because it depends on the host's other factories, which the terms of one lobby cannot know.

## 4. The payer

**Which channel (D-fix462b-6).** A wallet may hold an older channel beside its live one, stopped or ended, as after a restore. A payment to make goes over the live channel of the host the invoice names, and an invoice to be paid is made for a live one, whatever the order they were opened in; a stopped or ended one is never used. With none live, the answer is that of the channel that comes nearest: `host_offline` before `not_live`.

**PM-4. Decoding.** The payer's wallet (reader) MUST refuse an invoice, with the `local-api.md` 17 reason in brackets, unless:
- it decodes with `bolt11_decode`, and its signature verifies against the payee key it names or recovers [C: `bolt11.c:508-527`] (`not_an_invoice`). The node itself reads the string and makes this check and the next (`read_invoice` of its channel port), for every command that pays, so that no caller can leave it out (D-payonce-3). An invoice that carries payment metadata (field `m`) is refused with the same reason: the payee asks for it back in the onion, and this wallet's onion (PM-6) has no place for it, so the payment could only fail;
- the **decoded** network code (`bolt11_decode`'s output, not the string) is the wallet's own network's: `tbs` on signet, `tb` on testnet, `bcrt` on regtest (`wrong_network`). `bs` and `tb4` are refused on every network. `lntb` is accepted on either testnet. The route-hint check below separates them, since a testnet3 host is not the payer's host;
- it is not expired at the wallet's clock (`expired`), and PM-4a's checks of its expiry pass (`expires_too_late`, `maybe_paid`);
- it carries `payment_secret` (`has_payment_secret` = 1) and an amount (`not_an_invoice`);
- it sets no feature bit the wallet does not know as required (`not_an_invoice`);
- its route hint names the payer's own host as the one hop (open point PM-OP-1: the reason for an invoice that does not, until `local-api.md` 17 gains one, is `no_channel`);
- `amt_in` (the amount plus the fee) is at most the payer's `can_send_sat` (`not_enough_balance`). `amt_out` (the invoice amount, in msat) is at least `1000 · payment_min_sat` and at most `1000 · payment_max_sat` (`terms.md` 4.6; `below_payment_min`, `above_payment_max`). It is the same amount, in the same unit, that the host checks (PM-10 step 5). The fee is within the person's routing limit (`over_routing_limit`);
- `c` is at most `CLTV_MAX` − the incoming delta of PM-6 − `PAY_PAD`, so that `h_in ≤ tip + CLTV_MAX`, with `CLTV_MAX` = 2,016 blocks, proposed [U: the common implementations' bound] (`not_an_invoice`). An invoice cannot lock the payer's payment for longer;
- no `payment_out` of the wallet for the same `payment_hash` is pending or `done`. If one is, the request returns that payment and sends nothing, as for a repeated `request_id`, so one invoice is not paid twice by two requests. PM-4a keeps those records;
- `tip < host_stop_credit(payer)`, and `h_out ≤ host_force_by(payer)`, computed from the payer's own `exit_plan` (`exit.md` 4.4). Past either, the host refuses the payment (PM-12), so the payer refuses first (`too_close_to_end`).

**PM-4a. One invoice is paid once.** An invoice is known by its payment hash. The wallet keeps 16 payments (`payment_out`; `GZ_PAY_MAX_OUTP`), to members and to the wider network together. A new payment takes, in this order, an unused record; the record of a `failed` payment (nothing was paid by it); a record that may be forgotten.
- **When a record may be forgotten.** A `done` payment's: only when its invoice has expired by the wallet's clock **and** the tip is past the payment's own expiry `h_out`. A `pending` one's: never, also when its channel has ended on chain (D-fix463-2); the host's alone has one exception (HP-7, D-fix462b-2). `h_in` is only the first block at which the payer's own claim can be sent; until that claim is buried the host, with the secret, can still take the output, and the record is then the only proof of a payment that took money. No part of this wallet watches a payment's output to its end yet; the piece that builds the claims on chain ends these records, `done` or `failed`. A record whose invoice's expiry is not known (a test build older than this rule): never.
- **The mark.** The record that takes the place keeps the latest expiry of the paid invoices that the place has held (of any that is not `failed`), saved in the same batch as the new payment and carried on by every later record there. An invoice that expires at or before a mark is refused (`maybe_paid`), whatever the clock says: it may be the one forgotten, and nothing on record can tell. A clock that ran ahead by some time while a record was forgotten therefore refuses honest invoices for up to that time once it is right again, at most 7 days and one hour more than the clock was ahead. Nothing clears a mark; the remedy is an invoice that expires later, within the bound.
- **The bound.** An invoice that expires more than 608,400 seconds (7 days and one hour) after the wallet's clock is refused (`expires_too_late`; `GZ_PAY_EXPIRY_MAX_S`, D-payonce-2): its record would be held that long, and with no bound for ever. 7 days is the longest this wallet makes (`local-api.md` 17); the hour is for two clocks that differ.
- **No record free.** The payment is refused (`records_full`) with nothing saved, and the person is told what to wait for: `pending`, how many payments still on their way hold a record (each frees one when it ends), and, if waiting alone will free one, `free_at` and `free_block`: a time **and** a block, both of which must pass. The longest such wait is what is left of 7 days and one hour, or of `h` (at most 2,016 blocks, about 14 days; about 8 to 16 hours for the invoices this wallet makes), whichever ends later. When every record is `pending` no date is given, because there is none: the payee answers, or the payment ends on chain. When every record is a `done` one of a test build older than this rule, the answer has neither a number (`pending` 0) nor a date: that wallet never pays again. A payment refused at any point leaves every record as it was.
- **After a restored backup** (D-payonce-4). What was paid between the backup and the restore is on no record, and nobody but the payee and the host could tell the wallet. A channel from before the restore pays nothing (CN-9), but one opened since does. So a restored wallet refuses (`maybe_paid`) every invoice that expires no later than 7 days and **three** hours after the restore: any invoice it can have paid before then expires by that moment, by the bound, and two hours of slack (`GZ_PAY_RESTORE_SLACK_S`, the chain's own tolerance for a clock) are left for an old machine whose clock ran ahead of the new one's.
  - **When the restore was** is not one clock's word (D-fix463-1): a restore is often made on a new or reset machine, whose clock may be years behind. The restore is **dated** at the first new tip at which three things hold. The clock and the chain agree: the time in the tip's header is at most two hours ahead of the clock and at most one day behind it. And **the chain has shown that it is past the restore** (rev463c M1): it holds, buried and in this run, the funding of a member's channel made since. That channel's member key is of the epoch the restore drew at random, and the funding's output commits to that key, so no such funding, and no block on top of it, is older than the restore. Without this a clock and a chain that are both behind agree on a past moment, and a chain that catches up meets every wrong clock on its way. A funding that the wallet no longer watches (it lets go at 100 blocks) counts only if it was reported Live in this run: after a restart nothing says that the chain now asked holds it (rev463d L1). It costs little: a channel from before the restore pays nothing (CN-9), so there is nothing to pay over earlier; the new channel pays from the first block after its factory is Live. The moment is then the latest of three: the clock at the restore, the clock now, the tip's time. It is saved (`restore_dated`, `journal.md` 9) and later starts know it.
  - **A clock that was ahead at the restore** is believed too, and invoices are refused for as long as it was ahead: restore the backup again with the clock right.
  - **Until the restore is dated every invoice is refused** (`maybe_paid`), over later starts too. So a clock that says 0, a clock that is wrong, a chain still catching up and a chain that does not answer all close the wallet's payments; none opens them.
  - An invoice of `t` seconds can be paid from 7 days and three hours less `t` after that moment: one of 7 days after three hours, one of an hour after 7 days and two hours, every one after 7 days and three hours.
  - What is left: the clock that **paid** ran more than two hours ahead; or, at the restore, the clock and the chain were behind together (a chain node on the same machine takes no block more than two hours ahead of that machine's clock, so while it catches up under a wrong clock it can agree with it). An invoice paid by a test build older than the bound may expire later than the guard reaches. A copy of the data folder put back by hand is not recognised as a restore (`journal.md` 8.2) and has no such protection.

*Why no invoice is paid twice.* The invoice of a payment on record, not failed, is refused by its hash. One no longer on record was forgotten when its place was taken, so its expiry is at or before that place's mark, and marks only grow: it is refused as expired, with the clock set back and after any restart. The expiry is the one the payee signed, read by the node from the signed string. An invoice made anew with an old hash and a later expiry is another invoice: a person who pays it after the first was forgotten pays again; while the first is on record it is refused.

**PM-8. Sending.** For a `POST /api/v1/payments` that passed PM-4 and its confirmations (`local-api.md` 17):
1. The payer journals the `payment_out` record (`journal.md` 9.2): its `request_id`, the invoice, `payment_hash`, `amt_in`, `h_in`, the channel and state `pending`. This is **before** it sends `update_add_htlc`. A second request with the same `request_id` returns the same payment and sends nothing (SL2-C2).
2. It sends `update_add_htlc` and runs the update as `channel.md` 9, mirrored: the payer's S1 to S3. The payer's own outgoing payment needs no cap of its own (`channel.md` 7.3, final paragraph).
3. On the host's `update_fulfill_htlc`, it checks SHA256(preimage) = `payment_hash`, journals the preimage in `payment_out`, and runs the removal round. The payment is `done` once the removal is irrevocably committed. The preimage is the payer's proof of payment.
4. On `update_fail_htlc`, it decodes the failure (PM-15) and marks the payment `failed` with that reason once the removal is irrevocably committed.

**PM-9. The payer has no on-chain deadline.** If `ch_in` goes on chain with the payment pending, the payer reclaims it after `h_in` by the timeout path (`exit.md` P-1 step 5). If nothing is on chain at E, the design-2 payout pays the payer its whole channel output, pending payment included (P-1 step 6). Either way the payer loses at most what it chose to pay. The point 9 narrowing of `docs/SLICE-2-PLAN.md` (S2-D16) applies.

## 5. The host forwarding

**PM-10. The host's checks**, in this order, on an `update_add_htlc` from the payer that is irrevocably committed on `ch_in`. Nothing is forwarded before that, as BOLT 2 requires [U: BOLT 2, "Normal Operation"]. Each failure fails the payment back on `ch_in` with the BOLT 4 code in brackets (7):
1. the onion decrypts and its HMAC verifies (`invalid_onion_hmac`, `invalid_onion_key`, `invalid_onion_version`, through `update_fail_malformed_htlc`); its payload is a valid hop-1 payload (`invalid_onion_payload`);
2. `short_channel_id` is the alias of a live member channel of this host (`unknown_next_peer`);
3. `ch_out` is in a design-2 factory, its channel engine is not frozen, failed or leaving, and the payee is connected (`temporary_channel_failure`);
4. **the stop dates:** (a) `tip < host_stop_credit(payee)`; (b) `tip < host_stop_credit(payer)`; (c) `h_out ≤ host_force_by(payer)` (`channel_disabled` for each). (a) is `exit.md` 4.4's rule. (b) and (c) are PM-12;
5. **the payment limits** of the frozen terms, in msat: `1000 · payment_min_sat ≤ amt_out ≤ 1000 · payment_max_sat` (`amount_below_minimum`, `temporary_channel_failure`), and the payee's pending incoming value, with this payment, at most `1000 · max_in_flight_sat` (`temporary_channel_failure`) (`terms.md` 4.6, register row 171). The limits apply to `amt_out`, the amount the payee receives, whichever member pays. The fee is the host's own and is not counted;
5a. **the expiry bound:** `h_in ≤ tip + CLTV_MAX` (`expiry_too_far`, 0x0015 [U]);
6. **the fee:** `amt_in − amt_out ≥ fee_base_msat + ⌊amt_out · fee_proportional_millionths / 10^6⌋` (`fee_insufficient`);
7. **the deltas.**
   - The incoming delta (decision S2-D9, option (a), plus one A; PM-D8; plus D, 2026-12-21): `h_in − h_out ≥ (n(payer) + 2)·A + (B − 1) + M_host + D` (`incorrect_cltv_expiry`). D is the claim delay of the payee's channel (`channel.md` 5.1 CE-1): the host's own HTLC-timeout toward the payee waits D blocks after its commitment confirms, so the payee may claim with the secret that much later (CLAIM-SAFETY 1.4: "cltv_expiry_delta toward members grows by D"). Without it the host pays the payee and loses `amt_in` to the payer's timeout, its own money.
   - The outgoing expiry: `h_out ≥ tip + (n(payee) + 1)·A + (B − 1) + M_host + A` (`expiry_too_soon`), the payee's own L8a at the host's tip: `exit.md` H18, the host's own delta toward the payee at `M_host`, plus the release margin A. Whatever expiry a payer writes, the host's date for `ch_out` (PM-13) is then at least A blocks after the offer, and an answering payee settles or fails the payment back by its own L8a date, A blocks before the host's, so no payer can make the host force the payee's channel (I-2, 2026-12-21, fix round 1; no longer the payee's M, which only the payee's own route needs). It still spares a payment the payee would fail;
8. **the channel limits toward the payee**, which the host (writer) MUST keep so that the payee never has to refuse (`channel.md` 7.3, 7.4): L2, L2a, L3, L4, L5, L6 and L10 as the payee will compute them, and CH-14's host floor (`temporary_channel_failure`).

**PM-11. Forwarding.** When every check passes:
1. The host journals the `forward` record (`journal.md` 9.2): `ch_in` and its HTLC id, `ch_out` and the HTLC id it will use, `payment_hash`, `amt_in`, `amt_out`, `h_in`, `h_out`. The batch is anchored. This is **before** the outgoing `update_add_htlc` (decision S2-D4, register row 207).
2. It sends `update_add_htlc` on `ch_out` with the onion's next layer and runs the update (`channel.md` 9.3). While `ch_out` keeps a version the host took back at a refusal (`channel.md` 7.4), the offer **waits** and is not failed for it; PM-10's dates are checked again at each step and bound the wait (D-refuse-2).
3. **On the payee's `update_fulfill_htlc`**, the host checks the preimage against `payment_hash` and journals `forward_preimage` (`journal.md` 9.2), in an anchored batch, **on receipt**. The batch MUST come before, or be the same batch as, the host's record of any commitment that contains the fulfil's removal: its mirror of S2 on `ch_out`, saved on the payee's `commitment_signed`. So it also comes before the host's next `revoke_and_ack` or `commitment_signed` on `ch_out`, and before anything on `ch_in` (S2-D4).
   **Why that trigger** (fix round 1). At `channel_reestablish` the host reports its `next_commitment_number` from its **stored** state, and BOLT 2 makes the payee resend an update only if the host reports the commitment covering it as not received [U: BOLT 2, "Message Retransmission"]. Suppose the host stored the payee's `commitment_signed` covering the fulfil, without the preimage, and then crashed. On reconnection it would report that commitment as received. The payee would resend neither the commitment nor the fulfil, and the preimage would be lost. The payer reclaims after `h_in`, and the host has paid the payee.
4. It then sends `update_fulfill_htlc` on `ch_in` and runs both removal rounds. It never removes the payment from `ch_out` before `forward_preimage` is on record.
5. **On the payee's `update_fail_htlc`** (or `update_fail_malformed_htlc`), it runs the removal on `ch_out`. Once that is irrevocably committed, it fails the payment on `ch_in`, wrapping the payee's failure as BOLT 4's intermediate node does [U: BOLT 4 "Returning Errors"], and journals `forward_resolved`.

**PM-12. Why the host checks the payer's side too.** These rules protect the host's own money only. A member's safety MUST NOT depend on them (`exit.md` 9, "its safety MUST NOT depend on them").
- *The incoming delta* (S2-D9, plus one A). The host has its own timeout on `ch_out` on chain by `h_out` (PM-13). The payee can still claim with the secret until that timeout confirms, which takes up to one A after `h_out`. So the host can learn the secret as late as `h_out + A`. It must then be able to claim the payment from a silent payer on chain before `h_in`. That needs the payer's whole path, `n(payer) + 1` confirmations, after that A. Without it, the host pays the payee and cannot collect from the payer (scenario R2-4 of `docs/SLICE-2-PLAN.md`, the host's loss).
- *The payer's stop date* (new here; decision PM-D3). Under design 2, if `ch_in`'s output is still unspent at E, the payout pays the payer its whole channel output, pending payments included (`exit.md` P-1 step 6). So a payment the host forwarded from a payer whose factory reaches E unresolved is paid to the payee by the host and kept by the payer. `host_stop_credit(payer)` bounds it as it bounds credit toward a member. The host MUST also not forward when `h_out > host_force_by(payer)`: a secret learned at `h_out` must leave time to force the payer out with the claim before E.

**PM-13. The host never keeps a payment it can resolve.** The host MUST fail back on `ch_in` any payment it does not forward. It MUST fulfil upstream at once a payment whose secret it holds (PM-11 step 4), and it MUST go on chain for `ch_in` by `go_on_chain_by(h_in)`, computed at its own `M_host`, when the payer neither fulfils nor removes it (`channel.md` 7.3, "The host's own timing").

**The outgoing side** (fix round 1). The host MUST go on chain for `ch_out` by `h_out − (B − 1) − (n(payee) + 1)·A − M_host`, that is `go_on_chain_by(h_out)` at the payee's depth and `M_host`, when the payee has neither fulfilled nor failed the payment and the host holds no secret for it. It forces the payee's path and its own current commitment, so that the payment output is on chain and its timeout can be broadcast at `h_out`. Without this rule, a host that waits for `h_out` takes another `n(payee)·A` blocks to reach the output. A payee colluding with the payer can then claim with the secret about 30 blocks after `h_out`, leaving the host too little time before `h_in` to claim upstream. The host's loss repeats up to `max_in_flight_sat`.

Both cases are the host's own money.

## 6. The payee

**PM-14. Final-hop checks**, on an `update_add_htlc` from the host, before the payee commits it (signs a commitment that contains it), in this order. "Fail back" and "refuse" are `channel.md` 7.4's.
1. **The channel's limits**: L1 to L7 and L10 (`channel.md` 7.3). A failure **refuses** (`update_refused`), except as 7.3 says;
2. **the onion** (on the committed payment): it decrypts with `node_key(ch_out)`, its HMAC verifies, and it is a valid final payload (`invalid_onion_*`, `invalid_onion_payload`);
3. **the invoice**: `payment_hash` names an `invoice` record of this channel that is not expired and not already paid, and no other payment for the same hash is committed on this channel and not failed (`incorrect_or_unknown_payment_details`). A second payment for the same hash, whether the first is fulfilled or still pending, fails, so an invoice is paid once;
4. **`payment_secret`**: present, and equal to the invoice's, compared in constant time (`incorrect_or_unknown_payment_details`);
5. **the amount**, all in msat: `total_msat` = `amt_to_forward`, as BOLT 4 requires of a node without `basic_mpp` [U]; `amt_to_forward` at least the invoice amount and at most twice it; the HTLC's `amount_msat` at least `amt_to_forward` (`incorrect_or_unknown_payment_details`; `final_incorrect_htlc_amount` for the last) [U: BOLT 4, final node requirements];
6. **the expiry**: `outgoing_cltv_value` at most the HTLC's `cltv_expiry` (`final_incorrect_cltv_expiry`); the HTLC's `cltv_expiry` at most `tip + CLTV_MAX` (PM-4) (`incorrect_or_unknown_payment_details`); and **L8a**, `h ≥ tip + (n(payee) + 1)·A + (B − 1) + M_host + A`, with the tip before `host_stop_credit(payee)` (`incorrect_or_unknown_payment_details`, as R2-3 expects). L8a is checked at commit (`channel.md` 9 step 2) and again at release (PM-16). L8b (the own route, with M) is not asked here: a payment without it waits for the host to go first (I-2, 2026-12-21). `FINAL_SLACK` and `PAY_PAD` (PM-2, PM-6) leave room for blocks in between. L8a is the payee's own rule, computed from its own constants (`M_host` and A included). It never relies on the host's H18 or on PM-10.

Checks 2 to 6 run once the payment is irrevocably committed, and a failure **fails back** (`update_fail_htlc`). Check 1 runs at commit, as `channel.md` 7.3 says.

**PM-15 is in section 7.**

**PM-16. Releasing the secret.** The payee sends `update_fulfill_htlc` only when:
- checks 2 to 6 have passed and L1 to L10 hold again at release, L9 included: irrevocably committed, every earlier host commitment revoked, and above `UNPROTECTED_MAX` a counting copy's acknowledgement (`channel.md` 7.3, 9.2 CH-12);
- **and** the `release` record (S4) is journaled in an anchored batch (`channel.md` 9.4).

If L9 cannot be met before L8a's date, it fails the payment back; so the payee never releases at or after the host's PM-13 date toward it, which falls A blocks after L8a's. Once released, the payment is the payee's to claim on chain by `go_on_chain_by(h)` if the host does not remove it (`exit.md` P-1 step 4, moved into Slice 2 by S2-D3) only while its own route (`channel.md` L8b) is open, that is at or before `go_on_chain_by(h)` at its M (fix round 2); once the tip has passed that date the payee has no own-route move, since its own commitment would lose the payment to the host's direct timeout: it waits for the host to go first (CLAIM-SAFETY 1.4, 1.5; the hold, CE-3, is not built; I-2, 2026-12-21).

**PM-17. Credit.** The payee's balance counts the payment once the fulfil's removal round is irrevocably committed. Its screen shows the payment `pending` until then.

## 7. Failure codes

**PM-15.** The BOLT 4 failure codes used, who sends each, and what the payer's API shows [U: code values from BOLT 4's failure-message table, re-checked in SL2-C4a]. Failure messages carry no `channel_update`: the channels are unannounced (`channel.md` CN-6). The UPDATE-flagged codes (0x1007, 0x100b to 0x100e, 0x1014) keep their `channel_update` length field, set to 0 with no bytes following [U: SL2-C4a confirms a zero length is accepted]. Their other fields (`htlc_msat`, `cltv_expiry`, `flags`) are as BOLT 4.

| Code | Value | Sent by | Case | Payer's `reason` (`local-api.md` 17) |
|---|---|---|---|---|
| `invalid_onion_version`, `invalid_onion_hmac`, `invalid_onion_key` | 0xc004, 0xc005, 0xc006 | host or payee, by `update_fail_malformed_htlc` | Unreadable onion | `failed` (no reason shown beyond "the route failed") |
| `invalid_onion_payload` | 0x4016 | host or payee | Bad payload | as above |
| `unknown_next_peer` | 0x400a | host | No such alias | `no_channel` |
| `temporary_channel_failure` | 0x1007 | host | Payee offline, channel not usable, limits | `host_offline` when the payee is offline, else `above_payment_max` or `failed` |
| `channel_disabled` | 0x1014 | host | Past a stop date (PM-10 step 4) | `too_close_to_end` |
| `amount_below_minimum` | 0x100b | host | Below `payment_min_sat` | `below_payment_min` |
| `fee_insufficient` | 0x100c | host | Fee short | `failed` (a payer bug) |
| `incorrect_cltv_expiry` | 0x100d | host | Incoming delta short | `failed` (a payer bug) |
| `expiry_too_soon` | 0x100e | host | Outgoing expiry short (PM-10 step 7) | `too_close_to_end` |
| `expiry_too_far` | 0x0015 | host | `h_in` beyond `tip + CLTV_MAX` (PM-10 step 5a) | `failed` (a payer bug) |
| `incorrect_or_unknown_payment_details` | 0x400f | payee | Unknown, paid or expired invoice; wrong secret or amount; L8 | `failed` |
| `final_incorrect_cltv_expiry`, `final_incorrect_htlc_amount` | 0x0012, 0x0013 | payee | Payload and HTLC disagree | `failed` |

`update_refused` (`channel.md` 7.4) is a channel message, not a BOLT 4 failure. A payment the payee refused is never committed toward it, so the host fails the payer's payment back with `temporary_channel_failure`.

## 8. What is saved before what is sent

In addition to the channel's S1 to S5 on each channel (`channel.md` 9.4). Every record is in `journal.md` 9.2.

| # | Role | Before | Journals | Anchored |
|---|---|---|---|---|
| P1 | Payee | returning the invoice | `invoice`: preimage, `payment_secret`, amount, `c`, expiry, channel | Yes |
| P2 | Payer | `update_add_htlc` on `ch_in` | `payment_out` with its `request_id` | Yes |
| P3 | Host | `update_add_htlc` on `ch_out` | `forward`: the in → out link | Yes |
| P4 | Host | its record of any commitment containing the fulfil's removal (its S2 mirror on `ch_out`), in an earlier batch or the same one; so also its next `revoke_and_ack` or `commitment_signed` on `ch_out`, and anything on `ch_in` | `forward_preimage` | Yes |
| P5 | Payee | `update_fulfill_htlc` | `release`: the channel's S4 | Yes (`channel.md` 9.4) |
| P6 | Payer | showing `done` | the preimage in `payment_out` | No |
| P7 | Host | failing back on `ch_in` after a downstream failure | `forward_resolved` | No |

**Why P2 to P4 are anchored.** A journal rolled back without a restore (a copied data folder) must not make the payer send one `request_id` twice, or the host forget a link or a learned secret. The mark file detects that rollback, and the wallet then treats its channels as restored (`channel.md` CN-9).

## 9. Restart rules, by role

The matrix of `docs/SLICE-2-PLAN.md` 4.2 is the test list for these rules. A program killed at any point, then restarted, follows them, and BOLT 2's retransmission at `channel_reestablish` does the rest [U: BOLT 2, "Message Retransmission"].

**The payer.**
- A `payment_out` that no journaled commitment contains (no S1 or S2 with its add) was never committed. Both sides forget uncommitted updates at reconnection, so the payer re-adds it **once**, with a fresh onion, if PM-4's checks still pass. Otherwise it marks it `failed`. It never adds a second payment for one `request_id` while the first is in any commitment.
- A `payment_out` whose add is committed waits for the host's fulfil or fail, which the host retransmits.
- PM-4a's records and marks are in the journal with the payments: a restart forgets nothing. A restore does; what is refused then is PM-4a's last point.
- A preimage received but not yet journaled is received again: the host retransmits its `update_fulfill_htlc` until the payer's `revoke_and_ack` acknowledges it.

**The host.**
- An incoming payment committed on `ch_in` with no `forward` record was never forwarded (P3 is saved before the send). The host runs PM-10 again, at the current tip, and forwards or fails it back.
- A `forward` whose outgoing add is in no journaled commitment of `ch_out`, current or earlier, is re-added once, with the same link, if PM-10 still passes. Otherwise it is failed back on `ch_in`.
- A `forward` whose outgoing payment was removed from `ch_out` by a failure, irrevocably committed, and has no `forward_resolved` is failed back on `ch_in` at once with the stored failure. It is never re-added.
- A `forward_preimage` on record is fulfilled upstream at once (PM-11 step 4), and retransmitted on `ch_out`'s removal as BOLT 2 requires.
- A fulfil received on `ch_out` but not journaled is received again. P4 is saved no later than the host's record of the payee's `commitment_signed` that covers the fulfil. So a host without P4 reports that commitment as not received in `channel_reestablish`, and BOLT 2 makes the payee resend the update [U].
- A `forward` still unresolved on `ch_out` at `go_on_chain_by(h_out)` (PM-13) starts the host's forced exit of the payee at once.
- After a **restore**, `safety-rule.md` H22 applies (#167): the host publishes no commitment of its own, and forces no member out, until its guard proves its records current (register row 183; piece SL2-C3c).

**The payee.**
- An `invoice` on record survives; one not on record was never returned (P1).
- A committed incoming payment with no `release` record is checked again (PM-14 checks 2 to 6) and released under PM-16, or failed back by L8's date.
- A `release` on record whose payment is not yet removed: the payee retransmits `update_fulfill_htlc`. If the host has not removed the payment by `go_on_chain_by(h)`, the payee goes on chain at once (`exit.md` P-1 step 4; the late cell of 4.2), but only while its own route (`channel.md` L8b) is open, that is at or before `go_on_chain_by(h)` at its M (fix round 2); once the tip has passed that date the payee has no own-route move, since its own commitment would lose the payment to the host's direct timeout: it waits for the host to go first (CLAIM-SAFETY 1.4, 1.5; the hold, CE-3, is not built; I-2, 2026-12-21).

**Every role** completes no commitment twice under different nonces and keeps the channel's S1 to S5 rules (`channel.md` CN-7 to CN-9, 9.4).

## 10. Payment states

`local-api.md` 17's states, as each role derives them from its journal alone (piece SL2-C5):

| State | Payer | Payee | `back_by` shown |
|---|---|---|---|
| `pending` | `payment_out` saved; not yet fulfilled or failed, irrevocably | A committed incoming payment not yet credited (PM-17); a released one whose own route has closed stays `pending`, waiting for the host to go first (I-2) | Payer: `h_in`. Payee, once released: `go_on_chain_by(h)` while its own route is open, else `h − A` (I-2) |
| `done` | Fulfil received and its removal irrevocably committed | Fulfil's removal irrevocably committed | — |
| `failed` | Failure received and its removal irrevocably committed, or refused before any add | Failed back, or refused | — |
| `stuck` | Pending with `tip ≥ h_in − A`, the host neither fulfilling nor failing | Released, with `go_on_chain_by(h) − A ≤ tip ≤ go_on_chain_by(h)` (its own route still open) and not removed; never once that route has closed, when its own move would lose the payment (I-2) | As `pending`, with `may_need_chain: true` |

The host's forwarding states are internal (`forward` and its resolution). The host's API shows them only in its own history.

## 11. Who publishes a requested close; the host's restore rule

- **A member's `close_request`** (`exit.md` CH-21; `channel.md` 13.1): the host answers within `close_answer_blocks` by publishing the member's path and its current commitment, and pays for it, as for a forced exit (register row 184, "the host, as for a forced exit"). `channel.md` draft 1.3 (#176) already says there is no cooperative close of the channel output in 1.0.0. This document adds nothing to that except the payments: payments pending on the published commitment resolve as `exit.md` P-1, and the host fails back upstream every payment it forwarded toward that member and cannot resolve on chain before `h_in`.
- **The host's restore rule** (register row 183) is `safety-rule.md` H22, specified by DESIGN-2-BUILD S4 (SR-10, #167). For payments it means one thing: a restored host forwards nothing and fulfils nothing until its guard proves its records current, since a `forward` or `forward_preimage` it lost may be newer than its backup. Members never rely on H22.

## 12. The designer, the docs and our code, point by point

Classes as `docs/SLICE-2-PLAN.md` 2: MATCH, DEVIATION (deliberate with its row, or by accident), GAP, CONFLICT. Quotes are at most 15 words.

| # | Designer or docs (route: words) | Ours (spec; code) | Class |
|---|---|---|---|
| 1 | 1242/1: "the LSP is effectively always a sender, while the client is always a receiver" | Payments both ways between members, through the host (PM-5). The designer's sentence is about the pseudo-Spilman leaf's liquidity, not payment direction | MATCH (our channel is bidirectional, `channel.md` 9) |
| 2 | 1242/1: the LSP "provides access to the rest of the Lightning Network to its clients" | Member to member in Part 1; the wider network in Part 2 | GAP in code; specified in Part 2 (Slice 5) |
| 3 | 1143/1: "forces HTLCs terminating at the client to have their minimum final CLTV delta" raised | `c ≥ (n + 1)·A + (B − 1) + M_host + A + FINAL_SLACK` (PM-2, I-2), the floor `(n + 1)·A + (B − 1) + M_host + A` checked again at the final hop (PM-14 step 6, L8a); `bolt11.c:303` and `:609` default `c` to 18 | MATCH, because every path transaction has nSequence 1 (C8). 1242/1 asks for "the total Decker-Wattenhofer `nSequence` locktimes, plus margin", so PM-2 refuses any path with a larger delay (fail closed), and `FINAL_SLACK` is the margin. The import's default is closed by PM-2's own check |
| 4 | superscalar.win `#blip-56/overview`: "inflates both: min_final_cltv_expiry in BOLT 11 invoices" via `factory_early_warning_time` | Path-based `c`, no early-warning time; design 2 pays a pending payment to the member at E (`exit.md` P-1 step 6) | CONFLICT between the docs page's LSP-timeout model and design 2, already decided: ours (rows 1, 109; `docs/SLICE-2-PLAN.md` point 14); no code change |
| 5 | 1143/16: "participants ***MUST*** drop the construction onchain" when an HTLC's time runs short | The payee goes on chain by `go_on_chain_by(h)` for a released payment while its own route is open (PM-16; `exit.md` P-1, moved into Slice 2 by S2-D3); without it, it waits for the host (I-2; CLAIM-SAFETY's drop, D-claimsafe-20, not built); the host for its own (PM-13) | MATCH, with S2-D16's narrowing for the member and D-claimsafe-20's reading |
| 6 | 1143/16: "forwarded HTLCs from the LSP to client may need to be split at that hop" | No multipath: one channel per member per factory, `basic_mpp` not set (PM-2) | DEVIATION, deliberate (S2-D8) |
| 7 | 1143/1: "The LSP gets earnings from routing fees" | The host's fee from the terms (types 66, 68), in the route hint (PM-2), checked by the host (PM-10 step 6) | MATCH |
| 8 | Designer and docs silent on invoices, route hints, aliases and onions | BOLT 11 through the import (PM-1), one route hint (PM-2), BOLT 4 onion (PM-6); no onion code yet (`IMPORT.md:62`) | GAP in code, specified here; code now (SL2-C4) |
| 9 | Designer silent on the host's incoming-side delta; BOLT 4 has it [U] | PM-10 step 7 (S2-D9) | GAP closed here, host's money only |
| 10 | Designer silent on a payer's in-flight payment at E | PM-12: under design 2 the payout pays it to the payer; the host stops forwarding from it at `host_stop_credit(payer)` and when `h_out > host_force_by(payer)` | GAP found here, host's money only (PM-D3) |
| 11 | Designer silent on persistence of forwards; lnd's circuit map and Eclair's pending commands keep them (`docs/SLICE-2-PLAN.md` points 31, 32) | P3, P4 (S2-D4) | MATCH with the implementations; GAP in code |
| 12 | `bolt11.c:422`: an invoice without `payment_secret` decodes | PM-4 refuses it | DEVIATION from the import, deliberate (BOLT 11 makes it mandatory) |
| 13 | `bolt11.c:209`: `bs` and `tb4` accepted as prefixes, `tb` tried before `tb4` | PM-2 writes only `lntbs`, `lntb`, `lnbcrt`; PM-4 checks the decoded network code | DEVIATION from the import, deliberate (PM-D6) |

**Trustlessness.** No member check in this document relies on the host. The payee's acceptance rests on L1 to L10 and PM-14. Its release rests on L9 and S4. Its claim rests on `exit.md` P-1 and SL2-D3. The payer's worst case is the amount it chose to send. Every host rule here (PM-7, PM-10 to PM-13) protects the host's own money.

## 13. Design decisions

- **PM-D1 [OPTIONS] The member's node id in invoices** — designer silent; BOLT 4 encrypts the final layer to the invoice's node id — options: (a) the member's per-lobby BOLT 8 key; (b) a per-channel node key; (c) one wallet-wide node key — **(b)**: (a) would put the key that names the member's seat into every invoice a payer may pass on, and (c) links every factory of the wallet; (b) costs one derivation (`docs/notes/keys.md` 12) — revisit with laddering (track G), where an invoice for an old channel stops being payable after a move — code: now (SL2-C1, SL2-B2).
- **PM-D2 [OPTIONS] Where `fwd_delta` lives** — BOLT 7 announces `cltv_expiry_delta` in `channel_update`; our channels are unannounced (CN-6) — options: (a) a lobby term; (b) a channel term in `open_channel`; (c) computed by the payee — **(b)**: it depends on the host's deepest live factory, which no one lobby's terms can know, and the payee cannot see the host's other factories — revisit if hosts run factories of very different depths, where a per-payer delta would shorten payments from shallow members — code: now (SL2-C1, SL2-C3a).
- **PM-D3 [UNCLEAR] The host's exposure on a payer's channel at E** — designer silent; `exit.md` P-1 step 6: a channel output unspent at E pays the member everything, "payments in flight are resolved in the member's favour" — `exit.md` 4.4 stops credit **toward** a member only — options: (a) the host also stops forwarding **from** a member at `host_stop_credit(payer)` and when `h_out > host_force_by(payer)`; (b) accept the loss as the host's risk — **(a)**: it is the host's money, and without it a payer near E could pay a colluding payee for free at the host's cost; no member relies on it — revisit never — code: now (SL2-C3a); a host-side test in the simulator: a payment forwarded at `host_stop_credit(payer)` refused, one block before accepted.
- **PM-D4 [OPTIONS] The payer's own `too_close_to_end`** — `local-api.md` 17: "the deadline would pass the exit time plus margin"; the payer has no deadline of its own (PM-9) — options: (a) predict the host's refusal from the payer's `exit_plan` (PM-4); (b) no payer check; the host's `channel_disabled` maps to it — **both (a) and (b)**: (a) spares a round trip; (b) covers the payee's side, which the payer cannot see — revisit never — code: SL2-C2.
- **PM-D5 [OPTIONS] Invoices without an amount** — BOLT 11 allows them — options: allow; refuse in Slice 2 — **refuse**: L2, L5 and L6 are checked against an amount at issue, and an open amount makes the early check meaningless — revisit when a use needs them (donations, LNURL-style) — code: none now.
- **PM-D6 [DEVIATION] Network prefixes** — BOLT 11 [U]: `lntbs` signet, `lntb` testnet (both testnets), `lnbcrt` regtest; the import also accepts `lnbs` and `lntb4`, and reads `lntb4…` with an amount as `tb` [C: `bolt11.c:209-224`] — options: accept the import's set; only BOLT 11's, by string; only BOLT 11's, by the decoded code — **only BOLT 11's, for the wallet's own network, by the decoded network code** (fix round 1): a string check cannot tell `tb4` from `tb` with an amount starting with 4, and the route hint separates the two testnets — revisit if BOLT 11 assigns testnet4 its own prefix — code: SL2-C2 (decode), SL2-C1 (encode).
- **PM-D7 [UNCLEAR] Final-hop amount bounds** — BOLT 4 [U]: the final node "SHOULD fail" an amount above twice the expected — options: fail above twice; accept any overpayment — **fail above twice**, as BOLT 4 — revisit never — code: SL2-C1.

Added in fix round 1 (2026-12-08, reviews rev178a and rev178b):

- **PM-D8 [DEVIATION] One A more than S2-D9's incoming delta** — S2-D9 option (a): `(n(payer) + 1)·A + (B − 1) + M_host` — options: (a) as S2-D9; (b) one A more; (c) the host goes on chain for `ch_out` one A earlier — **(b)**: the payee can claim with the secret until the host's own timeout confirms, which is after `h_out` whatever the host does, so only a larger delta covers that race. (c) does not. It is stricter, and the host's money only. `fwd_delta` rises to 58 blocks at `D_max` = 3 — revisit if the owner's S2-D9 wording is meant to include the race — code: SL2-C3a.
- **PM-D9 [OPTIONS] Block slack in `c`** — designer: "plus margin" (1242/1), and "plus any margin deemed necessary by the receiving side" (1143/16); with `c` at L8's minimum, one block in flight fails the payment — options: (a) no slack; (b) the payee's `FINAL_SLACK`; (c) the payer's `PAY_PAD`; (d) both — **(d), `FINAL_SLACK` = A and `PAY_PAD` = 3**: the first covers blocks during the commitment dances and the tower acknowledgement, the second the payer's view lag — revisit with measured payment times on signet — code: SL2-C1, SL2-C2.
- **PM-D10 [CRITICAL] The host's deadline on the outgoing side (the host's money)** — `channel.md` 7.3's "host's own timing" covers member-offered payments only — options: (a) the host waits for `h_out`; (b) the host goes on chain by `go_on_chain_by(h_out)` at the payee's depth and `M_host` — **(b)** (PM-13): with (a), colluding members take the host's money, repeated up to `max_in_flight_sat`. No member relies on it — revisit never — code: SL2-C3a, with SIM-PM-11.
- **PM-D11 [UNCLEAR] P4's trigger** — S2-D4: "before the host's next revoke_and_ack or commitment_signed"; BOLT 2 retransmission is driven by stored commitment numbers [U] — options: (a) as S2-D4 words it; (b) no later than the host's record of the commitment containing the fulfil — **(b)**, fail closed (PM-11 step 3). It implies (a) — revisit never — code: SL2-C3a.
- **PM-D12 [OPTIONS] An upper bound on expiries** — BOLT 2: `cltv_expiry` below 500,000,000 [U]; BOLT 4's `expiry_too_far` — options: none; `CLTV_MAX` = 2,016 at payer, host and payee — **`CLTV_MAX` = 2,016**: an invoice cannot lock a payer's payment for more than about two weeks — revisit if a factory's remaining life makes 2,016 too long or too short — code: SL2-C1 to SL2-C3a.

Added by job invslots (2026-12-17; #300's LP-2):

- **D-payonce-1 [CRITICAL] The memory of a member's paid invoices** — PM-4 refuses an invoice on record, but 16 records were reused by age — options: (a) keep 16 and forget as HP-D7 (expired by clock and by chain, the expiry kept as a mark), else refuse; (b) a bigger table: the same loss, some payments on; (c) a second list of paid hashes: a new saved structure, and bounded too — **(a)**, with the host's code. The cost: at most 16 payments that do not fail in the time their records are kept, about 8 to 16 hours each at the least, 7 days for a 7-day invoice; after that the wallet says when it can pay again. — revisit before payments are released: 16 may be too few for a person who pays daily with long invoices, and then (c) is due.
- **D-payonce-2 [OPTIONS] The longest expiry accepted** — nothing bounded it, and a record is kept until its invoice expires — options: (a) no bound; (b) 7 days and one hour; (c) 30 days; (d) one year — **(b)**: the longest invoice this wallet makes, which is also Core Lightning's default; lnd and LDK default to one hour, lnd refuses to make one above a year, and Fedimint's gateways cap theirs at one day. No payer's bound was found in another wallet, so this refusal is ours alone, and an invoice of 30 days from elsewhere cannot be paid. — revisit with D-payonce-1's (c), or if such invoices are common.
- **D-payonce-3 [UNCLEAR] Where the invoice's signature is checked** — PM-4 and HP-D5 say it MUST be; the node's commands took the invoice decoded, unchecked — options: (a) each caller checks; (b) the node reads the string and checks — **(b)**: one place, and the expiry PM-4a rests on is then always the signed one. The decoded form stays in test builds, whose tests give altered fields; it is taken first when both are given, so a test build proves nothing about a string unless field 12 (14 for the host) is absent. A payment to the wider network has no node command yet: the one that wires it reads its invoice the same way (`inv_read`). — revisit when `POST /payments` is wired: it hands the string down.
- **D-payonce-4 [CRITICAL] A restored wallet and what it may have paid** — the backup does not hold the payments made after it — options: (a) say it in words and pay; (b) refuse for a week every payment; (c) refuse each invoice that can have been paid before the restore, by the bound; (d) ask the host, who may be the one who gains — **(c)**. — revisit if the journal is one day copied off the machine at each payment.
- **D-payonce-5 [DEVIATION] A payment left pending on a channel that has ended** — the rule asked for is that a pending or unknown payment is forgotten only when its invoice has expired by clock and by height, and HP-7 kept one for ever — options: (a) for ever: 16 withheld payments end the wallet's payments; (b) by clock and height alone, the channel live: the channel still needs the record; (c) by clock and height (`h_in`), and only once the channel has ended on chain — **(c)**, its expiry kept as a mark like any other. **Withdrawn, 2026-12-31: see D-fix463-2.**
- **D-payonce-6 [OPTIONS] Where the expiry and the mark are kept** — options: (a) new fields, a new layout and tag; (b) fields of `payment_out` that this kind of payment does not use, as HP-7 did — **(b)**: no layout change; a record written by an older test build has no expiry and is never forgotten. — revisit at the next layout change.
- **D-fix463-1 [DEVIATION] When a restore was** — D-payonce-4 rests on it, and the guard took one clock reading, open when that clock was behind or said 0 — options: (a) the clock alone, with slack; (b) the latest of the clock and the first tip's time: a node on the same machine that is still catching up gives an old tip, which proves nothing; (c) the first tip that agrees with the clock (at most two hours ahead, at most a day behind), nothing paid until then, the latest of the three times taken and saved; (d) no payment for a week; (e) as (c), and only once the chain has shown the funding of a channel made since the restore; (f) as (c), and never while the chain source says it is catching up, or below the highest height or time on record: a node on the same machine judges "caught up" by the same wrong clock, and what was paid after the backup is on no record — **(e)**, since (c) alone let a clock and a chain that were both behind date the restore in the past, and an invoice could then be paid twice (rev463c M1). The cost: a restored wallet whose clock is wrong pays nothing until it is right; a new channel pays one block after it is Live; the two hours of slack, which also cover a block's header time that is early; and a wallet that is closed between its channel's Live and the next block, or whose clock is wrong from then on, and is started again only when the funding is 100 blocks deep (about 17 hours, no longer watched), is not dated by that channel: it pays nothing until another is opened (rev463d L1: closed, not open). What is left: a chain source that lies, showing the new funding in blocks with old times, together with a clock that is behind. — revisit with D-payonce-4, or if a member's chain is often more than a day behind.
- **D-fix463-2 [OPTIONS] A pending payment on an ended channel** (replaces D-payonce-5's (c)) — from `h_in` the payer *can* claim; until that claim is buried the host still can, with the secret, and the record given up is the only proof — options: (a) never forgotten until its end on chain is told; (b) given up at `h_in` plus the claim delay and the burial: a guess, wrong when the claim is late or was never sent; (c) the output of each payment watched to its burial now: new watches and a new state, which belong to the claims' own piece — **(a)**. The cost: each payment withheld on an ended channel holds one of the 16 records for good, at most 4 a channel; a member pays over one channel, a host over many (HP-10). — revisit when claims on chain settle a payment's record; needed before a host pays many members.
- **D-fix462b-2 [CRITICAL] The host's pending payment on a channel that ended on chain** (departs from D-fix463-2 for the host alone) — a host pays many members and each closed channel would hold up to four of its 16 records for good — options: (a) never forgotten, as D-fix463-2; (b) forgotten as a paid one is (invoice expired by the clock, tip past `h_out`, the expiry kept as the mark), once the host's own view has the channel output's spend buried; (c) each payment output watched to its end — **(b)**. The invoice is still never paid twice: the mark refuses it. What is lost is the host's own line on whether the member took the money; the chain has it. A view that lies about the spend frees a record early and nothing else. — revisit when claims on chain settle a payment's record (c).
- **D-fix462b-6 [OPTIONS] The channel a payment call goes over** — the first bound one was taken, so after a restore the stopped one refused every call (`not_live`) — options: (a) the live one of the invoice's host; with that host away, `host_offline`, though another host's channel is live; (b) the first live one, any host; (c) the newest — **(a)**: (b) hands the invoice to a channel the engine then refuses, and (c) is wrong when the newest is the one that stopped. To be paid with two live ones, the first in the table: the person is not asked yet. — revisit with more than one host at a time.
- **D-fix463-3 [OPTIONS] What a refusal by the mark is called** — `expired` was untrue for an honest invoice — options: (a) `expired`; (b) a new reason; (c) `maybe_paid`, which says what is so and what to do — **(c)**. — revisit with the words of the payment screen.
- **D-fix463-4 [OPTIONS] An invoice with payment metadata** — the import's reader takes feature 48 as understood; the onion carries no metadata — options: (a) send and let it fail; (b) refuse it when it is read; (c) build it — **(b)**, by the field itself, whatever the feature bits say. — revisit when payments to other wallets are released.
- **D-fix463-5 [OPTIONS] One record code for two records** — `0x00040012` was proposed for compaction's `journal_lineage` (`JOURNAL-COMPACTION.md`, no code yet), and `restore_dated` took it — options: (a) `restore_dated` moves; (b) `journal_lineage` moves, to `0x00040018`, free on `main` and every branch on 2026-12-31 (`0x00040014` and `0x00040016` were proposed once and given back, `COMPATIBILITY.md`) — **(b)**: no journal holds a `journal_lineage`, and the code that reads and writes `restore_dated` is built and tested. — revisit when compaction is built: it checks its numbers again first.
- **PM-D13 [OPTIONS] When an invoice's slot is freed** — designer silent; BOLT 11 and BOLT 4 [U]: a final node fails an unknown or already-paid hash with the same code; `journal.md` 9.2's compaction keeps `invoice` "until it has expired and is not pending" — options: (a) free a slot only after the invoice expires (paid or not); (b) free a paid invoice at once, when its payment is credited; (c) take a paid or expired unpaid invoice's slot only when a new invoice needs one, and never while a payment for its hash is on record — **(c)** (PM-3a): (a) keeps a member at 16 receipts per expiry period (an hour to a week), and (b) loses the newest history for nothing. Under (c) the 16 newest stay visible, and a late duplicate fails exactly as it does today. The journal keeps the old record until compaction — revisit when the activity ledger's `received` entry or compaction is built (PM-OP-6), or if the table grows — code: `core/payment/pay_payee.c` `inv_slot`, `core/node/chanpart.c` `view_invoice`; tests `test_payment_slots`, `program_pay_slots`.

Decisions this document applies and does not re-open: S2-D3, S2-D4, S2-D6, S2-D7, S2-D8, S2-D9, S2-D16 (`docs/SLICE-2-PLAN.md` 7); register rows 171, 183, 184, 206, 207.

## 14. Open points

| # | Point | Owner | Recommendation |
|---|---|---|---|
| PM-OP-1 | `local-api.md` 17 has no reason for an invoice whose route hint does not name the payer's host | `local-api.md` (FAST) | Add `not_through_host`; until then `no_channel` |
| PM-OP-2 | Every [U] above: BOLT 4 code values and final-node rules, BOLT 2 retransmission, BOLT 11 prefixes | SL2-C4a | Re-read against the merged BOLTs before SL2-C4b |
| PM-OP-3 | Payments to and from the wider network (the host's own node, PM-5) | Part 2 (Slice 5) | Specified in Part 2, draft 1 (2026-12-15), not reviewed |
| PM-OP-4 | Invoices of a channel left by laddering (PM-D1) | Track G | Fail them with `incorrect_or_unknown_payment_details` after the move |
| PM-OP-5 | `channel.md` draft 1.3, 7.3 ("the host's own timing") computes the host's incoming delta with M, and PM-10 step 7 with `M_host` (58 against 52 blocks at `D_max` = 3 before PM-D8) | `channel.md` (#176 or its successor) | Use `M_host` in both: it is the host's own margin. Until aligned, the host (writer) uses the larger of the two (fail closed) |
| PM-OP-6 | PM-3a: a taken invoice leaves the person's view; the payer's own table (`GZ_PAY_MAX_OUTP` = 16 payments out) is freed by PM-4a only (2026-12-31), which caps payments sent at 16 in the time those records are kept | `local-api.md` 19 (`received`, 1.0.0); a payer-slot piece (SAFE: PM-4's "not paid twice" and PM-8's `request_id` rest on those records) | Write the `received` activity entry with the credit; more records, or a separate list of paid hashes, if 16 payments in a week are too few (D-payonce-1) |

## 15. Tests

The simulator first, as `channel.md` 19. Each asserts outcomes: balances to the satoshi, the payment's state, and txids where anything reaches the chain. Each rule's test also runs with the rule switched off and must then show the loss or the double payment.

| # | Scenario | Pass when |
|---|---|---|
| SIM-PM-1 | An invoice paid once; the same invoice paid a second time | First `done` (payer −(amount + fee), payee +amount, host +fee); second failed `incorrect_or_unknown_payment_details`, balances unchanged |
| SIM-PM-1b | PM-4a: invoice A paid, 16 more, A again; 16 on record, then the clock alone, the chain alone, both; the payer killed at each action of the payment that takes A's place; the clock set back, a restart; 16 withheld; the bound to the second; a restored backup, the clock a day behind, at 0 or against the chain (`test_payment_payer`, `test_payment_extpay`, `test_node`, `test_node_lobby`; the hostile case HH-46) | A paid once at every point; `records_full` with what to wait for and every record byte for byte as before; `expired`, `expires_too_late`, `maybe_paid`; a withheld payment kept, its channel ended or not; after a restore nothing paid until the clock and the chain agree and a channel made since is shown |
| SIM-PM-2 | Paid short; paid with a wrong `payment_secret`; paid with `h` one block short of L8 at the payee's check; paid above twice the amount; two pending payments for one invoice | Each failed back with its PM-15 code; balances unchanged; of the two pending payments, one is `done` and the other failed. At exactly L8, measured at the payee's release: `done` |
| SIM-PM-2b | The payer's view one block behind, and one block mined between the add and the release | `done`, amounts to the satoshi. With `FINAL_SLACK` and `PAY_PAD` at 0, failed |
| SIM-PM-3 | An invoice without `payment_secret`; one whose decoded network is `bs` or `tb4`; a valid `lntb` testnet invoice whose amount starts with 4; one with `c` absent (decodes to 18); one with `c` above `CLTV_MAX` | The payer refuses each but the `lntb4…` testnet invoice, which a testnet payer accepts and pays (PM-4); nothing sent for the refused. The payee's own encoder never produces `c` < L8's delta plus `FINAL_SLACK` (PM-2 check) |
| SIM-PM-4 | The host receives an add with `h_in − h_out` one block short of PM-10 step 7's delta; with `h_out` one block short of the outgoing expiry; with `h_in` one block beyond `tip + CLTV_MAX` | Failed back (`incorrect_cltv_expiry`, `expiry_too_soon`, `expiry_too_far`); nothing offered on `ch_out` |
| SIM-PM-5 | PM-D3: a payment from a payer at `host_stop_credit(payer)`; one with `h_out` one block past `host_force_by(payer)`, and one at it; nobody acts to E | The first two refused (`channel_disabled`), the third forwarded. With the checks removed: the host pays the payee, and at E the payer's payout returns the amount to the payer: the host's loss, asserted to the satoshi |
| SIM-PM-6 | A repeated `request_id`; the payer killed after P2 and after its S1 | One add only, ever; the payment ends `done` or `failed`, never both |
| SIM-PM-7 | The host killed after receiving the payee's fulfil, before P4; after P4; after its S2-mirror batch on `ch_out` with P4 placed in a later batch (the rule switched off) | Before: the payee retransmits, the host journals and fulfils upstream. After: the host fulfils upstream on restart. Rule off: the payee does not retransmit, the payer reclaims after `h_in`, and the host's loss is asserted to the satoshi |
| SIM-PM-8 | The host killed after P3, before the outgoing add; killed after the downstream failure is irrevocably committed, before failing back | First: on restart the add is sent once or the incoming payment failed back; never two outgoing adds for one `forward`. Second: failed back on `ch_in` at once with the stored failure, never re-added |
| SIM-PM-9 | The payee killed after P1, before returning the invoice; after P5, before the fulfil | The invoice is payable once returned; after P5 the fulfil is retransmitted and the payment credited once |
| SIM-PM-10 | Every cell of `docs/SLICE-2-PLAN.md` 4.2 | As that table says |
| SIM-PM-11 | PM-D10: payer and payee collude; the payee holds the payment and claims with the secret on chain as late as it can | The host goes on chain for `ch_out` by `go_on_chain_by(h_out)`, claims upstream before `h_in`, and loses nothing. With the outgoing deadline removed (the host waits for `h_out`): the payee claims about `n(payee)·A` blocks after `h_out`, the payer reclaims after `h_in`, and the host's loss of `amt_out` is asserted to the satoshi. With PM-D8's extra A removed and the host's timeout racing the payee's claim for one A: the same loss |
| SIM-PM-12 | A path with a transaction whose nSequence is above 1 | The payee issues no invoice and fails back a payment on that channel; nothing released |
| SIM-PM-13 | PM-3a: 17, 100 and 1,000 receipts on one channel; a late duplicate of a taken invoice and of a paid one still in its slot; a duplicate on record while a new invoice is issued; an expired invoice paid late; 16 open invoices, and 15 open with 1 held; a reconnection, and a crash and restart of the payee, at every step around the taking | Every receipt credited once, to the satoshi (payer, payee, host's fee); the 16 newest kept, paid; the duplicates and the late payment failed `incorrect_or_unknown_payment_details` with no fulfil sent; a slot with a payment on record or a held invoice never taken; the 17th of 16 open or held refused with nothing saved (`test_payment_slots`, `test_payment_slots_1000`; end to end `program_pay_slots`) |

Regtest: R2-1 to R2-8, R2-13 of `docs/SLICE-2-PLAN.md` 4.1, with this document's codes.

## 15a. The host pays a member's invoice

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Added 2026-12-30 (job hostpay). Not itself reviewed.

**What it is.** The host pays an invoice of the member of one of its channels, over that channel, from its own side of it. There is no payer upstream, no route and no fee: one `update_add_htlc` of the invoice's amount from the host to the member, and the member's `update_fulfill_htlc`. This is how a member of a real factory gets its first balance. Sections 2, 6, 7 and 10 apply to the member unchanged: it is the payee of section 6 and cannot tell this payment from one the host forwards.

**HP-1. The call and the record.** `host_pay(channel, request_id, invoice)`. The host saves the payer's record **`payment_out`** (P2 of section 8: the `request_id`, the invoice, the payment hash, the amount, the expiry, the channel and the payment's id) in one batch with the channel's own records, **before** `update_add_htlc` is sent. No new record code: the host is the payer of this payment, and no member's record changes. The amount is the invoice's, in whole satoshis; `h = tip + c + PAY_PAD` as PM-6 writes it for a payer.

**HP-2. Only the host's own command.** Nothing a peer sends starts, changes or repeats a host payment: no message carries a request to pay, and an invoice is not a message. The one caller is the host's own local command. [C] That command exists in test builds only (`CHP_CMD_HOSTPAY`, `0x7e98`, behind `--test-commands`), and the engine pays nothing over a channel still locked by S-B (`design2` 0, every channel of a release build): **not reachable in a release build until payments are**; it is lifted with them, by the same switch.

**HP-3. Only that channel's member, only its own invoice.** The invoice's route hint's one hop MUST be this host over this channel's alias, and it MUST carry an amount in whole satoshis and a `payment_secret` (PM-3). Where the host knows the member's node key for the channel, the invoice's payee key MUST be that key. Any other invoice is refused with nothing saved: the host pays no invoice of another member over this channel, and none that would need a route. [C] The host's program does not hold the member's `node_key(ch)` today (`core/node/chanpart.c`, the channel's payment configuration): there the host's key and the alias bind the invoice to the channel, and the onion is built for the invoice's payee key, so a payment for any other key cannot be read by that member and is failed back (HP-D6).

**HP-4. The cap, the gate, the host's reserve.** Before anything is saved the host checks, in this order, and refuses with nothing saved when one fails:
1. the channel is a design-2 factory's past the zero-balance gate (L1), not failed or stopped, and connected with `channel_reestablish` done (12.1);
2. the invoice carries an amount in whole satoshis and a `payment_secret` (HP-3), is not expired, expires after every mark (HP-7), and within PM-4a's bound (`expires_too_late`);
3. HP-3's binding to this member and channel, then HP-9;
4. PM-10 step 5's limits of the channel (`payment_min`, `payment_max`, the in-flight limit, the host's own pending payments counted with its forwards);
5. **the cap**: what the member holds or may come to hold (`channel.md` 7.3 L5's sum: its balance, every pending payment toward it, its own pending payments) plus the amount is at most `UNPROTECTED_MAX`, whatever cap the channel's signer is configured with;
6. at most 4 pending payments from the host (7.5);
7. the dates (HP-6);
8. a record is free (HP-7).
Then the channel engine asks what it asks of every offer of the host (`channel.md` 7.1, 7.3, 7.4, CN-17): the zero-balance gate for this credit, L5, the count, **the host's floor** (its reserve and the commitment's fee stay on its side), and no offer while a version is taken back (7.4). An offer the channel engine refuses saves nothing. The member checks the same on its side, as today.

**HP-5. From the host's side only.** The amount leaves the host's balance of that channel and nothing else: no other channel, no other member and no upstream payment is touched, and no forward record is made.

**HP-6. The dates.** The tip MUST be before the member's `host_stop_credit`, `h` at most the host's `host_force_by` for that member, and `h ≥ tip + W + M_host + A` (the member's L8a at the host's tip, PM-10 step 7). `c + PAY_PAD` MUST be at most `CLTV_MAX`.

**HP-7. Once.** A `request_id` on record returns its payment and sends nothing. An invoice (by its payment hash) with a payment on record that has not failed is not paid again (`already_paid`). The member's own rule stands beside it: an invoice is paid once (PM-14 step 2). A payment of the host still `pending` on a channel whose output the host's own view has seen spent, and buried, frees its record as a paid one does: once its invoice has expired by the clock and the tip is past `h`, its expiry kept as the mark, so it is never paid again (D-fix462b-2; built for solo channels in test builds, where the host has that watch).

**A paid invoice is never forgotten while it could be paid again.** The host keeps 16 records (`GZ_PAY_MAX_OUTP`), for all its members together. A new payment takes an unused one, then one of a `failed` payment (nothing was paid by it), then one that may be forgotten (a `done` one: PM-4a, by the same code); a `pending` one never, its channel ended or not. A `done` payment may be forgotten only when **both** hold: its invoice has expired by the host's clock, and the tip is past the payment's own expiry `h`. When it is, the record that takes its place keeps the **mark**: the latest expiry of the paid invoices that place has held, saved in the same batch as the new payment and carried on by every later record there. An invoice that expires at or before a mark is refused (`maybe_paid`), whatever the clock says. With no record free the host refuses (`records_full`) with nothing saved, and says what to wait for, as PM-4a. A command refused at any point leaves every record as it was.

*Why no invoice is paid twice.* The invoice of a pending or done payment on record is refused by its hash. One no longer on record was forgotten when its place was taken, so its expiry is at or before that place's mark, and marks only grow: it is refused as expired, also with the clock set back and after any restart, since the mark is in the journal with the record. The proof takes the expiry the member signed: the node reads the signed invoice and checks its signature (PM-4, HP-D5). An invoice the member makes anew with an old hash is another invoice, paid only if the host's person gives it.

**HP-8. After a restart.** As section 9's payer: the record on file, the host looks at the channel. The payment in a commitment: it waits for the member. In none (the kill came between the record and the send, or a reconnection forgot the offer): offered again **once** under the same record if HP-4's checks 1, 2 (the expiry), 5 and 7 still pass, else failed; never a second `update_add_htlc` while the first is in a commitment. An offer the member refused by its own state (`update_refused`, 7.4) is failed and not offered again: the failure is in the batch of the call that takes the refusal, so only a host killed before that batch offers it once more, as if it had not been answered. The payment is `done` when the member's fulfil is irrevocably committed (the host keeps the preimage, its proof of payment), `failed` when a failure is. The last answer the channel took decides: a fulfil that a reconnection forgot before any commitment held it, followed by a failure, is `failed`, its preimage not kept.

**HP-9. One payment of a hash toward a member.** While its own payment of a hash is pending, the host offers that member no other payment of that hash: a payment it would forward is failed back (`temporary_channel_failure`), a hold of the wider network waits. While another payment of the hash is on its way to the member (a forward or a hold on record and not ended, or an offer still in the channel's log), the host's own is refused with nothing saved (`already_paid`). A secret the member gives for the host's own payment settles only that payment: the host never takes a payer's money upstream with it.

**HP-10. A member that does not answer.** The host signals no forced exit for its own payment (PM-13 does not apply): nothing upstream depends on it. A payment the member neither takes nor fails keeps its amount in a payment output of the commitments, on the host's side of the cap's sum, until the member answers or the channel ends; it counts in HP-4's sums meanwhile. The host's person sees it as pending, with no block by which it is back and no word that the chain is needed. It holds one of the 16 records too: four members that withhold four payments each hold them all, and the host then pays no other member until one answers. A channel that ends on chain frees them once the spend is buried and their dates have passed (HP-7, D-fix462b-2), where the host watches the output: a solo channel, in test builds. Elsewhere not yet (D-fix463-2). `records_full` says so: `pending` 16, and no date.

**What a dishonest member can cost the host.** At most the amount of the invoice the host chose to pay, and never more than `UNPROTECTED_MAX` (10,000 sat at most) less what that member already holds, on that channel, summed over everything pending. Withholding the answer locks that amount and one of the 4 pending places of its own channel; answering late or twice takes nothing more (a second answer is no update of the channel: it fails, 13.3, with everything kept). Beyond the amount the host meant to give: 0 sat.

**Decisions (tentative).**
- **HP-D1. [OPTIONS] The record.** — (a) the payer's `payment_out`, the host as payer; (b) a new record code. — **(a)**: the same fields, the same order rule (P2 before the add), no new number, no layout change. — Revisit if the host's own payments need fields a member's do not.
- **HP-D2. [DEVIATION] No forced exit for a withheld host payment.** — PM-13 forces every outgoing payment by `go_on_chain_by(h_out)`. — (a) force as PM-13; (b) do not. — **(b)**: PM-13 protects the host's claim upstream, and there is none; forcing would cost the host exit fees to take back an amount it meant to give. — Revisit if a withheld amount must be freed before the channel ends.
- **HP-D3. [UNCLEAR] The cap in the host's own check.** — The channel engine already asks L5 with the signer's cap. — **The host's payer asks `UNPROTECTED_MAX` itself**, whatever cap is configured, since the rule is that no member holds more before #215 and G43. — Revisit with them.
- **HP-D4. [OPTIONS] One payment of a hash toward a member (HP-9).** — (a) let two travel and the member fail one; (b) never offer two. — **(b)**: a member's signer refuses to sign two equal payments of one hash, which would fail the channel; and (b) makes "the host's own secret never settles a payer's payment" hold by construction. — Revisit with multi-part payments.
- **HP-D6. [UNCLEAR] The payee key where the host does not know it.** — The host's program has no record of a member's `node_key(ch)`. — (a) refuse until it has; (b) bind by the host's key and the alias, compare the key where known. — **(b)**: the alias names one channel of this host, and a payment for a foreign key fails at the member with nothing paid; (a) would block the first balance on a record nobody writes yet. — Revisit when the host records the member's node key (then the comparison is always made).
- **HP-D7. [CRITICAL] The memory of paid invoices (HP-7; D-fix454-1).** — 16 records, and an invoice paid once must never be paid again. — (a) never forget: after 16 payments the host pays nothing more, for ever; (b) a bigger table: the same loss later; (c) a second table of paid hashes: a new saved structure, and bounded too; (d) forget only what no clock can make payable again: expired by the clock and by the chain, its expiry kept as a mark. — **(d)**, and refuse (`records_full`) while nothing may be forgotten. The mark alone proves the rule; the two conditions keep a wrong clock from forgetting early. The cost: at most 16 host payments, over all members, in the time it takes for **both** the invoice's expiry and `h` to pass. For an invoice of one hour that is `c + PAY_PAD` + 1 blocks: 50 (about 8 hours) at the least depth, 62 (about 10) at depth 3, 98 (about 16) at the deepest tree. For an invoice of one day it is a day, for one of 7 days it is **7 days**: 16 of those paid in one hour stop the host's payments for a week. The most is 7 days and one hour by the clock (PM-4a's bound), and 2,017 blocks, about 14 days, by the chain, for an invoice whose `c` is far above what this wallet writes. A withheld payment has no such end (HP-10). — Revisit when a host gives first balances to more members than that.
- **HP-D5. [UNCLEAR] The command.** — A test command today (HP-2). The signature MUST be checked (HP-7's proof rests on the signed expiry). Until 2026-12-31 this command and the member's two (`0x0602`, `0x0603`) took the invoice decoded and checked no signature; no path a person can use reached them (`POST /payments` and `/payments/decode` answer `501`). Now the node reads the signed string itself (PM-4, D-payonce-3), and the decoded form is a test build's only. That call and its confirmation are the product's own piece. — Revisit when payments are lifted for release.

**Tests.**

| # | Scenario | Pass when |
|---|---|---|
| SIM-HP-1 | A channel at zero; the host pays the member's invoice of 600 sat | The record saved before the add; 600 on both ends to the satoshi; the other channel untouched; `done` with the preimage |
| SIM-HP-2 | The host, then the member, killed before each of its actions (every record, before and after each send); the command repeated, then given under a new request | Paid once or not at all at every point, both ends agreeing; in the end paid exactly once |
| SIM-HP-3 | One satoshi above the cap; exactly the cap; each limit of HP-4 and HP-6 one past its edge and at it | Refused with nothing saved and nothing sent; at the edge, paid |
| SIM-HP-4 | The same invoice twice (one request, two requests; pending, paid, failed) | One add; paid once; a failed payment's invoice may be paid again |
| SIM-HP-5 | An expired invoice; one that expires, or passes HP-6, while the host is down between record and send | Refused; not offered, `failed` |
| SIM-HP-6 | Another member's invoice, and each of its fields in turn; a host that does not know the member's node key | Refused with nothing saved; each over its own channel is paid; a foreign payee key over the right alias is failed by the member, nothing paid |
| SIM-HP-7 | Two host payments at once (one member, two members, five on one channel, two that pass the cap together) | Each paid once; the one over the cap or the count refused with nothing saved |
| SIM-HP-8 | A host payment beside a member's payment through the host; the cap counting both; one invoice given to both | Both paid, the fee earned; the cap holds; the member is paid once and the host never offers two of one hash |
| SIM-HP-9 | A member that withholds through the expiry and a host restart, delays, answers twice, answers with a wrong preimage | No forced exit; never above the amount; paid once when it answers; a second answer fails the channel with everything kept |
| SIM-HP-10 | The host's gate refuses; the member's gate refuses; a member with a lower cap refuses; a host not proved current (H22); a reconnection once and twice | Nothing saved; the member's channel fails as today; `update_refused` and `failed`, not offered again; refused; offered again once, then `failed` |
| SIM-HP-11 | Random histories: host payments to either member, payments between the members through the host, kills of every node, reconnections, new blocks | Each member holds what its paid invoices brought less what its payments took, to the satoshi; a payment is `done` exactly when its invoice is paid; no member above the cap; every record before its send |
| SIM-HP-12 | 16 payments, then a 17th; the first invoice again, then and after a restart; the clock or the chain alone past; both past; the clock set back; a refusal with the table full; long histories with the clock jumping, blocks and kills | `records_full` and nothing forgotten; `already_paid`; still refused; one record given up, its invoice `expired` for ever; every record byte for byte as before; no paid invoice ever offered again |
| SIM-HP-13 | Before a second offer: the channel locked (`design2` 0), the gate failed, the cap passed, 7.4's wait; a refusal with the host killed before each action | Never offered over a lock, a failed gate or a passed cap, and `failed`; offered once the wait is over; at most one more offer, never paid |
| SIM-HP-14 | A hold of the wider network and the host's own payment of one hash, in both orders (`test_payment_extpay`) | The host's own refused with nothing saved; the hold waits, and is cancelled once the member has been paid; the member paid once, the host's node at 0 |

Rules 33 (HP-4's cap), 34 (HP-3) and 35 (HP-9) each have a build with the rule switched off that shows what it prevents and that the member still refuses what it refuses today; rule 5 (HP-7) likewise. The programs: `program_hostpay` (a host and three members opened at zero).

# Part 2. The wider network (Slice 5)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Specification draft 1 of Part 2, 2026-12-15** (job s5spec; plan draft 5, Slice 5, "spec now; code after 2 and 3"; design proposal `docs/full-scope/06-wider-lightning.md` draft 2). **Fix round 2, 2026-12-15** (review rev264b, NACK at `a35c70f3`): M-b1, `K_out` folded into the quoted `cltv_budget`, the member keeping `Δ_in` (PW-3, PW-4 step 5, PW-5, PW-6, PW-D13, worked figures); L-b1, the regtest line. **Fix round 1, 2026-12-15** (review rev264, NACK at `2d500031`): H-1, the pay-out side's own margin for the public peer's on-chain race, `K_out` and `Δ_pay` (PW-8, PW-9, PW-D12, SIM-W17); M-1, journal types moved off the test sentinel (`journal.md` 9.3); M-2, the signed byte layouts with widths and vectors PW-V1 to PW-V6 (PW-3, PW-12); M-3, the fake node's guard switch (`host-node.md` HN-9); L-1 to L-8 (PW-13's change from 06, PW-14 step 1 governing both bounds, PW-8 step 1a, P9's re-derived failure, the fee ceiling's scope, `fee_in` = 0 in SIM-W7 and W10, SIM-W18). Not itself reviewed again. It moves money, so it is SAFE-lane work: two reviews before any code is built from it. Part 1 (sections 1 to 15) is unchanged except its scope lines (1.1, PM-OP-3, 12 row 2), which now point here. Rule numbers in this part carry the prefix PW-; the host's node port is `host-node.md` (prefix HN-).

**Two owner decisions are applied here as recommended, both TENTATIVE** (plan draft 5, 11.1 and 11.3; `docs/full-scope/README.md` 4 question 10):
- **OD-15, the routing fee: a signed quote per payment; the member pays the quoted total** (section 18). Tentative until the owner answers OD-15.
- **OD-11, swap-out: through an outside service first; host-offered later in 1.0** (section 23). Tentative until the owner answers OD-11 (register rows 113, 270).

If the owner answers either differently, the sections named are rewritten before any code is built on them.

**Sources, in order of authority.** The designer's posts, read first-hand as raw Markdown on 2026-12-14 (Delving Bitcoin topic 1143 posts 1, 16, 21, 26 and 27; topic 1242 posts 1 and 2), cited as post:line of that raw text [S]. Then superscalar.win (the copy of 2026-12-06), upstream SuperScalar, and the BOLTs, as evidence only. Node interfaces (LND) are cited from their published definitions and marked [U] until the adapter's code checks them (`host-node.md` HN-OP-1). Marks as Part 1: [S], [C], [R], [U]; [P] proposed here.

## Contents of Part 2

16. Scope, terms and the designer's position
17. Deltas from the held tree
18. Paying out: the signed quote
19. Paying out: the member, the host and the node
20. Receiving: the host's hold invoice
21. Receiving: the host and the member
22. One channel per payment; the limit shown
23. Swap-out and draining to an outside node
24. Failure handling
25. What is saved before what is sent; restart rules
26. Design decisions
27. Open points
28. Tests

## 16. Scope, terms and the designer's position

### 16.1 Scope

In: a payment from a member to any BOLT 11 invoice on the public network, and a payment from anyone on the public network to a member, each through its host's own ordinary Lightning node; the routing fee; the invoices; every party's checks; failures; records and restarts; draining a balance to an outside node; swap-out through an outside service.

Out: the member's channel, its transactions and limits (`channel.md`, unchanged: a wider payment is an ordinary payment on the member's channel); the host's public channels and their on-chain claims (the host's node's business, at the host's cost); local multipath (section 22, deferred); BOLT 12, keysend, trampoline, blinded paths, PTLCs; a host-offered swap (1.1, OD-11); any swap client inside Gazpacho.

### 16.2 Terms

| Term | Meaning |
|---|---|
| The node | The host's ordinary Lightning node (LND first, `docs/HOST-NODES.md`), driven through the port of `host-node.md` |
| `ext_node_id` | The node's public key, as the node reports it (HN-7) |
| Quote | The host's signed offer for one payment out (PW-3) |
| `amt_out` | The external invoice's amount, msat: what the outside payee receives |
| `route_fee_limit` | The most the node may pay routing nodes for this payment, msat |
| `host_fee` | The host's own fee for this payment, msat: the frozen terms' base and proportional fee (`terms.md` types 66 and 68) on `amt_out` |
| `amt_in` | `amt_out + route_fee_limit + host_fee`: the member's payment on its channel, and all it can lose |
| `cltv_budget` | Blocks, set by the host in the signed quote: the largest total time lock the node may put on the public route, counted from the node's tip, the invoice's own `c` included, **plus `K_out`** (fix round 2, PW-D13). The member uses it as one figure and never needs `K_out` |
| `Δ_in(m)` | `(n(m) + 2)·A + (B − 1) + M_host`: Part 1's incoming delta (PM-10 step 7, PM-D8) at member m's held depth |
| `K_out` | Blocks after the node's outgoing payment expires within which the next public hop can still claim it with the secret on chain: the node's outgoing broadcast delta plus the confirmation of its commitment and its HTLC-timeout under its own fee policy [U per node; measured with `K_node`, HN-OP-2]. Placeholder 24 |
| `Δ_pay(m)` | `Δ_in(m) + K_out`: the host's delta between the member's payment out and the node's CLTV limit (PW-8 step 5; PW-D12). Host-side only: the member computes only `Δ_in(m)`, and `K_out` reaches it folded into `cltv_budget` (PW-D13) |
| `c_m` | The member's own final delta: PM-2's `(n(m) + 1)·A + (B − 1) + M_host + A + FINAL_SLACK` (M_host and the release margin A, not M, since I-2) |
| `K_node` | Blocks before a held payment's expiry at which the node stops holding it on its own [U per node; HN-OP-2] |
| `Δ_ext` | `A + (B − 1) + M_host + K_node + D`: the host's delta between a held public payment and its payment to the member (PW-14). D is the claim delay of the member's channel (`channel.md` 5.1, CE-1; 2026-12-21) |
| `c_ext` | `c_m + Δ_ext`: the `min_final_cltv_expiry_delta` of the host's hold invoice |
| `h_ext` | The `cltv_expiry` of the public payment the node holds |
| `hold_max_s` | Seconds the host holds a public payment while the member does not answer (PW-16) |

Signet worked values (constants of `exit.md` 4.3: A = 6, B = 3, M = 14, M_host = 8; d = 2, so n = 5): `c_m` = 58 (the same before I-2, 2026-12-21, since signet's M = `M_host` + A), `Δ_in` = 52; with `K_out` = 24 and `K_node` = 10 (placeholders until measured), `Δ_pay` = 76; with D = 144 (`channel.md` 5.1), `Δ_ext` = 26 + 144 = 170 and `c_ext` = 228 [R] (26 and 84 before CE-1). At D = 288 `c_ext` would be 372, above `C_EXT_MAX`: every external receive is then refused (PW-13, D-claim1-10, D-claim2-2). Real-factory values: section 0's I-2 change note.

### 16.3 The designer's position, point by point

Quotes are at most 15 words.

| # | Designer (post:line) [S] | What it binds here |
|---|---|---|
| D1 | "an LSP that provides access to the rest of the Lightning Network to its clients" (1242/1:151) | The host routes to and from the public network (this part) |
| D2 | LSP earnings include "Lightning Network routing fees" (1143/1:343; 1242/1:858) | The host may charge for wider payments (section 18) |
| D3 | Two models: "charges 0 LN routing fees" with sales, or "non-0 LN routing fees" (1143/1:418; 1242/1:933) | The fee is the host's to set; how it is shown is ours (OD-15) |
| D4 | HTLCs need "at minimum, a timelock that is the current blockheight plus" the delays (1242/1:784) | Every expiry toward a member counts its whole path (section 17) |
| D5 | "less impact for outgoing payments from clients" if the route already needs more (1242/1:785) | Paying out, `h_in` adds the member's path to the route (PW-5) |
| D6 | Incoming: the delays "plus margin, would have to be specified as the `final_cltv_delta`" (1242/1:786) | `c_ext` = `c_m` + `Δ_ext` (PW-12) |
| D7 | More layers "reduces the ability of clients to receive from users that are distant" (1242/1:788); the delay is also "the worst case" locking public funds (1143/1:448) | `c_ext` is kept small and capped (PW-12, `C_EXT_MAX`); holds are short (PW-16) |
| D8 | Below the delays plus margin, participants "***MUST*** drop the construction onchain" (1143/16:138-140) | The host's and member's go-on-chain dates (PM-13, PM-16), unchanged |
| D9 | The client "does not have to" enforce outgoing timeouts if it never forwards (1143/27:3) | The member paying out has no deadline of its own (PW-9; PM-9) |
| D10 | "This is risky if the client is forwarding" (1143/27:7) | A member never forwards (PW-11 step 2) |
| D11 | An LSP refusing to fail an HTLC "is equivalent to the LSP refusing service" (1143/27:5) | A host that never answers costs the member time, not money (W5, SIM-W5) |
| D12 | "the LSP and client now have to implement local multipath" (1242/1:795; 1143/16:149-150) | Deferred: one channel per payment until sales (section 22) |
| D13 | `csv_delta`: "how early to close the channel factory if an HTLC is about to time out" (1242/1:1005-1006) | Our deadlines (`go_on_chain_by`) are this, per member path |
| D14 | Cooperative exit: send funds "over Lightning, possibly using a swap service" (1143/1:165; 1242/1:316) | Draining to an outside node; swap-out through an outside service (section 23) |
| D15 | The LSP "can offer a mutual exit ... a perfectly normal offchain-to-onchain swap" (1143/1:386; 1242/1:901) | A host-offered swap: later in 1.0, under OD-11 (a DEVIATION in timing, PW-D7) |
| D16 | The app "has to show outgoing payments as 'pending' with the corresponding funds locked" (1242/2:737-740) | The member's states (PW-21) |
| D17 | A BOLT payment needs "at least 3.5 round trips" (1242/2:53-55) | The quote adds one round trip (PW-D1, revisit) |

**Where the designer is silent:** the node software; hold invoices; quotes; failure codes toward the member; what the host sees. Those are ours, decided in section 26.

**SuperScalar docs and upstream (evidence only).** superscalar.win's bLIP-56 page inflates `min_final_cltv_expiry` by `factory_early_warning_time` (Part 1 section 12 row 4: our deltas are path-based, already decided). Upstream has no wider-network adapter. The BOLTs: BOLT 11 invoices and hold-invoice behaviour are the node's; BOLT 4 onions and failure codes on the member's channel are Part 1's (PM-6, PM-15).

## 17. Deltas from the held tree

**PW-1. Every delta is computed from the tree the member holds, at the member's own depth, never a constant or a lobby term.** `n(m)` = d + 3 at the depth d of m's leaf in the held tree (`exit.md` 4.4, H18; `channel.md` CN-OP-14, gap G21, plan B0-8: "`min_expiry_delta` comes from the held tree"). This covers `c_m` (PM-2), `Δ_in(m)` (PM-10 step 7), `Δ_pay(m)` (PW-8 step 5), the host's courtesy check toward the member (PM-10 step 7), and every value of this part built on them. The tip used is the counted, trusted tip (`exit.md` 4.6); an unknown tip fails closed: no quote is accepted, no invoice requested or issued, no payment offered or released.

**PW-2. Only paths with nSequence 1.** Part 1's PM-2 rule holds unchanged for wider payments: a member MUST NOT request an external invoice, and MUST fail back every external payment, on a channel whose path holds any relative delay above 1 (`safety-rule.md` C8). The designer's "total Decker-Wattenhofer `nSequence` locktimes" (1242/1:784) are then one block per step, inside `(n + 1)·A`. A timed layer would add its delays here first (`03-timed-levels.md`).

**Rationale.** A member in a deeper factory needs a longer delta; a constant would be too short for it and too long for a shallow member. B0-8 found the host node's limit set from a constant; this rule closes that for every wider payment.

## 18. Paying out: the signed quote (OD-15, TENTATIVE)

**PW-3. The quote.** For a payment out the member first sends `ext_quote_request` (`messages.md` 14.11) with the invoice string and its fee ceiling: the most the person will pay in fees on this amount, covering `route_fee_limit + host_fee` together (PW-4 step 4). The host decodes the invoice with its node (HN-1's dry run, or its own decoder), checks it as PW-4 would, and answers with `ext_quote`:

| Field | Meaning |
|---|---|
| `quote_id` | 32 random bytes, never reused by the host |
| `channel_id` | The member's channel the quote is for |
| `payment_hash` | The invoice's |
| `amt_out` | The invoice's amount, msat |
| `route_fee_limit` | msat; the host chooses it (from a route probe or an estimate) |
| `host_fee` | msat; the frozen terms' fee on `amt_out` (`terms.md` 66, 68). Never more |
| `cltv_budget` | Blocks; the host quotes at least the invoice's `c` + `K_out` (its own route room plus its outgoing margin) and at most `CLTV_MAX − Δ_in(m) − PAY_PAD` |
| `quote_expiry` | Unix seconds; at most `QUOTE_TTL` = 60 s after issue [P] |
| `ext_node_id` | The node's key (HN-7) |
| `quote_sig` | BIP 340 by the host's long-term key over `TH("gazpacho/ext-quote", S)`, where S is exactly 165 bytes: `channel_id` (32) ‖ `quote_id` (32) ‖ `payment_hash` (32) ‖ `amt_out` (u64, 8) ‖ `route_fee_limit` (u64, 8) ‖ `host_fee` (u64, 8) ‖ `cltv_budget` (u32, 4) ‖ `quote_expiry` (u64, 8) ‖ `ext_node_id` (33, compressed); integers big-endian as `messages.md` 1. Vector PW-V1 (`tools/spec-vectors.py`, section PW; fix round 1, rev264 M-2) |

Or, instead of the figures, a `refusal` code: 1 no route, 2 invoice refused (PW-4's list), 3 wider payments paused, 4 amount outside the host's limits.

The host (writer) MUST quote `host_fee` exactly as its frozen terms compute it, and MUST NOT issue a quote it would not honour until `quote_expiry`.

**PW-4. The member's check of the invoice and the quote** (reader). The member MUST refuse, with the reason in brackets (section 24), and send nothing, unless:
1. Part 1's PM-4 holds for the invoice, except its route-hint check: decoded and signed; the decoded network is the wallet's own; not expired; `payment_secret` and an amount present; no unknown required feature; no `payment_out` pending or done for the hash. An invoice whose payee is a member of the same host is paid by Part 1, not here (the wallet tries Part 1 first when the route hint names its host);
2. `quote_sig` verifies under the host's long-term key, and every signed field matches: the channel is the member's own, `payment_hash` and `amt_out` are the invoice's (`quote_mismatch`);
3. `host_fee` equals the frozen terms' fee on `amt_out`, recomputed by the member (`quote_mismatch`);
4. `amt_in = amt_out + route_fee_limit + host_fee`, computed by the member, is at most its fee ceiling over `amt_out` (`route_fee_limit + host_fee` ≤ the person's routing limit, `over_routing_limit`) and at most `can_send_sat` (`not_enough_balance`); `amt_out` is within `payment_min_sat` and `payment_max_sat` (`terms.md` 4.6);
5. `cltv_budget` ≥ the invoice's `c` + 1, and `h_in` (PW-5) ≤ `tip + CLTV_MAX` (`not_an_invoice`). The member cannot check the `K_out` inside `cltv_budget` and does not need to: a budget too small for the host fails back at the host's PW-8 step 5 (no loss), and one too large only lengthens the lock, which this step's `CLTV_MAX` bound and the person's own view of `back_by` limit;
6. the quote is not past `quote_expiry` − 5 s at the wallet's clock (`quote_expired`), and `quote_expiry` is at most `now + QUOTE_TTL + CLOCK_SLACK`, `CLOCK_SLACK` = 30 s, at the wallet's clock (`quote_mismatch`: a quote the host may not honour that long is not one it issued under PW-3; PW-D14, tentative, coordinator, Slice 5 piece 2, review rev273b L-b3);
7. `tip < host_stop_credit(m)` and `h_in − Δ_in(m) ≤ host_force_by(m)`, from its own `exit_plan` (`too_close_to_end`). `h_in − Δ_in(m)` is the latest height at which the host may learn the secret (on the host's side it is the node's expiry plus `K_out`, PW-9 step 5); the member computes it from its own tree alone.

**PW-5. The person confirms the total, once.** The wallet shows "Pay `amt_out`. Fees at most `route_fee_limit + host_fee`. Total `amt_in`." The person's confirmation (or a standing consent naming an amount, owner Q10 (a)) covers at most that total. A new quote for the same invoice is used without asking only when its total is at most the confirmed one; a higher total needs a new confirmation (`quote_above_confirmed`). The wallet never pays more than a signed quote's total.

The member then sets `h_in = tip + cltv_budget + Δ_in(m) + PAY_PAD` (PM-6's `PAY_PAD` = 3). Every figure is the member's own (its tip, `Δ_in(m)` from its held tree) or the signed quote's (fix round 2, rev264b M-b1).

**Worked figures, signet, d = 2** (`Δ_in` 52; host-side `K_out` 24, `Δ_pay` 76). The invoice's `c` is 80; the host plans 184 blocks of route time lock (its route room, at least `c`) and quotes `cltv_budget` = 184 + 24 = 208. The member sets `h_in` = tip + 208 + 52 + 3 = tip + 263 and `outgoing_cltv_value` = `h_in` − 52 = tip + 211. The host computes `node_cltv_limit` = `h_in` − 76 − tip = 187 ≥ 81 (PW-8 step 5). The limit the node gets, 187, is the route room 184 plus the member's `PAY_PAD` of 3, which reaches the node: with equal tips `node_cltv_limit` = `cltv_budget` − `K_out` + `PAY_PAD`, and with the node's tip up to 2 blocks ahead (HN-7a) it is at least the route room + 1, so a route room of at least `c` always passes step 5 (Slice 5 piece 1: the last spec review's Low on 184 against 187). The node's outgoing payment expires by tip + 187, and the host can learn the secret until tip + 187 + 24 = tip + 211 = `h_in − Δ_in`, which is what PW-4 step 7 and PW-8 step 4 check against `host_force_by` [R].

**Rationale (OD-15, recommended, tentative).** The member sees and signs off one exact figure before anything moves; the host cannot take more, because the payment on the channel is exactly `amt_in`; the host bears a route above its own budget by failing, and keeps the unused budget. The signature binds the host to the figures the member kept (`payment_out` holds the quote), so a dispute is settled by the record, not by trust. The cost is one round trip before each payment (D17).

## 19. Paying out: the member, the host and the node

**PW-6. The member's onion.** The payment is an ordinary `update_add_htlc` of `amt_in` with expiry `h_in` and a BOLT 4 onion of one hop, encrypted to the host's long-term key. Its payload: `amt_to_forward` = `amt_out`; `outgoing_cltv_value` = `h_in − Δ_in(m)`, the latest height at which the host may learn the secret (the host does not rely on it; PW-8 step 5 computes its own limit); and the TLV `gz_ext_quote_id` (type 65537, odd, 32 bytes, read only by a Gazpacho host) [P]. No `short_channel_id`: the host is the last hop of the member's onion and pays the invoice itself.

**PW-7. Sending.** As PM-8, with the quote: the member journals `payment_out` with the invoice and the signed quote (P2; `journal.md` 9.3) **before** the add, then runs the update. On the host's fulfil it checks SHA256(preimage) = `payment_hash` and journals it (P6). The preimage and the invoice are its proof of payment.

**PW-8. The host's checks**, on an add irrevocably committed on the member's channel, in order; each failure fails the payment back with the code of section 24:
1. PM-10 step 1 (the onion); the payload carries `gz_ext_quote_id`;
1a. PM-10 step 3's payer side (fix round 1, rev264 L-6): the payer's channel is in a design-2 factory and its channel engine is not frozen, failed or leaving (`temporary_channel_failure`). The host's money only: a payment from a channel on its way out could be reclaimed while the node pays;
2. the quote is one the host issued for this channel, not past `quote_expiry` + 30 s at the host's clock, and no `ext_pay` names it (one payment per quote);
3. the add's `amount_msat` equals the quoted `amt_in`, its `payment_hash` the quoted hash, and the payload's `amt_to_forward` the quoted `amt_out`;
4. the stop dates, PM-10 step 4 (b) and (c) with `h_out` read as `h_in − Δ_in(payer)`, the latest height at which the host may learn the secret (the node's expiry `h_in − Δ_pay(payer)` plus `K_out`): `tip < host_stop_credit(payer)` and `h_in − Δ_in(payer) ≤ host_force_by(payer)`;
5. PM-10 step 5a (`h_in ≤ tip + CLTV_MAX`) and the incoming delta: `node_cltv_limit = min(h_in − Δ_pay(payer) − max(tip, the node's tip), cltv_budget − K_out + PAY_PAD)` is at least the invoice's `c` + 1. The larger tip is used because the node counts its limit from its own tip, which may lead the host's by up to 2 blocks (`host-node.md` HN-7a); so the node's outgoing expiry is never after `h_in − Δ_pay(payer)`. The second term caps the limit at the route room the quote allowed plus the member's `PAY_PAD` (187 in the worked figures), whatever `h_in` the member padded to: a member and a colluding outside payee cannot lock the node's public liquidity for up to `CLTV_MAX − Δ_pay` blocks against a quote of 184 (PW-D14, tentative, coordinator, Slice 5 piece 2, review rev273b L-b2; the cap only lowers a limit: a quote whose route room is below `c` − 2, which the host's own quote never gives, now fails closed whatever `h_in`);
6. no other `ext_pay` for this `payment_hash` is pending or succeeded (the node never pays one hash twice; HN-2).

**PW-9. Paying.** When every check passes:
1. The host journals `ext_pay` (`journal.md` 9.3), anchored, **before** it calls the node (P8).
2. It calls HN-1: pay the invoice, `amt_out`, fee limit `route_fee_limit`, CLTV limit `node_cltv_limit`, one part only.
3. **On success** it journals `ext_pay_result` with the preimage and the actual route fee, anchored, **before** any message on the member's channel (P9), then fulfils (PM-11 step 4). It MUST fulfil at once.
4. **On a final failure** it journals `ext_pay_result` with the class, then fails the payment back (section 24).
5. **While the node's payment is in flight** (no final answer), the host MUST NOT fail the payment back, whatever the time. The node's CLTV limit bounds when the node itself learns the outcome: its outgoing payment expires by `h_in − Δ_pay(payer)` (PW-8 step 5), and the next public hop can claim it with the secret on chain until the node's HTLC-timeout confirms, at the latest `K_out` blocks later. From then the host needs `(n(payer) + 1)·A + (B − 1) + M_host` to claim on the member's path before `h_in` (PM-12's reasoning, the node in the payee's place). `Δ_pay = Δ_in + K_out` covers both, with Δ_in's extra A left as the adapter's time to notice (PW-D12). One A alone does not: the public race is the node's, measured by `K_out`, not the factory's A.
6. If the member neither fulfils nor removes the payment, the host goes on chain for the member's channel by `go_on_chain_by(h_in)` at `M_host` (PM-13).

The member has no deadline of its own (PM-9; D9). A host that never answers leaves the payment pending; the member reclaims `amt_in` after `h_in` on chain, or is paid its whole channel output at E under design 2 (`exit.md` P-1 step 6).

**PW-10. The host's accounting.** On success the host's net is `amt_in − amt_out − actual route fee` = `host_fee` + the unused budget. A route fee above `route_fee_limit` never happens through the node's limit; if the adapter's own fault pays above it, the excess is the host's loss. Nothing in this section changes what the member pays.

## 20. Receiving: the host's hold invoice

**PW-11. Asking.** To be paid from outside, the member (payee):
1. builds its own secrets and invoice record as PM-2 (preimage, `payment_secret`, the amount the person asked for, `c_m`, expiry), and journals the `invoice` record with `kind` = external (P1) **before** it sends anything;
2. sends `ext_invoice_request` (`messages.md` 14.11): `payment_hash`, the amount the payer will pay (`amt_ext`, msat), expiry seconds, `c_m`, its `payment_secret`, and an optional description hash. The member never sends the preimage.
A member never forwards: it accepts an external payment only for an `invoice` record of its own (PM-14 step 3), so the host cannot route third-party payments through it (D10).

**PW-12. The host's invoice** (writer). The host:
1. checks the member's channel as PM-10 steps 2 to 4 (live, design-2, not past `host_stop_credit(payee)`), and that `amt_ext − fee_in` fits the channel toward the member (PM-10 step 8), where `fee_in` is the frozen terms' fee on `amt_ext` (section 26, PW-D4);
2. journals `ext_hold` (`journal.md` 9.3), anchored, **before** it calls the node (P10);
3. calls HN-3: a hold invoice for `payment_hash`, `amt_ext`, the expiry, `min_final_cltv_expiry_delta` = `c_ext = c_m + Δ_ext`, private route hints of its node's own choosing, and the description hash; it records the string in `ext_hold`;
4. answers `ext_invoice` with the string, `ext_node_id` and `invoice_sig`: BIP 340 by the host's long-term key over `TH("gazpacho/ext-invoice", S)`, where S is `channel_id` (32) ‖ `payment_hash` (32) ‖ `amt_ext` (u64, 8) ‖ `fee_in` (u64, 8) ‖ `c_ext` (u16, 2) ‖ `ext_node_id` (33, compressed) ‖ the invoice string (ASCII bytes, no length prefix). The string is unprefixed only because it is the last field: its length is the rest of S (115 fixed bytes before it), so no two field lists give one S. Vector PW-V2 (fix round 1, rev264 M-2).

**PW-13. The member's check of the hold invoice** (reader), before it shows anything. It MUST refuse (`bad_host_invoice`) and show nothing unless:
1. the string decodes, its signature verifies, and its network is the wallet's own;
2. its `payment_hash`, amount and description hash are the member's own, and its expiry at most the one asked;
3. `invoice_sig` verifies under the host's long-term key, and the invoice's payee is the signed `ext_node_id`; a `ext_node_id` other than the one the host last signed for this member is refused until PW-OP-5 is settled;
4. `c_m < c_ext ≤ C_EXT_MAX`, `C_EXT_MAX` = 288 blocks [P]: below, the host could not forward a payment the member accepts; above, public payers' funds are locked longer than the designer's concern allows (D7);
5. `fee_in` equals the frozen terms' fee on `amt_ext`, recomputed by the member; the wallet shows "The payer pays `amt_ext`. You receive `amt_ext − fee_in`".
The member journals the checked string in its `invoice` record and only then shows it.

**A change from design proposal 06** (fix round 1, rev264 L-1). 06 5.2 step 4 had the member check `c_ext ≥ c + Δ_ext`. PW-13 checks only `c_m < c_ext ≤ C_EXT_MAX`. `Δ_ext` protects the host's money only (PW-D5), and the member cannot know the host's `K_node`; the member's own safety is PM-14's L8 on the payment it is offered, which no value of `c_ext` weakens. A host that sets `c_ext` too small only loses payments it cannot forward.

**Rationale.** The member keeps the secret, so neither the host nor its node can settle the public payment without paying the member first. The member's checks guard what it shows the person (amount, fee) and catch a host that hands out an invoice for another hash; they are not what keeps its money safe. That is PM-14 and PM-16 on the payment itself.

## 21. Receiving: the host and the member

**PW-14. The host offers the payment.** When the node reports the held payment accepted (HN-6: amount at least `amt_ext`, expiry `h_ext`), the host:
1. checks `h_out = h_ext − Δ_ext ≥ tip + c_m`, that is PM-10 step 7's outgoing check plus `FINAL_SLACK` (fix round 1, rev264 L-2: this stricter bound governs both here and PW-16's hold limit, so the host never offers a payment the member's L8 would refuse a few blocks later) and step 8's channel limits; otherwise it cancels at the node at once (HN-5);
2. journals `ext_hold_add` (`h_ext`, the member's HTLC id, `h_out`), anchored, **before** the add (P11);
3. offers `update_add_htlc` of `amt_ext − fee_in` with expiry `h_out` and an onion of one hop it builds for `node_key(ch)` (PM-6's hop 2: `amt_to_forward` = `amt_ext − fee_in`, `outgoing_cltv_value` = `h_out`, `payment_data` with the member's `payment_secret` and `total_msat` = `amt_to_forward`).

**PW-15. The member** runs PM-14 in full (L1 to L10, L8 included, the onion, the invoice, the secret, the amount: at least `amt_ext − fee_in`) and releases only under PM-16 (L9; S4 journaled). Nothing in this part weakens PM-14 or PM-16.

**PW-16. The host's side after the offer.**
- **On the member's fulfil:** the host checks the preimage and journals `ext_hold_end` with it, anchored, on receipt (P12; the same trigger as P4, PM-D11), then calls HN-4 (settle) at once, then runs the removal round.
- **On the member's failure or refusal:** the host removes the payment and calls HN-5 (cancel) at once.
- **The member does not answer:** the host holds the public payment at most `hold_max_s` (proposed 60 s; a host setting, never above 600 s [P]) from acceptance, and never once `tip > h_ext − Δ_ext − c_m` (when no offer could pass L8). Then it fails or removes any offer still uncommitted and cancels at the node.
  *Slice 5 piece 3 (D-s5p3-4):* `hold_max_s` ends a hold that is accepted at the node and **not yet offered** (no P11). Once the add toward the member is on record it cannot be retracted by the host alone: the hold then ends by the member's fulfil (settled), its failure or refusal (cancelled), a lost add re-offered once and then cancelled, or the deadline below (on chain). Cancelling at the node while the member may still fulfil would be the host's loss.
- **The member has released but the host has not removed:** the member goes on chain by `go_on_chain_by(h_out)` (PM-16; W-R5) while its own route is open; once it has closed, the member waits for the host to go first (I-2, PM-16). The host, holding the preimage, settles at the node as soon as it learns it on chain.
- **Deadline on the member's side:** as PM-13's outgoing side, the host goes on chain for the member's channel by `go_on_chain_by(h_out)` at `M_host` when the member has neither fulfilled nor failed, so that its timeout can confirm before the node's own deadline.

**Why `Δ_ext`.** The member can claim with the secret until the host's own timeout confirms. With CE-1 that timeout is valid only D blocks after the host's commitment confirms, which is by `h_out` (PM-13), and it confirms up to one A after that (PM-D8's race): so the member can claim until `h_out` + D + A. The host then needs `(B − 1) + M_host` to act and must settle before the node stops holding at `h_ext − K_node`. Without it, a payer and a member colluding keep the payment on chain past the node's cancel, and the host pays the member while the public payer is refunded (SIM-W8). It is the host's own money.

## 22. One channel per payment; the limit shown

**PW-17. One channel per payment** (decision S2-D8 kept; D12 deferred). A wider payment, either way, uses exactly one of the member's channels: one payment on that channel. The host pays out in one part from its node (HN-1, one part). On the public side, a payer MAY pay the host's hold invoice in several parts to the node; the node gathers them and reports the payment accepted only when the parts reach `amt_ext` (HN-6), and the host still offers the member one payment. Parts are the node's business, never the member's.

**PW-18. The limit is shown.** The wallet shows, before the person enters an amount:
- **sending**: `max_send_sat`, the largest `amt_out` one channel can pay, `can_send_sat` minus the person's routing limit on that amount;
- **receiving**: `max_receive_sat`, the largest `amt_ext − fee_in` one channel can take under L2, L2a and L5 at issue (PM-3).
A request above either is refused before any message (`above_one_channel`), with the limit in the answer.

[MILESTONE-ONLY] MT-71, One channel per wider payment; no local multipath. Here: PW-17 and PW-18, the per-payment limit of one channel. Real 1.0: local multipath across one member's channels once sales give a member several channels: every part or none, the member releasing only when every part is committed and passes L1 to L10 on its own channel. Designed: `docs/full-scope/06-wider-lightning.md` 5.3.

## 23. Swap-out and draining to an outside node (OD-11, TENTATIVE)

**PW-19. Swap-out is a payment out to an outside service** (OD-11, recommended, tentative; register row 113; `01-early-leave.md` EL-C7). In 1.0 Gazpacho has no swap client, and the host offers no swap. A person who wants on-chain coins uses any outside swap service and pays its invoice from Gazpacho as any payment out (sections 18 and 19), with every check unchanged. In particular:
- the quote's `cltv_budget` must cover the service's invoice `c`, which is often large; an invoice whose `h_in` would pass `tip + CLTV_MAX` is refused (PW-4 step 5);
- a reverse swap's invoice is held by the service until the person claims the on-chain coins with the service's own tool; the payment stays `pending`, with `back_by` = `h_in`, and the wallet says so: "The swap service holds this payment until you claim your on-chain coins. If you never claim, it is returned to you by block `h_in`";
- Gazpacho never sends a swap service its preimage, any key or a backup; it only pays an invoice. What the service owes on chain is between the person and the service.

**PW-20. Draining to an outside node, then walking away** (early leave (a), `01-early-leave.md` 4.1, EL-1 to EL-3; moved into Slice 5 by plan draft 5). The person asks the outside node (or service) for an invoice of at most `max_send_sat` (PW-18) and pays it as any payment out. Amountless invoices stay refused (PM-D5). After the payment is `done` and nothing is in flight:
- the wallet shows the channel as drained, the member's balance 0, and, under design 2, the payout at E as **the leaf's capacity, which the protocol pays but no balance owes** ("not owed", plan draft 5 Slice 3; `01-early-leave.md` EL-C6);
- the watch duty ends while the balance is 0 and nothing is in flight, and resumes if a payment fails back (`01-early-leave.md` 7, row (a)).

**Rationale.** The designer's cooperative exit is exactly this: send everything "over Lightning, possibly using a swap service" (D14). A host-offered swap (D15) moves the host's on-chain coins against an in-factory payment; it needs its own HTLC script, claims and records, and comes later in 1.0, under OD-11.

## 24. Failure handling

**PW-21. States.** Part 1's states (section 10) apply. A payment out is `pending` from P2 until the fulfil's or failure's removal is irrevocably committed, whatever the node is doing; the wallet shows it as pending with the funds locked (D16) and `back_by` = `h_in`. A payment in is shown only once credited (PM-17); before, the invoice is "waiting".

**PW-22. Codes.** The host returns BOLT 4 failures as the last hop of the member's onion [U: BOLT 4 code values, PM-OP-2]. The member maps them to `local-api.md` 17 reasons; the new reasons are listed in PW-OP-1.

| Case | Who | Code | Member's `reason` |
|---|---|---|---|
| The payer's channel frozen, failed or leaving (PW-8 step 1a) | Host | `temporary_channel_failure` 0x1007 | `failed` |
| Quote unknown, used, or for another channel; amount or hash not the quote's (PW-8 steps 2, 3) | Host | `permanent_node_failure` 0x4002 | `failed` (a member bug or a replay) |
| Quote past its expiry (PW-8 step 2) | Host | `temporary_node_failure` 0x2002 | `quote_expired` when the member's own record shows it past `quote_expiry`; else `failed` |
| Stop dates (PW-8 step 4) | Host | `channel_disabled` 0x1014 | `too_close_to_end` |
| `h_in` beyond `tip + CLTV_MAX`; `node_cltv_limit` short (step 5) | Host | `expiry_too_far` 0x0015; `incorrect_cltv_expiry` 0x100d | `failed` (a member bug) |
| A second payment for the hash (step 6) | Host | `permanent_node_failure` 0x4002 | `failed` |
| Node: no route within the fee or CLTV limit; node's own liquidity short; node timeout before any part left | Host | `temporary_channel_failure` 0x1007 | `no_route_in_quote` |
| Node: the outside payee refused (wrong details, unknown hash) | Host | `incorrect_or_unknown_payment_details` 0x400f | `payee_refused` |
| Node: any other final failure | Host | `temporary_node_failure` 0x2002 | `failed` |
| Receiving: the member fails or refuses | Member | Part 1 (PM-14, PM-15) | — (the host cancels at the node) |

The host never sends the member the node's own failure message: it comes from a different onion and would show the member the public route.

**PW-23. No silent retries that cost more.** The host MAY retry a route inside one HN-1 call (the node's own pathfinding) but MUST NOT pay above `route_fee_limit` or `node_cltv_limit`, or pay the hash a second time after a final failure. The member re-quotes and re-pays only under PW-5.

## 25. What is saved before what is sent; restart rules

In addition to Part 1's P1 to P7 and the channel's S1 to S5. Records are `journal.md` 9.3.

| # | Role | Before | Journals | Anchored |
|---|---|---|---|---|
| P1 | Member (payee) | `ext_invoice_request` | `invoice`, `kind` external (later: the checked string) | Yes |
| P2 | Member (payer) | `update_add_htlc` | `payment_out` with the signed quote | Yes |
| P8 | Host | calling HN-1 (pay) | `ext_pay`: the channel and HTLC id, the quote, the invoice, `node_cltv_limit` | Yes |
| P9 | Host | any message on the member's channel about that payment | `ext_pay_result`: preimage and actual route fee, or the failure class. A failure record is not anchored: if a rollback loses it, the host re-derives it from `track` (HN-2) before anything else for that `ext_pay`, and HN-1a's "failed that the engine has journaled" includes a failure so re-derived (rev264 L-7) | Yes for a preimage; no for a failure |
| P10 | Host | calling HN-3 (hold invoice) | `ext_hold`: the channel, hash, `amt_ext`, `fee_in`, `c_m`, `c_ext`, the member's `payment_secret`, expiry; then the string | Yes |
| P11 | Host | the add toward the member | `ext_hold_add`: `h_ext`, the HTLC id, `h_out` | Yes |
| P12 | Host | its record of any commitment containing the fulfil's removal; so before HN-4 (settle) | `ext_hold_end` with the preimage; or with the cancel reason before HN-5 | Yes with a preimage; no for a cancel |

**Restart rules, the host.**
- `ext_pay` with no result: ask the node by hash (HN-2). Succeeded: journal P9 and fulfil. Failed: journal P9 and fail back. In flight: wait, never fail back. **Unknown to the node:** never pay again (Slice 5 piece 3, D-s5p2-7 applied; this replaces draft 1's "pay once more with the same figures"). P8 is saved before the node is asked, so after a restart the node may have the request, or may still receive it (`host-node.md` HN-B1 L-1). The host only tracks. It journals a failure (class `timeout`) and fails back only once `gz_hn_lost_pay_final` holds: 600 s past both the invoice's expiry and the call's timeout, and the chain moved on by half the span's blocks, at least 2. Only the run that saved P8 calls `pay`, and only once. Never a second payment for one hash.
- An incoming add with the quote TLV and no `ext_pay`: run PW-8 again and pay or fail back.
- *Slice 5 piece 3, as built (review A of #285):* tentative, to be compared with the owner's final answers.
  - **L-3.** An `ext_hold` still asking (no string saved) calls HN-3 again on restart, not HN-6. If the node made the invoice before the crash and refuses the duplicate hash, the hold ends refused and that invoice is not cancelled. Nobody can pay it, since its string was never returned. The fix is a cancel on such a refusal, once the port can tell "duplicate" from other refusals.
  - **L-5.** `accepted_at` and `out_committed` are saved with the next record of that hold, not on their own. After a restart, `hold_max_s` counts again from the restart (the tip bound still holds). A lost `out_committed` turns "the member failed it" into "forgotten", so the offer is re-added once. No money is at risk.
  - **L-6.** D-s5p2-8 ("a hash with any `ext_pay` is never paid again") holds while that `ext_pay` keeps its slot. `ext_claim` reuses the first resolved slot, so after 8 later payments the hash can be quoted again. HN-1a's track-first still stops a second node payment for it.
  - **L-1.** A batch holding any of P8 to P12 takes that record's 9.3 type, ahead of `payment_in` and `resolved`, so it is anchored (`gz_pay_record_type`).
- *Review B of #285, as built:* tentative, to be compared with the owner's final answers.
  - **M-b1.** P12 takes a member's fulfil only for the offer's own HTLC id, as well as its hash. Two colluding members can send a member-to-member payment with the hold's hash. Its fulfil is that forward's: P4 keeps the preimage, and it is passed back upstream. Matched by hash alone, the host took it as the hold's, failed the forward back after paying the member, and lost the amount when the node had cancelled (HN-4a).
  - **M-b2.** SIM-W8's deadline half is tested. An offer the host has signed into the member's commitment is forced at `go_on_chain_by(h_out)`, not a block later, and never cancelled at the node meanwhile. An offer the host has not yet signed is not forced: the member cannot claim it. SIM-W8's money half, the host's on-chain claim racing the member's, waits for on-chain claims in the simulator (D-s5p3-9).
  - **L-b4.** A hold request on terms above 1,000,000 ppm is refused (refusal 4) before the fee is computed. Such a fee exceeds the amount, so nothing could pass anyway, and `gz_pay_fee_msat` could overflow for amounts near 21e6 BTC.
- `ext_hold` with no `ext_hold_add`: ask the node (HN-6). Open: keep. Accepted: run PW-14 from step 1. Cancelled or expired: journal `ext_hold_end`.
- `ext_hold_add` whose add is in no journaled commitment: re-offer once if PW-14 step 1 still passes; else cancel at the node.
- `ext_hold_end` with a preimage: settle at the node (HN-4, idempotent) and retransmit the removal. If the node already cancelled during the crash, the host has paid the member and the public payer is refunded: the host's loss, bounded by `Δ_ext` and P12's order (SIM-W7 shows it does not happen when P12 precedes the settle).
- After a **restore**, `safety-rule.md` H22: the host pays nothing, settles nothing and offers nothing until its guard proves its records current. It cancels at its node every held payment it has no record of.

**Restart rules, the member:** Part 1 section 9 unchanged. A `payment_out` with a quote whose add was never committed is re-added once only if the quote has not expired; otherwise it is `failed` and the person re-quotes (PW-5).

## 26. Design decisions

- **PW-D1 [OPTIONS] The routing fee for a payment out (OD-15, TENTATIVE)** — designer: the host earns "Lightning Network routing fees" (1143/1:343), "0 LN routing fees" with sales or "non-0" (1143/1:418); silent on how it is shown — options: (a) a fixed schedule that covers any route, the host's risk; (b) the member sets a limit and the host keeps the surplus; (c) a signed quote per payment, route budget plus the terms' fee, the member pays the quoted total — **(c)**, OD-15's recommendation: the person sees one exact total before paying, the host cannot charge more, and the signed figures settle disputes — revisit if the quote's extra round trip (D17) costs too much on phones, or when the owner answers OD-15.
- **PW-D2 [OPTIONS] Swap-out (OD-11, TENTATIVE)** — designer: cooperative exit "possibly using a swap service" (1143/1:165) and an LSP-offered swap (1143/1:386) — options: (a) any outside service, paid as a payment out, first; host-offered later in 1.0; (b) host-offered from the start; (c) a swap client inside Gazpacho — **(a)**, OD-11's recommendation: no new on-chain script or record at first, and every check of a payment out applies — revisit when the owner answers OD-11 or the host-offered swap is planned.
- **PW-D3 [OPTIONS] How the node takes a payment for a member** — designer silent — options: (a) hold invoices by the host's node for the member's hash; (b) member-signed invoices with a fake channel caught by an interceptor — **(a)**: `HOST-NODES.md` checked it against LND's interface, the member keeps the secret — revisit with the Core Lightning adapter.
- **PW-D4 [OPTIONS] Who pays the host's fee on a payment in** — designer silent; Part 1: the payer pays the hint's fee — options: (a) the public payer pays it on top (invoice amount = the member's amount + fee); (b) it is taken from what the member receives, both figures shown — **(b)**: the person names what the payer pays, as common LSP wallets do, and the fee is the frozen terms' (0 on signet, S2-D7) — revisit if hosts want a separate receive term.
- **PW-D5 [CRITICAL] The host's delta toward the public network (the host's money)** — designer: incoming payments need the delays "plus margin" in `final_cltv_delta` (1242/1:786) — options: (a) reuse `fwd_delta`; (b) `Δ_ext = A + (B − 1) + M_host + K_node` per node — **(b)**, fail closed: without the A and the node's own cancel margin, a colluding payer and member take the host's money (SIM-W8). Since CE-1 (2026-12-21) also plus D, the member channel's claim delay, for the same reason; under `C_EXT_MAX` that refuses external receives in the cases D-claim1-10 lists (section 0's change note) — revisit once `K_node` is measured on LND (HN-OP-2).
- **PW-D6 [OPTIONS] Caps on public time locks** — designer: long deltas lock public funds and cut who can pay a client (1242/1:788; 1143/1:448) — options: none; `C_EXT_MAX` = 288 on hold invoices and `hold_max_s` ≤ 600 s on holds — **the caps** [P]: an invoice no ordinary payer could pay is worse than a refusal — revisit with signet measurements of public payers' CLTV limits.
- **PW-D7 [DEVIATION] No host-offered swap at first** — designer: "the LSP can offer a mutual exit ... offchain-to-onchain swap" (1143/1:386; 1242/1:901) — options: build it now; later in 1.0 — **later in 1.0**, under OD-11 (a): the designer's own cooperative exit already admits a swap service (1143/1:165) — revisit when OD-11 is answered.
- **PW-D8 [DEVIATION] One channel per payment** — designer: local multipath is needed once a member holds several channels (1242/1:795) — options: keep S2-D8; local multipath now — **keep S2-D8** until sales give members several channels, with the limit shown (PW-18; MT-71) — revisit at Slice 6a.
- **PW-D9 [OPTIONS] The member's onion for a payment out** — designer silent — options: (a) a one-hop onion to the host with a quote TLV; (b) the member builds the onion past the host and the node forwards it raw; (c) trampoline — **(a)**: every listed node can pay an invoice; (b) needs a raw-onion send not confirmed for LND [U] — revisit with the built-in node.
- **PW-D10 [UNCLEAR] Privacy toward the host** — designer silent — options: (a) accept and say so plainly at joining; (b) wait for raw-onion sending; (c) blinded paths — **(a)**: with an adapter on an ordinary node the host sees every destination and amount out, and the amount and member in — revisit when (b) is possible.
- **PW-D11 [OPTIONS] The default routing limit** — register rows 142 (Phoenix's documented cap 5,000 sat or 50 %, its library's default 2,000 sat or 30 %) — options: a percentage only; a percentage with floor and cap — **1 % of the amount, at least 10 sat, at most 5,000 sat** [P], the person may change it — revisit with signet fee measurements. Row 143 (Phoenix's 25,920-block refund delay) concerns swap-in, not swap-out: read, no effect here.
- **PW-D12 [CRITICAL] The host's delta toward the public network when paying out (the host's money; TENTATIVE, fix round 1, review rev264 H-1)** — designer: below the delays plus margin participants "***MUST*** drop the construction onchain" (1143/16:138-140); the margin is "needed by the node for downtime or forwarding purposes" (1143/21:5) — options: (a) Part 1's `Δ_in` alone, its extra A covering the race; (b) `Δ_pay = Δ_in + K_out`, `K_out` the node's outgoing broadcast delta plus the confirmation of its commitment and HTLC-timeout, measured per node; (c) `(n + 1)·A + (B − 1) + M_host + K_out`, without Δ_in's extra A — **(b)**, fail closed: on the public side the next hop can claim with the secret until the node's own HTLC-timeout confirms, which depends on the node's broadcast delta and on confirmation at the node's fee policy, not on our A; with (a) a public payee claiming late leaves the host paying `amt_out` + route fee while the member reclaims `amt_in` (SIM-W17). (b) keeps the extra A as the adapter's notice time; (c) would remove it to save A blocks of a public payment's lock — revisit when `K_out` is measured on LND (HN-OP-2), or if 6 blocks of public lock matter more than the margin.
- **PW-D13 [OPTIONS] Who owns `K_out` on the member's side (TENTATIVE, coordinator decision, fix round 2, review rev264b M-b1)** — designer: the margin is the node's, "needed by the node for downtime or forwarding purposes" (1143/21:5) — options: (a) the host folds `K_out` into the quoted `cltv_budget`; the member keeps `h_in = tip + cltv_budget + Δ_in(m) + PAY_PAD`; (b) a new `K_out` (or `Δ_pay`) field in the quote's signed bytes — **(a)**: `K_out` is per node and known only to the host; folding it in keeps every member computation on values the member has, needs no change to the 165 signed bytes or PW-V1, and the member's exposure is still bounded by `CLTV_MAX` and shown as `back_by`; a wrong budget fails closed at the host — revisit if members need to tell route time from the host's margin (for example to compare hosts), which (b) would show.

- **PW-D14 [OPTIONS] The quote bounds the node's limit and its own life on both sides (TENTATIVE, coordinator, Slice 5 piece 2; D-273-1, D-273-2 = review rev273b L-b2, L-b3)** — designer silent — options: (a) as draft 1: the node's limit from `h_in` alone, the member checking only `quote_expiry`'s lower edge; (b) the host caps `node_cltv_limit` at `cltv_budget − K_out + PAY_PAD` (PW-8 step 5) and the member refuses `quote_expiry` past `now + QUOTE_TTL + CLOCK_SLACK` (PW-4 step 6) — **(b)**: the cap stops a padded `h_in` locking the host's public liquidity about ten times longer than quoted, and a quote the host would not honour that long is not one PW-3 lets it sign; neither moves money or changes what the member pays — revisit when the owner reviews the coordinator's tentative choices, or if wallet clocks drift more than 30 s in practice.

Decisions applied and not re-opened: S2-D3, S2-D7, S2-D8, S2-D9, PM-D3, PM-D5, PM-D8, PM-D10, PM-D11, PM-D12; owner Q10 (a) (automation); design 2 (2026-12-03).

## 27. Open points

| # | Point | Owner | Recommendation |
|---|---|---|---|
| PW-OP-1 | `local-api.md` 17 lacks the reasons `quote_mismatch`, `quote_expired`, `quote_above_confirmed`, `no_route_in_quote`, `payee_refused`, `bad_host_invoice`, `above_one_channel`, and the fields `max_send_sat`, `max_receive_sat` | `local-api.md` (FAST) | Add them with the code; until then `failed` |
| PW-OP-2 | `K_node`, `K_out`, `hold_max_s` and LND's behaviour with a held payment across a restart | `host-node.md` HN-OP-2 | Measure on regtest before code; `Δ_ext` and `Δ_pay` use the measured values plus 2 |
| PW-OP-3 | The `gz_ext_quote_id` onion TLV number 65537 is in BOLT 4's custom range and read only by a Gazpacho host | Protocol registry | Register it in `PROTOCOL.md` 10 with the code |
| PW-OP-4 | Every BOLT 4 code value here [U] | SL2-C4a's successor | Re-read against the merged BOLTs before code |
| PW-OP-5 | A host's node id changes (new node) | Host | The member refuses invoices naming a node other than the last signed `ext_node_id` until a new signed quote or invoice names it |

## 28. Tests

The simulator first, with a fake node behind the port of `host-node.md` (HN-9). Each test asserts outcomes: balances to the satoshi on every party (member, host's factory side, host's node, the outside payee, the route), the payment's state, and txids and who spends each output where anything reaches the chain. Each rule's test also runs with the rule switched off and must then show the loss, the double payment or the overcharge.

| # | Rule | Scenario | Pass when (rule on) | Rule off shows |
|---|---|---|---|---|
| SIM-W1 | PW-3 to PW-9 | Pay out 50,000 sat; quote `route_fee_limit` 60, `host_fee` 50; actual route fee 42 | Member −50,110; host's factory side +50,110; node −50,042; outside payee +50,000; route +42; host net +68; member holds the preimage. The worked figures asserted: `cltv_budget` 208, `h_in` = tip + `cltv_budget` + `Δ_in(m)` + `PAY_PAD` = tip + 263, `outgoing_cltv_value` tip + 211, `node_cltv_limit` 187 (Slice 5 piece 1) | — |
| SIM-W2 | PW-9 step 4, PW-22 | The route needs 61 sat | Failed back `no_route_in_quote`; every balance unchanged; node paid nothing | Node limit raised and the fake node's guard off (HN-9): node −50,061, host net +49 (the host's own loss of budget, never the member's) |
| SIM-W3 | PW-9 step 1, 25 | Host killed after P8, before the node's answer; once per node answer (success, failure, in flight, unknown) | One node payment per hash; member ends `done` or `failed` as the node's answer; never both | P8 after the call, with the fake node's guard off (`host-node.md` HN-9): a crash between call and record pays the hash twice on restart (node −100,084) |
| SIM-W4 | PW-9 step 5 | The adapter is told to fail back while the node's payment is in flight; the node then succeeds | No failure until the node's answer; then `done` | The host's loss of 50,042 asserted: the member refunded 50,110, the payee paid |
| SIM-W5 | PW-9, D9, D11 | Host silent with the payment pending, to `h_in` and, separately, to E | Member's timeout txid at `h_in` returns 50,110; at E the design-2 payout pays the whole channel output; host's node paid nothing | — (member safety needs no host rule) |
| SIM-W6 | PW-13 | Hold invoices with a wrong hash, a wrong amount, a wrong description hash, `c_ext` = `c_m`, `c_ext` = 289, a payee other than `ext_node_id`, a bad `invoice_sig` | Each refused `bad_host_invoice`; nothing shown; no `invoice` string journaled | — |
| SIM-W7 | PW-16, P12 | Receive 30,000 with `fee_in` = 0 (the signet terms, S2-D7); host killed after the member's fulfil, before P12; after P12, before HN-4 | Before: the member retransmits, the host journals and settles. After: settled on restart. Member +30,000, node +30,000 from the payer, host's factory side −30,000 | P12 after the settle call: the node's cancel during the crash leaves the host −30,000 |
| SIM-W8 | PW-D5 | Receive; payer and member collude; the member claims on chain as late as it can: with CE-1, D blocks after the host's commitment, then A | Host settles at the node before `h_ext − K_node`; loses nothing | `Δ_ext` one A short, or D short (D left out of `Δ_ext`, CE-1): host pays the member 30,000 and the node refunds the payer. The money half waits for on-chain claims in the simulator (D-s5p3-9); D's part is held today by `c_ext` = `c_m` + 26 + D asserted in `test_payment_extpay.c` (mutants `pay-ext-d`, `pay-ext-chan-d`, `pay-ext-refused`) |
| SIM-W9 | PW-17, PW-18 | Pay out `max_send_sat` + 1; ask for an invoice of `max_receive_sat` + 1 | Both refused `above_one_channel` before any message; limits shown; balances unchanged | Sent: the host fails it at step 8 after a round trip, or the node is asked to hold a payment no channel can take |
| SIM-W10 | PW-17 | A public payer pays the hold invoice of 30,000 (`fee_in` = 0) in two parts of 15,000; separately, only one part arrives | Two parts: one payment of 30,000 offered to the member, both parts settled, member +30,000. One part: nothing offered; the node's own MPP timeout refunds the payer; balances unchanged | — |
| SIM-W11 | PW-4, PW-5 | Quote total above the person's limit; a second quote for the same invoice 1 sat above the confirmed total; `host_fee` 1 msat above the terms; a quote signed by another key | Each refused (`over_routing_limit`, `quote_above_confirmed`, `quote_mismatch`); no add sent | The member pays the higher figure: its loss of the difference asserted |
| SIM-W12 | PW-8 step 3, PW-10 | The host fulfils a payment whose add is 1 msat below the quote; the host's node pays above `route_fee_limit` by an adapter fault | The first failed `permanent_node_failure`, balances unchanged; in the second the member pays exactly `amt_in` and the host bears the excess | — |
| SIM-W13 | PW-9 step 3, 1143/27 | The host's node succeeds; the host withholds the preimage from the member; the member forces its exit at `stuck` (`h_in − A`) | Either the host claims the payment output with the preimage on chain (member's outputs: its main balance exactly, 50,110 less than before) or it does not and the member's timeout reclaims 50,110; txids asserted; never more lost than `amt_in` | — |
| SIM-W14 | PW-16, 25 | Crash mid-hold: the host killed after P11 and before the add; the member killed after its S2 with the payment committed, before release | Nothing lost: the host re-offers once or cancels; the member releases or fails back by L8's date; the node settles only after a release | P11 after the add: two offers for one held payment, the host's loss of one |
| SIM-W15 | PW-1 | Members at d = 1 and d = 3 request invoices; the tip is unknown | `c_m`, `Δ_in` and `Δ_pay` follow each depth (52 and 64 blocks for `c_m`; 70 and 82 for `Δ_pay` with `K_out` = 24); unknown tip: nothing requested, issued or accepted | A constant delta: the d = 3 member accepts a payment it cannot claim in time (L8 broken) |
| SIM-W16 | PW-19, PW-20 | Drain to an outside node, then idle to E; a reverse-swap invoice held until the on-chain claim; one never claimed | Drain: member −`amt_in` exactly, balance 0, payout at E shown "not owed"; swap: `pending` with `back_by` = `h_in`, then `done`, or reclaimed at `h_in` exactly | — |
| SIM-W17 | PW-8 step 5, PW-9 step 5, PW-D12 | Pay out 50,000 (quote 60 + 50); the public payee holds, the node's next hop goes silent, the node goes on chain at its broadcast delta, and the payee claims with the secret on chain one block before the node's HTLC-timeout confirms (`K_out` − 1 blocks after the node's expiry); the member silent | The host learns the secret from its node, forces the member's path by `go_on_chain_by(h_in)` and claims `amt_in` with the secret before `h_in`: txids asserted, host net +68 (less its on-chain fees), member −50,110 | `Δ_pay` set to `Δ_in` (the `K_out` term removed): the secret arrives too late, the member's timeout reclaims 50,110 at `h_in`, the node has paid 50,042: the host's loss of 50,042 asserted |
| SIM-W18 | PW-8 step 5, HN-7a | The node's tip 2 blocks ahead of the host's counted tip; then 2 blocks behind; then 3 ahead | Ahead by 2: `node_cltv_limit` counted from the node's tip, the node's outgoing expiry exactly `h_in − Δ_pay(payer)` at most, paid. Behind by 2: counted from the host's tip, paid. Ahead by 3: `pay` refused `node_unready`, the member's payment failed back, balances unchanged | `max` replaced by the host's tip: with the node 2 ahead its expiry falls 2 blocks after `h_in − Δ_pay(payer)`, and SIM-W17's late claim by those 2 blocks shows the host's loss |
| SIM-W19 | PW-4 step 5, PW-8 step 5 (Slice 5 piece 1, the last spec review's Low) | A host quotes a `cltv_budget` below the invoice's `c` + `K_out` (c = 80, `K_out` 24): 81 (the least the member accepts), 101 and 102 with equal tips; 102 and 104 with the node's tip 2 ahead | The member accepts each (it cannot see `K_out`). 81, 101, and 102 with the node 2 ahead: the host fails it back `incorrect_cltv_expiry` at PW-8 step 5, the node is asked nothing, every balance unchanged (fail closed, no loss). 102 with equal tips and 104 with the node 2 ahead: `node_cltv_limit` = 81 = c + 1, paid, the node's expiry plus `K_out` at most `h_in − Δ_in`; host net +68. The host's own quote refuses a route room below `c` (refusal 1) | — (the step's floor is what keeps the node's limit at or above c + 1; no loss either way) |
| SIM-W20 | PW-8 step 5, PW-4 step 6, PW-D14 (Slice 5 piece 2) | A member pads `h_in` by 0, 1, 2 and up to `tip + CLTV_MAX` against a quote of 184 blocks of route room; a colluding outside payee asks for a route of 1,885 blocks. Quotes with `quote_expiry` at `now + QUOTE_TTL + 30` s, one second more, and a year | `node_cltv_limit` 187 every time: the long route refused, nothing paid; the quoted 184-block route paid, host net +68. The quotes: accepted, then refused `quote_mismatch`, nothing paid | Cap off: the limit follows the padding (1,940), the node pays with a 1,885-block lock, ten times the quote's room |

**Regtest** (needs `GZ_BITCOIN_BIN` and an LND binary; three LND nodes as the public network): W1, W2, W5 (forced on chain, the member's timeout txid), W7, W8 (with the rule off, the loss on chain), W13 (the member's exit with the payment output spent by the host's preimage claim, or by the member's timeout), W17 (the public peer's late claim on chain, the host's claim on the member's path), W14; every program killed at every P8 to P12.

**Signet set** (plan draft 5): a payment both ways with an outside signet node we run, and a drain to it, at 0.1 sat/vB, every coin recovered and logged in the funds record.
