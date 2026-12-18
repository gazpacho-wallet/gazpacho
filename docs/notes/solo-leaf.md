# One leaf-slot design, solo first: design study

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Design study, 2026-12-17, job `sololeaf`; fix round 1 (review revsolo), fix round 2 (review revsolo2, with E1's result from job soloe1 and #297's D-8); fix round 3 (revsolo2's re-check RM1-RM3 and RL1-RL3, with E2's result from job soloe2); fix round 4 (revsolo2's final re-check F1-F3: the raised pin, and no default rule). **No product code, no spec change.** Lane: SAFE (it proposes changes to the tree, the member's checks, the payouts and the exit engine; nothing here is built or adopted). For the owner's decision; the one-page summary is in the coordinator's review folder.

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

This is #297's shape X. **The solo slot is X with no stock.** It is what the first round of this study called S, unchanged in bytes. Stage 1 builds solo slots; stage 2 adds the stock, the sale round and several channels per member. **The format can express mixed factories from the first build:** the proposal names each member's slot kind, and stage 1 accepts the solo kind only (D-sololeaf-6, -9). **But E2 (job soloe2) shows that an independent second build of a mixed factory exists only in a narrow case:** shared slots of exactly two members, one slot per last tree transaction, in the few layouts the import can reach (3 of 8 at 4 members, not #297's M4; 7 of 128 at 8), and the distribution of a mixed or multi-stock tree never matches. Every other mixed factory would rest on vectors alone, or must be refused (7.1, D-sololeaf-6).

**Why this shape (section 7):**
- **The designer draws it.** For shared slots: channels and stock as sibling outputs of one transaction [S 1242/1:713-731; 1143/16:39-60]. For one member: his plain timeout tree, whose "leafmost outputs" are channels [S 1242/1:335].
- **Reading (a), a fixed leaf kickoff and leaf transaction for every slot, is dominated.** That is today's T, generalised. It saves 803 sat per member against T's funding, where the solo slot saves 1,309. It keeps two more transactions on every path, and it keeps the leaf kickoff's output (the frontier #215's kickoff payout patches). It does not make a running slot changeable either: a fixed transaction cannot be replaced.
- **The real alternative is #297's D-8 (b)**: a replaceable, timed state over every slot (7.4). It is the only way a slot can change kind while the factory runs.

**What the solo slot gives** (sections 3 and 5):
- funding 1,309 sat less per member at 0.1 sat/vB;
- a third of the signing items: 10 against 30 in T1-4, and 170 against 490 at 64 members;
- paths two transactions shorter, and leaving alone 5,100 sat cheaper at 10 sat/vB;
- 12 blocks less payment slack, and the end date 156 blocks closer to the wind-down on signet.

Every output on every path has an end-date payout that pays the member from its own output. **No rule and no stop takes any of the member's balance** (3.2, 4.3). What is at stake is time, and the ordinary fee.

**What it does not give, stated plainly:**
- **The ordinary fee comes out of the payout.** With no attacker, under every bid rule, a member with no coins of its own pays its end-date fee from its payout: 5,290 sat below its balance at 20 sat/vB, and 2,337 at the channel payout at 10 sat/vB. This is the same as in T, and 1,309 sat worse at the shared stops. The opt-in host reserve covers every stop only if it is raised to C_factory: 3,235 against T's 2,337 at 10 sat/vB (5.4).
- **The end-date freeze (section 4).** The owner approved, on 2026-12-17, capping every end-date bid at the host's share. The freeze was not shown at that time. Under the cap, a member with no coins whose balance is near its full channel can be held back by a cheap host pin. In T1-4 at b = 100,000 the cap is 253 sat. In a fee drop from 20 to 0.16 sat/vB, such a member waits:
  - **6 days** at Bitcoin Core's 0.1 sat/vB relay floor, for 222 sat of the host's own coins;
  - **5 days** at a 1 sat/vB floor, for nothing.

  It loses none of its balance. **This goes back to the owner** with six rules compared (4.2 to 4.3d). Job `kickcap`'s build (#298) has the same effect today, one level lower; as the program runs today it never knows the balance, and a free pin holds while fees are between 0.22 and 1.34 sat/vB (4.4).
- **The free hold, under every rule (4.3c, fix round 4).** Under every rule with a ceiling, a member who has no coin and nobody at the screen can be held for free, by the host or a stranger, until fees fall to about a quarter of their highest level (or lower: 0.41 sat/vB under (i) and (iii) at full balance). If fees stay level or rise, that is indefinitely. It costs no balance. It ends when fees fall, when the person chooses to pay (about 1,167 × the fee rate: 5,609 sat at 5 sat/vB, 23,114 at 20, and not possible within 25% above about 21.7 sat/vB), or when a coin arrives. Under (iv) it applies at every balance; under the share-based rules (i), (i′), (iii) and (iv-s) only near full balance below about 21.7 sat/vB, and at every balance above it; under (ii) only above 21.7. A raised pin costs its sender nothing until fees fall to it. No bid rule removes it; the sound structural options and their costs are in 4.3d.
- **The second build** is the prefix rule, and **E1 passed** (job soloe1, 2026-12-17): 96 configurations, 2,556 tree transactions and 288 distributions, all byte-identical. It holds down to the import's own floor on small channels: 1,470 to 1,630 sat at 0.1 sat/vB. Terms below that floor are refused on receipt (6.1, D-sololeaf-8).

**What would make it a mistake** (section 8):
- E2 (#297's check for the stock) passed only in part (7.1): if the owner will not restrict shared slots to two-member pairs in the import's layouts, nor accept vectors alone for the rest, shared slots have no second build;
- the owner wants a slot changeable while the factory runs (question 1 (b));
- the owner values a working signet product this month above rewriting the money path once more.

**Two questions for the owner** (section 11):
1. **Is a slot's kind fixed when the factory is created, and changed only at renewal (a)? Or can it change while the factory runs (b)?** That is #297's D-8.
   - (a) is the slot design here: no added delay or machinery. A member who wants a different kind waits for the next factory, about a month, and uses an on-chain JIT channel meanwhile.
   - (b) puts a replaceable, timed state transaction over every slot from creation:
     - two more transactions on every path;
     - every payment and exit waits up to d_max (432 blocks, about 3 days, in 03's example);
     - old states must be poisoned;
     - it reverses owner decision 9.

     In return, kinds change, stock moves between slots, and chains are cut through, while the members under that state are online. A slot can only take in members already under the same state transaction (7.4).
2. **Which bid rule applies when a member's end-date payout is held back?** In every rule, with no attacker, the ordinary fee is paid from the payout automatically. The rules differ only against a pin.
   - **(i)** Cap at the host's share.
   - **(i′)** Kickcap's built rule: the larger of the share and the ordinary fee. As the program runs today, it does not yet know the balance.
   - **(ii)** 25% of the payout, automatically.
   - **(iii)** The cap automatically, more by the member's choice.
   - **(iv)** By itself the wallet never spends more than the ordinary fee it would pay at that moment with nobody attacking; more only if the person chooses. This is a hard ceiling on the total spent automatically, evictions and re-bids included, at every balance; it never spends the host's share above b automatically. Proved over balances 0 to 100% and falling, rising and calm fees (4.3a). Its cost is waiting: anyone can hold an away member for free, at any balance, until fees fall to about a quarter of their highest level, which in steady or rising fees is indefinitely (4.3c).
   - **(iv-s)** As (iv), but the wallet may also spend the host's share above b automatically, up to 25%. The member's own balance is still spent only up to the ordinary fee, but the total is not: a free decoy can make the wallet burn up to 25% of the payout from the host's share (4.3b).

   Section 4.3 gives the wait, the member's cost and the host's cost of each in falling and calm fees; 4.3b what each costs the host when it wants its share back; 4.3c every rule in steady, rising and falling fees, away and awake, against a holder that keeps raising its pin. **The owner approved (i) on 2026-12-17; until the owner answers, bid code keeps (i) or is not built** (D-sololeaf-4).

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

The same factory with m1 and m2 sharing a slot with a 200,000-sat stock (#297's M4; checked in 7.1). Its layout, a pair then two solo members, is one the import cannot reach, so it has no independent second build (E2, 7.1):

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

Rewritten in fix round 2 (revsolo2 M1, M2, M5, L1, L3); rule (iv) defined one way and proved, and the occupant rule changed, in fix round 3 (RM1, RM2, RL1); the raised pin and the structural options added in fix round 4 (F1, F2, FL1). All figures [X] from this study's freeze and ceiling calculators, on the model of 4.1.

### 4.1 The situation and the model

T1-4, solo slots, at E. m has no coins of its own and its balance is b = 100,000, its whole channel. Before E the host publishes m's depth-1 node N (167 vB, prefund 17, anchor 240) with a child on N's anchor, priced below the market: a pin. m's own way out is P1, the root output's payout (167 vB, prefund 17, anchor 240), which pays m 100,253. If N confirms instead, m drops to the channel payout and the host's commitment, each paying m b. So the host's share of P1, what m gives up if N wins, is 100,253 − b = **253 sat**.

**m's three children:**
- **anchor-only**, 65 vB: package 232 vB, fee 257, 1.108 sat/vB, nothing of m's;
- **own output**, 111 vB (`exit.md` 5.10): package 278 vB, fee 17 + x;
- **anchor and own output**, 153 vB (the size of `exit.md` 5.3's wallet child, here spending m's output in P1 instead of a wallet coin): package 320 vB, fee 257 + x.

Here x is what the child takes from m's output. Fix round 1 left out the third child (revsolo2 M1). For the same x it pays 240 sat more, so it is the child that counts against a pin.

**Relay.** m's package replaces the host's only if two things hold. It must pay at least the host's whole package fee plus the incremental relay fee on m's own size. It must also pay at a higher rate. Both relay floors are shown:
- **0.1 sat/vB**, the default from Bitcoin Core 29.1 (`exit.md` 5.8, NODE-1);
- **1 sat/vB**, on Core 28.x and 29.0, which `exit.md` 5.4 still allows for ("On Core 28.x and 29.0 servers the incremental fee is 1 sat/vB"). At this floor nothing below 1 sat/vB is relayed, so the market never clears below 1.

**The host's pin.** The host adds a child on N's anchor, in one of three sizes:
- 232 vB at 257 sat, paid entirely from the tree's prefunded fee and anchor, with no coins of the host's own;
- 320 vB, with one host coin added;
- 1,167 vB, the child padded to TRUC's 1,000-vB limit.

The host picks the size that holds m out at the lowest rate, because a pin holds until the market falls to its rate. Then it mines: N confirms, and m drops to the channel payout. That payout pays b, less its own ordinary fee while the market is above 1.34 sat/vB. "Host" in the tables means the host's own coins beyond the tree's prefunded 257 sat. They are spent only when its pin mines.

**The member's wallet.**
- **Awake:** someone answers the wallet's question.
- **Away:** the wallet runs, but nobody answers, so only automatic bids happen.
- **Not running:** the wallet bids nothing, under any rule.

Once a competitor has been seen, the rule's limit applies until P1 confirms, so the host cannot reset it by letting its pin drop out of the mempool.

**With no attacker, under every rule, the ordinary fee comes out of the payout.** The wallet pays at once the least that gets P1 mined at the estimate (5.4's budget). At 20 sat/vB that is 5,543 sat, so m nets 94,710: 5,290 below b. Below 1.108 sat/vB the anchor alone pays the fee, and m nets 100,253. The rules below differ only when there is a contest.

### 4.2 The rules

**Rule (iv), defined one way (fix round 3, revsolo2 RM1).** The sentence it must make true, in every state and at every balance:

> By itself the wallet never spends more than the ordinary fee it would pay at that moment with nobody attacking; more only if the person chooses.

So under (iv), whenever the wallet signs a child on a payout without the person's answer, the child takes from m's output at most **o(r)**: the least that gets that payout mined at the current estimate r with nobody attacking (4.1; 0 at or below 1.108 sat/vB, 5,543 at P1 and 20 sat/vB, 440 at the channel payout and 2.5). The ceiling bounds the **total** spent automatically, not a share of the payout, and **it is never raised by the host's share**: the wallet spends nothing from the money above b unless the person chooses. Section 4.3a proves the sentence over balances, fee paths and repeated evictions, and gives what it costs in waiting. The variant that also spends the host's share automatically is (iv-s), below; it is a separate option, not a reading of (iv).

| Rule | Automatic limit on x in a contest | More by the member's own action |
|---|---|---|
| **(i) the cap only** (approved by the owner on 2026-12-17) | the host's share: 253 | no |
| **(i′) kickcap's rule, as built** (#298) | the larger of the share and the ordinary fee, never above 25% of the payout (25,063) | no |
| **(i′) as the program runs today** | the ordinary fee only. The program never tells the exit engine b: `gz_xe_set_owed` is called only by tests (D-kickcap-2), so the share counts as 0 | no |
| **(ii) 25% automatically** | 25,063 | — |
| **(iii) the cap, plus the member's choice** | 253 | up to 25,063 |
| **(iv) the ordinary fee, plus the member's choice** | **o(r) at the moment of signing, never more**, with the anchor-and-own-output child; never above 25% | up to 25,063 |
| **(iv-s) as (iv), plus the host's share automatically** | the larger of o(r) and the lesser of the share and 25%: (i′)'s built limit | up to 25,063 |

**When may the wallet spend the host's share automatically?** The money in m's output above b is the host's channel balance, not the member's. If P1 mines, m receives it; if the host's node and then its commitment win, the host gets it back. Put neutrally:
- **Under (iv), never.** The host can recover its share by outbidding m's ordinary fee, at about that fee's cost (table 4.3b). m still gets at least b less o. Anyone can hold m when o is small (4.3a).
- **Under (iv-s), always, up to the lesser of the share and 25%.** The member's own balance spent is still at most o: x beyond the share is at most o. But the total spent automatically is no longer bounded by o, so **the sentence above holds for the member's balance only, not for the total**. A decoy can make the wallet burn the host's share to fees at no cost to whoever sends it (4.3b), and the host recovers its share only at a cost up to the 25% ceiling at two levels (table 4.3b).

### 4.3 The attack through a fee drop, and at a calm end date

**The fee drop.** Fees at E are 20 sat/vB and halve every day: 20, 10, 5, 2.5, 1.25, 0.63, 0.31 and 0.16 on day 7. The host pins N at E with its best pin for each rule. "Member" is m's result against b, at b = 100,000.

| Rule | Floor | Host's pin: fee / vB (rate) | Away member: days waiting / member / host | Awake member |
|---|---|---|---|---|
| No attacker (every rule) | either | — | 0 / −5,290 / 0 | the same |
| (i) cap only | 0.1 | 479 / 1,167 (0.41) | **6 / 0 / 222** | no option |
| (i) | 1 | 257 / 232 (1.11) | **5 / 0 / 0** | no option |
| (i′) built, and as run today | 0.1 | 5,769 / 1,167 (4.94) | 3 / −440 / 5,512 | no option |
| (i′) | 1 | 5,481 / 1,167 (4.70) | 3 / −440 / 5,224 | no option |
| (ii) | either | none holds below the market | 0 / −5,290 / 0 | the same |
| (iii) | 0.1 | as (i) | 6 / 0 / 222 | against a holder that raises its pin (4.3c): 23,114 on day 0, 11,444 on day 1, 5,609 on day 2, 2,692 on day 3, 1,233 on day 4, 510 on day 5 |
| (iii) | 1 | as (i) | 5 / 0 / 0 | 23,402; 11,732; 5,897; 2,980; 1,521 on day 4 |
| (iv), and (iv-s) at b = 100,000 | 0.1 | as (i′) | 3 / −440 / 5,512 | waiting is cheaper: against a raising holder, ending it costs 23,114 on day 0, 11,444 on day 1, 5,609 on day 2 |
| (iv), and (iv-s) at b = 100,000 | 1 | as (i′) | 3 / −440 / 5,224 | the same; 23,402 on day 0 |

The −440 is the channel payout's ordinary fee on day 3, at 2.5 sat/vB, after N mines. In the drop (iv) and (i′) coincide at b = 100,000, because o is above the 253 share from day 0.

**A calm end date.** Fees at E are 1 sat/vB and drift to 0.1 over the week: 1.0, 0.8, 0.6, 0.4, 0.3, 0.2, 0.15, 0.1. With no attacker, the anchor alone gets P1 mined on day 0, and m nets 100,253.
- **At a 0.1 floor.**
  - Under (i), (i′) as built, (iii) and (iv-s), at b = 100,000, a 479-sat pin (222 of the host's own coins) holds **3 days**.
  - Under **(iv)**, and (i′) as the program runs today, o is 0 below 1.108 sat/vB, so the bid is the anchor only, and a **free** 257-sat pin over 1,167 vB holds **5 days**. Neither m nor the host spends anything; when the pin mines, m drops to the channel payout, which also needs only its anchor.
  - Awake, under (iii), (iv) or (iv-s), m ends it at once for about 941 sat on day 0 against a holder that raises its pin to just below the market (4.3c).
  - Under (ii) nothing holds.
- **At a 1 sat/vB floor**, nothing holds under any rule. The market cannot fall below 1, and m's anchor package at 1.108 is above it.

**Reading the tables.**
- **No rule lets the host take any of b.** What changes is the wait, and who pays the fee.
- **(i), and (iii) when away**, let the host freeze a full-balance member for 5 or 6 days, for 0 to 222 sat of its own coins.
- **(i′), (iv) and (iv-s)** make a freeze in a high-fee market cost the host more than the member would have paid to leave: 5,512 against 5,290. The host in effect pays the member's exit fee to delay it, and the member ends 440 below b instead of 5,290.
- **In a calm market at the 0.1 floor**, (iv) allows a free 5-day hold of an away member; (i′) built, (iii) and (iv-s) allow a 3-day hold for 222 sat at b = 100,000, and none below it.
- **(ii)** prevents any hold below about 21.7 sat/vB. The member always pays the market fee at once, as with no attacker. Above 21.7, (ii) is held too (4.3c).
- **These tables are for falling and calm fees.** In steady or rising fees every rule's hold of an away member lasts until fees fall to about a quarter of their highest level, or lower (4.3c).
- **The 25% ceiling.** Above about 90 sat/vB, 25% no longer reaches the market under any rule, attacker or not.

### 4.3a Rule (iv) proved, and what the ceiling costs in waiting

**The argument [R].**
1. On m's path exactly one payout finally pays m: P1, or, if the host's node wins, the channel payout (or the host's commitment, which m pushes from its own output in it). A child of a payout that never confirms never confirms, and an evicted child pays nothing. So what m spends in the end is the fee of the one child that mines on the one payout that pays it, however many children were signed, evicted and re-signed before.
2. Under (iv) every child the wallet signs by itself takes at most o(r) at the moment it is signed, with r the highest estimate from at least two servers not run by the host's operator (4.6 item 2). A re-bid replaces the earlier child; it is again capped at o(r) of its own moment.
3. So the total spent automatically is at most o(r) of the moment the mined child was signed: exactly the ordinary fee the wallet would have paid at that moment with nobody attacking. More only if the person answers.

**The check [X].** The calculator plays every host pin it can find: three pin sizes (232, 320 and 1,167 vB) at every fee up to the ceiling; the host re-pins after every eviction, up to 200 times a day; m may send any evicting package within its limit; the host keeps the pin that holds longest. It ran each balance b = 0, 25,000, 50,000, 75,000, 99,000 and 100,000 (0, 25, 50, 75, 99 and 100% of the channel) on three fee paths, the drop above, a rise (1, 2, 4, 8, 16, 20, 20, 20 sat/vB) and the calm week, at both relay floors, with P1's anchor free (a competitor, the host's node) and taken (an occupant child on P1). **In all 336,540 runs, m's spend never exceeded o on the day it was paid; the largest excess was 0.**

**Results under (iv); every row is identical at all six balances.**

| Path | Floor | Competitor (host's node pinned) | Occupant on P1 |
|---|---|---|---|
| Drop 20 → 0.16 | 0.1 | 3 days; the 5,769 / 1,167 pin mines; m spends 0 at P1 and 440 at the channel payout (o there); host 5,512 | 3 days; the occupant pays 5,276 of its own; P1 mines with it and pays m, who spent 0 |
| Drop | 1 | 3 days; 5,481 pin; m −440; host 5,224 | 3 days; the occupant pays 5,026; m spends 0 |
| Rise 1 → 20 | 0.1 | against a holder that raises ahead of m's bid (4.3c): **held for as long as fees stay above 4.94 sat/vB**, still held after 30 days; m and host pay 0. (Round 3's "2 days, then m pays 1,023" was against a holder that re-pins only after an eviction) | the same, on a pin about 236 sat larger (round 3: 4 days, then 4,431) |
| Rise | 1 | no hold possible on this path, which starts at the floor; a rise that starts above 1 is held as at 0.1 (4.3c) | the same |
| Calm 1.0 → 0.1 | 0.1 | 5 days on a free 257 / 1,167 pin; m and host pay 0 | 5 days, free; P1 mines with the occupant at 0.2 and pays m in full |
| Calm | 1 | no hold possible | no hold possible |

**Evicted once or many times.** The host re-pinning after each eviction, or raising ahead of m's bid (4.3c), changes no spend above: each evicted child of m's pays nothing, and m's spend is set by the one child that mines. Re-pinning costs the host nothing until a pin mines; the rows are the host's best over every re-pin schedule tried.

**What the ceiling costs in waiting.**
- **Falling fees:** 3 days, at either floor, at any balance. m ends better off than with no attacker (−440 against −5,290), because the host's pin pays the fee.
- **Steady or rising fees, either floor (above 1 at the 1 floor):** held, for free, by the host or anyone, until fees fall to about a quarter of their highest level (4.3c). m spends nothing until then; when it is paid it pays the ordinary fee of that moment, which may be higher than at E if fees rose first. The ceiling is per moment; it does not promise the no-attacker total.
- **Calm fees, 0.1 floor:** 5 days, for nothing, by anyone (the anchor is keyless). Nobody pays; m is paid in full when the pin mines.
- **At a 1 sat/vB floor:** no hold in a week that starts at the floor; otherwise as above.

**(iv-s) on the same runs.** Where the share is at least what the host's pin needs, the wallet answers on day 0 from the share and nothing holds, **as long as fees stay below about 21.7 sat/vB** (revsolo2 FL1; above it the 25% ceiling no longer blocks a free pin, 4.3c): in the drop at b ≤ 75,000, m pays 5,543 (o) on day 0; in the rise and the calm week at b ≤ 99,000, m pays 63 against a competitor or 268 against an occupant on day 0. At b = 99,000 in the drop, and at b = 100,000 on every path, (iv-s) is as (iv), except the calm week, where the 253 share gives the 3-day, 222-sat hold of (i′) built.

### 4.3b The host's share: what each variant costs, and who pays

**The host recovering its share.** The host makes N win, then its commitment, so m gets b and the host keeps 100,000 − b. Its cost is its own coins in the pins that mine [X; the commitment package taken as 320 vB with a 240 anchor, R].

| Market at E | Floor | Under (iv): host's cost, any b | Under (iv-s), b ≤ 75,000 | (iv-s), b = 99,000 | (iv-s), b = 100,000 |
|---|---|---|---|---|---|
| 20 sat/vB | 0.1 or 1 | 12,305 | 62,434 | 12,305 | as (iv) |
| 1 sat/vB | 0.1 | 287 | 62,434 | 2,493 | 474 |
| 1 sat/vB | 1 | 653 | 62,434 | 2,906 | 906 |

- **Under (iv)** the recovery pays for the host whenever its share exceeds the cost: at every b below about 87,700 at 20 sat/vB, and below about 99,300 to 99,700 at 1 sat/vB. m always gets at least b less o. In a calm market a late host's penalty, the share it would lose to m, nearly vanishes.
- **Under (iv-s)** the wallet defends the host's share against the host, up to 25% at each of two levels: the recovery pays only below b ≈ 37,600. Above that the host's share goes to m, less the fees spent defending it.

**The decoy under (iv-s) (revsolo2 counterexample 1).** At b = 30,000 and 20 sat/vB, a pin of 23,339 sat over 1,167 vB, just under the market, makes m's wallet pay about 23,114 by itself against o = 5,543: 17,571 more, all from the host's share. m nets 77,139, still above b. **Whoever sends the decoy pays nothing**, because it is evicted; a miner gains. Under (iv) the same decoy makes m pay at most o and wait (4.3a).

**Neutral summary.** (iv) keeps the wallet's own spending at the ordinary fee and lets the host take its share back cheaply, at the price of free holds when fees are calm or rising at the 0.1 floor. (iv-s) closes those holds below full balance and makes the host's share hard to take back, at the price of automatic spending above the ordinary fee, up to 25% of the payout, that anyone can trigger for free.

### 4.3c The raised pin: how long a hold lasts when fees do not fall (revsolo2 F1, F2)

Fix round 4. Rounds 2 and 3 let the holder re-pin only after m's child evicted it. A holder that **raises its pin ahead of m's bid** does better, and the reviewer's finding holds in this study's own simulation [X, `hold.py`, outside the repo].

**The asymmetry.** The holder's package is up to 1,167 vB (N, or P1, plus a 1,000-vB child, TRUC's limit). m's is 320 vB (278 when P1's anchor is taken). A replacement must pay the old package's whole fee plus the relay fee on its own size. So to block a bid of x, the holder needs a pin fee of only about 257 + x − 32, spread over 1,167 vB:
- against m's ordinary fee, the pin's rate is about **0.25 to 0.27 of the market** (5,769 / 1,167 = 4.94 sat/vB at 20; 1,569 / 1,167 = 1.34 at 5; 449 / 1,167 = 0.38 at 1.5);
- a pin below the market never mines, so **the holder pays nothing** while it holds;
- a pin can be raised (a replacement of the holder's own child) but never lowered, so it holds until the market falls to the rate of the highest pin set: **about a quarter of the highest level the fees reached**, or lower (0.41 sat/vB under (i) and (iii) at full balance, whatever the level).
- **A free hold exists whenever m's limit is below about 1,167·r − 226** (competitor) or 1,167·r − 462 (occupant; m's child is then its own-output child only). With the 25% ceiling, 25,063, that is above about 21.7 sat/vB even for a member who answers.

**The run.** Each day the holder first raises its pin to the least fee that blocks every package m may send within its limit, as long as the pin stays below the market; m then bids. Thirty days; both relay floors; b = 100,000, 99,000, 75,000, 50,000 and 0; a competitor (the host's node, so only the host) and an occupant on P1 (anyone). It reproduces the reviewer's figures: under (iv) at full balance, a rise from 1 to 20 sat/vB is **still held after 30 days** on a 5,769 / 1,167 pin, and so are flat 20 and flat 5; the holder pays 0; the drop ends on day 3 with the host paying 5,512, as in 4.3.

Every rule's automatic limit is taken within the 25% ceiling (25,063), as in kickcap's build; without it the share-based rules would reach higher at low balances.

**Every rule, at b = 100,000, 0.1 floor.** "Held" means held for as long as the market stays above the pin rate shown; the holder pays nothing until then, and the pin's fee less 257 when it mines.

| Rule | Steady fees (flat 1.5, 5, 20; flat 25) | Rising fees (1 → 20, then flat) | Falling fees (20 → 0.16) | Awake: cost to end it at once, against a holder that keeps raising | Lower balances |
|---|---|---|---|---|---|
| (i) the share, 253 | held, pin 479 (0.41 sat/vB) | held, pin 479 (0.41) | 6 days; host 222 | no option | 99,000: held above about 1.3 sat/vB; b ≤ 75,000: no free hold below 21.7 sat/vB, held above it |
| (i′) built | held, pin 0.25 to 0.27 of the market (4.94 at 20; 6.13 at 25) | held, pin raised to 4.94 | 3 days; host 5,512 | no option | as (i) |
| (ii) 25% | no hold up to 21.7 sat/vB, m pays o at once; at flat 25, held on a 25,289 pin (21.67) | no hold (peak 20) | no hold | no option beyond 25% | the same at every balance |
| (iii) the share, more by choice | away: as (i) | away: as (i) | away: 6 days; host 222 | about 1,167·r − 226 from b: 1,525 at 1.5, 5,609 at 5, 11,444 at 10, 23,114 at 20; not possible above 21.7 | away: as (i) |
| (iv) o, more by choice | away: held, as (i′) | away: held, pin 4.94 | away: 3 days; host 5,512 | as (iii) | **the same at every balance** |
| (iv-s) o or the share | away: as (i′) | away: as (i′) | away: 3 days; host 5,512 | as (iii) | as (i) |

- **At a 1 sat/vB floor** the same holds whenever the market is above 1: the pin must be at least 1,167 sat (1 sat/vB) to relay, so a hold ends at the higher of 1 sat/vB and the pin rate. A week that starts at the floor cannot be held. Ending at once costs about 290 sat more (23,402 at 20).
- **An occupant** (anyone, on P1's keyless anchor) gets the same results at full balance under every rule except (ii), on a pin about 236 sat larger, and when it mines P1 mines with it and pays m in full. **Round 3's "the occupant must price P1 at the market" holds only in a falling market** (F2): the 50-sat re-occupy of round 2 is gone, the free hold in steady or rising fees is not.
- **No balance is lost** in any row. The hold ends when fees fall to the pin's rate (m is then paid, paying the ordinary fee of that lower market), when the person chooses to pay the amount in the awake column, or when a coin arrives with which m can pay it without its balance.
- **Ending it at once really ends that level.** Once m's package pays about 1,167·r − 226, any blocking answer must be a package above the market, which mines: at 20 sat/vB the host would pay about 85,232 to make N confirm. N then confirms and m is paid b from the channel payout, where the same game can start once more, at the host's commitment, with the share 0 [R]. A tree with more levels gives one such round per level.
- **Rounds 2 and 3's tables** (4.3, 4.3a) assumed a holder that does not raise. Their falling and calm rows stand; their "2 to 4 days" in a rise, and the awake costs 5,527 and 5,290 to 1, were against that weaker holder and are replaced by this table.

### 4.3d Is there a structural answer? (sound options only, not designed)

The hold comes from TRUC's 1,000-vB child and the rule that a replacement pays the whole old fee. No bid rule removes it below about 1,167·r. What is sound, with its cost:

1. **An automatic limit of about 1,167·r − 226** (the reviewer's option; about 4.2 × o at 20 sat/vB). A blocking pin must then sit above the market, so it mines at once: a competitor's host pays and m drops to the channel payout with b; an occupant pays and P1 pays m in full. Cost: against a free decoy, just below the market, m's wallet pays up to that amount by itself from its balance (23,114 at 20 sat/vB against o = 5,543), so the sentence of (iv) no longer holds. Within the 25% ceiling only up to about 21.7 sat/vB.
2. **Payouts that only their payees can bump** (no keyless anchor on m's payouts; m bumps from its own output). It removes the stranger occupant (F2), not the host's competitor pin on N. P1 pays m and its sibling, so a sibling can still occupy; the channel payout pays only m. Cost: a format change to every payout (vectors, E1 recheck), and the anchor-only child (65 vB, paid from the prefunded anchor) is gone, so every bump comes from m's own output.
3. **A coin for the member: its own, the opt-in reserve, or the tower's or a helper's.** A coin lets m pay the awake amount without its balance and beyond the 25% ceiling. Cost: about 1,167·r − 226 per hold, at the highest rate to be covered (11,444 at 10 sat/vB, against the reserve's 3,235), paid each time a hold is ended, while the holder pays nothing; a tower or helper needs that capital per held member and a way to be repaid, and it can be drained by free decoys.
4. **A second, pre-signed payout version at a higher fee.** Sound, but it is option 1 in pre-signed form: the same money from m's output, plus signing items for each fee step, and no advantage while m's wallet can sign its own child.

**Not available:** a smaller child limit on m's payouts (TRUC's limit is node policy and cannot be set per output), and making the holder's free pin cost it anything while it stays below the market.

### 4.4 Kickcap's build today (#298)

At T's leaf level the contest is the kickoff payout (124 vB, prefund 13, anchor 240, 101,056) against the host's leaf transaction. Kickcap's limit is `gz_xe_kp_bid_limit`: the larger of the ordinary fee and the lesser of the host's share and 25%, that is (iv-s)'s automatic limit. Its own comment says that below that limit "the freeze revkp4b M1 found is the owner's choice". **So it has the same effect today, one level lower.**
- **With b told** (tests only), the share at b = 100,000 under rule 1 is 1,056. In a market above 1.10 sat/vB and below the point where the ordinary fee passes the share, a hold costs the host 1,025 sat of its own coins at a 0.1 floor (a 1,282-sat pin, 1.10 sat/vB), or 910 at a 1 floor. In 4.3's calm week, which starts at 1.0, that pin is above the market and mines at once (revsolo2 RL1).
- **As the program runs today** (b never told), the share counts as 0, so the limit is (iv)'s: below 1.34 sat/vB the member's bid is the anchor alone. A pin holds it for nothing at a 0.1 floor (257 sat over 1,167 vB, until fees fall to 0.22 sat/vB), and for at most 63 sat at a 1 floor.
- Above 1.34 sat/vB, the host must outbid the member's ordinary fee, as under (i′) in 4.3.

### 4.5 Contests the rule must name: co-payees, occupants, the channel level

- **Co-payees (revsolo2 L1).** P1 pays m and its sibling, and the distribution pays every member. Any co-payee whose own limit beats the pin evicts it, which frees everyone on that payout. So a freeze at G1 needs both members of the last node near full balance and away (under (i)), or a sibling that is the host's sockpuppet. A freeze at G0 needs every member. Section 4.3 is the worst case: every co-payee behaves like m.
- **Occupants (revsolo2 M5, RM2).** Anyone, not only the host or a sibling, may put a 1,000-vB child on P1's keyless anchor, priced low. This is not a competitor: it is m's own payout, held at a low rate. When it mines, P1 mines with it and pays m. **The rule (D-sololeaf-11, changed in fix round 3 to revsolo2's alternative):**
  - **A contest** is either a conflicting transaction in a mempool (the host's node or commitment), or a child already on the payout m is pushing that m's child must evict.
  - **Against a competitor** the chosen rule's limit applies.
  - **Against an occupant** the limit is the larger of the share and o(r), whatever the rule (within 25%), except under **(iv)**, where it is o(r): (iv)'s sentence forbids more. "The share" is m's output in the payout less b, floored at 0.
  - **What it closes.** Round 2's choice let anyone re-occupy P1 for about 50 sat after each eviction under (i) and (iii). That is gone: an occupant now needs a pin about m's ordinary fee plus 236 sat. In the drop it pays 5,276 (0.1 floor) or 5,026 (1 floor) when it mines, after 3 days, and P1 then pays m.
  - **What it does not close (revsolo2 F2).** That pin is spread over 1,167 vB, so it sits at about a quarter of the market and does **not** price P1 at the market. In steady or rising fees an occupant holds an away full-balance member for free until fees fall to about a quarter (4.3c), under every rule but (ii), and at every balance under (iv); in a calm week at the 0.1 floor, 5 days. m spends nothing and is paid in full when the occupant's pin mines.

  Test RS-3d.
- **The channel level (revsolo2 L3).** After N mines, the channel payout pays 100,000, and at b = 100,000 the share there is 0. If the host also publishes its commitment and holds it in a mempool:
  - that commitment pays m b when it mines;
  - m can also push it with a child on m's own output in it (CH-16) [R], which spends from b exactly as a bump of the payout would;
  - under (i), and (iii) when away, the limit there is 0, so m's bid is the anchor alone (1.34 sat/vB) and it waits;
  - under (i′), (iv) and (iv-s) the limit is the ordinary fee.

  Each tree level is one more round. T1-4 has two (N, then the commitment); a deeper tree has one per level below the contested payout. Under (iv) each round is capped at its own moment's o, and only the last payout's child is ever mined (4.3a).

### 4.6 Attacking rule (iv)

1. **The free hold.** Anyone can hold an away member for free until fees fall to about a quarter of their highest level: indefinitely in steady or rising fees, 5 days in the calm week at the 0.1 floor, 3 days in the drop (4.3c). An awake member ends it at once for about 1,167·r − 226 (5,609 at 5 sat/vB, 23,114 at 20), up to about 21.7 sat/vB. Every rule with a ceiling has this hold; (iv) has it at every balance, the share-based rules only near full balance below 21.7 sat/vB.
2. **Fee estimates.** The automatic limit follows the wallet's estimate. A host that feeds low estimates pushes (iv) toward (i). Requirement: the estimate is the highest from at least two servers not run by the host's operator, as `exit.md` 5.4 already asks of pushes.
3. **Level after level.** The host may repeat at each level. Each round costs it about the member's ordinary fee at that level, paid when its pin mines: 5,512 at N in the drop, then about the 440 of the channel level [R]. m's own spend stays at the last level's o.
4. **Very high fees.** Above about 90 sat/vB, the 25% ceiling binds and m waits, exactly as with no attacker. Nothing new.
5. **The ceiling is per moment.** m never spends automatically more than o at the moment of signing (4.3a, 336,540 runs; the raised pin of 4.3c changes how long m waits, not what it spends). It does not promise the no-attacker total: if fees rise before the hold ends, m pays the later, higher o.
6. **The host's share.** Under (iv) the host takes back its share by outbidding o (4.3b). That is the host's own money; whether the wallet should defend it automatically is the (iv)/(iv-s) choice.
7. **The screen as a lever.** A host might pin to push an awake member into paying about 4 × o. The screen must say what is known: "held until fees fall to about Z sat/vB, at no cost to your balance, or pay Y now"; it cannot promise a number of days.

**Result.** (iv) makes the sentence of 4.2 true in every state tested. Its residual is waiting: a free hold of an away member, by anyone, until fees fall to about a quarter of their highest level, at any balance; and the higher fee of a later moment when they rise first.

### 4.7 Tests

- **RS-3c, the fee drop.** On regtest, run once with `-incrementalrelayfee` and `-minrelaytxfee` at 0.1 sat/vB and once at 1 sat/vB, for the chosen rule. The member's child is the 153-vB child spending the anchor and m's own output. Assert each row of 4.3 exactly: the block at which m is paid, m's spend from b, and the host's own spend.
- **RS-3d, an occupant.** A stranger's 1,000-vB child sits on P1. Assert that m's limit is the larger of the share and o (o under (iv)), and that either the child is evicted within that limit, or P1 mines with it and pays m exactly 100,253 less m's child.
- **RS-3e, the ceiling under (iv), and the raised pin.** At b = 0, 50,000 and 100,000, in a rise and a drop, the host re-pins after each eviction at least three times, and in a further run raises its pin ahead of m's bid each block; assert that the raised pin holds at the rate of 4.3c and that P1 or N mines only when the market reaches it. Assert that the fee taken from m's output by the child that mines equals at most o at the block where it was signed, from the estimate of two servers, and that no evicted child of m's is mined.
- **RS-3f, the decoy, if (iv-s) is chosen.** At b = 30,000 and 20 sat/vB, a decoy at the 25% edge: assert m's spend and the share burned, so the figure the owner accepted is the figure built.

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

### 6.1 The byte-for-byte check against the import: the prefix rule, and E1's result

Today the member builds its tree twice: once with Gazpacho's builder, and once with the imported SuperScalar builder at pin `50f7fa13`. It compares the two byte for byte after the nSequence and outpoint patch (`DESIGN-2-BUILD.md` 2.4 (c); `terms.md` 4.2a step 3). The import always ends a one-member subtree with a leaf kickoff and a leaf state transaction [C: `src/factory.c:1659-1669`, via `terms.md` 4.2], so it cannot build the solo slot. But the solo-slot tree **is the top of** the tree the import builds, given amounts that make each output into a leaf kickoff worth exactly c.

- **Scripts.** That output is the BIP 86 key of MuSig2(host, member). So is the channel output (section 1). This needs D2's end height 0. Under INTERIM the leaf kickoff's script has a CLTV leaf, so the rule neither applies there nor is needed.
- **Amounts.** In capacity mode (#495, `factory_set_member_capacities`, `factory_set_leaf_stock`), the import makes each fixed node's output exactly R1(child) = capacity + stock + fee(leaf kickoff) + fee(leaf transaction) + 480 (`terms.md` 4.2a). It is given:
  - **one stock value, 546**, in the check and in the bound below (D-soloe1-2; E1 shows the cut tree is identical for 546, 799 and 50,000);
  - the capacity c′ = c − 546 − fee(1) − fee(2) − 480, which is 99,197 at 0.1 sat/vB.
- **The distribution.** The import's capacity branch equals the solo slot's equal split, with the remainder to the first member. E1 compared all 288 distributions byte for byte. But `gz_tree_import_distribution` refuses `member_capacity` today (`if (f->member_capacity) goto done`), so the product PR extends that wrapper, with its own test.

**E1's result (job soloe1, 2026-12-17; branch `solo-e1-experiment`, test only, not yet pushed): PASS.**
- **The comparison.** An independent solo-slot builder has its own SHA-256, serialiser, BIP 341 digest, split rule and sizing. It was compared with the import, driven directly and cut at the leaf pairs.
- **The coverage.** 96 configurations: 2 to 64 members, nine shapes, R = 0.1 and 10 sat/vB, equal and unequal channels, three stock values. All 2,556 tree transactions and 288 distributions are identical. The funding is 401,783 at T1-4 and 6,429,858 at 64 members, as in section 5.
- **The mutations.** Every planted mutation of the solo tree is caught where expected.
- **The cut.** It asserts that every dropped node is a two-signer leaf kickoff, or a leaf state under one. It also asserts that exactly n kickoffs are dropped, and that each spends exactly the solo slot's channel output: the same member, script and amount.

**The domain (revsolo M3, revsolo2 M4; E1's measured floor).** Two bounds apply, and the second binds first at every size E1 measured:
1. **The capacity bound:** c′ ≥ 546.
2. **The import's minimum funding** (`terms.md` 4.2): 2(2n − 1)(fee(1) + 240) + 1,092n. It was sized for leaf pairs, so `terms.md` 4.2a's "the import's minimum never binds under rule 1" is false for solo slots.

The lowest `channel_sat` accepted [X: this study's calculator reproduces E1's measurements exactly]:

| Members, shape | 0.1 sat/vB | 1 sat/vB | 10 sat/vB |
|---|---|---|---|
| 2, [3] | 1,470 | 1,616 | 3,087 |
| 4, [3] | 1,532 | 1,696 | 3,350 |
| 23, [4, 3] | 1,606 | 1,794 | 3,696 |
| 64, [4, 4, 3] | 1,630 | 1,828 | 3,827 |

At `channel_sat` 100,000 the check holds up to about 536 sat/vB at 4 members, and 443 at 64.

**The rule (D-sololeaf-8).** On receipt (terms 7, step 5), a reader computes both bounds for every member count from 2 to `target`, with every subtraction checked for underflow. It refuses the terms if any count fails. It never falls back to skipping the import. Otherwise a factory would fail only at signing, after `join`.

**Vectors.**
- At 0.1 sat/vB: `channel_sat` 1,531 refused and 1,532 accepted at 4 members; 1,629 refused and 1,630 accepted at 64.
- At 10 sat/vB: 3,349 refused and 3,350 accepted at 4 members.
- R = 1,000,000 sat/kvB refused at 100,000.

**What E1 cannot see (its section 3; revsolo2 L2).**
- **The patched fields.** nSequence and outpoints are made equal by the patch, so only C8's own rule checks them.
- **KeyAgg.** Both builders use secp256k1-zkp's MuSig2 KeyAgg, host first, unsorted. A fault there is covered only by BIP 327's vectors and by regtest spends.
- **The sizing rule** (81 + 43k vB, the 240-sat anchor) and the terms' c are shared, so a mistake in intent would be the same on both sides. The member's own amount checks (`terms.md` 4.2a step 4) are the only cover.
- **What is not compared at all:** commitments, channel payouts and tree payouts.
- **The cut mutants.** E1's mutants change the solo tree, not the cut. The six cut mutants are still owed by the product PR: drop one node fewer, drop one more, skip the label check, skip the outpoint check, skip the remap, and compare amounts only.
- **Visibility.** E1's branch is not pushed, so the owner and CI cannot yet see it.

**The payout oracle** (#508, piece B5, still to land). Once scripts and nSequence are normalised, #508's one-member payout on the output into a leaf kickoff is the solo slot's channel payout, byte for byte. Until B5 lands, payouts have no second build, in T as in the slot design.

**Could upstream take the shape?** Upstream SuperScalar (`8144225309/SuperScalar`, pin `50f7fa13`) would need a "channel leaf" option, and for stage 2 a sibling stock. Hand-off only, by the owner; nothing waits on it.

### 6.2 Txids, vectors and signet

- **Every new design-2 txid changes,** and with it vectors X10 to X14, AC6, AS and the RD2 expectations. INTERIM vectors and txids do not change. There are no users and no saved design-2 factories with balances to keep (B0-3 is not closed).
- **Slice 1.5's signet results stand.** Both runs used INTERIM trees with no balances (`docs/SLICE-1.5-PLAN.md`; `FUNDS.md`). Nothing must be repeated.
- **No design-2 signet run exists yet.** The slot design needs the same design-2 signet set that T still needs.

### 6.3 Format and old software (revsolo L4; #297 6.3 item 1)

- **Not record 52.** Record 52 (`spare_rule`) means the spare's amount rule; giving it a value for "no spare" (the first round's proposal) or for "slots" (#297's) overloads it. In a slot factory record 52 is absent, and its presence is refused.
- **A new `round_propose` record, the slot kinds,** one `u8` per member in member order: 0 = solo; g ≥ 1 = member of shared group g. Required in every slot proposal, refused elsewhere. **Stage 1 accepts all zeros only**, and refuses any group, reason 9, before any nonce. Its number is taken at spec time under the numbers rule. Mixed factories are therefore expressible from the first build; their acceptance waits for stage 2, and E2 limits which of them have a second build (7.1).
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
- **"A running solo factory cannot become shared"** (#297 6.4). Confirmed for every shape built of fixed transactions: a slot's output (channel or leaf kickoff) is locked to the host and its one member and signed into the node above. A second member enters only by re-signing that node, where the old version stays valid. E1 part 4 measured it: a shared leaf in a member's slot changes 7 of 7 tree transactions and the funding. So reading (a) does not make "first stage" an on-chain conversion either. Only a replaceable state above the slot does: #297's D-8 (b), section 7.4.
- **"C-16 disappears."** Confirmed: X has no leaf kickoff, so no output for C-16's payout. The output into N_AB is an ordinary tree payout under I1 + I2, and F-1 stays (#297 4.2).
- **TRUC** (#297 4.1). Confirmed with one addition: the release of 3.5 must be listed with the commitments and steps as an nSequence-1 spend of a last-node output.
- **What #297 does not cover.**
  1. **The bid rule.** #297's coverage tables assume the member can bump each payout. Under the cap of section 4, a buyer near its coverage is as freezable as a solo member near its channel; an unsold shared member is not (4.2).
  2. **The kind field.** #297 6.3 item 1 reuses record 52 (value 3); this study proposes a separate slot-kind record and builder version 3 instead (6.3, D-sololeaf-9).
  3. **Groups and the split rule.** #297 does not say how the split rule keeps a group in one node (6.3, D-sololeaf-10).
  4. **E2's domain.** E2 inherits E1's two bounds: the capacity bound, and the import's minimum funding, which binds first for solo slots (6.1). E2's vectors need the same edge cases as E1's.
- **E2's result (job soloe2, 2026-12-17; test-only branch, no PR) [read, not rerun].** PARTLY:
  - a **two-member** shared slot is the import's pair leaf cut at its kickoff, byte for byte and in X's output order (5,160 slot transactions); the upper tree above every slot matches (4,776);
  - slots of **three or four** members, and two members at a wide level, differ by the missing P2A anchor: the import has no anchored n-way leaf;
  - the import reaches **3 of 8 slot layouts at 4 members** (22, 1111 and 4; not M4's 211) and **7 of 128 at 8**; a pair can stand among solo members only where the import's split puts it;
  - the **distribution** of a mixed tree differs in all 144 cases (the import credits every solo member a leaf stock and has one stock per factory);
  - **several slots on one last node** have no import shape at all.

  **So "mixed factories from the first build" (rounds 1 and 2) was too strong.** The format expresses them, but an independent second build covers only K = 2 slots, one per last transaction (D-sharedexit-1 (b), which is exactly the import's shape), in the import-reachable layouts, with every distribution of a mixed tree checked by vectors alone. E2's fallbacks: K = 2 slots only (about 257 sat per group at 0.1 sat/vB, 1,910 at 10); a sixth patch adding the anchor; vectors alone for the rest; or upstream. Fail closed meanwhile: stage 2 accepts only K = 2 slots in reachable layouts, unless the owner accepts vectors (D-sololeaf-6, D-soloe2-1, -3, -4).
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
| Independent second build | native for every K (the import builds leaf pairs) | E1 for solo; native for shared | E1 for solo; **E2 for K = 2 slots in reachable layouts only**; vectors alone for the rest (7.1) |
| Converting a running solo slot to shared | no | no | no |
| Format now | K per slot | kind and K per slot | kind per member (6.3), solo only accepted |

**Judgement [R].** X is reading (b) with the shared form made the same as the solo form. It keeps (b)'s solo figures, removes (b)'s two forms, and removes the two frontiers that (a) keeps. Its one disadvantage against (a) is the second build for shared slots (E2). That is a reason to run E2 before stage 2, not a reason to keep a leaf pair in every solo slot now. **(a) is dominated:** it costs more and changes nothing a running factory can do. The real choice is 7.4.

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
12. **E1's receipt bound,** with E2's beside it: a slot layout the second build cannot check is refused on receipt unless the owner accepts vectors (6.1, 7.1).

### 7.4 The owner's question 1: is a slot's kind fixed at creation? (#297's D-8, put neutrally)

The owner's rule "a leaf slot must hold either" has two readings that differ on chain.
- **(a) Fixed at creation.** Each position's kind is chosen when the factory is made, solo and shared side by side, and changed at renewal. A solo slot is a channel on the last tree transaction (X).
- **(b) Changeable while the factory runs.** A fixed transaction cannot be replaced safely: the old version stays valid, and a sockpuppet can publish it [S 1143/16:111-119]. So every slot, solo ones included, sits from creation under a kickoff and a replaceable, timed state transaction with decreasing nSequence (`03-timed-levels.md`). The poison of old states must be built too.

| For a solo member (T1-4, 0.1 sat/vB, signet) | (a) fixed at creation | (b) changeable in a running factory |
|---|---|---|
| Transactions on its path to the channel | 2 tree transactions | 4: a kickoff and a state transaction added [X, as reading (a)'s path] |
| Host capital per member | 100,446 (401,783 for 4) | about 100,952 (403,807 for 4), the first state's [X]; later states re-signed at their own fees |
| Wait added to every incoming payment's expiry | none: 40 blocks in all | the state ladder's d_max, 432 blocks in 03's example, plus 2 steps: about 484 in all [R] |
| Leaving alone at 10 sat/vB | 10,206, about 20 blocks | about 14,880, plus up to d_max (about 3 days) [R] |
| End date after the wind-down (placement) | 28 blocks | about 472 [R: 40 + d_max] |
| New machinery | none beyond the solo slot | the poison of old states, the timed layer's watch duty, `REAL-PAYOUT.md`'s stall study ((a′), (b), (g)) |
| Owner decisions | keeps decision 9 (no timed levels) | reverses decision 9 for every slot |
| A member who wants another kind | waits for renewal (about a month), with an on-chain JIT channel meanwhile | changes it when every signer under that state and the host are online |
| Who can join a slot while it runs | nobody | only members already under the same state transaction [R]: a state over one solo slot holds the host and that member, so taking in a neighbour needs a state over both slots, and every member under it online for each change |
| Moving stock between slots, refilling, cutting through chains | not available | available, by a new state |
| Second build | E1 passed for solo | the import builds state leaves natively; the timed layer has no second build yet |

**Facts for the owner, with no recommendation.**
- (b) can be added later as a further slot kind for **new** factories (#297 section 7; reservation 1).
- What (a) cannot do later is make an already-running solo slot changeable.
- Neither reading lets a member who is not already under a slot's signatures join it while it runs.

## 8. Trying to break it

Strongest first.

1. **Time to a working product.** T's code is largely merged (#247, #261, #276, #282); `rule1` and `kickcap` are running. The slot design means one more SAFE spec and code round on the money path. *Answer:* it deletes more than it adds, and every later piece gets smaller. But the delay is real (D-sololeaf-7).
2. **The prefix check holds, but narrowly in places.** E1 passed on every configuration. It cannot see what the patch makes equal, the shared KeyAgg convention, or payouts and commitments (6.1). Terms below the import's floor are refused on receipt. *Answer:* the cut mutants and the receipt bound go into the product PR, and E1's branch is pushed (D-sololeaf-2, -8).
3. **The freeze (section 4).** Under every rule with a ceiling, a member with no coin and nobody at the screen can be held for free, by the host or a stranger, until fees fall to about a quarter of their highest level; in steady or rising fees that is indefinitely (4.3c). Under the cap alone a full-balance member is held until fees fall to 0.41 sat/vB. *Answer:* no rule takes any balance; the hold ends when fees fall, when the person pays about 1,167 × the fee rate, or when a coin arrives; no bid rule removes it, and the sound structural options are in 4.3d. The owner chooses among six rules with their figures (D-sololeaf-4). T has the same hold today: kickcap's level faces the same 1,000-vB child [R] (4.4).
4. **The host's stake at E is smaller.** An abandoned member nets about 1,300 sat less at the shared stops (5.4), and the opt-in reserve covers only the member's own state unless raised to `C_factory`. *Answer:* the owner chooses (D-sololeaf-5).
5. **A sibling can put my channel on chain**, after which a revoked host commitment needs no preceding tree step. *Answer:* in T the host can publish my whole path at any time anyway; the watch interval never counted on the extra steps (3.4).
6. **The shared last transaction's child slot** (3.3). *Answer:* nSequence 1 on every pre-signed spend of a last-node output, derived independently by channel engine and signer (D-sololeaf-3).
7. **A pin on a shared payout by anyone**, as an occupant rather than a competitor (the anchor is keyless). *Answer:* the occupant limit is at least the ordinary fee under every rule, which removes round 2's 50-sat re-occupy; but the occupant's pin sits at about a quarter of the market, so in steady or rising fees it holds for free until fees fall (4.3c, revsolo2 F2). When it mines, P1 pays m in full. Payouts only their payees can bump would remove the stranger (4.3d item 2) (4.5, D-sololeaf-11).
8. **Upstream divergence.** The design-2 tree is no longer upstream's shape. A later re-import must pass E1 (and E2), or upstream adds the options.
9. **Old software restoring a slot factory.** Refused by name, or as an unknown even record by rule-1 builds (6.3; RS-7).
10. **A mixed proposal before stage 2.** Refused, reason 9, before any nonce (6.3; RS-5).
11. **Wider last nodes.** One exit puts every sibling slot on chain. Siblings lose only end-date surplus (3.4); a sibling stock keeps selling (#297 8, item 2).

Nothing found here makes the slot design unsound. Points 1 and 2 could make it the wrong choice *now*; points 3 and 4 are for the owner.

## 9. Recommendation, order of work, tests

**Recommendation: one slot design, X, if the owner answers question 1 with (a).** Stage 1 builds solo slots for every new design-2 factory, with the stage-2 reservations of 7.3 in the format; T stays for INTERIM and already-saved trees. Stage 2 adds shared slots within E2's limits: two-member slots in the import-reachable layouts, unless the owner accepts vectors for the rest (7.1). If the owner answers (b), every slot needs a timed state from the first build, and this study's figures for the solo slot do not apply (7.4). **The bid rule is the owner's** (section 4); stage 1's exit engine takes whichever is chosen, with the contest rule of 4.5.

Order of work:
1. **Let `rule1` land** for its bottom-up sizing and capacity-mode import. Kickcap waits for the owner's answer on the bid.
2. **E1: passed** (job soloe1). Push its branch. The product PR adds the six cut mutants, the distribution wrapper's capacity mode and the receipt bound with its vectors (6.1).
3. **One SAFE spec PR.** `exit.md` 3.1, 4.2 (n = D_S + 1), 4.4 (placement; `host_spare_by` and S_spare go), 5.5, 5.10, 6.4 (the chosen bid rule), 11.4; `channel.md` CN-3a, 4.1, the D3 note; `safety-rule.md` C5, C8, 12 (the gate's B0-3 condition: a slot tree, or a held kickoff payout for a saved T tree), 13; `terms.md` 4.1, 4.2, 4.2a; `messages.md` the slot-kind record; `journal.md` builder version 3.
4. **One SAFE code PR**, the pieces of 5.6, one commit each.
5. **E2 ran** (job soloe2): K = 2 slots in reachable layouts only (7.1). The owner's layout and vector answer comes before any stage-2 code (#297 6.2).

**Tests.** Every one asserts amounts and txids, and who can spend.

- **E1**, passed, plus the cut mutants and the domain vectors of 6.1.
- **RS-1, the M2 case.** Regtest: the host publishes m's path to the last tree transaction and stops, during a spike (`-blockmintxfee` as RD2-15a). Coinless m with **b = 100,000** and no host commitment published sends the channel payout with an own-output child of exactly ⌈10 × 235⌉ − 13 = 2,337 and nets exactly 97,663. No input from m's wallet is spent.
- **RS-2, a sibling's commitment cannot take the child slot.** A sibling broadcasts its commitment while the last tree transaction is unconfirmed; it is refused as non-BIP68-final, and m's anchor child then confirms the node.
- **RS-2b, the release cannot take it.** The host broadcasts m's signed release at b = 0 while the last tree transaction is unconfirmed; it is refused as non-BIP68-final.
- **RS-3, the pinned shared transaction at E.**
  - b = 30,000: m's root-output payout replaces the host's pin within the rule, and m gets exactly 100,253 less its child.
  - b = 100,000: under the chosen rule, m's wallet spends exactly what the rule allows (0 under (i)); after the pin mines, m gets 100,000.
- **RS-3c to RS-3f**, the fee drop at both relay floors with the 153-vB anchor-and-own-output child, an occupant on P1, the ceiling under repeated re-pins, and the decoy if (iv-s) is chosen (4.7).
- **RS-4, a sibling's exit.** m's channel works on chain; payments continue; at E, m gets exactly 100,000 from the channel payout, or exactly b from the host's forcing before `host_force_by(m)` = E − 16.
- **RS-5, refusals at signing.** Each is refused with its reason, and nothing is signed: a channel output 1 sat short or over; a spare output; a leaf kickoff; any script path on a channel output; a member commitment whose nSequence is not 1; a release whose nSequence is not 1; a missing channel payout; a payout paying the host; record 52 present; a slot-kind record with any non-zero entry.
- **RS-6, the nSequence bit (L5).** A wallet holding a rule-1 factory and a slot factory: the signer signs the member commitment with nSequence 0xFFFFFFFE for the first and 1 for the second, and refuses each with the other value; nothing is signed on refusal.
- **RS-7, old software (L4).** A slot factory's journal restored into a rule-1 build is refused (unknown even record). A slot journal whose builder version is set to 4 is refused by a stage-1 build with "this factory needs newer software". In both cases no record is written and no money moves.
- **The gate.** A slot factory credits only when the member holds every payout of its path.

## 10. What revsolo listed as not covered

- **Pins on shared payouts by a sockpuppet sibling.** A sibling (the host in disguise) puts a 1,000-vB child on the G1 payout, taking its one TRUC slot. The payout itself pays m 100,253 when it mines, so this is a delay, never a loss. Fix round 3 sets the rule (4.5, D-sololeaf-11): such an occupant, who may be anyone, is evicted within the larger of the share and the ordinary fee (the ordinary fee under (iv)), so it must pay a pin of about m's ordinary fee; that pin sits at about a quarter of the market, so in steady or rising fees it still holds for free until fees fall (4.3c, revsolo2 F2), and P1 then mines and pays m. T has the same at G0 and G1. In T a coinless member's own leaf does not help against a pin above it either: its leaf kickoff spends the depth-1 output, which is on chain only once the pinned level confirms [R]. So the slot design loses no fallback T had.
- **The host forcing many members in the shrunken placement.** The placement counts levels, not members: 40 blocks at 64 members against 196. Volume is small: the whole 64-member tree plus 64 commitments is under 40,000 vB, a few percent of one block. Each last node's one child slot does not limit forcing, because the commitments wait for their node to confirm (nSequence 1). What remains is the host's own reorg margin, M_host (8 blocks), which now carries all the slack the spare's 144 blocks used to add. It is the host's risk only: a member is never harmed by a late force (3.2, race 1).
- **Rotation, laddering and the tower under the slot design.** Rotation and laddering spend the funding output and are unchanged (`04-rotation-laddering.md`). The exit bundle loses its step kinds 2 (leaf kickoff) and 3 (leaf) for slot factories and gains none in stage 1; stage 2 needs a sale-step kind (7.3, item 9). The penalty path the tower watches is unchanged. Not studied further.
- **How a shared leaf sits under the slot design's node.** Answered by X: as a sibling stock, not a leaf pair (section 7).
- **The payout oracle (#508, B5).** Still to land; covers solo channel payouts once normalised (6.1). Stage 2's stock payout is a tree payout with zero payout capacity, which the oracle would cover only if its multi-member split matches #297's D-sharedexit-4 rule [R].
- **#247's line counts.** Checked in fix round 1 from the merge commit: 878 lines added and 123 removed in 17 product files (5.6).

## 11. Decisions, tagged

- `D-sololeaf-1 [OPTIONS] The one-member slot — designer: a plain timeout tree whose "leafmost outputs" are the channels, with an nLockTime alternative on each (1242/1:335, :351, :424-442); his wide leaf puts channels and stock side by side on one transaction (1242/1:713-731); owner 2026-12-17: solo is the first stage of shared leaves, a leaf slot holds either — options: X (one slot form: channels, and for a shared group a stock, as siblings on the last tree transaction; solo = no stock); (a) a leaf kickoff and leaf transaction for every slot, K ≥ 1; (b) per position, a bare channel or a leaf pair; T kept — choice: X, stage 1 solo, stage 2 shared, if the owner answers D-8 with "fixed at creation" (D-sololeaf-6): it keeps one slot form, saves 1,309 sat per member against (a)'s 803, shortens every path by two transactions, and has no leaf-kickoff frontier (M2) or C-16 payout; (a) is dominated, since a fixed leaf pair cannot be replaced either; E1 passed; T stays for INTERIM and saved trees — revisit if the owner chooses a changeable slot (D-8 (b)), or if the owner will accept neither E2's restriction (two-member slots in import-reachable layouts) nor a vector-only second build for the other shared layouts.`
- `D-sololeaf-2 [OPTIONS] The independent check for solo slots — the import cannot build the shape (leaf pairs always) — options: (a) the prefix rule E1 (capacity mode with c′ = c − 546 − fee(1) − fee(2) − 480 and stock 546, one value in the check and the bound, the cut with exact assertions on 2·n dropped nodes, their labels and outpoints, and the parent remap, then today's patch and compare); (b) a vector-only second build; (c) ask upstream for a channel-leaf option — choice: (a): E1 passed on 96 configurations (job soloe1); the cut mutants are owed by the product PR; (c) as an owner hand-off; (b) only if (a) fails later — revisit at an upstream re-import or a failing cut mutant.`
- `D-sololeaf-3 [CRITICAL] nSequence 1 on every pre-signed spend of a last-node output — in the slot design a sibling's commitment (0xFFFFFFFE today, channel.md 4.1) or the host-completable release spends an output of a transaction other members need confirmed, and could take its one child slot — options: nSequence 1 on the member commitment and the release, derived from the factory's builder version independently in channel engine and signer, a mismatch refused; accept a bounded pin like the P2A's — choice: nSequence 1, as exit.md 5.5 mitigation 1 already requires; no cost, since CN-5 already waits for confirmation — revisit never while the slot design stands; it is a condition of it.`
- `D-sololeaf-4 [OPTIONS] The end-date bid in a contest — owner 2026-12-17: rule (i), the bid capped at the host's share, approved without the freeze being shown; T today: kickcap's built rule (#298), which in the program counts the share as 0 because b is never told; under every rule, with no contest, the ordinary fee is paid from the payout; under every rule with a ceiling, a holder that raises its pin ahead of the member's bid holds an away member with no coin for free until fees fall to about a quarter of their highest level (4.3c) — options: (i) the cap only (held until fees fall to 0.41 sat/vB at full balance; 6 days in the fee drop for 222 sat of the host's coins at a 0.1 floor); (i′) kickcap's built rule, the larger of the share and the ordinary fee, never above 25% (the host pays 5,512 when a hold ends in the drop; free while fees stay level or rise); (ii) 25% automatically (no hold below about 21.7 sat/vB; the member always pays the market fee at once); (iii) the cap automatically, more by the member's choice (as (i) when away; awake, it ends a hold for about 1,167·r − 226, up to 21.7 sat/vB); (iv) by itself the wallet never spends more than the ordinary fee of that moment, more only by the person's choice, and never the host's share automatically (proved, 4.3a; held as (i′) at every balance; the host recovers its share for about the member's ordinary fee); (iv-s) as (iv) plus the host's share automatically up to 25% (no free hold below full balance under 21.7 sat/vB; a free decoy can burn up to 25% of the payout from the host's share; the host's recovery costs up to 62,434); structural options that shorten the hold, none designed: an automatic limit near 1,167·r, payouts only their payees can bump, a coin for the member, a higher-fee payout version (4.3d) — choice: none; the owner's. Until the owner answers, bid code keeps the approved rule (i), or is not built; this study names no default — revisit at the owner's answer.`
- `D-sololeaf-5 [OPTIONS] The host's stake and the opt-in reserve — designer: "the LSP always has something to lose at the timeout" (1242/1:386); S: an abandoned member nets 1,309 sat less at the shared stops than in T, "below b after fees" stays (5.4), and the opt-in reserve at C_leaf no longer covers every stop (C_factory 3,235 against 2,337 at 10 sat/vB, T1-4; 28,698 at 64 members) — options: accept and say so on the join screen; size the opt-in reserve at C_factory; a minimum per-member surplus in the tree — choice: accept, show both figures (exit.md 5.10 already names them), and offer the reserve at C_factory where the member opts in; the owner may prefer a surplus — revisit if signet shows hosts abandoning members at E.`
- `D-sololeaf-6 [OPTIONS] Is a slot's kind fixed at creation? (#297's D-sharedexit-8, the owner's question 1) — owner 2026-12-17: a leaf slot must hold either, solo is the first stage; designer: slots change by updating a replaceable state (1242/1:618-628) — options: (a) fixed at creation, per position, changed at renewal, with a per-member slot kind in the format from the first build and stage 1 accepting solo only; (b) changeable in a running factory: a kickoff and a replaceable timed state over every slot from creation, d_max (432 blocks in 03's example) in every payment and exit, the poison, two more transactions per path, owner decision 9 reversed, and joins limited to members already under the same state — choice: none; put to the owner neutrally (7.4); needed before solo is built because it decides a solo slot's on-chain form; reading (a) of revsolo (a fixed leaf pair in every slot) is dominated and not offered. Under (a), E2 (job soloe2) limits which mixed factories have an independent second build: two-member slots only, one per last transaction, in the import-reachable layouts (3 of 8 at 4 members, not M4; 7 of 128 at 8), with mixed distributions vector-only; stage 2 fails closed to that set unless the owner accepts vectors for the rest (D-soloe2-1, -3, -4) — revisit at the owner's answer, or if upstream adds anchored n-way leaves or per-leaf stocks.`
- `D-sololeaf-7 [OPTIONS] When — options: now, before more is built on the leaf pair (rule1 lands, kickcap waits for the bid answer, E1, one spec PR, one code PR); after a first design-2 signet milestone on T; never — choice: now, pending the owner: every piece built on T's leaf pair (the tower blob, the B0-3 gate, vectors, regtest, rotation's release) is work the slot design would delete — revisit if the owner needs balances on signet within days, in which case T ships first and stage 1 follows before any production network build.`
- `D-sololeaf-8 [CRITICAL] The prefix check's domain — E1 measured two bounds with stock 546: c′ ≥ 546, and the import's minimum funding 2(2n − 1)(fee(1) + 240) + 1,092n, which binds first (channel_sat 1,470 to 1,630 at 0.1 sat/vB, 3,087 to 3,827 at 10); terms.md 4.2a's "never binds" is false for solo slots; rule 1 accepts channel_sat 546 and rates up to 1,000,000 sat/kvB — options: refuse on receipt; a vector-only second build below the floor; ask upstream to size its minimum by capacity — choice: refuse on receipt (terms 7, step 5) for every member count up to target, underflow checked, no fallback; vectors at the measured boundaries (D-soloe1-1) — revisit if upstream changes its minimum or small channels are wanted.`
- `D-sololeaf-9 [DEVIATION] The kind field — #297 6.3 item 1: record 52 value 3 with a per-slot list; first round: record 52 value 2 — options: a new slot-kind record (one u8 per member) plus tree_profile builder version 3, record 52 absent; record 52 values — choice: the new record and version: record 52 means the spare's amount rule, and overloading it hides a format change from older software, which with a new even record refuses by name and fails closed (RS-7) — revisit if the proposal format is versioned as a whole.`
- `D-sololeaf-10 [UNCLEAR] Where a shared group sits — designer: each group's channels and stock on one transaction (1242/1:713-731); #297: silent on the split rule; terms.md 4.2 splits by member count only — options: the split rule keeps each group in one last node at contiguous positions, written now; decide at stage 2 — choice: write it now (it binds nothing while every kind is 0, and stage 2 then changes no all-solo bytes) — revisit at stage 2's spec.`
- `D-sololeaf-11 [CRITICAL] What counts as a contest for the end-date bid, and the occupant's limit — revsolo2 M5: a child on a shared payout is not a competitor, and read literally its "share" is 0; revsolo2 RM2: round 2's choice (the occupant gets the rule's limit) lets anyone re-occupy P1's keyless anchor for about 50 sat under (i) and (iii) — options: the rule's own limit against an occupant (round 2); the larger of the share and the ordinary fee against an occupant, whatever the rule, within 25% — choice: the second (fix round 3), except under (iv), where the occupant limit is the ordinary fee because (iv)'s ceiling forbids more; it removes the 50-sat re-occupy and in the drop makes the occupant pay 5,276 of its own when its pin mines after 3 days; it does NOT price P1 at the market (revsolo2 F2): the occupant's pin is spread over 1,167 vB and sits at about a quarter of the market, so in steady or rising fees anyone can hold an away full-balance member (any balance under (iv)) for free until fees fall, with m paid in full when the pin mines; payouts only their payees can bump would remove strangers, not siblings (4.3d) — revisit at the owner's bid answer, or if payouts lose their keyless anchor.`

## 12. What this study did not check

- **No product code was built or run here.** Every figure is [X] from the study's calculators or [R]. E1 (job soloe1) ran and passed; its limits are in 6.1.
- **The host's commitment cost** (308·r − 20) is fitted to `SPARE-LIQUIDITY.md` 7's three figures, not derived.
- **Replacement and TRUC behaviour** in section 4 was modelled from Bitcoin Core's rules (absolute fee plus the incremental relay fee on the replacement's size, and a higher rate; package replacement of a parent and its child; sibling eviction), BIP 431 and `exit.md` 5.4 and 5.5. It was not run. RS-3c and RS-3d must fix the figures, at both relay floors.
- **The child sizes** (65, 111 and 153 vB) are `exit.md`'s; the 153-vB child spending m's payout output instead of a wallet coin is assumed to have the same size.
- **Rule (iv)'s proof** (4.3a) is the argument plus the calculator's search over pin sizes 232, 320 and 1,167 vB, re-pins up to 200 a day, six balances, three fee paths and two floors. Other paths (a spike in mid-hold, several co-payees with different rules) were not searched; RS-3e must fix the figures on regtest.
- **The raised pin** (4.3c) is from a second calculator, `hold.py`: one pin size (1,167 vB), a holder that raises its pin once a day before m bids, 30 days, five balances, six fee paths, two floors. It does not try the 232- and 320-vB pins, so where a smaller pin holds longer at a 1 sat/vB floor (round 2's free 232-vB pin in the drop) the note keeps round 2's figure. A holder raising within a day, between blocks, was not modelled; it can only do better.
- **The structural options** of 4.3d are named, not designed or costed in bytes.
- **The host's recovery costs** of 4.3b take the commitment's package as 320 vB with a 240-sat anchor [R].
- **E2's figures** (7.1) are read from job soloe2's report, not rerun here; its branch is test-only, with no PR. E1's branch is still unpushed (revsolo2 RL3): the owner should not rely on either until both are pushed.
- **The timed-layer figures of 7.4** use 03's example d_max and reading (a)'s path; no timed design was sized here.
- **Kickcap's build** was read in job kickcap's working copy and #298 on 2026-12-17; it may change.
- **#297's stage-2 figures** beyond G2 (sales, units, coverage) were read, not recomputed.
- **The effort estimate** of 5.6 is not measured.
