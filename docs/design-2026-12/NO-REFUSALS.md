# No refusals of incoming payments: accept like Lightning, bounded (owner decision)

Design note and spec proposal, 2026-12-21, job `norefuse`; changes, round 1 (job `fix359`); changes, round 2 (job `fix359b`); changes, round 3 (job `fix359c`); changes, round 4 (job `fix359d`); **changes, round 5** (job `fix359e`, after the consolidated critic triage of the whole incoming-payment package, both critics NACK; answered in section 12, earlier rounds in 12a to 12d). **SAFE lane, documents only** (it changes rules of the claim floor, the unprotected budget, the release checks and the claim ladder's broadcast). No spec text, code or test is changed here; one model script is extended under `tools/claimsafe/`. Proposed, for two reviews and the owner.

**Owner decision, 2026-12-21:** "I don't want refusals of payments." A member, a newcomer with no coin and no balance included, must never have an incoming payment refused, or failed back, because of the claim floor (p_min) or the unprotected budget (`UNPROTECTED_MAX`).

**Owner decision since the first draft, 2026-12-21 (register D-norefuse-pkg), the payment-protection package:**
- accept every payment;
- balance backing **on by default** from the first cleared payment, capped, consent shown once at join, can be turned off;
- the host goes first (D) and the claim ladder;
- one pending (released, unsettled) payment at a time;
- two towers from day one; **one working tower of the two is enough to release** (round 2: every rule here now says so, 4.3a);
- detect, log, alert; a plain disclosure at join;
- backing's default cap: **min(payment, 50,000, a share of the balance)** (3.1: the share, ½ recommended, is [OPTIONS] D-norefuse-5);
- **advanced opt-ins**, in this note (section 6): own tower, own servers, **strict mode** (refuse what cannot be enforced now), **wallet coin reserve**, the backing cap;
- the host-funded allowance (B2) **later, as a host badge, not built in** for the first milestone (appendix, section 9);
- the owner's tentative answers (coordinator's brief, 2026-12-21): **A1** D = 144; **A1b** 78,000 for 31–90-day factories, "think about what is optimal here and make sure we match" (answered in 2.5a); **A8** no refusals; **A9** one incident may exceed 10,000 sat, stated to him as **up to 49,999**.
- **A8 and A9 cannot both hold as stated.** Section 2.5 gives the true figures; **D-norefuse-14 ([CRITICAL] [OPTIONS]) puts the conflict to the owner with the options and their costs. This note does not decide it**: every rule below that depends on it is written per option.

**Built on:** `CLAIM-SAFETY.md` (#310, merged: the ladder, C1 to C5, p_min, sections 0, 1.5, 1.6, 4.5, 4.6, 5.1, 6.1, 11); `spec/channel.md` on main (1.2, 4.6, 7.3 L5 to L10, CH-12, D9, SIM-CH-15); `spec/exit.md` CH-20, CH-25, 5.4, P-1, open point 48; `spec/safety-rule.md` option C; `spec/watchtower.md` 7.2, WT-T12, WT-T25; `CLAIM-FLOOR.md` (#355, open, branch `claim-floor`: the rows by D and lifetime, p_rate(L)); `CLAIM-WAYOUT.md` (#347, open: balance backing 4.3, the wallet coin D-wayout-2, strict mode D-wayout-9); `CLAIM-FUTURE.md` (#356, open: B2, later); #354 (open, branch `claim-build-1`); `docs/KNOWLEDGE-BASE.md` 9a (#357, open); `THREAT-MODEL-2.md` (#358, open: HH-12 to HH-16). The designer's posts 1143/16 (the drop) and 1242/1 (the reserve as "deposit insurance") as cited by #310 and #347. **Scope:** as #310, the first milestone's advanceless design-2 trees.

**Marks.** **[M]** measured here with `tools/claimsafe/norefuse.py` on mempool.space's block fee-rate series (two saved copies fetched 2026-12-20, named by fingerprint in 2.5); **[#n]** carried over from that PR; **[C]** spec or code on main at `360ee16c`, or a named branch; **[R]** reasoned here; **[A]** an assumption, to be measured on signet.

**Wording rule.** What is left below a protection level is an **economic floor: capped, disclosed**. A residual that rests on one tower doing its job (a release held by one counting tower of two, whose independence from the host is declared, not verifiable) is called **tower-dependent: capped, disclosed**. A residual that rests on the phone alone (a release without any tower) is called **device-dependent: capped, disclosed**. This note never calls any of them anything else.

**Depends on LH-1** (round 5; section 2.9). The floors of 2.5 and 2.5a, the join screen's odds (2.7) and every statement here that the payout is safe assume **LH-1 (b) with D-lh1study-7's climb-budget floor** (#360, `LH1-STUDY.md`), adopted as a gate before member balances. Without LH-1 a late host can still choose its moment after E, which these figures do not model.

## Precondition: when "no refusals" takes effect (round 5, hard gate)

**Nothing in this note removes a refusal from a build until every gate below is in code, merged and tested in that build.** Until then the current refusal rules stay exactly as on main: L5, L6 and L7 (`channel.md` 7.3), CH-20 (a), CH-25 (iv), #310's C3 and the invoice cap of PM-3; R6, R7, R8, R33, R40 and R61 of section 1 keep refusing. The spec pass may adopt the text of section 8, but every refusal it removes carries the line "takes effect only in a build with G1 to G5 (NO-REFUSALS.md, Precondition)", and lifting the balance gate (#215, G43) waits for the same gates.

| Gate | What must exist | Spec rows | Tests that must pass in that build (red today) |
|---|---|---|---|
| **G1. One unsettled payment at a time** | While one released payment is unsettled on a channel, the next fulfil waits (C2), per channel and per payment hash across channels | #310 C2 and 6.1 step 2; NR-2 (2.1); R35; `channel.md` 7.3 (new row with L11, L12) | CS-22 (the second released only after the first settles); CS-14 as diffed in 8.1 (a ninth payment waits); HH-12m as diffed in 7.3; HH-17b and the mutant `nr-c2-off` killed |
| **G2. The claim ladder signed and journaled at release** | At every release the ladder is built through the signer (`gz_sg_ch_claims`) and journaled before the fulfil; no journaled ladder, no release | #310 6.1 step 3, CE-2 (the release state "ladder journaled"), CE-4, SG-2, J-1 | CE-4's unit tests and vectors; SG-2's signer refusals; CS-20; a claim-gates test that a release whose ladder the signer refuses, or whose journal write fails, sends no fulfil (mutant: ladder step skipped) |
| **G3. A tower acknowledgement of the claim before release** | Before the fulfil, at least one counting tower (two where 4.3a's cap applies, per Q1) acknowledges blob and seal; CE-3's hold wired | #310 6.1 steps 4 and 5, L11 (8.2), C3 as diffed in 8.1, CN-R1, CE-3, T-1 | CS-16 and CS-24 as diffed in 8.1; HH-17f; HH-17k (4.3a); SIM-CH-8 as diffed in 8.2; CS-23 |
| **G4. The release budget counts the payment being released** | `gz_che_fulfill` compares with the candidate added (`unprotected(e) + a->amount > umax` when the payment will be exposed), or E_rel under this note | #354 (claim-build-1), the triage's LT-01 (e) | a unit test at an empty budget with one payment above it, and a mutant of the candidate term, both killed |
| **G5. The climb on non-inclusion** | Towers and the watcher climb the ladder whenever the broadcast rung goes unmined (3.2, G-1 and G-2 as corrected in round 5) | 3.2; #310 5.1 as diffed in 8.1; T-2, T-3 | CS-13; HH-17j (a calm mempool, blocks that exclude the claim); the mutant `nr-estimate-climb` killed |

LH-1 (2.9) is a separate gate before member balances; it gates the payout statements and the floors' odds, not the refusal removals themselves.

## For the owner: four questions (round 5)

- **Q1. One tower of two** (4.3a, D-norefuse-23, D-norefuse-24). (a) **Recommended:** a payment above 49,999 waits up to T_tw (10 minutes) for the second counting tower; then it is released, counted in E_rel as tower-dependent and alerted; after the second tower has been silent for 6 hours, an alert, amber "one tower" on Home, and a third tower tried. (a′) The same, but wait to the release deadline and fail back (a hard cap, a refusal while a tower is down). (b) No cap; alert and join disclosure only. (c) Two acknowledgements always (refusals come back).
- **Q2. LH-1** (2.9). Adopt LH-1 (b) with D-lh1study-7 as a gate before member balances? **Recommended: yes.** Until then the floors' odds and the payout statements are conditional.
- **Q3. The ceiling and the standard factory's floor** (2.5b, 2.5a, D-norefuse-14, D-norefuse-22). Under every option one incident can take **one payment of up to 200,000 per channel** (the largest the channel accepts), **about 142,000 at most in any fee stretch since 2017** (141,993), plus `UNPROTECTED_MAX`; `CLAIM-FUTURE.md`'s "at most 10,000 per incident" does not hold. For the 30 + 3-day factory: **67,000 (recommended: the lowest floor that matches #310's test)**, 50,000 (a trade: misses 1.87% of windows against 1.64%) or 78,000 (your tentative A1b: matches, wider band).
- **Q5. Automatic spends** (3.1, D-norefuse-26, [DEVIATION]). Backing on by default and towers broadcasting backed or coin rungs are automatic spends of member money, against your Q10 refinement ("standing consents re-confirm on material term changes and expire; absolute fee caps on automatic spends") and Q7 (c) ("more only when the person chooses"). (a) **Recommended:** a standing consent, re-confirmed when p_min's row, the share, the cap or the host changes and at least yearly, with absolute caps; towers end holds only on a member order confirmed with the amount (#348). (b) Backing only by a button, per payment.

---

## 0. The answer, in plain words

1. **What refuses today.** 64 places in the specs, the code and the open proposals can refuse or fail back an incoming payment (section 1). **13 are floor or budget refusals**: they go (one, the host's own minimum, is disclosed). 16 are safety checks of the balance, kept as waits or as the channel ending. 10 are timelock or route limits. 13 are capacity limits and 12 are checks that the payment is valid, as in any Lightning node.
2. **The rule: accept like Lightning, bounded.** Every incoming payment that fits the channel's capacity is committed and released, whatever its size. p_min never refuses one, and `UNPROTECTED_MAX` refuses one only in a wallet with no tower or backup configured at all (2.6, 8.2's single definition); **the one exception left open is D-norefuse-14 (b), if the owner chooses it**. What bounds the loss is a rule #310 already has: **one released, unsettled payment per channel at a time** (C2). Only a released payment can be lost; an unreleased one still belongs to the payer. With an honest host the k-th payment of a burst waits about k × 0.5 to 1.4 s on clearnet (k × 2 to 6.2 s over Tor), a lower bound to be measured (2.3).
3. **The worst case of one incident (a host closing at a bad moment), per channel: always one payment, plus the member's own unprotected sends (at most `UNPROTECTED_MAX`, 10,000).** That one payment is either
   - **below its protection level**: lost if the host waits for a stretch above its claim's top rate. Its size is below the line B: **p_min − 1 if nothing caps it** (49,999 in a ≤ 30-day factory on a calm day; 77,999 in every 31–90-day factory today; 125,273 at the 90th percentile of the market term and 283,657 at its worst day since 2017, capped by the largest payment the channel accepts, 200,000 in production builds; at least 149,999 with no fee history: 2.5), or 49,999 under the cap of D-norefuse-14 (b); or
   - **at or above it, in the floor's miss**: a stretch above the floor's top rate held for D/2 blocks (1.64% of 30-day windows since 2017, up to 3.96% for 90-day factories; 0 to 2.37% in 2024–2026). A payment is lost only in a stretch above **its own** top rate, (p − 330)/152, so a stretch at L takes only payments below 330 + 152 × L: **at most 141,993 in any stretch since 2017** (932 sat/vB). `payment_max_sat` (200,000 in production builds, R48) is at stake only in a stretch above 1,313 sat/vB, never seen. This is #310's residual, under every option.

   So **"exactly 49,999" is not the worst case under any option**: the ceiling per channel and incident is **one payment of up to 200,000** (the largest the channel accepts; what a stretch can take sets how much of that is at stake: **about 142,000, 141,993, in the worst stretch since 2017**), plus `UNPROTECTED_MAX` (10,000). That ceiling is the same under every option, and it is per channel: k channels shared with one host, k times (2.5b, the one place every other document cites; the sum with backing, own sends and the payout is there too). **What the options change is how often more than 49,999 is at stake** (2.5, the A9 trade): under (b) only in the floor's miss (the standard 33-day factory with its own row 1.87% of windows since 2017 / 2.37% in 2024–2026; 60-day factories 2.16% / 0%; 90-day 3.96% / 0%); under (a) also whenever a band payment is withheld into a stretch above its own top rate, from 326.8 sat/vB (a 50,000-sat payment: 7.55% / 6.23% for 33 days, all of the difference on market-term days; 12.04% / 10.47% for 60 days, 16.61% / 13.77% for 90 days).
4. **A8 against A9: the owner chooses** (D-norefuse-14, 2.5). **The cost of the recommendation, first:** under (b) with the 33-day row nothing is refused on calm days, and on high-fee (market-term) days a payment from 50,000 up to that day's floor is failed back unless backed; under the recommended (a) it is accepted, and a 50,000-sat one is then at stake in about 25% to 35% of those windows (25.1% since 2017, 35.4% in 2024–2026), so in the standard 33-day factory more than 49,999 is at stake in 7.55% / 6.23% of windows against (b)'s 1.87% / 2.37%: about four times as often since 2017, and about 2.6 times in 2024–2026. (a) **No cap**: nothing refused; the line floats with p_min, disclosed live. (b) **Cap at 49,999**: a payment from 50,000 up to its protection level is failed back within 10 minutes unless backing or the coin reserve lifts it; in a 31–90-day factory that refuses 50,000–57,637 **whatever the balance**, every day. (c) **Keep the floor at 50,000 by factory life** (≤ 30 days to E, or the 33-day row of A1b). (d) **Size backing or the reserve for the band.** **Recommended (round 5): (a) with the 33-day row at 67,000 (D-norefuse-22, the lowest floor that matches #310) and the reserve offered at join (d2)**: every payment (a) accepts above 49,999 is no more exposed than the 49,999-sat payment the owner already accepted, but the standard 30 + 3-day factory's line is then 66,999 on calm days, so **A9's 49,999 holds only in factories of up to 30 days, on calm days**. At 67,000 the A9 trade is: (a) a withheld 50,000-sat payment at stake in 7.55% / 6.23% of 33-day windows (its own exposure, whatever the floor); (b) more than 49,999 at stake only in the floor's miss, 0.92% / 2.37%, at the price of failing back 50,000–66,999 to every newcomer every day until a balance of 84,880 or a reserve of 42,440. Round 4 recommended (c2), a 33-day row of 50,000 (line 49,999 on calm days), which misses more often than #310 accepted; it stays an option, with that cost. **The trade, plainly:** both options have the same ceiling; (b) makes "more than 49,999 at stake" as rare as the floor's miss, at the price of failing back real payments every day in 31–90-day factories; (a) refuses nothing, and a withheld band payment puts more than 49,999 at stake more often than (b)'s miss in every factory, the standard one included (33 days: 7.55% against 1.87% since 2017, 6.23% against 2.37% in 2024–2026), and in 31–90-day factories every day (60 and 90 days: four to six times as often since 2017; 10.47% / 13.77% of windows against 0 in 2024–2026). In the standard factory all of the difference falls on market-term days (26.7% / 16.6% of days), when a 50,000-sat payment is at stake in one window in four (since 2017) to one in three (2024–2026); on calm days (a) and (b) accept the same payments (2.5).
5. **A1b** (2.5a): in this model the floor protects nothing by itself; it labels and, under (b), refuses. For the standard 30 + 3-day factory **its own 33-day row at 50,000** misses 1.87% of windows since 2017 (1.70% per 30 days) and 2.37% in 2024–2026: **more than #310 accepted (1.64% / 2.37%)**, so by 2.5a's own rule it does not match. **The lowest static floor tested that matches is 67,000** (0.92% / 2.37%), with a band 50,000–66,999 every day (under (b) refused to a newcomer; a balance of 84,880 or a 42,440 reserve lifts all of it; under (a) a calm-day line of 66,999); a fee-adaptive 50,000 (margin 4) also matches (1.78% / 0), with p_min above 50,000 on 43.7% of days instead of 26.7%. 78,000 misses 0.92% / 0, with a band 50,000–77,999 and a coin reserve of 105,418 against 66,734. **Recommended (round 5): 67,000, the match.** **50,000** is an option as a trade, not a match (no band on calm days, so A9's 49,999 holds there, at 0.95 points more misses since 2017 than 67,000: 1.87% against 0.92% of 33-day windows; equal, 2.37%, in 2024–2026). **78,000** (the owner's tentative A1b) also matches (0.92% / 0) with a wider band and a larger reserve. The owner chooses (Q3, D-norefuse-22). The row is set by the factory's active period plus its dying period (30 + 3 = 33 days), not by the time to E, so LH-1's later E (about 206 blocks, 34.4 days to E) does not move it to the 60-day row (2.5a).
6. **Backing, on by default, never burns for nothing** (section 3). Default cap: **X = min(the payment, 50,000, ½ of the balance)** (the owner's form; the share is [OPTIONS] ¼ / ½ / all, D-norefuse-5); up to 4 × the payment ("to the floor") is an advanced opt-in. **Guard, corrected in round 5:** towers and the watcher **first** broadcast the lowest matured rung that clears the market, then **climb one rung for every block in which the broadcast rung is not mined (N = 1), whatever the fee estimate**, up to the highest matured rung; backed rungs follow the same schedule once the coinless top has gone 2 blocks unmined; never against a commitment whose revocation they hold. A rung that only had to clear the estimate would let a host that mines, or pays pools, keep the mempool calm, leave the cheap rung out of its blocks and take the payment at its timeout for the price of a low-rung fee; with the climb the top rung (fee p − 330) is on offer from block D/2 + 1 at the latest until the timeout at D, so excluding it costs more than the payment (3.2a). So in a calm market whose blocks include the claim, a late-waking or stale broadcaster spends **0** of the balance; a censor can make the member burn up to the payment, and up to X of the balance when backed, to miners, and gains from it only the blocks it mines itself (3.2a). In the owner's example (five payments of 20,000) the first payment is exposed in 9.8% of 30-day windows (2024–2026) and 21.3% (since 2017); the second 9.3% / 19.9%; the third to fifth 6.0% / 13.9% each.
7. **One working tower is enough** (4.3a, the owner's package). Release waits for one counting tower's acknowledgement of blob and seal; the second is sought, not awaited. What that loses: while only one tower holds a released payment's ladder, that payment is lost if the host closes **and** that tower fails or works with the host **and** the phone is offline for D blocks; one payment per channel, until the second tower takes it or the payment settles. That residual is **tower-dependent** (the member cannot verify that a tower declared independent is not the host's), and round 5 caps it: **recommended (Q1 (a)), a payment above 49,999 waits up to 10 minutes for the second tower, then is released counted in E_rel as tower-dependent and alerted; after 6 hours of the second tower's silence, an alert, amber "one tower" on Home, and a third tower tried**; the join screen discloses it (2.7). **Both towers down** (no acknowledgement): the owner's options are wait (fail back after about 7.7 h), fail back fast, or release within a bound on the device alone; **recommended (round 5): fail back after 10 minutes (option (b)), unless an always-on watcher or the person's own tower is declared; then release one at a time what L9 allows, at most `UNPROTECTED_MAX` less the balance, per channel, flagged "rests on this phone"** (D-norefuse-4).
11. **LH-1** (2.9). The floors' odds and the payout's safety assume LH-1 (b) with D-lh1study-7 (#360); without it a late host still chooses its moment after E.
12. **Automatic spends** (3.1, D-norefuse-26). Backing by default and towers broadcasting backed or coin rungs spend member money without a per-payment button: a [DEVIATION] from the owner's Q10 refinement and Q7 (c), for the owner to re-confirm (Q5).
8. **One at a time is not a hidden refusal** (section 4). A host that withholds its revocation stops the channel by itself: BOLT 2 forbids releasing any later payment until it is irrevocably committed, which needs that revocation. What our rule added (payments held 7.7 hours before failing back) is removed: on a channel detected as stalled the held payments fail back at the drop's grace and the channel stops issuing invoices.
9. **Outside coins** (section 5). An online member with a coin can attach a child to a low rung (TRUC, one parent one child): it claims the whole payment at any market, paying the market fee on about 320 vB from the coin. The host cannot see an undeclared coin. Above the coinless top that costs more than the payment, so, like backing, it is a deterrent, not a gain. **The coin reserve opt-in**, pre-signed: about 66,700 sat makes any payment as protected as a 50,000-sat one (105,400 for the 78,000 floor; 57,638 covers just the band 50,000–77,999 of D-norefuse-14 (b)); one coin serves every payment in turn.
10. **The floor stays, with a new job.** p_min (#310, #355) stops being a refusal threshold. It becomes **the line the join screen discloses and backing aims at**.

---

## 1. Every place an incoming payment can be refused or failed back

**Classes.** **F**, floor or economic: a refusal because the payment is small or a budget is full. The owner's rule removes these. **S**, safety of the balance: the member waits (or freezes, or the channel ends) to keep its balance or its claim safe. Kept, as waits. **T**, timelock or route limits. **C**, capacity of the channel, the host or the node. **P**, a payment that is not valid for this member (as any Lightning node).

"Refuse" means `update_refused` (`channel.md` 7.4) or an invoice not issued: the member never signs a commitment holding it. "Fail back" means the payment is committed and failed with `update_fail_htlc`. Line numbers are main's at `360ee16c`; on #354 (`claim-build-1`) `chan_engine.c` lines after 580 move by +7.

### 1.1 Specs and code on main (and #354)

| # | Where | Check | What happens | Class | Under this note |
|---|---|---|---|---|---|
| R1 | `channel.md` 7.3 L1, CN-17; `chan_engine.c:944` (`recv_add` calls `fail()`); `pay_payee.c:114, 201` | The zero-balance gate: not a design-2 factory | Refuse (code: the channel fails) | S | Kept: no balance can be safe there |
| R2 | L2, CH-14; `chan_engine.c:911` `GZ_CHE_WHY_CAP` | Balance + pending incoming ≤ `channel_sat` | Refuse | C | Kept |
| R3 | L2a; `:913` `WHY_RESERVE` | ≤ `channel_sat` − `host_reserve` (opt-in) | Refuse | C | Kept |
| R4 | L3, 7.5; `:915` `WHY_COUNT`; host side `:732` | At most 4 payments pending each way | Refuse; the host never offers a fifth | C | Kept; C2 holds slots longer in a burst (2.3, D-norefuse-20) |
| R5 | L4; `:917` `WHY_IN_FLIGHT`; `pay_forward.c:91` (`max_in_flight_sat`) | Pending incoming ≤ `max_htlc_value_in_flight` | Refuse | C | Kept |
| R6 | L5, `exit.md` CH-20 (a); `:918` `WHY_COPY`; `pay_payee.c:124-131` (invoice room capped at `UNPROTECTED_MAX`) | No counting copy yet, and balance + pending > `UNPROTECTED_MAX` | **Refuse at commit**; the invoice says `above_receivable` | S | **Changed when a copy is configured: wait at release** (2.6, D-norefuse-3). With none configured: kept, as a build state |
| R7 | L6 (incoming part), CH-25 (iv); `:920` `WHY_BUDGET` (`unprotected()`, `:363`) | Trimmed incoming, untrimmed below `htlc_safe`, and L7's payments over `UNPROTECTED_MAX` | Refuse; the host "MUST NOT offer one" | **F** | **Removed** for incoming payments (2.4) |
| R8 | L7 (a) and (b); `chan_engine.c:329` (`l7_counts`); `gz_che_fulfill` `:1148-1151` | A coinless member while fees are high, or no package check passed: the payment counts in L6 | Refuse at commit; **fail back at release** | **F** | **Removed** (#310 replaces L7 with the ladder). Production builds today: `chanpart.c:349-351` sets `fee_high = 1`, `pkg_ok = 0` and `copy_any = 0`, so every incoming payment counts and none above 10,000 sat can be received (a build state) |
| R9 | L8, `exit.md` 4.4; `:921`; release `:1148`; `pay_payee.c:226`; `pay_forward.c:105` `expiry_too_soon` | The expiry far enough, the tip before `host_stop_credit` | Fail back | T | Kept; #310's I-2 makes L8 gate only the own route. Production builds: see R51 |
| R10 | L9, CH-12, CH-20 (b); `:1138`, `:1155-1158` | Irrevocably committed; above `UNPROTECTED_MAX`, a counting copy's acknowledgement | **Wait**; fail back if L8's date passes | S | Kept, as a wait (towers down: 4.3) |
| R11 | L10, 7.1; `:927` `WHY_FLOOR`; host side `:752-756` | The host's output keeps its floor | Refuse; the host does not offer | C | Kept (the host's liquidity) |
| R12 | qr197 M1; `:908` `WHY_ENV`; release `:1143` `E_WAIT` | The wallet does not yet know the tip | Refuse at commit (seconds, at start-up); wait at release | S | Kept: transient |
| R13 | CN-18; `:943` `GZ_CHE_E_FROZEN`; release `:1146-1151` | The gate failed after the commit | Freeze; the code still fails back when nothing is held | S | Kept |
| R14 | `:946` | The update log is full (64) | The channel fails | C | Kept |
| R15 | `local-api.md` IL-5; `pay_payee.c:300-303` | The idle lock froze the channel | `temporary_channel_failure` | S | Kept |
| R16 | 7.4, 13.3 | The host signs or keeps a refused update; a bad signature | The channel fails | S | Kept |
| R17–R21 | `payment.md` PM-14 2 to 5; `pay_payee.c:204-222` | Bad onion; unknown or expired invoice; already paid; wrong `payment_secret`; wrong amount | Fail back | P (5) | Kept |
| R22 | `terms.md` 4.6 term 74 `payment_min_sat`; `pay_forward.c:88` | Below the host's own minimum (forwarded payments) | The host fails it (`amount_below_minimum`) | **F** (a host term) | **Disclosed** at join; the member's floor never feeds it (D-norefuse-11) |
| R23 | Term 76 `payment_max_sat`; `pay_forward.c:89` | Above the host's maximum | The host fails it | C | Kept, disclosed (with R48) |
| R24 | PM-12; `pay_forward.c:84-86` | The stop dates (`host_stop_credit`, `host_force_by`) | `channel_disabled` | T | Kept |
| R25 | PM-4, PM-10 5a; `pay_payee.c:225`; `pay_forward.c:93` | Above `CLTV_MAX` | `incorrect_or_unknown` (payee), `expiry_too_far` (host) | T | Kept |
| R26 | PM-10 7, PM-D8; `pay_forward.c:102-104` (on #354 the delta carries D) | The incoming delta | `incorrect_cltv_expiry` | T | Kept |
| R27 | PM-10 6; `pay_forward.c:97` | The fee too low | `fee_insufficient` | P | Kept |
| R28a | PW-12 1; `pay_extpay.c:442-451` | The hash already held on another channel | Refused | P | Kept |
| R28b | PW-12 1; `pay_extpay.c:442-451` | The host or the node paused | Refused | C | Kept (split from R28, review B L-4) |
| R29 | PW-13, PW-12 4; `pay_extpay.c:456-466` and `:884-887`; **#354 D-claim1-10** | `c_ext` > `C_EXT_MAX` = 288 | `REFUSE_AMOUNT`: on #354, every external receive on real factories at D = 144, and every one at D = 288 | T | **Fixed by I-2** ((b′)), not here; a timelock limit, not the floor |
| R30 | PW-16; `pay_extpay.c:615-631` | `hold_max_s` (600 s) | The hold cancelled | T | Kept |
| R31 | #354 only: `signer/chan_sign.c:370-381` (SG-1, CN-14a) | The host's HTLC-timeout without nSequence D | The member's signing fails; the channel fails | S | Kept |
| R32 | #354 only: `chan_engine.c:580-581` | `claim_delay` outside 36..65535 | `gz_che_init` refuses | T | Kept |

**Added in round 1** (review A M2, review B L-1, and the nits):

| # | Where | Check | What happens | Class | Under this note |
|---|---|---|---|---|---|
| R46 | `pay_extpay.c:463` | `payment_min_sat` on the external receive path | Refused | **F** (a host term) | **Disclosed**, as R22 (D-norefuse-11) |
| R47 | `pay_extpay.c:829-831` | `fee_in` ≥ amount | Refused `below_payment_min` | P | Kept: after the host's fee the payment delivers nothing; disclosed with R22 |
| R48 | `chanpart.c:107, :1883, :2739` | `PAY_MAX_SAT` = 200,000, for invoices and as production `payment_max_sat` | Invoice not issued; the host fails larger ones | C | Kept as a capacity term, disclosed at join with R23 |
| R49 | PM-2; `pay_payee.c:118-121` (invoice), `:201` (fail back) | `path_seq1`: every path transaction carries nSequence 1 | Invoice refused (`path_delay`); fail back | T | Kept |
| R50 | S2-D8; `payment.md:82`; `pay_payee.c:217-218` | A multi-part payment (`total_msat` ≠ `amt_msat`) | Fail back | P | Kept for the milestone: the host combines the parts into one HTLC (PW-17), so a payer's split payment still arrives. This is the first milestone's one-channel-per-payment measure, already marked MT-71 (`spec/payment.md` 22); in the real 1.0 local multipath replaces it, with C2 per payment hash (2.4, D-norefuse-16) |
| R51 | `chanpart.c:456` | Production `host_stop_credit` = 1, so L8 fails back every payment | Fail back | T | A build state, as R8's note: production builds cannot receive until the real dates are wired. This is the stand-in stop already marked MT-58 (`docs/notes/d2-open.md` 10); the factory's real `host_stop_credit` replaces it |
| R52 | `chan_engine.c:1337-1349` | An `update_fee` out of range | The channel fails | S | Kept |
| R53 | `chanpart.c:1729-1734`, `GZ_CHW_MAX_ENTRIES` 4096 | The penalty file is full | Receiving stops for good on that channel | C | Kept, flagged: a permanent stop no one sees coming (D-norefuse-19) |
| R54 | `pay_engine.c:313` | The inbound table (24) is full | Refused | C | Kept |
| R55 | `safety-rule.md` C13; `close.md` T-CL-5 | A cooperative close under way | No new payment | C | Kept: the channel is ending |
| R56 | `channel.md` pause, rotation and restore states | The channel paused, rotating, or restored and not yet re-synced | No new payment | S | Kept |
| R57 | `pay_payee.c:133` | `GZ_PAY_E_FULL`: invoice slots full | Invoice not issued | C | Kept |
| R58 | `chan_engine.c:935-938` (`recv_add`) | Amount 0, amount > `GZ_CH_MAX_AMOUNT`, or a bad cltv | The channel fails | P | Kept (review A's nit: these are validity checks, not R12/R14) |
| R59 | `pay_payee.c:106-108` | An amount that is not whole sats | Invoice not issued | P | Kept |
| R60 | `pay_payee.c:224` | The onion's cltv above the HTLC's | `final_incorrect_cltv_expiry` | P | Kept |
| R61 | `exit.md` 5.4 rules 4 and 6, `:939` (P-1's cap), `:990`, `:998`, `:1815`, open point 48 `:2167`; `safety-rule.md:713` | A released claim the climb or the coin cannot defend counts toward `UNPROTECTED_MAX`; under open point 48 (a) "a payment between that ceiling's room and A5_min is refused" | Refuse (through L6) | **F** | **Removed**: counted (incoming: E_rel), never refused (8.3) |
| R62 | `safety-rule.md:632` (option C, the twin of CH-20 (a)) | As R6 | Refuse at commit | S | As R6 (8.4) |
| R63 | `watchtower.md:402` | `no_live_tower`: the next update of the channel held (CH-20 (b)) | Wait | S | Kept, as a wait (towers down: 4.3) |
| R64 | `watchtower.md:575` WT-T12, `:591` WT-T25 | Tests that assert R6 and R7 | — | (tests) | Rewritten with R6 and R7 (8.5) |

### 1.2 The merged study and the open proposals

| # | Where | Check | What happens | Class | Under this note |
|---|---|---|---|---|---|
| R33 | #310 C1, 9.1 item 5, L12 (proposed), CS-19 | Below p_min: counted in L6 | Refused when L6 is full | **F** | **Removed**: counted in E_rel, never refused (2.4); under D-norefuse-14 (b) only, if the owner chooses it, the band from 50,000 up |
| R34 | #310 9.1 item 6, CE-5, CS-17 | The fee estimate unknown (fewer than two counted servers) | No release; fail back at the release deadline | **F** (it only guards p_min's input and the own route) | **Changed**: p_min = max(last, P_none, row), own route closed, release goes ahead (D-norefuse-8) |
| R35 | #310 C2, 6.1 step 2 | One released, unsettled payment per channel | Wait | S | **Kept: the bound of this design** (2.3, 4) |
| R36 | #310 6.7 CN-R1, quiet channel | Release only on a quiet channel | Wait | S | Kept; "quiet" made precise (D-norefuse-17) |
| R37 | #310 C3, 6.5, L11 | Fewer than two counting towers' acknowledgements | Release only within `UNPROTECTED_MAX` | S (expressed as a budget) | **Changed**: one counting tower's acknowledgement releases (the owner's package, 4.3a); with none, the towers-down rule (4.3, D-norefuse-4, [CRITICAL]) |
| R38 | #310 6.1 step 4 | Two blob acknowledgements missing at the release deadline | Fail back | S | As R37: one is enough; none, the towers-down rule |
| R39 | #310 6.1 step 2, D-claimsafe-21 | The release deadline h − A | Fail back | T | Kept |
| R40 | #355 2.4 | Counted, and the budget full; "a single payment from N + 1 up to X sats is refused"; at release after the floor rose | Refuse; fail back | **F** | **Removed** (8.6) |
| R41 | #355 D-claimfloor-7 | The member announces its floor; the host fails at once what L6 cannot take | The host fails it toward the payer | **F** | **Withdrawn** (D-norefuse-9) |
| R42 | #347 D-wayout-9 | Strict mode: refuse everything below the floor (opt-in) | Refuse | **F**, by the person's choice | **Kept as an advanced opt-in, off by default** (owner; 6.3, D-norefuse-10) |
| R43 | #347 4.6, #355 2.2 item 5 | Backing voided or no longer covering at release | Re-counted; refused if L6 overflows | **F** | **Re-counted only** (under D-norefuse-14 (b), if chosen, a band payment no longer lifted fails back) |
| R44 | #356 3.5 | All B2 slots in use | "Counted or refused as today" | **F** | Later (B2 is not built for the first milestone, section 9); when built: counted only |
| R45 | #356 3.3 | The host lacks the balance for F | "Fails the payment upstream, as today" | **F** | Later, as R44: offered uncovered |

### 1.3 Counts

| Class | Count | Rows |
|---|---|---|
| **F, floor or economic (removed, or disclosed for the host's own term; R42 kept only as the person's opt-in)** | **13** | R7, R8, R22, R33, R34, R40 to R46, R61 |
| S, safety of the balance (kept, as waits; R6, R37–R38 and R62 changed) | 16 | R1, R6, R10, R12, R13, R15, R16, R31, R35 to R38, R52, R56, R62, R63 |
| T, timelock or route | 10 | R9, R24, R25, R26, R29, R30, R32, R39, R49, R51 |
| C, capacity | 13 | R2 to R5, R11, R14, R23, R28b, R48, R53, R54, R55, R57 |
| P, validity | 12 | R17 to R21, R27, R28a, R47, R50, R58, R59, R60 |
| **All** | **64** (R1 to R63 with R28 split; R64 is a pair of tests, not a place, and is not counted) | |

On main alone (R1 to R30 and R46 to R63; R31 and R32 are #354's): F 5 (R7, R8, R22, R46, R61), S 11, T 8, C 13, P 12, 49 in all. The other eight F rows (R33, R34, R40 to R45) are in the merged study's proposed rules and the open PRs.

Three tests in #358 assert F refusals and change with them (7.3): HH-12's row "10,000 with 5,000 already unprotected: refused at release", HH-12m's "a ninth release that would pass the cap is refused (C2)", and HH-13e's "a release of a payment below the floor is refused". On main, WT-T12 and WT-T25 (8.5).

---

## 2. The rule: accept like Lightning, bounded

### 2.1 The rule

**NR-1. The member accepts every incoming payment that fits the channel.** At commit it refuses only for capacity (L2, L2a, L3, L4, R53, R54), the host's floor (L10), the gate (L1), a transient lack of the tip (qr197 M1), no counting copy configured at all (L5, 2.6), or a payment that is not valid (PM-14, R58). It never refuses, and never fails back, because of the payment's size, p_min, the unprotected budget, backing or a missing fee estimate, except under the person's own strict mode (6.3). **Per D-norefuse-14's option:** under (a), (c) and (d), no exception; under (b) only, a payment from 50,000 up to its protection level that neither backing nor the coin reserve lifts is failed back within 10 minutes (2.5).

**NR-2. It releases one at a time** (#310 C2, unchanged). While one released payment is unsettled on a channel, nothing more is released there. The next waits.

**NR-1 to NR-5 take effect only in a build that passes the Precondition's gates G1 to G5**; before that, the refusals of main stay.

**NR-3. Releasing waits for the safety conditions** (L9, one counting tower's acknowledgement of the ladder's blob and seal, and, for a payment above 49,999 under Q1 (a), up to 10 minutes for the second (4.3a), CN-R1's quiet channel). These are waits. How a wait ends when it cannot be met is section 4: a stalled channel (4.2), towers down (4.3), no copy (2.6).

**NR-4. Below its protection level a released payment is counted, shown and alerted, never refused** (2.4, 2.7, 2.8).

### 2.2 Why accepting is safe where it was refused

- **An unreleased payment puts no member money at risk.** Until the member sends the secret, the payment is the payer's. If the host closes, its own timeout fails it back to the payer [#356 1.2, C]. The old refusal at commit (L6, L7, L5) protected nothing that a wait at release does not.
- **Only a released, unsettled payment is exposed, and C2 allows one per channel.** Once the host revokes, the payment is in the balance, protected by penalties like any balance.
- **A theft stops the channel.** A host that withholds a revocation cannot move that channel any further: no later payment can become irrevocably committed (BOLT 2, 4.1), and C2 releases nothing more. It can take that one payment when it closes. So per channel and per incident the take is **one payment** [#356 1.2]. The channel's later receipts are a separate matter, the stall of 4.2.
- **Lightning does the same, and the member accepts more than it.** BOLT 2's dust limit (`max_dust_htlc_exposure_msat`) counts only trimmed HTLCs; a node "SHOULD fail this HTLC once it's committed" above it. Untrimmed HTLCs that are uneconomic to claim are accepted with no limit [KNOWLEDGE-BASE 9a, P]. Lightning's dust limit is protective: it stops a peer from inflating the receiver's exposure. Here trimmed incoming payments are accepted too, because the member, unlike a Lightning node, releases one at a time, so a peer cannot pile them up into released exposure; and the release of a trimmed payment waits while it would overflow the dust budget (2.4). `htlc_min` is fixed at opening, so an `update_fee` cannot inflate it, unlike Lightning's fee-dependent dust threshold [C: `channel.md` 4.6].

### 2.3 C2: a wait, not a refusal (timing corrected)

**With an honest host.** A release is (#310 6.1):
- wait for a quiet channel (CN-R1): after the previous settlement, the member's own revocation delivered and the host's commitment for it received; with `stfu`, one host round trip;
- sign and journal the ladder;
- blob to both towers, the first counting acknowledgement: one tower round trip (the faster tower's; the second acknowledgement is not awaited, 4.3a);
- seal to the tower(s) that acknowledged the blob, the first acknowledgement: one tower round trip;
- fulfil and `commitment_signed`, then the host's `revoke_and_ack` and `commitment_signed`: one host round trip.

So **τ ≈ 2 × RTT_tower + 2 × RTT_host + 3 journal syncs + about 30 signatures** [R] (round 0 left out the quiet step; review A M6, review B Nit-2). At assumed phone figures (round trips of 0.1 to 0.3 s, syncs of 10 to 50 ms), **τ ≈ 0.5 to 1.4 s on clearnet and 2 to 6.2 s over Tor** (round trips of 0.5 to 1.5 s) [A]. These are **lower bounds**: they leave out a slow tower, a host that answers late, and the phone's scheduling.

**A burst.** At most 4 payments are pending at once (L3), so the last of a burst waits about 4τ: **about 5.6 s on clearnet, 25 s over Tor** at the upper figures. The deadline it must meet is h − A, about 46 blocks (7.7 hours) away under (b′), and the host's hold limit is 600 s, so C2 fails no payment of a burst of four by its deadline.
- **Mobile background windows.** A phone woken by a push gets about 30 s of background time (iOS), or a foreground service (Android). Over Tor a burst of four can need more than one window. The remaining releases go at the next wake: a delay, not a failure, since the deadline is hours away [A].
- **The fifth payment** (review A M6). While four are pending the host cannot offer a fifth (L3, R4); it fails it upstream. C2 holds the four slots for about 4τ instead of about τ, so a fifth arriving in that time is failed by the host for capacity, as any Lightning node fails one above its `max_accepted_htlcs`. This is a capacity limit made more frequent by C2, disclosed (D-norefuse-20).
- **Long-held outgoing payments** do not stall releases: "quiet" means no update in flight, not "no payment pending" (D-norefuse-17, diff in 8.1).
- **A test that can fail** (review A M6): HH-17e asserts an **absolute** bound on the signet rig: the fourth payment of a burst settled **within 10 s of its arrival on clearnet and 30 s over Tor**; τ is recorded for D-norefuse-12.

**In a long spike** nothing changes for an honest host: it settles in seconds at any fee level. C2 keeps what is exposed to **one payment per channel**, whatever the spike's length.

### 2.4 The exposure accounting (L6 and L7 replaced)

On each channel the member keeps three figures:

- **D_trim, the dust budget (Lightning-like: trimmed payments only).** The trimmed outgoing pending payments, plus the released, unsettled trimmed incoming payment (at most one, C2). Unreleased trimmed incoming payments are the payer's and are not counted.
- **U_unecon, the member's own uneconomic sends:** untrimmed outgoing pending payments below `htlc_safe`.
- **E_rel, the released payment's exposure:** the amount p of the released, unsettled incoming payment, if any, when it is untrimmed and **below its protection level**, else 0. It is below its protection level when:
  - its claim's top rate is below that of a p_min payment: coinless (p − 330)/152; backed (p − 330 + X)/210 (#347 3.1); with the coin reserve, the same with the coin (5.3); or
  - it was released with **no** counting tower's acknowledgement of both blob and seal (the towers-down release of 4.3, or a seal lost in step 5). Such a payment is flagged **device-dependent**, not economic; or
  - (round 5, Q1 (a)) it is **above 49,999** and was released after T_tw with only **one** counting tower holding blob and seal. Such a payment is flagged **tower-dependent**. A payment of 49,999 or less whose blob and seal one counting tower holds is **not** in E_rel on that account (the owner's package: one of two is enough); while the second tower does not hold a released payment, it is shown "held by one tower" (4.3a).

**`UNPROTECTED_MAX`: one definition, used everywhere in this note and its diffs** (round 2; review A R1-L1, review B R1-M3). `UNPROTECTED_MAX` (1% of the channel, at most 10,000 sat; `channel.md` 1.2) bounds exactly two things:
1. **the send cap (L6):** D_trim + U_unecon ≤ `UNPROTECTED_MAX`. The member MUST NOT send an `update_add_htlc` that would exceed it, and releases a trimmed incoming payment only while it would not;
2. **the balance not yet held by a counting copy (L5 at commit, L9 at release):** until a counting copy has acknowledged a write for the channel, the balance stays within it (L5); and every release after which the balance exceeds it waits for a counting copy's acknowledgement of that update (L9, CH-20 (b)), on every update, not only the first. With a copy configured, such a release **waits** (L9); with **none configured**, an incoming payment that would take balance plus pending incoming above it is **refused at commit**: the only refusal `UNPROTECTED_MAX` keeps (2.6).

It is **not** a budget for incoming payments below their protection level: those are E_rel, a separate figure, counted and disclosed. Wherever #310, `channel.md`, `exit.md`, `safety-rule.md` or `watchtower.md` say a payment "counts toward `UNPROTECTED_MAX`", the diffs of section 8 replace that with E_rel, D_trim or U_unecon, so that no text uses `UNPROTECTED_MAX` for anything but the two uses above.

**The caps.**
- **The send cap (kept, not loosened):** use 1 above. Including U_unecon is stricter than Lightning, which counts only trimmed HTLCs: [DEVIATION], kept so that no bound is loosened (D-norefuse-7).
- **A trimmed incoming payment** is committed at once, whatever D_trim holds. Its **release waits** while D_trim + U_unecon + p would exceed `UNPROTECTED_MAX`, that is until the member's own small sends settle (seconds with an honest host). It fails back at the release deadline only if they are still pending then, which only a host holding the member's own sends can cause. So D_trim never exceeds `UNPROTECTED_MAX`.
- **The revoked-state bound** (review A R1-L2). Round 1 said it stays `UNPROTECTED_MAX`, with an argument that covered only the released trimmed payment. It does not: the old L6 (a) counted incoming trimmed payments **at commit**, so no commitment ever held more than `UNPROTECTED_MAX` of trimmed value. Now a commitment can hold, beside D_trim + U_unecon ≤ `UNPROTECTED_MAX`, up to four committed, unreleased trimmed incoming payments (L3), each below `htlc_min`. If they later settle one by one and the host then publishes that revoked state, their value went to fees in it, so the member's loss against its balance is at most **`UNPROTECTED_MAX` + 4 × (`htlc_min` − 1)**: 18,876 sat at `htlc_min` = 2,220 [R]. The host forfeits its whole output to the penalty (at least its floor, L10) to cause it. The same bound applies to CH-OP-4's restore. D-norefuse-21 ([DEVIATION]) gives the options; the WT-T25 diff (8.5) asserts the new bound with four such payments.
- **E_rel is never refused** (except under D-norefuse-14 (b), if chosen). It is bounded by C2.

**The per-channel worst case** for one incident (one host commitment confirmed). C2 means one released, unsettled payment per channel, so **one payment** is at stake, plus the member's own sends:

  **E_ch = D_trim + U_unecon + E_rel ≤ `UNPROTECTED_MAX` + (B − 1)** for a payment below its protection level,

with B the line: **B = p_min** (the floating figure) under D-norefuse-14 (a), (c) and (d), or **B = 50,000** for an unlifted payment under (b) (B_cap); B − 1 is in any case at most the largest payment the channel accepts, min(`payment_max_sat` where set, L4's in-flight limit): 200,000 in production builds (R48; `terms.md` term 76, `channel.md` L4). **And under every option**, a released payment at or above its protection level is lost in the floor's miss (below), but only if the stretch is above **its own** top rate: a stretch at L takes payments below 330 + 152 × L, at most 141,993 since 2017; 200,000 needs a stretch above 1,313 sat/vB. So the money at stake per channel and incident is at most **`UNPROTECTED_MAX` + the largest payment the stretch can take** (below B for a payment below its level), the same ceiling under every option; what differs between the options is **how often more than 49,999 is at stake** (2.5, the A9 trade). E_ch is shown to the person as "unprotected right now: n sats".

The simpler form max(`UNPROTECTED_MAX`, the largest pending payment below p_min) would equal the sum only if no outgoing payment were pending at a release. A quiet channel allows pending outgoing payments (D-norefuse-17), so the sum is used.

**Per member** (review A L1, review B M-6). The bound is per channel and per incident. Per member:
- **several channels with one host:** a host that withholds on every channel at once takes at most one E_rel payment per channel: k × (B − 1) for k channels, plus each channel's send cap. In the first milestone a member has one channel per factory (K = 1), so k is the number of factories the member shares with that host. The join and detail screens say "per channel", not "per factory".
- **a payment split over several channels (real 1.0 local multipath, MT-71; designer 1242/1).** One secret releases every part. So **C2 applies per payment hash across channels**: all parts of one hash are released together, as one release, and only while no other release is unsettled on any of those channels; E_rel counts the sum of the parts below their own protection level (each part's level is set by its own size). Under D-norefuse-14 (b), if chosen, that sum is capped at B_cap − 1, like one payment; a split whose below-level parts sum above it is handled as one payment in the band (2.5). In the milestone the host combines the parts into one HTLC (S2-D8, PW-17, R50), so the bound holds as stated; that is the measure marked MT-71, which local multipath with the per-hash rule replaces in the real 1.0 (D-norefuse-16).

**Above the protection level** nothing changes from #310: such a payment is protected, except in **the floor's miss** (#355 5.2: 1.64% of windows for factories of up to 30 days, 2.16% for 31–60 and 3.96% for 61–90 days, since 2017; 2.37% / 0 / 0 in 2024–2026). A miss is a stretch above the floor's top rate, and in it a payment is lost whole, as today [#356 1.2], only if the stretch is also above **its own** top rate, (p − 330)/152: a stretch at L takes only payments below 330 + 152 × L. So the miss takes payments from p_min up to at most 141,993 in any stretch since 2017 (932 sat/vB); `payment_max_sat` (200,000 in production builds, R48) would need 1,313 sat/vB, never seen (round 2 said "whatever its size", after #356's CLAIM-FUTURE; review B R2-H1). That residual is #310's, not this note's; it is part of every worst case below and is disclosed (2.7).

### 2.5 The true worst case per incident, and A8 against A9 (review A H1, R1-H1, R1-M3; review B L-3, R1-H1, R1-M1)

**The formula.** p_min = max(row, 330 + 304 × L), with the row from #355 5.2 (by D and lifetime) and L the highest level the block median held for D/2 blocks in the last 90 days (#310 9.1 item 5, #355 2.2 item 4); without usable fee history, p_min = max(last p_min, 150,000, row) (#355 3.3). Under the first draft, the worst incoming payment one incident takes is **p_min − 1**, recomputed at most every 144 blocks, so it floats with the market.

**Measured, one day a point** [M, `norefuse.py`, section 3 of its output]: p_min − 1, median / 90th percentile / maximum.

| D | Lifetime (to E, rounded up) | Row | 2017–2026 | 2024–2026 | Days the market term lifts p_min above the row (2017–2026 / 2024–2026) | Days p_min > 50,000 |
|---|---|---|---|---|---|---|
| 144 | ≤ 30 days | 50,000 | 49,999 / 125,273 / **283,657** (2017-12-22) | 49,999 / 121,017 / 154,153 (2024-04-20) | 26.5% / 16.1% | 26.5% / 16.1% |
| 144 | 31–60 (the 30 + 3-day standard shape) | 78,000 | **77,999** / 125,273 / 283,657 | 77,999 / 121,017 / 154,153 | 17.5% / 13.8% | **all** |
| 144 | 61–90 | 78,000 | 77,999 / 125,273 / 283,657 | 77,999 / 121,017 / 154,153 | 17.5% / 13.8% | all |
| 288* | ≤ 30 | 50,000 | 49,999 / 102,777 / 283,657 | 49,999 / 49,999 / 72,377 | 25.7% / 9.3% | 25.7% / 9.3% |
| 288* | 31–60 | 53,000 | 52,999 / 102,777 / 283,657 | 52,999 / 52,999 / 72,377 | 25.4% / 9.3% | all |
| 288* | 61–90 | 60,000 | 59,999 / 102,777 / 283,657 | 59,999 / 59,999 / 72,377 | 25.0% / 9.3% | all |
| any | no fee history | — | **at least 149,999** (up to the last p_min − 1) | | | all |

\* D = 288 is conditional (#355 2.5). The 2017 points of the series are about 149 blocks wide, so at D = 288 the 2017 maximum equals D = 144's (#355 5.3); the 2024–2026 rows separate them.

**Which fetch** (review B R1-L1). Every figure here is the script's output on two saved fetches, named by the fingerprint it prints on its second line: the 3-year series sha256 `fcd9d8750deda08a…` (2,193 points, from 1704067200, 2024-01-01) and the whole series `d65c3cad487d7d92…` (6,557 points, from 1483228800, 2017-01-01), both fetched 2026-12-20; the copies saved by review A of #355 and by review A of this PR's re-check 2 carry these fingerprints (review B R2-L4: other saved copies differ). mempool.space buckets blocks by fetch time, so other fetches of the same endpoints move the 2024–2026 maxima by about 1%: review B's two copies print 120,105 / 153,545 and 119,801 / 153,241 (dates and shares equal). The 2017–2026 figures agree on every copy checked.

**Reading.**
- **The owner's 49,999 holds only for factories of up to 30 days, with fee history, on days the recent market is calm** (73.5% of days since 2017, 83.9% in 2024–2026). It never holds in a 31–90-day factory under #355's rows (77,999), nor without fee history (149,999 or more). A1b's 33-day row (2.5a) would make it hold in the standard 30 + 3-day factory on calm days.
- **Plus the send cap:** each figure adds up to `UNPROTECTED_MAX` (10,000) of the member's own unprotected sends, as today.
- **Plus the floor's miss, under every option:** the one released payment can also be one **at or above** its protection level, lost whole in a stretch above the floor's top rate that is also above its own (2.4): a payment below 330 + 152 × L for a stretch at L, at most 141,993 since 2017; `payment_max_sat` (200,000) only above 1,313 sat/vB.
- **Per member:** times the channels a host withholds on at once (2.4).
- **How much a stretch can really take.** A payment is lost only in a stretch above its top rate, (p − 330)/152 for a coinless one. Since 2017 the worst 72-block stretch was 932 sat/vB, which takes at most **141,993** sat (330 + 152 × 932, less 1). So 283,657 (above the largest payment production builds accept, 200,000) and 200,000 are sizes the rules allow, not sizes any stretch since 2017 could take. The owner should still read the size at stake, since a future stretch can be higher.

#### A8 against A9 (D-norefuse-14, [CRITICAL] [OPTIONS]): the owner chooses

**The conflict.** A8: "I don't want refusals of payments." A9: one incident may take more than 10,000, stated to the owner as up to 49,999. Wherever p_min is above 50,000 (every 31–90-day factory under #355's rows; the market term on 26.5% of days since 2017; no fee history), a payment from 50,000 up to p_min − 1 is either **accepted**, and then the line is p_min − 1, above 49,999 (A9 as stated fails), or **refused**, and then A8 fails. Neither choice makes 49,999 the worst case: under every option the floor's miss leaves one protected payment at stake, up to what the stretch can take (141,993 since 2017; 2.4). What the choice changes is **how often more than 49,999 is at stake** (the A9 trade, below). **This note records no choice.**

| Option | Who is refused | The line B for an unlifted payment (calm day / market p90 / market worst / no history) | Worst at stake per channel and incident | Cost |
|---|---|---|---|---|
| **(a) No cap** | Nobody | ≤ 30 days: 49,999 / 125,273 / 283,657 / ≥ 149,999; 31–90 days: 77,999 / 125,273 / 283,657 / ≥ 149,999 (2024–2026: p90 121,017, worst 154,153); each at most the largest payment the channel accepts (200,000 in production builds, R48) | **Ceiling:** `UNPROTECTED_MAX` + the largest payment the stretch can take (≤ 141,993 since 2017), as (b). **More than 49,999 at stake:** in the floor's miss **and** whenever a band payment (50,000 to p_min − 1) is withheld into a stretch above its own top rate, from 326.8 sat/vB: for a 50,000-sat payment 7.55% / 6.23% of 33-day windows at today's 78,000 row, **12.04% / 10.47%** of 60-day and **16.61% / 13.77%** of 90-day windows (since 2017 / 2024–2026). With the 33-day row (c2) the standard factory has no band on calm days and is equal to (b) on those days only; over all days a 50,000-sat payment is at stake in 7.55% / 6.23% of 33-day windows against (b)'s 1.87% / 2.37%, all of the difference on market-term days (the A9 trade, below) | A9's figure is restated: "a payment below the line n, shown live" |
| **(b) Cap at 49,999, fail back above unless lifted** | A payment from 50,000 to p_min − 1 that neither backing nor the coin reserve lifts to p_min's top rate, failed back within 10 minutes with the reason. **Having a balance does not avoid it unless backing covers that payment** (k = 1, X_abs = 50,000, share ½; [M] section 8 of the script): at 78,000 (31–90 days, every day) **50,000–57,637 is refused whatever the balance**; 57,638–77,999 only unless the balance is at least 2 × (107,638 − p) (100,000 at 57,638; 59,278 at 77,999); at the p90 market term (125,274) 50,000–122,949 whatever the balance; with no history all of 50,000–149,999 whatever the balance. A coin reserve of 57,638 (78,000), 122,950 (p90) or 157,111 (no history) lifts the whole band | 49,999 in every factory and market | **Ceiling:** the same as (a). **More than 49,999 at stake only in the floor's miss:** 1.87% / 2.37% of 33-day windows with the 33-day row, 0.92% / 0 at 78,000; **2.16% / 0** of 60-day and **3.96% / 0** of 90-day windows (78,000) | Refusals of real payments of 50,000 or more, every day in 31–90-day factories, on 26.5% / 16.1% of days in the shortest; invoices capped at 49,999 while the band exists |
| **(c) Keep the floor at 50,000 by factory life or D** | As (a) or (b) for the market term and no history; no band on calm days | 49,999 on calm days; the market term as (a) or (b) | As (a) or (b) | (c1) A standard factory of ≤ 30 days to E (27 + 3): about 10% more factory rotations a year than 30 + 3 (12.2 against 11.1), so about 10% more on-chain cost per member-year. (c2) A1b's 33-day row of 50,000 (2.5a): no shorter factory; misses 1.87% of windows since 2017 against 0.92% at 78,000. (c3) D = 288 (rows 50,000 / 53,000 / 60,000): not available now: every external receive at D = 288 is refused until #354's C_EXT_MAX change and I-2 (R29), and the host's capital is locked longer. Factories of 34–90 days still need (a) or (b) |
| **(d) Size backing or the reserve for the band** (reviewers) | Under (b), fewer; under (a), nobody | As (a) or (b) | As (a) or (b), except that a band payment lifted by backing or the reserve is at stake only in the floor's miss, as under (b) | (d1) For band payments only, X up to X_target(p) (k ≈ 1.15 at 78,000: 57,638 for p = 50,000), so a balance of 115,276 (share ½) lifts the whole band: the balance may then pay up to 15% more than the payment in a stretch, against the k = 1 rule, **and X above the owner's X_abs of 50,000** (up to 57,638 at 78,000; review B R2-L3). (d2) The coin reserve offered at join for 31–90-day factories (57,638 covers the band; 105,418 every untrimmed payment), not only as an advanced opt-in. Neither helps a newcomer with no balance and no coin |

**Who is exposed under (a), compared with what the owner accepted.** A larger payment has a higher top rate, so every payment (a) accepts above 49,999 is **no more** exposed than a 49,999-sat payment in the same factory and market, which every option accepts: over a 33-day factory, a 50,000-sat payment can be waited out in 7.55% of windows since 2017 and a 78,000-sat one in 2.77% [M, section 7]. On a market-term day a payment just below p_min has a top rate of about twice the recent level, so it is lost only in a stretch beyond that, which is about the floor's own miss rate (1.64% to 2.37% of 30-day windows).

**The A9 trade: (a) against (b)** (review A R2-M2, review B R2-H1). Compared with the 49,999-sat payment, (a)'s cost is size, not frequency. Compared with (b), it is frequency too, in every factory, the standard one included: under (b) a released payment of 50,000 or more is at or above its protection level, so more than 49,999 is at stake only in the floor's miss; under (a) also whenever a band payment is withheld into a stretch above its own top rate. Both have the same ceiling, set by the stretch. [M, script section A1b: "exposure of a Q payment" at Q = 50,000, and "missed windows" of the floor's row; the calm-day / market-term-day figures from its "A1b split" (round 4), whose population starts after 90 days of history, so its all-day figures are slightly above the exposure column (7.34% / 5.56% at 30 days, 7.85% / 5.88% at 33); since 2017 / 2024–2026]

| Factory (to E) and row | (a): a withheld 50,000-sat band payment can be waited out | (b): more than 49,999 at stake only in the floor's miss |
|---|---|---|
| ≤ 30 days, row 50,000 | **7.06% / 5.65%** of all windows, against (b)'s 1.64% / 2.37%. All of the difference is on market-term days (26.7% / 16.6% of days), when a 50,000-sat payment is waited out in about 24% / 34% of windows (23.5% / 33.5%; calm days 1.44% / 0.00%). Equal only on calm days | 1.64% / 2.37% |
| 33 days, the 33-day row of 50,000 (c2; an option, round 4's recommendation) | **7.55% / 6.23%** of all windows, against (b)'s 1.87% / 2.37%. All of the difference is on market-term days (26.7% / 16.6% of days), when a 50,000-sat payment is waited out in about 25% / 35% of windows (25.1% / 35.4%; calm days 1.56% / 0.00%). Equal only on calm days | 1.87% / 2.37% |
| 33 days, the 33-day row of 67,000 (recommended in round 5) | **7.55% / 6.23%** (the payment's own exposure, whatever the floor); band 50,000–66,999 on every day | 0.92% / 2.37%, failing back 50,000–66,999 unless lifted |
| 33 days, today's 78,000 | **7.55% / 6.23%** | 0.92% / 0 |
| 60 days, 78,000 | **12.04% / 10.47%** | 2.16% / 0 |
| 90 days, 78,000 | **16.61% / 13.77%** | 3.96% / 0 |

The (a) figures are per withheld band payment and fall as the payment grows (2.77% at 78,000 over 33 days; 4.54% and 6.23% at 78,000 over 60 and 90 days); they include the miss. A band payment lifted by backing or the coin reserve is in the (b) column under either option. With no fee history every payment from 50,000 to 149,999 is in the band.

**Recommendation (not a choice), round 5: (a), with the 33-day row at 67,000 (D-norefuse-22) and (d2).** Round 4 recommended (a) with (c2), a 33-day row of 50,000; the triage of both critics showed that row misses more often than the test #310 accepted (1.87% against 1.64% of windows since 2017), so it is now an option, not the recommendation. **The cost of the recommendation, first:** at 67,000 the standard factory's calm-day line is 66,999, not 49,999, so A9's figure holds only in factories of up to 30 days on calm days; a 50,000-sat payment is at stake in 7.55% / 6.23% of 33-day windows under (a), against 0.92% / 2.37% under (b) at 67,000, which fails back 50,000–66,999 to every newcomer every day. **Round 4's comparison at the 50,000 row, kept for the option (c2):** under (b) with the 33-day row nothing is refused on calm days, and on high-fee (market-term) days a payment from 50,000 up to that day's floor is failed back unless backed; under the recommended (a) it is accepted, and a 50,000-sat one is then at stake in about 25% to 35% of those windows (25.1% since 2017, 35.4% in 2024–2026), so in the standard 33-day factory more than 49,999 is at stake in 7.55% / 6.23% of windows against (b)'s 1.87% / 2.37%: about four times as often since 2017, and about 2.6 times in 2024–2026.
1. A8 is the owner's rule; A9 accepted a consequence of it with an incomplete figure (round 0's). (a) keeps A8 whole.
2. **The real trade.** (a) and (b) have the same ceiling: one payment of what the stretch can take, per channel and incident. What (b) buys is frequency: it confines "more than 49,999 at stake" to the floor's miss (60 days: 2.16% / 0%; 90 days: 3.96% / 0%), while (a) allows it whenever a band payment is withheld into a stretch above 326.8 sat/vB (60 days: 12.04% / 10.47%; 90 days: 16.61% / 13.77%). (b)'s price is refusals of real payments every day in 31–90-day factories, many of them to members with a balance (50,000–57,637 whatever the balance at 78,000). In the standard factory with the 33-day row (c2) the two are equal **only on calm days**: over all days (a) puts more than 49,999 at stake in 7.55% / 6.23% of windows against (b)'s 1.87% / 2.37%, because on market-term days (26.7% / 16.6% of days) a 50,000-sat payment that (b) would fail back is accepted and at stake in 25.1% / 35.4% of windows. **The owner should choose knowing this:** if A9 means "more than 49,999 only as rarely as the floor misses", (b) delivers it in 31–90-day factories and (a) does not; (d2)'s reserve delivers it under (a) for those who take it.
3. (Under the option (c2).) With (c2), the standard 30 + 3-day factory's line is 49,999 on calm days (73.5% of days since 2017, 83.9% in 2024–2026), so A9 holds as stated there, with no refusal. What is left above it (market-term days, no fee history, 34–90-day factories) is shown live; each such payment is no more exposed than the 49,999 the owner accepted, but more than 49,999 is at stake more often than under (b), in the standard factory too (the table above). The recommendation stands because A8 is the owner's rule and (b) would fail back payments of 50,000 or more on every market-term day; if the owner weighs those windows above those refusals, (b) with (c2) and (d2) is the choice.
4. (d2) gives anyone who wants the hard line a way to get it without refusals; strict mode (6.3) gives refusals to anyone who prefers them.

**If the owner prefers the hard line:** (b) with (d2), at 67,000 (refusals of 50,000–66,999 every day unless lifted) or at the 50,000 row (c2: refusals only on market-term days, with no fee history and in 34–90-day factories, at the higher miss rate). **Revisit:** with the owner now, and with signet data on how often a payment falls in the band.

**How the rules are written.** Every rule this choice touches says what it does under each option: NR-1 (2.1), the join screen (2.7), HH-17a, the mutants (7.3), and the L12, C1, 9.1 item 5 and PM-3 diffs (8). The spec pass applies the owner's option and deletes the others.

### 2.5a A1b: the floor for 31–90-day factories, optimal in this model (review A R1-M2, review B R1-M2)

The owner answered A1b with 78,000 and asked: "think about what is optimal here and make sure we match."

**What the number does once nothing is refused for it.** Under (a) the floor no longer protects or refuses any payment: a payment's risk is set by its own size and backing, whatever the floor is. The number changes three things:
1. **Disclosure.** It is the "protected from X sats" line; a payment above it is labelled protected, and that label is wrong in the floor's misses.
2. **Backing's target and the reserve.** X_target and the coin reserve grow with it.
3. **The cap.** Under D-norefuse-14 (b) the band 50,000 to floor − 1 is refused unless lifted; under (a) the calm-day line is floor − 1.

So the optimal floor is **the lowest one whose label is as accurate as #310's accepted rule**: misses, scaled per 30 days, no higher than max(50,000, 330 + 304L)'s over 30 days, **1.64% of windows since 2017 and 2.37% in 2024–2026**. Round 3 applies this one test to every row, 33 days included (review A R2-M1, review B R2-L2). Anything higher than the lowest floor that passes only widens the band and the reserve.

**The standard 30 + 3-day factory (33 days to E)** [M, script sections A1b and 8; D = 144; reference: #310's rule over 30 days, exposure of a 50,000-sat payment 7.06% / 5.65%, misses 1.64% / 2.37%]:

| Floor | Exposure of a payment at the floor, 2017–2026 / 2024–2026 | Misses per 33 days, 2017–2026 / 2024–2026 (per 30 days) | **Matches #310?** | Days p_min > 50,000 | Band under (b) | Who (b) refuses in the band | Calm-day line under (a) | Coin reserve: every untrimmed payment / the band only |
|---|---|---|---|---|---|---|---|---|
| 50,000, market margin 2 (the 30-day rule as a 33-day row; round 4's recommendation, now an option) | 7.55% / 6.23% | **1.87% / 2.37%** (1.70 / 2.15) | **No**: 0.06 points above since 2017 | 26.7% / 16.6% | none on calm days | none on calm days | **49,999** | 66,734 / 0 |
| 50,000, margin 3 (fee-adaptive) | 7.55% / 6.23% | 1.81% / 0.00% (1.65 / 0) | No, at the boundary (1.65 against 1.64 per 30 days) | 42.0% / 16.6% | none on calm days | none on calm days | 49,999 | 66,734 / 0 |
| 50,000, margin 4 (fee-adaptive) | 7.55% / 6.23% | 1.78% / 0.00% (1.62 / 0) | **Yes** | 43.7% / 24.6% | none on calm days | none on calm days | 49,999 | 66,734 / 0 |
| 61,000 (#355's exposure rule applied at 33 days) | 5.19% / 3.12% | 1.81% / 2.37% (1.65 / 2.15) | No, at the boundary (1.65 against 1.64 per 30 days) | all | 50,000–60,999 | a member with less than 68,302 (share ½) and no reserve; nobody whatever the balance | 60,999 | 81,931 / 34,151 |
| **67,000 (the lowest static floor that matches; recommended in round 5)** | 3.23% / 3.12% | **0.92% / 2.37%** (0.84 / 2.15) | **Yes** | all | 50,000–66,999 | a member with less than 84,880 and no reserve (every newcomer); nobody whatever the balance | 66,999 | 90,220 / 42,440 |
| 78,000 (today: 33 days rounded up to the 60-day row) | 2.77% / 0 | 0.92% / 0 (0.84 / 0) | Yes | all | 50,000–77,999 | **50,000–57,637 whatever the balance**; the rest below a balance of 2 × (107,638 − p) | 77,999 | 105,418 / 57,638 |
| 134,000 (miss-matched, #355 D-claimfloor-13 (d)) | 0.90% / 0 | 0 / 0 | Yes | all | 50,000–133,999 | all of it | 133,999 | 182,786 / 135,006 |

**Factories of 34 to 90 days** (misses per 60 / 90 days since 2017, then 2024–2026, with per 30 days): 50,000 at margin 2 misses 5.22% / 9.25% (2.6 / 3.1), far above #310. **50,000 at margin 4 passes**: 3.17% / 4.89% (1.59 / 1.63) and 0 / 0, with p_min above 50,000 on 44.0% / 44.4% of days since 2017 (25.3% / 26.1% in 2024–2026); margin 3 misses 3.31% / 5.04% (1.66 / 1.68), just above. 67,000 and 78,000 miss the same since 2017, 2.16% and 3.96% (1.08 / 1.32); in 2024–2026, 2.44% and 2.52% at 67,000 (1.22 / 0.84) against 0 at 78,000: both pass. 61,000 misses 3.81% per 60 days (1.9 per 30), above #310. 134,000 misses 0.45% / 1.30% and no backing reaches it.

**Answer** (the owner chooses; D-norefuse-22).
- **For the standard 30 + 3-day factory, 78,000 is not the lowest floor that matches.** It comes from rounding 33 days up to the 60-day row (#355 D-claimfloor-4). **By the test above, the lowest static floor that matches is 67,000** (0.92% / 2.37%); a fee-adaptive 50,000 at margin 4 also matches (1.78% / 0).
- **50,000 against 67,000 at 33 days, honestly:** 50,000 (margin 2) **does not match**: it misses 1.87% of windows since 2017 against #310's 1.64% (1.70% per 30 days), and 0.95 points more than 67,000's 0.92%; in 2024–2026 both miss 2.37%. What it buys: no band on calm days, so A9's 49,999 holds on about 73% of days in the standard factory; under (b) no newcomer refused on those days (67,000 refuses every newcomer's 50,000–66,999 payment every day, until a balance of 84,880 or a reserve of 42,440); a reserve of 66,734 instead of 90,220. Under (a) the floor changes no payment's own exposure (a 50,000-sat payment is waited out in 7.55% / 6.23% of 33-day windows whatever the floor); it changes which payments are labelled protected, and that label is wrong in 1.87% of windows at 50,000, 0.92% at 67,000.
- **Recommended (round 5): a 33-day row of 67,000, the match.** It is the lowest static floor that passes #310's test, as the triage of both critics recommends. **Options, honestly:** **50,000** (margin 2) as a trade, not a match (1.87% of windows missed since 2017 against #310's 1.64%; no band on calm days, so A9's 49,999 holds there; reserve 66,734); **78,000**, the owner's tentative A1b (matches, 0.92% / 0; band 50,000–77,999, of which 50,000–57,637 is refused whatever the balance under (b); reserve 105,418); or 50,000 at margin 4 (matches, 1.78% / 0; p_min above 50,000 on 43.7% of days since 2017 instead of 26.7%).
- **Which row (round 5, LT-19).** A factory's row is chosen by its **active period plus its dying period** (30 + 3 = 33 days for the standard shape), not by the time to E. LH-1 places E about 206 blocks later (`LH1-STUDY.md`: D_late + S_host − (B − 1) − M_host), so the standard factory measures about 34.4 days to E; read by the time to E it would round up to the 60-day row. The floors' miss rates are measured over the window the host can wait in; LH-1's extra blocks after the dying period are covered by LH-1's own late leaf (2.9), not by the floor. [DEVIATION] from #355 3's "T to E", recorded in D-norefuse-22. Without LH-1 the window is longer still (2.9).
- **134,000:** no misses, but no backing ever reaches it and the band is 84,000 wide. Not recommended, as #355 concluded.
- **34–90 days:** two tested floors pass the test: 67,000 (static) and 50,000 at margin 4 (fee-adaptive, above 50,000 on about 44% of days). Both are options, with the caution that 61,000 and 67,000 are one fee episode apart and the margin-4 rows pass by 0.01 to 0.06 points (thin evidence, #355 5.2); **78,000 stays the default** until #355's rows are refreshed on a finer grid.

**How it links to A8/A9.** A 33-day row of 50,000 is D-norefuse-14's (c2): with it, the standard factory has no band and a line of 49,999 on calm days under every option. With the recommended 67,000 the standard factory has a band of 50,000–66,999 every day: under (a) accepted, with a calm-day line of 66,999; under (b) refused unless lifted. [DEVIATION] from #355 D-claimfloor-4 (rounding up to the 60-day row), recorded as D-norefuse-22 for the owner; it stands or falls with the owner's answer to D-norefuse-14 (c2).

### 2.5b The ceiling per incident, in one place (round 5; LT-23, LT-26)

`CLAIM-FUTURE.md` 0 ("owner framing": "at most the unprotected cap … per incident"), `CLAIM-FUTURE.md` 1.2, `KNOWLEDGE-BASE.md` 9a ("Capped", "two towers") and `THREAT-MODEL-2.md` HH-7f state a bound ten or more times lower than this package allows. They should cite this section; the owner's framing has to change before the lock (Q3).

**One payment per channel and incident, under every option of D-norefuse-14** [R, from 2.4 and 2.5]:

| Part | Option (a), (c), (d) | Option (b) | Kind |
|---|---|---|---|
| The released payment, below its protection level | below p_min, at most the largest the channel accepts: **200,000** (R48) | below 50,000 unless lifted | Economic floor |
| The released payment, at or above its level, in the floor's miss | up to **200,000** by the rules; **141,993** the most any stretch since 2017 could take (932 sat/vB); 200,000 needs 1,313 sat/vB, never seen | the same | Economic floor |
| The released payment held by one tower only (4.3a) | 49,999 or less at once; above it, after T_tw (Q1 (a)): up to **200,000**, in any market | the same | Tower-dependent |
| The released payment with no tower (4.3) | under the round 5 recommendation, only with a declared watcher or own tower: at most `UNPROTECTED_MAX` less the balance | the same | Device-dependent |
| The member's own sends | `UNPROTECTED_MAX` (10,000); 18,876 with D-norefuse-21's dust | the same | Economic floor |

So **the money at stake per channel and incident is one payment of up to 200,000 (141,993 in the worst stretch since 2017), plus `UNPROTECTED_MAX`**. Per member: k times for k channels shared with the host (one per factory in the first milestone, K = 1).

**The whole worst case, per channel, if the host turns hostile** (critic A's M6, re-derived): a lost or burned payment p, plus what backing or the coin reserve burns on that same payment (a confirmed backed or coin rung pays at most p − 330 + X, or p − 330 + the coin part), plus the member's own sends, plus the payout's G while LH-1 is not adopted.

| Part | Default (backing ½, no reserve) | With the suggested reserve (105,418, whole coin allowed) |
|---|---|---|
| One payment | 200,000 (141,993 in the worst stretch since 2017) | 200,000 |
| Backing or coin on that payment | X ≤ 50,000 | ≤ 105,418 (5.3; the coin part capped at k_c × p, D-norefuse-28) |
| Own sends | 18,876 | 18,876 |
| **With LH-1** | **268,876** (210,869 at the worst stretch since 2017) | **324,294** |
| G, the late-host race, without LH-1 (`R-RECONCILE.md`: up to 100,000 per member) | + 100,000 | + 100,000 |
| **Without LH-1** | **368,876** | **424,294** |

A calm-day join screen that shows only "below 50,000" implies about 60,000; the join screen (2.7) shows this sum live, with "per channel". Fixes that lower it: LH-1 (G), Q1 (a) (the tower-dependent part waits for the second tower first), the coin cap (D-norefuse-28).

### 2.6 L5: a wait when a copy is configured, a refusal when none is (review B M-7, review A L3)

L5 (CH-20 (a)) refuses at commit an incoming payment that would put balance + pending above `UNPROTECTED_MAX` before any counting copy has acknowledged a write. Its purpose is the balance: before a copy exists, the host can return an old state (T3) and the member has no penalty data elsewhere. **A pending, unreleased payment is not balance.** But a wait helps only if a copy can come.

**NR-5.**
- **A counting copy is configured** (a tower session, the person's own tower, or a folder): the member commits incoming payments as usual. It releases one only if, after settlement, the balance stays within `UNPROTECTED_MAX`, or once a copy has acknowledged every entry up to the commit (L9's existing wait). If the copy does not answer, the towers-down rule applies (4.3), not a 7.7-hour hold.
- **A folder counts for L5 and L9 only** (round 5, LT-25; [UNCLEAR] D-norefuse-27). A backup folder holds the state but cannot broadcast a ladder. It satisfies L5 and L9 (the balance), never L11: the towers-down rule and its cap (4.3) apply whenever **no tower** holds blob and seal, whatever folders answer. Home shows green only when the towers Q1 requires hold the payment; otherwise amber, "one tower" or "folder only".
- **No counting copy is configured** (the person turned towers off and set no folder, or a build without the tower client): **the refusal at commit and the invoice cap stay** (L5 and PM-3 as on main). A refusal at once is kinder to the payer than a hold that can only end in a fail-back. **This is a refusal by `UNPROTECTED_MAX`, which the owner's text forbids** (A8); round 5 puts it to the owner as an option (D-norefuse-3): keep it, or commit and fail back after T_tw (4.3 (b)), which is a refusal in effect, only slower. The join and settings screens say: "Without a tower or a backup folder, this wallet can hold at most n sats in this channel."

**Production builds today** have no counting copy (`chanpart.c:349-351`, `copy_any = 0`), so they keep L5's refusal and the invoice cap. That is a build state, not a measure of the design, so it carries no milestone marker: the tower client offered at join (SL2-B7) ends it, after which every member has a configured copy by default.

### 2.7 What the person is told at join (the disclosure)

The join screen shows, for this factory's terms and the person's settings (replacing #355 4's lines):

The first line and the bound depend on the owner's choice in D-norefuse-14 (review A R1-H1, review B R1-H1, R1-M1):

> **Under (a), (c) or (d): Every payment sent to you is accepted.**
> **Under (b): Every payment sent to you is accepted, except a single payment from 50,000 up to X sats that your balance or your coin reserve cannot protect: within minutes it is offered back to your host, and the payer is refunded when your host fails it upstream or at its expiry.** (Shown only while X is above 50,000.)
>
> Payments of **X sats** or more are protected: your host cannot keep one by waiting for high fees, except in a rare fee spike beyond what the wallet plans for (about 2 in 100 months), when **one payment larger than X sats** can be lost, if the spike is high enough for its size (the largest any spike since 2017 could have taken: **141,993 sats**; up to **200,000 sats**, the largest payment this channel accepts, if a future spike is higher).
> A smaller payment is protected by its own value only. If your host stops settling it and then closes while fees stay very high for about half a day, **that one payment** can be lost: at most one payment per channel at a time, below **B sats**.
> Your own small payments still being sent add at most **U sats** (`UNPROTECTED_MAX`).
> **Your towers.** A payment is protected only while a tower you rely on holds its claim. Your wallet uses two towers, run by **operator A and operator B** (named). If one is down, a payment up to 49,999 sats relies on the other alone, and a larger one waits up to 10 minutes for both and then also relies on one; you are alerted, and Home shows "one tower". If that tower fails, or is secretly run by your host, and your phone is offline for about a day while your host closes, **that payment can be lost, in any market**. The wallet cannot check who really runs a tower.
> **Worst case on this channel if your host turns hostile: n sats** (2.5b's sum, live, per channel; details behind it).
> **Until LH-1 is in your wallet** (2.9): the rest of your payout beyond your balance depends on the payout confirming before your host's own late close. (Removed once LH-1 ships.)

where X = p_min (the factory's row, raised by the market term when it applies), U = `UNPROTECTED_MAX`, and B = X under (a), (c) and (d) (shown live: it rises with fees), or 50,000 under (b). "About 2 in 100 months" is the floor's miss for this factory's row (2.4), shown with the row's own figure; 141,993 is 330 + 152 × 932 − 1, the worst 72-block stretch since 2017 (2.5), updated with the fee history.

**Backing** (on by default; consent once, at join):

> **Your balance protects your small payments.** Once you have a balance, part of it may pay the fee to claim a payment: **at most that payment's own amount, at most half your balance, and at most 50,000 sats**, and only if your host closes while fees are high or blocks leave the claim out. In that case it can cost you as much as the payment itself. Your towers may spend it for you while your phone is asleep. You can turn this off. **We ask you again when your host, your floor, your share or this cap changes, and at least once a year** (D-norefuse-26).

With the "to the floor" opt-in (6.5), the consent says: "**up to 4 times the payment** (at most half your balance, or the share you set, and at most 50,000 sats), **more than the payment is worth**".

The towers line is written for Q1 (a); under (b) it drops "waits up to 10 minutes", under (a′) it says a larger payment is returned if the second tower does not answer. The operator names come from #348's default pair (two distinct operators, neither a listed host; Q6). The figures are the wallet's own (#355 2.3); X can rise if fees rise, and the detail view says so, with the live "unprotected right now: n sats" (E_ch).

### 2.8 The alerts

- **`payment_unsettled`** (#310 1.6, kept): the host has not revoked after the grace. New in its text: when the payment is in E_rel, "this payment is protected by its own value only (n sats); it stays claimable unless fees stay above r sat/vB for about half a day when your host closes"; when it was released without towers, "this payment depends on this phone being online at least once a day until your host settles"; while only one tower holds it (4.3a), "held by one of your two towers" in its detail (no alert for 49,999 or less until `one_tower` after 6 hours; above 49,999 released on one tower, the tower-dependent text of `payment_at_risk`). On a stalled channel (4.2), also "this channel cannot receive until your host settles or until <date>".
- **`payment_at_risk`** (new, D-norefuse-13): a payment in E_rel unsettled after the grace **and** the estimate (two servers, #310 9.1 item 6) above its claim's top rate; or a device-dependent payment unsettled after the grace (fees do not matter for it). Text: "If your host closes now, this payment may be lost (n sats)." Cleared when the payment settles, or the condition ends. No alert per small payment that settles normally.
- **`towers_down`**: no counting tower answering for T_tw (4.3); says what the wallet is doing with held payments.
- **`one_tower`** (round 5, Q1 (a); D-norefuse-13's family): one counting tower of the two silent for **6 hours**. Text: "Only one of your towers is answering. Payments rely on it alone." Home shows amber "one tower"; the wallet tries a third tower if one is configured or offered. Before 6 hours the silence is shown in the towers' status only, and release goes on (4.3a); a payment above 49,999 released on one tower after T_tw raises `payment_at_risk`'s tower-dependent text at once: "this payment relies on one tower until the other answers".
- **Activity:** every payment in E_rel is marked "protected by its own value" (or "depended on this phone") in its entry; the factory's view shows "unprotected right now: n sats" (E_ch); a payment failed back under D-norefuse-14 (b) (if chosen), 4.2 or 4.3 shows why.
- The detection package of #347 6 (S1 to S21) applies, with S12 rewritten for one tower of two (8.7); backed-rung broadcasts are logged with the rate they cleared (3.3).

### 2.9 What this note assumes: LH-1 (round 5; LT-09, LT-10, LT-16)

**The dependency.** Every floor (2.5, 2.5a), every miss rate and join-screen odd (2.7: "about 2 in 100 months"), and every statement that the member's payout is safe, assume **LH-1 (b), the member-only late leaf, with D-lh1study-7's climb-budget floor** (#360, `LH1-STUDY.md` 3.1, 3.1b), adopted as a gate before member balances (Q2).

**Why.** Without LH-1:
- **The payout.** After E a late host's commitment can confirm before the member's payout and keep G, the channel's capacity less the balance (`R-RECONCILE.md`: up to 100,000 per member), for about 240 sat against an away member (`LH1-STUDY.md` 0). So the payout beyond the balance is not safe while LH-1 is missing, and no screen may say it is.
- **The floors.** The host can still choose its moment after E for as long as the end-date hold lasts (`CLAIM-SAFETY.md` 4.2: "not re-modelled"; `R-RECONCILE.md` measures the payout wait at up to 79 days in 2024–2026 and 545 days since 2017). The floors' rows and the odds stop at E, so they understate the risk. Until LH-1, the rows must be recomputed with the hold's measured p90 added to the horizon, or the join screen states the gap (2.7's LH-1 line). This note does not recompute them.
- **`R-RECONCILE.md` line 28** ("R no longer touches any incoming payment or the claim ladders") is wrong without LH-1; #363 corrects it.

**Interactions with this note** (critic A M1):
- **Towers down (4.3).** LH-1 requires a non-host tower to acknowledge the late-sweep blob before the member revokes (`LH1-STUDY.md` 3.1a). With both towers down no payment can settle, so 4.3's release on the device alone can release at most one payment and its settlement waits for a tower; the burst variant of HH-17f cannot happen under LH-1. 4.3 and `LH1-STUDY.md` 3.1a must cite each other (the spec pass adds the line to both).
- **Hostile members (LT-20).** LH-1 raises a member's stall prize to the host's whole `to_local`, and C2 adds D to the host's upstream lock for each of 4 held payments (jamming made worse). Adopt D-lh1study-7 together with LH-1; lower in-flight limits for new seats; track `THREAT-MODEL-2.md` GP-132 (sybil self-drops).

---

## 3. Backing, on by default, with a guard

### 3.1 The default (owner, D-norefuse-pkg)

#347 4.3 adds balance-backed rungs: a second input, the member's `to_remote` on the host's commitment, on rungs above the coinless top, so the top rate is (p − 330 + X)/210 with X = min(balance on n, k × p, X_abs). The owner has put backing **on by default, from the first cleared payment, capped, with consent once at join, switchable off**.

**The default cap, as the owner saw it: X = min(the payment, 50,000, s × the balance on n), with s = ½ recommended** (k = 1, X_abs = 50,000; review A R1-M1). The balance never pays more than the payment is worth (review A M1), never more than 50,000, and never more than half of itself in one incident. "To the floor" (k ≤ 4, X = min(s × balance, 4p, X_target(p), 50,000)) is the **backing cap opt-in** (6.5), with the consent of 2.7 that says it can cost more than the payment; the person may also set s.

Per payment, with X recomputed at each release [M, script section 1]:

| Option | X for a payment p | Owner's example, payments 1 to 5 (2024–2026 / 2017–2026) | Worst balance spent per incident |
|---|---|---|---|
| Off | 0 | All five 9.8% / 21.3% | 0 |
| k = 1, the whole balance (round 1's default) | min(balance, p, 50,000) | 1st 9.8 / 21.3; 2nd to 5th 6.0 / 13.9 | ≤ p, ≤ 50,000; can be the whole balance |
| **k = 1, half the balance (recommended default)** | min(balance/2, p, 50,000) | 1st 9.8 / 21.3; **2nd 9.3 / 19.9**; 3rd to 5th 6.0 / 13.9 | **≤ p, ≤ 50,000, ≤ half the balance** |
| k = 1, a quarter of the balance | min(balance/4, p, 50,000) | 1st, 2nd 9.8 / 21.3; 3rd 9.3 / 19.9; 4th 8.9 / 14.7; 5th 6.0 / 13.9 | ≤ p, ≤ 50,000, ≤ a quarter |
| To the floor, k ≤ 4, half (opt-in) | min(balance/2, 4p, X_target(p), 50,000) | 2nd 9.3 / 19.9; 3rd 6.0 / 13.9; 4th 6.0 / 9.7; 5th 5.6 / 8.1 | ≤ min(4p, X_target, 50,000, half) |
| To the floor, k ≤ 4, the whole balance (opt-in) | min(balance, 4p, X_target(p), 50,000) | 2nd 6.0 / 13.9; 3rd 5.6 / 8.1; 4th, 5th 5.6 / 7.1 | ≤ min(4p, X_target, 50,000) |

with **X_target(p) = ⌈210 × (p_min − 330)/152⌉ − (p − 330)**: 48,954 sat for p = 20,000 at p_min = 50,000.

**Why a share, and why ½** (D-norefuse-5, [OPTIONS]):
- **Backing below about 0.38 × (p − 330) does nothing**: the backed rung's top rate, (p − 330 + X)/210, stays under the coinless top, (p − 330)/152. So the share sets when backing starts to help: with ½, from a balance of about 0.76 × p; with ¼, from about 1.53 × p. In the example, ½ helps the second payment; ¼ only the third.
- **One incident never costs more than half the channel's balance** beyond the payment's own value, even when a broadcaster breaks the guard (3.2). With the whole balance, a member whose balance equals one payment can spend all of it in one incident.
- **Backing is locked** from coin selection while it backs an unsettled release (#347 4.3 item 1), which lasts hours when the host withholds. With ½ the member can still send with the other half.
- **Cost against the whole balance:** one payment later; from the third payment of the example the figures are equal. ¼ halves the spend bound again but delays the benefit to the fifth payment.
- ½ is #347's option (d) and matches LND's convention of spending at most half (#310 7). The person may choose ¼ or the whole balance in the backing cap setting (6.5).

**Why k = 1 by default, not "to the floor" as round 0 recommended.** Round 0's (c) let a 20,000-sat payment spend 48,954 of the balance at the top rung, 48,624 more than letting the payment go (#347 4.3: extra loss X − 330). That keeps the letter of "spend only to win its own claim", not its sense; Lightning wallets refuse to spend more than the payment (Core Lightning, Eclair) or half of it (LND) [#310 7]. At the same share ½, k = 1 costs the example nothing on payments 1 to 3, 0 / 3.8 points on the fourth and 0.4 / 5.8 points on the fifth (2024–2026 / since 2017; review A's nit on round 1's "6.8 points"). A person who wants the floor's level sooner turns the opt-in on.

**From the first cleared payment.** Backing has nothing to spend until a payment has settled into the balance. Under today's zero-balance gate and the milestone's balance cap there is no balance; backing starts working once #215 and G43 allow balances [#347 4.3 item 6].

**What it departs from: a [DEVIATION] for the owner to re-confirm** (round 5; D-norefuse-26). Round 4 said the consent at join "meets Q10". It does not fully:
- **Q10's refinement** (owner decisions, 2026-12-08): "standing consents re-confirm on material term changes and expire; absolute fee caps on automatic spends". Round 4's consent had no expiry and no re-confirm (#347 4.3 had "re-confirmed when its terms change"; that was lost).
- **Q7 (c)** (2026-12-17): the wallet pays automatically "up to the ordinary fee … more only when the person chooses, by a button". Backing pays above the ordinary fee with no button, after a host's close, and **towers broadcast backed and coin rungs while the phone sleeps**: an automatic spend of member money by a third party.
- **Who pays.** The designer: the host is "obligated to publish and pay for" the client's exit [1242/1:393]; the owner's principle: "whoever has a real economic interest … pays" (owner decisions, row 76). Here the member's payment, then its balance, pays its claim after a close the host caused. The host-funded allowance (B2, section 9) is the conformant answer, deferred.

**Proposed (Q5 (a), tentative):** the backing consent and the reserve's consent are **standing consents with absolute caps** (X_abs = 50,000; the coin part at most k_c × p and the coin, D-norefuse-28), **re-confirmed whenever p_min's row, the share, the cap, k, k_c or the host changes, and at least yearly**; if not re-confirmed, backed and coin rungs are no longer signed for new releases (existing ones stay valid until their payment settles). Towers broadcast backed or coin rungs only under that consent; towers end a payout hold only on a member order confirmed with the amount (#348). **The alternative (Q5 (b)):** backing only by a button, per payment, which a sleeping member never presses. The owner decided backing on by default (D-norefuse-pkg); this records that it departs from Q10 and Q7 (c) and how far. D-norefuse-5 records the cap.

### 3.2 The guard: the balance pays only to win its own claim at the market rate (review B H-1, review A M1)

Round 0 kept #310's broadcast rule, "the **highest rung that has matured**" (`CLAIM-SAFETY.md` 5.1 and 6.5). With backed rungs on top, a phone or tower that wakes late in a calm market, or a stale tower facing a revoked commitment, would broadcast the top backed rung and burn up to p − 330 + X for nothing (48,954 of balance on a 20,000-sat payment under round 0's default). The guard, rules for the spec pass:

- **G-1. Start at the lowest rung that clears; climb when it is not mined** (corrected in round 5: review B H1, critic A M2; the triage's LT-07). After the host's commitment confirms, a tower, the watcher or the phone **first** broadcasts **the lowest matured rung whose rate is at or above its clearing estimate** (the next-block rate from its own fee source: the counted servers for the phone; the tower's own node for a tower), so a calm market or a late-waking phone burns nothing. Then **the climb, N = 1:** after **every block in which the broadcast rung is not mined**, it broadcasts the next matured rung, **whatever the estimate**, up to the highest matured coinless rung. A risen estimate may move it up sooner (to the lowest matured rung at or above it); a low estimate never holds it back. Rung j matures at confirmation + 1 + 2j (#310 5.1), so the climb is limited by maturity: a broadcaster online from the confirmation is on the highest matured rung after the first unmined block and follows maturity from then on, and **the coinless top, which matures by block D/2 at the latest (the largest ladder, 34 rungs, by block 67), is broadcast by block D/2 + 1** whenever no lower rung was mined; one that wakes late climbs one rung per unmined block from where it starts, at most 34 blocks, still at least 38 blocks before the host's timeout at D = 144 if it wakes by D/2. A rung, once broadcast, cannot be replaced by a cheaper one (BIP 125). #310's "highest matured" rule stays only **below the relay floor** (rungs a node refuses at its minimum relay fee: skip forward to the first that relays). A rung with a member's CPFP child (5.1) counts as the broadcast rung: the climb resumes when the package goes a block unmined.
- **G-2. Backed rungs last, on the same schedule.** A backed rung is broadcast only when the coinless top has been broadcast and **not mined for 2 blocks** (round 4 also required the estimate to stay above it; that condition is dropped). Then backed rungs climb as in G-1: one rung per unmined block, up to the highest matured backed rung (k = 1: one or two rungs; k ≤ 4: at most 4, the top by block 55, 3.5). Coin rungs (5.3) follow the same schedule after the coinless top, as an alternative to backed rungs (one confirms). No backed or coin rung is ever the first rung broadcast.
- **G-3. The cap relative to the payment and the balance.** X ≤ min(k × p, s × balance, X_abs) with **k = 1 and s = ½ by default**; k up to 4 and s up to 1 only by the opt-in; X_abs = 50,000. The signer enforces it (#347 4.3 item 3's SG-2 extension: the fee ≤ p − 330 + X with X from the recorded consent and the balance on n).
- **G-4. Never against a revoked commitment.** A tower or watcher that holds the revocation of n never broadcasts rungs for n (#347 4.3); this becomes a **MUST**, and step 7 of #310 6.1 ("may replace it with that penalty blob") becomes **MUST replace** whenever backed rungs exist. To keep towers current, the member sends n's revocation blob to a tower before, or with, the claim blob for n + 1; a tower that comes back after missing updates receives the revocations first, before any new blob.
- **G-5. Backed and coin rungs only to independent towers, and only once two hold the coinless ladder** (round 5, critic A M3). Backed and coin rungs go only to counting towers (`watchtower.md` 7.2: not run by the host's operator) and the member's own watcher, and **only after two counting towers have acknowledged the coinless ladder's blob and seal**; while one tower holds it (4.3a), the payment has no backed or coin rungs at any tower (the watcher keeps them). A host-run tower holds only the coinless rungs, so a host that also mines cannot push a backed rung into its own block, and one disguised tower alone cannot spend backing or the coin.
- **G-6. Last blocks before the host's timeout** (round 5: subsumed by the climb). By block D − 6 the climb has already reached the highest matured rung, backed or coin included, unless a lower one was mined. G-6 now only says: in the last 6 blocks, a broadcaster that has just woken goes straight to the highest matured rung its consent allows.

**The bound** [M, `norefuse.py` section 5]. With rungs ×1.5 apart (#310 5.1), the lowest rung that clears a market at L pays at most 1.5 × L. The balance pays only the part above the payment: min(X, ⌈315 × L⌉ − (p − 330)), and **0 whenever a coinless rung clears**:

| p | k | X | Coinless top (sat/vB) | Backed top | Backed rungs | Balance spent at L = 10 / 50 / 100 / 200 / 500 | Worst extra loss (X − 330) |
|---|---|---|---|---|---|---|---|
| 2,220 | 1 | 2,220 | 12.4 | 19.6 | 2 | 0 / none clears / … | 1,890 |
| 2,220 | 4 | 8,880 | 12.4 | 51.3 | 4 | 0 / 8,880 / none clears / … | 8,550 |
| 10,000 | 1 | 10,000 | 63.6 | 93.7 | 1 | 0 / 0 / none clears / … | 9,670 |
| 10,000 | 4 | 40,000 | 63.6 | 236.5 | 4 | 0 / 0 / 21,830 / 40,000 / none clears | 39,670 |
| 20,000 | 1 | 20,000 | 129.4 | 188.9 | 1 | 0 / 0 / 0 / none clears / … | 19,670 |
| 20,000 | 4 | 50,000 | 129.4 | 331.8 | 3 | 0 / 0 / 0 / 43,330 / none clears | 49,670 |
| 49,999 | 1 | 49,999 | 326.8 | 474.6 | 1 | 0 / 0 / 0 / 0 / none clears | 49,669 |

"None clears": the stretch is above every rung; G-1 broadcasts nothing above the market, the payment is lost unless the stretch ends (G-6), and nothing of the balance is spent.

The table assumes blocks that include a rung once it clears (an honest market). Against a censor that leaves the claim out, the climb applies (3.2a).

**So:**
- **Calm market whose blocks include the claim** (a coinless rung clears): **0** of the balance, whoever broadcasts and however late (review B H-1 item 1). The test is HH-17c's late wake.
- **Blocks that leave the claim out** (a censoring miner, or a host paying pools): the claim climbs one rung per unmined block; the member can be made to burn up to p − 330, and, after 2 more unmined blocks at the coinless top, up to X of the balance (or the coin part), to miners. The host keeps the payment only by excluding the top rung for the whole second half of D (3.2a).
- **Stretch between the coinless and the backed top:** the balance pays the part of the market fee the payment cannot, at most 1.5 × the market, and **never more than X ≤ min(p, ½ balance, 50,000)** by default.
- **Stale tower against a revoked n** (review B H-1 item 2): in a calm market it broadcasts a coinless rung at most (G-1, G-2) while an up-to-date tower or the phone broadcasts the penalty, which outbids it; in a stretch, a backed rung needs 2 failed blocks after the coinless top first (G-2), by which time one honest up-to-date holder's penalty has had those blocks too. The residual needs a stale tower, no honest current holder of the penalty, and a stretch: then at most X ≤ p, as round 0's "up to p − 330 + X" with X now capped at min(p, ½ balance).
- **A broadcaster that breaks the rules** (a faulty or hostile tower): at most X ≤ min(p, ½ balance, 50,000) per incident, per channel. G-5 keeps it off host-run towers. Disclosed in the consent ("it can cost you as much as the payment itself").
- **The burn the host chooses** (#310 4.3): unchanged for the coinless part (up to p − 330); backing adds at most X when the host closes into a stretch above the coinless top, which costs the host 380 × L for its own commitment.

### 3.2a Miners that leave the claim out: why the climb is on non-inclusion (round 5; review B H1, critic A M2)

**The hole in round 4.** G-1 climbed only "when the estimate is above" the rung in the mempool. A host that mines, or pays pools, can keep the public mempool calm and leave the low rung out of its blocks: the estimate never rises, G-1 never climbs, and the host's HTLC-timeout takes the payment at confirmation + D. Censorship then cost the forgone fee of a low rung, not the "about p/α" of #310's bound (`CLAIM-SAFETY.md` 0, 1.4: "a miner would have to give up an in-band fee of about p"). In a 2 sat/vB market the lowest rung that clears pays about 430 sat (152 vB at 2.8 sat/vB), so excluding it from all 144 blocks of D cost the excluding miners about 62,000 sat of fees in all, **whatever the payment's size**: worth it for any payment above that, up to 200,000 [R].

**With the climb (G-1, G-2 as corrected).** Each block that leaves the broadcast rung out moves the claim to the next matured rung. From block D/2 + 1 at the latest until the timeout at D, the coinless top, paying p − 330, is on offer in every block. So [R]:

| | Round 4 (climb on the estimate) | Round 5 (climb on non-inclusion, N = 1) |
|---|---|---|
| What every excluding block forgoes, in the second half of D | the low rung's fee, about 430 sat at 2 sat/vB | p − 330: 9,670 at p = 10,000; 49,670 at 50,000; 199,670 at 200,000 |
| Fees the excluding miners forgo to keep one payment to D | about 62,000, any p | at least 72 × (p − 330): 696,240 at 10,000; 3,576,240 at 50,000; 14,376,240 at 200,000 |
| The bribe each miner needs (`CLAIM-SAFETY.md` 1.4, line 123: α × B > the fee forgone) | above 430/α | above (p − 330)/α, more than the payment |
| Can a host keep a payment by excluding cheap rungs? | yes, for about 62,000 | no: it would pay more than the payment |

**What it costs the member.**
- **A partial censor** (hash share h, no bribes): the first block it does not mine includes the rung on offer. With rungs ×1.5 apart maturing every 2 blocks, the expected claim fee is about f₀ × (1 − h)/(1 − 1.22 h), f₀ the first rung's fee: 1.1 × f₀ at h = 0.3, 1.3 × at h = 0.5, 2.1 × at h = 0.7 [R]. A few hundred sat in a calm market.
- **A censor holding or buying every block:** it can make the claim climb to the coinless top, so the member receives the top rung's change and **burns up to p − 330 to miners**; after 2 more blocks unmined at the top, backed rungs climb too and **burn up to X of the balance** (X ≤ min(p, ½ balance, 50,000) by default), or the coin part with a reserve (5.3). That is #310's "burn the host chooses" (4.3), now also reachable by exclusion, and disclosed in the backing consent (2.7: "or blocks leave the claim out").
- **The host gains** from the burn only the fee of a rung confirmed in a block it mines itself, after paying the other miners at least the lower rungs' forgone fees to get there; it keeps the payment only by excluding the top rung for the whole second half of D, which costs more than the payment.
- **Honest misses.** A clearing rung can miss a block by chance (a template built before the rung arrived). The climb then costs one rung step, ×1.5 of a small fee; backed rungs are reached only after the coinless top has itself gone 2 blocks unmined, which an honest market at a rate below the top does not do.

**What it restores and what follows.** #310's bound in `CLAIM-SAFETY.md` 0 (lines 32–34), 1.4 (line 123), 5.1 (lines 448–449) and 11 (line 898) holds again; 8.1 diffs those lines to cite the climb. `CLAIM-WAYOUT.md` S6 and its package item 4 ("re-push the highest matured rung", line 437) get a banner pointing to G-1 to G-6 (8.7). Tower specs (#348) are written from the corrected G-1 to G-6. The test is HH-17j (7.3).

### 3.3 The owner's example: five payments of 20,000 sat to a newcomer

D = 144, a 30-day factory, p_min = 50,000, coinless at the start, each payment settled before the next (C2). "Exposed" is the share of 30-day windows in which a thief host could wait out that payment, if it withheld that one [M]. It is an upper bound, as #310's.

**Backing on, the default (k = 1, X_abs = 50,000, half the balance):**

| Payment | Balance before | X | Top rate (sat/vB) | Exposed 2024–2026 | Exposed 2017–2026 | Claim fee at worst (balance part) |
|---|---|---|---|---|---|---|
| 1 | 0 | 0 (nothing to back) | 129.4 | **9.8%** | **21.3%** | 19,670 (0) |
| 2 | 20,000 | 10,000 | 141.3 | 9.3% | 19.9% | 29,670 (≤ 10,000) |
| 3 to 5, each | 40,000 to 80,000 | 20,000 | 188.9 | 6.0% | 13.9% | 39,670 (≤ 20,000) |
| After | 100,000 | | | | | |

**With the "to the floor" opt-in (k ≤ 4), half the balance:**

| Payment | Balance before | X | Top rate | Exposed 2024–2026 | Exposed 2017–2026 | Claim fee at worst (balance part) |
|---|---|---|---|---|---|---|
| 1 | 0 | 0 | 129.4 | 9.8% | 21.3% | 19,670 (0) |
| 2 | 20,000 | 10,000 | 141.3 | 9.3% | 19.9% | 29,670 (≤ 10,000) |
| 3 | 40,000 | 20,000 | 188.9 | 6.0% | 13.9% | 39,670 (≤ 20,000) |
| 4 | 60,000 | 30,000 | 236.5 | 6.0% | 9.7% | 49,670 (≤ 30,000) |
| 5 | 80,000 | 40,000 | 284.1 | 5.6% | 8.1% | 59,670 (≤ 40,000) |

With the opt-in and the whole balance: 6.0 / 13.9, 5.6 / 8.1, then 5.6 / 7.1 for the fourth and fifth (X = 48,954; claim fee at worst 68,624).

**Backing off:** all five as the first, 9.8% / 21.3%.

**Reading.**
- **The first payment is the exposed one.** It has nothing behind it, and the host must decide to withhold it at its release, then wait for a stretch in the rest of the life. If the host settles it (seconds), it is balance, protected by penalties, and it backs the next ones.
- **The default cuts the exposure of the third and later payments in 2024–2026 from 9.8% to 6.0%** (21.3% to 13.9% since 2017) and spends at most 20,000 of balance, and at most half of it, per incident, only in a stretch above 129.4 sat/vB, and only on the rung that clears.
- **With a coin reserve** (5.3) even the first payment is at p_min's level: 5.6% / 7.1%.

### 3.4 P_prot per floor (review A L2)

The smallest payment that backing lifts to the floor's top rate, given a balance large enough that X = min(k × p, 50,000) (at share ½, a balance of 2X) [M, exact, script section 4]:

| Floor p_min | Its top rate (sat/vB) | k = 1 (default) | k = 4 (opt-in) | Coin reserve to cover every untrimmed payment (pre-signed; 5.3) |
|---|---|---|---|---|
| 50,000 (≤ 30 days, D = 144; A1b's 33-day row) | 326.8 | 34,477 | 18,954 | 66,734 |
| 67,000 (A1b's option for 34–90 days) | 438.6 | 46,220 | 42,440 | 90,220 |
| 78,000 (31–90 days today) | 511.0 | 57,638 | 57,638 | 105,418 |
| 125,274 (p90 of the market term) | 822.0 | 122,950 | 122,950 | 170,730 |
| 150,000 (no fee history) | 984.7 | none below the floor | none | 204,891 |
| 283,658 (the worst day) | 1,864.0 | none below the floor | none | 389,550 |

So round 0's "every payment from about 19,000 sats is protected" held only at the 50,000 floor and the opt-in. At 78,000 backing reaches the floor only from 57,638; with no fee history it never does. Who that leaves in the band under D-norefuse-14 (b), if chosen, is 2.5's table.

### 3.5 What backing needs (#347 4.3 items 1 to 8, unchanged, plus G-1 to G-6)

The backing locked from coin selection while it backs a claim (the restored-wallet rule too); one set per host commitment; SG-2 extended and a new safety-rule row for the receive-chain key signing claim rungs; the backed rungs continuing the ladder's schedule (with k = 1, one or two more rungs; with k ≤ 4, at most 4, the top by block 55); about 0.4 to 1.7 KB more per payment; warnings when backing is voided. **Backing is chosen at release, not at commit** (review B L-2): the rungs are signed at release with the balance then on n, so payments 2 to 4 of a burst committed at balance 0 are backed by the earlier ones once those settle.

---

## 4. One at a time without hidden refusals (review B M-1, M-2, M-7; review A M3)

### 4.1 What is inherent and what our rule adds

| Situation | What stops the payment | Inherent? |
|---|---|---|
| The host withholds `revoke_and_ack` for a released payment | The host's commitment cannot advance. **BOLT 2:** a node MUST NOT send `update_fulfill_htlc` until the HTLC is irrevocably committed in both sides' commitments; a payment the host offers after it withholds can never become so (L9, CH-12). The member cannot even sign a new commitment to fail one back; the host can still fail it upstream on an `update_fail_htlc` if it chooses. | **Inherent.** Any Lightning node is stopped the same way. Nothing in C2 adds to it |
| The same, for payments already irrevocably committed before the stall (at most 3, L3) | C2: they could be fulfilled, but they could not settle (settling needs the host's next revocation), so a release only hands one more secret to a host already withholding; the payment would sit in E_rel beside the first | **Ours**, but releasing gains the member nothing: the alternative is a second exposed payment, not a received one |
| The payers of those held payments wait | Round 0 held them until h − A (about 7.7 h) | **Ours.** Fixed in 4.2 |
| The channel keeps offering invoices and route hints | Round 0 did not stop them | **Ours.** Fixed in 4.2 |
| The designer's drop (1143/16): a released payment still unsettled at `go_on_chain_by(h)` plus the grace sends the tree path on chain | The channel ends on chain; nothing more is received on it | **Inherent** (the designer's MUST, #310 1.4) |
| The stall lasts until the host's commitment confirms, or until E | The hold (#310 1.5): the member must not publish its own commitment for a held payment | **Inherent to #310's hold** (it protects the payment); the balance is safe, time is lost (5.2's "Time" row) |

So review B's M-1 is right that the channel cannot receive until E, and wrong only in attributing it to C2: a host that signs nothing stops the channel by itself.

### 4.2 A stalled channel (D-norefuse-15)

Once `payment_unsettled` fires and the drop's grace has passed (3 blocks, 30 minutes and a failed reestablish, #310 1.5), the wallet marks the channel **stalled**:
- it sends `update_fail_htlc` at once for every payment held unreleased on that channel, instead of waiting for h − A. The fail-back cannot be committed while the host signs nothing, so the payment is **offered back to the host; the payer is refunded when the host fails it upstream or at its expiry** (round 5, LT-35); its secret never leaves the member;
- it stops issuing invoices and route hints for that channel; new invoices go to the member's other channels, if any;
- it shows "this channel cannot receive until your host settles or until <date>" (2.8);
- it clears the mark if the host revokes (an honest crash, reconnecting).

A payer then waits at most the grace in the member's hands (3 blocks and 30 minutes, whichever is later, plus the failed reestablish: about 50 minutes on average, `CLAIM-SAFETY.md` line 199; round 4's "about 30 minutes" counted only the first part), not 7.7 hours; after that its refund depends on the host, as above.

### 4.3 Towers down: the owner's options (D-norefuse-4, [CRITICAL])

**The case.** **No** counting tower acknowledges the claim blob and seal: both of the two do not answer (one of two is enough, 4.3a, so both must fail), and no other counting copy (the person's own tower or folder) answers. Two waits are then open: the claim blob's acknowledgement by at least one counting tower (L11, #310 6.1 step 4), and, once the balance after settlement would exceed `UNPROTECTED_MAX`, L9's copy acknowledgement (CH-20 (b), `watchtower.md` 7.4 `no_live_tower`). L9's is kept as a wait (owner target; it protects the balance itself, not one payment). The options concern how both end.

- **(a) Wait, then fail back at h − A.** The target's letter. Nothing is exposed. Payers' funds are locked about 7.7 hours, then the payments fail. In a burst, round 0's "release at the deadline" failed all but the first (review B M-2); under (a) all fail at the deadline.
- **(b) Wait T_tw = 10 minutes, then fail back.** Nothing is exposed. The payer learns within minutes and can retry elsewhere. A refusal in effect while both towers are down, quick and explained.
- **(c) Wait T_tw, then release within a bound, on the device alone.** After 10 minutes (each tower retried, a third tried if configured), release **one at a time** each payment that L9 allows (balance after settlement within `UNPROTECTED_MAX`, or another copy acknowledged) and that is **below 50,000** (the device-dependent cap, a constant of this rule, whichever option D-norefuse-14 takes); count it in E_rel, flagged **device-dependent**; raise `towers_down` and, if unsettled, `payment_at_risk`. Fail back the others at T_tw. The residual: a released payment is lost if the host closes and the phone is not online once within D blocks (about a day at D = 144), **in any market**, since no tower broadcasts its ladder. Not an economic floor: device-dependent, disclosed. **Its real limit** (round 5, critic A M1): with no tower and no other copy, L9 lets a release go only while the balance after settlement stays within `UNPROTECTED_MAX`, so (c) releases at most **`UNPROTECTED_MAX` less the balance** (at most 10,000, or 1% of a smaller channel), not "anything below 50,000"; the 50,000 cap binds only when another copy (a folder) has acknowledged. **Per channel**: k channels with the host, k such payments. **Targetable**: a towers-down release goes out about T_tw after commit instead of about a second, so the host can tell it rests on the device and wait for the phone's first gap of D blocks. **Under LH-1** (2.9) nothing settles while no non-host tower acknowledges, so at most one such payment per channel is released and it stays unsettled until a tower answers.
- With a **declared always-on watcher** (a desktop), every payment L9 allows is released at once under all three.

**Burst under (c):** releases start at T_tw, not at the deadline, so four payments go out in 4τ after 10 minutes; no deadline cascade (review B M-2).

**Recommended (round 5): (b) by default; (c), within L9 and below 50,000, only when an always-on watcher or the person's own tower is declared.** Round 4 recommended (c) for everyone. The critics showed that it is targetable (the late release tells the host), mostly empty under L9 (`UNPROTECTED_MAX` less the balance), and blocked by LH-1 from settling, so for the default member it adds a device-dependent exposure the host can aim at, for little received. (b) is a refusal in effect while both towers are down, quick and explained; it is the residual the owner should weigh against A8 (D-norefuse-4). (a) fails real payments after hours. **Revisit** with tower uptime on signet.

### 4.3a One working tower of two is enough (the owner's package; review A R1-H2, review B R1-H2)

**The rule.** The member seeks acknowledgements from both counting towers and **releases on the first counting tower's acknowledgement of both blob and seal** (L11, #310 6.1 steps 4 and 5, C3, 6.5, as diffed in 8.1 and 8.2). The second acknowledgement is not awaited: the blob and seal go to the second tower as soon as it answers, retried at every wake. The towers-down rule (4.3) applies only when **no** counting copy acknowledges. Round 1 still required two acknowledgements in every rule (C3, 6.1 step 4, 6.5, L11, CS-16, E_rel); with one tower down that failed back every payment of 50,000 or more after 10 minutes, protected ones included, and flagged every smaller one device-dependent. That is withdrawn.

**What one-of-two loses.** With two acknowledgements, a released payment's ladder survives one tower failing. With one, while only that tower holds it, the payment is lost only if **all** of these hold:
1. the host withholds its revocation and closes (the theft, or the rare crash of #310 1.1);
2. the one tower holding the ladder does not broadcast it in the claim window: it went down too, lost its data, or works with the host (a counting tower is not run by the host's operator by declaration, `watchtower.md` 7.2, so this needs a second party, unless the declaration is false, which the member cannot check);
3. the phone is not online once within D blocks (about a day at D = 144) to broadcast the ladder itself (the watcher holds it from release, #310 6.1);
4. and, as for any payment, the market lets the rung that clears confirm only if someone broadcasts it.

**Its name: tower-dependent, not device-dependent** (round 5; critic A H2, review B H2). The loss needs the one tower to fail or to work with the host; the phone being offline is the second condition, as it is for every payment. A tower counts if it is not the host's by declaration (`watchtower.md` 7.2); the member **cannot verify** that a tower declared independent is not run by the host under another name (`CLAIM-SAFETY.md` 6.5, line 542). With one sockpuppet tower acknowledging and the honest one down or flooded (tower flooding is not planned, `THREAT-MODEL-2.md` T-5), conditions 2 and 1 are the host's own doing, and only condition 3 remains. Round 4 placed no amount cap on it and raised no alert, while the weaker both-down case was capped.

**How it is bounded** (round 5, Q1 to the owner; D-norefuse-24):
- **One payment per channel** (C2), as every exposure here.
- **The cap, recommended (Q1 (a)).** A payment of **49,999 or less** is released on the first counting acknowledgement, as the package says. A payment **above 49,999** waits up to **T_tw (10 minutes)** for the second counting tower's acknowledgement of blob and seal; with it, it is released as protected; without it, it is released after T_tw, **counted in E_rel as tower-dependent** (2.4), with `payment_at_risk`'s tower-dependent text at once. No refusal; what changes is that above 49,999 the single-tower case is counted, disclosed and alerted instead of shown green.
- **The alert.** After the second tower has been silent for **6 hours**, `one_tower` (2.8): an alert, amber "one tower" on Home, and a third tower tried.
- **The other options** (Q1): (a′) above 49,999 wait to the release deadline for the second tower, then fail back (a hard cap; a refusal while a tower is down); (b) no cap, the alert and the join disclosure only; (c) two acknowledgements always (refusals of protected payments come back whenever a tower is down; strict mode keeps this for those who want it, 6.3).
- **Only while the second tower lacks it.** The member sends blob and seal to the second tower at every wake and as soon as it answers; with an honest host the payment settles in seconds and the ladder stops mattering.
- **Disclosed at join** (2.7's towers line) and **shown**: the detail view says "held by one of your two towers"; the towers' status names the one unanswering and both operators.
- **If the one tower also stops answering** before the second takes the ladder, the payment is device-dependent (E_rel, as a seal lost in step 5) and `towers_down` fires after T_tw.
- **No backing or coin rungs on one tower** (G-5 as corrected): until two counting towers hold the coinless ladder, backed and coin rungs go to the watcher only, so a disguised tower cannot spend the balance or the coin.
- **Operators** (#348, Q6). The shipped default pair has two distinct declared operators, neither a listed host, named on the Towers screen; the wallet never counts as two any towers that share an operator with each other or with the host.
- **[CRITICAL] D-norefuse-25:** tower independence is declared, not verifiable. The person who wants this closed adds a third tower or runs their own (6.1).

**`CLAIM-SAFETY.md` 6.2 re-derived for one of two** (critic A H2). 6.2 makes the seal safe because, before any tower can read the secret, two counting towers hold the blob, so at least one honest copy exists even if one is the host's. With release on one acknowledgement, the seal still guarantees that no tower reads the secret before the member decides and before a counting tower holds the blob: the "too early" hazard stays closed. What it no longer guarantees is an honest copy: if the one acknowledging tower is the host's under another name, the only honest copy is the phone (and the watcher). That is exactly the tower-dependent residual above, bounded as stated; with two acknowledgements (above 49,999 under Q1 (a) when the second answers in time, or always under (c) or strict mode) 6.2's original argument holds. The 8.1 diff of 6.2's lines carries this sentence.

**The test.** HH-17f gains a row: one tower down (P6u on one), a 60,000-sat payment at the 50,000 floor and a 20,000-sat one: under Q1 (a), the 20,000-sat one released on the other tower's acknowledgement without waiting; the 60,000-sat one released after T_tw, counted in E_rel as tower-dependent, `payment_at_risk` raised; after 6 hours, `one_tower` and amber Home; no backed rung sent to the one tower; under Q1 (b), both released without waiting and neither counted in E_rel on that account; the 20,000-sat one in E_rel only for its size (as a coinless payment below p_min); "held by one tower" shown; once the first tower answers, it receives both blobs and seals before any newer blob.

### 4.4 No copy yet

As 2.6: with a copy configured, NR-5's wait, ending as 4.3 if the copy does not answer; with none configured, L5's refusal at commit and the invoice cap stay.

---

## 5. Outside coins (review A M5, review B M-6)

### 5.1 A live CPFP from a wallet coin

**How.** Every rung is TRUC (nVersion 3) with one output to the member's key and no CSV on that output (#347 4.2 (a), 4.3 item 3; #354 `chan_rungs.c`). An online member with a confirmed wallet coin can attach a **child** that spends the rung's output and the coin, with one output back to itself: 2 P2TR key-path inputs and 1 P2TR output, about **168.5 vB**. The package is about **320.5 vB** [R].

**Does it rescue the whole payment?** Yes: the claim confirms, and the member receives p + c − 320.5 × L, so it pays the market fee on 320.5 vB and the payment arrives whole. The coin needed is c ≥ 320.5 × L + 330 − p [M]:

| Market L (sat/vB) | Coin needed, p = 2,220 | p = 20,000 | p = 49,999 | Member's net for p = 20,000 |
|---|---|---|---|---|
| 10 | 1,315 | 0 | 0 | +16,795 |
| 50 | 14,135 | 0 | 0 | +3,975 |
| 100 | 30,160 | 12,380 | 0 | −12,050 |
| 200 | 62,210 | 44,430 | 14,431 | −44,100 |
| 326.8 (the 50,000 floor's top) | 102,850 | 85,070 | 55,071 | −84,740 |
| 500 | 158,360 | 140,580 | 110,581 | −140,250 |

- Above L = p/320.5 the member pays more in fees than the payment brings, so it ends poorer than if it had let the payment go. Above the coinless top it is therefore, **like backing, a deterrent and not a gain**: a thief host cannot count on a stretch, and if it closes into one it gains nothing. The wallet asks before spending more than the payment (Q7 (c)); the person can pre-approve it (the reserve, 5.3).
- **A child that burns only the claim's own output does not help** (review B): its package rate (p + 330)/(152 + child) is below the coinless top (p − 330)/152.
- **TRUC and package relay.** One unconfirmed child of at most 1,000 vB per TRUC parent (BIP 431): the 168.5-vB child fits, and the rung's output is the member's alone, so nobody else can take the child slot. The rung's parent (the host's commitment) is confirmed. Rungs from 0.11 sat/vB relay alone at Core's 0.1 minimum; when a node's mempool minimum is higher, the parent needs 1p1c package relay (Core 28+), which TRUC parents get. The child should be attached to the rung already in the mempool, so no rung is replaced.
- **The towers' later rungs cannot undo it.** A later rung conflicts with the parent; replacing parent and child needs a higher absolute fee than both (BIP 125 rule 3): 152 × r_next > 320.5 × L, so r_next above about 2.1 L. Under G-1 a tower broadcasts no rung above about 1.5 L. Rule for the spec pass: a broadcaster that sees a rung of the ladder in its mempool with a child does not broadcast a higher rung while the package clears.
- **Can the host see the coin?** An undeclared wallet coin: no, not before the child is broadcast (it sees it on chain afterwards). So the host cannot rule a rescue out in advance: the deterrent works even for members who never use it.
- **Online only.** The child is signed live. An asleep member needs the pre-signed form.

### 5.2 Treating it in the accounting

A live CPFP is not counted as protection: it depends on the member being online and holding the coin at the moment. It does not change E_rel. It is shown as a button in the release's detail ("pay the claim from your coin") and used automatically only within the reserve's consent (5.3).

### 5.3 The coin reserve opt-in (owner: advanced opt-in; #347 D-wayout-2; designer 1242/1's "deposit insurance")

**What.** A confirmed wallet coin the person sets aside. The member pre-signs **coin rungs**: rungs above the coinless top with the coin as a second input, about 210 vB each, exactly like backed rungs (the coin in place of `to_remote`), under the guard G-1 to G-6.

**Size** [M]: to lift any untrimmed payment (from `htlc_min` = 2,220) to the floor's top rate, c = ⌈210 × (p_min − 330)/152⌉ − (`htlc_min` − 330): **66,734 sat at the 50,000 floor**, **105,418 at 78,000**. The live CPFP form needs more (102,842 and 161,882) because the child adds 168.5 vB.

**One coin serves every payment in turn.** Coin rungs belong to one host commitment n and one payment; when the payment settles, n is revoked and the rungs are void; the coin stays in the wallet, unspent. C2 means one release at a time per channel, so **one coin per channel releasing at once** (a member with several channels needs one coin per channel that can hold a release concurrently, or serialises releases across them).

**The coin part is capped** (round 5, critic A M3; [OPTIONS] D-norefuse-28). Uncapped, a coin rung that lifts a 2,220-sat payment can spend about the whole 66,734-sat coin, and a broadcaster that breaks the rules can burn it. The coin part of a coin rung's fee is at most **min(the coin, k_c × p)**, with k_c set in the reserve's consent: options k_c = 1 (never more than the payment, as backing), 4 (as "to the floor"; lifts every payment from 18,954 at the 50,000 floor) or unlimited (the whole coin for one payment, lifts every untrimmed payment, the reserve's original purpose). **Tentative: k_c = 4 by default, "the whole coin" as the person's choice**, with the consent saying so ("can spend up to the whole coin for one payment"). Coin rungs are sent only once two counting towers hold the coinless ladder (G-5).

**With the reserve, a payment below p_min counts as protected** (it leaves E_rel) when the coin rung, within k_c, lifts it to p_min's top rate. The coin is locked from coin selection while its rungs are live (as backing, #347 4.3 item 1).

**What the host can see.** Coin rungs are sealed to counting towers only (G-5), not to a host-run tower, so the host does not learn the coin's outpoint before it withholds; the towers do, at the seal, which the setting discloses ("your towers will know which coin is your reserve"). A host learns it on chain if the coin is used.

**Under D-norefuse-14 (b)** the reserve removes the band: every payment from 50,000 to p_min − 1 is lifted to the floor and released.

---

## 6. Advanced opt-ins (owner: must be in this note)

All off or at their defaults unless the person changes them, each behind one consent screen that echoes the amounts.

1. **Own tower.** The person adds a tower they run (or choose). It is a counting copy (`watchtower.md` 7.2): its acknowledgement alone releases (4.3a), and it may receive backed rungs (G-5). Effect: towers-down (4.3) becomes rarer, and a third tower keeps two copies of each ladder while one is down; with two own towers the person needs no public tower.
2. **Own servers.** The person sets their own chain and fee-history servers, or their own node (#355 3.2 item 3). Effect: p_min's input and the clearing estimate (G-1) come from sources the host cannot touch. With fewer than two counted servers and no node, p_min falls back to P_none (D-norefuse-8).
3. **Strict mode** (#347 D-wayout-9; R42). **Refuse what cannot be enforced now:** at commit, refuse every incoming payment that would be below its protection level at release (E_rel > 0: below p_min, not lifted by backing or the reserve), and every payment while both towers are down; and it releases only with **two** counting acknowledgements (#310's rule before the package), failing back after T_tw what one tower alone would have released. The person chooses refusals over exposure. Off by default. It is the person's own refusal, not the floor's, so the owner's rule is kept (D-norefuse-10).
4. **Wallet coin reserve** (5.3). Off by default (offered at join for 31–90-day factories under D-norefuse-14 (d2), if chosen); suggested size shown (66,734 sat for the 50,000 floor; 57,638 to cover just the band at 78,000).
5. **Backing cap.** The default X = min(p, 50,000, ½ × balance) (3.1). The person may lower X_abs, set the share to ¼ or the whole balance, turn backing off, or choose **"to the floor"** (k up to 4), whose consent says it can cost up to 4 times the payment, more than the payment is worth.

---

## 7. Worst cases, residuals and the hostile suite

### 7.1 Under the new rule, at a sustained stretch

A stretch of L sat/vB held for D/2 = 72 blocks, which the host waits for and closes into, D = 144 [M, script section 2, every column and row; R for the fee columns]:

| Stretch L (sat/vB) | Largest payment it can take: coinless | Backed, default (k = 1, half the balance), balance 100,000 | Backed, to the floor (opt-in), balance 100,000 | Member's worst claim fee on a claimed payment: coinless / backed (≤ 1.5 × L × vB, and ≤ p − 330 + X) | Host's cost to confirm its commitment there (and T1-4's path) |
|---|---|---|---|---|---|
| 10 | 1,840 | 1,210 | 480 | 2,280 / 3,150 | 3,800 (+10,630) |
| 50 | 7,920 | 5,410 | 2,160 | 11,400 / 15,750 | 19,000 (+53,150) |
| 100 | 15,520 | 10,660 | 4,260 | 22,800 / 31,500 | 38,000 (+106,300) |
| 200 | 30,720 | 21,160 | 8,460 | 45,600 / 63,000 | 76,000 (+212,600) |
| 500 | 76,320 | 55,320 | 76,320 | 114,000 / 157,500 | 190,000 (+531,500) |
| 932 (the worst since 2017) | 141,990 | 141,990 | 141,990 | 212,496 / 293,580 | 354,160 (+990,716) |

**For the member, per channel and incident:**
- **Coinless:** one payment of at most the column's size (and, under D-norefuse-14 (b) if chosen, of an unlifted one at most 49,999), plus the send cap. Below 63.6 sat/vB that is within today's 10,000-sat cap. At 100 and 200 sat/vB it is 15,520 and 30,720 sat: **more than the old cap**, for payments the old rule refused.
- **Backed (default):** 1,210 to 21,160 sat at 10 to 200 sat/vB; the balance spent on claims it wins is at most the payment and at most half the balance (3.2).
- **Trimmed:** one payment below 2,220 at any rate, inside the dust budget, as Lightning's dust.

**For the host:** closing just to steal loses money when its commitment confirms in the stretch (380 × L against a gain below 330 + 152 × L) [#356 1.3 (a)]; a host that is closing anyway pays little extra, which is why the take per incident, one payment, is the bound [#356 1.3 (b), (c)].

### 7.2 The residuals, in the wording rule's terms

| Residual | Kind | Capped | Disclosed |
|---|---|---|---|
| A released payment below its protection level | Economic floor: lost only if the host closes into a stretch above its claim's top rate for D/2 blocks | **One payment per channel per incident** (C2); below B: p_min under D-norefuse-14 (a), (c), (d); 50,000 under (b) | Join screen (2.7), activity, `payment_at_risk` |
| A released payment held by one tower of two (4.3a) | **Tower-dependent**: lost if the host closes, that tower fails or is the host's under another name (not verifiable), and the phone is offline for D blocks; in any market | One per channel; only while the second tower lacks it; under Q1 (a) a payment above 49,999 first waits 10 minutes for the second tower, then is counted in E_rel; up to 200,000 | Join screen (2.7's towers line), its detail, `payment_at_risk`, `one_tower` after 6 hours, amber Home |
| A payment released without towers (D-norefuse-4 (c), only with a declared watcher or own tower under round 5's recommendation) | **Device-dependent**: lost if the host closes and the phone is offline for D blocks, in any market | One per channel; at most `UNPROTECTED_MAX` less the balance (L9), < 50,000 with another copy | `towers_down`, its activity entry, `payment_at_risk` |
| The coin reserve spent by a rule-breaking broadcaster (5.3) | Economic floor on the coin | min(coin, k_c × p) per incident, per channel; coin rungs only once two counting towers hold the coinless ladder (G-5) | The reserve's consent ("can spend up to the whole coin for one payment" when k_c is unlimited) |
| A censor that leaves the claim out (3.2a) | Economic floor: the claim climbs; the payment is burned to miners, not taken | Up to p − 330, plus X (backed) or the coin part, per incident; keeping the payment costs more than it | The backing consent ("or blocks leave the claim out") |
| **All of the above together, per channel** (2.5b) | | **268,876 with LH-1 by default; 368,876 without; 424,294 with the suggested reserve and without LH-1** | Join screen, one live line (2.7) |
| The send cap (D_trim + U_unecon) | Economic floor | `UNPROTECTED_MAX` | As today (`channel.md` 1.2) |
| The floor's miss (#355 5.2) | Economic floor: a stretch above the floor's top rate (1.64% to 3.96% of windows since 2017 by row) | One payment per channel per incident, at or above p_min and **below 330 + 152 × L for a stretch at L**: at most 141,993 in any stretch since 2017; `payment_max_sat` (200,000) only above 1,313 sat/vB | Join screen (2.7: "about 2 in 100 months … one payment larger than X sats … 141,993") |
| A revoked state holding unreleased trimmed incoming payments that later settled (2.4) | Dust: the host forfeits its output to the penalty to cause it | `UNPROTECTED_MAX` + 4 × (`htlc_min` − 1) = 18,876 (D-norefuse-21) | The detail of the dust budget |
| The burn the host chooses (#310 4.3) | To miners, never to the host | p − 330, plus at most X ≤ min(p, ½ balance) when backed (3.2) | The backing consent |
| A rule-breaking broadcaster spending backed rungs | Economic floor on the member's balance | X ≤ min(p, ½ balance, 50,000) per incident (default), off host-run towers (G-5) | The backing consent |
| Time (a withheld payment, the stalled channel, the balance until E) | Liveness, not money | E plus the end-date hold | `payment_unsettled`, the stalled-channel line (4.2) |

### 7.3 The hostile suite (hostile-first: cases before the change, red until it lands)

The cases go into `THREAT-MODEL-2.md` 5 (#358) as `expected-red` with their switches, before any code change. The PR that removes a refusal flips them in the same PR. **HH-17 is new**; no branch uses the number (checked on main and every open branch on 2026-12-21).

**Changed in HH-12** (#358):
- The row "10,000 with 5,000 already unprotected → refused at release" becomes **"10,000 while another 5,000-sat payment is released and unsettled → the second waits (C2); the first settles; then the second is released and its outcome is the matrix's 10,000 row"**. With the host withholding the first: the channel is marked stalled after the grace; the second is failed back then, its secret never leaves, and the member's balance is unchanged to the sat.
- The row "2,220, 20 sat/vB for all of D: lost …, which its journal counted in the unprotected budget at release (sum within 10,000)" keeps its outcome. Its assertion becomes "counted in E_rel at release; E_ch ≤ `UNPROTECTED_MAX` + 2,219".
- **New row:** a coinless 30,000-sat payment, a stretch of 200 sat/vB for all of D: **accepted and released** (fails today: refused at commit by L6, R7), then lost exactly 30,000: the stated residual, recorded with the stretch, `payment_at_risk` raised once, never a silent pass.

**Changed in HH-12m:** "a ninth release that would pass the cap is refused (C2)" becomes "a second payment on one of the eight channels is committed and **waits**: released once the first settles; on a channel whose host withholds, failed back when the channel is marked stalled (4.2)".

**Changed in HH-13e:** "a release of a payment below the floor is refused" becomes "with fewer than two answering servers, p_min is max(last, 150,000, row); a payment below p_min is released and counted in E_rel (under D-norefuse-14 (b), if chosen: one from 50,000 up is handled as the band)".

**HH-17, no refusals** (new; before balances for 17a, 17b, 17e, 17f, 17g, 17h, 17j, 17k; with balances for 17c). Every HH-17 case is `expected-red` until the build passes the Precondition's gates; they are the gates' tests, not a reason to remove a refusal earlier. Switches: P6q (withhold), the fee-market driver, P6u (tower never acknowledges), and a new host switch **P6y `--test-offer-burst N`**: the host offers N payments at once.
- **HH-17a, the newcomer's sizes.** A coinless member, balance 0, no fee history, channel 1,000,000. The host offers, one by one: 1,000 (trimmed), 2,219, 2,220, 10,001, 30,000, 49,999, 50,000, 149,999 and 150,000 sat.
  - The test carries a switch for D-norefuse-14's option; the spec pass keeps the owner's and deletes the other.
  - **Under (a), (c) or (d)** (no cap): every one is committed and released; zero `update_refused`, zero fail-backs; each released only after the previous settles. At each release, the 1,000-sat payment is counted in **D_trim** (trimmed, not E_rel; review A's nit); 2,219 is trimmed too (below `htlc_min`) and counted in D_trim; 2,220 to 149,999 are counted in E_rel at their amount (below the no-history p_min, 150,000); 150,000 is at its level, E_rel 0. The final balance equals the sum released, to the sat.
  - **Under (b):** as above, except that **50,000 and 149,999 are committed, never released, and failed back within T_band (10 minutes)** with `above_protectable`, their secrets never sent; with a coin reserve of 157,111 (the no-history band's figure, script section 8), both are released and E_rel is 0.
  - Fails today: 10,001 and up are refused (R6 and R7, with `chanpart.c`'s closed environment).
- **HH-17b, the withheld small payment and the stall.** As HH-12 with p = 30,000, coinless, the host withholding and closing into 200 sat/vB for all of D.
  - Assert: lost exactly 30,000; `payment_at_risk` raised once; E_ch never above 10,000 + 30,000. Two payments committed before the stall: failed back **at the drop's grace** (3 blocks, 30 minutes, a failed reestablish), not at h − A; no invoice or route hint for that channel issued after it; the stalled line shown.
  - With a stretch of 150 sat/vB (below 30,000's top rate, 195.2): claimed by the lowest rung that clears 150; the member receives exactly p + 330 less that rung's fee.
- **HH-17c, backing and its guard** (balances; #347 4.3 item 8's regtests). Five payments of 20,000, default k = 1, share ½.
  - **Stretch:** the host withholds the fifth and closes into 150 sat/vB (between the coinless top 129.4 and the backed top 188.9) for 72 blocks. Assert: no backed rung before the coinless top has failed 2 blocks; the backed rung that confirms is the lowest at or above 150; the balance spent is at most 20,000 and the total fee at most 39,670; `to_remote` is never selected by the wallet meanwhile. **Second payment withheld** instead (balance 20,000): X = 10,000; at 135 sat/vB the backed rung confirms and spends at most 10,000, half the balance.
  - **Late wake, calm market** (review B H-1): the host closes at 2 sat/vB; no tower; the phone wakes at block 40. Assert: it broadcasts the lowest coinless rung that clears; **the balance spent is 0, to the sat**. Fails today's "highest matured" rule.
  - **Stale tower against a revoked n:** one tower missed the revocation, the other holds it; the host publishes the revoked n at 2 sat/vB, and again at 150. Assert: the penalty wins; no backed rung is broadcast; the member's total equals the penalty outcome, to the sat.
  - **Host-run tower:** holds only coinless rungs (G-5).
  - With backing off: the 150-sat/vB stretch takes the payment whole.
- **HH-17e, an honest burst.** P6y with N = 4 (the L3 limit), an honest host.
  - Assert: all four released and settled; **the fourth settled within 10 s of its arrival on clearnet and within 30 s over Tor** (absolute; τ recorded for D-norefuse-12); no fail-back.
  - With N = 5 at once: the host fails the fifth upstream before offering it (capacity, R4), never the member.
- **HH-17f, towers down** (D-norefuse-4; round 5: (b) by default, (c) with a declared watcher or own tower). **One tower down first** (4.3a, review B R1-H2): P6u on one tower; a 60,000-sat and a 20,000-sat payment at the 50,000 floor are released on the other tower's acknowledgement with no wait; neither counted in E_rel on that account (the 20,000-sat one is E_rel for its size only); "held by one tower" shown; no `towers_down`. **Then both:** P6u on both towers.
  - Assert, default (option (b)): a 5,000-sat and a 20,000-sat payment wait **T_tw = 10 minutes**, then are failed back, secrets never sent, `towers_down` raised.
  - Assert, with the person's own tower declared (and, like both public towers, not answering), option (c): a 5,000-sat payment with balance 0 waits T_tw, then is released, counted in E_rel and flagged device-dependent; a 20,000-sat one (above `UNPROTECTED_MAX` less the balance) is failed back at T_tw (L9). A 60,000-sat payment is failed back at T_tw, its secret never sent.
  - **Burst variant** (review B M-2): P6y with four payments of 2,500 under option (c), balance 0: released one at a time from T_tw while L9 allows; under LH-1 the first stays unsettled until a tower answers, so the others wait (C2) and fail back at the deadline.
  - With the balance above `UNPROTECTED_MAX` and no other copy: L9 holds the release; failed back at T_tw (option (b)'s part).
  - With a declared always-on watcher: both released at once.
- **HH-17g, no copy** (NR-5). (i) A newcomer whose tower has not acknowledged the opening state receives 20,000: committed at once (fails today: `WHY_COPY`); released after the copy's acknowledgement; if none comes, as HH-17f. (ii) No copy configured: refused at commit above `UNPROTECTED_MAX`, and the invoice room capped, as today (kept).
- **HH-17h, an outside coin.** An online member with a wallet coin; the host withholds 20,000 and closes into 300 sat/vB. Assert: the member's child on the rung in the mempool confirms with it; the member receives p + c − the package fee, to the sat; a tower's later rung does not replace the package. Offline variant with a pre-signed reserve of 66,734: the coin rung confirms; E_rel was 0 at release.
- **HH-17j, a censor that leaves the claim out** (round 5; G-1, G-2, 3.2a). A calm mempool (2 sat/vB) and a mining switch that builds every block without the member's claim rungs; the host withholds a coinless 50,000-sat payment and closes. Assert: the first broadcast is the lowest matured rung that clears; after each block without it the next matured rung is broadcast, whatever the estimate; **the coinless top is broadcast by block D/2 + 1**; the host's HTLC-timeout never confirms while the top is on offer and blocks resume including it; when the exclusion stops, the member receives exactly p + 330 less the confirmed rung's fee, to the sat. With balance 100,000 and default backing: the first backed rung only after the coinless top has gone 2 blocks unmined; the balance spent at most X = min(p, ½ of the balance, 50,000) = 50,000. Fails round 4's rule (no climb on a calm estimate). **HH-17c's late wake is rerun with this rule: the balance spent stays 0, to the sat.**
- **HH-17k, a sockpuppet tower** (round 5; 4.3a, Q1). Two counting towers; the one that acknowledges is the host's under another name, the other is down (P6u); the phone goes offline after release. Assert under Q1 (a): a 20,000-sat payment is released on the one acknowledgement and is lost when the host closes (the stated tower-dependent residual, `payment_at_risk` raised before the phone went offline); a 60,000-sat payment waits T_tw, is released counted in E_rel as tower-dependent; `one_tower` after 6 hours; no backed or coin rung ever reaches the sockpuppet.
- **HH-17i, two channels with one host.** One payment of 20,000 released on each; the host withholds both and closes both into 200 sat/vB. Assert: at most one payment lost per channel (40,000 in all); the screens say "per channel". A long-held outgoing payment of 5,000 on a third channel does not stall that channel's releases (D-norefuse-17).
- **Both directions** (mutants, each killed by the case named):
  - `nr-budget-refuse` (L6's refusal restored for incoming) fails HH-17a;
  - `nr-c2-off` (two releases at once) fails HH-17b's E_ch assertion;
  - `nr-l5-refuse` fails HH-17g (i);
  - `nr-erel-zero` (E_rel not counted) fails HH-17b's alert assertion;
  - `nr-highest-rung` (round 0's broadcast rule) fails HH-17c's late wake;
  - `nr-estimate-climb` (round 4's rule: climb only when the estimate is above the rung) fails HH-17j;
  - `nr-one-tower-uncapped` (a payment above 49,999 released on one acknowledgement without waiting or counting, under Q1 (a)) fails HH-17f's one-tower row and HH-17k;
  - `nr-backed-one-tower` (backed rungs sent while one tower holds the ladder) fails HH-17k;
  - `nr-k4-default` (k = 4 without the opt-in) fails HH-17c's spent bound;
  - `nr-stall-hold` (held payments failed back at h − A, not at the grace) fails HH-17b;
  - `nr-band-release` (the band released uncovered under (b)) fails HH-17a's (b) row; `nr-band-refuse` (the band failed back under (a)) fails its (a) row;
  - `nr-two-acks` (every release waits for two acknowledgements) fails HH-17f's one-tower row (its 20,000-sat payment);
  - `nr-share-off` (backing uses the whole balance by default) fails HH-17c's spent bound;
  - `nr-trim-overflow` (a trimmed incoming payment released past the dust budget) fails SIM-CH-15 (8.2).

---

## 8. Exact spec changes proposed

Diff-style, for the spec pass that adopts #310 (no spec text changes in this PR). `-` is removed text, `+` added. Where a line is long, **(phrase)** marks a diff of the phrase that changes; the rest of the line stays.

### 8.1 `CLAIM-SAFETY.md` (#310)

Section 0, the design in short, item 2 (line 21; review B R2-M1) **(phrase)**:
```diff
-**At least two towers** and the locked watcher must acknowledge the ladder before the secret goes to the host.
+**At least one counting tower** (two sought, NO-REFUSALS.md 4.3a) and the locked watcher must acknowledge the ladder before the secret goes to the host; with none, the towers-down rule (C3).
```

Section 0, "What still depends on something", item 2:
```diff
-The member counts payments below a floor p_min in `UNPROTECTED_MAX`: by default max(50,000, twice the recent level), or 150,000 without server history (4.6). Under the recommended (b′) most small payments arrive with no own route (9.6). They are held like large ones (1.5), and lost exactly in those stretches.
+Below a floor p_min (by default max(50,000, twice the recent level), or 150,000 without server history, 4.6) a payment is still accepted and released (owner, 2026-12-21: no refusals; NO-REFUSALS.md). One release at a time (C2) means at most one such payment per channel is exposed at once (below p_min; under NO-REFUSALS.md D-norefuse-14 (b), if the owner chooses it, below 50,000 unless backing or the coin reserve lifts it to the floor); it is counted in E_rel (`channel.md` 7.3 L6), shown, and alerted. Under the recommended (b′) most small payments arrive with no own route (9.6). They are held like large ones (1.5), and lost exactly in those stretches.
```

1.5, the own route's spike bound (line 216; review B M-3):
```diff
-- **Bounded by:** p < p_min, so every such payment is inside `UNPROTECTED_MAX`; and under (b′) a route is open for about one block after release (9.6), which closes before the grace ends, so for a withheld payment none is taken. Under (b) the route stays open up to about 9 blocks, about 4 of them after the grace, and this risk is real.
+- **Bounded by:** p < p_min and C2, so at most one such payment per channel, each below B (p_min under NO-REFUSALS.md D-norefuse-14 (a), (c) and (d); 50,000 under (b)); and under (b′) a route is open for about one block after release (9.6), which closes before the grace ends, so for a withheld payment none is taken. Under (b) the route stays open up to about 9 blocks, about 4 of them after the grace, and this risk is real: with the 10,000 cap gone, one spike of 0.45 BTC at R = 5 pays from about 900 victims of 49,999 sat (under (a), from about 159 victims of 283,657 at the worst p_min), against 4,500 before.
```
(and in line 214, **(phrase)** `-or 4,500 of 10,000 sat.` `+or, with the 10,000 cap gone (NO-REFUSALS.md), about 900 of 49,999 sat (D-norefuse-14 (b)), or about 159 at the worst p_min (283,657, under (a)).`)

1.5, the coinless loss (line 221) **(phrase)**:
```diff
-The payment is already counted in `UNPROTECTED_MAX`.
+The payment is counted in E_rel (`channel.md` L6) and disclosed; one per channel at a time (C2).
```

4.4, the list of what stays depending on the market (line 386):
```diff
-- trimmed payments, as in Lightning (`UNPROTECTED_MAX`).
+- trimmed payments, as in Lightning (the dust budget, D_trim ≤ `UNPROTECTED_MAX`).
```

4.5, row C1:
```diff
-| **C1. A small-payment floor** p_min (9.1 item 5); below it a payment counts toward `UNPROTECTED_MAX` (L6) | Beyond the budget: in 2024–2026, payments below about 1,400 sat … | **Yes** |
+| **C1. A small-payment floor** p_min (9.1 item 5): the line the join screen discloses and backing aims at. Below it a released payment is counted in E_rel (L6) | Nothing under NO-REFUSALS.md D-norefuse-14 (a), (c), (d); under (b), if chosen, an unlifted payment from 50,000 up to p_min, failed back within minutes (owner, 2026-12-21: A8 against A9) | **Yes, as disclosure** |
```

4.5, row C3:
```diff
-| **C3. A no-tower cap.** Without acknowledgements from two counting towers, release only within `UNPROTECTED_MAX` | Larger payments for a member with no tower, unless its watcher is always on (a desktop) | **Yes** |
+| **C3. One tower is enough, with a cap; towers down.** Release on one counting tower's acknowledgement of blob and seal; the second is sought. A payment above 49,999 waits up to T_tw (10 minutes) for the second; without it, it is released counted in E_rel as tower-dependent (NO-REFUSALS.md 4.3a, Q1 (a), the owner's choice). With **no** counting acknowledgement, wait T_tw, then fail back (NO-REFUSALS.md 4.3 (b), D-norefuse-4); with a declared always-on watcher or own tower, release instead, one at a time, each payment below 50,000 that L9 allows, counted in E_rel as device-dependent. Takes effect only with the gates of NO-REFUSALS.md's Precondition | Payments while **both** towers are down for 10 minutes, unless a watcher or own tower is declared | **Yes** |
```

4.5, the second condition (line 408) **(phrase)**: `-two counting towers' signed acknowledgements` `+one counting tower's signed acknowledgements of blob and seal (two sought; NO-REFUSALS.md 4.3a)`, and `-Release while either is missing (fail closed)` `+Release with no counting acknowledgement (the towers-down rule, C3) or no estimate (D-norefuse-8)`.

4.5, "Spreading" row:
```diff
-| Spreading (one release at a time, MPP counted by hash) | Parallel releases | Kept |
+| Spreading (one release at a time per channel; a payment hash split over channels released as one release, its below-level parts counted together, NO-REFUSALS.md 2.4) | Parallel releases | Kept |
```

4.6, reading (line 430):
```diff
-- "Unprotected" means counted toward `UNPROTECTED_MAX`, so the member receives it only within that budget.
+- "Unprotected" means counted in E_rel when released: received, shown, and at stake if the host waits for a stretch (NO-REFUSALS.md 2.4).
```

5.1, the broadcast rule (line 448, review B H-1):
```diff
-So the tower, or watcher, broadcasts the **highest rung that has matured**, and when a node refuses one (too low a fee, or not a valid replacement), it waits and tries the next matured rung.
+So **below the relay floor** the tower, or watcher, skips to the first matured rung a node accepts. **Above it**, it first broadcasts the **lowest matured rung whose rate is at or above its clearing estimate**; then, after every block in which the broadcast rung is not mined, the next matured rung, whatever the estimate, up to the highest matured; backed or coin rungs, on the same schedule, only after the coinless top has gone 2 blocks unmined (NO-REFUSALS.md 3.2, G-1 to G-6; 3.2a: a climb on the estimate alone would let a censoring miner keep the payment for a low rung's fee).
```
and the last bullet of 5.1 **(phrase)**: `-broadcasting each next rung as it matures, while the previous one is unconfirmed` `+broadcasting the next matured rung after every block in which the previous one was not mined, whatever the estimate (G-1, the climb on non-inclusion)`.

Section 0, the two attacks, and 1.4, timelock bribery (lines 32–34, 123; round 5, LT-07) **(phrases)**:
```diff
-It would have to hold every block above the member's top rung for the second half of D
+It would have to hold every block above the member's top rung for the second half of D, which the climb on non-inclusion puts on offer from block D/2 + 1 at the latest (NO-REFUSALS.md G-1, 3.2a)
-A miner would have to give up an in-band fee of about p.
+A miner would have to give up an in-band fee of about p, because every block that leaves a rung out moves the claim up a rung (NO-REFUSALS.md G-1).
-During the top-rung half of D the claim pays about p.
+During the top-rung half of D the claim pays about p: towers and the watcher climb on non-inclusion, not on the fee estimate, so a censor cannot hold the claim on a low rung (NO-REFUSALS.md 3.2a).
```

5.1, the schedule (line 449) **(phrase)**: `-and the claim holds its top rate for at least the second half of D = 144.` `+and the claim holds its top rate for at least the second half of D = 144, since the broadcaster climbs after every block that leaves its rung out (NO-REFUSALS.md G-1).`

Section 11, item 5 (line 898):
```diff
-5. **On miners** not censoring a claim that pays up to the payment's value for D/2 blocks. Lightning assumes the same.
+5. **On miners** not censoring a claim that pays up to the payment's value for D/2 blocks; the broadcaster climbs whenever a rung goes unmined, so excluding the claim costs more than the payment, and a censor can at most make the member burn it to miners (NO-REFUSALS.md 3.2a). Lightning assumes the same.
```

6.1 step 2, the own route's window (line 145; moved here from #361, the triage's LT-06) **(phrase)**: `` -the tip is before `go_on_chain_by(h)` `` `` +the tip is at or before `go_on_chain_by(h)` ``.

The wording rule (lines 17, 542, 621, 885; round 5, LT-29) **(phrases)**:
```diff
-They also showed that it leaves the member trusting three things:
+They also showed that it leaves the member depending on three things:
-The member cannot detect a host behind another name; that is the trust left in its choice of towers.
+The member cannot detect a host behind another name; that residual is tower-dependent: capped, disclosed (NO-REFUSALS.md 4.3a, D-norefuse-25).
-| Today, R = 0.1, coinless | none against an attacker | everything is trusted (rescuelimit) |
+| Today, R = 0.1, coinless | none against an attacker | everything depends on the host's good behaviour (rescuelimit) |
-## 11. Trust, restated plainly
+## 11. What the member depends on, restated plainly
```

6.1 step 2, the release conditions (review A M6, D-norefuse-17):
```diff
-   - **the channel is quiet**: nothing pending in either direction, every earlier commitment of both sides revoked; by waiting, or by BOLT 2's quiescence (`stfu`);
+   - **the channel is quiet**: no update in flight in either direction, every earlier commitment of both sides revoked; by waiting, or by BOLT 2's quiescence (`stfu`). Payments already irrevocably committed may be pending, outgoing ones included;
-   - p ≥ p_min, or p fits in L6;
+   - (no condition on p's size below p_min: below its protection level the payment is counted in E_rel, `channel.md` L6; under NO-REFUSALS.md D-norefuse-14 (b) only, if chosen, the band of 2.5); a trimmed payment only while the dust budget allows it (L6);
```

6.1 step 4 (lines 514, 516; review A R1-H2, review B R1-H2):
```diff
-   - Wait for **signed acknowledgements of the blob from at least two counting towers** (`watchtower.md` 5, 7.2).
+   - Send the blob to every counting tower (at least two are configured) and wait for **the first counting tower's signed acknowledgement of the blob** (`watchtower.md` 5, 7.2). The others are sought, not awaited; each receives blob and seal as soon as it answers (NO-REFUSALS.md 4.3a).
-   - If two acknowledgements do not arrive, nothing has leaked. The member does not release, retries until the **release deadline**, and then fails the payment back. Fail closed, at no cost: this is the check revcsb R-M1 asked for, made free by the seal.
+   - If no counting acknowledgement arrives, nothing has leaked. The member does not release and retries for T_tw (10 minutes); then the towers-down rule applies (C3, NO-REFUSALS.md 4.3). Nothing is released before one counting tower holds the blob: the check revcsb R-M1 asked for, made free by the seal.
```

6.1 step 5 (line 519):
```diff
-   - When two counting towers acknowledge the seal, go on.
+   - When a counting tower that holds the blob acknowledges the seal, go on (NO-REFUSALS.md 4.3a).
```
6.1 step 5, third bullet (line 520):
```diff
-   - If one seal acknowledgement is missing (a tower died between its blob and its seal), send the fulfil anyway, since nothing is gained by holding a secret that may have leaked. The payment counts toward `UNPROTECTED_MAX` until a second counting tower holds both blob and seal. The member retries at every wake, or gives blob and seal to a third tower. If the budget is full, this is an accepted, counted overrun, shown to the person, not a refusal (revcsb R-M1).
+   - If no seal acknowledgement arrives (the only tower that held the blob died between its blob and its seal), send the fulfil anyway, since nothing is gained by holding a secret that may have leaked. The payment counts in E_rel, flagged device-dependent, until a counting tower holds both blob and seal. The member retries at every wake, or gives blob and seal to the other or a third tower. Shown to the person, never a refusal (revcsb R-M1). A payment whose blob and seal one counting tower holds is not in E_rel on that account; it is shown "held by one tower" until a second holds them (NO-REFUSALS.md 4.3a).
```
6.2, who can read the secret (lines 530, 531) **(phrases)**:
```diff
-after two counting towers hold the sealed blob
+after at least one counting tower holds the sealed blob
-or before two towers hold the blob, would let a host-run tower release for the member with no honest copy in place
+or before a counting tower holds the blob, would let a host-run tower release for the member with no honest copy in place. With one counting tower of two, the seal still closes the "too early" hazard, but an honest copy exists only if that tower's declared independence is true; that residual is tower-dependent, capped and disclosed (NO-REFUSALS.md 4.3a, 6.2 re-derived)
```

6.1 step 7:
```diff
-7. **Settle** as BOLT 2: the host's revocation of n. The claim blob for n is then harmless: against a revoked n the penalty blob takes everything anyway. The member may replace it with that penalty blob.
+7. **Settle** as BOLT 2: the host's revocation of n. The member MUST replace the claim blob for n with n's penalty blob at every tower holding it, before or with the claim blob for n + 1; a tower holding n's revocation never broadcasts rungs for n (NO-REFUSALS.md G-4).
```

6.5, "How many" (line 542) **(phrase)**:
```diff
-At least two counting towers of different operators (`watchtower.md` 7.1, 7.2) acknowledge before release.
+At least two counting towers of different operators (`watchtower.md` 7.1, 7.2) are configured; the first counting acknowledgement releases, and the others are sought until each holds blob and seal (NO-REFUSALS.md 4.3a).
```
6.5, the rule:
```diff
-- **The rule.** With fewer than two counting acknowledgements the member releases only within `UNPROTECTED_MAX` (C3), unless the person has declared an always-on watcher.
+- **The rule.** One counting acknowledgement of blob and seal releases a payment of 49,999 or less; a larger one waits up to T_tw for a second, then is released counted in E_rel as tower-dependent (C3; NO-REFUSALS.md 4.3a, Q1 (a)). With **none**, the member waits T_tw (10 minutes), then fails back (C3), unless the person has declared an always-on watcher or own tower: then it releases one at a time each payment below 50,000 that L9 allows, counted in E_rel as device-dependent.
```
and 6.5 "What must happen" **(phrase)**: `-It then broadcasts the highest rung that has matured.` `+It then broadcasts the lowest matured rung that clears (5.1, G-1).`

8, the table row for `channel.md` (line 564):
```diff
-| `channel.md` 5.1, 7.3, 11.1 | The host's HTLC-timeout input nSequence D. New release checks: L11, the claim blob acknowledged by two counting towers, or C3; L12, p ≥ p_min, or L6. L7 replaced. 11.1: the claim blob at release |
+| `channel.md` 5.1, 7.3, 11.1 | The host's HTLC-timeout input nSequence D. New release checks: L11, the claim blob and seal acknowledged by one counting tower (two sought), or C3; L12, below the protection level E_rel (never refused, except under NO-REFUSALS.md D-norefuse-14 (b) if chosen). L6 split (dust budget, send cap, E_rel); L7 replaced. 11.1: the claim blob at release |
```

8, the protection table (line 623) **(phrase)**:
```diff
-| below p_min: `UNPROTECTED_MAX`; a burn up to p − 330 …
+| below the protection level: one payment per channel at a time (E_rel, below B, NO-REFUSALS.md 2.5); a burn up to p − 330 …
```

9.1 item 5, last bullet:
```diff
-   - A payment below p_min is not refused: it counts toward L6's `UNPROTECTED_MAX`.
+   - A payment below p_min is never refused or failed back for its size (under NO-REFUSALS.md D-norefuse-14 (b) only, if the owner chooses it, the band of its 2.5): when released it is E_rel (L6), shown, and alerted (NO-REFUSALS.md 2.4, 2.8). Backing aims at p_min's top rate (X_target), within the person's cap: min(p, 50,000, ½ of the balance) by default (NO-REFUSALS.md 3.1).
```

9.1 item 6:
```diff
-   The estimate is the **maximum** over at least two such servers, and over the last 6 blocks the wallet has seen. If any of these is unknown, the estimate is unknown, and the member does not release (fail closed).
+   The estimate is the **maximum** over at least two such servers, and over the last 6 blocks the wallet has seen. If any of these is unknown, the estimate is unknown: p_min is then max(the last p_min, 150,000, the row) (4.6; #355 3.3), the own route is closed, and the release goes ahead (D-norefuse-8).
```

9.1 item 9 (line 685) **(phrase)**:
```diff
-`UNPROTECTED_MAX` stays for trimmed payments, payments below p_min, releases without towers, and backups (L5).
+`UNPROTECTED_MAX` stays as the dust budget and send cap (L6) and for backups (L5); payments below p_min and releases without towers are E_rel (NO-REFUSALS.md 2.4).
```

9.3: CS-14 (line 714), CS-16, CS-17, CS-19, CS-24 (line 727):
```diff
-   - A ninth release while the first is unsettled is refused (C2).
+   - A ninth payment while the first is unsettled is committed and waits (C2); it is released once the first settles.
-6. **CS-16, no towers.** With one counting acknowledgement, a release above `UNPROTECTED_MAX` is refused (simulator).
-7. **CS-17, the estimate fails closed.** With one server down or run by the host, release is refused (unit).
-9. **CS-19, small payments.** A payment below p_min counts toward L6 and is refused when L6 is full (simulator).
+6. **CS-16, towers.** With one counting acknowledgement of blob and seal, a payment of 49,999 or less is released at once and not counted in E_rel on that account; a larger one waits T_tw for the second, then is released counted in E_rel as tower-dependent (Q1 (a)); with none, the release waits 10 minutes, then is failed back, or, with a declared watcher or own tower, a payment below 50,000 that L9 allows is released and counted in E_rel as device-dependent (simulator; HH-17f, HH-17k).
+7. **CS-17, the estimate unknown.** With one server down or run by the host, p_min is max(last, 150,000, row) and the release goes ahead (unit; HH-13e).
+9. **CS-19, small payments.** A payment below p_min is accepted and released whatever E_rel held on other channels (under D-norefuse-14 (b), if chosen, one from 50,000 up only when lifted); a second on the same channel waits until the first settles (simulator; HH-17a).
-14. **CS-24, the seal** (revcsb R-M1): a tower that knows n's txid cannot open the blob before the seal; with one counting tower down before the blob acknowledgements, the payment is failed back and nothing leaked; with one down after its blob acknowledgement, the payment counts in `UNPROTECTED_MAX` until a second tower holds the seal.
+14. **CS-24, the seal** (revcsb R-M1): a tower that knows n's txid cannot open the blob before the seal; with one counting tower down before the blob acknowledgements, the payment is released on the other's acknowledgement of blob and seal, not counted in E_rel on that account, and shown "held by one tower"; with both down before them, nothing leaked and the towers-down rule applies (C3); with one down after its blob acknowledgement and the other holding blob and seal, the release goes ahead, not in E_rel on that account; with no tower holding the seal, the payment counts in E_rel, flagged device-dependent, until one does (NO-REFUSALS.md 4.3a; HH-17f).
```

9.6 (lines 760, 767) and 10 (line 842), **(phrases)**:
```diff
-Below p_min it counts in `UNPROTECTED_MAX` as before.
+Below p_min it is E_rel when released (NO-REFUSALS.md 2.4).
-All of it is inside `UNPROTECTED_MAX`, which already counts these payments.
+Each is E_rel when released: one per channel at a time, below B (NO-REFUSALS.md 2.5).
-and counts in `UNPROTECTED_MAX` (fails today: refused)
+and is counted in E_rel (fails today: refused)
```

Decisions D-claimsafe-4, -5, -7, -14, -17, -18, -24 (lines 915, 916, 918, 925, 929, 930, 935), **(phrases; D-claimsafe-18 whole, review B R2-M1)**:
```diff
-this draft's two tower acknowledgements, D checked, p ≥ p_min or within L6, the estimate known   (D-claimsafe-4)
+this draft's one counting tower's acknowledgement of blob and seal (two sought, NO-REFUSALS.md 4.3a), D checked, no condition on p's size (E_rel; under NO-REFUSALS.md D-norefuse-14 (b), if chosen, the band), the estimate known or p_min at its fallback (D-norefuse-8)
-lost in the 4.2 stretches within UNPROTECTED_MAX            (D-claimsafe-5)
+lost in the 4.2 stretches, one per channel at a time (E_rel, NO-REFUSALS.md)
-keep UNPROTECTED_MAX for trimmed, below-p_min and no-tower payments and backups   (D-claimsafe-7)
+keep UNPROTECTED_MAX as the dust budget and send cap and for backups; below-p_min and no-tower payments are E_rel (NO-REFUSALS.md)
-below p_min the payment counts in UNPROTECTED_MAX; C3 for fewer than two tower acknowledgements   (D-claimsafe-14)
+below p_min the payment is E_rel when released, its line per D-norefuse-14's option; one counting acknowledgement releases, C3 for none (NO-REFUSALS.md 4.3a, 4.3)
-a held small payment is lost only in a natural stretch the host waits for, within UNPROTECTED_MAX   (D-claimsafe-17)
+a held small payment is lost only in a natural stretch the host waits for, one per channel at a time (E_rel)
-- **D-claimsafe-18** `[OPTIONS] The hand-off order when a tower is down (revcsb R-M1) — options: send the readable blob and count the release from the ladder (draft 2); check the towers first with a dummy blob; seal the blob and send the seal after two acknowledgements — choice: seal. Before the seal nothing leaks, so a missing acknowledgement costs nothing; a missing seal acknowledgement is an accepted, counted overrun of UNPROTECTED_MAX — revisit if the tower protocol cannot carry a second message cheaply.`
+- **D-claimsafe-18** `[OPTIONS] The hand-off order when a tower is down (revcsb R-M1) — options: send the readable blob and count the release from the ladder (draft 2); check the towers first with a dummy blob; seal the blob and send the seal to each tower that acknowledged the blob, releasing on the first counting acknowledgement of the seal (two sought, NO-REFUSALS.md 4.3a) — choice: seal. Before the seal nothing leaks, so a missing acknowledgement costs nothing; one tower holding blob and seal is enough; with no seal acknowledgement at all the payment is in E_rel, device-dependent, until a counting tower holds blob and seal — revisit if the tower protocol cannot carry a second message cheaply.`
-and every such payment is inside UNPROTECTED_MAX   (D-claimsafe-24)
+and every such payment is E_rel, one per channel at a time, below B
```

6.7, the message table (lines 592, 597), the rejected alternative (line 600; review A R3 nit) and 9.2 item 2 (line 665) **(phrases)**:
```diff
-ladder, sealed blob, two acknowledgements, seal
+ladder, sealed blob, one counting acknowledgement (two sought), seal
-| Release abandoned (fewer than two blob acknowledgements)
+| Release abandoned (no counting blob acknowledgement, and the towers-down rule fails it back)
-costs a ladder and two acknowledgements per update
+costs a ladder and one counting acknowledgement (two sought) per update
-acknowledged by two counting towers, and held by the locked watcher
+acknowledged by one counting tower (two sought), and held by the locked watcher
```

Section 11, "Still depends on something", item 2:
```diff
-2. **On the market, for small payments only.** Below the floor p_min, a host that waits for a natural fee stretch can keep the payment. These count in `UNPROTECTED_MAX`, as trimmed payments do.
+2. **On the market, for small payments only.** Below the floor p_min, a host that waits for a natural fee stretch can keep the payment: an economic floor, capped at one payment per channel at a time (C2) and below B (NO-REFUSALS.md 2.5), disclosed at join. Balance backing (on by default, at most the payment) and the coin reserve (opt-in) raise that payment toward p_min's protection.
```

### 8.2 `spec/channel.md`

2.x, the member's reserve (line 135): unchanged (it concerns the balance before a copy, L5, kept).

1.2, the term:
```diff
-| `UNPROTECTED_MAX` | 1% of the channel, at most 10,000 sat (`exit.md` 5.8, 7.6, CH-20) |
+| `UNPROTECTED_MAX` | 1% of the channel, at most 10,000 sat (`exit.md` 5.8, 7.6, CH-20). It bounds exactly two things: (1) the send cap, D_trim + U_unecon (L6): the member sends no payment, and releases no trimmed incoming one, beyond it; (2) the balance before any counting copy has acknowledged a write (L5): with a copy configured a release beyond it waits (L9); with none configured an incoming payment that would take balance plus pending incoming beyond it is refused at commit, the only refusal it keeps. It is not a budget for incoming payments below their protection level (E_rel) |
+| E_rel | The released, unsettled untrimmed incoming payment below its protection level (top rate below p_min's, or released with no counting tower holding its blob and seal): at most one per channel (C2), below the line B of NO-REFUSALS.md 2.5 (p_min, or 50,000 under its D-norefuse-14 (b) if chosen). Counted, shown and alerted; separate from `UNPROTECTED_MAX` |
```

7.3, L5:
```diff
-| L5 | Until a counting copy has acknowledged a write for this channel, balance + pending incoming ≤ `UNPROTECTED_MAX` | CH-20 (a) | **Refuse** at commit (CH-20 (a): the wallet "refuses"); at release as L2 (revcha L-2, 2026-12-08) |
+| L5 | Until a counting copy has acknowledged a write for this channel: with a copy configured, balance after the release ≤ `UNPROTECTED_MAX`; with none configured, balance + pending incoming ≤ `UNPROTECTED_MAX` | CH-20 (a) | Copy configured: **wait** at release (L9), then the towers-down rule (NO-REFUSALS.md 4.3). None configured: **refuse** at commit, as before (NO-REFUSALS.md 2.6) |
```

7.3, L6:
```diff
-| L6 | **One budget for unprotected value**, on each commitment: (a) trimmed pending payments, incoming and outgoing, (b) untrimmed pending payments below `htlc_safe`, and (c) L7's payments, together ≤ `UNPROTECTED_MAX`. The member also MUST NOT send an `update_add_htlc` that would exceed it | CH-25 (iv); BOLT's dust exposure | Refuse |
+| L6 | **Unprotected value, three figures.** D_trim, the dust budget (trimmed only, as BOLT 2): trimmed outgoing pending payments and the released trimmed incoming one. U_unecon: untrimmed outgoing pending payments below `htlc_safe`. D_trim + U_unecon ≤ `UNPROTECTED_MAX`: the member MUST NOT send an `update_add_htlc` that would exceed it, and releases a trimmed incoming payment only while it would not. E_rel (1.2). E_ch = D_trim + U_unecon + E_rel is shown to the person | CH-25 (iv); BOLT 2's dust exposure (trimmed only) | **Outgoing: not sent. Incoming: committed; a trimmed one's release waits; E_rel counted, never refused** |
```

7.3, L7:
```diff
-| L7 | Incoming payments whose claim needs the member's own HTLC-success count toward L6 and are shown "not protected on chain" (a) … (b) … | CH-6, CH-25, P-1 | Refuse (at commit); fail back (at release, when the estimate has risen or the package check lapsed since) |
+| L7 | Replaced by the claim ladder (CLAIM-SAFETY 5.1). A payment whose claim is below its protection level is E_rel (L6), shown "protected by its own value" | CH-25, P-1 | Counted; never refused |
```

New rows (from #310, as amended here):
```diff
+| L11 | Before release: the claim blob and seal acknowledged by **one** counting tower; every other configured counting tower is sent them as soon as it answers; a payment above 49,999 waits up to T_tw for a second, then is counted in E_rel as tower-dependent (NO-REFUSALS.md 4.3a, Q1 (a)) | CLAIM-SAFETY 6.1 | Wait for the first acknowledgement; with none for T_tw, the towers-down rule (NO-REFUSALS.md 4.3) |
+| L12 | Below the protection level: E_rel, counted, never refused. **Per NO-REFUSALS.md D-norefuse-14 (the spec pass keeps the owner's option):** under (a), (c), (d), nothing more; under (b), an unbacked payment from 50,000 up to its protection level is released only when backing or the coin reserve lifts it, else failed back within 10 minutes | CLAIM-SAFETY 9.1 item 5 | Counted; under (b) the band as stated |
```

4.6, trimming:
```diff
-Between `htlc_min` and `htlc_safe` it is untrimmed but unprotected, and counts toward the budget of 7.3 L6.
+Between `htlc_min` and `htlc_safe` it is untrimmed but unprotected: an outgoing one counts in U_unecon (7.3 L6); an incoming one, once released, is E_rel.
-A payment below it is trimmed and counts toward L6 (a);
+A payment below it is trimmed and counts in the dust budget D_trim (L6): outgoing while pending; incoming once released (at most one, C2), its release waiting while the budget lacks room;
```

15, D9:
```diff
-| D9 | BOLT 3 trimming | Payments trimmed below `htlc_min` …, with shorter ladders for small payments and one `UNPROTECTED_MAX` budget for what no output enforces | …
+| D9 | BOLT 3 trimming; BOLT 2's dust exposure | Payments trimmed below `htlc_min` …, with shorter ladders for small payments; a dust budget of `UNPROTECTED_MAX` counting trimmed payments only (outgoing, and the released incoming one), plus the member's uneconomic sends under the same send cap | Lightning fails a committed trimmed HTLC above its dust limit; here an incoming one is never failed for it: its release waits, and only one is released at a time | …
```

7.3 rationale:
```diff
-L6 and L7 payments the member could not claim on chain
+L6 the dust budget and the member's own sends it could not claim on chain; E_rel the one released payment below its protection level, counted and disclosed, never refused at commit (owner, 2026-12-21)
```

19, SIM-CH-8 (line 815):
```diff
-| SIM-CH-8 | CH-12 / L9: a payment above `UNPROTECTED_MAX`, tower slow to acknowledge | No secret released until the acknowledgement; below the cap no wait |
+| SIM-CH-8 | CH-12 / L9: a payment that takes the balance above `UNPROTECTED_MAX`, tower slow to acknowledge | No secret released until the acknowledgement; below the cap no wait; no acknowledgement for T_tw: the towers-down rule (NO-REFUSALS.md 4.3) |
```

19, SIM-CH-15, the whole row (review A M2, review B M-5: the refusal clause changes, and the revoked-state bound gains the trimmed incoming payments of D-norefuse-21 (review A R2-L2); every other assertion is kept):
```diff
-| SIM-CH-15 | Payments at `htlc_min` − 1, `htlc_min`, `htlc_safe` − 1 and `htlc_safe`, with the budget L6 one sat from full | Trimmed or unprotected ones counted toward L6 and the one that overflows it refused; every rung kept leaves ≥ 330 sat; a revoked state then costs the member at most `UNPROTECTED_MAX` (`watchtower.md` WT-T25, WT-T26). Under the ladder profile the same at `htlc_min` = `htlc_safe` computed at `penalty_rate`: no payment is untrimmed but unprotected |
+| SIM-CH-15 | Payments at `htlc_min` − 1, `htlc_min`, `htlc_safe` − 1 and `htlc_safe`, outgoing and incoming, with the send cap L6 one sat from full | Trimmed or unprotected ones counted in L6; the outgoing one that overflows it not sent; the incoming ones committed, the trimmed one's release waiting until the cap has room, the others released in turn and counted in E_rel while unsettled; every rung kept leaves ≥ 330 sat; a revoked state then costs the member, against its balance before, at most `UNPROTECTED_MAX` plus (`htlc_min` − 1) for each trimmed incoming payment committed in that state and settled afterwards (NO-REFUSALS.md D-norefuse-21; `watchtower.md` WT-T25 and its variant, WT-T26). Under the ladder profile the same at `htlc_min` = `htlc_safe` computed at `penalty_rate`: no payment is untrimmed but unprotected |
```

### 8.3 `spec/exit.md`

CH-20 (a):
```diff
-the member's wallet refuses an incoming payment, or a fee change, that would make its balance in that channel plus its pending incoming payments exceed `UNPROTECTED_MAX`
+with a counting copy configured, the member's wallet releases no incoming payment, and accepts no fee change, that would make its balance in that channel exceed `UNPROTECTED_MAX`, and such a payment is committed and waits (`channel.md` L5, L9; NO-REFUSALS.md 4.3); with none configured, it refuses an incoming payment, or a fee change, that would make its balance plus its pending incoming payments exceed it
```

CH-25 (iv):
```diff
-(iv) **One budget for unprotected value:** on each commitment, the sum of (a) its trimmed pending payments, incoming and outgoing, (b) its untrimmed but unprotected pending payments, and (c) P-1's coinless payments counted below, MUST stay at or below `UNPROTECTED_MAX`. The member's wallet (reader) MUST refuse an `update_add_htlc` and MUST NOT send one that would exceed it; the host (writer) MUST NOT offer one. So value no output can enforce is bounded by `UNPROTECTED_MAX` per channel, as option C promises
+(iv) **Unprotected value:** on each commitment, the dust budget (trimmed outgoing pending payments and the released trimmed incoming one) plus the member's untrimmed outgoing pending payments below `htlc_safe` MUST stay at or below `UNPROTECTED_MAX`. The member MUST NOT send an `update_add_htlc` that would exceed it, and MUST NOT release a trimmed incoming payment that would; it does not refuse an incoming `update_add_htlc` for it. Incoming payments below their protection level are counted (E_rel, one released at a time per channel, `channel.md` L6). So dust and the member's own uneconomic sends are bounded by `UNPROTECTED_MAX` per channel; E_rel is a separate, disclosed figure, one payment per channel (NO-REFUSALS.md 2.4); and option C's promise (`safety-rule.md`), the balance before a counting copy, is L5's, unchanged
```

5.4 and P-1 (lines 210, 304, 939, 990, 998, 1815, 193, 275), **(phrases)**:
```diff
-otherwise the claim counts toward `UNPROTECTED_MAX`                                          (:210)
+otherwise the claim counts as unprotected (an incoming payment: E_rel, `channel.md` L6)
-a claim whose share cannot evict an occupant counts toward `UNPROTECTED_MAX`                  (:304)
+a claim whose share cannot evict an occupant counts as unprotected (E_rel)
-3. a member **with no coin** keeps P-1's cap: its released-but-unremoved payments count toward `UNPROTECTED_MAX` (`channel.md` 7.3 L6, L7 (a)). The cap is permanent, not a stop-gap: a coinless member can confirm a claim only at the anchor-only rate.   (:939)
+3. a member **with no coin** has its released-but-unremoved payments below their protection level counted in E_rel (`channel.md` 7.3 L6): one per channel at a time, below B (NO-REFUSALS.md 2.5). This is permanent, not a stop-gap: a coinless member can confirm a claim only at the anchor-only rate.
-A member's claim without such a coin counts toward `UNPROTECTED_MAX` like a coinless one (5.1 item 3), and the wallet says so. Under open point 48's default cap every released claim counts toward `UNPROTECTED_MAX` anyway.   (:990)
+A member's claim without such a coin counts as unprotected like a coinless one (5.1 item 3: E_rel), and the wallet says so. Under open point 48's default cap every released claim counts as unprotected anyway.
-- **Respect the cap.** Above open point 48's cap a claim counts toward `UNPROTECTED_MAX`; the wallet says so.   (:998)
+- **Respect the cap.** Above open point 48's cap a claim counts as unprotected (E_rel); the wallet says so.
-such payments are capped (`UNPROTECTED_MAX`, 1% of the channel, at most 10,000 sat) and shown as "not protected on chain". The cap is permanent for coinless members (S2-D3, S2-D15). Under option C the cap is one budget with trimmed and unprotected payment outputs (CH-25 (iv)).   (:1815)
+such payments are counted (E_rel, one per channel at a time, below B) and shown as "protected by its own value". This is permanent for coinless members (S2-D3, S2-D15). The dust budget and the send cap stay `UNPROTECTED_MAX` (CH-25 (iv)).
-outside that range, and every coinless or locked member's claim, inside `UNPROTECTED_MAX`   (:193)
+outside that range, and every coinless or locked member's claim, counted as unprotected (E_rel)
-under (a) the ceiling for released incoming payments falls to it   (:275)
+under (a) released incoming claims above it count as unprotected (E_rel), never refused
```

Open point 48 (line 2167) **(phrase)**:
```diff
-Claims above the cap, claims below A5_min, and every coinless or locked member's claim count toward `UNPROTECTED_MAX`; today's 10,000-sat ceiling is unchanged, so under (a) a payment between that ceiling's room and A5_min is refused, the product cost of failing closed (D-cyclefix-17).
+Claims above the cap, claims below A5_min, and every coinless or locked member's claim count as unprotected (E_rel); under (a) a payment between today's 10,000-sat ceiling and A5_min is accepted and, released, counted in E_rel, one per channel at a time, below B (NO-REFUSALS.md; owner, 2026-12-21).
```

The assumptions table (line 1120; review B R2-L1) **(phrase)**:
```diff
-a coin in the wallet; the payment cap `UNPROTECTED_MAX`
+a coin in the wallet; the send cap `UNPROTECTED_MAX` (dust and the member's own uneconomic sends) and, for an incoming payment below its protection level, E_rel: counted and disclosed, one per channel at a time (NO-REFUSALS.md 2.4)
```

D-cyclefix-4 (line 325; review B R2-L1) **(phrases)**:
```diff
-options: rely on UNPROTECTED_MAX;
+options: count them as unprotected (an incoming payment: E_rel, `channel.md` L6);
-count such claims as lost to cycling at about 2,000 sat, inside UNPROTECTED_MAX
+count such claims as lost to cycling at about 2,000 sat, counted as unprotected (E_rel: one per channel at a time, below B, NO-REFUSALS.md 2.4)
-UNPROTECTED_MAX is a loss budget, not a bound on the attack's cost (revcycb L-3). The cap is not in code yet
+E_rel is a disclosed exposure, not a loss budget and not a bound on the attack's cost (revcycb L-3); `UNPROTECTED_MAX` stays only the send cap and L5 (NO-REFUSALS.md 2.4). The E_rel counting is not in code yet
```
(the rest of the line, "It is already required by 5.1 item 3, and must be built before channels carry payments", stays, with "It" now the E_rel counting).

### 8.4 `spec/safety-rule.md`

Option C (line 632):
```diff
-the wallet keeps each channel's balance plus pending incoming payments at or below `UNPROTECTED_MAX` until such a copy has acknowledged a write;
+the wallet keeps each channel's balance at or below `UNPROTECTED_MAX` until such a copy has acknowledged a write: with a copy configured it commits incoming payments and waits to release them (`exit.md` CH-20 (a)); with none configured it refuses those that would take balance plus pending incoming above it;
```

Replacement cycling, the pin (line 713):
```diff
-  - the keyless-anchor pin on a claim below A5_min (…): such a claim counts toward `UNPROTECTED_MAX`.
+  - the keyless-anchor pin on a claim below A5_min (…): such a claim counts as unprotected (an incoming payment: E_rel, `channel.md` L6), never refused.
```

### 8.5 `spec/watchtower.md`

`no_live_tower` (line 402): unchanged in substance; one sentence added:
```diff
+  While both counting towers fail to answer for T_tw, the wallet applies the towers-down rule (NO-REFUSALS.md 4.3) to held incoming payments; the hold of CH-20 (b) itself is kept.
```

WT-T12 (line 575):
```diff
-- **WT-T12 (CH-20 (a)).** With no counting copy, an incoming payment that would take balance plus pending incoming payments to `UNPROTECTED_MAX` + 1 sat is refused. The balance stays at its value before the payment, to the satoshi, and the payer's HTLC fails back with its full amount.
+- **WT-T12 (CH-20 (a)).** With no counting copy configured, an incoming payment that would take balance plus pending incoming payments to `UNPROTECTED_MAX` + 1 sat is refused. With a copy configured that has not yet acknowledged, the same payment is committed and not released until the copy acknowledges; with no acknowledgement for T_tw it is failed back (L9 holds it). In each case the balance stays at its value before the payment, to the satoshi, until a release, and a failed payment returns its full amount to the payer.
```

WT-T25 (line 591):
```diff
-- **WT-T25.** With trimmed and unprotected pending payments, incoming and outgoing, summing to exactly `UNPROTECTED_MAX`, one more payment of 1 sat above `htlc_min` but below `htlc_safe` is refused by the member's wallet, and a host offering it has the update refused. The host then force-closes with a revoked state: the member's loss, against its balance before, is at most `UNPROTECTED_MAX`, to the satoshi.
+- **WT-T25.** With the dust budget and the member's uneconomic sends summing to exactly `UNPROTECTED_MAX`, one more outgoing payment of 1 sat above `htlc_min` but below `htlc_safe` is not sent by the member's wallet; an incoming trimmed payment is committed and not released while the budget lacks room; an incoming one of 1 sat above `htlc_min` but below `htlc_safe` is committed and released, counted in E_rel. The host then force-closes with a revoked state: the member's loss, against its balance before, is at most `UNPROTECTED_MAX`, to the satoshi. **Variant** (review A R1-L2): the same, plus four incoming trimmed payments of `htlc_min` − 1 committed in that state and settled one at a time afterwards: the loss is at most `UNPROTECTED_MAX` + 4 × (`htlc_min` − 1), to the satoshi (NO-REFUSALS.md 2.4, D-norefuse-21), and the host's output goes to the penalty.
```

The small-payments decision (line 532) **(phrase)**: `-and coinless-uncovered payments, refused beyond it` `+for the member's sends, sends refused beyond it; incoming payments counted, never refused (NO-REFUSALS.md)`.

### 8.6 `CLAIM-FLOOR.md` (#355): the floor becomes disclosure and backing target

Title:
```diff
-# Claim safety: the protected floor scales with D, the factory's life and the member's backing
+# Claim safety: the protected floor scales with D, the factory's life and the member's backing (a line disclosed and aimed at; a refusal only under NO-REFUSALS.md D-norefuse-14 (b), if chosen)
```

2.4:
```diff
-- **Counted, and the budget is full: refused.** At commit the member refuses the update; at release (the floor rose, or backing was voided or no longer covered, since commit) it fails the payment back and never sends the secret.
-
-As #347 3.3 notes, a single payment between `UNPROTECTED_MAX` (at most 10,000 sat) and p_min is therefore always refused. That is the price of the floor, and the join screen says so (section 4).
+- **p < p_min: accepted, and when released, E_rel** (NO-REFUSALS.md 2.4): shown and alerted, never refused at commit. Per NO-REFUSALS.md D-norefuse-14: under (a), (c), (d), nothing more; under (b), an unbacked payment from 50,000 up to p_min is released only when backing or the coin reserve lifts it to p_min's top rate, else failed back within 10 minutes. A floor that rose, or backing voided, since commit only re-counts it.
+- **Backing target.** Backing aims at the top rate of a p_min payment: X_target(p) = ⌈210 × (p_min − 330)/152⌉ − (p − 330), within the person's cap (default min(p, 50,000, ½ of the balance); NO-REFUSALS.md 3.1).
```

3, looking up T (A1b; NO-REFUSALS.md 2.5a; **per D-norefuse-22, the owner's choice (Q3)**: this diff is round 5's recommended 67,000; with the option 50,000 the row reads "33-day row, 50,000 sat (misses 1.87% / 2.37%, above #310's 1.64%: a trade, not a match)"; with 78,000 the line is unchanged except for how T is read) **(phrase)**:
```diff
-a 30 + 3-day factory (the designer's standard shape, T ≥ 33 days) uses the **60-day row, 78,000 sat**
+a 30 + 3-day factory (the designer's standard shape: 30 active days plus 3 dying days) uses a **33-day row, 67,000 sat**, the lowest static floor whose misses (0.92% / 2.37%) are within #310's (1.64% / 2.37%) (NO-REFUSALS.md 2.5a); the row is read from the active plus dying period, not from the time to E, so LH-1's later E does not move it; from 34 days the next row up
```

4, the join screen: the owner's line is replaced by NO-REFUSALS.md 2.7. The detail line "a single payment from N + 1 up to X sats is refused" is removed (under (b) replaced by 2.7's band line).

7, D-claimfloor-7: **withdrawn**. The host is not told the floor and MUST NOT fail a payment for being below any member floor (D-norefuse-9).

### 8.7 `CLAIM-WAYOUT.md` (#347), `payment.md` and `terms.md`

- D-wayout-1: choice (c) "opt-in" becomes **on by default, X = min(p, 50,000, ½ of the balance)** (k = 1, X_abs = 50,000, share ½), consent once at join echoing the cap; "to the floor" (k ≤ 4) an opt-in (D-norefuse-5). 4.3 "When it burns": add the guard G-1 to G-6 (NO-REFUSALS.md 3.2).
- D-wayout-2 (the wallet coin): kept as an opt-in; sized as NO-REFUSALS.md 5.3; a payment it lifts to p_min's top rate counts as protected.
- D-wayout-9 (strict mode): **kept, opt-in, off by default** (owner; D-norefuse-10); it also releases only on two counting acknowledgements (6.3).
- Section 6, detection row S12 (review B R2-M1, R2-L1):
```diff
-| S12 | Fewer than two tower acknowledgements of the sealed blob, or of the seal | Tower down or refusing | Wallet | Certain | Always | Tower status; the release counts in `UNPROTECTED_MAX` (#310 6.1) |
+| S12 | No counting tower's acknowledgement of the sealed blob, or of the seal (towers down); or one of the two counting towers not answering | Tower down or refusing | Wallet | Certain | Always | None answering: `towers_down` after T_tw and the towers-down rule (NO-REFUSALS.md 4.3); a payment released with no seal acknowledgement is E_rel, device-dependent (#310 6.1 step 5). One of two not answering: shown in the towers' status and as "held by one tower" on the payment; the release goes ahead for 49,999 or less, a larger payment waits up to T_tw for the second, then is counted in E_rel as tower-dependent; `one_tower` alert and amber Home after 6 hours (NO-REFUSALS.md 4.3a, 2.8) |
```
- `payment.md` PM-3: the invoice's receivable room is capped by capacity (L2, L2a, L4) and by L5 when no copy is configured (2.6); never by `UNPROTECTED_MAX` otherwise. Per D-norefuse-14: under (a), (c), (d), nothing more; under (b), at 49,999 for a single payment while the band exists and nothing covers it.
- `payment.md` 9 (line 192): unchanged ("every earlier host commitment revoked" is the quiet condition D-norefuse-17 keeps).
- `terms.md` 4.6, terms 74 and 76: the join screen shows a `payment_min_sat` above `htlc_min`, and a `payment_max_sat` (200,000 in production builds, R48), plainly (D-norefuse-11).

### 8.8 Other documents the spec pass rewrites or banners (round 5; LT-07, LT-23, LT-27, LT-28, LT-31)

Each gets the change, or a banner "superseded on this point by NO-REFUSALS.md <section>", in the spec pass or the small docs PR that follows it:
- **The ceiling** (2.5b): `CLAIM-FUTURE.md` 0 ("owner framing", line 16), 1.2 (lines 39, 70); `KNOWLEDGE-BASE.md` 9a ("Capped", line 303); `THREAT-MODEL-2.md` HH-7f (line 448) re-baselined to 2.5b.
- **"Two towers required"** (4.3a): `CLAIM-SAFETY.md` 0, 6.1, 6.4, C3, L11 (diffed in 8.1); `KNOWLEDGE-BASE.md` 9a (line 297); `CLAIM-WAYOUT.md` 7 item 1 and line 453; `TOWER-FEE.md` 2.1 (line 167); `CLAIM-FLOOR.md` 2.4. `THREAT-MODEL-2.md` HH-15a/d/f (lines 509–513) re-baselined, so that `nr-two-acks` can be killed.
- **The broadcast rule** (3.2a): `CLAIM-WAYOUT.md` S6 and package item 4 ("re-push the highest matured rung", line 437); `THREAT-MODEL-2.md` GP-4 and HH-12's top-fee assertions; `TOWER-FEE.md`'s tower duties.
- **Backing on by default** (3.1): `TOWER-FEE.md` lines 35, 176; `CLAIM-WAYOUT.md` lines 48, 63, 266, 299, 481 (D-wayout-1 (c)); D-wayout-5 and `CLAIM-FLOOR.md` 2.2 item 5.
- **Refusals still described as current**: `CLAIM-FLOOR.md` lines 77–79, 112 and 2.4; `CLAIM-FUTURE.md` lines 66, 326; `CLAIM-WAYOUT.md` line 366 and 3.3; `KNOWLEDGE-BASE.md` line 298.
- **The wording rule**: `CLAIM-WAYOUT.md` lines 130, 214, 246, 254, 453, 488 ("speed depends on participating pools; no funds at risk" for accelerators); `TOWER-FEE.md` line 391; `KNOWLEDGE-BASE.md` line 302 ("enforced" for tower broadcasts becomes "tower-dependent: capped, disclosed").
- **`R-RECONCILE.md` line 28** (2.9) and its joining-fee recovery for 1.0 (D-norefuse-26).

---

## 9. Later: the host-funded allowance (B2) as a host badge

**Not built for the first milestone** (owner, D-norefuse-pkg). Kept here for the record of what it would do, so the later spec pass starts from it.

#356 3.1: on the host's commitment a covered payment's output holds p + 330 + F; the host pre-signs every rung; F pays only the part of the fee the payment cannot. F = ⌈177 × (p_min − 330)/152⌉ − (p − 330), capped by the term A_max: 55,950 sat at p = 2,220 and 38,170 at p = 20,000, for the 50,000 floor. A covered newcomer's first payment would be as protected as a p_min payment (5.6% / 7.1%) [M, round 0]. It would be shown as a **host badge** ("this host pays the claim fee for your first payments").

What it leaves on the host: a member that mines or colludes with a pool can collect up to F + 330 per seat and factory (56,280 sat at the 50,000 floor); honest closes in a stretch cost the host F's part of the claim (680 sat at 10 sat/vB to 42,110 at 200 for p = 2,220); capital S × F(`htlc_min`) per channel [#356 3.3, 3.4a].

When built: per payment, backing first if it covers X_target; otherwise B2 if offered and a slot is free; otherwise uncovered and counted, never refused (R44, R45). B2 is decided at commit (F sits in the output); backing at release (3.5). Not combined in one claim (B2's 2-of-2 leaf would need host signatures over `to_remote`). D-norefuse-6 is withdrawn until then.

---

## 10. Decisions

- **D-norefuse-1** `[CRITICAL] Accept every incoming payment (owner, 2026-12-21; D-norefuse-pkg) — position: #310 C1, channel.md L6/L7 and #355 2.4 refuse what the floor and the budget cannot cover; Lightning's dust limit refuses trimmed HTLCs only — options: (a) keep the refusals; (b) like Lightning: fail trimmed payments above a dust budget, accept untrimmed uneconomic ones; (c) accept every payment, trimmed included, bounded by one release at a time (C2), a trimmed one's release waiting for dust-budget room — choice: (c), the owner's. An unreleased payment is the payer's money, so accepting costs nothing until release — revisit if signet shows hosts withholding small payments.`
- **D-norefuse-2** `[CRITICAL] The per-incident take, true figures (review A H1, R1-M3; review B L-3, R1-M1; round 5: one place, 2.5b) — in short: one payment of up to 200,000 per channel (the largest the channel accepts), about 142,000 (141,993) the most any stretch since 2017 could take, plus UNPROTECTED_MAX; k times for k channels with the host; the whole worst case per channel 268,876 with LH-1 by default, 368,876 without (2.5b) — position: round 0 stated 49,999; p_min keeps #310's market term and #355's rows — the figures, per channel and incident: one payment plus the send cap (10,000). Below its protection level, below the line B: p_min − 1 if uncapped (49,999 for ≤ 30 days on a calm day, 73.5% of days since 2017; 77,999 in 31–90-day factories under #355's rows; 125,273 at the market term's p90 and 283,657 at its worst day since 2017; 2024–2026: 121,017 / 154,153 on the named fetch; at least 149,999 with no fee history), or 49,999 under D-norefuse-14 (b). Under every option, a payment at or above its level lost whole in the floor's miss (1.64% to 3.96% of windows since 2017), but only in a stretch above its own top rate: a stretch at L takes payments below 330 + 152 × L, at most 141,993 since 2017; payment_max_sat (200,000 in production builds) only above 1,313 sat/vB, never seen. The ceiling is the same under every option; how often more than 49,999 is at stake is not (D-norefuse-14). Times the channels a host withholds on at once — choice: none here; the figures feed D-norefuse-14 — revisit with the owner.`
- **D-norefuse-3** `[CRITICAL] L5 (review B M-7, review A L3) — position: CH-20 (a) refuses at commit before any counting copy — options: keep the refusal; wait at release always (round 0: a 7.7-hour hold when no copy can come); wait only when a copy is configured, refuse at commit when none is; (round 5) with none configured, commit and fail back after T_tw (no refusal at commit, a refusal in effect) — choice: the third, tentatively, put to the owner against A8 (round 5: it is a refusal by UNPROTECTED_MAX, which the owner's text forbids; the alternative only delays it). Production builds keep the refusal and the invoice cap until the tower client ships (a build state, ended by the tower offered at join, SL2-B7) — revisit when SL2-B7 lands, and with the owner.`
- **D-norefuse-4** `[CRITICAL] Towers down (review B M-2, M-7, R1-H2; review A M3, R1-H2) — position: no counting tower acknowledges (one of two is enough, D-norefuse-23, so both must fail) and no other copy answers; L9's wait kept — options: (a) wait, fail back at h − A (about 7.7 h; nothing exposed); (b) wait T_tw = 10 minutes, then fail back (nothing exposed, quick); (c) wait T_tw, then release one at a time each payment below 50,000 that L9 allows, device-dependent, counted and alerted; fail back the rest — choice (round 5, changed): (b) by default; (c) only with a declared always-on watcher or own tower, tentatively. Round 4 chose (c) for everyone; the critics showed it is targetable (the late release tells the host), limited by L9 to UNPROTECTED_MAX less the balance, per channel, and blocked from settling by LH-1, so for the default member it adds an exposure the host can aim at for little received; (b) is a refusal in effect while both towers are down, for the owner to weigh against A8 — revisit with signet tower uptime.`
- **D-norefuse-5** `[OPTIONS] Backing's default cap and guard (owner: on by default, min(payment, 50,000, a share of the balance); review A M1, R1-M1; review B H-1) — options for the share s: ¼ (one incident spends at most a quarter; backing helps only from a balance of about 1.53 × p); ½ (at most half; helps from about 0.76 × p; #347's option (d), LND's convention); the whole balance (round 1; helps from 0.38 × p, can spend all of a small balance) — choice: ½, tentatively: in the owner's example it costs one payment against the whole balance (the second at 9.3% / 19.9% instead of 6.0% / 13.9%) and equals it from the third, while capping one incident at half the balance and keeping half spendable while a withheld release locks backing. k = 1 (never more than the payment), X_abs = 50,000; to the floor (k ≤ 4) and the share as the backing-cap opt-in; the guard G-1 to G-6. Bound: 0 of the balance whenever a coinless rung clears and blocks include it; against a censor that leaves the claim out, up to X (round 5, 3.2a); otherwise at most min(X, 315L − (p − 330)) — revisit after #347 4.3 item 8's regtests and HH-17c.`
- **D-norefuse-6** `[OPTIONS] How backing, B2 and counting compose — withdrawn for the first milestone: B2 is later, a host badge, not built in (owner, D-norefuse-pkg; review A H2, review B M-4); section 9 keeps the rule for later — revisit at B2's spec pass.`
- **D-norefuse-7** `[DEVIATION] The exposure accounting (review A M4, review B M-4) — position: the target says a dust budget counting only trimmed payments, as Lightning — options: round 0 (U_out with untrimmed sends, no incoming budget); D_trim trimmed only (out, and the released incoming one) + U_unecon (the member's untrimmed sends below htlc_safe) under one send cap + E_rel shown — choice: the latter. Deviations from Lightning, both stricter or equal: U_unecon stays under the send cap (Lightning does not count it), so no bound is loosened; an incoming trimmed payment is never failed for the budget, its release waits instead. The revoked-state bound rises by up to 4 × (htlc_min − 1): D-norefuse-21 — revisit if quiescence is redefined.`
- **D-norefuse-8** `[OPTIONS] The fee estimate unknown at release (#310 9.1 item 6, CE-5, CS-17) — options: fail closed (no release: a refusal); release with p_min = max(last, 150,000, row) (#355 3.3) and the own route closed — choice: the latter, within D-norefuse-14's bound — revisit if the estimate gains another use at release.`
- **D-norefuse-9** `[OPTIONS] The announced floor (#355 D-claimfloor-7) — options: keep it (the host fails below-floor payments at once: a refusal by proxy); keep it as information only; withdraw it — choice: withdraw. The host MUST NOT fail a payment for being below a member's floor — revisit at B2's spec pass.`
- **D-norefuse-10** `[OPTIONS] Strict mode (#347 D-wayout-9; review A H3, review B M-4) — position: round 0 dropped it; the owner keeps it as an advanced opt-in — options: drop; opt-in, off by default — choice: opt-in, off by default: refuse at commit what would be E_rel at release, and every payment while both towers are down, and release only on two counting acknowledgements. A refusal the person chose is not the floor's — revisit with signet data on who turns it on.`
- **D-norefuse-11** `[UNCLEAR] The host's own payment_min_sat and payment_max_sat (terms 74 and 76; R22, R46, R48) — position: a host may refuse small or large forwards by its own terms; production builds fix payment_max_sat at 200,000 — options: forbid values above htlc_min; allow and disclose; allow silently — choice: allow and disclose at join, in plain words — revisit if hosts use it to bring the floor back.`
- **D-norefuse-12** `[UNCLEAR] C2's wait is estimated, not measured (review A M6, review B Nit-2) — position: τ ≈ 2 tower round trips + 2 host round trips (the quiet step included) + 3 journal syncs: 0.5 to 1.4 s on clearnet, 2 to 6.2 s over Tor, a lower bound — options: accept for the proposal; measure first — choice: accept for the proposal; HH-17e asserts an absolute bound (10 s clearnet, 30 s Tor for the fourth of a burst) and records τ — revisit with signet figures, or if 4τ approaches hold_max_s.`
- **D-norefuse-13** `[UNCLEAR] The alerts payment_at_risk, towers_down and (round 5) one_tower — position: no spec has them — options: new attention codes; fold into payment_unsettled and no_live_tower — choice: new codes (they fire on different conditions; one_tower after 6 hours of one tower's silence) — revisit at the screens review.`
- **D-norefuse-14** `[CRITICAL] [OPTIONS] A8 against A9: the owner chooses (review A H1, R1-H1, R1-M3; review B R1-H1, R1-M1; round 5: the recommendation is now (a) with the 33-day row at 67,000 (D-norefuse-22) and (d2); then A9's 49,999 holds only in factories of up to 30 days on calm days, and the standard factory's calm-day line is 66,999; (c2), the 50,000 row, is an option; the text below is round 4's, kept for the figures) — position: A8 "no refusals" and A9 "one incident up to 49,999" cannot both hold wherever p_min is above 50,000 (31–90-day factories under #355's rows, every day; the market term, 26.5% of days since 2017 and 16.1% in 2024–2026; no fee history); under every option the floor's miss leaves one protected payment per channel at stake, up to what the stretch can take (141,993 since 2017; 200,000 only above 1,313 sat/vB), so 49,999 is never the whole worst case; the ceiling is the same under every option, the frequency of more than 49,999 at stake is not — options: (a) no cap: accept up to p_min − 1, the line shown live (2.5's table); (b) cap 49,999: a payment from 50,000 up to its protection level that backing or the coin reserve does not lift is failed back within 10 minutes; a balance does not avoid it unless backing covers that payment: at 78,000, 50,000–57,637 refused whatever the balance, 57,638–77,999 unless the balance ≥ 2 × (107,638 − p); at the market p90, 50,000–122,949 whatever the balance; with no history, all of 50,000–149,999; a coin of 57,638 / 122,950 / 157,111 lifts the band; (c) keep the floor at 50,000 by factory life (≤ 30 days to E: about 10% more rotations) or A1b's 33-day row (D-norefuse-22), or D = 288 (not available until #354's cap change and I-2); (d) backing sized for the band (k ≈ 1.15 for band payments, so the balance may pay 15% more than the payment, and X above X_abs = 50,000, up to 57,638) or the coin reserve offered at join — the trade: (b) confines more than 49,999 at stake to the floor's miss (60 days 2.16% / 0%, 90 days 3.96% / 0%, since 2017 / 2024–2026), while (a) allows it whenever a band payment is withheld into a stretch above its own top rate, from 326.8 sat/vB (a 50,000-sat payment: 33 days 7.55% / 6.23% against (b)'s 1.87% / 2.37%, 60 days 12.04% / 10.47%, 90 days 16.61% / 13.77%); in the standard factory with the 33-day row the two are equal only on calm days: all of the difference falls on market-term days (26.7% / 16.6% of days), when a 50,000-sat payment that (a) accepts and (b) would fail back is at stake in 25.1% / 35.4% of windows — recommendation, not a choice, its cost first: under (b) with the 33-day row nothing is refused on calm days, and on high-fee days payments from 50,000 up to that day's floor are failed back unless backed; under (a) they are accepted and at stake in about 25% to 35% of those windows, so more than 49,999 is at stake about four times as often since 2017 (2.6 times in 2024–2026) in the standard factory. (a) with (c2) and (d2): A8 whole; every payment (a) accepts above 49,999 is no more exposed than the 49,999-sat payment every option accepts, though more than 49,999 is at stake more often than under (b) in every factory, the standard one included (33 days: 7.55% against 1.87% since 2017, 6.23% against 2.37% in 2024–2026), and in 31–90-day factories every day; (b) buys that frequency with refusals of real payments every day in those factories; with the 33-day row the standard factory's calm-day line is 49,999, so A9 holds there as stated; the hard line is available without refusals through the reserve, and refusals through strict mode. If the owner prefers the hard line: (b) with (c2) and (d2) — revisit with the owner now, and with signet data on how often the band is hit.`
- **D-norefuse-15** `[OPTIONS] A stalled channel (review B M-1) — position: a host that withholds stops the channel by itself (BOLT 2: no later payment becomes irrevocably committed); round 0 held already-committed payments until h − A and kept issuing invoices — options: as round 0; fail back the held payments and stop invoices and route hints for the channel once the drop's grace has passed; fail back at the first missed revocation — choice: at the drop's grace (3 blocks, 30 minutes, a failed reestablish), which an honest crashed host survives — revisit with signet reconnect data.`
- **D-norefuse-16** `[OPTIONS] C2's scope (review A L1, review B M-6) — options: per channel; per member; per payment hash across channels — choice: per channel, and per payment hash across channels for split payments (all parts of a hash one release; their below-level parts counted together under B). Per member would let one stalled channel block every other channel until E, a hidden refusal. The milestone's host-combined MPP is the measure marked MT-71, replaced by local multipath with the per-hash rule in the real 1.0 — revisit at the multipath spec pass.`
- **D-norefuse-17** `[UNCLEAR] "Quiet" at release (review A M6) — position: #310 6.1 step 2 says "nothing pending in either direction", which read literally lets one long-held outgoing payment stall every release until h − A — options: the literal reading; no update in flight, pending committed payments allowed — choice: the latter (diff in 8.1). CN-R1's ordering must hold when a pending outgoing payment resolves during a release: HH-17i and a CS-21/22-style case test it before the spec pass — revisit if that walkthrough finds a case CN-R1 does not order.`
- **D-norefuse-18** `[OPTIONS] The coin reserve (owner: advanced opt-in; review A M5, review B M-6) — options: live CPFP only; pre-signed coin rungs; both — choice: both: pre-signed coin rungs (210 vB, under G-1 to G-6, sealed to counting towers only, once two hold the coinless ladder; the coin part capped at k_c × p, D-norefuse-28) count as protection and lift a payment out of E_rel; a live CPFP (about 320.5 vB package) is offered online and never counted. Suggested size 66,734 sat (50,000 floor), 105,418 (78,000); one coin per channel releasing at once — revisit with signet package-relay tests.`
- **D-norefuse-19** `[UNCLEAR] The penalty file's 4,096 entries (R53) — position: when full, the channel stops receiving for good, unannounced — options: warn and rotate before it fills; raise the limit; leave — choice: flag only; out of this note's scope (a capacity limit, not the floor) — revisit at the channel-rotation spec pass.`
- **D-norefuse-20** `[UNCLEAR] L3's four slots under C2 (review A M6) — position: C2 holds the four slots about 4τ in a burst, so a fifth payment in that time is failed by the host for capacity — options: keep 4; raise L3 — choice: keep 4, disclosed; HH-17e measures how often — revisit with signet burst data.`
- **D-norefuse-21** `[DEVIATION] The revoked-state bound with unreleased trimmed incoming payments (review A R1-L2) — position: the old L6 (a) counted trimmed incoming payments at commit, so a revoked state never held more than UNPROTECTED_MAX of trimmed value; now up to four committed, unreleased ones (L3) can sit in a state beside the send cap — options: (i) state the bound as UNPROTECTED_MAX + 4 × (htlc_min − 1), 18,876 sat, with WT-T25's variant; (ii) fail back, after commit, trimmed incoming payments beyond the dust budget, as Lightning does (a dust refusal, against A8); (iii) refuse them at commit (a refusal) — choice: (i), tentatively: at most 8,876 more, dust only, and the host forfeits its whole output to the penalty to cause it — revisit if htlc_min rises.`
- **D-norefuse-22** `[DEVIATION] [OPTIONS] A1b: the floor of the standard 30 + 3-day factory (round 5: the recommendation changes to 67,000, the match, as the triage of both critics recommends; 50,000 is now an option, a trade at 1.87% of windows missed since 2017 against #310's 1.64%; 78,000, the owner's tentative A1b, matches with a wider band; the row is read from the active plus dying period, 33 days, not the time to E, so LH-1's later E, about 34.4 days, does not move it to the 60-day row; this reading is a [DEVIATION] from #355 3's T to E; the text below is round 4's, kept for the figures) (owner: 78,000, "think about what is optimal here and make sure we match"; review A R1-M2, review B R1-M2) — position: #355 D-claimfloor-4 rounds 33 days up to the 60-day row, 78,000; in this model the floor protects nothing by itself, it labels, sets the backing target and the reserve, and under D-norefuse-14 (b) refuses — options, for 33 days (misses since 2017 / 2024–2026; #310 accepted 1.64% / 2.37%): 50,000 with margin 2 (1.87% / 2.37%; no band on calm days; reserve 66,734); 50,000 with margin 3 (1.81% / 0; p_min above 50,000 on 42% of days since 2017 instead of 27%); 61,000 (1.81% / 2.37%); 67,000 (0.92% / 2.37%); 78,000 (0.92% / 0; band 50,000–77,999, 50,000–57,637 refused whatever the balance under (b); reserve 105,418); 134,000 (0 / 0; no backing reaches it) — one test for every row (misses per 30 days within #310's in both series): at 33 days 50,000 with margin 2 fails it (1.70% per 30 days since 2017); 67,000 is the lowest static floor that passes, and 50,000 with margin 4 passes (1.78% / 0; p_min above 50,000 on 43.7% of days) — choice: a 33-day row of 50,000 at margin 2, tentatively, as a trade and not a match: 0.95 points more misses since 2017 than 67,000 (equal in 2024–2026), for no band on calm days, A9's 49,999 on calm days in the standard factory, no newcomer refused there under (b) and a reserve of 66,734 instead of 90,220; the match options are 67,000 and 50,000 at margin 4. For 34–90 days 78,000 stays the default; 67,000 and 50,000 at margin 4 (3.17% / 0 for 60 days, 4.89% / 0 for 90) pass the test, offered as options (thin evidence) — stands or falls with the owner's answer to D-norefuse-14 (c2) — revisit when #355's rows are refreshed on a finer grid.`
- **D-norefuse-23** `[OPTIONS] How many tower acknowledgements release (round 5: superseded for payments above 49,999 by D-norefuse-24; the residual is tower-dependent, not device-dependent) (owner's package: "two towers from day one, one of the two is enough"; review A R1-H2, review B R1-H2) — position: #310 and round 1 required two counting acknowledgements, so one tower down failed back protected payments of 50,000 or more and flagged smaller ones device-dependent — options: two (#310); one, the second sought (the package); one, then two for payments above a size — choice: one, the package's: release on the first counting acknowledgement of blob and seal; the towers-down rule only with none; two only in strict mode. Residual: while one tower holds a released payment, it is lost only if the host closes, that tower does not broadcast, and the phone is offline for D blocks; one payment per channel, until the second tower takes it or the payment settles; shown "held by one tower" — revisit with signet tower uptime and the share of releases made on one acknowledgement.`

- **D-norefuse-24** `[CRITICAL] [OPTIONS] The one-of-two residual: cap and alert (round 5; critic A H2, review B H2, the triage's LT-08; owner question Q1) — position: release on the first counting acknowledgement (the owner's package) leaves a released payment of any size, up to 200,000, resting on one tower whose independence is declared, not verifiable, with no alert and a green screen; the weaker both-down case was capped at 49,999 — options: (a) above 49,999 wait up to T_tw for the second tower, then release counted in E_rel as tower-dependent, payment_at_risk at once, one_tower and amber Home after 6 hours of silence, a third tower tried; (a′) as (a), but wait to the release deadline and fail back (a hard cap, a refusal while a tower is down); (b) no cap, the alert and the join disclosure only; (c) two acknowledgements always (refusals of protected payments return) — choice: (a), tentatively, for the owner: no refusal, the size that rests on one tower without a wait is capped at the owner's 49,999, and what rests on one tower above it is counted, disclosed and alerted — revisit with the owner (Q1), and with signet data on how often a release waits for the second tower.`
- **D-norefuse-25** `[CRITICAL] Tower independence is declared, not verifiable (critic A H2; the triage's LT-08) — position: a counting tower is one not run by the host's operator by declaration (watchtower.md 7.2); a host behind another name is undetectable (CLAIM-SAFETY.md 6.5) — options: accept and disclose; name the default pair (two distinct operators, neither a listed host, #348, Q6) and never count as two any towers sharing an operator with each other or with the host; require the person's own tower — choice: the second, with the disclosure at join (2.7) and HH-17k; the person who wants it closed runs their own tower — revisit when #348 names the default pair.`
- **D-norefuse-26** `[DEVIATION] Automatic spends of member money (round 5; critic A H8, M12; review B M5; the triage's LT-12, LT-13; owner question Q5) — position: backing on by default (the owner's package) and towers broadcasting backed or coin rungs spend member money above the ordinary fee with no per-payment button; the owner's Q10 refinement: standing consents re-confirm on material term changes and expire, absolute fee caps on automatic spends; Q7 (c): more than the ordinary fee only when the person chooses, by a button; the designer: the host pays for the client's exit [1242/1:393]; owner decisions row 76: whoever has the economic interest pays — options: (a) a standing consent with absolute caps (X_abs, k_c), re-confirmed when p_min's row, the share, the cap, k, k_c or the host changes and at least yearly, lapsing otherwise for new releases; towers broadcast backed or coin rungs only under it and end payout holds only on a member order confirmed with the amount (#348); (b) backing only by a button, per payment; and, in both, drop R-RECONCILE.md's joining-fee recovery for 1.0 and keep the host-funded allowance (B2) on the roadmap — choice: (a), tentatively, for the owner to re-confirm: the owner decided backing on by default; this records how far it departs from Q10 and Q7 (c) — revisit with the owner (Q5).`
- **D-norefuse-27** `[UNCLEAR] A backup folder as a counting copy (critic A M5; the triage's LT-25) — position: round 4 counted a folder as a counting copy, and Home showed green with a folder only, but a folder cannot broadcast a ladder — options: a folder counts for everything; for L5 and L9 only; not at all — choice: L5 and L9 only; the towers-down rule and its cap apply whenever no tower holds blob and seal; green needs the towers Q1 requires, else amber "one tower" or "folder only" — revisit at the screens review.`
- **D-norefuse-28** `[OPTIONS] The coin reserve's cap (critic A M3; the triage's LT-14) — position: an uncapped coin rung can spend about the whole 66,734-sat coin to lift a 2,220-sat payment, and a disguised tower could burn it — options for the coin part's cap k_c × p (and the coin): k_c = 1; 4; unlimited (the whole coin) — choice: k_c = 4 by default, the whole coin as the person's choice with a consent that says "can spend up to the whole coin for one payment"; coin and backed rungs sent only once two counting towers hold the coinless ladder (G-5); a row in 7.2 — revisit after HH-17h's regtest.`
- **D-norefuse-29** `[DEVIATION] The climb on non-inclusion (round 5; review B H1, critic A M2; the triage's LT-07) — position: round 4's G-1 climbed only when the fee estimate was above the rung in the mempool, which let a host that mines or pays pools keep a payment of any size up to 200,000 for about 62,000 sat of forgone low-rung fees — options: climb on the estimate (round 4); climb after every block that leaves the rung out, whatever the estimate (N = 1), backed and coin rungs on the same schedule after the coinless top has gone 2 blocks unmined; jump to the highest matured rung at once (#310's rule: burns needlessly in a calm market) — choice: N = 1 on non-inclusion, the first broadcast still the lowest rung that clears. It restores #310's bound (excluding the top for the second half of D costs at least 72 × (p − 330)); the cost is that a censor holding every block can make the member burn up to p − 330 plus X to miners, disclosed. Labelled [DEVIATION] only from round 4's text; it restores the owner-accepted bound of #310 — revisit with HH-17j, and if signet shows honest rungs missing blocks often.`

The numbers taken: the hostile case **HH-17** and the switch **P6y** (`git grep` on main and every open branch, 2026-12-21: neither used outside this PR). The decision prefix **D-norefuse** is this PR's; D-norefuse-14 to -20 are new in round 1, D-norefuse-21 to -23 in round 2, D-norefuse-24 to -29 in round 5 (HH-17j, HH-17k and the alert name `one_tower` are this PR's; `git grep` on main and every open branch, 2026-12-21: none used elsewhere). No journal record code, field number, signer rule id or rule-registry id is taken.

## 11. What this note did not check, and reproducing

**Not checked:**
- Any regtest of HH-17.
- C2's release time τ on real phones (D-norefuse-12).
- The CPFP package on a live mempool, and package relay of a rung below a node's mempool minimum (D-norefuse-18).
- Backing's and the coin rungs' signer and safety-rule rows (#347 4.3 item 3).
- The end-date hold lengthening the host's window past E (#310 4.2, #355 D-claimfloor-10).
- Windows longer than 30 days in the five-payment example (the 60- and 90-day rows raise p_min to 78,000; the 20,000-sat payments' own exposure is set by their size and backing, 2.5a).
- The one-of-two release (4.3a) against measured tower uptime: its residual is reasoned, not measured.
- The A1b rows between 33 and 60 days (only 30, 33, 60 and 90 are computed) and floors between 61,000 and 67,000.
- CN-R1 with a pending outgoing payment resolving during a release (D-norefuse-17).
- (Round 5) The climb's figures in 3.2a are reasoned, not simulated: the partial-censor fee factor assumes rungs ×1.5 apart maturing every 2 blocks and independent blocks; HH-17j tests the rule, not the market.
- (Round 5) The floors recomputed without LH-1, with the end-date hold's p90 added to the horizon (2.9): not done; the floors and odds are stated as conditional on LH-1.
- (Round 5) The 2.5b sums use the rules' maxima (200,000; X_abs; the suggested reserve; `R-RECONCILE.md`'s G of up to 100,000), not measured outcomes.
- (Round 5) No code was read again for the Precondition's gates; their absence is the triage's verified finding at claim-build-1 `025fb31b` and claim-build-2 `4fb1fa44` (LT-01).

**Reproducing.**
- The fetches used (2.5, review B R1-L1): mempool.space's `/api/v1/mining/blocks/fee-rates/3y`, saved 2026-12-20, sha256 `fcd9d8750deda08a7f8c852ceeb6270ed2c7d833d8ccbecd080565746b7d1b51` (2,193 points); and `/all`, sha256 `d65c3cad487d7d9246e68a84077f9b7051da8d19544c816506f51b7c0a0285a3` (6,557 points). Review A of #355 and review A of this PR's re-check 2 saved copies with these fingerprints; other reviewers' copies differ (review B R2-L4). The script prints the first 16 hex digits of each and the span, so any output names its input. A fresh fetch of `3y` moves the 2024–2026 maxima of 2.5 by about 1% (review B's copies: 120,105 / 153,545 and 119,801 / 153,241); everything else checked is equal.
- Run `python3 -I tools/claimsafe/norefuse.py frall.json 1483228800 2017-2026` and `python3 -I tools/claimsafe/norefuse.py fr3y.json 1704067200 2024-2026`.
- Its output, in order: the fingerprint; the five-payment example by policy, the share of the balance included (3.1, 3.3); the stretch table, every row and column of 7.1 (the default's column at half of a 100,000 balance; 500 and 932 sat/vB included); the reference shares (10,000: 15.8% and 37.0%; 50,000: 5.6% and 7.1%, as #347 3.2); the worst case per incident (2.5; its D = 144, ≤ 30-day row reproduces #310 4.6's p90 125,274 and maximum 283,658 as p_min); P_prot per floor, exact (3.4); the backing guard (3.2); the outside coin (5.1, 5.3); **A1b**, the floor by factory length (2.5a), then its split by calm and market-term days (2.5, the A9 trade; round 4); **who option (b) refuses**, per floor and share (2.5).

---

## 12. Changes, round 5: the consolidated critic triage

Every finding of the triage assigned to this PR. No figure from `norefuse.py` changed and the script is unchanged; the new figures (3.2a, 2.5b) are arithmetic on cited constants, marked [R].

| Finding (triage; critics) | What changed | Where |
|---|---|---|
| LT-01 (a); a-H1, b-M8: the refusals removed with no code to make it safe | A hard precondition: no refusal is removed, and the balance gate is not lifted, until G1 (one unsettled payment at a time), G2 (the ladder signed and journaled at release), G3 (a tower acknowledgement of blob and seal before release), G4 (the release budget counts the candidate) and G5 (the climb) are in code and tested in that build; each with its spec rows and tests; until then main's refusal rules stay; HH-17 `expected-red` until then | Precondition, 2.1, 7.3 |
| LT-07; b-H1, a-M2: the climb on the estimate lets a censoring miner keep a payment | G-1 climbs one rung after every block that leaves the rung out (N = 1), whatever the estimate; backed and coin rungs on the same schedule after 2 unmined blocks at the coinless top; G-6 subsumed; 3.2a shows the cost to a censor (at least 72 × (p − 330)) and to the member (up to p − 330 plus X burned, about 1.1 × the first rung against a 30% censor); diffs for `CLAIM-SAFETY.md` lines 32–34, 123, 448–449, 898; HH-17j, `nr-estimate-climb` | 0 item 6, 3.2, 3.2a, 7.3, 8.1, D-norefuse-29 |
| LT-08; a-H2, b-H2: one of two towers, no cap, wrong name, no alert | Named tower-dependent (wording rule); Q1 to the owner, (a) recommended: above 49,999 wait up to 10 minutes for the second tower, then count in E_rel as tower-dependent; `one_tower` after 6 hours, amber Home, a third tower; join line; operators rule; `CLAIM-SAFETY.md` 6.2 re-derived; HH-17k and two mutants; independence [CRITICAL] | Wording rule, owner questions, 0 item 7, 2.4, 2.7, 2.8, 4.3a, 7.2, 8.1, D-norefuse-24, -25 |
| LT-23, LT-26; a-H5, b-M4, a-M6: the cap per incident | One place, 2.5b: one payment of up to 200,000 per channel, 141,993 the most since 2017, plus `UNPROTECTED_MAX`; per factory; the whole sum (268,876 with LH-1, 368,876 without; 424,294 with the reserve); the documents that must cite it (8.8); the owner's framing to change (Q3) | 0 item 3, 2.5b, 2.7, 7.2, 8.8, D-norefuse-2 |
| LT-19; b-M3, a-H7: 50,000 loosens #310's test; LH-1 moves E | Recommendation now 67,000, the match; 50,000 (a trade) and 78,000 (A1b) as options, honestly; the row read from active plus dying period, not time to E | 0 items 4–5, 2.5, 2.5a, 8.6, D-norefuse-14, -22 |
| LT-09, LT-10; a-H3, a-H6, b-M6: LH-1 | Floors, odds and payout safety stated as assuming LH-1 (b) with D-lh1study-7; without it, what breaks; the join line until it ships | Header, 0 item 11, 2.7, 2.9 |
| LT-12, LT-13; a-H8, a-M12, b-M5: automatic spends | [DEVIATION] for the owner (Q5): re-confirm on term changes and yearly, absolute caps, towers only under the consent; who pays; consent text | Owner questions, 0 item 12, 2.7, 3.1, D-norefuse-26 |
| LT-29; a-M11, b-L1: "trust" | This note had none; diffs for `CLAIM-SAFETY.md` lines 17, 542, 621, 885; the other documents listed in 8.8 | 8.1, 8.8 |
| LT-14; a-M3: the coin reserve | Coin part capped at k_c × p ([OPTIONS], 4 by default); backed and coin rungs only once two towers hold the coinless ladder; 7.2 row | 3.2 G-5, 5.3, 7.2, D-norefuse-28 |
| LT-16; a-M1, a-L2: towers-down release | Default now (b); (c) only with a declared watcher or own tower; real limit `UNPROTECTED_MAX` less the balance, per channel, targetable; LH-1 interaction; D-norefuse-3 put to the owner against A8 | 0 item 7, 2.6, 2.9, 4.3, HH-17f, D-norefuse-3, -4 |
| LT-25; a-M5: a folder shown green | A folder counts for L5 and L9 only; [UNCLEAR] | 2.6, D-norefuse-27 |
| LT-20; a-L8: hostile members | D-lh1study-7 with LH-1, lower in-flight limits for new seats, GP-132 | 2.9 |
| LT-27, LT-28, LT-31, LT-22: other documents | Listed for the spec pass and the docs PR | 8.8 |
| LT-35; b-L7: "returned to the payer" | "Offered back to your host; the payer is refunded when your host fails it upstream or at its expiry" | 2.7, 4.2 |
| LT-34: the drop grace | About 50 minutes on average, with its parts | 4.2 |
| LT-06 (last item): `CLAIM-SAFETY.md` line 145 | "before" becomes "at or before" in this spec pass, not in #361 | 8.1 |

Not done here (other PRs, per the triage): the claim-gates code (LT-01 (b)–(d)), #354's fixes (LT-01 (e), LT-03 to LT-05), #361's rebase (LT-02, LT-36), the register rows (the coordinator), the UX strings (#353), #348's operators and quotas, #358's re-baseline. The register row for LT-22 (D-claimsafe-20 with the designer's "MUST drop" and 4.2's stall) is for the coordinator.

## 12a. Changes, round 4: review A's re-check 3

`norefuse.py` gains the A1b split (calm days, market-term days, all days, at Q = 50,000, margin 2); every other figure of its output is unchanged. Run on the two saved copies on this machine that reproduce the note's A1b figures (review A re-check 3), with fingerprints `2a23000262d17d40` (whole series) and `bfc9fdddb628392f` (3 years); the split's figures equal review A's table.

| Finding | What changed | Where |
|---|---|---|
| A R3-H1: the owner told (a) and (b) are equal in the standard factory | The ≤ 30-day and 33-day (c2) rows of the A9 trade table give (a)'s 7.06% / 5.65% and 7.55% / 6.23% of all windows against (b)'s 1.64% / 2.37% and 1.87% / 2.37%, all of the difference on market-term days (26.7% / 16.6% of days, a 50,000-sat payment at stake in 23.5% / 33.5% and 25.1% / 35.4% of their windows), equal only on calm days; "not computed" is gone. 0 item 3 adds the 33-day figures. 0 item 4 and D-norefuse-14 say "in every factory, the standard one included … and in 31–90-day factories every day". The recommendation stands, tentatively, and now opens with its cost in one sentence (0 item 4, 2.5, D-norefuse-14). The option table's (a) cell no longer says "equal to (b) there" | 0 items 3–4, 2.5, 10, 11, script |
| A nits | Sections renumbered (in round 4) for rounds 4 to 1; `CLAIM-SAFETY.md` line 600 diffed to one counting acknowledgement (two sought); "a stretch above 1,313 sat/vB"; 61,000 and margin 3 at 33 days "No, at the boundary (1.65 against 1.64 per 30 days)" | 2.4, 2.5a, 8.1, 12 |

## 12b. Changes, round 3: every finding of re-check 2

Every figure was re-run with `norefuse.py` on both fingerprinted series (`d65c3cad487d7d92`, `fcd9d8750deda08a`); the script is unchanged.

| Finding | What changed | Where |
|---|---|---|
| B R2-H1: the floor's miss described as taking "any payment up to 200,000"; reason 2 rests on it | The miss is a stretch above the floor's top rate; it takes only payments below 330 + 152 × L (at most 141,993 since 2017); `payment_max_sat` only above 1,313 sat/vB. Reason 2 replaced by the real trade: the same ceiling; (b) confines more than 49,999 at stake to the miss (60 days 2.16% / 0, 90 days 3.96% / 0), (a) allows it whenever a band payment is withheld into a stretch above 326.8 sat/vB (12.04% / 10.47%, 16.61% / 13.77%); equal on calm days in the standard factory with the 33-day row. In the option table's worst-at-stake column and a new A9 trade table; "less exposed" now "no more exposed"; the join screen says "one payment larger than X sats … 141,993" | 0 items 3–4, 2.4, 2.5, 2.7, 7.2, D-norefuse-2, -14 |
| A R2-M2: (a) compared only with a 49,999 payment | The A9 trade table compares (a) with (b) per factory length | 2.5, D-norefuse-14 |
| A R2-M1, B R2-L2: A1b's criterion picks 67,000 at 33 days; two tolerances | One test for every row; 50,000 (margin 2) at 33 days stated as not matching (1.87% against 1.64%); 67,000 the lowest static floor that matches, 50,000 at margin 4 the fee-adaptive one (also for 60 and 90 days); 50,000 kept as the recommendation, labelled a trade; the 8.6 diff marked the owner's choice | 0 item 5, 2.5a, 8.6, D-norefuse-22 |
| B R2-M1: one tower of two not carried everywhere | Diffs for CLAIM-SAFETY section 0 item 2 (line 21), CS-24 in full, D-claimsafe-4, D-claimsafe-18 in full, #347 S12; "unchanged" dropped in 2.8 | 2.8, 8.1, 8.7 |
| B R2-L1: three loss-budget uses of `UNPROTECTED_MAX` left | `exit.md` line 1120 and D-cyclefix-4 (line 325) diffed; S12 as above | 8.3, 8.7 |
| B R2-L3: (d1) breaks X_abs | Stated in the option table and D-norefuse-14 | 2.5, 10 |
| B R2-L4: which copies | The claim narrowed to the copies that carry the fingerprints | 0 marks, 2.5, 11 |
| A R2-L1, B nit: 200,000 is a build figure; B − 1 | "The largest payment the channel accepts, min(`payment_max_sat`, L4), 200,000 in production builds" | 0, 2.4, 2.5 |
| A R2-L2: revoked-state bound "unchanged" | D-norefuse-7 points to D-norefuse-21; SIM-CH-15 asserts the added (`htlc_min` − 1) per trimmed incoming payment | 8.2, D-norefuse-7 |
| A R2-L3: L9's ongoing use | Use 2 of the single definition is now "L5 at commit, L9 at release" | 2.4 |
| A nits; B nit on D-norefuse-22 | 0 item 4 names (d2); "a 78,000-sat one in 2.77%"; D-norefuse-22 stands or falls with D-norefuse-14 (c2). Not changed: 26.5% (2.5, one-day points) against 26.7% (2.5a, the script's A1b windowing) | 0, 2.5, 2.5a, 10 |

## 12c. Changes, round 2: every finding of both re-checks

| Finding | What changed | Where |
|---|---|---|
| A R1-H1, B R1-H1: D-norefuse-14 decided, not put to the owner; who (b) refuses understated; options missing | D-norefuse-14 is now [CRITICAL] [OPTIONS] with no choice recorded: (a) no cap, (b) cap with fail-back (who is refused, exactly, by floor and balance, script section 8), (c) floor at 50,000 by factory life, A1b's row or D, (d) backing or reserve sized for the band; a recommendation with reasons. NR-1, section 0, the join screen, HH-17a, the mutants and the C1, L12, 9.1 item 5, 2.4 (#355) and PM-3 diffs are written per option | 0, 2.1, 2.5, 2.7, 7.3, 8, 10 |
| A R1-H2, B R1-H2: two tower acknowledgements still required | One counting acknowledgement of blob and seal releases; the second is sought; towers-down only with none. C3, 4.5 line 408, 6.1 steps 4 and 5, 6.2, 6.5, 6.7, 9.2, CS-16, CS-24, D-claimsafe-14 and -18, L11, E_rel's definition and HH-17f changed; what one-of-two loses and its bound | 4.3a, 2.3, 2.4, 8.1, 8.2, D-norefuse-23 |
| A R1-M1: backing cap without the share of the balance | Default X = min(p, 50,000, ½ × balance), the share justified against ¼ and the whole balance, the example recomputed | 3.1, 3.3, 2.7, G-3, D-norefuse-5 |
| A R1-M2, B R1-M2: A1b's optimality not addressed | 2.5a: what the floor does in this model; 50,000 / fee-adaptive / 61,000 / 67,000 / 78,000 / 134,000 for 33, 60 and 90 days, from the script; recommendation | 2.5a, 8.6, D-norefuse-22 |
| A R1-M3, B R1-M1: "exactly 49,999" leaves out the floor's miss | Every worst case now includes the floor's miss (one payment up to 200,000; 141,993 in any stretch since 2017), the send cap, and "per channel" | 0, 2.4, 2.5, 2.7, 7.2, D-norefuse-2 |
| A R1-L1, B R1-M3: two definitions of `UNPROTECTED_MAX`; CH-25 (iv) | One definition (2.4), used in the 1.2 term row and every diff; CH-25 (iv)'s last sentence reworded; option C's promise kept as L5's | 2.4, 8.2, 8.3 |
| A R1-L2: the revoked-state bound | Shown to rise by up to 4 × (`htlc_min` − 1); WT-T25 variant | 2.4, 7.2, 8.5, D-norefuse-21 |
| B R1-L1: 2024–2026 figures do not reproduce | The script prints its input's fingerprint; the fetches named, with the spread of other fetches | 2.5, 11, script |
| A and B nits: 7.1's column not printed; "6.8 points"; HH-17a's trimmed payment | The script prints 7.1's columns as documented (500 and 932 included); the k = 1 cost restated; the trimmed payments in D_trim | 3.1, 7.1, 7.3 |

## 12d. Changes, round 1: every finding

| Finding | What changed | Where |
|---|---|---|
| A H1: the worst case understated | The true figures per D, lifetime and market, from the script; the owner's 49,999 flagged; a bound proposed | 0 item 3, 2.5, D-norefuse-2, D-norefuse-14 |
| A H2: B2 built in | Moved to "later, a host badge"; out of 2.4, 2.7, 3, 7, 8 and the decisions | 9, D-norefuse-6 withdrawn |
| A H3: strict mode dropped, coin reserve missing | Both advanced opt-ins | 5.3, 6, D-norefuse-10, -18 |
| A M1: backing up to 4 × the payment | Default k = 1; to the floor an opt-in with a consent that says so; the guard | 3.1, 3.2, 2.7, D-norefuse-5 |
| A M2: missed places, undiffed specs, SIM-CH-15, citations | R46 to R64, recount; diffs for exit.md, safety-rule.md, watchtower.md, CLAIM-SAFETY lines; SIM-CH-15 quoted whole, nothing lost; R9 `:1148`, R25 `pay_payee.c:225`, R60 for `:224`, R28 split | 1, 8 |
| A M3: towers-down release mislabelled | A device-dependent residual with its own label, alert and row; options for the owner | 4.3, 7.2, D-norefuse-4 |
| A M4: dust budget not Lightning-like | D_trim trimmed only; send cap; E_rel separate; [DEVIATION] stated | 2.4, 8.2, D-norefuse-7 |
| A M5: outside coin | CPFP analysis, reserve opt-in | 5 |
| A M6: τ optimistic, test cannot fail, quiet wording, fifth payment | τ with the quiet step, a lower bound; absolute bound in HH-17e; quiet diff; L3 disclosed | 2.3, 7.3, 8.1, D-norefuse-12, -17, -20 |
| A L1: per member | Per member and per hash | 2.4, D-norefuse-16 |
| A L2: P_prot per floor | Table | 3.4 |
| A L3: PM-3 without a copy | Invoice cap kept when no copy is configured | 2.6, 8.7 |
| A nits | R58 for the malformed-add checks; 2.2 says Lightning's limit is protective | 1.1, 2.2 |
| B H-1: backing burns needlessly; stale tower; consent | Guard G-1 to G-6 with the bound; MUST-replace; consent wording; HH-17c cases | 3.2, 2.7, 7.3, 8.1 |
| B M-1: stall until E | Inherent versus ours; stalled-channel handling | 4.1, 4.2, D-norefuse-15 |
| B M-2: towers down plus a burst | Releases start at T_tw, one at a time; burst variant in HH-17f; device dependence stated | 4.3, 7.3 |
| B M-3: CLAIM-SAFETY bounds left standing; the spike threshold | Diffs for lines 214, 216, 221, 386, 430, 448, 520, 564, 623, 685, 714, 727, 760, 767, 842, 916–935; the spike: 900 victims at 49,999 (159 at 283,657 under (a)), from 4,500 | 8.1 |
| B M-4: scope not marked | Strict mode and reserve kept; B2 later; dust budget [DEVIATION] | 6, 9, D-norefuse-7 |
| B M-5: SIM-CH-15 drops checks | Row quoted whole; only the refusal clause changes; revoked-state bound unchanged | 2.4, 8.2 |
| B M-6: split payments, several channels, outside coin | Per hash, per channel, per member; outside coin | 2.4, 5 |
| B M-7: NR-5 in tower-less builds | Refusal and invoice cap kept when no copy is configured | 2.6, D-norefuse-3 |
| B L-1: missed places | R49, R57, R58, R47, R59 | 1.1 |
| B L-2: backing chosen at release | Stated | 3.5, 9 |
| B L-3: the bound floats | The formula and the table | 2.5 |
| B L-4: R28 mixes classes | R28a, R28b | 1.1 |
| B Nit-1: "never more than 4 deep" | Restated as the L3 limit and a per-payment wait | 0, 2.3 |
| B Nit-2: τ a lower bound | Labelled | 2.3 |
