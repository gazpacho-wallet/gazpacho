# Shared leaves in the same slot as a solo channel: design study

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Design study, 2026-12-17, job `sharedexit`, fix round 1 (review rev297a). **No product code, no spec change.** Lane: SAFE (it is about the tree, the payouts, the signing round, the exit engine and the member's checks; nothing here is built or adopted). Money choices are tagged for the owner, not decided. The one-page summary is in the coordinator's review folder.

**The owner's decisions (2026-12-17).**
- 1.0 is shared leaves with a real stock the host sells from.
- Solo leaves are the first stage of building that, not a separate mode. **A leaf slot must hold either.**
- Build order: payments, safe exits, renewal, then shared leaves and liquidity sales (JIT first, as a rare fallback).
- Solo leaves are **not yet approved**: the research goes to the owner first.

**Three problems.**
- **P1.** Leaving takes one more transaction after every sale.
- **P2.** A member with no on-chain coin can be stuck when the host publishes part of a shared leaf and stops.
- **P3.** Shared leaves must attach later without rebuilding the tree, signing or exit code.

**Marks.**
- **[S]** the designer's words, `topic/post:line` of the raw post at `https://delvingbitcoin.org/raw/<topic>/<post>`, read first-hand on 2026-12-17 (1143/7, /13, /16, /26, /27; 1242/1, /2).
- **[C]** read on `origin/main` at `4bcea43b`.
- **[X]** computed by this study's calculator. It uses the rules of `spec/terms.md` 4.2 and 4.4, `spec/exit.md` 3.1 and 5.10, and `safety-rule.md` C8's payout rows. It reproduces `02-liquidity-sales.md` 6.2-6.3 exactly (S₁ 149,490; 74,616; 200,255; 199,871; 174,616), and the review recomputed every figure by hand.
- **[R]** reasoning here, to be fixed by a vector or a test.
- **[S-note]** figures taken from the solo-leaf study (`docs/notes/solo-leaf.md`, branch `solo-leaf-note`, not yet on main).
- Figures use T1 (`channel_sat` 100,000) at R = 0.1 sat/vB unless stated, with the signet constants A 6, B 3, M 14 (`spec/exit.md` 4.3). "Bump" means the coinless member's child on its own payout output (`exit.md` 5.3), at the stated market rate.

**Names used here.**
- **S**: the solo-leaf study's candidate. The last tree transaction pays each member's channel output directly, with no leaf kickoff, leaf transaction or spare.
- **X**: the coordinator's candidate. The last tree transaction pays A's channel, B's channel and a **stock** (key path of A, B and the host H only) as **sibling outputs**. Each has its own end-date payout. There is no leaf kickoff and no leaf transaction. Sales hang below the stock.
- **Y**: one shared output per slot. The last tree transaction pays an output A&B&H, which a **leaf transaction** spends into the channels and the stock. Today's `02-liquidity-sales.md` design is Y with an arity-1 leaf kickoff on top.
- A **slot** is one leaf position: solo (one channel) or shared (K channels and a stock).

## Contents

0. The answer
1. **What solo needs now** (priority 1): D-8, the reservations, and test E2
2. The candidates and the worked factory
3. What the designer says, and how ours differs from his drawing
4. Every stop, net of end-date fees, 0, 1 and 3 sales (question 1)
5. I1 + I2, C-16 and the upper payouts (question 2)
6. P1: the cost of every sale, chain against units, folding at renewal (question 3)
7. P3: attaching shared slots to the solo design (question 4)
8. The replaceable leaf (question 5)
9. Trying to break it
10. Tests to write first
11. Decisions, tagged, and which the owner is needed for now
12. What this study did not check
13. Changes, rev297a

---

## 0. The answer

**The coordinator's candidate X is sound, in the shape the designer draws.** His newest shared leaf has exactly "`A&L`, `B&L`, `A&B&L` [stock], `C&L`, `D&L`, `C&D&L` [stock]" as sibling outputs of one transaction [S 1242/1:713-731; first in 1143/16:39-60]. X is S plus one stock output per shared slot.

**Where his drawing differs from ours (section 3.1).**
- His transaction is a replaceable Decker-Wattenhofer state, its stock has a host `or(L&CSV)` path, and old states are poisoned. Ours is a fixed tree node with nSequence 1, no host path and no poison.
- **What we lose:** cut-through, moving stock between slots, and the host's own recovery of unsold stock. That is why P1 is structural in X.
- **What we gain:** no relative delays in payments, and no stall or poison races.

**Findings.**
- **Existing channels are untouched by any sale.** A sale spends only the stock. Every member's original channel keeps S's path, payout, payment allowance and exit cost, whatever is sold.
- **P2 shrinks to one case.**
  - No transaction signed after creation stands between a member and its original channel. N_AB itself has three signers, but it is signed once, at creation, like every tree node.
  - So every host stop leaves every member a payout it can bump from its own output.
  - **The end-date fee.** Each coinless member pays, from its own money, the fee to collect what it is owed at E. That is the designer's "minus mining fees" [S 1242/2:273]. In the worked factory a solo member's fee is at most 3,614 sat at 10 sat/vB and 18,174 at 50.
  - **Nothing else is lost** within the net coverage rule of section 4.4: original channels, non-buyers, and buyers whose credit the wallet allowed.
- **Coverage must be net of fees (section 4, review H1).** The first draft compared balances with *gross* payouts. At 50 sat/vB, a buyer it called "safe" in the 3-sale example nets 162,004 against a capacity of 190,000.
  - **The corrected rule.** A coinless credit is allowed only while the least row, less the bumps of every payout in it at a planning rate r_p, exceeds the member's capacity by a freeze slack F.
  - The member must also recheck this before signing **any** step, a partner's included.
- **The sentence for the user**, with M4's figures at r_p = 50 sat/vB: *"Without an on-chain coin, a host that stops can cost you only the on-chain fee to collect your money at the end date (here at most 3,614 sat at 10 sat/vB, or 18,174 at 50). Extra room you buy is protected the same way up to 60,368 sat; beyond that, keep a small on-chain coin for fees."* The 60,368 limit is 92,008 at r_p = 10 and 99,871 at r_p = 1.
- **I1 + I2 hold in X, and C-16 disappears.** The leaf kickoff's output does not exist, so C-16 has nothing to sit on. F-1 stays: under #215's invariant every sale is refused, so sales need the owner to accept I1 + I2. **That question is not needed now** (section 11).
- **P1 is real but confined to bought room.** A chained sale adds one 167-vB transaction to the exit of every channel bought at or after it. Units make every bought channel one step deep, but they put one more payout to collect at E on **every** member of the slot for each unsold unit (section 6). The default stays the designer's chain with `max_chain` 6. Bought room folds at renewal.
- **P3: shared slots attach without rebuilding the solo code** (section 7). Every all-solo factory keeps S's bytes. The solo design must reserve sixteen things now (section 1.2), and test E2 must run before the child-kind enum and the output order are frozen (section 1.3).
- **One owner question is needed before solo is built:** D-8, whether a slot's kind is fixed when the factory is created (section 1.1). It decides what a solo slot is on chain.

---

## 1. What solo needs now

### 1.1 D-8: is a slot's kind fixed when the factory is created? (put to the owner, neutrally)

**Why it is needed now.** It decides the on-chain form of a solo slot. The owner's rule "a leaf slot must hold either" has two readings:
- **(a) Either kind per position, chosen at creation.** A factory may hold solo and shared slots side by side, each fixed for the factory's life. A member changes kind at renewal. Solo slots are S's bare channel outputs. Shared slots are X's channels plus stock. Both are built from the first build (section 1.2 item 1).
- **(b) A slot can change kind while the factory runs.** For example, a solo member's slot becomes shared with a new member.
  - A running slot can change only if the transaction above it can be replaced.
  - A fixed transaction cannot be replaced safely: the old version stays valid, and a sockpuppet can publish it [S 1143/16:111-119].
  - So every slot, solo ones included, must sit from creation under a kickoff and a replaceable state transaction with decrementing nSequence (`03-timed-levels.md`). The poison must also be built.

**What each costs.**

| | (a) fixed at creation | (b) changeable in a running factory |
|---|---|---|
| A solo slot on chain | S: the channel on the last tree transaction | A kickoff, then a state transaction, then the channel: 2 more transactions on every path |
| Delay added to every incoming payment and exit | none | the state ladder's d_max, 432 blocks in 03's example, plus a kickoff and its A |
| New machinery | none beyond S | the poison of old states, REAL-PAYOUT's stall study ((a′), (b), (g)), and the timed layer's watch duty |
| A member who wants to switch kind | waits for renewal (at most one factory life, about a month; JIT meanwhile) | switches when the slot's signers and the host are online |
| Moving stock between slots, refilling, cut-through (section 8) | not available | available, by updating the state |
| Owner decisions already taken | owner decision 9 (advanceless) | reverses owner decision 9 for every slot |

**No recommendation is made.** A neutral fact for the owner: (b) can also be added later as a third slot kind for **new** factories (section 8). What (a) cannot do later is make an already-running solo slot changeable.

### 1.2 The reservations, each with its exact form and why it leaves all-solo bytes unchanged

"All-solo bytes" means every signed byte of an all-solo factory under S: the tree transactions, payouts, distribution and commitments. They must stay exactly S's, so S's vectors X10 to X14 are the regression (test SX-1). Each reservation falls into one of three groups:
- **(i)** never serialised into a signed transaction;
- **(ii)** evaluates to S's own value when no stock exists;
- **(iii)** is already S's own rule or key.

| # | Reservation | Exact field, order or number | Why all-solo bytes are unchanged |
|---|---|---|---|
| 1 | **Slot kind per position** (owner: "a slot must hold either"; revsolo H1 (b)) | The shape entry's `leaf_kind` (`terms.md` 4.1, `u8`, today "3 only"). S takes a new value, and a further value means "per-slot layout follows". Values 1 and 2 are excluded, because the import gives them other leaf meanings (`terms.md` 4.1). The layout is a new `round_propose` record `slot_layout`: one entry per slot in member order, (K `u8`, stock or unit amounts `u64` each), K = 1 a solo slot. Absent = all solo. Value and record numbers are taken at spec time by the numbers rule | (i) and (ii): an all-solo proposal carries S's value and no `slot_layout`; the terms and proposal bytes are S's, and no tree byte depends on an absent record |
| 2 | **Child kinds in the builder** | An internal enum: node 0, channel 1, stock 2. S implements 0 and 1, and its checks refuse 2 until shared slots are specified. Frozen only after E2 (1.3) | (i): never serialised |
| 3 | **Output order on a last node** | Slots in member order. Within a slot: its channels in member order, then its stock outputs. P2A last. **Provisional until E2** matches the import's leaf-state order (1.3) | (ii): with no stocks each slot is one channel, so the order is member order, S's |
| 4 | **Payout capacity** in tree payouts | m's channel outputs + ⌊stock / K⌋ for each stock under the output (D-sharedexit-4; the distribution already credits "its leaf's stock share") | (ii): with no stock it is the channel output, #508's `member_capacity`, so S's payouts are byte for byte the same |
| 5 | **Channel index per channel** | `keys.md` 12: the member's channel family `…/4'/epoch'/c'`, and the host's at `6'`. Every channel, original or bought, is named by (factory, member, c) from the first version | (iii): S uses one c per member, as `keys.md` already allocates |
| 6 | **The stock's signing key** | A key per member and slot, apart from its factory key and every channel key, so that a node holding one slot never has its input script equal to its stock's script. A hardened branch under `m/254315617'/net'`, next after 7', number at spec time | (i): S derives nothing on it |
| 7 | **nSequence 1** on every pre-signed spend of a last-node output, a step's output or a unit output | This covers the member's commitment of the original **and** of every bought channel, every step, and every payout (lock time E) | (iii): S already requires nSequence 1 on the member's commitment (D-sololeaf-3) |
| 8 | **Timing per channel path** | `exit.md` 4.4's n, payment allowance, `host_force_by` and the end-date placement, computed per channel path, steps included. The member's force-by is the earliest over its channels | (i), and (ii): one channel, S's n |
| 9 | **Coverage net of end-date fees** (4.4) | The core computes, per row, gross minus the bumps of the payouts the member must collect, at r_p | (i): a display and a credit check; for a solo member it shows S's figures |
| 10 | **The stock guard and its copy acknowledgement** (rev297a M1) | A journal record "stock bound to txid", type number at spec time and added to `gz_journal_type_known`. It is written, **and acknowledged by a second copy (tower or folder)**, before the partial signature leaves. A restored wallet signs no spend of any stock of a factory that was live at backup time until a copy confirms its bindings | (i): S never writes it |
| 11 | **Signer policy rows for sale steps and stock payouts** | New transaction kinds in the signer's own check table. They are kept **outside** the signer-boundary list, which must not grow | (i) |
| 12 | **Several channels per member in stored formats** | The journal, tower blobs, the backup and the exit-cost display key each channel record by c (`u32`) from format version 1 | (i): stored, not signed. Reserving it now avoids a format migration |
| 13 | **Creation-round item order** | Stock payouts follow their node's channel payouts | (ii): with no stocks the order is S's |
| 14 | **Stock payout dust rule** | A stock payout exists only if each share is ≥ 546 after fee and anchor. A minimum-stock term | (ii): no stock |
| 15 | **Limits** | `GZ_SIGN_MAX_ITEMS` (8 per member; S uses 2.7 at 64): + 1 item per stock or unit. Node outputs: TRUC's 10,000 vB allows over 200. `GZ_TREE_MAX_NODES` unchanged. Sales are separate rounds | (i) |
| 16 | **Numbers kept free** | Round purpose 2 and message kinds 320-383 (already reserved, `spec/PROTOCOL.md` 10). A tower blob kind "forward step" (the poison's kind 3 stays reserved). Term numbers 42 to 62, free on main and every remote branch on 2026-12-17 (re-check at spec time, local clones included). **None is taken here** | (i) |

### 1.3 Test E2: what it must show before items 2 and 3 are frozen, and the fallback

E2 is a unit test like S's E1: no signet coins, the C import called directly. It must show four things:
1. **One shared slot per last node.** For K = 2, 3 and 4, at R = 0.1, 1 and 10 sat/vB:
   - build the import's K-member leaf in capacity mode;
   - drop its leaf kickoff and re-point the leaf state's input to X's parent output;
   - apply only these patches: nSequence (as today), the outpoint, and the stock's script (key path only, 02 C-1, where the import has a host path).
   - **Pass:** X's N_slot is byte-identical, and so are its channel payouts.
2. **The order.** The import's leaf-state output order equals item 3's: channels in member order, then the stock. Item 3 is frozen to whatever the import does, if E2 passes.
3. **Mixed trees.** Whether the import can build different leaf widths per position, solo and shared side by side, which revsolo H1 (b) asks for now. If it can, the whole mixed tree, its distribution (row G0) and its upper payouts are compared. If it cannot, that is reported, and the mixed distribution and upper payouts rest on Gazpacho's builder and vectors.
4. **Multi-slot last nodes** (the designer's k² leaf). Expected to have no import shape; reported.

**Outcomes.**
- **Points 1 and 2 pass.** Items 2 and 3 freeze. Multi-slot nodes stay **not adoptable** unless the coordinator accepts a vector-only check for them (D-sharedexit-7).
- **Point 1 or 2 fails. The fallback: one slot per last transaction.**
  - A shared slot is always the only content of its last tree transaction. Solo channels may still share a last node with each other, as in S.
  - Item 3 then needs no import agreement, because such a node is "channels, then the stock".
  - Item 2 is unchanged.
  - The slot's second build is a vector-only build (`tools/spec-vectors.py`), weaker than the import.
  - **Cost:** where the shape would have put a slot beside other channels, one more tree transaction on those paths. Nothing for all-solo factories.
- **Point 3 fails.** Mixed factories carry the weaker check for their distribution and upper payouts. That is stated to the owner with D-8, since "a slot must hold either" implies mixed trees.

**Until E2 runs**, S freezes enum values 0 and 1, its own order for all-solo nodes, and refuses value 2.

---

## 2. The candidates and the worked factory

**The worked factory M4** (mixed, 4 members, shape [3], depth 2 as T1-4 in S). A and B share a slot with a 200,000-sat stock; C and D are solo. Every transaction is version 3 with a 240-sat P2A; every pre-signed spend of a tree output has nSequence 1 (reservation 7). c = 100,000 + P(R) = 100,253.

```
X   funding 601,787 ─ root ─┬─ N_AB (210 vB): C_A 100,253 | C_B 100,253 | S_0 200,000 | P2A
                            └─ N_CD (167 vB): C_C 100,253 | C_D 100,253 | P2A
    sale k (167 vB): S_{k-1} ─ P_k: new channel for the buyer (x + 253) | S_k | P2A
payouts at E: distribution; root outputs (into N_AB: A, B; into N_CD: C, D); each channel; each stock S_k (A, B equal)
```

[X] The output into N_AB is 400,767 = 2 × 100,253 + 200,000 + 240 + 21. The funding is 601,787: S's 401,783 for T1-4, plus 200,004 (the stock and 4 sat for one more output).

**X against Y.**
- **With one slot per last node, X and Y are the same transactions.** X's N_AB is Y's leaf transaction moved up one level.
- **They differ only when a last node holds several slots** (the designer's k² leaf). Y then puts one more transaction on every path and prefunds 253 sat more per slot [X].
- **So the real question behind D-1 is whether last nodes may hold several slots**, and it waits for E2 (1.3).
- **Y's isolation is cheap to give up in X.** A neighbour's leaving publishes the shared last node, which costs the others only end-date surplus (S 3.4). Sales continue on a confirmed stock (section 9, item 4).

**Mixed factories.** Solo and shared slots sit side by side. A solo member is not a signer of any stock.

## 3. What the designer says, and how ours differs from his drawing

- **Channels and stock as siblings.** "we instead have "wide" leaves … and have pseudo-Spilman factories in addition to client-LSP channels" [S 1242/1:711], drawn as one transaction with `A&L`, `B&L`, `A&B&L or(L&CSV)`, `C&L`, `D&L`, `C&D&L or(L&CSV)` [S 1242/1:713-731]. The earlier form, which removes "one Decker-Wattenhofer layer", is the same [S 1143/16:39-60].
- **A sale spends the stock only.** "The new transaction takes the `A & B & L` branch" [S 1143/16:82]. It is never an internal splice: "it is not safe to use internal splicing inside offchain mechanisms" [S 1143/16:197].
- **Chaining, and its cost.** "unilateral exit cost is proportional to the number of updates. However, we expect the number of liquidity reallocations to be smaller than the number of actual payments by at least an order of magnitude" [S 1242/1:501-502]; "The LSP cannot afford to put an infinite amount of money into the factory anyway, so the cost is bounded" [S 1242/1:793].
- **One spend per stock output.** The buyer protects itself "by simply not co-signing a spend" [S 1242/1:525; 1143/16:121-127].
- **The inversion on every new output.** "the clients and LSP also create an `nLockTime`d transaction that redistributes that output to the clients … Similarly, the new channel can also have the same treatment" [S 1242/1:801-826]. The stock is "split evenly among all clients" [S 1143/26:14].
- **Coverage is limited, net of mining fees, and a coin lifts the limit.** The deposit insurance "will put the account balance onchain, minus mining fees"; coverage is "the account limit plus a share of liquidity-in-stock"; above it "the client can move some funds onchain (the deposit coverage reserve)" [S 1242/2:272-274, 315-337].
- **Grouping and fallback.** Group clients by uptime [S 1242/1:943-951]; with a partner offline "the LSP just falls back to opening an onchain JIT channel" [S 1143/7:16].

### 3.1 How ours differs from his drawing, and what that costs

His drawing sits inside a timed design.
- **The wide leaf is a state transaction** (nSequence 432 in the drawing) under a kickoff [S 1242/1:599-606, :724].
- **The stock has a host path** `or(L&CSV)`. It is safe there only because "the "poisoning" transaction which splits the LSP liquidity stock amongst all the clients is valid before the `CSV` condition is met" [S 1242/1:236-237].
- **Old states are poisoned:** the root factory output, the sub-factory and the new channel [S 1242/1:828-850].

Ours has none of the three. The tree is advanceless (owner decision 9), the stock is key path only (02 C-1), and there is no poison (02 C-2).

| What his timed layer gives | Ours | What that costs us |
|---|---|---|
| Cut-through: the next state folds bought channels into one (nSequence 288) [S 1242/1:758-780] | none in a factory's life | **P1 is structural:** chains grow until renewal (section 6) |
| Moving stock in from other leaves by updating a higher state ("go up a level") [S 1242/1:626-628] | none | A sold-out slot stays sold out until renewal; its members use JIT |
| The host's own path to unsold stock, `L & CSV` | none | **Host capital in unsold stock is hostage to the slot's members.** The host recovers it only with every stock member's signature (a step, a rotation or a close). Otherwise it goes to the members at E. A member who vanishes freezes it until E. That is priced into the stock |
| A higher fee on each newer state [S 1143/13:13] | not applicable | — |

**What we gain.**
- No d_max in any payment's allowance or exit.
- No poison race, and no host CSV race against a buyer (02 H1).
- None of `REAL-PAYOUT.md`'s stall cases, which arise only under a timed leaf.

Coverage stays limited in both designs, and in both a coin lifts the limit.

## 4. Every stop, net of end-date fees, 0, 1 and 3 sales (question 1)

### 4.1 What each stop pays at E, gross

Factory M4. "Stop" means the host publishes up to that point and then does nothing.
- **The amounts** are what each member is paid at E by the payouts valid at that frontier [X].
- **Each member is counted at its full capacity:** b ≤ capacity, the worst case.
- **On-chain channels.** Where a channel is on chain, the host may publish its latest commitment instead, which pays the member b on that channel.

Sales: (1) A buys 50,000. (2) B buys 50,000. (3) A buys 40,000. Stocks: S₀ 200,000; S₁ 149,490; S₂ 98,980; S₃ 58,470.

| Stop (payouts the member must collect) | 0 sales: A / B / C | After sale 1: A / B | After 3 sales: A / B |
|---|---|---|---|
| G0 nothing published (distribution, 253 vB) | 200,381 / 200,380 / 100,380 | 200,381 / 200,380 | 200,381 / 200,380 |
| G1 root on chain (payout of the output into N_AB or N_CD, 167 vB) | 200,255 / 200,255 / 100,253 | 200,255 / 200,255 | 200,255 / 200,255 |
| G2 N_AB on chain (a channel payout, 124 vB, per own channel + S₀'s payout, 167 vB; C: its channel payout) | 199,871 / 199,871 / 100,000 | 199,871 / 199,871 | 199,871 / 199,871 |
| G2+1 P₁ on chain | — | 224,616 / 174,616 | 224,616 / 174,616 |
| G2+2 P₂ on chain | — | — | 199,361 / 199,361 |
| G2+3 P₃ on chain | — | — | 219,106 / 179,106 |
| **Capacity** | 100,000 / 100,000 / 100,000 | 150,000 / 100,000 | 190,000 / 150,000 |
| Gross coverage (least row) | 199,871 / 199,871 / 100,000 | 199,871 / 174,616 | 199,361 / 174,616 |

### 4.2 The same, net of the end-date fees (rev297a H1)

**The bumps [X].**

| At | Channel payout, 124 vB | Two-member or stock payout, 167 vB | Distribution, 253 vB |
|---|---|---|---|
| 1 sat/vB | 0 | 0 | 338 |
| 10 sat/vB | 2,337 | 2,763 | 3,614 |
| 50 sat/vB | 11,737 | 13,883 | 18,174 |

**Net coverage** is the least row less the bumps of every payout in it, and **shortfall** is capacity less net coverage. Both are shown at 1 / 10 / 50 sat/vB [X], with the member paying every bump itself.

| Member, case | Capacity | Net coverage at 1 / 10 / 50 | Shortfall at 1 / 10 / 50 | Binding row |
|---|---|---|---|---|
| C, solo, any case | 100,000 | 100,000 / 96,766 / 82,206 | 0 / **3,234 / 17,794** | G2 at 1; G0 at 10 and 50 |
| A or B, 0 sales | 100,000 | 199,871 / 194,771 / 174,251 | 0 / 0 / 0 | G2 |
| A, after sale 1 | 150,000 | 199,871 / 194,771 / 174,251 | 0 / 0 / 0 | G2 |
| B, after sale 1 | 100,000 | 174,616 / 169,516 / 148,996 | 0 / 0 / 0 | G2+1 |
| A, after 3 sales | 190,000 | 199,361 / 191,924 / 162,004 | 0 / 0 / **27,996** | G2+2 |
| B, after 3 sales | 150,000 | 174,616 / 169,516 / 141,749 | 0 / 0 / **8,251** | G2+1; G2+3 at 50 |
| A, buying 99,871 at once (the first draft's "limit") | 199,871 | 199,871 / 194,771 / 174,251 | 0 / **5,100 / 25,620** | G2 |
| A, buying 150,000 at once | 250,000 | 199,871 / 194,771 / 174,251 | 50,129 / 55,229 / 75,749 | G2 |

**Reading it.**
- **A solo member's shortfall is its own end-date fee and nothing else.** That is the designer's "minus mining fees" [S 1242/2:273]. It is the same in S and in X, and no rule can remove it short of a coin or a host reserve. The opt-in host reserve, `terms.md` 4.2a, covers part of it.
- **A shared non-buyer pays only fees too,** and here its stock share covers them.
- **A buyer's shortfall beyond its fees is the real exposure.** The first draft's "0 at risk" rows and its limit of "99,871 at the first purchase" were gross. At 10 and 50 sat/vB they leave the buyer short by 5,100 to 27,996.

### 4.3 The wait, and each kind of member

**The wait.**
- **Every member is paid in the first blocks after E:** one block for the payout and its own-output child, plus B for safety.
- **One exception: a pin.** A pin on the binding row's payout delays a member whose slack is 0. The pin can come from the host, a sockpuppet or a stranger, and costs about 300 sat a round to renew. This is revsolo M1's freeze. Solo slots have it identically to S (253 sat of slack at T1-4's root-output payout, D-revsolo-2). A buyer's slack F in 4.4 is what lets it outbid a pin.
- **Bought room behind an unpublished step** waits, before E, for the mempool floor to fall to about 1.1 sat/vB: the step plus its anchor-only child pay (17 + 240) / (167 + 65). At E the coverage applies.

| Member | Coin? | What it is paid | What it risks | Deadline |
|---|---|---|---|---|
| Non-buyer (C solo; B at 0 sales) | none | Its balance, less its end-date fees (C: at most 3,614 at 10 sat/vB and 18,174 at 50 in M4) | Fees only; a freeze under a pin while its slack is small (revsolo M1) | None |
| Buyer within the net limit of 4.4 | none | Its balance, less fees, at every rate up to r_p, with slack F to outbid a pin | Fees only, up to r_p; above r_p, the excess of the fees over F | None |
| Buyer above the net limit | none | — | — | Not allowed: the wallet refuses the credit (02 C-5) |
| Buyer above the net limit | yes | Its whole balance, less fees | Nothing | Publishes its path and chain itself before E − (n + L + 1)·A − M: E − 44 on signet for T1-4 with one step |
| Sleeping partner | either | Its shares are paid to its payout script without it | As a non-buyer | None. Nobody can buy while it sleeps (JIT fallback) |
| Partner who is the host in disguise (B = H) | — | B's shares go to the host | — | — |

**Against the host in disguise (corrected, rev297a L4).**
- B = H cannot spend any S_k without A's signature, so the room A already holds cannot be taken. Every later frontier pays A all its channels.
- **But a B = H purchase does lower A's coverage.** It shrinks A's share of the stock at every later frontier, down to A's capacity plus a share near 0, and so removes A's slack. A withheld tier does the same: A never receives S_{k+1}'s payout.
- Hence rule (c) of 4.4: A rechecks its own net coverage before signing **any** step.

### 4.4 The net limit that makes a coinless member safe (I1, corrected; D-sharedexit-10)

- **(a) Net coverage.**
  - **Definition.** NC(m, r) = min over the rows of m's frontiers of (gross row − Σ bumps at rate r of the payouts m must collect in that row).
  - **The planning rate.** r_p is a factory term. The proposed default is 50 sat/vB, failing closed, and the owner decides when sales are specified.
- **(b) The credit rule.** A coinless member may hold bought room only while NC(m, r_p) ≥ capacity(m) + F.
  - F is the freeze slack. It is the freeze budget of D-revsolo-2 once the owner answers Q-KB-1. Until then it is one more bump of the largest payout in the binding row at r_p.
  - Without a coin the wallet refuses any credit beyond this (02 C-5).
- **(c) Recheck before every partial.** Before releasing a partial signature for **any** step, its own or a partner's, the member recomputes its net coverage, counting S_{k+1}'s share as 0 until it holds the tier's results. It refuses if the step would break (b), unless it holds a coin. For a partner, that is liveness only: the partner can still use JIT.
- **(d) What the user sees.** One figure for the room it may still buy without a coin, and its end-date fee at 10 and 50 sat/vB (the sentence in section 0).

**In M4, A's first coinless purchase** is limited to:
- r_p = 50: 174,251 − 100,000 − 13,883 = **60,368**;
- r_p = 10: 194,771 − 100,000 − 2,763 = **92,008**;
- r_p = 1: **99,871** (F = 0).

At 60,368 the other rows stay above the limit: G2+1 nets 192,443, G1 186,372, G0 182,207 [X]. At r_p = 50, sale 3 (40,000 more for A) and B's purchase after A's would be refused coinless.

**The cost of rule (c).** In a leaf of two, the last part of the stock, about 2 × (bumps + F) at r_p, cannot be sold to coinless members without lowering a partner below its slack.

## 5. I1 + I2, C-16 and the upper payouts (question 2)

- **I1** is 4.4, net. Nothing in X adds a frontier that 02 6.3 does not count. It removes the leaf kickoff's two.
- **I2 (i) holds.**
  - Every transaction in X is fixed with nSequence 1, so nothing can be forced past E by more than one block.
  - A stock payout and the next step become valid one block after their stock confirms.
  - A member above the net limit avoids that race only by publishing its chain itself, with a coin.
  - No payout needs `REAL-PAYOUT.md` (g)'s nSequence-W lock, which belongs only to a timed leaf.
- **TRUC.** N_AB's one unconfirmed child can only be a child on its P2A, because every other spender has nSequence 1 or lock time E (reservation 7).
- **C-16 disappears; F-1 stays.**
  - The nearest frontier above the channels is the output into N_AB, with an ordinary tree payout of 200,255 each.
  - Under #215's invariant (1.0.0's rule) every sale is refused, because every upper payout pays the creation split (200,255 against A's 224,616 at G2+1).
  - **No sale is signed until the owner accepts I1 + I2.** Not needed now.
- **Upper payouts after a sale** are the G0 and G1 rows, counted in 4.4.

**Finding [X]: in a mixed factory, #508's tree payouts dilute a stock across solo members** (D-sharedexit-4).
- The distribution credits each leaf's stock share; tree payouts do not (`DESIGN-2-BUILD.md` D2B-5).
- In an 8-member mixed factory whose root output (601,787) covers A, B, C and D, that payout pays:
  - all four 150,380 under #508;
  - A and B 200,380, C and D 100,380, under the per-stock capacity (reservation 4).
- Under #508, A's gross coverage falls from 199,871 to 150,380. Principal is safe either way.
- The literal designer reading is "split evenly among all clients" [S 1143/26:14]. Every leaf of his has a stock, so his trees never show the difference.

## 6. P1: the cost of every sale, chain against units, folding at renewal (question 3)

### 6.1 The buyer's exit

| Sizes (one key-path input, P2TR outputs, a P2A) | vB | Prepaid from the stock at R |
|---|---|---|
| Chain step: buyer's channel + change stock | 167 | 17 + 240 |
| Chain step with a helper channel | 210 | 21 + 240 |
| Unit step: one unit → buyer's channel | 124 | 13 + 240 |
| Unit step: two units → one channel | 182 | 19 + 240 |

**The costs [X].**

| At | 1 sat/vB | 10 sat/vB | 50 sat/vB |
|---|---|---|---|
| Push a chain step | 0 | 2,763 | 13,883 |
| Push a unit step | 0 | 2,337 | 11,737 |
| A bought channel's own commitment and sweep [S-note] | 137 | 4,680 | 24,800 |

**Who pays per sale.**
- **Non-buyers and original channels: 0.**
- **A channel bought at chain step k:** k steps, plus its own commitment and sweep.
- **A after 3 sales**, leaving through P₃: 17,649 at 10 sat/vB and 91,249 at 50. With units: 14,034 and 73,074.
- **A buyer within coverage waits for E instead of leaving.**
- **Time:** every step adds A blocks to the allowance of the channels bought at or after it, never to the original channel.

### 6.2 Chain against units, per member at the end date (rev297a M2)

**The cost moves.** Units shorten the buyer's exit, but they move cost onto **every** member of the slot at E.
- **Chain:** at any stop there is exactly one stock output to collect.
- **Units:** each unsold unit is its own output with its own payout, and every coinless member of the slot bumps each one to collect its share.

| Per member of the slot, at E, coinless | 10 sat/vB | 50 sat/vB |
|---|---|---|
| Chain: one stock payout | 2,763 | 13,883 |
| Units, 6 unsold (2 × 50,000 + 4 × 25,000) | 16,578 | 83,298 |
| A 25,000-room unit's share (12,624) against its bump | collectable | **not collectable** (12,624 < 13,883) |

**Coverage with units is not "one row per unit".** Units are independent outputs, so the host chooses per unit what to publish. The worst frontier combines the partner's units published with the member's own units not. Coverage is the sum of the per-unit minima, and the net rule of 4.4 charges one bump per unit payout in the row.

**What each form costs.**
- **Units:** at most one step per bought channel; concurrent sales; no dust change. But an end-date cost on every member that grows with the number of unsold units, uncollectable small units at high rates, and fixed denominations.
- **Chain:** the buyer's exit grows by one step per later sale. Every other member's end-date cost is one payout.

**Choice (D-sharedexit-5, not needed now).** The designer's chain with `max_chain` 6 is the default. Units are an option, and only with few, large units: for example u ≤ 2, each share above the bump at the planning rate.

### 6.3 Folding at renewal

- **At renewal.** Rotation ends every channel of the old factory at once and opens one channel with the member's total capacity (`04-rotation-laddering.md` RL-1, RL-2). The stock goes back to the host in that transaction, signed by every stock member.
- **Within a factory's life** there is no safe fold [S 1143/16:164-201]:
  - merging channels is an internal splice;
  - cut-through needs the replaceable parent we do not have (3.1).

## 7. P3: attaching shared slots to the solo design (question 4)

### 7.1 The worked example: T1-4 under S, then with slot AB shared

| Piece | S (all solo) | M4 (A, B shared; C, D solo) | Same code? |
|---|---|---|---|
| **Tree builder** | root → N1: C_A, C_B; N2: C_C, C_D; funding 401,783 | root → N_AB: C_A, C_B, **S₀**; N_CD: C_C, C_D; funding 601,787 | **Added:** child kind 2 (stock), sized bottom-up. N_CD's template and amounts are unchanged; its bytes differ only in its input's txid |
| **Payout builder** | 7 payouts | 8: + **1 stock payout** | **Added:** an equal split among the stock's members (a tree payout with capacities 0, 546-sat dust rule); payout capacity per reservation 4 |
| **Creation round** | 10 items | 11 items | **Same:** generic over items (#282); order per reservation 13 |
| **Sale round** | — | purpose 2, kinds 320-383 | **Added** (02 sections 4, 9) |
| **Member's checks** (C8) | S's rows | + a stock row (key path only, amount) + a stock payout row | **Added** rows |
| **Exit engine** | one channel per member | several channels per member; steps as path transactions; stock payouts in the end-date walk; the above-limit deadline | The walk, the bump and the budget are **the same**; reservations 8, 9 and 12 |
| **Terms** | S's | slot layout, stock, `max_chain`, r_p, price, helper reward, minimum stock | New numbers at spec time |
| **Import check** | S's prefix rule (E1) | E2 (1.3) | **Not proven** |
| **Vectors** | X10-X14 | unchanged for all-solo; new for M4 | SX-1 |

**The verdict.** The solo code is not rebuilt. What is new:
- one output kind and one payout kind at creation;
- a round purpose;
- several channels per member;
- the stock guard;
- the net coverage check.

### 7.2 What cannot attach

- **A running factory cannot gain a stock or change a slot's kind under reading (a) of D-8.** The node above would need re-signing, and the old version stays valid.
- **Reading (b) is not an attachment.** It changes every slot's form from creation (1.1).

## 8. The replaceable leaf (question 5)

**What a replaceable leaf adds** [S 1242/1:599-602; 1143/16:23-26]:
- cut-through [S 1242/1:758-780];
- moving stock "up a level" [S 1242/1:626-628];
- a higher fee on each newer state [S 1143/13:13];
- refilling a sold-out stock.

**What survives in X:**
- the slot's shape;
- chained steps;
- one successor per stock output (C-15), now with the copy acknowledgement (reservation 10);
- no host path on a stock (C-1);
- the inversion payout on every new output;
- net coverage with an optional coin;
- helper rewards, grouping by uptime and the JIT fallback.

**What stays unsolved without it:**
- no mid-life cut-through;
- no moving stock between slots;
- no refill;
- the host cannot recover unsold stock alone (3.1);
- a coinless buyer above the net limit still needs a coin. That is the designer's limit, and a timed leaf makes it worse (`REAL-PAYOUT.md`).

**Adding it later.** A replaceable leaf for **new** factories can be added later as a further slot kind (reservation 1), with d_max in its payments and `REAL-PAYOUT.md` (g)'s locks. It cannot be added to a slot that is already running (D-8).

## 9. Trying to break it

1. **The host races a stock's payout against the buyer's step at E.** That is the frontier the net coverage counts. Within the net limit a member loses nothing but fees. Above it, a coin and the deadline are needed (C-5).
2. **A pin on the binding row's payout freezes a coinless member** (rev297a H1; revsolo M1).
   - Solo slots have this exactly as in S (D-revsolo-2, pending).
   - A buyer keeps slack F (4.4 (b)), so it can outbid a pin up to F.
   - A member with no slack can be frozen while the market stays above about 1.1 sat/vB. That is a delay, and the price of D-revsolo-2 (a).
3. **Slack removed after the purchase:** a B = H purchase that drains the stock, or a withheld tier. Answer: rule (c) of 4.4. The member signs no step that breaks its own net limit, and it counts S_{k+1}'s share as 0 until it holds the results.
4. **A neighbour's exit puts the stock on chain.** Sales continue, because a step spends the confirmed outpoint.
5. **Restore from a stale backup, then a double sale** (rev297a M1). Answer: reservation 10. The binding is acknowledged by a second copy before the partial leaves, and a restored wallet signs no stock spend of a factory live at backup time until a copy confirms its bindings. Test SX-9.
6. **A withheld first attempt** (02 C-15). One successor txid per stock outpoint.
7. **A sibling commitment takes N's TRUC slot.** Reservation 7.
8. **Dilution in mixed factories.** Reservation 4; otherwise coverage is computed with #508's split.
9. **Exit cost exceeds room bought** after several sales. Answer: `max_chain`. A buyer within coverage waits for E.
10. **Units' end-date cost** falls on every member (6.2). The default is the chain.
11. **The import check** does not yet cover the stock or mixed trees (1.3, E2).
12. **Unsold stock below dust** has no payout. It is host money, bounded by the minimum stock.
13. **A large incoming payment fits no single channel.** One channel per payment; it is refused, not lost.

Nothing found here makes X unsound. The real limits are three:
- coinless coverage is limited, and net of fees;
- the pin freeze at zero slack, which X shares with S;
- the second build, still unproven for the stock.

## 10. Tests to write first

Every test asserts amounts, txids and who can spend.

- **E2** (unit, 1.3). It gates reservations 2 and 3.
- **SX-1** (unit, vectors).
  - M4 at R = 0.1: funding 601,787; output into N_AB 400,767; the distribution 200,381 / 200,380 / 100,380 / 100,380; the root payouts 200,255 and 100,253; the stock payout 99,871; the stocks S₁ to S₃.
  - **The all-solo T1-4 under the extended builder equals S's X10-X14 byte for byte, with every reservation in place.**
- **SX-2** (regtest, the stop walk, at 50 sat/vB where gross and net differ). For each row of 4.1 the host publishes to that point and stops, in a `-blockmintxfee` spike. Each coinless member is paid exactly the row's gross amount, and nets exactly the 4.2 figure after bumping from its own outputs. No wallet input is spent.
- **SX-3** (regtest, above the limit). A coinless A buying 60,369 at r_p = 50 is refused, and nothing is signed. With a coin it is accepted. The host stops at G2, and A publishes P₁ with its coin before E − 44. At E, A's channels pay their capacities or balances.
- **SX-4** (unit, the net boundary). At r_p = 50, F = 13,883: A's first coinless purchase of 60,368 is accepted and 60,369 refused. At r_p = 10, F = 2,763: 92,008 is accepted and 92,009 refused.
- **SX-5** (regtest). A neighbour's exit puts N_AB on chain. A sale completes on the confirmed stock, with the expected txid.
- **SX-6** (unit, refusals). Each is refused with its reason, and nothing is signed:
  - a stock with a script path;
  - a stock 1 sat off the layout;
  - a step without nSequence 1;
  - a second spend of a bound stock;
  - a member commitment (original or bought channel) without nSequence 1;
  - a stock payout paying the host.
- **SX-8** (unit). The 8-member mixed payout pays A 200,380 under reservation 4, or 150,380 under #508's split.
- **SX-9** (regtest, rev297a M1).
  - A signs P₂. Its device restores from a backup before P₂ while the copies lag.
  - The host offers P₂′ spending S₁: A refuses until a copy confirms the binding, and nothing is signed.
  - With the copy, A refuses P₂′ for good.
  - A binding whose copy acknowledgement never arrives releases no partial.
- **SX-10** (unit, rule (c)). B = H proposes a purchase that would leave A's net coverage below capacity + F at r_p: A refuses, and nothing is signed. A purchase 1 sat smaller is signed.
- **SX-11** (regtest, freeze slack). A coinless buyer exactly at the net limit; the host pins the binding row's payout below market. The buyer outbids within F and is paid the 4.2 figure. A buyer with F = 0 spends nothing and stays frozen for the duration the test asserts.

## 11. Decisions, tagged, and which the owner is needed for now

| Decision | Who, when |
|---|---|
| D-sharedexit-8 (slot kind fixed at creation) | **Owner, needed now**, before solo is built (1.1) |
| D-sharedexit-1 (whether last nodes may hold several slots) | Waits for E2 |
| D-sharedexit-2, -3, -4, -5, -6, -10, -11 | **Not needed from the owner now**: they wait until shared leaves and sales are specified, after renewal (build order of 2026-12-17) |
| D-sharedexit-7, -9, -12 | Coordinator and experiments |

- `D-sharedexit-1 [OPTIONS] Several slots in one last transaction — designer: the k² wide leaf holds k slots as siblings in one state transaction (1242/1:713-735) — options: (a) multi-slot last nodes (X in general); (b) one slot per last transaction, where X and Y are the same transactions — choice: (b) until E2 shows an independent second build for (a); then put (a) to the owner with its saving (one transaction per path, 253 sat per slot) — revisit at E2's result.`
- `D-sharedexit-2 [CRITICAL] What a coinless member can lose in X — designer: limited coverage, "minus mining fees" (1242/2:273), unlimited only with an on-chain reserve (1242/2:315-337) — options: (a) the designer's, with the net limit of 4.4; (b) refuse every purchase above it; (c) a member-keyed fee output on each step — choice: (a); within the net limit a member loses only its end-date fees; not needed from the owner now — revisit after D-sharedexit-10 is answered, or if signet shows coinless buyers capped below useful room.`
- `D-sharedexit-3 [UNCLEAR] Sales need I1 + I2 — #215's invariant refuses every sale (REAL-PAYOUT F-1); X removes C-16 but not this — options: owner accepts I1 + I2; keep #215 (no sales) — choice: fail closed; not needed now — revisit at REAL-PAYOUT.md 10's answer, when sales are specified.`
- `D-sharedexit-4 [DEVIATION] Upper payouts in mixed factories — designer: the stock "split evenly among all clients" (1143/26:14), in trees where every leaf has a stock; Gazpacho: the distribution credits each leaf's stock share (import), #508's tree payouts do not (D2B-5); D2B-6 reads the 1242/1:351-380 diagram the per-stock way — options: (a) payout capacity = channel outputs + share of each stock under the output; (b) #508's equal split — choice: (a), reserved now (reservation 4) because it leaves all-solo bytes unchanged; a departure from the literal 1143/26:14 in mixed trees only; not needed from the owner now — revisit if the owner prefers the literal reading.`
- `D-sharedexit-5 [OPTIONS] P1: chain or units — designer: chained steps (1242/1:501-502) — options: (a) chain, max_chain 6; (b) room units; (c) units with change — choice: (a) by default; (b) only with few large units (u ≤ 2, each share above the bump at r_p), because units put one more end-date payout on every member per unsold unit (16,578 against 2,763 at 10 sat/vB for six) and small units become uncollectable at 50 sat/vB; not needed now — revisit when sales are specified.`
- `D-sharedexit-6 [OPTIONS] Folding bought room — designer: cut-through needs a replaceable parent (1143/16:199-200) — options: at renewal; an on-chain splice at the host's cost; a replaceable leaf — choice: renewal — revisit with 03; not needed now.`
- `D-sharedexit-7 [UNCLEAR] The second build for shared slots and mixed trees — options: (a) the prefix rule extended per E2; (b) vector-only; (c) an upstream option (owner hand-off) — choice: (a) where E2 passes, (b) otherwise, stated per shape — revisit at E2.`
- `D-sharedexit-8 [OPTIONS] Is a slot's kind fixed at creation? — owner 2026-12-17: "a leaf slot must hold either"; designer: slots change by updating a replaceable state (1242/1:618-628) — options: (a) either kind per position, chosen at creation, changed at renewal: solo slots are S's bare channels, no added delay or machinery; (b) changeable in a running factory: every slot, solo included, sits from creation under a kickoff and a replaceable state (03), with d_max in every payment and exit, the poison, two more transactions per path, and owner decision 9 reversed — choice: none; put to the owner neutrally (1.1); it is needed before solo is built because it decides a solo slot's on-chain form — revisit at the owner's answer.`
- `D-sharedexit-9 [OPTIONS] The reservations — options: reserve the sixteen items of 1.2 now; reserve nothing — choice: reserve, each proven to leave all-solo bytes unchanged (groups (i)-(iii)) and checked by SX-1 — revisit when S's spec PR is written.`
- `D-sharedexit-10 [CRITICAL] Coverage gross or net (rev297a H1, D-rev297a-1) — designer: coverage is the account limit plus a share of the stock, paid "minus mining fees" (1242/2:273, 315-337) — options: (a) gross (the first draft and 02 6.3); (b) net of one bump per payout in the row at a planning rate r_p, with slack F at least the freeze budget, and the member's recheck before every partial for any step; (c) gross with a mandatory coin for any purchase — choice: (b): (a) let a coinless buyer the wallet called safe net 5,100 to 27,996 below its balance at 10 to 50 sat/vB, or be frozen by a pin for about 300 sat a round; r_p proposed 50 sat/vB, F one bump of the binding row's largest payout until D-revsolo-2 is answered; not needed from the owner now — revisit if the owner accepts revsolo M1's freeze as a delay, or chooses r_p.`
- `D-sharedexit-11 [CRITICAL] Stock guard across restore (rev297a M1, D-rev297a-2) — 02 PS-3: journal first, copies carry it — options: (a) a second copy acknowledges the binding before the partial leaves; (b) restored wallets freeze stock signing until the copies agree; (c) accept — choice: (a) and (b) together, failing closed; reservation 10 — revisit if the copy acknowledgement makes sales unusably slow.`
- `D-sharedexit-12 [OPTIONS] What E2 gates, and its fallback — options: freeze the child-kind enum and output order now; freeze after E2 — choice: freeze after E2 (S freezes values 0 and 1 and its all-solo order now); if E2 fails, one slot per last transaction with a vector-only second build for slots — revisit at E2.`

## 12. What this study did not check

- **No code was built or run.** Every figure is [X], [S-note] or [R].
- **E2 is unproven.**
- **The commitment-and-sweep costs** are the solo study's fitted figures.
- **The pin freeze's duration** under slack F was reasoned, not run (SX-11).
- **Units' denominations and pricing** are not designed.
- **r_p and F** are proposals, not derived from fee history.

## 13. Changes, rev297a

| Finding | Change |
|---|---|
| H1: coverage gross of fees, zero slack, the freeze | Section 4 restated net at 1 / 10 / 50 sat/vB (4.2); the net limit with r_p, slack F and the recheck before any partial (4.4, D-sharedexit-10); the user sentence restated with net figures; SX-2 at 50 sat/vB, SX-4 net boundary, SX-10, SX-11 |
| M1: guard durability across restore | Reservation 10 (copy acknowledgement before the partial; restored wallets freeze stock signing); D-sharedexit-11; SX-9 |
| M2: units' cost on every member; their coverage | 6.2: per-member end-date costs, uncollectable small units, per-unit minima; D-5's default is now the chain |
| M3: the second build | 1.3: what E2 must show before reservations 2 and 3 freeze, and the fallback (one slot per last transaction); D-sharedexit-1 narrowed; D-sharedexit-12 |
| L1: absolute claims | "No transaction signed after creation"; non-buyers pay end-date fees (C 97,663 at G2, 96,766 at G0 at 10 sat/vB) |
| L2: D-1 and D-4 not neutral | D-1 is now "several slots per last node?", waiting for E2; D-4 retagged DEVIATION |
| L3: reservations | Sixteen, each with its exact field, order or number and why all-solo bytes are unchanged (1.2) |
| L4: the sockpuppet claim | 4.3 corrected: a B = H purchase lowers A's coverage to its capacity plus a near-zero share |
| Coordinator: priority 1 | Section 1 first: D-8 put neutrally, the reservations, E2 |
| Coordinator: the designer's drawing | 3.1: his timed layer, host path and poison, and what their absence costs |
| Coordinator: sales questions | Section 11 marks D-2 to D-6, D-10 and D-11 as not needed from the owner now |
