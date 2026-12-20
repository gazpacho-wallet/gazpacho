# Payout fee setting: the numbers, from fee history

Design study, 2026-12-20, job `feestudy`. **SAFE lane, documents only** (it proposes the numbers of an automatic spending limit in the exit engine's payout procedure, `spec/exit.md` 6.4a). No spec text, code or test is changed. Proposed, for review and the owner.

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

It answers the owner's follow-up to D-solospec-13 (`SOLO-TREE.md` 5): the layered payout top-up setting of the owner's mockup, with presets Off / Low / Normal / High. Each preset is the lower of a share of the payout and a hard sat limit, under a sat/vB ceiling. It raises only after the payout has been stuck N blocks, never outbids a hold by itself and signs no raise in advance. "Off" makes one try and then asks. The host (the LSP) prepays a rate R on every tree transaction and payout as a factory term, so that members top up only for spikes above it. The mockup's numbers were placeholders. This note sets them from public block fee history.

Marks: **[M]** measured here from public block data (section 2); **[C]** spec on main at `84bf6441`; **[P]** another implementation's source or docs (section 7); **[R]** reasoned or computed here.

## Contents

0. The answer
1. What is being set, against today's rule
2. The model, and what the data can carry
3. The one number that decides: the highest rate a preset can reach
4. The presets, payout by payout
5. R: what the host pays and what it buys
6. What fee history cannot settle
7. Prior art
8. Decisions
9. Reproducing

---

## 0. The answer

**Recommended presets** (D-feestudy-1). A preset's automatic limit on one payout is the lowest of its three numbers: the share of the payout, the sat limit, and the fee that reaches the rate ceiling. It never exceeds rule (iv)'s 25% (`exit.md` 6.4a step 3). The absolute fee cap still judges every child.

| Preset | Share of the payout | Sat limit | Rate ceiling | Raises after stuck | Mockup's placeholders (share / sats / ceiling / blocks) |
|---|---|---|---|---|---|
| Off | none: the anchor-only child, then the person is asked | — | — | — | — |
| Low | 5% | 5,000 | 20 sat/vB | 6 blocks | 5% / 20,000 / 50 / 6 |
| **Normal (the default)** | 10% | 12,000 | 50 sat/vB | 3 blocks | 10% / 50,000 / 100 / 3 |
| High | 25% | 50,000 | 200 sat/vB | 2 blocks | 25% / 150,000 / 200 / 2 |

**Recommended R** (D-feestudy-3): a default of **2 sat/vB**, with terms allowed from **2 to 5 sat/vB**. Values between 0.1 and 2 buy the payout nothing measurable. If the owner adopts claim safety's R ≥ 5 (D-claimsafe-2) for its own reasons, the R = 5 rows below apply and the presets stay as they are.

**What the numbers say, in plain words** (R = 2; 2024–2026, and since 2017 in brackets) [M]:
- **With no top-up at all** (Off), a payout goes through within a day in 60% of moments (16%). At R = 5 that rises to 77% (31%).
- **A 100,000-sat payout on Normal** goes through within 6 blocks in 96% of moments (75%), within a day in 97% (78%) and within a week in 99.3% (84%). When it pays a top-up, the typical one is about 1,200 sat (2,600). It never pays more than 10,000. In 4.4% of moments (25%) it waits at that limit.
- **A 1,000,000-sat payout on High** goes through within a day in 99.9% of moments (97%). Its typical top-up is about 1,200 sat (3,300); it never pays more than about 47,000.
- **A 20,000-sat payout is slow in any spike** whatever the preset, because a share of a small payout buys little block space. On Normal it goes through within a day in 83% of moments (47%), paying at most 2,000 sat.

**The key trade-off.** Because a payout at the end date has no deadline, waiting costs the member time, not money. So the question is how much to spend to wait less. Fee history says the answer is almost entirely one number, **the highest rate the preset lets the wallet reach** (section 3). Each step up that ladder buys fewer extra completions, and the worst-case top-up doubles at each step:

| Highest rate reached | 20 | 50 | 100 | 200 sat/vB |
|---|---|---|---|---|
| Done within a day, 2024–2026 (since 2017) | 91% (67%) | 98% (80%) | 99.6% (90%) | 99.9% (97%) |
| Worst top-up on a channel payout | 4,452 | 11,502 | 23,252 | 46,752 sat |

The recommendation puts Normal at 50, and keeps 200 for those who choose High.

**On the open D-solospec-13 question.** In fee history with nobody attacking, one automatic raise per payout completes exactly as often as repeated raises, at the same cost (section 6.2). The history therefore gives no reason to keep (a) over (b). The choice rests on the attacker case that `SOLO-TREE.md` 5 describes.

---

## 1. What is being set, against today's rule

**Today's rule** [C: `exit.md` 6.4a step 3, `SOLO-TREE.md` 5]. Every automatic child the wallet signs on a payout takes from the member's output at most **L = min(o(r), ⌊25% of the member's output⌋)**, where o(r) is the ordinary fee at the estimate r with nobody attacking. The total is bounded by H, the highest L ever signed (option (a), open as D-solospec-13). More needs the person's confirmation on a screen, and the absolute fee cap judges every child.

**The setting narrows L; it never widens it.** Under a preset (share p, sat limit S, ceiling c, wait N):

L_preset = min( o(min(r, c)), ⌊p · output⌋, S ), with p ≤ 25%,

and the first raise comes only after N blocks unconfirmed. High is rule (iv) as written, plus the ceiling and the sat limit. Off is the anchor-only child, the path the spec already takes when fewer than two fee servers answer (6.4a, revssa RM-1).

**The sizes** [C: `SOLO-TREE.md` 0 and 5a, vector SOLO-RT]:
- the channel payout is 124 vB, pre-signed at R (fee ⌈124·R⌉);
- the anchor-only child is 65 vB and pays its 240-sat anchor as fee, so the package is 189 vB;
- a child on the member's output is 111 vB, so the package is 235 vB;
- o(r) is 0 while the anchor alone reaches r, and otherwise ⌈235·r − ⌈124·R⌉⌉.

The model reproduces the vectors: o(2) = 457 and o(20) = 4,687 at R = 0.1 (`SOLO-TREE.md` 5); o(10) = 2,337, 2,226 and 1,110 at R = 0.1, 1 and 10; and the anchor alone reaches 1.34 and 1.93 sat/vB at R = 0.1 and 1 [R]. A tree payout (167 vB, about 278 vB with its child) costs about 18% more at the same rate. The sat limits below are set so that they bind on such larger packages, not on the channel payout (section 4.1).

---

## 2. The model, and what the data can carry

**Data** [M]. mempool.space's `/api/v1/mining/blocks/fee-rates/all` and `/3y` and `/3m`, fetched 2026-12-20. Each is a list of block groups, with each group's average 10th, 25th and 50th percentile fee rate (integers, sat/vB). Two periods:
- **since 2017**: 2017-01-01 to 2026-12-20, 534,750 blocks, groups of about 147 blocks;
- **2024–2026**: 2024-01-01 to 2026-12-20, 157,038 blocks, groups of about 72 blocks.

They are loaded with `tools/claimsafe/market.py`'s `load()` (#310's tools, reused unchanged). It repeats each group's values over the blocks it covers, as the claim-safety study did.

**A payout's life** [R]. For every block s of the period (every start), the payout goes out at s with its anchor-only child. Its effective rate is max(R, (⌈124·R⌉ + 240)/189). It confirms at the first block whose **median** fee rate admits that rate (`market.admits`: an integer v admits a rate x when v ≤ x, and x < 0.5 only when v = 0). Under a preset, after every N blocks still unconfirmed the wallet estimates r as the current block's median and bids min(r, c). It pays min(o(bid), p·A, S) and never lowers the rate it already signed (H). Results:
- completion within 6, 144 and 1,008 blocks;
- among payouts that paid a top-up, the median (the typical top-up), the 95th percentile and the largest (the worst);
- **at limit**: the share of starts in which, at some raise, the wallet wanted more than its preset allowed and so waited at its limit.

**What the data can carry, and what it cannot** [R, M]:
1. **Short spikes are averaged away.** A group covers 72 to 147 blocks, so the 6-block figures and the worst top-ups are the least reliable. On the last 90 days the same model at 12-block resolution (`/3m`) gives 6-block completion within 2 points of the coarse series (Off at R = 0.1: 77% against 79%). The worst Normal top-up, however, is 2,807 against 1,397, about twice as high. Every worst top-up is in any case bounded by the preset's limit, which is what the tables show once a limit binds.
2. **The median is a pessimistic clearing line.** Half the block paid more than it. With the 25th percentile instead, Off at R = 0.1 completes within 6 blocks in 44% of moments rather than 35% (2024–2026). Off and Low gain up to 9 points in 2024–2026 (18 since 2017), and Normal and High up to 2 (13). The tables use the median, so they lean towards waits that are too long, not too short.
3. **Rates below 2 sat/vB cannot be told apart.** The data are whole numbers, so 1.34 and 1.93 sat/vB both admit only blocks whose median rounds to 1. That is why R = 0.1 and R = 1 give identical rows. The real gain from R = 1 is small but not zero, and this data cannot show it.
4. **The estimate is perfect.** The wallet bids the current median, so a raise that its limit allows confirms in the same block. Real estimators overshoot, so real top-ups run somewhat higher and completions slightly higher.
5. **Nobody attacks, and the member is alone.** The model has no pins, holds or rebroadcast children (`exit.md` 6.4a covers those), and no fee rise caused by many members paying out at once.

---

## 3. The one number that decides: the highest rate a preset can reach

For one payout, the three numbers of a preset collapse into one: the highest rate x* the wallet may reach, where x* = min(c, (⌈124·R⌉ + min(p·A, S))/235). Which of the three binds depends on the payout's size:
- **a small payout** is bound by its share: 10% of 20,000 sat reaches about 8.5 sat/vB;
- **a large payout** is bound by the ceiling: at 1,000,000 sat even 2% reaches 85 sat/vB, past a ceiling of 50.

Completion depends on x* alone (to within 0.1 point across N = 1 and 3, and across R). The table is the result at R = 2 and N = 3 [M]:

| Highest rate x* (sat/vB) | Top-up at x* (channel payout, R = 2) | 2024–2026: within 6 / 144 / 1,008 blocks | Since 2017: within 6 / 144 / 1,008 | At limit, 2024–2026 (since 2017) |
|---|---|---|---|---|
| anchor alone (2.58) | 0 | 52% / 60% / 68% | 15% / 16% / 19% | — |
| 5 | 927 | 74% / 77% / 80% | 28% / 31% / 38% | 26% (72%) |
| 10 | 2,102 | 82% / 84% / 87% | 46% / 50% / 60% | 19% (54%) |
| 20 | 4,452 | 89% / 91% / 95% | 64% / 67% / 73% | 11% (36%) |
| 30 | 6,802 | 93% / 95% / 97% | 70% / 72% / 79% | 7.2% (30%) |
| 50 | 11,502 | 96% / 98% / 99.9% | 78% / 80% / 86% | 3.6% (22%) |
| 100 | 23,252 | 99.0% / 99.6% / 100% | 89% / 90% / 93% | 1.0% (11%) |
| 200 | 46,752 | 99.7% / 99.9% / 100% | 96% / 97% / 98% | 0.3% (3.8%) |

Read down the table: each doubling of x* doubles the worst top-up, while the share still waiting after a day falls by half or more. The years since 2017 are harsher because of long stretches with block medians above 100 sat/vB [M]: most of April to December 2017, late 2020 to spring 2021, May and December 2023, and the April 2024 halving.

**Why the mockup's sat limits never bind on a channel payout** [R]. The ceiling binds first: o(c) is about 235·c, which is 11,737 at 50, 23,487 at 100 and 46,987 at 200 (R = 0.1). Those are all below the placeholders' 20,000, 50,000 and 150,000. The recommended limits (5,000, 12,000 and 50,000) sit just above o(c) for a channel payout. So they bind only on larger packages, such as a tree payout or a payout whose child is bigger, and they give the person a round "never more than" figure.

---

## 4. The presets, payout by payout

### 4.1 The recommended presets (D-feestudy-1)

At R = 2 [M]. Each cell gives 2024–2026 first, with since 2017 in brackets. "Typical / worst" is the median top-up among payouts that paid one, and the largest.

**A 20,000-sat payout** (every preset is bound by its share):

| Preset | Within 6 blocks | Within 144 | Within 1,008 | Typical / worst top-up | At limit |
|---|---|---|---|---|---|
| Off | 52% (15%) | 60% (16%) | 68% (19%) | 0 | — |
| Low | 52% (15%) | 77% (31%) | 80% (38%) | 692 / 1,000 (927 / 1,000) | 26% (72%) |
| Normal | 80% (43%) | 83% (47%) | 85% (57%) | 692 / 2,000 (1,632 / 2,000) | 20% (57%) |
| High | 90% (66%) | 92% (68%) | 95% (74%) | 927 / 5,000 (2,102 / 5,000) | 10% (34%) |

**A 100,000-sat payout** (Low is bound by its ceiling, Normal and High by their shares):

| Preset | Within 6 blocks | Within 144 | Within 1,008 | Typical / worst top-up | At limit |
|---|---|---|---|---|---|
| Off | 52% (15%) | 60% (16%) | 68% (19%) | 0 | — |
| Low | 52% (15%) | 91% (67%) | 95% (73%) | 927 / 4,452 (2,102 / 4,452) | 11% (36%) |
| Normal | 96% (75%) | 97% (78%) | 99.3% (84%) | 1,162 / 10,000 (2,572 / 10,000) | 4.4% (25%) |
| High | 99.2% (90%) | 99.7% (91%) | 100% (94%) | 1,162 / 25,000 (3,042 / 25,000) | 0.8% (11%) |

**A 1,000,000-sat payout** (every preset is bound by its ceiling):

| Preset | Within 6 blocks | Within 144 | Within 1,008 | Typical / worst top-up | At limit |
|---|---|---|---|---|---|
| Off | 52% (15%) | 60% (16%) | 68% (19%) | 0 | — |
| Low | 52% (15%) | 91% (67%) | 95% (73%) | 927 / 4,452 (2,102 / 4,452) | 11% (36%) |
| Normal | 96% (78%) | 98% (80%) | 99.9% (86%) | 1,162 / 11,502 (2,572 / 11,502) | 3.6% (22%) |
| High | 99.7% (96%) | 99.9% (97%) | 100% (98%) | 1,162 / 46,752 (3,277 / 46,752) | 0.3% (3.8%) |

**Low's 6-block column equals Off's** because Low waits 6 blocks before its first raise. That is the point of Low: it trades the first hour for not reacting to a brief rise.

### 4.2 Against the mockup's placeholders

At R = 2, 2024–2026 (since 2017), where they differ [M]. Everything else is identical, because the placeholders' sat limits never bind (section 3).

| Payout | Preset | Placeholder: within a day; worst | Recommended: within a day; worst |
|---|---|---|---|
| 100,000 | Low | 92% (68%); 5,000 | 91% (67%); 4,452 |
| 1,000,000 | Low | 98% (80%); 11,502 | 91% (67%); 4,452 |
| 1,000,000 | Normal | 99.6% (90%); 23,252 | 98% (80%); 11,502 |

The change is deliberate. A person who picked Low for large payouts should not pay 11,500 sat by themselves. Normal, as the default, halves the worst top-up on large payouts. That costs 1.6 points within a day in 2024–2026, and 10 points in the worst years. In those cases the payout still waits for fees to fall, or for the person to choose High or to confirm a larger amount on the screen (`local-api.md` 16.3a). [OPTIONS] D-feestudy-2 offers Normal at 100 instead.

### 4.3 How R moves the presets

Normal, 100,000 sat, 2024–2026 (since 2017) [M]:

| R (sat/vB) | Off within a day | Normal within a day | Share of payouts that pay any top-up | Typical / worst top-up |
|---|---|---|---|---|
| 0.1 | 46% (12%) | 97.1% (77%) | 65% (88%) | 927 / 10,000 (2,572 / 10,000) |
| 1 | 46% (12%) | 97.2% (78%) | 65% (88%) | 816 / 10,000 (2,461 / 10,000) |
| 2 | 60% (16%) | 97.2% (78%) | 47% (82%) | 1,162 / 10,000 (2,572 / 10,000) |
| 5 | 77% (31%) | 97.5% (78%) | 26% (67%) | 3,375 / 10,000 (2,905 / 10,000) |

R barely moves how often a preset completes, which the preset's ceiling decides. What R changes is **how often the member pays anything**: at R = 5, three payouts in four need no top-up in 2024–2026. The typical top-up looks higher at R = 5 only because R absorbs the cheap cases, leaving the spikes. Each raise costs the member 124·R sat less than at R = 0.1: 620 sat at R = 5.

---

## 5. R: what the host pays and what it buys

The host prepays R on every tree transaction and on each payout's own size. It locks that amount for the factory's life, and spends it only when transactions go on chain [C: `SOLO-TREE.md` 5a; `tools/claimsafe/costs.py`'s sizes]. Per member, in sat [R]:

| | R = 0.1 | R = 1 | R = 2 | R = 5 |
|---|---|---|---|---|
| Locked, T1-4 (tree share 501/4 vB + channel payout 125 vB) | 26 | 251 | 501 | 1,252 |
| Locked, 64 members (21 × 253 vB / 64 + 125 vB) | 22 | 209 | 417 | 1,041 |
| Capital cost of the lock per 30 days at 5% a year (T1-4) | 0.1 | 1.0 | 2.1 | 5.2 |
| Spent if one member's path goes on chain alone, T1-4 (2 × 167 + 124 = 458 vB) | 46 | 458 | 916 | 2,290 |
| Spent if one member's path goes on chain alone, 64 members (4 × 253 + 124 = 1,136 vB) | 114 | 1,136 | 2,272 | 5,680 |
| Spent per member if the whole tree pays out at E, T1-4 (tree share + channel payout) | 26 | 250 | 499 | 1,247 |
| **What it buys: payouts done with no member top-up within a day, 2024–2026 (since 2017)** | 46% (12%) | 46% (12%) | 60% (16%) | 77% (31%) |
| Within 6 blocks | 35% (10%) | 35% (10%) | 52% (15%) | 74% (28%) |

**Reading it** [R]. The lock is cheap at every R here, about 5 sat per member per month at most. The real cost is what is spent when exits happen. That depends on how often trees go on chain, which nobody has measured yet, and is up to 2,290 sat per lone exit at R = 5 in T1-4.
- **From 0.1 to 1**, the host spends ten times more for no measurable gain: the anchor alone already reaches 1.34 sat/vB (section 2, item 3).
- **From 1 to 2**, a quarter more of the payouts that would otherwise pay need no top-up, for about 460 sat per lone exit.
- **From 2 to 5**, about two in five of the rest need none, for about 1,400 sat more per lone exit.

**Recommended (D-feestudy-3):** a default of 2, with terms allowed from 2 to 5. The host raises R toward 5 when recent fees sit above 2. In the last 90 days block medians were at most 3 sat/vB in 90% of blocks and at most 12 in all of them [M]. The claim-safety study's R = min(20, max(5, 2 × q90)) (D-claimsafe-2) would give about 6 today. If it is adopted, the payout setting needs no change.

---

## 6. What fee history cannot settle

### 6.1 The wait before raising (N)

Across N = 1 to 3 the day and week figures are identical to within 0.1 point, and N = 6 only removes the 6-block completions [M]. The coarse groups cannot show what waiting is for: not paying for a brief rise that falls back within the hour. The last 90 days at 12-block resolution were too calm to show it either. **[UNCLEAR] D-feestudy-4** keeps the mockup's 6 / 3 / 2. A future measurement on block-by-block data could tune them, because they change no safety bound.

### 6.2 One raise or many (D-solospec-13)

Running every preset with **one automatic raise per payout** (option (b)) instead of repeated raises (option (a)) gives the same figures to every printed digit, in both periods and at every R [M: mode `oneb`]. The reason is partly the model's. A raise at the current estimate confirms at once unless the limit binds, and once the limit binds, a later raise cannot exceed it. So fee history neither costs (b) anything nor shows what (a) buys. Option (a)'s advantage appears only when a try is pushed out by someone else, and its cost only when such a try is rebroadcast later, which is the case `SOLO-TREE.md` 5 describes. **[OPTIONS] D-feestudy-5:** the presets work unchanged under either option, and the measured figures favour neither. If the owner picks (b), each preset makes one raise and then asks. That matches what the mockup already says for "Off".

### 6.3 "No automatic outbidding of a hold"

The mockup's rule is narrower than today's text. Under `exit.md` 6.4a step 3, the automatic child bids up to L "against a competitor, an occupant or no contest alike". **[UNCLEAR] D-feestudy-6:** under the mockup, a live hold (`exit_payout_held`) stops automatic raises, and the person decides with the existing screen. This note only flags it. Fee history cannot measure holds, and the change is the owner's to make in 6.4a.

---

## 7. Prior art

Each item is checked against the source at the named commit or page. Where something could not be checked, it is marked as unverified.

- **The designer.** The end-date transaction pays the clients, and "As the clients have unilateral control of the outputs, they can trivially fee-bump this alternate timeout transaction to any level" [1143/26:11-16, as read first-hand in `SOLO-TREE.md` 1 item 3]. The posts set no budget. Everything here fills the space the posts leave.
- **LND's sweeper (0.18 and later)** [P]. A **budget** on every sweep: by default 50% of the value swept (`sweeper.budget.*ratio`, `DefaultBudgetRatio = 0.5`), optionally capped by a sat amount per kind (`tolocal`, `anchorcpfp`, `deadlinehtlc`, `nodeadlinehtlc`; no default). A **linear fee function** runs from the estimator's rate at the deadline's target to budget ÷ size, rising by equal steps each block and spending the whole budget one block before the deadline. Outputs without a deadline get 1,008 blocks (`nodeadlineconftarget`, at least 144). Rates are capped by `sweeper.maxfeerate`, by default 1,000 sat/vB. Nothing asks the user; `BumpFee` lets the user set a budget and deadline by hand. Sources: `contractcourt/config.go`, `sweep/fee_function.go`, `sweep/defaults.go`, `sweep/sweeper.go` at `fabc5e74`; `sweep/README.md`; `sample-lnd.conf`; release notes 0.18.0 (github.com/lightningnetwork/lnd). **Our layered limit is LND's budget (a share and a sat cap) with a rate cap**, but without its rising schedule: a payout has no deadline, so the wallet does not spend its whole budget just because time passes.
- **Core Lightning** [P]. Anchor spends are budgeted by **the value at stake**: a deadline is skipped as "Not worth fee" when the child would cost more than the HTLCs it protects. A zero-value low-priority target sits 2,016 blocks away, never aiming closer than 12 blocks (`lightningd/anchorspend.c`). Sweeps of its own outputs aim at the close plus 2,016 blocks, clamped to 12 to 300 blocks away (`lightningd/onchain_control.c`, at `f4f3fe88`). It has no user budget setting and asks for nothing; `min-emergency-msat` (default 25,000 sat) keeps a reserve for anchor spends (`doc/lightningd-config.5.md`). Whether its 400 sat/vB `MAX_OUR_FEERATE_PER_KW` applies to these spends is unverified (it appears to apply to opens and updates only).
- **Phoenix / ACINQ** [P]. The user-facing fee limits are on liquidity, not on closing. The defaults are `maxAbsoluteFee` 5,000 sat and `maxRelativeFeeBasisPoints` 50%, and a fee over either is refused (`phoenix-shared/.../NodeParamsManager.kt` at `a4b4df38`; lightning-kmp's own defaults are 2,000 sat and 30%, `LiquidityPolicy.kt` at `17260cf6`). A force close claims the user's main output at a medium estimate with no anchor bump. A mutual close asks the user to choose the rate (`CloseChannelsConfigurationController.kt`). Whether ACINQ's node bumps users' commitments is unverified. **The "lower of a share and a sat cap" form is Phoenix's**, and its 5,000 sat sits close to the recommended Low.
- **Breez** [P]. The Spark SDK caps on-chain deposit claims at `max_deposit_claim_fee`, by default 1 sat/vB plus 0.1% of the deposit. Above the cap it raises `UnclaimedDeposits` and the app must get the user's agreement (`crates/breez-sdk/core/src/sdk/mod.rs` at `b565e4d2`; sdk-doc-spark.breez.technology, "On-chain claims"). **That is the "Off, then ask" pattern**, with a small automatic allowance. The Greenlight and Liquid SDKs' caps are unverified; their docs now point to Spark.
- **Mutiny** (LDK 0.0.121; announced its shutdown on 2024-08-05, gone from the app stores on 2024-12-31, blog.mutinywallet.com/mutiny-timeline) [P]. It used LDK's anchor bumping with no maximum rate and no confirmation; `OnChainSweep` targeted 1 block with a 50 sat/vB fallback (`mutiny-core/src/fees.rs`). In LDK 0.0.121 a bump repeats every 15, 3 or 1 blocks as the deadline nears, by the higher of the new estimate and +25%, at most 5× the estimate, and stops when the fee would exceed the output (`lightning/src/chain/package.rs`). **Its only limit was the value at stake**, which rule (iv)'s 25% already improves on.

**What the prior art adds** [R]. Every implementation with automatic bumping bounds the total by the value at stake (LND 50%, CLN 100%, LDK 100%). Gazpacho's 25% is already tighter than all three. The user-set "share and sat cap" form, and asking above the cap, are in Phoenix and Breez, so the mockup's layers have precedent. None of them has a payout without a deadline. So none raises "only after stuck N blocks": their rising schedules are all driven by a deadline.

---

## 8. Decisions

- `D-feestudy-1 [OPTIONS] The preset numbers — the owner's mockup (Off / Low / Normal / High; share, sat limit, rate ceiling, wait) left them as placeholders — options: the placeholders (5% / 20,000 / 50 / 6; 10% / 50,000 / 100 / 3; 25% / 150,000 / 200 / 2); the recommended (5% / 5,000 / 20 / 6; 10% / 12,000 / 50 / 3; 25% / 50,000 / 200 / 2) — choice: the recommended. Completion depends only on the highest rate reached, and each doubling of it doubles the worst top-up for a halving of the waits (section 3). The placeholders' sat limits never bind on a channel payout, so the recommended ones sit just above the ceiling's fee and bind only on larger packages. Low no longer pays up to 11,500 sat on a large payout. Every share stays within rule (iv)'s 25% — revisit after signet shows real payout packages, or if the owner wants fewer waits in extreme years.`
- `D-feestudy-2 [OPTIONS] Normal's ceiling, the default's — options: 50 sat/vB (worst top-up about 11,500; 98% within a day in 2024–2026, 80% since 2017, on a 1,000,000-sat payout); 100 sat/vB (about 23,300; 99.6% and 90%) — choice: 50. The payout has no deadline and the person can still choose High or confirm more on the screen. It changes nothing for payouts up to about 115,000 sat, which Normal's 10% already binds — revisit if the screen is seen asked often.`
- `D-feestudy-3 [OPTIONS] The default R for the payout's sake — options: 0.1; 1; 2; 5; a range — choice: a default of 2, with terms allowed from 2 to 5. 0.1 to 1 buys nothing measurable, because the anchor alone reaches 1.34 sat/vB. 2 lifts payouts needing no top-up within a day from 46% to 60% (2024–2026) for 501 sat locked per member and 916 spent per lone exit (T1-4). 5 lifts them to 77% for 1,252 and 2,290. If D-claimsafe-2 (R ≥ 5) is adopted it governs, and the presets stay — revisit with the owner's answer to D-claimsafe-2, or with measured exit rates.`
- `D-feestudy-4 [OPTIONS] The wait before a raise — the coarse data cannot show what waiting saves — options: the mockup's 6 / 3 / 2; 1 / 1 / 1 — choice: keep 6 / 3 / 2; across N = 1 to 3 the day and week figures do not change; N = 6 costs only the first hour — revisit with block-by-block data.`
- `D-feestudy-5 [OPTIONS] One raise or many under a preset (D-solospec-13) — options: (a) repeated raises under H; (b) one raise per payout, then the person is asked — choice: none here; both give the same figures in fee history (section 6.2), so the choice stays on the attacker case in SOLO-TREE.md 5; the presets work unchanged under either — revisit at the owner's answer to D-solospec-13.`
- `D-feestudy-6 [UNCLEAR] "No automatic outbidding of a hold" (the mockup) against exit.md 6.4a step 3 (bid up to L against any contest) — options: keep 6.4a; stop automatic raises during a live hold and ask — choice: flagged only; not measurable here; a change to 6.4a is the owner's — revisit with the owner's reading of the mockup.`
- `D-feestudy-7 [OPTIONS] Which preset is the default — options: Normal; Low; High — choice: Normal; its worst top-up is at most 10% of the payout and 12,000 sat, and it completes in a day in 97–98% of moments in 2024–2026 for payouts of 100,000 sat and up — revisit with the mockup's screen tests.`

Nothing here is milestone-only: the payout and its child are the solo tree's, which stays for the real 1.0's solo slots.

---

## 9. Reproducing

The data come from mempool.space's public endpoints `/api/v1/mining/blocks/fee-rates/{all,3y,3m}`, saved as JSON. Treat them as untrusted and run with `python3 -I`. The script below reuses `tools/claimsafe/market.py`'s `load()` unchanged. It is kept here, not under `tools/`, so that this pull request stays documents only. Copy it to a file of its own, then run:

```
python3 -I payout_fee.py tools/claimsafe <all.json> 1483228800 p50 rec     # since 2017, recommended presets
python3 -I payout_fee.py tools/claimsafe <3y.json>  1704067200 p50 rec     # 2024-2026
# modes: main (the mockup's placeholders), rec, reach (section 3), oneb (one raise), sweep
# proxy p25 for section 2 item 2; the 3m file with its first timestamp for item 1
```

A run takes about 30 seconds (2024–2026) to 6 minutes (since 2017) and less than 1 GB of memory.

```python
#!/usr/bin/env python3
"""Payout fee setting replay (docs/design-2026-12/PAYOUT-FEE-SETTING.md).

Replays mempool.space block fee-rate percentiles (saved JSON, untrusted, read only;
loaded with tools/claimsafe/market.py's load()) against one channel payout at E.

usage: python3 -I payout_fee.py <claimsafe dir> <json> <start_ts> [proxy] [mode]
  proxy: p10 | p25 | p50 (default p50: a block admits a rate when its median is at or below it)
  mode:  main (the mockup's placeholders) | rec | reach | sweep | oneb
"""
import sys
import numpy as np

VP, VC, VA = 124, 111, 65
PKG, APKG = VP + VC, VP + VA
W_MAX = 1008
PRESETS = {  # the mockup's placeholders: (share, sat limit, rate ceiling, wait N)
    'Off':    None,
    'Low':    (0.05, 20_000, 50, 6),
    'Normal': (0.10, 50_000, 100, 3),
    'High':   (0.25, 150_000, 200, 2),
}
REC = {      # D-feestudy-1, the recommended presets
    'Off':    None,
    'Low':    (0.05, 5_000, 20, 6),
    'Normal': (0.10, 12_000, 50, 3),
    'High':   (0.25, 50_000, 200, 2),
}
RS = (0.1, 1, 2, 5)
AMOUNTS = (20_000, 100_000, 1_000_000)
PIDX = {'p10': 0, 'p25': 1, 'p50': 2}


def ceil(x):
    return int(-(-x // 1))


def admit_level(rate):
    """market.admits(): integer proxy v admits rate when v <= rate (rate < 0.5: v == 0)."""
    return np.where(rate < 0.5, 0, np.floor(rate)).astype(np.int64)


def o_fee(r, R):
    pf = ceil(124 * R)
    a = (pf + 240) / APKG
    fee = np.ceil(PKG * r - pf)
    return np.where(r <= a, 0, fee)


def replay(proxy, est, R, A, preset, one_raise=False, starts=None):
    n = len(proxy)
    if starts is None:
        starts = np.arange(0, n - W_MAX)
    pf = ceil(VP * R)
    base = max(R, (pf + 240) / APKG)
    m = len(starts)
    rate = np.full(m, base)
    fee = np.zeros(m)
    done_at = np.full(m, -1)
    limit_hit = np.zeros(m, dtype=bool)
    raised = np.zeros(m, dtype=bool)
    live = np.arange(m)
    if preset is not None:
        pct, cap, ceil_rate, N = preset
        lim = min(int(pct * A), cap)
    for t in range(W_MAX):
        if preset is not None and t >= N and t % N == 0 and len(live):
            idx = live if not one_raise else live[~raised[live]]
            if len(idx):
                e = est[starts[idx] + t].astype(float)
                want = o_fee(e, R)
                bid = np.minimum(e, ceil_rate)
                f = np.minimum(o_fee(bid, R), lim)
                limit_hit[idx] |= want > f
                nr = (pf + f) / PKG
                up = nr > rate[idx]
                rate[idx[up]] = nr[up]
                fee[idx[up]] = f[up]
                raised[idx] = True
        ok = proxy[starts[live] + t] <= admit_level(rate[live])
        done_at[live[ok]] = t
        live = live[~ok]
        if not len(live):
            break
    return done_at, fee, limit_hit


def summary(done_at, fee, limit_hit):
    m = len(done_at)
    w = {W: np.mean((done_at >= 0) & (done_at < W)) for W in (6, 144, 1008)}
    paid = fee[done_at >= 0]
    pos = paid[paid > 0]
    return dict(w6=w[6], w144=w[144], w1008=w[1008],
                paid_share=len(pos) / max(1, len(paid)),
                med_pos=float(np.median(pos)) if len(pos) else 0.0,
                p95=float(np.percentile(paid, 95)) if len(paid) else 0.0,
                worst=float(paid.max()) if len(paid) else 0.0,
                at_limit=float(np.mean(limit_hit)), n=m)


def main():
    sys.path.insert(0, sys.argv[1])
    from market import load  # tools/claimsafe/market.py
    blocks, t0, t1 = load(sys.argv[2], int(sys.argv[3]))
    pname = sys.argv[4] if len(sys.argv) > 4 else 'p50'
    mode = sys.argv[5] if len(sys.argv) > 5 else 'main'
    arr = np.array(blocks, dtype=np.int64)
    proxy, est = arr[:, PIDX[pname]], arr[:, 2]
    print(f'# {sys.argv[2]} blocks={len(blocks)} ts={t0}..{t1} proxy={pname} mode={mode}')
    presets = REC if mode == 'rec' else PRESETS
    if mode in ('main', 'oneb', 'rec'):
        print('R\tA\tpreset\tin6\tin144\tin1008\tpaid_share\tmedian_paid\tp95\tworst\tat_limit')
        for R in RS:
            for A in AMOUNTS:
                for name, p in presets.items():
                    if mode == 'oneb' and p is None:
                        continue
                    s = summary(*replay(proxy, est, R, A, p, one_raise=(mode == 'oneb')))
                    print(f"{R}\t{A}\t{name}\t{s['w6']:.4f}\t{s['w144']:.4f}\t{s['w1008']:.4f}\t"
                          f"{s['paid_share']:.3f}\t{s['med_pos']:.0f}\t{s['p95']:.0f}\t{s['worst']:.0f}\t{s['at_limit']:.4f}")
    elif mode == 'reach':
        # completion depends only on the highest rate the setting can reach
        print('R\tN\treach\tin6\tin144\tin1008\tmedian_paid\tp95\tat_limit')
        for R in RS:
            for N in (1, 3, 6):
                for rr in (5, 10, 20, 30, 50, 100, 200):
                    s = summary(*replay(proxy, est, R, 10**9, (1.0, 10**9, rr, N)))
                    print(f"{R}\t{N}\t{rr}\t{s['w6']:.4f}\t{s['w144']:.4f}\t{s['w1008']:.4f}\t"
                          f"{s['med_pos']:.0f}\t{s['p95']:.0f}\t{s['at_limit']:.4f}")
    elif mode == 'sweep':
        print('R\tA\tpct\tcap\tceil\tN\tin6\tin144\tin1008\tmedian_paid\tworst\tat_limit')
        for R in (1, 2):
            for A in AMOUNTS:
                for pct in (0.02, 0.05, 0.10, 0.25):
                    for cap in (20_000, 50_000, 150_000):
                        for cr in (20, 50, 100, 200):
                            for N in (1, 3, 6):
                                s = summary(*replay(proxy, est, R, A, (pct, cap, cr, N)))
                                print(f"{R}\t{A}\t{pct}\t{cap}\t{cr}\t{N}\t{s['w6']:.4f}\t{s['w144']:.4f}\t"
                                      f"{s['w1008']:.4f}\t{s['med_pos']:.0f}\t{s['worst']:.0f}\t{s['at_limit']:.4f}")


if __name__ == '__main__':
    main()
```
