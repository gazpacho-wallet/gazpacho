# Fee timing: reserves in dollars, fee regimes, weekly lows, detection

Design study, 2026-12-22, job `feetime`; fix round 1 after review rev368a, 2026-12-22; fix round 2 after reviews rev368b and rev368a's re-check, 2026-12-22. **SAFE lane, documents only.** It changes no spec, code or test. It adds read-only analysis scripts under `tools/feetime/` (fee history in, tables out). Its proposals touch the inputs of the safety rule (the shown floor) and the host's operations, so they are for review and the owner. Nothing here is adopted.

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

1. **The host's prepaid fees are small in dollars; its real commitment is the receiving room; the member's claim money is not small.** Per member, at BTC $100k: P(R) is $0.49 to $2.74 (R = 2 to 20). The standard factory's (solo tree, 16 members) deepest path costs $1.89 to $12.46 prepaid with its anchors (587 vB and 3 × 240 sat); 4 members' $1.15 to $7.16 (334 vB), 64 members' $2.64 to $17.76 (840 vB) [B: #367]. The host's whole overhead per member, funding / n − `channel_sat`, is 920 to 1,789 sat ($0.92 to $1.79, R = 2 to 5) [B: #367 3.1]. **What the host really commits is the member's receiving room**, `channel_sat` = 100,000 sat ($100), 98% of its lock [B: #367 0]. A tower top-up averages $0.45 a payout (2024–2026). The member's claim at the floor is $50 to $78 (p_min 50,000 to 78,000 sat), and $142 at the worst stretch since 2017. The optional host allowance is $56 to $89. **In a spike, the floor matters, not R.** [I, section 1]
2. **Fee regimes have changed sharply.** Since 2017 the block median was above 5 sat/vB 61% of the time, above 100 12%, and above 300 2.1%. In 2025 it was above 5 only 7.6% of the time, and in 2026 1.8%. The last stretch above 30 sat/vB was in November 2024. For a payment at the 50,000 floor, its claim still confirms above L72 = L (163), but the burn grows with the level: about 75% of p − 330 at L, and **all of p − 330 from about 4L/3 (218)**, where the member gets little or nothing back although the payment is not lost to the host (2.3a). L72 above L held in 32% of 2017's 72-block windows (15.5% of all windows from 4L/3 up to 2L), 0 to 6% in each year from 2018 to 2024, and never since mid-2024. The level at which **the payment can be lost** (above 2L = 327) held in 5.9% of 2017's windows, 3.4% of 2018's, 0.6% of 2023's, 0.13% of 2024's, and never in any other year. Runs above 100 sat/vB lasted 0.8 to about 20 days from 2019 on, and 6.5 to 163 days in 2017–2018. The longest continuous stretch above 300 was 13.7 days (2018); one run held 38.8 days above 300 in all (December 2017 to January 2018). The 2024 halving peak (a 72-block level of 506, against 2017–2018's 932) was the shortest and steepest. (Section 2.)
3. **The weekly low is real, large and stable.** Weekday 09:00 to 16:00 ET is up to 63% above the week's average hour. Sunday 00:00 to 08:00 ET is 26% to 39% below it. In every year since 2017, weekends were 16% to 51% cheaper than weekdays, and nights (00:00 to 06:00 ET) 10% to 31% cheaper. Each year's hour-of-week profile correlates 0.65 to 0.88 with the other years'. The Sunday 2 AM ET low holds: Sunday 03:00 and 19:00 ET tie as the cheapest hours of the pooled week (−39%). (Section 3.)
4. **Spikes that last mostly begin on weekday working hours.** Of 88 onsets that held for three samples (about 20 hours), 57 (65%) began Monday to Friday between 06:00 and 18:00 ET, 36% of the week's hours, and 3 on a Sunday. The 414 raw onsets show 77%, but two thirds of them faded within 10 hours: they are largely the daily cycle itself. The sampling logs an onset up to about 7 hours late. **Timing cannot defend against a cheating host**, though. The host picks a stretch that is already under way. Such stretches last days to months, and a weekend dip of about a third does not bring a 300 sat/vB stretch near R. (Sections 3.3, 3.4, 4.4.)
5. **Timing can schedule the host's routine actions.** The ones with slack before any deadline are tree publication, sweeps, payout pushes and top-ups, and the on-chain part of renewals; while the slack is short (under 24 hours to a deadline) they act at once (3.4). Acting every night between 22:00 and 04:00 ET saved 6.9% to 28.0% of the fee in every year (about 16% on average; the 28.0% is 2026's, whose rates are quantised, section 5 item 3). A Sunday-night slot (Sunday 00:00 to 04:00 ET in 7 of 10 years, chosen each time on the other years) saved 11% to 56% in 9 of 10 years, but cost 7% more in 2023. Per 625-vB tree path, that was about 4,500 sat in 2024 and 180 to 310 sat in 2025–2026. At R = 2, a payout's block median was within R 77% of the time in 2026, against 94% on Sunday nights. **An end date E cannot be aimed at a weekend 30 days ahead**: the chain's clock runs a median 43 hours early to 3 hours late by year, with a 10th-to-90th-percentile spread of 1.3 to 5.4 days. Schedule the push, not E. (Sections 3.4 to 3.6.)
6. **Spikes can be seen coming only weakly.** A level already held tends to last (69% to 88% of chunks above X were still above X about 10 hours later), but **a rise first seen over 6 blocks was still there 10 hours later only about half the time** (45% to 57%). Mempool depth above X, while blocks are still at or below X, **can raise the odds of a rise**, but the backtest is not robust: on block-level rises it raised them, on 12-hour L72 stretches mostly not, and each row rests on 1 to 43 warning episodes with wide intervals (4.2). The note proposes a five-level monitor (section 4.2), actions at each level (4.3) and alerts tagged with the fee level that point to a host cheating (4.4). **New:** the depth input (advisory only), the levels, per-payment alerts, the host's scheduling and pausing, and the tags. **Already designed:** R, the floor, the presets, holds, `payment_at_risk`, the drop, LH-1, towers and the spec's spike margin M_spike, which this data says does not bound real spikes (4.5).

**Recommendations** [P], each a D-feetime row (section 6):
- adopt the monitor's five levels (D-feetime-1), entered on the higher reading of the counted servers (fail closed), with level 4 at the lowest floor's L and per-payment alerts at each payment's own L and 2L, with the burn stated as up to all of p − 330 from 4L/3 (D-feetime-9); depth warnings stay advisory and unquantified (D-feetime-2);
- host routine actions with slack run in the nightly 22:00–04:00 ET window (by the IANA zone America/New_York), and in Sunday 00:00–04:00 ET when a week's slack allows; with under 24 hours of slack, at once (D-feetime-3);
- do not aim E (D-feetime-4);
- keep the shown floor's 144-block cadence (D-feetime-5); at level 3 and above the host pauses new factories, re-confirmed by its operator every 7 days, and offers renewal instead of on-chain payouts (D-feetime-6);
- tag the existing incident events with the fee level and count, per host, the distinct stretches with incidents, read against other hosts in the same stretches, with no odds attached (D-feetime-7);
- M_spike: the data show natural spikes outlast both 6 and 144 blocks; which rate it is measured against is open (D-feetime-10).

---

## 1. The reserves in dollars

Every amount is per member unless the row says otherwise. Sizes and amounts are quoted from the notes in the "Source" list below; `tools/feetime/usd.py` prints the table [I].

| Item | sat | BTC $50k | BTC $100k | BTC $200k | Who holds it | Locked or spent |
|---|---|---|---|---|---|---|
| **P(R)**, the channel payout reserve, R = 2 | 490 | $0.24 | $0.49 | $0.98 | the host funds it; it sits in each channel output for the factory's life | spent at the payout (fee 125·R + the 240-sat anchor) |
| P(R), R = 5 | 865 | $0.43 | $0.86 | $1.73 | as above | as above |
| P(R), R = 10 | 1,490 | $0.74 | $1.49 | $2.98 | as above | as above |
| P(R), R = 20 | 2,740 | $1.37 | $2.74 | $5.48 | as above | as above |
| **The receiving room**, `channel_sat` (the host's side of the member's channel at open) | 100,000 | $50.00 | $100 | $200 | the host | locked for the factory's life; returned at a cooperative end [B: #367 2.1] |
| **Solo tree path prepaid, 16 members** (the standard factory: 587 vB and 3 × 240-sat anchors), R = 2 / 5 / 10 / 20 | 1,894 / 3,655 / 6,590 / 12,460 | $0.95 / $1.83 / $3.29 / $6.23 | $1.89 / $3.65 / $6.59 / $12.46 | $3.79 / $7.31 / $13.18 / $24.92 | the host (from the funding) | spent only if that path goes on chain |
| Solo tree path prepaid, 4 members (334 vB, 2 anchors), R = 2 / 5 / 10 / 20 | 1,148 / 2,150 / 3,820 / 7,160 | $0.57 / $1.07 / $1.91 / $3.58 | $1.15 / $2.15 / $3.82 / $7.16 | $2.30 / $4.30 / $7.64 / $14.32 | as above | as above |
| Solo tree path prepaid, 64 members (840 vB, 4 anchors), R = 2 / 5 / 10 / 20 | 2,640 / 5,160 / 9,360 / 17,760 | $1.32 / $2.58 / $4.68 / $8.88 | $2.64 / $5.16 / $9.36 / $17.76 | $5.28 / $10.32 / $18.72 / $35.52 | as above | as above |
| **The host's overhead per member**, funding / n − `channel_sat` (P(R), tree fees and anchors), R = 2 / 5, at 4 / 16 / 64 members | 920 / 1,671; 967 / 1,765; 979 / 1,789 | $0.46 / $0.84; $0.48 / $0.88; $0.49 / $0.89 | $0.92 / $1.67; $0.97 / $1.76; $0.98 / $1.79 | $1.84 / $3.34; $1.93 / $3.53; $1.96 / $3.58 | the host | locked; returned at a cooperative end [B: #367 3.1] |
| Tree path prepaid, leaf-pair T1-4 (625 vB, fees only, as in `CLAIM-SAFETY.md` 1.5), R = 2 / 5 / 10 / 20 | 1,250 / 3,125 / 6,250 / 12,500 | $0.62 / $1.56 / $3.12 / $6.25 | $1.25 / $3.12 / $6.25 / $12.50 | $2.50 / $6.25 / $12.50 / $25.00 | the host (from the funding) | spent only if that path goes on chain |
| T1-4 fees spent per member when the whole tree pays out (501/4 + 124 vB, no anchors), R = 2 / 5 / 10 / 20 | 498 / 1,246 / 2,492 / 4,985 | $0.25 / $0.62 / $1.25 / $2.49 | $0.50 / $1.25 / $2.49 / $4.99 | $1.00 / $2.49 / $4.98 / $9.97 | the host | spent at E, on the failure path |
| **Tower top-up per payout**, average 2024–2026 | 451 | $0.23 | $0.45 | $0.90 | the non-host tower's pool (the member's subscription or the provider's pool) | spent only when the payout needs a child |
| the same since 2017; in a spike 2024–2026 (since 2017) | 3,693; 2,683 (5,213) | $1.85; $1.34 ($2.61) | $3.69; $2.68 ($5.21) | $7.39; $5.37 ($10.43) | the tower's pool | spent |
| **The member's claim at the floor**, p_min = 50,000 (the ladder's top rung 2L = 327 sat/vB; L = 163) | 50,000 | $25.00 | $50.00 | $100 | the member, out of the payment itself | spent only on an on-chain claim (at most p − 330 as fee) |
| at p_min = 67,000 (2L = 439; L = 219) | 67,000 | $33.50 | $67.00 | $134 | as above | as above |
| at p_min = 78,000 (2L = 511; L = 255) | 78,000 | $39.00 | $78.00 | $156 | as above | as above |
| at the worst stretch since 2017 (2L = 932; L = 466) | 141,994 | $71.00 | $142 | $284 | as above | as above |
| **The optional host allowance F** at the 50,000 floor (CLAIM-FUTURE B2) | 55,950 | $27.98 | $55.95 | $112 | the host, inside the payment output while a small payment is pending | only the claim's fee above the plain rung; the rest returns to the host |
| F at the 78,000 floor | 89,000 | $44.50 | $89.00 | $178 | as above | as above |

**Source** for each row: P(R) = ⌈125·R⌉ + 240 [C: `spec/terms.md` 4.4; `DESIGN-2-BUILD.md` 1.4]. The receiving room, the solo tree's shapes and paths (334 / 587 / 840 vB in 2 / 3 / 4 tree transactions, each with a 240-sat anchor) and the overhead per member [B: #367 `HOST-ECONOMICS.md` 0, 1, 2.1, 3.1, `tools/hostecon/model.py`]. The 625-vB T1-4 path and the 334-vB solo path [C: `CLAIM-SAFETY.md` line 179; `tools/claimsafe/costs.py`], and the 501-vB tree [B: #344 5]. The tower's figures [B: #363 `R-RECONCILE.md` option D]. p_min = 330 + 152 × 2L, the 50,000 / 78,000 table values, the series-only 67,000 and the worst stretch's 141,994 [C: `CLAIM-SAFETY.md` 9.1 item 5; B: #355 `CLAIM-FLOOR.md` 5.2]. F [C: `CLAIM-FUTURE.md` 3.4].

**Three per-member figures for what R costs the host** [I, B: #367 2.3, D-hostecon-1]. They count different things, and each is right for what it counts:
- **#367's funding / n − `channel_sat`** (920 / 1,671 sat at R = 2 / 5, 4 members; 967 / 1,765 at 16): the host's real extra capital, with P(R), the tree's fees and its anchors. Use it for capital and its cost.
- **#363's 637 vB × R** (1,274 / 3,185 at T1-4): every prepaid byte a member might use, the distribution, tree payouts and commitment included, anchors excluded. Use it for "what R prepays".
- **This note's 501/4 + 124 vB × R** (498 / 1,246 at T1-4): the fees actually **spent** per member when the whole old leaf-pair tree pays out at E (its share of the tree plus its channel payout). It leaves out anchors, the commitment and the distribution, and it is spent only on the failure path. It is the smallest because it counts only the spend.

**One transaction at a market rate**, in sat and in dollars at $100k [I]. The payout's size here is 124 vB, the transaction as built; P(R) prepays 125 vB × R (`spec/terms.md` 4.4), a rounding margin of 1 vB:

| Size | 1 sat/vB | 5 | 20 | 50 | 100 | 300 |
|---|---|---|---|---|---|---|
| Channel payout, 124 vB | 124 ($0.12) | 620 ($0.62) | 2,480 ($2.48) | 6,200 ($6.20) | 12,400 ($12.40) | 37,200 ($37.20) |
| Payout + the member's child, 235 vB | 235 ($0.23) | 1,175 ($1.18) | 4,700 ($4.70) | 11,750 ($11.75) | 23,500 ($23.50) | 70,500 ($70.50) |
| Claim rung, 152 vB | 152 ($0.15) | 760 ($0.76) | 3,040 ($3.04) | 7,600 ($7.60) | 15,200 ($15.20) | 45,600 ($45.60) |
| Solo path, 16 members, 587 vB | 587 ($0.59) | 2,935 ($2.94) | 11,740 ($11.74) | 29,350 ($29.35) | 58,700 ($58.70) | 176,100 ($176) |
| T1-4 path, 625 vB | 625 ($0.62) | 3,125 ($3.12) | 12,500 ($12.50) | 31,250 ($31.25) | 62,500 ($62.50) | 187,500 ($188) |

**Which fee rates make each one matter** [I, with section 2's shares]:
- **P(R) and the tree's prepaid fees** matter once the market is **above R** (2 to 5). Above it, the payout needs a top-up, from the member or a tower (the decision register's row 193, not a spec or note on main; #344). The median was above 5 sat/vB 61% of the time since 2017, 73% in 2024, 7.6% in 2025 and 1.8% in 2026 (2a).
- **The presets' rate ceilings** are 20 for Low, 50 for Normal (the default and the tower's) and 200 for High [B: #344]. Above a ceiling, the payout waits. The median was above 20 in 33% and above 50 in 21% of blocks since 2017, and in none since 2025 (2a).
- **The floor** has two levels [C: `CLAIM-SAFETY.md` 1.5, 4.3, 9.1 item 5]. With the median held **above L = (p_min − 330)/304 for 72 blocks** (12 hours), a claim near p_min still confirms, but pays up to 1.5 × the level × 152 vB, capped at p − 330 [C: `CLAIM-SAFETY.md` 4.3]: about 75% of p − 330 at L (163 sat/vB for 50,000, 255 for 78,000), and **all of p − 330 from about 4L/3** (218 for 50,000, 341 for 78,000), where the member gets little or nothing while the payment is still not lost to the host (2.3a). Such stretches came only in 2017, 2018, 2020–2021, 2023 and 2024 (2.3). With it held **above 2L = (p_min − 330)/152, the ladder's top rung, for D/2 = 72 blocks, the payment can be lost** whole: 327 for 50,000, 511 for 78,000. That happened only in 2017, 2018, 2023 and 2024 at 327, and only in 2017 at 511 (2.3).
- **The worst stretch** reached a 72-block level of 932 (2017–2018): the top rung (2L) of a 141,994-sat payment, whose L is 466. The 2024 halving reached 506 on the 72-block series, which already sets #355's 60- and 90-day rows.

**Who holds what, in one line each** [C, B]:
- **The host** locks the member's receiving room (`channel_sat`, 100,000 sat, 98% of its lock) and, on top, P(R) and the tree's prepaid fees and anchors for the factory's life [B: #367 0]. It spends the fees only when transactions go on chain. The overhead's capital cost is a few sat per member per month [B: #363 0 item 2; #367 0].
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

L72 is the lowest block median over 72 consecutive blocks. That is the level a stretch must hold for the hold's ladder to be pushed up (`CLAIM-SAFETY.md` 9.1 item 5). The table gives the share of 72-block windows with L72 above each rate, on the all-time series; 2024 to 2026 are on the 72-block series. **On the all-time series, L72 is in effect "a 147-block group's average median above X"**: one group spans more than 72 blocks, so the minimum over 72 blocks is one or two groups' averages, which outliers can pull up (2024's 875 below; section 5 item 2). The 72-block series is closer to a true 12-hour minimum, but it too is made of averages. This is the convention #355 uses.

**Columns at L** (a claim near that floor still confirms, burning about 75% of p − 330 at L and up to all of it from about 4L/3; 2.3a splits the band) and **at 2L** (the ladder's top rung: held for 72 blocks, the payment can be lost) [C: `CLAIM-SAFETY.md` 1.5, 4.3]:

| Year | > 2 | > 5 | > 20 | > 50 | > 100 | > 163 (L, 50k) | > 219 (L, 67k) | > 255 (L, 78k) | > 327 (2L, 50k) | > 439 (2L, 67k) | > 466 (L of 141,994) | > 511 (2L, 78k) | > 932 (2L of 141,994) | Highest L72 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 2017 | 100% | 100% | 100% | 100% | 72.2% | 32.0% | 21.5% | 16.4% | 5.93% | 2.53% | 1.86% | 0.96% | 0 | 932 |
| 2018 | 100% | 94.6% | 19.6% | 12.1% | 8.5% | 6.1% | 5.7% | 5.3% | 3.41% | 0.16% | 0 | 0 | 0 | 458 |
| 2019 | 100% | 95.5% | 42.1% | 15.8% | 2.7% | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 163 |
| 2020 | 100% | 97.8% | 62.0% | 27.2% | 5.7% | 1.26% | 0.28% | 0 | 0 | 0 | 0 | 0 | 0 | 226 |
| 2021 | 100% | 69.4% | 46.0% | 27.1% | 4.2% | 1.47% | 0.31% | 0 | 0 | 0 | 0 | 0 | 0 | 244 |
| 2022 | 99.6% | 70.4% | 0.4% | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 27 |
| 2023 | 100% | 96.4% | 36.0% | 18.0% | 7.7% | 3.97% | 2.14% | 0.97% | 0.58% | 0 | 0 | 0 | 0 | 435 |
| 2024 (72-block series) | 98.7% | 68.8% | 27.6% | 7.2% | 1.9% | 0.57% | 0.40% | 0.13% | 0.13% | 0.11% | 0.11% | 0 | 0 | 506 |
| 2025 | 24.9% | 1.3% | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 11 |
| 2026 | 1.0% | 0.1% | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 6 |

(The all-time series gives 2024 a highest L72 of 875, and 0.12% above every level from 255 to 511, because its 147-block groups average over the halving block's outliers. The 72-block series' 506 is #355's figure.)

### 2.3a The burn between L and 2L: four zones

Below 2L the payment is not lost, but its claim's fee grows with the stretch's level: at most 1.5 × the level × 152 vB, the ladder's step, and never more than p − 330 [C: `CLAIM-SAFETY.md` 4.3, R-M2, and its 0 item 5: "about 75% at the 90-day level … and up to p − 330 in a life worse than its history"]. With p − 330 = 304 L, that is 75% of p − 330 at L and all of it at 4L/3. So the band from L to 2L has two parts, and the second is as bad for the member as a loss: **from about 4L/3 to 2L the claim can burn all of p − 330, so the member gets little or nothing (at least the 330-sat output), although the host gains nothing**: the burn goes to miners, and the payment does not go back to the host. Above 2L for D/2 blocks the host's timeout can take the payment itself.

The share of 72-block windows with L72 in each zone [M, `regimes.py` 2f; all-time series to 2023, the 72-block series for 2024 to 2026, as in 2.3]:

**A payment at the 50,000 floor** (L = 163.4, 4L/3 = 217.9, 2L = 326.8):

| Year | Below L: the claim burns under 75% | L to 4L/3: 75% up to all of p − 330 | 4L/3 to 2L: up to all of p − 330; the member gets little or nothing, the host gains nothing | Above 2L: the payment can be lost |
|---|---|---|---|---|
| 2017 | 68.05% | 10.50% | 15.52% | 5.93% |
| 2018 | 93.93% | 0.33% | 2.33% | 3.41% |
| 2019 | 100% | 0 | 0 | 0 |
| 2020 | 98.74% | 0.75% | 0.51% | 0 |
| 2021 | 98.53% | 1.16% | 0.31% | 0 |
| 2022 | 100% | 0 | 0 | 0 |
| 2023 | 96.03% | 1.83% | 1.56% | 0.58% |
| **2024** (72-block series) | 99.43% | **0.17%** | **0.27%** | **0.13%** |
| **2025–2026** (72-block series) | 100% | **0** | **0** | **0** |
| 2017–2026 (all-time series) | 95.29% | 1.54% | 2.13% | 1.04% |

**A payment at the 78,000 floor** (L = 255.5, 4L/3 = 340.7, 2L = 511.0):

| Year | Below L | L to 4L/3 | 4L/3 to 2L | Above 2L |
|---|---|---|---|---|
| 2017 | 83.63% | 11.46% | 3.95% | 0.96% |
| 2018 | 94.69% | 1.90% | 3.41% | 0 |
| 2019 to 2022 | 100% | 0 | 0 | 0 |
| 2023 | 99.03% | 0.69% | 0.28% | 0 |
| 2024 (72-block series) | 99.87% | 0 | 0.13% | 0 |
| 2025–2026 (72-block series) | 100% | 0 | 0 | 0 |
| 2017–2026 (all-time series) | 97.64% | 1.46% | 0.79% | 0.11% |

(The 2017–2026 rows use the all-time series for 2024 too, so they carry its halving outlier, 2.3's note.) **Reading it** [M]: in 2017 a payment at the 50,000 floor spent about one 72-block window in six in the third zone, where it would have lost nearly all of its claim to fees, against one in seventeen above 2L. Since 2018 the third zone held 0 to 2.3% of windows a year, of the same order as the fourth; since mid-2024, never. A payment above p_min has its own, higher zones.

### 2.4 The spike catalogue

A spike here is a run with the group median above 100 sat/vB (gaps under 2 days merged) and a peak of at least 150: `regimes.py`'s "sharp spikes" table, pasted as printed. The last column is the run above 20 sat/vB (gaps under 3 days merged, peak at least 50) that contains it, from the script's first catalogue. "Highest sampled block median" is the highest block in the quarter sample between the run's first and last group timestamps. The dates are on the group-lagged base (each group's value starts at its average height, as in 2.2 and 2.3), so they are **± half a day** (review rev368b L8); the shares and lengths do not depend on it.

| Start (UTC) | End | Days > 100 | Days > 300 (within the run) | Peak group median | Highest sampled block median | Highest L72 | The run above 20 that contains it |
|---|---|---|---|---|---|---|---|
| 2017-02-21 | 2017-07-29 | 162.9 | 11.0 | 337 | 563 | 337 | 2017-01-01 to 2018-02-16 (437.6 days above 20) |
| 2017-08-09 | 2017-09-13 | 36.3 | 4.1 | 411 | 884 | 411 | same |
| 2017-10-12 | 2017-10-19 | 6.5 | 0.0 | 201 | 884 | 201 | same |
| 2017-10-27 | 2017-12-02 | 35.0 | 4.3 | 693 | 1,500 | 693 | same |
| **2017-12-04** | **2018-01-26** | **60.1** | **38.8** | **932** | 1,403 | **932** | same |
| 2019-05-27 | 2019-06-05 | 6.3 | 0.0 | 163 | 214 | 163 | 2019-03-27 to 07-27 (124.6 days) |
| 2020-05-14 | 2020-05-23 | 5.8 | 0.0 | 156 | 240 | 156 | 2020-04-29 to 06-06 (36.3) |
| 2020-10-27 | 2020-11-07 | 9.5 | 0.0 | 226 | 359 | 226 | 2020-07-07 to 2021-06-05 (322.5) |
| **2021-04-16** | 2021-04-30 | 9.3 | 0.0 | 244 | 292 | 244 | same |
| **2023-05-05** (BRC-20) | 2023-05-11 | 6.1 | 1.0 | 435 | 682 | 435 | 2023-04-26 to 06-30 (59.8) |
| 2023-11-09 | 2023-11-10 | 1.0 | 0.0 | 164 | 243.29 | 164 | 2023-11-03 to 2024-02-17 (108.2) |
| 2023-11-16 | 2023-11-19 | 3.2 | 0.0 | 202 | 343.83 | 202 | same |
| 2023-12-05 | 2023-12-08 | 2.7 | 0.0 | 203 | 373.95 | 203 | same |
| **2023-12-13** | **2024-01-02** | **19.8** | 2.2 | 346 | 670 | 346 | same |
| 2024-01-14 | 2024-01-15 | 0.8 | 0.0 | 165 | 196.48 | 165 | same |
| **2024-04-20** (halving) | 2024-04-25 | 5.2 | 0.9 | 875 (72-block series: 1,192) | 1,000.85 (2,870.81 in the run above 20) | 875 (72-block series: 506) | 2024-04-09 to 05-08 (27.6) |
| 2024-06-07 | 2024-06-08 | 1.1 | 0.0 | 222 (72-block series: 397) | 557.84 | 222 (72-block series: 397) | 2024-05-29 to 06-21 (21.5) |
| **Later** | none: no group median above 52 after October 2024 and none above 30 after November 2024; 2025's highest L72 is 11, 2026's 6 | — | — | — | — | — | — |

**The shape of a spike** [M]. The block-level peaks run 1.1 to 4.4 times the group peaks, so single blocks are far spikier than any 12-hour level. Above 100 sat/vB, runs lasted from 0.8 days (2024-01) to about 20 days (2023-12) from 2019 on, and from 6.5 to 163 days in 2017–2018. "Days > 300" counts the days above 300 within a run: up to 38.8 (2017-12 to 2018-01), while the longest **continuous** stretch above 300 was 13.7 days (2018, section 2.2). Above 300 no run held more than about 2 days after 2018. Every spike since 2019 sits inside a run above 20 sat/vB lasting weeks to months.

### 2.4a How long a stretch lasts (for M_spike)

`regimes.py` 2e: of the stretches above X lasting 12 hours or more, how long they lasted, in blocks.

| Series | X | Stretches of 72 blocks or more | Median length | 90th percentile | Longest | Longer than 144 blocks | Longer than 1,008 (7 days) |
|---|---|---|---|---|---|---|---|
| all-time | 20 | 89 | 418 | 3,329 | 62,873 | 88% | 20% |
| all-time | 50 | 81 | 456 | 1,741 | 61,480 | 91% | 19% |
| all-time | 100 | 59 | 306 | 1,953 | 13,701 | 92% | 17% |
| all-time | 300 | 14 | 461 | 1,920 | 1,977 | 79% | 14% |
| 72-block, 2024–2026 | 20 | 26 | 222 | 1,693 | 6,111 | 69% | 12% |
| 72-block, 2024–2026 | 50 | 21 | 84 | 707 | 1,095 | 38% | 5% |
| 72-block, 2024–2026 | 100 | 7 | 163 | 664 | 664 | 57% | 0% |
| 72-block, 2024–2026 | 300 | 2 | 104 | 132 | 132 | 0% | 0% |

On the all-time series every stretch is at least one group (about 147 blocks) long, so its "longer than 144" shares are inflated; the 72-block series is the fairer guide for that column. Either way, **most 12-hour stretches above 20 to 100 sat/vB outlast 144 blocks, and many outlast a week.** Section 4.5 reads this against `exit.md`'s M_spike.

### 2.5 Which thresholds matter for what

| Threshold | What it decides | How often since 2017 (2024; 2025–2026) | Source |
|---|---|---|---|
| **Above R (2 to 5)** | a payout pre-signed at R needs a top-up from the member or a tower | median > 5: 61% of blocks (73%; 2–8%) | the decision register's row 193 (not on main); [B] #344, #363 |
| **20 / 50 / 200** (the presets' ceilings) | Low, Normal (and the tower) or High stops raising, and the payout waits | > 20: 33% (33%; ≤ 0.2%); > 50: 21% (9%; 0) | [B] #344; [C] `exit.md` 6.4a |
| **L72 > L = 163 / 255** | the 50,000 / 78,000 floor's L: a claim near p_min still confirms, burning about 75% of p − 330 at L | 2017: 32% / 16%; 2018–2024: 0–6% / 0–5%; 2025–2026: 0 | [C] `CLAIM-SAFETY.md` 4.3, 9.1; [B] #355 |
| **L72 > 4L/3 = 218 / 341** | from here the claim can burn **all of p − 330**: the member gets little or nothing, though the payment is not lost to the host | 2017: 21% / 4.9%; 2018–2024: 0–5.7% / 0–3.4%; 2025–2026: 0 (2.3a) | [C] `CLAIM-SAFETY.md` 0 item 5, 4.3 |
| **L72 > 2L = 327 / 511** | the 50,000 / 78,000 floor's top rung: **the payment can be lost** | 327: 2017 5.9%, 2018 3.4%, 2023 0.58%, 2024 0.13% (72-block), else 0; 511: 2017 0.96%, else 0 | [C] `CLAIM-SAFETY.md` 1.5, 9.1 item 5 |
| **L72 > 466 / 932** | L and 2L of the worst stretch's 141,994-sat payment; P_none's margin (150,000) | 466: 2017 1.9%, 2024 0.11% (72-block), else 0; 932: never | [B] #355 |
| **Above about 9 blocks over R** | an own route below p_min is lost (closed in practice under (b′)) | — | [C] `CLAIM-SAFETY.md` 1.5 |

**For the floor**, only the 72-block level counts (12 hours sustained). The payment itself is at stake only at 2L, but from about 4L/3 its claim can burn all of p − 330 (2.3a). Spikes of single blocks (2.4's block peaks) do not move it. **For the tower**, the Normal ceiling of 50 sets its bill and its waits [B: #363 option D]. **For R**, the question is only whether the market sits above 2 to 5, which held most of the time until 2024 and rarely since.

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
- **The week has one shape.** Weekday rates rise from about 08:00 ET (12:00–13:00 UTC) to a plateau 40% to 60% above the average hour, which lasts until about 17:00 ET. They fall back overnight. **The long trough is Saturday 19:00 to Sunday 08:00 ET and Sunday 17:00 to Monday 02:00 ET**, about 24% to 39% below the average hour; Sunday 09:00–12:00 ET is shallower (−9% to −13%). From weekday peak to Sunday trough is about 2.7 to 1.
- **The Sunday 2 AM ET low is real.** Sunday 02:00–03:00 ET is −37% to −39% in the pooled week and −30% to −34% in 2024–2026. It is not unique, though: Saturday 19:00 to Sunday 08:00 ET and Sunday 17:00 to Monday 02:00 ET are almost as cheap.
- **UTC shows the same thing shifted.** The jump comes at 13:00 UTC, and the cheap block runs from Saturday 22:00 UTC to Monday 12:00 UTC. Whether US hours drive it is not tested here: the reviewer's split by US daylight saving found the profile as sharp in UTC as in ET, and slightly more stable across the two halves of the year in UTC [U: review rev368b L7, not in the scripts]. A fixed nightly window of UTC 03:00–09:00 saved within about 2 points of ET 22:00–04:00 in every year but 2024 (17.7% against 22.6%; 3.5's last column), so either may be used; whichever is chosen, the code names it as an IANA zone (America/New_York, or UTC) so that daylight saving is applied.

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

**Yes, it is real, large and stable** [M]. In all ten years the weekend and the night are cheaper, and the cheapest 4-hour slot falls on Saturday night or Sunday. The size varies from about 16% (2024) to about 50% (2020, 2026); why it varies, this data cannot show. The same profile recurs with a correlation of 0.65 to 0.88. The blocks of one 15-block chunk are strongly correlated, so the effective sample is about 890 chunks a year rather than 13,000 blocks; a 16% weekend gap is still far beyond sampling noise. Note, though, that 2025–2026 rates are quantised near 1 sat/vB (section 5), so their percentages are fractions of a single sat/vB.

### 3.3 When spikes start

A **raw onset** is a 15-block chunk whose median is at least twice that of the previous 7 days' chunks and at least 10 sat/vB, after a chunk that was not. There are 414, 2017–2026. But the weekday peak is about 2.7 times the Sunday trough (3.1), so in a volatile week ordinary working hours cross twice the weekly median. Only 130 raw onsets were still at twice the same reference one sample later (about 10 hours), and **88 two samples later (about 20 hours)**. Those 88 are the **spike onsets** used here [M, `season.py` 3c]:

| Day (ET) | 00–06 | 06–12 | 12–18 | 18–24 | Total |
|---|---|---|---|---|---|
| Mon | 1 | 6 | 8 | 1 | 16 |
| Tue | 1 | 7 | 2 | 1 | 11 |
| Wed | 3 | 7 | 8 | 4 | 22 |
| Thu | 4 | 8 | 4 | 3 | 19 |
| Fri | 6 | 4 | 3 | 0 | 13 |
| Sat | 0 | 2 | 1 | 1 | 4 |
| Sun | 0 | 1 | 0 | 2 | 3 |

**Spikes that last mostly begin on weekday working hours** [M]: 57 of 88 (65%) began Monday to Friday between 06:00 and 18:00 ET, which is 36% of the week's hours, and 3 (3.4%) on a Sunday. By day alone that is significant (chi-square 24.6 on 6 degrees of freedom; 5% critical value 12.6), and 57 of 88 against 36% is about 5.7 standard errors if the onsets were independent. They are not: merging onsets less than 3, 7 or 14 days apart leaves 81, 63 or 48 episodes, of which 54 (67%), 39 (62%) or 26 (54%) began on weekday working hours, z = 5.8, 4.3 or 2.7, with 2 on a Sunday [M, `season.py` 3c]. The direction holds; its strength falls as clustering is allowed for. The 28-cell chi-square (62.2 on 27) is only indicative, since most cells expect about 3 onsets. The raw onsets give a sharper but weaker-founded picture, 320 of 414 (77%) on weekday working hours and 15 on a Sunday (`season.py` prints both tables).

**Onset hours are threshold-crossing times.** A level that rises slowly crosses twice the 7-day median when the daily cycle peaks, on weekday working hours (+40% to +60%), so the detected hour is biased toward those hours even when the rise began earlier (review rev368b L4). The finding feeds no rule.

**Detection lag.** Sampled chunks start a median 9.7 hours apart and cover 15 blocks, so an onset in the unsampled 45 blocks or so is logged up to about 7 hours late, at the next chunk. That can move a night onset into the morning, or a late-afternoon one into the evening, so the hour-of-day split is blurred by up to about 7 hours; the day-of-week split much less.

### 3.4 What timing can and cannot do

**It cannot defend against a host that cheats in a spike** [I]. Losing the payment needs a 72-block stretch above 2L; a large burn needs one above L, and all of p − 330 can burn from about 4L/3 (2.3a). The host chooses its moment inside a stretch already running. Spikes above 100 sat/vB last from a day to about three weeks, inside runs above 20 that last weeks to months (2.4). The weekly trough is about 35% below the average hour. A stretch at 300 sat/vB therefore troughs near 195 on a Sunday: above the 50,000 floor's L (163), so a claim near p_min there still burns about 90% of p − 330 (1.5 × 195 × 152 = 44,460 of 49,670), though below its 2L (327), where the payment itself is at stake. A stretch at 500 troughs near 325, past 4L/3 (218), so the claim can burn all of p − 330, and about at that 2L. The weekly dip moves a stretch across the floor's levels only at the margin, and it stays far above R. A wallet cannot make the host's chosen moment a Sunday. The claim ladder has a deadline, so it cannot wait for one either. **Timing is no defence; the floor, the ladder, the drop and the towers are** (section 4.5).

**It can schedule the host's routine actions that have slack** [I]. These are:
- tree publication when a host chooses to publish a path;
- sweeps of the host's own outputs after E;
- the push of payouts, and any top-up the host or a tower pays;
- the on-chain part of a renewal, when one is needed;
- consolidations.

Some of these have a deadline behind the slack (review rev368b L5): a renewal's combined transaction must confirm before E (`LADDERING-DESIGN.md` 4.2 and 5.3, the dying period), and a silent member's forced exit must start before the end date (the designer, 1143/26: "the LSP must initiate the unilateral exit itself, and pay for the confirmation", as quoted in `docs/ux/SLICE-1.5-2-UX.md` row 34; owner decision 1). **The rule:** use the nightly window only while the slack left exceeds the window's wait, for example at least 24 hours before the deadline; otherwise act at once.

### 3.5 What scheduling saves

The method is leave-one-year-out: the slot is chosen on the other nine years only, then this year's **mean** rate in the slot is compared with the year's mean at a random time. Means, not medians, because fees add up.

| Year | Mean rate, any time | Weekly slot (from the other years) | Its mean | Saving | Nightly 6 h (from the other years) | Its mean | Saving | **Fixed 22–04 ET** saving (the recommended window) | Sat saved per 625-vB path, weekly slot | Fixed 03–09 UTC saving |
|---|---|---|---|---|---|---|---|---|---|---|
| 2017 | 170.6 | Sun 00–04 ET | 139.6 | +18.2% | 22–04 ET | 158.8 | +6.9% | +6.9% | 19,400 | +7.8% |
| 2018 | 37.9 | Sun 00–04 | 32.1 | +15.3% | 22–04 | 35.2 | +7.2% | +7.2% | 3,618 | +9.4% |
| 2019 | 29.1 | Sun 21–01 | 17.7 | +39.1% | 22–04 | 25.0 | +14.1% | +14.1% | 7,096 | +12.3% |
| 2020 | 41.9 | Sun 00–04 | 18.6 | +55.6% | 00–06 | 32.7 | +21.9% | +22.3% | 14,543 | +22.8% |
| 2021 | 34.7 | Sun 00–04 | 22.5 | +35.0% | 22–04 | 30.3 | +12.5% | +12.5% | 7,572 | +13.1% |
| 2022 | 8.8 | Sun 00–04 | 6.8 | +22.5% | 22–04 | 7.9 | +9.7% | +9.7% | 1,234 | +8.7% |
| 2023 | 38.3 | Sun 00–04 | 41.1 | **−7.3%** | 22–04 | 32.9 | +14.1% | +14.1% | −1,756 | +14.3% |
| 2024 | 24.2 | Sun 00–04 | 17.0 | +29.8% | 22–04 | 18.8 | +22.6% | +22.6% | 4,509 | +17.7% |
| 2025 | 2.50 | Sun 20–00 | 2.22 | +11.4% | 22–04 | 2.01 | +19.6% | +19.6% | 178 | +19.9% |
| 2026 | 1.35 | Sun 22–02 | 0.85 | +36.6% | 00–06 | 1.00 | +25.7% | +28.0% | 308 | +27.0% |

**The nightly window is the reliable one.** The window chosen on the other years was 22:00–04:00 ET in 8 of 10 years and 00:00–06:00 in 2020 and 2026; it saved 6.9% to 25.7%. The window recommended, 22:00–04:00 ET fixed, saved 6.9% to 28.0% in every year (about 16% on average). **The weekly slot saves more on average** (about 26%) but lost in 2023, a year whose weekends were sometimes its most expensive days (2.4's 2023 spikes); the data cannot say why. Combine them: act in the nightly window, and prefer Saturday or Sunday night when a week's slack allows.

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
| 2018 | −31.8 | −56.9 to +32.9 |
| 2019 | −23.6 | −48.7 to +2.9 |
| 2020 | −12.4 | −36.3 to +41.9 |
| 2021 | −17.1 | −42.5 to +86.2 |
| 2022 | −9.6 | −33.5 to +17.9 |
| 2023 | −19.0 | −32.3 to −0.7 |
| 2024 | −11.0 | −33.1 to +10.0 |
| 2025 | −6.7 | −26.3 to +12.6 |
| 2026 | +2.6 | −23.7 to +22.6 |

The 10th-to-90th-percentile spread is 1.3 days (2023) to 5.4 days (2021). Poisson alone gives ±11 hours (one standard deviation); hash-rate changes add a drift of hours to days. A 4-hour Sunday slot, or even a whole weekend, cannot be hit reliably 30 days ahead. **Schedule the push after E, not E** (D-feetime-4).

---

## 4. Detection and mitigation

### 4.1 Inputs

Every input is read from **at least two counted servers not run by the host's operator, or the wallet's own node, taking the higher reading**. That is the rule `CLAIM-FLOOR.md` uses for fee history [B: #355 D-claimfloor-6]. It fails closed: a server that lags or misreports low can never hold a level or an alert down, while one that reports high can only raise a level (levels 1 to 4 move optional work and banners) or an alert. Levels, hysteresis and the per-payment alerts all use these maxima (`monitor.py` `classify_servers()`).

| Input | What it is | Where a wallet gets it |
|---|---|---|
| `next_block` | the projected next block's median rate | the 1-block fee estimate: Esplora `GET /fee-estimates`, which Gazpacho already reads [C: `ports/chain/esplora.c`]; an own node's `estimatesmartfee 1` |
| `L6` | the median of the last 6 blocks' medians | block fee data from the counted servers [U: which call is cheapest is not checked] |
| `L72` | the lowest block median of the last 72 blocks (the floor's quantity) | as for L6; the floor already reads 90 days of it [C: `CLAIM-SAFETY.md` 9.1 item 5] |
| `depth(X)` | mempool vsize paying at least X sat/vB, in MvB (1 MvB is about one block) | Esplora `GET /mempool` (`fee_histogram`) and Electrum `mempool.get_fee_histogram` [U: not yet read in our ports]; an own node's mempool |
| `q90` | the 90-day 90th percentile of block medians | for R at the proposal [B: #363] |

### 4.2 The levels (D-feetime-1)

| Level | Name | Entered when (on the higher reading of the counted servers, at a tip) | What it means |
|---|---|---|---|
| 0 | calm | `next_block` ≤ R and depth(R) < 3 MvB | payouts at R get in |
| 1 | raised | `next_block` > R, or depth(R) ≥ 3 MvB | payouts need a top-up; the presets act [B: #344] |
| 2 | high | `next_block` ≥ 20 and L72 ≥ 20 | Low's ceiling reached; R is at most a quarter of the market |
| 3 | spike | `next_block` ≥ 100 and L72 ≥ 50 | above Normal's and the tower's ceiling: payouts wait |
| 4 | extreme | `next_block` ≥ 300 and L72 above 163.4 (both required) | the lowest floor's L (50,000 sat: (50,000 − 330)/304, unrounded) held for 12 hours: a claim near p_min still confirms, burning about 75% of p − 330 at L and up to all of it from about 4L/3 (218), where the member gets little or nothing though the host gains nothing; the payment itself is lost only above its 2L (327 for 50,000). The per-payment alerts below report each payment's own levels (D-feetime-9) |

**Per-payment alerts** (D-feetime-9). For each pending payment of p sat, the wallet compares L72 with that payment's own levels: above (p − 330)/304 (its L), "a claim would burn most of it", the text saying that from about 4L/3, (p − 330)/228, the claim can burn all of p − 330 (2.3a); above (p − 330)/152 (its 2L, the ladder's top rung), "it can be lost". **The L72 alert at 2L is a confirmation, not a warning** (review rev368b L3): L72 crosses 2L only once the market has held above it for 72 blocks, which is the moment the loss condition completes if the host's commitment confirmed at the stretch's start. So an **early stage** comes first: with `next_block` or L6 above the payment's 2L, "it may be lost if this lasts 12 hours". `monitor.py`'s `payment_exposure()` is this rule, on the servers' maxima. These are the levels of `CLAIM-SAFETY.md` 1.5 and 4.3; nothing new is computed.

**Warnings.** Warning W(X) is set for X in {20, 50, 100} when depth(X) ≥ 1 MvB while L6 ≤ X (D-feetime-2). It is an advisory signal, shown to the host and logged; it changes no level, and the backtest below does not support a number for it.

**Hysteresis.** The monitor climbs a level at the first tip where the higher reading of the counted servers meets its entry conditions; one server is enough. It drops a level only after 144 consecutive blocks in which **every** server (so the maximum) stayed below that level's entry conditions, the same cadence as the floor's recompute [B: #355 D-claimfloor-5].

`tools/feetime/monitor.py` models this rule for review: `classify()` for one set of readings, `classify_servers()` for the maxima, and `Monitor` for the 144-block drop. Its spot checks show one lagging server not holding level 4 down, and the drop to level 3 and then 2 at 144-block steps. No code under `core/` or `wallet/` implements it yet.

**What the data say about the triggers** [M, `monitor.py`]:

*Persistence.* Sampled chunks; "later" is the next sampled chunk, about 10 hours on. Two measures: the **state** (every chunk whose last 6 blocks' median is above X, long regimes such as all of 2017 included) and the **fresh crossing** (the previous chunk at or below X, this chunk's last 6 above X: the moment a rise is first seen):

| X | State: chunks with last-6 median above X | Still above X about 10 h later | About 20 h later | Fresh crossings | Still above X about 10 h later (95% interval) | About 20 h later | Base rate above X |
|---|---|---|---|---|---|---|---|
| 5 | 5,818 | 88% | 88% | 682 | 57% (53–60%) | 60% | 64.4% |
| 10 | 4,334 | 84% | 84% | 698 | 55% (51–59%) | 59% | 48.7% |
| 20 | 2,952 | 81% | 82% | 561 | 45% (41–50%) | 53% | 32.9% |
| 50 | 1,854 | 80% | 80% | 373 | 47% (42–53%) | 54% | 20.9% |
| 100 | 1,074 | 77% | 76% | 254 | 49% (43–55%) | 56% | 12.1% |
| 300 | 168 | 69% | 67% | 61 | 51% (39–63%) | 52% | 2.0% |

**A level already held tends to last; a fresh rise is close to a coin flip** [M]. Half of fresh crossings above 20 to 300 were gone 10 hours later, though that is still 1.4 to 25 times the base rate above X. Only level 1 reacts to a fresh rise, though. Levels 2 to 4 are gated on L72, a level already held for 12 hours, so the persistence that matters for them is the state's, 69% to 88% (review rev368b L6). The case for climbing at once is that, and that a false climb is cheap: levels 1 and 2 only defer optional host work and show a banner (4.3), and the monitor drops back after 144 blocks. Level 3 is dearer, since it pauses new factories (D-feetime-6) and stretches above 50 have held for months; its pause is re-confirmed every 7 days (4.3).

*Depth as an early warning.* mempool.space `/api/v1/statistics/all`, 7,261 twelve-hourly readings, 2017–2026. The backtest tests the rule as proposed, **depth(X) ≥ N MvB while L6 ≤ X**, with L6 taken at block level: the median of the last 6 sampled blocks, consecutive and at most an hour old at the reading. Only 1,802 readings have such blocks, since the sample holds a quarter of blocks in chunks; the others are not observed. Two targets, each on the block-level time base:
- **A, a block-level rise**: a sampled chunk with median above X, after one at or below X, followed by the next sampled chunk (about 10 hours later) also above X;
- **B, a 12-hour L72 stretch**: L72 > X beginning, on the all-time series with each 147-block group's value **centred on the blocks it averages** (the earlier version started it at the group's average height, about 12 hours late).

Warning readings less than 48 hours apart form one **episode**; an episode counts as followed when a rise begins within 48 hours of its first reading. Intervals are 95% Wilson intervals [M, `monitor.py` 4b]:

| X | Target | Depth at least | Fresh warning readings | Episodes | Episodes followed within 48 h (95% interval) | Base rate, every fresh reading (95% interval) | Rises | Rises with a fresh observed reading in the 24 h before | Of those, warned |
|---|---|---|---|---|---|---|---|---|---|
| 10 | A | 1 MvB | 44 | 43 | 17/43 = 40% (26–54%) | 16.7% (14.5–19.2%) | 378 | 78 | 9 |
| 10 | A | 3 MvB | 9 | 9 | 3/9 = 33% (12–65%) | 16.7% | 378 | 78 | 1 |
| 10 | B | 1 MvB | 44 | 43 | 4/43 = 9% (4–22%) | 9.6% (7.9–11.6%) | 131 | 39 | 2 |
| 10 | B | 3 MvB | 9 | 9 | 0/9 = 0% (0–30%) | 9.6% | 131 | 39 | 0 |
| 20 | A | 1 MvB | 31 | 31 | 19/31 = 61% (44–76%) | 9.9% (8.3–11.7%) | 260 | 57 | 11 |
| 20 | A | 3 MvB | 8 | 8 | 7/8 = 88% (53–98%) | 9.9% | 260 | 57 | 3 |
| 20 | B | 1 MvB | 31 | 31 | 2/31 = 6% (2–21%) | 5.2% (4.1–6.6%) | 89 | 27 | 2 |
| 20 | B | 3 MvB | 8 | 8 | 1/8 = 12% (2–47%) | 5.2% | 89 | 27 | 1 |
| 50 | A | 1 MvB | 32 | 30 | 15/30 = 50% (33–67%) | 5.8% (4.7–7.1%) | 173 | 44 | 9 |
| 50 | A | 3 MvB | 3 | 3 | 2/3 = 67% (21–94%) | 5.8% | 173 | 44 | 2 |
| 50 | B | 1 MvB | 32 | 30 | 9/30 = 30% (17–48%) | 4.4% (3.4–5.5%) | 81 | 28 | 7 |
| 50 | B | 3 MvB | 3 | 3 | 1/3 = 33% (6–79%) | 4.4% | 81 | 28 | 1 |
| 100 | A | 1 MvB | 16 | 15 | 5/15 = 33% (15–58%) | 4.1% (3.3–5.2%) | 117 | 37 | 3 |
| 100 | A | 3 MvB | 1 | 1 | 1/1 | 4.1% | 117 | 37 | 1 |
| 100 | B | 1 MvB | 16 | 15 | 0/15 = 0% (0–20%) | 2.9% (2.2–3.9%) | 59 | 17 | 0 |
| 100 | B | 3 MvB | 1 | 1 | 0/1 | 2.9% | 59 | 17 | 0 |

**What this supports: only that depth can raise the odds** [M]. Against block-level rises (A), at 1 MvB a warning episode was followed by a rise two to nine times as often as a fresh reading at random, and the intervals clear the base rate for X = 10, 20, 50 and 100 (at 3 MvB, 2 to 24 times, on 1 to 9 episodes). The hit rate is per episode and the base rate per fresh reading; episodes and readings are nearly equal here, so the comparison holds. Against 12-hour L72 stretches (B), it did no better than chance at X = 10, 20 and 100, and better only at 50 (30% against 4.4%). The samples are small (1 to 43 episodes a row), and a warning came before only a small share of the observed rises (9 of 78 at X = 10, 11 of 57 at 20 on target A). **No threshold or odds should be read from this table.** The earlier version's 41% to 89% came from a freshness test on the lagged group series, so many of its "fresh" readings were inside a rise already under way (review rev368a M1). Fixing that needs half-hourly mempool readings over years, or a full block fetch with recorded mempool snapshots (section 5).

### 4.3 What the wallet and the host do at each level

| Level | The member's wallet | The host |
|---|---|---|
| 0 calm | nothing visible | runs routine actions that have slack in the nightly window (3.5; D-feetime-3) |
| 1 raised | the payout screen shows the preset's estimate; presets act as today [B: #344] | delays sweeps and consolidations to the nightly window; pushes payouts at E + 1 at R (free) and tops up only in cheap hours |
| 2 high | a banner on the payout and join screens: "fees are high; payouts may wait" | proposes new factories only at the rule's R; prefers **renewal** over on-chain payouts for factories reaching E; no tree publication unless needed |
| 3 spike | the shown floor keeps its cadence, at most every 144 blocks (D-feetime-5); `payment_at_risk` texts carry the level [B: #359]; the join screen warns | **pauses new factories** (D-feetime-6), the pause re-confirmed by the operator every 7 days, otherwise it lapses to proposing at the rule's R with the join warning; offers every member at E a renewal or a cooperative move; defers its own sweeps; keeps the drop's duties (no change) |
| 4 extreme | as 3; and, at any level, the per-payment alerts of 4.2: "a claim would burn most of it" above the payment's L (all of p − 330 from about 4L/3), "it may be lost if this lasts 12 hours" on `next_block` or L6 above its 2L, "it can be lost" on L72 above its 2L (D-feetime-9) | as 3; any host-initiated close waits unless a deadline forces it |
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
| A6 Spike-timed terms | a proposal whose R is below the rule | C8's tree fee rate row, `max(100, min_tree_feerate)` [C: `spec/safety-rule.md` C8; B: #363] | — |

**How a count becomes a signal** [I]. Incidents in one spike are not independent: a host that fails once in a stretch likely fails again in it, and an honest host under load fails several times in the same one. So the count is of **distinct stretches** (each period at level 3 or more, from entry to the drop 144 blocks later) in which the host had at least one incident, not of incidents.

**The null is an honest host, not a host whose incidents ignore fees** (review rev368b M2). An honest host's failures and delays also concentrate in stretches, because load, fees and full mempools cause them, so "incidents only inside stretches" is what an honest host's record looks like too. For A1, A2 and A4 it holds by construction, since they are defined only at level 2 or 3 and above. The earlier version gave odds of f^k for k stretches (f the share of time at level 3 or more); that is the chance only for incidents independent of fees, so it greatly overstated how unusual an honest record is, and read as a false-positive rate it would flag honest hosts. **This note gives no odds.**

What the count **can** show: a host compared with **other hosts in the same stretches**, as its excess of incidents per stretch over the operator population (for example, it had an incident in a stretch where most hosts that a tower or directory watches had none, or its share of stretches with incidents is well above its peers'). What it **cannot** show: intent; anything from one host's count alone; or a rate against honest hosts, which needs a baseline of honest hosts' incident rates in and out of stretches, from signet or operations data, that does not exist yet. Stretches cluster in busy years, and in 2025–2026 none occurred, so the sample will be small. The wallet shows the count; a tower or a directory may publish it beside its peers'. It is evidence, not a verdict.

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
| `cycling_suspected` (vanished conflicts) | designed | [C: `REPLACEMENT-CYCLING.md` 4.3; cited in `exit.md`'s change log of 2026-12-19] |
| **M_spike**, "blocks a fee spike may outlast the allowance": 6 (`exit.md` 4.3, marked there as a value still to measure; signet cannot produce a spike), mainnet open (proposed 144); part of the member's margin M = 14; "fee spikes last no longer than M_spike" is a listed assumption, and "M_spike unmeasured" a listed gap; THREAT-MODEL-2's EXP-3 prescribes replaying two years of mainnet fee history for it | designed (open) | [C: `exit.md` 4.3 constants table, 5.8 (enforced versus assumed), 7.7 (the gaps); `safety-rule.md` section 7 and section 12 value 6; `THREAT-MODEL-2.md` 6, EXP-3] |
| The 1-block estimate from Esplora | built | [C: `ports/chain/esplora.c`] |
| **Mempool depth as an input; the five levels; hysteresis; W(X)** | **new** [P] | 4.1, 4.2 |
| **The host's schedule for actions with slack; not aiming E** | **new** [P] | 3.5, 3.6 |
| **The host's pause of new factories, and renewal offered in a spike** | **new** [P] | 4.3 |
| An immediate upward recompute of the shown floor at level 3 | considered, **not recommended** (D-feetime-5) | 4.3 |
| **Per-payment alerts at each pending payment's own L and 2L** | **new** [P]; reads `CLAIM-SAFETY.md`'s levels, computes nothing new | 4.2, D-feetime-9 |
| **Level tags and per-host counts of distinct stretches with incidents; event A5** | **new** [P] | 4.4 |

**What the data imply for M_spike** [I, from 2.2, 2.4 and 2.4a]. Natural spikes are not bounded by 6 blocks, nor by the proposed 144. On the 72-block series (2024–2026), 69% of the 12-hour stretches above 20 sat/vB, 38% above 50 and 57% above 100 lasted longer than 144 blocks; the longest lasted 6,111, 1,095 and 664 blocks. Since 2017, runs above 100 lasted up to 95 days (13,701 blocks) and stretches above 300 up to 13.7 days. So a margin of blocks covers a short burst, but no constant covers a spike in general. What carries the member through a long one is what it can pay: the anchors, the member's own coin and, for a payout, the child on its own output (`exit.md` 4.3's mitigation column), and the presets' ceilings (#344). **The spec does not say against which rate a spike is measured** (the member's planning rate, R, a preset's ceiling, the claim's top rung). The data give a length only once that rate is named, and the length at the plausible rates is days, not blocks. **Against EXP-3's pass rule** [C: `THREAT-MODEL-2.md` 6, EXP-3]: "the replayed spike is at most M_spike; otherwise the constants are raised before balances (signet) or mainnet". This note's replay is that experiment's mainnet half, and by that rule it **fails at both 6 and 144**: on the 72-block series 2024–2026, stretches lasted up to 6,111 blocks above 20 and 664 above 100 (2.4a). So option (a) of D-feetime-10, keeping M_spike as a short-burst margin, needs EXP-3's rule to change, not only `exit.md` 4.3. M_spike's remaining role is the exit-time margin (`safety-rule.md` C8, section 12 value 6), and `CLAIM-SAFETY.md` 9.1 item 10 already drops it from the own route's window; a value in days would blow up C8's exit-time sum. This is D-feetime-10, [UNCLEAR], for the owners of `exit.md` 4.3 and of THREAT-MODEL-2's EXP-3.

---

## 5. What the data cannot carry

1. **A quarter of all blocks, in 15-block chunks.** The share tables and profiles are unbiased samples. Stretches shorter than the 60-block cycle can fall between chunks, so 2.2 and 2.3 use the full group series. Onsets are logged up to about 7 hours late (3.3). The depth backtest (4.2) can observe L6 at only 1,802 of 7,261 mempool readings. A full block-by-block fetch would tighten 3.3, 4a and 4b.
2. **Group averages are pulled by odd blocks.** A 147-block group's average median can sit far above its typical block (2024's halving: 875 against the 72-block series' 506), and a near-empty block can do the same (a 72-block group of 85 in August 2024 whose sampled blocks were at most 8). The block peaks in 2.4 are single blocks.
3. **2025–2026 are quantised.** The source rounds many sub-1 sat/vB medians to 0, so those blocks' rate is floored at 0.1. Relative patterns in these years are coarse, and their absolute sizes are fractions of 1 sat/vB.
4. **The median is a pessimistic clearing line** (as in #344 2). A payout at R often gets in below the block's median, so 3.6's shares are lower bounds.
5. **Mempool readings are 12 hours apart** in the all-time statistics series. The early-warning backtest cannot show leads shorter than that, and its episodes number 1 to 43 a row. Finer series exist only for recent weeks (`/statistics/1m` is half-hourly), and recent weeks hold no spike.
6. **Miners' timestamps** can be off by up to about two hours, which blurs hour-of-week cells slightly.
7. **No attacker is modelled.** A host that buys a spike, rather than waiting for one, is outside fee history. That case is `CLAIM-SAFETY.md`'s.
8. **The past is not the future.** 2025–2026 show a regime of near-empty blocks. 2017 and 2023–2024 show how fast that can change. Thresholds and levels are written in sat/vB so they hold across regimes. The weekly profile was stable over ten years, but a new kind of traffic, such as 2024's round-the-clock inscriptions, can flatten it.

---

## 6. Decisions

- `D-feetime-1 [OPTIONS] The fee monitor's levels — options: (a) none, only the existing estimate; (b) three levels (calm / raised / spike); (c) five levels at R, 20, 100 with L72 50, and 300 with L72 above 163.4, tied to the presets' ceilings and the lowest (50,000) floor's L, unrounded and compared as the per-payment alert compares; every input the higher reading of the counted servers (D-claimfloor-6), so the monitor fails closed; climbing at once, on one server's high reading, and falling a level only after every server has been below its entry conditions for 144 blocks — choice: (c); each threshold is one the design already uses (2.5). Level 4 at the lowest floor's L is the cautious choice; a factory with a higher shown floor (78,000 for the standard 30 + 3-day factory) reaches its own L later, which its members' per-payment alerts cover (D-feetime-9). Only level 1 reacts to a fresh rise, which is still there 10 h later only 45% to 57% of the time (4a); levels 2 to 4 are gated on L72, a level already held 12 hours, whose state persists 69% to 88%. Climbing at once is justified by that, and because a false climb is cheap for levels 1 and 2 (they defer optional host work and show banners); level 3's pause is capped by a 7-day re-confirmation (D-feetime-6) — revisit with signet operation and the owner's preset numbers.`
- `D-feetime-2 [OPTIONS] The early warning from mempool depth — options: none; depth ≥ 1 MvB above X while L6 ≤ X, advisory; the same with a quantified threshold — choice: advisory only, deferring optional host work and changing no level. The backtest on one time base supports only that depth can raise the odds: it did against block-level rises, not against 12-hour L72 stretches except at 50, on 1 to 43 episodes a row with wide intervals (4.2); no threshold or odds are claimed. Building it needs a mempool histogram call in the chain port that does not exist yet [U] — revisit with half-hourly mempool readings over a spike, or a full block fetch.`
- `D-feetime-3 [OPTIONS] When the host runs routine actions that have slack (tree publication, sweeps, payout pushes and top-ups, renewals' on-chain part, consolidations) — options: any time; every night 22:00–04:00 ET; the same as UTC 03:00–09:00; Sunday 00:00–04:00 ET only — choice: nightly 22:00–04:00 ET by default, in the IANA zone America/New_York so daylight saving is applied (UTC 03:00–09:00 saved within about 2 points in every year but 2024, and may be used instead), Saturday or Sunday night when a week's slack allows; the window only while the slack left exceeds its wait, for example at least 24 hours before a deadline (a renewal's combined transaction before E, a silent member's forced exit), otherwise at once; the fixed nightly window saved 6.9% to 28.0% in every year since 2017 (about 16% on average); the weekly slot about 26% on average but lost 7% in 2023; the 28.0% is 2026's, whose rates are quantised. Consistent with the designer's view that the LSP carries on-chain fee risk and can smooth it for its clients (1242/1:41–46) — revisit yearly with fresh data; host operations only, no member rule.`
- `D-feetime-4 [UNCLEAR] Aiming the end date E at a cheap slot — options: aim E at a weekend; do not aim, schedule the push after E — choice: do not aim; 30 days ahead the chain's clock runs a median 43 h early to 3 h late by year, with a 10th-to-90th-percentile spread of 1.3 to 5.4 days (all ten years, 3.6), wider than a weekend; the payout has no deadline, so its push can wait for the slot — revisit if E's placement gains a reason to be precise (exit.md 3.3 bounds).`
- `D-feetime-5 [OPTIONS] The shown floor in a spike — position: p_min is recomputed at join, then at most every 144 blocks (D-claimfloor-5), from at least two counted servers' history, taking the maximum (D-claimfloor-6) — options: (a) keep the cadence; (b) recompute upward at once when the monitor reaches level 3 (never downward faster) — choice: (a). (b) would be safe, since raising the floor only refuses more payments (denial, not theft, #355), but it gains at most 144 blocks, and the 90-day maximum already covers most stretches; it would add a SAFE cadence change for little — revisit with the owner and the floor's implementer if signet shows payments accepted below a floor that the next recompute raised.`
- `D-feetime-6 [OPTIONS] New factories in a spike — options: no change; the host pauses proposals at level 3; the same with a cap, the operator re-confirming the pause every 7 days, else it lapses to proposing at the rule's R with the join warning; the wallet refuses to join at level 3 — choice: the host pauses with the 7-day re-confirmation, since stretches above 50 have held for months (all of 2017) and an uncapped pause could stop onboarding that long, and the wallet warns but does not refuse, because R and the floor are priced at the proposal and the member may still want in; a cheating host will not pause, so the warning is the member's part. The designer places on-chain fee risk on the LSP (1242/1:41–46) — revisit if hosts are seen proposing into spikes.`
- `D-feetime-7 [OPTIONS] Alerts that show a host cheating — options: none beyond today's events; tag every incident event with the fee level and count per host operator; plus a new event for a renewal declined in a spike (A5) — choice: tags and counts, and A5. The count is of distinct stretches at level ≥ 3 with at least one incident, not of incidents, since incidents in one spike are one draw. No odds are given: an honest host's incidents also concentrate in stretches (load causes them), and A1, A2 and A4 exist only at level 2 or 3 and above, so "only inside stretches" is what an honest record looks like; the earlier f^k assumed incidents independent of fees and would flag honest hosts (review rev368b M2). The count is read against other hosts in the same stretches (a host's excess incidents per stretch over the operator population); a rate against honest hosts needs a baseline from signet or operations data that does not exist yet. A single incident is no proof (an honest host also fails in spikes); the count is evidence, not a verdict. A5 needs a precise trigger from the spec pass, so that an honest host's capacity limits are not flagged — revisit with the local API's owners; event names and fields come from the spec pass.`
- `D-feetime-8 [UNCLEAR] Data resolution — options: the group series only (#310, #344, #355); block-level medians, a quarter of all blocks; every block — choice: a quarter, from the same public source; enough for the share tables and the hour-of-week profile (13,000 blocks a year), which are stable. Not enough for onsets (logged up to about 7 h late, 3.3) or for the depth backtest (L6 observed at 1,802 of 7,261 readings, 4.2), whose conclusions are stated qualitatively for that reason — revisit with a full block fetch before any threshold is set from 3.3 or 4b.`
- `D-feetime-9 [OPTIONS] Level 4's trigger and the member's alert near p_min (review rev368a M3) — position: CLAIM-SAFETY puts the loss of a payment at 2L (the ladder's top rung, (p − 330)/152, held for D/2 blocks); below it the claim pays at most 1.5 × the level × 152 vB, capped at p − 330 (4.3), so about 75% of p − 330 at L and **all of it from about 4L/3**, where the member gets little or nothing though the host gains nothing (2.3a: for the 50,000 floor, 0.27% of 2024's windows in that zone, none in 2025–2026; 15.5% of 2017's) — options: (a) level 4 at L72 above 163.4, the lowest floor's L, described as "payments near p_min may lose most or all of a claim to fees"; (b) level 4 at L72 above 327, its 2L; (c) (a) for the level, plus per-payment alerts at each pending payment's own L ("a claim would burn most of it", saying all of p − 330 from 4L/3), an early stage on `next_block` or L6 above its 2L ("it may be lost if this lasts 12 hours") and L72 above its 2L ("it can be lost", a confirmation), all on the servers' maxima — choice: (c); the level stays an early, cheap signal for the host's optional work, and the member is told about its own payment at the levels that matter for it, using only the floor's existing numbers — revisit with the wallet's alert texts (#359) and if D changes from 144.`
- `D-feetime-10 [UNCLEAR] M_spike (exit.md 4.3: "blocks a fee spike may outlast the allowance", 6 on signet, proposed 144 for mainnet; part of M = 14) — position: natural spikes outlast both; on the 72-block series 38% to 69% of 12-hour stretches above 20 to 100 sat/vB lasted more than 144 blocks, the longest 664 to 6,111 blocks, and since 2017 runs above 100 lasted up to 95 days (2.4a, 4.5); the spec does not say against which rate a spike is measured — options: (a) keep M_spike as a short-burst margin and state that long spikes are carried by the member's fee capacity (anchors, coin, own-output child), not by waiting; (b) set M_spike from data once a rate is named (the member's planning rate, R or a preset's ceiling), which gives days, not blocks; (c) both — choice: (c) tentatively, pending exit.md 4.3's owners and THREAT-MODEL-2 EXP-3's: this replay is EXP-3's mainnet half and fails its pass rule ("the replayed spike is at most M_spike") at both 6 and 144, so (a) needs EXP-3's rule changed too; M_spike's remaining role is C8's exit-time margin (safety-rule.md section 12 value 6), CLAIM-SAFETY 9.1 item 10 already drops it from the own route's window, and a value in days would blow up C8's exit-time sum; this note changes no constant — revisit at exit.md 4.3's mainnet constants (open point 17) and EXP-3.`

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

Every table in sections 1 to 4 is printed by these scripts from these copies; fix rounds 1 and 2 reran all four (round 2 added 2.3a, `regimes.py` 2f; the clustered onsets, `season.py` 3c; and the monitor's server maxima, hysteresis and early stage, `monitor.py`; every earlier table is unchanged). The copies used here were fetched on 2026-12-22. Their SHA-256 prefixes: `blocks.csv` `11794c2f163fe5f0` (133,768 rows); `frall.json` `14cdb063099e24c3`; `fr3y.json` `c89622db17b0ca04`; `stall.json` `db83c0fd79409129`. The series grow daily, so a later fetch differs in the last days and reproduces the earlier years.
