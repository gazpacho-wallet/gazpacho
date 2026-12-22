# Host cover for 1.0: sizing, theft by members, the designer, build cost

Study, 2026-12-22, job `cover10`. **SAFE lane, documents only.** It changes no spec, code or test. It adds one read-only model, `tools/cover10/model.py`. Its subject is a rule-changing proposal on claims, signing and transaction building, so it is for review and the owner. **Nothing here is adopted.** Every choice is a D-cover10 row (section 7).

Built on tentative owner decisions (2026-12-07) and the owner's framing of 2026-12-21; to be compared with the owner's final answers.

**The owner's question (2026-12-21):** "Should we ship LSP full cover for 1.0, sized to cover up to 2023-level spikes? Critics will say small coffee payers with no bitcoin can be robbed by any thieving LSP, so the trustless claim is hollow. Did the original designer ever talk about full LSP cover? Can a user steal the cover amount if they received 0 sats? Dig into it all."

**Built on:**
- `CLAIM-FUTURE.md` (#356, merged): Proposal B2. The allowance F sits inside the payment output on the host's commitment. The host pre-signs 2-of-2 rungs. F pays only fees, and the rest is refunded to the host.
- `CLAIM-SAFETY.md` (#310): the ladder, p_min, C2 and the drop.
- `CLAIM-WAYOUT.md` (#347, open): backing, the coin, strict mode.
- `NO-REFUSALS.md` (#359, open, `b4812289`): the gates G1 to G5, the ceiling per incident (2.5b) and D-norefuse-14 and -22.
- `LH1-STUDY.md` (#360, open): the late leaf, the designer's burn applied to `to_local`.
- `HOST-ECONOMICS.md` (#367, open): the break-even and the forced-exit cost.
- `FEE-TIMING.md` (#368, open): the four zones, the levels by year and the monitor.
- `spec/channel.md` 4.3, 4.5, 4.6, 5.1, 5.2 and 7.3.
- The designer's posts, read raw this day (section 1).

**Marks.** **[S]** the designer's words, quoted exactly from `delvingbitcoin.org/raw/<topic>`, cited topic/post:line with line 1 the post's first line (the convention of `KNOWLEDGE-BASE.md` 10). **[C]** spec or merged note. **[B]** an open branch's note, with its PR. **[M]** measured here from public fee history (`model.py`, inputs named in section 9). **[R]** our reasoning or arithmetic. **[E]** an estimate. **[A]** an assumption. **[U]** not checked first-hand. **[P]** proposed here.

---

## 0. The answer

**Recommendation: do not ship B2 ("full cover") in 1.0.** Ship instead a much smaller change that gives the property the critics care about. Call it **N, the no-retain timeout**: for incoming payments below the floor line, the host's own timeout transaction destroys the payment (an `OP_RETURN` output carrying its value) instead of returning it to the host. The member co-signs that transaction today (CN-12), so the member can require this. **A host then cannot keep a small payment it withheld, in any fee market.** No host capital is locked, no miner can collect anything, and it is about one pull request [E]. Keep B2 as a possible later host term, not a 1.0 item.

**Why not B2 for 1.0, in numbers** [M, R; `model.py` sections A to D, H]:
- **The size.** Covering the 2019–2023 peak (the 2023-05 stretch, a 72-block level of 435 sat/vB) needs **F = 75,105 sat per channel** ($38 / $75 / $150 at BTC $50k / $100k / $200k). That is **75% of `channel_sat`**.
  - Other sizes: matching the 50,000 floor needs 55,950. The 2024 halving (506) needs 87,672. All history (932) needs 163,074, more than the channel itself.
  - The host must hold F free in every channel, or the cover lapses as soon as the member has received about 25,000 sat.
- **What it buys.** A thieving host could keep a withheld 2,220-sat payment in 72% of 33-day factory lives since 2017 (29% in 2024–2026). A 5,000-sat payment: 49% / 25%. A 20,000-sat payment: 22% / 10%. Under B2 at the 2023 size, all of these fall to 3.4% / 3.0%.
  - **But B2 does not make small payers whole.** In a stretch above the payment's own claim rate the member still receives 660 sat. B2 changes only who gets the rest: miners instead of the host.
- **A 0-sat member cannot take F alone.** The most it can gain by forcing the close is +313 sat, today's figure.
  - **With a mining pool it can:** up to F + 330, which is 75,435 per seat per factory at the 2023 size. Public broadcast pays from a 2.0% hash share. A 2% pool mining privately succeeds 77% of the time in the 72-block window.
  - Sixteen Sybil seats take 1.2 million sat from one 16-member factory. That is 74% of what the factory locks.
  - The bound per seat (A_max + 330) can be disclosed. The total is seats × that per factory life. No member-verifiable cap brings it lower except a smaller A_max (section 3).
- **What it costs the host.** Capital alone is 313 sat per member a month at 5% (626 at 10%). That is 47% to 93% of #367's whole break-even charge (670), before any attack.
- **What it costs to build.** About 6,000 to 9,000 lines in 3 pull requests [E], about half to two-thirds of the release-gates build.
  - It sits on the same files as G2, G3 and G5 (`chan_rungs.c`, the signer's claim rules, the claim blob, the towers), so it queues behind them.
  - It changes restore: a seed alone no longer re-signs a covered claim.
  - Estimated delay to 1.0: 3 to 6 weeks [E].

**Did the designer talk about full LSP cover? No, not for in-flight payments or claims** (section 1).
- He put the host's money at stake against host theft in two ways:
  - the reserve the clients impose on the LSP, "to prevent theft attempts from being free" [S 1242/2:142-146];
  - the inversion's payout of the whole channel at the end date, which he calls the "deposit insurance coverage" [S 1242/2:315-326].
- He placed the cost of exits on the host: "the burden of unilateral close is placed on LSPs" [S 1242/1:46].
- **For small amounts he promised something narrower**, and it is exactly N's property: "If your account balance is below the minimum amount after fees, force closure will not recover any of your funds, but neither will the LSP be able to retain your funds" [S 1242/2:673-676].
- Today's design does not keep that promise for an untrimmed small payment the host withholds into a fee stretch. B2 keeps it up to its size. N keeps it in every market.
- B2 **extends** him: host money funding the member's claim fee is nowhere in his posts. Its enforcement by the client's own checks matches his "enforced by the client app directly, using the funds shared between LSP and client" [S 1242/2:345-348]. [DEVIATION] D-cover10-2.
- N **departs** from one of his assumptions: the LSP's timeout on payments it offered recovers its funds [S 1143/27:9]. [DEVIATION] D-cover10-9.

**Can a member steal under N? No.** Nothing goes to anyone: the host's timeout destroys the payment, and a miner cannot collect an `OP_RETURN` output's value. What is left is **griefing**.
- A member that withholds its fulfil makes the host go on chain (its close, as today) and destroy at most the cap: 49,999 per seat per factory at the 50,000 line.
- An honest host loses the payment when a phone goes silent past the host's deadline in the middle of a payment: about 2.5 to 25 sat per member a month [A].

**The claim this allows (section 6.2):** a host cannot keep any payment you received below the line. Larger payments carry their own claim. What remains is an economic floor, disclosed: one payment per channel, only in a long fee stretch, never to the host below the line.

---

## 1. The designer, on the LSP paying for closes, claims, fees, small payments and cover

All quotes were read raw on 2026-12-22 from `delvingbitcoin.org/raw/1143` and `/raw/1242` (posts by ZmnSCPxj only; 1143/33, 1143/35 and 1242/3 are not his).

### 1.1 What he wrote, by theme

**The goal and the asymmetry.**
- "We must ensure that the LSP cannot steal funds, i.e. it is not sufficient to have one-honest-member security assumption, unless every end-user can be their own single honest member." [S 1143/1:12]
- "We expect that the LSP outright owns more Bitcoin than any single client … the LSP has economies of scale in moving large amounts of Bitcoin onchain" [S 1242/1:39-40].
- "The assumption is that LSPs are more capable of handling the risk inherent in onchain operation (varying feerates) than typical clients, and so the burden of unilateral close is placed on LSPs." [S 1242/1:46]

**The LSP pays for unilateral closes.**
- "What we need is a way to force the LSP to handle unilateral closes and pay for them if the client is so unsatisfied with LSP services that it decides a unilateral close is more palatable." [S 1143/26:9]
- "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds still locked in that part of the sub-tree." [S 1143/26:18]
- "The LSP is thus obligated to publish *and pay for* the unilateral exit of the client." [S 1242/1:393]
- "tree node fees are default-paid by the LSP" [S 1143/13:11].
- "Our goal is that, if the client is unsatisfied with the performance of the LSP, the client can perform a unilateral exit at the expense of the LSP." [S 1143/16:236-238]

**Costs come back to clients.**
- "Obviously, the higher expenses will be passed by the LSP to its client." [S 1143/1:404; the same sentence in 1242/1:919]
- Feerate futures, "passing on the flatter onchain fee … to the clients in the form of a fixed monthly subscription fee" [S 1242/1:42].
- "Like any checking account, there is a monthly account maintenance fee" [S 1242/2:92-93].

**Fees on commitments, and clients with nothing.**
- "the side that holds that commitment transaction is the one whose funds are deducted from for fees of that commitment transaction. Obviously this means that clients with 0 funds in the channel cannot pay for the commitment transaction, but if the client has 0 funds, it does not matter if the client cannot unilaterally close anyway. The extended drawback, however, is that the maximum fee the client can pay is limited by how much money they have in the channel (HTLCs they offerred may be garnished similarly)." [S 1143/21:21]
- "For the LSP side commitment transaction, use a P2A output so that onchain fees are paid exogenously … This allows the LSP to reduce its reserve requirement per channel to only provide security to the client in case the LSP tries to cheat." [S 1143/21:25-26]

**HTLCs the LSP offered to the client** (incoming payments, the case here).
- "For HTLCs offered by the LSP, we have already given the assumption that the LSP is capable of paying for onchain fees to do unilateral closes via exogenous fees. Thus, even though the LSP is only a forwarder, it can enforce the timeout on HTLCs it offered to the client." [S 1143/27:9]
- On a client's outgoing HTLC, "the LSP gains no advantage; either it knows the preimage or not" [S 1143/27:5].

**A reserve the client imposes on the LSP: host money against host theft.**
- "The LSP does not impose channel reserves on the client (i.e. 0% reserve on the client side, but non-0 on the LSP side) because the main purpose of the reserve is to prevent theft attempts from being free" [S 1242/2:142-146].
- "Assuming the LSP does not impose a minimum reserve, but the clients do impose a minimum reserve on the LSP, and the channels start with all funds owned by the LSP, then the LSP always has something to lose at the timeout." [S 1242/1:386]

**Deposit insurance: limited cover by default, the client's own reserve for more.**
- "The account has deposit insurance, which can be either limited coverage (for free, and the default) or unlimited coverage." [S 1242/2:258-259]
- "the limited coverage comes from the 'Inversion of Timeout Defaults' addendum … This total amount (which is the account limit plus a share of liquidity-in-stock) is always greater than the account limit at the start of a new SuperScalar, and ***is*** the deposit insurance coverage." [S 1242/2:315-326]
- "The deposit insurance is ***NOT*** provided by some third-party entity. It is enforced by the client app directly, using the funds shared between LSP and client." [S 1242/2:345-348]
- The unlimited tier's on-chain reserve "***it is protection against the LSP misbehaving***, and thus should really not be handled by the LSP (and thus CANNOT be hidden by the LSP in its monthly maintenance fee --- we cannot trust the LSP to implement it correctly!" [S 1242/2:356-360]
- "FWIW, this only affects larger users; smaller users can live with the default limited deposit insurance coverage" [S 1242/2:373-375].

**Small amounts: the economic floor, and the LSP must not retain.**
- "Onchain operations to enforce closure require a minimum amount. If your account balance is below the minimum amount after fees, force closure will not recover any of your funds, but neither will the LSP be able to retain your funds." [S 1242/2:671-676]
- "even if the user account balance is below this practical minimum, the LSP cannot get that balance in the forced account closure flow, and the balance will instead go to miners." [S 1242/2:1102-1105]
- His incentive framing: "an assurance that the service provider has no incentive to rug their funds until they have accumulated enough to own their own unique UTXO" [S 1143/16:210-212].

**Burns as the answer to a host that would take funds.**
- The old liquidity stock: "The clients can then retaliate by burning the `L` output to miner fees. Thus, the LSP is incentivized to always ensure that the latest version … gets confirmed" [S 1143/13:38].
- The "burn" transaction, "with a single `OP_RETURN` output … its fee is effectively the entire value of the liquidity stock" [S 1143/16:259-265].

### 1.2 What he did not write

- **Nothing on a client's incoming HTLC whose claim it cannot afford.** His only words on LSP-offered HTLCs are about the LSP enforcing its timeout (1143/27:9). His zero-funds remark (1143/21:21) does not consider a client with zero balance and a pending incoming payment. [UNCLEAR] D-cover10-3.
- **Nothing on the LSP funding a client's claim fee, a "full cover", or insurance of in-flight payments.** His cover is the end-date payout (limited) plus the client's own on-chain reserve (unlimited). The LSP's money at stake against theft is the reserve clients impose and the inversion's payout.
- **No sizing to fee history.** His "limited coverage" is a fixed amount set at the start of a factory (1242/2:278-281).

### 1.3 B2 and N against him

| Point | His words | B2 | N |
|---|---|---|---|
| The LSP pays for closes | 1242/1:46, 1143/26:9, :18 | **Extends**: the host also pays part of the member's claim fee, which he never assigns to anyone | **Matches**: no change to who pays; the host's close as today |
| Client-imposed host money against theft | 1242/2:142-146, 1242/1:386 | **Same family**: host money at stake so withholding is not free; F is at stake only while a small payment is pending | **Same family**, at no capital: the host's timeout value is at stake, and only the host's own timeout spends it |
| Cover limited by default | 1242/2:258-259, :373-375 | **Extends**: cover sized to fee history, not a fixed coverage | Not cover: denies the host, does not pay the member |
| Enforced by the client app, not trusted to the LSP | 1242/2:345-348, :356-360 | **Matches in letter**: the member refuses to co-sign a state without F and the host's rung signatures | **Matches**: the member signs only the destroying timeout |
| "neither will the LSP be able to retain your funds" | 1242/2:673-676, :1102-1105 | **Meets it up to r_c**, not above | **Meets it in every market**, below the cap |
| The LSP's timeout on HTLCs it offered | 1143/27:9 | Unchanged (it returns p + F) | **Departs**: it destroys p below the cap. The LSP still enforces the timeout, but no longer recovers the value. [DEVIATION] D-cover10-9 |
| Costs passed to clients | 1143/1, 1242/1:42, 1242/2:92-93 | The seat fee must carry capital and the miner exposure (section 2.5) | The joining fee carries a bounded griefing cost (section 5.6) |

---

## 2. Sizing options for 1.0

### 2.1 The options and F

**The rule.** F(p) = ⌈177 × r_c⌉ − (p − 330), and 0 where the payment's own plain ladder already reaches r_c [C: `CLAIM-FUTURE.md` 3.1; R].
- The covered top rung is 177 vB: 152 plus the 2-of-2 leaf's 25 [E].
- A covered payment of p can be kept by the host only in a stretch above r_c held for D/2 = 72 blocks.
- The host's liquidity per channel is F at `htlc_min` (2,220), since S = 1 slot.

**Which level is "2023-level"** [M, `model.py` G]: the highest 72-block level by year was

| Year | 2017 | 2018 | 2019 | 2020 | 2021 | 2022 | 2023 | 2024 (72-block) | 2025 | 2026 |
|---|---|---|---|---|---|---|---|---|---|---|
| Highest L72 (sat/vB) | 932 | 458 | 163 | 226 | 244 | 27 | 435 | 506 | 11 | 6 |

"Through 2023" read literally includes 2017's 932, which is the all-history option. This note reads it as **the 2019–2023 peak, 435**, the 2023-05 stretch. 2018's 458 is close above it. [UNCLEAR] D-cover10-1.

**The options** [R, `model.py` A]:

| Option | r_c (sat/vB) | Same top rate as a payment of | **F at 2,220 = the host's liquidity per channel** | USD at $50k / $100k / $200k | F at 5,000 / 20,000 / 49,999 | F / `channel_sat` |
|---|---|---|---|---|---|---|
| **S50** match the 50,000 floor | 326.8 | 50,000 | **55,950** | $28 / $56 / $112 | 53,170 / 38,170 / 8,171 | 56% |
| **S23** 2019–2023 peak | 435 | 66,450 (≈ the 67,000 floor, D-norefuse-22) | **75,105** | $38 / $75 / $150 | 72,325 / 57,325 / 27,326 | 75% |
| **S24** 2024 halving | 506 | 77,242 (≈ the 78,000 row) | **87,672** | $44 / $88 / $175 | 84,892 / 69,892 / 39,893 | 88% |
| **SALL** all history | 932 | 141,994 | **163,074** | $82 / $163 / $326 | 160,294 / 145,294 / 115,295 | 163% |

- 49,999 needs some F even under S50, because the covered rung is 25 vB larger than the plain one.
- **1,000 sat is trimmed** (below `htlc_min`): it has no output, so no allowance can attach to it (D-claimfuture-9).
  - On a confirmed host commitment its amount is fee in every market [C: `channel.md` 4.5], so **the host never keeps a trimmed payment**; the member loses it only if the host's commitment confirms while it is pending.
  - Untrimmed, it would need F = 57,170 to 164,294.

### 2.2 The four zones for small payments, by year

The member pays today's plain rung under every option, so the first three zones are unchanged. B2 moves only the last zone, where the host keeps the payment, from above the payment's own top rate to above max(own top, r_c).

The table shows shares of 72-block windows. Columns: today's three burn zones, then "kept" today and under each option. N keeps 0 in every row for payments below its cap [M, `model.py` G2]. Full tables per year are in the model's output.

**5,000 sat** (L 15.4, 4L/3 20.5, 2L 30.7):

| Year | Below L | L to 4L/3 | 4L/3 to 2L | **Kept today** | Kept: S50 / S23 / S24 / SALL |
|---|---|---|---|---|---|
| 2017 | 0% | 0% | 0% | **100%** | 5.93% / 2.53% / 1.46% / 0 |
| 2018 | 72.74% | 7.76% | 3.48% | **16.02%** | 3.41% / 0.33% / 0 / 0 |
| 2019 | 44.16% | 13.75% | 13.09% | **29.00%** | 0 / 0 / 0 / 0 |
| 2020 | 28.28% | 9.69% | 11.68% | **50.35%** | 0 |
| 2021 | 51.35% | 2.65% | 6.30% | **39.71%** | 0 |
| 2022 | 92.38% | 7.26% | 0.36% | **0** | 0 |
| 2023 | 50.17% | 13.74% | 8.80% | **27.30%** | 0.58% / 0 / 0 / 0 |
| 2024 (72-block) | 61.48% | 10.97% | 11.07% | **16.48%** | 0.13% / 0.11% / 0 / 0 |
| 2025–2026 | 100% | 0 | 0 | **0** | 0 |
| 2017–2026 | 59.28% | 6.38% | 5.66% | **28.69%** | 1.04% / 0.31% / 0.16% / 0 |

**1,000 sat** (if untrimmed; L 2.2, 2L 4.4): kept today in 75% to 100% of windows in every year to 2024, and in 1.04% in 2025–2026. Under any option it is kept as rarely as 5,000 under that option. Trimmed, as it is, it is never kept, only lost to fees.

**20,000 sat** (L 64.7, 4L/3 86.3, 2L 129.4), kept today:

| | 2017 | 2018 | 2019 | 2020 | 2021 | 2022 | 2023 | 2024 | 2025–26 | 2017–26 |
|---|---|---|---|---|---|---|---|---|---|---|
| Kept today | 51.71% | 6.92% | 0.66% | 2.23% | 2.26% | 0 | 5.69% | 0.98% | 0 | 7.31% |

In the 4L/3-to-2L zone, the member gets little or nothing and the host gains nothing: 0 to 30.40% of windows by year.

**49,999 sat** (L 163.4, 4L/3 217.8, 2L 326.8), kept today: 2017 5.93%, 2018 3.41%, 2023 0.58%, 2024 0.13%, else 0; 2017–2026 1.04%. Under S23: 2.53%, 0.33%, 0, 0.11%; 2017–2026 0.31%.

**Reading it.** By window, B2 at S23 removes almost all of the host's opportunity after 2018 (only 2024's halving week is left, 0.11%). In 2025–2026 there was nothing to remove for payments of 5,000 and up: no 72-block level above 11 sat/vB. **The burn zones are untouched**: a 5,000-sat payment in 2020 was in the "75% to all burned" zones 21% of the time with or without B2.

### 2.3 Per factory life: the host picks the moment

A host that withholds one released payment can wait for a stretch until E (`CLAIM-SAFETY.md` 1.4, 4.2). So the fair measure is the share of 33-day lives (30 + 3 days, one starting each day) containing a 72-block stretch above the kept level [M, `model.py` H]:

| Payment | Today, 2017–2026 / 2024–2026 | Today at D = 288 | B2 S50 | **B2 S23** | B2 S24 | B2 SALL | **N (below its cap)** |
|---|---|---|---|---|---|---|---|
| 2,220 | **72.28% / 29.15%** | 69.92% / 25.94% | 7.52% / 6.13% | **3.37% / 3.02%** | 2.82% / 0 | 0 / 0 | **0 / 0** |
| 5,000 | **48.82% / 25.19%** | 46.86% / 17.92% | 7.52% / 6.13% | **3.37% / 3.02%** | 2.82% / 0 | 0 / 0 | **0 / 0** |
| 20,000 | **21.99% / 10.28%** | 20.53% / 3.40% | 7.52% / 6.13% | **3.37% / 3.02%** | 2.82% / 0 | 0 / 0 | **0 / 0** |
| 49,999 | **7.52% / 6.13%** | 6.49% / 0 | 7.52% / 6.13% | **3.37% / 3.02%** | 2.82% / 0 | 0 / 0 | **0 / 0** |
| 67,000 | 3.23% / 3.02% | 2.23% / 0 | (needs none) | 3.23% / 3.02% | 2.82% / 0 | 0 / 0 | (above the cap) |

The 3,683 lives from 2017 use the whole series; the 1,060 lives from 2024 use the 72-block series. **Check:** a 50,000-sat payment gives 7.52% / 6.13% here, against 7.55% / 6.23% in `NO-REFUSALS.md` 2.5 (a different loader; the difference is about 0.1 point).

### 2.4 Host liquidity per member

- **Dedicated.** The host funds each channel with `channel_sat` + F, so the cover never competes with the room.
  - Lock per member at S23: 101,765 + 75,105 = 176,870. That is **+74% capital**. A 1,000-member host needs about 0.75 BTC more.
- **Competing.** The host funds as today, and F comes from its side of the channel while a covered payment is pending.
  - Once the member has received more than about `channel_sat` − F − the commitment floor (44,050 at S50, 24,895 at S23, 12,328 at S24; impossible at SALL), the host's side cannot hold F.
  - The next small payment is then uncovered: the member refuses it under the term, or accepts it uncovered under no-refusals.
  - **"Full cover" therefore holds only for a member's first 25,000 sat or so at S23.**

### 2.5 Expected host cost per member per month, and whether the host can afford it

16-member factory, #367's break-even 670 sat a month at 5 sat/vB and 5% a year [B: #367 3.4]. Rates marked [A] [R, `model.py` C]:

| Option | Capital, dedicated, 5% / 10% | Honest closes (crash proxy 25 payments × 1/1.3M .. 1/60k a month; calm 340 sat of F .. all of F) | Forced closes | Griefing members, g = 0.1% / 1% a seat-month (each burns F) | Miner-colluding members, q = 0.1% / 1% / 5% (each takes F + 330) | Sum (5%, honest worst, g = q = 0.1%) |
|---|---|---|---|---|---|---|
| S50 | 233 / 466 | 0.01 .. 23 | 0 | 56 / 560 | 56 / 563 / 2,814 | 369 (+55% of 670) |
| **S23** | **313 / 626** | 0.01 .. 31 | 0 | 75 / 751 | 75 / 754 / 3,772 | **495 (+74%)** |
| S24 | 365 / 731 | 0.01 .. 37 | 0 | 88 / 877 | 88 / 880 / 4,400 | 578 (+86%) |
| SALL | 679 / 1,359 | 0.01 .. 68 | 0 | 163 / 1,631 | 163 / 1,634 / 8,170 | 1,074 (+160%) |

- **Forced closes cost no F.** A straggler is offline, so it never released and never claims; F returns through the host's timeout after D.
- **Honest closes are negligible**, about 0 to 31 sat a month.
- **Capital is the certain cost.** At S23 it is about half of the whole break-even at 5%, and nearly all of it at 10%.
- **Attacks are the uncertain one.** At q = 5% the miner exposure alone (3,772) is 5.6 times the break-even, and above the largest joining fee T1 allows (2,000 per factory).

**Can the host afford it** (#367 5)?
- Capital at S23 needs about 313 to 626 sat more per member a month. The joining fee (up to 2,000 per 30-day factory) can carry that in calm markets.
- It cannot carry the miner exposure above q ≈ 1.3%: 2,000 less the capital (313) and #367's break-even (670) leaves 1,017, which is 1.3% of 75,435. q has no data.
- **Affordable as an optional term for hosts that price it. Not as a 1.0 default.**

---

## 3. Can a member with 0 sat steal F?

The member has received nothing and holds nothing. Every path below is per seat and factory, since a host commitment on chain ends the channel. p = 2,220 is the worst case; S23 numbers [R, `model.py` D].

### 3.1 Keeping unspent F: blocked by design

- **The covered output's spends** [C: `channel.md` 4.3; `CLAIM-FUTURE.md` 3.1, 3.4]:
  - the success leaf, now 2-of-2: the host's signature, pre-signed only on rungs whose outputs are fixed under `SIGHASH_ALL`;
  - the host's timeout, 2-of-2 through its HTLC-timeout transaction, returning p + F;
  - the revocation key path, which the member holds only for **revoked** host commitments, where the penalty takes everything by design.
- **Every rung pays the member exactly today's plain-rung amount at its rate** (`model.py --check` asserts it) and the rest back to the host.
- So F reaches the member in no transaction. **Gain: 0.**

### 3.2 A self-routed payment and a withheld fulfil

- **The attack.** The member pays itself through the host and never sends the fulfil. The host must go on chain before its upstream expiry, and its commitment, carrying F, confirms.
- **Claiming at the lowest rung** gives p + 313: **+313 sat**, the host-funded 330 anchor less rung 0's 17. That is exactly today's figure; B2 adds nothing.
- **Burning the top rung** costs the member 1,560 (it paid p upstream and gets 660 back) and burns the host's 75,105: **griefing at 48 to 1**, no gain.
- The host also pays its own close each time (its commitment and path; 5,565 at 5 sat/vB, #367), as every forced close does today.

### 3.3 A member that mines, or colludes with a pool

- **The take.** The member broadcasts nothing and hands the top rung to a pool, which mines it and returns the fee.
  - Fee F + p − 330, plus 660 kept, less p paid upstream: **F + 330 = 75,435 per seat and factory** (56,280 at S50, 163,404 at SALL).
- **Odds.** The top rung is valid from D/2 to D, 72 blocks. A 2% pool finds a block in that window 77% of the time, a 5% pool 98%.
  - If no block is found, the host's timeout returns p + F, and the attacker's upstream payment fails back: the try costs only routing fees.
- **Public broadcast** pays from a hash share of (p − 660)/(F + p − 330) = **2.0%**.
- **No pre-signed design removes this** without a consensus change: a pre-signed fee cannot depend on the market at confirmation (`CLAIM-FUTURE.md` 3.4a).
- **Visible after the fact.** A 177-vB claim paying about 435 sat/vB in a calm market, mined by one pool without a public broadcast, is plain on chain. That deters known pools, not small ones.
- **[U]:** no pool is known to offer rebates on private high-fee transactions today. One that did would open this to anyone.

### 3.4 Griefing the host's capital

- **Locking F.** A member can hold a covered payment unreleased until the release deadline h − A, which locks F of the host's liquidity in that channel.
  - At S = 1, at most one F per seat at a time. The attacker's own p is locked too.
  - Under dedicated funding this costs the host only the capital time it already holds. Under competing funding it blocks the room.
- **Inflating the floor.** A member can announce a higher coinless floor (D-claimfloor-7) to raise F up to A_max. That gains nothing alone and raises the miner exposure to A_max + 330 (`CLAIM-FUTURE.md` 3.6).

### 3.5 Sybil seats

- **The take.** n seats under one attacker and one pool: **n × (F + 330) per factory life**.
  - 16 seats: 1,206,960 at S23 (74% of the factory's 1.63 million lock). 64 seats: 4.8 million.
- **The cost to the attacker.** n joining fees (at most 2,000 each in T1), routing fees, and its own payments, which are returned.
- **The cost to the host.** Each seat costs it a channel's room and F, and a close per attack.

### 3.6 Host-side caps: which bound the worst case

| Cap | Who can check it | Bounds | Verdict |
|---|---|---|---|
| **S = 1 slot, A_max per payment** (terms, co-signed) | The member | Per seat: A_max + 330 per factory | **Works.** The only cap a member verifies |
| **A smaller A_max** (partial cover, the join screen names the size) | The member | Per seat, lower | **Works**, at less protection |
| Per factory: at most k covered payments pending at once | The host; members cannot see siblings' pending payments | Concurrency only: attacks are sequential across a 33-day life | Weak |
| Seasoning: cover only after the first renewal, or after N settled payments | The member knows its own history | Raises the Sybil cost by a factory's joining fee; N self-routed payments cost only routing | Excludes a newcomer's first factory, the very coffee payer. Weak |
| A host budget per period | The host only | The host's spend | **Not a term:** the member cannot verify "budget exhausted", so a host could claim it to opt out of cover. Reject as a member-facing promise |
| Cover lapses after j host commitments in the factory (on chain, verifiable) | Members can see siblings' commitments | — | **Rejected:** a thieving host lapses it by forcing j of its own Sybil seats (about 11,000 sat at 5 sat/vB for j = 2), then steals uncovered payments |
| Only while the monitor is calm | Both | — | **Rejected:** the miner attack is best in calm. "Only while elevated" fails the other way: F is fixed at release, and the host waits until E |
| Pricing: a seat fee of at least q × (F + 330) a month | — | Expected loss | Works at q ≤ about 1.3% within T1's 2,000 at S23, after capital and #367's break-even (2.7% if the whole fee went to it); q is unknown |

**Answer.** The host's worst case can be bounded and disclosed: **(A_max + 330) per covered seat per factory life**, at most seats × that per factory. It cannot be made small without making A_max small. At S23 the disclosed figure would be 75,435 per seat, 1.2 million per 16-seat factory. [CRITICAL] D-cover10-6.

---

## 4. Build cost for 1.0

### 4.1 What B2 needs

These are the rows of `CLAIM-FUTURE.md` 3.2a and 5, sized [E]:

| Area | Change |
|---|---|
| `channel.md` 4.5, 4.3 | The covered output holds p + 330 + F. A 2-of-2 success-leaf variant. A refund leaf for the host |
| The host-presigned ladder | The host signs about 21 rungs per covered payment per update (about 1.4 kB) in its co-sign request. The member checks every one before co-signing and before release (beside CN-14, CN-15a, L9) |
| The host's HTLC-timeout (5.1, CN-12, CN-13) | Output 0 becomes p + F. The member checks the value |
| `chan_rungs.c` (#354) | `gz_ch_claim_ladder` rewritten (two rung sizes, the split, the refund). `gz_ch_claim_ladder_ok` extended |
| Signer | A member rule for the new shape. A new host rule: sign only rungs whose refund is F − a_j to its own script |
| Journal, restore | One record for the host's rung signatures, before co-signing. A seed alone no longer suffices for a covered claim |
| Towers | The claim blob is about 9.8 kB against 4.2 (21 or 22 rungs, each with a host signature and a refund output). #310's bound is re-derived |
| Release-gates interplay | G2 (the ladder signed and journaled at release) must include the host's signatures. G3's acknowledgement covers the larger blob. G5's climb runs over two rung sizes. G4's budget treats covered payments as protected |
| Penalties, state blob | Larger values on the same shapes. No new rung bound; `state_blob_size` unchanged |
| Terms | A_max and S, co-signed. The join screen line |
| Tests | Vectors (a host commitment with F, each rung's split, the timeout returning p + F). Regtest. Hostile cases: omitted F, spoiled rung signature, a refund-script swap, forcing the close, a private top-rung claim. Signet |

### 4.2 Size against the release-gates build, and what it delays

| Piece | Lines, code + tests [E] | Pull requests [E] | Depends on |
|---|---|---|---|
| Release gates G1–G5 (#359 Precondition): #354 (3,238 lines), #361 (3,681), CE-2, CE-3, T-1 to T-3, the climb | 12,000–14,000 | 4 | — |
| **B2** | **6,000–9,000** (about 50–70% of the gates) | 3, plus a spec pass | #354's ladder, G2, G3, G5: the same files |
| **N** | **1,000–2,000** | 1, plus spec rows | Only the HTLC-timeout builder and one signer rule. It can run beside the gates |

**What B2 would delay.**
- It serialises behind the claim pieces (same functions, same signer rules, same blob).
- It needs SAFE gates on all of it: two reviews, mutants of the changed lines, valgrind, both sanitizers.
- It changes the restore story, which the backup work (`BACKUPS.md`) would re-check.
- Estimated **3 to 6 weeks** on 1.0's path [E]. Everything after the gates waits: LH-1's build, lifting the balance gate (#215, G43) and the signet run.
- **N** adds about a week, in parallel [E].

---

## 5. Alternatives and complements

### 5.1 Settle later in a spike

**The rule.** The member holds an arriving payment unreleased while the 72-block level is above its own top rate, and releases when it falls. It fails back if the wait outlasts the hold, within the final-hop expiry [M, `model.py` I]:

| Payment | Must wait, 2017–2026 / 2024–2026 | Failed back after 144 blocks | after 432 | Lives exposed: release any time → only when calm, 2017–2026 | 2024–2026 |
|---|---|---|---|---|---|
| 2,220 | 46.3% / 14.6% | 43.6% / 13.3% | 39.8% / 12.2% | 72.3% → 47.8% | 29.2% → 16.8% |
| 5,000 | 28.7% / 5.6% | 26.9% / 4.7% | 24.2% / 3.6% | 48.8% → 28.1% | 25.2% → 20.5% |
| 20,000 | 7.3% / 0.3% | 6.2% / 0.1% | 4.9% / 0 | 22.0% → 15.8% | 10.3% → 9.9% |
| 49,999 | 1.0% / 0.04% | 0.8% / 0 | 0.5% / 0 | 7.5% → 6.5% | 6.1% → 6.1% |

**Weak.** A host that withholds a release can wait for a stretch until E, so releasing only in calm removes a quarter to a half of the exposure at best. In a 2017–2023 regime it would fail back a quarter to two-fifths of all coffee payments, which conflicts with A8 in exactly those markets. Not recommended as protection. Possibly a member setting (D-cover10-12).

### 5.2 Backing

Balance backing (#347 4.3, #359 3) protects only with a balance. **A 0-sat member has none.** It lowers p_min for members who have received before, from the first cleared payment. It is a complement, not an answer to the newcomer.

### 5.3 The coin reserve

About 66,700 sat on chain makes any payment as protected as a 50,000-sat one (#359 5.3). **A coffee payer with no bitcoin has none.** It is an advanced opt-in, and the designer's "unlimited deposit insurance" (1242/2:298-306).

### 5.4 D = 288

The ladder must then be beaten for 144 blocks, not 72. It roughly halves the 2024–2026 exposure of mid-size payments (20,000: 10.3% → 3.4%; 49,999: 6.1% → 0). It barely changes small ones (2,220: 29.2% → 25.9%) or 2017–2026.
- It is not available now: every external receive at D = 288 is refused until #354's C_EXT_MAX change and I-2 (#359 2.5 (c3)).
- It lengthens payers' locks and the host's capital time.
- A later complement.

### 5.5 Fund A (withheld-release fund)

A provider's deterrent (`CLAIM-FUTURE.md` 2). The member still gets 660. Its trigger cannot tell fraud from a member's own withheld fulfil, and colluders with 4% to 13% of the hash rate can drain it. It lowers no floor. After the fee-paying tower; not 1.0.

### 5.6 N, the no-retain timeout (new here, PROPOSED)

**The rule.** For a payment the host offered the member with amount below the cap, the host's HTLC-timeout transaction pays output 0 to an `OP_RETURN` carrying the payment's value, instead of the host's second-stage script. The member co-signs that transaction under `SIGHASH_ALL` and simply signs this shape [C: `channel.md` 4.3 (the timeout leaf is 2-of-2), 5.1, CN-12]. Nothing else changes: the success leaf, the ladder, the host's anchor on the HTLC transaction and the revocation path.

**What it does.**
- **No host can keep a withheld payment below the cap, in any market.** The host's only other spend of the output is the success leaf, which needs the member's signature and the preimage. The host can still let the member's claim confirm when fees fall, or destroy the payment at D. Neither gains it anything.
  - A rational host never withholds. A spiteful one can destroy the member's payment at the cost of its own close. It cannot profit.
  - This is the designer's promise, "neither will the LSP be able to retain your funds" (1242/2:673-676), extended to in-flight payments. It is his burn (1143/16:259-265), and LH-1's late leaf (#360 2.2), applied to the host's HTLC-timeout.
- **No miner can collect it.** The value sits in an unspendable output, not in the fee. That is the difference from B2: there is no bounty.
- **No capital, no ceremony.** No allowance, no host-presigned rungs, no claim-blob change, no restore change.

**What it costs** [R, `model.py` E; rates A]:
- **Honest on-chain timeouts.** A phone that goes silent mid-payment past the host's go-on-chain deadline (about 52 blocks under (b′), #310 9.6) makes the host time out and destroy p. Today it would recover p.
  - At 1e-5 to 1e-4 such events a payment and a 10,000-sat average, that is **2.5 to 25 sat per member a month**.
  - An honest host that knows the preimage never broadcasts the destroying timeout. Host rule: it MUST NOT, since it gains nothing [P].
- **Griefing.** A member that withholds its fulfil makes the host go on chain (its close, as today) and destroy at most the cap: **49,999 per seat per factory at the 50,000 line** (66,999 at 67,000). 16 seats: 800,000 plus 16 closes.
  - There is no gain to anyone: a competitor's weapon, like the forced publication the designer accepts as "one of the drawbacks of this inversion" (deep dive, `KNOWLEDGE-BASE.md` 10.2).
  - A smaller cap for unseasoned seats (for example 10,000) bounds it to 160,000 per 16 seats.
- **The member's outcome in a stretch.** As under B2: the member's towers climb (G-1, G-5), and the member gets at least 660 sat. If the stretch ends before D and the host does not spite, the member gets the payment less a normal fee.
- **A relay question.** The `OP_RETURN` output must carry value: provably unspendable, outside the dust rule in Bitcoin Core's policy as we read it. **[U]: confirm on regtest** with the pinned node before the spec pass (D-cover10-11).

**Flaws looked for and not found** [R]:
- The host cannot avoid the shape: the member builds and signs it, and CN-13's txids must match, so a host that refuses cannot forward the payment (denial of service, not theft).
- Splitting a payment into parts below the cap (multi-part payments) does not help the host: each part is destroyed alike.
- A revoked host commitment is answered by the penalty as today.
- The host's upstream: when it never received the preimage it fails upstream after its timeout confirms, as today, and loses p instead of recovering it. That loss is the griefing and honest cost above.

It needs two SAFE reviews before anyone relies on it. [OPTIONS] [CRITICAL] D-cover10-8.

### 5.7 Strict mode

Refusing everything below p_min (D-wayout-9) loses nothing and refuses the coffee payer. It is the opposite of A8. Kept as a person's setting only.

### 5.8 Which combination gives the strongest honest claim for 1.0

| Combination | Can a host keep a small withheld payment? | Newcomer with nothing | Host capital | Who can profit from forcing | Build on 1.0's path |
|---|---|---|---|---|---|
| Today's package (gates G1–G5, floor, LH-1) | Yes, above its own top rate (2,220: 72% / 29% of lives) | Economic floor | 0 | Nobody (+313 sat) | The gates |
| + B2 at S23 | Only above 435 sat/vB (3.4% / 3.0%) | Covered while F fits | +75,105 a channel (dedicated) | **Miner-colluding members: 75,435 a seat** | + 3–6 weeks [E] |
| **+ N at the floor line** (recommended) | **Never, below the line** | **Never kept by the host**; fees can still eat it in a long stretch | 0 | Nobody; griefing ≤ the cap a seat | + about 1 week, in parallel [E] |
| + N + backing + the reserve opt-in | Never below the line; above it, the floor's miss is narrowed for those with a balance or coin | As above | 0 | Nobody | Backing after #215 and G43 |
| + B2 + N | Never below the line; B2 adds only the member's 660 against a spiteful destroy | Covered | +F | Miner-colluding members | Both |

**The strongest honest claim for 1.0 comes from the gates, LH-1, N at the floor line, backing and the reserve opt-in.**
- Above the line a payment still has the floor's miss: one payment per channel, kept only in a stretch above its own claim's top rate. That is 7.5% / 6.1% of 33-day lives for a payment at the 50,000 line, and 3.2% / 3.0% at 67,000. None since November 2024 (#368 2.4).
- B2 adds little once N is there, and adds a bounty.

---

## 6. Recommendation and the claim it allows

### 6.1 Recommendation

1. **No B2 in 1.0.** It does not make small payers whole. It costs about 75% of a channel in host liquidity at the 2023 size. It turns every seat into a 75,435-sat prize for miner-colluding members. It would delay 1.0 by an estimated 3 to 6 weeks. If ever built: as an optional host term after 1.0, sized at S23 (F = 75,105, A_max disclosed with its per-seat worst case).
2. **N in 1.0**, at the floor line (p_min − 1: 49,999, or 66,999 if the owner takes D-norefuse-22's 67,000). It needs:
   - a SAFE spec pass on `channel.md` 5.1 (output 0 for host-offered payments below the line), 7.3 (the member's signing rule), 10.3 (no target-2 penalty for a destroyed output), 11.2 (fewer target-2 rungs in the state blob) and `CLAIM-SAFETY.md`;
   - a regtest that the value-carrying `OP_RETURN` relays and confirms;
   - hostile cases (HH): a host asking for the returning shape, a member withholding its fulfil, and a host destroying after the preimage;
   - two reviews.
3. **Trimmed payments stay trimmed** (D-claimfuture-9). The host never keeps them.
4. **Settle-later is not protection.** At most a person's setting.

### 6.2 The public claim it allows

No "trust", no "staking"; residuals are an "economic floor". Bracketed numbers follow the owner's floor choice:

> **Your host can't keep your small payments.** If your host stops cooperating, every payment you received below [50,000] sats can only be claimed by you or destroyed. It never goes to the host, whatever the network fees.
>
> Larger payments carry their own on-chain claim. It has covered every 12-hour fee stretch since November 2024. Since 2017 it could have been beaten in at most [7.5] of every 100 monthly factory periods, and less often for larger payments.
>
> That remaining risk is our **economic floor**: one payment per channel, only during a long fee spike. The app shows it before you receive.
>
> In a long fee spike the network fee can take most of a small payment, as it would on chain. Your host gains nothing from it.

Until N is built, the honest claim is today's: the economic floor, with the host able to keep one withheld payment per channel in a fee stretch above its claim's top rate (#359 2.5b).

### 6.3 Questions for the owner

1. **Full cover in 1.0?**
   - (a) No B2; ship N (**recommended**: the property critics ask for, no capital, no bounty, about one PR).
   - (b) B2 at S23, F = 75,105, as a host term.
   - (c) B2 at S50, F = 55,950.
   - (d) Neither: keep today's economic floor.
2. **N's cap.**
   - (a) The floor line, p_min − 1 (**recommended**).
   - (b) Every untrimmed payment (the cleanest claim; griefing up to 200,000 per seat).
   - (c) 10,000 (coffee only).
   - (d) A host term between 10,000 and the line, with a lower cap for a seat's first factory.
3. **Who carries N's costs** (honest timeouts 2.5 to 25 sat per member a month; griefing at most the cap per seat per factory)?
   - (a) The host, priced in the joining fee (**recommended**).
   - (b) A lower cap for unseasoned seats.
   - (c) Members, through a seat deposit. Excludes the newcomer.
4. **Towers under N.**
   - (a) Keep the climb (G-1, G-5) (**recommended** for 1.0; the member keeps at least 660 against a spiteful host).
   - (b) A patient mode that waits out stretches, since no host profits: it risks a spiteful destroy at D.
5. **The public claim** of 6.2.
   - (a) As written, with the owner's floor numbers (**recommended**).
   - (b) A shorter form without the percentages, linking to the in-app disclosure.

---

## 7. Decisions (none adopted)

- `D-cover10-1 [UNCLEAR] What "2023-level spikes" means — position: the owner's phrase; read literally "through 2023" includes 2017's 932 (all history) — options: the 2019–2023 peak, 435 (2023-05); 2018–2023, 458; through 2023 including 2017, 932 — choice: 435, with 458 and 932 shown; it is also within 1% of the 67,000 floor's top rate (439) — revisit with the owner.`
- `D-cover10-2 [DEVIATION] B2 against the designer — position: he places close costs on the LSP (1242/1:46, 1143/26:9) and host money at stake against theft as a client-imposed reserve (1242/2:142-146) and the inversion's coverage (1242/2:315-326), but never has the LSP fund a client's claim fee; his enforcement rule, "enforced by the client app directly, using the funds shared between LSP and client" (1242/2:345-348), B2 meets — options: treat B2 as within his design; as an extension — choice: an extension, labelled so — revisit if B2 is ever adopted.`
- `D-cover10-3 [UNCLEAR] The designer on a zero-balance client's incoming payment — position: his only words on LSP-offered HTLCs are the LSP enforcing its timeout (1143/27:9); "if the client has 0 funds, it does not matter if the client cannot unilaterally close anyway" (1143/21:21) does not consider a pending incoming payment — options: read him as accepting the loss; as silent — choice: silent; his "neither will the LSP be able to retain your funds" (1242/2:673-676) is the nearest principle and guides N — revisit if a later source of his speaks to it.`
- `D-cover10-4 [OPTIONS] B2's size, if ever built — options: S50 55,950; S23 75,105; S24 87,672; SALL 163,074 (F at 2,220, the host's liquidity per channel) — choice: S23; SALL exceeds the channel, and S24 buys 2024's halving week (3.0% → 0 of 2024–2026 lives) for 12,567 more a channel — revisit after 1.0, with signet data.`
- `D-cover10-5 [OPTIONS] F dedicated or competing with the receiving room — options: dedicated (+74% capital at S23); competing (cover lapses once the member has received about 25,000 at S23) — choice: dedicated if B2 is offered, since "cover while room lasts" is not the claim critics would accept — revisit with the host's capital data (#367 6).`
- `D-cover10-6 [CRITICAL] B2's miner bounty — position: a member that mines or colludes with a pool takes F + 330 per seat and factory (75,435 at S23); public broadcast pays from a 2.0% hash share; a 2% pool mining privately succeeds 77% of the time; Sybils multiply it by seats; no pre-signed design removes it — options: offer B2 with A_max disclosed and priced; a smaller A_max; seasoning; do not offer B2 in 1.0 — choice: do not offer B2 in 1.0; if offered later, A_max disclosed as the host's worst case per seat, priced in the joining fee — revisit with a covenant soft fork or data on pool rebates.`
- `D-cover10-7 [OPTIONS] Host-side caps on B2 — options: S = 1 and A_max (member-verifiable); a per-factory concurrency cap; seasoning; a per-period budget; lapse after j commitments; only while calm; pricing — choice: S = 1, A_max and pricing only; the budget is not verifiable by members, the lapse is triggerable by a thieving host for about 11,000 sat, and "only while calm" does not touch the miner attack — revisit at a B2 spec pass.`
- `D-cover10-8 [OPTIONS] [CRITICAL] N, the no-retain timeout (new here) — position: for host-offered payments below a cap, the host's HTLC-timeout (co-signed by the member under SIGHASH_ALL, CN-12) pays output 0 to a value-carrying OP_RETURN; no host can keep such a payment in any market, and no miner can collect it — options: adopt for 1.0; adopt after 1.0; B2 instead; neither — choice: adopt for 1.0 after a SAFE spec pass, two reviews, a policy regtest and hostile cases; it is unreviewed and new, so nothing may rely on it before then — revisit at the reviews.`
- `D-cover10-9 [DEVIATION] N against the designer's LSP-offered HTLCs — position: "even though the LSP is only a forwarder, it can enforce the timeout on HTLCs it offered to the client" (1143/27:9) assumes the timeout restores the LSP's funds; under N it still enforces the timeout but destroys the value below the cap — options: keep his assumption (the host can keep a withheld small payment in a stretch); N — choice: N; it serves his stated goal "the LSP cannot steal funds" (1143/1:12) and his small-balance promise (1242/2:673-676), at a bounded cost to honest hosts (2.5 to 25 sat per member a month [A]) — revisit with measured offline rates.`
- `D-cover10-10 [OPTIONS] N's cap — options: the floor line (p_min − 1); every untrimmed payment; 10,000; a host term with a lower cap for a seat's first factory — choice: the floor line; above it the ladder protects except the floor's miss, and N there would add griefing up to 200,000 per seat — revisit with the owner (Q2).`
- `D-cover10-11 [UNCLEAR] Relay of a value-carrying OP_RETURN — position: as we read Bitcoin Core's policy, an unspendable output has a dust threshold of 0, so it is standard [U] — options: OP_RETURN with the value (destroyed); OP_RETURN with 0 and the value as fee (a miner collects it, restoring B2's bounty) — choice: with the value; a regtest on the pinned node confirms it before the spec pass — revisit if policy changes.`
- `D-cover10-12 [OPTIONS] Settle later in a spike — options: a protection rule; a person's setting; not at all — choice: a person's setting at most; it fails back 24% to 44% of 2,220-sat payments in 2017–2026 markets and leaves 48% of lives exposed, because the host waits until E — revisit if the host's moment is ever taken away.`
- `D-cover10-13 [OPTIONS] The 1.0 combination — options: today's package; + B2; + N; + N, backing and the reserve opt-in — choice: the gates, LH-1, N at the floor line, backing and the reserve opt-in; B2 after 1.0 at most — revisit when the owner answers 6.3.`
- `D-cover10-14 [OPTIONS] The public claim's wording — options: 6.2 as written; a shorter form; today's claim until N is built — choice: today's claim until N is merged and tested, then 6.2 — revisit with the owner (Q5).`
- `D-cover10-15 [UNCLEAR] Rates assumed — position: 25 small payments a member a month; crashes 1/1.3M to 1/60k a payment (#310 1.5's proxy); phones silent mid-payment past the host's deadline 1e-5 to 1e-4; griefing g and miner-colluding q 0.1% to 5% a seat-month — options: these; measured — choice: these, as ranges — revisit with signet counters (#367 7).`
- `D-cover10-16 [OPTIONS] Towers under N — options: keep the climb; a patient mode — choice: keep the climb for 1.0 (the member keeps at least 660 against a spiteful destroy at D) — revisit with signet data.`

---

## 8. Honest limits

- **The fee history is two saved series** (section 9), group averages, not block-level minima (#368 5). 2024 uses the 72-block series; the all-time series would give it a highest level of 875 instead of 506 (#368 2.3).
- **The life model assumes a payment released at a life's start** (the worst case), as #310 and #355 do. A payment released mid-life is exposed less.
- **Every rate in sections 2.5 and 5.6 is assumed** (D-cover10-15). No member has yet withheld a fulfil, and no host has yet been griefed.
- **B2's sizes are estimates** (`CLAIM-FUTURE.md` 6).
- **The build sizes are estimates** from the line counts of #354 and #361.
- **N is new and unreviewed.** Its relay assumption is [U], and the flaws section is our own search. It may have a flaw that two SAFE reviews would find.
- **Pool collusion has no data.** Whether any pool would rebate private high-fee claims is [U].

---

## 9. Reproducing

- `python3 -I tools/cover10/model.py` prints sections A to F (sizing, rung split, host cost, attack payoffs, N, build sizes). It needs no data.
- `python3 -I tools/cover10/model.py <frall.json> <fr3y.json>` adds G to I (levels, zones, lives, settle-later). It reads saved copies of mempool.space's `/api/v1/mining/blocks/fee-rates/all` and `/3y`, fetched 2026-12-22, the copies #368 reads. The output's second line carries their sha256 prefixes, `14cdb063099e24c3` and `c89622db17b0ca04`. It takes about 15 seconds.
- `python3 -I tools/cover10/model.py --check` asserts:
  - F = 55,950 / 53,170 / 48,170 at the 50,000 floor (`CLAIM-FUTURE.md` 3.1);
  - the member's take equals today's plain rung at every rate and option;
  - #368's zone bounds;
  - the sliding helpers.
- Standard library only. Nothing is fetched.
