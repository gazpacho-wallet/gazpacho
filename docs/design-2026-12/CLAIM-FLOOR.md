# Claim safety: the protected floor scales with D, the factory's life and the member's backing

Design note, 2026-12-21, job `floordoc`; changes, round 1 (job `floorfix`, after two reviews). **SAFE lane, documents only** (it changes a rule of #310: how p_min is set). No spec, code or test changed; one model script is added under `tools/claimsafe/`. Proposed, for review.

**Owner direction, 2026-12-21:** the protected floor p_min is a function of the factory's claim delay D, its lifetime, the member's backing and the fee history, computed by the member's own wallet; the fee history is the only input to guard (the most cautious of the member's own servers, a minimum shipped with the release, or the member's own node); the join screen says where protection stops. This note makes that design precise. Announcing the floor to the host is this note's proposal, not part of that direction (D-claimfloor-7). The choices it had to make are the D-claimfloor rows (section 7).

**Round 1's rule, before anything else:** this note never lowers #310's accepted floor. #310's 50,000-sat term stays the minimum for a coinless member in every factory; the lifetime and D can only **raise** it. The evidence is too thin to lower it (1 to 6 separate fee episodes per cell since 2017, the end-date hold not modelled, section 6).

**Built on:** `CLAIM-SAFETY.md` (#310, merged: the ladder, p_min, `UNPROTECTED_MAX`), `CLAIM-WAYOUT.md` (#347, open, branch `claim-wayout` at `262f0219`: the backed top rate, D-wayout-5's per-member floor, `wayout.py`), `spec/terms.md` (the factory's terms) and `spec/channel.md` 7.3 (L6; #310's L12). **Scope:** as #310, the first milestone's advanceless design-2 trees.

**Marks.** **[M]** measured here with `tools/claimsafe/floor_life.py` on mempool.space's block fee-rate series, fetched 2026-12-21 (section 5). **[#310]**, **[#347]** carried over from those studies. **[C]** spec on main at `c4c56354`. **[R]** reasoned here. **[owed]** not yet measured.

---

## 1. The problem

A member received a payment and gave the host its secret. A thieving host can keep the payment by closing its channel at a moment when fees stay, for D/2 blocks, above what the whole payment can pay for its 152-vB claim [#310 1.4, 4.2]. Large payments always pay their way; small ones do not in high-fee stretches. So below some size a payment has only an economic floor under it: the member receives it, but a host that waits for the right stretch can keep it.

#310 draws that line with one number for every factory: p_min = max(50,000, 330 + 152 × 2L), or 150,000 without fee history [#310 9.1 item 5]. Below it, a payment counts toward `UNPROTECTED_MAX` (1% of the channel, at most 10,000 sat, `channel.md` 1.2 [C]), and is refused when that budget is full (L6 [C]).

One number is too low for some factories:
- **Risk is per unit of the member's time.** A thief host does not need to hold one payment for a whole life: it waits for a natural high-fee stretch and keeps the payment released at that moment, at most one per channel [#310 4.3, #347 3.2]. A member that moves from factory to factory (rotation, laddering: owner decisions Q21; the designer's 7-day active period) is exposed whenever such a stretch happens, however its time is cut into factories. So exposure is compared over a fixed horizon, never shorter than #310's 30 days: **H = max(T, 30 days)**. A member in 7-day factories is held to #310's monthly exposure; a 90-day factory, which gives the host three months of stretches against one payment, needs a higher floor.
- **D matters.** The host must hold the market above the claim's top rate for D/2 blocks; D = 288 cuts the stretches that last long enough [#347 3.2]. Here it is used only to compare against #310's own exposure at that D, not to lower the floor (D = 288 is in any case not usable yet, 2.5).
- **Backing matters.** A member that has locked part of its balance behind its claim has a higher top rate, so a lower floor gives the same protection [#347 4.6, D-wayout-5], but only when the locked balance really covers it (2.2 item 5).

## 2. The floor

### 2.1 The inputs

| Input | What it is | Where it comes from |
|---|---|---|
| D | `claim_delay`, the blocks the host's HTLC-timeout waits after its commitment confirms [#310 9.1 item 1] | The factory's terms, co-signed at creation |
| T | The factory's whole life in blocks: from the funding's confirmation to E, the last block at which the host can still close before the payouts (`terms.md` records 26 and 28, `lifetime_blocks` and `winddown_blocks`, and E's placement, 4.5 [C]). It includes the wind-down and E's slack | The factory's terms, co-signed at creation |
| b | The member's backing: coinless, or locked backing X = min(balance locked on n, k × p, X_abs) with the person's k (1, 2 or 4) and X_abs [#347 4.3, 4.6, D-wayout-1, D-wayout-13] | The member's own setting, its own locked output and its balance |
| L | The highest level the block median fee rate held for D/2 consecutive blocks within the last W = max(90 days, T) | Fee history (section 3) |

### 2.2 f, precisely

The claim's top rate, for a payment p:
- coinless: top₀(p) = (p − 330)/152 sat/vB [#310 5.1];
- backed: top_b(p) = max((p − 330)/152, (p − 330 + X)/210), X = min(balance locked on n, k × p, X_abs) [#347 3.1, 4.3].

A payment can be waited out in a window only if top(p) is below that window's L_win, the highest level the block median held for D/2 consecutive blocks during it [#310 3]. Over a fee series, the **exposure** of p at (D, T) is the share of H-long windows, H = max(T, 30 days), one starting each day, in which that happens.

**The floor:**

  **coinless: p_min = max(50,000, P_rel(D, T, coinless), p_rate(L, coinless))**

  **backed (only when the balance check of item 5 passes): p_min = max(htlc_min, P_rel(D, T, k), p_rate(L, k))**, never above the coinless p_min;

  **without usable fee history (3.3): p_min = max(the last p_min computed for this factory, P_none, P_rel(D, T, b))**,

where:
1. **50,000 is #310's accepted floor and stays a minimum.** No cell of the table, no factory length, no D and no fee reading takes a coinless member below it.
2. **P_rel(D, T, b), the release minimum; it can only raise the floor.** The smallest payment, on a 1,000-sat grid, whose exposure at (D, T, b) is at most ε_D in each of two series: every block since 2017, and the last three years. ε_D is, per series, the exposure #310 accepts for a coinless 50,000-sat payment over 30 days **at the same D** (#347 4.6's reference per D): since 2017, 7.06% at D = 144 and 5.40% at D = 288; in the last three years 5.65% and 0 [M]. P_rel is the larger of the two series' values, and never below the same backing's 30-day value. It is computed from the whole history and shipped with each release as a table (5.2). Backed rows exist for X_abs = 50,000; any other X_abs uses the coinless row until it is tabulated (D-claimfloor-11).
3. **Looking up T: round up, never down.** Every factory of up to 30 days uses the 30-day row (its horizon is 30 days). A longer factory uses the next row at or above its T **to E** (wind-down and slack included): a 30 + 3-day factory (the designer's standard shape, T ≥ 33 days) uses the **60-day row, 78,000 sat**, although its own value would be 52,000 since 2017 and 61,000 in the last three years [M]; a 61-day factory uses the 90-day row. Above 90 days: P_none until a row is tabulated. D rounds down to a row (D-claimfloor-4).
4. **p_rate(L, b), the recent-market term.** The smallest payment whose top rate is at least 2L, #310's margin of 2:
   - coinless: 330 + 304L [#310 9.1 item 5];
   - backed: min(330 + 304L, max((420L + 330)/(1 + k), 420L + 330 − X_abs)) [#347 4.6].
5. **Backing lowers the floor only when the wallet has verified the balance.** At the moment it accepts a payment p (at commit, and again before release), the wallet checks that the balance it has locked on n covers min(k × p, X_abs). It uses the row of the largest k (of the person's setting or below) whose min(k × p, X_abs) the locked balance covers for this p; if none, the coinless floor. The backing must also be locked and present on the host's commitment at commit [#347 4.3 item 1, 4.6]. If it is voided, or the balance no longer covers it at release, the payment is counted again against the coinless floor. Example: k = 4 and 3,000 sat locked on n in a 30-day factory: min(4 × 19,000, 50,000) = 50,000 is not covered, nor are the k = 2 or k = 1 amounts (46,000, 35,000), so the floor is the coinless 50,000.
6. **P_none = 150,000**, #310's value without fee history, shipped with the release. It is above 330 + 152 × the worst window's level since 2017 (932 sat/vB: 141,994) [M], and above every cell of 5.2.

Every term is at least as high for a coinless member as for a backed one, so backing never raises the floor. Today p_rate is small (the last 90 days' L is 4 sat/vB at D = 144: 1,546 sat [M]), so the release minimum sets the floor: 50,000 sat for a coinless member in any factory of up to 30 days at D = 144, 78,000 for 31 to 90 days, and 19,000 at k = 4 (with the balance to cover it) for up to 30 days.

### 2.3 Computed by the member's own wallet

- **At join,** before the member signs, its wallet computes p_min from the proposed terms (D, T), the person's backing setting and the fee history, and shows it (section 4).
- **During the factory,** the wallet recomputes it at most every 144 blocks while it runs, always with the whole T (not the life remaining), and with the backing that is locked at that moment (D-claimfloor-5).
- **The floor never falls because an input disappears.** It falls only on a fresh reading taken under 3.2's guards. A reading older than 1,008 blocks that cannot be refreshed counts as no usable history (3.3).
- **No one else computes it for the member.** The host never sends a floor, a level or a fee series that the wallet uses (3.2).

### 2.4 Applied per incoming payment

#310's L12 (proposed: "p ≥ p_min, or L6" [#310 9.2]), with this p_min. Before it commits an incoming payment, and again before it releases the secret, the member checks, with p the total of every part carrying the payment's hash [#310 9.1 item 8]:
- **p ≥ p_min: protected.** The ladder and the two tower acknowledgements of #310 apply (L11).
- **p < p_min: counted.** The payment counts toward L6's `UNPROTECTED_MAX`; it has only the economic floor of 1.
- **Counted, and the budget is full: refused.** At commit the member refuses the update; at release (the floor rose, or backing was voided or no longer covered, since commit) it fails the payment back and never sends the secret.

As #347 3.3 notes, a single payment between `UNPROTECTED_MAX` (at most 10,000 sat) and p_min is therefore always refused. That is the price of the floor, and the join screen says so (section 4).

### 2.5 D = 144 is the default; D = 288 rows are conditional

The D = 288 rows of 5.2 apply only once D = 288 is adopted, which needs two things from claim safety part 1 (#354): the owner's change of the 288-block cap (D-claim1-10, [CRITICAL]: under C_EXT_MAX = 288 every external receive at D = 288 is refused) and I-2 ((b′)), without which an LDK payer through Eclair-default nodes reaches only 2 hops. Until then every factory uses D = 144 and its rows. The D = 288 rows already follow #347 4.6's reference per D, so they match #347's backed values (34,000 / 23,000 / 18,000 at 30 days); for the backed cells this note follows #347 4.6 and adds the lifetime.

## 3. The inputs and their guards

### 3.1 Three inputs need no guard

- **D and T** are in the factory's terms, co-signed by every member at creation (`terms.md` [C]). The host cannot change them afterwards.
- **The backing** is the member's own: its setting, its consent, its locked output and its balance, which the wallet checks itself (2.2 item 5) [#347 4.3].

### 3.2 Fee history is the one input to guard

A source that reports fees too low lowers the floor; one that reports them too high only refuses more payments (denial, not theft). So the wallet takes, for L (D-claimfloor-6):
1. **The most cautious level across its own servers.** L is the maximum over at least two counted servers, those the member chose and the host's operator does not run (`exit.md` 4.6, `watchtower.md` 7.2 [C]), each giving mempool-style block fee-rate history (`/api/v1/mining/blocks/fee-rates/3m` covers W up to 90 days) [#310 4.6]. **Never a server, a level or a floor the host suggests.**
2. **The release minimum.** P_rel and the 50,000 minimum ship in the release. Servers that all lie low can bring the floor down to them and no further: the economic floor the release accepts.
3. **The member's own node, which needs no one else.** A wallet with its own full node computes each block's median fee rate itself (Bitcoin Core's `getblockstats`, `feerate_percentiles`) [R]. The node counts only if it is unpruned or still holds block and undo data for the whole W; a node pruned past W counts as no node. Its percentiles are weighted by size and computed per block, where the servers' series average over a few blocks; that difference errs toward caution.
4. **When several sources answer** (an own node and servers), L is the maximum over all of them, never the node alone and never one server alone.

### 3.3 No usable fee history

There is no usable history when the wallet has no own node that counts and fewer than two counted servers answer, or the newest reading is older than 1,008 blocks. Then **p_min = max(the last p_min computed for this factory, P_none, P_rel)**: never a lower fixed value. Measured since 2017, the rule with history reaches 283,658 sat in the worst stretch (p90: 125,274) [M]; losing the servers in such a stretch keeps that value instead of falling to 150,000. A wallet that never had a reading for this factory uses P_none.

## 4. What the person sees, and what the host is told

**The join screen** (D-claimfloor-8) shows, for this factory's terms and the person's backing, the owner's line unchanged:

> In this factory, payments under X sats are only partly protected.

with X = p_min, and under it, always:

> The host cannot keep a payment of X sats or more by waiting for high fees. Smaller payments: up to N sats at a time are received but can be lost if the host waits for high fees; a single payment from N + 1 up to X sats is refused. X can rise if fees rise.

with N = `UNPROTECTED_MAX` for this channel; and, when it would, "Turning on backing would lower X to Y." A later rise of p_min is shown in the factory's detail view.

**Announcing the floor to the host** (D-claimfloor-7, a proposal). The member tells the host its **coinless** floor, at the channel's start and whenever it changes. The host can then fail at once, toward the payer, a payment below it that the member's L6 budget cannot take, instead of routing it to a refusal. The host already knows that budget's use: it sees every pending payment of the channel. The coinless floor does not tell the host which members are backed: an exact floor would mark the coinless members as the ones worth waiting on, and remove the deterrent of #347 3.2 (a rational thief cannot tell whether a stretch is enough). Payments between a backed member's floor and its coinless floor are then routed to it and accepted. The message's field number is taken by the spec pass, not here.

**The wallet may always be stricter.** The announcement is a hint for routing, not a promise. The member's own check of 2.4 governs; it may raise its floor (a new reading, strict mode D-wayout-9, voided backing) and refuse before the host has heard. A host routing below an announced floor gets an ordinary refusal.

## 5. Calibration

### 5.1 Exposure by horizon [M]

`floor_life.py` is `wayout.py`'s model with the window's length as a parameter [#347 11]. Its 30-day rows reproduce #310 4.2 and #347 3.2: since 2017 exactly (D = 144: 37.0% / 7.1% / 2.5% at 10,000 / 50,000 / 100,000), and 2024–2026 within 0.1 point on a series fetched a day later (15.8% / 5.6% / 0, against #347's 15.8% / 5.7% / 0). Share of H-long windows (H = max(T, 30 days)) in which a coinless payment could be waited out (an upper bound, as in #310). The 30-day row is every factory of up to 30 days:

| Series | D | T | 2,000 | 10,000 | 20,000 | 50,000 | 100,000 | 200,000 |
|---|---|---|---|---|---|---|---|---|
| 2017–2026 | 144 | ≤ 30 days | 77.1% | 37.0% | 21.3% | 7.1% | 2.5% | 0 |
| | | 60 | 81.3% | 44.2% | 29.2% | 12.0% | 4.5% | 0 |
| | | 90 | 82.1% | 48.2% | 35.3% | 16.6% | 6.2% | 0 |
| | 288 | ≤ 30 | 75.3% | 34.0% | 19.9% | 5.4% | 0.9% | 0 |
| | | 60 | 80.5% | 40.4% | 28.1% | 8.7% | 1.7% | 0 |
| | | 90 | 82.1% | 45.2% | 34.2% | 11.6% | 2.5% | 0 |
| 2024–2026 | 144 | ≤ 30 | 38.7% | 15.8% | 9.8% | 5.6% | 0 | 0 |
| | | 60 | 47.7% | 26.4% | 14.3% | 10.5% | 0 | 0 |
| | | 90 | 50.4% | 30.7% | 16.1% | 13.8% | 0 | 0 |
| | 288 | ≤ 30 | 25.8% | 8.4% | 3.1% | 0 | 0 | 0 |
| | | 60 | 29.5% | 12.9% | 6.1% | 0 | 0 | 0 |
| | | 90 | 33.4% | 16.1% | 9.3% | 0 | 0 | 0 |

Why not per factory life: round 0 measured exposure over each factory's own life and so gave 7-day factories 31,000 (D = 144). Measured per 30 days, 31,000 is exposed in 13.1% of windows since 2017, against the 7.06% #310 accepts (review A's re-run): a member in weekly factories would be about twice as exposed per month. The script prints the backed (k = 1) rows as well.

### 5.2 The shipped table, and how often the rule misses [M]

P_rel per cell, as shipped: the larger of the two series' values, coinless never below 50,000, each row never below the same backing's 30-day row. "Missed" is the share of windows since 2017 (2024–2026 in brackets) in which a coinless payment just above the rule's p_min = max(the shipped value, 330 + 304L) could still be waited out, with L from the max(90 days, T) before the window. "Episodes" is the number of separate fee episodes (runs of consecutive exposed windows) just below the 2017–2026 value (2024–2026 in brackets): the evidence each cell rests on.

| D | T (to E, rounded up) | coinless | k = 1 | k = 2 | k = 4 | exposure, coinless | missed, coinless | episodes |
|---|---|---|---|---|---|---|---|---|
| 144 | ≤ 30 days | **50,000** | 35,000 | 23,000 | 19,000 | 7.06% (5.65%) | 1.64% (2.37%) | 6 (2) |
| 144 | 31–60 | **78,000** | 57,000 | 57,000 | 57,000 | 4.54% (0) | 2.16% (0) | 4 (1) |
| 144 | 61–90 | **78,000** | 57,000 | 57,000 | 57,000 | 6.23% (0) | 3.96% (0) | 3 (1) |
| 288* | ≤ 30 | 50,000 | 34,000 | 23,000 | 18,000 | 5.40% (0) | 0 (0) | 4 (1) |
| 288* | 31–60 | 53,000 | 37,000 | 25,000 | 23,000 | 5.39% (0) | 0.45% (0) | 3 (1) |
| 288* | 61–90 | 60,000 | 41,000 | 32,000 | 32,000 | 4.30% (0) | 1.30% (0) | 1 (1) |

\* Conditional on D = 288 being adopted (#354 D-claim1-10 and I-2, 2.5). D = 144 is the default.

Checks: the D = 144, ≤ 30-day row is #310's 50,000 (1.64% missed: #310 4.6's 1.6%) and #347's P(k, 50,000) = 35,000 / 23,000 / 19,000; the D = 288, ≤ 30-day row is #347 4.6's 34,000 / 23,000 / 18,000. The last three years set the D = 144, 60- and 90-day values (78,000 and 57,000; the whole series alone gives 63,000 / 44,000 / 37,000 / 37,000 and 67,000 / 46,000 / 42,000 / 42,000): the 2024 halving stretch (506 sat/vB) sits in a tenth of those windows. At k = 2 and 4 the 50,000 cap binds there, so they equal k = 1. The worst window's floor, 141,994, is below P_none in every cell. The numbers reproduce on both reviewers' copies of the 2017–2026 series.

**Misses against #310's 1.6%.** #310 accepted its whole rule, max(50,000, 330 + 304L), missing 1.6% of 30-day windows since 2017 (2.4% in the last three years). This table matches #310's *exposure* of the static term, not its misses: the 61–90-day row misses 3.96% of 90-day windows (2.16% for 60 days at the shipped 78,000; 3.8% to 4.0% with the 2017 series' own 63,000 and 67,000). Bringing the 60- and 90-day rows' misses down to 1.64% needs a static term of **134,000** sat at D = 144 (D = 288: 52,000 and 53,000, below the shipped values) [M]. That is the owner's choice (D-claimfloor-13); this note keeps 78,000, since 3.96% per 90 days is about 1.3% per 30 days, no worse per month than #310's 1.6%.

### 5.3 Still owed

- Lives longer than 90 days, and lives to E with the end-date hold added (#310 4.2) [owed]. Measured as a proxy: 12 days (a 7-day life plus a 5-day hold) is still inside the 30-day horizon; a 30 + 3-day factory with a 5-day hold (38 days) stays in the 60-day row.
- X_abs other than 50,000, and backed rows for option (d) of D-claimfloor-13 [owed].
- A block-by-block series for the last three years (the series used here has points about 72 blocks wide; since 2017, about 149, so D = 144 and 288 are partly indistinguishable there) [owed].
- A table refreshed with each release's data, and the rule for a refresh that lowers a value (D-claimfloor-9) [owed].

## 6. Honest limits

- **It looks backward, on thin evidence.** Each cell rests on 1 to 6 separate fee episodes since 2017 (5.2); one new episode can move a cell by tens of thousands of sat. P_rel is fitted on the series it is judged on. This is why it may only raise #310's floor, never lower it.
- **Misses.** In 0 to 3.96% of windows since 2017 (most at D = 144 for 61 to 90 days) a payment just above p_min could still have been waited out [M, 5.2]; #310 found 1.6% to 3.0% for 30-day lives. The figure models the join-time floor; the recomputation of 2.3 only helps payments received later.
- **The small-payment residual for members with no backing.** A coinless member's floor is today 50,000 to 78,000 sat by factory at D = 144. Below it, a payment of up to `UNPROTECTED_MAX` is received and has only an economic floor: it is lost if the host waits for a natural stretch (5.1); a single larger one is refused. Backing lowers the floor only after the member has a balance that covers it; a new member's first payments have none [#347 4.3 item 6].
- **"Protected" is not "arrives whole".** Above the floor the host can still choose the moment and make the claim burn up to p − 330 [#310 4.3].
- **The window is longer than the life.** The end-date hold lets the host close after E's nominal date; not modelled here, as in #310 4.2 (D-claimfloor-10). The round-up of 2.2 item 3 and the 30-day minimum horizon cover the calm-week hold (3 to 5 days) for 7-day and 30 + 3-day factories, not a hold in rising fees.

## 7. Decisions

- **D-claimfloor-1** `[CRITICAL] What the floor is compared on — position: the owner approved a floor that scales with D and lifetime (owner, 2026-12-21); round 0 equalised exposure per factory life and so lowered #310's 50,000 for 7-day factories (31,000) and at D = 288 (43,000); both reviews NACKed that (per month, 7-day factories were about twice as exposed; 1 to 12 episodes per cell) — options: (a) per life, one ε (round 0); (b) max(50,000, P_rel) with exposure per H = max(T, 30 days) and a reference per D; (c) (b) without the 50,000 minimum — choice: (b): #310's 50,000 stays the minimum, P_rel only raises it, risk is compared per month — revisit only with block-by-block data, the hold modelled and two reviews; lowering 50,000 is the owner's call.`
- **D-claimfloor-2** `[OPTIONS] Which history sets P_rel — position: the owner said "from the full history"; the last three years alone give higher values at D = 144 for 60 and 90 days (78,000 against 63,000 and 67,000) — options: the whole series; the larger of the whole series and the last three years, each against its own reference — choice: the larger, the more cautious — revisit at each release's refresh.`
- **D-claimfloor-3** `[OPTIONS] The lookback W of the recent-market term — options: 90 days (#310); max(90 days, T); max(90 days, 4T) up to 365; 365 days — choice: max(90 days, T): it equals #310 up to 90 days; in round 0, longer lookbacks left the 60-day misses at 3.6% to 4.0% — revisit with block-by-block data.`
- **D-claimfloor-4** `[OPTIONS] T and D between table rows — options: interpolate; round T up and D down to the next row, P_none outside the table; use the life remaining — choice: round T (to E, wind-down and slack included) up and D down: a 30 + 3-day factory uses the 60-day row (78,000), conservative by 17,000 to 26,000 sat against its own value — revisit when rows at 45 days and above 90 days are tabulated.`
- **D-claimfloor-5** `[OPTIONS] When the wallet recomputes — options: once at join; at join and then at most every 144 blocks; at every commit — choice: at join, then at most every 144 blocks while running — revisit with signet refusal data.`
- **D-claimfloor-6** `[OPTIONS] Fee-history sources — options: two counted servers, maximum; one own node; a host-sent series — choice: at least two counted servers not run by the host's operator, or one own node not pruned past W; the maximum over every source that answered; never host-suggested; always at least 50,000 and P_rel — revisit if Electrum-style servers gain a fee history call.`
- **D-claimfloor-7** `[OPTIONS] Announcing the floor (a proposal, not in the owner's direction) — options: none; the exact floor; the coinless floor — choice: the coinless floor: it gives the host the routing hint without telling it who is backed (the exact floor marks coinless members as the ones worth waiting on); the price is routing some payments a backed member could have taken less directly — revisit with the owner.`
- **D-claimfloor-8** `[UNCLEAR] The join screen's words — position: the owner's line is kept verbatim; it does not say that a payment between N and X is refused, or that X can rise — options: the line alone; the line and a mandatory detail line — choice: the line and a mandatory detail line naming the refused band (N + 1 to X sats) and that X can rise — revisit with the screen review.`
- **D-claimfloor-9** `[UNCLEAR] Refreshing the shipped table — options: refresh each release freely; refresh each release, a lowered value needs a SAFE review with two reviewers — choice: the latter, and never below 50,000 coinless — revisit when release engineering sets its checklist.`
- **D-claimfloor-10** `[UNCLEAR] The end-date hold lengthens the host's window past E (#310 4.2) — options: T to E (as here); T to E plus the hold's ceiling — choice: T to E with the round-up and the 30-day minimum horizon, until the hold is modelled [owed] — revisit with that measurement.`
- **D-claimfloor-11** `[OPTIONS] Backing caps without a row — options: compute P_rel on the device; use the coinless row — choice: the coinless row (the device does not carry the history); rows for more X_abs values at the next refresh — revisit with D-wayout-13's answer.`
- **D-claimfloor-12** `[UNCLEAR] Signet and regtest — position: signet has no fee market, so the table means nothing there — options: the real table; a test floor set by the test terms — choice: a test floor, so tests cross both sides of it; real factories always use the shipped table — revisit at the spec pass.`
- **D-claimfloor-13** `[OPTIONS] Calibrate on exposure or on misses for 31- to 90-day factories at D = 144 — position: #310 accepted its rule missing 1.6% of 30-day windows; the shipped 78,000 misses 2.16% (60 days) and 3.96% (90 days) since 2017 — options: (c) exposure-matched, 78,000; (d) miss-matched, 134,000 (backed rows to be computed) — choice: (c), tentatively: per month 3.96% per 90 days is about 1.3%, no worse than #310, and (d) refuses every single payment from about 10,000 to 134,000 sat in those factories — revisit with the owner.`
- **D-claimfloor-14** `[UNCLEAR] "The release-shipped minimum" when fee history is lost — options: P_rel (the table); P_none (150,000, #310's no-history value) — choice: both, with the last computed floor: max(last p_min, P_none, P_rel); the most cautious reading — revisit with the owner.`
- **D-claimfloor-15** `[DEVIATION] Backing needs a balance check — position: round 0 let locked backing lower the floor without checking it covers min(k × p, X_abs), unlike #347 4.3 — options: as round 0; the largest k whose amount the locked balance covers at acceptance — choice: the latter, as #347 — revisit: none, it restores #347.`

## 8. Reproducing

- Fetch mempool.space's `/api/v1/mining/blocks/fee-rates/{3m,3y,all}` as `fr3m.json`, `fr3y.json` and `frall.json`.
- Run `python3 -I tools/claimsafe/floor_life.py frall.json 1483228800 2017-2026`, the same with `fr3y.json 1704067200 2024-2026`, and `fr3m.json -` for the last 90 days' level. It reuses `round1.py`'s loader.
- 5.1 and 5.2 are its output; P_rel in 5.2 is the larger of the first two runs' values (with the 50,000 minimum and the 30-day row as floors); the "shipped table" lines check 5.2's values, and "Q_miss" gives option (d) of D-claimfloor-13.
