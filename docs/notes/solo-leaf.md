# One leaf-slot design, solo first: design study

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Design study, 2026-12-17, job `sololeaf`, fix round 1 (review revsolo). **No product code, no spec change.** Lane: SAFE (it proposes changes to the tree, the member's checks, the payouts and the exit engine; nothing here is built or adopted). For the owner's decision; the one-page summary is in the coordinator's review folder.

**The owner's questions.** 2026-12-17: "would things really not be okay without [the spare]? it shouldnt exist for k=1 anyway ... is 1 man 1 leaf viable going forward". The same day the owner decided that 1.0 has shared leaves with a real spare the host can sell, and that solo leaves are "the first stage of building it, not a separate mode. A leaf slot must hold either." Solo leaves are built only if this research comes back clean. The end-date payout changes (the bid capped at the host's share) were approved, on hold behind this decision.

**Marks.** **[S]** the designer's words, cited topic/post:line of the raw post (`https://delvingbitcoin.org/raw/<topic>/<post>`, copies of 2026-12-07 and 2026-12-13, identical per `docs/design-2026-12/SOURCES.md`); **[P]** the Optech podcast of 2024-10-31, line of its transcript; **[C]** read in code on `origin/main` at `e0c39c5e`; **[X]** computed by this study's calculator from the rules of `spec/terms.md` 4.2, 4.2a and `spec/exit.md` 4.2, 5.10 (it reproduces the merged figures 407,019, 30 items, 10,626 and 53,386 exactly); **[R]** reasoning here, to be fixed by a vector or a test. Figures use T1 (`channel_sat` 100,000) at R = 0.1 sat/vB (100 sat/kvB) unless stated, with the signet constants of `spec/exit.md` 4.3 (A 6, B 3, M 14, M_host 8, S_spare 144). **#297** is the shared-slot study (`docs/notes/shared-leaf-slot.md`, branch `shared-leaf-slot`, under review); this study checked it rather than assumed it (section 7).

## Contents

0. The answer
1. One slot design, and the shapes compared
2. What the designer says
3. Is the solo slot sound? Every path and every stop
4. The end-date bid, and the freeze it allows
5. Solo slot, (a), D and T compared, to the satoshi and the byte
6. What adopting the solo slot costs
7. Shared slots on the same design: #297 checked, readings (a) and (b)
8. Trying to break it
9. Recommendation, order of work, tests
10. What revsolo listed as not covered
11. Decisions, tagged
12. What this study did not check

---

## 0. The answer

**One slot design, built in two stages.** A *slot* is a group of sibling outputs on the last tree transaction:
- a **solo slot** is one member's channel output (host + member key, value c), with its channel payout at E;
- a **shared slot** is its members' channel outputs plus one stock output (the members and the host), sold from without touching the channels.

This is #297's shape X. **The solo slot is X with no stock.** It is what the first round of this study called S, unchanged in bytes. Stage 1 builds solo slots; stage 2 adds the stock, the sale round and several channels per member. **Mixed factories are in the format from the first build:** the proposal names each member's slot kind, and stage 1 accepts the solo kind only (D-sololeaf-6, -9).

**Why this shape, and not the alternatives (section 7):**
- **The designer draws it.** For shared slots: channels and stock as sibling outputs of one transaction [S 1242/1:713-731; 1143/16:39-60]. For one member: his plain timeout tree, whose "leafmost outputs" are channels [S 1242/1:335].
- **Reading (a), a leaf kickoff and leaf transaction for every slot, K ≥ 1** (today's T, generalised), saves 803 sat per member against T's funding, where the solo slot saves 1,309. It keeps two more transactions on every path, the leaf kickoff's output (the M2 frontier that #215's kickoff payout patches) and, for K > 1, C-16's payout.
- **No reading lets a running solo slot become shared.** A slot's channel or leaf-kickoff output is locked to the host and that one member, signed into the node above. A second member's key can only enter by re-signing from that node, where the old version stays valid. So in every reading "first stage" means a stage of the design and the code, and a member changes slot kind at renewal. Reading (a) buys nothing here.

**What the solo slot gives** (sections 3 and 5): funding 1,309 sat less per member at 0.1 sat/vB; a third of the signing items (10 against 30 in T1-4, 170 against 490 at 64 members); paths two transactions shorter; leaving alone 5,100 sat cheaper at 10 sat/vB; 12 blocks less payment slack; the end date 156 blocks closer to the wind-down on signet. Every output on every path has an end-date payout that pays the member from its own output.

**What it does not give, stated plainly:**
- **The end-date freeze (section 4).** If every end-date bid is capped at the host's share of the payout (the rule approved on 2026-12-17), a coinless member whose balance is near its full channel can be frozen by a cheap host pin. In T1-4 at b = 100,000 the cap at the last shared payout is 253 sat. The host publishes the member's tree node with its own anchor child, a pin worth 257 sat that is all prefunded tree money. The member cannot outbid it while fees stay above about 1.1 sat/vB; with a 1,000-vB pin child, until they fall to about 0.22 sat/vB. The member loses none of its balance; it waits. The owner approved the cap without being shown this. **It goes back to the owner**, with three rules compared in figures (section 4.3). Job `kickcap`'s build has the same effect today at T's leaf level, at a price of about 1,050 sat (section 4.4).
- **"Below b after fees" stays, and is 1,309 sat wider at the shared stops (section 5.4).** A coinless member who bumps its own payout pays the fee from it, in T and in the solo slot alike. The opt-in host reserve no longer covers every stop: C_factory is 3,235 against T's 2,337 at 10 sat/vB.
- **The independent second build** survives only as a prefix rule (E1), which holds only for terms where c′ ≥ 546 (section 6.1). Terms outside it are refused on receipt (D-sololeaf-8).

**What would make it a mistake** (section 8): if E1 fails; if E2 (#297's check for the stock) fails and shared slots must rest on vectors alone; if the owner values a working signet product this month above rewriting the money path once more.

**Two questions for the owner** (section 11):
1. **The shape.** One slot design, X: solo slots now (a channel on the last tree transaction), shared slots (channels plus a stock, siblings) next, mixed factories in the format from the start; slot kind fixed at creation and changed at renewal. Or reading (a): every slot keeps a leaf kickoff and a leaf transaction.
2. **The bid.** With the freeze shown: (i) the cap only; (ii) 25% of the whole payout, spent automatically; (iii) the cap automatically, and the member may choose, by its own action, to spend more of its balance to end the wait.

## 1. One slot design, and the shapes compared

T1-4 (4 members, shape [3], depth 2). Every transaction is version 3; every pre-signed spend of a tree output has nSequence 1, the member's commitment included in the slot design (3.3). Every tree transaction carries a 240-sat P2A anchor.

**T: today, with the approved fixes** (spare rule 1, #234; the kickoff payout, #215 and #247; the capped bid, job `kickcap`):

```
funding 407,019 ─ root kickoff ─┬─ depth-1 kickoff ─┬─ leaf kickoff (m1) ─ leaf tx: channel 100,253 | spare 799 | P2A
                                │                   └─ leaf kickoff (m2) ─ leaf tx: ...
                                └─ depth-1 kickoff ─┬─ ... (m3), (m4)
payouts at E: distribution; each kickoff output (into a child kickoff or a leaf kickoff);
              the kickoff payout (leaf kickoff's output, 101,056); channel (100,000); spare (546)
```

**(a): T generalised.** Every slot is a leaf kickoff and a leaf transaction holding K ≥ 1 channels and a stock. For K = 1 the smallest stock is none (a stock below S_min = 799 has no payout above dust), so the K = 1 leaf transaction is a channel and an anchor. Funding 403,807.

**D: drop only the leaf kickoff** (`KICKOFF-PAYOUT.md` 4 (d)). The leaf transaction spends the depth-1 output directly; the spare, its CSV and its payout stay. Funding 406,007.

**X: the slot design** (#297). A last tree transaction holds slots side by side. Solo-only T1-4:

```
funding 401,783 ─ root kickoff ─┬─ depth-1 node: channel m1 100,253 | channel m2 100,253 | P2A
                                └─ depth-1 node: channel m3 100,253 | channel m4 100,253 | P2A
payouts at E: distribution; each root output (into a depth-1 node, 2 members); each channel (100,000)
```

The same factory with m1 and m2 sharing a slot with a 200,000-sat stock (#297's M4; checked in 7.1):

```
funding 601,787 ─ root ─┬─ N_AB (210 vB): channel m1 100,253 | channel m2 100,253 | stock m1&m2&H 200,000 | P2A
                        └─ N_CD (167 vB): channel m3 100,253 | channel m4 100,253 | P2A
payouts at E: as above, plus the stock's payout (m1, m2 equal)
```

A channel output is c = `channel_sat` + P(R) (P(R) = 253 at 0.1 sat/vB, `terms.md` 4.4). Its script is `KeyAgg(host, member)` with the BIP 86 tweak, which is CN-2 unchanged. In the rest of this study "the solo slot" means X with no stock; its figures are the first round's S figures.

**One fact makes the solo slot cheap to build and to check.** Today the output into a leaf kickoff, the leaf kickoff's output and the channel output all carry **the same script**, the BIP 86 key of MuSig2(host, member) [C: `core/tree/model.c` `add_node`, `subtree` leaf branch; `spec/channel.md` CN-3a]. So the solo slot's last tree transaction differs from today's only in its output **amounts**.

## 2. What the designer says

- **The plain timeout tree has channels as its leafmost outputs.**
  - "The leafmost outputs of the timeout tree then have four channels between the clients and the LSP." [S 1242/1:335]
  - The inversion puts "at each transaction output of the tree, an alternate, `nLockTime`d transaction" [S 1242/1:351].
  - It is extended to the channel outputs: "the same technique that we use on timeout tree node inputs can be applied to the channel funding outpoints" [S 1242/1:424], which "also forces the LSP to publish its commitment transaction before the end-of-lifetime" [S 1242/1:441].
  - **The solo slot is this construction, node for node.**
- **His newest shared leaf puts channels and stock side by side.** "we instead have "wide" leaves … and have pseudo-Spilman factories in addition to client-LSP channels" [S 1242/1:711], drawn as one transaction with outputs `A&L`, `B&L`, `A&B&L or(L&CSV)`, `C&L`, `D&L`, `C&D&L or(L&CSV)` [S 1242/1:713-731]; first in 1143/16:39-60. A solo slot is the same transaction with a group of one and no stock.
- **The leaf state transaction and its kickoff exist for state changes.**
  - "Leaf nodes are always state transactions … They have decrementing `nSequence`" [S 1242/1:599-600].
  - "Parents of state transactions are kickoff transactions" [S 1242/1:602].
  - Kickoffs exist so that "a single participant doing unilateral exit only publishes O(log N) transactions" while state transactions race [S 1242/1:690].
  - "Transactions that are not state transactions do not have a relative timelock" [S 1242/1:973].
  - In 1.0.0 no transaction is a state transaction (owner decision 9). So the leaf kickoff keeps no state race at bay.
- **A pseudo-Spilman construction with one client is pointless.** "If there is only one client, such a construction is pointless, as all the money the LSP has in the construction can only go to that client" [S 1242/1:452]. That sentence is about the pseudo-Spilman construction, not a stock as such; it applies here because a one-member stock pays all its money to that member at E, so it is only a larger channel. "The only way for the LSP to provide actual inbound liquidity is to lock up funds in an `L`-only output" [S 1242/1:929]. A K = 1 leaf sells nothing (`docs/full-scope/02-liquidity-sales.md` C-4; rule 1 makes the spare 799 sat).
- **He considered the plain tree and named its cost.** Asked why not "just a pure timeout-tree with LN-penalty at the leaves" [P 171], he answers: "the big problem with just using a timeout-tree is that you cannot really buy additional liquidity dynamically … you have to wait, or you have to join another tree" [P 173-175]; "we can always fall back to just using a JIT channel" [P 190]. He calls it "one of the first designs for SuperScalar, which is just timeout-trees and we just ladder them" [P 244-246]. The slot design answers his cost with shared slots in the same tree.
- **The on-chain fallback for receiving room** is a JIT channel: "if `B` cannot come online, the LSP does have to fall back to alternate methods, such as onchain" [S 1242/1:624]; "if the client leaf partner is offline, the LSP just falls back to opening an onchain JIT channel" [S 1143/7:16]. It can carry the factory's end date [S 1242/2:767-770].
- **The coinless client, and its fees.**
  - The goal is that clients do "not need an external UTXO to pay for onchain fees on unilateral close" [S 1242/2:219-225].
  - "they can trivially fee-bump this alternate timeout transaction to any level" [S 1143/26:16]: the client chooses its bump. Section 4's rule (iii) is the nearest to this.
  - Tree nodes pay endogenous fees "default-paid by the LSP" [S 1143/13:11].
- **Kickoff arity 1 is his isolation device for replaceable leaves** [S 1242/1:957; 1143/16:23-26]. With no replaceable leaf there is nothing to isolate.

**Reading [R].** For a one-member, never-replaced slot, the solo slot matches the designer's construction. T's leaf pair keeps the form of his state-transaction leaf without its function. `docs/design-2026-12/INVERSION-PLACEMENT.md` already reads 1.0.0's fixed levels as his timeout-sig-tree; the slot design finishes that reading at the leaves, and #297 does the same for shared slots. The departures that remain are 1.0.0's own: no timed levels, nSequence 1.

## 3. Is the solo slot sound? Every path and every stop

### 3.1 Every output has a payout the member can bump from its own output

| Output on m's path (solo slot) | Spent before E by | From E also by | m's payout output in it |
|---|---|---|---|
| Funding | root kickoff; close; rotation close | distribution transaction | yes, one of n |
| Output into a fixed node (k members under it) | that node | its tree payout (k members) | yes, one of k |
| m's channel output (on the last tree transaction) | either commitment; (later) the release (3.5) | the channel payout | yes, the only output |
| P2A anchors | anyone | anyone | — |

There is no output on the path without a payout, and every payout has an output of m's own. A coinless, unlocked member can therefore bump any of them by a child on that output (`exit.md` 5.3). Whether its bid may do so against a competitor is the rule of section 4. The two-key transaction that stood between the member and its money (the leaf transaction) is gone. The payout invariant (`exit.md` 3.1) holds at every level, since nothing below is ever re-signed. In T1-4 the root output's payout pays each member 100,253, against the channel payout's 100,000 [X].

### 3.2 Every place the host can stop, and what m then gets at E

T1-4, solo slots. m is coinless and unlocked; b is its balance (b ≤ capacity, CH-14). "Bump" is m's own-output child at 10 sat/vB with no competitor [X].

| Host stopped after | m sends at E | m is paid | m's bump at 10 sat/vB | T's figure for the same stop |
|---|---|---|---|---|
| nothing (G0) | distribution (253 vB, all 4) | 100,379 (first member 100,380) | 3,614 (any member may pay it) | 101,688; 3,614 |
| root kickoff (G1) | root output's payout (167 vB, m and its sibling) | 100,253 | 2,763 | 101,562; 2,763 |
| depth-1 node, m's channel on chain (G2) | channel payout (124 vB) | 100,000 | 2,337 | T's G2 is 101,309 / 2,337; T has two more stops, the kickoff payout (101,056 / 2,337) and the leaf transaction (channel payout 100,000 + spare 546) |
| its current commitment | — | b | — | same |
| a revoked commitment | penalty | the whole channel output less fees (O-1) | penalty ladder | same |

**The races that remain, and whose money they are over:**

1. **The host's current commitment against the channel payout at E** (D2-6, D2-7). This is unchanged. The race is over capacity − b, the late host's penalty. m ends with at least b, before its own fees.
2. **A host tree transaction pinned in a mempool at E**, for example the host's depth-1 node against the root output's payout. If m does not win, the node confirms and the walk goes down to the channel payout and the host's commitment, each paying m at least b. So the race is over the payout's share less b, the host's penalty. How much of that m may bid, and what follows when the penalty is small, is section 4.
3. **The spare's CSV race at E.** Gone, with the spare. It takes the residuals D-b012-26 to D-b012-28 with it.

**Every host stop point leaves m a payout from its own output, and every competitor at E pays m at least b once it confirms.** That is a statement about b, not about time or fees: sections 4 and 5.4 give the wait and the fees.

### 3.3 TRUC, pinning and the shared last transaction

In the slot design the last transaction before m's channel is shared with its siblings, as T's depth-1 kickoff already is. A version-3 transaction may have one unconfirmed child of at most 1,000 vB [S: BIP 431; `exit.md` 4.2].

- **Two members of one last node both wanting it confirmed.** Before E, only a child on its P2A can bump it: every other pre-signed spend carries nSequence 1 and waits for it to confirm (below). Either member's child confirms it for both, and TRUC sibling eviction lets the higher bid replace the lower. This is T's situation at every shared kickoff today.
- **A sibling's own commitment as the child: new in the slot design, fixed by an existing rule.**
  - **The problem.** The member's commitment has nSequence 0xFFFFFFFE today (`channel.md` 4.1). In T it spends the member's own leaf transaction; in the slot design it spends an output of the **shared** last transaction. A sibling (perhaps the host's sockpuppet) could broadcast its own commitment as that transaction's one TRUC child and take the slot m's anchor child needs: the "free pin by the next pre-signed level" of `exit.md` 5.5.
  - **The rule.** C8's nSequence rule already names the fix: nSequence 1 on "every pre-signed transaction spending a tree output that someone other than the member can complete" (`exit.md` 5.5 mitigation 1). **Under the slot design every pre-signed spend of a last-node output takes nSequence 1:** the member's commitment, the host's commitment (already), the channel payout and stock payout (already), the release of 3.5 (revsolo L1), and in stage 2 every sale step. C8's row names each of them, and test RS-2 and RS-2b check the commitment and the release.
  - **The cost.** None: CN-5 already forbids broadcasting a commitment before its funding transaction confirms, and `channel.md` 4.1 has no obscured commitment number to lose. It removes BOLT departure D3's exemption (`channel.md` 15).
  - **Where the bit comes from (revsolo L5).** One wallet will hold INTERIM, rule-0 and rule-1 factories with T's leaf pairs, and slot factories. The member commitment's nSequence is derived from the factory's saved builder version (`tree_profile`, 6.3): 1 for a slot factory, 0xFFFFFFFE otherwise. The channel engine and the signer derive it **independently** from the saved, signed proposal they each hold (the slot-kind record of 6.3 is present exactly for slot factories). A commitment whose nSequence does not match is refused by the signer and nothing is signed. Test RS-6.
- **The keyless P2A pin and replacement cycling.** Unchanged in kind (`exit.md` 5.5). Anyone can pin any tree transaction's P2A, in T as in the slot design. The solo slot removes two pin points per member, the leaf kickoff and the leaf transaction.

### 3.4 A sibling's exit puts my channel on chain early

When m's sibling leaves alone, or the host forces it out, the shared last transaction confirms, and m's channel output is on chain. In T the same event puts m's output into its leaf kickoff on chain, with its leaf kickoff and leaf transaction still unpublished.

- **The channel keeps working.** Commitments spend the confirmed outpoint (CN-1, from the held tree). Payments continue, and no state changes.
- **Its dates move.** n_host(m) falls to 1 (the commitment), so `host_force_by(m)` moves to E − 2 − 6 − 8 = E − 16 on signet. m's payment allowance shrinks with its missing steps. All formulas of `exit.md` 4.4 already count missing steps.
- **Its end-date payout is the channel payout,** 100,000, where before the exit it was 100,253 (G1) or 100,379 (G0). In T the same event moves m from 101,688 to 101,309. Either way the loss is a few hundred satoshis of the host's prefunded surplus, never principal.
- **Penalties and the watch interval are unchanged.** The watch interval, W − B − A − M, is counted from the revoked commitment's confirmation (`exit.md` 4.4), never from a warning given by the path.
- **The host can force m out more cheaply**: one commitment instead of leaf kickoff, leaf transaction and commitment.
- **In a mixed node** a solo member's exit also puts a sibling slot's stock on chain. Sales continue on the confirmed stock (#297 section 8, item 2).

### 3.5 Forcing one member out, cooperative leave, rotation release

- **Forcing (H6).** The host publishes m's path and its current commitment: 3 transactions in T1-4 against 5 in T. There is no spare to sweep, so `host_spare_by` and its 144 blocks disappear. Forcing starts at `host_force_by(m)` = E − (B − 1) − n_host(m)·A − M_host, which is E − 28 for a whole T1-4 path, against E − 184 for `host_spare_by` in T.
- **The end-date placement** shrinks with it. In T the rule is E − E_wd ≥ (B − 1) + S_spare + (D + 3)·A + M_host, 184 blocks at D = 2. In the slot design it is E − E_wd ≥ (B − 1) + (D_S + 1)·A + M_host, 28 blocks for T1-4's two tree levels. The placement decision of 2026-11-17 existed so that forced members would not be paid the spare for going silent (`exit.md` 4.4); with no spare, it and D-b03spec-6 go. Many members forced at once: section 10.
- **Cooperative close and rotation.** Unchanged: they spend the funding output (`close.md`; `01-early-leave.md` 4.4).
- **Leaf release (b′, `01-early-leave.md` 4.3, to be specified).** In T it spends the output **into** the leaf kickoff. In the slot design that output is the channel output itself, so the release becomes a spend of the channel outpoint: at b = 0, with nothing in flight, to the host. It is signed under the same key as today's release (CN-3a already notes that key is the channel's). It competes only with commitments of the same outpoint (m's latest pays m 0; a revoked host commitment pays m its old balance, which the host would not choose), so it is safe at b = 0 [R]. **It takes nSequence 1** (3.3, revsolo L1): the host can complete it, and without the lock it could take the last node's one child slot exactly as a commitment could. CN-3a and CN-4 need the same one-purpose amendment as in T, with "the channel outpoint" in place of "the output into the leaf kickoff".

## 4. The end-date bid, and the freeze it allows

### 4.1 The situation

T1-4, solo slots, at E. m is coinless and its balance is b = 100,000 (its whole channel). The host publishes m's depth-1 node N (167 vB, prefund 17, anchor 240) with a child on N's anchor, below the market: a pin. m's alternative is the root output's payout P1 (167 vB, prefund 17, anchor 240), which pays m 100,253. If N confirms, m drops to the channel payout and the host's commitment, both paying m b. So the host's share of P1, what m loses if N wins, is 100,253 − b = **253 sat**.

m can push P1 in two ways [X]:
- **an anchor-only child** (65 vB) spending the 240-sat anchor: package 232 vB, 257 sat, 1.108 sat/vB. It spends nothing of m's;
- **an own-output child** (111 vB, `exit.md` 5.10): package 278 vB, 17 sat plus whatever the child takes from m's 100,253.

To replace the host's package, m's package must pay more in absolute fee than the host's whole package (N and its child), plus the incremental relay fee, 0.1 sat/vB × its own size (about 28 sat). The figures assume a mempool that is not full; a full mempool evicts low-fee pins, but also refuses m's own low-fee package, so it shortens nothing below 1.1 sat/vB.

### 4.2 The three rules, and kickcap's

| Rule | m's highest package fee at 10 sat/vB | The host's cheapest package that holds m out | It holds until fees fall to | m's balance spent, at most |
|---|---|---|---|---|
| **(i) the cap only:** every bid against a competitor at most the host's share, 253 (D-sololeaf-4 as first written) | 270 (0.97 sat/vB); 257 by the anchor alone | N + its anchor child, **257 sat, all prefunded tree money**; the host's own coins pay 0 | **1.108 sat/vB**; with a 1,000-vB child (257 sat over 1,167 vB), **0.22 sat/vB** | 0 |
| **(i′) kickcap's build:** at most the larger of the share (253) and the uncontested fee at the estimate, never above 25% | 2,780 (the uncontested fee) | 2,753 sat on 1,167 vB, 2.36 sat/vB; **2,496 of it the host's own** | about a quarter of the fee level when pinned; below about 1 sat/vB the free pin of (i) works again | the uncontested fee: 2,510 at 10 sat/vB |
| **(ii) 25% of the whole payout, automatically** (#247's leaf rule, extended) | 25,080 (25,063 from m's output) | 25,053 sat on 1,167 vB, 21.5 sat/vB; **24,796 of it the host's own** | 21.5 sat/vB: below that the host's pin is above the market and mines at once | 24,810 |
| **(iii) the cap automatically, and more by the member's own action** | 270 automatically; up to 25,080 when m chooses | as (i) while m waits; as (ii) once m acts | as (i), or when m chooses | 0 unless m chooses; then what m chose, up to 24,810 |

**What each rule means for m.**
- **(i)** never spends b and never loses it, but a near-full coinless member can be frozen for free, for as long as fees stay above 1.1 sat/vB, or 0.22 sat/vB with a long child. If fees never fall that far, it waits indefinitely. This is the mechanism reviews revkp4a H1 and revkp4b M1 rated High at T's leaf level ("a 289-sat pin froze the member indefinitely").
- **(i′)** lets m pay the ordinary fee from b, which already spends b (5.4), and refuses to bid above it into a pin. A freeze then costs the host about what m's own fee would have been, paid when its pin mines.
- **(ii)** makes a freeze cost the host about 25,000 sat and impossible below 21.5 sat/vB. Its price: a cheap host pin, or simply high fees, makes m's wallet pay the market fee from b at once, up to 24,810 sat, without asking (Q-KB-1).
- **(iii)** behaves as (i) for a sleeping or undecided member, and as (ii) when the member decides to pay. Nothing of b is spent without the member's action. It needs a screen: "Your payout is held by a low-fee transaction. Wait, at no cost, until fees fall to about X sat/vB, or pay Y sat from your balance to finish now." It is the nearest to the designer's "they can trivially fee-bump this alternate timeout transaction to any level" [S 1143/26:16].

**Who can be frozen.** Only a member whose penalty (share − b) is small: a solo member near its full channel, or (stage 2) a buyer near its coverage. At b = 30,000 the share is 70,253 and a freeze would cost the host about 70,000. An unsold shared-slot member is not cheaply freezable at the shared levels: at G1 in M4 its share is 200,255 against b ≤ 100,000.

### 4.3 The attack through a fee drop

Fees at E are 20 sat/vB and halve every day: 20, 10, 5, 2.5, 1.25, 0.63, 0.31, 0.16 on day 7. The host pins N at E with the cheapest package that holds m under each rule. b = 100,000; T1-4 [X].

| Rule | The host's pin | m frozen | m's balance spent | The host's own coins spent |
|---|---|---|---|---|
| (i) | 257 sat over 1,167 vB (0.22 sat/vB) | **7 days** (until fees reach 0.16); then N mines and the channel payout pays m 100,000 with its anchor alone | 0 | 0 (the 257 is the tree's prefund and anchor) |
| (i′) | to beat m's uncontested 5,560 at 20 sat/vB: 5,533 over 1,167 vB (4.74 sat/vB) | 3 days (until fees reach 2.5) | 0 | 5,276 |
| (i′), host does not pay that | 257 | 0: m replaces the pin on day 0 | 5,290 (the fee at 20 sat/vB) | 0 |
| (ii) | a blocking pin would need 25,053 at 21.5 sat/vB, above the market, so it mines at once; the host does not pin | 0 | 5,290 on day 0, chosen by the wallet | 0 |
| (iii) | 257 (as (i)) | as long as m chooses | m's choice by day: **day 0 5,290; day 1 2,510; day 2 1,120; day 3 425; day 4 78; days 5 and 6 15; day 7 0** | 0 |

Each row is one round. If the host re-pins after its pin is replaced, it must beat m's package by fee and fee rate, for about 300 sat per round under (i), and its package then mines before m's would, which moves m down to the channel payout and the host's commitment, each paying b. So re-pinning delays, but cannot take b.

### 4.4 Kickcap's build today

Job `kickcap`'s build (its working copy, 2026-12-17) gives the member at the kickoff payout the limit `gz_xe_kp_bid_limit`: the larger of the uncontested fee at the estimate and the lesser of the host's share and 25% of the payout. Its own comment says that below that limit "the freeze revkp4b M1 found is the owner's choice". **So yes, it has the same effect today, at T's leaf level**:
- under rule 1 at b = 100,000 the host's share of the kickoff payout is 101,056 − 100,000 = 1,056;
- m's package at low fees is at most 13 + 1,056 = 1,069 sat;
- the host's leaf transaction with a 1,000-vB child holding 1,046 sat (about 790 of it the host's own) freezes m until fees fall to 0.90 sat/vB; above about 4.5 sat/vB the host must outbid m's uncontested fee instead, as in (i′).

The slot design moves the same freeze up one level and makes it cheaper for the host: 253 against 1,056 under (i), and the same price as kickcap under (i′). Whichever rule the owner picks applies at every shared payout in either shape.

### 4.5 What it needs, whichever rule

- **The rule's scope (revsolo L2).** The cap of (i), (i′) and (iii) applies only against a competitor that pays m at least b when it confirms. With no competitor, 5.4's gain budget applies as today: RS-1's 2,337 bump at the channel payout is at b = 100,000 with no host commitment published.
- **Tests.** RS-3c (section 9) runs the fee drop on regtest for whichever rule is chosen, asserting the frozen duration, m's spend and the host's spend exactly.

## 5. Solo slot, (a), D and T compared, to the satoshi and the byte

All [X] unless marked. T is rule 1 with #215. "Solo" is X with no stock. Shapes: T1-4 [3]; 64 members [4, 4, 3] (depth 4 in T, 4 tree levels in the solo slot); 23 members [4, 3].

### 5.1 Capital, items, signatures, sizes

| | T | (a) | D | **Solo slot** |
|---|---|---|---|---|
| T1-4 funding (host capital) | 407,019 | 403,807 | 406,007 | **401,783** |
| 23 members | 2,341,075 | 2,322,606 | 2,335,256 | **2,310,968** |
| 64 members | 6,513,634 | 6,462,242 | 6,497,442 | **6,429,858** |
| Saving against T, per member | — | 803 | 253 | **1,309** (5,426 at R = 10 sat/vB) |
| T1-4 signing items | 30 | 26 | 22 | **10** |
| Items at 23 / 64 members (the host signs every one) | 178 / 490 | 155 / 426 | 132 / 362 | **63 / 170** |
| Partial signatures per member, T1-4 / 64 | 10 / 14 | 9 / 13 | 8 / 12 | **5 / 9** |
| Tree transactions per member path, T1-4 / 64 | 4 / 6 | 4 / 6 | 3 / 5 | **2 / 4** |
| Items limit (`GZ_SIGN_MAX_ITEMS`, 8 per member) | 7.7 per member at 64 | 6.7 | 5.7 | **2.7** |

The distribution transaction's 230-member TRUC bound (`exit.md` 4.2) is the same for all.

### 5.2 Time (signet constants)

| | T | (a) | D | **Solo slot** |
|---|---|---|---|---|
| Path length n (T1-4 / 64) | 5 / 7 | 5 / 7 | 4 / 6 | **3 / 5** |
| Payment allowance `min_final_cltv_delta` ≥ (n + 1)·A + (B − 1) + M, T1-4 / 64 | 52 / 64 | 52 / 64 | 46 / 58 | **40 / 52** |
| End date after the wind-down (placement), T1-4 / 64 | 184 / 196 | 40 / 52 | 178 / 190 | **28 / 40** |
| `host_force_by` for a whole T1-4 path | E − 40 (forcing starts at E − 184) | E − 40 | E − 34 (starts at E − 178) | **E − 28** |

### 5.3 Fees above R (sat), T1-4

Children are 111 vB (`exit.md` 5.10). The commitment and the sweep follow `channel.md` 6.4.

| At 1 / 10 / 50 / 200 sat/vB | T | (a) | D | **Solo slot** |
|---|---|---|---|---|
| Member pushes its whole tree path | 0 / 10,626 / 53,386 / 213,736 | 0 / 10,200 / 51,240 / 205,140 | 0 / 8,289 / 41,649 / 166,749 | **0 / 5,526 / 27,766 / 111,166** |
| Member leaves alone (`C_leave` + commitment + sweep) | 137 / 15,306 / 78,186 / 313,986 | 137 / 14,880 / 76,040 / 305,390 | 137 / 12,969 / 66,449 / 266,999 | **137 / 10,206 / 52,566 / 211,416** |
| The same at 64 members | 813 / 22,534 / 114,534 / 459,534 | 813 / 22,108 / 112,388 / 450,938 | 813 / 20,197 / 102,797 / 412,547 | **813 / 17,434 / 88,914 / 356,964** |
| Host forces one member (path + its commitment, 308·r − 20 [R]) | 288 / 13,686 / 68,766 / 275,316 | 288 / 13,260 / 66,620 / 266,720 | 288 / 11,349 / 57,029 / 228,329 | **288 / 8,586 / 43,146 / 172,746** |
| Whole T1-4 tree on chain (tree transactions only), at 10 | 28,689 | — | 19,341 | **8,289** |
| `C_leaf` (the member's own state at E) | 0 / 2,337 / 11,737 / 46,987 | the same | the same | **the same** (the channel payout is the 124-vB state in all) |
| `C_factory` (worst stop, as a lone bumper), T1-4 | 0 / 2,337 / 16,486 / 71,086 | at 10: 2,729 | about T's | **0 / 3,235 / 17,795 / 72,395** |
| `C_factory`, 23 members | 0 / 9,933 / 57,173 / 234,323 | — | — | **613 / 11,242 / 58,482 / 235,632** |
| `C_factory`, 64 members | 893 / 27,389 / 145,149 / 586,749 | — | — | **2,202 / 28,698 / 146,458 / 588,058** |

C_factory is the largest, over the stops on m's path, of the bump there less the payout's surplus above `channel_sat`; at 23 and 64 members it is the distribution in every column [X]. Revsolo's 28,698 and 27,389 at 64 members are reproduced.

### 5.4 "Below b after fees", and what the reserve no longer guarantees (revsolo M2)

**The first round's table said the slot design removes RD2-15c's "below b after fees" (D-215-2). It does not.** A coinless member who pays its own bump pays it from its payout:
- at the channel payout, in T and in the solo slot alike: 100,000 − 2,337 = 97,663 at 10 sat/vB, below a b of 99,000 or 100,000;
- at the shared stops the solo slot nets 1,309 less than T: G1 97,490 against 98,799, G0 96,765 against 98,074.

**The opt-in host reserve (OD-16 (b)).** It limits the member's balance to the capacity less `C_leaf` at the joining rate, so that the member is paid at least b after its own bump.
- In T1-4 under T, `C_factory` equals `C_leaf` (2,337 at 10 sat/vB): a member with the reserve (b ≤ 97,663) is paid at least b at **every** stop at that rate.
- In the solo slot it is not. G0 pays 100,379 − 3,614 = 96,765 and G1 pays 100,253 − 2,763 = 97,490, both below 97,663. Under rule (i) or (iii) the bid at G1 against a competitor is also capped at 100,253 − 97,663 = 2,590, below the 2,763 needed, so that member waits instead of being paid.
- To give the old guarantee back the reserve must be `C_factory` (3,235 at 10 sat/vB, 28,698 at 64 members), 898 sat more capacity at T1-4. The owner chooses (D-sololeaf-5).

**What this means.** The slot design keeps every competitor's outcome at or above b (3.2). What a coinless member pays to be paid on time is its own fee, as in T, and the reserve covers only the member's own state unless it is raised to `C_factory`.

### 5.5 Attack surface

| | T | **Solo slot** |
|---|---|---|
| Pre-signed transactions a member holds (T1-4) | 10 | 5 |
| Pin points on a member's path | 4 tree + payouts | 2 tree + payouts |
| Host-alone script path on any output | the spare's 144-block CSV | **none** (C5's one exception goes) |
| Special end-date bid rules | kickoff payout (Q-KB-1, kickcap's limit); the spare's climb (D-b012-27, -28) | **one rule, everywhere**, the owner's choice of section 4 |
| One key on two outputs (CN-3a) | yes: the leaf kickoff's output and the channel | **no** |
| Residuals carried | D-b012-26/27/28 (spare pins), Q-KB-1, D-b03spec-6 (placement), "below b after fees" (D-215-2), the freeze at T's leaf level under kickcap (4.4) | "below b after fees", wider by 1,309 at the shared stops (5.4); the freeze at the last shared level, cheaper for the host (4) |
| New exposure | — | a sibling's commitment or release as the TRUC child (3.3), closed by nSequence 1 |

### 5.6 Code and spec, removed and written

**Removed, or never needed, for slot factories** (INTERIM and saved rule-0 and rule-1 trees keep their leaf pairs until MT-07 retires them):
- **Tree (`core/tree`).** The leaf branch's spare, its CSV leaf and the leaf state's split in `model.c`. The kickoff payout and the spare payout in `payout.c`. In `checks.c`: the kickoff payout's C8 checks, rule 1's spare checks (steps 4 and 5 of `terms.md` 4.2a), the leaf-kind row, CN-3a's second output and the payout invariant's K = 1 case.
- **Exit (`core/exit`).** In `exit_engine.c`: the leaf competitor (`pay_vs_leaf`), the spare's bid (6.4 step 3), and publishing the leaf transaction. In `exit_force.c`: the spare sweep and `host_spare_by`.
- **Signer, node, tests.** The signer's spare sweep for design 2. The zero-balance gate's kickoff-payout condition. RD2-15a to RD2-15g. Test vectors AC6 and AS.
- **Size.** #247 added 878 lines and removed 123 in 17 product files (`core`, `ports`, `program`), 575 of them in `core/exit/exit_engine.c` [C: `git diff --shortstat` of its merge, checked in fix round 1]. Its generic part stays: the walk, the own-output bump and 5.4's budget.
- **Specs.** `KICKOFF-PAYOUT.md`, the spare half of `SPARE-LIQUIDITY.md` and `terms.md` 4.2a would describe T only.

**Written.**
- **Tree.** A builder over the child kinds node, channel and stock (stock unused in stage 1). The C8 rows: every solo slot is a channel output of exactly c; no spare; no leaf kickoff.
- **Import check.** The prefix rule of 6.1, with its bounds and cut assertions.
- **Format.** The slot-kind record and builder version 3 (6.3).
- **Specs.** `exit.md` 3.1, 4.2, 4.4, 5.5, 5.10, 6.4 and 11.4. `channel.md`: CN-3a's simplification, the member commitment's nSequence 1 and where it comes from. `safety-rule.md`: C5, C8, 12 and 13. `terms.md` 4.1, 4.2 and 4.2a. `messages.md`: the slot-kind record.
- **Vectors and tests.** New vectors X10 to X14 for solo slots. The tests of section 9.

**Estimate [R].** One SAFE spec PR, then one SAFE code PR, with the solo slot deleting more than it adds. Both sides of the estimate are unverified.

## 6. What adopting the solo slot costs

### 6.1 The byte-for-byte check against the import: kept as a prefix (E1), within bounds

Today the member builds its tree twice: with Gazpacho's builder and with the imported SuperScalar builder at pin `50f7fa13`, and compares the two byte for byte after the nSequence and outpoint patch (`DESIGN-2-BUILD.md` 2.4 (c); `terms.md` 4.2a step 3). The import always ends a one-member subtree with a leaf kickoff and a leaf state transaction [C: `src/factory.c:1659-1669`, via `terms.md` 4.2]. It cannot build the solo slot. But the solo-slot tree **is the top of** the tree the import builds, given amounts that make each output into a leaf kickoff worth exactly c.

- **Scripts.** That output is the BIP 86 key of MuSig2(host, member). So is the channel output (section 1).
- **Amounts.** In capacity mode (#495, `factory_set_member_capacities`, `factory_set_leaf_stock`) the import makes each fixed node's output exactly R1(child) = capacity + stock + fee(leaf kickoff) + fee(leaf transaction) + 480 (`terms.md` 4.2a). Give it the capacity c′ = c − S_min(R) − fee(1) − fee(2) − 480 and the stock S_min(R): 100,253 − 799 − 13 − 17 − 480 = **98,944** at 0.1 sat/vB (revsolo recomputed it).
- **The distribution transaction.** The import's capacity branch (`distribution_outputs_capacity`) pays c′ + S_min + ⌊rest/n⌋, which equals the solo slot's equal split when every capacity is equal. **But `gz_tree_import_distribution` refuses `member_capacity` today** (revsolo L3), so E1 includes that wrapper change, itself SAFE work with its own test.
- **The cut (revsolo L3).** Today `gz_tree_import_compare` requires `im->n_nodes == t->n_nodes`. The prefix compare replaces that with exact assertions, each refusing on failure:
  1. exactly 2·n nodes are dropped, and every one is labelled leaf kickoff or leaf state by the import;
  2. each dropped leaf kickoff spends a channel outpoint of the slot tree: the same txid, vout, amount c and script;
  3. every remaining node's parent index is remapped and points to the same node in both trees;
  4. the remaining node count equals the slot tree's.

  E1's mutants: drop one node fewer; drop one more (a fixed node); skip the label check; skip the outpoint check; skip the remap; compare amounts only. Each must make an E1 test fail.
- **The domain (revsolo M3).** c′ = `channel_sat` − 1,026 − fee(1) − fee(2), and the import refuses a capacity below 546. So the check needs `channel_sat` ≥ 1,572 + fee(1) + fee(2): 1,602 at 0.1 sat/vB; at `channel_sat` 100,000 it fails above about 338 sat/vB. Rule 1 accepts `channel_sat` 546 and `tree_feerate` up to 1,000,000 sat/kvB. **A reader refuses on receipt (terms 7, step 5) any terms whose c′ at `target` is below 546**, with the subtraction checked for underflow, and never falls back to skipping the import (D-sololeaf-8). E1 has vectors at `channel_sat` 546 (refused), 1,601 (refused) and 1,602 (accepted) at 0.1 sat/vB, and at R = 1,000,000 sat/kvB (refused at 100,000).
- **The payout oracle** (#508, piece B5, still to land). #508's one-member tree payout on the output into a leaf kickoff spends value c to the member at lock time E. Once scripts and nSequence are normalised, that is the solo slot's channel payout byte for byte, so the oracle would cover it. Until B5 lands, channel payouts have no second build, in T as in the slot design.
- **The risk.** The rule is [R]. E1 must show it byte-identical before any slot code is reviewed. If it fails, the fallback is a vector-only second build (`tools/spec-vectors.py`), which is weaker (D-sololeaf-2).

**Could upstream take the shape?** Upstream SuperScalar (`8144225309/SuperScalar`, pin `50f7fa13`) would need a "channel leaf" option, and for stage 2 a sibling stock. Hand-off only, by the owner; nothing waits on it.

### 6.2 Txids, vectors and signet

- **Every new design-2 txid changes,** and with it vectors X10 to X14, AC6, AS and the RD2 expectations. INTERIM vectors and txids do not change. There are no users and no saved design-2 factories with balances to keep (B0-3 is not closed).
- **Slice 1.5's signet results stand.** Both runs used INTERIM trees with no balances (`docs/SLICE-1.5-PLAN.md`; `FUNDS.md`). Nothing must be repeated.
- **No design-2 signet run exists yet.** The slot design needs the same design-2 signet set that T still needs.

### 6.3 Format and old software (revsolo L4; #297 6.3 item 1)

- **Not record 52.** Record 52 (`spare_rule`) means the spare's amount rule; giving it a value for "no spare" (the first round's proposal) or for "slots" (#297's) overloads it. In a slot factory record 52 is absent, and its presence is refused.
- **A new `round_propose` record, the slot kinds,** one `u8` per member in member order: 0 = solo; g ≥ 1 = member of shared group g. Required in every slot proposal, refused elsewhere. **Stage 1 accepts all zeros only**, and refuses any group, reason 9, before any nonce. Its number is taken at spec time under the numbers rule. Mixed factories are therefore expressible from the first build; only their acceptance waits for stage 2.
- **`tree_profile` builder version 3** for a slot factory (`journal.md`; `terms.md` 4.2a, D-b03spec-10's mechanism). Software from stage 1 on names the cause for any later version ("this factory needs newer software"). Rule-1 software, which knows only version 2, refuses the slot-kind record as an unknown even record when restoring a slot factory's backup; it fails closed and moves no money. Test RS-7 restores a slot factory into a rule-1 build.
- **The split rule (new, D-sololeaf-10).** `terms.md` 4.2 splits nodes by member counts only. A shared group must sit inside one last node, in contiguous positions. The rule is written in stage 1 (it binds nothing while every kind is 0), so that stage 2 changes no all-solo bytes.

### 6.4 Merged work and running jobs

| Work | Under the slot design |
|---|---|
| #247 (B0-1/B0-2, the kickoff payout and payouts in M2) | The kickoff payout goes for slot factories. The payouts-in-M2 counting stays, with smaller counts. The generic end-date walk stays |
| #261 (#247's Lows) | Follows #247 |
| #276 (exit cost display) | Stays. The formulas change: `C_E` = the channel payout's bump; `C_leave` over 2 fewer steps; `C_factory` shown as in 5.4. A FAST follow-up |
| #282 (B9-2, the design-2 round in the node) | Stays; it is generic over items |
| Job `rule1` (spare rule 1) | Its bottom-up sizing and the import's capacity mode are what the slot builder and E1 need. Let it land; its spare amounts become T-only |
| Job `kickcap` | Its rule is option (i′) of section 4, and has the freeze of 4.4. It waits for the owner's answer on the bid, which then applies at every shared payout |
| #297 (shared slots) | The same shape; its reservations are taken into stage 1 (7.3) |

## 7. Shared slots on the same design: #297 checked, readings (a) and (b)

### 7.1 What this study checked in #297

- **Its figures.** M4's funding 601,787 = 401,783 + 200,000 + 4 (N_AB has three outputs: 210 vB, 21 sat against 17); the output into N_AB 400,767 = 2 × 100,253 + 200,000 + 240 + 21; the stock's payout (200,000 − 17 − 240)/2 = 99,871; the G1 payout (400,767 − 17 − 240)/2 = 200,255; the distribution's 200,381 / 200,380 / 100,380. **All reproduce.**
- **"A running solo factory cannot become shared"** (#297 6.4). Confirmed, and it holds in **every** reading: a slot's output (channel or leaf kickoff) is locked to the host and its one member and signed into the node above. A second member enters only by re-signing that node, where the old version stays valid. So reading (a) does not make "first stage" an on-chain conversion either.
- **"C-16 disappears."** Confirmed: X has no leaf kickoff, so no output for C-16's payout. The output into N_AB is an ordinary tree payout under I1 + I2, and F-1 stays (#297 4.2).
- **TRUC** (#297 4.1). Confirmed with one addition: the release of 3.5 must be listed with the commitments and steps as an nSequence-1 spend of a last-node output.
- **What #297 does not cover.**
  1. **The bid rule.** #297's coverage tables assume the member can bump each payout. Under the cap of section 4, a buyer near its coverage is as freezable as a solo member near its channel; an unsold shared member is not (4.2).
  2. **The kind field.** #297 6.3 item 1 reuses record 52 (value 3); this study proposes a separate slot-kind record and builder version 3 instead (6.3, D-sololeaf-9).
  3. **Groups and the split rule.** #297 does not say how the split rule keeps a group in one node (6.3, D-sololeaf-10).
  4. **E2's domain.** E2 inherits E1's bound: the import must accept each member's capacity and the stock in capacity mode at the terms' rate. E2's vectors need the same edge cases as E1's.
- **Not checked:** #297's stage-2 sale figures (sections 3.1 beyond G2, 5), units and coverage were read, not recomputed.

### 7.2 Readings (a) and (b), and where X sits

| | (a) every slot a leaf kickoff + leaf transaction, K ≥ 1 | (b) per position: a bare channel, or a leaf kickoff + leaf transaction for K > 1 | **X: one slot form, siblings on the last tree transaction** |
|---|---|---|---|
| Owner's "a slot holds either" | yes, one form | yes, two forms | **yes, one form** |
| Solo saving against T, per member | 803 | 1,309 | **1,309** |
| Solo path, payment slack, placement | as T: n = 5, 52 blocks, 40 | as X | **n = 3, 40 blocks, 28** |
| The M2 frontier at the leaf kickoff's output (#215's kickoff payout) | kept, for every slot | kept for shared | **none** |
| C-16 (the shared leaf kickoff's payout) | kept | kept | **none** |
| A multi-signer transaction between a member and its original channel | the shared leaf transaction | the same | **none** (#297 0) |
| Independent second build | native for every K (the import builds leaf pairs) | E1 for solo; native for shared | E1 for solo; **E2, unproven,** for shared |
| Converting a running solo slot to shared | no | no | no |
| Format now | K per slot | kind and K per slot | kind per member (6.3), solo only accepted |

**Judgement [R].** X is reading (b) with the shared form made the same as the solo form. It keeps (b)'s solo figures, removes (b)'s two forms, and removes the two frontiers (a) keeps. Its one disadvantage against (a) is the second build for shared slots (E2). That is a reason to run E2 before stage 2, not a reason to keep a leaf pair in every solo slot now.

### 7.3 What stage 1 reserves now

#297's nine items (its 6.3), as amended here, plus three. None changes an all-solo factory's bytes.

1. **The kind field:** the slot-kind record and builder version 3, not record 52 (6.3).
2. **Child kinds in the builder:** node, channel, stock (or units); stock unused in stage 1.
3. **Output order on a last node:** member order, each group's stock immediately after its channels [S 1242/1:713-731].
4. **The payout-capacity definition:** channel outputs plus the share of each stock under the output (D-sharedexit-4). For solo slots a spec sentence, not code.
5. **Key indexes:** channel key index 0 for the original channel, 1 and up for bought channels; a distinct index for stock aggregates, so a one-slot node's input script never equals its stock's.
6. **Several channels per member** in the journal, the exit bundle, the exit-cost display and the payment allowance; solo uses one entry.
7. **nSequence 1 on every pre-signed spend of a last-node output**, the release included (3.3, 3.5).
8. **Limits:** `GZ_SIGN_MAX_ITEMS`, the node's output count, `GZ_TREE_MAX_NODES` (#297 6.3 item 8).
9. **Numbers kept free:** round purpose 2, message kinds 320-383, a bundle step kind for a sale step, a journal record "stock bound to txid" (added to `gz_journal_type_known` when used).
10. **The split rule keeps each group in one last node, in contiguous positions** (6.3).
11. **The commitment's nSequence derived from the builder version**, independently in the channel engine and the signer (3.3).
12. **E1's receipt bound,** with E2's to be added beside it (6.1).

## 8. Trying to break it

Strongest first.

1. **Time to a working product.** T's code is largely merged (#247, #261, #276, #282); `rule1` and `kickcap` are running. The slot design means one more SAFE spec and code round on the money path. *Answer:* it deletes more than it adds, and every later piece gets smaller. But the delay is real (D-sololeaf-7).
2. **The prefix check might not hold, or hold too narrowly.** If E1 shows any byte differing, the solo slot loses its independent second build for the last level. Terms below E1's domain are refused (6.1). *Answer:* E1 first; if it fails, stop and re-decide (D-sololeaf-2).
3. **The freeze (section 4).** Under the cap a near-full coinless member can be held for free while fees stay above 1.1 sat/vB, or 0.22 with a long child. *Answer:* it takes no balance, and the owner chooses between waiting, paying automatically and paying by choice (D-sololeaf-4). It exists in kickcap's build today, at a higher price.
4. **The host's stake at E is smaller.** An abandoned member nets about 1,300 sat less at the shared stops (5.4), and the opt-in reserve covers only the member's own state unless raised to `C_factory`. *Answer:* the owner chooses (D-sololeaf-5).
5. **A sibling can put my channel on chain**, after which a revoked host commitment needs no preceding tree step. *Answer:* in T the host can publish my whole path at any time anyway; the watch interval never counted on the extra steps (3.4).
6. **The shared last transaction's child slot** (3.3). *Answer:* nSequence 1 on every pre-signed spend of a last-node output, derived independently by channel engine and signer (D-sololeaf-3).
7. **A pin on a shared payout by a sockpuppet sibling** (revsolo, not covered): section 10.
8. **Upstream divergence.** The design-2 tree is no longer upstream's shape. A later re-import must pass E1 (and E2), or upstream adds the options.
9. **Old software restoring a slot factory.** Refused by name, or as an unknown even record by rule-1 builds (6.3; RS-7).
10. **A mixed proposal before stage 2.** Refused, reason 9, before any nonce (6.3; RS-5).
11. **Wider last nodes.** One exit puts every sibling slot on chain. Siblings lose only end-date surplus (3.4); a sibling stock keeps selling (#297 8, item 2).

Nothing found here makes the slot design unsound. Points 1 and 2 could make it the wrong choice *now*; points 3 and 4 are for the owner.

## 9. Recommendation, order of work, tests

**Recommendation: one slot design, X.** Stage 1 builds solo slots for every new design-2 factory, with the stage-2 reservations of 7.3 in the format; T stays for INTERIM and already-saved trees. Stage 2 adds shared slots after E2. **The bid rule is the owner's** (section 4); stage 1's exit engine takes whichever is chosen.

Order of work:
1. **Let `rule1` land** for its bottom-up sizing and capacity-mode import. Kickcap waits for the owner's answer on the bid.
2. **E1 first** (a unit test, no signet coins): the import in capacity mode with c′ and S_min, the distribution wrapper extended, cut with the assertions of 6.1, compared byte for byte with the solo-slot model. T1 shapes from 3 to 16 members at R = 0.1, 1 and 10 sat/vB, 23 and 64 members, and the domain vectors. **Gate: identical, or stop.**
3. **One SAFE spec PR.** `exit.md` 3.1, 4.2 (n = D_S + 1), 4.4 (placement; `host_spare_by` and S_spare go), 5.5, 5.10, 6.4 (the chosen bid rule), 11.4; `channel.md` CN-3a, 4.1, the D3 note; `safety-rule.md` C5, C8, 12 (the gate's B0-3 condition: a slot tree, or a held kickoff payout for a saved T tree), 13; `terms.md` 4.1, 4.2, 4.2a; `messages.md` the slot-kind record; `journal.md` builder version 3.
4. **One SAFE code PR**, the pieces of 5.6, one commit each.
5. **E2 before any stage-2 code** (#297 6.2).

**Tests.** Every one asserts amounts and txids, and who can spend.

- **E1** with its mutants and domain vectors (6.1).
- **RS-1, the M2 case.** Regtest: the host publishes m's path to the last tree transaction and stops, during a spike (`-blockmintxfee` as RD2-15a). Coinless m with **b = 100,000** and no host commitment published sends the channel payout with an own-output child of exactly ⌈10 × 235⌉ − 13 = 2,337 and nets exactly 97,663. No input from m's wallet is spent.
- **RS-2, a sibling's commitment cannot take the child slot.** A sibling broadcasts its commitment while the last tree transaction is unconfirmed; it is refused as non-BIP68-final, and m's anchor child then confirms the node.
- **RS-2b, the release cannot take it.** The host broadcasts m's signed release at b = 0 while the last tree transaction is unconfirmed; it is refused as non-BIP68-final.
- **RS-3, the pinned shared transaction at E.**
  - b = 30,000: m's root-output payout replaces the host's pin within the rule, and m gets exactly 100,253 less its child.
  - b = 100,000: under the chosen rule, m's wallet spends exactly what the rule allows (0 under (i)); after the pin mines, m gets 100,000.
- **RS-3c, the fee drop.** The host pins N at E with the cheapest package of 4.3 for the chosen rule, re-pinning when replaced; fees fall stepwise by `-blockmintxfee`. Assert the exact block at which m is paid, m's spend from b, and the host's own-coin spend, against 4.3's row.
- **RS-4, a sibling's exit.** m's channel works on chain; payments continue; at E, m gets exactly 100,000 from the channel payout, or exactly b from the host's forcing before `host_force_by(m)` = E − 16.
- **RS-5, refusals at signing.** Each is refused with its reason, and nothing is signed: a channel output 1 sat short or over; a spare output; a leaf kickoff; any script path on a channel output; a member commitment whose nSequence is not 1; a release whose nSequence is not 1; a missing channel payout; a payout paying the host; record 52 present; a slot-kind record with any non-zero entry.
- **RS-6, the nSequence bit (L5).** A wallet holding a rule-1 factory and a slot factory: the signer signs the member commitment with nSequence 0xFFFFFFFE for the first and 1 for the second, and refuses each with the other value; nothing is signed on refusal.
- **RS-7, old software (L4).** A slot factory's journal restored into a rule-1 build is refused (unknown even record). A slot journal whose builder version is set to 4 is refused by a stage-1 build with "this factory needs newer software". In both cases no record is written and no money moves.
- **The gate.** A slot factory credits only when the member holds every payout of its path.

## 10. What revsolo listed as not covered

- **Pins on shared payouts by a sockpuppet sibling.** A sibling (the host in disguise) puts a 1,000-vB child on the G1 payout, taking its one TRUC slot. The payout itself pays m 100,253 when it mines, so this is a delay, never a loss. To evict the child, m must outbid it by sibling eviction; how much of b that bid may spend is section 4's rule, and under (i) or (iii) a near-full member waits. T has the same at G0 and G1. In T a coinless member's own leaf does not help against a pin above it either: its leaf kickoff spends the depth-1 output, which is on chain only once the pinned level confirms [R]. So the slot design loses no fallback T had.
- **The host forcing many members in the shrunken placement.** The placement counts levels, not members: 40 blocks at 64 members against 196. Volume is small: the whole 64-member tree plus 64 commitments is under 40,000 vB, a few percent of one block. Each last node's one child slot does not limit forcing, because the commitments wait for their node to confirm (nSequence 1). What remains is the host's own reorg margin, M_host (8 blocks), which now carries all the slack the spare's 144 blocks used to add. It is the host's risk only: a member is never harmed by a late force (3.2, race 1).
- **Rotation, laddering and the tower under the slot design.** Rotation and laddering spend the funding output and are unchanged (`04-rotation-laddering.md`). The exit bundle loses its step kinds 2 (leaf kickoff) and 3 (leaf) for slot factories and gains none in stage 1; stage 2 needs a sale-step kind (7.3, item 9). The penalty path the tower watches is unchanged. Not studied further.
- **How a shared leaf sits under the slot design's node.** Answered by X: as a sibling stock, not a leaf pair (section 7).
- **The payout oracle (#508, B5).** Still to land; covers solo channel payouts once normalised (6.1). Stage 2's stock payout is a tree payout with zero payout capacity, which the oracle would cover only if its multi-member split matches #297's D-sharedexit-4 rule [R].
- **#247's line counts.** Checked in fix round 1 from the merge commit: 878 lines added and 123 removed in 17 product files (5.6).

## 11. Decisions, tagged

- `D-sololeaf-1 [OPTIONS] The one-member slot — designer: a plain timeout tree whose "leafmost outputs" are the channels, with an nLockTime alternative on each (1242/1:335, :351, :424-442); his wide leaf puts channels and stock side by side on one transaction (1242/1:713-731); owner 2026-12-17: solo is the first stage of shared leaves, a leaf slot holds either — options: X (one slot form: channels, and for a shared group a stock, as siblings on the last tree transaction; solo = no stock); (a) a leaf kickoff and leaf transaction for every slot, K ≥ 1; (b) per position, a bare channel or a leaf pair; T kept — choice: X, stage 1 solo, stage 2 shared: it keeps one slot form as the owner requires, saves 1,309 sat per member against (a)'s 803, shortens every path by two transactions, and has no leaf-kickoff frontier (M2) or C-16 payout; no reading converts a running solo slot to shared, so (a) buys nothing there; T stays for INTERIM and saved trees — revisit if E1 fails, if E2 fails and the owner will not accept a vector-only second build for shared slots, or if the owner restates the slot rule.`
- `D-sololeaf-2 [OPTIONS] The independent check for solo slots — the import cannot build the shape (leaf pairs always) — options: (a) the prefix rule E1 (capacity mode with c′ = c − S_min − fee(1) − fee(2) − 480 and stock S_min, the cut with exact assertions on 2·n dropped nodes, their labels and outpoints, and the parent remap, then today's patch and compare); (b) a vector-only second build; (c) ask upstream for a channel-leaf option — choice: (a), gated by E1 and its mutants; (c) as an owner hand-off; (b) only if (a) fails — revisit at E1's result or an upstream re-import.`
- `D-sololeaf-3 [CRITICAL] nSequence 1 on every pre-signed spend of a last-node output — in the slot design a sibling's commitment (0xFFFFFFFE today, channel.md 4.1) or the host-completable release spends an output of a transaction other members need confirmed, and could take its one child slot — options: nSequence 1 on the member commitment and the release, derived from the factory's builder version independently in channel engine and signer, a mismatch refused; accept a bounded pin like the P2A's — choice: nSequence 1, as exit.md 5.5 mitigation 1 already requires; no cost, since CN-5 already waits for confirmation — revisit never while the slot design stands; it is a condition of it.`
- `D-sololeaf-4 [OPTIONS] The end-date bid against a competitor — owner 2026-12-17: the bid capped at the host's share, approved without the freeze being shown; T today: #247's 25% at the kickoff payout, kickcap's limit in progress — options: (i) the cap only (never spends b; a near-full coinless member can be frozen for free while fees stay above 1.1 sat/vB, 0.22 with a long pin child); (i′) kickcap's build (the cap or the uncontested fee, whichever is larger; a freeze costs the host about the member's own fee); (ii) 25% of the whole payout automatically (a freeze costs the host about 25,000 sat and is impossible below 21.5 sat/vB; the wallet may spend up to 24,810 of b without asking); (iii) the cap automatically, and up to 25% by the member's own action (as (i) unless the member acts; nothing of b spent without it) — choice: none here; for the owner, with section 4's figures. Interim: no slot code exists, and kickcap's (i′) stays as built for T. Of the three, (iii) is the only one that neither spends b without the member's action nor leaves a freeze the member cannot end; it needs a screen and an awake member; revsolo proposed (ii) as the interim default — revisit at the owner's answer.`
- `D-sololeaf-5 [OPTIONS] The host's stake and the opt-in reserve — designer: "the LSP always has something to lose at the timeout" (1242/1:386); S: an abandoned member nets 1,309 sat less at the shared stops than in T, "below b after fees" stays (5.4), and the opt-in reserve at C_leaf no longer covers every stop (C_factory 3,235 against 2,337 at 10 sat/vB, T1-4; 28,698 at 64 members) — options: accept and say so on the join screen; size the opt-in reserve at C_factory; a minimum per-member surplus in the tree — choice: accept, show both figures (exit.md 5.10 already names them), and offer the reserve at C_factory where the member opts in; the owner may prefer a surplus — revisit if signet shows hosts abandoning members at E.`
- `D-sololeaf-6 [OPTIONS] Solo and shared slots in the full 1.0 — owner 2026-12-17: a leaf slot must hold either; solo is the first stage — options: one slot design with a per-member slot kind in the format from the first build, stage 1 accepting solo only, mixed factories normal from stage 2; a per-factory kind (the first round's choice, which contradicts the owner); solo only — choice: the first; a slot's kind is fixed at creation and changed at renewal, in every reading, because a running slot cannot gain a member without re-signing the node above — revisit if the owner meant live conversion, which needs a replaceable leaf (03).`
- `D-sololeaf-7 [OPTIONS] When — options: now, before more is built on the leaf pair (rule1 lands, kickcap waits for the bid answer, E1, one spec PR, one code PR); after a first design-2 signet milestone on T; never — choice: now, pending the owner: every piece built on T's leaf pair (the tower blob, the B0-3 gate, vectors, regtest, rotation's release) is work the slot design would delete — revisit if the owner needs balances on signet within days, in which case T ships first and stage 1 follows before any production network build.`
- `D-sololeaf-8 [CRITICAL] E1's domain — c′ = channel_sat − 1,026 − fee(1) − fee(2) must be at least 546 for the import; rule 1 accepts channel_sat 546 and tree_feerate up to 1,000,000 sat/kvB — options: refuse such terms on receipt; fall back to a vector-only second build for them; raise rule 1's minimum channel_sat — choice: refuse on receipt (terms 7, step 5), underflow checked, no fallback, vectors at 546, 1,601, 1,602 and R = 1,000,000 (revsolo D-revsolo-3) — revisit if small channels or extreme rates are wanted.`
- `D-sololeaf-9 [DEVIATION] The kind field — #297 6.3 item 1: record 52 value 3 with a per-slot list; first round: record 52 value 2 — options: a new slot-kind record (one u8 per member) plus tree_profile builder version 3, record 52 absent; record 52 values — choice: the new record and version: record 52 means the spare's amount rule, and overloading it hides a format change from older software, which with a new even record refuses by name and fails closed (RS-7) — revisit if the proposal format is versioned as a whole.`
- `D-sololeaf-10 [UNCLEAR] Where a shared group sits — designer: each group's channels and stock on one transaction (1242/1:713-731); #297: silent on the split rule; terms.md 4.2 splits by member count only — options: the split rule keeps each group in one last node at contiguous positions, written now; decide at stage 2 — choice: write it now (it binds nothing while every kind is 0, and stage 2 then changes no all-solo bytes) — revisit at stage 2's spec.`

## 12. What this study did not check

- **No code was built or run.** Every figure is [X] from the study's calculator or [R]. E1 and the vectors must fix them.
- **The prefix rule is unverified**, in particular the import's distribution in capacity mode and its exact bounds at every rate and shape.
- **The host's commitment cost** (308·r − 20) is fitted to `SPARE-LIQUIDITY.md` 7's three figures, not derived.
- **Replacement and TRUC behaviour** in section 4 (incremental relay 0.1 sat/vB, package replacement of a parent and its child, sibling eviction) was reasoned from BIP 431 and `exit.md` 5.5, not run. RS-3c must fix the figures.
- **Kickcap's build** was read in its working copy on 2026-12-17; it may change before it is pushed.
- **#297's stage-2 figures** beyond G2 (sales, units, coverage) were read, not recomputed.
- **The effort estimate** of 5.6 is not measured.
