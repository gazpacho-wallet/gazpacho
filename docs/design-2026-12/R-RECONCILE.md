# R: one default for the host's prepaid fee rate (reconciling #344 and CLAIM-SAFETY)

Reconciliation study, 2026-12-21, job `rreconcile`. **SAFE lane, documents only** (it proposes the default and the range of a factory term that binds every pre-signed transaction, `spec/terms.md` term 32, and touches the exit engine's parameters). No spec text, code or test is changed. One read-only model script is added under `tools/claimsafe/`. Proposed, for two reviews and the owner.

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers**, and on the owner's direction of 2026-12-20 as #350 records it ("the host prepays the factory's R, default 2 sat/vB, a factory term within 2 to 5", `SOLO-TREE.md` 5 on branch `solo-code-4`, D-solo4-6, marked tentative).

**The two positions.**
- **(1) Default 2 sat/vB, terms 2 to 5.** The fee study, #344 (`PAYOUT-FEE-SETTING.md`, branch `fee-study`, D-feestudy-3), and the exit engine, #350 (`core/exit/exit_solo.c`: `r_default_sat_kvb` 2,000, `r_min_sat_kvb` 2,000, `r_max_sat_kvb` 5,000; D-solospec-13's piece, D-solo4-6).
- **(2) R = min(20, max(5, 2 × the 90-day q90 of block medians)) on real factories, 0.1 on signet.** `CLAIM-SAFETY.md` on main (D-claimsafe-2, D-claimsafe-8), "because R now serves exits, the end-date hold and the member's own route".

**Read for this note.** `CLAIM-SAFETY.md` (main, whole); `PAYOUT-FEE-SETTING.md` (#344, whole, with its replay script); `NO-REFUSALS.md` (#359, branch `no-refusals`: the payment-protection package, sections 0, 1, 3, 7); `LH1-STUDY.md` (#360, branch `lh1-study`: sections 0, 3.1, 4, 5); `TOWER-FEE.md` (#348, branch `tower-fee`: its R assumptions, 3.5 and 5.3); `SOLO-TREE.md` 0, 5 and 5a (main, and its #350 amendment); `spec/channel.md` 0, 6.1, CN-15; `spec/terms.md` term 32 and `min_tree_feerate`; register row 193.

**Marks.** **[M]** measured here with `tools/claimsafe/rrec.py`, or with #344's replay script unchanged, on the fee history #344 used (section 6); **[#n]** carried from that PR; **[C]** spec or code on main at `3f50e1a1`, or a named branch; **[R]** reasoned or computed here.

---

## 0. The answer

1. **What R must cover now.** After the payment-protection package (#359) and LH-1 (#360), **R no longer touches any incoming payment and no penalty.** It still decides one thing: **how often a transaction the member needs confirms with no money of the member's.** That is the payouts at E (and the free hold on them), and a coinless member's own exit. Section 1 goes item by item:

   | Item | Depends on R? |
   |---|---|
   | Payouts at E (distribution, tree payouts, channel payout) | **Yes**: the only fee a coinless, away member's payout has |
   | The end-date hold (a pin on a payout) | **Yes**: at a market at or below R the payout is mined whatever the pin; above R the hold is free |
   | The late sweep (LH-1 (b)) | **No**: pre-signed rungs from the swept `to_local`, anchorless |
   | Claim rungs (the ladder, backed rungs, a wallet coin's child) | **No**: from 0.11 sat/vB up to (p − 330)/152, then the balance or the coin |
   | The own route below p_min | Formally yes (estimate ≤ R/2, an HTLC-success fee at `commit_feerate`), but **closed in practice** under (b′) and the drop's grace (`CLAIM-SAFETY.md` 1.5) |
   | The drop and leaving alone (the tree path) | Liveness only: prepaid at R; nothing of the member's depends on it confirming |
   | The host's own forced exits and commitments | The host pays the market either way; R only moves how much it pays in advance |

2. **The host's cost per member per factory** (the solo tree T1-4, 100,000-sat channels; section 2). The host bears all of it, and may recover it through the joining fee (term 70). The member pays above R on its own payout from E.

   | | R = 2 | 5 | 10 | 20 |
   |---|---|---|---|---|
   | Locked for the factory's life (637 vB) | 1,274 | 3,185 | 6,370 | 12,740 |
   | Its capital cost, 33 days at 5% a year | 6 | 14 | 29 | 58 |
   | Spent per forced exit (574 vB) | 1,148 | 2,870 | 5,740 | 11,480 |
   | of which above the market of that moment, 2024–2026 average | 207 | 1,286 | 3,513 | 8,409 |
   | Spent per member if the untouched factory pays out at E (63 vB) | 127 | 317 | 633 | 1,265 |

3. **What goes wrong at R = 2 in a fee stretch** (section 3; 2024–2026, and since 2017 in brackets) [M]:
   - **An away, coinless member of a vanished or late host:** its payout at E waits more than a day in **33% of factory lives (83%)**, and more than a week in **24% (81%)**. At R = 5 the figures are 14% (68%) and 10% (61%).
   - **A pin holds the payout for free** whenever the market is above 2.58 sat/vB: in 48% of blocks (85%), against 26% (72%) at R = 5.
   - **An awake member on Normal** still completes within a day in 97% of moments (78%), as at every R. But it pays a top-up on **47% of payouts (82%)**, against 26% (67%) at R = 5.
   - **Nothing is lost.** No claim, penalty or balance depends on R. What R = 2 costs in a stretch is time and the member's own top-ups.

4. **Recommended default rule for real factories** (D-rrec-1):

   **R = min(5, max(2, ⌈q90⌉)) sat/vB**, where q90 is the 90th percentile of the block median fee rate over the 90 days before the factory's terms are proposed.
   - It is **about 2 to 3 today**: 2 on 72-block points and 3 on the 12-block points of `/3m`.
   - It moves to 5 when recent fees are high.
   - In 2024–2026 it completed away members' payouts within a day in **86.4%** of factory lives, the same as a fixed 5 (86.5%), at 71% of fixed 5's mean lock: a mean R of 3.55.
   - Since 2017 it gives 31.6% at a mean R of 4.61.

   **The range a member's join conditions may demand:** a floor (`min_tree_feerate`) from **2 to 5 sat/vB** (2,000 to 5,000 sat/kvB), the owner's term range. The wallet's default demand is the same rule computed from two of its own counted servers, less 1 sat/vB, clamped to 2..5. With fewer than two servers it demands 2 (D-rrec-3).

5. **Signet R = 0.1** (D-claimsafe-8 kept; the owner's 0.1 sat/vB low point for signet coins). Signet has no market: R above the relay floor buys nothing there. #350's parameters must become per network, since `gz_xso_r_term` refuses 100 sat/kvB today (D-rrec-4). One signet lobby at 2,000 and one at 5,000 sat/kvB exercise the real amounts.

**What each side gets right.**
- #344 measured the right thing: after the package, R's remaining job is the payout. Its finding stands that R barely moves completion for a running wallet and mostly moves who pays.
- CLAIM-SAFETY was right that R should follow the market. But its floor of 5 and ceiling of 20 were set while R still served the member's own route, a job the package and (b′) have taken away. Its rule's mean R was 11.0 in 2024–2026 and 17.4 since 2017: 7,001 and 11,063 sat locked per member, and 8,409 sat above the market per forced exit at R = 20.

---

## 1. What R must cover now

### 1.1 What R pays for, by the specs

Term 32 binds every pre-signed transaction of the factory (`terms.md` 4.4) [C]:
- every tree transaction;
- every payout and the distribution;
- through CN-15, every host commitment (`commit_feerate` ≥ R).

"The host pre-pays every fee and every anchor ... up to the rate R"; above R "whoever wants a transaction confirmed pays" with a child (`channel.md` 0; register row 193) [C]. So R is worth something only where **the party that wants the transaction confirmed has no money to add**. That party is the coinless member, and only for its own transactions:
- the payouts at E;
- its exit path;
- the drop.

### 1.2 Item by item

**Payouts at the end date: depend on R.**
- A coinless member that is away, or whose wallet makes no raise, gets its payout mined only when a block admits a(R) = max(R, (⌈124R⌉ + 240)/189) sat/vB: the channel payout with its anchor-only child (#344 1).
- That reach is 1.34 at R = 0.1, 1.93 at 1, 2.58 at 2, then R itself.
- This is the only path where R alone decides whether a member's money arrives without any action. It is also the failure path: payouts at E run when the host did not move or force the member, or vanished.

**The end-date hold: depends on R.**
- "At a market at or below R a payout is mined alone, whatever the pin, and the hold exists only above R" (`CLAIM-SAFETY.md` 9.4; `SOLO-TREE.md` 5a: the free hold's constants move with R) [C].
- So R sets how often a pinner can hold a payout for free: 48% of blocks at R = 2, 26% at 5, 18% at 10, 11% at 20 (2024–2026) [M].

**The late sweep: does not depend on R.**
- LH-1 (b)'s sweep spends the late host's `to_local` through a member-only leaf (#360 3.1). It is pre-signed as rungs whose fee comes from the swept value, with the last rung up to the value less 330 (#360 5, amendment 2).
- It is anchorless, and nobody else can spend that output in the member's window, so it needs no prepaid rate and no child.
- The host's own commitment must confirm by E − D_late − 1. The host pays the market for that with its own coins under its climb budget (#360 3.1b). R sets only the part paid in advance.

**Claim rungs: do not depend on R.**
- The ladder starts at 0.11 sat/vB, steps ×1.5 and tops at (p − 330)/152 (`CLAIM-SAFETY.md` 5.1).
- Backed rungs add the balance (#359 3).
- A wallet coin's child adds the coin (#359 5).
- "Neither depends on R" (`CLAIM-SAFETY.md` 0, on spikes and bribes) holds for the whole package, and so does the floor p_min = 330 + 152 × 2L.

**The own route below p_min: depends on R only formally.**
- It opens while the estimate is at most R/2, and its HTLC-success carries `commit_feerate` inside, funded by the host (D-claimsafe-3).
- Under (b′) it is open for about one block after release, and it closes before the drop's grace ends, so "a withheld payment never takes it" (D-claimsafe-24).
- #359 closes it whenever the estimate is unknown (D-norefuse-8).
- At R = 2 it would open only at estimates of 1 sat/vB or less.
- Its one live cost is the host-funded HTLC-success fee, 219 × R per pending payment (D-rrec-5).

**The drop and leaving alone: liveness only.**
- The drop publishes the member's tree path to the channel output, prepaid at R. "A member without a coin does not bump it, and if it does not confirm, nothing depends on it" (`CLAIM-SAFETY.md` 1.5) [C].
- Leaving alone is the same tree path and waits for a block at R. The money is protected by the ladder and by the payouts at E.

**Penalties: do not depend on R.** They are paid from what they sweep, as ladders (`channel.md` 10.3a) [C].

**Towers (#348): R sets their bill, not their safety.**
- A fee-paying tower adds a child "when the prepaid rate is not enough". #348 sizes its pool on #344's R = 2 (about 40% of incidents need the tower's coin, 2024–2026) [#348 3.5, 5.3].

**So what R must cover:**
- the payouts at E and their hold, which is #344's question exactly;
- a coinless member's exit path, which is liveness only.

CLAIM-SAFETY's third reason, the member's own route, is gone in practice.

## 2. What R costs, per member per factory, and who bears it

**Sizes** [C: `SOLO-TREE.md` 0; `tools/claimsafe/costs.py`; `channel.md` 6.4]. The solo tree T1-4 has 4 members and 100,000-sat channels.
- Tree: 3 × 167 vB.
- Distribution: 253 vB.
- Root-output payouts: 2 × 167 vB.
- Per channel: a commitment of 240 vB and a channel payout of 124 vB (125 in `costs.py`).
- So 637 vB per member are prepaid at R: 501/4 + 253/4 + 334/4 + 240 + 125.
- A member's path is 334 vB (root and its node). A forced exit adds the host's commitment: 574 vB.

#344's 501 sat per member at R = 2 counted only the tree share and the channel payout. This table counts every prepaid byte.

| Per member, sat [R] | R = 2 | R = 5 | R = 10 | R = 20 |
|---|---|---|---|---|
| **Locked** for the factory's life (637 vB × R) | 1,274 | 3,185 | 6,370 | 12,740 |
| Share of a 100,000-sat channel | 1.3% | 3.2% | 6.4% | 12.7% |
| Capital cost of the lock, 33 days at 5% a year | 6 | 14 | 29 | 58 |
| **Spent:** the member renews, moves or closes cooperatively | 0 | 0 | 0 | 0 |
| Spent: the untouched factory pays out at E (the distribution, 253/4 vB) | 127 | 317 | 633 | 1,265 |
| Spent: the host forces this member out (574 vB) | 1,148 | 2,870 | 5,740 | 11,480 |
| of which above the market of that moment, average 2024–2026 (since 2017) [M] | 207 (57) | 1,286 (402) | 3,513 (1,435) | 8,409 (4,655) |
| Spent: the member leaves alone, or one drop (334 vB) | 668 | 1,670 | 3,340 | 6,680 |
| Locked per pending incoming payment, the own route's HTLC-success fee (219 vB, D-claimsafe-3) | 438 | 1,095 | 2,190 | 4,380 |
| **What it buys:** an away member's payout at E done within a day with no top-up, 2024–2026 (since 2017) [M] | 67% (17%) | 86% (32%) | 95% (52%) | 98% (69%) |
| A running wallet on Normal (100,000 sat): payouts that pay any top-up [M, #344's script] | 47% (82%) | 26% (67%) | 18% (45%) | 11% (25%) |

**Who bears it.**
- **The host** prepays all of it from its funding and its side of each channel. It recovers the lock when the tree is reaped unpublished: "tree node fees are default-paid by the LSP" and "recovered if the LSP reaps the UTXO without publishing the entire tree" [S 1143/13:11, as `CLAIM-SAFETY.md` 8 cites it]. It can pass on what it spends through the reserved chain-cost joining fee (term 70). So members bear it in the end, as a price.
- **The member** pays above R on its own payout from E, by a child (`exit.md` 6.4a; #344's presets). Raising R by one sat/vB moves 124 sat per channel payout from the member's top-up to the host's prepaid fee: a transfer, not a saving.
- **What is lost to miners rather than transferred** is the "above the market" row. A forced exit's fee is fixed in the signed bytes, so when the market is below R the host overpays. At R = 20 that is about 8,400 sat per forced straggler in 2024–2026, 41 times the figure at R = 2.
- In a stretch above R the host pays the market whatever R is: a forced exit at 100 sat/vB costs about 57,400 sat in all at any R. So R buys the host nothing in a stretch.

**Reading.**
- On the honest path (renewal, or cooperative moves), R costs the host only capital: 6 to 58 sat per member per factory.
- Its real cost is on forced exits, drops and own exits. There, every sat/vB above the market is burned. And for a running wallet it buys a fall in top-ups, not in waits.
- What it alone buys is the away, coinless member's payout on the vanished-host path. That is the case worth paying for, and the one the rule sizes.

## 3. What goes wrong at R = 2 in a fee stretch

All figures are block medians, a factory a day, E 33 days after its start, and a payout with no top-up (the anchor-only child) [M, `rrec.py`].

| | Fixed R = 2 | Fixed 5 | Fixed 10 | Fixed 20 |
|---|---|---|---|---|
| Reach with the anchor alone (sat/vB) | 2.58 | 5 | 10 | 20 |
| Blocks above it, 2024–2026 (since 2017) | 48% (85%) | 26% (72%) | 18% (54%) | 11% (36%) |
| Payout at E waits > 1 day, share of lives | 33% (83%) | 14% (68%) | 5.4% (48%) | 1.7% (31%) |
| Payout at E waits > 1 week, share of lives | 24% (81%) | 9.5% (61%) | 3.2% (38%) | 0.5% (25%) |
| Longest run above it, 2024–2026, blocks (from) | 36,594 (2024-01-01), then 7,988 (2024-11-04) | 29,022 (2024-01-01), then 2,957 (2024-12-01) | 14,106 (2024-01-01), then 5,481 (2024-04-08) | 6,111 (2024-01-01), then 3,274 (2024-04-08) |

**In plain words, at R = 2:**
1. **A vanished host's away members** wait for their payouts through every stretch above 2.58 sat/vB.
   - In 2024–2026 that meant a payout at E waiting more than a week in about one factory life in four.
   - Two stretches were long: the 254 days from 1 January 2024 and the 55 days from 4 November 2024, at 72-block resolution.
   - In the 2017–2023 regime, block medians at this resolution stayed above 2.58 for years, so a payout would have waited until the member came back and paid.
   - No money is lost; the payout stays valid. But "R pays the member's way out" holds only in calm years.
2. **The free hold** is open whenever the market is above 2.58: about half the time in 2024–2026. A pinner holds a payout at no cost until fees fall (`SOLO-TREE.md` 5).
3. **Members who are around pay.** On Normal, 47% of 100,000-sat payouts pay a top-up in 2024–2026: typically 1,162 sat, at most 10,000. Since 2017 the figure is 82%, typically 2,572.
4. **Leaving alone and the drop stall** above 2 sat/vB. That is time only: the ladder and the payouts at E carry the money.
5. **Nothing else changes.**
   - The ladder, backed rungs, penalties and LH-1's late sweep are untouched.
   - The host's forced exits cost the market at any R.
   - Fee-paying towers pay the gap above 2 on about 40% of incidents in 2024–2026 (#348).

**What the rule changes.**
- A factory started after a high-fee quarter gets R = 5, which removes most of the 2024 waits.
- Under the rule, payouts within a day rise from 67.2% to 86.4% of lives in 2024–2026, and from 17.1% to 31.6% since 2017.
- Nothing within 2..5 helps in a 2017-like regime. That is the ceiling's price (D-rrec-2).

## 4. The rule, compared

A factory a day, R set from the 90 days before its start, payout at E with no top-up [M, `rrec.py`]:

| Rule | R median / p90 / max, 2024–2026 | Mean R, 2024–2026 (since 2017) | Payout at E within a day, 2024–2026 (since 2017) | Within a week | Mean locked per member (637 vB), 2024–2026 |
|---|---|---|---|---|---|
| Fixed 2 (#344, #350) | 2 / 2 / 2 | 2.00 (2.00) | 67.2% (17.1%) | 76.4% (19.3%) | 1,274 |
| Fixed 5 | 5 / 5 / 5 | 5.00 (5.00) | 86.5% (31.7%) | 90.5% (39.5%) | 3,185 |
| **min(5, max(2, q90))** (recommended) | 4 / 5 / 5 | **3.55 (4.61)** | **86.4% (31.6%)** | 90.5% (39.5%) | **2,258** |
| min(5, max(2, 2 × q50)) | 5 / 5 / 5 | 3.67 (4.65) | 86.4% (31.6%) | 90.5% (39.5%) | 2,340 |
| min(10, max(2, q90)) | 4 / 10 / 10 | 5.30 (8.63) | 94.3% (51.2%) | 96.8% (61.4%) | 3,375 |
| min(20, max(5, 2 × q90)) (D-claimsafe-2) | 8 / 20 / 20 | 10.99 (17.37) | 98.2% (69.0%) | 99.5% (75.5%) | 7,001 |

**Why this rule.**
- **It is the owner's range made adaptive.** #344 already said "the host raises R toward 5 when recent fees sit above 2". The rule says when, from data both sides can read, so it is checkable.
- **It keeps fixed 5's completions at 71% of its lock in 2024–2026.** It spends where the recent market says the payout needs it.
- **Today it gives 2 to 3** (the last 90 days: q50 1, q90 2 on 72-block points and 3 on 12-block points, max 6 and 12). That is the owner's default, give or take one.
- **Its floor, 2,** is where R first buys anything. 0.1 and 1 reach 1.34 and 1.93 sat/vB with the anchor, the same blocks in this data (#344 2 item 3). 2 reaches 2.58.
- **Its ceiling, 5,** keeps the honest host's waste per forced exit at about 1,300 sat on average (2024–2026), against 3,500 at 10 and 8,400 at 20. The member's money does not depend on R (section 1), so above 5 the host would buy liveness for away members in high regimes at a growing burn. That trade is the owner's (D-rrec-2).
- **q90 rather than 2 × q90.** CLAIM-SAFETY doubled q90 to protect the own route against the estimate's lag (R/2 at release). With the own route closed, the margin protects nothing. q90 alone already prices the payout at a level the last 90 days cleared 90% of the time.

**Definition, for the spec pass** (not made here):
- q90 is the 90th percentile of the per-block median fee rate over the 12,960 blocks before the proposal. It is read from block fee-rate history (`/api/v1/mining/blocks/fee-rates/3m`), the maximum over two servers not run by the host.
- These are the same servers and history that `CLAIM-SAFETY.md` 4.6 already reads for p_min, so no new dependency is added.
- R = 1,000 × min(5, max(2, ⌈q90⌉)) sat/kvB.
- A host without that history proposes 5,000.
- A host may propose more than the rule, up to 5,000; never less.

**What a member may demand.**
- `min_tree_feerate` from 2,000 to 5,000 sat/kvB: the term range. A demand outside it would match no lobby.
- **The wallet's default demand** is the rule computed from its own two counted servers, less 1 sat/vB for differences in bucketing, clamped to 2..5. With fewer than two servers it demands 2.
- So a host cannot quietly offer 2 in a high-fee quarter to members whose wallets see the market.
- The tolerance also keeps honest hosts and members from refusing each other over rounding (D-rrec-3).

## 5. Signet, testnet and regtest

- **Signet: R = 0.1 sat/vB** (100 sat/kvB; D-claimsafe-8, kept).
  - Signet has no market: blocks admit 0.1, and the anchor-only child reaches 1.34 for nodes on the earlier 1 sat/vB floor.
  - The owner's signet coins move "at 0.1 sat/vB" (owner decisions, 2026-12) [C].
  - #350's code has no network split: `gz_xso_r_term` accepts 2,000..5,000 only, so a signet factory at 100 would be refused once solo-6 wires it (D-rrec-4).
- **Per-network parameters.**
  - Real factories: the rule, terms 2,000..5,000.
  - Signet and testnet: default 100, accepted 100..5,000, so test lobbies can run at the real values.
  - The signet plan should carry one lobby at 2,000 and one at 5,000 sat/kvB, to exercise the real amounts: c = `channel_sat` + P(R), the receipt floor, C_E and C_leave (`SOLO-TREE.md` 5a).
- **Regtest** asserts the rule:
  - q90 → R at 1.9, 2, 2.1, 4.9, 5 and 6;
  - no history → 5,000 on the host and a 2,000 demand on the member;
  - a demand above the host's proposal → "does not fit";
  - the vectors of `SOLO-TREE.md` 5a (SOLO-RT) at 2,000 and 5,000 sat/kvB beside 100, 1,000 and 10,000.

## 6. The model, and what the data can carry

**Data** [M]. #344's saved copies of mempool.space's `/api/v1/mining/blocks/fee-rates/{3m,3y,all}`, fetched 2026-12-20:
- `3m`: sha256 `e24b2f9cb79c67ac98217ed657b36dc7894354375efeb7208d092e34f9847fca`;
- `3y`: `7716ac63dd62f2bddef09844149490c20c70abbcba2a6455a5794501f6f54172`, 157,038 blocks from 2024-01-01, points of about 72 blocks;
- `all`: `ace25d4c7741c7422654587f17114d65d968d7e3330f44eb2d77cb738a020f72`, 534,750 blocks from 2017-01-01, points of about 147 blocks.

The loading is `market.py`'s, repeating each point over its blocks.

**Runs.**
- `python3 -I tools/claimsafe/rrec.py <3y.json> 1704067200` and `... <all.json> 1483228800`. Each takes under a minute.
- The Normal rows of section 2 are #344's script unchanged, mode `rec`, at R = 2, 5, 10 and 20 for 100,000 sat, on every 7th start. At R = 2 and 5 they reproduce #344 4.3 (97.2% and 97.5% within a day; 47% and 26% paying a top-up).

**Limits** (as #310 section 3 and #344 section 2 state them):
- **Averaged points.** One cheap block inside a dear point is invisible, and a point's average median runs above a typical block's.
  - So the multi-year runs above 2.58 since 2017 overstate how long a payout at R = 2 would really wait.
  - q90 on 72-block points is lower than on 12-block points (2 against 3 today), so the backtest's R and its costs read slightly low.
- **Whole sat/vB.** R = 0.1 and R = 1 cannot be told apart.
- **The median as the clearing line** is pessimistic (#344 2 item 2).
- **Nobody attacks.** Pins are counted only as "blocks above R" (the free hold's window), not modelled.
- **Exit rates are unmeasured.** How often a host forces, or a tree pays out at E, sets the host's real spend. The table is per event.

## 7. What changes, if adopted (not made here)

| Where | Change |
|---|---|
| `spec/terms.md` 4.4 term 32 and `min_tree_feerate` | The rule as the default on real factories; terms 2,000..5,000 sat/kvB; signet and testnet 100..5,000, default 100; the member's default demand (4) |
| `CLAIM-SAFETY.md` 0, 9.1 item 4, 9.5, D-claimsafe-2 | Point to this note; the rule's floor and ceiling replaced; "R serves the own route" struck where (b′) applies |
| `PAYOUT-FEE-SETTING.md` (#344) D-feestudy-3 | "Default 2" becomes the rule's floor; its presets stay (#344 0: they do not depend on R) |
| `core/exit/exit_solo.c` (#350) `gz_xso_params_default`, `gz_xso_r_term` | Per-network range; the rule's computation where solo-6 proposes terms |
| `TOWER-FEE.md` (#348) 3.5, 5.3 | Pool sizing at the rule's mean R rather than a fixed 2 |
| `channel.md` CN-15 | No change: `commit_feerate` ≥ R follows R |

## 8. Decisions

- `D-rrec-1 [OPTIONS] The default R on real factories — #344 and #350: default 2 sat/vB, terms 2 to 5 (owner direction 2026-12-20, tentative); CLAIM-SAFETY D-claimsafe-2: min(20, max(5, 2 × q90)) — options: fixed 2; fixed 5; min(5, max(2, ⌈q90⌉)); min(10, max(2, ⌈q90⌉)); D-claimsafe-2 — choice: min(5, max(2, ⌈q90⌉)), q90 of the 90-day block medians read from two counted servers. After the package (#359) and LH-1 (#360) R touches no payment, penalty or late sweep; it buys only an away, coinless member's payout at E and the end of a free hold. The rule matches fixed 5's payouts within a day (86.4% against 86.5%, 2024–2026) at a mean R of 3.55, gives about 2 to 3 today, and stays in the owner's range — revisit with measured exit rates and signet's payouts, or if the owner wants away members covered in high-fee regimes (D-rrec-2).`
- `D-rrec-2 [OPTIONS] The ceiling — options: 5 (the owner's range; within a day 86.4% / 31.6% since 2017; waste above the market per forced exit about 1,300 sat in 2024–2026); 10 (94.3% / 51.2%; about 3,500 sat); 20 (98.2% / 69.0% with D-claimsafe-2's floor; about 8,400 sat, and 12.7% of a 100,000-sat channel locked) — choice: 5. Above it R buys liveness for away members in a high-fee regime at a growing burn on every forced exit, and no member money depends on it — revisit if the owner weighs the vanished-host case above the honest host's waste.`
- `D-rrec-3 [OPTIONS] What a member may demand, and its default — options: a fixed floor of 2; the rule from the member's own two counted servers, exactly; the same less 1 sat/vB, clamped to 2..5; no default demand — choice: the range 2,000..5,000 sat/kvB, defaulting to the member's own rule less 1 sat/vB (2 with fewer than two servers). Exactly the rule would refuse honest hosts over bucketing; a fixed 2 lets a host offer 2 in a high-fee quarter. The servers are those p_min already reads — revisit if servers' histories differ by more than 1 sat/vB at the 90th percentile.`
- `D-rrec-4 [UNCLEAR] Signet R and #350's range — D-claimsafe-8: R = 0.1 on signet; #350's gz_xso_r_term accepts 2,000..5,000 on every network — options: one range everywhere (signet at 2: costs nothing in coins, but leaves the owner's 0.1 signet rule); per-network ranges — choice: per network: real factories the rule within 2,000..5,000; signet and testnet default 100 within 100..5,000; one signet lobby each at 2,000 and 5,000 — revisit at solo-6, where the terms are first proposed.`
- `D-rrec-5 [OPTIONS] The host-funded HTLC-success fee for the own route (D-claimsafe-3) — it locks 219 × R per pending incoming payment (438 sat at R = 2, 1,095 at 5) for a route that under (b′) and the drop's grace a withheld payment never takes — options: keep it; keep the zero-fee HTLC-success (CN-12) and drop the own route — choice: none here; flagged for the owner with D-claimsafe-24, since the rule lowers its cost from D-claimsafe-2's 1,095..4,380 to 438..1,095 — revisit with the owner's answer on the own route.`
- `D-rrec-6 [DEVIATION] "Reasonable for most times" — designer: the kickoff's fee "reasonable for most times" (1242/1, register row 193) — the rule's ceiling of 5 is above the block median in 74% of blocks in 2024–2026 but only 28% since 2017; options: accept (above R the payee's child and the presets pay, register row 193's principle); a ceiling of 10 or 20 (D-rrec-2) — choice: accept; R is the host's prepaid share, and above it whoever wants the payout confirmed pays, which the owner set as the principle on 2026-12-07 — revisit with D-rrec-2.`
- `D-rrec-7 [UNCLEAR] Model limits — averaged points of 72 and 147 blocks, whole sat/vB, the median as clearing line, no attacker, exit rates unknown; q90 reads lower on coarse points (2 against 3 today) — choice: report the backtest as indicative and per event; the rule's definition uses the 12-block history the wallet already reads — revisit with block-by-block data or signet measurements.`

Nothing here is milestone-only: R and the payouts at E are the solo tree's, which stays for the real 1.0's solo slots. No journal record code, field number, signer rule id or rule-registry id is used.
