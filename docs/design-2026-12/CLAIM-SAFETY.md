# Claim safety: an incoming payment a thieving host cannot keep, for a member with no coin

Design study, **draft 2**, 2026-12-17 (job claimsafe; fix round 1 answers reviews revcsa and revcsb, section 15). **SAFE lane, documents only.** No spec text changed. Proposed, for review and the owner.

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Scope: the first milestone's trees only, not the real 1.0's.** Proven only for the **advanceless design-2 trees**: today's tree T and the solo tree of PR #309 (`SOLO-TREE.md`). Stage 2's timed states (old tree states, sales, the burn secret) are not covered (1.3 item 7, D-claimsafe-15).

Marks: **[S]** the SuperScalar designer's posts, read first-hand in the local raw copies (topic 1143 posts 1, 13, 16, 21, 26; topic 1242 post 1; line numbers are the raw posts'). **[C]** code or spec on main at `9d67a820`, or a named branch. **[P]** another wallet's source or docs (section 12). **[M]** measured here from public block data (section 3). **[R]** reasoned or computed here. The model is committed under `tools/claimsafe/` (section 14).

The owner rejected a trust allowance on 2026-12-17, and asked: "why would we trust the host at all for any amount of time?" The requirement is the designer's: "We must ensure that the LSP cannot steal funds" [S 1143/1:12, 1242/1:12].

---

## 0. The answer

**Draft 1 made the member go first** (publish its path, its commitment and its HTLC-success before the payment's expiry h), with every step pre-paying a rate R. The reviewers confirmed that mechanism below R. They also showed that it leaves the member trusting three things: that it is awake, that no spike above R can be bought (one spike robs every member of a host at once), and that no miner is bribed past a fixed-fee HTLC-success.

**Draft 2 makes the host go first.** Two small changes do it:
1. **The member co-signs the host's HTLC-timeout only with input nSequence D** (D = 144 on real factories). BIP 68 then keeps the host from timing out a payment until D blocks after its own commitment confirms, whatever h is. Scripts are unchanged.
2. **At release the member signs a fee ladder from the payment itself**, for its direct claim on the host's commitment. The rungs double from 0.11 sat/vB up to the whole payment less 330 sat. Each rung carries a BIP 68 lock, so nobody holding the ladder can skip ahead. **At least two towers** and the locked watcher must acknowledge the ladder before the secret goes to the host. The ladder spends only the host's commitment and pays only the member, so it is never a weapon. `exit.md` W2 (no member commitment outside the journal) stays.

**Why that is enough.** Design 2 already pays the member everything at E from a channel output still unspent at E, payments in flight included (`exit.md` 4.4) [C]. So a host that keeps a released payment must close the channel before E. Its only unrevoked commitment then carries the payment. The towers broadcast the ladder, and for D blocks only the member can spend that output (section 1.4).

**What a thief host can still do** (section 4.4):
- **Buy blocks.** It would have to hold every block above the member's top rung for the second half of D, whose rung rate is (p − 330)/152 sat/vB. That costs at least 72 × 10⁶ × (p − 330)/152 sat (72 = D/2): 46 BTC to deny one payment of 10,000 sat. It robs everyone below that rate at once only if more than about 470,000 of its members released at the same moment.
- **Bribe miners.** A miner would have to give up an in-band fee of about p. So the bribe exceeds p/α, which is more than the payment.
- **Neither depends on R.**

**What still depends on something, plainly.**
1. **One honest, running tower** (or the member's own device online once in D blocks after the host's close). The member picks the towers, and a tower run by the host does not count (`watchtower.md` 7.2).
2. **Small payments.** The host can wait, until E, for a natural fee stretch in which a small payment's whole value does not pay its 152-vB claim. In 2024–2026 a payment of 10,000 sat was exposed in 17% of 30-day factory lives; 50,000 sat in 5.7%; 100,000 sat in none [M, 4.2]. The member refuses such payments, or counts them in `UNPROTECTED_MAX`, by a floor p_min that it computes alone (9.1 item 5).
3. **Time.** A withholding host keeps a payment out of reach until it closes, at the latest E: liveness, not money.

**Against ordinary Lightning** (section 11):
- For payments above p_min the member is as safe as a Lightning receiver holding a coin, without the coin: its bid comes from the payment, and it gets an uncontested window of D blocks.
- It is safer than Phoenix, whose claim depends on the commitment rate its LSP sets and on being online before the expiry.
- It is weaker in two places:
  - the host, not the payment's expiry, chooses when the claim window opens (section 7);
  - a withholding host can hold the money up to E.

**R is no longer what protects an incoming payment.** It stays a factory term (PR #309 5a) for:
- the member's own exits;
- the payouts at E (the end-date hold, owner question 7, now decided by the owner: section 9.4);
- the member's optional own route ("go first") for small payments when fees are calm.

Recommended: R = min(20, max(5, 2 × the 90-day q90 of block medians)) on real factories, which is about 5 today, and 0.1 on signet (D-claimsafe-2).

---

## 1. The mechanism, attacked

### 1.1 Why a self-paying parent cannot be pinned or cycled (unchanged from draft 1; both reviews agree)

1. **Mining.** Block assembly takes a transaction with its unconfirmed ancestors, by the package's rate, or in cluster mempool by chunk. A parent whose own rate is R forms its own chunk at R, so a low-rate child cannot pull it down (`EXIT-FEES.md` 1.2, verified at Core 29.1) [C].
2. **Eviction.** A transaction's eviction score is the larger of its own rate and its rate with descendants, so a pin child cannot get its parent evicted below R [R].
3. **Cycling** evicts a transaction by a conflicting spend of one of its inputs.
   - A self-paying parent does not need its child.
   - Its own inputs have no other spend before h that does not pay the member (1.2).
4. **Sequence.** nSequence 1 keeps each step out of the mempool until its parent confirms. So a path of k steps needs k blocks that clear at R.

### 1.2 Who can spend each input before h (advanceless design-2 tree)

| Input | Spends that exist | If that other spend confirms |
|---|---|---|
| A tree output | Only the next tree transaction (n-of-n, one version); payouts only from E | — |
| The channel output | The member's commitments, the host's commitments (CN-15a: each pays at least R), revoked ones | The host's current commitment: section 1.4. A revoked one: the penalty takes everything |
| The payment output on the member's commitment | The member's HTLC-success; the host's direct timeout only after h (`channel.md` 4.3: `1 CSV` + CLTV); revocation on a revoked state | — before h |
| The payment output on the host's commitment | The member's direct claim (secret, member key, `1 CSV`); the host's HTLC-timeout (2-of-2, lock time h; **nSequence D under this design**); revocation | Section 1.4 |

### 1.3 Where draft 1's design does not hold (the reviewers' findings, kept as facts)

1. **R = 0.1 is a relay floor, not a market rate.** The block median was above it in 99.8% of blocks over 3 years [M].
2. **Today's HTLC-success pays nothing** (CN-12). Its 330-sat keyed anchor gives a coinless member about 330 / (219 + 82) ≈ 1.1 sat/vB, with V_htlc ≈ 219 vB (revcsa L1).
3. **A fixed R is exceeded for months in some years**, for example R = 10 for most of 2024.
4. **The tree's R is fixed for a factory's life** (term 32).
5. **On the member's commitment, the race after h is lost.** The host's direct timeout can carry any fee. The member's HTLC-success has one fixed fee under `SIGHASH_ALL`.
   - So a host can bribe miners to hold the member's HTLC-success until h. With the smallest active miner at α_min = 0.5%, the bribe is B ≈ 200 × f: about 246,000 / 426,000 / 786,000 sat at R = 5 / 10 / 20 (revcsb M1).
   - **That route is safe only for payments below that size.**
6. **A host-made spike above R is priced per host, not per victim** (revcsa H1, revcsb H1).
   - Filling W − k + 1 blocks above R costs (W − k + 1) × R × 10⁶ sat: 6.95 BTC at R = 5, W = 144, k = 6. That is the same price whether it robs one member or 7,000 members of 100,000 sat each.
   - The host times the releases itself: it holds incoming payments and forwards them to many members while fees are calm, then withholds every revocation.
   - A Lightning receiver with a coin instead bids up to its payment, about 440 BTC of censorship per victim of 100,000 sat.
7. **Asleep is cheapest** (revcsa H2, revcsb M2).
   - The member's own commitment needs the member's signature at broadcast (`exit.md` W2), so nobody else can publish it.
   - A phone asleep past `go_on_chain_by(h)` loses the payment, for the host's prepaid path fees at most.
8. **Not covered: stage 2's timed states.**
   - Older tree states conflict with the current one.
   - The designer's own attack: "The LSP waits for a high-fee period" [S 1143/13:15-25], answered there by a burn secret [S 1143/13:35-40].
   - Each timed layer adds its delay d_max.

### 1.4 The host goes first: why the member then wins

Change: **the member signs the host's HTLC-timeout for a payment to the member only with input nSequence D** (`channel.md` 5.1 today: 1).
- The member signs each HTLC-timeout under `SIGHASH_ALL` (CN-12), and exactly one per output per number (CN-13).
- The timeout leaf is the 2-of-2. So no other timeout spend can ever exist.
- BIP 68 enforces nSequence D on a version-3 transaction by consensus, with no script change.
- The txid stays fixed, so the towers' second-stage penalties still match.

Then, case by case, after the member has released and the host withholds its revocation:

| What the host does | What happens |
|---|---|
| Nothing until E | The channel output is unspent at E, and its payout pays the member everything, the payment included (`exit.md` 4.4) [C] |
| Publishes its path and its current commitment (the only unrevoked one carrying the payment, L9) | The member's direct claim is valid one block later. The host's HTLC-timeout is valid only at max(h, its commitment's confirmation + D). For D blocks only the member can spend the output. The towers broadcast the ladder rung by rung; the top rung pays p − 330 in fees |
| Publishes a commitment the member signed in settlement (the payment moved to the member's balance) | The member's key-path output pays it (`channel.md` 4.3) |
| Publishes a revoked commitment | The penalty takes everything (the towers hold it today) |
| Publishes the tree but no commitment, or pins its own commitment | E arrives: as row 1 |

**Pins and cycling on the claim.** The host's commitment is confirmed before the claim enters the mempool. During those D blocks no other spend of the payment output is valid (the revocation path needs a secret only the member holds for a current state). So there is nothing to pin with and nothing to cycle against. Replacing one rung by the next obeys the replacement rules, because each rung doubles the rate and the absolute fee.

**Timelock bribery.** For a miner to skip the claim, it must expect more from the host's timeout D blocks later than from the claim now. During the top-rung half of D the claim pays about p. So the bribe B must satisfy α × B > p for the smallest active miner, which means B > p/α > p, more than the host gains.

**A spike.** The claim enters any block whose clearing rate is at or below its current rung. To deny it, the host must keep every block of the D-block window above the rung of that moment. The top rung alone gives the lower bound: D/2 × 10⁶ × (p − 330)/152 sat. **One spike robs every member whose top-rung rate is below the spike rate.** So it pays only when the victims' payments together exceed its cost: N × p > D/2 × 10⁶ × p/152, that is N > 473,700 members at D = 144, all released and all closed at the same moment. Each of those closes first needs about 300 vB of the host's own transactions confirmed, about 142 full blocks for 473,700 members. **No R appears.**

**What the member must not do: go first after h.** On its own commitment the host's direct timeout has `1 CSV` (script). A member that publishes its own commitment for a released payment re-enters 1.3 item 5. So for a released, unsettled payment the member publishes its own commitment only by the optional route of 5.3: before `go_on_chain_by(h)`, below the bribe size, and while fees are at or below R/2.

**What it costs the host.** The host must go on chain for a silent member before its own upstream expiry and wait D. So its `cltv_expiry_delta` toward members grows by D: at least (n + 1)·A + (B − 1) + M + D. Payers lock their HTLCs about one day longer. That is the price of D (D-claimsafe-11).

**The designer.** His answer to a coinless client stuck in a fee spike is the inverted timeout default: "forces the LSP to publish tree nodes … the combination of both schemes covers that weakness" [S 1242/1:701-706]. It covers balances, not a payment whose expiry is before E (revcsa M3). The host-goes-first change **extends his backstop to payments in flight**: the host must publish before E, and once it does, D gives the member the first move.

## 2. Path lengths and windows (cite PR #309)

Path lengths k: tree steps on the member's path, plus its commitment and the HTLC-success. They matter now only for the member's optional own route (5.3). T is today's tree; "solo" is PR #309's solo tree (`SOLO-TREE.md` section 0) [C].

| Members | T: tree steps / k | Solo: tree steps / k | Window `(n + 1)·A + (B − 1) + M`, signet constants, T / solo |
|---|---|---|---|
| 1 | 3 / 5 [R] | 1 / 3 [R] | 46 / 34 [R] |
| 4 (T1-4) | 4 / 6 | 2 / 4 | 52 / 40 |
| 23 | 5 / 7 | 3 / 5 | 58 / 46 |
| 64 | 6 / 8 | 4 / 6 | 64 / 52 |

On real factories the proposed `M_spike` of 144 (`exit.md` 4.3) makes this window about 190 blocks.

## 3. The model, and what the data can carry

**Data [M].** mempool.space's block fee-rate percentiles (`/api/v1/mining/blocks/fee-rates/{3m,3y,all}`), fetched 2026-12-17:
- 3 years at about 72 blocks per point;
- 3 months at about 12 blocks per point;
- since 2017 at about 149 blocks per point.

Values are whole sat/vB.

**Corrections in draft 2** (revcsa M1):
1. **Re-centred.** Each point now covers the blocks around its `avgHeight`, not the blocks after it.
2. **Estimators.** The release test is run three ways:
   - *current*: the block's own value, as in draft 1;
   - *prev6max*: the highest value of the previous six blocks;
   - *lag72*: the value one whole point earlier, which has no look-ahead and is pessimistic.
   The block's own value in averaged data reads up to about 36 future blocks, which no real estimator can.
3. **Per event, not per block.** Losses are reported as episodes: runs of releases that all fail together, with their dates.

**What the data cannot carry.**
- **Resolution.** A 144-block window is two points, and single cheap blocks are invisible. revcsa's per-block fetch for two stress periods found a release on one isolated cheap block inside a 100-sat/vB regime failing 21 of 21 times at R = 5. A median of the six previous blocks lost none. Hence the estimator of 9.1 item 6.
- **Whole sat/vB.** The rows for R ≤ 2 and the cell "R = 5 loses nothing" are weaker than they look (revcsb L3).
- **Third-party data,** not checked against a node.

**Host goes first (4.2).** For each 30-day factory life, the model finds L_H: the highest rate the market held for H consecutive blocks (block-median proxy). A payment p with a 152-vB claim and top rung p − 330 can be lost only if (p − 330)/152 < L_{D/2}. That condition is necessary, not sufficient: it ignores the lower rungs, so it is pessimistic.

## 4. Results

### 4.1 The member's own route at R (draft 1's design), corrected

W = 144, k = 6, release while the estimate is at most R/2, 3 years [M, `round1.py` part 1]:

| R | Refuse | Lost share of releases: current / prev6max / **lag72** | Episodes in 3 years (dates; blocks of releases in each, lag72) |
|---|---|---|---|
| 5 | 51% | 0 / 0 / **0** | 0 |
| 10 | 27% | 0.013% / 0.016% / **0.14%** | 3 (2024-10-21: 77; 2024-11-11: 77; 2024-12-01: 9) |
| 20 | 20% | 0.008% / 0.009% / **0.07%** | 2 (2024-04-08: 77; 2024-10-24: 13) |
| 50 | 10% | 0.004% / 0.004% / **0.05%** | 1 (2024-04-10: 76) |

Since 2017, the same rule gives at R = 10: 72% refusing and 7 episodes (2019 to 2024); at R = 20: 53% refusing and 8 episodes, six of them in 2018 [M].

**Read per event.** At R = 10, about once a year in 2024 a span of up to 77 blocks (about 13 hours) occurred in which **every payment any member released failed together**. That is exactly the moment a host needs. Draft 1's "0.009%" was the same few events divided by all blocks, and read with look-ahead. With an estimator that has none, it is about ten times larger.

**R per factory** (floor 5, 2 × the 90-day q90 of block medians; a factory a day, 30-day life) [M, `adapt_r1.py`]:

| Period | R_f median / p90 / max | Refuse | Lost share, lag72 | Episodes |
|---|---|---|---|---|
| 2024–2026 | 8 / 122 / 316 | 6.4% | 0.019% | 2 (2024-04-19, 2024-10-24) |
| 2017–2026 | 46 / 406 / 920 | 14.1% | 0.035% | 8 |

These are now the figures of the **optional** route only (5.3). Large payments go by the host's commitment (4.2).

### 4.2 The host goes first: the payments a thief can wait out

Share of 30-day factory lives in which a payment of each size could be lost. This assumes a thief host closing at the worst natural stretch of the life, every member asleep, and the towers acting [M, `round1.py` part 2]:

| D (top-rung span D/2) | 10,000 sat | 50,000 | 100,000 | 1,000,000 | L_{D/2} median / p90 / max (sat/vB) |
|---|---|---|---|---|---|
| 2024–2026, D = 72 | 21% | 5.7% | 2.8% | 0 | 8 / 182 / 1,192 |
| **2024–2026, D = 144** | **17%** | **5.7%** | **0** | **0** | **7 / 182 / 506** |
| 2024–2026, D = 288 | 9.7% | 0 | 0 | 0 | 4 / 61 / 244 |
| 2017–2026, D = 144 | 37% | 7.1% | 2.5% | 0 | 28 / 226 / 932 |
| 2017–2026, D = 288 | 34% | 5.4% | 0.9% | 0 | 24 / 223 / 932 |

(Since 2017 the points are 149 blocks wide, so D = 72 and D = 144 cannot be told apart.)

**The floor p_min = 330 + 152 × L_{D/2}** at D = 144 was:
- in 2024–2026: about 1,400 sat in a median life, 28,000 at the 90th percentile, 77,000 at the worst;
- since 2017: 4,600 / 34,700 / 142,000 sat.

A payment above the life's floor cannot be lost to the market. This holds for any R, any number of victims, and any path length k. The member does not know the coming month's floor. So 9.1 item 5 sets p_min from the recent past with a margin, and counts what is below it in `UNPROTECTED_MAX`.

**Compared with draft 1:**
- no refusals for large payments, at any fee level;
- no shared spike;
- no bribe;
- no need to be awake;
- the exposure moves to small payments in high-fee months.

### 4.3 Can the host profit? (host goes first)

**A natural fee rise.** Only on payments below the life's floor (4.2). The host loses its prepaid fees on whatever path it publishes, *when that path would otherwise have stayed off chain* (revcsb L1). Today's tree, 4 members: 1,084 vB at R, 5,420 sat at R = 5. Shared steps that other exits have already published, and members the host would force out at E anyway, carry no such stake.

**A spike or a bribe.** No (1.4): it would need about 470,000 simultaneous victims, or a bribe above the payment.

**Griefing.** A host that withholds can make the member pay its claim's fee from the payment: about 152 vB at the market rate, for example 760 sat at 5 sat/vB. It also forces the member out of the factory. The host gains nothing from either, pays its own path's fees, and loses the customer. That matches Lightning, where a peer can force-close.

**A coinless member therefore loses:**
- nothing on payments above the floor;
- on payments below it, at most one per channel per event (one release at a time), and only in a natural high-fee stretch the host waits for;
- trimmed payments, as in Lightning (`UNPROTECTED_MAX`).

### 4.4 One spike against many

| Route | What one spike must beat | Cost for the host | Profitable when |
|---|---|---|---|
| Draft 1 (member goes first at R) | R, for W − k + 1 blocks | (W − k + 1) × R × 10⁶ sat: 6.95 BTC at R = 5, W = 144, k = 6 | Total released across the host's members exceeds it: about 1,400 members × 500,000 sat, or 6,950 × 100,000 |
| **Draft 2 (host goes first)** | each member's top rung (p − 330)/152, for D/2 blocks | ≥ 72 × 10⁶ × (p − 330)/152 sat: 46 BTC for p = 10,000; 472 BTC for 100,000 | N > 473,700 victims released and closed together (D = 144), independent of p and R |
| Lightning, receiver with a coin | the receiver's bid up to p over about 316 vB, until h | about 440 BTC per victim of 100,000 sat (revcsa H1) | Never, for one victim |
| Lightning, no coin (Phoenix) | the commitment rate the LSP set | the LSP chooses that rate | Trust in the LSP (11) |

A mining host recovers its hash share α of any spike, which multiplies the costs by (1 − α).

### 4.5 Caps a member can enforce alone

| Cap | What it refuses | Needed under draft 2? |
|---|---|---|
| **C1. A small-payment floor** p_min (9.1 item 5); below it a payment counts toward `UNPROTECTED_MAX` (L6) | Beyond the budget: in 2024–2026, payments below about 1,400 sat in a median factory life, 28,000 at the 90th percentile and 77,000 at the worst (4.2; 9.1 item 5 doubles these as a margin) | **Yes** |
| **C2. One released, unsettled payment per channel** (kept, rescuelimit policy B) | A second receipt waits seconds, until the first settles | **Yes** |
| **C3. A no-tower cap.** Without acknowledgements from two counting towers, release only within `UNPROTECTED_MAX` | Larger payments for a member with no tower, unless its watcher is always on (a desktop) | **Yes** |
| C4. A per-member cap tied to the host's size, X < (W − k + 1)·R·10⁶ / N_members (needs the host to publish its member count, which the member cannot check) | For a 10,000-member host at R = 5: everything above about 69,500 sat | Only if the owner rejects D (draft 1's route alone) |
| C5. The member's own route only below the bribe size (about 200 × f_htlc) | Nothing: larger payments simply wait for the host | Yes, as a route choice |
| **Second independent condition at release:** two counting towers' signed acknowledgements, and the estimate from two servers not run by the host | Release while either is missing (fail closed) | **Yes** |
| Spreading (one release at a time, MPP counted by hash) | Parallel releases | Kept |
| A wider window (D = 288) | Nothing; the host's routing delta grows by another day | Owner's option (4.2 rows) |

## 5. Claim fees that rise from the payment

### 5.1 The host's commitment: the ladder

The member's direct claim on the host's commitment is its own transaction: single key, the secret, `1 CSV` (`channel.md` 4.3). So the member can set any fee up to the payment. It cannot sign live while asleep, so it **pre-signs a ladder at release**:
- **Rung j** pays a rate r_j = 0.11 × 2^j sat/vB, up to the top rung, whose fee is p − 330.
  - 0.11 is `exit.md`'s start rate, owner decision C542.
  - The top rung always leaves the member a 330-sat output, never dust.
- **Rung j's input nSequence** is 1 + j·s, with s = ⌊(D/2 − 1)/(L − 1)⌋ for L rungs. So the top rung matures at D/2, and the claim holds its top rate for the second half of D.
- This is the reviewed pattern of our penalty ladders: "every penalty rung k carries a BIP 68 relative lock … so no holder of the ladder can skip to the top rung" (`exit.md` CH-17, review of #145 A-M1) [C].
- A tower or watcher broadcasts rung 0 once the host's commitment has one confirmation. It then broadcasts each next rung as it matures, while the previous one is unconfirmed.

**Sizes** [R]:
- A claim is 152 vB, 325 bytes: one input spending the success leaf (63-byte script, a 65-byte control block), one P2TR output.
- Rungs from 0.11 up to the top:

| Payment | L (rungs) | Bytes per payment part |
|---|---|---|
| 10,000 sat | 11 | ≈ 3.6 KB |
| 1,000,000 sat | 17 | ≈ 5.5 KB |
| 10,000,000 sat | 21 | ≈ 6.8 KB |

**Against the owner's limit of about 20 MB per 1,000 payments on a tower:**
- about 3.6 to 6.8 MB per tower per 1,000 payments;
- a payment in two parts fits within 20 KB at any size, and in three parts up to 1,000,000 sat.

**Can it answer a bribe or a spike?** Yes (1.4):
- a bribe must exceed p/α;
- a spike must hold the top rung's rate for D/2 blocks.

**Can it answer a rise?** Yes, up to the payment's value. Below that value the payment is in the honest floor that every Lightning receiver has (7).

### 5.2 The member's commitment: levels signed in advance (considered, not adopted)

- **The member's commitment** could be signed at L_c fee levels, each a separate txid, revocable by the same per-commitment secret.
- **Its HTLC-success** could be signed at L_s levels by the host. That needs an exception to owner decision 3 for second-stage transactions.

**Sizes per state** [R]:
- the commitment is about 240 vB + 43 vB per payment, about 400 bytes; the HTLC-success is about 219 vB, 460 bytes;
- 4 × 4 levels come to about 1.6 KB + 7.4 KB ≈ 9 KB per state per payment;
- **none of it may go to a tower** (W2), so only an awake member could use it;
- the host would keep a penalty per level and per state.

**It answers neither the sleeping member nor W2.** Once the host goes first (5.1), it adds little. **Not adopted** (D-claimsafe-13).

### 5.3 The member's own route (draft 1's design, now optional)

| HTLC-success option | Coinless rate | Note |
|---|---|---|
| Today: zero fee, 330-sat keyed anchor (CN-12, CH-25) | ≈ 1.1 sat/vB | Needs a package (L7 (b)) |
| **Fee inside at `commit_feerate`, host-funded** (the payment output carries amount + 330 + fee) | R, alone | The host locks R × 219 sat per pending payment: 1,095 sat at R = 5. Fixed txid kept. `htlc_min` unchanged |
| Fee inside, from the payment | R | Raises `htlc_min` by about R × 219: small payments trimmed |

**Kept: the fee inside, host-funded** (D-claimsafe-3). It lets an awake member that sees the host withhold go first while fees are at or below R/2, before `go_on_chain_by(h)`, for payments below the bribe size (C5). Doing so denies the host its choice of moment (section 7).

No siphoning: the 2020 attack needed `SIGHASH_SINGLE|ANYONECANPAY` [P Riard 2020; BOLT PR #824], and both reviews confirm `SIGHASH_ALL` has none.

## 6. The sleeping member and the towers

### 6.1 The order of events

1. **Commit.** The payment is irrevocably committed (L9). In the same update the member has checked and signed the host's HTLC-timeout for it **with nSequence D**. It refuses any other value (fail closed, CN-14).
2. **Decide to release.** All of these must hold:
   - the estimate is known (9.1 item 6);
   - p ≥ p_min, or p fits in L6;
   - no other released payment is unsettled (C2);
   - L8 holds.
3. **Sign the ladder** (5.1), secret inside. **Journal it before anything is sent** (S1). From this step on the payment counts as released, even if the release message never leaves.
4. **Hand it over.**
   - Encrypt one claim blob under SHA256(txid of the host's current commitment), with locator = its first 16 bytes (`watchtower.md` 2.1's scheme, keyed by the *current* host commitment).
   - Send it to every tower.
   - Wait for **signed acknowledgements from at least two counting towers** (`watchtower.md` 5, 7.2).
   - Put the ladder in the locked watcher's bundle.
   - If the acknowledgements do not arrive, release only within C3, or not at all.
5. **Release.** Send `update_fulfill_htlc`.
6. **Settle** as BOLT 2: the host's revocation. The claim blob is then harmless: against the now-revoked commitment the penalty blob takes everything anyway. The member may replace it with that penalty blob to save space.
7. **If the host withholds,** nobody needs to act until the host publishes its commitment, at the latest before E. The towers and the watcher then broadcast the rungs (5.1). If the host never publishes, the payouts at E pay the member (`exit.md` 4.4).

### 6.2 What a tower may learn, and when

| Who | Learns the secret | Why that is safe |
|---|---|---|
| A tower not run by the host | Only when the host's commitment appears on chain: the key is that commitment's txid, which only the host and the member know until then | The secret goes on chain moments later anyway. An upstream node colluding with this tower learns nothing early |
| A tower run by the host, or one the host told the txid | At step 4: the time of one round trip before step 5 | The member decided to release at step 3. The host learning the secret seconds earlier changes nothing |
| Any tower, before step 3 | Never: nothing is sent before the decision | A secret given before the decision would let a host-run tower release for the member, past the release checks. That is the "too early" hazard, closed by the order |

### 6.3 What a dishonest or host-run tower can do

- **Stay silent.** Then another tower or the watcher acts: one honest, running copy suffices.
- **Broadcast early.** It cannot: the rungs are valid only after the host's commitment confirms, each at its own BIP 68 height. A rung broadcast once it matures costs the member no more than the honest schedule would have.
- **Take money.** It cannot: every rung pays the member's own key.
- **Learn things.** A host-run tower reads the payment's size and secret, and learns which members are covered (`watchtower.md` 9).

### 6.4 How many towers, who pays, what is stored, for how long

- **How many.** At least two counting towers of different operators (`watchtower.md` 7.1, 7.2) acknowledge before release. A tower whose key is the host's, or that the person marked as the host's, does not count. The member cannot detect a host behind another name; that is the trust left in its choice of towers.
- **Who pays.**
  - The rung fees come from the payment, as a penalty takes its fee from what it sweeps (`watchtower.md` 10).
  - The blob is one more in the member's existing sessions. Nobody adds a coin.
- **What is stored.**
  - Per released payment: one claim blob of about 3.6 to 6.8 KB per part, padded to the session's `state_blob_size`.
  - At most one is live per channel (C2).
  - About 3.6 to 6.8 MB per 1,000 payments per tower, within the owner's 20 MB.
- **For how long.** Until replaced by the penalty blob, or until E plus `max_retention`.

### 6.5 With no tower

- **What must happen.** The ladder is pre-signed, so the member's device needs only to run once, even locked, within D blocks after the host's commitment confirms. It then broadcasts the highest rung that has matured.
- **Where that suffices.** A desktop watcher that is always on, or a phone opened at least daily in a calm market.
- **The risk.** A phone may be off when the host chooses to close, and the host sees it.
- **The rule.** With fewer than two counting acknowledgements the member releases only within `UNPROTECTED_MAX` (C3), unless the person has declared an always-on watcher.

### 6.6 What this needs from PR #309, the tower (SL2-B7) and the signer

| Where | What |
|---|---|
| PR #309 (`SOLO-TREE.md`, `channel.md` 2a) | **Nothing in the tree.** CN-1b's nSequence 1 covers spends of the channel outpoint; the HTLC-timeout spends a payment output, so D does not conflict. 5a ("R stays a term") fits. The end-date rule (iv) is unaffected |
| `channel.md` 5.1, 7.3, 11.1 | The host's HTLC-timeout input nSequence D. New release checks: L11, the claim blob acknowledged by two counting towers, or C3; L12, p ≥ p_min, or L6. L7 replaced. 11.1: the claim blob at release |
| `watchtower.md` 2, 4, 5, 11, 12 and SL2-B7 | A **claim blob** kind keyed by the host's current commitment (2.1's locator and key unchanged). 4: publishing the rungs on a match, as 4.3's ladder. 5: an acknowledgement before release. 11: its quota. 12: the line "cannot claim an incoming payment" becomes "can broadcast the member's pre-signed claim ladder; cannot sign one". W2 unchanged |
| `exit.md` 6.6, SL2-D1 (the locked watcher) | The watcher holds and broadcasts the ladder |
| The signer | A ladder-signing purpose: the member's HTLC key on the success leaf of the host's commitment. Policy: the output is the member's own key; no rung's fee above p − 330; the nSequence schedule; only for a payment journaled as released. And a refusal: never sign a host HTLC-timeout whose nSequence is not D. It belongs inside the existing channel-signing purpose, so the signer-boundary list does not grow |
| `journal.md` | The ladder and the acknowledgements saved before `update_fulfill_htlc` (save before send) |
| `terms.md` | A `claim_delay` term D |

## 7. The honest floor

**What no Lightning wallet can enforce:** a payment worth less than its claim.
- **With a UTXO** (anchors): a claim is about 316 vB at the market rate. Wallets refuse to spend more than the payment (Core Lightning, Eclair) or half of it (LND) [P].
- **Trimmed payments:** unenforceable everywhere.
- **Phoenix:** claims only at the commitment rate its LSP set [P].

**Ours, with the host going first:**
- **Enforceable:** every untrimmed payment above the life's floor (4.2), from the payment itself, with a claim of 152 vB rather than 316.
- **The difference: who chooses the moment.**
  - In Lightning the receiver goes on chain from release to h, a window the payer fixed.
  - Here the host chooses when to publish its commitment, any time before E. So a small payment faces the worst D/2-block stretch of the remaining life, not of a fixed window.
- **Mitigations:**
  - the floor p_min and the budget (C1);
  - an awake member's own route, which takes the moment back whenever fees are at or below R/2 (5.3);
  - a wider D (4.2: 17% to 9.7% for 10,000 sat in 2024–2026).

| | Payments it can enforce | What is left |
|---|---|---|
| Today, R = 0.1, coinless | none against an attacker | everything is trusted (rescuelimit) |
| Draft 1, coinless | every payment ≥ `htlc_min` while fees stay at or below R/2 at release and below R after | spikes priced per host; bribes above about 200·f; asleep members; months of refusals |
| **Draft 2, coinless** | **every payment above p_min, any market, asleep or not, with one honest tower** | below p_min: `UNPROTECTED_MAX`; time until the host closes (≤ E) |
| Draft 2, with a coin | the same; the coin is not needed for incoming payments | — |

## 8. What R costs, including extreme months

**The host's locked capital per factory** [R, `costs.py`]:
- tree fees;
- one commitment fee (240 vB) and one channel payout (125 vB) per channel;
- for the solo tree, also the distribution transaction and the tree payouts (253 + 2 × 167 vB, PR #309's T1-4; revcsa L2).

The HTLC-success fee uses V_htlc = 219 vB (revcsa L1).

| R (sat/vB) | T1-4 locked | Solo-4 locked | Per pending payment (HTLC-success fee) | 12 pending | T1-4 path, own route | Solo-4 path |
|---|---|---|---|---|---|---|
| 0.1 | 315 | 258 | 22 | 264 | 109 | 80 |
| 1 | 3,125 | 2,548 | 219 | 2,628 | 1,084 | 793 |
| 5 | 15,625 | 12,740 | 1,095 | 13,140 | 5,420 | 3,965 |
| 10 | 31,250 | 25,480 | 2,190 | 26,280 | 10,840 | 7,930 |
| 20 | 62,500 | 50,960 | 4,380 | 52,560 | 21,680 | 15,860 |
| 50 | 156,250 | 127,400 | 10,950 | 131,400 | 54,200 | 39,650 |
| 130 (the rule's p90, 2024–26) | 406,250 | 331,240 | 28,470 | 341,640 | 140,920 | 103,090 |
| 406 (the rule's p90, 2017–26) | 1,268,750 | 1,034,488 | 88,914 | 1,066,968 | 440,104 | 321,958 |
| 920 (the rule's max) | 2,875,000 | 2,344,160 | 201,480 | 2,417,760 | 997,280 | 729,560 |

(T1-4's payouts are not in its column; the T tree is being replaced by #309.)

**Reading.**
- **Above about 50,** a factory of 100,000-sat channels cannot hold its own prepaid fees: a path costs more than a channel.
- **The draft-1 rule, uncapped, reaches 130 to 920.** That is why draft 2 recommends a **ceiling of 20** (D-claimsafe-2).
  - Above the ceiling the factory is made at 20, not refused.
  - Incoming payments stay safe through the host's commitment (4.2). Only the member's own route waits for fees below 10.
  - A member refuses terms whose channel is below PR #309's receipt floor at that R (`terms.md` 4.2b). It then gets no channel that month, rather than a channel it cannot afford to use.
- **Capital cost.** It is returned when the tree is not published: "tree node fees are default-paid by the LSP" and "recovered if the LSP reaps the UTXO without publishing the entire tree" [S 1143/13:11]. At 5% a year over 30 days it is about 32 sat per member at R = 10 in T1-4.
- **Forced exits.** Each published path spends R × its vbytes of the host's funding.
- **Griefing (revcsa M3).** A member can burn the host's prepaid fees by forcing itself out. That is the host's cost, priced through the reserved chain-cost joining fee (term 70).
- **The member at E pays nothing more:** payouts pay R.

## 9. Recommendation

### 9.1 The design

1. **The host goes first** (1.4). The member signs the host's HTLC-timeout only with nSequence D. `claim_delay` D = 144 on real factories. On signet, 36 is proposed, because signet has no fee market and tests wait less. Regtest asserts D = 144.
2. **The claim ladder** (5.1). Signed at release, journaled, acknowledged by two counting towers, and held by the locked watcher before `update_fulfill_htlc` (6.1).
3. **For a released, unsettled payment, the member publishes its own commitment only by its own route:** before `go_on_chain_by(h)`, below the bribe size (C5), and with the estimate at most R/2. Otherwise it waits for the host or for E.
4. **R per factory:** R = min(20, max(5, 2 × the 90-day q90 of block medians)) on real factories; 0.1 on signet. The member checks it against its own floor computed the same way (SR-5). With no chain view of its own it uses an owner-set default. **The owner chooses** (D-claimsafe-2).
5. **The small-payment floor p_min** = 330 + 152 × 2 × L, where L is the highest rate the counted servers' estimates held for 72 consecutive blocks over the last 90 days, as recorded by the wallet.
   - The factor 2 is a margin.
   - With less than 90 days recorded, an owner-set default applies (proposed 50,000 sat).
   - A payment below p_min is not refused: it counts toward L6's `UNPROTECTED_MAX`.
6. **The estimate** (revcsa M4, revcsb M3). For each server not run by the host's operator (`exit.md` 4.6, `watchtower.md` 7.2), take the larger of:
   - its 1-block and 2-block fee estimates (`/fee-estimates`);
   - the rate at which its mempool's fee histogram fills one block (`/mempool`).

   The estimate is the **maximum** over at least two such servers, and over the last 6 blocks the wallet has seen. If any of these is unknown, the estimate is unknown, and the member does not release (fail closed). A host-fed low estimate can then only mis-set p_min and the start rung, which the margin covers. It no longer decides whether large payments are safe.
7. **Commitments** keep CN-15 and CN-15a. **HTLC transactions** pay `commit_feerate` inside, host-funded, for the member's own route (5.3).
8. **Kept from rescuelimit:**
   - settled means revoked;
   - one release at a time (C2);
   - count by payment hash, keysend included;
   - nothing more released after an unsettled payment;
   - the release-check fix.
9. **Dropped for payments above p_min:** A5_min, the 390,000 cap and the reserved coin. The ladder is the "bump from the payment itself" on which revcsb's D-revcsb-1 conditioned the drop. `UNPROTECTED_MAX` stays for trimmed payments, payments below p_min, releases without towers, and backups (L5).
10. **The window, corrected (revcsb L2).** L8 stays: `h ≥ tip + (n + 1)·A + (B − 1) + M`, with M_spike ≥ 144 on real factories. No release after `go_on_chain_by(h)` (revcsa L3: a held payment released late must still have the full window).

### 9.2 What changes

| Where | Change |
|---|---|
| `spec/channel.md` 5.1, 5.2 (CN-14), 7.3 (L7 replaced; L11, L12 added), 11.1, 15 | The host's HTLC-timeout nSequence D. The member's check on it. HTLC transactions pay `commit_feerate` inside, host-funded. The release checks. The claim blob. A recorded departure |
| `spec/watchtower.md` 2, 4, 5, 11, 12 | The claim blob (6.6) |
| `spec/exit.md` 4.4, 5.x, 6.6 | Incoming payments are claimed from the host's commitment. The member's own route is optional. The watcher holds the ladder |
| `spec/terms.md` | `claim_delay` D. The R rule with its ceiling |
| `spec/journal.md` | The ladder and acknowledgements saved before release |
| `core/channel`, `core/tower`, the signer | HTLC-timeout nSequence, ladder signing and checks, the blob kind |
| Lobby and screens | "Payments above X are claimable on chain from the payment itself; smaller ones count toward your unprotected budget"; tower status before receiving |

### 9.3 Tests, failing first where they test a change

Each asserts amounts, txids and who can spend. The member is coinless unless stated. Regtest, R = 5, D = 144. The market is set with `-blockmintxfee` and filler transactions.

1. **CS-11, the sleeping member** (revcsa H2, revcsb M2).
   - Setup: the member releases, then is stopped. The host withholds `revoke_and_ack`, waits past h, publishes its path and commitment, and its HTLC-timeout is broadcast at once.
   - Expected: the HTLC-timeout is refused as non-final (BIP 68) until confirmation + 144. The tower's rung 0 confirms. The member's key receives p − rung fee.
   - Fails today: today the timeout carries nSequence 1 and wins.
2. **CS-12, D is checked.** A host HTLC-timeout signature request with nSequence 1 is refused, the update is refused, and the channel state is unchanged (unit and simulator).
3. **CS-13, a tower skipping rungs.** Broadcasting the top rung right after the commitment confirms is refused as non-final. Rung j is accepted at confirmation + 1 + j·s.
4. **CS-14, one spike against many** (revcsa H1's test, adapted).
   - Setup: N = 8 members each release one payment, and the host withholds every revocation. It publishes all eight commitments, then fills every block with fillers at 2× the lowest member's rung rate for 72 blocks.
   - Expected: each member's claim confirms once its rung exceeds the filler rate. Each amount is asserted.
   - A ninth release while the first is unsettled is refused (C2).
5. **CS-15, the bribe.** Not on regtest. A unit check that the top rung's fee equals p − 330 and that every rung's output is the member's key.
6. **CS-16, no towers.** With one counting acknowledgement, a release above `UNPROTECTED_MAX` is refused (simulator).
7. **CS-17, the estimate fails closed.** With one server down or run by the host, release is refused (unit).
8. **CS-18, a revoked host commitment carrying a claim blob.** Penalty and ladder both pay the member, and the member's total is asserted.
9. **CS-19, small payments.** A payment below p_min counts toward L6 and is refused when L6 is full (simulator).
10. **CS-1 to CS-10 of draft 1** stay for the member's own route (5.3): plain claim, pins, cycling, the host's commitment first, a shared step, the market above R, the end date, the HTLC fee vectors, a late start and small payments. CS-6's forced release now expects the host-commitment route to recover the payment.

### 9.4 The end-date hold (owner question 7): decided by the owner

The owner decided question 7 on 2026-12-17: rule (iv) of #295 with its hard ceiling, in force in PR #309 (`exit.md` 6.4a step 3; `SOLO-TREE.md` 5).

This study's effect on it:
- Payouts pay R themselves. So at a market at or below R a payout is mined alone, whatever the pin, and the hold exists only above R. PR #309's 5a lists the free hold's figures as moving with R.
- At R = 0.1 nothing changes.
- The host-goes-first change does not touch E.

### 9.5 Signet and real factories

- **Signet:** R = 0.1 and D = 36 (proposed). Signet has no fee market, and the coin cost stays low. Regtest proves the design (9.3).
- **Real factories:** 9.1. **The owner chooses** R's rule, its ceiling, D and p_min's default.

## 10. Prior art

**The designer** (first).
- **The requirement:** "We must ensure that the LSP cannot steal funds" [S 1143/1:12; 1242/1:12].
- **Tree nodes pay fees:** "I intend that all tree nodes pay non-0 fee … they require exogenous funds" [S 1143/13:7-9]; "***tree node fees are default-paid by the LSP***" [S 1143/13:11].
- **The kickoff's fee in a spike, and his answer** [S 1242/1:701-706]. "during fee spikes, if the client cannot pay exogenous fees, it cannot initiate a unilateral exit". Then: "Fortunately, the inversion of timeout default … forces the LSP to publish tree nodes … the combination of both schemes covers that weakness."
  - Draft 1 misread this as accepting the residual (revcsa M3).
  - His backstop covers balances, not a payment whose expiry is before E. **Section 1.4 extends it to payments in flight.**
- **Client commitments at several rates** [S 1143/21:21, :27]: "funded endogenously by the client-side owned funds and possibly the HTLCs they offered". HTLC-success and HTLC-failure pay "the same feerate as the commitment transactions". It is incentive-compatible because "the side that holds that commitment transaction is the one whose funds are deducted".
  - **5.3's host-funded fee is the opposite funding direction:** a tagged departure (D-claimsafe-3).
  - The ladder (5.1) is endogenous in his sense: it comes from the payment.
- **0-fee commitments** [S 1242/1:989]: already a recorded departure (CN-D5).
- **Deadlines** [S 1143/16:135-140; 1242/1:784-786].
- **The ladder** [S 1242/1:868-870]: 30 days active, 3 days dying; the model's 30-day life follows it.
- **The high-fee old-state attack** [S 1143/13:15-40], for stage 2. **The LSP pays for unilateral exit** [S 1143/26:9; 1242/1:46].

**Lightning** [P].
- **The offerer's timeout.** No deployed Lightning wallet delays the offerer's HTLC-timeout relative to its commitment: BOLT 3's anchor channels use nSequence 1, and the receiver must go on chain before the expiry. D is our departure (D-claimsafe-11). It is possible here only because the tree's end date forces the host to close first.
- **LND** escalates its direct preimage claim on the remote commitment from the payment's own value toward the deadline (`htlc_success_resolver.go`, `sweep/fee_function.go`, budget 50%). The ladder pre-signs that escalation for a tower without keys. Invoices use `DefaultBitcoinTimeLockDelta` 80.
- **LDK:** zero-fee HTLC transactions with `BumpTransactionEvent`; `MIN_FINAL_CLTV_EXPIRY_DELTA` 42 (our arithmetic); ldk-node's 25,000-sat anchor reserve, and its warning that trusted peers "may not be closed if they refuse to do so".
- **Core Lightning:** "Not spending %s in fees to get an HTLC worth %s!"; `cltv-final` 18; `min-emergency-msat` 25,000 sat.
- **Eclair:** HTLC fees capped at the input value; final delta 30; `anchor-output-max-commit-feerate` 10.
- **Phoenix** (lightning-kmp):
  - its HTLC-success pays the commitment rate out of the HTLC (`Transactions.kt`);
  - it has no anchor for CPFP on its own close (`Helpers.kt`), and the LSP sets the rate by `update_fee`;
  - the library default final delta is 144; its maintainer reports 24 to 36 in practice (Delving 1453);
  - its FAQ wording "trust-minimized, but not trustless" was not re-checked (revcsa L5).
- **Watchtowers.** LND's and Eclair's towers hold only justice transactions. None claims an incoming payment for a sleeping receiver.
- **The fee-siphoning history.** Riard, lightning-dev 2020-09-10; BOLT PR #824, merged 2021-08-30. It needs `SIGHASH_SINGLE|ANYONECANPAY`.

Links:
- [lightning-kmp](https://github.com/ACINQ/lightning-kmp)
- [rust-lightning](https://github.com/lightningdevkit/rust-lightning)
- [ldk-node](https://github.com/lightningdevkit/ldk-node)
- [lnd](https://github.com/lightningnetwork/lnd)
- [Core Lightning](https://github.com/ElementsProject/lightning)
- [Eclair](https://github.com/ACINQ/eclair)
- [Phoenix FAQ](https://phoenix.acinq.co/content/faq.md)
- [Delving 1453](https://delvingbitcoin.org/t/zero-fee-commitments-for-mobile-wallets/1453)
- [BOLT PR #824](https://github.com/lightning/bolts/pull/824)

## 11. Trust, restated plainly

**Enforceable with no trust in the host** (advanceless design-2 tree, this design):
- the member's balance: penalties, and the payouts at E;
- **every incoming payment above p_min**, released or not, whether the member is awake or asleep, at any fee level and at any R;
- no spike, bribe, pin, cycle or shared step pays for the host.

**Still depends on something:**
1. **On a tower or the member's own device.** At least one copy of the ladder must be broadcast within D blocks after the host's commitment confirms. That needs one of the member's counting towers to be honest and running, or the member's device to run once in that time. The member chooses whom to rely on. A tower can fail it; it cannot rob it.
2. **On the market, for small payments only.** Below the floor p_min, a host that waits for a natural fee stretch can keep the payment. These count in `UNPROTECTED_MAX`, as trimmed payments do.
3. **On the fee estimate's servers** (two, not the host's), for p_min and the start rung only. A wrong estimate can expose small payments; it cannot expose large ones.
4. **On time.** A withholding host keeps a payment, or the whole channel, out of reach until it closes, at the latest E, plus the end-date hold if fees are above R. The money is delayed, not lost.
5. **On miners** not censoring a claim that pays up to the payment's value for D/2 blocks. Lightning assumes the same.
6. **On the tree being advanceless.** Stage 2's timed states need their own study.

**Compared with an ordinary Lightning channel:**
- **With a coin:** equal for payments above p_min, and better in two ways: no coin, and an uncontested window of D blocks.
  - Worse: the host, not the expiry, picks when the window opens, so small payments face the worst stretch of the life.
  - Worse: a withholding host can hold the channel up to E, where a Lightning peer's force-close resolves in hours to days.
- **Without a coin** (Phoenix): better. Phoenix's claim depends on the commitment rate its LSP chose and on being online before the expiry, and it has no tower for incoming payments.

## 12. Decisions

- **D-claimsafe-1** `[CRITICAL] How a coinless member's incoming payment is enforced — designer: "the LSP cannot steal funds" (1143/1:12); the inversion backstop for balances (1242/1:701-706) — options: R = 0.1 with a trust allowance (rejected by the owner); draft 1's member-goes-first path at a market-tracking R (reviews: spike priced per host, bribe, asleep); the host goes first (D on the host's HTLC-timeout plus a payment-funded claim ladder held by two towers) — choice: the host goes first, with draft 1's route kept as the member's option for small payments in calm fees. It closes revcsa H1/H2 and revcsb H1/M1/M2 for payments above p_min, at any R — revisit if regtest CS-11 to CS-19 disagree, or for stage 2.`
- **D-claimsafe-2** `[OPTIONS] R for real factories — project: 0.1 on signet; designer: "reasonable for most times" — options: fixed 5/10/20; the draft-1 rule uncapped (p90 130 and 406, max 920: 8); the rule with a ceiling 20; 0.1 everywhere (incoming payments no longer need R) — choice: min(20, max(5, 2 × 90-day q90)); R now serves exits, the end-date hold and the member's own route; owner decides — revisit with the owner's answer.`
- **D-claimsafe-3** `[DEVIATION] HTLC transactions pay commit_feerate inside, host-funded — BOLT 3: zero-fee HTLC transactions; CN-12: fee 0; designer 1143/21: dependent transactions at the commitment's rate, funded by the commitment's holder (endogenous) — options: keep zero; from the payment; from the host — choice: from the host, for the member's own route only; it departs from 1143/21's funding direction (host-funded where he has the holder pay), and lets a member burn the host's prepaid fee by forcing out (the host's cost, term 70) — revisit if the owner drops the member's own route.`
- **D-claimsafe-4** `[OPTIONS] The release checks — options: draft 1's "estimate ≤ R/2"; this draft's two tower acknowledgements, D checked, p ≥ p_min or within L6, the estimate known — choice: the latter; "≤ R/2" applies only to the member's own route — revisit with the tower's build.`
- **D-claimsafe-5** `[OPTIONS] The window — options: today's L8; M_spike 144 — choice: L8 with M_spike ≥ 144 for the member's own route; no release after go_on_chain_by (revcsb L2, revcsa L3) — revisit if the own route is dropped.`
- **D-claimsafe-6** `[UNCLEAR] A tree rate fixed for a factory's life — choice: accept it, now harmless for incoming payments; re-priced at each laddered factory — revisit for exits if refusal time matters to the owner.`
- **D-claimsafe-7** `[OPTIONS] What is dropped — revcsb D-revcsb-1: keep a coinless cap until a bump from the payment exists — choice: the ladder is that bump; drop A5_min, the 390,000 cap and the reserved coin for payments above p_min; keep UNPROTECTED_MAX for trimmed, below-p_min and no-tower payments and backups. If the owner rejects D, keep C4 instead — revisit never for the kept rules.`
- **D-claimsafe-8** `[OPTIONS] Signet — choice: R = 0.1, D = 36 on signet; regtest proves D = 144 — revisit if signet gains a fee market.`
- **D-claimsafe-9** `[UNCLEAR] Model limits — averaged points (12 to 149 blocks), whole sat/vB, third-party data; draft 1's look-ahead corrected (lag72 gives ten times draft 1's loss share) — choice: report per event, with the pessimistic estimator — revisit with full-resolution block data.`
- **D-claimsafe-10** `[OPTIONS] A stake on a revealed secret — choice: none; the ladder makes theft of payments above p_min unprofitable without one — revisit with PTLCs.`
- **D-claimsafe-11** `[DEVIATION] The host's HTLC-timeout carries nSequence D — BOLT 3 (anchors) and the taproot extension: nSequence 1; the receiver goes first before the expiry — options: D = 72 / 144 / 288; no D (draft 1) — choice: D = 144 on real factories, 36 on signet (owner); the host's cltv_expiry_delta toward members grows by D (about a day of payers' lock time) — revisit if payers or routing refuse the longer delta.`
- **D-claimsafe-12** `[DEVIATION] A tower holds and broadcasts the member's claim ladder — watchtower.md 12: "cannot claim an incoming payment" — options: keep it so (the member must be awake); the ladder in the tower — choice: the ladder, keyed by the host's current commitment, sent only after the release decision (6.1, 6.2); W2 unchanged since nothing of the member's own commitment leaves — revisit if a tower attack on the ladder is found.`
- **D-claimsafe-13** `[OPTIONS] Rising fees on the member's own commitment (levels signed in advance) — options: levels (about 9 KB per state, member-only by W2, a host penalty per level, an exception to owner decision 3); none — choice: none; the ladder on the host's commitment answers the same threats for a sleeping member — revisit if the member's own route becomes the main one.`
- **D-claimsafe-14** `[OPTIONS] The small-payment floor and the no-tower cap — options: refuse below p_min; count in UNPROTECTED_MAX; no floor — choice: count in UNPROTECTED_MAX (C1), with p_min from 90 days of the wallet's own estimates × 2 and an owner default of 50,000 sat until then; C3 for fewer than two tower acknowledgements — revisit with mobile wake-up data and tower uptime.`
- **D-claimsafe-15** `[UNCLEAR] Scope — the result rests on one tree version per output and the end-date backstop — choice: the claims are narrowed to the advanceless design-2 trees (T, #309's solo tree), the first milestone's; stage 2's timed states need their own study. No [MILESTONE-ONLY] marker is added here, since nothing in the spec changes yet: the spec pass that adopts this design adds one with an MT number — revisit at stage 2.`

The reviewers' decisions:
- D-revcsa-1 is answered by 1.4 and 4.4 (the bound per host, with no cap needed above p_min);
- D-revcsa-2 and revcsb M2 by section 6;
- D-revcsa-3 and revcsb M3 by 9.1 item 6;
- D-revcsb-1 by D-claimsafe-7;
- D-revcsb-2 by 5.1 (a ladder from the payment, on the host's commitment).

## 13. What this study did not check

- A regtest run of any CS test (9.3).
- The exact claim and HTLC-success sizes (V-CH-14).
- Block data at full resolution. The 4.2 floors come from 72- and 149-block points.
- Whether wallets' chain servers expose the mempool histogram everywhere (Esplora does; Electrum servers do not).
- Stage 2.
- Phoenix's FAQ wording and current lightning-kmp channel types (revcsa L5).

## 14. Reproducing

The scripts are committed under `tools/claimsafe/` (revcsa L6). They read the saved series and fetch nothing.
- `market.py`: draft 1's fixed R.
- `byyear.py`: draft 1's per-year table.
- `adaptive.py`: draft 1's R per factory.
- `costs.py`: draft 1's capital and spike tables.
- `round1.py`:
  - part 1: 4.1 corrected, re-centred, three estimators, episodes;
  - part 2: 4.2's floors.
- `adapt_r1.py`: 4.1's per-factory table, corrected.

The data are mempool.space's `/api/v1/mining/blocks/fee-rates/{3m,3y,all}`, fetched 2026-12-17. Save them as `fr3m.json`, `fr3y.json` and `frall.json` and pass the path.

## 15. Changes, revcsa and revcsb

| Finding | Where answered |
|---|---|
| revcsa H1, revcsb H1: one spike against a host's whole book | The host goes first (1.4): a spike must beat each member's top rung, and would need about 470,000 simultaneous victims; per-host comparison in 4.4; caps in 4.5 (C4 if D is rejected) |
| revcsa H2, revcsb M2: the asleep member | Section 6: the ladder at two towers and the watcher before release; W2 kept |
| revcsb M1: bribery past a fixed-fee HTLC-success | 1.4 and 5.1: the ladder reaches p − 330, so a bribe must exceed p/α; the fixed-fee route only below about 200·f (C5) |
| revcsa M1: precision, alignment, look-ahead, per-event | Section 3 corrections; 4.1 reported in episodes with dates; lag72 estimator |
| revcsa M2: extreme R | Section 8 rows at 130, 406 and 920; a ceiling of 20; the channel floor rule |
| revcsa M3: 1242/1:701 and 1143/21 | Section 10 corrected; 1.4 extends his backstop; D-claimsafe-3 tagged |
| revcsa M4, revcsb M3: the estimate | 9.1 item 6: short targets, the mempool, the max over two non-host servers and six blocks, fail closed |
| revcsa M5: scope | The scope line at the top; D-claimsafe-15 |
| revcsa L1: V_htlc 219 | Sections 1.3, 5.3, 8 |
| revcsa L2: payouts in the capital table | Section 8 (solo) |
| revcsa L3: hold then release | 9.1 item 10 |
| revcsa L4: cite #309 | Sections 2, 6.6, 8 |
| revcsa L6: commit the model | `tools/claimsafe/`, section 14 |
| revcsb L1: the stake only when the path would stay off chain | 4.3 |
| revcsb L2: the window formula | 9.1 item 10 |
| revcsb L3: coarse data at small R | Section 3 |
| Owner question 7 decided (PR #309) | 9.4 |
