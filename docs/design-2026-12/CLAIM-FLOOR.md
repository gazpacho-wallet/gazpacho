# Claim safety: the protected floor scales with D, the factory's life and the member's backing

Design note, 2026-12-21, job `floordoc`. **SAFE lane, documents only** (it changes a rule of #310: how p_min is set). No spec, code or test changed; one model script is added under `tools/claimsafe/`. Proposed, for review.

**The owner approved this design on 2026-12-21** ("owner, 2026-12-21"): the protected floor p_min is a function of the factory's claim delay D, its lifetime, the member's backing and the fee history, computed by the member's own wallet; the fee history is the only input to guard; the join screen says where protection stops; the floor is announced to the host. This note makes that design precise. The choices it had to make are the D-claimfloor rows (section 7).

**Built on:** `CLAIM-SAFETY.md` (#310, merged: the ladder, p_min, `UNPROTECTED_MAX`), `CLAIM-WAYOUT.md` (#347, open, branch `claim-wayout` at `262f0219`: the backed top rate, D-wayout-5's per-member floor, `wayout.py`), `spec/terms.md` (the factory's terms) and `spec/channel.md` 7.3 (L6; #310's L12). **Scope:** as #310, the first milestone's advanceless design-2 trees.

**Marks.** **[M]** measured here with `tools/claimsafe/floor_life.py` on mempool.space's block fee-rate series, fetched 2026-12-21 (section 5). **[#310]**, **[#347]** carried over from those studies. **[C]** spec on main at `c4c56354`. **[R]** reasoned here. **[owed]** not yet measured.

---

## 1. The problem

A member received a payment and gave the host its secret. A thieving host can keep the payment by closing its channel at a moment when fees stay, for D/2 blocks, above what the whole payment can pay for its 152-vB claim [#310 1.4, 4.2]. Large payments always pay their way; small ones do not in high-fee stretches. So below some size a payment is only partly protected: the member receives it, but a host that waits for the right stretch can keep it.

#310 draws that line with one number for every factory: p_min = max(50,000, 330 + 152 × 2L), or 150,000 without fee history [#310 9.1 item 5]. Below it, a payment counts toward `UNPROTECTED_MAX` (1% of the channel, at most 10,000 sat, `channel.md` 1.2 [C]), and is refused when that budget is full (L6 [C]).

One number is wrong in both directions:
- **The host's waiting room grows with the factory's life.** It may close at any moment until E. A 90-day factory gives it three times the stretches of a 30-day one; a 7-day factory a quarter. The 50,000 term was measured for 30-day lives at D = 144 [#310 4.6].
- **D matters.** The host must hold the market above the claim's top rate for D/2 blocks; D = 288 halves the stretches that last long enough [#347 3.2].
- **Backing matters.** A member that has locked part of its balance behind its claim has a higher top rate, so a lower floor gives the same protection [#347 4.6, D-wayout-5].

## 2. The floor

### 2.1 The inputs

| Input | What it is | Where it comes from |
|---|---|---|
| D | `claim_delay`, the blocks the host's HTLC-timeout waits after its commitment confirms [#310 9.1 item 1] | The factory's terms, co-signed at creation |
| T | The factory's whole life in blocks: from the funding's confirmation to E, the last block at which the host can still close before the payouts (`terms.md` records 26 and 28, `lifetime_blocks` and `winddown_blocks`, and E's placement, 4.5 [C]) | The factory's terms, co-signed at creation |
| b | The member's backing: coinless, or locked backing X = min(k × p, X_abs) with the person's k (1, 2 or 4) and X_abs [#347 4.3, D-wayout-1, D-wayout-13] | The member's own setting and its own locked output |
| L | The highest level the block median fee rate held for D/2 consecutive blocks within the last W = max(90 days, T) | Fee history (section 3) |

### 2.2 f, precisely

The claim's top rate, for a payment p:
- coinless: top₀(p) = (p − 330)/152 sat/vB [#310 5.1];
- backed: top_b(p) = max((p − 330)/152, (p − 330 + min(k × p, X_abs))/210) [#347 3.1].

A payment can be waited out in a life only if top(p) is below that life's L_life, the highest level the block median held for D/2 consecutive blocks during the life [#310 3]. Over a fee series, the **exposure** of p is the share of T-long lives (one starting each day) in which that happens.

**The floor:**

  **p_min(D, T, b, L) = max(htlc_min, P_rel(D, T, b), p_rate(L, b))**, and **p_min = P_none** when the wallet has no fee history it may use (3.2),

where:
1. **P_rel(D, T, b), the release minimum.** The smallest payment, on a 1,000-sat grid, whose exposure at (D, T, b) is at most ε in each of two series: every block since 2017, and the last three years. ε is, per series, the exposure #310 accepts for a coinless 50,000-sat payment at D = 144 and 30-day lives (7.06% since 2017, 5.65% in the last three years [M]). P_rel is the larger of the two series' values. So P_rel(144, 30 days, coinless) = 50,000, #310's own term, and every other factory gets the payment size with the same accepted exposure. It is computed from the whole history and shipped with each release as a table (5.2); the wallet looks it up with D rounded down and T rounded up to the next row, and uses P_none outside the table (D-claimfloor-4). Backed rows exist for X_abs = 50,000; any other X_abs uses the coinless row until it is tabulated (D-claimfloor-11).
2. **p_rate(L, b), the recent-market term.** The smallest payment whose top rate is at least 2L, #310's margin of 2:
   - coinless: 330 + 304L [#310 9.1 item 5];
   - backed: min(330 + 304L, max((420L + 330)/(1 + k), 420L + 330 − X_abs)) [#347 4.6].
3. **P_none = 150,000**, #310's value without fee history. In every row of 5.2 it is above 330 + 152 × the worst life's level since 2017 (932 sat/vB: 141,994) [M].
4. **Backing counts only while locked** and present on the host's commitment at commit [#347 4.3 item 1, 4.6]. If it is voided, the payment is counted again against the coinless floor.

Every term is at least as high for a coinless member as for a backed one, so backing never raises the floor. Today p_rate is small (the last 90 days' L is 4 sat/vB at D = 144: 1,546 sat [M]), so the release minimum sets the floor: for example 50,000 sat for a coinless member in a 30-day factory at D = 144, and 19,000 at k = 4.

### 2.3 Computed by the member's own wallet

- **At join,** before the member signs, its wallet computes p_min from the proposed terms (D, T), the person's backing setting and the fee history, and shows it (section 4).
- **During the factory,** the wallet recomputes it at most every 144 blocks while it runs, always with the whole T (not the life remaining), and with the backing that is locked at that moment (D-claimfloor-5). A value older than 1,008 blocks that cannot be refreshed falls to P_none.
- **No one else computes it for the member.** The host never sends a floor, a level or a fee series that the wallet uses (3.2).

### 2.4 Applied per incoming payment

#310's L12 (proposed: "p ≥ p_min, or L6" [#310 9.2]), with this p_min. Before it commits an incoming payment, and again before it releases the secret, the member checks, with p the total of every part carrying the payment's hash [#310 9.1 item 8]:
- **p ≥ p_min: protected.** The ladder and the two tower acknowledgements of #310 apply (L11).
- **p < p_min: counted.** The payment counts toward L6's `UNPROTECTED_MAX`, and is shown as "only partly protected".
- **Counted, and the budget is full: refused.** At commit the member refuses the update; at release (the floor rose, or backing was voided, since commit) it fails the payment back and never sends the secret.

As #347 3.3 notes, a single payment between `UNPROTECTED_MAX` (at most 10,000 sat) and p_min is therefore always refused. That is the price of the floor, and the join line says so.

## 3. Trust

### 3.1 Three inputs need no guard

- **D and T** are in the factory's terms, co-signed by every member at creation (`terms.md` [C]). The host cannot change them afterwards.
- **The backing** is the member's own: its setting, its consent and its locked output [#347 4.3].

### 3.2 Fee history is the one input to guard

A source that reports fees too low lowers the floor; one that reports them too high only refuses more payments (denial, not theft). So the wallet takes, for L (D-claimfloor-6):
1. **The most cautious level across its own servers.** L is the maximum over at least two counted servers, those the member chose and the host's operator does not run (`exit.md` 4.6, `watchtower.md` 7.2 [C]), each giving mempool-style block fee-rate history (`/api/v1/mining/blocks/fee-rates/3m` covers W up to 90 days) [#310 4.6]. **Never a server, a level or a floor the host suggests.**
2. **The release minimum.** P_rel comes from the whole history and ships in the release. Servers that all lie low can bring the floor down to P_rel and no further: the exposure the release accepts.
3. **The member's own node: trustless.** A wallet with its own full node computes each block's median fee rate itself (Bitcoin Core's `getblockstats`, `feerate_percentiles`) [R]. One own node is enough; P_rel still applies.
4. **None of these:** p_min = P_none (150,000).

## 4. What the person sees, and what the host is told

**The join screen** (D-claimfloor-8) shows, for this factory's terms and the person's backing:

> In this factory, payments under X sats are only partly protected.

with X = p_min, and under it the detail: smaller payments use a budget of up to `UNPROTECTED_MAX` sats at a time, and beyond that are refused; turning on backing would lower X to Y (when it would). A later rise of p_min is shown in the factory's detail view.

**Announcing the floor to the host** (D-claimfloor-7). The member tells the host its current p_min, at the channel's start and whenever it changes. The host can then fail at once, toward the payer, a payment below the floor that the member's L6 budget cannot take, instead of routing it to a refusal. The host already knows that budget's use: it sees every pending payment of the channel. The message's field number is taken by the spec pass, not here.

**The wallet may always be stricter.** The announcement is a hint for routing, not a promise. The member's own check of 2.4 governs; it may raise its floor (a new reading, strict mode D-wayout-9, voided backing) and refuse before the host has heard. A host routing below an announced floor gets an ordinary refusal. What a host learns: the exact floor, from which it can tell whether backing is on (D-claimfloor-7).

## 5. Calibration

### 5.1 Exposure by lifetime [M]

`floor_life.py` is `wayout.py`'s model with the life's length as a parameter [#347 11]. Its 30-day rows reproduce #310 4.2 and #347 3.2: since 2017 exactly (D = 144: 37.0% / 7.1% / 2.5% at 10,000 / 50,000 / 100,000), and 2024–2026 within 0.1 point on a series fetched a day later (15.8% / 5.6% / 0, against #347's 15.8% / 5.7% / 0). Share of lives in which a coinless payment could be waited out (an upper bound, as in #310):

| Series | D | T | 2,000 | 10,000 | 20,000 | 50,000 | 100,000 | 200,000 |
|---|---|---|---|---|---|---|---|---|
| 2017–2026 | 144 | 7 days | 65.7% | 26.5% | 13.0% | 2.8% | 0.6% | 0 |
| | | 30 | 77.1% | 37.0% | 21.3% | 7.1% | 2.5% | 0 |
| | | 60 | 81.3% | 44.2% | 29.2% | 12.0% | 4.5% | 0 |
| | | 90 | 82.1% | 48.2% | 35.3% | 16.6% | 6.2% | 0 |
| | 288 | 7 | 64.4% | 25.0% | 12.0% | 2.4% | 0.2% | 0 |
| | | 30 | 75.3% | 34.0% | 19.9% | 5.4% | 0.9% | 0 |
| | | 60 | 80.5% | 40.4% | 28.1% | 8.7% | 1.7% | 0 |
| | | 90 | 82.1% | 45.2% | 34.2% | 11.6% | 2.5% | 0 |
| 2024–2026 | 144 | 7 | 26.2% | 6.2% | 3.4% | 1.3% | 0 | 0 |
| | | 30 | 38.7% | 15.8% | 9.8% | 5.6% | 0 | 0 |
| | | 60 | 47.7% | 26.4% | 14.3% | 10.5% | 0 | 0 |
| | | 90 | 50.4% | 30.7% | 16.1% | 13.8% | 0 | 0 |
| | 288 | 7 | 20.6% | 3.6% | 0.9% | 0 | 0 | 0 |
| | | 30 | 25.8% | 8.4% | 3.1% | 0 | 0 | 0 |
| | | 60 | 29.5% | 12.9% | 6.1% | 0 | 0 | 0 |
| | | 90 | 33.4% | 16.1% | 9.3% | 0 | 0 | 0 |

The script prints the backed (k = 1) rows as well.

### 5.2 The release minimum P_rel and how often the floor misses [M]

P_rel is the larger of the two series' values; "missed" is the share of lives since 2017 (2024–2026 in brackets) in which a coinless payment just above the rule's p_min = max(P_rel, 330 + 304L) could still be waited out, with each series' own P_rel (the larger shipped value can only lower it):

| D | T | coinless | k = 1 | k = 2 | k = 4 | missed, coinless |
|---|---|---|---|---|---|---|
| 144 | 7 days | 31,000 | 21,000 | 14,000 | 9,000 | 0.4% (0.7%) |
| 144 | 30 | **50,000** | 35,000 | 23,000 | 19,000 | 1.6% (2.4%) |
| 144 | 60 | 78,000 | 57,000 | 57,000 | 57,000 | 3.8% (0) |
| 144 | 90 | 78,000 | 57,000 | 57,000 | 57,000 | 4.0% (0) |
| 288 | 7 | 27,000 | 19,000 | 13,000 | 8,000 | 0.3% (0.7%) |
| 288 | 30 | 43,000 | 30,000 | 20,000 | 12,000 | 0 (2.5%) |
| 288 | 60 | 52,000 | 36,000 | 24,000 | 22,000 | 1.3% (0) |
| 288 | 90 | 53,000 | 37,000 | 25,000 | 23,000 | 1.3% (0) |

Checks: the D = 144, 30-day row is #310's 50,000 and #347's P(k, 50,000) = 35,000 / 23,000 / 19,000; its 1.6% is #310 4.6's. The last three years set the D = 144, 60- and 90-day values (78,000 and 57,000; the whole series alone gives 63,000 / 44,000 and 67,000 / 46,000): the 2024 halving stretch (506 sat/vB) sits in a tenth of those lives. At k = 2 and 4 the 50,000 cap binds there, so they equal k = 1. #347 used a stricter reference per D (5.4% at D = 288), so its D = 288 values (34,000 / 23,000 / 18,000) are higher than this table's (D-claimfloor-1).

### 5.3 Still owed

- Lives longer than 90 days, and lives to E with the end-date hold added (#310 4.2) [owed].
- X_abs other than 50,000 [owed].
- A block-by-block series for the last three years (the series used here has points about 72 blocks wide; since 2017, about 149, so D = 144 and 288 are partly indistinguishable there) [owed].
- A table refreshed with each release's data, and the rule for a refresh that lowers a value (D-claimfloor-9) [owed].

## 6. Honest limits

- **It looks backward.** The release minimum and the 90-day level come from the past. In 0 to 4.0% of lives since 2017 (most often for 60- and 90-day lives at D = 144) a payment just above p_min could still have been waited out [M, 5.2]; #310 found 1.6% to 3.0% for 30-day lives. Longer lookbacks did not remove the 60-day misses and raise short factories' floors (D-claimfloor-3). P_rel is also fitted on the series it is judged on.
- **The small-payment residual for members with no backing.** A coinless member's floor is P_rel, today 27,000 to 78,000 sat by factory. Below it, a payment of up to `UNPROTECTED_MAX` is received but lost if the host waits for a natural stretch (5.1), and a single larger one is refused. Backing lowers the floor only after the member has a balance; a new member's first payments have none [#347 4.3 item 6].
- **"Protected" is not "arrives whole".** Above the floor the host can still choose the moment and make the claim burn up to p − 330 [#310 4.3].
- **The window is longer than the life.** The end-date hold lets the host close after E's nominal date; not modelled here, as in #310 4.2 (D-claimfloor-10).

## 7. Decisions

- **D-claimfloor-1** `[CRITICAL] One accepted exposure for every factory — position: the owner approved a floor that scales with D and lifetime (owner, 2026-12-21); this note fixes the accepted risk at #310's own point (a coinless 50,000-sat payment, D = 144, 30-day lives, per series). That lowers #310's merged 50,000 term for 7-day factories (31,000 at D = 144, 27,000 at 288) and at D = 288 for 30 days (43,000), and raises it for 60 and 90 days (78,000) — options: (a) one ε, as here; (b) never below 50,000: max(50,000, P_rel); (c) #347's stricter reference per D — choice: (a), since it is the scaling the owner approved and keeps the exposure #310 accepts in every cell; (b) is the cautious alternative if the owner wants no merged bound lowered — revisit with the owner and two reviews.`
- **D-claimfloor-2** `[OPTIONS] Which history sets P_rel — position: the owner said "from the full history"; the last three years alone give higher values at D = 144 for 60 and 90 days (78,000 against 63,000 and 67,000) — options: the whole series; the larger of the whole series and the last three years, each against its own reference (as #347 4.6) — choice: the larger, the more cautious — revisit at each release's refresh.`
- **D-claimfloor-3** `[OPTIONS] The lookback W of the recent-market term — options: 90 days (#310); max(90 days, T); max(90 days, 4T) up to 365; 365 days — choice: max(90 days, T): it equals #310 up to 90 days; longer lookbacks left the 60-day misses at 3.6% to 4.0% and raised the 7-day median floor from 31,000 to 69,000 at 365 days [M] — revisit with block-by-block data.`
- **D-claimfloor-4** `[OPTIONS] T and D between table rows — options: interpolate; round T up and D down to the next row, P_none outside the table; use the life remaining — choice: round toward the larger floor; T is the whole life to E, since the host can close at any moment of it — revisit when lives above 90 days are tabulated.`
- **D-claimfloor-5** `[OPTIONS] When the wallet recomputes — options: once at join; at join and then at most every 144 blocks; at every commit — choice: at join, then at most every 144 blocks while running; older than 1,008 blocks without a refresh falls to P_none — revisit with signet refusal data.`
- **D-claimfloor-6** `[OPTIONS] Fee-history sources — options: two counted servers, maximum; one own node; a host-sent series — choice: at least two counted servers not run by the host's operator, taking the maximum, or one own node (trustless); never host-suggested; always at least P_rel; P_none with neither — revisit if Electrum-style servers gain a fee history call.`
- **D-claimfloor-7** `[OPTIONS] Announcing the floor — options: none; the exact floor; the coinless floor (hides the backing, refuses more) — choice: the exact floor, at the channel's start and on each change, a hint the member may exceed at any time; the host learns whether backing is on; field number by the spec pass — revisit if the privacy cost matters to the owner.`
- **D-claimfloor-8** `[UNCLEAR] The join screen's words — position: the owner's line is kept verbatim; a refusal band (10,001 sat to X) is not obvious from "partly protected" — options: the line alone; the line and a detail line with the budget, the refusal and backing's effect — choice: the line and the detail — revisit with the screen review.`
- **D-claimfloor-9** `[UNCLEAR] Refreshing the shipped table — options: refresh each release freely; refresh each release, a lowered value needs a SAFE review with two reviewers — choice: the latter — revisit when release engineering sets its checklist.`
- **D-claimfloor-10** `[UNCLEAR] The end-date hold lengthens the host's window past E (#310 4.2) — options: T to E (as here); T to E plus the hold's ceiling — choice: T to E until the hold is modelled [owed] — revisit with that measurement.`
- **D-claimfloor-11** `[OPTIONS] Backing caps without a row — options: compute P_rel on the device; use the coinless row — choice: the coinless row (the device does not carry the history); rows for more X_abs values at the next refresh — revisit with D-wayout-13's answer.`
- **D-claimfloor-12** `[UNCLEAR] Signet and regtest — position: signet has no fee market, so the table means nothing there — options: the real table; a test floor set by the test terms — choice: a test floor, so tests cross both sides of it; real factories always use the shipped table — revisit at the spec pass.`

## 8. Reproducing

- Fetch mempool.space's `/api/v1/mining/blocks/fee-rates/{3m,3y,all}` as `fr3m.json`, `fr3y.json` and `frall.json`.
- Run `python3 -I tools/claimsafe/floor_life.py frall.json 1483228800 2017-2026`, the same with `fr3y.json 1704067200 2024-2026`, and `fr3m.json -` for the last 90 days' level. It reuses `round1.py`'s loader.
- 5.1 and 5.2 are its output; P_rel in 5.2 is the larger of the first two runs' values.
