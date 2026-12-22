# LSP viability: what it costs against the alternatives, and profitable defaults

Study, job `lspbiz`, 2026-12-22. **FAST lane: documents and a read-only model** (`tools/lspbiz/model.py`). It changes no rule, spec text, code or term. Where it proposes a term or a rule change, it names it for the owner or a SAFE pass. Built on tentative owner decisions (2026-12-07) and on open notes: #367 (`HOST-ECONOMICS.md`, branch `host-economics`, head `08e3a6b4`, round 3), #363 (`R-RECONCILE.md`), #368 (`FEE-TIMING.md`), #369 (`COVER-1.0.md`), `CLAIM-SAFETY.md` and the griefing audit (`GRIEFING-AUDIT.md`, branch `griefing-audit`). To be compared with the owner's final answers.

**The owner's question (2026-12-22),** after #367 round 2 found host overhead of about 311 sat per member a month (3.73% a year of a 100,000-sat channel, "96% of earnings at an assumed 4% yield"): "I feel like SuperScalar just failed a feasibility study. Can a factory with several people spread costs, or are there alternatives? Can I ship this and set profitable default settings for small, mid and large LSPs? Crunch what it takes to be profitable. Is our future pay-for-channels or an exit fee?"

**How the numbers are made.** `tools/lspbiz/model.py` imports #367's model (`tools/hostecon/model.py`, cherry-picked onto this branch with #367's five commits up to round 3, `08e3a6b4`, so the numbers are not forked). With #367's assumptions it gives #367's current **319 sat** exactly (checked by the model and by CTest `lspbiz_model`). It adds five things: stragglers who share tree transactions, the extra inputs a cut adds to the next renewal, cheap-hour scheduling (#368), a plain-channel LSP with the same users, and the tiers' fixed costs and returns. Every table below is the model's output, and the test fails if one drifts.

Marks: **[C]** spec or merged note; **[B]** an open branch's note, with its PR; **[S]** the designer's words, as the cited note quotes them; **[P]** a public price, checked on the page on 2026-12-22 unless marked **[U]** (not checked first-hand); **[E]** an estimate; **[A]** an assumption; **[R]** our arithmetic.

## 0. The answer

**SuperScalar did not fail. Small channels with no charge fail, for any LSP.** With the same users, a factory costs the host about **1.9 times what one plain channel per user costs on chain**: 4,013 against 2,162 sat per user a year at 5 sat/vB (16 members, $100k; table 2.2). That is about $1.85 more per user a year. This counts half of the factory's stragglers as **late but returning**: they miss a renewal and its grace windows, so the factory must force them, while a plain channel's user who is offline for a while costs nothing. Only the other half, who **vanish**, cost the plain channel a force close. If every straggler vanished the ratio would be 1.55x (the first round's figure). Both costs are small next to what LSPs charge users today. Phoenix takes 1% plus the mining fee for inbound liquidity, 1,000 sat to create a channel and 0.4% + 4 sat per payment sent. ZEUS Olympus takes 10,000 sat per new channel (table 2.3). "96% of earnings" reflects a host that charges nothing and earns 4% a year on $100 of room, which is $4 a year. A plain-channel LSP in that position spends more than half of it (2,162 sat on chain plus its watcher).

1. **What the 319 sat are** (1.1; #367 round 3, which added the host's sweep after an own exit and a stall's HTLC anchor to round 2's 311). **Forced exits are 47%:** stragglers' paths and commitments 111 sat, I-2 stalls 38. The **monthly renewal transaction is 24%** (77 sat). **Own exits' prepaid fees and the host's sweep are 18%** (57 sat). P(R)'s capital, LH-1 and the watcher together are 11%. The host pays nothing for towers. The sizes are spec facts. **The rates behind 65% of the total are assumptions** that no one has measured: 2% stragglers a renewal, 0.5% stalls and 1% own exits a month. About 16% of the total (some 51 sat) is lost 240- and 330-sat anchor outputs [R, 1.2].
2. **A bigger factory does not spread costs much** (1.3, 1.5). Only the renewal transaction is shared: 278 sat a member at 4 members, 77 at 16, 15 at 256. Exits are per person, and each path grows with the tree, from 587 vB at 16 members to 1,093 at 256. Stragglers do share tree transactions when several miss the same renewal (new here), but at 2% that saves little below 256 members. **The cost is flat from 16 to 256 members** (340 / 338 / 355 sat at 5 sat/vB). Four members cost 40% more.
3. **What moves it** (1.3), at 5 sat/vB:
   - **channel size:** the cost is a fixed number of sats per member, so as a share it is 8.1% a year at 50,000 sat, 4.1% at 100,000, 1.75% at 250,000 and 0.56% at 1,000,000;
   - **exit rates:** 214 to 738 sat as stragglers and own exits go from 0.5% to 5% each;
   - **fee level:** 174 / 340 / 1,260 sat at 1 / 5 / 20 sat/vB; over 2025-2026's actual fees, weighted by time in each band, #367 round 3 finds 191 sat (its table M);
   - **factory life:** 60 + 3 days gives 234 to 293 sat and 90 + 3 days 199 to 274, the lower figure if stragglers stay at 2% per renewal, the higher if they grow with the life;
   - **cheap hours:** they save only on fees above R and on sweeps, so about 1% at 5 sat/vB and 12% at 20;
   - **R:** within 2 to 5 it barely matters.
4. **Against today's alternatives** (2). Stragglers are split [A]: #367's 2% a renewal is 1% a month who vanish (forced in both) and 1% a renewal who are late but return (forced in the factory only). A plain channel per user then costs the LSP 681 / 2,162 / 8,031 sat a year at 1 / 5 / 20 sat/vB with the same users (7.5% leave a month). That falls to 581 / 1,660 / 6,024 with batched opens. The factory costs 1,998 / 4,013 / 15,207: **1.9x a plain channel at 5 and 20 sat/vB, 2.9x to 3.0x at 1 sat/vB**, where its fixed anchors and the R floor of 2 dominate. **With a 90 + 3-day life, 0.5% vanishing a month and still 1% late a renewal, both scheduling at night, the factory costs 1.3x to 1.5x a plain channel at 5 sat/vB and 1.1x to 1.3x at 20** (1.2x to 1.4x and 1.0x to 1.1x if no one is late). Late members are a factory-only cost, so renewal attendance matters more than the first round said. Liquidity rentals cost a user 2,600 to 34,545 sat a year for 100,000 sat. Covenant-less Ark (Second) refreshes free in a VTXO's last two days; its operator's own cost is not published.
5. **What it takes to be profitable** (4), per member a month, 100,000-sat channel, 5 sat/vB, $100k, no routing income:

   | Tier | Break even | 10% on capital | 20% on capital |
   |---|---|---|---|
   | small (1 factory, 32 members) | 1,236 sat ($1.24) | $2.10 | $2.97 |
   | mid (30 factories, 960) | 608 sat ($0.61) | $1.47 | $2.34 |
   | large (150 factories, 9,600) | 621 sat ($0.62) | $1.49 | $2.35 |

   - A plain-channel LSP with the same users, the same cheap hours and only its vanished users force-closed breaks even at 1,125 / 491 / 491. **SuperScalar adds about 110 to 130 sat a member a month** (about 75 to 95 if every straggler vanished: 1,160 / 525 / 525).
   - **The small host's problem is its fixed costs**, $30 a month over 32 members, not SuperScalar.
   - **Most of a 10% return is the return on the $100 room itself** (about 865 sat a month), which every LSP needs. Routing and sales at 4% a year cut it by 325 sat.
   - At 20 sat/vB, break-even is 1,345 to 2,114 sat. At $50k it is 930 to 2,184 sat (fewer dollars); at $200k, 447 to 762 sat.
6. **Revenue: per-payment and joining fees, with a recurring fee where they fall short; not an exit fee** (3). The designer's model is a monthly maintenance fee paid by moving to the next factory, which "is the amortized cost of managing the UTXOs and liquidity needed in the SuperScalar" [S 1242/2:92-96]. **An exit fee cannot carry the cost:**
   - the costliest members, stragglers and stalls, are not there to pay it;
   - on a cooperative departure it is capped by what the member would pay to leave alone (685 sat at 5 sat/vB), or the member leaves alone and costs the host 5,655;
   - members who get nothing back at a departure pay nothing.

   **Pay-for-channels is the right family:** a joining fee (term 64), routing fees within signed ranges (OD-15, terms 66/68), a monthly fee at each renewal where those fall short and, in the real 1.0, liquidity sales.
7. **The owner's Q4 alone** (4.6): a 2,000-sat joining fee (the Everyday ceiling) and sends at the ceiling collect about 369 sat a member a month. **That breaks even for mid and large hosts at #367's 4% yield** (283 / 297 needed on 100,000-sat channels), from a yield of 2.9% to 3.1% on 100,000-sat channels and 1.2% on 250,000. It never breaks even for the small host (10.7% or 4.2% needed), nor for any tier with no yield. So **a monthly fee is required only for small hosts, or when the room earns little beyond the members' own send fees** (D-lspbiz-16); for mid and large hosts it is a choice between fixed and usage-based charges (D-lspbiz-7).
8. **Defaults** (4.7), for a 100,000-sat channel at 5 sat/vB, breaking even with no routing income and no yield:
   - a joining fee of **2,000 sat, taken from the member's first settled payment** (term 64 as today, within the Everyday ceiling and owner decision 7: seats stay free). A seat that never settles a payment pays nothing; the exposure that leaves, and the options to price it, are owner pick 1 (D-lspbiz-17);
   - a monthly fee at each renewal of **1,100 / 500 / 500 sat** for small / mid / large hosts, a term the host may set (0 allowed), so that a mid or large host on 250,000-sat channels with a yield of 1.2% or more can run Q4 alone (D-lspbiz-7).

   Routing at the preset ceiling (1 sat + 2,500 ppm) adds about 200 sat a month on top. With it the defaults break even up to 8 / 10 / 9 sat/vB, without it up to 5 / 5.5 / 5.5. The margin is thin: over a 24-month stay the joining fee spreads to 83 a month and the defaults fall just below break-even (1,183 / 583 / 583). A 10% return on capital needs about 600 to 630 sat a month more than the defaults with routing, from sales, public routing or a larger channel.
9. **What a seat price must cover** (3.3). If the owner chooses to price seats up front, the price must pay the costliest calm-market exit one seat can cause, and that is the I-2 stall: **3,300 sat at 32 members, 3,900 at 64** (3,869 for a stall at 64; 4,700 at 256). The first round's 3,500 covered a vanished seat but not a stall at 64 members. At 5 sat/vB the same seat costs 8,100 to 9,200, so any up-front price covers about 40% of it there.
10. **Verdict** (5). **SuperScalar is feasible for mid and large hosts that charge about 600 to 900 sat ($0.60 to $0.90) a member a month in all at 5 sat/vB, with channels of about 150,000 to 250,000 sat or more**; with 250,000-sat channels and a room yield of 1.2% or more, Q4's joining and per-payment fees alone suffice. A 10% return on capital needs about $1.50.
   - That charge is above what Phoenix users pay today for liquidity plus sends: the mid default with routing is about 10,600 sat a year, 1.5 times a Phoenix user's first year (about 7,100) and 1.7 times later years (about 6,100).
   - On chain, a factory costs about 1.9 times a plain channel with the same users at a 30-day life, and 1.3 to 1.5 times at 90 days; at break-even that is 110 to 130 sat a member a month more.
   - **It is not feasible as a free service on 100,000-sat channels, or for a one-factory hobby host without a monthly fee.**
   - The levers, biggest first: channel size, straggler (vanished and late) and stall rates, the recurring fee or the room's yield, the factory's life, fee level.
   - **What we cannot know until signet and mainnet:** the exit and stall rates, how many stragglers are late rather than gone, whether members pay a monthly fee and renew, routing yields, balances.
   - **What would make it fail:** stragglers above about 5% a renewal in a sustained 20 sat/vB market, members refusing any recurring fee where yields are low, channel defaults kept at 50,000 to 100,000 with no charge, or open lobbies with free seats meeting a Sybil griefer (D-lspbiz-17).
11. **The owner's three picks** (5.1), each with options and a recommendation: how a seat is priced (D-lspbiz-17, recommended: the joining fee from the first settled payment with invitation-only lobbies, keeping decision 7); a monthly fee (D-lspbiz-7, recommended: a term the host may set, 0 allowed); the joining fee's level (D-lspbiz-6, recommended: 2,000 within the Everyday ceiling).

---

## 1. Decomposing the 319 sat

### 1.1 Item by item

| Item | #367 (sat / month) | Share | Shared paths (sat / month) | Fact or assumption |
|---|---|---|---|---|
| Capital on the locked overhead (P(R), tree and channel fees and anchors) | 12.7 | 4% | 12.7 | rate 5% [A]; amounts [C] |
| LH-1's longer life (3.2% more capital-time on the whole lock) | 13.3 | 4% | 13.3 | [B] #360; rate [A] |
| Renewal: the day's combined transaction and its anchor, shared | 77.2 | 24% | 77.2 | size [C]; 5% departing [A] |
| Stragglers: their tree paths | 73.1 | 23% | 68.1 | rate 2% a renewal [A]; worst case alone [A] |
| Stragglers: commitment and sweep (or the channel left to E) | 38.2 | 12% | 38.2 | rate [A]; sizes [C] |
| Stragglers: extra inputs at the next renewal (new here) | 0.0 | 0% | 25.6 | size [E]; rate [A] |
| I-2 stalls forced out (payment output, HTLC-timeout) | 38.2 | 12% | 38.2 | rate 0.5% [A]; sizes [C, E] |
| Own exits: the host's prepaid fees and anchors lost | 56.6 | 18% | 56.6 | rate 1% [A]; sizes [C] |
| The host's watcher (servers) | 10.0 | 3% | 10.0 | $0.01 a member-month [A] |
| **Total** | **319.2** | 100% | **339.8** |  |
| of which on chain (renewal, exits) | 283.2 | 89% |  |  |
| of which set by assumed exit rates | 206.1 | 65% |  |  |

- **Facts:** every size: the tree, paths of 334 / 587 / 840 vB, P(R), the commitment, the anchors, the 165-vB renewal, the host's sweep after an own exit (`terms.md` 4.2b, `exit.md` 5.9, `channel.md` 6.4, `LADDERING-DESIGN.md` 5.3) [C through #367]. Also **who pays**: the host pays for forced exits and the tree's fees ("the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation" [S 1143/26:18]), and the member pays its own bumps above R when it leaves alone (`exit.md` 5.10a) [C].
- **Assumptions** [A, #367 D-hostecon-3, -6, -8, -9]:
  - **rates:** 2% stragglers a renewal, 0.5% I-2 stalls a month, 1% own exits a month, 5% cooperative departures a month;
  - **the worst case** that each straggler pays its whole path alone;
  - **money:** the 5% cost of capital and the watcher's $0.01.
  - Nothing is measured: "exit rates unknown" (#363 D-rrec-7).
- **Not in the 319:**
  - **towers:** the member's subscription, or the provider's pool (#363 option D; #348);
  - **the working capital's own cost:** 406 sat a month at 5%, which any LSP carries and prices into earnings (#367 1a);
  - **the host's fixed operating costs:** added in section 4;
  - **the extra inputs a cut adds to the next renewal:** #367 named these (its 8 item 10) but did not count them. This model counts them: 25.6 sat a month at 2% stragglers (D-lspbiz-1).
- **Anchors** [R]: the 240-sat P2A on every published tree transaction, on the renewal and on the host's commitment, and the 330-sat member anchor, are lost when no child spends them. Per member a month at 16 members and 5 sat/vB they come to about 51 sat, 16% of the 319:
  - the renewal 240 / 16 = 15;
  - straggler paths 3 × 240 × 2% = 14.4, and their commitments 240 × 2% = 4.8;
  - stalls (720 + 240 + 330) × 0.5% = 6.5 (round 3 counts the HTLC transaction's 330-sat anchor as the host's);
  - own exits (720 + 330) × 1% = 10.5.

  Zero-value anchors would remove most of this, but they are a SAFE question for transaction building (nSequence 1, C8), named only (D-lspbiz-12).

### 1.2 One straggler, one stall, one own exit

| Market f | R | Path: prepaid fees | Path: anchors | Path: children above R | Commitment + sweep | Straggler, all | I-2 stall, all | Own exit (host's share) |
|---|---|---|---|---|---|---|---|---|
| 1 | 2 | 1,174 | 720 | 0 | 771 | 2,665 | 3,123 | 2,755 |
| 5 | 5 | 2,935 | 720 | 0 | 1,910 | 5,565 | 7,640 | 5,655 |
| 20 | 5 | 2,935 | 720 | 17,265 | 9,740 | 30,660 | 38,960 | 7,710 |

At 1 and 5 sat/vB the market is at or below R, so the host pays only the prepaid fees and the anchors. Above R the children dominate (17,265 sat on the path at 20 sat/vB). The R floor of 2 also makes a 1-sat/vB market pay prepaid fees at 2 (#363's rule, min(5, max(2, ⌈q90⌉))).

### 1.3 Sensitivity

The ranges the owner asked for: exit rates of 0.5% to 5% a month, R, fee level, factory size and arity, channel size, factory life and cheap hours. Stragglers are counted as sharing paths, the model's central case; #367's count at 5 sat/vB is in the last column.

| Case | f = 1 | f = 5 | f = 20 | #367's count at f = 5 |
|---|---|---|---|---|
| base (16 members, 100,000 sat, 30 + 3 days, rates as #367) | 174 (2.12%) | 340 (4.13%) | 1,260 (15.33%) | 319 |
| stragglers 0.5% a renewal | 129 (1.57%) | 242 (2.95%) | 751 (9.14%) | 236 |
| stragglers 5% a renewal | 254 (3.09%) | 512 (6.23%) | 2,166 (26.36%) | 486 |
| own exits 0.5% a month | 160 (1.95%) | 312 (3.79%) | 1,221 (14.86%) | 291 |
| own exits 5% a month | 284 (3.46%) | 566 (6.89%) | 1,568 (19.08%) | 545 |
| stragglers and own exits both 0.5% | 115 (1.40%) | 214 (2.61%) | 713 (8.67%) | 207 |
| stragglers and own exits both 5% | 364 (4.43%) | 738 (8.98%) | 2,475 (30.11%) | 712 |
| I-2 stalls 0% | 159 (1.93%) | 302 (3.67%) | 1,065 (12.96%) | 281 |
| R fixed at 2 | 174 (2.12%) | 361 (4.39%) | 1,231 (14.97%) | 342 |
| R fixed at 5 | 313 (3.81%) | 340 (4.13%) | 1,260 (15.33%) | 319 |
| 4 members | 251 (3.06%) | 477 (5.80%) | 1,672 (20.35%) | 466 |
| 64 members | 171 (2.07%) | 338 (4.11%) | 1,275 (15.51%) | 322 |
| 256 members ([4, 4, 4, 3]) | 178 (2.17%) | 355 (4.32%) | 1,325 (16.13%) | 362 |
| 16 members, arity 2 ([2, 2, 2, 3]) | 186 (2.27%) | 358 (4.36%) | 1,361 (16.56%) | 342 |
| 16 members, [4, 4, 3] | 161 (1.96%) | 321 (3.90%) | 1,157 (14.08%) | 295 |
| 64 members, arity 8 ([8, 8, 3]) | 161 (1.96%) | 339 (4.13%) | 1,201 (14.61%) | 305 |
| 256 members, arity 16 ([16, 16, 3]) | 191 (2.33%) | 423 (5.14%) | 1,421 (17.29%) | 412 |
| channel 50,000 | 168 (4.08%) | 333 (8.11%) | 1,253 (30.50%) | 313 |
| channel 250,000 | 194 (0.94%) | 359 (1.75%) | 1,279 (6.23%) | 339 |
| channel 1,000,000 | 292 (0.35%) | 457 (0.56%) | 1,377 (1.68%) | 437 |
| life 60 + 3 days, stragglers per renewal as #367 (2%) | 120 (1.46%) | 234 (2.85%) | 799 (9.73%) | 224 |
| life 60 + 3 days, stragglers 4% a renewal (2% a month) | 147 (1.79%) | 293 (3.57%) | 1,109 (13.49%) | 280 |
| life 90 + 3 days, stragglers per renewal as #367 (2%) | 101 (1.23%) | 199 (2.42%) | 645 (7.85%) | 192 |
| life 90 + 3 days, stragglers 6% a renewal (2% a month) | 136 (1.65%) | 274 (3.33%) | 1,039 (12.65%) | 266 |
| life 90 + 3 days, stragglers 2%, own exits 2% a month (leavers between renewals go alone) | 129 (1.57%) | 256 (3.11%) | 722 (8.79%) | 249 |
| cheap hours, nightly (16%) | 174 (2.12%) | 337 (4.09%) | 1,106 (13.45%) | 316 |
| cheap hours, weekly slot (26%) | 174 (2.12%) | 334 (4.07%) | 1,009 (12.28%) | 314 |
| 256 members, 90 + 3 days, nightly, stragglers 1.5% a renewal (0.5% a month) | 112 (1.37%) | 221 (2.69%) | 634 (7.71%) | 221 |

- **Exit rates are the biggest unknown.** Stragglers and own exits together move the month from 214 to 738 sat at 5 sat/vB, and from 713 to 2,475 at 20.
- **Factory life:** one renewal every 60 or 90 days cuts the renewal transactions and LH-1. Cooperative departures are a monthly rate, so each renewal carries 2 or 3 months of them. Whether stragglers per renewal grow with the life decides how much of the cut survives: a late member (offline that day and its grace windows) does not, a vanished member does. Both are shown (D-lspbiz-2). How members leave is kept fixed in the other rows; with 90 days between renewals some who would leave cooperatively may leave alone instead, so one row doubles own exits to 2% a month (D-lspbiz-2).
- **Cheap hours** (#368 D-feetime-3: the nightly window saves about 16%, a Sunday slot about 26%) save only the part of a fee above R, plus the sweeps (a straggler's, and the host's after an own exit, as #367 round 3's nightly lever). A prepaid fee is spent whatever the hour. So they save about 1% at 5 sat/vB and nothing at 1 when R is at or above the market, and 12% to 20% at 20 sat/vB (1,260 to 1,106 or 1,009 sat; D-lspbiz-11).
- **R** within the owner's 2 to 5 (#367 D-hostecon-4, owner direction 2026-12-20) moves the month by about 20 sat at 5 sat/vB. R = 5 in a 1-sat/vB market costs 139 sat more (313 against 174).
- **Arity:** [4, 4, 3] for 16 members is 6% cheaper than T1's [4, 3] (#367 D-hostecon-12). Binary trees are dearer. Very wide nodes ([16, 16, 3] for 256 members) cost more at 5 sat/vB, because one straggler publishes two large transactions.
- **The yield on the working capital** that covers the overhead is in 1.4.

### 1.4 The yield that covers the overhead

| channel_sat | f = 1 | f = 5 | f = 20 |
|---|---|---|---|
| 50,000 | 4.14% | 8.33% | 31.32% |
| 100,000 | 2.14% | 4.19% | 15.53% |
| 250,000 | 0.95% | 1.76% | 6.26% |
| 500,000 | 0.55% | 0.96% | 3.20% |
| 1,000,000 | 0.36% | 0.56% | 1.68% |

#367's "96% of a 4% yield" (98% in round 3) is the 100,000 row: 4.19% with paths shared. At 250,000 sat a 1.8% yield covers it, and at 1,000,000 a 0.56% yield.

### 1.5 Does a bigger factory spread the cost?

| Members | Path vB | Renewal | Stragglers (all parts) | Stalls | Own exits | Capital + LH-1 + watcher | Total |
|---|---|---|---|---|---|---|---|
| 4 | 334 | 277.5 | 91.5 | 30.7 | 41.5 | 35.5 | 476.8 |
| 16 | 587 | 77.2 | 131.9 | 38.2 | 56.6 | 35.9 | 339.8 |
| 64 | 840 | 27.4 | 157.1 | 45.7 | 71.6 | 36.0 | 337.9 |
| 256 | 1093 | 14.9 | 164.2 | 53.2 | 86.7 | 36.1 | 355.1 |

**Only the renewal is shared.** It falls from 278 sat a member at 4 members to 15 at 256. Every exit is per person, and its path grows with the tree's depth. Stragglers who miss the same renewal publish their shared transactions once (D-lspbiz-1). At 2% a renewal there are 0.3 stragglers per renewal at 16 members and 5 at 256, so sharing helps only in the largest factories. It is offset there by the extra renewal inputs: the published outputs that renew. **16 to 64 members is the sweet spot; 256 costs 5% more; 4 costs 40% more.** "Several people spreading costs" works for the renewal and not for exits. Exits are lowered by fewer stragglers (renewal attendance, #367 4.2) and by larger channels, not by more members.

## 2. Against the alternatives

### 2.1 One plain channel per user

The same users as the factory: 5% leave cooperatively, 1% vanish, 0.5% stall with a payment pending and 1% close alone, each month (7.5%). Leavers are replaced. **The factory's other stragglers, 1% a renewal who are late but come back, cost a plain channel nothing**: its user can be offline for weeks without any transaction, while the factory must force a member who misses the renewal and its grace windows ("If you miss all the above payment windows, your account will be closed and funds will be moved onchain" [S 1242/2]). The split of #367's 2% into 1% vanished and 1% late is an assumption [A, D-lspbiz-3]; 2.2 also shows all vanished, and late members on top of 2% vanished. The LSP opens and funds every channel, as JIT (LSPS2) and LSPS1 LSPs do, and as opener it pays the commitment fee and both anchors (BOLT 3). Its commitments are signed at the same R and bumped above it. Sizes [E, R]:
- an open, about 153 vB (43 vB per channel when batched);
- a cooperative close, about 170 vB;
- an anchor commitment, 1,124 WU, about 281 vB [C, BOLT 3], plus 43 vB per HTLC output;
- an anchor HTLC-timeout, 666 WU, about 167 vB [C, BOLT 3];
- a splice with no added input, about 139 vB [U].

| f | Opens | Cooperative closes | Forced closes | Stalls | Own closes | Total | Total, batched opens | with one splice a year |
|---|---|---|---|---|---|---|---|---|
| 1 | 140 | 103 | 165 | 107 | 165 | 681 | 581 | 820 |
| 5 | 698 | 517 | 335 | 278 | 335 | 2,162 | 1,660 | 2,857 |
| 20 | 2,792 | 2,068 | 1,430 | 1,156 | 585 | 8,031 | 6,024 | 10,811 |

The plain channel pays once per user, at the open, plus each leaver's close. The factory pays every month: the renewal, plus every straggler's tree path, which a plain channel does not have. The plain channel's opens are what it pays per new user (698 sat a year per seat at 5 sat/vB). The opener's two 330-sat anchors are lost on a forced close, except the one a child spends.

### 2.2 Per user per year, side by side

| Members | f | Factory, #367's count | Factory, shared paths | Factory, shared + nightly | Plain channel | Plain, batched opens | Plain, nightly | Factory / plain | Factory / plain, both nightly | If every straggler vanished |
|---|---|---|---|---|---|---|---|---|---|---|
| 16 | 1 | 1,904 | 1,998 | 1,998 | 681 | 581 | 681 | 2.93x | 2.93x | 2.31x |
| 16 | 5 | 3,762 | 4,013 | 3,973 | 2,162 | 1,660 | 2,053 | 1.86x | 1.94x | 1.55x |
| 16 | 20 | 14,293 | 15,207 | 13,331 | 8,031 | 6,024 | 7,425 | 1.89x | 1.80x | 1.55x |
| 64 | 1 | 1,898 | 1,953 | 1,953 | 681 | 581 | 681 | 2.87x | 2.87x | 2.26x |
| 64 | 5 | 3,798 | 3,990 | 3,950 | 2,162 | 1,660 | 2,053 | 1.85x | 1.92x | 1.54x |
| 64 | 20 | 14,936 | 15,390 | 13,571 | 8,031 | 6,024 | 7,425 | 1.92x | 1.83x | 1.57x |
| 256 | 1 | 2,134 | 2,049 | 2,049 | 681 | 581 | 681 | 3.01x | 3.01x | 2.37x |
| 256 | 5 | 4,287 | 4,198 | 4,159 | 2,162 | 1,660 | 2,053 | 1.94x | 2.03x | 1.62x |
| 256 | 20 | 17,083 | 16,004 | 14,190 | 8,031 | 6,024 | 7,425 | 1.99x | 1.91x | 1.63x |

| Life | Vanished a month | Late a renewal | Members | Factory at f = 5 | Plain at f = 5 | Factory / plain, f = 1 | f = 5 | f = 20 |
|---|---|---|---|---|---|---|---|---|
| 30 + 3 days | 1.0% | 1% | 16 | 3,973 | 2,053 | 2.93x | 1.94x | 1.80x |
| 30 + 3 days | 1.0% | 1% | 64 | 3,950 | 2,053 | 2.87x | 1.92x | 1.83x |
| 30 + 3 days | 1.0% | 1% | 256 | 4,159 | 2,053 | 3.01x | 2.03x | 1.91x |
| 30 + 3 days | 2.0% | 1% | 16 | 4,695 | 2,467 | 2.70x | 1.90x | 1.84x |
| 30 + 3 days | 2.0% | 1% | 64 | 4,714 | 2,467 | 2.67x | 1.91x | 1.89x |
| 30 + 3 days | 2.0% | 1% | 256 | 4,916 | 2,467 | 2.78x | 1.99x | 1.95x |
| 30 + 3 days | 2.0% | 0% | 16 | 3,973 | 2,467 | 2.31x | 1.61x | 1.48x |
| 30 + 3 days | 2.0% | 0% | 64 | 3,950 | 2,467 | 2.26x | 1.60x | 1.51x |
| 30 + 3 days | 2.0% | 0% | 256 | 4,159 | 2,467 | 2.37x | 1.69x | 1.58x |
| 90 + 3 days | 0.5% | 1% | 16 | 2,400 | 1,846 | 1.98x | 1.30x | 1.14x |
| 90 + 3 days | 0.5% | 1% | 64 | 2,584 | 1,846 | 2.12x | 1.40x | 1.23x |
| 90 + 3 days | 0.5% | 1% | 256 | 2,836 | 1,846 | 2.33x | 1.54x | 1.32x |
| 90 + 3 days | 0.5% | 0% | 16 | 2,152 | 1,846 | 1.79x | 1.17x | 0.97x |
| 90 + 3 days | 0.5% | 0% | 64 | 2,315 | 1,846 | 1.90x | 1.25x | 1.04x |
| 90 + 3 days | 0.5% | 0% | 256 | 2,569 | 1,846 | 2.11x | 1.39x | 1.14x |

- **With stragglers split, the factory costs 1.85 to 2.0 times a plain channel at 5 and 20 sat/vB, and 2.9 to 3.0 times at 1 sat/vB** (first table), in on-chain and security spend: about 1,270 to 8,000 sat ($1.27 to $8.00 at $100k) more per user a year. At 16 members and 5 sat/vB that is 4,013 against 2,162, or $1.85. It is dearest at 1 sat/vB, where its fixed anchors and the R floor dominate. Cheap hours help both sides about equally: the plain channel's cooperative and forced closes have slack too.
- **If every straggler had vanished** (the first round's count, last column), the ratio is 1.55x to 1.6x at 5 and 20 sat/vB. The difference is the late members: a factory-only cost.
- **With a 90 + 3-day life, 0.5% vanishing a month and 1% late a renewal, both scheduling at night** (second table), the factory costs 1.3x to 1.5x a plain channel at 5 sat/vB and 1.1x to 1.3x at 20. With no one late it would be 1.2x to 1.4x and 1.0x to 1.1x. **The levers that matter are attendance and life, not size**: every late member is a forced exit a plain channel does not pay for.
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
| Phoenix (ACINQ): liquidity 1% + mining fee, bought once a year | LSP price | 1,155 | 1,719 | 3,832 | $1.72 |
| Phoenix: channel creation fee, once per user | LSP price | 1,014 | 1,014 | 1,014 | $1.01 |
| Phoenix: sends at 0.4% + 4 sat, 15 payments of 5,000 a month | LSP price | 4,380 | 4,380 | 4,380 | $4.38 |
| ZEUS Olympus: new channel up to 1M sat, low-fee periods | LSP price | 10,139 | 10,139 | 10,139 | $10.14 |
| LSPS2 / bLIP-52: the spec's example parameters | spec example | 554 | 554 | 554 | $0.55 |
| Breez: 0.4% of the amount received [U] | LSP price, unverified | 406 | 406 | 406 | $0.41 |
| Liquidity ads: CLN's default lease, renewed for a year | config default | 34,545 | 34,545 | 34,545 | $34.54 |
| Amboss Magma: 2.6% APR (above 1 BTC) | listings | 2,600 | 2,600 | 2,600 | $2.60 |
| Amboss Magma: 4% APR (below 1 BTC) | listings | 4,000 | 4,000 | 4,000 | $4.00 |
| Bitrefill Thor: $10.83 per 1M sat per 30 days, renewed | LSP price, sold out | 13,176 | 13,176 | 13,176 | $13.18 |
| Ark (Second): refresh in a VTXO's last two days, on the balance | operator price; its own cost unpublished | 0 | 0 | 0 | $0.00 |
| Ark (Second): refresh up to 0.5% earlier, 13 times a year, on the balance | operator price, ceiling | 3,259 | 3,259 | 3,259 | $3.26 |

- **For the user, the factory's costs are cheap at today's prices, but the defaults charge more than Phoenix.** A Phoenix user with the usage of section 3 pays about 1,700 sat a year for liquidity, 1,000 once to create a channel and 4,380 a year in send fees: about 7,100 sat, $7, in the first year and about 6,100 in later years. **A mid host's break-even, 608 sat a month (7,400 a year), is near that. Its defaults (4.7) charge 667 sat a month, and 869 with routing: about 10,600 a year, 1.5 times a Phoenix user's first year and 1.7 times later years.**
- A JIT channel's one-off fee (Olympus 10,000 sat; LSPS2's example 546 + 0.12%) pays for the open. Once the channel exists, the LSP has no recurring cost to recover except closes.
- Lightning Pool publishes no clearing rates, and Spark's 1.5% to 3% APR is an estimate [U]. Liquidity ads are listed with their default only.
- **Public routing:** the network's median fee is 100 ppm with a 500-msat base (mempool.space statistics, a figure dated 2026-08-30 there, read on 2026-12-22) [P]. Reported routing yields range from about 1% to 10% a year (Block's 9.7% on 184 BTC, reported second-hand; others lower) [U]. #367's 1% / 4% / 10% stays the assumption (D-hostecon-8).

## 3. Revenue a Gazpacho host can use

### 3.1 The sources, with examples

Usage assumed [A]: a member sends 15 payments of 5,000 sat and receives 75,000 sat a month, and stays about 12 months (7.5% leave a month and 1% a renewal are forced out late and rejoin).

| Source | Example | Who pays | Sat / month | USD at $100k |
|---|---|---|---|---|
| Routing fee on sends, a signed quote within terms 66/68 (OD-15) | 15 payments of 5,000 sat at 1 sat + 2,500 ppm (the Everyday preset's ceiling) | the member, per payment sent | 202 | $0.20 |
| Fee on payments received (a share of each payment into the factory) | 75,000 sat received at 0.25% | the member, from what it receives | 188 | $0.19 |
| Joining fee (term 64), spread over a stay | 2,000 sat (the Everyday ceiling), taken from the first settled payment, over 12 months | a new member, once, from what it first receives; a seat that never settles a payment pays nothing | 167 | $0.17 |
| Joining fee paid up front, before signing (would end free seats: owner decision 7) | 3,300 sat (32 members) or 3,900 (64), one calm-market forced exit, over 12 months | every new member, griefer included, before it holds a seat | 275 | $0.28 |
| Initial fee deducted from a required minimum deposit (the designer's 1242/2) | 2,000 sat deducted as the deposit arrives; sending disabled until it is reached | a new member, from what it first receives; a seat that never deposits pays nothing | 167 | $0.17 |
| Refundable minimum deposit, nothing deducted (the designer's 1242/2) | any amount the seat must hold before it counts, returned in full | nobody: it goes back to the member, a griefer included, so it prices nothing (GRIEFING-AUDIT M2) | 0 | $0.00 |
| Monthly maintenance fee at each renewal (the move fee; not a term yet) | 500 sat at each move | the member, from its balance, at each renewal | 500 | $0.50 |
| Inbound liquidity sale (real 1.0's sales) | 100,000 sat of extra room at 1% once a year | the member who buys | 82 | $0.08 |
| The host's own public-channel fees on payments into the factory | 75,000 sat at the network median 100 ppm | the sender, on the public network | 8 | $0.01 |
| Exit fee above R on a cooperative departure | at most what the member would pay to leave alone (685 sat at 5 sat/vB), 5% a month | a departing member with a balance | 34 | $0.03 |
| Cheap-hour batching discount (passed on, not earned) | renewal and forced exits in the nightly window: about 16% of their market fee | the host keeps or shares it | 0 | $0.00 |

- **Routing fees in signed ranges** (OD-15: "routing fee as a signed quote that the member pays"; terms 66 / 68 are ranges the member signs). The Everyday preset allows at most 1,000 msat + 2,500 ppm (`ux/decisions.md` Q3) [C]. **Example:** a 5,000-sat payment pays 1 + 12.5 = 13.5 sat, so 202 sat a month. **Who pays:** the member, on what it sends. This is the main per-use revenue, and the preset's ceiling binds it.
- **A fee on payments received:** a share taken as the payment enters the member's channel. **Example:** 0.25% of 75,000 is 188 sat a month. **Who pays:** the member, from what it receives (Breez's model is 0.4% of the amount received [U]). It is not a term today. Terms 66 / 68 apply per payment and could cover incoming payments if the spec says so, a SAFE terms question (D-lspbiz-8).
- **A joining fee** (term 64, today taken from the first payment received; `ux/decisions.md` decision 2) [C]. **Example:** 2,000 sat, the Everyday ceiling (Q3), over a 12-month stay is 167 a month. **Who pays:** a new member, once, from what it first receives. **Seats stay free in 1.0** (owner decision 7, `refdocs/owner-decisions-2026-12.md`, "Recommendations accepted (2026-12-03)", item 7: "seats stay free in 1.0; hosts may later set a fee or minimum"), and Q4 makes the joining fee optional. So a member who never settles a payment pays nothing. **The griefing audit** (#370, `GRIEFING-AUDIT.md` D-grief-1 [CRITICAL], branch `griefing-audit`) finds that free seats make the costliest member attacks free: a seat that never settles and then vanishes or stalls costs the host a forced exit (1.2) and the attacker nothing. Its choice is invitation-only lobbies until a seat has a price, then a joining fee paid up front. **Paying up front would end free seats, a reversal of decision 7 that only the owner can make** (D-lspbiz-17); the options are side by side in 3.3.
- **A joining fee paid up front by Lightning before signing** (the griefing audit's M2). **Example:** the seat cover of 3.3, 3,300 sat at 32 members or 3,900 at 64. **Who pays:** every new member, a griefer included. **Its costs:** the member pays before it holds anything the host has signed, the exposure `ux/decisions.md` decision 2 names for a fee "paid beforehand over Lightning from elsewhere"; and a newcomer with no coins must first pay from another wallet (griefing audit M2), which is the user an LSP most wants to onboard.
- **An initial fee deducted from a required minimum deposit** (the designer's own pair, [S 1242/2:497-506]): "The LSP may require a minimum initial deposit, without deducting any amount from it, to prevent trivial DoS attacks where a botnet just spams the LSP", with "sending disabled until the minimum initial deposit is reached", and "The LSP may deduct an initial fee from the initial deposit, again to deter trivial DoS attacks from funded attackers." **The deducted fee does price the seat** of anyone who deposits, with no payment before signing; it is close to term 64 as today. **Against a seat that never deposits it does nothing**: that seat can still vanish, or take an incoming payment and withhold it (V1), and the host forces it at its own cost.
- **A refundable minimum deposit with nothing deducted** (the first half of the same item). **It prices nothing:** the deposit goes back to the member, a griefer included, so it pays none of the forced exit the host is left with. It only raises the attacker's working capital for the seat's life. It may still deter trivial spam, but it is not revenue and not a price for the cost of a seat (D-lspbiz-17).
- **A monthly fee at each renewal** (the move fee, `LADDERING-DESIGN.md` 9; not a term). **Example:** 500 to 1,100 sat at each move. **Who pays:** a renewing member, from its balance. **The designer's model:** "paying the monthly maintenance fee is actually moving from an old, dying SuperScalar in the ladder, to the latest SuperScalar" and "Like any checking account, there is a monthly account maintenance fee" [S 1242/2:92-93, as #369 1 quotes]. The designer waives it for **large** balances: "The fee may be waived if the account has a large enough amount consistently over the past month" [S 1242/2:102-104]; this note waives it for members with **nothing** (D-lspbiz-9), for the opposite reason: a member with a large balance is liquidity the host is glad to keep, while a member with nothing cannot pay and would straggle. **The risk:** a member whose balance is at most the fee does not renew (`LADDERING-DESIGN.md` 9), and becomes a straggler, the biggest cost. So the fee must stay small against balances, and **a member with nothing should be let go cooperatively at the renewal, not forced** (D-lspbiz-9).
- **Inbound liquidity sales** (the real 1.0's shared-leaf sales, `docs/full-scope/02-liquidity-sales.md`; price taken from first receipts, C-7). **Example:** 100,000 sat of extra room at 1%, Phoenix's rate, is 1,000 sat. **Who pays:** the member who buys. Not in the first milestone.
- **The host's own public-channel fees** on payments into the factory. **Example:** 75,000 sat at the network median of 100 ppm is 8 sat a month. **Who pays:** senders on the public network. Small.
- **An exit fee above R** (member-paid exits beyond the host's cover). A member leaving alone already pays its bumps above R (`exit.md` 5.10a) [C]. A fee on a cooperative departure can be at most what leaving alone would cost the member (685 sat at 5 sat/vB, #367 2.9), or the member leaves alone and costs the host its prepaid share (4,970). **Example:** 5% departing a month × 685 = 34 sat a month at most. **Who pays:** departing members with a balance. **It cannot pay for the costliest exits:** stragglers are absent and stalls are forced, and the design pays a straggler its balance (`exit.md` 3.1a). Charging a straggler would need a rule change on the host's commitment, which this note does not propose (D-lspbiz-10).
- **Cheap-hour batching discounts:** the host renews and forces stragglers in the nightly window (#368). It saves about 16% of fees above R, which the host keeps or passes on as a lower monthly fee. It is a saving, not revenue.

### 3.2 What the designer said about LSP fees

Quoted as #369 (`COVER-1.0.md` 1) and `LADDERING-DESIGN.md` quote them:
- "The assumption is that LSPs are more capable of handling the risk inherent in onchain operation (varying feerates) than typical clients, and so the burden of unilateral close is placed on LSPs." [S 1242/1:46]
- "Obviously, the higher expenses will be passed by the LSP to its client." [S 1143/1:404; 1242/1:919]. This is about one cost: finding inbound liquidity higher up the tree, with its on-chain fallback, not maintenance or exits in general. For the general claim: the monthly fee "is the amortized cost of managing the UTXOs and liquidity needed in the SuperScalar" [S 1242/2:94-96].
- "Our goal is that, if the client is unsatisfied with the performance of the LSP, the client can perform a unilateral exit at the expense of the LSP", and the LSP "can, at its option (i.e. if onchain fees are low) perform a partial unilateral exit" [S 1143/16:232-238]: who pays for exits, and forcing in cheap hours.
- Fee-rate futures, "passing on the flatter onchain fee … to the clients in the form of a fixed monthly subscription fee" [S 1242/1:42].
- "The requirement to move funds regularly from old factories to new ones also provides a convenient cadence for charging fees for managing liquidity to the client" [S 1143/1, as `LADDERING-DESIGN.md` 1 quotes]; "including charges for the transfer" [S 1242/1].
- "Like any checking account, there is a monthly account maintenance fee" [S 1242/2:92-93]. "The LSP will automatically awaken the app at those times, at which point the app authorizes the payment of the monthly maintenance fee" [S 1242/2, as `docs/full-scope/09-host-notices.md` quotes].
- Liquidity sales are priced per upgrade [S 1242/2, as full-scope/02 C-7 reads it].

**The designer's model is a pay-for-service LSP with a monthly fee at the move.** The owner chose per-payment and joining fees for 1.0.0 (`ux/decisions.md` Q4, A) and listed the recurring fee as an option (register row 149, cadence pending). **This study's numbers (4.6) show Q4 alone breaking even for mid and large hosts once the room earns about 3% a year on 100,000-sat channels, or 1.2% on 250,000, beyond the members' own send fees; it never breaks even for a one-factory host.** So the recurring fee is required only for small hosts or when yields are low; elsewhere it is a choice between fixed and usage-based charges. This note proposes it as a term the host may set, 0 allowed (D-lspbiz-7).

### 3.3 What a seat price must cover

The costliest calm-market exit one seat can cause, by factory size. A stall is the costliest at every size; an up-front seat price must pay it to make the attack cost what it costs the host:

| Members | f | Straggler forced | I-2 stall forced (one payment) | Own exit (host's share) | Seat cover (to 100) |
|---|---|---|---|---|---|
| 16 | 1 | 2,665 | 3,123 | 2,755 | 3,200 |
| 16 | 5 | 5,565 | 7,640 | 5,655 | 7,700 |
| 32 | 1 | 2,837 | 3,295 | 2,927 | 3,300 |
| 32 | 5 | 5,995 | 8,070 | 6,085 | 8,100 |
| 64 | 1 | 3,411 | 3,869 | 3,501 | 3,900 |
| 64 | 5 | 7,070 | 9,145 | 7,160 | 9,200 |
| 256 | 1 | 4,157 | 4,615 | 4,247 | 4,700 |
| 256 | 5 | 8,575 | 10,650 | 8,665 | 10,700 |

**So the first round's 3,500 covered a vanished seat but not a stall at 64 members (3,869).** Sized from the model, the up-front price would be **3,300 sat for factories of up to 32 members and 3,900 for 64** (4,700 at 256). At 5 sat/vB the same seat costs 8,100 to 9,200, so the price covers about 40% there; a stall timed into a spike costs far more (194,470 sat at 100 sat/vB, #370).

### 3.4 The seat-price options side by side

**The exposure with free seats** (#370, `GRIEFING-AUDIT.md` 4.1 and 4.3, 16 members): one seat costs the host 5,565 sat silent or 7,310 stalling at 5 sat/vB, and 153,300 or 194,470 (317,980 with four payments withheld) at 100 sat/vB; 64 Sybil seats, one per factory, cost up to 356,160 to 467,840 sat at 5 sat/vB and 12.4 million at 100. The attacker pays nothing but its capital's time.

| Option | What it prices | A seat that never settles a payment pays | Within owner decisions? | Costs |
|---|---|---|---|---|
| (a) Free seats, no seat fee | nothing | 0; the exposure above | yes (decision 7) | griefing is free; only invitation-only lobbies (D-grief-1 M1) bound it |
| (b) Joining fee from the first settled payment (term 64 as today; the designer's fee deducted from a required deposit is the same shape) | every honest member's seat | 0; the exposure above | yes (decision 2, decision 7, Q4) | none for honest members; a non-settling attacker is not priced |
| (c) Up-front non-refundable fee by Lightning before signing, 3,300 / 3,900 | every seat, griefers included, one calm-market exit | the full price | **no: ends free seats (decision 7)** | the member pays before holding anything signed (decision 2's exposure); a newcomer with no coins must pay from another wallet |
| (d) Deposit before signing, kept by the host or burned on abuse | abuse only; honest members get it back | the deposit, if forfeited | **no: a seat minimum before 1.0 (decision 7)** and a new forfeiture rule | who judges abuse, and a host keeping a member's money, need a SAFE rule and lobby pass; the member still pays before signing |

**Recommendation (owner pick 1):** (b) as the 1.0 default, which keeps decision 7, with D-grief-1's invitation-only lobbies so the free-seat exposure is limited to members a host chose; (c) offered as a host option for open lobbies, **only if the owner reverses decision 7 for them**, sized by the table above; (d) left to a SAFE pass. The first round's choice, (c) for every tier as the default, was a reversal of decision 7 that it did not flag (D-lspbiz-17).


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
| small | 1 | $50k | 2,028 | 2,885 | 3,742 | $1.01 | $1.44 | $1.87 |
| small | 1 | $100k | 1,081 | 1,937 | 2,794 | $1.08 | $1.94 | $2.79 |
| small | 1 | $200k | 607 | 1,464 | 2,320 | $1.21 | $2.93 | $4.64 |
| small | 5 | $50k | 2,184 | 3,048 | 3,913 | $1.09 | $1.52 | $1.96 |
| small | 5 | $100k | 1,236 | 2,101 | 2,965 | $1.24 | $2.10 | $2.97 |
| small | 5 | $200k | 762 | 1,627 | 2,491 | $1.52 | $3.25 | $4.98 |
| small | 20 | $50k | 3,061 | 3,933 | 4,805 | $1.53 | $1.97 | $2.40 |
| small | 20 | $100k | 2,114 | 2,985 | 3,857 | $2.11 | $2.99 | $3.86 |
| small | 20 | $200k | 1,640 | 2,512 | 3,384 | $3.28 | $5.02 | $6.77 |
| mid | 1 | $50k | 778 | 1,635 | 2,492 | $0.39 | $0.82 | $1.25 |
| mid | 1 | $100k | 456 | 1,312 | 2,169 | $0.46 | $1.31 | $2.17 |
| mid | 1 | $200k | 294 | 1,151 | 2,008 | $0.59 | $2.30 | $4.02 |
| mid | 5 | $50k | 930 | 1,795 | 2,659 | $0.47 | $0.90 | $1.33 |
| mid | 5 | $100k | 608 | 1,472 | 2,337 | $0.61 | $1.47 | $2.34 |
| mid | 5 | $200k | 447 | 1,311 | 2,175 | $0.89 | $2.62 | $4.35 |
| mid | 20 | $50k | 1,667 | 2,538 | 3,409 | $0.83 | $1.27 | $1.70 |
| mid | 20 | $100k | 1,345 | 2,215 | 3,086 | $1.34 | $2.22 | $3.09 |
| mid | 20 | $200k | 1,183 | 2,054 | 2,925 | $2.37 | $4.11 | $5.85 |
| large | 1 | $50k | 785 | 1,643 | 2,501 | $0.39 | $0.82 | $1.25 |
| large | 1 | $100k | 463 | 1,320 | 2,178 | $0.46 | $1.32 | $2.18 |
| large | 1 | $200k | 302 | 1,159 | 2,017 | $0.60 | $2.32 | $4.03 |
| large | 5 | $50k | 944 | 1,810 | 2,675 | $0.47 | $0.90 | $1.34 |
| large | 5 | $100k | 621 | 1,487 | 2,353 | $0.62 | $1.49 | $2.35 |
| large | 5 | $200k | 460 | 1,326 | 2,191 | $0.92 | $2.65 | $4.38 |
| large | 20 | $50k | 1,734 | 2,607 | 3,480 | $0.87 | $1.30 | $1.74 |
| large | 20 | $100k | 1,412 | 2,284 | 3,157 | $1.41 | $2.28 | $3.16 |
| large | 20 | $200k | 1,251 | 2,123 | 2,996 | $2.50 | $4.25 | $5.99 |

### 4.3 Less routing income, and against a plain-channel LSP

| Tier | Yield 0%: break even | 10% | 20% | Yield 4%: break even | 10% | 20% | Plain-channel LSP, same users: break even | 10%, 4% yield | Plain, if every straggler vanished: break even |
|---|---|---|---|---|---|---|---|---|---|
| small | 1,236 | 2,101 | 2,965 | 912 | 1,776 | 2,641 | 1,125 | 1,620 | 1,160 |
| mid | 608 | 1,472 | 2,337 | 283 | 1,148 | 2,012 | 491 | 986 | 525 |
| large | 621 | 1,487 | 2,353 | 297 | 1,162 | 2,028 | 491 | 986 | 525 |

- The plain-channel LSP schedules its closes in the tier's cheap hours, as the factory host does, and force-closes only its vanished users (1% a month); late users cost it nothing (2.1).
- **The SuperScalar premium is about 117 sat a member a month at break-even for a mid host** (608 against 491 at 5 sat/vB; 111 for small, 130 for large). At a 10% return with a 4% yield it is about 160 sat. If every straggler vanished, the premium would be about 83 (608 against 525).
- **A 4% routing and sales yield** on the room cuts the charge by 325 sat a month. A mid host then breaks even with a 283-sat charge. Whether that yield already includes the members' own send fees (3.1) is open (D-lspbiz-16).

### 4.4 The smallest sensible channel per tier

The smallest `channel_sat` at which the tier's break-even charge a year is at most 2% or 5% of the channel (#367 D-hostecon-7's basis, with fixed costs added):

| Tier | f = 1: 2% | 5% | f = 5: 2% | 5% | f = 20: 2% | 5% |
|---|---|---|---|---|---|---|
| small | 658,000 | 263,000 | 752,000 | 301,000 | 1,286,000 | 515,000 |
| mid | 278,000 | 111,000 | 370,000 | 148,000 | 818,000 | 328,000 |
| large | 282,000 | 113,000 | 378,000 | 152,000 | 859,000 | 344,000 |

The small host needs larger channels for the same share because its fixed costs are spread over 32 members. **For mid and large hosts, about 150,000 sat keeps the break-even charge under 5% a year at 5 sat/vB, and about 370,000 under 2%.** At 20 sat/vB, 330,000 to 345,000 for 5%.

### 4.5 The mid host by channel size

| channel_sat | Break even | share a year | 10% on capital | share a year | 10%, 4% yield | share a year |
|---|---|---|---|---|---|---|
| 50,000 | 608 | 14.8% | 1,048 | 25.5% | 888 | 21.6% |
| 100,000 | 608 | 7.4% | 1,472 | 17.9% | 1,148 | 14.0% |
| 250,000 | 608 | 3.0% | 2,744 | 13.4% | 1,927 | 9.4% |
| 500,000 | 608 | 1.5% | 4,864 | 11.8% | 3,225 | 7.8% |
| 1,000,000 | 608 | 0.7% | 9,105 | 11.1% | 5,821 | 7.1% |

The break-even charge is the same 608 sat a month at every channel size, since what the host spends does not depend on the channel. So it is a falling share of the channel. A return on capital grows with the channel.

### 4.6 The owner's Q4 alone: is a monthly fee needed?

Q4 (`ux/decisions.md` section 15, 2026-11-12: "fees in 1.0.0 are a per-payment fee plus an optional flat joining fee") with the Everyday preset's ceilings (Q3): a 2,000-sat joining fee over a 12-month stay and the member's sends at 1 sat + 2,500 ppm, so about 369 sat a member a month. The yield is on the room, from routing and sales other than the members' own send fees (D-lspbiz-16), at 5 sat/vB and $100k:

| Tier | channel_sat | Q4 collects a month | Break even, no yield | 2% yield | 4% yield | Q4 breaks even from a yield of | Up to f, at 4% yield |
|---|---|---|---|---|---|---|---|
| small | 100,000 | 369 | 1,236 | 1,074 | 912 | 10.7% | 0 |
| small | 250,000 | 369 | 1,236 | 827 | 419 | 4.2% | 4 |
| mid | 100,000 | 369 | 608 | 446 | 283 | 2.9% | 6 |
| mid | 250,000 | 369 | 608 | 199 | -210 | 1.2% | 16.5 |
| large | 100,000 | 369 | 621 | 459 | 297 | 3.1% | 5.5 |
| large | 250,000 | 369 | 621 | 212 | -196 | 1.2% | 15.5 |

- **Mid and large hosts: Q4 alone breaks even at #367's central 4% yield** (283 / 297 needed on 100,000-sat channels), and on 250,000-sat channels from a 1.2% yield; at 4% there it still breaks even up to about 16 sat/vB.
- **Small hosts: Q4 alone does not break even** short of a 10.7% yield on 100,000 sat (4.2% on 250,000). Their fixed costs need a fixed charge.
- **No tier breaks even on Q4 with no yield.** Yields are unmeasured (5), and part of #367's yield may be the members' own send fees, counted here already (D-lspbiz-16).
- **So a monthly fee is required only for small hosts, or where the room earns little beyond the members' sends.** For mid and large hosts it is a choice between a fixed charge (steady, paid by idle members too) and usage-based fees (paid by active members, zero for idle ones). That is why this note proposes it as a term the host may set, 0 allowed, rather than a fee every host must charge (D-lspbiz-7).

### 4.7 Recommended defaults for 1.0's terms

| Tier | Joining fee (term 64) | Monthly fee at renewal | Charged a month, no routing | with routing at 1 sat + 2,500 ppm | Break even | 10% on capital | 20% on capital | Breaks even up to f, no routing | with routing | No routing, 24-month stay |
|---|---|---|---|---|---|---|---|---|---|---|
| small | 2,000 | 1,100 | 1,267 | 1,469 | 1,236 | 2,101 | 2,965 | 5 | 8 | 1,183 |
| mid | 2,000 | 500 | 667 | 869 | 608 | 1,472 | 2,337 | 5.5 | 10 | 583 |
| large | 2,000 | 500 | 667 | 869 | 621 | 1,487 | 2,353 | 5.5 | 9 | 583 |

**Recommended** [A, D-lspbiz-6, -7, -8]:
- `joining_fee_sat` (term 64): **2,000 sat, taken from the member's first settled payment** (term 64 as today; the Everyday ceiling, Q3). This keeps owner decision 7: seats stay free, and a seat that never settles a payment pays nothing. That leaves the free-seat exposure of 3.4, which D-grief-1's invitation-only lobbies bound until the owner decides how to price a seat (owner pick 1, D-lspbiz-17). If the owner allows an up-front price, it should be the seat cover of 3.3 (3,300 at up to 32 members, 3,900 at 64), not one figure for every size.
- Routing (terms 66 / 68): up to 1 sat + 2,500 ppm, the Everyday ceiling, as a signed quote (OD-15).
- **A monthly fee at each renewal: 1,100 / 500 / 500 sat** for small / mid / large, about $0.50 to $1.10 at $100k, so that each tier breaks even with no routing income and no yield. It needs a new term, the owner's decision (D-lspbiz-7); this note takes no term number. A host may set it to 0: a mid or large host on 250,000-sat channels whose room earns 1.2% a year or more then runs Q4 alone (4.6). Waived for members with nothing to carry; a member with nothing is let go cooperatively at the renewal rather than forced.
- **Length of stay:** the joining fee is spread over 12 months. Over 24 months it is 83 a month and the defaults fall just below break-even (1,183 / 583 / 583, last column); routing restores the margin. Members who never receive pay no joining fee, which lowers it further.
- `channel_sat`: keep 100,000 as the smallest. **The default for mid and large hosts is 250,000** (break-even 3.0% a year of the channel), D-lspbiz-8. #367 round 3 reaches a nearby figure from the other side: about **205,000 sat** is the smallest starter channel that keeps both the host's overhead and the member's under 2% a year at 5 sat/vB and $100k (its section 4, D-hostecon-11). 250,000 is above it and also covers this note's fixed costs.
- **Factory life:** keep 30 + 3 days (the designer's suggestion [S 1143/1]) until signet measures stragglers. 60 + 3 days lowers the month by 14% to 32% (1.3), depending on how stragglers grow with the life.
- **Fee levels:** at $100k, the joining and monthly fees alone break even up to 5 / 5.5 / 5.5 sat/vB (small / mid / large); with routing at the ceiling, up to 8 / 10 / 9 (table above, `max_fee_level`). In a sustained 20 sat/vB market a mid host needs 1,345 sat a month, and the monthly fee should follow the market, as the designer's "flatter onchain fee" suggests. **A fee-indexed monthly fee** (a formula and a ceiling fixed at signing, `ux/decisions.md` 2, "tied to on-chain prices") is the option to study (D-lspbiz-6).

These break even with no routing income. **A 10% return on capital needs about 600 to 630 sat a month more than these charges with routing (603 to 632), from sales, public routing or larger channels.** That return is the room's own return, which any LSP must earn, not a SuperScalar cost.

## 5. Verdict

- **Feasible, for whom:** mid and large hosts, roughly 1,000 members and up, that charge about 600 to 900 sat a member a month in all at 5 sat/vB (the defaults: 667 from the joining and monthly fees, 869 with routing), with channels of 150,000 to 250,000 sat or more, in fee markets up to about 5 to 10 sat/vB at today's prices. With 250,000-sat channels and a room yield of 1.2% a year or more, the owner's Q4 alone (joining and per-payment fees) is enough. A 10% return on capital needs about $1.50 a member a month. That charge is **above** what Phoenix users pay now for liquidity plus sends, by 1.5 to 1.7 times (2.3). A small host is viable only with a monthly fee near 1,100 sat to cover its fixed costs. That is the small host's problem, not SuperScalar's.
- **Against a plain channel:** about 1.9 times the on-chain spend at a 30-day life when half the stragglers are late rather than gone, 1.3 to 1.5 times at 90 days; 110 to 130 sat a member a month at break-even. The factory buys an exit without the LSP's cooperation, no per-user transaction at join, and capital back on a schedule (2.2).
- **Not feasible:** a free service on 50,000 to 100,000-sat channels (any LSP); a sustained 20 sat/vB market with stragglers at 5% a renewal (2,166 sat a month on 100,000 sat, 26% a year); a fee model with only an exit fee; a one-factory host without a monthly fee.
- **The biggest levers:**
  1. channel size;
  2. stragglers and stalls (renewal attendance: late members are a factory-only cost; I-2's grace);
  3. a recurring fee, or the room's yield;
  4. factory life;
  5. fee level.

  Not levers: factory size beyond 16, R within 2 to 5, cheap hours below R.
- **What we cannot know until signet and mainnet measure it:**
  - straggler, stall, own-exit and departure rates, and how many stragglers are late rather than gone;
  - whether stragglers grow with the factory's life;
  - whether members accept and renew with a monthly fee;
  - balances (how many seats carry nothing);
  - routing and sales yields;
  - the real fixed costs.

  The host-side counters #367 9 lists are the way to measure them.
- **What would make it fail:**
  - stragglers well above 2% a renewal, especially if the fee charged makes them;
  - a sustained high-fee market while the monthly fee is fixed;
  - no recurring fee allowed where yields are low, or for small hosts;
  - open lobbies with free seats meeting a Sybil griefer (3.4): up to 468,000 sat for 64 seats at 5 sat/vB and 12.4 million at 100, for nothing; invitation-only lobbies or a seat price answer it (D-lspbiz-17);
  - channels held at 100,000 or below;
  - a plain-channel competitor charging only a JIT fee, at 1 sat/vB where the factory costs 2.9 to 3.0 times as much on chain, if members do not value the exit that needs no cooperation from the LSP.

### 5.1 The owner's three picks

1. **How a seat is priced (D-lspbiz-17 [CRITICAL]; a proposed reversal of owner decision 7 if (c) or (d)).** Options, side by side in 3.4: (a) free seats with no fee: prices nothing, exposure up to 7,310 sat a seat at 5 sat/vB and 194,470 at 100; (b) the joining fee from the first settled payment (term 64 as today, owner-approved): honest members pay, a non-settling attacker pays nothing; (c) an up-front non-refundable fee before signing, 3,300 / 3,900 by factory size: prices every seat, ends free seats, makes the member pay before signing and a coinless newcomer pay from elsewhere; (d) a deposit kept or burned on abuse: prices abuse only, needs a forfeiture rule (SAFE) and still a payment before signing. **Recommendation: (b) as the 1.0 default with invitation-only lobbies (D-grief-1 M1); (c) as a host option for open lobbies only if the owner reverses decision 7 for them; (d) to a SAFE pass.**
2. **A recurring monthly fee (D-lspbiz-7 [DEVIATION] from Q4).** Options: (a) Q4 alone; (b) a monthly fee every host must charge; (c) a monthly fee term the host may set, 0 allowed; (d) a fee on payments received instead. Q4 alone breaks even for mid and large hosts at a 4% yield (from 2.9% to 3.1% on 100,000-sat channels, 1.2% on 250,000), never for the small host and never with no yield. **Recommendation: (c), with presets of 1,100 / 500 / 500 sat that break even with no yield.**
3. **The joining fee's level against the Everyday ceiling (D-lspbiz-6).** Options: (a) 2,000, within Q3; (b) the seat cover by factory size, 3,300 / 3,900, above Q3; (c) fee-indexed. Under pick 1's (b) the fee is revenue only and covers no griefer, so its level need not cover an exit. **Recommendation: (a) 2,000 for the default; (b) only with an up-front fee, which then needs the ceiling raised.**

## 6. Decisions

- `D-lspbiz-1 [OPTIONS] How stragglers' paths are counted — #367 counts each straggler's whole path alone (worst case) and leaves out the extra inputs a cut adds to the next renewal (its 8 item 10) — options: (a) #367's count; (b) shared: each tree transaction published once if any straggler is under it (independent members), plus a 58-vB input at the next renewal for every published output not cut further — choice: (b) as the central case, (a) shown beside it; they differ by under 10% at 16 to 64 members (the inputs add about as much as sharing saves). Only stragglers' cuts add renewal inputs here: stalls and own exits also publish paths and cut the tree, but their extra inputs are not counted and they do not share nodes with stragglers; a small understatement — revisit with the renewal's real cut rules and measured stragglers.`
- `D-lspbiz-2 [UNCLEAR] Stragglers and departures over the factory's life — #367 4.2 keeps 2% stragglers and one month's departures per renewal at 60 days; a vanished member makes the stragglers per renewal grow with the life, a late member (offline that day and its grace windows) does not; departures are a monthly rate — options: per renewal; per month; both — choice: departures scale with the life (each renewal carries life/30 months of them); stragglers both ways (1.3), and split into vanished (monthly) and late (per renewal) where lives are compared with plain channels (2.2). How members leave is kept fixed across lives except one row (1.3) that doubles own exits at 90 days, since a member who wants out between renewals may leave alone — revisit with signet counts.`
- `D-lspbiz-3 [OPTIONS] The plain-channel comparison — options: compare prices; compare the LSP's own on-chain spend with the same users — choice: the same users, the LSP opening and paying as opener (BOLT 3), losing both anchors on a forced close except the one its child spends, commitments at the same R, the same cheap hours as the factory host on both sides (2.2 and the break-evens of 4.3); stragglers split [A]: #367's 2% a renewal is 1% a month who vanish (force-closed by both) and 1% a renewal who are late but return (forced by the factory only; a plain channel's offline user costs nothing), with all-vanished and 2%-vanished-plus-1%-late shown beside it; sizes estimated (open 153 vB, close 170, splice 139 [U]); prices compared apart (2.3) — revisit with signet counts of late against vanished members, or a public LSP's cost data.`
- `D-lspbiz-4 [OPTIONS] Host tiers — options: as the brief (small 1 factory, 16-64 members; mid 10-50 factories; large 100+, thousands of members) — choice: small 1 × 32 at $30 a month fixed, mid 30 × 32 at $300, large 150 × 64 at $3,000; nightly scheduling for mid and large; fixed costs assumed — revisit with real operators' costs.`
- `D-lspbiz-5 [OPTIONS] Return on capital — options: on the overhead lock only; on the whole lock (room included) — choice: the whole lock plus a month's spend as float, over the life with LH-1's longer life, since the owner asked for a return on capital and the room is capital; break-even carries no cost of capital (#367's 5% items left out, so capital is charged once) — revisit with the owner.`
- `D-lspbiz-6 [OPTIONS] Default charges and the joining fee's level (owner pick 3) — Q3's Everyday preset caps the joining fee at 2,000 — options: (a) 2,000 within Q3; (b) the seat cover by factory size, 3,300 at up to 32 members and 3,900 at 64 (3.3), above Q3; (c) fee-indexed; and per tier or one set for all — choice: joining 2,000 from the first settled payment for every tier, monthly 1,100 / 500 / 500 sat (they break even without routing or yield at 5 sat/vB and $100k, checked by the model), routing up to 1 sat + 2,500 ppm on top; (b) only with an up-front fee (D-lspbiz-17), which then needs the ceiling raised; a fee-indexed monthly fee (a formula with a ceiling fixed at signing) to study for high-fee markets — revisit with signet and the owner.`
- `D-lspbiz-7 [DEVIATION] A recurring monthly fee at each renewal (owner pick 2) — the designer: a monthly maintenance fee paid by moving, "the amortized cost of managing the UTXOs and liquidity" (1242/2:92-96, 1143/1); owner Q4 (2026-11-12): per-payment fee plus an optional joining fee in 1.0.0; register row 149: cadence pending — options: (a) keep Q4 alone; (b) a monthly fee every host must charge; (c) a monthly fee as a new term the host may set, 0 allowed, taken at renewal from the carried balance, waived for members with nothing to carry; (d) fold it into a fee on payments received — choice: (c) recommended. Tested against Q4 (4.6): Q4 alone (369 sat a month) breaks even for mid and large hosts at #367's 4% yield, from 2.9% to 3.1% on 100,000-sat channels and 1.2% on 250,000; it never does for the small host (10.7% / 4.2% needed) nor for any tier with no yield. So the fee is required only for small hosts or low yields, and otherwise a choice between fixed and usage-based charges; presets 1,100 / 500 / 500 break even with no yield; no term number taken here — revisit: owner decision, then a SAFE terms pass.`
- `D-lspbiz-8 [OPTIONS] channel_sat default and a fee on payments received — options: keep 100,000; 250,000 for mid and large hosts; a fee on received payments under terms 66/68 — choice: 100,000 kept as the smallest, 250,000 as the mid and large default (break-even 3.0% a year; #367 round 3's smallest starter channel for 2% on both sides is about 205,000); the received-payment fee named for a SAFE terms pass — revisit with balances measured on signet.`
- `D-lspbiz-9 [OPTIONS] Members with nothing at renewal — a free seat (owner decision 7) that does not renew becomes a straggler and costs a forced exit (5,565 sat at 5 sat/vB) — options: carry it free; let it go cooperatively at the renewal when it is online; force it at the end — choice: let it go cooperatively when it has nothing and pays nothing, and waive the monthly fee for it while it stays. This departs from the designer's waiver, which is for large balances ("if the account has a large enough amount consistently over the past month", 1242/2:102-104): a large balance is liquidity the host keeps, a member with nothing cannot pay and would straggle; a host may offer both — revisit with the renewal flow (LADDERING-DESIGN 7).`
- `D-lspbiz-10 [UNCLEAR] Exit fees — position: a fee on a cooperative departure is capped by the member's own unilateral cost (685 sat at 5 sat/vB) and cannot reach stragglers or stalls, the costliest exits; charging a straggler would change the host's commitment (exit.md 3.1a) — options: no exit fee; a small cooperative-departure fee; a rule change — choice: no exit fee as a funding source; at most a small departure fee — revisit only if measured stragglers are high and a SAFE pass looks at it.`
- `D-lspbiz-11 [UNCLEAR] Cheap hours and R — #368 D-feetime-3 saves about 16% (nightly) of fees; prepaid fees at R are spent whatever the hour — options: count the saving on the whole fee; on the part above R and the sweep — choice: the part above R and the sweeps (#367 round 3's nightly lever), so nothing at 1 sat/vB, about 1% at 5 and 12% to 20% at 20 — revisit if R is set below the usual market.`
- `D-lspbiz-12 [OPTIONS] Lost anchors — about 50 sat a member a month (16%) at 5 sat/vB are 240- and 330-sat anchor outputs no child spends — options: keep; zero-value anchors on tree and renewal transactions (a transaction-building change: nSequence 1 and C8 apply) — choice: named for a SAFE pass, no change here — revisit with the transaction version review before mainnet.`
- `D-lspbiz-13 [UNCLEAR] Ark — Second publishes refresh prices (free in a VTXO's last two days, up to 0.5% before), Arkade none; no operator cost is public — options: estimate it; leave it qualitative — choice: qualitative, prices shown — revisit if an operator publishes costs.`
- `D-lspbiz-14 [UNCLEAR] Shapes above 64 members — T1's table stops at 64 — options: [4, 4, 4, 3] (ours) for 256; wider nodes — choice: [4, 4, 4, 3], with [16, 16, 3] shown — revisit with big-factory work (#367 D-hostecon-12).`
- `D-lspbiz-15 [UNCLEAR] Published prices — Breez's figure (0.4%) is from a page now gone, the splice size is second-hand, LSPS2's parameters are an example and CLN's lease figures are defaults — options: drop them; show them marked — choice: shown, marked [U] or by kind — revisit when checked.`

- `D-lspbiz-16 [UNCLEAR] Routing income counted twice? — #367's 1% / 4% / 10% yield on the room covers routing, receiving fees and sales together; this note also counts the members' send fees (3.1) apart — options: treat the yield as income other than members' send fees; fold send fees into the yield — choice: the defaults (4.6) are set to break even without either, and the tables keep the two apart — revisit when hosts report income.`

- `D-lspbiz-17 [CRITICAL] How a seat is priced: a proposed reversal of owner decision 7 (owner pick 1) — owner decision 7 (refdocs/owner-decisions-2026-12.md, accepted 2026-12-03, item 7): "seats stay free in 1.0; hosts may later set a fee or minimum"; Q4 makes the joining fee optional; term 64 takes it from the first payment received (decision 2). The first round of this note made an up-front 3,500-sat fee the default for every tier without flagging that it ends free seats. The griefing audit (#370, D-grief-1) finds free seats make the costliest member attacks free: per seat 5,565 sat silent or 7,310 stalling at 5 sat/vB, 194,470 (317,980 with four payments) at 100; 64 Sybil seats up to 467,840 at 5 sat/vB and 12.4 million at 100 — options (3.4): (a) free seats, no fee: prices nothing; (b) the joining fee from the first settled payment (term 64 as today; the designer's "initial fee deducted from the initial deposit", 1242/2:504-506, is the same shape): honest members pay, a non-settling attacker pays nothing; (c) an up-front non-refundable fee by Lightning before signing, at the seat cover (3,300 at up to 32 members, 3,900 at 64; a calm-market stall at 64 costs 3,869): prices every seat but ends free seats, makes the member pay before holding anything signed (decision 2's exposure) and a coinless newcomer pay from another wallet; (d) a deposit kept or burned on abuse: prices abuse only, needs a forfeiture rule and still a payment before signing; a refundable deposit with nothing deducted prices nothing — choice: (b) as the 1.0 default, keeping decision 7, with D-grief-1's invitation-only lobbies bounding the exposure; (c) as a host option for open lobbies only if the owner reverses decision 7 for them; (d) to a SAFE pass — revisit: owner decision, with HO-5 and the griefing audit's lobby pass.`

## 7. Reproducing

- `python3 -I tools/lspbiz/model.py` prints every table here (headings A to Q); `--check` runs the self-checks; `--channel`, `--straggle` and `--ownexit` change #367's inputs. No network, no data files, standard library only.
- It imports `tools/hostecon/model.py` (#367, cherry-picked onto this branch with #367's commits). If #367 changes a formula, this note's tables change with it, and CTest `lspbiz_model` fails until both documents are updated.
