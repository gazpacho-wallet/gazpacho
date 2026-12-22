# Host economics: what an LSP commits per member

Study, 2026-12-22, job `hostecon`. **FAST lane, documents and a read-only model script** (`tools/hostecon/model.py`). It changes no rule, no spec text and no code; where it finds a gap in a rule it names it for a SAFE pass. Built on tentative owner decisions (2026-12-07), on the owner's direction of 2026-12-20 (R a factory term, default 2, within 2 to 5) and on #363's proposed rule for R, which is open; to be compared with the owner's final answers.

**The owner's question (2026-12-21):** "what reserves does the LSP have to commit up front per user, is that a roadblock, what is viable at different bitcoin prices and fee levels, how much are LSPs tying up outside channels (overhead), and do we track this?"

## 0. The answer in brief

For the standard factory (the solo tree, `channel_sat` 100,000, T1's shapes), at **BTC = $100,000 and a market of 5 sat/vB (R = 5), 16 members** [R, `model.py --one 16 5 100000`]:

| Per member | Sat | USD | Kind |
|---|---|---|---|
| Receiving room (the host's side of the member's channel at open) | 100,000 | $100.00 | locked, returned |
| Payout reserve P(R) | 865 | $0.86 | locked, returned |
| Prepaid tree fees and anchors (share) | 900 | $0.90 | locked, returned |
| **Locked in all** | **101,765** | **$101.77** | 1.73% above the channel itself |
| Cost of that capital, one 33-day life, at 5% / 10% a year | 460 / 920 | $0.46 / $0.92 | spent |
| The day's renewal transaction (share, once a life) | 77 | $0.08 | spent |
| One straggler forced out (worst case, its whole path) | 5,565 | $5.57 | spent, per event |
| One member leaving alone on chain (the host's prepaid share) | 4,970 | $4.97 | spent, per event |
| **Break-even charge, per member per month**, 2% forced and 1% own exits a month [A] | **670 at 5%; 1,101 at 10%** | **$0.67; $1.10** | |

- **Is the up-front reserve a roadblock? No.** What a host commits per member is, almost entirely, the member's receiving room: 98.3% of the lock. The overhead the factory adds on top (P(R), tree fees, anchors) is 0.9% to 1.8% of it at R = 2 to 5, all of it returned when the factory ends cooperatively, and its capital cost is 4 to 7 sat a month. A 16-member factory locks 1.63 million sat ($1,628); 1,000 members lock about 1.02 BTC.
- **What can be a roadblock is scale and spikes, not the overhead.** Capital grows with `channel_sat` × members: a host of 10,000 members at 100,000 sat needs about 10.2 BTC in factories. And a straggler forced out at 100 sat/vB costs more than its channel (112,700 to 193,900 sat). Most of that is its tree path, which the host must publish anyway to carry the straggler's siblings at renewal, so leaving the straggler to E saves nothing below about 200 sat/vB. At 100 sat/vB the break-even rises to about 4,800 sat ($4.81) a month at 2% stragglers, 9,400 at 5% (section 4).
- **The biggest lever** is `channel_sat` (the receiving room each member is given), then how many members renew rather than being forced out. R moves the lock by under 1%.
- **Do we track it? No.** Nothing in the code reports host capital, prepaid fees or forced-exit spend; no document counts them together; exit rates are unmeasured; and two counts of "what R locks" disagree (section 6). This document and `tools/hostecon/model.py` are proposed as the place.

Tags as in this folder's README: [C] code or spec, [S] the designer, [R] our arithmetic, [A] an assumption, [E] an estimate, [M] measured.

---

## 1. The factory being costed

- **The solo tree** (`spec/terms.md` 4.2b; `SOLO-TREE.md` 0): every new design-2 factory. Each member's channel is an output of the last tree transaction; there is no leaf kickoff, no leaf transaction and **no spare** [C].
- **Every channel output is exactly c = `channel_sat` + P(R)**, and the tree is sized bottom-up: R_S(node with k outputs) = Σ R_S(children) + fee(k) + 240, fee(k) = ⌈R × (81 + 43k)⌉; the funding is R_S(root) [C: `terms.md` 4.2b]. **The funding is the host's own coins** (`safety-rule.md` C11) [C].
- **The member starts at zero**: "Commitment 0 pays everything to the host" [C: `channel.md` 8.4]. So the whole channel is the host's at open: the member's receiving room is host capital.
- **Shapes** (T1's table and the solo-leaf illustrations, as `tools/spec-vectors.py` `so_t1_shape`): [3] up to 4 members (3 tree transactions, a member's path 334 vB); [4, 3] up to 23 (16 members: 13 transactions, deepest path 587 vB); [4, 4, 3] up to 64 (53 transactions, 840 vB) [R; the funding at R = 0.1 matches SOLO-A: 401,783 / 1,607,398 / 6,429,858, checked in `model.py --check`].
- **R** is the host's prepaid rate (term 32). The tables use #363's proposed rule, min(5, max(2, ⌈q90⌉)), with q90 taken as the market of the row [A]: R = 2 at 1 sat/vB, 5 at 5, 20 and 100. `--R` fixes it.
- **Life**: 30 active + 3 dying days, E 33 days after the start [S 1242/1:868-870, as #363]. A ladder renews each member into the next factory in the same transaction (`LADDERING-DESIGN.md` 5.3), so a member's capital is locked continuously, one factory at a time.

## 2. Every host-side commitment, with its source

### 2.1 The channel liquidity: the member's receiving room

- **What:** the host's side of each member's channel, `channel_sat` = 100,000 sat in T1 [C: `terms.md` term 30, T1]. The member's capacity is `channel_sat` (`terms.md` 4.2b; `channel.md` 7.2).
- **Locked or spent:** locked for the factory's life. It is not lost when the member receives: each sat the member receives inside the factory is a sat the host was paid on its own public channels, so the host's capital moves, it is not spent. At a cooperative end (renewal, move, close) the host's side comes back; the member's balance is the member's.
- **On the failure path** (the host neither renews nor forces before E): the channel payout pays the member its capacity, not its balance, so the host loses its side, `channel_sat` − b [C: `exit.md` 3.1a; the late-host penalty G, #363 1.3]. This is the deterrent, not an operating cost.
- **Trimmed by the commitment floor** [C: `channel.md` 7.1, L10]. The host's side must always hold max(P, 330) + the commitment fee + the anchor + 330 per payment. With c = `channel_sat` + P(R), the member's real room is `channel_sat` less the commitment fee and the 330-sat member anchor: **724 sat less at R = 2, 1,315 at R = 5** (the member's commitment, 197 vB with no payment, `channel.md` 6.4), and more when `commit_feerate` is above R (CN-15), so these are minimums. No extra host capital, but the room is smaller than `channel_sat`; see D-hostecon-2.

### 2.2 Prepaid tree fees and anchors

- **What:** every tree transaction's fee at R and its 240-sat P2A, from the funding: "tree node fees are default-paid by the LSP" [S 1143/13:11, as `CLAIM-SAFETY.md` 8 cites it; C: `exit.md` 5.9 writer rule 2].
- **Per member** (share of the whole tree): 430 / 806 sat at R = 2 / 5 for 4 members, 477 / 900 for 16, 489 / 924 for 64 [R]. Anchors are 180 to 212 of it at any R.
- **Locked:** "recovered if the LSP reaps the UTXO without publishing the entire tree" [S 1143/13:11]. **Spent** when a path is published: a forced exit or a member leaving alone burns its path (334 / 587 / 840 vB at 4 / 16 / 64 members, plus 240 per transaction). CLAIM-SAFETY's figures (625 vB for the old leaf-pair T1-4, 334 vB solo; 3,125 and 1,670 sat at R = 5) are for the same thing [C: `CLAIM-SAFETY.md` 1.5].
- **At E, untouched:** the payouts' fees come out of this surplus, and the rest goes to the members (`exit.md` 5.9 (c)): spent, on the failure path only.

### 2.3 The payout reserve P(R) and its anchor

- **What:** P(R) = ⌈125R⌉ + 240 on every channel output, so the channel payout pays the member its full capacity [C: `exit.md` 5.9]: **490 sat at R = 2, 865 at R = 5**, per member, at every factory size.
- **Locked;** spent only when the channel payout is published at E (the failure path).
- **#363's per-member "locked" figure (1,274 / 3,185 / 6,370 / 12,740 sat at R = 2 / 5 / 10 / 20) counts something else**: every prepaid byte a member might use, 637 vB × R = the tree share (501/4) + the distribution (253/4) + the tree payouts (334/4) + the commitment (240) + the channel payout (125), at T1-4 [C: #363 2, branch `r-reconcile`]. Three of those terms are not extra capital: the distribution and tree payouts are paid at E from the unpublished tree's surplus (2.2), and the commitment fee is inside the channel output (2.4). It also leaves out the anchors (180 sat per member here). **The host's real extra capital is funding / n − `channel_sat`: 920 sat at R = 2 and 1,671 at R = 5 for T1-4** (1,274 and 3,185 in #363's count). Both are right for what they count; see D-hostecon-1.

### 2.4 The commitment fees and anchors on channel transactions

- **What:** "The host pre-pays every fee and every anchor of the channel's pre-signed transactions, up to the rate R" [C: `channel.md` 0, 6.1]: the commitment fee at `commit_feerate` ≥ R (CN-15), the host's 240-sat P2A on its own commitment, the 330-sat member-keyed anchor on the member's, and 330 sat for each payment output's HTLC-transaction anchor [C: `channel.md` 4.5, 4.7, 6.1].
- **Where it sits:** on the host's side of the channel output, not in the funding. So it is **not extra capital: it trims the receiving room** (2.1), by at least 724 / 1,315 sat at R = 2 / 5 with no payment pending, 330 more per pending payment.
- **Spent** only when a commitment is published: about 197 vB × R plus one anchor (the host's commitment is about 30 vB smaller, `exit.md` 5.10a; #363 counts 240 vB). A penalty pays from what it sweeps.

### 2.5 LH-1: an earlier deadline (time) and the forced-exit cost

- **LH-1** (#360, open) moves the host's commitment deadline to E − D_late − S_host: **161 blocks before E on signet, 151 earlier than today** [C: `LH1-STUDY.md` 3.1c, branch `lh1-study`]. It adds no fee ("the same transactions, sooner"). If E's placement absorbs the shift, the factory's life grows by at most 151 / (33 × 144) = **3.2% more capital-time** [C: `LH1-STUDY.md` 3.1]. `model.py` adds that 3.2% to every capital cost.
- **Forced exit** (a straggler who neither renews nor closes; the designer: the LSP "***must*** initiate the unilateral exit itself, *and* pay for the confirmation" [S 1143/26:18]): the member's path, the host's commitment and the sweep of its `to_local`. Modelled per straggler, worst case (the straggler alone pays for its whole path, shared nodes included):
  - prepaid at R: the path's fees and anchors and the commitment fee and anchor (from the lock);
  - above R: a 153-vB P2A child per transaction at the market, less the 240-sat anchor it spends [C: `TOWER-FEE.md` 1, branch `tower-fee`];
  - the sweep, about 137 vB at the market [E, from `channel.md` 6.3's C_sweep].
- **The path is not optional.** In the solo tree a straggler's channel is an output of a last tree transaction it shares with a sibling, and every output above it needs the straggler's signature. The host MUST cut deep enough to carry every member who came (`LADDERING-DESIGN.md` 7.2 item 3), so carrying the siblings publishes the straggler's whole path anyway (7.3: "the kickoffs that isolate it plus its push-out"). What the host still chooses is the last step: its commitment and sweep (48,700 sat at 100 sat/vB), or leaving the channel output to pay out at E, which loses its side of the channel and P(R) (about 100,900 at b = 0). Forcing is the cheaper below about 200 sat/vB. `model.py`'s "straggler" is the path plus the cheaper of the two. Only a whole factory left to E, with no member carried, avoids the path; that is the failure path, about 101,800 per member.

### 2.6 Towers

- **Who pays:** under #363's recommended option D, a non-host fee-paying tower publishes and bumps the member's payout from E + 1: **451 sat a payout on average, 2,683 in a spike (2024–2026)** [C: #363 4.1, D-rrec-2]. It is paid by **the member's subscription or the provider's pool** [C: `TOWER-FEE.md` 5, #348]. The holding of penalty and late-sweep blobs is free [C: #348 5.2].
- **The host pays nothing** for towers, and must not run the member's only tower (#363 D-rrec-2: "the built-in tower is the member's own node and does not count while the device is off"; a host-run tower will not publish against its own host). A payout at E happens only on the failure path, so in normal operation the tower's fee is not spent at all.

### 2.7 The deferred host-funded allowance B2 (optional)

- **What:** an allowance F inside a pending small incoming payment's output on the host's commitment, spent only as fee through host-signed rungs [C: `CLAIM-FUTURE.md` 3.1, 3.3, #356, merged as a proposal; not adopted].
- **Locked:** **F ≈ 55,950 sat per covered pending payment** at the 50,000 floor (88,555 at 78,000), from the host's side of the channel, **only while the payment is pending: typically seconds**. With S = 1 slot, at most one F per channel at a time. Its capital cost is negligible; the real need is that the host's side holds F free, so it competes with the receiving room (2.1).
- **Spent:** only when the host's commitment confirms with a covered payment pending and the member claims it: 68 / 340 / 680 sat at 1 / 5 / 10 sat/vB. A member that mines, or colludes with a pool, can take **up to F + 330 = 56,280 per seat and factory**, unpriced [C: CLAIM-FUTURE 3.3, D-claimfuture-12].

### 2.8 Spare, stock and money outside the channels

- **Spare in the factory: none.** The solo tree has no spare (`terms.md` 4.2b). Spare rule 1's S_min(R) = P(R) + 546 (799 sat at 0.1 sat/vB) applies only to saved leaf-pair trees (MT-78) [C].
- **The member's opt-in host reserve** (`require_host_reserve`, OD-16 (b)): C_leaf at the member's planning rate, 2,337 sat at 10 sat/vB, off by default. It is held on the host's side of the channel: **no extra capital, but that much less receiving room** for that member [C: `channel.md` 7.2; `terms.md` 4.2a].
- **Outside the channels, the host keeps** [R, E; not tracked anywhere]:
  - an **on-chain fee float** for the day's renewal transaction and for children on forced exits above R. Its expected draw at 2% stragglers is 53 / 111 / 613 / 3,066 sat per member a month at 1 / 5 / 20 / 100 sat/vB (16 members); a float sized for a spike month is several times that;
  - nothing extra for the **next rung's funding**: the combined transaction funds it from the dying rung's output, and a partial cut from the closable outputs (`LADDERING-DESIGN.md` 5.3, 7.2); but the absent members' uncut outputs stay locked until they are forced out or paid at E;
  - **public-network channels** to route members' payments in and out. A member receiving 50,000 sat inside the factory needs 50,000 of the host's inbound room on its public channels. This is ordinary LSP liquidity, not modelled here.

## 3. Tables

All from `python3 -I tools/hostecon/model.py`; T1's `channel_sat` 100,000; sat per member unless marked. R by #363's rule at each market (section 1). The USD figures scale linearly with the price; sat figures do not depend on it.

### 3.1 What the host commits per member

| Members | R | Tree tx | Path vB | Receiving room | P(R) | Tree fees+anchors | Locked total | Overhead | Overhead % | Room trimmed by commitment floor |
|---|---|---|---|---|---|---|---|---|---|---|
| 4 | 2 | 3 | 334 | 100,000 | 490 | 430 | 100,920 | 920 | 0.91% | 724 |
| 4 | 5 | 3 | 334 | 100,000 | 865 | 806 | 101,671 | 1,671 | 1.64% | 1,315 |
| 16 | 2 | 13 | 587 | 100,000 | 490 | 477 | 100,967 | 967 | 0.96% | 724 |
| 16 | 5 | 13 | 587 | 100,000 | 865 | 900 | 101,765 | 1,765 | 1.73% | 1,315 |
| 64 | 2 | 53 | 840 | 100,000 | 490 | 489 | 100,979 | 979 | 0.97% | 724 |
| 64 | 5 | 53 | 840 | 100,000 | 865 | 924 | 101,789 | 1,789 | 1.76% | 1,315 |

Per factory: 403,682 / 406,685 sat (4 members, R = 2 / 5), 1,615,474 / 1,628,245 (16), 6,462,642 / 6,514,485 (64). In USD at $50k / $100k / $200k, a member's lock at R = 5 is about $51 / $102 / $204, of which the overhead is $0.88 / $1.77 / $3.53.

### 3.2 What the host spends per event, at market f

| Members | f | R | Rotation share (per life) | Own exit (host's prepaid) | Forced exit | Straggler (path + the cheaper of force and E) | Whole factory left to E (b = 0) |
|---|---|---|---|---|---|---|---|
| 4 | 1 | 2 | 147 | 1,872 | 1,919 | 1,919 | 100,920 |
| 4 | 5 | 5 | 278 | 3,465 | 4,060 | 4,060 | 101,671 |
| 4 | 20 | 5 | 930 | 3,465 | 22,540 | 22,540 | 101,671 |
| 4 | 100 | 5 | 4,410 | 3,465 | 112,700 | 112,700 | 101,671 |
| 16 | 1 | 2 | 40 | 2,618 | 2,665 | 2,665 | 100,967 |
| 16 | 5 | 5 | 77 | 4,970 | 5,565 | 5,565 | 101,765 |
| 16 | 20 | 5 | 264 | 4,970 | 30,660 | 30,660 | 101,765 |
| 16 | 100 | 5 | 1,259 | 4,970 | 153,300 | 153,300 | 101,765 |
| 64 | 1 | 2 | 13 | 3,364 | 3,411 | 3,411 | 100,979 |
| 64 | 5 | 5 | 27 | 6,475 | 7,070 | 7,070 | 101,789 |
| 64 | 20 | 5 | 98 | 6,475 | 38,780 | 38,780 | 101,789 |
| 64 | 100 | 5 | 477 | 6,475 | 193,900 | 193,900 | 101,789 |

- **Rotation:** the day's combined transaction (about 165 vB plus 43 vB per departing member, 5% departing [A]) and its anchor, shared by the factory's members [C: `LADDERING-DESIGN.md` 5.3].
- **Own exit:** what the host's prepaid fees and anchors lose when a member leaves alone; above R the member pays its own bumps (`exit.md` 5.10a).
- **Deeper trees cost more per exit, less per renewal.** At 64 members a forced exit's path is 840 vB against 334 at 4.

### 3.3 Cost of capital per member

| Members | R | Locked | 33 d at 5% | 33 d at 10% | 30 d at 5% | 30 d at 10% | 30 d at 5%, USD 50k/100k/200k | of it, overhead only at 5% (sat) |
|---|---|---|---|---|---|---|---|---|
| 4 | 2 | 100,920 | 456 | 912 | 415 | 829 | $0.21 / $0.41 / $0.83 | 3.8 |
| 4 | 5 | 101,671 | 460 | 919 | 418 | 836 | $0.21 / $0.42 / $0.84 | 6.9 |
| 16 | 2 | 100,967 | 456 | 913 | 415 | 830 | $0.21 / $0.41 / $0.83 | 4.0 |
| 16 | 5 | 101,765 | 460 | 920 | 418 | 836 | $0.21 / $0.42 / $0.84 | 7.3 |
| 64 | 2 | 100,979 | 456 | 913 | 415 | 830 | $0.21 / $0.41 / $0.83 | 4.0 |
| 64 | 5 | 101,789 | 460 | 920 | 418 | 837 | $0.21 / $0.42 / $0.84 | 7.4 |

(Without LH-1's 3.2%; the break-even tables include it.)

### 3.4 Break-even charge per member per month

Assumptions [A]: forced exits 2% and own exits 1% of members a month, departures 5%, LH-1's longer life included, no routing income, no tower or B2 cost (sections 2.6, 2.7).

| Members | f | R | at 5% | at 10% | at 5%, USD | at 10%, USD | overhead only (room's capital left out) at 5% |
|---|---|---|---|---|---|---|---|
| 4 | 1 | 2 | 632 | 1,060 | $0.32 / $0.63 / $1.26 | $0.53 / $1.06 / $2.12 | 208 |
| 4 | 5 | 5 | 824 | 1,256 | $0.41 / $0.82 / $1.65 | $0.63 / $1.26 / $2.51 | 400 |
| 4 | 20 | 5 | 1,847 | 2,278 | $0.92 / $1.85 / $3.69 | $1.14 / $2.28 / $4.56 | 1,423 |
| 4 | 100 | 5 | 7,130 | 7,561 | $3.56 / $7.13 / $14.26 | $3.78 / $7.56 / $15.12 | 6,706 |
| 16 | 1 | 2 | 547 | 976 | $0.27 / $0.55 / $1.09 | $0.49 / $0.98 / $1.95 | 123 |
| 16 | 5 | 5 | 670 | 1,101 | $0.33 / $0.67 / $1.34 | $0.55 / $1.10 / $2.20 | 246 |
| 16 | 20 | 5 | 1,358 | 1,790 | $0.68 / $1.36 / $2.72 | $0.89 / $1.79 / $3.58 | 934 |
| 16 | 100 | 5 | 4,806 | 5,237 | $2.40 / $4.81 / $9.61 | $2.62 / $5.24 / $10.47 | 4,382 |
| 64 | 1 | 2 | 543 | 971 | $0.27 / $0.54 / $1.09 | $0.49 / $0.97 / $1.94 | 119 |
| 64 | 5 | 5 | 665 | 1,097 | $0.33 / $0.67 / $1.33 | $0.55 / $1.10 / $2.19 | 241 |
| 64 | 20 | 5 | 1,370 | 1,802 | $0.69 / $1.37 / $2.74 | $0.90 / $1.80 / $3.60 | 946 |
| 64 | 100 | 5 | 4,852 | 5,283 | $2.43 / $4.85 / $9.70 | $2.64 / $5.28 / $10.57 | 4,428 |

USD columns: $50k / $100k / $200k. The last column leaves out the receiving room's capital, which an LSP prices anyway as the inbound liquidity it sells; what is left is the factory's own cost.

### 3.5 Sensitivity (16 members, 5% a year)

| Forced exits a month | f = 1 | f = 5 | f = 20 | f = 100 |
|---|---|---|---|---|
| 0% | 494 | 558 | 745 | 1,740 |
| 2% | 547 | 670 | 1,358 | 4,806 |
| 5% | 627 | 837 | 2,278 | 9,405 |
| 10% | 761 | 1,115 | 3,811 | 17,070 |
| 25% | 1,160 | 1,950 | 8,410 | 40,065 |

| channel_sat | f = 5, 2% forced | f = 100, 2% forced |
|---|---|---|
| 20,000 | 330 | 3,910 |
| 50,000 | 458 | 4,594 |
| 100,000 | 670 | 4,806 |
| 500,000 | 2,366 | 6,502 |
| 1,000,000 | 4,486 | 8,622 |

### 3.6 Optional and outside terms

| Term | Locked | Spent | Who pays |
|---|---|---|---|
| Tower cover at E (#363 option D) | 0 | 451 sat per payout at E, average 2024-2026 | the member's subscription or the provider's pool, not the host |
| B2 allowance (#356, not adopted) | 55,950 per covered pending payment, seconds, from the host's side | up to F + 330 = 56,280 per seat and factory to a member that mines | the host |
| On-chain fee float to force 2% of members at f = 1 (16 members) | 53 per member, outside channels | as forced exits | the host |
| On-chain fee float to force 2% of members at f = 5 (16 members) | 111 per member, outside channels | as forced exits | the host |
| On-chain fee float to force 2% of members at f = 20 (16 members) | 613 per member, outside channels | as forced exits | the host |
| On-chain fee float to force 2% of members at f = 100 (16 members) | 3,066 per member, outside channels | as forced exits | the host |

## 4. Is anything a roadblock?

1. **The up-front overhead: no.** 920 to 1,789 sat per member above the channel, returned on every cooperative end, costing 4 to 7 sat a month in capital. It does not depend on the bitcoin price in sat, and at $200k it is still under $4 per member locked.
2. **The receiving room: a capital question, not a design flaw.** 100,000 sat per member is about $100 at $100k. Every LSP that gives a new user inbound room locks the same; the factory adds under 2%. A host's growth is bounded by its capital: about 1.02 BTC per 1,000 members. Without sales or shared slots (MT-79), the room cannot be resold while a member does not use it.
3. **Forced exits in a spike: the real exposure.** At 20 sat/vB a straggler costs 22,540 to 38,780 sat; at 100 sat/vB 112,700 to 193,900, more than its channel. Most of it is the straggler's tree path (64,000 to 145,200 at 100 sat/vB), which the host must publish to carry the straggler's siblings at renewal, so it cannot be avoided by leaving the straggler to E (2.5). That is the design working (the host bears exits, [S 1143/26:9]), and it is what a host must price. **Conditional roadblock:** a sustained market near 100 sat/vB with 5% to 10% of members failing to renew pushes break-even to about $9 to $17 a month at $100k (16 members, section 3.5).
4. **B2, if adopted:** a 55,950-sat allowance per channel is half a channel's room again whenever a small payment is pending, and its miner-member exposure is unpriced. Not a roadblock while it stays an optional term (D-claimfuture-5).
5. **Deep trees:** 64-member factories cost more per exit (840 vB paths) but less per renewal, and lock the same per member. Not a roadblock.

**Verdict: not a roadblock.** The host's up-front commitment is the receiving room it sells plus under 2%; the risk to price is stragglers in fee spikes.

## 5. What a host must charge to break even

- **Assumptions** [A]: capital at 5% or 10% a year, locked continuously; a ladder renews monthly; forced exits 2% and own exits 1% of members a month; departures 5% (outputs in the renewal transaction); worst-case path per straggler, then the cheaper of its commitment and sweep or leaving its channel output to E (2.5); no routing income; towers paid by members; B2 not offered; no public-channel liquidity cost; no operating costs (servers, staff).
- **At 5 sat/vB and 16 members: 670 sat ($0.67 at $100k) a month at 5%; 1,101 ($1.10) at 10%.** Of the 670, 424 is the receiving room's capital; the factory's own cost is 246 sat ($0.25).
- **Range across the grid (4 to 64 members, 1 to 100 sat/vB):** 543 to 7,130 sat a month at 5%, 971 to 7,561 at 10%; $0.27 to $15.12 across the three prices.
- **Where the money can come from** (terms today): the flat joining fee (term 64, T1 allows 0 to 2,000 sat), the per-payment base and proportional fees (terms 66, 68), and the reserved chain-cost joining fee (term 70, open) [C: `terms.md` 3]. A 2,000-sat joining fee per 30-day factory covers the calm-market break-even with room to spare; it does not cover a spike month with 2% stragglers at 100 sat/vB at 4 members (7,130). There is no monthly fee term; renewal is when a host can charge again.

## 6. The biggest lever, and what is not tracked

**The biggest lever: `channel_sat`.** It is 98% of the lock and the capital cost scales with it one for one (section 3.5: 330 sat a month at 20,000 sat channels, 4,486 at 1,000,000). Next: **renewal attendance**, which sets the straggler rate (section 3.5: 2% to 10% stragglers multiplies the spike break-even by about three and a half). Then the fee level, which the host does not control but which R barely changes: R = 2 against 5 moves the lock by 0.8% and the forced exit by a few hundred sat in calm markets, since above R the host pays the market whatever R is (#363 2).

**Not tracked anywhere today** [C: searched `spec/`, `docs/`, `tools/`, `program/`, `core/` on main and the open branches named above]:
1. **The host's capital per factory and in total.** The host node keeps the funding amount per factory (`program/sweep.c` reads it) but no API, log or journal summary reports locked capital, prepaid overhead or returned amounts.
2. **What the host spends:** forced exits, children above R, the renewal transaction's fee, burnt anchors. No ledger on the host side (`tools/chain-ledger.py` is the member's coin ledger).
3. **Exit rates.** How many members renew, are forced, leave alone or fail at E: unmeasured (#363 D-rrec-7: "exit rates unknown"). Every break-even figure here rests on an assumed 2% and 1%.
4. **Two counts of what R locks** (#363's 637 vB × R against funding / n − `channel_sat`), not reconciled anywhere until this note (D-hostecon-1).
5. **The receiving room's trim** by the commitment floor (`channel.md` 7.1): shown nowhere to the member or the host (D-hostecon-2).
6. **Money outside the channels:** the fee float, public-channel liquidity, the next rung's coins on a partial cut.
7. **The B2 exposure** and tower pool sizing are in their own studies, not in a host budget.
8. **The price:** term 70 (chain-cost joining fee) is reserved and open; no study sets a joining fee against cost.
9. **The renewal after an exit.** Once a straggler's path is on chain, its siblings' outputs are confirmed transaction outputs, and the next renewal spends them as extra inputs of a partial combined transaction (`LADDERING-DESIGN.md` 7.2). Its extra size and fee are not in this model.

## 7. Where to track it (recommendation)

- **Docs:** this file as the host-economics section, linked from this folder's README (done in this change); `spec/host-node.md` to gain a short "host capital and spend" section once the reports below exist; `R-RECONCILE.md` and `CLAIM-SAFETY.md` to cite section 2.3 for the capital count.
- **Model:** `tools/hostecon/model.py`, kept in step with the spec formulas (it reuses `tools/spec-vectors.py`'s shape and sizing logic and checks itself against SOLO-A and SOLO-RT; CTest `hostecon_model` runs the checks and confirms that this document's tables are the model's output).
- **Product (blanks to fill, FAST lane, after the first real factories):**
  - a host-node report per factory: funding, locked overhead, receiving room in use, returned at the end, spent (forced exits, children, renewal fee), and totals;
  - counters for renewals, forced exits, own exits and failures at E, so the exit rates replace the [A] figures here;
  - the join screen's existing exit-cost display (`exit.md` 5.10) to show the trimmed receiving room (D-hostecon-2).

## 8. Decisions

- `D-hostecon-1 [UNCLEAR] Two counts of what R locks per member — #363 2 counts 637 vB × R (1,274 / 3,185 sat at R = 2 / 5, T1-4): every prepaid byte a member might use, including the distribution and tree payouts (paid at E from the tree's own surplus) and the commitment fee (inside the channel output), without anchors; the funding gives funding / n − channel_sat (920 / 1,671) — options: (a) #363's count; (b) the funding count; (c) both, named — choice: (c), the funding count for capital and its cost (it is what the host's coins are), #363's for "what R prepays" — revisit at #363's review.`
- `D-hostecon-2 [UNCLEAR] The receiving room is smaller than channel_sat — channel.md 7.1 / L10 keep max(P, 330) + the commitment fee + the anchor + 330 per payment on the host's side, and c = channel_sat + P(R), so the member's room is channel_sat less the commitment fee and the 330-sat anchor (at least 724 sat at R = 2 and 1,315 at R = 5 with the 197-vB commitment, more when commit_feerate is above R, 330 more per pending payment), while 7.2 and the join screen call channel_sat the capacity — options: (a) accept and show the real room at join; (b) fund c = channel_sat + P(R) + the commitment fee + 330 (724 to 1,315 sat more host capital per member at R = 2 to 5); (c) leave as is — choice: (a) proposed, for a SAFE channel.md pass; nothing changed here — revisit at that pass or when shared slots change c.`
- `D-hostecon-3 [OPTIONS] Exit rates used for break-even — none measured (D-rrec-7) — options: 0%, 2%, 5%, 10%, 25% forced a month — choice: 2% forced and 1% own exits as the central case, with the sensitivity table — revisit with signet counts and the first real factories.`
- `D-hostecon-4 [OPTIONS] R in the tables — owner direction 2026-12-20: default 2, terms 2 to 5; #363 proposes min(5, max(2, ⌈q90⌉)) (open) — options: fixed 2; fixed 5; the rule with q90 ≈ the market — choice: the rule, q90 taken as the row's market (an approximation); --R fixes it — revisit when the owner sets R.`
- `D-hostecon-5 [OPTIONS] What one straggler costs the host — the designer: the LSP "must initiate the unilateral exit itself, and pay for the confirmation of those nodes, or else it risks loss of all funds" (1143/26:18); LADDERING-DESIGN 7.2 item 3: the host MUST cut deep enough to carry every member who came — options: (a) always force: path, commitment and sweep (153,300 sat at 100 sat/vB, 16 members); (b) the path, which carrying the siblings publishes anyway, plus the cheaper of the commitment and sweep or leaving the channel output to E (the host's side and P(R)); (c) the cheaper of forcing and leaving the whole subtree to E (this study's first draft; wrong for the solo tree, since the siblings must be carried) — choice: (b); it equals (a) below about 200 sat/vB, so no table here differs from (a) — revisit for shared slots, or if the cut's rules change.`

## 9. Reproducing

- `python3 -I tools/hostecon/model.py` prints every table in section 3. `--one N F BTC` prints one factory (`--one 16 5 100000` gives section 0). `--channel`, `--R`, `--straggle`, `--ownexit` change the inputs. `--check` runs the self-checks (SOLO-A, SOLO-RT, P(R), path sizes).
- No network, no data files, standard library only.
