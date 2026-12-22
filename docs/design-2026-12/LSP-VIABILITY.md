# LSP viability: what it costs against the alternatives, and profitable defaults

Study, job `lspbiz`, 2026-12-22. **FAST lane: documents and a read-only model** (`tools/lspbiz/model.py`). It changes no rule, spec text, code or term. Where it proposes a term or a rule change, it names it for the owner or a SAFE pass. Built on tentative owner decisions (2026-12-07) and on open notes: #367 (`HOST-ECONOMICS.md`, branch `host-economics`, head `e1f2a68f`), #363 (`R-RECONCILE.md`), #368 (`FEE-TIMING.md`), #369 (`COVER-1.0.md`) and `CLAIM-SAFETY.md`. To be compared with the owner's final answers.

**The owner's question (2026-12-22),** after #367 round 2 found host overhead of about 311 sat per member a month (3.73% a year of a 100,000-sat channel, "96% of earnings at an assumed 4% yield"): "I feel like SuperScalar just failed a feasibility study. Can a factory with several people spread costs, or are there alternatives? Can I ship this and set profitable default settings for small, mid and large LSPs? Crunch what it takes to be profitable. Is our future pay-for-channels or an exit fee?"

**How the numbers are made.** `tools/lspbiz/model.py` imports #367's model (`tools/hostecon/model.py`, cherry-picked onto this branch with #367's four commits, so the numbers are not forked). With #367's assumptions it gives #367's 311 sat exactly (checked by the model and by CTest `lspbiz_model`). It adds five things: stragglers who share tree transactions, the extra inputs a cut adds to the next renewal, cheap-hour scheduling (#368), a plain-channel LSP with the same users, and the tiers' fixed costs and returns. Every table below is the model's output, and the test fails if one drifts.

Marks: **[C]** spec or merged note; **[B]** an open branch's note, with its PR; **[S]** the designer's words, as the cited note quotes them; **[P]** a public price, checked on the page on 2026-12-22 unless marked **[U]** (not checked first-hand); **[E]** an estimate; **[A]** an assumption; **[R]** our arithmetic.

## 0. The answer

**SuperScalar did not fail. Small channels with no charge fail, for any LSP.** With the same users, a factory costs the host about **1.5 times what one plain channel per user costs on chain**: 3,856 against 2,554 sat per user a year at 5 sat/vB (16 members, $100k; table 2.2). That is about $1.30 more per user a year. Both are small next to what LSPs charge users today. Phoenix takes 1% plus the mining fee for inbound liquidity, 1,000 sat to create a channel and 0.4% + 4 sat per payment sent. ZEUS Olympus takes 10,000 sat per new channel (table 2.3). "96% of earnings" reflects a host that charges nothing and earns 4% a year on $100 of room, which is $4 a year. A plain-channel LSP in that position spends about two thirds of it (2,554 sat on chain plus its watcher).

1. **What the 311 sat are** (1.1). **Forced exits are 48%:** stragglers' paths and commitments 111 sat, I-2 stalls 37. The **monthly renewal transaction is 25%** (77 sat). **Own exits' prepaid fees are 16%** (50 sat). P(R)'s capital, LH-1 and the watcher together are 12%. The host pays nothing for towers. The sizes are spec facts. **The rates behind 64% of the total are assumptions** that no one has measured: 2% stragglers a renewal, 0.5% stalls and 1% own exits a month. About 16% of the total (some 50 sat) is lost 240- and 330-sat anchor outputs [R, 1.2].
2. **A bigger factory does not spread costs much** (1.3, 1.5). Only the renewal transaction is shared: 278 sat a member at 4 members, 77 at 16, 15 at 256. Exits are per person, and each path grows with the tree, from 587 vB at 16 members to 1,093 at 256. Stragglers do share tree transactions when several miss the same renewal (new here), but at 2% that saves little below 256 members. **The cost is flat from 16 to 256 members** (331 / 329 / 347 sat at 5 sat/vB). Four members cost 40% more.
3. **What moves it** (1.3), at 5 sat/vB:
   - **channel size:** the cost is a fixed number of sats per member, so as a share it is 7.8% a year at 50,000 sat, 4.0% at 100,000, 1.7% at 250,000 and 0.54% at 1,000,000;
   - **exit rates:** 209 to 702 sat as stragglers and own exits go from 0.5% to 5% each;
   - **fee level:** 171 / 331 / 1,231 sat at 1 / 5 / 20 sat/vB;
   - **factory life:** 60 + 3 days gives 226 to 285 sat and 90 + 3 days 191 to 265, the lower figure if stragglers stay at 2% per renewal, the higher if they grow with the life;
   - **cheap hours:** they save only on fees above R, so almost nothing at 5 sat/vB and 12% at 20;
   - **R:** within 2 to 5 it barely matters.
4. **Against today's alternatives** (2). A plain channel per user costs the LSP 853 / 2,554 / 9,698 sat a year at 1 / 5 / 20 sat/vB with the same churn (8.5% of users leave a month). That falls to 741 / 1,993 / 7,454 with batched opens. The factory costs 1,934 / 3,856 / 14,650. The factory is dearest at 1 sat/vB (2.3 times), where its fixed anchors and the R floor of 2 dominate. **If members vanish at only 0.5% a month, the factory lives 90 + 3 days and both schedule in cheap hours, the factory costs 1.1x to 1.3x a plain channel at 5 sat/vB and about the same (0.9x to 1.1x) at 20.** Liquidity rentals cost a user 2,600 to 34,545 sat a year for 100,000 sat. Covenant-less Ark (Second) refreshes free in a VTXO's last two days; its operator's own cost is not published.
5. **What it takes to be profitable** (4), per member a month, 100,000-sat channel, 5 sat/vB, $100k, no routing income:

   | Tier | Break even | 10% on capital | 20% on capital |
   |---|---|---|---|
   | small (1 factory, 32 members) | 1,228 sat ($1.23) | $2.09 | $2.96 |
   | mid (30 factories, 960) | 600 sat ($0.60) | $1.46 | $2.33 |
   | large (150 factories, 9,600) | 614 sat ($0.61) | $1.48 | $2.35 |

   - A plain-channel LSP with the same users breaks even at 1,160 / 535 / 535. **SuperScalar adds about 65 to 80 sat a member a month.**
   - **The small host's problem is its fixed costs**, $30 a month over 32 members, not SuperScalar.
   - **Most of a 10% return is the return on the $100 room itself** (about 865 sat a month), which every LSP needs. Routing and sales at 4% a year cut it by 325 sat.
   - At 20 sat/vB, break-even is 1,320 to 2,085 sat. At $50k it is 923 to 2,175 sat (fewer dollars); at $200k, 439 to 754 sat.
6. **Revenue: a recurring fee, not an exit fee** (3). The designer's model is a monthly maintenance fee paid by moving to the next factory, and "the higher expenses will be passed by the LSP to its client" [S, as #369 1 quotes]. **An exit fee cannot carry the cost:**
   - the costliest members, stragglers and stalls, are not there to pay it;
   - on a cooperative departure it is capped by what the member would pay to leave alone (685 sat at 5 sat/vB), or the member leaves alone and costs the host 4,970;
   - members who get nothing back at a departure pay nothing.

   **Pay-for-channels is the right family:** a joining fee (term 64), a monthly fee at each renewal, routing fees within signed ranges (OD-15, terms 66/68) and, in the real 1.0, liquidity sales.
7. **Defaults** (4.6). For a 100,000-sat channel at 5 sat/vB, these break even with no routing income:
   - joining fee 2,000 sat (the Everyday ceiling); 1,000 for large hosts;
   - a monthly fee at each renewal of 1,100 / 500 / 600 sat for small / mid / large hosts.

   Routing at the preset ceiling (1 sat + 2,500 ppm) adds about 200 sat a month on top. A 10% return on capital needs about 600 sat a month more, from sales, public routing or a larger channel. The recurring fee is not a term today. It departs from the owner's Q4 (per-payment fee plus an optional joining fee in 1.0.0), so it is the owner's decision (D-lspbiz-7).
8. **Verdict** (5). **SuperScalar is feasible for mid and large hosts that charge about $0.60 to $1.50 a member a month in all, with channels of about 150,000 to 250,000 sat or more.**
   - That charge is in the range Phoenix users pay today for liquidity plus sends.
   - **It is not feasible as a free service on 100,000-sat channels, or for a one-factory hobby host without a fee.**
   - The levers, biggest first: channel size, straggler and stall rates, the recurring fee, the factory's life, fee level.
   - **What we cannot know until signet and mainnet:** the exit and stall rates, whether members pay a monthly fee and renew, routing yields, balances.
   - **What would make it fail:** stragglers above about 5% a renewal in a sustained 20 sat/vB market, members refusing any recurring fee, or channel defaults kept at 50,000 to 100,000 with no charge.

---

## 1. Decomposing the 311 sat

### 1.1 Item by item

| Item | #367 (sat / month) | Share | Shared paths (sat / month) | Fact or assumption |
|---|---|---|---|---|
| Capital on the locked overhead (P(R), tree and channel fees and anchors) | 12.7 | 4% | 12.7 | rate 5% [A]; amounts [C] |
| LH-1's longer life (3.2% more capital-time on the whole lock) | 13.3 | 4% | 13.3 | [B] #360; rate [A] |
| Renewal: the day's combined transaction and its anchor, shared | 77.2 | 25% | 77.2 | size [C]; 5% departing [A] |
| Stragglers: their tree paths | 73.1 | 24% | 68.1 | rate 2% a renewal [A]; worst case alone [A] |
| Stragglers: commitment and sweep (or the channel left to E) | 38.2 | 12% | 38.2 | rate [A]; sizes [C] |
| Stragglers: extra inputs at the next renewal (new here) | 0.0 | 0% | 25.6 | size [E]; rate [A] |
| I-2 stalls forced out (payment output, HTLC-timeout) | 36.6 | 12% | 36.6 | rate 0.5% [A]; sizes [C, E] |
| Own exits: the host's prepaid fees and anchors lost | 49.7 | 16% | 49.7 | rate 1% [A]; sizes [C] |
| The host's watcher (servers) | 10.0 | 3% | 10.0 | $0.01 a member-month [A] |
| **Total** | **310.7** | 100% | **331.3** |  |
| of which on chain (renewal, exits) | 274.7 | 88% |  |  |
| of which set by assumed exit rates | 197.6 | 64% |  |  |

- **Facts:** every size: the tree, paths of 334 / 587 / 840 vB, P(R), the commitment, the anchors, the 165-vB renewal (`terms.md` 4.2b, `exit.md` 5.9, `channel.md` 6.4, `LADDERING-DESIGN.md` 5.3) [C through #367]. Also **who pays**: the host pays for forced exits and the tree's fees ("the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation" [S 1143/26:18]), and the member pays its own bumps above R when it leaves alone (`exit.md` 5.10a) [C].
- **Assumptions** [A, #367 D-hostecon-3, -6, -8, -9]:
  - **rates:** 2% stragglers a renewal, 0.5% I-2 stalls a month, 1% own exits a month, 5% cooperative departures a month;
  - **the worst case** that each straggler pays its whole path alone;
  - **money:** the 5% cost of capital and the watcher's $0.01.
  - Nothing is measured: "exit rates unknown" (#363 D-rrec-7).
- **Not in the 311:**
  - **towers:** the member's subscription, or the provider's pool (#363 option D; #348);
  - **the working capital's own cost:** 406 sat a month at 5%, which any LSP carries and prices into earnings (#367 1a);
  - **the host's fixed operating costs:** added in section 4;
  - **the extra inputs a cut adds to the next renewal:** #367 named these (its 8 item 10) but did not count them. This model counts them: 25.6 sat a month at 2% stragglers (D-lspbiz-1).
- **Anchors** [R]: the 240-sat P2A on every published tree transaction, on the renewal and on the host's commitment, and the 330-sat member anchor, are lost when no child spends them. Per member a month at 16 members and 5 sat/vB they come to about 50 sat, 16% of the 311:
  - the renewal 240 / 16 = 15;
  - straggler paths 3 × 240 × 2% = 14.4, and their commitments 240 × 2% = 4.8;
  - stalls (720 + 240) × 0.5% = 4.8;
  - own exits (720 + 330) × 1% = 10.5.

  Zero-value anchors would remove most of this, but they are a SAFE question for transaction building (nSequence 1, C8), named only (D-lspbiz-12).

### 1.2 One straggler, one stall, one own exit

| Market f | R | Path: prepaid fees | Path: anchors | Path: children above R | Commitment + sweep | Straggler, all | I-2 stall, all | Own exit (host's share) |
|---|---|---|---|---|---|---|---|---|
| 1 | 2 | 1,174 | 720 | 0 | 771 | 2,665 | 2,793 | 2,618 |
| 5 | 5 | 2,935 | 720 | 0 | 1,910 | 5,565 | 7,310 | 4,970 |
| 20 | 5 | 2,935 | 720 | 17,265 | 9,740 | 30,660 | 38,630 | 4,970 |

At 1 and 5 sat/vB the market is at or below R, so the host pays only the prepaid fees and the anchors. Above R the children dominate (17,265 sat on the path at 20 sat/vB). The R floor of 2 also makes a 1-sat/vB market pay prepaid fees at 2 (#363's rule, min(5, max(2, ⌈q90⌉))).

### 1.3 Sensitivity

The ranges the owner asked for: exit rates of 0.5% to 5% a month, R, fee level, factory size and arity, channel size, factory life and cheap hours. Stragglers are counted as sharing paths, the model's central case; #367's count at 5 sat/vB is in the last column.

| Case | f = 1 | f = 5 | f = 20 | #367's count at f = 5 |
|---|---|---|---|---|
| base (16 members, 100,000 sat, 30 + 3 days, rates as #367) | 171 (2.05%) | 331 (3.98%) | 1,231 (14.77%) | 311 |
| stragglers 0.5% a renewal | 126 (1.51%) | 234 (2.81%) | 722 (8.67%) | 227 |
| stragglers 5% a renewal | 251 (3.01%) | 503 (6.04%) | 2,137 (25.65%) | 478 |
| own exits 0.5% a month | 158 (1.90%) | 306 (3.68%) | 1,206 (14.47%) | 286 |
| own exits 5% a month | 276 (3.31%) | 530 (6.36%) | 1,430 (17.16%) | 509 |
| stragglers and own exits both 0.5% | 113 (1.36%) | 209 (2.51%) | 697 (8.37%) | 202 |
| stragglers and own exits both 5% | 356 (4.27%) | 702 (8.43%) | 2,336 (28.03%) | 676 |
| I-2 stalls 0% | 157 (1.89%) | 295 (3.54%) | 1,038 (12.45%) | 274 |
| R fixed at 2 | 171 (2.05%) | 353 (4.23%) | 1,201 (14.42%) | 334 |
| R fixed at 5 | 310 (3.72%) | 331 (3.98%) | 1,231 (14.77%) | 311 |
| 4 members | 248 (2.98%) | 468 (5.62%) | 1,643 (19.72%) | 458 |
| 64 members | 167 (2.01%) | 329 (3.95%) | 1,246 (14.95%) | 314 |
| 256 members ([4, 4, 4, 3]) | 175 (2.10%) | 347 (4.16%) | 1,296 (15.56%) | 354 |
| 16 members, arity 2 ([2, 2, 2, 3]) | 183 (2.20%) | 349 (4.19%) | 1,332 (15.99%) | 334 |
| 16 members, [4, 4, 3] | 158 (1.90%) | 312 (3.75%) | 1,128 (13.53%) | 286 |
| 64 members, arity 8 ([8, 8, 3]) | 158 (1.89%) | 331 (3.97%) | 1,172 (14.06%) | 296 |
| 256 members, arity 16 ([16, 16, 3]) | 188 (2.26%) | 414 (4.97%) | 1,392 (16.70%) | 404 |
| channel 50,000 | 165 (3.95%) | 325 (7.79%) | 1,224 (29.38%) | 304 |
| channel 250,000 | 191 (0.92%) | 351 (1.68%) | 1,250 (6.00%) | 330 |
| channel 1,000,000 | 289 (0.35%) | 449 (0.54%) | 1,348 (1.62%) | 428 |
| life 60 + 3 days, stragglers per renewal as #367 (2%) | 117 (1.40%) | 226 (2.71%) | 770 (9.24%) | 216 |
| life 60 + 3 days, stragglers 4% a renewal (2% a month) | 144 (1.73%) | 285 (3.42%) | 1,080 (12.96%) | 271 |
| life 90 + 3 days, stragglers per renewal as #367 (2%) | 98 (1.18%) | 191 (2.29%) | 616 (7.40%) | 184 |
| life 90 + 3 days, stragglers 6% a renewal (2% a month) | 133 (1.59%) | 265 (3.18%) | 1,010 (12.12%) | 258 |
| cheap hours, nightly (16%) | 171 (2.05%) | 329 (3.95%) | 1,081 (12.97%) | 309 |
| cheap hours, weekly slot (26%) | 171 (2.05%) | 328 (3.93%) | 987 (11.85%) | 307 |
| 256 members, 90 + 3 days, nightly, stragglers 1.5% a renewal (0.5% a month) | 109 (1.31%) | 214 (2.56%) | 609 (7.31%) | 213 |

- **Exit rates are the biggest unknown.** Stragglers and own exits together move the month from 209 to 702 sat at 5 sat/vB, and from 697 to 2,336 at 20.
- **Factory life:** one renewal every 60 or 90 days cuts the renewal transactions and LH-1. Cooperative departures are a monthly rate, so each renewal carries 2 or 3 months of them. Whether stragglers per renewal grow with the life decides how much of the cut survives: someone offline on one day does not, a vanished member does. Both are shown (D-lspbiz-2).
- **Cheap hours** (#368 D-feetime-3: the nightly window saves about 16%, a Sunday slot about 26%) save only the part of a fee above R, plus the sweep. A prepaid fee is spent whatever the hour. So they save nothing at 1 and 5 sat/vB when R is at or above the market, and 12% to 20% at 20 sat/vB (1,231 to 1,081 or 987 sat; D-lspbiz-11).
- **R** within the owner's 2 to 5 moves the month by about 20 sat at 5 sat/vB. R = 5 in a 1-sat/vB market costs 139 sat more (310 against 171).
- **Arity:** [4, 4, 3] for 16 members is 6% cheaper than T1's [4, 3] (#367 D-hostecon-12). Binary trees are dearer. Very wide nodes ([16, 16, 3] for 256 members) cost more at 5 sat/vB, because one straggler publishes two large transactions.
- **The yield on the working capital** that covers the overhead is in 1.4.

### 1.4 The yield that covers the overhead

| channel_sat | f = 1 | f = 5 | f = 20 |
|---|---|---|---|
| 50,000 | 4.01% | 8.01% | 30.18% |
| 100,000 | 2.07% | 4.03% | 14.97% |
| 250,000 | 0.92% | 1.69% | 6.03% |
| 500,000 | 0.54% | 0.92% | 3.09% |
| 1,000,000 | 0.35% | 0.54% | 1.62% |

#367's "96% of a 4% yield" is the 100,000 row: 4.03% with paths shared. At 250,000 sat a 1.7% yield covers it, and at 1,000,000 a 0.54% yield.

### 1.5 Does a bigger factory spread the cost?

| Members | Path vB | Renewal | Stragglers (all parts) | Stalls | Own exits | Capital + LH-1 + watcher | Total |
|---|---|---|---|---|---|---|---|
| 4 | 334 | 277.5 | 91.5 | 29.0 | 34.6 | 35.5 | 468.3 |
| 16 | 587 | 77.2 | 131.9 | 36.6 | 49.7 | 35.9 | 331.3 |
| 64 | 840 | 27.4 | 157.1 | 44.1 | 64.8 | 36.0 | 329.4 |
| 256 | 1093 | 14.9 | 164.2 | 51.6 | 79.8 | 36.1 | 346.6 |

**Only the renewal is shared.** It falls from 278 sat a member at 4 members to 15 at 256. Every exit is per person, and its path grows with the tree's depth. Stragglers who miss the same renewal publish their shared transactions once (D-lspbiz-1). At 2% a renewal there are 0.3 stragglers per renewal at 16 members and 5 at 256, so sharing helps only in the largest factories. It is offset there by the extra renewal inputs: the published outputs that renew. **16 to 64 members is the sweet spot; 256 costs 5% more; 4 costs 40% more.** "Several people spreading costs" works for the renewal and not for exits. Exits are lowered by fewer stragglers (renewal attendance, #367 4.2) and by larger channels, not by more members.

## 2. Against the alternatives

### 2.1 One plain channel per user

The same users as the factory: 5% leave cooperatively, 2% vanish, 0.5% stall with a payment pending and 1% close alone, each month. Leavers are replaced. The LSP opens and funds every channel, as JIT (LSPS2) and LSPS1 LSPs do, and as opener it pays the commitment fee and both anchors (BOLT 3). Its commitments are signed at the same R and bumped above it. Sizes [E, R]:
- an open, about 153 vB (43 vB per channel when batched);
- a cooperative close, about 170 vB;
- an anchor commitment, 1,124 WU, about 281 vB [C, BOLT 3], plus 43 vB per HTLC output;
- an anchor HTLC-timeout, 666 WU, about 167 vB [C, BOLT 3];
- a splice with no added input, about 139 vB [U].

| f | Opens | Cooperative closes | Forced closes | Stalls | Own closes | Total | Total, batched opens | with one splice a year |
|---|---|---|---|---|---|---|---|---|
| 1 | 156 | 102 | 326 | 106 | 163 | 853 | 741 | 992 |
| 5 | 780 | 510 | 660 | 274 | 330 | 2,554 | 1,993 | 3,249 |
| 20 | 3,121 | 2,040 | 2,820 | 1,141 | 577 | 9,698 | 7,454 | 12,478 |

The plain channel pays once per user, at the open, plus each leaver's close. The factory pays every month: the renewal, plus every straggler's tree path, which a plain channel does not have. The plain channel's opens are what it pays per new user (780 sat a year per seat at 5 sat/vB). The opener's two 330-sat anchors are lost on a forced close, except the one a child spends.

### 2.2 Per user per year, side by side

| Members | f | Factory, #367's count | Factory, shared paths | Factory, shared + nightly | Plain channel | Plain, batched opens | Plain, nightly | Factory / plain | Factory / plain, both nightly |
|---|---|---|---|---|---|---|---|---|---|
| 16 | 1 | 1,841 | 1,934 | 1,934 | 853 | 741 | 853 | 2.3x | 2.3x |
| 16 | 5 | 3,608 | 3,856 | 3,830 | 2,554 | 1,993 | 2,446 | 1.5x | 1.6x |
| 16 | 20 | 13,749 | 14,650 | 12,852 | 9,698 | 7,454 | 8,934 | 1.5x | 1.4x |
| 64 | 1 | 1,835 | 1,890 | 1,890 | 853 | 741 | 853 | 2.2x | 2.2x |
| 64 | 5 | 3,644 | 3,833 | 3,807 | 2,554 | 1,993 | 2,446 | 1.5x | 1.6x |
| 64 | 20 | 14,383 | 14,831 | 13,089 | 9,698 | 7,454 | 8,934 | 1.5x | 1.5x |
| 256 | 1 | 2,069 | 1,985 | 1,985 | 853 | 741 | 853 | 2.3x | 2.3x |
| 256 | 5 | 4,126 | 4,039 | 4,013 | 2,554 | 1,993 | 2,446 | 1.6x | 1.6x |
| 256 | 20 | 16,500 | 15,436 | 13,699 | 9,698 | 7,454 | 8,934 | 1.6x | 1.5x |
| Members | f | Factory: 90 + 3 days, vanishing 0.5% a month (1.5% a renewal), nightly | Plain channel, vanishing 0.5% a month, nightly | Factory / plain |
|---|---|---|---|---|
| 16 | 1 | 1,001 | 581 | 1.72x |
| 16 | 5 | 2,034 | 1,833 | 1.11x |
| 16 | 20 | 6,067 | 6,597 | 0.92x |
| 64 | 1 | 1,070 | 581 | 1.84x |
| 64 | 5 | 2,194 | 1,833 | 1.20x |
| 64 | 20 | 6,536 | 6,597 | 0.99x |
| 256 | 1 | 1,192 | 581 | 2.05x |
| 256 | 5 | 2,445 | 1,833 | 1.33x |
| 256 | 20 | 7,188 | 6,597 | 1.09x |

- **At #367's rates the factory costs 1.5 to 2.3 times a plain channel** in on-chain and security spend, about 1,100 to 5,700 sat ($1.10 to $5.70 at $100k) more per user a year. It is dearest at 1 sat/vB, where its fixed anchors and the R floor dominate. Cheap hours help both sides about equally: the plain channel's cooperative and forced closes have slack too.
- **With fewer vanishing members** (0.5% a month, so 1.5% a renewal at 90 days) **and a 90 + 3-day life, both scheduling at night,** the factory costs 1.1x to 1.3x a plain channel at 5 sat/vB and about the same at 20 (0.9x to 1.1x). The levers that matter are attendance and life, not size.
- **What the factory buys for the difference:**
  - **no per-user transaction at join,** so onboarding many users at once does not wait for block space;
  - **a member's exit that needs no cooperation from the LSP** (#367 7). A zero-conf JIT channel instead relies on the LSP not to double-spend its funding until it confirms; LSPS2 leaves that choice to the client.
  - **the host's capital returns on a schedule** (laddering), instead of waiting for idle users' channels to close.
- **Liquidity rentals and leases** (liquidity ads, Magma, Lightning Pool) sell inbound room by time. Their price (2.3) is what a buyer pays for the same room, and far above either LSP's on-chain cost.
- **Covenant-less Ark** shares the no-soft-fork property. Its VTXOs expire every 28 days and need a refresh, a renewal much like the factory's. Second refreshes for free in the last two days and charges up to 0.5% earlier [P, second.tech/docs/learn/lifetime]. Arkade publishes no figures. **No operator's on-chain or capital cost is published, so Ark cannot be costed here** (D-lspbiz-13). Its operator fronts the users' balances for each round's life, not only inbound room.

### 2.3 What users pay today

Sources, each checked on the page on 2026-12-22 unless marked [U]:
- **Phoenix:** phoenix.acinq.co/content/faq.md and content/server/liquidity.md: "1% + mining fees", channel creation "1000 sat", outgoing "0.4 % + 4 sat", incoming "0 (no fees)";
- **ZEUS Olympus:** docs.zeusln.com/lsp/fees;
- **LSPS2 example parameters:** the LSPS2 README (`min_fee_msat` 546,000, `proportional` 1,200; an example, not a price);
- **Breez:** "0.4% of the amount received", from a search snippet of a page now gone [U];
- **Core Lightning `funderupdate` defaults:** `lease_fee_base_msat` 2k sats, `lease_fee_basis` 0.65%, per 4,032-block lease. A configuration default, not a market price;
- **Amboss Magma:** about 2.6% APR above 1 BTC, "often exceeding 4%" below, as Second's blog (2025-09-11) reads its listings;
- **Bitrefill Thor:** 1,000,000 sat for $10.83, kept 30 days (listed as sold out);
- **Ark:** second.tech/docs/learn/lifetime.

| Product | Kind | f = 1 | f = 5 | f = 20 | USD at $100k, f = 5 |
|---|---|---|---|---|---|
| Phoenix (ACINQ): liquidity 1% + mining fee, bought once a year | LSP price | 1,139 | 1,695 | 3,780 | $1.70 |
| Phoenix: channel creation fee, once per user | LSP price | 1,000 | 1,000 | 1,000 | $1.00 |
| Phoenix: sends at 0.4% + 4 sat, 15 payments of 5,000 a month | LSP price | 4,320 | 4,320 | 4,320 | $4.32 |
| ZEUS Olympus: new channel up to 1M sat, low-fee periods | LSP price | 10,000 | 10,000 | 10,000 | $10.00 |
| LSPS2 / bLIP-52: the spec's example parameters | spec example | 546 | 546 | 546 | $0.55 |
| Breez: 0.4% of the amount received [U] | LSP price, unverified | 400 | 400 | 400 | $0.40 |
| Liquidity ads: CLN's default lease, renewed for a year | config default | 34,545 | 34,545 | 34,545 | $34.54 |
| Amboss Magma: 2.6% APR (above 1 BTC) | listings | 2,600 | 2,600 | 2,600 | $2.60 |
| Amboss Magma: 4% APR (below 1 BTC) | listings | 4,000 | 4,000 | 4,000 | $4.00 |
| Bitrefill Thor: $10.83 per 1M sat per 30 days, renewed | LSP price, sold out | 13,176 | 13,176 | 13,176 | $13.18 |
| Ark (Second): refresh in a VTXO's last two days, on the balance | operator price; its own cost unpublished | 0 | 0 | 0 | $0.00 |
| Ark (Second): refresh up to 0.5% earlier, 13 times a year, on the balance | operator price, ceiling | 3,259 | 3,259 | 3,259 | $3.26 |

- **For the user, the factory's costs are cheap at today's prices.** A Phoenix user with the usage of section 3 pays about 1,700 sat a year for liquidity, 1,000 once to create a channel and 4,320 a year in send fees: about 7,000 sat, $7, in the first year. **A mid host's break-even, 600 sat a month (7,200 a year), is in that range; its defaults (4.6) charge 667 sat a month, and 869 with routing.**
- A JIT channel's one-off fee (Olympus 10,000 sat; LSPS2's example 546 + 0.12%) pays for the open. Once the channel exists, the LSP has no recurring cost to recover except closes.
- Lightning Pool publishes no clearing rates, and Spark's 1.5% to 3% APR is an estimate [U]. Liquidity ads are listed with their default only.
- **Public routing:** the network's median fee is 100 ppm with a 500-msat base (mempool.space statistics, 2026-08-30) [P]. Reported routing yields range from about 1% to 10% a year (Block's 9.7% on 184 BTC, reported second-hand; others lower) [U]. #367's 1% / 4% / 10% stays the assumption (D-hostecon-8).

## 3. Revenue a Gazpacho host can use

### 3.1 The sources, with examples

Usage assumed [A]: a member sends 15 payments of 5,000 sat and receives 75,000 sat a month, and stays about 12 months (8.5% leave a month).

| Source | Example | Who pays | Sat / month | USD at $100k |
|---|---|---|---|---|
| Routing fee on sends, a signed quote within terms 66/68 (OD-15) | 15 payments of 5,000 sat at 1 sat + 2,500 ppm (the Everyday preset's ceiling) | the member, per payment sent | 202 | $0.20 |
| Fee on payments received (a share of each payment into the factory) | 75,000 sat received at 0.25% | the member, from what it receives | 188 | $0.19 |
| Joining fee (term 64), spread over a stay | 2,000 sat (the Everyday ceiling) over 12 months | the member, once, from its first payment received | 167 | $0.17 |
| Monthly maintenance fee at each renewal (the move fee; not a term yet) | 300 sat at each move | the member, from its balance, at each renewal | 300 | $0.30 |
| Inbound liquidity sale (real 1.0's sales) | 100,000 sat of extra room at 1% once a year | the member who buys | 83 | $0.08 |
| The host's own public-channel fees on payments into the factory | 75,000 sat at the network median 100 ppm | the sender, on the public network | 8 | $0.01 |
| Exit fee above R on a cooperative departure | at most what the member would pay to leave alone (685 sat at 5 sat/vB), 5% a month | a departing member with a balance | 34 | $0.03 |
| Cheap-hour batching discount (passed on, not earned) | renewal and forced exits in the nightly window: about 16% of their market fee | the host keeps or shares it | 0 | $0.00 |

- **Routing fees in signed ranges** (OD-15: "routing fee as a signed quote that the member pays"; terms 66 / 68 are ranges the member signs). The Everyday preset allows at most 1,000 msat + 2,500 ppm (`ux/decisions.md` Q3) [C]. **Example:** a 5,000-sat payment pays 1 + 12.5 = 13.5 sat, so 202 sat a month. **Who pays:** the member, on what it sends. This is the main per-use revenue, and the preset's ceiling binds it.
- **A fee on payments received:** a share taken as the payment enters the member's channel. **Example:** 0.25% of 75,000 is 188 sat a month. **Who pays:** the member, from what it receives (Breez's model is 0.4% of the amount received [U]). It is not a term today. Terms 66 / 68 apply per payment and could cover incoming payments if the spec says so, a SAFE terms question (D-lspbiz-8).
- **A joining fee** (term 64, taken from the first payment received; "decision 2") [C]. **Example:** 2,000 sat over a 12-month stay is 167 a month. **Who pays:** a new member, once. Free seats stay free in 1.0 (owner decision 7), so a member who never receives pays nothing.
- **A monthly fee at each renewal** (the move fee, `LADDERING-DESIGN.md` 9; not a term). **Example:** 300 to 1,000 sat at each move. **Who pays:** a renewing member, from its balance. **The designer's model:** "paying the monthly maintenance fee is actually moving from an old, dying SuperScalar in the ladder, to the latest SuperScalar" and "Like any checking account, there is a monthly account maintenance fee" [S 1242/2:92-93, as #369 1 quotes]. The full-scope sales note adds that it is waived for high balances (1242/2) [B: `docs/full-scope/02-liquidity-sales.md` C-7]. **The risk:** a member whose balance is at most the fee does not renew (`LADDERING-DESIGN.md` 9), and becomes a straggler, the biggest cost. So the fee must stay small against balances, and **a member with nothing should be let go cooperatively at the renewal, not forced** (D-lspbiz-9).
- **Inbound liquidity sales** (the real 1.0's shared-leaf sales, `docs/full-scope/02-liquidity-sales.md`; price taken from first receipts, C-7). **Example:** 100,000 sat of extra room at 1%, Phoenix's rate, is 1,000 sat. **Who pays:** the member who buys. Not in the first milestone.
- **The host's own public-channel fees** on payments into the factory. **Example:** 75,000 sat at the network median of 100 ppm is 8 sat a month. **Who pays:** senders on the public network. Small.
- **An exit fee above R** (member-paid exits beyond the host's cover). A member leaving alone already pays its bumps above R (`exit.md` 5.10a) [C]. A fee on a cooperative departure can be at most what leaving alone would cost the member (685 sat at 5 sat/vB, #367 2.9), or the member leaves alone and costs the host its prepaid share (4,970). **Example:** 5% departing a month × 685 = 34 sat a month at most. **Who pays:** departing members with a balance. **It cannot pay for the costliest exits:** stragglers are absent and stalls are forced, and the design pays a straggler its balance (`exit.md` 3.1a). Charging a straggler would need a rule change on the host's commitment, which this note does not propose (D-lspbiz-10).
- **Cheap-hour batching discounts:** the host renews and forces stragglers in the nightly window (#368). It saves about 16% of fees above R, which the host keeps or passes on as a lower monthly fee. It is a saving, not revenue.

### 3.2 What the designer said about LSP fees

Quoted as #369 (`COVER-1.0.md` 1) and `LADDERING-DESIGN.md` quote them:
- "The assumption is that LSPs are more capable of handling the risk inherent in onchain operation (varying feerates) than typical clients, and so the burden of unilateral close is placed on LSPs." [S 1242/1:46]
- "Obviously, the higher expenses will be passed by the LSP to its client." [S 1143/1:404; 1242/1:919]
- Fee-rate futures, "passing on the flatter onchain fee … to the clients in the form of a fixed monthly subscription fee" [S 1242/1:42].
- "The requirement to move funds regularly from old factories to new ones also provides a convenient cadence for charging fees for managing liquidity to the client" [S 1143/1, as `LADDERING-DESIGN.md` 1 quotes]; "including charges for the transfer" [S 1242/1].
- "Like any checking account, there is a monthly account maintenance fee" [S 1242/2:92-93]. "The LSP will automatically awaken the app at those times, at which point the app authorizes the payment of the monthly maintenance fee" [S 1242/2, as `docs/full-scope/09-host-notices.md` quotes].
- Liquidity sales are priced per upgrade [S 1242/2, as full-scope/02 C-7 reads it].

**The designer's model is a pay-for-service LSP with a monthly fee at the move.** The owner chose per-payment and joining fees for 1.0.0 (`ux/decisions.md` Q4, A) and listed the recurring fee as an option (register row 149, cadence pending). This study's numbers support adding the recurring fee (D-lspbiz-7).

## 4. Profitable defaults by host size

### 4.1 The tiers

Fixed costs are servers, a node, monitoring and part of a person's time, priced in dollars [A, D-lspbiz-4]. The mid and large hosts schedule in cheap hours (#368).

| Tier | Factories | Members a factory | Members | Fixed cost a month | Cheap hours |
|---|---|---|---|---|---|
| small | 1 | 32 | 32 | $30 | 0% |
| mid | 30 | 32 | 960 | $300 | 16% |
| large | 150 | 64 | 9,600 | $3,000 | 16% |

### 4.2 The charge per member per month

- **Break even:** what the host spends (the renewal, exits and the watcher, with paths shared) plus its fixed costs per member, with no cost of capital. #367's two 5% capital items (about 26 sat) are left out here.
- **10% / 20%:** plus that yearly return on the capital per member: the whole lock, room included, plus a month's on-chain spend as float, over the factory's life with LH-1's longer life (D-lspbiz-5).
- No routing income here; that is 4.3.

| Tier | f | BTC | Break even | 10% on capital | 20% on capital | Break even, USD | 10%, USD | 20%, USD |
|---|---|---|---|---|---|---|---|---|
| small | 1 | $50k | 2,025 | 2,882 | 3,739 | $1.01 | $1.44 | $1.87 |
| small | 1 | $100k | 1,078 | 1,934 | 2,791 | $1.08 | $1.93 | $2.79 |
| small | 1 | $200k | 604 | 1,461 | 2,317 | $1.21 | $2.92 | $4.63 |
| small | 5 | $50k | 2,175 | 3,040 | 3,904 | $1.09 | $1.52 | $1.95 |
| small | 5 | $100k | 1,228 | 2,092 | 2,956 | $1.23 | $2.09 | $2.96 |
| small | 5 | $200k | 754 | 1,618 | 2,483 | $1.51 | $3.24 | $4.97 |
| small | 20 | $50k | 3,032 | 3,904 | 4,776 | $1.52 | $1.95 | $2.39 |
| small | 20 | $100k | 2,085 | 2,956 | 3,828 | $2.08 | $2.96 | $3.83 |
| small | 20 | $200k | 1,611 | 2,482 | 3,354 | $3.22 | $4.96 | $6.71 |
| mid | 1 | $50k | 775 | 1,632 | 2,489 | $0.39 | $0.82 | $1.24 |
| mid | 1 | $100k | 453 | 1,309 | 2,166 | $0.45 | $1.31 | $2.17 |
| mid | 1 | $200k | 291 | 1,148 | 2,005 | $0.58 | $2.30 | $4.01 |
| mid | 5 | $50k | 923 | 1,787 | 2,652 | $0.46 | $0.89 | $1.33 |
| mid | 5 | $100k | 600 | 1,465 | 2,329 | $0.60 | $1.46 | $2.33 |
| mid | 5 | $200k | 439 | 1,304 | 2,168 | $0.88 | $2.61 | $4.34 |
| mid | 20 | $50k | 1,642 | 2,513 | 3,383 | $0.82 | $1.26 | $1.69 |
| mid | 20 | $100k | 1,320 | 2,190 | 3,061 | $1.32 | $2.19 | $3.06 |
| mid | 20 | $200k | 1,159 | 2,029 | 2,899 | $2.32 | $4.06 | $5.80 |
| large | 1 | $50k | 782 | 1,640 | 2,498 | $0.39 | $0.82 | $1.25 |
| large | 1 | $100k | 460 | 1,317 | 2,175 | $0.46 | $1.32 | $2.17 |
| large | 1 | $200k | 299 | 1,156 | 2,014 | $0.60 | $2.31 | $4.03 |
| large | 5 | $50k | 936 | 1,802 | 2,668 | $0.47 | $0.90 | $1.33 |
| large | 5 | $100k | 614 | 1,479 | 2,345 | $0.61 | $1.48 | $2.35 |
| large | 5 | $200k | 452 | 1,318 | 2,184 | $0.90 | $2.64 | $4.37 |
| large | 20 | $50k | 1,710 | 2,582 | 3,455 | $0.85 | $1.29 | $1.73 |
| large | 20 | $100k | 1,387 | 2,260 | 3,132 | $1.39 | $2.26 | $3.13 |
| large | 20 | $200k | 1,226 | 2,098 | 2,971 | $2.45 | $4.20 | $5.94 |

### 4.3 Less routing income, and against a plain-channel LSP

| Tier | Yield 0%: break even | 10% | 20% | Yield 4%: break even | 10% | 20% | Plain-channel LSP, same users: break even | 10%, 4% yield |
|---|---|---|---|---|---|---|---|---|
| small | 1,228 | 2,092 | 2,956 | 903 | 1,768 | 2,632 | 1,160 | 1,655 |
| mid | 600 | 1,465 | 2,329 | 276 | 1,140 | 2,005 | 535 | 1,030 |
| large | 614 | 1,479 | 2,345 | 289 | 1,155 | 2,021 | 535 | 1,030 |

- **The SuperScalar premium is about 65 sat a member a month at break-even** (600 against 535 for a mid host at 5 sat/vB). At a 10% return with a 4% yield it is about 110 sat.
- **A 4% routing and sales yield** on the room cuts the charge by 325 sat a month. A mid host then breaks even with a 276-sat charge. Whether that yield already includes the members' own send fees (3.1) is open (D-lspbiz-16).

### 4.4 The smallest sensible channel per tier

The smallest `channel_sat` at which the tier's break-even charge a year is at most 2% or 5% of the channel (#367 D-hostecon-7's basis, with fixed costs added):

| Tier | f = 1: 2% | 5% | f = 5: 2% | 5% | f = 20: 2% | 5% |
|---|---|---|---|---|---|---|
| small | 647,000 | 259,000 | 737,000 | 295,000 | 1,251,000 | 501,000 |
| mid | 272,000 | 109,000 | 361,000 | 145,000 | 792,000 | 317,000 |
| large | 276,000 | 111,000 | 369,000 | 148,000 | 833,000 | 333,000 |

The small host needs larger channels for the same share because its fixed costs are spread over 32 members. **For mid and large hosts, about 150,000 sat keeps the break-even charge under 5% a year at 5 sat/vB, and about 370,000 under 2%.** At 20 sat/vB, 320,000 to 335,000 for 5%.

### 4.5 The mid host by channel size

| channel_sat | Break even | share a year | 10% on capital | share a year | 10%, 4% yield | share a year |
|---|---|---|---|---|---|---|
| 50,000 | 600 | 14.4% | 1,041 | 25.0% | 881 | 21.1% |
| 100,000 | 600 | 7.2% | 1,465 | 17.6% | 1,140 | 13.7% |
| 250,000 | 600 | 2.9% | 2,737 | 13.1% | 1,919 | 9.2% |
| 500,000 | 600 | 1.4% | 4,857 | 11.7% | 3,217 | 7.7% |
| 1,000,000 | 600 | 0.7% | 9,097 | 10.9% | 5,814 | 7.0% |

The break-even charge is the same 600 sat a month at every channel size, since what the host spends does not depend on the channel. So it is a falling share of the channel. A return on capital grows with the channel.

### 4.6 Recommended defaults for 1.0's terms

| Tier | Joining fee (term 64) | Monthly fee at renewal | Charged a month, no routing | with routing at 1 sat + 2,500 ppm | Break even | 10% on capital | 20% on capital |
|---|---|---|---|---|---|---|---|
| small | 2,000 | 1,100 | 1,267 | 1,469 | 1,228 | 2,092 | 2,956 |
| mid | 2,000 | 500 | 667 | 869 | 600 | 1,465 | 2,329 |
| large | 1,000 | 600 | 683 | 886 | 614 | 1,479 | 2,345 |

**Recommended** [A, D-lspbiz-6, -7, -8]:
- `joining_fee_sat` (term 64): 2,000 sat for small and mid hosts, 1,000 for large. It is within the Everyday preset's 2,000 ceiling (Q3) and taken from the first payment received.
- Routing (terms 66 / 68): up to 1 sat + 2,500 ppm, the Everyday ceiling, as a signed quote (OD-15).
- **A monthly fee at each renewal: 1,100 / 500 / 600 sat** for small / mid / large, about $0.50 to $1.10 at $100k. It needs a new term, the owner's decision (D-lspbiz-7); this note takes no term number. Waived for members with nothing to carry. A member with nothing is let go cooperatively at the renewal rather than forced.
- `channel_sat`: keep 100,000 as the smallest. **The default for mid and large hosts is 250,000** (break-even 2.9% a year of the channel), D-lspbiz-8.
- **Factory life:** keep 30 + 3 days (the designer's suggestion [S 1143/1]) until signet measures stragglers. 60 + 3 days lowers the month by 14% to 32% (1.3), depending on how stragglers grow with the life.
- **Fee levels:** at $100k, the joining and monthly fees alone break even up to about 5 to 6 sat/vB; with routing at the ceiling, up to about 8.5 (small) and 10 (mid, large) [R, `tier_charge`]. In a sustained 20 sat/vB market a mid host needs 1,320 sat a month, and the monthly fee should follow the market, as the designer's "flatter onchain fee" suggests. **A fee-indexed monthly fee** (a formula and a ceiling fixed at signing, `ux/decisions.md` 2, "tied to on-chain prices") is the option to study (D-lspbiz-6).

These break even with no routing income. **A 10% return on capital needs about 600 sat a month more than these charges with routing (593 to 623), from sales, public routing or larger channels.** That return is the room's own return, which any LSP must earn, not a SuperScalar cost.

## 5. Verdict

- **Feasible, for whom:** mid and large hosts, roughly 1,000 members and up, that charge about 600 to 1,500 sat a member a month in all (joining fee, monthly fee and routing), with channels of 150,000 to 250,000 sat or more, in fee markets up to about 5 to 10 sat/vB at today's prices. That charge is about what Phoenix users pay now for liquidity plus sends. A small host is viable only if a monthly fee near 1,000 sat covers its fixed costs. That is the small host's problem, not SuperScalar's.
- **Not feasible:** a free service on 50,000 to 100,000-sat channels (any LSP); a sustained 20 sat/vB market with stragglers at 5% a renewal (2,137 sat a month on 100,000 sat, 26% a year); a fee model with only an exit fee.
- **The biggest levers:**
  1. channel size;
  2. stragglers and stalls (renewal attendance, I-2's grace);
  3. a recurring fee;
  4. factory life;
  5. fee level.

  Not levers: factory size beyond 16, R within 2 to 5, cheap hours below R.
- **What we cannot know until signet and mainnet measure it:**
  - straggler, stall, own-exit and departure rates;
  - whether stragglers grow with the factory's life;
  - whether members accept and renew with a monthly fee;
  - balances (how many seats carry nothing);
  - routing and sales yields;
  - the real fixed costs.

  The host-side counters #367 9 lists are the way to measure them.
- **What would make it fail:**
  - stragglers well above 2% a renewal, especially if the fee charged makes them;
  - a sustained high-fee market while the monthly fee is fixed;
  - no recurring fee allowed;
  - channels held at 100,000 or below;
  - a plain-channel competitor charging only a JIT fee, at 1 sat/vB where the factory costs 2.6 times as much on chain, if members do not value the exit that needs no cooperation from the LSP.

## 6. Decisions

- `D-lspbiz-1 [OPTIONS] How stragglers' paths are counted — #367 counts each straggler's whole path alone (worst case) and leaves out the extra inputs a cut adds to the next renewal (its 8 item 10) — options: (a) #367's count; (b) shared: each tree transaction published once if any straggler is under it (independent members), plus a 58-vB input at the next renewal for every published output not cut further — choice: (b) as the central case, (a) shown beside it; they differ by under 10% at 16 to 64 members (the inputs add about as much as sharing saves) — revisit with the renewal's real cut rules and measured stragglers.`
- `D-lspbiz-2 [UNCLEAR] Stragglers and departures over the factory's life — #367 4.2 keeps 2% stragglers and one month's departures per renewal at 60 days; a vanished member makes the stragglers per renewal grow with the life, a member offline that day does not; departures are a monthly rate — options: per renewal; per month; both — choice: departures scale with the life (each renewal carries life/30 months of them); stragglers both ways (1.3), the higher used where lives are compared with plain channels (2.2) — revisit with signet counts.`
- `D-lspbiz-3 [OPTIONS] The plain-channel comparison — options: compare prices; compare the LSP's own on-chain spend with the same users — choice: the same users (8.5% leave a month, replaced), the LSP opening and paying as opener (BOLT 3), losing both anchors on a forced close except the one its child spends, commitments at the same R, cheap hours on its closes when the factory has them; sizes estimated (open 153 vB, close 170, splice 139 [U]); prices compared apart (2.3) — revisit if a public LSP's cost data appears.`
- `D-lspbiz-4 [OPTIONS] Host tiers — options: as the brief (small 1 factory, 16-64 members; mid 10-50 factories; large 100+, thousands of members) — choice: small 1 × 32 at $30 a month fixed, mid 30 × 32 at $300, large 150 × 64 at $3,000; nightly scheduling for mid and large; fixed costs assumed — revisit with real operators' costs.`
- `D-lspbiz-5 [OPTIONS] Return on capital — options: on the overhead lock only; on the whole lock (room included) — choice: the whole lock plus a month's spend as float, over the life with LH-1's longer life, since the owner asked for a return on capital and the room is capital; break-even carries no cost of capital (#367's 5% items left out, so capital is charged once) — revisit with the owner.`
- `D-lspbiz-6 [OPTIONS] Default charges — options: per tier (4.6); one set for all; fee-indexed — choice: joining 2,000 / 2,000 / 1,000, monthly 1,100 / 500 / 600 sat (they break even without routing), routing up to 1 sat + 2,500 ppm on top; a fee-indexed monthly fee (a formula with a ceiling fixed at signing) to study for high-fee markets — revisit with signet and the owner.`
- `D-lspbiz-7 [DEVIATION] A recurring monthly fee at each renewal — the designer: a monthly maintenance fee paid by moving (1242/2, 1143/1); owner Q4 (2026-11-12): per-payment fee plus an optional joining fee in 1.0.0; register row 149: cadence pending — options: (a) keep Q4; (b) add a monthly fee as a new term, taken at renewal from the carried balance, waived for members with nothing to carry; (c) fold it into a fee on payments received — choice: (b) recommended, since without it a 100,000-sat channel needs per-payment fees near the preset's ceiling and still does not break even for small hosts; no term number taken here — revisit: owner decision, then a SAFE terms pass.`
- `D-lspbiz-8 [OPTIONS] channel_sat default and a fee on payments received — options: keep 100,000; 250,000 for mid and large hosts; a fee on received payments under terms 66/68 — choice: 100,000 kept as the smallest, 250,000 as the mid and large default (break-even 2.9% a year); the received-payment fee named for a SAFE terms pass — revisit with balances measured on signet.`
- `D-lspbiz-9 [OPTIONS] Members with nothing at renewal — a free seat (owner decision 7) that does not renew becomes a straggler and costs a forced exit (5,565 sat at 5 sat/vB) — options: carry it free; let it go cooperatively at the renewal when it is online; force it at the end — choice: let it go cooperatively when it has nothing and pays nothing, and waive the monthly fee for it while it stays — revisit with the renewal flow (LADDERING-DESIGN 7).`
- `D-lspbiz-10 [UNCLEAR] Exit fees — position: a fee on a cooperative departure is capped by the member's own unilateral cost (685 sat at 5 sat/vB) and cannot reach stragglers or stalls, the costliest exits; charging a straggler would change the host's commitment (exit.md 3.1a) — options: no exit fee; a small cooperative-departure fee; a rule change — choice: no exit fee as a funding source; at most a small departure fee — revisit only if measured stragglers are high and a SAFE pass looks at it.`
- `D-lspbiz-11 [UNCLEAR] Cheap hours and R — #368 D-feetime-3 saves about 16% (nightly) of fees; prepaid fees at R are spent whatever the hour — options: count the saving on the whole fee; on the part above R and the sweep — choice: the part above R, so nothing at 1 to 5 sat/vB and 12% to 20% at 20 — revisit if R is set below the usual market.`
- `D-lspbiz-12 [OPTIONS] Lost anchors — about 50 sat a member a month (16%) at 5 sat/vB are 240- and 330-sat anchor outputs no child spends — options: keep; zero-value anchors on tree and renewal transactions (a transaction-building change: nSequence 1 and C8 apply) — choice: named for a SAFE pass, no change here — revisit with the transaction version review before mainnet.`
- `D-lspbiz-13 [UNCLEAR] Ark — Second publishes refresh prices (free in a VTXO's last two days, up to 0.5% before), Arkade none; no operator cost is public — options: estimate it; leave it qualitative — choice: qualitative, prices shown — revisit if an operator publishes costs.`
- `D-lspbiz-14 [UNCLEAR] Shapes above 64 members — T1's table stops at 64 — options: [4, 4, 4, 3] (ours) for 256; wider nodes — choice: [4, 4, 4, 3], with [16, 16, 3] shown — revisit with big-factory work (#367 D-hostecon-12).`
- `D-lspbiz-15 [UNCLEAR] Published prices — Breez's figure (0.4%) is from a page now gone, the splice size is second-hand, LSPS2's parameters are an example and CLN's lease figures are defaults — options: drop them; show them marked — choice: shown, marked [U] or by kind — revisit when checked.`

- `D-lspbiz-16 [UNCLEAR] Routing income counted twice? — #367's 1% / 4% / 10% yield on the room covers routing, receiving fees and sales together; this note also counts the members' send fees (3.1) apart — options: treat the yield as income other than members' send fees; fold send fees into the yield — choice: the defaults (4.6) are set to break even without either, and the tables keep the two apart — revisit when hosts report income.`

## 7. Reproducing

- `python3 -I tools/lspbiz/model.py` prints every table here (headings A to O); `--check` runs the self-checks; `--channel`, `--straggle` and `--ownexit` change #367's inputs. No network, no data files, standard library only.
- It imports `tools/hostecon/model.py` (#367, cherry-picked onto this branch with #367's commits). If #367 changes a formula, this note's tables change with it, and CTest `lspbiz_model` fails until both documents are updated.
