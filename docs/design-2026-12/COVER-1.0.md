# Host cover for 1.0: sizing, theft by members, the designer, build cost

Study, 2026-12-22, job `cover10`; draft 2 (fix round 1 on reviews rev369a and rev369b; section 10 lists every finding and its fix). **SAFE lane, documents only.** It changes no spec, code or test. It adds one read-only model, `tools/cover10/model.py`, and the fee series it reads. Its subject is a rule-changing proposal on claims, signing and transaction building, so it is for review and the owner. **Nothing here is adopted.** Every choice is a D-cover10 row (section 7).

Built on tentative owner decisions (2026-12-07) and the owner's framing of 2026-12-21; to be compared with the owner's final answers.

**The owner's question (2026-12-21):** "Should we ship LSP full cover for 1.0, sized to cover up to 2023-level spikes? Critics will say small coffee payers with no bitcoin can be robbed by any thieving LSP, so the trustless claim is hollow. Did the original designer ever talk about full LSP cover? Can a user steal the cover amount if they received 0 sats? Dig into it all."

**Built on:**
- `CLAIM-FUTURE.md` (#356, merged): Proposal B2. The allowance F sits inside the payment output on the host's commitment. The host pre-signs 2-of-2 rungs. F pays only fees, and the rest is refunded to the host.
- `CLAIM-SAFETY.md` (#310): the ladder, p_min, C2, the hold (1.5), the drop and the host's cost (4.3).
- `CLAIM-WAYOUT.md` (#347, open): backing, the coin, strict mode.
- `NO-REFUSALS.md` (#359, open, `b4812289`): the gates G1 to G5, the ceiling per incident (2.5b) and D-norefuse-14 and -22.
- `LH1-STUDY.md` (#360, open): the member-only late leaf (3.1); the designer's burn on `to_local` is that study's dominated option (3.4).
- `HOST-ECONOMICS.md` (#367, open): the break-even, the forced-exit cost and the commitment floor.
- `FEE-TIMING.md` (#368, open): the four zones, the levels by year and the monitor.
- `spec/channel.md` 4.3, 4.5, 4.6, 5.1, 5.2, 7.3, 7.5; `spec/payment.md` PM-15, PW-17.
- The designer's posts, read raw (section 1).

**Marks.** **[S]** the designer's words, quoted exactly from `delvingbitcoin.org/raw/<topic>`, cited topic/post:line with line 1 the post's first line (the convention of `KNOWLEDGE-BASE.md` 10). **[C]** spec or merged note. **[B]** an open branch's note, with its PR. **[M]** measured here from public fee history (`model.py`; section 9). **[R]** our reasoning or arithmetic. **[E]** an estimate. **[A]** an assumption. **[U]** not checked first-hand. **[P]** proposed here.

---

## 0. The answer

### 0.1 First: keeping a withheld payment already costs a host more than the payment

**Today a host that keeps a released, withheld payment pays more in fees than the payment, in every fee market** [R, `model.py` J; sizes E]. Two transactions must confirm:
- **Its commitment** (about 380 vB with its anchor child, `CLAIM-SAFETY.md` 4.3 item 1), timed so that the stretch covers the ladder's top half. Confirmed inside the stretch, that alone costs at least 2.5 × (p − 330), which is more than p for every untrimmed payment.
- **Its HTLC-timeout package** (about 365 vB [E]: the 196-vB zero-fee timeout and a 169-vB child), after the commitment + D and before the member's top rung confirms.
  - While the market is above p's top rate r_top = (p − 330)/152, the package pays at least the market.
  - Once the market falls below r_top, the package must replace the member's live top rung: a higher feerate, and more than that rung's p − 330 absolute fee.
  - Either way it pays at least 365 × r_top = **2.4 × (p − 330)**. That is more than p for every untrimmed payment, even if the commitment's cost is sunk.

| Payment | Commitment in the stretch: host's net | Commitment already on chain: net | Halving-type spike, commitment in calm at 5 sat/vB just before: net |
|---|---|---|---|
| 2,220 | −8,713 | −2,318 | −5,888 |
| 5,000 | −19,559 | −6,214 | −9,784 |
| 20,000 | −78,079 | −27,234 | −30,804 |
| 49,999 | −195,114 | −69,272 | −72,842 |

So **today's "theft" of a small payment is spite at a loss**: the host can make it burn or disappear, but pays more than it takes. The shares in 2.3 (72% / 29% of 33-day lives for 2,220 sat) are how often a host *could* keep one. They are not how often keeping one pays.

**The exceptions, with numbers** (section J of the model):
- **The commitment is going on chain anyway** (another dispute, a forced close). The 380 vB is sunk, but the timeout package still costs at least 2.4 × (p − 330). **Still a loss:** −2,318 at 2,220 and −69,272 at 49,999.
- **A predictable spike, such as a halving, with the member asleep.** The host confirms its commitment in calm just before the spike (1,900 at 5 sat/vB, 7,600 at 20) and only the tower's fixed rungs are live. The timeout still has to beat the top rung. **Still a loss** (−5,888 at 2,220 and −72,842 at 49,999 with the commitment at 5 sat/vB). An awake member also re-signs at market.
- **A mining host.** It can include its own zero-fee timeout (196 vB, no child) in its own block and leave out the member's rung. It gains p − 196 × r_m − its commitment's cost, where r_m is the lowest rate it would otherwise have put in that block. **That is positive only if its block has room below p/196** (91% of r_top at 2,220; 78% at 49,999) while the market median stays above r_top for the whole window, and its commitment is sunk or was confirmed cheaply. This is a narrow case, but a real one.
- **No live rung: every tower down, or host-run, and the phone off for about a day (D).** Then the host needs no stretch at all. It pays its commitment and a calm timeout (745 vB × 5 sat/vB) plus the prepaid path it publishes (1,670 for the solo tree, 5,420 for the 4-member tree). **That profits above about 5,400 to 9,100 sat**, for payments of any size: +4,605 / +855 at 10,000, +44,604 / +40,854 at 49,999. A 2,220-sat payment loses even here (−3,175). This is tower risk, not fee risk (`CLAIM-SAFETY.md` 6.3). G3's tower acknowledgement narrows it but cannot remove a host-run tower.

[CRITICAL] D-cover10-17. The sizes are byte counts, not measurements. HH-N14 and HH-N15 measure them on regtest (in CI).

### 0.2 Recommendation for 1.0

1. **Do not ship B2 ("full cover").** Covering the 2019–2023 peak with a 5% margin (458 sat/vB) needs **F = 79,176 sat per channel**, 79% of `channel_sat`. It turns every seat into a 79,506-sat prize for a member colluding with a pool. It does not make small payers whole either: in a stretch above the payment's own claim rate the member still receives 660 sat (sections 2 and 3).
2. **Do not put N on 1.0's path. Build it, fixed, right after 1.0** (section 5.6). N is the no-retain timeout: below a fixed cap, the host's timeout destroys the payment instead of returning it.
   - What N buys is narrow. It removes the two profitable exceptions above (a mining host's slack block, a dead tower) below its cap, and it allows a cleaner claim.
   - What it costs is certain and not yet measured. An honest host loses p on every honest on-chain timeout (25 to 250 sat per member a month at a silent rate of 1e-4 to 1e-3, unmeasured). A griefer with one seat can make the host destroy up to its cap per factory. It is 2,000 to 4,000 lines over 2 PRs, partly behind #354.
3. **When N is built,** it is "N fixed":
   - a fixed, co-signed cap of 10,000 sat;
   - a host-side limit of one pending covered payment per seat;
   - an absolute hold on the member's own commitment;
   - an overpay fail-back;
   - the host's destroy-and-CPFP policy.
   With all five it survives both reviews' holes, and griefing is at most 10,000 sat new per seat per factory (17,225 absolute at 5 sat/vB).
4. **Settle-later is a person's setting at most. Backing and the reserve opt-in ship as planned.**

**The public claim for 1.0 (section 6.2):**

> **Your host can't make money by keeping a payment you received.** To keep one it would have to outbid your own claim on the network, which costs more than the payment is worth. The exceptions are shown in the app: all of your watchtowers and your phone offline for about a day, or a host that mines blocks itself. In a long fee spike, network fees can take most of a small payment, as they would on chain. They go to miners, not to your host. That remaining risk is our **economic floor**: at most one payment per channel at a time, shown before you receive.

### 0.3 The other answers

**Did the designer talk about full LSP cover? No, not for in-flight payments or claims** (section 1).
- He put host money at stake against host theft in two ways: the reserve clients impose on the LSP, "to prevent theft attempts from being free" [S 1242/2:142-146], and the inversion's payout of the whole channel at the end date, his "deposit insurance coverage" [S 1242/2:315-326].
- He placed the cost of exits on the host [S 1242/1:46].
- **His nearest principle for small amounts:** "If your account balance is below the minimum amount after fees, force closure will not recover any of your funds, but neither will the LSP be able to retain your funds" [S 1242/2:673-676].
  - It is a line in his draft account terms, about the **account balance** in a forced closure.
  - The mechanism he names is that the balance "will instead go to miners" [S 1242/2:1102-1105].
  - Section 0.1 shows that today's design already makes keeping a payment a loss. N would extend his principle to in-flight payments by a different mechanism: the value is destroyed rather than paid to miners, so no miner has a bounty to collect. [DEVIATION] D-cover10-9 and D-cover10-23.
- B2 **extends** him: host money funding the member's claim fee is nowhere in his posts. [DEVIATION] D-cover10-2.

**Can a member with 0 sat steal?**
- **Under B2:** alone, +313 sat (today's figure). With a pool, F + 330 per seat per factory (79,506 at S23). Public broadcast pays from a 1.9% hash share (section 3).
- **Under N:** nobody profits **provided the host follows its destroy policy**: it broadcasts the destroy when valid and confirms it before its upstream expiry less a margin. A host that skips the destroy hands p to a sender-member pair, who were refunded upstream. What remains is **griefing**: per seat, min(Σ pending sub-cap payments, the receiving room) + the destroy fees + the close. That is up to 98,685 sat destroyed with no concurrency limit, and 10,000 with the host-side limit at a 10,000 cap (section 5.6).

---

## 1. The designer, on the LSP paying for closes, claims, fees, small payments and cover

All quotes were read raw on 2026-12-22 from `delvingbitcoin.org/raw/1143` and `/raw/1242` (posts by ZmnSCPxj only; 1143/33, 1143/35 and 1242/3 are not his). Both reviews re-checked every quote against the raw posts and found them exact.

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
- The unlimited tier's on-chain reserve: "***it is protection against the LSP misbehaving***, and thus should really not be handled by the LSP (and thus CANNOT be hidden by the LSP in its monthly maintenance fee --- we cannot trust the LSP to implement it correctly!" [S 1242/2:356-360]
- "FWIW, this only affects larger users; smaller users can live with the default limited deposit insurance coverage" [S 1242/2:373-375].

**Small amounts: the economic floor, and the LSP must not retain.** This is from his draft account terms in a UX note he calls very rough; the line before it says closure fees are "paid by you and deducted from your recovered account".
- "Onchain operations to enforce closure require a minimum amount. If your account balance is below the minimum amount after fees, force closure will not recover any of your funds, but neither will the LSP be able to retain your funds." [S 1242/2:671-676]
- "even if the user account balance is below this practical minimum, the LSP cannot get that balance in the forced account closure flow, and the balance will instead go to miners." [S 1242/2:1102-1105]
- His incentive framing: "an assurance that the service provider has no incentive to rug their funds until they have accumulated enough to own their own unique UTXO" [S 1143/16:210-212].

**Burns as the answer to a host that would take funds.** Both are **fee** burns: the value goes to miners.
- The old liquidity stock: "The clients can then retaliate by burning the `L` output to miner fees. Thus, the LSP is incentivized to always ensure that the latest version … gets confirmed" [S 1143/13:38].
- The "burn" transaction, "with a single `OP_RETURN` output … its fee is effectively the entire value of the liquidity stock" [S 1143/16:259-265]. He also warns there about the minimum transaction size (1143/16:261-262), which N must meet (5.6).

### 1.2 What he did not write

- **Nothing on a client's incoming HTLC whose claim it cannot afford.** His only words on LSP-offered HTLCs are about the LSP enforcing its timeout (1143/27:9). His zero-funds remark (1143/21:21) does not consider a client with zero balance and a pending incoming payment; its "garnished" is about HTLCs the client offered. [UNCLEAR] D-cover10-3.
- **Nothing on the LSP funding a client's claim fee, a "full cover", or insurance of in-flight payments.** His cover is the end-date payout (limited) plus the client's own on-chain reserve (unlimited).
- **No sizing to fee history.** His "limited coverage" is a fixed amount set at the start of a factory (1242/2:278-281).

### 1.3 B2 and N against him

| Point | His words | B2 | N |
|---|---|---|---|
| The LSP pays for closes | 1242/1:46, 1143/26:9, :18 | **Extends**: the host also pays part of the member's claim fee | **Matches**: no change to who pays the close |
| Client-imposed host money against theft | 1242/2:142-146, 1242/1:386 | **Same family**: host money at stake while a small payment is pending | **Same family**, at no capital: the host's timeout value is at stake |
| Cover limited by default | 1242/2:258-259, :373-375 | **Extends**: cover sized to fee history | Not cover: it denies the host and does not pay the member |
| Enforced by the client app | 1242/2:345-348, :356-360 | **Matches in letter** | **Matches**: the member signs only the destroying timeout |
| "neither will the LSP be able to retain your funds" (account balance; to miners) | 1242/2:673-676, :1102-1105 | Meets it up to r_c, for in-flight payments | **The nearest principle, extended** to in-flight payments below the cap, by a **different mechanism**: value destroyed, not paid to miners. [DEVIATION] D-cover10-23 |
| His burns | 1143/13:38, 1143/16:259-265 | — | **Different**: his are fee burns; N's `OP_RETURN` carries the value so that no miner collects it |
| The LSP's timeout on HTLCs it offered | 1143/27:9 | Unchanged (it returns p + F) | **Departs**: the LSP still enforces the timeout but no longer recovers the value. [DEVIATION] D-cover10-9 |
| Costs passed to clients | 1143/1, 1242/1:42, 1242/2:92-93 | The seat fee must carry capital and the miner exposure | The joining fee carries the honest loss and the griefing (5.6) |

---

## 2. Sizing options for B2

### 2.1 The options and F

**The rule.** F(p) = ⌈177 × r_c⌉ − (p − 330), and 0 where the payment's own plain ladder already reaches r_c [C: `CLAIM-FUTURE.md` 3.1; R]. The covered top rung is 177 vB (152 plus the 2-of-2 leaf's 25) [E]. The host's liquidity per channel is F at `htlc_min` (2,220), since S = 1.

**Which level is "2023-level"** [M, `model.py` G]: the highest 72-block level by year was

| Year | 2017 | 2018 | 2019 | 2020 | 2021 | 2022 | 2023 | 2024 (72-block) | 2025 | 2026 |
|---|---|---|---|---|---|---|---|---|---|---|
| Highest L72 (sat/vB) | 932 | 458 | 163 | 226 | 244 | 27 | 436 | 504 | 11 | 6 |

- The first draft read 435 and 506 from copies fetched 2026-12-22, which are not on this server. The 2026-12-20 copies, now committed as `tools/cover10/feeseries.csv` (section 9), read 436 and 504. mempool.space's "all" series regroups as it grows.
- **Sizes now carry a 5% margin over the measured peak** (rev369a L1, rev369b L2). The 2019–2023 peak + 5% is **458**, which is also 2018's peak, so the two readings of "2023-level" now give the same size. [DEVIATION] D-cover10-24; [UNCLEAR] D-cover10-1.

**The options** [R, `model.py` A]:

| Option | r_c (sat/vB) | Same top rate as a payment of | **F at 2,220 = the host's liquidity per channel** | USD at $50k / $100k / $200k | F at 5,000 / 20,000 / 49,999 | F / `channel_sat` |
|---|---|---|---|---|---|---|
| **S50** match the 50,000 floor | 326.8 | 50,000 | **55,950** | $28 / $56 / $112 | 53,170 / 38,170 / 8,171 | 56% |
| **S23** 2019–2023 peak + 5% | 458 | 69,946 | **79,176** | $40 / $79 / $158 | 76,396 / 61,396 / 31,397 | 79% |
| **S24** 2024 halving + 5% | 530 | 80,890 | **91,920** | $46 / $92 / $184 | 89,140 / 74,140 / 44,141 | 92% |
| **SALL** all history + 5% | 979 | 149,138 | **171,393** | $86 / $171 / $343 | 168,613 / 153,613 / 123,614 | 171% |

- Without the margin, S23 at 436 needs F = 75,282. The first draft's 75,105 was at 435.
- **1,000 sat is trimmed** (below `htlc_min`), so no allowance can attach to it (D-claimfuture-9). On a confirmed host commitment its amount is fee in every market [C: `channel.md` 4.5], so **the host never keeps a trimmed payment**.

### 2.2 The four zones for small payments, by year

The member pays today's plain rung under every option, so the burn zones do not change. B2 moves only the last zone: "above the top rate", where a host *can* keep the payment, at a cost above p (0.1). Shares of 72-block windows [M, `model.py` G2]:

**5,000 sat** (L 15.4, 4L/3 20.5, 2L 30.7):

| Year | Below L | L to 4L/3 | 4L/3 to 2L | **Above 2L (can keep, at a loss)** | Above r_c: S50 / S23 / S24 / SALL |
|---|---|---|---|---|---|
| 2017 | 0% | 0% | 0% | **100%** | 5.93% / 2.26% / 0.96% / 0 |
| 2018 | 72.74% | 7.76% | 3.48% | **16.02%** | 3.41% / 0 / 0 / 0 |
| 2019 | 44.16% | 13.75% | 13.09% | **29.00%** | 0 |
| 2020 | 28.28% | 9.69% | 11.68% | **50.35%** | 0 |
| 2021 | 51.35% | 2.65% | 6.30% | **39.71%** | 0 |
| 2022 | 92.38% | 7.26% | 0.36% | **0** | 0 |
| 2023 | 50.40% | 13.36% | 9.52% | **26.72%** | 0.58% / 0 / 0 / 0 |
| 2024 (72-block) | 61.78% | 10.95% | 10.80% | **16.48%** | 0.13% / 0.11% / 0 / 0 |
| 2025–2026 | 100% | 0 | 0 | **0** | 0 |
| 2017–2026 | 59.28% | 6.38% | 5.69% | **28.64%** | 1.04% / 0.25% / 0.11% / 0 |

**20,000 sat** (L 64.7, 4L/3 86.3, 2L 129.4), above 2L by year, 2017 to 2025–26: 51.71%, 6.92%, 0.66%, 2.23%, 2.26%, 0, 5.46%, 0.98%, 0; **7.29% for 2017–2026**.

**49,999 sat** (L 163.4, 4L/3 217.8, 2L 326.8), above 2L: 2017 5.93%, 2018 3.41%, 2023 0.58%, 2024 0.13%, otherwise 0; **1.04% for 2017–2026**. Under S23: 2.26%, 0, 0, 0.11%; 0.25% for 2017–2026.

**Reading it.**
- In 2025–2026 there was nothing to remove for payments of 5,000 and up: no 72-block level above 11 sat/vB.
- The burn zones are untouched by every option. A 5,000-sat payment in 2020 was in the "75% to all burned" zones 21% of the time, with or without B2.

### 2.3 Per factory life: how often a host could keep one, and what it would pay

A host that withholds one released payment can wait for a stretch until E (`CLAIM-SAFETY.md` 1.4, 4.2). Shares of 33-day lives (one starting each day) containing a 72-block stretch above the kept level, and the host's cost to keep it [M, R; `model.py` H, J]:

| Payment | Today, 2017–2026 / 2024–2026 | Today at D = 288 | B2 S50 | **B2 S23** | B2 S24 | B2 SALL | **N, cap 10,000** | **The host's cost to keep it, at least: commitment in the stretch / sunk** |
|---|---|---|---|---|---|---|---|---|
| 2,220 | **72.32% / 29.21%** | 69.95% / 25.99% | 7.53% / 6.14% | **3.04% / 3.02%** | 2.77% / 0 | 0 / 0 | **0 / 0** (by construction, with the hold) | **10,933 / 4,538** |
| 5,000 | **47.68% / 25.24%** | 46.54% / 17.96% | 7.53% / 6.14% | **3.04% / 3.02%** | 2.77% / 0 | 0 / 0 | **0 / 0** | **24,559 / 11,214** |
| 20,000 | **22.00% / 10.30%** | 20.54% / 3.40% | 7.53% / 6.14% | **3.04% / 3.02%** | 2.77% / 0 | 0 / 0 | 22.00% / 10.30% (above the cap) | 98,079 / 47,234 |
| 49,999 | **7.53% / 6.14%** | 6.49% / 0 | 7.53% / 6.14% | **3.04% / 3.02%** | 2.77% / 0 | 0 / 0 | 7.53% / 6.14% (above) | 245,113 / 119,271 |
| 67,000 | 3.23% / 3.02% | 2.23% / 0 | 3.23% / 3.02% | 3.04% / 3.02% | 2.77% / 0 | 0 / 0 | 3.23% / 3.02% (above) | 328,441 / 160,096 |

- 3,681 lives from 2017 on the whole series, and 1,058 from 2024 on the 72-block series.
- **Check:** a 50,000-sat payment gives 7.53% / 6.14% here, against 7.55% / 6.23% in `NO-REFUSALS.md` 2.5 (a different loader).
- **Both fetches** (rev369a L1):
  - The first draft's copies gave S23 (at 435) 3.37% / 3.02%, and 2,220 today 72.28% / 29.15%.
  - The 2026-12-20 copies give S23 at 436 (strict, no margin) 4.27% / 3.02%. S23 at 458 gives 3.04% / 3.02%.
  - So the strict size sits on a knife-edge, and a margin is needed.
- **Read the shares with the last column.** Every cell of "today" is a stretch in which keeping the payment costs the host at least 2.4 × (p − 330), more than p (0.1).

### 2.4 Host liquidity per member (B2)

- **Dedicated.** The host funds each channel with `channel_sat` + F. At S23 the lock per member is 101,765 + 79,176 = 180,941, which is **+78% capital**.
- **Competing.** F comes from the host's side while a covered payment is pending. A member that has received more than `channel_sat` − F − the commitment floor (1,315 at R = 5, #367) leaves no room for F: 42,735 at S50, 19,509 at S23 and 6,765 at S24. At SALL there is never room. **"Full cover" then holds only for a member's first 19,500 sat or so at S23.**
- `CLAIM-FUTURE.md` 3.3 counts F as locked "only while the payment is pending", which is the competing form. This note counts dedicated F for the whole life, because the competing form lapses. [DEVIATION] D-cover10-22.

### 2.5 B2's expected host cost per member per month

16-member factory, #367's break-even 670 sat a month at 5 sat/vB and 5% a year [B: #367 3.4]. Rates marked [A] [R, `model.py` C]:

| Option | Capital, dedicated, 5% / 10% | Honest closes | Griefing g = 0.1% / 1% a seat-month (each burns F) | Miner-colluding q = 0.1% / 1% / 5% (each takes F + 330) | Sum (5%, honest worst, g = q = 0.1%) |
|---|---|---|---|---|---|
| S50 | 233 / 466 | 0.01 .. 23 | 56 / 560 | 56 / 563 / 2,814 | 369 (+55% of 670) |
| **S23** | **330 / 660** | 0.01 .. 33 | 79 / 792 | 80 / 795 / 3,975 | **522 (+78%)** |
| S24 | 383 / 766 | 0.01 .. 38 | 92 / 919 | 92 / 922 / 4,612 | 605 (+90%) |
| SALL | 714 / 1,428 | 0.01 .. 71 | 171 / 1,714 | 172 / 1,717 / 8,586 | 1,129 (+168%) |

- The joining fee (up to 2,000 per factory in T1) less #367's break-even leaves 1,330 a seat. Less S23's capital, that is 1,000, which covers miner-colluding seats only up to q = 1.26% a seat-month. q has no data.
- **Units** (rev369b L4): this note counts g and q **per seat-month**. `CLAIM-FUTURE.md` 3.3 uses 0.1% to 1% **a year**, a factor of 12 lower. D-cover10-22.

---

## 3. Can a member with 0 sat steal F (B2)?

Per seat and factory, since a host commitment on chain ends the channel. p = 2,220 is the worst case; S23 numbers [R, `model.py` D].

### 3.1 Keeping unspent F: blocked by design
- The covered output's spends are:
  - the success leaf, now 2-of-2 (host-signed rungs under `SIGHASH_ALL`);
  - the host's timeout, returning p + F;
  - the revocation key path (revoked states only) [C: `channel.md` 4.3; `CLAIM-FUTURE.md` 3.1, 3.4].
- Every rung pays the member exactly today's plain-rung amount (`model.py --check` asserts it). **Gain: 0.**

### 3.2 A self-routed payment and a withheld fulfil
- **The lowest rung** gives **+313 sat** (the host-funded 330 anchor less rung 0's 17), exactly today's figure.
- **Burning the top rung** costs the member 1,560 and burns the host's 79,176: **griefing at 51 to 1**, with no gain to the member.
- The host also pays its own close each time (5,565 at 5 sat/vB, #367), as every forced close does today.

### 3.3 A member that mines, or colludes with a pool
- **The take:** F + p − 330 in fee, plus 660 kept, less p paid upstream, which is **F + 330 = 79,506 per seat and factory** at S23 (56,280 at S50, 171,723 at SALL).
- **Odds.** The top rung is valid from D/2; the take needs a block in the 72 blocks before the host's timeout. A 2% pool finds one 77% of the time, a 5% pool 98%. If no block is found, the try costs only routing fees.
- **Public broadcast** pays from a hash share of (p − 660)/(F + p − 330) = **1.9%**.
- **No pre-signed design removes this** without a consensus change (`CLAIM-FUTURE.md` 3.4a).
- **[U]:** no pool is known to rebate private high-fee transactions today.

### 3.4 Griefing the host's capital
- **Locking F** until the release deadline: at S = 1, one F per seat at a time.
- **Inflating the floor** (D-claimfloor-7) raises F up to A_max and the miner exposure to A_max + 330 (`CLAIM-FUTURE.md` 3.6).

### 3.5 Sybil seats
- n seats take **n × (F + 330) per factory life**: 1,272,096 for 16 seats at S23, 5.1 million for 64.
- The attacker pays n joining fees (at most 2,000 each in T1) and routing fees.

### 3.6 Host-side caps on B2

| Cap | Who can check it | Verdict |
|---|---|---|
| **S = 1 slot, A_max per payment** (terms, co-signed) | The member | **Works.** The only cap a member verifies |
| A smaller A_max | The member | Works, at less protection |
| Per factory: k covered payments pending | Host only | Weak (attacks are sequential) |
| Seasoning | The member, its own history | Weak; excludes the newcomer |
| A host budget per period | Host only | **Rejected as a member-facing promise:** "budget exhausted" cannot be verified |
| Lapse after j host commitments | On chain | **Rejected:** a thief lapses it with its own Sybil seats |
| Only while calm | Both | **Rejected:** the miner attack is best in calm |
| Pricing: q × (F + 330) a seat-month | — | Works up to q ≈ 1.26% within T1's room |

**Contrast with N** (rev369a D-cover10-7). B2's caps protect the member, so only member-verifiable caps count. N's concurrency limit (5.6) protects the **host**, so a host-only limit is acceptable there. [CRITICAL] D-cover10-6.

---

## 4. Build cost for 1.0

### 4.1 What B2 needs

| Area | Change |
|---|---|
| `channel.md` 4.5, 4.3 | The covered output holds p + 330 + F. A 2-of-2 success-leaf variant. A refund leaf |
| The host-presigned ladder | About 21 host rung signatures per covered payment per update (about 1.4 kB). The member checks every one |
| The host's HTLC-timeout (5.1, CN-12, CN-13) | Output 0 becomes p + F |
| `chan_rungs.c` (#354) | `gz_ch_claim_ladder` rewritten; `gz_ch_claim_ladder_ok` extended |
| Signer | A member rule for the new shape; a new host rule |
| Journal, restore | One record for the host's rung signatures. A seed alone no longer suffices |
| Towers | The claim blob is about 9.8 kB against 4.2 |
| Release gates | G2, G3, G4 and G5 extended |
| Terms | A_max and S, co-signed |
| Tests | Vectors, regtest, hostile cases, signet |

### 4.2 Size against the release gates, and what each delays

| Piece | Lines, code + tests [E] | PRs [E] | Depends on |
|---|---|---|---|
| Release gates G1–G5: #354 (+3,489 / −175, GitHub's count), #361 (+3,681 / −228), CE-2, CE-3, T-1 to T-3, the climb | 12,000–14,000 | 4 | — |
| **B2** | **6,000–9,000** | 3, plus a spec pass | #354's ladder, G2, G3, G5: the same files |
| **N fixed** | **2,000–4,000** | 2, plus a spec pass | The HTLC-timeout and CE-1 code of #354 and #361, the penalties, the tower's state blob and the hold. **Partly serial behind #354** |

**N fixed touches** (rev369a L4, rev369b L3):
- the spec: `channel.md` 4.6 (the term), 5.1, 7.3, 7.4, 10.3 and 11.2; `CLAIM-SAFETY.md` 1.5 and P-1; `payment.md` PM-15;
- `core/channel/chan_tx.c` and `chan_htlc.c` (the timeout shape);
- `chan_penalty.c` (no target-2 penalty on a destroyed output);
- `signer/chan_sign.c` and `policy.c` (one rule, at every commitment number);
- the tower's state blob (`signer/tower.c`; `channel.md` 11.2);
- `chan_claim.c` (the absolute hold);
- the host's destroy-and-CPFP policy and its upstream accounting;
- the cap term and its vectors;
- the overpay fail-back;
- the host-side limit;
- the restore of the destroying shape;
- vectors, a CI regtest and the HH cases of 6.4.

**What B2 would delay:** 3 to 6 weeks on 1.0's path [E]. **N fixed** would add 1 to 3 weeks, partly serial [E]. Hence 0.2's choice to build it after 1.0.

---

## 5. Alternatives and complements

### 5.1 Settle later in a spike

The member holds an arriving payment unreleased while the 72-block level is above its own top rate [M, `model.py` I]:

| Payment | Must wait, 2017–2026 / 2024–2026 | Failed back after 144 blocks | after 432 | Lives exposed: release any time → only when calm, 2017–2026 | 2024–2026 |
|---|---|---|---|---|---|
| 2,220 | 46.5% / 14.6% | 43.8% / 13.3% | 39.9% / 12.2% | 72.3% → 47.7% | 29.2% → 16.9% |
| 5,000 | 28.6% / 5.6% | 26.9% / 4.7% | 24.2% / 3.6% | 47.7% → 26.5% | 25.2% → 20.6% |
| 20,000 | 7.3% / 0.3% | 6.2% / 0.1% | 4.9% / 0 | 22.0% → 15.8% | 10.3% → 10.0% |
| 49,999 | 1.0% / 0.04% | 0.8% / 0 | 0.5% / 0 | 7.5% → 6.5% | 6.1% → 6.1% |

**Weak.** The host can wait until E. In 2017–2023-type markets it would fail back a quarter to two-fifths of coffee payments. And since keeping a payment is already a loss to the host (0.1), it guards mostly against spite. A person's setting at most (D-cover10-12).

### 5.2 Backing, 5.3 the coin reserve, 5.4 D = 288, 5.5 Fund A
- **Backing** (#347 4.3, #359 3) protects only with a balance; a 0-sat member has none.
- **The coin reserve** (about 66,700 sat on chain, #359 5.3) is an advanced opt-in, the designer's "unlimited deposit insurance".
- **D = 288** halves the 2024–2026 exposure of mid-size payments (20,000: 10.3% → 3.4%; 49,999: 6.1% → 0). It barely changes small ones, and is not available before #354's C_EXT_MAX change and I-2.
- **Fund A** (`CLAIM-FUTURE.md` 2): after the fee-paying tower; not 1.0.

### 5.6 N, the no-retain timeout ("N fixed", after both reviews)

**The rule** [P]:
- **Shape.** For a payment the host offered the member, with `amount_msat` / 1000 (rounded down) **at most `noretain_cap`**, the host's HTLC-timeout transaction pays output 0 to an `OP_RETURN` carrying output 0's value instead of the host's second-stage script.
  - Output 0's script is exactly the one byte `6a`.
  - The 330-sat keyed anchor stays. It is needed for the 65-byte minimum: the transaction is 104 non-witness bytes with the anchor and 61 without (rev369b M3).
  - Version 3, zero fee, as today.
  - The member co-signs it under `SIGHASH_ALL` and signs only this shape [C: `channel.md` 4.3, 5.1, CN-12].
- **The cap is a fixed channel term,** `noretain_cap`, co-signed at creation like D and A_max, the same at every commitment number. **10,000 sat for 1.0's successor** (D-cover10-10; rev369a M3, rev369b M2).
  - Both sides build identical bytes from the same term (CN-13).
  - A floating "p_min − 1" cannot work. The two sides could compute different shapes, and a member could raise its announced floor to widen its griefing reach.
  - Payments between the cap and p_min are protected by neither N nor the ladder's top rung on a high day. They keep 0.1's economics: keeping one costs the host more than the payment.
- **The signer rule:** every HTLC-timeout of a covered payment, at **every** commitment number, has the destroying shape. A later update cannot turn a payment back to the returning shape.
- **The absolute hold** (rev369a M2, rev369b H1). On the **member's** commitment the host's timeout for a received payment is a single-key leaf with no pre-signed transaction (`channel.md` 4.3), which N cannot reach.
  - So while the member's latest commitment carries a released, unsettled covered payment, the member never publishes that commitment by any path: no P-1, no user override (D-claimsafe-17), no leave-alone, and none of `CLAIM-SAFETY.md` 1.5's table.
  - The leave-alone exit goes to the channel output and waits (the drop).
  - This costs the member nothing the host can gain. Under (b′) P-1 practically never fires anyway (`CLAIM-SAFETY.md` 1.5).
  - The alternative, a 2-of-2 received-payment timeout leaf with a member-signed destroying HTLC-timeout, departs from simple taproot channels' scripts and grows the blob. [OPTIONS] D-cover10-18.
  - **With the hold, N survives.** The host's commitment is covered by the signed shape, and the member's commitment never goes on chain while it matters.
- **The overpay fail-back** (rev369b M1). PM-15 accepts an HTLC `amount_msat` above `amt_to_forward`, so a host could offer a 9,000-sat invoice as a 10,001-sat HTLC to escape the cap.
  - The member fails back (does not release) any payment whose invoice amount is at most the cap but whose HTLC amount is above it.
  - An amountless invoice is covered up to the cap by the HTLC amount.
  - [DEVIATION] from PM-15, D-cover10-20.
- **The host's destroy policy** (rev369a H1 (b)). The host broadcasts the destroy as soon as it is valid, at max(h, conf + D). It raises the child's fee so the destroy confirms before its upstream expiry less a margin: about 152 blocks under (b′), from the route-hint delta 342 = 46 + 152 + 144.
  - Why the policy is needed: the member always knows the preimage, and its success leaf on the host's commitment has no expiry. A host that skips the destroy hands p to a sender-member pair who were refunded upstream.
  - A host that knows the preimage never broadcasts the destroy (a host rule; it gains nothing). [OPTIONS] D-cover10-21.
- **The host-side limit** (rev369a H1 (a)). At most **k = 1** pending covered incoming payment per seat.
  - A second sub-cap payment for the same seat waits upstream (held) until the first settles, which takes seconds, or is failed.
  - It protects only the host, so the member need not verify it.
  - It is a host term, disclosed (class F, like R22, under #359). [OPTIONS] D-cover10-19.

**What it does.**
- **On the host's commitment, no host can keep a payment below the cap, whatever the fees, and no miner can collect it.** The host can still let the member's claim confirm when fees fall, or destroy the payment at D. Neither gains it anything.
- **It removes 0.1's profitable exceptions below the cap.** A mining host's slack block, or a dead or host-run tower, now leads to destruction, not to profit.
- **No capital, no host-presigned rungs, no claim-blob change.** A small restore change: the shape is rebuilt from the term.

**What it costs: N's griefing, priced per seat** (rev369a H1, rev369b H2) [R, `model.py` E].
- **The bound per seat and factory** is min(Σ pending sub-cap payments, the receiving room) + the destroy fees + the close.
  - The member accepts up to 4 pending incoming payments (`max_accepted_htlcs`, L3). The room is 100,000 − 1,315 = **98,685** (#367).
  - Each destroy is its own 332-vB package (TRUC allows one unconfirmed parent per child).
  - **New under N is only the destroyed value.** The destroy fee replaces the timeout fee the host pays today, and the close is today's.
- **The attacker's cost is about zero:** one seat (a joining fee of at most 2,000 in T1) and routing fees. Its payment is refunded upstream, and it needs no on-chain action: going silent is enough, and that looks exactly like an honest phone.

| Cap | k | Destroyed (new) | Absolute per incident at 5 sat/vB | at 50 | at 436 (2023 peak) | 16 seats at 5 sat/vB | Per member a month, g = 0.1% / 1% | g that fills the 1,330 room |
|---|---|---|---|---|---|---|---|---|
| **10,000** | **1** | **10,000** | **17,225** | 82,250 | 640,020 | 275,600 | **17 / 172** | **7.7%** |
| 10,000 | 4 | 40,000 | 52,205 | 162,050 | 1,104,276 | 835,280 | 52 / 522 | 2.5% |
| 49,999 | 1 | 49,999 | 57,224 | 122,249 | 680,019 | 915,584 | 57 / 572 | 2.3% |
| 49,999 | 4 | 98,685 | 110,890 | 220,735 | 1,162,961 | 1,774,240 | 111 / 1,109 | 1.2% |
| 66,999 | 1 | 66,999 | 74,224 | 139,249 | 697,019 | 1,187,584 | 74 / 742 | 1.8% |
| every untrimmed | 4 | 98,685 | 110,890 | 220,735 | 1,162,961 | 1,774,240 | 111 / 1,109 | 1.2% |

- **Stretch cases for the destroy** [M, `model.py` H2]. The host confirms the destroy at the cheapest block of its 152-block window, so it pays the highest level held for 152 blocks in the life:
  - 2024–2026: median 3, p90 60 and worst 236 sat/vB, which is 78,352 per destroy at the worst;
  - 2017–2026: median 25, p90 224 and worst 831 sat/vB, which is 275,892 per destroy at the worst.
  - Today the host pays the same fee for its timeout in the same window, out of the p it recovers.
  - After the upstream expiry, deterrence costs more: the host must outbid a member willing to pay up to p − 330. Hence the policy's deadline.
- **The honest loss** (rev369b M4). A phone silent between commit and settle past the host's deadline makes the host destroy p. That is 25 payments a month × the silent rate × min(cap, 10,000) = **2.5 / 25 / 250 sat per member a month** at 1e-5 / 1e-4 / 1e-3.
  - The rate has no source. The gates lengthen the window: G3 waits up to 10 minutes for a second tower, and mobile systems suspend apps within seconds.
  - **It must be measured on signet before N is adopted** (#367 7). At 1e-3 it is 37% of #367's break-even.
- **The one-slot form** (rev369b 2): the destroying shape only in the update just before the member's fulfil, by a per-payment flag the member checks.
  - Griefing per seat is one cap, as with k = 1, and the honest window shrinks to the N mark through the fulfil, G3's wait included.
  - It needs a protocol flag and an extra update per release, so it is larger to build (3,000–5,000 lines [E]). Kept as an option (D-cover10-19).
- **Revoked host states** (rev369a L3). Under N, output 0 of a revoked state's timeout is unspendable, so the target-2 backstop is gone. After D the host can spite-destroy a payment the member is owed if the target-1 penalty has not confirmed.
  - The host gains nothing. But the spec pass must state that target 1 alone confirms within D in the profile's design market.
  - [OPTIONS] D-cover10-25; HH-N11.
- **Multi-part payments** (rev369b L5). Under PW-17 the host gathers parts and offers the member **one** payment, so parts below the cap do not arise on the member's channel. The only multi-payment case is several concurrent payments, which k bounds. MT-71's later local multipath must apply the cap per part and k per seat.

**Flaws looked for, after the reviews** [R]:

| Path | Result |
|---|---|
| Success leaf (host's commitment) | Member key + preimage: blocked |
| Member's commitment | **Closed by the absolute hold** (or the script change) |
| Overpaying past the cap | **Closed by the fail-back** |
| An older state | A revoked state without the payment brings the `to_local` penalty. With it, see revoked states above |
| Cooperative close | Needs no pending payments: blocked |
| Renegotiation | Blocked by the signer rule at every commitment number |
| Host skips the destroy | The sender-member pair collects p: **the policy is required** |
| Several sub-cap payments at once | Bounded by k (or 4 × cap without it) |
| Trimmed payments | Unchanged: fee on chain, never the host's |

### 5.7 Strict mode
Refusing everything below p_min (D-wayout-9) loses nothing and refuses the coffee payer. A person's setting only.

### 5.8 The options compared

Per seat, 5 sat/vB unless stated [R, `model.py` K, E, J]:

| Option | Can a host profit from keeping a small payment? | Member-facing claim | Host capital | Griefing per seat and factory: absolute; new | Honest cost, member-month (silent 1e-4) | Build on 1.0's path [E] |
|---|---|---|---|---|---|---|
| **Today + the exceptions** (gates, floor, LH-1) | Only with every tower down and the phone off for a day (p above about 5,400–9,100), or a mining host with room in its own block | "Keeping costs your host more than the payment", with the exceptions disclosed | 0 | close + timeout fee; p recovered | 0 | the gates |
| **N fixed, cap 10,000, k = 1** | No, below the cap | "Can't keep any payment below 10,000, whatever the fees" | 0 | **17,225; 10,000** | 25 (250 at 1e-3) | +2,000–4,000, 2 PRs, partly after #354 |
| N fixed, cap 10,000, no limit | No, below the cap | As above | 0 | 52,205; 40,000 | 25 | as above |
| N fixed, cap 49,999, k = 1 | No, below the cap | Below 49,999 | 0 | 57,224; 49,999 | 25 | as above |
| N on every untrimmed payment | No | Every untrimmed payment | 0 | 110,890; 98,685 | 25 | as above |
| N one-slot, cap 10,000 | No, below the cap | As N fixed | 0 | 17,225; 10,000 | less (shorter window) [A] | +3,000–5,000, a protocol flag |
| B2 at S23 (F = 79,176) | Above r_c only; a member with a pool profits | "Covered while F fits" | +79,176 a channel | 79,506 to a pool | capital 330 | +6,000–9,000, 3 PRs |
| Settle later in a spike | As today | As today; fails back a quarter to two-fifths of small payments in 2017–2023 markets | 0 | as today | 0 | small |
| A host-side limit k = 1 alone (no N) | As today (G1 already allows one release at a time) | As today | 0 | as today | 0 | small |
| **Today + backing + reserve opt-in; N fixed after 1.0** (recommended) | As today in 1.0; no below the cap once N lands | 6.2's 1.0 claim, then the N claim | 0 | as today, then 17,225; 10,000 | 0, then 25 | the gates |
| B2 + N | No below N's cap; B2 adds 660 against spite | Covered | +F | pool take + N's | 25 + capital | both |

**Reading it.**
- The host-side limit is worthless alone and essential with N.
- Settle-later protects against spite only.
- B2 buys the least per unit of cost.
- N fixed with k = 1 is the best form of N. It buys a cleaner claim and removes two narrow profitable cases, at a certain honest loss and a priced griefing cost.

---

## 6. Recommendation, the claims, the owner's questions, the tests

### 6.1 Recommendation

1. **1.0 ships the gates G1–G5, LH-1, backing and the reserve opt-in. No B2 and no N on 1.0's path.**
   - Keeping a withheld payment already costs a host more than the payment, in every market (0.1).
   - The exceptions are narrow and disclosed: every tower down with the phone off for a day, and a mining host with room in its own block.
2. **N fixed is the first SAFE item after 1.0.** It is a fixed, co-signed `noretain_cap` of 10,000; k = 1 host-side; the absolute hold; the overpay fail-back; the destroy policy. Its preconditions:
   - signet counters for the silent-phone rate (5.6);
   - a SAFE spec pass on `channel.md` 4.3 (the hold's note), 4.6, 5.1, 7.3, 7.4, 10.3 and 11.2, `CLAIM-SAFETY.md` 1.5 and P-1, and `payment.md` PM-15;
   - the CI regtest and the HH cases of 6.4;
   - two reviews.
   If the owner prefers, it can be built beside the gates and enter 1.0 only if it clears every gate before they do. It must never delay 1.0 (Q1 (b)).
3. **B2 is not a default, ever.** If offered, it is an optional host term sized at S23 (458, F = 79,176), with A_max disclosed as the host's worst case per seat.
4. **Trimmed payments stay trimmed** (D-claimfuture-9). **Settle-later** is a person's setting at most.

### 6.2 The public claims

No "trust" and no "staking"; residuals are an "economic floor".

**For 1.0 (today's design plus the gates):**

> **Your host can't make money by keeping a payment you received.** To keep one it would have to outbid your own claim on the network, which costs more than the payment is worth. The exceptions are shown in the app: all of your watchtowers and your phone offline for about a day, or a host that mines blocks itself. In a long fee spike, network fees can take most of a small payment, as they would on chain. They go to miners, not to your host. That remaining risk is our **economic floor**: at most one payment per channel at a time, shown before you receive.

**Once N fixed is merged and tested** (bracketed figure = the cap):

> **Your host can never keep a payment below [10,000] sats that you received, whatever the network fees.** If it stops cooperating, such a payment can only be claimed by you or destroyed. For larger payments, keeping one costs your host more than the payment is worth (exceptions shown in the app). In a long fee spike, network fees can take most of a small payment, as they would on chain. That is our **economic floor**, shown before you receive.

The first claim relies on 0.1. Its sizes are estimates until HH-N14 and HH-N15 measure them in CI. Until then it is safe to say "keeping a payment costs your host more than the payment, by our estimates".

### 6.3 Questions for the owner

1. **What ships in 1.0 against host theft of small payments?**
   - (a) Today's package with 6.2's 1.0 claim; N fixed after 1.0. (**Recommended:** keeping already costs the host more than the payment; N's honest loss is unmeasured; 1.0 is not delayed.)
   - (b) N fixed built beside the gates, in 1.0 only if it clears every gate first.
   - (c) B2 at S23, F = 79,176, as a host term.
   - (d) B2 at S50, F = 55,950.
2. **N's cap, when built.**
   - (a) 10,000, a fixed co-signed term. (**Recommended:** coffee-size; griefing 10,000 new per seat.)
   - (b) 49,999, fixed.
   - (c) Every untrimmed payment, up to the room (98,685 per seat).
   - (d) A per-host term between 10,000 and 49,999, co-signed and shown on the join screen.
3. **N's griefing bound.**
   - (a) A host-side limit of k = 1 pending covered payment per seat, a disclosed host term. (**Recommended:** cheap, and needs no member check.)
   - (b) The one-slot protocol flag (one cap per seat, and a shorter honest window, at 3,000–5,000 lines).
   - (c) None: up to 4 × cap per seat.
4. **The member's own commitment under N.**
   - (a) The absolute hold for released covered payments: no P-1, no override. (**Recommended:** it costs the member nothing the host can gain, and P-1 rarely fires under (b′).)
   - (b) A 2-of-2 received-payment timeout leaf with a pre-signed destroying timeout (a script departure and a larger blob).
5. **A payment overpaid past the cap.**
   - (a) The member fails it back when the invoice amount is at or below the cap. (**Recommended:** closes the host's escape; rare for honest senders.)
   - (b) Accept it as uncovered and show it.
   - (c) Decide by the invoice amount through the one-slot flag.
6. **Who carries N's costs** (honest 2.5 to 250 sat per member a month; griefing 17 to 172 at k = 1)?
   - (a) The host, priced in the joining fee. (**Recommended:** fits T1's 1,330 room up to g ≈ 7.7%.)
   - (b) Members, through a seat deposit (excludes the newcomer).
7. **Towers under N.**
   - (a) Keep the climb (G-1, G-5). (**Recommended:** the member keeps at least 660 against spite, and destroys will happen.)
   - (b) A patient mode, which risks a spiteful destroy at D.
8. **The 1.0 public claim.**
   - (a) 6.2's 1.0 text. (**Recommended:** true by 0.1, with the exceptions named.)
   - (b) A shorter form linking to the in-app disclosure.
   - (c) Only #359's economic-floor text, with no cost statement.
9. **B2, if it is ever offered.**
   - (a) Never as a default; an optional host term at S23 = 458 (F = 79,176). (**Recommended.**)
   - (b) S50 (55,950), smaller and cheaper, but it does not cover 2023.
   - (c) Not at all.

### 6.4 Tests N needs, failing first (for the N PRs; none is run by this note)

| ID | Case | Expected |
|---|---|---|
| HH-N1 | The host asks for the returning shape for a sub-cap payment | The member refuses to co-sign; nothing is signed; the channel fails (13.3) |
| HH-N2 | A later commitment number re-shapes a covered payment's timeout | Refused by the signer rule at every number |
| HH-N3 | `amount_msat` at cap − 1, cap and cap + 1 sat, and cap × 1000 + 999 msat | Covered, covered, returning, covered (rounded down); both sides build identical txids (CN-13) |
| HH-N4 | The member withholds its fulfil on one sub-cap payment | The host goes on chain, broadcasts the destroy at max(h, conf + D) and confirms it before the upstream expiry less the margin; then it fails upstream; its books show −p − fees |
| HH-N5 | Several sub-cap payments withheld at once | Without k: all destroyed by one close, at most min(4 × cap, room). With k = 1: the second is held upstream until the first settles, and is never offered concurrently |
| HH-N6 | The member's success claim after the host's upstream has timed out, racing the destroy | The policy confirmed the destroy first. With the destroy deliberately delayed, the member collects p: logged as the policy's failure |
| HH-N7 | The destroy package under-bid in a stretch | The host raises the child's fee before the deadline and the destroy confirms in the window |
| HH-N8 | A host that learned the preimage | The host engine never broadcasts the destroy. A tampered host can still destroy (spite at a cost), with no gain |
| HH-N9 | The member's commitment with a released covered payment | No path publishes it (P-1, override, leave-alone and every row of `CLAIM-SAFETY.md` 1.5). A tampered wallet that publishes it shows the host's direct timeout returning p: the documented residual |
| HH-N10 | Invoice 9,000 with HTLC 10,001; invoice 9,000 with HTLC 10,000; an amountless invoice with 10,000 and 10,001 | Failed back without release; covered; covered; returning |
| HH-N11 | A revoked host commitment with a sub-cap payment, target 1 delayed, the N-timeout published at conf + D | The output is destroyed; the host gains nothing; the profile's target-1 timing check holds |
| HH-N12 | Restore from seed and journal with a covered payment pending | The destroying shape is rebuilt from the term; txids match |
| HH-N13 | A phone silent past the deadline (honest) | The host destroys. Signet counters record the event by cause (the silent rate, 5.6) |
| HH-N14 | **Regtest, in CI** (no bitcoind on this server) | The builder's real bytes, on Core 28.0 and the current release, with `-acceptnonstdtxn=0`. `testmempoolaccept` of the N-timeout alone is rejected (zero fee). `submitpackage` with its anchor child is accepted and reaches a second node over p2p (1p1c). The conflict with the member's success rung follows TRUC replacement. The package is mined. Negative case: without the anchor (61 bytes), `tx-size-small`. A `-datacarrier=0` node rejects it (documented). The measured vsizes of the timeout, N's timeout and the child are checked against 196 / 163 / 169 |
| HH-N15 | **Regtest, in CI: today's outbid** (backs 0.1) | With the member's top rung in the mempool, the host's timeout package is rejected below the rung's feerate or below p − 330 + the incremental fee, and accepted above both |
| HH-N16 | The host-side limit k = 1 | The term is disclosed. The second sub-cap payment waits and settles after the first, and is never refused by the member |

Draft 1's three cases stay: the host asking for the returning shape (HH-N1), the member withholding its fulfil (HH-N4), and a host destroying after it learned the preimage (HH-N8). B2's tests are in 4.1.

---

## 7. Decisions (none adopted)

- `D-cover10-1 [UNCLEAR] What "2023-level spikes" means — position: read literally "through 2023" includes 2017's 932 — options: the 2019–2023 peak (436 on the committed series; 435 on the first draft's copies); 2018–2023, 458; through 2023 including 2017, 932 — choice: the 2019–2023 peak + 5% = 458, which equals 2018's peak, so both readings meet; 932 shown — revisit with the owner (Q9).`
- `D-cover10-2 [DEVIATION] B2 against the designer — position: he places close costs on the LSP and host money at stake as a client-imposed reserve and the inversion's coverage, but never has the LSP fund a client's claim fee — options: within his design; an extension — choice: an extension, labelled so — revisit if B2 is ever adopted.`
- `D-cover10-3 [UNCLEAR] The designer on a zero-balance client's incoming payment — position: his only words on LSP-offered HTLCs are the LSP enforcing its timeout (1143/27:9); 1143/21:21's "garnished" is about HTLCs the client offered — options: he accepts the loss; he is silent — choice: silent; 1242/2:673-676 (account balance, to miners) is the nearest principle — revisit if a later source of his speaks to it.`
- `D-cover10-4 [OPTIONS] B2's size, if ever built — options: S50 55,950; S23 (458) 79,176; S24 (530) 91,920; SALL (979) 171,393 — choice: S23; SALL exceeds the channel, and S24 buys 2024's halving week (3.0% → 0 of 2024–2026 lives) for 12,744 more a channel — revisit after 1.0, with signet data.`
- `D-cover10-5 [OPTIONS] F dedicated or competing with the receiving room — options: dedicated (+78% capital at S23); competing (lapses after about 19,500 received at S23) — choice: dedicated if B2 is offered — revisit with the host's capital data (#367 6).`
- `D-cover10-6 [CRITICAL] B2's miner bounty — position: a member that mines or colludes with a pool takes F + 330 per seat and factory (79,506 at S23); public broadcast pays from a 1.9% hash share; a 2% pool succeeds 77% of the time; Sybils multiply it — options: offer with A_max disclosed and priced; a smaller A_max; seasoning; not in 1.0 — choice: not in 1.0, and never as a default — revisit with a covenant soft fork or data on pool rebates.`
- `D-cover10-7 [OPTIONS] Host-side caps on B2 — options: S = 1 and A_max; per-factory concurrency; seasoning; a budget; lapse after j commitments; only while calm; pricing — choice: S = 1, A_max and pricing; B2's caps must be member-verifiable, unlike N's host-protective limit (D-cover10-19) — revisit at a B2 spec pass.`
- `D-cover10-8 [OPTIONS] [CRITICAL] N in 1.0 — position: N fixed removes a host's ability to keep a payment below the cap, which today is already a loss except in two narrow cases (D-cover10-17), at a certain honest loss (p per honest timeout, rate unmeasured) and a priced griefing (10,000 new per seat at k = 1) — options: in 1.0 on the path; beside the gates, in 1.0 only if ready first; first SAFE item after 1.0; never — choice: first SAFE item after 1.0, after signet measures the silent rate, a spec pass, the CI regtest, the HH cases and two reviews (Q1) — revisit when signet counters exist.`
- `D-cover10-9 [DEVIATION] N against the designer's LSP-offered HTLCs — position: "it can enforce the timeout on HTLCs it offered to the client" (1143/27:9) assumes the timeout restores the LSP's funds; under N it still enforces the timeout but destroys the value below the cap — options: keep his assumption; N — choice: N when built; it serves 1143/1:12 and extends 1242/2:673-676 — revisit with measured silent rates.`
- `D-cover10-10 [OPTIONS] N's cap — position: both sides build identical bytes, so the cap must be a fixed co-signed term, never p_min − 1 (rev369a M3, rev369b M2) — options: 10,000 fixed; 49,999 fixed; every untrimmed (up to the room); a per-host term in [10,000, 49,999] — choice: 10,000 fixed, tested on amount_msat / 1000 rounded down, with vectors at cap − 1, cap and cap + 1 — revisit with signet data (Q2).`
- `D-cover10-11 [UNCLEAR] Relay of a value-carrying OP_RETURN — position: by both reviews' reading of Bitcoin Core's source, an unspendable output has dust threshold 0 and NULL_DATA has no value rule; the transaction keeps its 330 anchor for the 65-byte minimum (104 bytes; 61 without); a "fee-only" form still needs a 0-value OP_RETURN output and is then a miner bounty — options: OP_RETURN with the value; a 0-value OP_RETURN with the value as fee — choice: with the value, script 6a; HH-N14 runs in CI on Core 28.0 and the current release — revisit if policy changes, or for -datacarrier=0 and other implementations [U].`
- `D-cover10-12 [OPTIONS] Settle later in a spike — options: a protection rule; a person's setting; not at all — choice: a person's setting at most; it fails back 24% to 44% of 2,220-sat payments in 2017–2026 markets and guards only against spite, since keeping is already a loss — revisit if the host's moment is ever taken away.`
- `D-cover10-13 [OPTIONS] The 1.0 combination — options: today's package; + N; + B2; + N + backing + reserve opt-in — choice: the gates, LH-1, backing and the reserve opt-in in 1.0; N fixed after 1.0; B2 never by default — revisit when the owner answers 6.3.`
- `D-cover10-14 [OPTIONS] The public claim — options: 6.2's 1.0 claim (cost-based, exceptions named); a shorter form; #359's floor text only; the N claim (only once N is merged) — choice: 6.2's 1.0 claim, then the N claim — revisit when HH-N14/N15 measure the sizes (Q8).`
- `D-cover10-15 [UNCLEAR] Rates assumed — position: 25 small payments a member a month; crashes 1/1.3M to 1/60k a payment; silent phones 1e-5 to 1e-3 a payment (widened, rev369b M4); griefing g 0.1% to 1% and miner-colluding q 0.1% to 5% a seat-month — options: these; measured — choice: these, as ranges; N waits for the signet silent rate — revisit with signet counters (#367 7, #310 1.5).`
- `D-cover10-16 [OPTIONS] Towers under N — options: keep the climb; a patient mode — choice: keep the climb (destroys will happen under the deterrence policy) — revisit with signet data.`
- `D-cover10-17 [CRITICAL] Today's theft is spite at a loss (new, rev369a M1 extended) — position: to keep p the host's timeout package (about 365 vB [E]) must confirm while the market is above p's top rate or replace the member's live top rung, so it pays at least 2.4 × (p − 330), more than p for every untrimmed payment even with its commitment sunk; profitable only with every tower down and the phone off for about D (p above about 5,400–9,100 at 5 sat/vB), or for a mining host with room below p/196 in its own block — options: rely on it for the 1.0 claim; do not rely on it until measured — choice: rely on it, worded "by our estimates" until HH-N14/N15 measure the sizes in CI — revisit at that regtest.`
- `D-cover10-18 [OPTIONS] N and the member's own commitment (rev369a M2, rev369b H1) — position: on the member's commitment the host's timeout is a single-key leaf N cannot reach — options: the absolute hold (no P-1, no override, no path) for released covered payments; a 2-of-2 received-payment timeout leaf with a pre-signed destroying timeout — choice: the absolute hold; it costs the member nothing the host can gain, and P-1 rarely fires under (b′) — revisit at N's spec pass (Q4).`
- `D-cover10-19 [OPTIONS] N's griefing bound (rev369a H1, rev369b H2) — position: up to 4 sub-cap payments pending per seat (L3), so min(4 × cap, room) per seat — options: a host-side limit k = 1 (a disclosed host term, class F); the one-slot flag (rev369b 2); none — choice: k = 1; one-slot kept for later if the honest window matters — revisit with signet data (Q3).`
- `D-cover10-20 [DEVIATION] N's overpay fail-back against PM-15 (rev369b M1) — position: PM-15 (BOLT 4) accepts an HTLC above amt_to_forward, which would let a host lift a payment past the cap — options: fail back a payment whose invoice is at or below the cap and whose HTLC is above it; accept it uncovered; the one-slot flag by invoice amount — choice: fail back; rare for honest senders — revisit with signet data (Q5).`
- `D-cover10-21 [OPTIONS] The host's destroy policy (rev369a H1 (b)) — position: under N the host loses p either way; the destroy only denies a sender-member pair the payment — options: always destroy, confirmed before upstream expiry less a margin; destroy only when cheap — choice: always, broadcast at validity and CPFP to confirm within about 152 blocks; priced with the stretch cases (78,352 per destroy at 2024–2026's worst life) — revisit at N's spec pass.`
- `D-cover10-22 [DEVIATION] Units and capital against CLAIM-FUTURE.md (#356) (rev369b L4) — position: #356 counts griefing per year and F only while pending; this note counts per seat-month and dedicated F for the whole life — options: align with #356; keep, labelled — choice: keep, labelled; the competing form lapses after about 19,500 received at S23 — revisit if B2 is ever specified.`
- `D-cover10-23 [DEVIATION] N's mechanism against the designer's small-balance promise (rev369a L2, rev369b L1) — position: his promise is about the account balance and its mechanism is "go to miners" (1242/2:1102-1105); his burns are fee burns (1143/13:38, 1143/16:263-264) — options: pay the value as fee; destroy it — choice: destroy, so no miner collects it (removing B2's bounty) — revisit with a covenant soft fork.`
- `D-cover10-24 [DEVIATION] Sizes with a 5% margin and a committed series (rev369a L1, rev369b L2) — position: the first draft's copies are lost; the 2026-12-20 copies read 436 and 504, and the strict S23 sits on a knife-edge (4.27% against 3.37%) — options: strict peaks; peak + 5% — choice: peak + 5% (458 / 530 / 979), from tools/cover10/feeseries.csv with its source hashes; both fetches quoted — revisit as the series grows.`
- `D-cover10-25 [OPTIONS] Revoked host states under N (rev369a L3) — position: a destroyed output has no target-2 backstop — options: require target 1 to confirm within D in the profile's design market; keep target 2 by a different shape — choice: state the target-1 requirement in the spec pass and test it (HH-N11) — revisit at N's spec pass.`

---

## 8. Honest limits

- **The fee history is two saved series** (section 9): group averages, not block minima (#368 5). 2024 uses the 72-block series.
- **The life model assumes a payment released at a life's start** (the worst case).
- **0.1's sizes are byte counts**, not measurements (HH-N14, HH-N15). Its argument assumes a live top rung in miners' mempools, which is why the dead-tower case is an exception.
- **Every rate in 2.5 and 5.6 is assumed** (D-cover10-15). No member has yet withheld a fulfil and no host has been griefed; the silent-phone rate is unmeasured.
- **B2's and N's build sizes are estimates.**
- **N is reviewed once and amended here.** A second round may find more.
- **Pool collusion has no data.**

---

## 9. Reproducing

- `python3 -I tools/cover10/model.py` prints every table: J (keeping costs), A to F (sizing, rung split, B2's host cost, attack payoffs, N's griefing, build sizes), K (the options compared), and G to I (levels, zones, lives and the host's cost, the destroy's stretch, settle-later). It reads `tools/cover10/feeseries.csv` and takes about 7 seconds.
- `tools/cover10/feeseries.csv` keeps only `avgHeight`, `timestamp` and `avgFee_50` of mempool.space's `/api/v1/mining/blocks/fee-rates/all` (from 2017) and `/3y` (from 2024), fetched 2026-12-20, the copies #368 reads. Its header carries the source files' sha256 (`ace25d4c…`, `7716ac63…`).
- `python3 -I tools/cover10/model.py <all.json> <3y.json>` runs on other saved copies. It flags peaks that differ from the committed ones.
- `python3 -I tools/cover10/model.py --check` asserts:
  - F = 55,950 / 53,170 / 48,170 at the 50,000 floor, and 75,105 at 435;
  - the options' margins;
  - the member's take equals today's plain rung;
  - that keeping costs more than p for every untrimmed payment up to 1,000,000;
  - the byte arithmetic;
  - N's per-seat bound;
  - #368's zone bounds;
  - the sliding helpers.
- Standard library only. Nothing is fetched.

---

## 10. Changes, fix round 1 (rev369a, rev369b)

| Finding | Fix |
|---|---|
| a-H1, b-H2: griefing bound, host indifference, unpriced | 5.6: per seat min(Σ pending, room) + destroy fees + close; host-side k = 1; the destroy policy; stretch cases (H2); priced per member-month; "nobody can profit" made conditional (0.3). D-cover10-19, -21 |
| a-M1: theft counted as opportunity | 0.1, 2.3's cost column, model J. Extended: the host's timeout must outbid the member's top rung, so even a sunk commitment leaves a loss. D-cover10-17 |
| a-M2, b-H1: the member's commitment | The absolute hold (5.6); HH-N9; the N column labelled "by construction, with the hold". D-cover10-18 |
| a-M3, b-M2: cap determinism | Fixed co-signed `noretain_cap`, 10,000; the signer rule at every number; HH-N2, HH-N3. D-cover10-10 |
| b-M1: overpaying past the cap | The fail-back; HH-N10. D-cover10-20 |
| a-L1, b-L2: knife-edge, drift | Peak + 5%; the series committed with its hashes; both fetches quoted. D-cover10-24 |
| a-L2, b-L1: the designer's words | 0.3, 1.1, 1.3 reworded: the nearest principle, an account balance, to miners; N's mechanism differs. D-cover10-23 |
| a-L3: revoked states | 5.6; HH-N11. D-cover10-25 |
| a-L4, b-L3: N's build | 2,000–4,000 lines, 2 PRs, partly serial; files listed (4.2) |
| b-M3: relay and the regtest | The anchor kept (65 bytes), script `6a`, the fee-only form is a bounty; HH-N14 in CI with every case both reviews list. D-cover10-11 |
| b-M4: the silent rate | Widened to 1e-3; N waits for signet counters. D-cover10-15 |
| b-L4: units against #356 | Labelled. D-cover10-22 |
| b-L5: multi-part payments | Restated under PW-17 and MT-71 (5.6) |
| a-N1 | `channel_sat` − F − the commitment floor (1,315) |
| a-N2 | "up to the receiving room" (98,685), not 200,000 |
| a-N3 | Output 0's script is `6a` |
| b nits | The N column is computed against the cap; #354's count cited as GitHub's +3,489 / −175 |
