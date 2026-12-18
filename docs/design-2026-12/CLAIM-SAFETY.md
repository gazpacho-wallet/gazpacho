# Claim safety: an incoming payment a thieving host cannot keep, for a member with no coin

Design study, **draft 3**, 2026-12-17 (job claimsafe; fix round 1 answered reviews revcsa and revcsb, section 15; fix round 2 answers their re-checks, section 16; 2026-12-18: 9.6 (b′) brings payers' lock to the ≈ 380 the re-check asked for, matching 1.4). **SAFE lane, documents only.** No spec text changed. Proposed, for review and the owner.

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

**Draft 3 closes the two openings the re-checks found** (section 16):
- **One ladder, one host commitment (R-H1).** The member sends its fulfil before any further `commitment_signed`, and releases only on a quiet channel. So every host commitment it signs after the ladder lacks the payment (6.7).
- **The member's own commitment stays off chain (R-H2, RC-M1).** While a released, unsettled payment of at least p_min is on it, no automatic path and no default button publishes it. Leaving goes as far as the channel output and waits for the host's commitment or E. Every path in the specs and the code is listed in 1.5.
- **Sealed hand-off (R-M1).** The towers get the ladder sealed. The seal follows only after two have acknowledged, and the release counts from the first seal sent (6.1).

**What a thief host can still do** (section 4.4):
- **Buy blocks.** It would have to hold every block above the member's top rung for the second half of D, whose rung rate is (p − 330)/152 sat/vB. That costs at least 72 × 10⁶ × (p − 330)/152 sat (72 = D/2): 46 BTC to deny one payment of 10,000 sat. It robs everyone below that rate at once only if more than about 470,000 of its members released at the same moment.
- **Bribe miners.** A miner would have to give up an in-band fee of about p. So the bribe exceeds p/α, which is more than the payment.
- **Neither depends on R.**

**What still depends on something, plainly.**
1. **One honest, running tower** (or the member's own device online once in D blocks after the host's close). The member picks the towers, and a tower run by the host does not count (`watchtower.md` 7.2).
2. **Small payments.** The host can wait, until E, for a natural fee stretch in which a small payment's whole value does not pay its 152-vB claim. In 2024–2026 a payment of 10,000 sat was exposed in 17% of 30-day factory lives, 50,000 sat in 5.7%, and 100,000 sat in none. Since 2017 the figures are 37%, 7.1% and 2.5% [M, 4.2]. The member counts payments below a floor p_min in `UNPROTECTED_MAX`: by default max(50,000, twice the recent level), or 150,000 without server history (4.6).
3. **Time.** A withholding host keeps the payment, and the whole channel balance, out of reach until it closes, at the latest E (1.6): liveness, not money. It can also choose the moment, and so the fee the member's claim pays: at worst about 115,000 sat in 2024–2026 and 212,000 since 2017, never more than the payment, and costing the host more (4.3).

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

**Pins and cycling on the claim.** The host's commitment is confirmed before the claim enters the mempool. During those D blocks no other spend of the payment output is valid (the revocation path needs a secret only the member holds for a current state). So there is nothing to pin with and nothing to cycle against. Replacing one rung by the next obeys the replacement rules, because each rung raises both the rate and the absolute fee by half, far above the incremental relay fee.

**Timelock bribery.** For a miner to skip the claim, it must expect more from the host's timeout D blocks later than from the claim now. During the top-rung half of D the claim pays about p. So the bribe B must satisfy α × B > p for the smallest active miner, which means B > p/α > p, more than the host gains.

**A spike.** The claim enters any block whose clearing rate is at or below its current rung. To deny it, the host must keep every block of the D-block window above the rung of that moment. The top rung alone gives the lower bound: D/2 × 10⁶ × (p − 330)/152 sat. **One spike robs every member whose top-rung rate is below the spike rate.** So it pays only when the victims' payments together exceed its cost: N × p > D/2 × 10⁶ × p/152, that is N > 473,700 members at D = 144, all released and all closed at the same moment. Each of those closes first needs about 300 vB of the host's own transactions confirmed, about 142 full blocks for 473,700 members. **No R appears.**

**What the member must not do: publish its own commitment.** On its own commitment the host's direct timeout has `1 CSV` (script). A member that publishes its own commitment for a released payment re-enters 1.3 items 5 and 6. A host withholding from many members at once can drive them there at a moment it chose, then buy one spike (revcsb R-H2). So for a released, unsettled payment **of at least p_min**, nothing publishes the member's own commitment (1.5). The optional own route of 5.3 is kept only **below p_min**, where the ladder cannot help anyway.

**A spike that tops up a natural high (RC-L1).** The bound above assumes a calm market. A host that waits for a natural stretch near a rung only has to lift blocks the rest of the way, and one lift serves every victim below it. The 2× margin in p_min covers natural levels up to half the top rung. Lifting a block from r/2 to r still costs about 10⁶ × r/2, so the victim count stays above about 237,000.

**What it costs the host and payers.** The host must go on chain for a silent member before its own upstream expiry and wait D. So its `cltv_expiry_delta` toward members grows by D. Draft 2's "about one day longer" understated the payers' total lock (revcsa RC-M2). Section 9.6 gives the real figure, about 524 blocks on the last two hops as drafted, and how to cut it to about 386 by default (9.6 (b′)), or about 256 at the host's choice.

**The designer.** His answer to a coinless client stuck in a fee spike is the inverted timeout default: "forces the LSP to publish tree nodes … the combination of both schemes covers that weakness" [S 1242/1:701-706]. It covers balances, not a payment whose expiry is before E (revcsa M3). The host-goes-first change **extends his backstop to payments in flight**: the host must publish before E, and once it does, D gives the member the first move.

### 1.5 The member's own commitment stays off chain (R-H2, RC-M1)

**The hold.** While the member's latest commitment carries a released, unsettled payment of at least p_min, the member's wallet MUST NOT publish that commitment, by any path:
- not automatically;
- not by a default button;
- not on a deadline;
- not on a failure.

Leaving alone runs **only as far as the channel output**: the tree path, which is the host's prepaid cost and harmless to the member. Then it waits. The hold ends when any of these happens:
- the payment is settled (the host revokes the commitment carrying it);
- the host's commitment confirms (the ladder claims);
- the payouts at E spend the channel output.

Below p_min, today's rules stay (the own route, 5.3).

**Every path that can publish the member's own commitment** (main at `9d67a820`; specs and code):

| Where | Path today | Under the hold |
|---|---|---|
| `exit.md` 6.1 `payment_on_chain`, P-1 | Leave alone at `go_on_chain_by(h)` for a released, unremoved payment | Not a trigger for payments ≥ p_min; P-1 applies only below p_min |
| `exit.md` 4.4 `unlock_by` (design 2), bundle item B10; 10.x headline "Unlock … before block `unlock_by`, or a payment you received may be lost" | `go_on_chain_by(h)` of each released payment is a deadline; the locked watcher drives the person to unlock | Payments ≥ p_min leave `unlock_by`. The headline becomes "<host> has not settled a payment you received; it stays claimable; nothing to do" |
| `exit.md` 6.1 `host_fault` | Leave alone | Leave alone to the channel output, then wait |
| `exit.md` 6.1 `round_unfinished` | Leave alone, or an offer | The same, to the channel output |
| `exit.md` 6.1 `host_silent` (`HOST_SILENT_OFFER`) | Offer leaving now | The offer names the held payment. "Leaving now" goes to the channel output; waiting is the default |
| `exit.md` 6.1 `close_unanswered` | Offer leaving now (U-1) or waiting | As `host_silent`. A host that ignores `close_request` gains nothing (revcsb R-H2's test) |
| `exit.md` 6.1 `gate_failed`; `channel.md` CN-18 | Leave alone at once by the held path | Freeze, then leave to the channel output and wait |
| `exit.md` 6.1 `user`; `local-api.md` 16.3 (leave) | Leave alone | The same, with a response naming the hold. Publishing the own commitment anyway is not offered by default (D-claimsafe-17) |
| `exit.md` 6.1 `host_forcing`, `left_behind` | Nothing automatic unless a payment date needs it | Nothing automatic |
| `channel.md` 12.1 ("claimed on chain by `go_on_chain_by`") and 13.3 (failing the channel) | Claims released payments on chain by `go_on_chain_by` | Claimed from the host's commitment (the ladder) or at E |
| `payment.md` 9 (the payee's restart: "goes on chain at once") and PM-16 | Go on chain at `go_on_chain_by(h)` | As `payment_on_chain` |
| `exit.md` 6.7 (restore: `close_request` only), 12.2 (behind: never broadcast) | Already never publish the own commitment | Unchanged |
| Code: `core/channel/chan_claim.c` `gz_chcl_released` (its `due` at `go_on_chain_by`) and `gz_chcl_package` (own commitment and HTLC-success; built, not yet wired, SL2-D3a/b) | Builds the own-commitment claim | `due` only below p_min; the package refuses under the hold (a new `GZ_CHCL_E_HELD`) |
| Code: `core/node/exitslot.c` `gz_xe_begin` with `GZ_XE_WHY_USER` (local-api leave) and `GZ_XE_WHY_GATE_FAILED` | Publishes the tree path today; the channel half arrives with SL2-D3a | The channel half is held under the hold |
| Code: `core/node/chanpart.c` H3 items (`it->deadline = go_on_chain_by`), `core/exit/exit_bundle.c` `gz_xb_unlock_by`, `program/api.h` `lw_unlock_by` | A released payment's date counts toward `unlock_by` | Held payments ≥ p_min report no deadline |

**What the person loses by waiting.** No money: the payment stays claimable from the host's commitment, and the balance is paid by that commitment or at E. They lose **time**, and with it the channel: a withholding host keeps the whole channel balance (revcsb R-L2), not only the payment, out of reach until it publishes its commitment or until E, plus the end-date hold if fees are then above R.

### 1.6 A withheld payment traps the balance: how often, how long, what can be done

- **How often.**
  - An honest host withholds only if it stops between the member's fulfil and its own revocation, a window of one round trip per payment. It then settles when it restarts: its software MUST revoke on reestablish before anything else (new host rule, 9.7 piece CE-2).
  - A dishonest host can withhold whenever it likes. It gains nothing above p_min, loses the customer and the payment's routing fee, and shows its hand: the member's wallet sees the missing revocation within seconds.
- **How long.**
  - Until the host publishes its commitment, or until E.
  - For a payment at a random time in a 30-day life, that is 15 days on average and 30 at most, plus the designer's 3-day dying period [S 1242/1:868-870].
  - Then, after E, the end-date hold: at most until fees fall to R (PR #309 5; 9.4).
- **What can be done.**
  1. An attention code `payment_unsettled` names the host and E.
  2. A `close_request`: a host that answers with a cooperative close pays the balance and the payment at once.
  3. The person's own route, by explicit confirm only, showing what a withholding host could take. Default off (D-claimsafe-17).
  4. Shorter factory lives shorten the worst case.
  5. Other factories and channels are untouched.
- **What cannot be done** without reopening R-H2: leave with the balance before the host acts, while keeping the payment safe.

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

**Griefing: what a host can make the member burn (R-M2).** The host chooses when its commitment confirms, so the member's claim may have to pay at the worst 72-block stretch of the remaining life. The member's fee is the rung that confirms: at most 1.5 × that stretch's level × 152 vB (the ladder's step), and never more than p − 330. Per 30-day life [M, `floor_r2.py`]:

| Period | Burn bound, median life | 90th percentile | Worst life |
|---|---|---|---|
| 2024–2026 | 1,140 sat | 19,380 | 115,368 |
| 2017–2026 | 6,156 | 54,948 | 212,496 |

(Each value is capped at p − 330 for the payment at hand.)

What bounds it further:
1. **The host pays more.** To open the window at that stretch, the host must confirm its own commitment there. With its anchor child that is about 380 vB at the same level or above: at least about 1.7 times the member's burn, plus its path. A mining host gets back its share α of both.
2. **An awake member re-signs a rung live** at the estimate (as `exit.md` P1 lets a penalty), removing the step's overshoot.
3. **The owner may cap the ladder at p/2** (D-claimsafe-13, revised options). That halves the worst burn. A bribe still costs more than the payment for any miner below half the hash rate, and a spike still needs more than about 236,000 victims. The price is that p_min doubles.

The host gains nothing from the burn and loses the customer. Lightning's force-close griefing is of the same kind, but there the closing side's timing is limited by the HTLC's expiry. Here it is limited by E.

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
| C5. The member's own route only below p_min (draft 3; draft 2 had the bribe size) | Nothing: larger payments wait for the host (1.5) | Yes |
| **Second independent condition at release:** two counting towers' signed acknowledgements, and the estimate from two servers not run by the host | Release while either is missing (fail closed) | **Yes** |
| Spreading (one release at a time, MPP counted by hash) | Parallel releases | Kept |
| A wider window (D = 288) | Nothing; the host's routing delta grows by another day | Owner's option (4.2 rows) |

### 4.6 The small-payment floor since 2017: the owner's options (RC-M3, R-L1)

"None from 100,000" held in 2024–2026 only. Since 2017 a payment of 100,000 sat could be waited out in 2.5% of factory lives, and the worst life's floor was 142,000 sat (4.2).

Each rule sets p_min at a factory's start and is compared with what that factory's life then needed. That need is 330 + 152 × the highest level the block median held for 72 blocks during the life. Factories run one a day, with 90 days of history before each [M, `floor_r2.py`]:

| Rule for p_min | p_min median / p90 / max (sat), 2017–2026 | Lives where a payment above p_min could still be waited out | Share of lives in which 10k / 50k / 100k / 500k counts as unprotected |
|---|---|---|---|
| The wallet's own 90 days × 2 | 14,618 / 125,274 / 283,658 | 5.8% | 59% / 27% / 17% / 0 |
| The wallet's own 90 days × 4 | 28,906 / 250,218 / 566,986 | 2.4% | 78% / 44% / 27% / 5.1% |
| Fixed 50,000 (draft 2's default) | 50,000 | 7.3% | 100% / 0 / 0 / 0 |
| **Fixed 150,000** | 150,000 | **0** | 100% / 100% / 100% / 0 |
| **max(50,000, own 90 days × 2)** | 50,000 / 125,274 / 283,658 | **1.6%** | 100% / 27% / 17% / 0 |

In 2024–2026 alone, max(50,000, own × 2) left 3.0% of lives under-protected, and fixed 150,000 none.

**Reading.**
- "Under-protected" means some payment between p_min and that life's need could be waited out. It does not mean every payment of that size.
- "Unprotected" means counted toward `UNPROTECTED_MAX`, so the member receives it only within that budget.

**Recommended: max(50,000, the wallet's own 90 days × 2), and 150,000 until the wallet has 90 days of data** (D-claimsafe-14, revised).

**Where the 90 days come from (R-L1).** A phone asleep most of the day cannot keep a continuous record. The level L comes from the block fee-rate history that counted servers expose, where they do (mempool-style `/api/v1/mining/blocks/fee-rates/3m`). The wallet takes the **maximum** over two such servers not run by the host. With fewer than two, the fixed 150,000 applies. Plain Esplora and Electrum servers do not expose it.

## 5. Claim fees that rise from the payment

### 5.1 The host's commitment: the ladder

The member's direct claim on the host's commitment is its own transaction: single key, the secret, `1 CSV` (`channel.md` 4.3). So the member can set any fee up to the payment. It cannot sign live while asleep, so it **pre-signs a ladder at release**:
- **Rung j** pays a rate r_j = 0.11 × 1.5^j sat/vB, up to the top rung, whose fee is p − 330. Draft 2 doubled at each rung; draft 3 steps by 1.5, to bound the overshoot a host can make the member pay (4.3, R-M2).
  - 0.11 is `exit.md`'s start rate, owner decision C542.
  - The top rung always leaves the member a 330-sat output, never dust.
- **Rung j's input nSequence** is 1 + 2j: a rung every 2 blocks, so even the largest ladder (34 rungs) reaches its top by block 67, and the claim holds its top rate for at least the second half of D = 144. For a smaller D (signet), the step widens until the top still matures by D/2.
- This is the reviewed pattern of our penalty ladders: "every penalty rung k carries a BIP 68 relative lock … so no holder of the ladder can skip to the top rung" (`exit.md` CH-17, review of #145 A-M1) [C].
- A tower or watcher broadcasts rung 0 once the host's commitment has one confirmation. It then broadcasts each next rung as it matures, while the previous one is unconfirmed.

**Sizes** [R]:
- A claim is 152 vB, 325 bytes: one input spending the success leaf (63-byte script, a 65-byte control block), one P2TR output.
- Rungs from 0.11 up to the top:

| Payment | L (rungs) | Bytes per payment part |
|---|---|---|
| 10,000 sat | 17 | ≈ 5.5 KB |
| 1,000,000 sat | 29 | ≈ 9.4 KB |
| 10,000,000 sat | 34 | ≈ 11 KB |

**Against the owner's limit of about 20 MB per 1,000 payments on a tower:**
- about 5.5 to 11 MB per tower per 1,000 payments;
- a payment in two parts fits within 20 KB up to 1,000,000 sat per part.
- A claim reaches 5 sat/vB 21 blocks after the host's commitment confirms (rung 10), for every payment size. Draft 2 took about 40 (revcsa).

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

**Kept: the fee inside, host-funded** (D-claimsafe-3), for **payments below p_min only** (draft 3; revcsb D-revcsb-4). An awake member that sees the host withhold such a payment may go first while fees are at or below R/2, before `go_on_chain_by(h)`. That denies the host its choice of moment (section 7). Above p_min the own route is closed (1.5). Draft 2 allowed it up to the bribe size, and the re-check showed a host could drive many members onto it at once and buy one spike.

No siphoning: the 2020 attack needed `SIGHASH_SINGLE|ANYONECANPAY` [P Riard 2020; BOLT PR #824], and both reviews confirm `SIGHASH_ALL` has none.

## 6. The sleeping member and the towers

### 6.1 The order of events (draft 3: sealed, then released)

1. **Commit.** The payment is irrevocably committed (L9). In the same update the member has checked and signed the host's HTLC-timeout for it **with nSequence D**. It refuses any other value (fail closed, CN-14).
2. **Decide to release.** All of these must hold:
   - **the channel is quiet**: nothing pending in either direction, every earlier commitment of both sides revoked; by waiting, or by BOLT 2's quiescence (`stfu`);
   - the estimate is known (9.1 item 6);
   - p ≥ p_min, or p fits in L6;
   - no other released payment is unsettled (C2);
   - L8 holds.
3. **Sign the ladder** for host commitment n (5.1), secret inside. Journal it with a **seal** s before anything is sent (S1). s is 32 bytes derived from a journal key, the channel and the payment hash, so a restart re-derives it. The payment is **not yet released**: nothing readable has left.
4. **Sealed hand-off.**
   - Encrypt one claim blob under SHA256(txid of n ‖ s), with locator = the first 16 bytes of n's txid.
   - Send it to every tower, and put the ladder, unsealed, in the locked watcher's bundle.
   - Wait for **signed acknowledgements of the blob from at least two counting towers** (`watchtower.md` 5, 7.2).
   - **No tower can open the blob**, not even one run by the host that knows n's txid, because it lacks s.
   - If two acknowledgements do not arrive, nothing has leaked. The member does not release, retries until L8's date, and then fails the payment back. Fail closed, at no cost: this is the check revcsb R-M1 asked for, made free by the seal.
5. **Unseal.** Send s to each tower that acknowledged, all at once.
   - **The payment counts as released from the moment the first seal leaves**, since a host-run tower could now open the blob.
   - When two counting towers acknowledge the seal, go on.
   - If one seal acknowledgement is missing (a tower died between its blob and its seal), send the fulfil anyway, since nothing is gained by holding a secret that may have leaked. The payment counts toward `UNPROTECTED_MAX` until a second counting tower holds both blob and seal. The member retries at every wake, or gives blob and seal to a third tower. If the budget is full, this is an accepted, counted overrun, shown to the person, not a refusal (revcsb R-M1).
6. **Release.** Send `update_fulfill_htlc`, then `commitment_signed` (6.7's ordering rule).
7. **Settle** as BOLT 2: the host's revocation of n. The claim blob for n is then harmless: against a revoked n the penalty blob takes everything anyway. The member may replace it with that penalty blob.
8. **If the host withholds,** nobody needs to act until the host publishes n, at the latest before E. The towers and the watcher then broadcast the rungs (5.1). If the host never publishes, the payouts at E pay the member (`exit.md` 4.4). Meanwhile the hold of 1.5 applies.

### 6.2 What a tower may learn, and when

| Who | Learns the secret | Why that is safe |
|---|---|---|
| A tower not run by the host | Only when the host's commitment appears on chain: the key is that commitment's txid, which only the host and the member know until then | The secret goes on chain moments later anyway. An upstream node colluding with this tower learns nothing early |
| A tower run by the host, or one the host told the txid | At step 5, when it receives the seal, after two counting towers hold the sealed blob | The release counts from the first seal (step 5), and the host learning the secret then changes nothing |
| Any tower, before step 5 | Never: before the seal, a blob is unreadable | A secret readable before the decision, or before two towers hold the blob, would let a host-run tower release for the member with no honest copy in place. That is the "too early" hazard, closed by the seal |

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
  - Per released payment: one claim blob of about 5.5 to 11 KB per part, padded to the session's `state_blob_size`.
  - At most one is live per channel (C2).
  - About 5.5 to 11 MB per 1,000 payments per tower, within the owner's 20 MB.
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

### 6.7 One ladder, one host commitment: the ordering rule (R-H1)

**The opening.** The ladder spends host commitment n. Suppose that before the member's fulfil is covered the host sends `update_fee` or `update_add_htlc` with `commitment_signed`, and the member signs host commitment n+1 still carrying the released payment. The host then revokes n, which looks honest, and closes with n+1. Every ladder is void, and the host takes the payment after D for its path fees (revcsb R-H1).

**The rule (CN-R1, the simplest that cannot deadlock).**
- From step 3 (the ladder journaled) until the host revokes n, the member sends **no `commitment_signed` until it has sent `update_fulfill_htlc`** for the released payment, or `update_fail_htlc` if the release was abandoned at step 4.
- BOLT 2's accounting then puts the fulfil (or fail) into every host commitment the member signs: "commitment_signed applies all updates sent by the sender".
- So no host commitment after n carries the payment, and the ladder for n is the only one ever needed.
- On reestablish, a journaled, unsettled release sends `update_fulfill_htlc` first, before any `commitment_signed` (`channel.md` 12.1 already resends it; draft 3 fixes the order).
- Step 2's quiet channel ensures no host commitment n+1 carrying the payment was signed before step 3.

**Why it cannot deadlock.**
- The member never refuses a host update. It may receive and acknowledge the host's updates, and revoke its own commitments, at any time.
- It only orders its own next message.
- It always has one: the fulfil, or after an abandoned release, the fail.
- A host that keeps the channel busy so it is never quiet only delays the release. The payment then fails back by L8: no money is lost, and the host loses the forward.

**Walkthroughs** (each a test in 9.3):

| Case | Messages | Host commitments carrying the payment |
|---|---|---|
| Plain | member: ladder, sealed blob, two acknowledgements, seal → `update_fulfill_htlc`, `commitment_signed`(n+1: payment removed) · host: `revoke_and_ack`(n), `commitment_signed` · member: `revoke_and_ack` | n only |
| Fee update crossing the release | host: `update_fee`, `commitment_signed`(member's next) arrives after step 3 · member: revokes its own, does **not** sign yet · member: `update_fulfill_htlc`, then `commitment_signed`(n+1 = fee and fulfil) · host: `revoke_and_ack`(n) | n only |
| Disconnect after the seal, before the fulfil | reestablish · member: `update_fulfill_htlc` first, then whatever `commitment_signed` BOLT 2 retransmission requires, which now includes it | n only |
| Disconnect after the fulfil, before the host's revocation | reestablish · BOLT 2 retransmits in order; the member's `commitment_signed`(n+1) already covers the fulfil | n only |
| Several payments: a new incoming payment arrives while one is released | host: `update_add_htlc`(q), `commitment_signed` · member: revokes its own · member: `update_fulfill_htlc`(p) is already sent, so its `commitment_signed`(n+1) carries q and not p · q is released only after p settles (C2), from a quiet channel | n only, for p |
| Release abandoned (fewer than two blob acknowledgements) | member: `update_fail_htlc`(p) before any `commitment_signed` · nothing has leaked | none: p is failed, not released |
| The host never revokes n | The member stops; n and n+1 are both unrevoked: n carries p (the ladder answers), n+1 pays p into the member's balance | n only |

**Not chosen: a fresh acknowledged ladder for each host commitment.** It is also sound, but costs a ladder and two acknowledgements per update, and needs tower blob replacement (D-revcsb-3). Kept as the fallback if the ordering rule meets a case it cannot express.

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
3. **The hold (1.5).** For a released, unsettled payment of at least p_min, nothing publishes the member's own commitment. Every path of 1.5's table stops at the channel output. Below p_min the own route remains: before `go_on_chain_by(h)`, with the estimate at most R/2.
   Also **the ordering rule (6.7)**, quiet channel before release, and **the sealed hand-off (6.1)**.
4. **R per factory:** R = min(20, max(5, 2 × the 90-day q90 of block medians)) on real factories; 0.1 on signet. The member checks it against its own floor computed the same way (SR-5). With no chain view of its own it uses an owner-set default. **The owner chooses** (D-claimsafe-2).
5. **The small-payment floor p_min** = max(50,000, 330 + 152 × 2 × L).
   - L is the highest level the block median held for 72 consecutive blocks over the last 90 days, read from two counted servers' block fee history and taking the maximum.
   - Without two such servers, p_min is 150,000 (4.6).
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
10. **The window (revcsb L2, revcsa RC-M2).** L8 serves only the own route below p_min, so it drops M_spike: `h ≥ tip + (n + 1)·A + (B − 1) + M_safe + M_lag`. The own route is refused when less than its window is left; such a payment then waits for the host like a large one. No own-route release after `go_on_chain_by(h)`. The host's route-hint delta carries D. The invoice's `c` is the tree window plus `FINAL_SLACK`, without M (9.6 (b′)).

### 9.2 What changes

| Where | Change |
|---|---|
| `spec/channel.md` 5.1, 5.2 (CN-14), 7.3 (L7 replaced; L11, L12 added), 11.1, 15 | The host's HTLC-timeout nSequence D. The member's check on it. HTLC transactions pay `commit_feerate` inside, host-funded. The release checks. The claim blob. A recorded departure |
| `spec/watchtower.md` 2, 4, 5, 11, 12 | The claim blob (6.6) |
| `spec/exit.md` 4.4, 5.x, 6.1, 6.6, P-1, 10.x | Incoming payments are claimed from the host's commitment. The hold (1.5): every trigger listed there, `unlock_by` and the headline. The own route only below p_min. The watcher holds the ladder |
| `spec/channel.md` 12.1, 13.3, CN-18; `spec/payment.md` 9, PM-16; `spec/local-api.md` 16.3 | The hold; the ordering rule CN-R1; the quiet channel; the sealed hand-off; the leave call's response under the hold |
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
3. **CS-13, a tower skipping rungs.** Broadcasting the top rung right after the commitment confirms is refused as non-final. Rung j is accepted at confirmation + 1 + 2j.
4. **CS-14, one spike against many** (revcsa H1's test, adapted).
   - Setup: N = 8 members each release one payment, and the host withholds every revocation. It publishes all eight commitments, then fills every block with fillers at 2× the lowest member's rung rate for 72 blocks.
   - Expected: each member's claim confirms once its rung exceeds the filler rate. Each amount is asserted.
   - A ninth release while the first is unsettled is refused (C2).
5. **CS-15, the bribe.** Not on regtest. A unit check that the top rung's fee equals p − 330 and that every rung's output is the member's key.
6. **CS-16, no towers.** With one counting acknowledgement, a release above `UNPROTECTED_MAX` is refused (simulator).
7. **CS-17, the estimate fails closed.** With one server down or run by the host, release is refused (unit).
8. **CS-18, a revoked host commitment carrying a claim blob.** Penalty and ladder both pay the member, and the member's total is asserted.
9. **CS-19, small payments.** A payment below p_min counts toward L6 and is refused when L6 is full (simulator).
10. **CS-20, a fee update between ladder and fulfil** (revcsb R-H1). The host sends `update_fee` with `commitment_signed` after the member journals the ladder; the member is then stopped; the host revokes n and closes with its newest commitment. Assert: that commitment lacks the payment, and the member's key receives p (in its balance) or p less a rung (via n). Fails without CN-R1.
11. **CS-21, reconnects** at each point of 6.7's table: the fulfil is sent before any `commitment_signed`; amounts asserted.
12. **CS-22, several payments**: a new incoming payment during an unsettled release; only n carries the released one; the second is released only after the first settles.
13. **CS-23, the hold** (revcsa RC-M1, revcsb R-H2): one run per trigger of 1.5's table with a released payment ≥ p_min and a withholding host that ignores `close_request`. The member's own commitment never appears; the payment reaches the member by the ladder after the host's commitment, or at E; amounts asserted.
14. **CS-24, the seal** (revcsb R-M1): a tower that knows n's txid cannot open the blob before the seal; with one counting tower down before the blob acknowledgements, the payment is failed back and nothing leaked; with one down after its blob acknowledgement, the payment counts in `UNPROTECTED_MAX` until a second tower holds the seal.
15. **CS-1 to CS-10 of draft 1** stay for the member's own route (5.3): plain claim, pins, cycling, the host's commitment first, a shared step, the market above R, the end date, the HTLC fee vectors, a late start and small payments. CS-6's forced release now expects the host-commitment route to recover the payment.

### 9.4 The end-date hold (owner question 7): decided by the owner

The owner decided question 7 on 2026-12-17: rule (iv) of #295 with its hard ceiling, in force in PR #309 (`exit.md` 6.4a step 3; `SOLO-TREE.md` 5).

This study's effect on it:
- Payouts pay R themselves. So at a market at or below R a payout is mined alone, whatever the pin, and the hold exists only above R. PR #309's 5a lists the free hold's figures as moving with R.
- At R = 0.1 nothing changes.
- The host-goes-first change does not touch E.

### 9.5 Signet and real factories

- **Signet:** R = 0.1 and D = 36 (proposed). Signet has no fee market, and the coin cost stays low. Regtest proves the design (9.3).
- **Real factories:** 9.1. **The owner chooses** R's rule, its ceiling, D and p_min's default.

### 9.6 What payers lock, and how to cut it (RC-M2)

Real-factory figures, with (n + 1)·A + (B − 1) ≈ 46, M_spike = 144, M_safe + M_lag ≈ 14 and D = 144 (revcsa's arithmetic):

| Option | Host's route-hint delta | Invoice final delta | Last two hops |
|---|---|---|---|
| (a) Draft 2 | 46 + 144 + 144 ≈ 334 | 46 + 144 ≈ 190 | **≈ 524 (3.6 days)** |
| **(b) Final delta without M_spike** (the own route is only below p_min, 9.1 item 10) | ≈ 334 | 46 + 14 + FINAL_SLACK ≈ 66 | **≈ 400** |
| (c) (b), and the host's hint without M_spike (the host has coins; its margin is its own risk) | 46 + 14 + 144 ≈ 204 | ≈ 66 | ≈ 270 |
| (d) (c) with D = 72 | ≈ 132 | ≈ 66 | ≈ 200 |
| **(b′) `c` at the tree window plus margin** (L8's M_safe + M_lag become the own route's entry test, not part of `c`: 9.1 item 10) | ≈ 334 | 46 + FINAL_SLACK ≈ 52 | **≈ 386** |
| (c′) (b′), and the host's hint without M_spike | ≈ 204 | ≈ 52 | ≈ 256 |
| (d′) (c′) with D = 72 | ≈ 132 | ≈ 52 | ≈ 184 |

**Why (b′) is safe (fix round 2, revcsa RC-M2's ≈ 380).**
- `c` still covers the tree path's whole nSequence total, plus `FINAL_SLACK` as the margin. That keeps the designer's raised final delta, "the total Decker-Wattenhofer `nSequence` locktimes, plus margin" [S 1242/1] (`payment.md` PM-2, row 3).
- M_safe + M_lag serve only the member's own route, which now exists only below p_min (5.3). At commit, L8 with M_safe + M_lag becomes the test for that route, not a refusal. A payment that fails it is still accepted. It waits for the host like a large one, and below p_min it counts in `UNPROTECTED_MAX` as before.
- **What (b′) costs:** a small payment whose h leaves less than about 14 blocks beyond the tree window has no own route. Payments of at least p_min lose nothing, since the host goes first for them under every option.
- **What changes in the spec:** PM-2's `c` drops M; `channel.md` L8 stops refusing at commit and gates only the own route; PM-14 step 6 does the same at the final hop.

Today's wallets ask 18 to 144 for the final hop and 34 to 80 per routing hop.

**Who could not pay** (payer-side limits on a route's total time lock) [P; LDK's from revcsa, the rest from the projects' defaults as we know them, not re-fetched this round]:
- LDK's `max_total_cltv_expiry_delta` is 1,008. Eclair's default path-finding limit is also 1,008 by our reading. LND and Core Lightning allow 2,016.
- **Under (a)** an LDK or Eclair payer has 484 blocks left for the rest of the route: 6 hops at LND's default 80. Longer routes fail to find a path.
- **Under (b)** it has about 608 (7 hops at 80, 17 at 34). **Under (c)** about 738.
- **Under (b′)** about 622 (7 hops at 80, 18 at 34). **Under (c′)** about 752.
- Payers that rank routes by time lock (LND's time preference, Core Lightning's riskfactor) rank these routes lower under any option.
- Phoenix pays through its LSP's trampoline, whose limits were not checked.

**Recommended: (b′) by default; (c′) as the host's own choice; (b) if the owner wants every small payment to keep its own route** (D-claimsafe-5, revised in fix round 2).

### 9.7 The pieces, small, each with its tests first

Each piece is one commit in one PR, as the stack rule says. Every test asserts amounts, txids and who can spend. "Fails today" marks the test that must fail before the change.

**PR #309 (spec only, text):**
- **309-a.** `channel.md` 2a: one sentence saying CN-1b's nSequence 1 covers spends of the channel outpoint, while the host's HTLC-timeout (a spend of a payment output) carries D.
- **309-b.** solo-4: test **RS-4b** (regtest). A sibling's exit, or the host's forcing at `host_force_by(m)`, while m holds a released, unsettled payment. m's own commitment never appears. The host's commitment confirms, its HTLC-timeout is non-final until confirmation + D, and m's ladder rung pays m exactly p − its fee. And the line in solo-4's exit-engine change: "the end-date walk and leaving alone stop at the channel output under the hold (CLAIM-SAFETY 1.5)".
- No tree, vector or R change.

**The channel engine (`core/channel`, `core/node`, `core/payment`):**
1. **CE-1, D on the host's HTLC-timeout.**
   - Tests first: a unit test on `chan_htlc.c`'s built HTLC-timeout of a host commitment, nSequence = D from the terms (fails today: `GZ_CH_SEQ_HTLC` = 1); new V-CH vectors for its txid; CS-12, a host signature request with nSequence 1 refused and the state unchanged; regtest CS-11a, the timeout non-final until confirmation + D.
   - Change: `chan_htlc.c` line 85 takes D for the host's HTLC-timeout; CN-14's check.
2. **CE-2, the ordering rule and the quiet channel** (6.7).
   - Tests first (simulator): CS-20 (`update_fee` between the ladder and the fulfil, member asleep: p reaches the member), CS-21 (reconnects at each point of 6.7's table), CS-22 (several payments), CS-22b (the host revokes on reestablish before anything else).
   - Change: `chan_engine.c`, the release state "ladder journaled", which blocks the member's `commitment_signed` until its fulfil or fail is queued; reestablish order; quiescence before release.
3. **CE-3, the hold** (1.5).
   - Tests first: CS-23, simulator and regtest, one run per trigger: `payment_on_chain`, `host_fault`, `host_silent` accepted, `close_unanswered` accepted, `gate_failed`, `user` leave, channel failure, payee restart. For each, the member's own commitment never appears, and the payment reaches the member by the host's commitment or at E, amounts asserted. Fails today for `payment_on_chain` and the restart path.
   - Change: `chan_claim.c` (`due` and `GZ_CHCL_E_HELD`), `exitslot.c`'s begin paths, `chanpart.c`'s H3 deadlines, `exit_bundle.c`'s `unlock_by`, the attention code `payment_unsettled`, the local-api leave response.
4. **CE-4, the ladder** (5.1).
   - Tests first: unit tests on rung count, rates ×1.5, nSequence schedule, top fee p − 330, outputs to the member's key; vectors.
   - Change: `chan_claim.c` `gz_chcl_ladder`.
5. **CE-5, the release checks.**
   - Tests first: CS-16, CS-17, CS-19 (no towers, estimate unknown, below p_min).
   - Change: L11, L12, L7 replaced, p_min from counted servers (4.6); `pay_payee.c` PM-16.

**The signer (`signer/`):**
- **SG-1.** Refuse a host HTLC-timeout whose nSequence is not D.
  - Tests first: signer unit tests (fail today: any value is signed).
  - Change: `chan_sign.c`.
- **SG-2.** Ladder signing inside the existing channel-signing purpose. It signs only for a payment journaled as released, only to the member's own key, each fee at most p − 330, each nSequence at least its schedule.
  - Tests first: signer unit tests refusing each violation.
  - The signer-boundary list does not grow.

**The tower (`core/tower`, `signer/tower*.c`, `watchtower.md`, SL2-B7, SL2-D1):**
- **T-1.** The sealed claim blob: kind, quota, the seal message, acknowledgements.
  - Tests first: a tower unit test; a blob cannot be opened with the txid alone, and opens with txid and seal on a match.
- **T-2.** Publishing the rungs on a match, as 4.3's ladder.
  - Tests first: regtest CS-11, with a tower process and the member stopped; CS-13 (no rung skipped).
- **T-3.** The locked watcher holds and broadcasts the ladder.
  - Tests first: CS-11 with the watcher instead of a tower.
- **J-1 (journal).** Records for the ladder, the seal and the acknowledgements, saved before what they cover is sent. They are added to `gz_journal_type_known`.

**The invoice (`core/payment/pay_payee.c`, `payment.md` PM-1, `c`):**
- **I-1.** The final delta `c` = (n + 1)·A + (B − 1) + `FINAL_SLACK` (9.6 (b′)). The host's route-hint `cltv_expiry_delta` (`fwd_delta`) ≥ (n + 1)·A + (B − 1) + M + D.
  - Tests first: invoice vectors for `c` and the hint (fail today: PM-2 adds M); a host forwarding check refusing a member-bound HTLC whose delta is below the hint.
- **I-2.** L8 at commit and at the final hop (PM-14 step 6) gates only the own route.
  - Tests first (simulator): a payment below p_min with h between `c` and L8's window is accepted, has no own route, and counts in `UNPROTECTED_MAX` (fails today: refused); the same payment at or above p_min is accepted and protected by the ladder.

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

**Enforceable with no trust in the host** (advanceless design-2 tree, this design, with the ordering rule, the hold and the sealed hand-off of draft 3):
- the member's balance: penalties, and the payouts at E;
- **every incoming payment above p_min**, released or not, whether the member is awake or asleep, at any fee level and at any R;
- no spike, bribe, pin, cycle or shared step pays for the host.

**Still depends on something:**
1. **On a tower or the member's own device.** At least one copy of the ladder must be broadcast within D blocks after the host's commitment confirms. That needs one of the member's counting towers to be honest and running, or the member's device to run once in that time. The member chooses whom to rely on. A tower can fail it; it cannot rob it.
2. **On the market, for small payments only.** Below the floor p_min, a host that waits for a natural fee stretch can keep the payment. These count in `UNPROTECTED_MAX`, as trimmed payments do.
3. **On the fee estimate's servers** (two, not the host's), for p_min and the start rung only. A wrong estimate can expose small payments; it cannot expose large ones.
4. **On time.** A withholding host keeps a payment, and the whole channel balance, out of reach until it closes, at the latest E, plus the end-date hold if fees are above R (1.6). The money is delayed, not lost.
4a. **On the burn the host chooses.** A withholding host can make the member's claim pay at the worst 72-block stretch of the remaining life: up to 19,380 sat in a 90th-percentile life of 2024–2026, and 212,496 in the worst since 2017, capped at the payment. Doing so costs the host more (4.3).
5. **On miners** not censoring a claim that pays up to the payment's value for D/2 blocks. Lightning assumes the same.
6. **On the tree being advanceless.** Stage 2's timed states need their own study.

**Compared with an ordinary Lightning channel:**
- **With a coin:** equal for payments above p_min, and better in two ways: no coin, and an uncontested window of D blocks.
  - Worse: the host, not the expiry, picks when the window opens, so small payments face the worst stretch of the life.
  - Worse: a withholding host can hold the channel up to E, where a Lightning peer's force-close resolves in hours to days.
- **Without a coin** (Phoenix): better. Phoenix must be online before the expiry, and it has no tower for incoming payments. Its claim on the LSP's commitment bids from the HTLC at a fast rate, but its claim through its own commitment confirms only at the rate the LSP set (RC-L2: draft 2 gave only the second reason).

## 12. Decisions

- **D-claimsafe-1** `[CRITICAL] How a coinless member's incoming payment is enforced — designer: "the LSP cannot steal funds" (1143/1:12); the inversion backstop for balances (1242/1:701-706) — options: R = 0.1 with a trust allowance (rejected by the owner); draft 1's member-goes-first path at a market-tracking R (reviews: spike priced per host, bribe, asleep); the host goes first (D on the host's HTLC-timeout plus a payment-funded claim ladder held by two towers) — choice: the host goes first, with draft 1's route kept as the member's option for small payments in calm fees. It closes revcsa H1/H2 and revcsb H1/M1/M2 for payments above p_min, at any R — revisit if regtest CS-11 to CS-19 disagree, or for stage 2.`
- **D-claimsafe-2** `[OPTIONS] R for real factories — project: 0.1 on signet; designer: "reasonable for most times" — options: fixed 5/10/20; the draft-1 rule uncapped (p90 130 and 406, max 920: 8); the rule with a ceiling 20; 0.1 everywhere (incoming payments no longer need R) — choice: min(20, max(5, 2 × 90-day q90)); R now serves exits, the end-date hold and the member's own route; owner decides — revisit with the owner's answer.`
- **D-claimsafe-3** `[DEVIATION] HTLC transactions pay commit_feerate inside, host-funded — BOLT 3: zero-fee HTLC transactions; CN-12: fee 0; designer 1143/21: dependent transactions at the commitment's rate, funded by the commitment's holder (endogenous) — options: keep zero; from the payment; from the host — choice: from the host, for the member's own route only; it departs from 1143/21's funding direction (host-funded where he has the holder pay), and lets a member burn the host's prepaid fee by forcing out (the host's cost, term 70) — revisit if the owner drops the member's own route.`
- **D-claimsafe-4** `[OPTIONS] The release checks — options: draft 1's "estimate ≤ R/2"; this draft's two tower acknowledgements, D checked, p ≥ p_min or within L6, the estimate known — choice: the latter; "≤ R/2" applies only to the member's own route — revisit with the tower's build.`
- **D-claimsafe-5** `[OPTIONS] The window and payers' lock (revised, RC-M2) — options: (a) L8 with M_spike plus D on the hint, ≈ 524 on the last two hops; (b) the final delta without M_spike, ≈ 400; (b′) the final delta at the tree window plus FINAL_SLACK, with L8 gating only the own route, ≈ 386; (c) and (c′) also the host's hint without M_spike, ≈ 270 and ≈ 256; (d) and (d′) D = 72, ≈ 200 and ≈ 184 — choice: (b′) by default, (c′) the host's choice, (b) the owner's if small payments must keep their own route; payers capped at 1,008 (LDK, Eclair by our reading) keep about 622 blocks for the route — revisit if payers fail to route.`
- **D-claimsafe-6** `[UNCLEAR] A tree rate fixed for a factory's life — choice: accept it, now harmless for incoming payments; re-priced at each laddered factory — revisit for exits if refusal time matters to the owner.`
- **D-claimsafe-7** `[OPTIONS] What is dropped — revcsb D-revcsb-1: keep a coinless cap until a bump from the payment exists — choice: the ladder is that bump; drop A5_min, the 390,000 cap and the reserved coin for payments above p_min; keep UNPROTECTED_MAX for trimmed, below-p_min and no-tower payments and backups. If the owner rejects D, keep C4 instead — revisit never for the kept rules.`
- **D-claimsafe-8** `[OPTIONS] Signet — choice: R = 0.1, D = 36 on signet; regtest proves D = 144 — revisit if signet gains a fee market.`
- **D-claimsafe-9** `[UNCLEAR] Model limits — averaged points (12 to 149 blocks), whole sat/vB, third-party data; draft 1's look-ahead corrected (lag72 gives ten times draft 1's loss share) — choice: report per event, with the pessimistic estimator — revisit with full-resolution block data.`
- **D-claimsafe-10** `[OPTIONS] A stake on a revealed secret — choice: none; the ladder makes theft of payments above p_min unprofitable without one — revisit with PTLCs.`
- **D-claimsafe-11** `[DEVIATION] The host's HTLC-timeout carries nSequence D — BOLT 3 (anchors) and the taproot extension: nSequence 1; the receiver goes first before the expiry — options: D = 72 / 144 / 288; no D (draft 1) — choice: D = 144 on real factories, 36 on signet (owner); the host's cltv_expiry_delta toward members grows by D (about a day of payers' lock time) — revisit if payers or routing refuse the longer delta.`
- **D-claimsafe-12** `[DEVIATION] A tower holds and broadcasts the member's claim ladder — watchtower.md 12: "cannot claim an incoming payment" — options: keep it so (the member must be awake); the ladder in the tower — choice: the ladder, keyed by the host's current commitment, sent only after the release decision (6.1, 6.2); W2 unchanged since nothing of the member's own commitment leaves — revisit if a tower attack on the ladder is found.`
- **D-claimsafe-13** `[OPTIONS] The ladder's shape — options: levels on the member's own commitment (about 9 KB per state, member-only by W2; not adopted); the host-commitment ladder stepping ×2 (draft 2) or ×1.5 (draft 3: overshoot at most 1.5×, about 9.4 KB at 1,000,000 sat); its top at p − 330 or at p/2 (halves the worst burn, bribes still need a miner above half the hash rate, spikes still need more than about 236,000 victims, p_min doubles) — choice: ×1.5 with the top at p − 330; p/2 is the owner's option — revisit with the owner's answer on burn against floor.`
- **D-claimsafe-14** `[OPTIONS] The small-payment floor (revised, RC-M3, R-L1) — data since 2017 (4.6): own 90 days × 2 leaves 5.8% of lives under-protected; fixed 50,000 7.3%; max(50,000, own × 2) 1.6%; fixed 150,000 none, but counts every payment below 150,000 as unprotected — choice: max(50,000, 330 + 152 × 2 × L) with L from two counted servers' block fee history, 150,000 without it; below p_min the payment counts in UNPROTECTED_MAX; C3 for fewer than two tower acknowledgements — revisit with the owner's answer and tower uptime.`
- **D-claimsafe-15** `[UNCLEAR] Scope — the result rests on one tree version per output and the end-date backstop — choice: the claims are narrowed to the advanceless design-2 trees (T, #309's solo tree), the first milestone's; stage 2's timed states need their own study. No [MILESTONE-ONLY] marker is added here, since nothing in the spec changes yet: the spec pass that adopts this design adds one with an MT number — revisit at stage 2.`

- **D-claimsafe-16** `[CRITICAL] One ladder per host commitment (revcsb R-H1, D-revcsb-3) — options: a fresh, acknowledged ladder for every host commitment carrying a released payment; sign nothing new for the host until the fulfil is covered; the ordering rule CN-R1 (the fulfil before any commitment_signed after the ladder, release only on a quiet channel) — choice: CN-R1. It refuses no host update, so it cannot deadlock, and needs no tower replacement; fresh ladders are the fallback — revisit if a BOLT 2 retransmission case cannot keep the order.`
- **D-claimsafe-17** `[CRITICAL] The hold on the member's own commitment (revcsb R-H2, D-revcsb-4; revcsa RC-M1, D-revcsa-4) — options: the own route up to the bribe size (draft 2); only below p_min, with every automatic trigger suspended for payments ≥ p_min; drop the own route — choice: only below p_min; every path in 1.5's table stops at the channel output; publishing the own commitment above p_min is not offered by default, and is the owner's choice as an explicit confirm — revisit at stage 2.`
- **D-claimsafe-18** `[OPTIONS] The hand-off order when a tower is down (revcsb R-M1) — options: send the readable blob and count the release from the ladder (draft 2); check the towers first with a dummy blob; seal the blob and send the seal after two acknowledgements — choice: seal. Before the seal nothing leaks, so a missing acknowledgement costs nothing; a missing seal acknowledgement is an accepted, counted overrun of UNPROTECTED_MAX — revisit if the tower protocol cannot carry a second message cheaply.`
- **D-claimsafe-19** `[UNCLEAR] The trapped balance (revcsb R-L2) — under the hold a withholding host keeps the whole channel balance until it closes or E (15 days on average, 30 at most, plus the hold after E) — options: accept, with the attention code and close_request; let the person publish anyway by confirm — choice: accept; the confirm is off by default — revisit with the owner.`

The reviewers' decisions:
- D-revcsa-1 is answered by 1.4 and 4.4 (the bound per host, with no cap needed above p_min);
- D-revcsa-2 and revcsb M2 by section 6;
- D-revcsa-3 and revcsb M3 by 9.1 item 6;
- D-revcsb-1 by D-claimsafe-7;
- D-revcsb-2 by 5.1 (a ladder from the payment, on the host's commitment);
- D-revcsb-3 by D-claimsafe-16;
- D-revcsb-4 and D-revcsa-4 by D-claimsafe-17;
- D-revcsa-5 by D-claimsafe-5 (revised);
- D-revcsa-6 by D-claimsafe-14 (revised).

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

## 15. Changes, revcsa and revcsb (fix round 1)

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

## 16. Changes, re-check (fix round 2)

| Finding | Where answered |
|---|---|
| revcsb R-H1: the host moves the payment to a new commitment | 6.7: the ordering rule CN-R1 and the quiet channel; walkthroughs for a fee update, reconnects and several payments; D-claimsafe-16; tests CS-20 to CS-22 |
| revcsb R-H2, revcsa RC-M1: the member's own commitment driven on chain | 1.5: the hold, with every path in specs and code and what each does instead; the own route only below p_min (5.3, C5); D-claimsafe-17; test CS-23 |
| revcsb R-L2: the trapped balance | 1.6: how often, how long, what can be done; D-claimsafe-19 |
| revcsb R-M1: the hand-off order | 6.1: sealed blob, seal after two acknowledgements, release counted from the first seal; one tower down; D-claimsafe-18 |
| revcsb R-M2: the burn | 4.3: rungs ×1.5, the burn bound per life since 2017, the host's own cost, the p/2 option |
| revcsa RC-M2: payers' lock | 9.6: ≈ 524 as drafted; ≈ 386 by default (b′: `c` at the tree window plus margin, L8 gating only the own route); ≈ 256 at the host's choice; who could not pay; piece I-2 |
| revcsa RC-M3: the floor since 2017 | 4.6: the owner's options with what each leaves exposed and counts as unprotected |
| revcsb R-L1: measuring p_min | 4.6: two counted servers' block fee history, else 150,000 |
| revcsa RC-L1: the top-up spike | 1.4 |
| revcsa RC-L2: Phoenix's reason | 11 |
| revcsa RC-L3: tests not run | 9.7: the pieces and their failing tests first |
| The pieces for #309, the channel engine, the signer, the tower and the invoice | 9.7 |
