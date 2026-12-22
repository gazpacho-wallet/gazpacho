# Host economics: working capital and overhead, for the host and the member

Study, job `hostecon`; round 1 2026-12-22, **round 2 2026-12-22 (the owner's reframe of 2026-12-21)**, round 3 2026-12-22 (review rev367's fixes; section 12 lists what changed). **FAST lane, documents and a read-only model script** (`tools/hostecon/model.py`). It changes no rule, no spec text and no code; where it finds a gap in a rule it names it for a SAFE pass. Built on tentative owner decisions (2026-12-07), on the owner's direction of 2026-12-20 (R a factory term, default 2, within 2 to 5) and on #363's proposed rule for R, which is open; to be compared with the owner's final answers.

**The owner's question (2026-12-21):** "what reserves does the LSP have to commit up front per user, is that a roadblock, what is viable at different bitcoin prices and fee levels, how much are LSPs tying up outside channels (overhead), and do we track this?"

**The owner's reframe (2026-12-21), which round 2 follows:** the host's channel liquidity (the receiving room) is **working capital**: it is the business, and it earns (routing and receiving fees, inbound liquidity sales). **Overhead is security costs only.** Every table below keeps the two apart, for the host and for the member, and section 4 finds the smallest starter channel at which overhead stays small.

## 0. The answer in brief

For the standard factory (the solo tree, `channel_sat` 100,000, T1's shapes), at **BTC = $100,000 and a market of 5 sat/vB (R = 5), 16 members** [R, `model.py --one 16 5 100000`]:

| Per member | Sat | USD | Kind |
|---|---|---|---|
| Working capital: the member's usable receiving room | 98,685 | $98.69 | locked, returned; it earns |
| Overhead locked: P(R) 865, tree fees and anchors 900, the channel's fee and anchors to R 1,315 | 3,080 | $3.08 | locked, returned; security |
| **Locked in all** | **101,765** | **$101.77** | |
| Host overhead a month: capital on the locked overhead, LH-1 (an upper bound), the renewal share, forced exits (I-2 included), own exits and the host's sweep after them, the watcher | 319 | $0.32 | 3.88% of the channel a year |
| Member overhead a month: its tower and its own exit's fees | 107 | $0.11 | 2.60% of its balance a year |
| Working capital's own cost a month at 5% (priced into earnings, not overhead) | 406 | $0.41 | |

- **Overhead is small in stock, not in flow.** What the host locks above the working capital is 3,080 sat (3.08% of the channel), all returned. What it spends is the issue: 319 sat a month, of which forced exits are 150 and the renewal share 77. That is 3.88% of the 100,000-sat channel a year. Against plausible earnings of 1% / 4% / 10% a year **on the 98,685-sat working capital** [A], it is **394% / 98% / 39% of those earnings**: at T1's 100,000-sat channel and 5 sat/vB, a host earning 4% spends nearly all of it on security. (Yearly figures here are 365 / 30 months.)
- **5 sat/vB is a stated central case, not a typical year.** It is above the block median of 2025 and 2026 (2.0 and 1 sat/vB) and below every year's from 2017 to 2024 (7 to 136) [B: #368 2.1]. Weighted by #368's measured share of time in each fee band (section 3.10), the host's overhead is about **191 sat a month (2.32% of the channel a year) at 2025–2026 fees, 587 (7.14%) at 2024–2026's, and 2,246 (27.32%) at 2017–2026's**. Scheduling the routine spends in the nightly window (#368 3.5: 6.9% to 28% saved in every year) takes off 2% to 12% of that.
- **The smallest sensible starter channel** at $100k and 5 sat/vB, 16 members (section 4): overhead under **5% a year from about 77,000 sat (host) and 53,000 (member); under 2% from 203,000 and 131,000; under 1% from 443,000 and 261,000.** A host earning 4% covers its overhead from about 99,000 sat. **So about 205,000 sat is the smallest channel that keeps both sides under 2%; below about 80,000 small channels stop being viable** (D-hostecon-11). At 1 sat/vB the host's 2% channel is 102,000.
- **Why small channels stop:** nearly every overhead item is a fixed number of sats per member, whatever the channel: a forced exit publishes the same 587-vB path for a 20,000-sat channel as for a 1,000,000-sat one, the renewal share and the tower are the same, and only the capital terms scale. So overhead as a share falls as 1 / channel.
- **Fees move it most:** at 20 sat/vB, a year of that market needs 295,000 (host, 5%) and 775,000 (2%); at 100 sat/vB more than 1,380,000. A spike month is not a year, but **in a sustained high-fee market small channels are not viable** unless members renew rather than straggle.
- **The levers, by how far they move the host's 2% channel at 5 sat/vB** (section 4.2): the straggler rate (0% instead of 2% per renewal: 203,000 to 129,000; 5%: 313,000), the factory's life (60 + 3 days, one renewal every two months: 135,000), own exits (0%: 165,000), I-2's stall rate (0%: 178,000; 2%: 279,000), the tree's shape (16 members as [4, 4, 3]: 187,000); for the member, its tower and its balance: the member's results are essentially a tower-price parameter (its own tower: 9,000; $0.10: 131,000; $0.50: 617,000), and a member at 10% of `channel_sat` has five times the stated share. Within the owner's R of 2 to 5, R barely helps (R = 2: 218,000); outside it, R = 10 hurts (342,000).
- **The bitcoin price** matters only for dollar-priced costs (the member's tower, the host's watcher): every sat figure is the same at $50k, $100k and $200k, so the host's smallest channel moves by at most 11% between $50k and $200k; in calm markets the member's halves each time the price doubles (its tower, priced in dollars, is most of its overhead), and at 20 and 100 sat/vB it moves far less.
- **B2 depends on its form** (2.7). Competing with the receiving room it adds no capital, but it lapses once the member has received about 19,500 sat at #369's S23 size; dedicated for the whole life, as #369 counts it (2.4, D-cover10-5 / -22), it costs **230 sat a month at F = 55,950 and 325 at 79,176: 72% to 102% of the whole 319-sat host overhead**, and 82 at #369's capped F = 20,000. Option N, if adopted, adds 2.5 to 250 sat a member-month of honest loss and 17 to 172 of griefing.
- **The reserves do not fix it; pricing and renewal attendance do** (section 5). The locked reserves cost about 13 sat a month (26 with LH-1's longer life, an upper bound); the rest is spent on chain. A charge at each renewal (the proposed move fee, `LADDERING-DESIGN.md` 9) of 2,000 sat [A] would cover 319 sat a month 6.3 times at 5 sat/vB, but a member whose balance is at most the move fee does not renew, so a move fee also makes stragglers: it must stay small against balances, or the overhead goes into per-payment fees (D-hostecon-13).
- **Do we track it? No** (section 8): nothing reports host capital, overhead spent, or exit and stall rates.

Tags as in this folder's README: [C] code or spec, [S] the designer, [R] our arithmetic, [A] an assumption, [E] an estimate, [M] measured.

---

## 1. The factory being costed

- **The solo tree** (`spec/terms.md` 4.2b; `SOLO-TREE.md` 0): every new design-2 factory. Each member's channel is an output of the last tree transaction; there is no leaf kickoff, no leaf transaction and **no spare** [C].
- **Every channel output is exactly c = `channel_sat` + P(R)**, and the tree is sized bottom-up: R_S(node with k outputs) = Σ R_S(children) + fee(k) + 240, fee(k) = ⌈R × (81 + 43k)⌉; the funding is R_S(root) [C: `terms.md` 4.2b]. **The funding is the host's own coins** (`safety-rule.md` C11) [C].
- **The member starts at zero**: "Commitment 0 pays everything to the host" [C: `channel.md` 8.4]. So the whole channel is the host's at open: the member's receiving room is host capital.
- **Shapes** (T1's table and the solo-leaf illustrations, as `tools/spec-vectors.py` `so_t1_shape`): [3] up to 4 members (3 tree transactions, a member's path 334 vB); [4, 3] up to 23 (16 members: 13 transactions, deepest path 587 vB); [4, 4, 3] up to 64 (53 transactions, 840 vB) [R; the funding at R = 0.1 matches SOLO-A: 401,783 / 1,607,398 / 6,429,858, checked in `model.py --check`].
- **R** is the host's prepaid rate (term 32). The tables use #363's proposed rule, min(5, max(2, ⌈q90⌉)), with q90 taken as the market of the row [A]: R = 2 at 1 sat/vB, 5 at 5, 20 and 100. `--R` fixes it.
- **Life**: 30 active + 3 dying days, E 33 days after the start [S 1242/1:868-870, as #363]. A ladder renews each member into the next factory in the same transaction (`LADDERING-DESIGN.md` 5.3), so a member's capital is locked continuously, one factory at a time.

### 1a. Working capital and overhead (round 2)

- **Working capital (host):** the member's **usable** receiving room, `channel_sat` less the channel's own fee and anchor to R (2.1, 2.4). It is what the host sells and routes through. Its cost of capital is shown in every table, **apart**, because the host prices it into its earnings.
- **Overhead (host):** security costs only. Locked and returned: P(R), the tree's fees and anchors, the channel's fee and anchors to R. Spent: the capital on those; LH-1's earlier exit (longer life); the day's renewal transaction; forced exits (stragglers and I-2 stalls); the host's prepaid share of own exits; its watcher; the B2 allowance if adopted. **Round 1's "overhead" (P(R) + the tree, 1,765 sat) left the channel's fee and anchor inside the room; round 2 counts them as overhead (3,080 sat)**, as the owner's list does. The total locked is unchanged.
- **Overhead (member):** backing (its own balance, spent only in an attack), the opt-in coin reserve, tower fees or its own tower, LH-1's backup bytes, waits, and its own exit's fees above R.
- **The member's working capital** is its own balance: it is not overhead, and the shares in section 3.6 are of it.

## 2. Every commitment, with its source

### 2.1 The channel liquidity: the member's receiving room (WORKING CAPITAL)

- **What:** the host's side of each member's channel, `channel_sat` = 100,000 sat in T1 [C: `terms.md` term 30, T1]. The member's capacity is `channel_sat` (`terms.md` 4.2b; `channel.md` 7.2).
- **Locked or spent:** locked for the factory's life. It is not lost when the member receives: each sat the member receives inside the factory is a sat the host was paid on its own public channels, so the host's capital moves, it is not spent. At a cooperative end (renewal, move, close) the host's side comes back; the member's balance is the member's.
- **On the failure path** (the host neither renews nor forces before E): the channel payout pays the member its capacity, not its balance, so the host loses its side, `channel_sat` − b [C: `exit.md` 3.1a; the late-host penalty G, #363 1.3]. This is the deterrent, not an operating cost.
- **Trimmed by the commitment floor** [C: `channel.md` 7.1, L10]. The host's side must always hold max(P, 330) + the commitment fee + the anchor + 330 per payment. With c = `channel_sat` + P(R), the member's real room is `channel_sat` less the commitment fee and the 330-sat member anchor: **724 sat less at R = 2, 1,315 at R = 5** (the member's commitment, 197 vB with no payment, `channel.md` 6.4), and more when `commit_feerate` is above R (CN-15), so these are minimums. No extra host capital, but the room is smaller than `channel_sat`; see D-hostecon-2.

### 2.2 Prepaid tree fees and anchors (host overhead)

- **What:** every tree transaction's fee at R and its 240-sat P2A, from the funding: "tree node fees are default-paid by the LSP" [S 1143/13:11, as `CLAIM-SAFETY.md` 8 cites it; C: `exit.md` 5.9 writer rule 2].
- **Per member** (share of the whole tree): 430 / 806 sat at R = 2 / 5 for 4 members, 477 / 900 for 16, 489 / 924 for 64 [R]. Anchors are 180 to 199 of it at any R.
- **Locked:** "recovered if the LSP reaps the UTXO without publishing the entire tree" [S 1143/13:11]. **Spent** when a path is published: a forced exit or a member leaving alone burns its path (334 / 587 / 840 vB at 4 / 16 / 64 members, plus 240 per transaction). CLAIM-SAFETY's figures (625 vB for the old leaf-pair T1-4, 334 vB solo; 3,125 and 1,670 sat at R = 5) are for the same thing [C: `CLAIM-SAFETY.md` 1.5].
- **At E, untouched:** the payouts' fees come out of this surplus, and the rest goes to the members (`exit.md` 5.9 (c)): spent, on the failure path only.

### 2.3 The payout reserve P(R) and its anchor (host overhead)

- **What:** P(R) = ⌈125R⌉ + 240 on every channel output, so the channel payout pays the member its full capacity [C: `exit.md` 5.9]: **490 sat at R = 2, 865 at R = 5**, per member, at every factory size.
- **Locked;** spent only when the channel payout is published at E (the failure path).
- **#363's per-member "locked" figure (1,274 / 3,185 / 6,370 / 12,740 sat at R = 2 / 5 / 10 / 20) counts something else**: every prepaid byte a member might use, 637 vB × R = the tree share (501/4) + the distribution (253/4) + the tree payouts (334/4) + the commitment (240) + the channel payout (125), at T1-4 [C: #363 2, branch `r-reconcile`]. Three of those terms are not extra capital: the distribution and tree payouts are paid at E from the unpublished tree's surplus (2.2), and the commitment fee is inside the channel output (2.4). It also leaves out the anchors (180 sat per member here). **The host's real extra capital is funding / n − `channel_sat`: 920 sat at R = 2 and 1,671 at R = 5 for T1-4** (1,274 and 3,185 in #363's count). Both are right for what they count; see D-hostecon-1.

### 2.4 The commitment fees and anchors on channel transactions (host overhead)

- **What:** "The host pre-pays every fee and every anchor of the channel's pre-signed transactions, up to the rate R" [C: `channel.md` 0, 6.1]: the commitment fee at `commit_feerate` ≥ R (CN-15), the host's 240-sat P2A on its own commitment, the 330-sat member-keyed anchor on the member's, and 330 sat for each payment output's HTLC-transaction anchor [C: `channel.md` 4.5, 4.7, 6.1].
- **Where it sits:** on the host's side of the channel output, not in the funding. So it is **not extra capital: it trims the receiving room** (2.1), by at least 724 / 1,315 sat at R = 2 / 5 with no payment pending, 330 more per pending payment. **Round 2 counts it as overhead**, not working capital (1a): it is security money the room cannot use.
- **Spent** only when a commitment is published: about 197 vB × R plus one anchor (the host's commitment is about 30 vB smaller, `exit.md` 5.10a; #363 counts 240 vB). A penalty pays from what it sweeps.

### 2.5 LH-1: an earlier deadline (time) and the forced-exit cost (host overhead)

- **LH-1** (#360, open) moves the host's commitment deadline to E − D_late − S_host: **161 blocks before E on signet, 151 earlier than today** [C: `LH1-STUDY.md` 3.1c, branch `lh1-study`]. It adds no fee ("the same transactions, sooner"). If E's placement absorbs the shift, the factory's life grows by at most 151 / (33 × 144) = **3.2% more capital-time** [C: `LH1-STUDY.md` 3.1]. `model.py` counts that 3.2% of the whole lock's capital cost as **host overhead** (13.3 sat a month at 16 members, R = 5, 5%): time in which the working capital cannot be sold again. **It is an upper bound:** LH1-STUDY (3.1, 4) calls the 3.2% "an upper bound the honest path does not pay", since LH-1 is inert for members who renew. Its other branch is not priced here: if the shift comes out of the dying period instead, stragglers lose about one of their three renewal days, which more plausibly raises the straggler rate, the largest lever (4.2); read 3.8's straggler rows for that case.
- **Forced exit** (a straggler who neither renews nor closes; the designer: the LSP "***must*** initiate the unilateral exit itself, *and* pay for the confirmation" [S 1143/26:18]): the member's path, the host's commitment and the sweep of its `to_local`. Modelled per straggler, worst case (the straggler alone pays for its whole path, shared nodes included):
  - prepaid at R: the path's fees and anchors and the commitment fee and anchor (from the lock);
  - above R: a 153-vB P2A child per transaction at the market, less the 240-sat anchor it spends [C: `TOWER-FEE.md` 1, branch `tower-fee`];
  - the sweep, about 137 vB at the market [E, from `channel.md` 6.3's C_sweep].
- **The path is not optional.** In the solo tree a straggler's channel is an output of a last tree transaction it shares with a sibling, and every output above it needs the straggler's signature. The host MUST cut deep enough to carry every member who came (`LADDERING-DESIGN.md` 7.2 item 3), so carrying the siblings publishes the straggler's whole path anyway (7.3: "the kickoffs that isolate it plus its push-out"). What the host still chooses is the last step: its commitment and sweep (48,700 sat at 100 sat/vB), or leaving the channel output to pay out at E, which loses its side of the channel and P(R) (about 100,900 at b = 0). Forcing is the cheaper below about 200 sat/vB. `model.py`'s "straggler" is the path plus the cheaper of the two. Only a whole factory left to E, with no member carried, avoids the path; that is the failure path, about 101,800 per member.
- **I-2's patience** (round 2) [C: `spec/payment.md` D-claim2-7, #361, branch `claim-build-2`]: after I-2 the member's window and the host's date are ordered with a margin, and **an honest host force-exits a member that stalls between commit and release for more than 9 blocks (15 blocks from an honest offer, 6 at the least expiry)**, where before I-2 it waited about a day (153 and 144 blocks). A stall is costed apart from a straggler: the payment's expiry is coming, so leaving the channel to E is no choice, and the host's commitment carries the payment output (+43 vB) and needs its HTLC-timeout (about 219 vB, fee 0, `CLAIM-SAFETY.md` 9) with a child at the market, and its 330-sat keyed anchor (host money): 7,640 sat at 5 sat/vB and 194,800 at 100 (16 members), against a straggler's 5,565 and 153,300. How often it happens is unmeasured; the model adds **0.5% of members a month** to the 2% stragglers [A, D-hostecon-6], and section 4.2 shows 0% and 2%.

### 2.6 Towers and watchers

- **Who pays:** under #363's recommended option D, a non-host fee-paying tower publishes and bumps the member's payout from E + 1: **451 sat a payout on average, 2,683 in a spike (2024–2026)** [C: #363 4.1, D-rrec-2]. It is paid by **the member's subscription or the provider's pool** [C: `TOWER-FEE.md` 5, #348]. The holding of penalty and late-sweep blobs is free [C: #348 5.2].
- **The host's own watcher** (round 2): the host watches every member's channel for an old state from its own node. It needs no fee until it acts (a penalty pays from what it sweeps); its cost is servers, priced in dollars: **$0.01 a member-month** in the model [A, D-hostecon-9].
- **The host pays nothing** for towers, and must not run the member's only tower (#363 D-rrec-2: "the built-in tower is the member's own node and does not count while the device is off"; a host-run tower will not publish against its own host). A payout at E happens only on the failure path, so in normal operation the tower's fee is not spent at all.

### 2.7 The deferred host-funded allowance B2 (optional host overhead)

- **What:** an allowance F inside a pending small incoming payment's output on the host's commitment, spent only as fee through host-signed rungs [C: `CLAIM-FUTURE.md` 3.1, 3.3, #356, merged as a proposal; not adopted].
- **Locked, in one of two forms** [B: #369 `COVER-1.0.md` 2.4, D-cover10-5, D-cover10-22]:
  - **Competing** (as `CLAIM-FUTURE.md` 3.3 counts it): **F ≈ 55,950 sat per covered pending payment** at the 50,000 floor (88,555 at 78,000), from the host's side of the channel, **only while the payment is pending: typically seconds**. With S = 1 slot, at most one F per channel at a time. No new capital, but the host's side must hold F free, so it competes with the receiving room (2.1), and **the cover lapses** once the member has received more than `channel_sat` − F − the commitment floor: about 42,700 sat at F = 55,950 and **19,500 at #369's S23 size (F = 79,176, the 2019–2023 peak + 5%)** [B: #369 2.4].
  - **Dedicated** (as #369 counts it, because the competing form lapses): the host funds each channel with `channel_sat` + F for the whole life. Its capital at 5% is **230 sat a member-month at F = 55,950 and 325 at F = 79,176** (+78% capital per member at S23), against the host's whole overhead of 319 (3.7, 3.9, 5). That is not negligible.
  - #369's round 3 proposes **capped cover**, F a fixed co-signed term, 20,000 recommended (0R.4, D-cover10-31): competing, it adds no new capital and cannot lapse before #215 and G43 (no balance above `UNPROTECTED_MAX`); dedicated, 82 sat a member-month.
- **Spent:** only when the host's commitment confirms with a covered payment pending and the member claims it: 68 / 340 / 680 sat at 1 / 5 / 10 sat/vB. A member that mines, or colludes with a pool, can take **up to F + 330 = 56,280 per seat and factory** [C: CLAIM-FUTURE 3.3, D-claimfuture-12]; under #369's allowance-first split any member can burn up to F + 330 without a pool (0R.1, D-cover10-30). #369 2.5 prices griefing and pool collusion per seat-month; not modelled here.
- **Option N** (#369 5.6, the no-retain timeout; not adopted), if adopted, is host overhead too: the honest loss when a silent phone makes the host destroy a payment, **2.5 / 25 / 250 sat per member a month** at silent rates of 1e-5 / 1e-4 / 1e-3, and griefing of **17 / 172** at g = 0.1% / 1% a seat-month (cap 10,000, k = 1) [B: #369 5.6]. Listed in 3.9 and 5, not in the monthly total.

### 2.8 Spare, stock and money outside the channels

- **Spare in the factory: none.** The solo tree has no spare (`terms.md` 4.2b). Spare rule 1's S_min(R) = P(R) + 546 (799 sat at 0.1 sat/vB) applies only to saved leaf-pair trees (MT-78) [C].
- **The member's opt-in host reserve** (`require_host_reserve`, OD-16 (b)): C_leaf at the member's planning rate, 2,337 sat at 10 sat/vB, off by default. It is held on the host's side of the channel: **no extra capital, but that much less receiving room** for that member [C: `channel.md` 7.2; `terms.md` 4.2a].
- **Outside the channels, the host keeps** [R, E; not tracked anywhere]:
  - an **on-chain fee float** for the day's renewal transaction and for children on forced exits above R. Its expected draw at 2% stragglers per renewal plus 0.5% I-2 stalls a month is 69 / 150 / 808 / 4,040 sat per member a month at 1 / 5 / 20 / 100 sat/vB (16 members); a float sized for a spike month is several times that;
  - nothing extra for the **next rung's funding**: the combined transaction funds it from the dying rung's output, and a partial cut from the closable outputs (`LADDERING-DESIGN.md` 5.3, 7.2); but the absent members' uncut outputs stay locked until they are forced out or paid at E;
  - **public-network channels** to route members' payments in and out. A member receiving 50,000 sat inside the factory needs 50,000 of the host's inbound room on its public channels. This is ordinary LSP liquidity, not modelled here.


### 2.9 The member's overhead (round 2)

- **Backing** [C: `NO-REFUSALS.md` 0, 3, #359, branch `no-refusals`]: on by default from the first cleared payment; the member's own balance raises a withheld payment's claim, capped at **X = min(the payment, 50,000, half the balance)**. It is **spent only in an attack** (a host withholding a release into a fee stretch, or a censoring miner): "a late-waking or stale broadcaster spends 0 of the balance" in a calm market. Overhead in honest operation: **0**; at risk per attack: up to 25,000 sat at a 50,000 balance.
- **The opt-in coin reserve** [C: `NO-REFUSALS.md` 5.3]: a confirmed wallet coin, **66,734 sat at the 50,000 floor**, locked from coin selection while its rungs are live, spent only by a coin rung in an attack (at most min(coin, k_c × payment)). Off by default. Its cost is the member's own capital: **274 sat a month at 5%** [A].
- **Tower fees or its own tower** [C: `TOWER-FEE.md` 5, #348; #363 D-rrec-2]: a fee-paying tower's cover is sold as a subscription or a provider's pool; no price is set anywhere. The model uses **$0.10 a month** (100 sat at $100k), with $0 (its own tower or a free tier) and $0.50 in section 4.2 [A, D-hostecon-9]. Payout fees at E (451 sat on average) arise only on the failure path.
- **LH-1's backup** [C: `LH1-STUDY.md` 5, #360]: the host's current `per_commitment_point`, **33 bytes per update**, in the member's channel backup before it signs. At 300 updates a month [A] that is 9,900 bytes a month: storage, not sats.
- **Waits** [C: #359 C2; `BACKUPS.md` 5]: **one pending incoming payment at a time** per channel (a second waits until the first settles), and until a counting copy (a tower) has acknowledged a write, the balance plus pending payments stays under `UNPROTECTED_MAX`. Time, not sats.
- **Its own exit's fees above R** [C: `exit.md` 5.10a]: leaving alone, the member pays a 153-vB child per path transaction and on its commitment above R, and the sweep of its own output at the market: **685 sat at 5 sat/vB, 25,690 at 20, 148,330 at 100** (16 members). At 1% of members a month [A] that is 6.9 sat a month at 5 sat/vB. At 100 sat/vB one exit costs more than a 50,000 balance, so no member leaves alone then; the expected figure there is an upper bound.

## 3. Tables

All from `python3 -I tools/hostecon/model.py`; T1's `channel_sat` 100,000; sat per member unless marked. R by #363's rule at each market (section 1). **Working capital and overhead are in separate columns everywhere.** Sat figures do not depend on the bitcoin price; only the dollar-priced items (the host's watcher, the member's tower) do.

### 3.1 What the host locks per member

Locked = returned when the factory ends cooperatively. R from #363's rule unless fixed.

| Members | R | Tree tx | Path vB | WORKING CAPITAL: usable receiving room | Overhead: P(R) | Overhead: tree fees + anchors | Overhead: channel fee + anchor to R | Overhead locked | Locked total | Overhead % of channel |
|---|---|---|---|---|---|---|---|---|---|---|
| 4 | 2 | 3 | 334 | 99,276 | 490 | 430 | 724 | 1,644 | 100,920 | 1.64% |
| 4 | 5 | 3 | 334 | 98,685 | 865 | 806 | 1,315 | 2,986 | 101,671 | 2.99% |
| 16 | 2 | 13 | 587 | 99,276 | 490 | 477 | 724 | 1,691 | 100,967 | 1.69% |
| 16 | 5 | 13 | 587 | 98,685 | 865 | 900 | 1,315 | 3,080 | 101,765 | 3.08% |
| 64 | 2 | 53 | 840 | 99,276 | 490 | 489 | 724 | 1,703 | 100,979 | 1.70% |
| 64 | 5 | 53 | 840 | 98,685 | 865 | 924 | 1,315 | 3,104 | 101,789 | 3.10% |

Per factory: 403,682 / 406,685 sat (4 members, R = 2 / 5), 1,615,474 / 1,628,245 (16), 6,462,642 / 6,514,485 (64). In USD at $50k / $100k / $200k, a member's lock at R = 5 is about $51 / $102 / $204, of which the locked overhead is $1.54 / $3.08 / $6.16 (16 members).

### 3.2 What the host spends per event, at market f

R = #363's rule at that market unless fixed. Forced exit: the member's whole path, worst case.

| Members | f | R | Rotation share (per life) | Own exit (host's prepaid and its sweep) | Forced exit | Straggler (path + the cheaper of force and E) | I-2 stall forced out (with its payment output) | Whole factory left to E: working capital lost | and overhead lost |
|---|---|---|---|---|---|---|---|---|---|
| 4 | 1 | 2 | 147 | 2,009 | 1,919 | 1,919 | 2,377 | 99,276 | 1,644 |
| 4 | 5 | 5 | 278 | 4,150 | 4,060 | 4,060 | 6,135 | 98,685 | 2,986 |
| 4 | 20 | 5 | 930 | 6,205 | 22,540 | 22,540 | 30,840 | 98,685 | 2,986 |
| 4 | 100 | 5 | 4,410 | 17,165 | 112,700 | 112,700 | 154,200 | 98,685 | 2,986 |
| 16 | 1 | 2 | 40 | 2,755 | 2,665 | 2,665 | 3,123 | 99,276 | 1,691 |
| 16 | 5 | 5 | 77 | 5,655 | 5,565 | 5,565 | 7,640 | 98,685 | 3,080 |
| 16 | 20 | 5 | 264 | 7,710 | 30,660 | 30,660 | 38,960 | 98,685 | 3,080 |
| 16 | 100 | 5 | 1,259 | 18,670 | 153,300 | 153,300 | 194,800 | 98,685 | 3,080 |
| 64 | 1 | 2 | 13 | 3,501 | 3,411 | 3,411 | 3,869 | 99,276 | 1,703 |
| 64 | 5 | 5 | 27 | 7,160 | 7,070 | 7,070 | 9,145 | 98,685 | 3,104 |
| 64 | 20 | 5 | 98 | 9,215 | 38,780 | 38,780 | 47,080 | 98,685 | 3,104 |
| 64 | 100 | 5 | 477 | 20,175 | 193,900 | 193,900 | 235,400 | 98,685 | 3,104 |

- **Rotation:** the day's combined transaction (about 165 vB plus 43 vB per departing member, 5% departing [A]) and its anchor, shared by the factory's members [C: `LADDERING-DESIGN.md` 5.3].
- **Own exit:** what the host's prepaid fees and anchors lose when a member leaves alone, plus the host's sweep of its own output on the member's commitment (`<host payment_basepoint> OP_CHECKSIGVERIFY 1 OP_CHECKSEQUENCEVERIFY`, `channel.md` 4.3) at the market; above R the member pays its own bumps (`exit.md` 5.10a; 2.9).
- **Whole factory left to E:** the host's own failure; it loses the working capital (the member is paid its capacity) and the overhead. A deterrent, not an operating cost.

### 3.3 Cost of capital per member per 30 days

| Members | R | Working capital | its cost at 5% | at 10% | Overhead locked | its cost at 5% | at 10% | LH-1's longer life (overhead, upper bound) at 5% | at 10% |
|---|---|---|---|---|---|---|---|---|---|
| 4 | 2 | 99,276 | 408 | 816 | 1,644 | 6.8 | 13.5 | 13.2 | 26.4 |
| 4 | 5 | 98,685 | 406 | 811 | 2,986 | 12.3 | 24.5 | 13.3 | 26.6 |
| 16 | 2 | 99,276 | 408 | 816 | 1,691 | 6.9 | 13.9 | 13.2 | 26.4 |
| 16 | 5 | 98,685 | 406 | 811 | 3,080 | 12.7 | 25.3 | 13.3 | 26.6 |
| 64 | 2 | 99,276 | 408 | 816 | 1,703 | 7.0 | 14.0 | 13.2 | 26.4 |
| 64 | 5 | 98,685 | 406 | 811 | 3,104 | 12.8 | 25.5 | 13.3 | 26.6 |

### 3.4 The host's overhead per month, by item

[A] stragglers 2% of members per renewal (one a month); I-2 stalls 0.5%, own exits 1% (with the host's sweep) and departures 5% a month; watcher $0.01 a member-month.

| Members | f | R | Locked overhead's capital | LH-1's longer life (upper bound) | Rotation | Forced exits (incl. I-2) | Own exits | Watcher | Host overhead |
|---|---|---|---|---|---|---|---|---|---|
| 4 | 1 | 2 | 6.8 | 13.2 | 147 | 50 | 20 | 10 | 247 |
| 4 | 5 | 5 | 12.3 | 13.3 | 278 | 112 | 42 | 10 | 466 |
| 4 | 20 | 5 | 12.3 | 13.3 | 930 | 605 | 62 | 10 | 1,633 |
| 4 | 100 | 5 | 12.3 | 13.3 | 4,410 | 3,025 | 172 | 10 | 7,642 |
| 16 | 1 | 2 | 6.9 | 13.2 | 40 | 69 | 28 | 10 | 166 |
| 16 | 5 | 5 | 12.7 | 13.3 | 77 | 150 | 57 | 10 | 319 |
| 16 | 20 | 5 | 12.7 | 13.3 | 264 | 808 | 77 | 10 | 1,185 |
| 16 | 100 | 5 | 12.7 | 13.3 | 1,259 | 4,040 | 187 | 10 | 5,521 |
| 64 | 1 | 2 | 7.0 | 13.2 | 13 | 88 | 35 | 10 | 166 |
| 64 | 5 | 5 | 12.8 | 13.3 | 27 | 187 | 72 | 10 | 322 |
| 64 | 20 | 5 | 12.8 | 13.3 | 98 | 1,011 | 92 | 10 | 1,238 |
| 64 | 100 | 5 | 12.8 | 13.3 | 477 | 5,055 | 202 | 10 | 5,770 |

Forced exits and the renewal share are most of it at every fee level; the capital on the locked overhead and LH-1's longer life (an upper bound) together are about 26 sat a month.

### 3.5 Host overhead against channel value and earnings

Earnings [A]: 1% / 4% / 10% a year on the working capital. The working capital's own cost at 5% is shown apart (it is priced into earnings).

| Members | f | BTC | Overhead / month (sat) | USD | % of channel a year | % of earnings at 1% / 4% / 10% | Working capital's cost / month at 5% (sat) | Both / month, USD |
|---|---|---|---|---|---|---|---|---|
| 4 | 1 | $50k | 257 | $0.13 | 3.13% | 315% / 79% / 32% | 408 | $0.33 |
| 4 | 1 | $100k | 247 | $0.25 | 3.01% | 303% / 76% / 30% | 408 | $0.66 |
| 4 | 1 | $200k | 242 | $0.48 | 2.95% | 297% / 74% / 30% | 408 | $1.30 |
| 4 | 5 | $50k | 476 | $0.24 | 5.80% | 587% / 147% / 59% | 406 | $0.44 |
| 4 | 5 | $100k | 466 | $0.47 | 5.67% | 575% / 144% / 58% | 406 | $0.87 |
| 4 | 5 | $200k | 461 | $0.92 | 5.61% | 569% / 142% / 57% | 406 | $1.73 |
| 4 | 20 | $50k | 1,643 | $0.82 | 19.98% | 2025% / 506% / 203% | 406 | $1.02 |
| 4 | 20 | $100k | 1,633 | $1.63 | 19.86% | 2013% / 503% / 201% | 406 | $2.04 |
| 4 | 20 | $200k | 1,628 | $3.26 | 19.80% | 2007% / 502% / 201% | 406 | $4.07 |
| 4 | 100 | $50k | 7,652 | $3.83 | 93.10% | 9434% / 2359% / 943% | 406 | $4.03 |
| 4 | 100 | $100k | 7,642 | $7.64 | 92.98% | 9422% / 2355% / 942% | 406 | $8.05 |
| 4 | 100 | $200k | 7,637 | $15.27 | 92.92% | 9416% / 2354% / 942% | 406 | $16.09 |
| 16 | 1 | $50k | 176 | $0.09 | 2.15% | 216% / 54% / 22% | 408 | $0.29 |
| 16 | 1 | $100k | 166 | $0.17 | 2.03% | 204% / 51% / 20% | 408 | $0.57 |
| 16 | 1 | $200k | 161 | $0.32 | 1.96% | 198% / 49% / 20% | 408 | $1.14 |
| 16 | 5 | $50k | 329 | $0.16 | 4.01% | 406% / 101% / 41% | 406 | $0.37 |
| 16 | 5 | $100k | 319 | $0.32 | 3.88% | 394% / 98% / 39% | 406 | $0.72 |
| 16 | 5 | $200k | 314 | $0.63 | 3.82% | 387% / 97% / 39% | 406 | $1.44 |
| 16 | 20 | $50k | 1,195 | $0.60 | 14.54% | 1473% / 368% / 147% | 406 | $0.80 |
| 16 | 20 | $100k | 1,185 | $1.18 | 14.42% | 1461% / 365% / 146% | 406 | $1.59 |
| 16 | 20 | $200k | 1,180 | $2.36 | 14.35% | 1455% / 364% / 145% | 406 | $3.17 |
| 16 | 100 | $50k | 5,531 | $2.77 | 67.30% | 6820% / 1705% / 682% | 406 | $2.97 |
| 16 | 100 | $100k | 5,521 | $5.52 | 67.18% | 6807% / 1702% / 681% | 406 | $5.93 |
| 16 | 100 | $200k | 5,516 | $11.03 | 67.12% | 6801% / 1700% / 680% | 406 | $11.84 |
| 64 | 1 | $50k | 176 | $0.09 | 2.14% | 216% / 54% / 22% | 408 | $0.29 |
| 64 | 1 | $100k | 166 | $0.17 | 2.02% | 203% / 51% / 20% | 408 | $0.57 |
| 64 | 1 | $200k | 161 | $0.32 | 1.96% | 197% / 49% / 20% | 408 | $1.14 |
| 64 | 5 | $50k | 332 | $0.17 | 4.04% | 410% / 102% / 41% | 406 | $0.37 |
| 64 | 5 | $100k | 322 | $0.32 | 3.92% | 397% / 99% / 40% | 406 | $0.73 |
| 64 | 5 | $200k | 317 | $0.63 | 3.86% | 391% / 98% / 39% | 406 | $1.45 |
| 64 | 20 | $50k | 1,248 | $0.62 | 15.18% | 1538% / 385% / 154% | 406 | $0.83 |
| 64 | 20 | $100k | 1,238 | $1.24 | 15.06% | 1526% / 381% / 153% | 406 | $1.64 |
| 64 | 20 | $200k | 1,233 | $2.47 | 15.00% | 1520% / 380% / 152% | 406 | $3.28 |
| 64 | 100 | $50k | 5,780 | $2.89 | 70.32% | 7126% / 1782% / 713% | 406 | $3.09 |
| 64 | 100 | $100k | 5,770 | $5.77 | 70.20% | 7114% / 1778% / 711% | 406 | $6.18 |
| 64 | 100 | $200k | 5,765 | $11.53 | 70.14% | 7108% / 1777% / 711% | 406 | $12.34 |

- **Earnings** [A, D-hostecon-8]: a yearly yield on the working capital of **1% (a quiet node), 4% (a busy one) or 10% (strong liquidity sales)**: routing and receiving fees and inbound liquidity sales together. No Gazpacho host has earned anything yet. The joining fee (term 64) is not counted as earnings: it is the members paying for overhead (section 5).
- **Reading the table:** above 100% the overhead is more than the earnings. At 5 sat/vB a host earning 4% spends about 98% of it on overhead; at 20 sat/vB, 365%. Earnings are on the working capital and over 365 days; the yearly share of the channel uses 365 / 30 months, the same year.
- **The yearly share assumes a whole year at that market.** A spike month at 100 sat/vB costs that month's overhead (5,521 sat at 16 members), not a year's. Section 3.10 weights the fee levels by #368's measured time in each.

### 3.6 Member overhead per month

[A] tower $0.10 a month, own exits 1% a month, balance 50% of channel_sat. Backing is spent only in an attack; the coin reserve is opt-in.

| Members | f | BTC | Tower (sat) | Own exit fees, expected (sat) | Member overhead / month (sat) | USD | % of balance a month | % of balance a year | One own exit, when it happens (sat) | Backing at risk in an attack (sat) | Opt-in coin reserve's cost / month (sat) |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 4 | 1 | $50k | 200 | 1.4 | 201 | $0.10 | 0.403% | 4.90% | 137 | 25,000 | 274 |
| 4 | 1 | $100k | 100 | 1.4 | 101 | $0.10 | 0.203% | 2.47% | 137 | 25,000 | 274 |
| 4 | 1 | $200k | 50 | 1.4 | 51 | $0.10 | 0.103% | 1.25% | 137 | 25,000 | 274 |
| 4 | 5 | $50k | 200 | 6.9 | 207 | $0.10 | 0.414% | 5.03% | 685 | 25,000 | 274 |
| 4 | 5 | $100k | 100 | 6.9 | 107 | $0.11 | 0.214% | 2.60% | 685 | 25,000 | 274 |
| 4 | 5 | $200k | 50 | 6.9 | 57 | $0.11 | 0.114% | 1.38% | 685 | 25,000 | 274 |
| 4 | 20 | $50k | 200 | 190.8 | 391 | $0.20 | 0.782% | 9.51% | 19,075 | 25,000 | 274 |
| 4 | 20 | $100k | 100 | 190.8 | 291 | $0.29 | 0.582% | 7.07% | 19,075 | 25,000 | 274 |
| 4 | 20 | $200k | 50 | 190.8 | 241 | $0.48 | 0.481% | 5.86% | 19,075 | 25,000 | 274 |
| 4 | 100 | $50k | 200 | 1,092.4 | 1,292 | $0.65 | 2.585% | 31.45% | 109,235 | 25,000 | 274 |
| 4 | 100 | $100k | 100 | 1,092.4 | 1,192 | $1.19 | 2.385% | 29.01% | 109,235 | 25,000 | 274 |
| 4 | 100 | $200k | 50 | 1,092.4 | 1,142 | $2.28 | 2.285% | 27.80% | 109,235 | 25,000 | 274 |
| 16 | 1 | $50k | 200 | 1.4 | 201 | $0.10 | 0.403% | 4.90% | 137 | 25,000 | 274 |
| 16 | 1 | $100k | 100 | 1.4 | 101 | $0.10 | 0.203% | 2.47% | 137 | 25,000 | 274 |
| 16 | 1 | $200k | 50 | 1.4 | 51 | $0.10 | 0.103% | 1.25% | 137 | 25,000 | 274 |
| 16 | 5 | $50k | 200 | 6.9 | 207 | $0.10 | 0.414% | 5.03% | 685 | 25,000 | 274 |
| 16 | 5 | $100k | 100 | 6.9 | 107 | $0.11 | 0.214% | 2.60% | 685 | 25,000 | 274 |
| 16 | 5 | $200k | 50 | 6.9 | 57 | $0.11 | 0.114% | 1.38% | 685 | 25,000 | 274 |
| 16 | 20 | $50k | 200 | 256.9 | 457 | $0.23 | 0.914% | 11.12% | 25,690 | 25,000 | 274 |
| 16 | 20 | $100k | 100 | 256.9 | 357 | $0.36 | 0.714% | 8.68% | 25,690 | 25,000 | 274 |
| 16 | 20 | $200k | 50 | 256.9 | 307 | $0.61 | 0.614% | 7.47% | 25,690 | 25,000 | 274 |
| 16 | 100 | $50k | 200 | 1,483.3 | 1,683 | $0.84 | 3.367% | 40.96% | 148,330 | 25,000 | 274 |
| 16 | 100 | $100k | 100 | 1,483.3 | 1,583 | $1.58 | 3.167% | 38.53% | 148,330 | 25,000 | 274 |
| 16 | 100 | $200k | 50 | 1,483.3 | 1,533 | $3.07 | 3.067% | 37.31% | 148,330 | 25,000 | 274 |
| 64 | 1 | $50k | 200 | 1.4 | 201 | $0.10 | 0.403% | 4.90% | 137 | 25,000 | 274 |
| 64 | 1 | $100k | 100 | 1.4 | 101 | $0.10 | 0.203% | 2.47% | 137 | 25,000 | 274 |
| 64 | 1 | $200k | 50 | 1.4 | 51 | $0.10 | 0.103% | 1.25% | 137 | 25,000 | 274 |
| 64 | 5 | $50k | 200 | 6.9 | 207 | $0.10 | 0.414% | 5.03% | 685 | 25,000 | 274 |
| 64 | 5 | $100k | 100 | 6.9 | 107 | $0.11 | 0.214% | 2.60% | 685 | 25,000 | 274 |
| 64 | 5 | $200k | 50 | 6.9 | 57 | $0.11 | 0.114% | 1.38% | 685 | 25,000 | 274 |
| 64 | 20 | $50k | 200 | 323.1 | 523 | $0.26 | 1.046% | 12.73% | 32,305 | 25,000 | 274 |
| 64 | 20 | $100k | 100 | 323.1 | 423 | $0.42 | 0.846% | 10.29% | 32,305 | 25,000 | 274 |
| 64 | 20 | $200k | 50 | 323.1 | 373 | $0.75 | 0.746% | 9.08% | 32,305 | 25,000 | 274 |
| 64 | 100 | $50k | 200 | 1,874.2 | 2,074 | $1.04 | 4.149% | 50.47% | 187,425 | 25,000 | 274 |
| 64 | 100 | $100k | 100 | 1,874.2 | 1,974 | $1.97 | 3.949% | 48.04% | 187,425 | 25,000 | 274 |
| 64 | 100 | $200k | 50 | 1,874.2 | 1,924 | $3.85 | 3.849% | 46.82% | 187,425 | 25,000 | 274 |

The member's overhead is almost all its tower at 1 and 5 sat/vB, and almost all its own exit's fees at 20 and 100. At 100 sat/vB the rational member does not leave alone (one exit costs more than a 50,000 balance), so own exits there are nearer 0%: its overhead is then its tower, 100 sat a month (2.43% of its balance a year; 4.2's "own exits 0%" row). Backing and the coin reserve are not in the monthly figure: backing is spent only in an attack, and the reserve is opt-in.

### 3.7 Side by side

| Host overhead | Sat | Member overhead | Sat |
|---|---|---|---|
| P(R), locked | 865 | Backing: its own balance, spent only in an attack | 0; up to 25,000 at risk |
| Tree fees + anchors, locked | 900 | Opt-in coin reserve, locked in its wallet | 0; 66,734 if chosen |
| Channel fee + anchors to R, locked | 1,315 | Tower fees a month (or its own tower) | 100 |
| Capital on those, a month at 5% | 12.7 | Own exit fees above R and its sweep, when it leaves alone | 685 |
| LH-1's earlier exit (longer life, upper bound), a month | 13.3 | the same, expected a month | 6.9 |
| Rotation share, a month | 77 | LH-1 backup storage a month (bytes) | 9,900 |
| Forced exits (stragglers, I-2 stalls), a month | 150 | Waits: one pending payment at a time; tower ack | time, no sats |
| Own exits (the host's prepaid share and its sweep), a month | 57 |  |  |
| Watcher, a month | 10 |  |  |
| B2 allowance (if adopted), competing form: F per pending payment, seconds | 20,000 / 55,950 / 79,176 |  |  |
| B2 allowance (if adopted), dedicated form: capital on F a month at 5% | 82 / 230 / 325 |  |  |
| **Host overhead, a month** | **319** | **Member overhead, a month** | **107** |
| **as % of channel a year** | **3.88%** | **as % of balance a year** | **2.60%** |

### 3.8 Sensitivity

| Stragglers per renewal (plus 0.5% I-2 stalls a month): host overhead / month (sat) | f = 1 | f = 5 | f = 20 | f = 100 |
|---|---|---|---|---|
| 0% | 113 | 208 | 572 | 2,455 |
| 2% | 166 | 319 | 1,185 | 5,521 |
| 5% | 246 | 486 | 2,105 | 10,120 |
| 10% | 380 | 764 | 3,638 | 17,785 |
| 25% | 779 | 1,599 | 8,237 | 40,780 |

| channel_sat | Host overhead, % of channel a year, f = 5 | f = 100 | Member overhead, % of balance a year, f = 5 | f = 100 |
|---|---|---|---|---|
| 20,000 | 18.78% | 301.38% | 13.00% | 192.63% |
| 50,000 | 7.61% | 134.20% | 5.20% | 77.05% |
| 100,000 | 3.88% | 67.18% | 2.60% | 38.53% |
| 500,000 | 0.90% | 13.56% | 0.52% | 7.71% |
| 1,000,000 | 0.53% | 6.86% | 0.26% | 3.85% |

### 3.9 Optional and outside terms

| Term | Locked | Spent | Who pays |
|---|---|---|---|
| Tower cover at E (#363 option D) | 0 | 451 sat per payout at E, average 2024-2026 | the member's subscription or the provider's pool, not the host |
| B2 allowance, F = 20,000, capped cover (#369 0R, D-cover10-31); not adopted | competing: 20,000 per covered pending payment, seconds, from the host's side; dedicated (#369 2.4, D-cover10-5 / -22): 20,000 for the whole life, 82 a month at 5% | up to F + 330 = 20,330 per seat and factory | the host |
| B2 allowance, F = 55,950, the 50,000 floor (#356 3.3); not adopted | competing: 55,950 per covered pending payment, seconds, from the host's side; dedicated (#369 2.4, D-cover10-5 / -22): 55,950 for the whole life, 230 a month at 5% | up to F + 330 = 56,280 per seat and factory | the host |
| B2 allowance, F = 79,176, S23 (#369 2.1, D-cover10-4); not adopted | competing: 79,176 per covered pending payment, seconds, from the host's side; dedicated (#369 2.4, D-cover10-5 / -22): 79,176 for the whole life, 325 a month at 5% | up to F + 330 = 79,506 per seat and factory | the host |
| Option N, the no-retain timeout (#369 5.6, not adopted) | 0 | the honest loss 2.5 / 25 / 250 per member a month at silent rates 1e-5 / 1e-4 / 1e-3; griefing 17 / 172 per member a month at g = 0.1% / 1% a seat-month | the host |
| Coin reserve (#359 5.3, opt-in) | 66,734 in the member's wallet, unspent | only by a coin rung in an attack, at most min(coin, k_c x payment) | the member |
| Backing (#359 3, on by default) | none extra: part of the balance | only in an attack, up to min(payment, 50,000, half the balance) | the member |
| On-chain fee float for 2% stragglers and 0.5% stalls at f = 1 (16 members) | 69 per member a month, outside channels | as forced exits | the host |
| On-chain fee float for 2% stragglers and 0.5% stalls at f = 5 (16 members) | 150 per member a month, outside channels | as forced exits | the host |
| On-chain fee float for 2% stragglers and 0.5% stalls at f = 20 (16 members) | 808 per member a month, outside channels | as forced exits | the host |
| On-chain fee float for 2% stragglers and 0.5% stalls at f = 100 (16 members) | 4,040 per member a month, outside channels | as forced exits | the host |

### 3.10 A fee-weighted year (round 3, from #368's measured fee regimes)

The tables above take a whole year at one market. FEE-TIMING (#368) measures how much of each year the block median spent in each fee band [B: #368 2.1, block-level sample of 133,768 blocks, 2017-01-01 to 2026-12-22]. This table weights the host's monthly overhead (16 members, $100k) by those shares. Each band is charged at its floor (a lower bound) or at its middle [A]; R follows the rule at that rate.

| Period | Time at or under 5 sat/vB | above 20 | above 100 | Host overhead / month, band floors | band middles | band middles, routine spends in the nightly window (16% lower) | % of channel a year (middles) | % of earnings at 4% (middles) |
|---|---|---|---|---|---|---|---|---|
| 2024-2026 | 72.0% | 11.2% | 1.2% | 426 | 587 | 529 | 7.14% | 181% |
| 2025-2026 | 95.2% | 0.1% | 0.0% | 176 | 191 | 187 | 2.32% | 59% |
| 2017-2026 (since 2017) | 38.8% | 33.3% | 12.3% | 1,470 | 2,246 | 1,976 | 27.32% | 692% |

- **Which figure describes a typical year depends on the regime.** At 2025–2026 fees the host's overhead is about 191 sat a month, 2.32% of the channel a year, about 59% of a 4% yield: T1's 100,000 sat is near the 2% line. At 2024–2026's it is 587 (7.14%), because 2024 spent 27% of its time above 5 sat/vB and 3.5% above 100. Over 2017–2026 it is 2,246 (27.32%): 12.3% of the time above 100 sat/vB decides it.
- **The nightly window** (#368 3.5: the fixed 22:00–04:00 ET window saved 6.9% to 28.0% of the fee in every year, about 16% on average) applies to the spends with slack: the renewal transaction, a straggler's path and sweep, the sweep after an own exit. A stall's 9-block deadline leaves no slack. Above R it lowers the fee-weighted overhead by 2% (2025–2026) to 12% (2017–2026); at R = the market it saves almost nothing, since the prepaid part is fixed at R (4.2's row).
- **Limits** [A]: a band's floor is a lower bound; its middle is a guess (above 300 sat/vB, 450, near #369's 2019–2023 peak). R follows the rule at each band's rate, as if each factory's R matched its market; a real factory's R is fixed at its start. Events are taken as spread evenly in time; a straggler's path waits for no cheap hour beyond its few days of slack.

## 4. The smallest starter channel

### 4.1 By price, fee level and size

The thresholds are overhead **a year** as a share of the channel (host) and of the member's balance (member), so they compare directly with yearly earnings (D-hostecon-7). Each figure is the smallest `channel_sat`, rounded up to 1,000, at which the share is at or under the threshold.

Host: overhead a year as a share of channel_sat. Member: overhead a year as a share of its balance. "> 1 BTC": not reached at any channel up to 1 BTC.

| Members | f | BTC | Host ≤ 1% | Host ≤ 2% | Host ≤ 5% | Member ≤ 1% | Member ≤ 2% | Member ≤ 5% |
|---|---|---|---|---|---|---|---|---|
| 4 | 1 | $50k | 354,000 | 162,000 | 62,000 | 491,000 | 246,000 | 99,000 |
| 4 | 1 | $100k | 339,000 | 155,000 | 59,000 | 247,000 | 124,000 | 50,000 |
| 4 | 1 | $200k | 332,000 | 152,000 | 58,000 | 126,000 | 63,000 | 26,000 |
| 4 | 5 | $50k | 671,000 | 307,000 | 117,000 | 504,000 | 252,000 | 101,000 |
| 4 | 5 | $100k | 656,000 | 300,000 | 114,000 | 261,000 | 131,000 | 53,000 |
| 4 | 5 | $200k | 649,000 | 297,000 | 113,000 | 139,000 | 70,000 | 28,000 |
| 4 | 20 | $50k | 2,358,000 | 1,077,000 | 410,000 | 951,000 | 476,000 | 191,000 |
| 4 | 20 | $100k | 2,343,000 | 1,071,000 | 408,000 | 708,000 | 354,000 | 142,000 |
| 4 | 20 | $200k | 2,336,000 | 1,067,000 | 406,000 | 586,000 | 293,000 | 118,000 |
| 4 | 100 | $50k | 11,050,000 | 5,049,000 | 1,920,000 | 3,145,000 | 1,573,000 | 629,000 |
| 4 | 100 | $100k | 11,036,000 | 5,042,000 | 1,918,000 | 2,902,000 | 1,451,000 | 581,000 |
| 4 | 100 | $200k | 11,029,000 | 5,039,000 | 1,917,000 | 2,780,000 | 1,390,000 | 556,000 |
| 16 | 1 | $50k | 237,000 | 108,000 | 42,000 | 491,000 | 246,000 | 99,000 |
| 16 | 1 | $100k | 222,000 | 102,000 | 39,000 | 247,000 | 124,000 | 50,000 |
| 16 | 1 | $200k | 215,000 | 99,000 | 38,000 | 126,000 | 63,000 | 26,000 |
| 16 | 5 | $50k | 458,000 | 209,000 | 80,000 | 504,000 | 252,000 | 101,000 |
| 16 | 5 | $100k | 443,000 | 203,000 | 77,000 | 261,000 | 131,000 | 53,000 |
| 16 | 5 | $200k | 436,000 | 199,000 | 76,000 | 139,000 | 70,000 | 28,000 |
| 16 | 20 | $50k | 1,710,000 | 781,000 | 297,000 | 1,112,000 | 556,000 | 223,000 |
| 16 | 20 | $100k | 1,695,000 | 775,000 | 295,000 | 869,000 | 435,000 | 174,000 |
| 16 | 20 | $200k | 1,688,000 | 772,000 | 294,000 | 747,000 | 374,000 | 150,000 |
| 16 | 100 | $50k | 7,983,000 | 3,647,000 | 1,387,000 | 4,097,000 | 2,049,000 | 820,000 |
| 16 | 100 | $100k | 7,968,000 | 3,641,000 | 1,385,000 | 3,853,000 | 1,927,000 | 771,000 |
| 16 | 100 | $200k | 7,961,000 | 3,637,000 | 1,384,000 | 3,732,000 | 1,866,000 | 747,000 |
| 64 | 1 | $50k | 236,000 | 108,000 | 41,000 | 491,000 | 246,000 | 99,000 |
| 64 | 1 | $100k | 222,000 | 102,000 | 39,000 | 247,000 | 124,000 | 50,000 |
| 64 | 1 | $200k | 214,000 | 98,000 | 38,000 | 126,000 | 63,000 | 26,000 |
| 64 | 5 | $50k | 462,000 | 211,000 | 81,000 | 504,000 | 252,000 | 101,000 |
| 64 | 5 | $100k | 448,000 | 205,000 | 78,000 | 261,000 | 131,000 | 53,000 |
| 64 | 5 | $200k | 440,000 | 201,000 | 77,000 | 139,000 | 70,000 | 28,000 |
| 64 | 20 | $50k | 1,786,000 | 816,000 | 311,000 | 1,273,000 | 637,000 | 255,000 |
| 64 | 20 | $100k | 1,772,000 | 810,000 | 308,000 | 1,030,000 | 515,000 | 206,000 |
| 64 | 20 | $200k | 1,765,000 | 806,000 | 307,000 | 908,000 | 454,000 | 182,000 |
| 64 | 100 | $50k | 8,342,000 | 3,811,000 | 1,450,000 | 5,048,000 | 2,524,000 | 1,010,000 |
| 64 | 100 | $100k | 8,328,000 | 3,805,000 | 1,447,000 | 4,805,000 | 2,403,000 | 961,000 |
| 64 | 100 | $200k | 8,321,000 | 3,802,000 | 1,446,000 | 4,683,000 | 2,342,000 | 937,000 |

- **At $100k and 5 sat/vB, 16 members:** the host's overhead is under 5% / 2% / 1% a year from **77,000 / 203,000 / 443,000 sat**; the member's from **53,000 / 131,000 / 261,000**. Read as locked overhead against the channel instead (a stock, not a flow), 2% needs 155,000.
- **Where small channels stop being viable, and why.** Nearly every overhead item is a fixed number of sats per member: a forced exit's 587-vB path, the renewal share, P(R), the channel's fee and anchors, the tower. Only the capital terms scale with the channel. So the share falls as 1 / channel, and below a point no plausible earnings cover it: **at 5 sat/vB a host earning 4% a year covers its overhead only from about 99,000 sat** (10%: 40,000; 1%: 445,000). **For the host of a 16- or 64-member factory in calm markets (1 to 5 sat/vB) the floor is about 38,000 to 81,000 sat at 5%, and about 98,000 to 211,000 at 2%. At 20 sat/vB it is 294,000 to 311,000 at 5% (about 408,000 at 4 members); at a sustained 100 sat/vB, about 1.38 million or more**: there a forced exit (153,300 sat) costs more than a small channel, and small channels are not viable at any plausible earnings.
- **4 members cost more per member** than 16 or 64 (the renewal transaction is shared by fewer): 300,000 against 203,000 at 2%. 64 members cost about the same as 16 (longer paths, smaller renewal share).
- **Price.** The host's smallest channel barely moves with the price (at most 11% between $50k and $200k, from its watcher); at 1 to 5 sat/vB the member's halves as the price doubles, because its tower is priced in dollars; at 20 and 100 sat/vB its own exit's fees dominate and it moves far less.
- **T1's 100,000 sits between**: 3.88% (host) and 2.60% (member) a year at 5 sat/vB; 2.03% and 2.47% at 1 sat/vB; 2.32% for the host at 2025–2026's fee-weighted year (3.10).

### 4.2 What moves it

| Lever | Host, f = 5 | Host, f = 20 | Host, f = 100 | Member, f = 5 | Member, f = 20 | Member, f = 100 |
|---|---|---|---|---|---|---|
| base: T1's shape, R by the rule | 203,000 | 775,000 | 3,641,000 | 131,000 | 435,000 | 1,927,000 |
| R fixed at 2 | 218,000 | 755,000 | 3,621,000 | 184,000 | 463,000 | 1,955,000 |
| R fixed at 10 | 342,000 | 807,000 | 3,673,000 | 131,000 | 387,000 | 1,879,000 |
| 4 members (one level) | 300,000 | 1,071,000 | 5,042,000 | 131,000 | 354,000 | 1,451,000 |
| 64 members | 205,000 | 810,000 | 3,805,000 | 131,000 | 515,000 | 2,403,000 |
| 16 members, arity 2 ([2, 2, 2, 3]) | 218,000 | 857,000 | 4,032,000 | 131,000 | 484,000 | 2,204,000 |
| 16 members, arity 4, three levels ([4, 4, 3]) | 187,000 | 692,000 | 3,249,000 | 131,000 | 386,000 | 1,650,000 |
| 16 members, one node ([16, 3]) | 211,000 | 735,000 | 3,437,000 | 131,000 | 399,000 | 1,771,000 |
| stragglers 0% | 129,000 | 370,000 | 1,614,000 | 131,000 | 435,000 | 1,927,000 |
| stragglers 5% | 313,000 | 1,383,000 | 6,680,000 | 131,000 | 435,000 | 1,927,000 |
| I-2 stalls 0% | 178,000 | 646,000 | 2,997,000 | 131,000 | 435,000 | 1,927,000 |
| I-2 stalls 2% | 279,000 | 1,161,000 | 5,572,000 | 131,000 | 435,000 | 1,927,000 |
| own exits 0% | 165,000 | 724,000 | 3,517,000 | 122,000 | 122,000 | 122,000 |
| own exits 3% | 278,000 | 877,000 | 3,887,000 | 147,000 | 1,060,000 | 5,536,000 |
| factory life 60 + 3 days (one renewal every two months) | 135,000 | 466,000 | 2,124,000 | 131,000 | 435,000 | 1,927,000 |
| routine spends in the nightly window (16% lower, #368 3.5) | 201,000 | 681,000 | 3,170,000 | 131,000 | 435,000 | 1,927,000 |
| departures 0% a month | 196,000 | 747,000 | 3,500,000 | 131,000 | 435,000 | 1,927,000 |
| departures 20% a month | 224,000 | 861,000 | 4,070,000 | 131,000 | 435,000 | 1,927,000 |
| capital at 10% a year | 231,000 | 857,000 | 3,994,000 | 131,000 | 435,000 | 1,927,000 |
| watcher $0.05 a member-month | 229,000 | 801,000 | 3,667,000 | 131,000 | 435,000 | 1,927,000 |
| the member's balance 10% of channel_sat | 203,000 | 775,000 | 3,641,000 | 651,000 | 2,172,000 | 9,632,000 |
| the member's own tower ($0) | 203,000 | 775,000 | 3,641,000 | 9,000 | 313,000 | 1,805,000 |
| tower $0.50 a month | 203,000 | 775,000 | 3,641,000 | 617,000 | 921,000 | 2,414,000 |

- **Renewal attendance is the biggest lever.** With no stragglers the host's 2% channel falls from 203,000 to 129,000; at 5% stragglers per renewal it rises to 313,000. At 100 sat/vB stragglers decide everything (1.61 million with none, 6.68 million at 5%). The 2% per renewal is unsourced [A]; it is the largest lever.
- **I-2's patience** (D-claim2-7) costs the host about two fifths more at 2% stalls a month (279,000) than at the assumed 0.5% (203,000). A longer grace (#361's options: up to 30 blocks, or a drop-style grace) lowers the stall rate; it is the owner's choice there.
- **The factory's life:** 60 + 3 days, one renewal every two months, halves the renewal share, the stragglers a month and LH-1's share (135,000). Longer lives raise the fee risk inside the factory (R, P(R)); not modelled here.
- **The tree's shape:** for 16 members, [4, 4, 3] (5 transactions, a 506-vB path) beats T1's [4, 3] (13 transactions, 587 vB): 187,000 against 203,000; a single 16-output node is worse at 5 sat/vB (769-vB path) but better at 20 and 100; binary trees are worse throughout. T1's shape table is a spec choice (D-hostecon-12).
- **R** barely helps and can hurt: R = 2 saves locked overhead but makes the host pay above R on every forced exit (218,000); R = 10, outside the owner's 2 to 5, locks more (342,000). Above R the host pays the market whatever R is (#363 2).
- **Exit rates:** own exits move the host a little (165,000 at 0%, 278,000 at 3%) and the member a lot at high fees.
- **The nightly window** (#368 3.5, 16% lower on the spends with slack) moves the host little at 5 sat/vB (201,000: R = 5 prepays most of it) and more at 20 and 100 (681,000 and 3.17 million against 775,000 and 3.64 million). A measured lever with no design cost; #368 D-feetime-3 proposes it.
- **Other assumptions** (round 3): departures 0% or 20% a month move the host to 196,000 or 224,000; capital at 10% instead of 5% to 231,000; a $0.05 watcher to 229,000. **The member's balance matters most for the member:** at 10% of `channel_sat` instead of 50% its share is five times larger (651,000 at 5 sat/vB).
- **The member's tower:** with its own tower the member's 2% channel falls from 131,000 to 9,000 at 5 sat/vB; a $0.50 tower raises it to 617,000. The member's overhead is a pricing question for towers more than a design question.

## 5. Do the reserves make it easy to fix? Who funds what, and what shrinks overhead

**Who funds what** (16 members, 5 sat/vB, $100k, a month unless marked):

| Item | Funded by | Locked or spent | Amount |
|---|---|---|---|
| Working capital (the usable receiving room) | host | locked; earns | 98,685 |
| P(R), tree fees and anchors, the channel's fee and anchors to R | host | locked, returned | 3,080 |
| Capital on those | host | spent | 12.7 a month |
| LH-1's longer life (on the whole lock; an upper bound) | host | spent | 13.3 a month |
| The renewal transaction's share | host | spent | 77 a month |
| Forced exits (stragglers, I-2 stalls) | host | spent | 150 a month |
| The prepaid share of own exits and the host's sweep | host | spent | 57 a month |
| The watcher | host | spent | 10 a month |
| B2 allowance (if adopted), competing form, F = 20,000 / 55,950 / 79,176 | host | locked while a payment is pending (seconds); lapses once the member holds more than the room less F | 0 a month |
| B2 allowance (if adopted), dedicated form, F = 20,000 / 55,950 / 79,176 | host | locked for the whole life | 82 / 230 / 325 a month |
| Option N (if adopted): honest loss at silent rates 1e-5 / 1e-4 / 1e-3; griefing at g = 0.1% / 1% | host | spent | 2.5 / 25 / 250; 17 / 172 a month |
| Backing | member | spent only in an attack | up to 25,000 at risk |
| Coin reserve (opt-in) | member | locked in its wallet | 66,734 |
| Tower | member | spent | 100 a month |
| Its own exit's fees above R and its sweep | member | spent when it leaves alone | 685 per exit |

- **The reserves are not the problem.** What the host locks for security (3,080 sat) costs about 13 sat a month (26 with LH-1's longer life on the whole lock, an upper bound), under a tenth of its overhead. **Dedicated B2 would change that:** 230 to 325 sat a month at F = 55,950 to 79,176 (82 at #369's capped 20,000), as much again as the rest of the overhead; competing B2 adds no capital but lapses as the member's balance grows (2.7). Making the reserves smaller (a lower R) saves a few sats of capital and costs more above R on every forced exit (4.2). **Close to nine tenths of the host's overhead is spent on chain**, mostly on members who did not renew.
- **The member's reserves cost nothing in honest operation.** Backing and the coin reserve are spent only in an attack; the coin reserve's cost is the member's own capital, and it is opt-in.
- **What fixes it is pricing and attendance.** (1) A charge the members pay. The joining fee (term 64) is taken once, from the first payment a member receives (`terms.md` 3); the repeating charge is the proposed **move fee**, taken at each renewal from the carried balance (`LADDERING-DESIGN.md` 9, `move_fee_sat`, not yet a term), and term 70 (a chain-cost joining fee) is reserved. A move fee of 2,000 sat [A] would cover 319 sat a month 6.3 times at 5 sat/vB, 1.7 times at 20, and not at 100. **But a member whose balance is at most the move fee does not renew** (`LADDERING-DESIGN.md` 9), so a large move fee makes stragglers, the biggest lever above; the overhead can also go into the per-payment fees (terms 66, 68), which no one avoids by not renewing (D-hostecon-13). (2) Renewal attendance: every straggler avoided saves its whole path; renewal reminders, an automatic renewal consent and a price that rewards renewing do more than any reserve. (3) A longer grace for I-2 stalls (#361), and the routine spends in #368's nightly window (3.10). (4) Larger channels, or more of the channel used (sales, shared slots later in 1.0). (5) A wider tree for mid-size factories (D-hostecon-12). (6) For members, a cheap or own tower.

## 6. Is anything a roadblock?

1. **The up-front reserve: no.** 1,644 to 3,104 sat per member above the working capital, returned on every cooperative end, costing about 7 to 13 sat a month in capital (20 to 26 with LH-1's longer life). In USD it is under $7 per member locked even at $200k.
2. **The working capital: a capital question, not a design flaw.** 100,000 sat per member is about $100 at $100k. Every LSP that gives a new user inbound room locks the same, and it earns.
3. **Overhead against earnings at small channels: yes, conditionally.** At T1's 100,000 and 5 sat/vB the host's overhead is about 98% of a 4% yield on the working capital; at 2025–2026's fee-weighted year, about 59%; at 2024–2026's, 181% (3.10). Below about 80,000 sat small channels are not viable at plausible earnings; at 20 sat/vB the line is near 300,000, and in a sustained 100 sat/vB market no small channel is (section 4).
4. **Forced exits in a spike: the real exposure.** At 100 sat/vB a straggler costs 112,700 to 193,900 sat, more than its channel; most of it is the straggler's path, which the host must publish to carry the siblings (2.5).
5. **B2, if adopted: it depends on the form.** Competing with the receiving room (`CLAIM-FUTURE.md` 3.3), it adds no capital, but the cover lapses once the member has received about 42,700 sat at F = 55,950 or 19,500 at #369's S23 (F = 79,176). Dedicated for the whole life (#369 2.4, D-cover10-5 / -22), it adds 55,950 to 79,176 sat per member (+55% to +78% capital) and 230 to 325 sat a month, which roughly doubles the host's overhead: **then it is a roadblock at T1's channel unless priced**. #369's capped F = 20,000 costs 82 sat a month dedicated, nothing competing. In every form the per-seat drain of F + 330 is the host's exposure (#369 0R.4). Optional term (D-claimfuture-5); D-hostecon-14.

**Verdict: the up-front commitment is not a roadblock; small channels are, unless the overhead is priced.** The host's lock is the working capital plus about 3%; what limits small channels is the overhead spent on exits and renewals, which does not shrink with the channel. A starter channel of about 205,000 sat keeps both sides under 2% a year at 5 sat/vB; at 2025–2026's fees T1's 100,000 is near 2% for the host. T1's 100,000 works if its overhead is priced (a small move fee or per-payment fees) and members renew, and if B2, when offered, is the competing or the capped form.

## 7. The landscape

On bitcoin today, a plain Lightning channel per user needs its own on-chain funding transaction, and both sides wait for it to reach the agreed depth before using it ([BOLT 2](https://github.com/lightning/bolts/blob/master/02-peer-protocol.md)), so every new user costs a transaction and its fee. Zero-conf and just-in-time channels ([LSPS2, bLIP-52](https://github.com/lightning/blips/blob/master/blip-0052.md)) let a user receive at once, but until the funding transaction confirms the user relies on the LSP not to double-spend it; LSPS2 leaves that choice to the client. Covenant-less Ark puts many users in one shared UTXO with no soft fork ([Optech: Ark](https://bitcoinops.org/en/topics/ark/); [Second](https://second.tech/docs/learn/intro): "doesn't require any new opcodes or changes in consensus rules"), but its virtual outputs expire (on Second's server, "refreshes create VTXOs with a 28-day lifetime" ([Second](https://second.tech/docs/learn/intro))). Arkade states the same need: "Renewal needs someone online before each batch expires", and "If the operator is unavailable, users cannot make new Arkade transactions until it returns" ([Arkade](https://docs.arkadeos.com/learn/concepts/expiry-and-renewal)). Timeout trees "were first described by developer John Law in a paper introducing the inherited identifiers soft fork proposal"; Law "later expanded on the idea for other covenant proposals", and others have described "designs that require greater interaction between participants but no consensus changes" ([Optech: timeout trees](https://bitcoinops.org/en/topics/timeout-trees/); D-hostecon-10). SuperScalar is such a design: a shared UTXO, the LSP's liquidity, and ordinary Lightning channels inside it, "without any blockchain consensus changes", with exit "unilateral or with cooperation of the LSP" ([the designer, Delving Bitcoin 1143](https://delvingbitcoin.org/t/superscalar-laddered-timeout-tree-structured-decker-wattenhofer-factories/1143)); a member's balance can leave without the LSP, provided the member comes online once per factory life (as an Ark user must refresh). It is **a leading** design for onboarding many users without a soft fork and without per-user on-chain channels, not the only one: covenant-less Ark shares the no-soft-fork property with a different model (expiring outputs and an online server, no channels).

## 8. The biggest levers, and what is not tracked

**The biggest levers** (section 4.2): renewal attendance (stragglers), then the factory's life, own exits, I-2's stall rate and the tree's shape; for the member, its tower. `channel_sat` sets every share: overhead is a fixed number of sats per member, so doubling the channel roughly halves the share. Within the owner's 2 to 5, R barely matters; the bitcoin price barely matters to the host.

**Not tracked anywhere today** [C: searched `spec/`, `docs/`, `tools/`, `program/`, `core/` on main and the open branches named above]:
1. **The host's working capital and locked overhead per factory and in total.** The host node keeps the funding amount per factory (`program/sweep.c` reads it) but no API, log or journal summary reports them.
2. **What the host spends:** forced exits, children above R, the renewal transaction's fee, burnt anchors. No ledger on the host side (`tools/chain-ledger.py` is the member's coin ledger).
3. **Exit and stall rates.** How many members renew, are forced (stragglers, I-2 stalls), leave alone or fail at E: unmeasured (#363 D-rrec-7: "exit rates unknown"). Every overhead figure here rests on assumed rates.
4. **Earnings.** No host has routed or sold liquidity; the 1% / 4% / 10% yields are assumptions (D-hostecon-8).
5. **Two counts of what R locks** (#363's 637 vB × R against funding / n − `channel_sat`), not reconciled anywhere until this note (D-hostecon-1).
6. **The receiving room's trim** by the commitment floor (`channel.md` 7.1): shown nowhere to the member or the host (D-hostecon-2).
7. **Money outside the channels:** the fee float, public-channel liquidity, the next rung's coins on a partial cut.
8. **The member's overhead:** no tower price exists; backing and coin-reserve spends are not reported to the member as a cost.
9. **The price:** term 70 (chain-cost joining fee) is reserved and open, the move fee is proposed, not a term; no study sets either against overhead.
10. **The renewal after an exit.** Once a straggler's path is on chain, its siblings' outputs are confirmed transaction outputs, and the next renewal spends them as extra inputs of a partial combined transaction (`LADDERING-DESIGN.md` 7.2). Its extra size and fee are not in this model.

## 9. Where to track it (recommendation)

- **Docs:** this file as the host-economics section, linked from this folder's README; `spec/host-node.md` to gain a short "host capital and spend" section once the reports below exist; `R-RECONCILE.md` and `CLAIM-SAFETY.md` to cite section 2.3 for the capital count.
- **Model:** `tools/hostecon/model.py`, kept in step with the spec formulas (it reuses `tools/spec-vectors.py`'s shape and sizing logic and checks itself against SOLO-A and SOLO-RT; CTest `hostecon_model` runs the checks and confirms that this document's tables are the model's output).
- **Product (blanks to fill, FAST lane, after the first real factories):**
  - a host-node report per factory: funding, working capital in use, locked overhead, returned at the end, overhead spent (forced exits, children, renewal fee), and totals;
  - counters for renewals, forced exits (stragglers and I-2 stalls apart), own exits and failures at E, so the measured rates replace the [A] figures here;
  - the join screen's existing exit-cost display (`exit.md` 5.10) to show the trimmed receiving room (D-hostecon-2) and the member's overhead (its tower, its own exit's fees).

## 10. Decisions

- `D-hostecon-1 [UNCLEAR] Two counts of what R locks per member — #363 2 counts 637 vB × R (1,274 / 3,185 sat at R = 2 / 5, T1-4): every prepaid byte a member might use, including the distribution and tree payouts (paid at E from the tree's own surplus) and the commitment fee (inside the channel output), without anchors; the funding gives funding / n − channel_sat (920 / 1,671) — options: (a) #363's count; (b) the funding count; (c) both, named — choice: (c), the funding count for capital and its cost (it is what the host's coins are), #363's for "what R prepays" — revisit at #363's review.`
- `D-hostecon-2 [UNCLEAR] The receiving room is smaller than channel_sat — channel.md 7.1 / L10 keep max(P, 330) + the commitment fee + the anchor + 330 per payment on the host's side, and c = channel_sat + P(R), so the member's room is channel_sat less the commitment fee and the 330-sat anchor (at least 724 sat at R = 2 and 1,315 at R = 5 with the 197-vB commitment, more when commit_feerate is above R, 330 more per pending payment), while 7.2 and the join screen call channel_sat the capacity — options: (a) accept and show the real room at join; (b) fund c = channel_sat + P(R) + the commitment fee + 330 (724 to 1,315 sat more host capital per member at R = 2 to 5); (c) leave as is — choice: (a) proposed, for a SAFE channel.md pass; nothing changed here; round 2 counts the trim as host overhead, not working capital — revisit at that pass or when shared slots change c.`
- `D-hostecon-3 [OPTIONS] Exit rates — none measured (D-rrec-7) — options: 0%, 2%, 5%, 10%, 25% forced a month — choice: 2% stragglers per renewal and 1% own exits a month as the central case, with the sensitivity tables (3.8, 4.2); the 2% is unsourced, and it is the largest lever — revisit with signet counts and the first real factories.`
- `D-hostecon-4 [OPTIONS] R in the tables — owner direction 2026-12-20: default 2, terms 2 to 5; #363 proposes min(5, max(2, ⌈q90⌉)) (open) — options: fixed 2; fixed 5; the rule with q90 ≈ the market — choice: the rule, q90 taken as the row's market (an approximation); --R fixes it; 4.2 shows R = 2 and 10; #363 measures a mean R of 3.55 for 2024–2026, so R = 5 at 5 sat/vB is slightly pessimistic — revisit when the owner sets R.`
- `D-hostecon-5 [OPTIONS] What one straggler costs the host — the designer: the LSP "must initiate the unilateral exit itself, and pay for the confirmation of those nodes, or else it risks loss of all funds" (1143/26:18); LADDERING-DESIGN 7.2 item 3: the host MUST cut deep enough to carry every member who came — options: (a) always force: path, commitment and sweep (153,300 sat at 100 sat/vB, 16 members); (b) the path, which carrying the siblings publishes anyway, plus the cheaper of the commitment and sweep or leaving the channel output to E (the host's side and P(R)); (c) the cheaper of forcing and leaving the whole subtree to E (round 1's first draft; wrong for the solo tree, since the siblings must be carried) — choice: (b); it equals (a) below about 200 sat/vB at channel_sat 100,000, and is cheaper for small channels in spikes — revisit for shared slots, or if the cut's rules change.`
- `D-hostecon-6 [OPTIONS] How often I-2's patience forces a member out — #361 D-claim2-7: an honest host force-exits a member that stalls more than 9 blocks between commit and release (15 from an honest offer; about a day before I-2); no stall times are measured — options: 0%, 0.5%, 2% of members a month — choice: 0.5% as the central case, 0% and 2% in 4.2, each stall costed as a forced exit with its payment output and HTLC-timeout, not as a straggler (leaving it to E is no choice before the payment's expiry) — revisit with signet's measured stall times and #361's choice of grace.`
- `D-hostecon-7 [OPTIONS] What "overhead under 1% / 2% / 5%" is measured against — the owner's brief names the thresholds, not the basis — options: (a) overhead a year as a share of channel_sat (host) and of the balance (member); (b) the same a month (twelve times looser); (c) the locked overhead as a share of channel_sat (a stock: 155,000 at 2%); (d) overhead against earnings — choice: (a), since it compares directly with yearly earnings and with a member's yearly cost; (c) and (d) are given beside it (4.1, 3.5); round 3 annualises every yearly share with 365 / 30 months, the year the earnings use (round 2 used 12, about 1.4% looser) — revisit with the owner.`
- `D-hostecon-8 [OPTIONS] The host's earnings — no Gazpacho host has earned anything; routing and liquidity-sale yields vary widely — options: a single yield; a range — choice: 1% / 4% / 10% a year on the working capital, the joining fee left out of earnings (it is the members paying for overhead) — revisit with signet and the first real hosts.`
- `D-hostecon-9 [OPTIONS] Dollar-priced and member assumptions — no tower price and no host server cost is set anywhere — options: price them in sat; price them in dollars; leave them out — choice: in dollars, since servers are bought in dollars: the host's watcher $0.01 a member-month, the member's tower $0.10 a month ($0 and $0.50 in 4.2), the member's average balance half of channel_sat, 300 updates a month for LH-1's bytes — revisit when towers are priced (#348 D-towerfee-18).`
- `D-hostecon-10 [UNCLEAR] Timeout trees and soft forks in the landscape — the brief says timeout trees need a soft fork; Optech's timeout-trees topic says John Law first described them with the inherited identifiers soft fork proposal, later expanded them for other covenant proposals, and that variations exist "that require greater interaction between participants but no consensus changes"; the designer (1143) describes SuperScalar as working "without any blockchain consensus changes" (round 3: the earlier wording named OP_CHECKTEMPLATEVERIFY and an all-signature form, which the cited Optech page does not say; both are dropped) — options: write "need a soft fork"; write "first described with a soft fork and later covenant proposals; variations need more interaction and no consensus change" — choice: the second, as quoted from the sources — revisit if the owner meant covenant-based trees only, or with Law's own paper as a source.`
- `D-hostecon-11 [OPTIONS] The smallest sensible starter channel — at $100k, 5 sat/vB, 16 members: both sides under 2% a year from about 205,000 sat (host 203,000, member 131,000), under 5% from about 77,000; T1's channel_sat is 100,000 (3.88% host, 2.60% member; 2.32% host at 2025–2026's fee-weighted year, 7.14% at 2024–2026's, section 3.10) — options: (a) keep 100,000 and price the overhead (a small move fee or per-payment fees, D-hostecon-13); (b) raise the default toward 200,000 to 210,000; (c) a fee-adaptive default (larger in high-fee markets) — choice: none changed here; recommendation (a) for the first milestone, since the fee terms already exist and the working capital per member is the host's main cost, with (c) studied for 1.0 — revisit with measured exit rates and the owner.`
- `D-hostecon-12 [OPTIONS] T1's shape for mid-size factories — for 16 members [4, 3] gives 13 transactions and a 587-vB path; [4, 4, 3] gives 5 and 506 vB, and lowers the host's 2% channel from 203,000 to 187,000 at 5 sat/vB — options: keep T1's table; review it in a SAFE terms.md pass (signing rounds, nonce messages and the cut also change) — choice: keep; named for a SAFE pass — revisit with big-factory work.`
- `D-hostecon-13 [OPTIONS] How the members pay for overhead — the joining fee (term 64) is taken once, from the first payment received; the repeating charge is the proposed move fee (LADDERING-DESIGN 9, not yet a term), and a member whose balance is at most the move fee does not renew, so a large move fee makes stragglers, the biggest overhead lever; term 70 is reserved — options: (a) a move fee sized to the overhead (about 320 sat a month at 5 sat/vB, 16 members); (b) the per-payment fees (terms 66, 68), which renewing does not change; (c) a joining fee only; (d) a mix — choice: none set here; the tables use no fee at all, and section 5 illustrates a 2,000-sat move fee [A] — revisit when the move fee becomes a term.`

- `D-hostecon-14 [OPTIONS] B2's form in the host's costs (round 3, review rev367 M1) — CLAIM-FUTURE.md 3.3 counts F as locked only while a payment is pending (competing with the receiving room); #369 2.4 and D-cover10-5 / -22 count it dedicated for the whole life, because the competing form lapses once the member has received about 19,500 sat at S23; #369 0R proposes a capped F = 20,000 — options: (a) competing only (no capital; cover lapses as the balance grows); (b) dedicated only (230 / 325 sat a member-month at F = 55,950 / 79,176, 82 at 20,000); (c) both, beside each other, outside the monthly total — choice: (c), since B2 is not adopted and the form is #369's open choice; option N's honest loss and griefing listed the same way — revisit when B2 or N is specified.`
- `D-hostecon-15 [OPTIONS] The rate charged for each fee band in the fee-weighted year (round 3, rev367 M2) — #368 2.1 gives the share of time above 5 / 10 / 20 / 50 / 100 / 300 sat/vB, not the rates inside each band — options: band floors (a lower bound); band middles (2 / 7 / 14 / 32 / 71 / 173 / 450); band tops (unbounded above 300) — choice: floors and middles side by side, middles as the central figure; 5 sat/vB stays the central case of the other tables — revisit if #368 publishes mean rates per band.`
- `D-hostecon-16 [UNCLEAR] LH-1's cost (round 3, rev367 L5) — LH1-STUDY calls the 3.2% longer life an upper bound the honest path does not pay; its other branch takes the shift from the dying period, which costs stragglers about one of three renewal days — options: charge the upper bound; charge nothing; price the dying-period branch as a higher straggler rate — choice: keep the upper bound (13.3 sat a month), labelled, and point to 3.8's straggler rows for the other branch — revisit at LH-1's decision (#360).`

## 11. Reproducing

- `python3 -I tools/hostecon/model.py` prints every table in sections 3, 4 and 5 (headings A to M; M is section 3.10). `--one N F BTC` prints one factory (`--one 16 5 100000` gives section 0 and the headline of 4.1). `--channel`, `--R`, `--straggle`, `--ownexit` change the inputs. `--check` runs the self-checks (SOLO-A, SOLO-RT, P(R), path sizes, working capital plus overhead equals the lock, and the shares falling as the channel grows).
- No network, no data files, standard library only.

## 12. Changed since earlier rounds (for notes that cite this one)

Round 2 (the owner's reframe), against round 1:
- **Overhead locked** counts the channel's own fee and anchors to R: **1,765 → 3,080 sat** at 16 members, R = 5 (1,644 to 3,104 across 4 to 64 members and R = 2 to 5). The total locked is unchanged.
- **Round 1's break-even (670 sat a month at 5 sat/vB) is removed.** Section 3.4 gives the host's overhead a month by item instead. #369 2.5 and #368 section 1 cite the round-1 figures (670; 920 to 1,789) and can update to the rows below.

Round 3 (review rev367), against round 2:
- **Host overhead a month (16 members, 5 sat/vB): 311 → 319 sat** (3.73% → 3.88% of the channel a year). The own exit now includes the host's sweep of its output (+6.9), and a stall its HTLC transaction's 330-sat anchor (+1.7). Yearly shares use 365 / 30 months, not 12.
- **The smallest starter channel** at $100k, 5 sat/vB, 16 members: host 74,000 / 194,000 / 424,000 → **77,000 / 203,000 / 443,000** at 5% / 2% / 1%; member 52,000 / 129,000 / 257,000 → **53,000 / 131,000 / 261,000**. Both sides under 2%: about 195,000 → **205,000**. A 4% yield covers the host's overhead from 95,000 → **99,000**.
- **New:** the fee-weighted year from #368 (3.10: 191 / 587 / 2,246 sat a month at 2025–2026 / 2024–2026 / 2017–2026 fees); B2's dedicated form and option N from #369 (2.7, 3.7, 3.9, 5); levers for the nightly window, departures, the capital rate, the watcher and the member's balance (4.2); LH-1 labelled an upper bound; the landscape's citations corrected (7, D-hostecon-10).
