# A one-member leaf as the channel itself: design study

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Design study, 2026-12-17, job `sololeaf`. **No product code, no spec change.** Lane: SAFE (it proposes a change to the tree, the member's checks, the payouts and the exit engine; nothing here is built or adopted). For the owner's decision; the one-page summary is in the coordinator's review folder.

**The owner's question (2026-12-17):** "would things really not be okay without [the spare]? it shouldnt exist for k=1 anyway ... is 1 man 1 leaf viable going forward".

**Marks.** **[S]** the designer's words, cited topic/post:line of the raw post (`https://delvingbitcoin.org/raw/<topic>/<post>`, copies of 2026-12-07 and 2026-12-13, identical per `docs/design-2026-12/SOURCES.md`); **[P]** the Optech podcast of 2024-10-31, line of its transcript; **[C]** read in code on `origin/main` at `e0c39c5e`; **[X]** computed by this study's calculator from the rules of `spec/terms.md` 4.2, 4.2a and `spec/exit.md` 4.2, 5.10 (it reproduces the merged figures 407,019, 30 items, 10,626 and 53,386 exactly); **[R]** reasoning here, to be fixed by a vector or a test. Figures use T1 (`channel_sat` 100,000) at R = 0.1 sat/vB (100 sat/kvB) unless stated, with the signet constants of `spec/exit.md` 4.3 (A 6, B 3, M 14, M_host 8, S_spare 144).

## Contents

0. The answer
1. The three candidates
2. What the designer says
3. Is S sound? Every path and every stop
4. S, D and T compared, to the satoshi and the byte
5. What adopting S costs
6. The full 1.0: solo and shared leaves
7. Trying to break S
8. Recommendation, order of work, tests
9. Decisions, tagged
10. What this study did not check

---

## 0. The answer

**Yes: a one-member leaf should simply be the channel.** In a one-member leaf nothing is ever replaced or sold, so the leaf kickoff, the leaf transaction and the spare do no work. Candidate **S** removes all three. The last tree transaction then pays each member's channel output (host + member key, value c) directly, with the channel payout at E on it.

- **The designer draws exactly this.** S is his plain timeout tree: "The leafmost outputs of the timeout tree then have four channels between the clients and the LSP" [S 1242/1:335], with an `nLockTime`d alternative on the channel outputs [S 1242/1:424-442]. He calls a stock with one client "pointless" [S 1242/1:452]. He describes "just timeout-trees and we just ladder them" as "one of the first designs for SuperScalar" [P 244-246].
- **It removes, rather than patches, the gap the kickoff payout (#215) was built to close.** Every output on every path then has an end-date payout that pays the member from its own output. In particular the output the coinless member was frozen behind (verifyscope M2) no longer exists.
- **It is cheaper on every count.**
  - Funding is 1,309 sat less per member at 0.1 sat/vB.
  - A creation round has a third of the signing items: 10 against 30 in T1-4, 170 against 490 at 64 members.
  - Each path is two transactions shorter.
  - Leaving alone costs 5,100 sat less at 10 sat/vB.
  - Payments need 12 blocks less expiry slack on signet.
  - The end date sits 156 blocks closer to the wind-down on signet, because the spare's 144-block delay and its placement rule go.
- **The independent byte-for-byte check against the import survives.** S's whole tree is a prefix of the tree the import builds in capacity mode (section 5.1).

**What S needs that today's rules do not give it:**
- the member's commitment gets nSequence 1, like the host's (section 3.3);
- the end-date bid at a pinned shared transaction is bounded by the host's lateness penalty (section 3.2);
- the zero-balance gate's B0-3 condition is restated (section 8).

**What would make S a mistake** (section 7):
- if the prefix check fails in practice;
- if the owner values the ~1,300 sat a host forfeits per abandoned member above the savings;
- if a working signet product this month matters more than rewriting the money path once more. T is nearly built.

## 1. The three candidates

T1-4 (4 members, shape [3], depth 2). Every transaction is version 3 with nSequence 1. Every tree transaction carries a 240-sat P2A anchor.

**T: today, with the approved fixes** (spare rule 1, #234; the kickoff payout, #215 and #247; the capped bid, job `kickcap`):

```
funding 407,019 ─ root kickoff ─┬─ depth-1 kickoff ─┬─ leaf kickoff (m1) ─ leaf tx: channel 100,253 | spare 799 | P2A
                                │                   └─ leaf kickoff (m2) ─ leaf tx: ...
                                └─ depth-1 kickoff ─┬─ ... (m3), (m4)
payouts at E: distribution; each kickoff output (into a child kickoff or a leaf kickoff);
              the kickoff payout (leaf kickoff's output, 101,056); channel (100,000); spare (546)
```

**D: drop only the leaf kickoff** (`KICKOFF-PAYOUT.md` 4 (d)). The leaf transaction spends the depth-1 output directly. The spare, its CSV and its payout stay. Funding 406,007.

**S: the channel is the leaf.**

```
funding 401,783 ─ root kickoff ─┬─ depth-1 node: channel m1 100,253 | channel m2 100,253 | P2A
                                └─ depth-1 node: channel m3 100,253 | channel m4 100,253 | P2A
payouts at E: distribution; each root output (into a depth-1 node, 2 members); each channel (100,000)
```

There is no leaf kickoff, leaf transaction, spare, kickoff payout or spare payout in S. A channel output is c = `channel_sat` + P(R) (P(R) = 253 at 0.1 sat/vB, `terms.md` 4.4). Its script is `KeyAgg(host, member)` with the BIP 86 tweak, which is CN-2 unchanged. The shape language is unchanged: a node whose child has one member puts that member's channel output where today it puts the output into the leaf kickoff.

**One fact makes S cheap to build and to check.** Today the output into a leaf kickoff, the leaf kickoff's output and the channel output all carry **the same script**, the BIP 86 key of MuSig2(host, member). The tree builder gives a one-member node that aggregate as its spent script, and the channel output reuses the leaf transaction's own spent script [C: `core/tree/model.c` `add_node`, `subtree` leaf branch; `spec/channel.md` CN-3a]. So S's last tree transaction differs from today's only in its output **amounts**.

## 2. What the designer says

- **The plain timeout tree has channels as its leafmost outputs.**
  - "The leafmost outputs of the timeout tree then have four channels between the clients and the LSP." [S 1242/1:335]
  - The inversion puts "at each transaction output of the tree, an alternate, `nLockTime`d transaction" [S 1242/1:351].
  - It is extended to the channel outputs: "the same technique that we use on timeout tree node inputs can be applied to the channel funding outpoints" [S 1242/1:424], which "also forces the LSP to publish its commitment transaction before the end-of-lifetime" [S 1242/1:441].
  - **S is this construction, node for node.**
- **The leaf state transaction and its kickoff exist for state changes.**
  - "Leaf nodes are always state transactions … They have decrementing `nSequence`" [S 1242/1:599-600].
  - "Parents of state transactions are kickoff transactions" [S 1242/1:602].
  - Kickoffs exist so that "a single participant doing unilateral exit only publishes O(log N) transactions" while state transactions race [S 1242/1:690].
  - "Transactions that are not state transactions do not have a relative timelock" [S 1242/1:973].
  - In 1.0.0 no transaction is a state transaction (owner decision 9). So the leaf kickoff keeps no state race at bay.
- **The stock exists to be sold, and is pointless with one client.** "If there is only one client, such a construction is pointless, as all the money the LSP has in the construction can only go to that client" [S 1242/1:452]. "The only way for the LSP to provide actual inbound liquidity is to lock up funds in an `L`-only output" [S 1242/1:929]. A K = 1 leaf sells nothing (`docs/full-scope/02-liquidity-sales.md` C-4; rule 1 makes the spare 799 sat).
- **He considered S and named its cost.** Asked why not "just a pure timeout-tree with LN-penalty at the leaves" [P 171], he answers: "the big problem with just using a timeout-tree is that you cannot really buy additional liquidity dynamically … you have to wait, or you have to join another tree" [P 173-175]; "we can always fall back to just using a JIT channel" [P 190]. He also calls it "one of the first designs for SuperScalar, which is just timeout-trees and we just ladder them" [P 244-246].
- **The on-chain fallback for receiving room** is a JIT channel: "if `B` cannot come online, the LSP does have to fall back to alternate methods, such as onchain" [S 1242/1:624]; "if the client leaf partner is offline, the LSP just falls back to opening an onchain JIT channel" [S 1143/7:16]. It can carry the factory's end date: "the LSP can instead fund an onchain channel with the client, with a timeout equal to the timeout of the current SuperScalar" [S 1242/2:767-770].
- **The coinless client.**
  - The goal is that clients do "not need an external UTXO to pay for onchain fees on unilateral close" [S 1242/2:219-225].
  - "they can trivially fee-bump this alternate timeout transaction to any level" [S 1143/26:16].
  - Tree nodes pay endogenous fees "default-paid by the LSP" [S 1143/13:11].
  - S keeps all three.
- **Kickoff arity 1 is his isolation device for shared leaves** [S 1242/1:957; 1143/16:23-26]. With one member there is nothing to isolate from.

**Reading [R].** For a one-member, never-replaced leaf, S is a match to the designer's construction, not a departure. T's leaf pair keeps the form of his state-transaction leaf without its function. `docs/design-2026-12/INVERSION-PLACEMENT.md` already reads 1.0.0's fixed levels as his timeout-sig-tree. S finishes that reading at the leaves. The departures that remain are 1.0.0's own: one member per leaf, no timed levels, nSequence 1. They are not S's.

## 3. Is S sound? Every path and every stop

### 3.1 Every output has a payout the member can bump from its own output

| Output on m's path in S | Spent before E by | From E also by | m's payout output in it |
|---|---|---|---|
| Funding | root kickoff; close; rotation close | distribution transaction | yes, one of n |
| Output into a fixed node (k members under it) | that node | its tree payout (k members) | yes, one of k |
| m's channel output (on the last tree transaction) | either commitment; (later) a release (6.3) | the channel payout | yes, the only output |
| P2A anchors | anyone | anyone | — |

There is no output on the path without a payout. Every payout has an output of m's own, so a coinless, unlocked member bumps it by a child on that output (`exit.md` 5.3). That is the whole of `KICKOFF-PAYOUT.md`'s M2 fix, reached by structure: the two-key transaction that stood between the member and its money (the leaf transaction) is gone. The payout invariant (`exit.md` 3.1) holds at every level, since nothing below is ever re-signed. In T1-4 the root output's payout pays each member 100,253, against the channel payout's 100,000 [X].

### 3.2 Every place the host can stop, and what m then gets at E

T1-4, S. m is coinless and unlocked; b is its balance (b ≤ capacity, CH-14). "Bump" is m's child at 10 sat/vB, no pin [X].

| Host stopped after | m sends at E | m is paid | m's bump at 10 sat/vB | T's figure for the same stop |
|---|---|---|---|---|
| nothing (G0) | distribution (253 vB, all 4) | 100,379 (first member 100,380) | 3,614 (any member may pay it) | 101,688; 3,614 |
| root kickoff (G1) | root output's payout (167 vB, m and its sibling) | 100,253 | 2,763 | 101,562; 2,763 |
| depth-1 node, m's channel on chain (G2) | channel payout (124 vB) | 100,000 | 2,337 | T's G2 is 101,309 / 2,337; T has two more stops, the kickoff payout (101,056 / 2,337) and the leaf transaction (channel payout 100,000 + spare 546) |
| its current commitment | — | b | — | same |
| a revoked commitment | penalty | the whole channel output less fees (O-1) | penalty ladder | same |

**The races that remain, and whose money they are over:**

1. **The host's current commitment against the channel payout at E** (D2-6, D2-7). This is unchanged. The race is over capacity − b, the late host's penalty, under 6.4's gain budget. m ends with at least b.
2. **A host tree transaction stuck in a mempool at E.** For example, the host's depth-1 node, pinned below the market, against the root output's payout.
   - **What m can lose.** If m does not win, the host's node confirms and the walk goes down: the channel payout against the host's commitment, at least b. So what m risks is the payout less b: the host's penalty again. Under S this is the only kind of competitor, at every level.
   - **What the merged rules say.** In T, `exit.md` 6.4 gives the leaf kickoff's output a special budget: 25% of the whole kickoff payout (#247). That budget can spend the member's own balance when b is above three quarters of the payout (Q-KB-1, `docs/KNOWLEDGE-BASE.md` 9). It applies to no other output.
   - **The rule S should use.** Every end-date bid at most min(5.4's budget, the payout's share − b). That is the cap job `kickcap` applies to T's kickoff payout, now one rule everywhere. Q-KB-1 is then answered by construction (D-sololeaf-4).
   - **The residual.** With b near capacity, a coinless member then does not out-bid a below-market host pin. It waits until the pin is mined or cleared. That is a delay; nothing of b is at risk. T has the same delay at its upper levels today: there the gain rule applies too, since the next level's payout pays the member the same.
3. **The spare's CSV race at E.** This is gone, with the spare. It takes the residuals D-b012-26 to D-b012-28 with it.

**Every host stop point leaves m a payout from its own output. No race is over b.**

### 3.3 TRUC, pinning and the shared last transaction

In S the last transaction before m's channel is shared with its siblings, as T's depth-1 kickoff already is. A version-3 transaction may have one unconfirmed child of at most 1,000 vB [S: BIP 431; `exit.md` 4.2].

- **Two members of one last node both wanting it confirmed.** Before E, only a child on its P2A can bump it: channel payouts and the host's commitment carry nSequence 1 and wait for it to confirm. Either member's child confirms it for both, and TRUC sibling eviction lets the higher bid replace the lower. This is exactly T's situation at every shared kickoff today. At E, the alternative is one shared payout, which pays both members, so the members' interests are aligned.
- **The host's commitment as the child.** It cannot be: its nSequence is 1 (`channel.md` 4.1, C8).
- **A sibling's own commitment as the child: new in S, and fixed by an existing rule.**
  - **The problem.** The member's commitment has nSequence 0xFFFFFFFE (`channel.md` 4.1). In T it spends the member's own leaf transaction. In S it spends an output of the **shared** last transaction. A sibling (perhaps the host's sockpuppet) could broadcast its own commitment as that transaction's one TRUC child. That would take the slot m's anchor-only child needs: the "free pin by the next pre-signed level" of `exit.md` 5.5.
  - **The bound.** Sibling eviction bounds it as it bounds the P2A pin: the occupant's fee plus the incremental fee, and a child of at most 1,000 vB.
  - **The rule.** C8's nSequence rule already names the fix: nSequence 1 on "every pre-signed transaction spending a tree output that someone other than the member can complete" (`exit.md` 5.5 mitigation 1). Under S a sibling's commitment is exactly such a transaction. So **the member's commitment takes nSequence 1 under S.**
  - **The cost.** None: CN-5 already forbids broadcasting a commitment before its funding transaction confirms. It also removes BOLT departure D3's exemption (`channel.md` 15).
- **The keyless P2A pin and replacement cycling.** These are unchanged in kind (`exit.md` 5.5). Anyone can pin any tree transaction's P2A, in T as in S. S removes two pin points per member, the leaf kickoff and the leaf transaction.

### 3.4 A sibling's exit puts my channel on chain early

When m's sibling leaves alone, or the host forces it out, the shared last transaction confirms, and m's channel output is on chain. In T the same event puts m's output into its leaf kickoff on chain, with its leaf kickoff and leaf transaction still unpublished.

- **The channel keeps working.** Commitments spend the confirmed outpoint (CN-1, from the held tree). Payments continue, and no state changes.
- **Its dates move earlier for the host and later for m's deadlines.** n_host(m) falls to 1 (the commitment), so `host_force_by(m)` moves to E − 2 − 6 − 8 = E − 16 on signet. m's payment allowance shrinks with its missing steps, so it can accept payments with less expiry. All formulas of `exit.md` 4.4 already count missing steps.
- **Its end-date payout is the channel payout,** 100,000, where before the exit it was 100,253 (G1) or 100,379 (G0). In T the same event moves m from 101,688 to 101,309. Either way the loss is a few hundred satoshis of the host's prefunded surplus, never principal.
- **Penalties and the watch interval are unchanged.** In both T and S the host can publish m's path at any moment: three transactions in T, one in S. The watch interval, W − B − A − M, is counted from the revoked commitment's confirmation (`exit.md` 4.4), never from a warning given by the path. In S the warning is just shorter. No rule relies on it.
- **The host can force m out more cheaply.** Forcing needs one commitment instead of leaf kickoff, leaf transaction and commitment. That is good for the host's duty, and costs m nothing.

### 3.5 Forcing one member out, cooperative leave, rotation release

- **Forcing (H6).** The host publishes m's path and its current commitment. In T1-4 that is 3 transactions in S against 5 in T. There is no spare to sweep, so `host_spare_by` and its 144 blocks disappear. Forcing starts at `host_force_by(m)` = E − (B − 1) − n_host(m)·A − M_host, which is E − 28 for a whole T1-4 path in S, against E − 184 for `host_spare_by` in T. The member gets b on the commitment, as in T.
- **The end-date placement** shrinks with it. In T the rule is E − E_wd ≥ (B − 1) + S_spare + (D + 3)·A + M_host, 184 blocks at D = 2. In S it is E − E_wd ≥ (B − 1) + (D_S + 1)·A + M_host, 28 blocks for T1-4's two tree levels.
  - The placement decision of 2026-11-17 existed so that forced members would not be paid the spare for going silent (`exit.md` 4.4). Rule 1 shrank that spare to 799 sat, which left D-b03spec-6 open. S removes the spare, so the decision and the open point both go.
- **Cooperative close and rotation.** These are unchanged: they spend the funding output (`close.md`; `01-early-leave.md` 4.4).
- **Leaf release (b′, `01-early-leave.md` 4.3, to be specified).** In T it spends the output **into** the leaf kickoff. In S that output is the channel output itself, so the release becomes a spend of the channel outpoint: at b = 0, with nothing in flight, to the host. It is signed under the same key as today's release (CN-3a already notes that key is the channel's). It competes only with commitments of the same outpoint:
  - m's latest commitment pays m 0;
  - a revoked host commitment pays m its old balance, which the host would not choose.
  - So it is safe at b = 0 [R]. CN-3a and CN-4 need the same one-purpose amendment as in T, with "the channel outpoint" in place of "the output into the leaf kickoff".

## 4. S, D and T compared, to the satoshi and the byte

All [X] unless marked. T is rule 1 with #215. Shapes: T1-4 [3]; 64 members [4, 4, 3] (depth 4 in T, 4 tree levels in S); 23 members [4, 3].

### 4.1 Capital, items, signatures, sizes

| | T | D | S |
|---|---|---|---|
| T1-4 funding (host capital) | 407,019 | 406,007 | **401,783** |
| 23 members | 2,341,075 | 2,335,256 | **2,310,968** |
| 64 members | 6,513,634 | 6,497,442 | **6,429,858** |
| Saving against T, per member | — | 253 | **1,309** (5,426 at R = 10 sat/vB) |
| T1-4 tree transactions / payouts / signing items | 11 / 19 / 30 | 7 / 15 / 22 | **3 / 7 / 10** |
| 64 members: items (the host signs every one) | 490 | 362 | **170** |
| Partial signatures per member, T1-4 / 64 | 10 / 14 | 8 / 12 | **5 / 9** |
| Tree transactions per member path, T1-4 / 64 | 4 / 6 | 3 / 5 | **2 / 4** |
| Tree transactions per member against `GZ_TREE_MAX_NODES` (800, sized "3 per member" for 256 members) | about 3 | about 2 | **about 1** |
| Items limit (`GZ_SIGN_MAX_ITEMS`, 8 per member) | 7.7 per member at 64 | 5.7 | **2.7** |

The distribution transaction's 230-member TRUC bound (`exit.md` 4.2) is the same for all three.

### 4.2 Time (signet constants)

| | T | D | S |
|---|---|---|---|
| Path length n (T1-4 / 64) | 5 / 7 | 4 / 6 | **3 / 5** |
| Leaving alone, every step missing: n·A + (B − 1) blocks, T1-4 | 32 | 26 | **20** |
| Payment allowance `min_final_cltv_delta` ≥ (n + 1)·A + (B − 1) + M, T1-4 / 64 | 52 / 64 | 46 / 58 | **40 / 52** |
| End date after the wind-down (placement), T1-4 / 64 | 184 / 196 | 178 / 190 | **28 / 40** |
| `host_force_by` for a whole T1-4 path | E − 40 (forcing starts at E − 184) | E − 34 (starts at E − 178) | **E − 28** |

### 4.3 Fees above R (sat), T1-4

Children are 111 vB (`exit.md` 5.10). The commitment and the sweep follow `channel.md` 6.4.

| At 1 / 10 / 50 / 200 sat/vB | T | D | S |
|---|---|---|---|
| Member pushes its whole tree path | 0 / 10,626 / 53,386 / 213,736 | 0 / 8,289 / 41,649 / 166,749 | **0 / 5,526 / 27,766 / 111,166** |
| Member leaves alone (`C_leave` + commitment + sweep) | 137 / 15,306 / 78,186 / 313,986 | 137 / 12,969 / 66,449 / 266,999 | **137 / 10,206 / 52,566 / 211,416** |
| The same at 64 members | 813 / 22,534 / 114,534 / 459,534 | 813 / 20,197 / 102,797 / 412,547 | **813 / 17,434 / 88,914 / 356,964** |
| Host forces one member (path + its commitment, 308·r − 20 [R]) | 288 / 13,686 / 68,766 / 275,316 | 288 / 11,349 / 57,029 / 228,329 | **288 / 8,586 / 43,146 / 172,746** |
| Whole T1-4 tree on chain (tree transactions only), at 10 | 28,689 | 19,341 | **8,289** |
| `C_leaf` (the member's own state at E; the opt-in host reserve) | 0 / 2,337 / 11,737 / 46,987 | the same | **the same** (the channel payout is the 124-vB state in all three) |
| `C_factory` (worst stall, as a lone bumper) | 0 / 2,337 / 16,486 / 71,086 | about T's | **0 / 3,235 / 17,795 / 72,395** |
| What a member abandoned at E nets at 10 sat/vB, best and worst stall | 98,074 (G0) to 97,663 (G4) | — | 96,765 (G0) to 97,663 (G2) |

`C_factory` is higher in S and abandoned members net less at the shared stops. That is the same 1,309 sat per member that S does not lock: in T the host prefunds it and forfeits it to an abandoned member.

### 4.4 Attack surface

| | T | S |
|---|---|---|
| Pre-signed transactions a member holds (T1-4) | 10 | 5 |
| Pin points on a member's path | 4 tree + payouts | 2 tree + payouts |
| Host-alone script path on any output | the spare's 144-block CSV | **none** (C5's one exception goes) |
| Special end-date bid rules | kickoff payout (25% of the whole, Q-KB-1); the spare's climb (D-b012-27, -28) | **one rule** (the penalty cap) |
| One key on two outputs (CN-3a) | yes: the leaf kickoff's output and the channel | **no** |
| Residuals carried | D-b012-26/27/28 (spare pins), Q-KB-1, D-b03spec-6 (placement), RD2-15c's "below b after fees" under rule 1 (D-215-2) | the below-market pin delay at shared levels (also in T) |
| New exposure | — | a sibling's commitment as the TRUC child (3.3), closed by nSequence 1 |

### 4.5 Code and spec, removed and written

**Removed, or never needed, for design-2 trees** (INTERIM trees keep their leaf pairs until MT-07 retires them):

- **Tree (`core/tree`).** The leaf branch's spare, its CSV leaf and the leaf state's split in `model.c`. The kickoff payout and the spare payout in `payout.c`. In `checks.c`: the kickoff payout's C8 checks, rule 1's spare checks (steps 4 and 5 of `terms.md` 4.2a), the leaf-kind row, CN-3a's second output and the payout invariant's K = 1 case.
- **Exit (`core/exit`).** In `exit_engine.c`: the leaf competitor's 25% rule (`pay_vs_leaf`), the spare's bid (6.4 step 3), and publishing the leaf transaction. In `exit_force.c`: the spare sweep and `host_spare_by`.
- **Signer, node, tests.** The signer's spare sweep for design 2. The zero-balance gate's kickoff-payout condition. RD2-15a to RD2-15g. Test vectors AC6 and AS (the kickoff-payout and spare cases).
- **Size.** #247 added 878 lines of product code in 17 files, mostly the exit engine's end-date walk [C: `gh pr view 247`]. Its generic part stays: the walk, the own-output bump and 5.4's budget.
- **Specs.** `KICKOFF-PAYOUT.md`, the spare half of `SPARE-LIQUIDITY.md` and `terms.md` 4.2a would describe T only.

**Written.**

- **Tree.** A builder branch: a one-member child is a channel output. The C8 rows: every one-member child of a node is a channel output of exactly c; no spare; no leaf kickoff.
- **Import check.** The prefix rule of 5.1.
- **Specs.** `exit.md` 3.1, 4.2, 4.4, 5.10, 6.4 and 11.4. `channel.md`: CN-3a's simplification and the member commitment's nSequence 1. `safety-rule.md`: C5, C8, 12 and 13. `messages.md` record 52 (8 below).
- **Vectors and tests.** New vectors X10 to X14 for S. The regtest scenarios of 8.3.

**Estimate [R].** One SAFE spec PR, then one SAFE code PR, with S deleting more than it adds. Both sides of the estimate are unverified.

## 5. What adopting S costs

### 5.1 The byte-for-byte check against the import: kept, as a prefix

Today the member builds its tree twice: with Gazpacho's builder, and with the imported SuperScalar builder at pin `50f7fa13`. It compares the two byte for byte after the nSequence and outpoint patch (`DESIGN-2-BUILD.md` 2.4 (c); `terms.md` 4.2a step 3). The import always ends a one-member subtree with a leaf kickoff and a leaf state transaction [C: `src/factory.c:1659-1669`, via `terms.md` 4.2]. It cannot build S's shape. But S's tree **is the top of** the tree the import builds, under one condition: the import is given amounts that make each output into a leaf kickoff worth exactly c.

- **Scripts.** That output is the BIP 86 key of MuSig2(host, member). So is S's channel output (section 1).
- **Amounts.** In capacity mode (#495, `factory_set_member_capacities`, `factory_set_leaf_stock`) the import makes each fixed node's output exactly R1(child) = capacity + stock + fee(leaf kickoff) + fee(leaf transaction) + 480 (`terms.md` 4.2a). Give it the capacity c′ = c − S_min(R) − fee(1) − fee(2) − 480, with the stock S_min(R): 100,253 − 799 − 13 − 17 − 480 = **98,944** at 0.1 sat/vB [R]. Every output into a leaf kickoff is then exactly c, every node above is S's node, and the funding is S's.
- **The distribution transaction.** The import's capacity branch pays each member capacity + stock share + an equal share of the rest. With c′ that is c′ + S_min + 510 + S's share = c + S's share. The remainder of the division falls identically, because the rest differs by 510·n [R].
- **The check.** Build the import as above, drop every leaf kickoff and leaf state transaction, patch nSequence and outpoints as today, and compare every remaining byte and sighash with S. **Every transaction of S's tree and its distribution keeps its second, independent build.**
- **The payout oracle** (#508, piece B5, still to land). #508's one-member tree payout on the output into a leaf kickoff spends value c to the member at lock time E. Once scripts and nSequence are normalised, that is S's channel payout byte for byte. So the oracle covers S's channel payouts too.
- **The risk.** The rule is [R]. Experiment E1 (8.3) must show it byte-identical before any S code is reviewed. If it fails, the fallback is a vector-only second build (`tools/spec-vectors.py` in Python), which is weaker (D-sololeaf-2).

**Could upstream take the shape?** Upstream SuperScalar (`8144225309/SuperScalar`, pin `50f7fa13`) would need a "channel leaf" option: one-member subtrees as plain outputs of their parent. It is small, and useful to the hand-off of decision 5, but nothing waits on it, because the prefix rule keeps the check. Hand-off only, by the owner.

### 5.2 Txids, vectors and signet

- **Every design-2 txid changes,** and with it vectors X10 to X14, AC6, AS and the RD2 expectations. INTERIM vectors and txids do not change. There are no users and no saved design-2 factories with balances to keep (B0-3 is not closed).
- **Slice 1.5's signet results stand.** Both runs (2026-11-25, and 2026-12-11 to 12-14) used INTERIM trees with no balances (`docs/SLICE-1.5-PLAN.md`; `FUNDS.md`), and S does not touch the INTERIM profile. **Nothing must be repeated.**
- **No design-2 signet run exists yet.** S needs the same design-2 signet set that T still needs.

### 5.3 Merged work and running jobs

| Work | Under S |
|---|---|
| #247 (B0-1/B0-2, the kickoff payout and payouts in M2) | The kickoff payout goes. The payouts-in-M2 counting stays, with S's smaller counts. The generic end-date walk stays |
| #261 (#247's Lows) | Follows #247 |
| #276 (exit cost display) | Stays. The formulas change: `C_E` = the channel payout's bump; `C_leave` over 2 fewer steps. A FAST follow-up |
| #282 (B9-2, the design-2 round in the node) | Stays; it is generic over items. Its counts and tests use S's trees |
| SL2-B9 pieces still to come | Unaffected in kind; fewer items |
| Job `rule1` (spare rule 1, in progress) | **Its bottom-up sizing and the import's capacity mode are exactly what S's builder and the prefix rule need.** Let it land. Its spare amounts and checks become T-only and are removed with S |
| Job `kickcap` (capping the kickoff payout's bid) | Its rule becomes S's general rule (3.2, D-sololeaf-4); the kickoff-payout code it caps is removed. Pause it, or keep only its general cap |

## 6. The full 1.0: solo and shared leaves

**Can a factory mix them, or choose?**

- **Choose, per factory: yes, simply.** A lobby term `leaf_kind` would take two values:
  - `solo`: S;
  - `shared(K)`: the designer's leaf kickoff, a leaf state with K channels plus a stock, and sales (`02-liquidity-sales.md`).
  - The import builds shared leaves natively, so the existing check covers them. Record 52 (`spare_rule`, added by `rule1`) could carry it (8 below).
- **Mix inside one tree: possible, later.** A node's output may feed a child node, a solo channel, or a shared leaf's kickoff. The transactions allow it. The shape language does not: `terms.md` 4.1 has one leaf kind per entry. For the prefix check, the import would need per-position leaf widths. Defer until shared leaves exist (D-sololeaf-6).

**Does S help or hurt shared leaves later?**

- **It helps.** Shared leaves are a different object: K channels, a stock with no host path (C-1), chained sale steps, no kickoff payout (C-16, blocked). Almost none of T's K = 1 leaf-pair code would carry over to them. S keeps solo factories at the designer's simplest form, so shared leaves are added as a new kind rather than grown out of a vestigial one.
- **It does not hurt.** A timed layer (`03-timed-levels.md`, TLV-2) comes only with K > 1 sales. A solo channel may still sit on a state transaction later: his leafmost state transactions have channel outputs [S 1242/1:559-593].

**Where solo members get more receiving room:**

| Way | Who must be online | Cost and wait | Source |
|---|---|---|---|
| A bigger channel at join (per-member `channel_sat`, `terms.md` open point 6) | the member, at the lobby | host capital for the factory's life, priced upfront ("a higher account balance is a larger risk on the LSP and must be paid for"); no wait later | asked at [P 213-217]; cost 1242/2:179-214 |
| Sending out first | nobody | free | — |
| The next factory (rotation, a larger channel) | the member, at a rotation window | waits for the next rung (daily in the designer's ladder) | [P 173-182]; 1242/1:870 |
| An on-chain JIT channel ending at the factory's E | the member and host | one on-chain funding at the market; immediate | 1242/2:762-784; 1143/7:12-16; 1242/1:624 |
| A shared leaf's sale (K > 1, needs `shared(K)`) | the member, the host and **every other member of the leaf** | off-chain, cheap, immediate when all are awake | 1242/1:622; 1143/16:34-37 |

**Who must wake, and what happens when a neighbour is asleep:**

- **A solo member** never needs a neighbour. It wakes for rotation once per factory life, and for its own payments. A sibling's exit costs it a few hundred satoshis of end-date surplus (3.4), and nothing else.
- **A shared-leaf member** needs its leaf partner(s) online to buy room [S 1242/1:622]. If one is asleep, the host falls back to a JIT channel [S 1143/7:16]. A partner's exit ends cheap sales for the rest of the leaf: "can no longer cheaply purchase additional inbound liquidity" [S 1242/1:694]. A partner who never returns forces a costlier exit on the host at E. The host also locks a stock per leaf.
- **[R]:** solo suits members who receive within a known limit, and members who cannot be woken reliably. Shared suits active receivers grouped by uptime [S 1242/1:943-951].

## 7. Trying to break S

What would make S a mistake, strongest first:

1. **Time to a working product.** T's code is largely merged (#247, #261, #276, #282). `rule1` and `kickcap` are running. S means one more SAFE spec and code round on the money path: builder, checks, exit engine, vectors and regtest. If the owner needs balances on signet within days, building S now delays that. *Answer:* S deletes more than it adds, and every later piece (sales, timed layers, the 64-member cap, rotation, the tower blob) gets smaller. But the delay is real (D-sololeaf-7).
2. **The prefix check might not hold.** If E1 shows the import refusing c′, or any byte differs, S loses its independent second build for the tree's last level. It would rest on one builder plus vectors. *Answer:* run E1 first. If it fails, stop and re-decide (D-sololeaf-2).
3. **The host's stake at E is smaller.** An abandoned member nets about 1,300 sat less at the shared stops (4.3). The designer's "the LSP always has something to lose at the timeout" [S 1242/1:386] then rests on the capacity and the member's opt-in reserve alone. *Answer:* rule 1 already reduced T's stake to 1,056 sat (`SPARE-LIQUIDITY.md` 6, "the catch"). The opt-in reserve (OD-16 (b)) is per leaf and unchanged in S. The capacity is the designer's coverage [S 1242/2:315-326].
4. **A sibling can put my channel on chain.** After that the host can publish a revoked commitment with no preceding tree step. *Answer:* in T the host can publish my whole path at any time anyway. The watch interval never counted on the extra steps (3.4).
5. **The shared last transaction's child slot** (3.3). If nSequence 1 on the member's commitment were refused, a sibling's commitment could pin the slot. Sibling eviction bounds that like any P2A pin, but it is a new class. *Answer:* make nSequence 1 part of S, not optional (D-sololeaf-3).
6. **A below-market host pin at a shared level freezes a coinless member near full balance** until the pin clears (3.2). *Answer:* T has the same at its upper levels, and S's rule never lets the member's bid spend its own balance. It is a delay, never a loss. It is stated as a residual, as T's pin residuals are.
7. **Upstream divergence.** Gazpacho's design-2 trees would no longer be upstream's shape. A later re-import must pass the prefix rule, or upstream must add a channel-leaf option.
8. **Leaving the designer's SuperScalar for solo members.** *Answer:* for one member his SuperScalar adds nothing (1242/1:452). S is his timeout tree, which he names as SuperScalar's first design [P 244-246]. Gazpacho's departures are one member per leaf and no sales, and those exist under T too.
9. **Wider last nodes.** With last-node arity k, one exit puts k − 1 sibling channels on chain. *Answer:* the siblings lose only end-date surplus (3.4), and shapes stay as `terms.md` 4.1 allows. A wider last node is a later shape choice, not part of S.
10. **The member wants in-factory sales.** It cannot have them under T either: rule 1's spare is 799 sat, and C-4 dropped K = 1 sales. It needs `shared(K)` in either case.

Nothing found here makes S unsound. Points 1 and 2 could make it the wrong choice *now*. Point 3 is a value judgement for the owner.

## 8. Recommendation, order of work, tests

**Recommendation: adopt S for every new design-2 factory, and keep T only for INTERIM trees.** The order of work:

1. **Let `rule1` land** for its bottom-up sizing and capacity-mode import. Pause `kickcap`, or narrow it to the general penalty cap (3.2).
2. **Experiment E1 first** (a unit test, no signet coins): the import in capacity mode with c′ and S_min, cut at the leaf pairs, compared byte for byte with S's model. Cover T1 shapes from 3 to 16 members at R = 0.1, 1 and 10 sat/vB, and 23 and 64 members. **Gate: identical, or stop.**
3. **One SAFE spec PR.**
   - `exit.md`:
     - 3.1: the table of 3.1 here; the leaf rows go;
     - 4.2: n = D_S + 1;
     - 4.4: `host_spare_by` and S_spare go, and the placement is restated;
     - 5.5: the member's commitment under mitigation 1;
     - 5.10: `C_E` = the channel payout's bump;
     - 6.4: the leaf bullets and step 3 go, and the penalty cap is added;
     - 11.4: the tests below.
   - `channel.md`: CN-3a (one output per key), 4.1 (the member's commitment nSequence 1), the D3 note.
   - `safety-rule.md`: C5 (no exception), C8 (a "solo channel" row in place of the leaf-kind, spare and kickoff-payout rows), 12 (the gate's B0-3 condition: an S tree, or a held kickoff payout for a saved T tree), 13.
   - `terms.md`: 4.2 and 4.2a (the funding is R_S(root), with R_S(member) = c).
   - `messages.md` record 52: a new value `2` = solo channel leaves, which every new design-2 proposal names. No new record number.
4. **One SAFE code PR.** The pieces of 4.5, with one commit each.

**Tests.** Every one asserts amounts and txids.

- **E1** (above).
- **RS-1, the M2 case.** On regtest, the host publishes m's path to the last tree transaction and stops, during a spike (`-blockmintxfee` as RD2-15a). Coinless m sends the channel payout with an own-output child of exactly ⌈10 × 235⌉ − 13 = 2,337 and nets exactly 97,663. No input from m's wallet is spent.
- **RS-2, a sibling's commitment cannot take the child slot.** A sibling broadcasts its commitment while the last tree transaction is unconfirmed, and it is refused as non-BIP68-final.
- **RS-3, the pinned shared transaction at E.** The host's depth-1 node is pinned below the market at E.
  - With b = 30,000, m's root-output payout replaces it within the penalty cap, and m gets exactly 100,253 less its child.
  - With b = 100,000, m does not bid; m's wallet spends nothing; after the pin clears, m gets at least b.
- **RS-4, a sibling's exit.** m's channel works on chain; payments continue; at E, m gets exactly 100,000 from the channel payout, or exactly b from the host's forcing before `host_force_by(m)` = E − 16.
- **RS-5, refusals at signing.**
  - The amounts: a channel output 1 sat short; a channel output 1 sat over.
  - Rejected outputs: a spare output present; a leaf kickoff present; any script path on a channel output.
  - The commitment and payouts: a member commitment whose nSequence is not 1; a missing channel payout; a payout paying the host.
  - Each is refused with its reason, and nothing is signed.
- **The gate.** A rule-2 factory credits only when the member holds every payout of its path.

## 9. Decisions, tagged

- `D-sololeaf-1 [OPTIONS] The one-member leaf — designer: a plain timeout tree whose "leafmost outputs" are the channels, with an nLockTime alternative on each (1242/1:335, :351, :424-442); the leaf state and its kickoff exist for replaceable states (1242/1:599-602, :690); one client makes the stock "pointless" (1242/1:452); "just timeout-trees" is "one of the first designs for SuperScalar" (podcast 2024-10-31) — options: S (the channel on the last tree transaction); D (drop the leaf kickoff only); T (today, rule 1, #215, kickcap) — choice: S for every new design-2 factory, T kept for INTERIM trees only: every output then has a payout bumpable from the member's own output, the M2 gap is gone by structure, and funding, items, path, exit cost, payment slack and end-date placement all fall (section 4); D keeps the spare's CSV, its races and its placement for one transaction less — revisit if E1 fails, if the owner wants balances on signet before an S code round can land, or if a host's forfeit per abandoned member is to be kept.`
- `D-sololeaf-2 [OPTIONS] The independent check under S — the import cannot build S's shape (leaf pairs always) — options: (a) the prefix rule: the import in capacity mode with c′ = c − S_min − fee(1) − fee(2) − 480 and stock S_min, leaf pairs cut, then today's patch and compare; (b) a vector-only second build in Python; (c) ask upstream for a channel-leaf option — choice: (a), gated by experiment E1; (c) as an owner hand-off; (b) only if (a) fails — revisit at E1's result or an upstream re-import.`
- `D-sololeaf-3 [CRITICAL] The member's commitment as the shared last transaction's TRUC child — in S a sibling's commitment (nSequence 0xFFFFFFFE today, channel.md 4.1) spends an output of a transaction other members need confirmed, and could take its one child slot — options: nSequence 1 on the member's commitment; accept a bounded pin like the P2A's — choice: nSequence 1, as C8's own rule already requires for "every pre-signed transaction spending a tree output that someone other than the member can complete" (exit.md 5.5); no cost, since CN-5 already waits for confirmation — revisit never while S stands; it is a condition of S.`
- `D-sololeaf-4 [OPTIONS] The end-date bid under S — T: 6.4's gain budget, and for the leaf kickoff's output 25% of the whole kickoff payout (Q-KB-1: can spend the member's own balance) — options: (a) every end-date bid at most min(5.4's budget, the payout's share − b), the host's lateness penalty; (b) keep 25% of the whole at the last shared level — choice: (a): in S the only thing any competitor can take is the penalty, so (a) never spends b and never loses it; the residual is a delay under a below-market pin, as T has at upper levels — revisit if the owner prefers to bid from the balance to end a freeze sooner.`
- `D-sololeaf-5 [UNCLEAR] The host's stake per abandoned member — designer: "the LSP always has something to lose at the timeout" (1242/1:386), by the reserve clients impose — S: an abandoned member nets about 1,300 sat less at the shared stops than in T (4.3), since S prefunds no leaf pair; the opt-in host reserve (OD-16 (b)) and the capacity itself are unchanged — options: accept; a minimum per-member surplus in the tree — choice: accept; rule 1 already reduced T's stake to about 1,000 sat — revisit if signet shows hosts abandoning members at E.`
- `D-sololeaf-6 [OPTIONS] Solo and shared leaves in the full 1.0 — options: a per-factory lobby term (solo or shared(K)); a mix inside one tree; solo only — choice: per factory first (record 52 values), a mix later once shared leaves exist and the shape language and the import's per-position widths allow the prefix check — revisit when shared leaves (Slice 6a) are specified.`
- `D-sololeaf-7 [OPTIONS] When — options: now, before more is built on the leaf pair (let rule1 land, pause kickcap, E1, one spec PR, one code PR); after a first design-2 signet milestone on T; never — choice: now, pending the owner: every piece built on T's leaf pair (the tower blob, the B0-3 gate, vectors, regtest, rotation's release) is work S would delete — revisit if the owner needs balances on signet within days, in which case T ships first and S follows before any mainnet build.`

## 10. What this study did not check

- **No code was built or run.** Every figure is [X] from the study's calculator or [R]. E1 and the vectors must fix them.
- **The prefix rule is unverified.** In particular, whether the import accepts c′ in capacity mode at every rate and shape, and whether its distribution's capacity branch matches as reasoned.
- **The host's commitment cost** (308·r − 20) is fitted to `SPARE-LIQUIDITY.md` 7's three figures. It is not derived.
- **The effort estimate** of 4.5 is not measured.
- **TRUC sibling eviction against a commitment-sized occupant** was reasoned from BIP 431 and `exit.md` 5.5, not run. D-sololeaf-3 removes the case anyway.
- **Mixed trees** (6) were not designed beyond their transactions.
