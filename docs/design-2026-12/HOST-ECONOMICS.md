# Host economics: working capital and overhead, for the host and the member

Study, job `hostecon`; round 1 2026-12-22, **round 2 2026-12-22 (the owner's reframe of 2026-12-21)**. **FAST lane, documents and a read-only model script** (`tools/hostecon/model.py`). It changes no rule, no spec text and no code; where it finds a gap in a rule it names it for a SAFE pass. Built on tentative owner decisions (2026-12-07), on the owner's direction of 2026-12-20 (R a factory term, default 2, within 2 to 5) and on #363's proposed rule for R, which is open; to be compared with the owner's final answers.

**The owner's question (2026-12-21):** "what reserves does the LSP have to commit up front per user, is that a roadblock, what is viable at different bitcoin prices and fee levels, how much are LSPs tying up outside channels (overhead), and do we track this?"

**The owner's reframe (2026-12-21), which round 2 follows:** the host's channel liquidity (the receiving room) is **working capital**: it is the business, and it earns (routing and receiving fees, inbound liquidity sales). **Overhead is security costs only.** Every table below keeps the two apart, for the host and for the member, and section 4 finds the smallest starter channel at which overhead stays small.

## 0. The answer in brief

For the standard factory (the solo tree, `channel_sat` 100,000, T1's shapes), at **BTC = $100,000 and a market of 5 sat/vB (R = 5), 16 members** [R, `model.py --one 16 5 100000`]:

| Per member | Sat | USD | Kind |
|---|---|---|---|
| Working capital: the member's usable receiving room | 98,685 | $98.69 | locked, returned; it earns |
| Overhead locked: P(R) 865, tree fees and anchors 900, the channel's fee and anchors to R 1,315 | 3,080 | $3.08 | locked, returned; security |
| **Locked in all** | **101,765** | **$101.77** | |
| Host overhead a month: capital on the locked overhead, LH-1, the renewal share, forced exits (I-2 included), own exits, the watcher | 311 | $0.31 | 3.73% of the channel a year |
| Member overhead a month: its tower and its own exit's fees | 107 | $0.11 | 2.56% of its balance a year |
| Working capital's own cost a month at 5% (priced into earnings, not overhead) | 406 | $0.41 | |

- **Overhead is small in stock, not in flow.** What the host locks above the working capital is 3,080 sat (3.08% of the channel), all returned. What it spends is the issue: 311 sat a month, of which forced exits are 148 and the renewal share 77. Against plausible earnings of 1% / 4% / 10% a year on the working capital [A], that is **383% / 96% / 38% of earnings**: at T1's 100,000-sat channel and 5 sat/vB, a host earning 4% spends nearly all of it on security.
- **The smallest sensible starter channel** at $100k and 5 sat/vB, 16 members (section 4): overhead under **5% a year from about 74,000 sat (host) and 52,000 (member); under 2% from 194,000 and 129,000; under 1% from 424,000 and 257,000.** A host earning 4% covers its overhead from about 95,000 sat. **So about 195,000 sat is the smallest channel that keeps both sides under 2%; below about 75,000 small channels stop being viable** (D-hostecon-11).
- **Why small channels stop:** nearly every overhead item is a fixed number of sats per member, whatever the channel: a forced exit publishes the same 587-vB path for a 20,000-sat channel as for a 1,000,000-sat one, the renewal share and the tower are the same, and only the capital terms scale. So overhead as a share falls as 1 / channel.
- **Fees move it most:** at 20 sat/vB, a year of that market needs 284,000 (host, 5%) and 744,000 (2%); at 100 sat/vB more than 1,330,000. A spike month is not a year, but **in a sustained high-fee market small channels are not viable** unless members renew rather than straggle.
- **The levers, by how far they move the host's 2% channel at 5 sat/vB** (section 4.2): the straggler rate (0% instead of 2% per renewal: 194,000 to 122,000; 5%: 303,000), the factory's life (60 + 3 days, one renewal every two months: 128,000), own exits (0%: 162,000), I-2's stall rate (0%: 170,000; 2%: 266,000), the tree's shape (16 members as [4, 4, 3]: 178,000); for the member, its tower (its own tower: 9,000). Within the owner's R of 2 to 5, R barely helps (R = 2: 209,000); outside it, R = 10 hurts (331,000).
- **The bitcoin price** matters only for dollar-priced costs (the member's tower, the host's watcher): every sat figure is the same at $50k, $100k and $200k, so the host's smallest channel moves by at most 11% between $50k and $200k; in calm markets the member's halves each time the price doubles (its tower, priced in dollars, is most of its overhead), and at 20 and 100 sat/vB it moves far less.
- **The reserves do not fix it; pricing and renewal attendance do** (section 5). The locked reserves cost about 13 sat a month (26 with LH-1's longer life); the rest is spent on chain. A charge at each renewal (the proposed move fee, `LADDERING-DESIGN.md` 9) of 2,000 sat [A] would cover 311 sat a month 6.4 times at 5 sat/vB, but a member whose balance is at most the move fee does not renew, so a move fee also makes stragglers: it must stay small against balances, or the overhead goes into per-payment fees (D-hostecon-13).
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

- **LH-1** (#360, open) moves the host's commitment deadline to E − D_late − S_host: **161 blocks before E on signet, 151 earlier than today** [C: `LH1-STUDY.md` 3.1c, branch `lh1-study`]. It adds no fee ("the same transactions, sooner"). If E's placement absorbs the shift, the factory's life grows by at most 151 / (33 × 144) = **3.2% more capital-time** [C: `LH1-STUDY.md` 3.1]. `model.py` counts that 3.2% of the whole lock's capital cost as **host overhead** (13.3 sat a month at 16 members, R = 5, 5%): time in which the working capital cannot be sold again.
- **Forced exit** (a straggler who neither renews nor closes; the designer: the LSP "***must*** initiate the unilateral exit itself, *and* pay for the confirmation" [S 1143/26:18]): the member's path, the host's commitment and the sweep of its `to_local`. Modelled per straggler, worst case (the straggler alone pays for its whole path, shared nodes included):
  - prepaid at R: the path's fees and anchors and the commitment fee and anchor (from the lock);
  - above R: a 153-vB P2A child per transaction at the market, less the 240-sat anchor it spends [C: `TOWER-FEE.md` 1, branch `tower-fee`];
  - the sweep, about 137 vB at the market [E, from `channel.md` 6.3's C_sweep].
- **The path is not optional.** In the solo tree a straggler's channel is an output of a last tree transaction it shares with a sibling, and every output above it needs the straggler's signature. The host MUST cut deep enough to carry every member who came (`LADDERING-DESIGN.md` 7.2 item 3), so carrying the siblings publishes the straggler's whole path anyway (7.3: "the kickoffs that isolate it plus its push-out"). What the host still chooses is the last step: its commitment and sweep (48,700 sat at 100 sat/vB), or leaving the channel output to pay out at E, which loses its side of the channel and P(R) (about 100,900 at b = 0). Forcing is the cheaper below about 200 sat/vB. `model.py`'s "straggler" is the path plus the cheaper of the two. Only a whole factory left to E, with no member carried, avoids the path; that is the failure path, about 101,800 per member.
- **I-2's patience** (round 2) [C: `spec/payment.md` D-claim2-7, #361, branch `claim-build-2`]: after I-2 the member's window and the host's date are ordered with a margin, and **an honest host force-exits a member that stalls between commit and release for more than 9 blocks (15 blocks from an honest offer, 6 at the least expiry)**, where before I-2 it waited about a day (153 and 144 blocks). A stall is costed apart from a straggler: the payment's expiry is coming, so leaving the channel to E is no choice, and the host's commitment carries the payment output (+43 vB) and needs its HTLC-timeout (about 219 vB, fee 0, `CLAIM-SAFETY.md` 9) with a child at the market: 7,310 sat at 5 sat/vB and 194,470 at 100 (16 members), against a straggler's 5,565 and 153,300. How often it happens is unmeasured; the model adds **0.5% of members a month** to the 2% stragglers [A, D-hostecon-6], and section 4.2 shows 0% and 2%.

### 2.6 Towers and watchers

- **Who pays:** under #363's recommended option D, a non-host fee-paying tower publishes and bumps the member's payout from E + 1: **451 sat a payout on average, 2,683 in a spike (2024–2026)** [C: #363 4.1, D-rrec-2]. It is paid by **the member's subscription or the provider's pool** [C: `TOWER-FEE.md` 5, #348]. The holding of penalty and late-sweep blobs is free [C: #348 5.2].
- **The host's own watcher** (round 2): the host watches every member's channel for an old state from its own node. It needs no fee until it acts (a penalty pays from what it sweeps); its cost is servers, priced in dollars: **$0.01 a member-month** in the model [A, D-hostecon-9].
- **The host pays nothing** for towers, and must not run the member's only tower (#363 D-rrec-2: "the built-in tower is the member's own node and does not count while the device is off"; a host-run tower will not publish against its own host). A payout at E happens only on the failure path, so in normal operation the tower's fee is not spent at all.

### 2.7 The deferred host-funded allowance B2 (optional host overhead)

- **What:** an allowance F inside a pending small incoming payment's output on the host's commitment, spent only as fee through host-signed rungs [C: `CLAIM-FUTURE.md` 3.1, 3.3, #356, merged as a proposal; not adopted].
- **Locked:** **F ≈ 55,950 sat per covered pending payment** at the 50,000 floor (88,555 at 78,000), from the host's side of the channel, **only while the payment is pending: typically seconds**. With S = 1 slot, at most one F per channel at a time. Its capital cost is negligible; the real need is that the host's side holds F free, so it competes with the receiving room (2.1).
- **Spent:** only when the host's commitment confirms with a covered payment pending and the member claims it: 68 / 340 / 680 sat at 1 / 5 / 10 sat/vB. A member that mines, or colludes with a pool, can take **up to F + 330 = 56,280 per seat and factory**, unpriced [C: CLAIM-FUTURE 3.3, D-claimfuture-12].

### 2.8 Spare, stock and money outside the channels

- **Spare in the factory: none.** The solo tree has no spare (`terms.md` 4.2b). Spare rule 1's S_min(R) = P(R) + 546 (799 sat at 0.1 sat/vB) applies only to saved leaf-pair trees (MT-78) [C].
- **The member's opt-in host reserve** (`require_host_reserve`, OD-16 (b)): C_leaf at the member's planning rate, 2,337 sat at 10 sat/vB, off by default. It is held on the host's side of the channel: **no extra capital, but that much less receiving room** for that member [C: `channel.md` 7.2; `terms.md` 4.2a].
- **Outside the channels, the host keeps** [R, E; not tracked anywhere]:
  - an **on-chain fee float** for the day's renewal transaction and for children on forced exits above R. Its expected draw at 2% stragglers per renewal plus 0.5% I-2 stalls a month is 67 / 148 / 806 / 4,038 sat per member a month at 1 / 5 / 20 / 100 sat/vB (16 members); a float sized for a spike month is several times that;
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

| Members | f | R | Rotation share (per life) | Own exit (host's prepaid) | Forced exit | Straggler (path + the cheaper of force and E) | I-2 stall forced out (with its payment output) | Whole factory left to E: working capital lost | and overhead lost |
|---|---|---|---|---|---|---|---|---|---|
| 4 | 1 | 2 | 147 | 1,872 | 1,919 | 1,919 | 2,047 | 99,276 | 1,644 |
| 4 | 5 | 5 | 278 | 3,465 | 4,060 | 4,060 | 5,805 | 98,685 | 2,986 |
| 4 | 20 | 5 | 930 | 3,465 | 22,540 | 22,540 | 30,510 | 98,685 | 2,986 |
| 4 | 100 | 5 | 4,410 | 3,465 | 112,700 | 112,700 | 153,870 | 98,685 | 2,986 |
| 16 | 1 | 2 | 40 | 2,618 | 2,665 | 2,665 | 2,793 | 99,276 | 1,691 |
| 16 | 5 | 5 | 77 | 4,970 | 5,565 | 5,565 | 7,310 | 98,685 | 3,080 |
| 16 | 20 | 5 | 264 | 4,970 | 30,660 | 30,660 | 38,630 | 98,685 | 3,080 |
| 16 | 100 | 5 | 1,259 | 4,970 | 153,300 | 153,300 | 194,470 | 98,685 | 3,080 |
| 64 | 1 | 2 | 13 | 3,364 | 3,411 | 3,411 | 3,539 | 99,276 | 1,703 |
| 64 | 5 | 5 | 27 | 6,475 | 7,070 | 7,070 | 8,815 | 98,685 | 3,104 |
| 64 | 20 | 5 | 98 | 6,475 | 38,780 | 38,780 | 46,750 | 98,685 | 3,104 |
| 64 | 100 | 5 | 477 | 6,475 | 193,900 | 193,900 | 235,070 | 98,685 | 3,104 |

- **Rotation:** the day's combined transaction (about 165 vB plus 43 vB per departing member, 5% departing [A]) and its anchor, shared by the factory's members [C: `LADDERING-DESIGN.md` 5.3].
- **Own exit:** what the host's prepaid fees and anchors lose when a member leaves alone; above R the member pays its own bumps (`exit.md` 5.10a; 2.9).
- **Whole factory left to E:** the host's own failure; it loses the working capital (the member is paid its capacity) and the overhead. A deterrent, not an operating cost.

### 3.3 Cost of capital per member per 30 days

| Members | R | Working capital | its cost at 5% | at 10% | Overhead locked | its cost at 5% | at 10% | LH-1's longer life (overhead) at 5% | at 10% |
|---|---|---|---|---|---|---|---|---|---|
| 4 | 2 | 99,276 | 408 | 816 | 1,644 | 6.8 | 13.5 | 13.2 | 26.4 |
| 4 | 5 | 98,685 | 406 | 811 | 2,986 | 12.3 | 24.5 | 13.3 | 26.6 |
| 16 | 2 | 99,276 | 408 | 816 | 1,691 | 6.9 | 13.9 | 13.2 | 26.4 |
| 16 | 5 | 98,685 | 406 | 811 | 3,080 | 12.7 | 25.3 | 13.3 | 26.6 |
| 64 | 2 | 99,276 | 408 | 816 | 1,703 | 7.0 | 14.0 | 13.2 | 26.4 |
| 64 | 5 | 98,685 | 406 | 811 | 3,104 | 12.8 | 25.5 | 13.3 | 26.6 |

### 3.4 The host's overhead per month, by item

[A] stragglers 2% of members per renewal (one a month); I-2 stalls 0.5%, own exits 1% and departures 5% a month; watcher $0.01 a member-month.

| Members | f | R | Locked overhead's capital | LH-1's longer life | Rotation | Forced exits (incl. I-2) | Own exits | Watcher | Host overhead |
|---|---|---|---|---|---|---|---|---|---|
| 4 | 1 | 2 | 6.8 | 13.2 | 147 | 49 | 19 | 10 | 244 |
| 4 | 5 | 5 | 12.3 | 13.3 | 278 | 110 | 35 | 10 | 458 |
| 4 | 20 | 5 | 12.3 | 13.3 | 930 | 603 | 35 | 10 | 1,604 |
| 4 | 100 | 5 | 12.3 | 13.3 | 4,410 | 3,023 | 35 | 10 | 7,504 |
| 16 | 1 | 2 | 6.9 | 13.2 | 40 | 67 | 26 | 10 | 163 |
| 16 | 5 | 5 | 12.7 | 13.3 | 77 | 148 | 50 | 10 | 311 |
| 16 | 20 | 5 | 12.7 | 13.3 | 264 | 806 | 50 | 10 | 1,156 |
| 16 | 100 | 5 | 12.7 | 13.3 | 1,259 | 4,038 | 50 | 10 | 5,383 |
| 64 | 1 | 2 | 7.0 | 13.2 | 13 | 86 | 34 | 10 | 163 |
| 64 | 5 | 5 | 12.8 | 13.3 | 27 | 185 | 65 | 10 | 314 |
| 64 | 20 | 5 | 12.8 | 13.3 | 98 | 1,009 | 65 | 10 | 1,209 |
| 64 | 100 | 5 | 12.8 | 13.3 | 477 | 5,053 | 65 | 10 | 5,631 |

Forced exits and the renewal share are most of it at every fee level; the capital on the locked overhead and LH-1's longer life together are about 26 sat a month.

### 3.5 Host overhead against channel value and earnings

Earnings [A]: 1% / 4% / 10% a year on the working capital. The working capital's own cost at 5% is shown apart (it is priced into earnings).

| Members | f | BTC | Overhead / month (sat) | USD | % of channel a year | % of earnings at 1% / 4% / 10% | Working capital's cost / month at 5% (sat) | Both / month, USD |
|---|---|---|---|---|---|---|---|---|
| 4 | 1 | $50k | 254 | $0.13 | 3.05% | 312% / 78% / 31% | 408 | $0.33 |
| 4 | 1 | $100k | 244 | $0.24 | 2.93% | 299% / 75% / 30% | 408 | $0.65 |
| 4 | 1 | $200k | 239 | $0.48 | 2.87% | 293% / 73% / 29% | 408 | $1.29 |
| 4 | 5 | $50k | 468 | $0.23 | 5.62% | 577% / 144% / 58% | 406 | $0.44 |
| 4 | 5 | $100k | 458 | $0.46 | 5.50% | 565% / 141% / 56% | 406 | $0.86 |
| 4 | 5 | $200k | 453 | $0.91 | 5.44% | 558% / 140% / 56% | 406 | $1.72 |
| 4 | 20 | $50k | 1,614 | $0.81 | 19.36% | 1989% / 497% / 199% | 406 | $1.01 |
| 4 | 20 | $100k | 1,604 | $1.60 | 19.24% | 1977% / 494% / 198% | 406 | $2.01 |
| 4 | 20 | $200k | 1,599 | $3.20 | 19.18% | 1971% / 493% / 197% | 406 | $4.01 |
| 4 | 100 | $50k | 7,514 | $3.76 | 90.16% | 9263% / 2316% / 926% | 406 | $3.96 |
| 4 | 100 | $100k | 7,504 | $7.50 | 90.04% | 9251% / 2313% / 925% | 406 | $7.91 |
| 4 | 100 | $200k | 7,499 | $15.00 | 89.98% | 9245% / 2311% / 924% | 406 | $15.81 |
| 16 | 1 | $50k | 173 | $0.09 | 2.08% | 213% / 53% / 21% | 408 | $0.29 |
| 16 | 1 | $100k | 163 | $0.16 | 1.96% | 200% / 50% / 20% | 408 | $0.57 |
| 16 | 1 | $200k | 158 | $0.32 | 1.90% | 194% / 49% / 19% | 408 | $1.13 |
| 16 | 5 | $50k | 321 | $0.16 | 3.85% | 395% / 99% / 40% | 406 | $0.36 |
| 16 | 5 | $100k | 311 | $0.31 | 3.73% | 383% / 96% / 38% | 406 | $0.72 |
| 16 | 5 | $200k | 306 | $0.61 | 3.67% | 377% / 94% / 38% | 406 | $1.42 |
| 16 | 20 | $50k | 1,166 | $0.58 | 13.99% | 1437% / 359% / 144% | 406 | $0.79 |
| 16 | 20 | $100k | 1,156 | $1.16 | 13.87% | 1425% / 356% / 142% | 406 | $1.56 |
| 16 | 20 | $200k | 1,151 | $2.30 | 13.81% | 1419% / 355% / 142% | 406 | $3.11 |
| 16 | 100 | $50k | 5,393 | $2.70 | 64.71% | 6649% / 1662% / 665% | 406 | $2.90 |
| 16 | 100 | $100k | 5,383 | $5.38 | 64.59% | 6636% / 1659% / 664% | 406 | $5.79 |
| 16 | 100 | $200k | 5,378 | $10.76 | 64.53% | 6630% / 1658% / 663% | 406 | $11.57 |
| 64 | 1 | $50k | 173 | $0.09 | 2.08% | 212% / 53% / 21% | 408 | $0.29 |
| 64 | 1 | $100k | 163 | $0.16 | 1.96% | 200% / 50% / 20% | 408 | $0.57 |
| 64 | 1 | $200k | 158 | $0.32 | 1.90% | 194% / 48% / 19% | 408 | $1.13 |
| 64 | 5 | $50k | 324 | $0.16 | 3.88% | 399% / 100% / 40% | 406 | $0.36 |
| 64 | 5 | $100k | 314 | $0.31 | 3.76% | 387% / 97% / 39% | 406 | $0.72 |
| 64 | 5 | $200k | 309 | $0.62 | 3.70% | 381% / 95% / 38% | 406 | $1.43 |
| 64 | 20 | $50k | 1,219 | $0.61 | 14.62% | 1502% / 376% / 150% | 406 | $0.81 |
| 64 | 20 | $100k | 1,209 | $1.21 | 14.50% | 1490% / 373% / 149% | 406 | $1.61 |
| 64 | 20 | $200k | 1,204 | $2.41 | 14.44% | 1484% / 371% / 148% | 406 | $3.22 |
| 64 | 100 | $50k | 5,641 | $2.82 | 67.70% | 6955% / 1739% / 696% | 406 | $3.02 |
| 64 | 100 | $100k | 5,631 | $5.63 | 67.58% | 6943% / 1736% / 694% | 406 | $6.04 |
| 64 | 100 | $200k | 5,626 | $11.25 | 67.52% | 6937% / 1734% / 694% | 406 | $12.06 |

- **Earnings** [A, D-hostecon-8]: a yearly yield on the working capital of **1% (a quiet node), 4% (a busy one) or 10% (strong liquidity sales)**: routing and receiving fees and inbound liquidity sales together. No Gazpacho host has earned anything yet. The joining fee (term 64) is not counted as earnings: it is the members paying for overhead (section 5).
- **Reading the table:** above 100% the overhead is more than the earnings. At 5 sat/vB a host earning 4% spends about 96% of it on overhead; at 20 sat/vB, 356%.
- **The yearly share assumes a whole year at that market.** A spike month at 100 sat/vB costs that month's overhead (5,383 sat at 16 members), not twelve.

### 3.6 Member overhead per month

[A] tower $0.10 a month, own exits 1% a month, balance 50% of channel_sat. Backing is spent only in an attack; the coin reserve is opt-in.

| Members | f | BTC | Tower (sat) | Own exit fees, expected (sat) | Member overhead / month (sat) | USD | % of balance a month | % of balance a year | One own exit, when it happens (sat) | Backing at risk in an attack (sat) | Opt-in coin reserve's cost / month (sat) |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 4 | 1 | $50k | 200 | 1.4 | 201 | $0.10 | 0.403% | 4.83% | 137 | 25,000 | 274 |
| 4 | 1 | $100k | 100 | 1.4 | 101 | $0.10 | 0.203% | 2.43% | 137 | 25,000 | 274 |
| 4 | 1 | $200k | 50 | 1.4 | 51 | $0.10 | 0.103% | 1.23% | 137 | 25,000 | 274 |
| 4 | 5 | $50k | 200 | 6.9 | 207 | $0.10 | 0.414% | 4.96% | 685 | 25,000 | 274 |
| 4 | 5 | $100k | 100 | 6.9 | 107 | $0.11 | 0.214% | 2.56% | 685 | 25,000 | 274 |
| 4 | 5 | $200k | 50 | 6.9 | 57 | $0.11 | 0.114% | 1.36% | 685 | 25,000 | 274 |
| 4 | 20 | $50k | 200 | 190.8 | 391 | $0.20 | 0.782% | 9.38% | 19,075 | 25,000 | 274 |
| 4 | 20 | $100k | 100 | 190.8 | 291 | $0.29 | 0.582% | 6.98% | 19,075 | 25,000 | 274 |
| 4 | 20 | $200k | 50 | 190.8 | 241 | $0.48 | 0.481% | 5.78% | 19,075 | 25,000 | 274 |
| 4 | 100 | $50k | 200 | 1,092.4 | 1,292 | $0.65 | 2.585% | 31.02% | 109,235 | 25,000 | 274 |
| 4 | 100 | $100k | 100 | 1,092.4 | 1,192 | $1.19 | 2.385% | 28.62% | 109,235 | 25,000 | 274 |
| 4 | 100 | $200k | 50 | 1,092.4 | 1,142 | $2.28 | 2.285% | 27.42% | 109,235 | 25,000 | 274 |
| 16 | 1 | $50k | 200 | 1.4 | 201 | $0.10 | 0.403% | 4.83% | 137 | 25,000 | 274 |
| 16 | 1 | $100k | 100 | 1.4 | 101 | $0.10 | 0.203% | 2.43% | 137 | 25,000 | 274 |
| 16 | 1 | $200k | 50 | 1.4 | 51 | $0.10 | 0.103% | 1.23% | 137 | 25,000 | 274 |
| 16 | 5 | $50k | 200 | 6.9 | 207 | $0.10 | 0.414% | 4.96% | 685 | 25,000 | 274 |
| 16 | 5 | $100k | 100 | 6.9 | 107 | $0.11 | 0.214% | 2.56% | 685 | 25,000 | 274 |
| 16 | 5 | $200k | 50 | 6.9 | 57 | $0.11 | 0.114% | 1.36% | 685 | 25,000 | 274 |
| 16 | 20 | $50k | 200 | 256.9 | 457 | $0.23 | 0.914% | 10.97% | 25,690 | 25,000 | 274 |
| 16 | 20 | $100k | 100 | 256.9 | 357 | $0.36 | 0.714% | 8.57% | 25,690 | 25,000 | 274 |
| 16 | 20 | $200k | 50 | 256.9 | 307 | $0.61 | 0.614% | 7.37% | 25,690 | 25,000 | 274 |
| 16 | 100 | $50k | 200 | 1,483.3 | 1,683 | $0.84 | 3.367% | 40.40% | 148,330 | 25,000 | 274 |
| 16 | 100 | $100k | 100 | 1,483.3 | 1,583 | $1.58 | 3.167% | 38.00% | 148,330 | 25,000 | 274 |
| 16 | 100 | $200k | 50 | 1,483.3 | 1,533 | $3.07 | 3.067% | 36.80% | 148,330 | 25,000 | 274 |
| 64 | 1 | $50k | 200 | 1.4 | 201 | $0.10 | 0.403% | 4.83% | 137 | 25,000 | 274 |
| 64 | 1 | $100k | 100 | 1.4 | 101 | $0.10 | 0.203% | 2.43% | 137 | 25,000 | 274 |
| 64 | 1 | $200k | 50 | 1.4 | 51 | $0.10 | 0.103% | 1.23% | 137 | 25,000 | 274 |
| 64 | 5 | $50k | 200 | 6.9 | 207 | $0.10 | 0.414% | 4.96% | 685 | 25,000 | 274 |
| 64 | 5 | $100k | 100 | 6.9 | 107 | $0.11 | 0.214% | 2.56% | 685 | 25,000 | 274 |
| 64 | 5 | $200k | 50 | 6.9 | 57 | $0.11 | 0.114% | 1.36% | 685 | 25,000 | 274 |
| 64 | 20 | $50k | 200 | 323.1 | 523 | $0.26 | 1.046% | 12.55% | 32,305 | 25,000 | 274 |
| 64 | 20 | $100k | 100 | 323.1 | 423 | $0.42 | 0.846% | 10.15% | 32,305 | 25,000 | 274 |
| 64 | 20 | $200k | 50 | 323.1 | 373 | $0.75 | 0.746% | 8.95% | 32,305 | 25,000 | 274 |
| 64 | 100 | $50k | 200 | 1,874.2 | 2,074 | $1.04 | 4.149% | 49.78% | 187,425 | 25,000 | 274 |
| 64 | 100 | $100k | 100 | 1,874.2 | 1,974 | $1.97 | 3.949% | 47.38% | 187,425 | 25,000 | 274 |
| 64 | 100 | $200k | 50 | 1,874.2 | 1,924 | $3.85 | 3.849% | 46.18% | 187,425 | 25,000 | 274 |

The member's overhead is almost all its tower at 1 and 5 sat/vB, and almost all its own exit's fees at 20 and 100. Backing and the coin reserve are not in the monthly figure: backing is spent only in an attack, and the reserve is opt-in.

### 3.7 Side by side

| Host overhead | Sat | Member overhead | Sat |
|---|---|---|---|
| P(R), locked | 865 | Backing: its own balance, spent only in an attack | 0; up to 25,000 at risk |
| Tree fees + anchors, locked | 900 | Opt-in coin reserve, locked in its wallet | 0; 66,734 if chosen |
| Channel fee + anchors to R, locked | 1,315 | Tower fees a month (or its own tower) | 100 |
| Capital on those, a month at 5% | 12.7 | Own exit fees above R and its sweep, when it leaves alone | 685 |
| LH-1's earlier exit (longer life), a month | 13.3 | the same, expected a month | 6.9 |
| Rotation share, a month | 77 | LH-1 backup storage a month (bytes) | 9,900 |
| Forced exits (stragglers, I-2 stalls), a month | 148 | Waits: one pending payment at a time; tower ack | time, no sats |
| Own exits (the host's prepaid share), a month | 50 |  |  |
| Watcher, a month | 10 |  |  |
| B2 allowance (if adopted), per pending payment | 55,950 for seconds |  |  |
| **Host overhead, a month** | **311** | **Member overhead, a month** | **107** |
| **as % of channel a year** | **3.73%** | **as % of balance a year** | **2.56%** |

### 3.8 Sensitivity

| Stragglers per renewal (plus 0.5% I-2 stalls a month): host overhead / month (sat) | f = 1 | f = 5 | f = 20 | f = 100 |
|---|---|---|---|---|
| 0% | 110 | 199 | 543 | 2,317 |
| 2% | 163 | 311 | 1,156 | 5,383 |
| 5% | 243 | 478 | 2,076 | 9,982 |
| 10% | 377 | 756 | 3,609 | 17,647 |
| 25% | 776 | 1,591 | 8,208 | 40,642 |

| channel_sat | Host overhead, % of channel a year, f = 5 | f = 100 | Member overhead, % of balance a year, f = 5 | f = 100 |
|---|---|---|---|---|
| 20,000 | 18.01% | 288.94% | 12.82% | 190.00% |
| 50,000 | 7.30% | 129.03% | 5.13% | 76.00% |
| 100,000 | 3.73% | 64.59% | 2.56% | 38.00% |
| 500,000 | 0.87% | 13.04% | 0.51% | 7.60% |
| 1,000,000 | 0.51% | 6.60% | 0.26% | 3.80% |

### 3.9 Optional and outside terms

| Term | Locked | Spent | Who pays |
|---|---|---|---|
| Tower cover at E (#363 option D) | 0 | 451 sat per payout at E, average 2024-2026 | the member's subscription or the provider's pool, not the host |
| B2 allowance (#356, not adopted) | 55,950 per covered pending payment, seconds, from the host's side | up to F + 330 = 56,280 per seat and factory to a member that mines | the host |
| Coin reserve (#359 5.3, opt-in) | 66,734 in the member's wallet, unspent | only by a coin rung in an attack, at most min(coin, k_c x payment) | the member |
| Backing (#359 3, on by default) | none extra: part of the balance | only in an attack, up to min(payment, 50,000, half the balance) | the member |
| On-chain fee float for 2% stragglers and 0.5% stalls at f = 1 (16 members) | 67 per member a month, outside channels | as forced exits | the host |
| On-chain fee float for 2% stragglers and 0.5% stalls at f = 5 (16 members) | 148 per member a month, outside channels | as forced exits | the host |
| On-chain fee float for 2% stragglers and 0.5% stalls at f = 20 (16 members) | 806 per member a month, outside channels | as forced exits | the host |
| On-chain fee float for 2% stragglers and 0.5% stalls at f = 100 (16 members) | 4,038 per member a month, outside channels | as forced exits | the host |

## 4. The smallest starter channel

### 4.1 By price, fee level and size

The thresholds are overhead **a year** as a share of the channel (host) and of the member's balance (member), so they compare directly with yearly earnings (D-hostecon-7). Each figure is the smallest `channel_sat`, rounded up to 1,000, at which the share is at or under the threshold.

Host: overhead a year as a share of channel_sat. Member: overhead a year as a share of its balance. "> 1 BTC": not reached at any channel up to 1 BTC.

| Members | f | BTC | Host ≤ 1% | Host ≤ 2% | Host ≤ 5% | Member ≤ 1% | Member ≤ 2% | Member ≤ 5% |
|---|---|---|---|---|---|---|---|---|
| 4 | 1 | $50k | 344,000 | 158,000 | 60,000 | 484,000 | 242,000 | 97,000 |
| 4 | 1 | $100k | 330,000 | 151,000 | 58,000 | 244,000 | 122,000 | 49,000 |
| 4 | 1 | $200k | 322,000 | 148,000 | 57,000 | 124,000 | 62,000 | 25,000 |
| 4 | 5 | $50k | 648,000 | 297,000 | 113,000 | 497,000 | 249,000 | 100,000 |
| 4 | 5 | $100k | 634,000 | 290,000 | 111,000 | 257,000 | 129,000 | 52,000 |
| 4 | 5 | $200k | 626,000 | 287,000 | 109,000 | 137,000 | 69,000 | 28,000 |
| 4 | 20 | $50k | 2,278,000 | 1,042,000 | 397,000 | 938,000 | 469,000 | 188,000 |
| 4 | 20 | $100k | 2,264,000 | 1,036,000 | 395,000 | 698,000 | 349,000 | 140,000 |
| 4 | 20 | $200k | 2,257,000 | 1,033,000 | 393,000 | 578,000 | 289,000 | 116,000 |
| 4 | 100 | $50k | 10,674,000 | 4,883,000 | 1,859,000 | 3,102,000 | 1,551,000 | 621,000 |
| 4 | 100 | $100k | 10,659,000 | 4,877,000 | 1,856,000 | 2,862,000 | 1,431,000 | 573,000 |
| 4 | 100 | $200k | 10,652,000 | 4,874,000 | 1,855,000 | 2,742,000 | 1,371,000 | 549,000 |
| 16 | 1 | $50k | 229,000 | 105,000 | 40,000 | 484,000 | 242,000 | 97,000 |
| 16 | 1 | $100k | 215,000 | 98,000 | 38,000 | 244,000 | 122,000 | 49,000 |
| 16 | 1 | $200k | 207,000 | 95,000 | 37,000 | 124,000 | 62,000 | 25,000 |
| 16 | 5 | $50k | 438,000 | 201,000 | 77,000 | 497,000 | 249,000 | 100,000 |
| 16 | 5 | $100k | 424,000 | 194,000 | 74,000 | 257,000 | 129,000 | 52,000 |
| 16 | 5 | $200k | 417,000 | 191,000 | 73,000 | 137,000 | 69,000 | 28,000 |
| 16 | 20 | $50k | 1,641,000 | 751,000 | 286,000 | 1,097,000 | 549,000 | 220,000 |
| 16 | 20 | $100k | 1,627,000 | 744,000 | 284,000 | 857,000 | 429,000 | 172,000 |
| 16 | 20 | $200k | 1,619,000 | 741,000 | 282,000 | 737,000 | 369,000 | 148,000 |
| 16 | 100 | $50k | 7,656,000 | 3,503,000 | 1,333,000 | 4,040,000 | 2,020,000 | 808,000 |
| 16 | 100 | $100k | 7,642,000 | 3,496,000 | 1,331,000 | 3,800,000 | 1,900,000 | 760,000 |
| 16 | 100 | $200k | 7,634,000 | 3,493,000 | 1,330,000 | 3,680,000 | 1,840,000 | 736,000 |
| 64 | 1 | $50k | 228,000 | 105,000 | 40,000 | 484,000 | 242,000 | 97,000 |
| 64 | 1 | $100k | 214,000 | 98,000 | 38,000 | 244,000 | 122,000 | 49,000 |
| 64 | 1 | $200k | 207,000 | 95,000 | 36,000 | 124,000 | 62,000 | 25,000 |
| 64 | 5 | $50k | 443,000 | 203,000 | 77,000 | 497,000 | 249,000 | 100,000 |
| 64 | 5 | $100k | 428,000 | 196,000 | 75,000 | 257,000 | 129,000 | 52,000 |
| 64 | 5 | $200k | 421,000 | 193,000 | 74,000 | 137,000 | 69,000 | 28,000 |
| 64 | 20 | $50k | 1,716,000 | 785,000 | 299,000 | 1,256,000 | 628,000 | 252,000 |
| 64 | 20 | $100k | 1,702,000 | 779,000 | 297,000 | 1,016,000 | 508,000 | 204,000 |
| 64 | 20 | $200k | 1,695,000 | 776,000 | 295,000 | 896,000 | 448,000 | 180,000 |
| 64 | 100 | $50k | 8,009,000 | 3,665,000 | 1,395,000 | 4,979,000 | 2,490,000 | 996,000 |
| 64 | 100 | $100k | 7,995,000 | 3,658,000 | 1,393,000 | 4,739,000 | 2,370,000 | 948,000 |
| 64 | 100 | $200k | 7,988,000 | 3,655,000 | 1,391,000 | 4,619,000 | 2,310,000 | 924,000 |

- **At $100k and 5 sat/vB, 16 members:** the host's overhead is under 5% / 2% / 1% a year from **74,000 / 194,000 / 424,000 sat**; the member's from **52,000 / 129,000 / 257,000**. Read as locked overhead against the channel instead (a stock, not a flow), 2% needs 155,000.
- **Where small channels stop being viable, and why.** Nearly every overhead item is a fixed number of sats per member: a forced exit's 587-vB path, the renewal share, P(R), the channel's fee and anchors, the tower. Only the capital terms scale with the channel. So the share falls as 1 / channel, and below a point no plausible earnings cover it: **at 5 sat/vB a host earning 4% a year covers its overhead only from about 95,000 sat** (10%: 38,000; 1%: 426,000). **For the host of a 16- or 64-member factory in calm markets (1 to 5 sat/vB) the floor is about 36,000 to 77,000 sat at 5%, and about 95,000 to 203,000 at 2%. At 20 sat/vB it is 282,000 to 299,000 at 5% (about 395,000 at 4 members); at a sustained 100 sat/vB, about 1.33 million or more**: there a forced exit (153,300 sat) costs more than a small channel, and small channels are not viable at any plausible earnings.
- **4 members cost more per member** than 16 or 64 (the renewal transaction is shared by fewer): 290,000 against 194,000 at 2%. 64 members cost about the same as 16 (longer paths, smaller renewal share).
- **Price.** The host's smallest channel barely moves with the price (at most 11% between $50k and $200k, from its watcher); at 1 to 5 sat/vB the member's halves as the price doubles, because its tower is priced in dollars; at 20 and 100 sat/vB its own exit's fees dominate and it moves far less.
- **T1's 100,000 sits between**: 3.73% (host) and 2.56% (member) a year at 5 sat/vB; 1.96% and 2.43% at 1 sat/vB.

### 4.2 What moves it

| Lever | Host, f = 5 | Host, f = 20 | Host, f = 100 | Member, f = 5 | Member, f = 20 | Member, f = 100 |
|---|---|---|---|---|---|---|
| base: T1's shape, R by the rule | 194,000 | 744,000 | 3,496,000 | 129,000 | 429,000 | 1,900,000 |
| R fixed at 2 | 209,000 | 725,000 | 3,477,000 | 181,000 | 457,000 | 1,929,000 |
| R fixed at 10 | 331,000 | 776,000 | 3,528,000 | 129,000 | 382,000 | 1,853,000 |
| 4 members (one level) | 290,000 | 1,036,000 | 4,877,000 | 129,000 | 349,000 | 1,431,000 |
| 64 members | 196,000 | 779,000 | 3,658,000 | 129,000 | 508,000 | 2,370,000 |
| 16 members, arity 2 ([2, 2, 2, 3]) | 209,000 | 825,000 | 3,882,000 | 129,000 | 477,000 | 2,174,000 |
| 16 members, arity 4, three levels ([4, 4, 3]) | 178,000 | 663,000 | 3,110,000 | 129,000 | 380,000 | 1,627,000 |
| 16 members, one node ([16, 3]) | 202,000 | 705,000 | 3,295,000 | 129,000 | 394,000 | 1,746,000 |
| stragglers 0% | 122,000 | 345,000 | 1,500,000 | 129,000 | 429,000 | 1,900,000 |
| stragglers 5% | 303,000 | 1,343,000 | 6,490,000 | 129,000 | 429,000 | 1,900,000 |
| I-2 stalls 0% | 170,000 | 619,000 | 2,863,000 | 129,000 | 429,000 | 1,900,000 |
| I-2 stalls 2% | 266,000 | 1,122,000 | 5,395,000 | 129,000 | 429,000 | 1,900,000 |
| own exits 0% | 162,000 | 712,000 | 3,464,000 | 120,000 | 120,000 | 120,000 |
| own exits 3% | 259,000 | 809,000 | 3,561,000 | 145,000 | 1,045,000 | 5,460,000 |
| factory life 60 + 3 days (one renewal every two months) | 128,000 | 441,000 | 2,007,000 | 129,000 | 429,000 | 1,900,000 |
| the member's own tower ($0) | 194,000 | 744,000 | 3,496,000 | 9,000 | 309,000 | 1,780,000 |
| tower $0.50 a month | 194,000 | 744,000 | 3,496,000 | 609,000 | 909,000 | 2,380,000 |

- **Renewal attendance is the biggest lever.** With no stragglers the host's 2% channel falls from 194,000 to 122,000; at 5% stragglers per renewal it rises to 303,000. At 100 sat/vB stragglers decide everything (1.50 million with none, 6.49 million at 5%).
- **I-2's patience** (D-claim2-7) costs the host about a third more at 2% stalls a month (266,000) than at the assumed 0.5% (194,000). A longer grace (#361's options: up to 30 blocks, or a drop-style grace) lowers the stall rate; it is the owner's choice there.
- **The factory's life:** 60 + 3 days, one renewal every two months, halves the renewal share, the stragglers a month and LH-1's share (128,000). Longer lives raise the fee risk inside the factory (R, P(R)); not modelled here.
- **The tree's shape:** for 16 members, [4, 4, 3] (5 transactions, a 506-vB path) beats T1's [4, 3] (13 transactions, 587 vB): 178,000 against 194,000; a single 16-output node is worse at 5 sat/vB (769-vB path) but better at 20 and 100; binary trees are worse throughout. T1's shape table is a spec choice (D-hostecon-12).
- **R** barely helps and can hurt: R = 2 saves locked overhead but makes the host pay above R on every forced exit (209,000); R = 10, outside the owner's 2 to 5, locks more (331,000). Above R the host pays the market whatever R is (#363 2).
- **Exit rates:** own exits move the host a little (162,000 at 0%, 259,000 at 3%) and the member a lot at high fees.
- **The member's tower:** with its own tower the member's 2% channel falls from 129,000 to 9,000 at 5 sat/vB; a $0.50 tower raises it to 609,000. The member's overhead is a pricing question for towers more than a design question.

## 5. Do the reserves make it easy to fix? Who funds what, and what shrinks overhead

**Who funds what** (16 members, 5 sat/vB, $100k, a month unless marked):

| Item | Funded by | Locked or spent | Amount |
|---|---|---|---|
| Working capital (the usable receiving room) | host | locked; earns | 98,685 |
| P(R), tree fees and anchors, the channel's fee and anchors to R | host | locked, returned | 3,080 |
| Capital on those | host | spent | 12.7 a month |
| LH-1's longer life (on the whole lock) | host | spent | 13.3 a month |
| The renewal transaction's share | host | spent | 77 a month |
| Forced exits (stragglers, I-2 stalls) | host | spent | 148 a month |
| The prepaid share of own exits | host | spent | 50 a month |
| The watcher | host | spent | 10 a month |
| B2 allowance (if adopted) | host | locked for seconds | 55,950 per pending payment |
| Backing | member | spent only in an attack | up to 25,000 at risk |
| Coin reserve (opt-in) | member | locked in its wallet | 66,734 |
| Tower | member | spent | 100 a month |
| Its own exit's fees above R and its sweep | member | spent when it leaves alone | 685 per exit |

- **The reserves are not the problem.** What the host locks for security (3,080 sat) costs about 13 sat a month (26 with LH-1's longer life on the whole lock), under a tenth of its overhead. Making the reserves smaller (a lower R) saves a few sats of capital and costs more above R on every forced exit (4.2). **Close to nine tenths of the host's overhead is spent on chain**, mostly on members who did not renew.
- **The member's reserves cost nothing in honest operation.** Backing and the coin reserve are spent only in an attack; the coin reserve's cost is the member's own capital, and it is opt-in.
- **What fixes it is pricing and attendance.** (1) A charge the members pay. The joining fee (term 64) is taken once, from the first payment a member receives (`terms.md` 3); the repeating charge is the proposed **move fee**, taken at each renewal from the carried balance (`LADDERING-DESIGN.md` 9, `move_fee_sat`, not yet a term), and term 70 (a chain-cost joining fee) is reserved. A move fee of 2,000 sat [A] would cover 311 sat a month 6.4 times at 5 sat/vB, 1.7 times at 20, and not at 100. **But a member whose balance is at most the move fee does not renew** (`LADDERING-DESIGN.md` 9), so a large move fee makes stragglers, the biggest lever above; the overhead can also go into the per-payment fees (terms 66, 68), which no one avoids by not renewing (D-hostecon-13). (2) Renewal attendance: every straggler avoided saves its whole path; renewal reminders, an automatic renewal consent and a price that rewards renewing do more than any reserve. (3) A longer grace for I-2 stalls (#361). (4) Larger channels, or more of the channel used (sales, shared slots later in 1.0). (5) A wider tree for mid-size factories (D-hostecon-12). (6) For members, a cheap or own tower.

## 6. Is anything a roadblock?

1. **The up-front reserve: no.** 1,644 to 3,104 sat per member above the working capital, returned on every cooperative end, costing about 7 to 13 sat a month in capital (20 to 26 with LH-1's longer life). In USD it is under $7 per member locked even at $200k.
2. **The working capital: a capital question, not a design flaw.** 100,000 sat per member is about $100 at $100k. Every LSP that gives a new user inbound room locks the same, and it earns.
3. **Overhead against earnings at small channels: yes, conditionally.** At T1's 100,000 and 5 sat/vB the host's overhead is about 96% of a 4% yield. Below about 75,000 sat small channels are not viable at plausible earnings; at 20 sat/vB the line is near 300,000, and in a sustained 100 sat/vB market no small channel is (section 4).
4. **Forced exits in a spike: the real exposure.** At 100 sat/vB a straggler costs 112,700 to 193,900 sat, more than its channel; most of it is the straggler's path, which the host must publish to carry the siblings (2.5).
5. **B2, if adopted:** a 55,950-sat allowance per pending payment is half a channel's room again, and its miner-member exposure is unpriced. Not a roadblock while it stays an optional term (D-claimfuture-5).

**Verdict: the up-front commitment is not a roadblock; small channels are, unless the overhead is priced.** The host's lock is the working capital plus about 3%; what limits small channels is the overhead spent on exits and renewals, which does not shrink with the channel. A starter channel of about 195,000 sat keeps both sides under 2% a year at 5 sat/vB; T1's 100,000 works if its overhead is priced (a small move fee or per-payment fees) and members renew.

## 7. The landscape

On bitcoin today, a plain Lightning channel per user needs its own on-chain funding transaction, and both sides wait for it to reach the agreed depth before using it ([BOLT 2](https://github.com/lightning/bolts/blob/master/02-peer-protocol.md)), so every new user costs a transaction and its fee. Zero-conf and just-in-time channels ([LSPS2, bLIP-52](https://github.com/lightning/blips/blob/master/blip-0052.md)) let a user receive at once, but until the funding transaction confirms the user relies on the LSP not to double-spend it; LSPS2 leaves that choice to the client. Covenant-less Ark puts many users in one shared UTXO with no soft fork ([Optech: Ark](https://bitcoinops.org/en/topics/ark/); [Second](https://second.tech/docs/learn/intro): "doesn't require any new opcodes or changes in consensus rules"), but its virtual outputs expire ("refreshes create VTXOs with a 28-day lifetime", Second) and "renewal needs someone online before each batch expires"; "if the operator is unavailable, users cannot make new Arkade transactions until it returns" ([Arkade](https://docs.arkadeos.com/learn/concepts/expiry-and-renewal)). Timeout trees as John Law first proposed them use a covenant such as `OP_CHECKTEMPLATEVERIFY`, which needs a soft fork; the forms without consensus changes need every participant's signature instead ([Optech: timeout trees](https://bitcoinops.org/en/topics/timeout-trees/); D-hostecon-10). SuperScalar takes that signed form: a shared UTXO, the LSP's liquidity, and ordinary Lightning channels inside it, "without any blockchain consensus changes", with exit "unilateral or with cooperation of the LSP" ([the designer, Delving Bitcoin 1143](https://delvingbitcoin.org/t/superscalar-laddered-timeout-tree-structured-decker-wattenhofer-factories/1143)); a member's balance can leave without the LSP, provided the member comes online once per factory life (as an Ark user must refresh). It is **a leading** design for onboarding many users without a soft fork and without per-user on-chain channels, not the only one: covenant-less Ark shares the no-soft-fork property with a different model (expiring outputs and an online server, no channels).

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
- `D-hostecon-3 [OPTIONS] Exit rates — none measured (D-rrec-7) — options: 0%, 2%, 5%, 10%, 25% forced a month — choice: 2% stragglers per renewal and 1% own exits a month as the central case, with the sensitivity tables (3.8, 4.2) — revisit with signet counts and the first real factories.`
- `D-hostecon-4 [OPTIONS] R in the tables — owner direction 2026-12-20: default 2, terms 2 to 5; #363 proposes min(5, max(2, ⌈q90⌉)) (open) — options: fixed 2; fixed 5; the rule with q90 ≈ the market — choice: the rule, q90 taken as the row's market (an approximation); --R fixes it; 4.2 shows R = 2 and 10 — revisit when the owner sets R.`
- `D-hostecon-5 [OPTIONS] What one straggler costs the host — the designer: the LSP "must initiate the unilateral exit itself, and pay for the confirmation of those nodes, or else it risks loss of all funds" (1143/26:18); LADDERING-DESIGN 7.2 item 3: the host MUST cut deep enough to carry every member who came — options: (a) always force: path, commitment and sweep (153,300 sat at 100 sat/vB, 16 members); (b) the path, which carrying the siblings publishes anyway, plus the cheaper of the commitment and sweep or leaving the channel output to E (the host's side and P(R)); (c) the cheaper of forcing and leaving the whole subtree to E (round 1's first draft; wrong for the solo tree, since the siblings must be carried) — choice: (b); it equals (a) below about 200 sat/vB at channel_sat 100,000, and is cheaper for small channels in spikes — revisit for shared slots, or if the cut's rules change.`
- `D-hostecon-6 [OPTIONS] How often I-2's patience forces a member out — #361 D-claim2-7: an honest host force-exits a member that stalls more than 9 blocks between commit and release (15 from an honest offer; about a day before I-2); no stall times are measured — options: 0%, 0.5%, 2% of members a month — choice: 0.5% as the central case, 0% and 2% in 4.2, each stall costed as a forced exit with its payment output and HTLC-timeout, not as a straggler (leaving it to E is no choice before the payment's expiry) — revisit with signet's measured stall times and #361's choice of grace.`
- `D-hostecon-7 [OPTIONS] What "overhead under 1% / 2% / 5%" is measured against — the owner's brief names the thresholds, not the basis — options: (a) overhead a year as a share of channel_sat (host) and of the balance (member); (b) the same a month (twelve times looser); (c) the locked overhead as a share of channel_sat (a stock: 155,000 at 2%); (d) overhead against earnings — choice: (a), since it compares directly with yearly earnings and with a member's yearly cost; (c) and (d) are given beside it (4.1, 3.5) — revisit with the owner.`
- `D-hostecon-8 [OPTIONS] The host's earnings — no Gazpacho host has earned anything; routing and liquidity-sale yields vary widely — options: a single yield; a range — choice: 1% / 4% / 10% a year on the working capital, the joining fee left out of earnings (it is the members paying for overhead) — revisit with signet and the first real hosts.`
- `D-hostecon-9 [OPTIONS] Dollar-priced and member assumptions — no tower price and no host server cost is set anywhere — options: price them in sat; price them in dollars; leave them out — choice: in dollars, since servers are bought in dollars: the host's watcher $0.01 a member-month, the member's tower $0.10 a month ($0 and $0.50 in 4.2), the member's average balance half of channel_sat, 300 updates a month for LH-1's bytes — revisit when towers are priced (#348 D-towerfee-18).`
- `D-hostecon-10 [UNCLEAR] Timeout trees and soft forks in the landscape — the brief says timeout trees need a soft fork; the sources say John Law first proposed them with a covenant (OP_CHECKTEMPLATEVERIFY), and that forms without consensus changes need every participant's signature, which is what SuperScalar uses (Optech's timeout-trees topic; the designer's 1143) — options: write "need a soft fork"; write "as first proposed, need a covenant soft fork; the signed form does not" — choice: the second, which the sources support — revisit if the owner meant CTV-based trees only.`
- `D-hostecon-11 [OPTIONS] The smallest sensible starter channel — at $100k, 5 sat/vB, 16 members: both sides under 2% a year from about 195,000 sat (host 194,000, member 129,000), under 5% from about 74,000; T1's channel_sat is 100,000 (3.73% host, 2.56% member) — options: (a) keep 100,000 and price the overhead (a small move fee or per-payment fees, D-hostecon-13); (b) raise the default toward 190,000 to 200,000; (c) a fee-adaptive default (larger in high-fee markets) — choice: none changed here; recommendation (a) for the first milestone, since the fee terms already exist and the working capital per member is the host's main cost, with (c) studied for 1.0 — revisit with measured exit rates and the owner.`
- `D-hostecon-12 [OPTIONS] T1's shape for mid-size factories — for 16 members [4, 3] gives 13 transactions and a 587-vB path; [4, 4, 3] gives 5 and 506 vB, and lowers the host's 2% channel from 194,000 to 178,000 at 5 sat/vB — options: keep T1's table; review it in a SAFE terms.md pass (signing rounds, nonce messages and the cut also change) — choice: keep; named for a SAFE pass — revisit with big-factory work.`
- `D-hostecon-13 [OPTIONS] How the members pay for overhead — the joining fee (term 64) is taken once, from the first payment received; the repeating charge is the proposed move fee (LADDERING-DESIGN 9, not yet a term), and a member whose balance is at most the move fee does not renew, so a large move fee makes stragglers, the biggest overhead lever; term 70 is reserved — options: (a) a move fee sized to the overhead (about 300 sat a month at 5 sat/vB, 16 members); (b) the per-payment fees (terms 66, 68), which renewing does not change; (c) a joining fee only; (d) a mix — choice: none set here; the tables use no fee at all, and section 5 illustrates a 2,000-sat move fee [A] — revisit when the move fee becomes a term.`

## 11. Reproducing

- `python3 -I tools/hostecon/model.py` prints every table in sections 3, 4 and 5 (headings A to L). `--one N F BTC` prints one factory (`--one 16 5 100000` gives section 0 and the headline of 4.1). `--channel`, `--R`, `--straggle`, `--ownexit` change the inputs. `--check` runs the self-checks (SOLO-A, SOLO-RT, P(R), path sizes, working capital plus overhead equals the lock, and the shares falling as the channel grows).
- No network, no data files, standard library only.
