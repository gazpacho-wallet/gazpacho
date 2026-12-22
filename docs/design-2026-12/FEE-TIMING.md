# Fee timing: reserves in dollars, fee regimes, weekly lows, detection

Design study, 2026-12-22, job `feetime`. **SAFE lane, documents only.** It changes no spec, code or test. It adds read-only analysis scripts under `tools/feetime/` (fee history in, tables out). Its proposals touch the inputs of the safety rule (the shown floor) and the host's operations, so they are for review and the owner. Nothing here is adopted.

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

It answers the owner's question of 2026-12-21: what the reserves are worth in dollars at BTC $50k, $100k and $200k, who holds them, and which fee rates make them matter; and whether mempool trends, past years and weekly or daily patterns (for example the Sunday 2 AM ET low) help to **detect** and **mitigate** the fee-spike problems: a host cheating in a spike, payouts above R, and claim races.

Marks, as in `README.md`: **[M]** measured here from public block data (sections 2 to 4); **[C]** spec or design note on main at `b2f60dc5`; **[B]** an open branch's note, named with its PR; **[I]** inferred or computed here; **[U]** not checked first-hand; **[P]** proposed here.

## Contents

0. The answer
1. The reserves in dollars
2. Fee regimes, 2017 to 2026
3. Weekly and daily patterns
4. Detection and mitigation
5. What the data cannot carry
6. Decisions
7. Reproducing

---

## 0. The answer

**Six findings** [M unless marked]:

1. **The host's prepaid amounts are small in dollars. The member's claim money is not.** Per member, at BTC $100k, P(R) is $0.49 to $2.74 (R = 2 to 20). The tree path's prepaid fees are $1.25 to $12.50 for T1-4's 625 vB, and $0.67 to $6.68 for the solo tree's 334 vB. A tower top-up averages $0.45 a payout (2024–2026). The member's claim at the floor is $50 to $78 (p_min 50,000 to 78,000 sat), and $142 at the worst stretch since 2017. The optional host allowance is $56 to $89. The claim money is roughly 20 to 160 times P(R). **What matters in a spike is the floor, not R.** [I, section 1]
2. **Fee regimes have changed sharply.** Since 2017 the block median was above 5 sat/vB 61% of the time, above 100 12%, and above 300 2.1%. In 2025 it was above 5 only 7.6% of the time, and in 2026 1.8%. The last stretch above 30 sat/vB was in November 2024. The floor's level (a 72-block stretch above 163 sat/vB, the 50,000 floor) held in 32% of 2017's windows, 0 to 6% in each year from 2018 to 2024, and never since mid-2024. The spikes since 2017 lasted from 1 to about 20 days above 100 sat/vB, and up to 39 days above 300 (2017–2018). The 2024 halving peak (a 72-block level of 506) was the sharpest. (Section 2.)
3. **The weekly low is real, large and stable.** Weekday 09:00 to 16:00 ET is up to 63% above the week's average hour. Sunday 00:00 to 08:00 ET is 26% to 39% below it. In every year since 2017, weekends were 16% to 51% cheaper than weekdays, and nights (00:00 to 06:00 ET) 10% to 31% cheaper. Each year's hour-of-week profile correlates 0.65 to 0.88 with the other years'. The Sunday 2 AM ET low holds: Sunday 03:00 and 19:00 ET tie as the cheapest hours of the pooled week (−39%). (Section 3.)
4. **Spikes begin on weekday working hours.** Of 414 spike onsets, 77% began Monday to Friday between 06:00 and 18:00 ET, and only 3.6% on a Sunday. **Timing cannot defend against a cheating host**, though. The host picks a stretch that is already under way. Such stretches last days to months, and a 40% weekend dip does not bring a 300 sat/vB stretch anywhere near R or the floor's level. (Sections 3.3, 4.4.)
5. **Timing can schedule the host's routine actions.** The ones with no deadline are tree publication, sweeps, payout pushes and top-ups, and renewals. Acting every night between 22:00 and 04:00 ET saved 7% to 26% of the fee in every year (about 15% on average). A Sunday-night slot (Sunday 00:00 to 04:00 ET in 7 of 10 years, chosen each time on the other years) saved 11% to 56% in 9 of 10 years, but cost 7% more in 2023. Per 625-vB tree path, that was about 4,500 sat in 2024 and 180 to 310 sat in 2025–2026. At R = 2, a payout's block median was within R 77% of the time in 2026, against 94% on Sunday nights. **An end date E cannot be aimed at a weekend 30 days ahead**: the chain's clock drifts by ±1 to 2 days (10th to 90th percentile). Schedule the push, not E. (Sections 3.4 to 3.6.)
6. **Spikes can be seen coming, partly.** A 6-block median above X was still above X about 10 hours later in 69% to 88% of cases. Mempool depth gives an early warning. When at least 1 MvB above X sat in the mempool while blocks were still at or below X, a 12-hour stretch above X followed within 48 hours in 41% to 57% of cases, against a base rate of 3% to 13%. With 3 MvB it followed in 57% to 89% of cases (4 to 22 times the base rate). Such a reading warned of 24% to 59% of the stretches. The note proposes a five-level monitor (section 4.2), actions at each level (4.3) and alerts tagged with the fee level that point to a host cheating (4.4). **New:** the depth input, the levels, the host's scheduling and pausing, and the tags. **Already designed:** R, the floor, the presets, holds, `payment_at_risk`, the drop, LH-1 and towers (4.5).

**Recommendations** [P], each a D-feetime row (section 6):
- adopt the monitor's five levels with depth warnings (D-feetime-1, -2);
- host routine, no-deadline actions run in the nightly 22:00–04:00 ET window, and in Sunday 00:00–04:00 ET when a week's slack allows (D-feetime-3);
- do not aim E (D-feetime-4);
- at level 3 and above, the wallet recomputes the shown floor upward at once (D-feetime-5), and the host pauses new factories and offers renewal instead of on-chain payouts (D-feetime-6);
- tag the existing incident events with the fee level and count them per host (D-feetime-7).

---

## 1. The reserves in dollars

Every amount is per member unless the row says otherwise. Sizes and amounts are quoted from the notes in the "Source" list below; `tools/feetime/usd.py` prints the table [I].

| Item | sat | BTC $50k | BTC $100k | BTC $200k | Who holds it | Locked or spent |
|---|---|---|---|---|---|---|
| **P(R)**, the channel payout reserve, R = 2 | 490 | $0.24 | $0.49 | $0.98 | the host funds it; it sits in each channel output for the factory's life | spent at the payout (fee 124·R + the 240-sat anchor) |
| P(R), R = 5 | 865 | $0.43 | $0.86 | $1.73 | as above | as above |
| P(R), R = 10 | 1,490 | $0.74 | $1.49 | $2.98 | as above | as above |
| P(R), R = 20 | 2,740 | $1.37 | $2.74 | $5.48 | as above | as above |
| **Tree path prepaid, T1-4** (625 vB, one member's whole path), R = 2 / 5 / 10 / 20 | 1,250 / 3,125 / 6,250 / 12,500 | $0.62 / $1.56 / $3.12 / $6.25 | $1.25 / $3.12 / $6.25 / $12.50 | $2.50 / $6.25 / $12.50 / $25.00 | the host (from the funding) | spent only if that path goes on chain |
| T1-4, per member when the whole tree pays out (501/4 + 124 vB), R = 2 / 5 / 10 / 20 | 498 / 1,246 / 2,492 / 4,985 | $0.25 / $0.62 / $1.25 / $2.49 | $0.50 / $1.25 / $2.49 / $4.99 | $1.00 / $2.49 / $4.98 / $9.97 | the host | spent at E |
| **Solo tree path prepaid** (334 vB), R = 2 / 5 / 10 / 20 | 668 / 1,670 / 3,340 / 6,680 | $0.33 / $0.83 / $1.67 / $3.34 | $0.67 / $1.67 / $3.34 / $6.68 | $1.34 / $3.34 / $6.68 / $13.36 | the host | spent only if the path goes on chain |
| **Tower top-up per payout**, average 2024–2026 | 451 | $0.23 | $0.45 | $0.90 | the non-host tower's pool (the member's subscription or the provider's pool) | spent only when the payout needs a child |
| the same since 2017; in a spike 2024–2026 (since 2017) | 3,693; 2,683 (5,213) | $1.85; $1.34 ($2.61) | $3.69; $2.68 ($5.21) | $7.39; $5.37 ($10.43) | the tower's pool | spent |
| **The member's claim at the floor**, p_min = 50,000 (claim rung rate 2L = 327 sat/vB; 72-block level L = 163) | 50,000 | $25.00 | $50.00 | $100 | the member, out of the payment itself | spent only on an on-chain claim (at most p − 330 as fee) |
| at p_min = 67,000 (2L = 439; L = 219) | 67,000 | $33.50 | $67.00 | $134 | as above | as above |
| at p_min = 78,000 (2L = 511; L = 255) | 78,000 | $39.00 | $78.00 | $156 | as above | as above |
| at the worst stretch since 2017 (2L = 932; L = 466) | 141,994 | $71.00 | $142 | $284 | as above | as above |
| **The optional host allowance F** at the 50,000 floor (CLAIM-FUTURE B2) | 55,950 | $27.98 | $55.95 | $112 | the host, inside the payment output while a small payment is pending | only the claim's fee above the plain rung; the rest returns to the host |
| F at the 78,000 floor | 89,000 | $44.50 | $89.00 | $178 | as above | as above |

**Source** for each row: P(R) = ⌈125·R⌉ + 240 [C: `spec/terms.md` 4.4; `DESIGN-2-BUILD.md` 1.4]. The 625-vB T1-4 path and the 334-vB solo path [C: `CLAIM-SAFETY.md` line 179; `tools/claimsafe/costs.py`], and the 501-vB tree [B: #344 5]. The tower's figures [B: #363 `R-RECONCILE.md` option D]. p_min = 330 + 152 × 2L, the 50,000 / 78,000 table values, the series-only 67,000 and the worst stretch's 141,994 [C: `CLAIM-SAFETY.md` 9.1 item 5; B: #355 `CLAIM-FLOOR.md` 5.2]. F [C: `CLAIM-FUTURE.md` 3.4].

**One transaction at a market rate**, in sat and in dollars at $100k [I]:

| Size | 1 sat/vB | 5 | 20 | 50 | 100 | 300 |
|---|---|---|---|---|---|---|
| Channel payout, 124 vB | 124 ($0.12) | 620 ($0.62) | 2,480 ($2.48) | 6,200 ($6.20) | 12,400 ($12.40) | 37,200 ($37.20) |
| Payout + the member's child, 235 vB | 235 ($0.23) | 1,175 ($1.18) | 4,700 ($4.70) | 11,750 ($11.75) | 23,500 ($23.50) | 70,500 ($70.50) |
| Claim rung, 152 vB | 152 ($0.15) | 760 ($0.76) | 3,040 ($3.04) | 7,600 ($7.60) | 15,200 ($15.20) | 45,600 ($45.60) |
| T1-4 path, 625 vB | 625 ($0.62) | 3,125 ($3.12) | 12,500 ($12.50) | 31,250 ($31.25) | 62,500 ($62.50) | 187,500 ($188) |

**Which fee rates make each one matter** [I, with section 2's shares]:
- **P(R) and the tree's prepaid fees** matter once the market is **above R** (2 to 5). Above it, the payout needs a top-up, from the member or a tower (row 193; #344). The median was above 5 sat/vB 61% of the time since 2017, 73% in 2024, 7.6% in 2025 and 1.8% in 2026 (2a).
- **The presets' rate ceilings** are 20 for Low, 50 for Normal (the default and the tower's) and 200 for High [B: #344]. Above a ceiling, the payout waits. The median was above 20 in 33% and above 50 in 21% of blocks since 2017, and in none since 2025 (2a).
- **The floor** matters when the median holds **above L = (p_min − 330)/304 for 72 blocks** (12 hours). That is 163 sat/vB for 50,000 and 255 for 78,000. Since 2017 such stretches came only in 2017, 2018, 2020–2021, 2023 and 2024 (2c).
- **The worst stretch** reached a 72-block level of 466 (2017–2018, 141,994 sat). The 2024 halving reached 506 on the 72-block series, which already sets #355's 60- and 90-day rows.

**Who holds what, in one line each** [C, B]:
- **The host** locks P(R) and the tree's prepaid fees for the factory's life. It spends them only when transactions go on chain. Its capital cost is a few sat per member per month [B: #363 0 item 2].
- **The member** holds nothing locked for fees. It pays from its own payout above R (from E), and from the payment's own value for a claim.
- **A tower** spends from its pool only on top-ups.
- **The allowance F** is the host's, locked only while a small payment is pending.

---

## 2. Fee regimes, 2017 to 2026

**Data** [M]. Two sets, both from mempool.space, the source #310, #344 and #355 already use:
- the block-group series `/api/v1/mining/blocks/fee-rates/all` (groups of about 147 blocks) and `/3y` (about 72 blocks from 2024), fetched 2026-12-22;
- **block-level medians**: `/api/v1/blocks/<height>` returns 15 consecutive blocks with each one's median and fee range. One 15-block chunk was fetched in every 4, a quarter of all blocks: 133,768 blocks from 2017-01-01 to 2026-12-22, in 8,918 chunks. Each block's rate is its fee range's 50th percentile, floored at 0.1 sat/vB. The source rounds sub-1 rates to 0 in part of 2025–2026, so those years' rates are quantised (section 5).

### 2.1 Share of time above each rate (block-level sample)

| Year | Blocks sampled | Median of block medians | > 5 | > 10 | > 20 | > 50 | > 100 | > 300 |
|---|---|---|---|---|---|---|---|---|
| 2017 | 13,986 | 136 | 96.4% | 94.0% | 91.8% | 86.1% | 68.7% | 14.2% |
| 2018 | 13,627 | 8 | 64.6% | 39.2% | 22.8% | 12.3% | 9.4% | 4.1% |
| 2019 | 13,560 | 16 | 71.1% | 59.8% | 41.1% | 18.9% | 5.7% | 0.0% |
| 2020 | 13,305 | 21 | 78.8% | 69.6% | 51.0% | 30.9% | 12.0% | 0.2% |
| 2021 | 13,170 | 10 | 66.3% | 48.2% | 38.8% | 27.1% | 11.0% | 0.0% |
| 2022 | 13,290 | 7 | 60.6% | 34.0% | 6.6% | 0.0% | 0.0% | 0.0% |
| 2023 | 13,500 | 16.9 | 86.1% | 70.1% | 43.1% | 18.2% | 9.2% | 1.3% |
| 2024 | 13,371 | 11.0 | 73.1% | 52.3% | 32.6% | 9.3% | 3.5% | 0.4% |
| 2025 | 13,269 | 2.0 | 7.6% | 1.0% | 0.2% | 0.0% | 0.0% | 0.0% |
| 2026 | 12,690 | 1 | 1.8% | 0.1% | 0.0% | 0.0% | 0.0% | 0.0% |
| **All** | 133,768 | 9.0 | **61.2%** | 47.3% | 33.3% | 20.7% | **12.3%** | **2.1%** |

### 2.2 The longest sustained stretch above each rate

The all-time group series, per block. Each cell gives the longest stretch in days, with the number of stretches of 12 hours or more in brackets. A stretch counts in the year it starts, so 2017's run continues into 2018.

| Year | > 5 | > 10 | > 20 | > 50 | > 100 | > 300 |
|---|---|---|---|---|---|---|
| 2017 | 553 d (1) | 445 d (1) | 437 d (1) | 427 d (1) | 95 d (20) | 13.3 d (9) |
| 2018 | 65 d (9) | 27.6 d (29) | 4.8 d (13) | 3.3 d (5) | 3.2 d (2) | 13.7 d (2) |
| 2019 | 181 d (8) | 137 d (22) | 106 d (18) | 20.0 d (12) | 3.1 d (7) | — |
| 2020 | 465 d (4) | 386 d (14) | 70 d (17) | 12.1 d (29) | 9.5 d (9) | — |
| 2021 | 13.1 d (22) | 4.8 d (5) | 148 d (5) | 25.8 d (15) | 6.5 d (9) | — |
| 2022 | 52 d (23) | 25.1 d (22) | 1.0 d (3) | — | — | — |
| 2023 | 546 d (4) | 161 d (24) | 103 d (16) | 38.7 d (9) | 11.9 d (6) | 2.2 d (2) |
| 2024 | 21.6 d (13) | 41.7 d (14) | 23.1 d (16) | 10.1 d (10) | 5.2 d (6) | 0.9 d (1) |
| 2025 | 4.0 d (7) | — | — | — | — | — |
| 2026 | — | — | — | — | — | — |

On the finer 3-year series (about 72 blocks), 2024's longest stretches are 7.6 days above 50, 4.6 above 100 and 0.9 above 300. 2025's longest above 10 was 0.9 days, and 2026 never went above 10 for 12 hours.

### 2.3 The floor's quantity: the 72-block level L72

L72 is the lowest block median over 72 consecutive blocks. That is the level a stretch must hold for the hold's ladder to be outbid (`CLAIM-SAFETY.md` 9.1 item 5). The table gives the share of 72-block windows with L72 above each rate, on the all-time series; 2024 to 2026 are on the 72-block series.

| Year | > 2 | > 5 | > 20 | > 50 | > 100 | > 163 (50k floor) | > 219 (67k) | > 255 (78k) | > 466 (worst) | Highest L72 |
|---|---|---|---|---|---|---|---|---|---|---|
| 2017 | 100% | 100% | 100% | 100% | 72.2% | 32.0% | 21.5% | 16.4% | 1.86% | 932 |
| 2018 | 100% | 94.6% | 19.6% | 12.1% | 8.5% | 6.1% | 5.7% | 5.3% | 0 | 458 |
| 2019 | 100% | 95.5% | 42.1% | 15.8% | 2.7% | 0 | 0 | 0 | 0 | 163 |
| 2020 | 100% | 97.8% | 62.0% | 27.2% | 5.7% | 1.26% | 0.28% | 0 | 0 | 226 |
| 2021 | 100% | 69.4% | 46.0% | 27.1% | 4.2% | 1.47% | 0.31% | 0 | 0 | 244 |
| 2022 | 99.6% | 70.4% | 0.4% | 0 | 0 | 0 | 0 | 0 | 0 | 27 |
| 2023 | 100% | 96.4% | 36.0% | 18.0% | 7.7% | 3.97% | 2.14% | 0.97% | 0 | 435 |
| 2024 (72-block series) | 98.7% | 68.8% | 27.6% | 7.2% | 1.9% | 0.57% | 0.40% | 0.13% | 0.11% | 506 |
| 2025 | 24.9% | 1.3% | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 11 |
| 2026 | 1.0% | 0.1% | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 6 |

(The all-time series gives 2024 a highest L72 of 875, because its 147-block groups average over the halving block's outliers. The 72-block series' 506 is #355's figure.)

### 2.4 The spike catalogue

A spike here is a run with the group median above 100 sat/vB (gaps under 2 days merged) and a peak of at least 150. The wider runs above 20 that contain them come from the same script.

| Spike | Dates (UTC) | Days > 100 | Days > 300 | Peak group median | Highest sampled block median | Highest L72 | The run above 20 that contains it |
|---|---|---|---|---|---|---|---|
| 2017, spring–summer | 2017-02-21 to 07-29 | 163 | 11.0 | 337 | 563 | 337 | 2017-01 to 2018-02 (438 days above 20) |
| 2017-08/09 | 2017-08-09 to 09-13 | 36.3 | 4.1 | 411 | 884 | 411 | same |
| **2017-12** | 2017-10-27 to 12-02; **2017-12-04 to 2018-01-26** | 35.0; **60.1** | 4.3; **38.8** | 693; **932** | 1,500; 1,403 | 693; **932** | same |
| 2019-05/06 | 2019-05-27 to 06-05 | 6.3 | 0 | 163 | 214 | 163 | 2019-03-27 to 07-27 (125 days) |
| 2020-05 | 2020-05-14 to 05-23 | 5.8 | 0 | 156 | 240 | 156 | 2020-04-29 to 06-06 |
| 2020-10/11 | 2020-10-27 to 11-07 | 9.5 | 0 | 226 | 359 | 226 | 2020-07-07 to 2021-06-05 (323 days) |
| **2021-04/05** | 2021-04-16 to 04-30 | 9.3 | 0 | 244 | 292 | 244 | same |
| **2023-05** (BRC-20) | 2023-05-05 to 05-11 | 6.1 | 1.0 | 435 | 682 | 435 | 2023-04-26 to 06-30 (60 days) |
| 2023-11 | 2023-11-09 to 11-19 (two runs) | 4.2 | 0 | 202 | 343 | 202 | 2023-11-03 to 2024-02-17 (108 days) |
| **2023-12** | 2023-12-05 to 12-08; **2023-12-13 to 2024-01-02** | 2.7; **19.8** | 0; **2.2** | 203; **346** | 376; 670 | 203; **346** | same |
| **2024-04 halving** | 2024-04-20 to 04-25 | 5.2 | 0.9 | 875 (147-block groups); 1,192 (72-block) | 2,892 | 506 (72-block) | 2024-04-09 to 05-08 (28 days) |
| 2024-06 | 2024-06-07 to 06-08 | 1.1 | 0 | 222 (72-block: 397) | 540 | 222 | 2024-05-29 to 06-21 |
| **Later** | none: no group median above 52 after October 2024 and none above 30 after November 2024; 2025's highest L72 is 11, 2026's 6 | — | — | — | — | — | — |

**The shape of a spike** [M]. The block-level peaks run 1.2 to 3.3 times the group peaks, so single blocks are far spikier than any 12-hour level. Above 100 sat/vB, spikes last from 1 day (2024-06) to about 20 days (2023-12), and 60 days in 2017–2018. Above 300 they last at most about 2 days after 2018. Every spike since 2019 sits inside a run above 20 sat/vB lasting weeks to months.

### 2.5 Which thresholds matter for what

| Threshold | What it decides | How often since 2017 (2024; 2025–2026) | Source |
|---|---|---|---|
| **Above R (2 to 5)** | a payout pre-signed at R needs a top-up from the member or a tower | median > 5: 61% of blocks (73%; 2–8%) | [C] row 193; [B] #344, #363 |
| **20 / 50 / 200** (the presets' ceilings) | Low, Normal (and the tower) or High stops raising, and the payout waits | > 20: 33% (33%; ≤ 0.2%); > 50: 21% (9%; 0) | [B] #344; [C] `exit.md` 6.4a |
| **L72 > 163 / 255** | the 50,000 / 78,000 floor's stretch: a payment near p_min can be waited out | 2017: 32% / 16%; 2018–2024: 0–6% / 0–5%; 2025–2026: 0 | [C] `CLAIM-SAFETY.md` 9.1; [B] #355 |
| **L72 > 466** | the worst stretch's level, P_none's margin (150,000) | 2017: 1.9%; 2024: 0.11% (72-block); else 0 | [B] #355 |
| **Above about 9 blocks over R** | an own route below p_min is lost (closed in practice under (b′)) | — | [C] `CLAIM-SAFETY.md` 1.5 |

**For the floor**, only the 72-block level counts (12 hours sustained). Spikes of single blocks (2.4's block peaks) do not move it. **For the tower**, the Normal ceiling of 50 sets its bill and its waits [B: #363 option D]. **For R**, the question is only whether the market sits above 2 to 5, which held most of the time until 2024 and rarely since.

---

## 3. Weekly and daily patterns

**Method** [M, `tools/feetime/season.py`]. Each sampled block's rate is divided by a **local reference**: the median of the sampled blocks' rates within 3.5 days either side. A spike, a trend or a regime change therefore cannot pose as a weekly pattern. Each hour of the week gets the geometric mean of that ratio, centred so that the week's average hour reads 0. US Eastern time includes daylight saving.

### 3.1 Heatmaps

**US Eastern time, all years (2017–2026) pooled** (%; negative is cheaper):

| Day | 00 | 01 | 02 | 03 | 04 | 05 | 06 | 07 | 08 | 09 | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 | 22 | 23 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Mon | -34 | -33 | -27 | -22 | -24 | -18 | -15 | -11 | +7 | +26 | +31 | +41 | +36 | +37 | +47 | +31 | +25 | +21 | +4 | -4 | -8 | -10 | -7 | -12 |
| Tue | -8 | -25 | -11 | -10 | -8 | -7 | -5 | +7 | +19 | +41 | +28 | +46 | +44 | +47 | +53 | +33 | +18 | +11 | +10 | -2 | -1 | -11 | -6 | -12 |
| Wed | -13 | -16 | -8 | -5 | -3 | +5 | -3 | +9 | +19 | +46 | +48 | +46 | +57 | +41 | +36 | +24 | +25 | +24 | +14 | +4 | -6 | -11 | -5 | -7 |
| Thu | -8 | -12 | -8 | -5 | -2 | +3 | +12 | +12 | +26 | +44 | +47 | +49 | +51 | +63 | +50 | +39 | +35 | +27 | +21 | +3 | -1 | -8 | -7 | -10 |
| Fri | -9 | -5 | -6 | -3 | +2 | +6 | +9 | +8 | +27 | +49 | +55 | +45 | +56 | +62 | +52 | +49 | +35 | +22 | +12 | +6 | -0 | -1 | -13 | -9 |
| Sat | -17 | -26 | -22 | -17 | -16 | -15 | -6 | -12 | -10 | +2 | -2 | -7 | +1 | -3 | -1 | +0 | -3 | -14 | -18 | -28 | -34 | -30 | -31 | -29 |
| Sun | -34 | -33 | -37 | **-39** | -32 | -33 | -26 | -37 | -19 | -13 | -9 | -9 | -13 | -23 | -19 | -22 | -22 | -26 | -24 | **-39** | -34 | -31 | -33 | -35 |

**US Eastern time, 2024–2026**:

| Day | 00 | 01 | 02 | 03 | 04 | 05 | 06 | 07 | 08 | 09 | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 | 22 | 23 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Mon | -24 | -26 | -18 | -10 | -11 | -18 | -11 | -4 | +2 | +5 | +32 | +58 | +53 | +52 | +77 | +41 | +36 | +9 | +20 | -6 | -2 | -19 | -10 | -7 |
| Tue | -7 | -33 | -18 | -9 | -11 | -16 | -6 | +11 | +25 | +21 | +16 | +35 | +49 | +41 | +43 | +36 | +21 | +6 | +18 | -4 | -11 | -20 | -14 | -22 |
| Wed | -23 | -34 | -12 | +2 | -8 | +10 | -9 | -1 | +3 | +28 | +40 | +56 | +61 | +46 | +30 | +4 | +23 | +2 | +5 | +5 | -20 | -20 | -14 | -5 |
| Thu | -15 | -25 | -22 | -7 | +0 | +0 | -4 | +3 | +11 | +12 | +23 | +50 | +44 | +69 | +56 | +51 | +30 | +23 | +19 | +3 | -21 | -20 | -19 | -11 |
| Fri | -18 | -15 | -8 | -8 | -15 | -0 | +12 | +6 | +17 | +36 | +63 | +49 | +68 | +79 | +86 | +76 | +52 | +47 | +24 | +12 | +13 | -1 | -18 | -9 |
| Sat | -12 | -11 | -22 | -23 | -13 | -18 | +2 | -17 | -16 | +8 | +2 | -2 | +7 | -0 | -4 | +19 | +5 | -2 | -12 | -20 | -31 | -24 | -30 | -34 |
| Sun | -34 | -34 | -34 | -30 | -16 | -32 | -24 | -36 | -16 | -19 | -6 | -1 | -1 | -18 | -5 | -17 | -25 | -24 | -25 | -21 | -20 | -20 | -32 | -32 |

**UTC, all years pooled**:

| Day | 00 | 01 | 02 | 03 | 04 | 05 | 06 | 07 | 08 | 09 | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 | 22 | 23 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Mon | -37 | -36 | -26 | -34 | -34 | -36 | -29 | -26 | -21 | -22 | -16 | -10 | -4 | +28 | +23 | +38 | +43 | +30 | +51 | +31 | +34 | +19 | +8 | -4 |
| Tue | -1 | -8 | -14 | -9 | -11 | -21 | -12 | -8 | -13 | -9 | -0 | -0 | +10 | +43 | +28 | +41 | +52 | +48 | +52 | +40 | +20 | +12 | +12 | +2 |
| Wed | -0 | -10 | -4 | -12 | -13 | -15 | -11 | -4 | -5 | +2 | +2 | +3 | +13 | +35 | +51 | +42 | +54 | +49 | +41 | +22 | +30 | +25 | +20 | +3 |
| Thu | -4 | -6 | -8 | -6 | -5 | -9 | -12 | -11 | -4 | +2 | +13 | +7 | +17 | +50 | +41 | +50 | +54 | +49 | +55 | +45 | +43 | +29 | +21 | +6 |
| Fri | +1 | -6 | -5 | -7 | -7 | -6 | -9 | -6 | -3 | +5 | +6 | +8 | +15 | +51 | +57 | +49 | +53 | +64 | +53 | +48 | +40 | +30 | +11 | +8 |
| Sat | +2 | +0 | -13 | -8 | -16 | -23 | -21 | -21 | -14 | -12 | -12 | -13 | -16 | +1 | +1 | -6 | -1 | -5 | +1 | -2 | -3 | -5 | -20 | -27 |
| Sun | -31 | -31 | -29 | -29 | -34 | -36 | -33 | -39 | -33 | -37 | -29 | -33 | -27 | -10 | -14 | -12 | -7 | -19 | -17 | -22 | -22 | -25 | -24 | -36 |

**Reading it** [M]:
- **The week has one shape.** Weekday rates rise from about 08:00 ET (12:00–13:00 UTC, when the US opens) to a plateau 40% to 60% above the average hour, which lasts until about 17:00 ET. They fall back overnight. **Saturday evening to Monday morning ET is the long trough**, about 30% to 39% below the average hour. From weekday peak to Sunday trough is about 2.7 to 1.
- **The Sunday 2 AM ET low is real.** Sunday 02:00–03:00 ET is −37% to −39% in the pooled week and −30% to −34% in 2024–2026. It is not unique, though: Saturday 20:00 ET to Monday 02:00 ET is almost as cheap throughout.
- **UTC shows the same thing shifted.** The jump at 13:00 UTC is the US open, and the cheap block runs from Saturday 22:00 UTC to Monday 12:00 UTC.

### 3.2 Real, how big, stable?

Each figure compares geometric means; "correlation" is that of the year's 168-hour profile with all the other years pooled:

| Year | Weekend (Sat+Sun ET) against weekdays | 00–06 ET against the rest | Sun 00–04 ET against the rest | The year's cheapest 4 hours (ET) | Its discount | Correlation with the other years |
|---|---|---|---|---|---|---|
| 2017 | −22% | −15% | −31% | Sun 01–05 | −33% | 0.74 |
| 2018 | −19% | −21% | −25% | Sun 23–03 | −46% | 0.65 |
| 2019 | −42% | −22% | −55% | Sun 18–22 | −57% | 0.76 |
| 2020 | −51% | −31% | −61% | Sun 00–04 | −61% | 0.88 |
| 2021 | −33% | −22% | −34% | Sun 04–08 | −45% | 0.84 |
| 2022 | −19% | −10% | −23% | Sun 20–00 | −30% | 0.76 |
| 2023 | −21% | −22% | −30% | Sun 02–06 | −37% | 0.83 |
| 2024 | −16% | −13% | −16% | Sun 04–08 | −24% | 0.80 |
| 2025 | −26% | −19% | −25% | Sat 22–02 | −35% | 0.81 |
| 2026 | −28% | −31% | −50% | Sat 23–03 | −49% | 0.77 |

**Yes, it is real, large and stable** [M]. In all ten years the weekend and the night are cheaper, and the cheapest 4-hour slot falls on Saturday night or Sunday. The size varies from about 16% (2024) to about 50% (2020, 2026); why it varies, this data cannot show. The same profile recurs with a correlation of 0.65 to 0.88. With roughly 13,000 blocks a year, a 16% weekend gap is far beyond sampling noise. Note, though, that 2025–2026 rates are quantised near 1 sat/vB (section 5), so their percentages are fractions of a single sat/vB.

### 3.3 When spikes start

An onset is a 15-block chunk whose median is at least twice that of the previous 7 days' chunks and at least 10 sat/vB, after a chunk that was not. There are 414 onsets, 2017–2026; the table gives them by day and by 6-hour block, ET:

| Day | 00–06 | 06–12 | 12–18 | 18–24 | Total |
|---|---|---|---|---|---|
| Mon | 2 | 24 | 35 | 2 | 63 |
| Tue | 2 | 38 | 22 | 7 | 69 |
| Wed | 5 | 42 | 35 | 8 | 90 |
| Thu | 9 | 36 | 29 | 3 | 77 |
| Fri | 12 | 33 | 26 | 3 | 74 |
| Sat | 4 | 9 | 11 | 2 | 26 |
| Sun | 0 | 7 | 4 | 4 | 15 |

**Spikes begin on weekday working hours** [M]: 320 of 414 (77%) begin Monday to Friday between 06:00 and 18:00 ET, which is 36% of the week's hours. Only 15 (3.6%) begin on a Sunday. The pattern is significant: chi-square 351 on 27 degrees of freedom against a uniform spread, and 78.6 on 6 by day alone (5% critical values 40.1 and 12.6). The 2024–2026 subset has 47 onsets, too few to split.

### 3.4 What timing can and cannot do

**It cannot defend against a host that cheats in a spike** [I]. The floor's attack needs a 72-block stretch above L (section 2.3), and the host chooses its moment inside a stretch already running. Spikes above 100 sat/vB last from a day to about three weeks, inside runs above 20 that last weeks to months (2.4). The weekly trough is about 35% below the average hour. A stretch at 300 sat/vB therefore troughs near 200 on a Sunday, still above every floor level up to 78,000 (L = 255) part of the time, and far above R. A wallet cannot make the host's chosen moment a Sunday. The claim ladder has a deadline, so it cannot wait for one either. **Timing is no defence; the floor, the ladder, the drop and the towers are** (section 4.5).

**It can schedule the host's routine actions that have no deadline** [I]. These are:
- tree publication when a host chooses to publish a path;
- sweeps of the host's own outputs after E;
- the push of payouts, and any top-up the host or a tower pays;
- the on-chain part of a renewal, when one is needed;
- consolidations.

### 3.5 What scheduling saves

The method is leave-one-year-out: the slot is chosen on the other nine years only, then this year's **mean** rate in the slot is compared with the year's mean at a random time. Means, not medians, because fees add up.

| Year | Mean rate, any time | Weekly slot (from the other years) | Its mean | Saving | Nightly 6 h (from the other years) | Its mean | Saving | Sat saved per 625-vB path, weekly slot |
|---|---|---|---|---|---|---|---|---|
| 2017 | 170.6 | Sun 00–04 ET | 139.6 | +18.2% | 22–04 ET | 158.8 | +6.9% | 19,400 |
| 2018 | 37.9 | Sun 00–04 | 32.1 | +15.3% | 22–04 | 35.2 | +7.2% | 3,618 |
| 2019 | 29.1 | Sun 21–01 | 17.7 | +39.1% | 22–04 | 25.0 | +14.1% | 7,096 |
| 2020 | 41.9 | Sun 00–04 | 18.6 | +55.6% | 00–06 | 32.7 | +21.9% | 14,543 |
| 2021 | 34.7 | Sun 00–04 | 22.5 | +35.0% | 22–04 | 30.3 | +12.5% | 7,572 |
| 2022 | 8.8 | Sun 00–04 | 6.8 | +22.5% | 22–04 | 7.9 | +9.7% | 1,234 |
| 2023 | 38.3 | Sun 00–04 | 41.1 | **−7.3%** | 22–04 | 32.9 | +14.1% | −1,756 |
| 2024 | 24.2 | Sun 00–04 | 17.0 | +29.8% | 22–04 | 18.8 | +22.6% | 4,509 |
| 2025 | 2.50 | Sun 20–00 | 2.22 | +11.4% | 22–04 | 2.01 | +19.6% | 178 |
| 2026 | 1.35 | Sun 22–02 | 0.85 | +36.6% | 00–06 | 1.00 | +25.7% | 308 |

**The nightly window is the reliable one**: it saved in every year, 6.9% to 25.7% (about 15% on average). **The weekly slot saves more on average** (about 26%) but lost in 2023, a year whose weekends were sometimes its most expensive days (2.4's 2023 spikes); the data cannot say why. Combine them: act in the nightly window, and prefer Saturday or Sunday night when a week's slack allows.

**In money** [I]. At 2024's rates, the weekly slot saves about 4,500 sat on a 625-vB path, about $4.50 at $100k. At 2025–2026's rates it saves 180 to 310 sat. For a host that publishes or sweeps many paths, that is the order of the saving per action. The saving cannot touch the member's money, which never moves on a schedule.

### 3.6 Payouts at R, and aiming E

**The share of blocks whose median is at or below R**, so that a payout pre-signed at R gets in with no top-up (the median is a pessimistic proxy, as in #344 section 2):

| Year | R | Any time | Sun 00–04 ET | Every night 22–04 ET | Weekdays 09–17 ET |
|---|---|---|---|---|---|
| 2019 | 5 | 29% | 59% | 36% | 15% |
| 2020 | 5 | 21% | 45% | 28% | 8% |
| 2022 | 5 | 39% | 55% | 45% | 29% |
| 2023 | 5 | 14% | 23% | 18% | 8% |
| 2024 | 2 / 5 | 3% / 27% | 3% / 30% | 4% / 29% | 2% / 19% |
| 2025 | 2 / 5 | 48% / 92% | 61% / 100% | 58% / 97% | 31% / 85% |
| 2026 | 2 / 5 | 77% / 98% | 94% / 100% | 88% / 99% | 58% / 95% |

(All years are in `season.py`'s output.) In most years a Sunday-night block is two to four times as likely as a weekday working-hours block to admit a payout at R. That costs nothing but time, and the payout has no deadline [C: `exit.md` 6.4a].

**E itself cannot be aimed** [M]. The table shows how far the chain's clock runs from 4,320 blocks × 10 minutes over 30 days, by the year E was set:

| Year | Median (hours; negative = early) | 10th to 90th percentile (hours) |
|---|---|---|
| 2017 | −42.8 | −78.9 to −13.3 |
| 2020 | −12.4 | −36.2 to +41.9 |
| 2021 | −17.1 | −42.5 to +86.2 |
| 2024 | −10.9 | −33.1 to +10.0 |
| 2025 | −6.7 | −26.3 to +12.6 |
| 2026 | +2.6 | −23.7 to +22.5 |

Poisson alone gives ±11 hours (one standard deviation); hash-rate changes add a drift of hours to days. A 4-hour Sunday slot, or even a whole weekend, cannot be hit reliably 30 days ahead. **Schedule the push after E, not E** (D-feetime-4).

---

## 4. Detection and mitigation

### 4.1 Inputs

Every input is read from **at least two counted servers not run by the host's operator, or the wallet's own node, taking the higher reading**. That is the rule `CLAIM-FLOOR.md` uses for fee history [B: #355 D-claimfloor-6].

| Input | What it is | Where a wallet gets it |
|---|---|---|
| `next_block` | the projected next block's median rate | the 1-block fee estimate: Esplora `GET /fee-estimates`, which Gazpacho already reads [C: `ports/chain/esplora.c`]; an own node's `estimatesmartfee 1` |
| `L6` | the median of the last 6 blocks' medians | block fee data from the counted servers [U: which call is cheapest is not checked] |
| `L72` | the lowest block median of the last 72 blocks (the floor's quantity) | as for L6; the floor already reads 90 days of it [C: `CLAIM-SAFETY.md` 9.1 item 5] |
| `depth(X)` | mempool vsize paying at least X sat/vB, in MvB (1 MvB is about one block) | Esplora `GET /mempool` (`fee_histogram`) and Electrum `mempool.get_fee_histogram` [U: not yet read in our ports]; an own node's mempool |
| `q90` | the 90-day 90th percentile of block medians | for R at the proposal [B: #363] |

### 4.2 The levels (D-feetime-1)

| Level | Name | Entered when (both servers agree, at a tip) | What it means |
|---|---|---|---|
| 0 | calm | `next_block` ≤ R and depth(R) < 3 MvB | payouts at R get in |
| 1 | raised | `next_block` > R, or depth(R) ≥ 3 MvB | payouts need a top-up; the presets act [B: #344] |
| 2 | high | `next_block` ≥ 20 and L72 ≥ 20 | Low's ceiling reached; R is at most a quarter of the market |
| 3 | spike | `next_block` ≥ 100 and L72 ≥ 50 | above Normal's and the tower's ceiling: payouts wait |
| 4 | extreme | `next_block` ≥ 300 and L72 ≥ 163 | the 50,000 floor's level held for 12 hours: payments near p_min are exposed |

**Warnings.** Warning W(X) is set for X in {20, 50, 100} when depth(X) ≥ 1 MvB while L6 ≤ X (D-feetime-2). It is an early signal, shown to the host and logged; it changes no level.

**Hysteresis.** The monitor climbs a level at the first tip where both servers agree. It drops a level only after 144 blocks below that level's entry conditions, the same cadence as the floor's recompute [B: #355 D-claimfloor-5].

`tools/feetime/monitor.py`'s `classify()` is this rule, for review. No code under `core/` or `wallet/` implements it yet.

**What the data say about the triggers** [M, `monitor.py`]:

*Persistence.* Sampled chunks; "later" is the next sampled chunk, about 10 hours on:

| X | Chunks whose last 6 blocks' median is above X | Still above X about 10 h later | Base rate above X | About 20 h later |
|---|---|---|---|---|
| 5 | 5,818 | 88% | 64% | 88% |
| 20 | 2,952 | 81% | 33% | 82% |
| 50 | 1,854 | 80% | 21% | 80% |
| 100 | 1,074 | 77% | 12% | 76% |
| 300 | 168 | 69% | 2.0% | 67% |

A rise seen over 6 blocks is usually still there half a day later. So climbing at once and falling slowly loses little.

*Depth as an early warning.* mempool.space `/api/v1/statistics/all`, 7,261 twelve-hourly readings, 2017–2026, against the all-time series' L72. Only **fresh** readings count, those taken while the block median was still at or below X:

| X | Depth above X at least | Fresh readings | Followed by an L72 > X stretch within 48 h | L72 > X stretches | Warned by a fresh reading in the 24 h before |
|---|---|---|---|---|---|
| 10 | 1 MvB | 94 | 50% | 131 | 31 (24%) |
| 10 | 3 MvB | 14 | 57% | 131 | 8 (6%) |
| 20 | 1 MvB | 94 | 41% | 89 | 24 (27%) |
| 20 | 3 MvB | 12 | 75% | 89 | 8 (9%) |
| 50 | 1 MvB | 113 | 57% | 81 | 39 (48%) |
| 50 | 3 MvB | 28 | 89% | 81 | 20 (25%) |
| 100 | 1 MvB | 128 | 43% | 59 | 35 (59%) |
| 100 | 3 MvB | 34 | 74% | 59 | 18 (31%) |

For comparison, a stretch followed any calm reading within 48 hours in 13% (X = 10), 6.3% (20), 4.8% (50) and 3.3% (100) of cases. **A depth of 1 MvB above X makes a stretch 4 to 13 times as likely, and 3 MvB 4 to 22 times as likely.** It warns of a quarter to three fifths of the stretches. That is useful for pausing optional work, but it is not a substitute for the floor. The readings are 12 hours apart, so warnings shorter than that are invisible here (section 5).

### 4.3 What the wallet and the host do at each level

| Level | The member's wallet | The host |
|---|---|---|
| 0 calm | nothing visible | runs routine no-deadline actions in the nightly window (3.5; D-feetime-3) |
| 1 raised | the payout screen shows the preset's estimate; presets act as today [B: #344] | delays sweeps and consolidations to the nightly window; pushes payouts at E + 1 at R (free) and tops up only in cheap hours |
| 2 high | a banner on the payout and join screens: "fees are high; payouts may wait" | proposes new factories only at the rule's R; prefers **renewal** over on-chain payouts for factories reaching E; no tree publication unless needed |
| 3 spike | the shown floor is recomputed upward at once (D-feetime-5); `payment_at_risk` texts carry the level [B: #359]; the join screen warns | **pauses new factories** (D-feetime-6); offers every member at E a renewal or a cooperative move; defers its own sweeps; keeps the drop's duties (no change) |
| 4 extreme | as 3, and an alert to every member with a pending payment near p_min | as 3; any host-initiated close waits unless a deadline forces it |
| W(X) warning | nothing visible below level 2 | defers optional on-chain work, and holds off proposing factories whose signing would land in the stretch |

**What does not change** [C, B]:
- R stays fixed per factory [B: #363].
- The floor's table and P_none stand [B: #355].
- The claim ladder, the drop, holds and `UNPROTECTED_MAX` are unchanged [C: `CLAIM-SAFETY.md`; `exit.md` 6.4a; `channel.md` 1.2].

The levels only move what is optional, and what the person sees.

**"Raise R" in a spike** [I]. R is a factory term, fixed at the proposal, and the rule bounds it at 5 [B: #363]. A spike can only raise R for factories proposed during it, and q90 lags by design. The monitor therefore raises nothing on running factories. It pauses new factories instead, so that none is proposed at a stale R.

**"Move end dates"** [I]. E is co-signed and fixed. It can move only through a renewal, a new factory with a new E. At level 2 and above, the host offers renewal to members whose E falls inside the stretch. Their payouts then never touch the chain in the spike.

### 4.4 Alerts that show a host cheating

No single event proves cheating: a natural spike also makes an honest host fail or delay. The proposal is to **tag** each incident with the fee level at the time, and count them per host operator (D-feetime-7).

| Signal | The pattern | Already detected by | New here |
|---|---|---|---|
| A1 Withheld settle in a stretch | a released payment unsettled past the grace while the level is ≥ 2 | `payment_unsettled`, `payment_at_risk` [C: #310 1.6; B: #359 D-norefuse-13] | the level tag; a per-host count |
| A2 A close into a spike | the host's commitment or a tree path published at level ≥ 3 while the member has a payment pending (the claim race) | the commitment watch and the drop [C: `CLAIM-SAFETY.md` 1.5, D-claimsafe-20] | the level tag |
| A3 Late past E in a stretch | the host's commitment past E while the payout waits above R (the G race) | late-host detection, B-28 [B: #363 1.3; #360 LH-1] | the level tag |
| A4 A hold in a stretch | a pin or occupant on a payout at level ≥ 2 | `exit_payout_held` [C: `exit.md` 6.4a step 3; `local-api.md` `exit_payout`] | a per-host count |
| A5 Renewal declined in a spike | the host declines a cooperative renewal or close at E while the level is ≥ 2, so the payouts must go on chain at the members' cost | — | **new** event |
| A6 Spike-timed terms | a proposal whose R is below the rule | C8's R floor [C: `DESIGN-2-BUILD.md` C3; B: #363] | — |

**How a count becomes a signal** [I]. Suppose a level of 3 or more held a share f of the time. Its L72 condition (above 50) held in 18% of 2023's windows, 7% of 2024's and none since 2025 (2.3). A host whose k incidents all fell at that level would match chance with probability about f^k. That is 1 in 400 for two incidents at f = 5%, and 1 in 8,000 for three. The wallet shows the count. A tower or a directory may publish it. It is evidence, not a verdict.

**Claim races** [I]. When a host closes into a spike, every member with a pending payment claims at once against the host's timeout, and they compete with each other for block space. The ladder's top rate is fixed per payment, so the race is decided by the floor, not by timing (`CLAIM-SAFETY.md` 9.1). What the monitor adds:
- A2 flags the close;
- the host's level-3 pause keeps fewer payments pending at once;
- level 4's alert tells members with payments near p_min.

### 4.5 New, and already designed

| Item | Status | Where |
|---|---|---|
| R per factory = min(5, max(2, ⌈q90⌉)) | designed (open) | [B: #363 `R-RECONCILE.md` 0, D-rrec-1]; on main the earlier rule min(20, max(5, 2 × q90)) [C: `CLAIM-SAFETY.md` D-claimsafe-2] |
| The floor p_min from 90 days of L, two servers, the maximum; a table by D and lifetime; P_none without history; recompute at most every 144 blocks | designed | [C: `CLAIM-SAFETY.md` 9.1 item 5; B: #355 5, D-claimfloor-5, -6, -14] |
| Payout presets with rate ceilings 20 / 50 / 200 | designed (tentative) | [C: `exit.md` changes of 2026-12-20; B: #344] |
| Holds detected, logged and alerted; raises only by the person | designed (tentative) | [C: `exit.md` 6.4a step 3; `local-api.md` `exit_payout`] |
| `payment_unsettled`, `payment_at_risk`, the drop with its grace | designed | [C: `CLAIM-SAFETY.md` 1.5, 1.6; B: #359 D-norefuse-13] |
| LH-1's late sweep and the non-host tower's payout publishing | designed (open) | [B: #360; #348 2.6; #363 D-rrec-2, -10] |
| `cycling_suspected` (vanished conflicts) | designed | [C: `exit.md` 4.3] |
| The 1-block estimate from Esplora | built | [C: `ports/chain/esplora.c`] |
| **Mempool depth as an input; the five levels; hysteresis; W(X)** | **new** [P] | 4.1, 4.2 |
| **The host's schedule for no-deadline actions; not aiming E** | **new** [P] | 3.5, 3.6 |
| **The host's pause of new factories, and renewal offered in a spike** | **new** [P] | 4.3 |
| **An immediate upward recompute of the shown floor at level 3** | **new** [P]; changes D-claimfloor-5's cadence upward only | 4.3, D-feetime-5 |
| **Level tags and per-host counts on incident events; event A5** | **new** [P] | 4.4 |

---

## 5. What the data cannot carry

1. **A quarter of all blocks, in 15-block chunks.** The share tables and profiles are unbiased samples. Stretches shorter than the 60-block cycle can fall between chunks, so 2.2 and 2.3 use the full group series. A full block-by-block fetch would tighten 3.3 and 4a.
2. **Group averages are pulled by odd blocks.** A 147-block group's average median can sit far above its typical block (2024's halving: 875 against the 72-block series' 506), and a near-empty block can do the same (a 72-block group of 85 in August 2024 whose sampled blocks were at most 8). The block peaks in 2.4 are single blocks.
3. **2025–2026 are quantised.** The source rounds many sub-1 sat/vB medians to 0, so those blocks' rate is floored at 0.1. Relative patterns in these years are coarse, and their absolute sizes are fractions of 1 sat/vB.
4. **The median is a pessimistic clearing line** (as in #344 2). A payout at R often gets in below the block's median, so 3.6's shares are lower bounds.
5. **Mempool readings are 12 hours apart** in the all-time statistics series. The early-warning figures cannot show leads shorter than that. Finer series exist only for recent weeks (`/statistics/1m` is half-hourly).
6. **Miners' timestamps** can be off by up to about two hours, which blurs hour-of-week cells slightly.
7. **No attacker is modelled.** A host that buys a spike, rather than waiting for one, is outside fee history. That case is `CLAIM-SAFETY.md`'s.
8. **The past is not the future.** 2025–2026 show a regime of near-empty blocks. 2017 and 2023–2024 show how fast that can change. Thresholds and levels are written in sat/vB so they hold across regimes. The weekly profile was stable over ten years, but a new kind of traffic, such as 2024's round-the-clock inscriptions, can flatten it.

---

## 6. Decisions

- `D-feetime-1 [OPTIONS] The fee monitor's levels — options: (a) none, only the existing estimate; (b) three levels (calm / raised / spike); (c) five levels at R, 20, 100 with L72 50, and 300 with L72 163, tied to the presets' ceilings and the 50,000 floor's level, climbing at once and falling after 144 blocks — choice: (c); each threshold is one the design already uses (2.5), persistence is high (4a: 69% to 88% still above X 10 h later), so fast climbs and slow falls lose little — revisit with signet operation and the owner's preset numbers.`
- `D-feetime-2 [OPTIONS] The early warning from mempool depth — options: none; depth ≥ 1 MvB above X while L6 ≤ X; ≥ 3 MvB — choice: 1 MvB as a warning that defers optional host work and changes no level (41% to 57% followed by a 12-h stretch within 48 h against 3% to 13%; warns of 24% to 59% of stretches); 3 MvB is more precise (57% to 89%) but warns of far fewer — revisit with block-level mempool readings.`
- `D-feetime-3 [OPTIONS] When the host runs routine no-deadline actions (tree publication, sweeps, payout pushes and top-ups, renewals' on-chain part, consolidations) — options: any time; every night 22:00–04:00 ET; Sunday 00:00–04:00 ET only — choice: nightly by default, Saturday or Sunday night when a week's slack allows; the nightly window saved 7% to 26% in every year since 2017; the weekly slot about 26% on average but lost 7% in 2023 — revisit yearly with fresh data; host operations only, no member rule.`
- `D-feetime-4 [UNCLEAR] Aiming the end date E at a cheap slot — options: aim E at a weekend; do not aim, schedule the push after E — choice: do not aim; 30 days ahead the chain's clock drifts by ±1 to 2 days (10th to 90th percentile), wider than a weekend; the payout has no deadline, so its push can wait for the slot — revisit if E's placement gains a reason to be precise (exit.md 3.3 bounds).`
- `D-feetime-5 [OPTIONS] The shown floor in a spike — position: today p_min is recomputed at most every 144 blocks (D-claimfloor-5) — options: keep the cadence; recompute upward at once when the monitor reaches level 3 (never downward faster) — choice: upward at once; it only raises the floor, which D-claimfloor-1 allows, and a 72-block stretch above 50 is already a fact the next recompute would see — revisit with the owner (it changes a SAFE rule's cadence) and the floor's implementer.`
- `D-feetime-6 [OPTIONS] New factories in a spike — options: no change; the host pauses proposals at level 3; the wallet refuses to join at level 3 — choice: the host pauses, and the wallet warns but does not refuse, because R and the floor are priced at the proposal and the member may still want in — revisit if hosts are seen proposing into spikes.`
- `D-feetime-7 [OPTIONS] Alerts that show a host cheating — options: none beyond today's events; tag every incident event with the fee level and count per host operator; plus a new event for a renewal declined in a spike (A5) — choice: tags and counts, and A5; a single incident is no proof (an honest host also fails in spikes), but k incidents all at level ≥ 3 match chance with probability about f^k — revisit with the local API's owners; event names and fields come from the spec pass.`
- `D-feetime-8 [UNCLEAR] Data resolution — options: the group series only (#310, #344, #355); block-level medians, a quarter of all blocks; every block — choice: a quarter, from the same public source; enough for the hour-of-week profile (13,000 blocks a year) and the onsets; a full fetch would refine 3.3 and 4a but would not change the weekly shape — revisit if a section's conclusion hinges on a single chunk.`

Nothing here is milestone-only. The levels, the schedule and the tags hold for the real 1.0's trees.

---

## 7. Reproducing

All inputs are public mempool.space data, saved as files. Treat them as unverified input and run every script with `python3 -I`. The scripts need only Python 3.9+ with its standard library (`zoneinfo` included).

```
# 1. Fetch (about 45 minutes at 6 parallel requests; resumable):
python3 -I tools/feetime/fetch_blocks.py blocks.csv 446033 981100 4 6
curl -s -o frall.json https://mempool.space/api/v1/mining/blocks/fee-rates/all
curl -s -o fr3y.json  https://mempool.space/api/v1/mining/blocks/fee-rates/3y
curl -s -o stall.json https://mempool.space/api/v1/statistics/all
# 2. Tables:
python3 -I tools/feetime/usd.py                                   # section 1
python3 -I tools/feetime/regimes.py frall.json blocks.csv fr3y.json  # section 2
python3 -I tools/feetime/season.py blocks.csv [first_year last_year] # section 3
python3 -I tools/feetime/monitor.py blocks.csv stall.json frall.json # section 4
```

The copies used here were fetched on 2026-12-22. Their SHA-256 prefixes: `blocks.csv` `11794c2f163fe5f0` (133,768 rows); `frall.json` `14cdb063099e24c3`; `fr3y.json` `c89622db17b0ca04`; `stall.json` `db83c0fd79409129`. The series grow daily, so a later fetch differs in the last days and reproduces the earlier years.
