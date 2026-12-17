# Claim safety: an incoming payment a thieving host cannot keep, for a member with no coin

Design study, **draft 1**, 2026-12-17 (job claimsafe). **SAFE lane, documents only.** No code, no spec text changed. Proposed, for review and the owner.

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Marks: **[S]** the SuperScalar designer's own posts, read first-hand in the local raw copies (topic 1143 posts 1, 13, 16, 21, 26, 27; topic 1242 post 1; line numbers are the raw posts'). **[C]** code or spec on main at `9d67a820`, or a named branch. **[P]** another wallet's source or docs (section 10, with links). **[M]** measured here from public block data (section 3). **[R]** reasoned or computed here. Model and data: section 12.

The owner rejected a trust allowance on 2026-12-17. The requirement is the designer's: "We must ensure that the LSP cannot steal funds" [S 1143/1:12, 1242/1:12]. This study answers the coordinator's brief: attack the hypothesis that the hole comes from our settings, model it, and recommend one design.

---

## 0. The answer

**The coordinator's hypothesis holds in its mechanism, and fails only at today's setting of R.**

**What a self-paying claim path removes.** Every transaction on the claim path can pay its own fee at R. That covers the tree steps, both commitments and the HTLC-success transaction. Then:
- a miner takes each one without any child, once blocks clear at R;
- a pin on a keyless anchor cannot stop it;
- a replacement-cycled child cannot stop it;
- no conflicting spend exists before the payment's expiry h that would not itself confirm and pay the member.

So pins, cycling, the coinless member and the late start all reduce to one condition: **the market staying above R for most of the claim window**. A shared tree step is no longer robbed "for the price of one rescue". To stall it the host must hold the whole market above R. That costs about R × 1,000,000 vB per block it holds, whoever and however many it robs (section 4.4).

**Why it fails today.** At R = 0.1 sat/vB the condition is the normal state of the chain. In 3 years of blocks:
- the median fee rate of a block was above 0.1 sat/vB in 99.8% of blocks;
- even the cheapest tenth of a block was above it in 95% [M].

A coinless member's effective rate today is that of the anchor-only children, about 1.1 sat/vB, and those children can be pinned or cycled for a few hundred sats. So the hole is ours. It comes from R = 0.1 and from the zero-fee HTLC-success transaction. SuperScalar does not cause it.

**What remains with a self-paying path at R.** Coinless member, release only while fees are at most R/2, 144-block window, 6-step path, pessimistic block-median proxy [M]:

| R (sat/vB) | Released payments that could not be claimed, 2024–2026 | Theft windows per year | Time a coinless member cannot receive, 2024 / 2025 / 2026 |
|---|---|---|---|
| 0.1 | almost all: blocks clear at 0.1 in under 5% of blocks | constant | ≈ 100% every year |
| 2 | 0.011% | 0.33 | 100% / 79% / 31% |
| 5 | 0 | 0 | 99% / 42% / 6.5% |
| 10 | 0.009% | 0.66 | 72% / 3.5% / 0.4% |
| 20 | 0.008% | 0.66 | 54% / 0.8% / 0% |
| 50 | 0.004% | 0.33 | 27% / 0% / 0% |

- **The cost is downtime, not money.** In a high-fee regime a fixed R leaves a coinless member unable to receive safely for months: 2024 at R = 10, and much of 2017 to 2023 [M].
- **Factories are re-made monthly (laddering), so R can follow the market.** The rule tested here sets each factory's R at creation to 2 × the 90-day 90th percentile of block medians, with a floor. Over 2024–2026 that gave a median R of 8 sat/vB, 6% of time refusing, and 0.004% of released payments lost [M].
- **What a host can still do.** It can profit only if a natural fee rise arrives just after a release and lasts most of the window. That happened about 0.3 to 0.7 times a year at R ≥ 10. Even then the host must still publish the member's path before E, spending its own prepaid fees: a payment below R × the path's vbytes (10,450 sat at R = 10 in T1-4) is not worth stealing.
- **A host-made spike** costs (W − k + 1) × R × the block space others do not already buy above R: up to 13.9 BTC at R = 10 over 144 blocks. That is far above any factory's in-flight value. At R = 0.1 it is only 0.03 to 0.14 BTC.

**Recommendation (section 9).** One design, the **self-paying claim path**:
1. R per factory at about 2 × the recent 90th-percentile block median, with a floor. It is the owner's choice; about 5 sat/vB today.
2. The HTLC transactions pay the commitment rate inside, funded by the host.
3. The member releases a secret only while its estimate is at most R/2.
4. A 144-block claim window on real factories.
5. Rescuelimit's hardening kept: settled means revoked, one release at a time, counting by payment hash, and the release-check fix.

Signet keeps R = 0.1 for cost, because signet has no fee market; regtest tests the design at R ≥ 2 with spikes.

**As trustless as an ordinary Lightning channel?**
- **Where the market sits at or below R:** yes, and more than a UTXO-less Lightning wallet. A coinless member enforces every payment above the trim threshold (about 346 sat), at no cost to itself.
- **Above R:** no. A coinless member cannot claim, just as a Phoenix user cannot claim above the commitment rate its LSP set (section 10). That is why the release rule refuses payments then.
- **Our tree's R is fixed for the factory's life,** where a Lightning commitment rate can be updated.

**The end-date freeze (owner question 7, revsolo2 F1): yes, the same change ends it** whenever the market is at or below R. The payout pays R itself, so a pin on its anchor cannot hold it. Above R the hold lasts until fees fall to R, not to about a quarter of their peak (section 9.4).

---

## 1. The hypothesis, attacked

The hypothesis: with every claim-path transaction paying its own way, no child is needed. Then a coinless member can claim, a pin or a cycled child cannot stop a parent, and robbing many through one shared step stops being cheap. Each part was checked against relay and mining policy and against our transactions.

### 1.1 Why a self-paying parent cannot be pinned or cycled

1. **Mining.** Block assembly takes a transaction with its unconfirmed ancestors, by the package's rate. In cluster mempool it takes chunks in order of rate. A parent whose own rate is R forms its own package or chunk at R, so a low-rate child cannot pull it down. This is `EXIT-FEES.md` 1.2's rule, verified there at Core 29.1: "A pin stops only a parent whose **own** rate is below what miners take" [C].
2. **Eviction.** When the mempool is trimmed, a transaction's score is the larger of its own rate and its package rate with descendants. A pin child therefore cannot get its parent evicted below R [R; Core's descendant-score rule].
3. **Cycling.** Replacement cycling evicts a transaction by a conflicting spend of one of its inputs, then removes the conflict.
   - The anchor child's inputs can be cycled; a self-paying parent does not need its child.
   - The parent's own inputs are tree or channel outputs with no other spend before h (1.2). Every pre-signed transaction that conflicts with them, every host commitment, pays at least R (`channel.md` CN-15a). Any conflict that wins is therefore a transaction that confirms at R and is good for the member (1.2).
4. **Sequence.** nSequence 1 (consensus, BIP 68) keeps each step out of the mempool until its parent confirms. A path of k steps therefore needs k blocks that clear at R, in order, inside the window [C `exit.md` 4.2].

### 1.2 Who can spend each input on the claim path before h

| Input | Spends that exist before h | If the other one confirms |
|---|---|---|
| A tree output (design 2, advanceless) | Only the next tree transaction, n-of-n, one version; payouts only from E, which `host_stop_credit` keeps after every h [C `exit.md` 4.4] | — |
| The channel output | The member's commitments, the host's commitments (CN-15a: each pays at least R), any revoked one | The host's current commitment: the member claims the payment directly with the secret, the fee from the payment, single-key, RBF at will, no coin (`channel.md` 4.3, 6.1). A revoked one: the penalty takes everything |
| The payment output on the member's commitment | The member's HTLC-success (both keys, `SIGHASH_ALL`, fixed txid); the host's timeout leaf only after h; revocation only on a revoked state | — before h |
| The member's commitment anchor and HTLC anchors | The member only (keyed, CH-2, CH-25) | — |

So before h nobody can make the member's path lose by a conflict that does not itself pay the member. **The hypothesis holds for every input, in the advanceless design-2 tree.**

### 1.3 Where it does not hold, or holds only with more

1. **R = 0.1 is not "ordinary".**
   - Over 3 years the block median was above 0.1 in 99.8% of blocks [M]. The rate is a relay floor, not a market rate.
   - Today's coinless member does not even reach R. It reaches the anchor-only children's ≈ 1.1 sat/vB, and on keyless tree anchors those can be pinned for about 234 sat a step (`exit.md` 5.5) or cycled.
   - That is the whole of rescuelimit's coinless finding ("robbed for about 2,000 sat").
2. **The HTLC-success transaction pays nothing today** (`channel.md` 5.1: fee 0; its 330-sat keyed anchor gives a coinless member about 1.26 sat/vB with V_htlc = 180 vB assumed). So the last step is not self-paying at any R. It must change (section 5).
3. **A fixed R is exceeded for months in some regimes.**
   - At R = 10, the block median was above it most of 2024 (72% of the time with the release rule) and most of 2017 to 2023 [M].
   - A self-paying path then simply waits. The release rule must refuse payments, or the member must hold a coin.
4. **The tree's R is fixed for the factory's life** (term 32). Commitments can follow the market by `update_fee`; tree steps cannot. The weakest link sets the path's rate.
5. **After h the member's own commitment loses the race.**
   - The host's timeout on the member's commitment is a direct, single-key spend from the payment.
   - Our HTLC-success has one fixed fee. So the claim must confirm before h, which is what the window is for.
   - On the host's commitment the member's direct claim can outbid the host's timeout up to the whole payment.
6. **A host-made spike is cheap at low R** (4.4): 0.03 to 0.14 BTC at R = 0.1, against up to 0.064 BTC in flight in a full 64-member factory of 100,000-sat channels.
7. **Not checked: the real 1.0's timed states** (stage 2, sales). They add old-state conflicts and the designer's own attack: "The LSP waits for a high-fee period" and confirms an older state through its P2A [S 1143/13:15-25]. The designer answers it with the burn secret [S 1143/13:35-40]. Each timed layer also adds its delay d_max to every payment's window. Same condition (market above R), larger windows; for the stage-2 study.

## 2. The claim path, today and self-paying

Path lengths k (tree steps on the member's path, its commitment, the HTLC-success). T is today's tree; "solo" is PR #295's solo slot (`docs/notes/solo-leaf.md` on branch `solo-leaf-note`, 5.1 and 5.2) [C]:

| Members | T: tree steps / k | Solo: tree steps / k | Window today `(n + 1)·A + (B − 1) + M`, signet constants, T / solo |
|---|---|---|---|
| 1 | 3 / 5 [R] | 1 / 3 [R] | 46 / 34 [R] |
| 4 (T1-4) | 4 / 6 | 2 / 4 | 52 / 40 |
| 23 | 5 / 7 | 3 / 5 | 58 / 46 |
| 64 | 6 / 8 | 4 / 6 | 64 / 52 |

Mainnet's proposed `M_spike` of 144 (`exit.md` 4.3) already makes the real window about 190 blocks. The brief's windows of 34, 58, 100 and 144 blocks cover a late start (34) up to Phoenix's library default (144).

| Transaction | Today: fee in the signed bytes | Today: coinless member's rate | Self-paying |
|---|---|---|---|
| Tree steps | R = 0.1, host-funded (`exit.md` 5.9) | ≈ 1.1–1.34 with the anchor-only child; pinnable (keyless P2A) | R, host-funded; the P2A stays for bumps above R |
| Member's commitment | `commit_feerate` ≥ R, from the host's side (CN-15) | (f_cm + 330) / (V_cm + 82) ≈ 1.10 | `commit_feerate` ≥ R (unchanged rule) |
| HTLC-success | 0 (CN-12, `SIGHASH_ALL`) | 330 / (180 + 82) ≈ 1.26 | `commit_feerate` inside, host-funded (section 5) |
| Direct claim on the host's commitment | from the payment | any, up to the payment | unchanged |

## 3. The model

**Data [M].** mempool.space's per-block fee-rate percentiles (`/api/v1/mining/blocks/fee-rates/<period>`), fetched 2026-12-17. The series:
- 3 years (Dec 2023 to Dec 2026), each point averaging 72 blocks;
- 3 months, 12 blocks per point;
- since 2017, 149 blocks per point.

Values are whole sat/vB.

**The test.** A block admits R when its clearing proxy is at most R. The proxies are the block's 10th percentile or its median (p50). The median is pessimistic: half the block paid more, and a transaction at the median would have been taken. A claim released at block s succeeds when at least k blocks in [s, s + W) admit R. The **release rule** lets the member release only when block s admits margin × R, with margin 1 or 0.5.

**Measures.**
- *fail*: the share of released payments whose claim fails.
- *refuse*: the share of time the rule refuses to release.
- *theft windows*: maximal runs of failing releases, per year. A host that could foresee a fee rise would have to release payments inside one of them.

**Limits.**
1. **Averaging.** A point averages 12 to 149 blocks, so it hides single-block dips (which help the member) and short spikes (which matter only when the window is short).
2. **Rounding.** R = 0.1 can only be read as "rounds to 0", an optimistic reading.
3. **Proxies, not fees.** The percentiles are of transactions' effective rates, not a mempool simulation. The 3-month fine series agrees with the coarse one in direction.
4. **Unchecked data.** The data is a third party's and was not cross-checked against a node.

The exact search of rescuelimit (pins, cycling, budgets) is not needed here: with self-paying transactions there is no budget to search over.

## 4. Results

### 4.1 Fixed R: what a coinless member can lose, and when it cannot receive

3 years, block-median proxy, path k = 6 (T1-4, or solo at 64 members). Each cell gives fail / refuse / theft windows per year [M, `out3y_m*.tsv`]:

| R | W = 58, release ≤ R | W = 58, release ≤ R/2 | W = 144, release ≤ R | **W = 144, release ≤ R/2** |
|---|---|---|---|---|
| 0.1 | 6.0% / 99.8% / 1.0 | n/a (never releases) | 6.0% / 99.8% / 1.0 | n/a |
| 1 | 2.5% / 72% / 75 | 0 / 99.8% / 0 | 0.52% / 72% / 16 | 0 / 99.8% / 0 |
| 2 | 1.0% / 51% / 52 | 0.44% / 72% / 13 | 0.27% / 51% / 14 | **0.011% / 72% / 0.33** |
| 5 | 0.19% / 27% / 15 | 0.032% / 51% / 1.7 | 0.056% / 27% / 4.3 | **0 / 51% / 0** |
| 10 | 0.16% / 20% / 14 | 0.052% / 27% / 4.0 | 0.063% / 20% / 5.3 | **0.009% / 27% / 0.66** |
| 20 | 0.14% / 12.5% / 13 | 0.024% / 20% / 2.0 | 0.065% / 12.5% / 6.0 | **0.008% / 20% / 0.66** |
| 50 | 0.08% / 4.9% / 7.9 | 0.021% / 10.5% / 2.0 | 0.027% / 4.9% / 2.7 | **0.004% / 10.5% / 0.33** |

**The path's length k.** The fail share grows roughly in proportion to k: about 3.5× from 3 to 8 steps in every row (`out3y_m*.tsv`; R = 10, W = 144, release ≤ R/2: 0.003% at k = 3, 0.009% at 6, 0.012% at 8). So the solo slot's shorter path (k = 4 against T's 6 at 4 members) cuts it by about a third. It never changes the refusals.

**Where it fails.** Failures cluster where a low-fee regime turns into a high one, as at the start of 2024. With the 10th-percentile proxy every refuse figure falls by a tenth to a quarter, and the fail shares stay of the same order.

**By year** (W = 144, release ≤ R/2, median proxy; refuse, then fail) [M, `byyear*_p50.tsv`]:

| R | 2018 | 2020 | 2021 | 2023 | 2024 | 2025 | 2026 |
|---|---|---|---|---|---|---|---|
| 10 | 96% / 0 | 98% / 0.55% | 72% / 0.03% | 97% / 0.30% | 74% / 0.11% | 3% / 0 | 0% / 0 |
| 20 | 46% / 0.10% | 90% / 0 | 53% / 0 | 76% / 0 | 56% / 0.04% | 0% / 0 | 0% / 0 |
| 50 | 18% / 0 | 58% / 0.05% | 45% / 0 | 33% / 0 | 27% / 0.01% | 0% / 0 | 0% / 0 |

(This table uses the 149-block series since 2017 for every year, so its fail figures are rougher. Section 0's 2024–2026 figures come from the finer 3-year series and differ a little: 72% / 0.07% at R = 10 in 2024.)

**Reading.** At any fixed R the member's money is safe in nearly every case, provided it obeys the release rule. The price is **refusing to receive whenever the market runs above R/2**: for months at R ≤ 20 in high-fee years, and almost never in 2025–2026.

### 4.2 R per factory, following the market

Factories are laddered: a new one about each month [S 1242/1:868-870]. In the test a factory is made every day and lives 30 days. At creation it takes **R_f = max(floor, mult × the q-quantile of the last 90 days' block medians)**. Window 144, k = 6, release ≤ R_f/2 [M, `adapt*.tsv`]:

| Rule | 2024–2026: median R_f / 90th pct | refuse | fail | 2017–2026: median R_f / 90th pct | refuse | fail |
|---|---|---|---|---|---|---|
| floor 5, 1 × q90 | 5 / 65 | 18.5% | 0.002% | 23 / 203 | 42% | 0.011% |
| **floor 5, 2 × q90** | **8 / 130** | **6.4%** | **0.004%** | **46 / 406** | **14.2%** | **0.004%** |
| floor 2, 4 × q50 | 12 / 88 | 7.4% | 0.004% | 44 / 440 | 14.3% | 0.004% |
| floor 2, 2 × q99 | 22 / 482 | 1.5% | 0.005% | 94 / 774 | 5.5% | 0 |

**Today** (December 2026) 2 × q90 of the last 90 days' medians is **4 to 6 sat/vB**, so the floor of 5 binds [M].

### 4.3 Can the host profit? What can a coinless member lose?

**One victim, steady market at or below R.** No. Every step confirms in k blocks whatever the host does (1.1). The host's only lever is the market (4.4).

**One victim, a natural rise after the release.** Only inside a theft window (4.1), which it cannot cause and which happens about 0.3 to 0.7 times a year at W = 144. Even then the host must put the member's path and a commitment on chain before E: a channel output still unspent at E pays the member everything (`exit.md` 4.4). That spends the host's prepaid fees on the path, which it would otherwise recover by closing cooperatively. **A payment smaller than R × the path's vbytes costs the host more than it gains** [R, `costs.py`]:

| Prepaid path fees (tree steps + commitment + HTLC-success) | R = 1 | 2 | 5 | 10 | 20 | 50 |
|---|---|---|---|---|---|---|
| T1-4 (1,045 vB) | 1,045 | 2,090 | 5,225 | 10,450 | 20,900 | 52,250 |
| Solo, 4 members (754 vB) | 754 | 1,508 | 3,770 | 7,540 | 15,080 | 37,700 |
| T, 64 members (≈ 1,560 vB [R]) | 1,560 | 3,120 | 7,800 | 15,600 | 31,200 | 78,000 |

So payments of 1,000 sat up to these sizes are never worth stealing. Above them, the theft needs the luck of a theft window.

**All at once (K members on a shared step).** A natural rise hits every member's claim alike. So in a theft window a thief host takes everything released then: with one release at a time and settled meaning revoked, at most one payment per channel. That is the same exposure rescuelimit's policy B stated, but now only inside those rare windows. **The shared step no longer makes it cheap:** the price no longer depends on how many members are robbed, and it is the price of the market (4.4), not of one member's rescue.

**Payments from 1,000 sat up.** A self-paying claim costs the member nothing. So unlike rescuelimit's rescue, which never bid for small payments in a spike, every payment above the trim threshold (`htlc_min`, about 346 sat; `channel.md` 4.6) is enforceable whenever the path clears.

**What a coinless member can lose.**
- Inside a theft window: the payment it released, one per channel at most.
- Outside one: nothing.
- An honest host that crashes is a separate case. With a 144-block window the member waits about 6 blocks, then goes on chain at the host's expense. It is forced out of the factory, but loses nothing.

**A member with a coin** gains #260's engine above R, as today. It needs it only during rises above R, and the pins and cycling it faces exist only then.

### 4.4 A host-made spike

To defeat a self-paying path the host must keep R-paying transactions out of at least W − k + 1 blocks of the window. It does this by filling each block above R. The cost is (W − k + 1) × R × V_free, where V_free is the block space that nobody else already pays more than R for. It is at most 1,000,000 vB, and a miner discounts it by its own hash share [R, `costs.py`]:

| W, k | R = 0.1 | 1 | 2 | 5 | 10 | 20 |
|---|---|---|---|---|---|---|
| 34, 4 (late start) | 0.03 BTC | 0.31 | 0.62 | 1.55 | 3.10 | 6.20 |
| 58, 6 | 0.05 | 0.53 | 1.06 | 2.65 | 5.30 | 10.60 |
| 144, 6 | 0.14 | 1.39 | 2.78 | 6.95 | 13.90 | 27.80 |

(Full block space; half of it costs half.)

A full factory in flight is 0.064 BTC (64 × 100,000) or 0.64 BTC (64 × 1,000,000), and only third-party payments count: a host paying its own members steals back its own money. **So at R ≥ 2 with W = 144 no factory in flight pays for a spike. At R = 0.1 a spike is cheap.**

Censoring miners would need to hold back R-paying transactions from nearly all of W blocks: 139 of 144 at k = 6. `exit.md` 5.8 already assumes miners do not censor.

## 5. The HTLC-success transaction (the brief's question 2)

| Option | Coinless rate | Pins | Cycling | Cost and other effects |
|---|---|---|---|---|
| **Today: zero fee, 330-sat keyed anchor** (CN-12, CH-25) | ≈ 1.26 sat/vB (the anchor-only child) | none: the anchor is keyed to the member | none before h: no other spend of the payment output exists | Needs a package (L7 (b)); coin needed above 1.26 |
| **Fee inside at `commit_feerate`, host-funded** (the payment output carries amount + 330 + fee) | R, alone; the keyed anchor still adds | none | none | The host locks R × V_htlc per pending payment (1,800 sat at R = 10); fixed txid kept (`SIGHASH_ALL`), so the tower's second-stage penalties still match |
| Fee inside, from the payment (the output pays amount − fee) | R | none | none | `htlc_min` rises to about R × V_htlc + 346: small payments trimmed, so unenforceable; against register row 193 ("the host pre-pays R") |
| Several pre-signed levels | the top level | none | none | Owner decision 3 forbids it; one txid per level, so the tower needs a penalty per level; no gain while the commitment, at R, gates it |
| Claim straight from the host's commitment | any, up to the payment, RBF, no coin | none before h | none before h | Available only if the host's commitment confirms, which the host decides. Giving the member a fully signed host commitment would let it publish a revoked one and take the host's balance: rejected |

**Can the fee come from the payment itself, with no coin?** Yes. Phoenix does exactly that: its HTLC-success pays the commitment rate out of the HTLC [P lightning-kmp `Transactions.kt`]. With `SIGHASH_ALL` there is no fee-siphoning problem. The 2020 siphoning attack needed `SIGHASH_SINGLE|ANYONECANPAY` plus `update_fee` to "redirect this inflated fee to a single-controlled output" [P Riard 2020; BOLT PR #824], and our HTLC transactions add no inputs or outputs. **Recommended: the fee inside, at `commit_feerate`, funded by the host**, so `htlc_min` is unchanged and row 193 holds. The HTLC-timeout pays the same rate, symmetric. Its cost is the host's.

## 6. Other structure (the brief's question 3)

| Idea | Sound in Lightning as deployed? | What it buys | Verdict |
|---|---|---|---|
| **A longer claim window, 144 blocks** | Yes. lightning-kmp's default `minFinalCltvExpiryDelta` is 144, though its maintainer says Phoenix uses 24 to 36 in practice. Eclair asks 30, LND 80, LDK 42 (our arithmetic from its constants), Core Lightning 18 [P]. The designer asks for "the total Decker-Wattenhofer `nSequence` locktimes, plus margin" [S 1242/1:784-786; 1143/16:135-140] | Theft windows fall from about 4 to 0.66 a year at R = 10 (4.1). A member may start about 138 blocks late in a calm market | **Adopt** for real factories. It costs payers' lock time; a route's total stays far under the usual 2,016-block cap |
| **The fee source on the host's side** | Yes: BOLT 3's opener pays the commitment fee; our host already pays every pre-signed fee (row 193) | Self-paying without touching the member's balance | **Adopt** (section 5) |
| **Release only while the market is calm** (the release rule) | Yes: a receiver may hold an HTLC and fail it before its deadline (BOLT 2) | Turns fee risk into refusals: 0 to 0.011% lost (4.1) | **Adopt** at R/2 |
| **One release at a time; settled means revoked; count by payment hash** | Yes (rescuelimit's policy B rules 1 to 3) | Caps a natural theft window at one payment per channel | **Keep** |
| **Splitting a large payment** | One BOLT 11 secret covers every part, so the first release gives the host all parts. AMP (LND only) has a secret per part and can be released part by part. PTLCs are not deployed | Little once claims are enforceable | **Not needed**; count the whole payment by hash |
| **The host's own stake forfeited on a revealed secret, with no credit** | No deployed form. A script giving the member the host's timeout output against the secret for some blocks would hand the member a free option, unless the host's own expiry delta covered that period | The prepaid path fees are already such a stake: a thief must spend them (4.3) | **Not adopted**; the implicit stake suffices |
| **The tower or a helper adding fees** | A key-less tower can broadcast pre-signed, self-paying transactions with no coin: the tree steps, the member's commitment, and a fully signed HTLC-success handed over after release. Hazard: the tower must never hold a member commitment that later becomes revoked. A funded helper above R meets the same pins and cycling as today | Covers a member offline past its start; with W = 144 rarely needed | **Later option**, designed with the tower; not needed for safety |
| **Waiting for the host's revocation before releasing more** | Yes (as "one at a time") | As above | **Keep** |

## 7. The honest floor (the brief's question 4)

**What no Lightning wallet can enforce.** A payment worth less than its claim:

- **An ordinary channel with a UTXO** (anchors, zero-fee HTLCs). The claim is the HTLC-success (about 166 vB) and a child (about 150 vB): about 316 × m sat at market rate m. That is 3,200 sat at 10 sat/vB and 16,000 at 50 [R]. Wallets refuse to spend more than the payment (Core Lightning, Eclair) or half of it (LND) [P].
- **Trimmed payments are unenforceable outright.** Core Lightning and Eclair cap their total at 50,000 sat per channel; LND caps fee exposure at 500,000 [P].
- **A UTXO-less Lightning wallet** (Phoenix) claims only at the commitment rate its LSP set by `update_fee`. It has no anchor CPFP [P lightning-kmp `Helpers.kt`: `anchorOutput = null`].

**Ours.**

| | Payments it can enforce | What is left |
|---|---|---|
| Today, R = 0.1, coinless | none against an attacker: anchor-only children pinned for about 234 sat a step, cycled cheaply | everything is trusted (rescuelimit) |
| Today, R = 0.1, with a coin | rescuelimit's A5_min to S* band, on time, calm fees | everything else counts toward `UNPROTECTED_MAX` |
| **Self-paying at R, coinless** | every payment ≥ `htlc_min` (about 346 sat) while the path clears at R; nothing comes from the member's pocket | trimmed payments (`UNPROTECTED_MAX`); payments released inside a theft window (4.1); and none received while the market is above R/2 |
| Self-paying at R, with a coin | the same, plus #260's rescue above R | above R, rescuelimit's figures, but only during rises |

**Plainly.** With a self-paying path at an R that tracks the market, a coinless member is **at least as safe as an ordinary Lightning channel** at or below R. It is safer than a UTXO-less Lightning wallet, because R is a checked term, not the LSP's choice of the day. It is **not** as safe in three places:
1. Above R it cannot claim (nor can Phoenix), so it must refuse to receive.
2. The tree's R cannot be raised mid-life.
3. Its path is k blocks long, not 2.

The first is turned into refusals by the release rule. The second is answered by re-pricing at each monthly factory. The third costs little (4.1).

## 8. What R costs

**The host's locked capital** per factory [R, `costs.py`]: tree fees, plus one commitment fee per channel (its floor, L10), plus the payout reserve's fee P(R).

| Factory | R = 0.1 | 1 | 2 | 5 | 10 | 20 | 50 |
|---|---|---|---|---|---|---|---|
| T1-4 | 315 | 3,125 | 6,250 | 15,625 | 31,250 | 62,500 | 156,250 |
| Solo, 4 members | 199 | 1,961 | 3,922 | 9,805 | 19,610 | 39,220 | 98,050 |
| T, 64 members [R] | 5,120 | 50,880 | 101,760 | 254,400 | 508,800 | 1,017,600 | 2,544,000 |
| Solo, 64 members [R] | 2,900 | 28,673 | 57,346 | 143,365 | 286,730 | 573,460 | 1,433,650 |

Plus R × 180 sat per pending incoming payment (the HTLC-success fee): 900 at R = 5, 1,800 at R = 10.

- **It is returned when the tree is not published**, which is the designer's intent: "tree node fees are default-paid by the LSP" and "recovered if the LSP reaps the UTXO without publishing the entire tree" [S 1143/13:11]. At 5% a year over 30 days its capital cost is about 32 sat per member at R = 10 in T1-4.
- **Forced exits.**
  - Each path that does go on chain spends R × its vbytes from the host's funding (4.3's table): 5,225 sat at R = 5 in T1-4, 3,770 for the solo slot.
  - At the end date the host forces silent members anyway (H6). It now pays R on their paths even when the market is lower: (R − m) × the path's vbytes more than it would.
  - A member that leaves alone in a calm market spends the host's prepaid fees instead of its own. That is `exit.md` 5.9 (c), the host's cost of its choice. A host prices it into its fees, for example through the reserved chain-cost joining fee (term 70).
- **The member at the end date pays nothing more.** Payouts and the distribution transaction already pay R. P(R) is host-funded above the capacity (`exit.md` 5.9). So at any market up to R a member's payout confirms with no child. Today the same member pays C_E = 2,337 sat at 10 sat/vB from its own payout (`exit.md` 5.10). R makes the member better off at E.

## 9. Recommendation

### 9.1 The design: a self-paying claim path

1. **R per factory** (term 32, which exists). For a real factory, R is set at creation to max(floor, 2 × the 90th percentile of the last 90 days' block medians), the floor being 5 sat/vB. The member's wallet checks R against its own floor (`min_tree_feerate`, SR-5) computed the same way from its own chain view. With no such view it uses a fixed default the owner sets. The tested rule gave a median R of 8 sat/vB (2024–2026) or 46 (2017–2026), with 6% to 14% of the time refusing and about 0.004% of released payments lost (4.2). **The choice of the rule and the floor is the owner's** (D-claimsafe-2).
2. **Commitments** keep CN-15 (`commit_feerate` ≥ R) and CN-15a.
3. **HTLC transactions** pay `commit_feerate` inside. The payment output carries amount + 330 + ⌈`commit_feerate` × V_htlc⌉, from the host's side. L10's floor counts it (section 5).
4. **The release rule.** A member releases a secret only while its fee estimate for the claim window is at most R/2. Otherwise it holds the payment and fails it back at the last safe height, `go_on_chain_by`. This applies to every member: a coin-holder may opt to release above R/2 and rely on #260's engine. It replaces L7 (a). L7 (b), the package check, is then needed only where R is below a server's relay floor.
5. **The claim window** for real factories is at least 144 blocks: `min_final_cltv_delta` ≥ 144 + (B − 1) + M_safe + M_lag, which the proposed `M_spike` = 144 already gives (`exit.md` 4.3). On signet it is unchanged.
6. **Kept from rescuelimit:**
   - settled means revoked (D-rescuelimit-11);
   - one release at a time;
   - count by payment hash, keysend included (D-12);
   - nothing more released after an unsettled payment (D-13);
   - the release-check fix (D-rescuelimit-6).
7. **Dropped:** A5_min, the 390,000 cap and the reserved coin as refusal rules. With them goes `UNPROTECTED_MAX` for self-paying claims. It stays for trimmed payments (L6 (a)) and backups (L5).

### 9.2 What changes

| Where | Change |
|---|---|
| `spec/terms.md` 4.4 (term 32) | The real factory's R policy and the member's floor rule (9.1 item 1); a `claim_window` term |
| `spec/channel.md` 4.5, 5.1, 5.3, 7.3 (L7, L10), 6.1 table | HTLC transactions pay `commit_feerate` inside, host-funded; the payment output's value; L7 replaced by the release rule; L10 counts the HTLC fee |
| `spec/exit.md` 5.1, 5.4, 5.5, 5.8, 4.4 | The claim path is self-paying; cycling and pins on it matter only above R; open point 48's cap is withdrawn for self-paying claims; `go_on_chain_by` with the claim window |
| `core/channel` (`chan_engine.c` release checks, `chan_claim.c` HTLC builders), vectors V-CH-* | New HTLC transaction bytes (fee inside), the release rule, the release-check fix |
| `core/exit` | Nothing needed for the mechanism: a step at a rate the servers accept is already sent alone (`exit.md` 5.9 "Sent alone"). The #260 engine stays for above R |
| Lobby and screens (`local-api.md` 14.1) | Show R and what it means: "payments are claimable on chain while fees stay below R; above R/2 the wallet does not accept payments"; the host's prepaid amount |

### 9.3 Regtest tests (failing first where they test a change)

Each asserts amounts, txids and who can spend. The member is coinless unless stated; R = 5; the market is set with `-blockmintxfee` and filler transactions.

1. **CS-1, the plain claim.** The host withholds `revoke_and_ack` after the release, at market R − 1. The member's 6 steps confirm alone in 6 blocks. The member's swept amount equals the payment. The HTLC-success txid equals the signed one.
2. **CS-2, pins.** CS-1 with a stranger's 1,000-vB, 0.2 sat/vB child on every tree P2A. The same outcome in the same number of blocks.
3. **CS-3, cycling.** An attacker evicts and re-spends the tree anchors' children every block. The same outcome.
4. **CS-4, the host's commitment first.** The host broadcasts its commitment with a low pin child. It confirms at R. The member's direct claim, its fee from the payment, confirms before h. The amount is asserted.
5. **CS-5, a shared step.** Four members, each with a released, unrevoked payment, and a pin on the shared root's anchor. All four claims confirm; each amount is asserted.
6. **CS-6, the market above R.** The release rule refuses (unit). Forced release in the test: the claim fails, and the host's timeout takes it after h. With a coin, #260's engine wins.
7. **CS-7, the end date.** At E, P1 with a 1,000-vB pin child, market R − 1. P1 mines in one block and pays the member its capacity (revsolo2 F1).
8. **CS-8, the HTLC fee.** The vectors: the payment output's value and the fee; the tower's second-stage penalty still matches the txid.
9. **CS-9, a late start.** The member wakes 120 blocks into a 144-block window and still confirms.
10. **CS-10, small payments.** A 1,000-sat payment is claimed in full by a coinless member.

### 9.4 Does it end the end-date freeze? (owner question 7, revsolo2 F1)

**Yes, wherever the market is at or below R.** The freeze is a pin of about 1,167 vB held just below the market on the payout's anchor. Every payout already pays R itself (`exit.md` 5.1), so at a market at or below R the payout is mined alone, whatever the pin. The host's competing tree transaction or commitment also pays R. Whichever of the two is in the mempool confirms, and the member is paid: by the payout, or by the channel payout or commitment below it.

**Above R the hold remains,** under every bid rule of `solo-leaf.md` 4.3c. It now ends when fees fall to R, instead of to about a quarter of their peak. At R = 0.1 nothing changes, because the freeze lives above 0.1. A coinless member's payout is not at risk, only delayed (`solo-leaf.md` 3.2).

### 9.5 Signet and real factories

- **Signet: keep R = 0.1.** Signet has no fee market, so 0.1 clears and costs the least signet coin (the project's preference). Signet runs cannot show the design's value. Regtest must (9.3, at R = 5 with spikes).
- **Real factories:** the rule of 9.1 item 1 (about 5 sat/vB today). **The owner chooses.** The neutral table is 4.1 (fixed R) and 4.2 (R per factory).

## 10. Prior art

**The designer** (first).
- **The requirement.** "We must ensure that the LSP cannot steal funds" [S 1143/1:12; 1242/1:12].
- **Tree nodes pay fees.** "I intend that all tree nodes pay non-0 fee. The big issue with 0-fee transactions is that **they require exogenous funds to pay for them**" [S 1143/13:7-9]. These fees are "recovered if the LSP reaps the UTXO without publishing the entire tree … ***tree node fees are default-paid by the LSP***" [S 1143/13:11]. A newer state may also raise the feerate, "a minor assurance that the latest state version is the one that is most likely to confirm" [S 1143/13:13].
- **The kickoff's fee.** "a fee for the kickoff transaction that is reasonable for most times, but during fee spikes, if the client cannot pay exogenous fees, it cannot initiate a unilateral exit" [S 1242/1:701]. **He accepts exactly this study's residual: a coinless client is stuck above R.**
- **Client commitments** at several rates "funded endogenously by the client-side owned funds and possibly the HTLCs they offered", with "dependent transactions such as HTLC-success and HTLC-failure" paying "the same feerate as the commitment transactions" [S 1143/21:21, :27]. This is the basis for section 5's fee inside. Owner decision 3 keeps one rate.
- **0-fee commitments in the BOLT extension** [S 1242/1:989]: already a recorded departure (`channel.md` CN-D5).
- **Deadlines.** HTLCs need "a CLTV-delta that is at least the total maximum Decker-Wattenhofer locktime, plus any margin deemed necessary by the receiving side" [S 1143/16:135-140]. For incoming payments "the total … plus margin, would have to be specified as the `final_cltv_delta`" [S 1242/1:784-786].
- **The high-fee old-state attack** and its answer (a burn secret) [S 1143/13:15-40]. **The LSP pays for unilateral exit** [S 1143/26:9; 1242/1:46].

**LDK** [P].
- Anchor channels have zero-fee HTLC transactions, bumped by `BumpTransactionEvent`.
- `MIN_FINAL_CLTV_EXPIRY_DELTA` = `HTLC_FAIL_BACK_BUFFER` + 3, which is 42 by our arithmetic from its constants (`channelmanager.rs`, `channelmonitor.rs`).
- ldk-node keeps a 25,000-sat anchor reserve per channel by default (`DEFAULT_ANCHOR_PER_CHANNEL_RESERVE_SATS`). Its `trusted_peers_no_reserve` documents the trust plainly: "potentially insecure as the channel may not be closed if they refuse to do so" (ldk-node `config.rs`).
- Legacy channels cap a claim's fee at half the value.

**LND** [P].
- The sweeper's budget defaults to 50% of the HTLC (`DefaultBudgetRatio`).
- Its direct preimage claim on the remote commitment takes its budget from the HTLC's own value and climbs a linear fee function to the deadline (`htlc_success_resolver.go`, `sweep/fee_function.go`).
- Invoices use `DefaultBitcoinTimeLockDelta` = 80.
- The wallet keeps 10,000 sat per anchor channel, up to 100,000 (`AnchorChanReservedValue`).

**Core Lightning** [P].
- "Not spending %s in fees to get an HTLC worth %s!" (`onchain_control.c`).
- `cltv-final` 18.
- `min-emergency-msat` 25,000 sat "to close anchor channels (which don't carry their own transaction fees)".

**Eclair** [P].
- An HTLC transaction's fee is capped at its input value and at 1.25 × the fastest estimate.
- Receiving asks 30 blocks.
- With anchors it keeps the commitment rate low, only enough to propagate: `anchor-output-max-commit-feerate = 10` (`reference.conf`).

**Phoenix** (lightning-kmp) [P].
- It uses `option_anchor_outputs`, **not** zero-fee HTLCs.
- Its own HTLC-success "pays" `weight2fee(spec.feerate, …)` out of the HTLC (`Transactions.kt`).
- It records no anchor for CPFP on a local close, and only receives `update_fee` from the LSP. So a Phoenix user's force close confirms at the LSP's chosen rate.
- Its claim on the remote commitment uses the fast rate, from the HTLC.
- The library default `minFinalCltvExpiryDelta` is 144, but its maintainer reports 24 to 36 in practice (Delving 1453).
- Its FAQ: "trust-minimized, but not trustless". The same maintainer: "most mobile wallets don't have on-chain utxos available: our challenge is to find ways to get force-close transactions confirmed using existing channel outputs only" (Delving 1453, 2025-02-18).
- **No deployed wallet pre-pays a high rate** for a UTXO-less client. Eclair does the opposite for anchors. Phoenix gets closest, with HTLC fees from the HTLC at the LSP's rate.

**The fee-siphoning history.** Riard's "SIGHASH_SINGLE + update_fee Considered Harmful" (lightning-dev, 2020-09-10) led to zero-fee HTLC transactions (BOLT PR #824, merged 2021-08-30). It needs `SIGHASH_SINGLE|ANYONECANPAY`, which ours do not use (CN-12).

Links:
- [lightning-kmp](https://github.com/ACINQ/lightning-kmp) (`Transactions.kt`, `Helpers.kt`, `NodeParams.kt`, `Features.kt`)
- [rust-lightning](https://github.com/lightningdevkit/rust-lightning) (`channelmanager.rs`, `channelmonitor.rs`)
- [ldk-node](https://github.com/lightningdevkit/ldk-node) (`config.rs`)
- [lnd](https://github.com/lightningnetwork/lnd) (`contractcourt/`, `sweep/`, `lnwallet/wallet.go`, `chainreg/`)
- [Core Lightning](https://github.com/ElementsProject/lightning) (`onchain_control.c`, `options.c`, `lightningd.c`)
- [Eclair](https://github.com/ACINQ/eclair) (`reference.conf`, `ReplaceableTxFunder.scala`)
- [Phoenix FAQ](https://phoenix.acinq.co/content/faq.md)
- [Delving 1453](https://delvingbitcoin.org/t/zero-fee-commitments-for-mobile-wallets/1453)
- [BOLT PR #824](https://github.com/lightning/bolts/pull/824)

Rescuelimit's own wallet table (`rescuelimit-study.md` 3) agrees where it overlaps.

## 11. Decisions

- **D-claimsafe-1** `[CRITICAL] How a coinless member's incoming payment is enforced — designer: "the LSP cannot steal funds" (1143/1:12); tree nodes pay fees, default-paid by the LSP (1143/13:7-11); a kickoff fee "reasonable for most times" (1242/1:701) — options: R = 0.1 with a trust allowance (rejected by the owner, 2026-12-17); R = 0.1 with rescuelimit's coin rules (refuses most payments, still stealable); a self-paying claim path at an R that tracks the market — choice: the self-paying path (section 9.1). With it, pins, cycling, shared steps and late starts reduce to the market staying above R, and the member refuses to receive above R/2; residual about 0.004% of released payments in 2017–2026 data at the recommended rule — revisit if block data at full resolution, or regtest CS-1 to CS-10, disagree; or for stage 2's timed states.`
- **D-claimsafe-2** `[OPTIONS] The value of R for real factories — project preference 0.1 (signet cost); the designer: "reasonable for most times" — options: fixed 5 / 10 / 20 / 50 (4.1); per factory, max(5, 2 × 90-day q90 of block medians) (4.2); per factory with 2 × q99 — choice: the owner's. Recommended: per factory, floor 5, 2 × q90 (about 5 today; median 8 in 2024–2026, 46 in 2017–2026; 6% to 14% of time refusing). A fixed R either refuses for months (2024 at R = 10) or costs more — revisit with the owner's answer.`
- **D-claimsafe-3** `[DEVIATION] HTLC transactions pay the commitment rate inside, host-funded — BOLT 3 today: zero-fee HTLC transactions (option_anchors_zero_fee_htlc_tx); channel.md CN-12: fee 0; the designer: dependent transactions at the commitment's feerate (1143/21:21) — options: keep zero fee; fee inside from the payment; fee inside from the host; levels — choice: fee inside, host-funded, SIGHASH_ALL unchanged. It is the only way the last step is self-paying; the siphoning attack needs SIGHASH_SINGLE|ANYONECANPAY (BOLT PR #824); htlc_min is unchanged; the txid stays fixed for the tower — revisit if a deployed zero-fee-commitment design gives coinless members another way.`
- **D-claimsafe-4** `[OPTIONS] The release rule — options: release whenever committed (today plus L7); release only while the estimate ≤ R; ≤ R/2 — choice: ≤ R/2 for every member, with a coin-holder's opt-out to #260's engine. At R = 10, W = 144 it cuts lost payments from 0.063% to 0.009% and theft windows from 5.3 to 0.66 a year (4.1), at the price of refusing more — revisit with regtest and real estimator behaviour.`
- **D-claimsafe-5** `[OPTIONS] The claim window on real factories — designer: the locktimes "plus margin" (1242/1:786); wallets: 18 to 144 — options: today's (n + 1)·A + (B − 1) + M; 144; more — choice: at least 144 (with M_spike = 144 already proposed). It quarters theft windows against W = 58, and covers a late start of about 138 blocks — revisit if payers refuse invoices with a 150 to 200-block final delta.`
- **D-claimsafe-6** `[UNCLEAR] A tree rate fixed for a factory's life — the tree cannot take update_fee — options: accept it with monthly re-pricing; shorter factories at high R; pre-signed tree levels (owner decision 3 forbids) — choice: accept it, re-price at each laddered factory; the release rule turns a mid-life rise into refusals, not losses — revisit if refusal time in a regime change is not acceptable to the owner.`
- **D-claimsafe-7** `[OPTIONS] What is dropped — rescuelimit's A5_min, 390,000 cap and reserved coin; L7 (a) — options: keep as defence in depth; drop for self-paying claims — choice: drop for self-paying claims; keep UNPROTECTED_MAX for trimmed payments (L6 (a)) and backups (L5); keep settled-means-revoked, one at a time, count by hash and the release-check fix — revisit never for the kept rules.`
- **D-claimsafe-8** `[OPTIONS] Signet's R — options: 0.1; 1; the real rule — choice: 0.1 on signet (no fee market; cost), the design proven on regtest at R = 5 with spikes (9.3) — revisit if signet gains a fee market.`
- **D-claimsafe-9** `[UNCLEAR] Model limits — data averaged over 12 to 149 blocks, whole sat/vB, a third party's percentiles; R = 0.1 read only as "rounds to 0"; V_htlc 180 vB assumed; the 64-member T path sized roughly — choice: figures marked [M] and [R]; the pessimistic block-median proxy used for every claim — revisit with full-resolution block data and V-CH-14.`
- **D-claimsafe-10** `[OPTIONS] A stake on a revealed secret — options: a scripted late-preimage path on the host's timeout outputs; none beyond the prepaid fees — choice: none. The script gives the member a free option on the host unless the host's own expiry delta covers it, and it is not deployed anywhere; the prepaid path fees already make small thefts loss-making — revisit with PTLCs.`

## 12. What this study did not check, and reproducing

**Not checked.**
- Stage 2's timed states and sales (1.3 item 7).
- A regtest run of any CS test (9.3).
- The exact V_htlc (V-CH-14).
- Block data at full resolution.
- Whether the member's wallet can compute 9.1's floor from its chain servers. Esplora exposes block fee data; Electrum servers do not.

**Model** (four short Python scripts kept with the job, outside the repository; available on request):
- `market.py`: fixed R. Outputs `out3y_m1.tsv`, `out3y_m05.tsv`, `out3m_*.tsv` and `outall17_m05.tsv`.
- `byyear.py`: `byyear*_p50.tsv`.
- `adaptive.py`: `adapt3y.tsv` and `adaptall17.tsv`.
- `costs.py`: locked capital, path fees and spike cost.

The data are mempool.space's `/api/v1/mining/blocks/fee-rates/{3m,3y,all}`, fetched 2026-12-17.
