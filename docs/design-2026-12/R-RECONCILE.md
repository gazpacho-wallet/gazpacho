# R: one default for the host's prepaid fee rate (reconciling #344 and CLAIM-SAFETY)

Reconciliation study, 2026-12-21, job `rreconcile`. **SAFE lane, documents only** (it proposes the default and the range of a factory term that binds every pre-signed transaction, `spec/terms.md` term 32, and touches the exit engine's parameters). No spec text, code or test is changed. One read-only model script is added under `tools/claimsafe/`. Proposed, for two reviews and the owner.

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers**, and on the owner's direction of 2026-12-20 as #350 records it ("the host prepays the factory's R, default 2 sat/vB, a factory term within 2 to 5", `SOLO-TREE.md` 5 on branch `solo-code-4`, D-solo4-6, marked tentative).

**Changes, round 1** (rev363a, rev363b; both NACK):
- **"Nothing lost; no penalty depends on R" withdrawn** (rev363a M-1). For an away member whose late-sweep blob no non-host tower holds, and for every away member while LH-1 (#360) is not adopted, the late-host penalty G is collected only if the payout confirms before a late host's commitment. That race, and what still depends on R with and without towers, is now section 1.3; section 0's first table and 1.2 carry the row.
- **The watch after E** (rev363b M1). "Nothing lost" holds only while something holding the penalty file keeps running after E for as long as the payout waits: up to 79 days at R = 5 in 2024–2026, over a year since 2017. Stated in 0, 1.4 and D-rrec-2, with what the wallet and the towers must do, and a regtest item (5).
- **Who publishes the payout** (rev363b M2). The completion figures assume the wallet, its locked watcher or a tower publishes the payout from E + 1. With the device off and no tower, nothing is published until the member returns. The wait percentiles (median, 90th, 99th, worst) are now in 3, 4 and D-rrec-2, and in a fee spike at E (rev363a's spike table).
- **The ceiling re-evaluated** (section 4.1): 5, 10 and 20 against relying on the fee-paying towers (day one, #348) to publish and bump payouts, in one option table for the owner. Recommendation unchanged for the host's rule (ceiling 5); the away member's protection after E is assigned to a non-host tower, not to R.
- Smaller: the real 1.0's timed layer scoped out of the rule (rev363a L-1, rev363b L1); "never less" labelled as a departure from the owner's direction (L-2, D-rrec-8); the own route's closure made conditional on (b′) (rev363b L2); #348 quoted correctly (L3); q90's points defined (L4); today's R is 3 by the definition (N2); the free hold opens above R (N-1); `rrec.py` applies ⌈⌉ and prints the new tables (N-2, N1); the vbytes for leaving alone compared with #344's (N-3).

**Changes, round 2** (rev363b L-R1): the tower's two jobs split. Any non-host tower holding the penalty file and the late-sweep blob carries the watch and, with LH-1, closes G, at no fee: the safety part. Publishing and bumping the payout needs #348's 2.6 payout blobs on, which #348's free tier does not turn on by itself: the liveness part. Whether the wallet's default turns 2.6 on is the new D-rrec-10. No figure changed.

**The two positions.**
- **(1) Default 2 sat/vB, terms 2 to 5.** The fee study, #344 (`PAYOUT-FEE-SETTING.md`, branch `fee-study`, D-feestudy-3), and the exit engine, #350 (`core/exit/exit_solo.c`: `r_default_sat_kvb` 2,000, `r_min_sat_kvb` 2,000, `r_max_sat_kvb` 5,000; D-solospec-13's piece, D-solo4-6).
- **(2) R = min(20, max(5, 2 × the 90-day q90 of block medians)) on real factories, 0.1 on signet.** `CLAIM-SAFETY.md` on main (D-claimsafe-2, D-claimsafe-8), "because R now serves exits, the end-date hold and the member's own route".

**Read for this note.** `CLAIM-SAFETY.md` (main, whole); `PAYOUT-FEE-SETTING.md` (#344, whole, with its replay script); `NO-REFUSALS.md` (#359, branch `no-refusals`: the payment-protection package, sections 0, 1, 3, 7); `LH1-STUDY.md` (#360, branch `lh1-study`: sections 0, 3.1, 4, 5); `TOWER-FEE.md` (#348, branch `tower-fee`: its R assumptions, 3.5 and 5.3); `SOLO-TREE.md` 0, 5 and 5a (main, and its #350 amendment); `spec/channel.md` 0, 6.1, CN-15; `spec/terms.md` term 32 and `min_tree_feerate`; register row 193.

**Marks.** **[M]** measured here with `tools/claimsafe/rrec.py`, or with #344's replay script unchanged, on the fee history #344 used (section 6); **[#n]** carried from that PR; **[C]** spec or code on main at `3f50e1a1`, or a named branch; **[R]** reasoned or computed here.

---

## 0. The answer

1. **What R must cover now.** After the payment-protection package (#359), **R no longer touches any incoming payment or the claim ladders**, and a penalty for a revoked commitment never depends on it. It still decides **how often a transaction the member needs confirms with no money of the member's**: the payouts at E (and the free hold on them), and a coinless member's own exit. **And through the payout at E it still guards one penalty: the late-host penalty G (B-28) for an away member that no non-host tower covers** (1.3). Section 1 goes item by item:

   | Item | Depends on R? |
   |---|---|
   | Payouts at E (distribution, tree payouts, channel payout) | **Yes**: the only fee a coinless, away member's payout has |
   | The end-date hold (a pin on a payout) | **Yes**: at a market at or below R the payout is mined whatever the pin; above R the hold is free (an unpinned payout reaches 2.58 at R = 2 through its anchor-only child; a pin blocks that child) |
   | The late sweep (LH-1 (b)), published by a non-host tower holding the member's late-sweep blob | **No**: pre-signed rungs from the swept `to_local`, anchorless |
   | **The late-host penalty G (B-28) for an away member with no non-host tower holding its late-sweep blob; for every away member while LH-1 is not adopted** | **Yes**: G (up to 100,000 sat per member in T1) is collected only if the payout confirms before a late host's commitment. R sets how long the payout waits, so how long a host late past E can still take G. A deliberate late host wins at any R (1.3) |
   | The watch after E (the penalty file) | **Its duration depends on R**: something holding the penalty file must run until the payout confirms (1.4) |
   | Claim rungs (the ladder, backed rungs, a wallet coin's child) | **No**: from 0.11 sat/vB up to (p − 330)/152, then the balance or the coin |
   | The own route below p_min | Formally yes (estimate ≤ R/2, an HTLC-success fee at `commit_feerate`). **Closed in practice under (b′)** and the drop's grace (`CLAIM-SAFETY.md` 1.5, D-claimsafe-24). Under (b) about 4 blocks of route remain after the grace, and there R serves it again (1.2) |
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
   - **An away, coinless member of a vanished or late host, whose payout something publishes from E + 1** (its wallet, its locked watcher or a tower; the host may, but a vanished host will not): its payout at E waits more than a day in **33% of factory lives (83%)**, and more than a week in **24% (81%)**. At R = 5 the figures are 14% (68%) and 10% (61%). **The tail is months:** at R = 5 the 99th percentile is 69 days and the worst 79 days in 2024–2026; since 2017 the median is 28 days and the worst 545.
   - **With the device off and no tower, nothing is published** until the member returns. Then R decides only whether the payout needs a top-up from the member's own output.
   - **A pin holds the payout for free** whenever the market is above R: the unpinned reach is 2.58 sat/vB at R = 2, open in 48% of blocks (85%), against 26% (72%) at R = 5.
   - **An awake member on Normal** still completes within a day in 97% of moments (78%), as at every R. But it pays a top-up on **47% of payouts (82%)**, against 26% (67%) at R = 5.
   - **No balance is lost** to R: the payout stays valid, and a late commitment pays b. **But two things hang on the wait:**
     - **G.** While the payout waits, a host late past E can replace it with its commitment for about 240 sat and keep G, up to 100,000 sat per member, unless a non-host tower holds the member's late-sweep blob and LH-1 is adopted (1.3).
     - **The watch.** While the payout waits, every revoked host commitment is still a valid spend of the channel output. **"No balance is lost" holds only while the wallet, its locked watcher or a non-host tower holding the penalty file keeps running after E, at least once per watch interval, until the payout confirms** (`exit.md` 4.4; 1.4). At R = 5 that was up to 79 days in 2024–2026.

4. **Recommended default rule for solo-tree factories on real networks** (D-rrec-1; a factory with a timed layer needs its own pass, 1.2):

   **R = min(5, max(2, ⌈q90⌉)) sat/vB**, where q90 is the 90th percentile of the block median fee rate over the 90 days before the factory's terms are proposed.
   - It is **3 today** by its own definition (the 12-block points of `/3m`); the coarse 72-block backtest reads 2.
   - It moves to 5 when recent fees are high.
   - In 2024–2026 it completed away members' payouts within a day in **86.4%** of factory lives, the same as a fixed 5 (86.5%), at 71% of fixed 5's mean lock: a mean R of 3.55.
   - Since 2017 it gives 31.6% at a mean R of 4.61.
   - **These completions assume something publishes the payout from E + 1**, and in a fee spike at E (block median above 5) the rule clears only **17% of payouts within a day in 2024–2026 (3.5% since 2017)**, with waits up to 79 days (545).

   **The ceiling, and who covers the away member after E** (4.1, D-rrec-2). Ceilings of 10 or 20 shorten the spike waits (66% and 86% within a day in a spike, 2024–2026; worst 29 and 11 days) at 1.5 to 2.1 times the lock and 2 to 3.7 times the burn per forced exit, and they close neither exposure: a late host still takes G from an uncovered away member for about 240 sat while its payout waits, and the watch still has to run. **A non-host tower covers them, in two parts.** Safety: any non-host tower holding the penalty file and LH-1's late-sweep blob keeps the watch and publishes the anchorless late sweep (which closes G once LH-1 is adopted), at no fee. Liveness: only a tower with #348's 2.6 payout publishing on publishes and bumps the payout (99.4% within a day in a spike, 2024–2026); #348's free tier does not turn 2.6 on by itself [#348 5.2]. **Recommended: keep the ceiling at 5, and make one non-host tower holding the penalty and late-sweep blobs the wallet's default for a member who may be away at E, with 2.6 payout publishing offered to that member (D-rrec-10)** (owner direction 4 of 2026-12-20: fee-paying towers are day one). The option table is in 4.1.

   **The range a member's join conditions may demand:** a floor (`min_tree_feerate`) from **2 to 5 sat/vB** (2,000 to 5,000 sat/kvB), the owner's term range. The wallet's default demand is the same rule computed from two of its own counted servers, less 1 sat/vB, clamped to 2..5. With fewer than two servers it demands 2 (D-rrec-3).

5. **Signet R = 0.1** (D-claimsafe-8 kept; the owner's 0.1 sat/vB low point for signet coins). Signet has no market: R above the relay floor buys nothing there. #350's parameters must become per network, since `gz_xso_r_term` refuses 100 sat/kvB today (D-rrec-4). One signet lobby at 2,000 and one at 5,000 sat/kvB exercise the real amounts.

**What each side gets right.**
- #344 measured the right thing: after the package, R's remaining job is the payout. Its finding stands that R barely moves completion for a running wallet and mostly moves who pays.
- CLAIM-SAFETY was right that R should follow the market. But its floor of 5 and ceiling of 20 were set while R still served the member's own route, a job the package and (b′) have taken away (under (b) it partly returns, 1.2). Its rule's mean R was 11.0 in 2024–2026 and 17.4 since 2017: 7,001 and 11,063 sat locked per member, and 8,409 sat above the market per forced exit at R = 20.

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

**The late sweep: does not depend on R, once published.**
- LH-1 (b)'s sweep spends the late host's `to_local` through a member-only leaf (#360 3.1). It is pre-signed as rungs whose fee comes from the swept value, with the last rung up to the value less 330 (#360 5, amendment 2).
- It is anchorless, and nobody else can spend that output in the member's window, so it needs no prepaid rate and no child.
- The host's own commitment must confirm by E − D_late − 1. The host pays the market for that with its own coins under its climb budget (#360 3.1b). R sets only the part paid in advance.
- **But someone must publish it**: a non-host tower holding the blob for the current commitment, or the member itself inside its window with the host's current point (#360 3.1a, 4.5, 4.6). A host-run tower will not. Where nobody does, the late-host penalty falls back on the payout's race, which R decides (1.3).

**Claim rungs: do not depend on R.**
- The ladder starts at 0.11 sat/vB, steps ×1.5 and tops at (p − 330)/152 (`CLAIM-SAFETY.md` 5.1).
- Backed rungs add the balance (#359 3).
- A wallet coin's child adds the coin (#359 5).
- "Neither depends on R" (`CLAIM-SAFETY.md` 0, on spikes and bribes) holds for the whole package, and so does the floor p_min = 330 + 152 × 2L.

**The own route below p_min: depends on R only formally.**
- It opens while the estimate is at most R/2, and its HTLC-success carries `commit_feerate` inside, funded by the host (D-claimsafe-3).
- Under (b′) it is open for about one block after release, and it closes before the drop's grace ends, so "a withheld payment never takes it" (D-claimsafe-24).
- **Under (b)** "about 4 blocks of route remain after the grace" (D-claimsafe-24). There, dropping D-claimsafe-2's ×2 and its floor of 5 narrows the route for payments below p_min: at R = 2 it opens only at estimates of 1 sat/vB or less. **Everything this note says about the own route holds under (b′) only**; if the owner picks (b), D-rrec-1 is revisited.
- #359 closes it whenever the estimate is unknown (D-norefuse-8).
- At R = 2 it would open only at estimates of 1 sat/vB or less.
- Its one live cost is the host-funded HTLC-success fee, 219 × R per pending payment (D-rrec-5).

**The drop and leaving alone: liveness only.**
- The drop publishes the member's tree path to the channel output, prepaid at R. "A member without a coin does not bump it, and if it does not confirm, nothing depends on it" (`CLAIM-SAFETY.md` 1.5) [C].
- Leaving alone is the same tree path and waits for a block at R. The money is protected by the ladder and by the payouts at E.

**Penalties: do not depend on R.** They are paid from what they sweep, as ladders (`channel.md` 10.3a) [C].

**Towers (#348): R sets their bill, not their safety.**
- A fee-paying tower adds a child "when the prepaid rate is not enough" and publishes the payouts from E with its 2.6 payout blobs (on by default for the paid service; the free tier does not turn 2.6 publishing on) [#348 2.1, 5.2].
- #348 cites #344's figure (about 40% of incidents need the tower's coin at R = 2, 2024–2026), but itself assumes R = 0.1 and so sizes its pool to #344's since-2017 share, about 84% [#348 3.5, 5.3]. Under the rule it can size at the rule's R: 19% of payouts need the tower's coin in 2024–2026 (71% since 2017) [M, 4.1].

**Kickoffs and state transactions (a timed layer): none in the solo tree.**
- The solo tree has no kickoff and no timed leaf (`SOLO-TREE.md` 1; `exit.md` 3.1a), and OD-4 moves the timed layer to 1.1.
- With a timed layer R guards money again: the newest state, prepaid at R, can lose to an older version in a spike (`REAL-PAYOUT.md` 2.2 and its stalled-version case; the designer's "if the client cannot pay exogenous fees, it cannot initiate a unilateral exit", 1242/1:701, answered by the inversion that "forces the LSP to publish", :703-705).
- **So this note's rule is scoped to solo-tree factories.** A timed layer needs its own R pass (D-rrec-1's revisit).

**So what R must cover:**
- the payouts at E and their hold, which is #344's question exactly;
- through the payout's wait: the late-host penalty for an uncovered away member (1.3), and how long the watch after E must run (1.4);
- a coinless member's exit path, which is liveness only.

CLAIM-SAFETY's third reason, the member's own route, is gone in practice under (b′).

### 1.3 The late-host penalty (B-28): what still depends on the payout confirming, and with which towers

[#360 1.1-1.3, 3.1, 4.5, 4.6; #348 1.4, 4; R]

**The race.** From E + 1 the channel payout and the host's current commitment both spend the channel output. If the commitment confirms first, the member receives its balance b, and the host keeps G = the payout's amount − b: up to 100,000 sat per member in T1, 400,000 per T1-4 factory at b = 0. Against an away or coinless member, whose only child is the 240-sat anchor-only child, the host replaces the unconfirmed payout for about 240 sat on top of its commitment's own fee. **The member's balance b is never at stake. What is at stake is G, the deterrent design 2 rests on.**

**What depends on what**, for an away member (device off or wallet locked, no coin added):

| The member's cover | A host that is late past E by accident, or waits for a cheaper moment | A deliberate late host |
|---|---|---|
| **LH-1 adopted, and a non-host tower holds the late-sweep blob for the current commitment** (acknowledged before the member revoked its previous state, #360 3.1a) | **G collected, at any R.** A commitment confirmed at c ≥ E − D_late + 1 gives the member at least D_late blocks alone on `to_local`; the tower publishes the anchorless sweep at no cost. Nothing depends on the payout confirming. Residual: a small `to_local` in a fee stretch the host chose (the sweep's top rung is V − 330; #360 3.1) | Same: winning the race gains the host nothing |
| **LH-1 adopted; no non-host tower** (no tower, only the host's tower, or the towers down) | **G depends on the payout confirming before the host's commitment.** The member must be back inside its window with the host's current point from its backup; otherwise the host sweeps `to_local` from c + W. So G is safe only once the payout is confirmed, and the window in which a late host can still take it is **the payout's wait**, which R sets (3) | **G lost at any R.** The host confirms its commitment in (E − D_late − 1, E], before the payout is even valid, and nobody sweeps |
| **LH-1 not adopted** (#360 open), any towers | **G depends on the payout confirming first**, as in the row above. A fee-paying tower bumping the payout from E shortens the window to about a day (4.1) and, against a host already racing, raises its price to about the tower's cap (10,000 to 12,000 sat on Normal), not to G [#348 1.4] | **G lost at any R**, less the tower's cap where a fee-paying tower bids: the host broadcasts its commitment at E and replaces the payout for about 240 sat (or the cap) |

**So, exactly:**
- **What R decides:** for an away member not covered by a non-host tower under LH-1, how long a host late past E can still collect G instead of paying it. That window is the payout's wait at E. At the rule's ceiling of 5 in 2024–2026: under a day in 86% of lives, but in a fee spike at E (median above 5; 16% of lives) only **17% within a day and 42% within a week; median 11 days, worst 79** (since 2017: 3.5%, 15%, median 99 days, worst 545) [M].
- **What R cannot decide:** a deliberate late host's race. It wins at any R from 2 to 20, because the payout cannot confirm before E + 1 and the host can be there first.
- **What closes it:** LH-1 plus one non-host tower holding the late-sweep blob. Then G does not depend on the payout or on R. Without LH-1, nothing closes it; a fee-paying tower only raises the price to its cap.

### 1.4 The watch after E: penalty duty lasts as long as the payout waits

[C: `exit.md` 4.4 and the watch-duty row: "something holding the member's penalty file (the wallet, its locked watcher, or a tower) MUST run at least once in every watch interval W − B − A − M blocks until the channel output is spent by a payout or by a current commitment"]

- While the payout waits, every **revoked** host commitment is still a valid spend of the channel output. Only a running watcher with the penalty file answers it. A member off for longer than a watch interval with nothing watching can lose up to the whole channel (`exit.md` 5.8; O-1).
- **R sets how long that duty runs after E.** At R = 5 (and under the rule), in 2024–2026: median 0 days, 90th percentile 5.5, 99th 69, worst 79; 5.1% of lives over 30 days. Since 2017 (coarse points, which overstate): median 28 days, 90th 361, worst 545 [M].
- **"No balance is lost" therefore holds only while a penalty watcher keeps running after E until the payout confirms.**

**What the wallet and the towers must do** (for the spec pass; not made here):
- **The wallet**, at E with its payout unconfirmed: keep its locked watcher running at least once per watch interval until the channel output is spent; show "your payout is waiting for fees; keep this wallet running, or keep a tower"; and, before a person switches the device off past E, check that a non-host tower holds the penalty file (and, under LH-1, the late-sweep blob).
- **Towers**: keep a member's penalty blobs, and its late-sweep blob, **until the channel output is seen spent** by a payout or a current commitment, not until E or the order's end-height bucket (#348 7.2). A tower that bounds its storage must bound it above the payout's wait, and the member's wallet must know the bound.
- **A fee-paying tower that publishes and bumps the payout** (2.6 blob, Normal preset) ends the duty within about a day in 2024–2026 (worst 1.5 days); since 2017, 8% of lives still waited more than 30 days, when the market stayed above the preset's 50 sat/vB ceiling (4.1) [M].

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
| Spent: the member leaves alone, or one drop (334 vB: the tree path only; #344's D-feestudy-3 counts 458 vB, the path plus the channel payout, 916 sat at R = 2) | 668 | 1,670 | 3,340 | 6,680 |
| Locked per pending incoming payment, the own route's HTLC-success fee (219 vB, D-claimsafe-3) | 438 | 1,095 | 2,190 | 4,380 |
| **What it buys:** an away member's payout at E, published from E + 1 by its wallet, locked watcher or a tower, done within a day with no top-up, 2024–2026 (since 2017) [M] | 67% (17%) | 86% (32%) | 95% (52%) | 98% (69%) |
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

All figures are block medians, a factory a day, E 33 days after its start, and a payout with no top-up (the anchor-only child) **published from E + 1 by the member's wallet, its locked watcher or a tower**; with the device off and no tower nothing is published until the member returns [M, `rrec.py`].

| | Fixed R = 2 | Fixed 5 | Fixed 10 | Fixed 20 |
|---|---|---|---|---|
| Reach with the anchor alone (sat/vB) | 2.58 | 5 | 10 | 20 |
| Blocks above it, 2024–2026 (since 2017) | 48% (85%) | 26% (72%) | 18% (54%) | 11% (36%) |
| Payout at E waits > 1 day, share of lives | 33% (83%) | 14% (68%) | 5.4% (48%) | 1.7% (31%) |
| Payout at E waits > 1 week, share of lives | 24% (81%) | 9.5% (61%) | 3.2% (38%) | 0.5% (25%) |
| Wait at E, median / 90th / 99th / worst, days, 2024–2026 | 0 / 45 / 121 / 131 | 0 / 5.5 / 69 / 79 | from the rule with ceiling 10: 0 / 0.1 / 19 / 29 | ceiling 20: 0 / 0 / 3.3 / 11 |
| The same since 2017 (coarse points) | 505 / 1,505 / 1,828 / 1,864 | 28 / 361 / 509 / 545 | 0.8 / 175 / 350 / 386 | 0 / 80 / 278 / 314 |
| Longest run above it, 2024–2026, blocks (from) | 36,594 (2024-01-01), then 7,988 (2024-11-04) | 29,022 (2024-01-01), then 2,957 (2024-12-01) | 14,106 (2024-01-01), then 5,481 (2024-04-08) | 6,111 (2024-01-01), then 3,274 (2024-04-08) |

**In plain words, at R = 2:**
1. **A vanished host's away members** wait for their payouts through every stretch above 2.58 sat/vB.
   - In 2024–2026 that meant a payout at E waiting more than a week in about one factory life in four.
   - Two stretches were long: the 254 days from 1 January 2024 and the 55 days from 4 November 2024, at 72-block resolution.
   - In the 2017–2023 regime, block medians at this resolution stayed above 2.58 for years, so a payout would have waited until the member came back and paid.
   - No balance is lost; the payout stays valid. But "R pays the member's way out" holds only in calm years, and for the whole wait a host late past E can take G from a member no non-host tower covers (1.3), and the penalty watch must keep running (1.4).
2. **The free hold** is open whenever the market is above R (a pin blocks the anchor-only child, so a pinned payout reaches R, not 2.58): about half the time in 2024–2026. A pinner holds a payout at no cost until fees fall (`SOLO-TREE.md` 5).
3. **Members who are around pay.** On Normal, 47% of 100,000-sat payouts pay a top-up in 2024–2026: typically 1,162 sat, at most 10,000. Since 2017 the figure is 82%, typically 2,572.
4. **Leaving alone and the drop stall** above 2 sat/vB. That is time only: the ladder and the payouts at E carry the money.
5. **Nothing else changes.**
   - The ladder, backed rungs, penalties and LH-1's late sweep, once published, are untouched.
   - The host's forced exits cost the market at any R.
   - A fee-paying tower publishing the payout pays the gap above 2 on 41% of payouts in 2024–2026 (4.1) [M].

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
| **min(5, max(2, ⌈q90⌉))** (recommended) | 4 / 5 / 5 | **3.55 (4.61)** | **86.4% (31.6%)** | 90.5% (39.5%) | **2,258** |
| min(5, max(2, 2 × q50)) | 5 / 5 / 5 | 3.67 (4.65) | 86.4% (31.6%) | 90.5% (39.5%) | 2,340 |
| min(10, max(2, ⌈q90⌉)) | 4 / 10 / 10 | 5.30 (8.63) | 94.3% (51.2%) | 96.8% (61.4%) | 3,375 |
| min(20, max(2, ⌈q90⌉)) | 4 / 20 / 20 | 7.58 (15.26) | 97.6% (66.2%) | 99.5% (74.4%) | 4,831 |
| min(20, max(5, 2 × q90)) (D-claimsafe-2) | 8 / 20 / 20 | 10.99 (17.37) | 98.2% (69.0%) | 99.5% (75.5%) | 7,001 |

**Why this rule.**
- **It is the owner's range made adaptive.** #344 already said "the host raises R toward 5 when recent fees sit above 2". The rule says when, from data both sides can read, so it is checkable.
- **It keeps fixed 5's completions at 71% of its lock in 2024–2026.** It spends where the recent market says the payout needs it.
- **Today it gives 3** by its definition (the 12-block points of `/3m`: q90 3, max 12). The 72-block backtest reads q90 2 (q50 1, max 6). That is the owner's default, give or take one.
- **Its floor, 2,** is where R first buys anything. 0.1 and 1 reach 1.34 and 1.93 sat/vB with the anchor, the same blocks in this data (#344 2 item 3). 2 reaches 2.58.
- **Its ceiling, 5,** keeps the honest host's waste per forced exit at about 1,300 sat on average at a fixed 5 (2024–2026), against 3,500 at 10 and 8,400 at 20. The member's balance does not depend on R, but the late-host penalty of an uncovered away member and the length of the watch after E do (1.3, 1.4); 4.1 weighs the ceiling against them.
- **q90 rather than 2 × q90.** CLAIM-SAFETY doubled q90 to protect the own route against the estimate's lag (R/2 at release). With the own route closed, the margin protects nothing. q90 alone already prices the payout at a level the last 90 days cleared 90% of the time.

**Definition, for the spec pass** (not made here):
- q90 is the 90th percentile of the block median fee rate over the 90 days before the proposal, computed over the points `/api/v1/mining/blocks/fee-rates/3m` returns (about 1,090 points of about 12 blocks each), **each point weighted by its block count** (the difference of consecutive `avgHeight`, clamped to 1..400, as `market.py` loads them), the maximum over two servers not run by the host. Two wallets reading the same servers compute the same value.
- These are the same servers and history that `CLAIM-SAFETY.md` 4.6 already reads for p_min, so no new dependency is added.
- R = 1,000 × min(5, max(2, ⌈q90⌉)) sat/kvB.
- A host without that history proposes 5,000.
- A host may propose more than the rule, up to 5,000; never less. **[DEVIATION] from the owner's direction** (default 2, a term within 2 to 5, D-solo4-6): this makes the rule a floor on the host and 5 the default without history (D-rrec-8). Members enforce their own demand either way (D-rrec-3), so dropping "never less" to a "should" loses little.

**What a member may demand.**
- `min_tree_feerate` from 2,000 to 5,000 sat/kvB: the term range. A demand outside it would match no lobby.
- **The wallet's default demand** is the rule computed from its own two counted servers, less 1 sat/vB for differences in bucketing, clamped to 2..5. With fewer than two servers it demands 2.
- So a host cannot quietly offer 2 in a high-fee quarter to members whose wallets see the market.
- The tolerance also keeps honest hosts and members from refusing each other over rounding (D-rrec-3).

### 4.1 The ceiling: 5, 10 or 20, or the fee-paying towers

The question the ceiling answers is the away member's payout in a fee spike, and with it the two exposures that last as long as the payout waits: G for a member no non-host tower covers (1.3) and the penalty watch (1.4). The options, for a solo T1-4 factory with 100,000-sat channels, 2024–2026 (since 2017 in brackets) [M, `rrec.py` sections "Waits" and "tower"]. A spike is a life whose block median at E is above 5 sat/vB: 16% of lives in 2024–2026 (71% since 2017).

| Option | R rule | Host cost per member: locked; burned above the market per forced exit | Payout delay in a spike (no top-up unless a tower) | What can be lost, and when |
|---|---|---|---|---|
| **A** | min(5, max(2, ⌈q90⌉)) | 2,258 (2,935); 589 (179) | 17% within a day, 42% within a week; median 11 days, worst 79 (3.5%; median 99 days, worst 545) | For an away member with no non-host tower: G (up to 100,000) to a host late past E, for as long as the payout waits; up to the whole channel to a revoked commitment if no watcher runs during that wait. A deliberate late host takes G at any R |
| **B** | min(10, max(2, ⌈q90⌉)) | 3,375 (5,498); 1,209 (688) | 66% within a day, 80% within a week; worst 29 days (31%; worst 386) | The same losses; the window shrinks to at most 29 days in 2024–2026 |
| **C** | min(20, max(2, ⌈q90⌉)) | 4,831 (9,722); 2,176 (2,150) | 86% within a day, 97% within a week; worst 11 days (52%; worst 314) | The same losses; the window at most 11 days in 2024–2026, still months since 2017 |
| **D** | A, plus a non-host fee-paying tower that publishes the payout from E + 1 and bumps it on the Normal preset (#348 2.1, 5.1), holds the late-sweep blob (LH-1) and keeps the penalty file until the payout confirms | As A for the host. The tower (the member's subscription or the provider's pool) pays the top-up on 19% of payouts (71%): 451 sat a payout on average (3,693), 2,683 in a spike (5,213) | 99.4% within a day, worst 1.5 days (73% within a day; 8% wait over 30 days, when the market stays above the preset's 50 sat/vB ceiling) | With LH-1: no G and no balance, while one non-host tower is up; the residual is a small `to_local` in a host-chosen fee stretch (#360 3.1). Without LH-1: G less the tower's cap (about 10,000) to a host already racing. A member who declines every tower is option A |

Costs per member: "locked" is 637 vB × the mean R; "burned" is 574 vB × the mean of max(0, R − block median) over each life's blocks at that life's R (so it differs slightly from section 2's fixed-R averages, which run over all blocks). The tower is modelled as #344's Normal preset on the payout (after every 3 blocks stuck, a child bidding min(median, 50) sat/vB on a 235-vB package, at most 10% of 100,000 sat), from E + 1.

**Reading.**
- **Raising the ceiling buys time, not safety.** No ceiling up to 20 makes the payout reliable in a spike since 2017, and none stops a deliberate late host or ends the watch duty. Each step doubles the honest host's burn per forced exit (589, 1,209, 2,176 sat in 2024–2026) and raises the lock by 1,100 to 1,500 sat per member.
- **The tower does what R is being asked to do.** With 2.6 on it clears the payout within a day in a spike. What closes G (with LH-1) and carries the watch is the tower's penalty file and late-sweep blob, which any non-host tower holds, the free tier included, at no fee; the fee only buys the payout's delay [#348 5.2]. Its cost falls on the member who chose to be away, at about 450 sat a payout on average.
- **What the tower option needs:** fee-paying towers in 1.0 (owner direction 4, 2026-12-20: day one, after the payments signet run); 2.6 payout blobs on for the away member (the tower learns the path, amounts and payout script, #348 7.1); LH-1 adopted for G; and towers' retention until the channel output is spent (1.4).
- **The gap until then.** A member with no tower is option A whatever the ceiling. If fee-paying towers slip past the first real factories, a ceiling of 10 is the cheapest step that bounds the 2024–2026 waits to a month (B), at about 1,100 sat more locked and 620 sat more burned per forced exit than A.

**Recommendation (D-rrec-2): option D.** Keep the host's rule at a ceiling of 5, and give the away member's protection after E to a non-host tower: the wallet defaults to one holding the penalty and late-sweep blobs (the built-in tower is the member's own node and does not count while the device is off), offers 2.6 payout publishing to a member who may be away at E (D-rrec-10), warns at E when no non-host tower holds the penalty and late-sweep blobs (or the payout blob, for a member who turned 2.6 on), and keeps its locked watcher running until the payout confirms. Revisit to B if fee-paying towers are not in the first real-network release.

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
  - the vectors of `SOLO-TREE.md` 5a (SOLO-RT) at 2,000 and 5,000 sat/kvB beside 100, 1,000 and 10,000;
  - **the watch after E** (1.4): the market held above R from E, the payout unconfirmed, the member's wallet locked; the host publishes a revoked commitment at E + k; the locked watcher penalises it. And the same with the wallet off and a tower holding the penalty blob past the order's end-height bucket;
  - **the late host against an uncovered member** (1.3): with no non-host tower, a host commitment broadcast at E + 1 replaces the unconfirmed payout and the member receives b; with a tower holding the late-sweep blob (once LH-1 is built), the member receives b plus `to_local` less the sweep's fee.

## 6. The model, and what the data can carry

**Data** [M]. #344's saved copies of mempool.space's `/api/v1/mining/blocks/fee-rates/{3m,3y,all}`, fetched 2026-12-20:
- `3m`: sha256 `e24b2f9cb79c67ac98217ed657b36dc7894354375efeb7208d092e34f9847fca`;
- `3y`: `7716ac63dd62f2bddef09844149490c20c70abbcba2a6455a5794501f6f54172`, 157,038 blocks from 2024-01-01, points of about 72 blocks;
- `all`: `ace25d4c7741c7422654587f17114d65d968d7e3330f44eb2d77cb738a020f72`, 534,750 blocks from 2017-01-01, points of about 147 blocks.

The loading is `market.py`'s, repeating each point over its blocks.

**Runs.**
- `python3 -I tools/claimsafe/rrec.py <3y.json> 1704067200` and `... <all.json> 1483228800`. Each takes a few minutes. Round 1 added the "Waits" section (wait percentiles to the end of the data, spike lives, burn per forced exit at each life's R) and the "tower" section (the Normal preset bumping from E + 1); the rules now apply ⌈⌉ as defined (no figure changed: the medians are whole sat/vB).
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
| `TOWER-FEE.md` (#348) 3.5, 5.3 | Pool sizing at the rule's R (19% of payouts need the tower's coin in 2024–2026, 71% since 2017) rather than R = 0.1 |
| `watchtower.md`, `TOWER-FEE.md` (#348) 7.2 | Penalty and late-sweep blobs kept until the channel output is spent, not until E or the order's end-height bucket (1.4) |
| `exit.md` 4.4, 6.6; the wallet | After E with the payout unconfirmed: the locked watcher keeps running; the warning when no non-host tower holds the penalty and late-sweep blobs, or the payout blob where 2.6 is on (1.4, 4.1, D-rrec-10) |
| `channel.md` CN-15 | No change: `commit_feerate` ≥ R follows R |

## 8. Decisions

- `D-rrec-1 [OPTIONS] The default R on solo-tree factories on real networks — #344 and #350: default 2 sat/vB, terms 2 to 5 (owner direction 2026-12-20, tentative); CLAIM-SAFETY D-claimsafe-2: min(20, max(5, 2 × q90)) — options: fixed 2; fixed 5; min(5, max(2, ⌈q90⌉)); min(10, max(2, ⌈q90⌉)); min(20, max(2, ⌈q90⌉)); D-claimsafe-2 — choice: min(5, max(2, ⌈q90⌉)), q90 over the block-weighted 12-block points of the last 90 days, the maximum over two counted servers. After the package (#359) R touches no payment and no claim; it buys an away member's payout at E, the end of a free hold, and, through the payout's wait, the late-host penalty of an away member no non-host tower covers and the length of the watch after E (1.3, 1.4). The rule matches fixed 5's payouts within a day (86.4% against 86.5%, 2024–2026, given a publisher from E + 1) at a mean R of 3.55, gives 3 today, and stays in the owner's range. Scoped to factories without a timed layer, and to (b′) for the own route — revisit with measured exit rates and signet's payouts, if the owner picks (b), for a timed layer (1.1), or with D-rrec-2.`
- `D-rrec-2 [OPTIONS] The ceiling, and who covers the away member after E — options (4.1): A ceiling 5 (host lock 2,258, burn 589 per forced exit; in a spike 17% within a day, worst 79 days, 2024–2026); B ceiling 10 (3,375; 1,209; 66%, worst 29 days); C ceiling 20 (4,831; 2,176; 86%, worst 11 days); D ceiling 5 plus a non-host fee-paying tower publishing and bumping the payout, holding the late-sweep blob and the penalty file (host as A; the tower pays about 451 sat a payout; 99.4% within a day in a spike, worst 1.5 days). Under A, B and C an away member with no non-host tower can lose G (up to 100,000 sat) to a host late past E for as long as the payout waits, and needs a penalty watcher running for that long; a deliberate late host takes G at any R — choice: D. Raising the ceiling buys time at a doubling burn and closes neither exposure; a non-host tower closes both (G only with LH-1). Until fee-paying towers ship, a member with no tower is A — revisit to B if fee-paying towers are not in the first real-network release, if LH-1 (#360) is not adopted, or with measured tower coverage of away members.`
- `D-rrec-3 [OPTIONS] What a member may demand, and its default — options: a fixed floor of 2; the rule from the member's own two counted servers, exactly; the same less 1 sat/vB, clamped to 2..5; no default demand — choice: the range 2,000..5,000 sat/kvB, defaulting to the member's own rule less 1 sat/vB (2 with fewer than two servers). Exactly the rule would refuse honest hosts over bucketing; a fixed 2 lets a host offer 2 in a high-fee quarter. The servers are those p_min already reads — revisit if servers' histories differ by more than 1 sat/vB at the 90th percentile.`
- `D-rrec-4 [UNCLEAR] Signet R and #350's range — D-claimsafe-8: R = 0.1 on signet; #350's gz_xso_r_term accepts 2,000..5,000 on every network — options: one range everywhere (signet at 2: costs nothing in coins, but leaves the owner's 0.1 signet rule); per-network ranges — choice: per network: real factories the rule within 2,000..5,000; signet and testnet default 100 within 100..5,000; one signet lobby each at 2,000 and 5,000 — revisit at solo-6, where the terms are first proposed.`
- `D-rrec-5 [OPTIONS] The host-funded HTLC-success fee for the own route (D-claimsafe-3) — it locks 219 × R per pending incoming payment (438 sat at R = 2, 1,095 at 5) for a route that under (b′) and the drop's grace a withheld payment never takes — options: keep it; keep the zero-fee HTLC-success (CN-12) and drop the own route — choice: none here; flagged for the owner with D-claimsafe-24, since the rule lowers its cost from D-claimsafe-2's 1,095..4,380 to 438..1,095 — revisit with the owner's answer on the own route.`
- `D-rrec-6 [DEVIATION] "Reasonable for most times" — designer: the kickoff's fee "reasonable for most times" (1242/1:701, register row 193) — the rule's ceiling of 5 is above the block median in 74% of blocks in 2024–2026 but only 28% since 2017; options: accept (above R the payee's child, the presets and the fee-paying tower pay, register row 193's principle); a ceiling of 10 or 20 (D-rrec-2) — choice: accept; R is the host's prepaid share, and above it whoever wants the payout confirmed pays, which the owner set as the principle on 2026-12-07; the designer's own answer for the coinless client in a spike is the host's obligation to publish (:703-705), which LH-1 and a non-host tower enforce — revisit with D-rrec-2.`
- `D-rrec-7 [UNCLEAR] Model limits — averaged points of 72 and 147 blocks, whole sat/vB, the median as clearing line, no attacker, exit rates unknown; q90 reads lower on coarse points (2 against 3 today); the tower is modelled as one preset with no competitor — choice: report the backtest as indicative and per event; the rule's definition uses the 12-block history the wallet already reads — revisit with block-by-block data or signet measurements.`
- `D-rrec-8 [DEVIATION] The rule as a floor on the host — owner direction (D-solo4-6): default 2, a term within 2 to 5 — options: the host may not propose less than the rule, and proposes 5 without history; the rule as a "should", enforced only by members' demands (D-rrec-3); the owner's fixed default 2 — choice: the floor, so a host cannot offer 2 in a high-fee quarter to members whose wallets see no history; members' demands cover most of it, so the "should" form loses little — revisit with the owner's final answer on term 32.`
- `D-rrec-9 [UNCLEAR] Towers' retention and the wallet's default tower after E — exit.md 4.4 requires a watcher until the channel output is spent; #348 orders carry an end-height bucket — options: towers keep penalty and late-sweep blobs until the output is seen spent; a bounded retention the wallet knows and warns about; leave it to the order's bucket — choice: until spent, or a stated bound the wallet checks above the payout's expected wait; the wallet defaults to one non-host tower holding the penalty and late-sweep blobs for a member who may be away at E and warns when none holds them (whether 2.6 payout publishing is on is D-rrec-10) — revisit in watchtower.md's spec pass and #348's order format.`
- `D-rrec-10 [OPTIONS] 2.6 payout publishing in the wallet's default tower — #348 5.2: the free tier "does not turn 2.6 publishing on by itself" (it costs 2.6's privacy: the tower learns the path, amounts and payout script, #348 7.1); option D's delay figures (99.4% within a day in a spike) need it on — options: on by default for a member who may be away at E; off, as #348, with the wallet offering it to such a member at join and before E; off with no offer — choice: off by default, as #348 5.2, and offered: the safety part (penalty file and late-sweep blob) needs no 2.6, and the privacy cost is the member's to accept; a member who declines has A's payout delay but not A's exposure to G (with LH-1) or to the watch — revisit if measured opt-in among away members is low, or with #348's final free tier.`

Nothing here is milestone-only: R and the payouts at E are the solo tree's, which stays for the real 1.0's solo slots; a timed layer needs its own pass (1.2). No journal record code, field number, signer rule id or rule-registry id is used.
