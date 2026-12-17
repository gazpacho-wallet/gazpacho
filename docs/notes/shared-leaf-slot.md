# Shared leaves in the same slot as a solo channel: design study

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Design study, 2026-12-17, job `sharedexit`. **No product code, no spec change.** Lane: SAFE (it is about the tree, the payouts, the signing round, the exit engine and the member's checks; nothing here is built or adopted). Money choices are tagged for the owner, not decided. The one-page summary is in the coordinator's review folder.

**The owner's decision (2026-12-17):** 1.0 is shared leaves with a real stock the host sells from; solo leaves are the first stage of building that, not a separate mode. Three problems:
- **P1.** Leaving takes one more transaction after every sale.
- **P2.** A member with no on-chain coin can be stuck when the host publishes part of a shared leaf and stops.
- **P3.** Shared leaves must attach later without rebuilding the tree, signing or exit code.

**Marks.** **[S]** the designer's words, `topic/post:line` of the raw post at `https://delvingbitcoin.org/raw/<topic>/<post>`, read first-hand on 2026-12-17 (1143/13, /16, /26, /27; 1242/1, /2). **[C]** read on `origin/main` at `4bcea43b`. **[X]** computed by this study's calculator, which uses the rules of `spec/terms.md` 4.2 and 4.4, `spec/exit.md` 3.1 and 5.10, and `safety-rule.md` C8's payout rows, and reproduces `02-liquidity-sales.md` 6.2-6.3 exactly (S₁ 149,490; 74,616; 200,255; 199,871; 174,616). **[R]** reasoning here, to be fixed by a vector or a test. **[S-note]** figures taken from the solo-leaf study (`docs/notes/solo-leaf.md`, branch `solo-leaf-note`, not yet on main). Figures use T1 (`channel_sat` 100,000) at R = 0.1 sat/vB unless stated; signet constants A 6, B 3, M 14 (`spec/exit.md` 4.3).

**Names used here.**
- **S**: the solo-leaf study's candidate. The last tree transaction pays each member's channel output directly, with no leaf kickoff, leaf transaction or spare.
- **X**: the coordinator's candidate. The last tree transaction pays A's channel, B's channel and a **stock** (key path of A, B and the host H only) as **sibling outputs**. Each has its own end-date payout. There is no leaf kickoff and no leaf transaction. Sales hang below the stock.
- **Y**: one shared output per leaf. The last tree transaction pays an output A&B&H, which a **leaf transaction** spends into the channels and the stock. Today's `02-liquidity-sales.md` design is Y with an arity-1 leaf kickoff on top.
- A **slot** is one leaf position: solo (one channel) or shared (K channels and a stock).

## Contents

0. The answer
1. The candidates and the worked factory
2. What the designer says
3. Every stop, 0, 1 and 3 sales (question 1)
4. I1 + I2, C-16 and the upper payouts (question 2)
5. P1: the cost of every sale, a cap, and folding at renewal (question 3)
6. P3: attaching shared slots to the solo design (question 4)
7. The replaceable leaf (question 5)
8. Trying to break it
9. Tests to write first
10. Decisions, tagged
11. What this study did not check

---

## 0. The answer

**The coordinator's candidate X is right, and it is the designer's own drawing.** His newest shared leaf is exactly "`A&L`, `B&L`, `A&B&L` [stock], `C&L`, `D&L`, `C&D&L` [stock]" as sibling outputs of one transaction [S 1242/1:713-731; first in 1143/16:46-60]. His transaction is a replaceable state; ours is a fixed tree node with nSequence 1, as S already reads his timeout tree. X is S plus one stock output per shared slot.

- **Existing channels are untouched by any sale.** A sale spends only the stock, into a new channel for the buyer plus the remaining stock. Only room bought later hangs below the stock. Every member's original channel keeps S's path, S's payout, S's payment allowance and S's exit cost, whatever is sold.
- **P2 shrinks to one case.** No transaction with three or more signers stands between any member and its original channel. So every host stop point leaves every member a payout it can bump from its own output, as in S. The one thing a coinless member can still lose is **money received in bought room above its coverage**. The coverage is the least it is paid over every stop, which the wallet computes and shows. Its principal in its original channel, and all of a non-buyer's money, is never at risk.
- **The limit, in one sentence for the user:** *"Without an on-chain coin of your own, your balance is protected up to your coverage of N sat (your starting limit plus your share of your group's unsold room); to receive more than that in room you bought, keep a small on-chain coin for fees."* In practice a coinless buyer in a leaf of two may buy up to about half of the unsold stock at each purchase and stay fully covered (section 3.4).
- **I1 + I2 hold in X, and C-16 disappears.** The leaf kickoff's output, where C-16 lived, does not exist. The frontier just above the channels is the output into the last tree transaction, which carries an ordinary tree payout. That payout is governed by I1 + I2 like every upper payout. What does not disappear is **F-1** of `REAL-PAYOUT.md`: under #215's invariant (1.0.0's rule) every sale is refused. **Any sale still needs the owner to accept I1 + I2.**
- **P1 is real but confined to bought room.** A chained sale adds one 167-vB transaction to the exit of every channel bought at or after it. That is 0 / 2,763 / 13,883 sat per step at 1 / 10 / 50 sat/vB. Non-buyers and original channels pay nothing per sale. Two remedies, for the owner:
  - a chain cap (`max_chain`, 02 proposes 6);
  - **room units**: the stock is cut at creation into a few fixed-size stock outputs, and a sale spends whole units. Every bought channel is then exactly one step deep, whatever the number of sales.
  - Bought room folds back into one channel at renewal (`04-rotation-laddering.md` RL-1). There is no safe fold inside a factory's life (1143/16:164-201).
- **P3: shared slots attach without rebuilding the solo code**, as additions:
  - a third child kind (stock) in the builder;
  - one more payout per slot;
  - a new round purpose (2, already reserved) for sales;
  - several channels per member in the exit engine.

  **Every all-solo factory keeps S's bytes exactly.** Nine things must be reserved in the solo design now (section 6.3). One check does **not** carry over unchanged: the import's byte-for-byte second build covers a shared slot only if its stock script and its slot layout can be mapped (experiment E2). If E2 fails, shared slots rest on a vector-only second build.
- **A running solo factory cannot be turned into a shared one.** No stock can be added below a signed tree without re-signing from the node above. That needs every signer under it, and an old version stays valid, which a sockpuppet can exploit. A member changes slot kind at renewal.
- **What the replaceable leaf adds, and stays unsolved without it** (section 7): moving stock between leaves, refilling a sold-out stock, and cutting through chains in mid-life. None of these is needed for X to be safe.

## 1. The candidates and the worked factory

**The worked factory M4** (mixed, 4 members, shape [3], depth 2 as T1-4 in S). A and B share a slot with a 200,000-sat stock; C and D are solo. Every transaction is version 3 with a 240-sat P2A; every pre-signed spend of a tree output has nSequence 1, the member's commitment included (D-sololeaf-3, a condition of S). c = 100,000 + P(R) = 100,253.

```
X   funding 601,787 ─ root ─┬─ N_AB (210 vB): C_A 100,253 | C_B 100,253 | S_0 200,000 | P2A
                            └─ N_CD (167 vB): C_C 100,253 | C_D 100,253 | P2A
    sale k (167 vB): S_{k-1} ─ P_k: new channel for the buyer (x + 253) | S_k | P2A
payouts at E: distribution; root outputs (into N_AB: A, B; into N_CD: C, D); each channel; each stock S_k (A, B equal)
```

[X] The output into N_AB is 400,767 = 2 × 100,253 + 200,000 + 240 + 21. The funding is 601,787: S's 401,783 for T1-4, plus 200,004, which is the stock plus 4 sat for one more output.

**Y** is the same with one more transaction per slot: the last tree transaction pays an output A&B&H, and a leaf transaction spends it into C_A, C_B, S_0. Today's 02 design adds an arity-1 leaf kickoff above that. When a last node holds exactly one slot, X's N_AB **is** Y's leaf transaction moved up one level.
- Y costs one more tree transaction on every member's path, and 253 sat more prefunded per slot [X].
- Y has one more frontier: the shared output's payout, which is C-16's case.
- **The only thing Y buys is isolation.** In X, a last node that holds two slots (the designer's k² leaf) publishes both slots when any member leaves. That costs the neighbours only end-date surplus, as in S 3.4. Sales continue on a stock that is already on chain (section 8, item 2). So nothing is lost that Y would keep.

**Mixed factories.** Solo and shared slots sit side by side, under one node or under different nodes. A solo member is not a signer of any stock. A solo member's leaving puts a sibling stock on chain, and sales continue on it.

## 2. What the designer says

- **Channels and stock as siblings.** "we instead have "wide" leaves … and have pseudo-Spilman factories in addition to client-LSP channels" [S 1242/1:711], drawn as one transaction with outputs `A&L`, `B&L`, `A&B&L or(L&CSV)`, `C&L`, `D&L`, `C&D&L or(L&CSV)` [S 1242/1:713-731]. The earlier form, which removes "one Decker-Wattenhofer layer" by putting the stock beside the channels, is the same [S 1143/16:39-60].
- **A sale spends the stock only.** "The new transaction takes the `A & B & L` branch" [S 1143/16:82]. A sale is a new channel, never a resize: "it is not safe to use internal splicing inside offchain mechanisms" [S 1143/16:197]. Existing channels never move (owner decision 5).
- **Chaining, and its cost.** "unilateral exit cost is proportional to the number of updates. However, we expect the number of liquidity reallocations to be smaller than the number of actual payments by at least an order of magnitude" [S 1242/1:501-502]. "If a client has ever bought liquidity, then its unilateral close involves more bytes on the blockchain" [S 1143/16:145-147]. "The LSP cannot afford to put an infinite amount of money into the factory anyway, so the cost is bounded" [S 1242/1:793].
- **One spend per stock output.** The buyer protects itself "by simply not co-signing a spend" [S 1242/1:525]; "as long as the buying participant is a signatory" [S 1143/16:121-127].
- **The inversion on every new output.** "when co-signing for the new transaction that spends from the channel factory, the clients and LSP also create an `nLockTime`d transaction that redistributes that output to the clients … Similarly, the new channel can also have the same treatment" [S 1242/1:801-826]. The stock's end-date split is "split evenly among all clients" [S 1143/26:14].
- **Coverage is limited, and a coin lifts the limit.** Coverage "is the account limit plus a share of liquidity-in-stock … if the current balance becomes greater than the coverage (because the client bought additional inbound liquidity and received funds), the LSP has an incentive to not pay for unilateral exit … the client can move some funds onchain (the deposit coverage reserve)" [S 1242/2:315-337]. "Provided the client does not ever upgrade its account limit … then it does **not** need an external UTXO" [S 1242/2:219-225].
- **Cut-through needs a replaceable parent.** Cut-through of the chain is "dependent on a parent node being able to perform replacement" [S 1143/16:199-200; 1242/1:758-780].
- **Grouping and fallback.** Group clients by uptime [S 1242/1:943-951]. If a partner is offline, "the LSP just falls back to opening an onchain JIT channel" [S 1143/7:16]. Arity 2 at the leaves is best [S 1242/1:955].

**Reading [R].** X is his wide leaf with the state transaction replaced by a fixed node (owner decision 9: no timed levels). INVERSION-PLACEMENT already reads 1.0.0's fixed levels as his "root timeout-sig-tree" [S 1242/1:971-973]. The `or(L&CSV)` branch is dropped, as 02 C-1 already decided: it is safe in his design only under a timed layer with poison [S 1242/1:236-237].

## 3. Every stop, 0, 1 and 3 sales (question 1)

### 3.1 What each stop pays at E

Factory M4. "Stop" means the host publishes up to that point and then does nothing. The amounts are what each member is paid at E by the payouts that are valid at that frontier [X]. Each member is counted at its full capacity, the worst case: its balance b ≤ capacity (CH-14). Where a channel is on chain, the host may publish its latest commitment instead, which pays the member b on that channel; that is never less than its balance.

Sales: (1) A buys 50,000. (2) B buys 50,000. (3) A buys 40,000. Stocks: S₀ 200,000; S₁ 149,490; S₂ 98,980; S₃ 58,470.

| Stop | 0 sales: A / B / C | After sale 1: A / B | After 3 sales: A / B |
|---|---|---|---|
| G0 nothing published (distribution: capacity + leaf stock share + equal rest) | 200,381 / 200,380 / 100,380 | 200,381 / 200,380 | 200,381 / 200,380 |
| G1 root on chain (payout of the output into N_AB; C: into N_CD) | 200,255 / 200,255 / 100,253 | 200,255 / 200,255 | 200,255 / 200,255 |
| G2 N_AB on chain (channel payouts 100,000 each + S₀'s payout 99,871 each) | 199,871 / 199,871 / 100,000 | 199,871 / 199,871 | 199,871 / 199,871 |
| G2+1 P₁ on chain (S₁'s payout 74,616 each) | — | **224,616 / 174,616** | 224,616 / 174,616 |
| G2+2 P₂ on chain (S₂'s payout 49,361) | — | — | 199,361 / 199,361 |
| G2+3 P₃ on chain (S₃'s payout 29,106) | — | — | 219,106 / 179,106 |
| **Capacity** (what the member may hold) | 100,000 / 100,000 / 100,000 | 150,000 / 100,000 | 190,000 / 150,000 |
| **Coverage** (least of the rows) | 199,871 / 199,871 / 100,000 | 199,871 / 174,616 | 199,361 / 174,616 |
| **At risk without a coin** | 0 / 0 / 0 | 0 / 0 | 0 / 0 |

**A sale above the share** (A buys 150,000 at once; S₁ 49,490). G2+1 pays A 274,616 and B 124,616. A's capacity is 250,000, and its coverage is 199,871, the G2 row. **50,129 is at risk without a coin**: money A could receive in the bought channel that a host stopping at G2 (with B its sockpuppet, or simply racing at E) need not pay. This is 02 C-16's example, now without the leaf kickoff.

### 3.2 Who gets what, and the wait

At E every payout is valid at once. A coinless member bumps each payout it needs by a child on its own output (`exit.md` 5.3).

**The bumps at 10 sat/vB [X].**
- Channel payout (124 vB): 2,337.
- Two-member payout or stock payout (167 vB): 2,763.
- Distribution (253 vB): 3,614.
- At 1 sat/vB all are 0: the anchor-only child carries them.

**What A nets at E, coinless, paying every bump itself, at 10 sat/vB [X].**
- After sale 1: G0 196,767; G1 197,492; G2 194,771; G2+1 217,179.
- After 3 sales:
  - G2+2: 191,924 (two channel payouts and a stock payout);
  - G2+3: 209,332.
- Every row is above A's capacity, so above any balance A can hold.

**The wait.** Every member, coin or not, is paid in the first blocks after E: one block for the payout and its own-output child, plus B for safety. The only longer wait is for bought room behind a step the host did not publish. Before E, a coinless buyer can push that step only with the anchor-only child. Step and child together pay (17 + 240) / (167 + 65) ≈ 1.1 sat/vB. So it waits for the mempool's floor to fall that low, at most until E, where the coverage rule applies.

**Each kind of member.**

| Member | Coin? | What it is paid | What it risks | Its deadline |
|---|---|---|---|---|
| Non-buyer (B at 0 sales, C always) | either | At least its capacity at every stop: 100,000 on its channel, plus its stock share in a shared slot | **Nothing** | None; it may sleep until E |
| Buyer within coverage (A after sales 1 or 3) | no | At least its coverage, for example 199,361 against 190,000 | **Nothing** of its balance | None |
| Buyer above coverage (A after buying 150,000) | no | At least its coverage, 199,871 | The bought-room balance above 199,871: up to 50,129 | — (02 C-5: its wallet refuses this credit without a coin) |
| Buyer above coverage | yes | Its whole balance, less fees | Nothing | It publishes its path and its chain itself before E − (n + L + 1)·A − M: E − 44 blocks on signet for T1-4 with one step (n = 3) |
| Sleeping partner (B never wakes) | either | Its shares are paid to its payout script without it; it needs to do nothing | Nothing | None. A cannot buy while B sleeps (liveness; the JIT fallback) |
| Partner who is the host in disguise (B = H) | — | B's shares go to the host | — | — |

**Against the host in disguise.** A's coverage above already assumes the worst case: B's shares were never counted for A. B = H cannot spend any S_k without A's signature, because the stock's key path includes A and A's one-successor guard holds (02 C-15). A "purchase" by B only shrinks the stock A can buy from later. It never lowers A's coverage for room A already holds, because every later step depends on A's earlier step, so every later frontier pays A all its channels (rows G2+2 and G2+3). It can lower what A may buy next, which A's wallet computes before it signs.

### 3.3 What is at risk, exactly

**Claim [R, checked on every row above].** In X, the only money a member can lose to a host that stops is **money received in bought room above its coverage**. Three reasons:
- **Original channels.** Every frontier pays a member at least its original capacity.
  - Above N, tree payouts pay each member its payout capacity plus a share (`exit.md` 3.1).
  - At and below N, its channel is on chain, with its own channel payout.
- **Bought channels.** A bought channel is lost only at a stop above the step that creates it. That is the stock's payout racing the step at E (I2 (i)), and the coverage counts exactly that stop.
- **Non-buyers.** A non-buyer's balance is at most its original capacity, so a non-buyer never risks anything.

Payments in flight are bounded as today: `exit.md` P-1's `UNPROTECTED_MAX`, and an incoming payment's expiry against the path that includes its bought channel's steps (02 PS-7).

### 3.4 The limit that makes a coinless member safe

- **The rule.** The wallet refuses credit in bought room above the member's coverage unless it sees its own reserve coin (02 C-5, I1). The user is shown one figure, with the sentence of section 0.
- **What it means in practice.** A purchase keeps a coinless buyer within coverage when its total capacity stays at or below the least frontier. In a leaf of two that is roughly:
  - each purchase at most half of the stock unsold at that moment;
  - its total bought room at most about half the starting stock, because of the G1 row.
- **In M4.** A may take 99,871 at the first purchase without a coin, and A's 40,000 in sale 3 is within its 49,361 share of S₂.
- **Mixed factories.** The upper rows can bind first (section 4.3).

## 4. I1 + I2, C-16 and the upper payouts (question 2)

### 4.1 I1 + I2 hold in X

**I1, coverage.** The member computes the least it is paid over every frontier on its path (section 3) and refuses credit above it without a coin. Nothing in X adds a frontier that 02 6.3 does not already count. It removes two: the leaf kickoff's output and the output into the leaf kickoff.

**I2, ordering.** Every transaction in X is a fixed tree transaction or a chain step, each with nSequence 1. Nothing above an output can be forced past E by more than its one-block locks, so I2 (i) applies:
- a stock payout and the next step are both valid one block after their stock confirms;
- a member above coverage avoids that race only by publishing its chain itself before its deadline, which needs a coin;
- a member within coverage does not care which wins.

No payout in X needs the nSequence-W lock of `REAL-PAYOUT.md` (g); that lock belongs only to a timed leaf.

**TRUC.** N_AB's one unconfirmed child can only be a child on its P2A.
- Every other spender of its outputs waits for N_AB to confirm: the commitments with nSequence 1 (D-sololeaf-3), the step P₁ with nSequence 1, and the payouts with lock time E and nSequence 1.
- The same holds for every step.
- **The condition.** The member's commitment must have nSequence 1, as S already requires. Otherwise a sibling's commitment, or a sockpuppet's, could take N_AB's only child slot.

### 4.2 C-16 disappears, and F-1 stays

- **C-16 was the payout on the leaf kickoff's output in a K > 1 leaf.** It was signed at creation, so it pays the creation split after a sale. X has no leaf kickoff, so it has no such output and no separate decision.
- **The frontier moves up and becomes ordinary.** The nearest frontier above the channels is the output into N_AB. Its payout is an ordinary tree payout, 200,255 each, signed at creation like every upper payout.
- **What that payout costs a buyer.** It caps A's coverage at 200,255 if A buys more than about 100,000 in total. This is the designer's "limited coverage" [S 1242/2:315-337], counted by I1 like every other row.
- **F-1 remains, unchanged by X.** #215's invariant (`spec/exit.md` 3.1, 1.0.0's rule) refuses any payout that pays a member less than a later state. After any sale, every upper payout does that: 200,255 against A's 224,616 at G2+1. **So no sale can be signed until the owner accepts I1 + I2 for the real 1.0** (`REAL-PAYOUT.md` 10). X makes that question simpler, because no special payout is left, but it does not answer it.

### 4.3 The upper payouts after a sale, and one finding for mixed factories

After a sale, the upper payouts still pay the creation split. They are the G0 and G1 rows: A 200,381 and 200,255 against 224,616 at G2+1. They bind A's coverage only when A buys beyond its share. This is section 3, nothing new.

**Finding [X]: in a mixed factory the tree payouts dilute a stock across solo members.**
- **Two formulas are in force today** (`DESIGN-2-BUILD.md` D2B-5):
  - the distribution pays "capacity + **leaf stock share** + equal rest" (the import's capacity branch);
  - every tree payout pays "payout capacity + equal rest" (#508), where payout capacity is the channel output only.
- **What follows.** Wherever a tree payout's output covers both a shared slot and solo members, the stock is split among all of them.
- **An example.** In an 8-member mixed factory where one root output covers A, B, C and D (601,787 sat), that output's payout pays:
  - all four 150,380 under #508's rule;
  - A and B 200,380, and C and D 100,380, if each stock is first credited to its own members.
- **What it costs the buyer.** A's coverage falls from 199,871 to 150,380. A coinless A could then buy only about 50,000 in total instead of about 100,000. The solo members gain host money they were never owed.
- **Safety.** Both readings are safe for every member's principal. Only the buyers' coverage differs.
- **The designer's words.** "split evenly among all clients" [S 1143/26:14]. Every leaf of his has a stock, so the two readings agree in his trees.
- **Recommendation (D-sharedexit-4).** Use one rule for both: **payout capacity = the member's channel outputs + its share of each stock under the output.** The distribution already does this. For an all-solo factory both formulas give the same bytes.

## 5. P1: the cost of every sale, a cap, and folding at renewal (question 3)

### 5.1 Who pays for a sale at exit

| Sizes (one key-path input, P2TR outputs, a P2A) | vB | Prepaid from the stock at R |
|---|---|---|
| Chain step: buyer's channel + change stock | 167 | 17 + 240 anchor |
| Chain step with a helper channel | 210 | 21 + 240 |
| Unit step: one unit → buyer's channel (5.3) | 124 | 13 + 240 |
| Unit step: two units → one channel | 182 | 19 + 240 |

**Pushing one step through a fee spike** (the member's child, `exit.md` 5.10) [X]:

| At | 1 sat/vB | 10 sat/vB | 50 sat/vB |
|---|---|---|---|
| A chain step (167 vB) | 0 | 2,763 | 13,883 |
| A unit step (124 vB) | 0 | 2,337 | 11,737 |
| Each bought channel's own commitment and sweep [S-note: S's leave cost less its path push] | 137 | 4,680 | 24,800 |

**Who pays per sale.**
- **A non-buyer and every original channel: 0.** Their paths never include a step.
- **A buyer, for a channel bought at step k of a chain: k steps,** including other members' steps before it, plus that channel's commitment and sweep.
- **Example:** A after 3 sales has channels at P₁ and P₃, so its exit through P₃ costs:
  - at 10 sat/vB: 3 × 2,763 + 2 × 4,680 = **17,649**;
  - at 50 sat/vB: 3 × 13,883 + 2 × 24,800 = **91,249**, more than the 90,000 of room it bought.
- **Under the inversion such a buyer does not exit.** It waits for E, where the host has had to publish or pay. At G2+3, waiting costs it 9,774 at 10 sat/vB (three channel payouts and one stock payout).
- **Time.** Every step also adds A = 6 blocks to the payment allowance of the channels bought at or after it, never to the original channel (02 PS-7).

### 5.2 A cap

Two options for the owner (D-sharedexit-5):
- **`max_chain`** (02 C-9 proposes 6): at most 6 steps per stock for the factory's life. The buyer's deepest exit is then 6 × 13,883 = 83,298 sat of step pushes at 50 sat/vB, plus its channels' commitments.
- **Room units (5.3):** no chain at all, so the cap is the number of units.

**The wallet's rule either way.** The exit cost is shown, counting every step and every channel (`exit.md` 5.10). The wallet warns before a purchase whose room is smaller than the cost it adds to leaving at 10 sat/vB: 2,763 plus 4,680 = 7,443 sat for a chain step.

### 5.3 Room units: one step deep, always

**The design.** Cut the stock at creation into u outputs ("units"), each key path A&B&H only, each with its own end-date payout split equally.
- A sale spends one or more whole units into one new channel for the buyer, with no change output.
- Every bought channel is then exactly **one step** below N, whatever the number of sales and whoever bought first.

**What units change.**
- **Exit.** A chain's k steps for the k-th purchase become 1 step. With units, A's exit in the 3-sale example costs 2 × (2,337 + 4,680) = 14,034 at 10 sat/vB instead of 17,649. At 50 sat/vB it costs 73,074 instead of 91,249, and the gap grows with every sale.
- **Coverage is simpler.** The rows are the same kind (G0, G1, G2, then one row per bought unit), but no later sale can create a row deeper than one step.
- **Concurrency.** Two members can buy different units at once; 02 SA-8's serialisation goes.
- **The guard.** 02 C-15's one-successor guard is per unit outpoint, unchanged.
- **Dust.** No unit ends as dust change.

**What they cost.**
- **Granularity.** Room comes in the host's denominations. A unit carrying 50,000 of room is 50,506 sat [X]. A mix such as 2 × 50,000 + 4 × 25,000 covers most requests.
- **Creation size.** Each unit adds one output (43 vB) to N and one payout item to the creation round.
- **Helpers.** The helper's free room needs its own small unit, or an extra output in the step.
- **The departure.** It departs from the designer's single chained stock in form only. Any member can still buy any unit (his "liquidity broadcast"), and the inversion pays each unit's split.

**Choice (D-sharedexit-5).** Units, for the owner to confirm, because they solve P1 outright; a chain with `max_chain` 6 if the owner prefers the designer's form. Both attach to X the same way (section 6).

### 5.4 Folding bought room back in at renewal

- **At renewal.** Rotation's combined transaction ends every channel of the old factory at once. The new factory opens **one** channel carrying the member's total capacity, and the chain length returns to 0 (`04-rotation-laddering.md` RL-1, RL-2). The remaining stock or units go back to the host in the same transaction, signed by every stock member, or are paid to the members if the cut leaves them on chain.
- **Inside a factory's life** there is no safe fold:
  - merging a bought channel into the original is an internal splice, which a sockpuppet partner can invalidate [S 1143/16:164-201];
  - cut-through needs a replaceable parent [S 1143/16:199-200], which X does not have (section 7).
- **The member's choice.** It is "spend first, buy again at renewal", or an on-chain splice by the host at its own cost.

## 6. P3: attaching shared slots to the solo design (question 4)

### 6.1 The worked example: T1-4 under S, then with slot AB shared

| Piece | S (all solo) | M4 (A, B shared; C, D solo) | Same code? |
|---|---|---|---|
| **Tree builder** (`core/tree`, S's branch "a one-member child is a channel output") | root (2 outputs) → N1: C_A, C_B; N2: C_C, C_D; funding 401,783 | root → N_AB: C_A, C_B, **S₀**; N_CD: C_C, C_D; funding 601,787 | **Added:** a third child kind, a stock output, sized bottom-up like a channel (R(stock) = its amount). Node sizing, fee and anchor are unchanged (k outputs). N_CD's template, amounts and checks are unchanged; its bytes differ only in its input's txid, because the root changed |
| **Payout builder** (`payout.c`) | distribution; 2 root-output payouts; 4 channel payouts (7) | the same 7 + **1 stock payout** (8) | **Added:** a stock payout, an equal split among the stock's members with 546-sat dust handling. It is T's spare payout generalised from one member to K, or a tree payout with each payout capacity 0. **Rule choice:** payout capacity includes the stock share (D-sharedexit-4); for solo it is the channel output, as now |
| **Creation round** (purpose 1) | 3 tree transactions + 7 payouts = 10 items | 3 + 8 = 11 items | **Same.** The round is generic over items (#282). One more output on N_AB, one more item |
| **Sale round** | — | purpose 2 (reserved, `spec/PROTOCOL.md` 10), message kinds 320-383 (reserved): the step, its payouts, the new channel's commitment 0 | **Added**, all new (02 sections 4, 9) |
| **Member's checks** (C8) | S's rows: every one-member child a channel output of exactly c, no spare, no leaf kickoff | S's rows + **a stock row** (key path of the slot's members and H, no script path, amount as the terms) + **a stock payout row** | **Added** rows; S's rows unchanged |
| **Exit engine** | the path to one channel; end-date walk with own-output bumps; one channel per member | **Added:** several channels per member, one path each; chain steps as path transactions (version 3, P2A, nSequence 1, the same publishing code); stock payouts in the end-date walk, like any multi-member payout; the above-coverage deadline E − (n + L + 1)·A − M | The walk, the bump and the 5.4 budget are **the same**; the per-member channel list is new |
| **Terms** | `channel_sat`, `tree_feerate`, shape | **Added:** slot kinds, stock size (or unit list), `max_chain`, price, helper reward, minimum stock | New numbers, taken at spec time |
| **Import check** (S's prefix rule, E1) | S's whole tree is a prefix of the import's in capacity mode | N_AB with one slot is the import's K = 2 leaf state, with its parent re-pointed past the leaf kickoff | **Not proven: E2** (6.2) |
| **Vectors** | X10-X14 for S | **Unchanged** for all-solo trees; new vectors for M4 | Regression: the extended builder must reproduce X10-X14 byte for byte |

**The verdict.**
- **The solo code is not rebuilt.** Every transaction kind of S keeps its template and its check, and every all-solo factory keeps its bytes.
- **What is new:**
  - one output kind and one payout kind at creation;
  - a new round purpose;
  - several channels per member in the channel engine and the exit engine.
- **Where it touches money,** this is ordinary SAFE-lane work on new code.

### 6.2 The independent second build (E2)

Today the member builds the tree twice and compares byte for byte (`terms.md` 4.2a step 3); S keeps that as a prefix rule (E1).
- **One slot per node.** For a shared slot that is the only slot of its node, X's N_AB has the same outputs as the import's K = 2 leaf state: channels, then stock. It is reached directly from the root instead of through a leaf kickoff.
- **Two uncertainties [R]:**
  - **The stock's script.** 02 C-1 makes it key path only. The import's leaf stock is the one today's spare matches byte for byte, and today's spare has a host CSV path (`exit.md` 3.1). So the bytes of the stock output differ unless the comparison patches that script, as it patches nSequence and outpoints today.
  - **Several slots in one node.** A node holding two slots (the designer's k² leaf) is not a shape the import builds at all.
- **Experiment E2,** a unit test like E1: build the import's K = 2 leaf in capacity mode, cut the leaf kickoff, re-point, patch nSequence and the stock script, and compare with X's N_AB for 2-, 3- and 4-member slots.
- **Gate.** If it fails, or for multi-slot nodes, shared slots rest on a vector-only second build (`tools/spec-vectors.py`), which is weaker (D-sharedexit-7).

### 6.3 What the solo design must reserve now

None of these changes S's bytes. Each avoids a rebuild later.

1. **The leaf-kind field.**
   - **Values.** Record 52 today refuses every value but 1 (`messages.md` test 65), and the solo study proposes value 2 for S. Reserve value 3 for "slots, kinds listed", carried with a per-slot kind list in a new `round_propose` record. Its number is taken at spec time by the numbers rule.
   - **Compatibility.** A member that does not know a value refuses it (reason 9), so old members are safe.
2. **Child kinds in the builder:** node, channel, stock (or units). S's builder is written over that enum from the start, with stock unused.
3. **Output order on a last node:** in member order, each slot's stock outputs immediately after its channels, the designer's order [S 1242/1:713-731]. With no stocks this is S's order.
4. **The payout-capacity definition:** channel outputs plus the share of each stock under the output (D-sharedexit-4). `payout.c` already takes per-member capacities (#508's `member_capacity`), so for solo this is a spec sentence, not code.
5. **Key indexes.**
   - **Channel keys.** Index 0 of the channel key family is the original channel; indexes 1 and up are bought channels, as 02 C-12 needs. CN-3a (one key, one output) holds for each.
   - **The stock key.** A distinct key index per member is used for stock aggregates. Otherwise a node holding one slot has its input script (the aggregate of H, A and B) equal to its stock's script: two outputs on one path with one script. That is legal, but it confuses any check keyed on scripts [R].
6. **Several channels per member** in every per-member structure: the journal, the tower blobs, the exit-cost display and the payment allowance (per channel path). Solo uses one entry.
7. **nSequence 1 on every pre-signed spend of a last-node output.** The member's commitment is included (D-sololeaf-3), and so are future steps. This is what keeps N's one TRUC child slot for the P2A.
8. **Limits.**
   - `GZ_SIGN_MAX_ITEMS`: S uses 2.7 per member at 64 members against 8. A shared slot adds one payout per stock or unit, so it stays well inside.
   - The node's output count: TRUC's 10,000 vB allows over 200 outputs.
   - `GZ_TREE_MAX_NODES`: unchanged.
   - Sales are separate rounds and do not count against creation.
9. **Numbers to keep free.**
   - Round purpose 2 and message kinds 320-383 (already reserved).
   - A tower blob kind for the forward step (the poison's kind 3 stays reserved).
   - A journal record "stock bound to txid", which must be added to `gz_journal_type_known`.
   - Term numbers 42 to 62 are free on main and every remote branch today (checked 2026-12-17). **None is taken here.**

### 6.4 What cannot attach without a rebuild

- **A running factory cannot gain a stock.** Adding an output to a signed node means re-signing it and everything below it, and the old version stays valid (sockpuppet risk, 1143/16:111-119).
  - So the slot kind is fixed at creation.
  - A member moves between solo and shared at renewal (rotation).
  - This is not a failure of P3 as the owner framed it (the code attaches), but it should be said plainly.
- **A replaceable leaf is not an attachment** (section 7).

## 7. The replaceable leaf (question 5)

**The designer's leaf is a state transaction** with decrementing nSequence under an arity-1 kickoff [S 1242/1:599-602; 1143/16:23-26]. A replaceable leaf gives four things:
- cut-through of chains into one channel [S 1242/1:758-780];
- moving stock in from other leaves by updating a higher state, "going up a level" [S 1242/1:626-628];
- a higher fee on each newer state [S 1143/13:13];
- refilling a sold-out stock.

**What survives in X:**
- the slot's shape (channels and stock as siblings);
- the chained steps or units;
- one successor per stock output (C-15);
- no host path on a stock (C-1);
- the inversion payout on every new output;
- coverage with an optional reserve coin;
- helper rewards;
- grouping by uptime;
- the on-chain JIT fallback.

**What stays unsolved without a replaceable leaf:**
1. **No mid-life cut-through.** Chains grow until renewal (5.4), and units bound the damage.
2. **No moving stock between slots.** A slot whose stock is sold out stays sold out until renewal. Its members fall back to a JIT channel ending at E [S 1242/2:767-770], or to buying room at renewal.
3. **No refill.** The host can add room only on chain.
4. **The coinless buyer above coverage still needs a coin.** That is the designer's own limit [S 1242/2:315-337]. A timed leaf makes it worse, not better: `REAL-PAYOUT.md`'s whole study is about the stall a timed leaf creates.

**If a replaceable leaf is wanted later** (`03-timed-levels.md`), it is a third slot kind: a kickoff and a state transaction above the slot's outputs.
- **Payments:** it brings d_max into every payment's allowance.
- **Locks:** it needs `REAL-PAYOUT.md` (g)'s nSequence-W locks on stock payouts.
- **Kind field:** it fits the slot-kind field of 6.3 item 1.
- X does not block it, but X is not a stage of it.

## 8. Trying to break it

The strongest attempts first.

1. **The host races the stock's payout against the buyer's step at E.** For example, the host publishes N_AB at E − 1 so that both become valid together.
   - *Answer:* that is exactly the stop the coverage counts (G2, G2+k). A member within coverage loses nothing.
   - A member above coverage needs a coin and its deadline, as the designer says.
   - Without a coin the wallet never credits above coverage (C-5).
2. **A solo or shared neighbour's exit puts N and the stock on chain.**
   - *Answer:* the channels keep working (S 3.4).
   - Sales continue, because a step spends the confirmed stock outpoint as well as an unconfirmed one, and a bought channel's path is then shorter.
   - The designer's "can no longer cheaply purchase" [S 1242/1:694] applies to his replaceable state, not to a chained stock.
3. **The sockpuppet partner buys the whole stock first.**
   - *Answer:* this is liveness only. A's coverage for room it already holds is unaffected (3.2).
   - A sees the unsold stock and its coverage before it joins and before every purchase.
   - Units make each purchase visible and fixed-size.
4. **A withheld first attempt of a step** (02 C-15). *Answer:* one successor txid per stock or unit outpoint, journalled before the partial signature leaves. This is unchanged.
5. **The sibling commitment takes N's TRUC child slot.** *Answer:* nSequence 1 on the member's commitment, a condition of S (D-sololeaf-3) and therefore of X.
6. **Dilution in mixed factories** (4.3). *Answer:* the per-stock payout capacity. If the owner keeps #508's equal split, coverage is computed with it and buyers get less coinless room. Nothing is lost.
7. **Exit cost exceeds the room bought** at 50 sat/vB after a few chained sales (5.1).
   - *Answer:* units, or `max_chain`.
   - The inversion makes the host pay to publish before E, so a buyer within coverage waits instead of leaving.
8. **Restore from an old backup that lacks a step.**
   - *Answer:* within coverage it costs nothing. The G2 row pays A 199,871 against its 150,000 even if P₁ is never published.
   - Above coverage, 02's rule 2 applies: no credit until a second copy of the step is acknowledged.
9. **The import check does not cover the stock** (6.2). *Answer:* E2 first; a vector-only build if it fails. This is a real weakening for shared slots, stated in D-sharedexit-7.
10. **An unsold stock or unit below dust** at E has no payout (02: shares ≥ 546). *Answer:* it is host money, frozen until the members co-sign. Bound it with the minimum-stock term and its unit sizes.
11. **A member holds several channels, and a large incoming payment fits none of them.** *Answer:* one channel per payment (02 C-6) until local multipath; the payment is refused, never lost.
12. **The original channel's payments need longer expiries after sales.** *Answer:* no. Its path never includes a step, so only bought channels carry the extra A per step.

Nothing found here makes X unsound. Items 1 and 9 are the real limits: coinless coverage is limited, as the designer designs it, and the second build is not yet proven for the stock.

## 9. Tests to write first

Every test asserts amounts, txids and who can spend.

- **E2** (unit, 6.2). The import's K = 2 leaf state, cut and re-pointed, against X's N_AB, byte for byte after the patches. Gate for the independent second build.
- **SX-1** (unit, vectors). M4 at R = 0.1:
  - funding 601,787, output into N_AB 400,767;
  - the distribution 200,381 / 200,380 / 100,380 / 100,380;
  - the root payouts 200,255 and 100,253; the stock payout 99,871;
  - the chain S₁ 149,490, S₂ 98,980, S₃ 58,470.
  - The all-solo T1-4 under the extended builder equals S's X10-X14 byte for byte.
- **SX-2** (regtest, the stop walk). For each row of 3.1 (fresh chain per row), the host publishes to that point and stops. Coinless A and B are paid exactly the row's amounts at E, each bumping from its own output during a `-blockmintxfee` spike. No input from a member's wallet is spent.
- **SX-3** (regtest, above coverage). A buys 150,000 coinless: refused, nothing signed.
  - With a reserve coin: accepted. The host stops at G2. A publishes P₁ with its coin before E − 44. At E, A's two channels pay 100,000 and 150,000 (or A's balances), not the 199,871 row.
- **SX-4** (unit). The coverage figure equals the least row in every table of 3.1. A coinless purchase of exactly the share is accepted, and 1 sat more is refused.
- **SX-5** (regtest). A neighbour's exit puts N_AB on chain, then a sale completes on the confirmed stock. The step confirms with the expected txid, and the bought channel works.
- **SX-6** (unit, refusals). Each is refused with its reason, and nothing is signed:
  - a stock output with a script path;
  - a stock 1 sat off the terms;
  - a step with nSequence other than 1;
  - a second spend of a bound stock;
  - a member commitment with nSequence other than 1;
  - a stock payout paying the host.
- **SX-7** (unit, if units are chosen). Two members buy two units concurrently. Both steps are one level below N_AB, and both channels' exits cost exactly one step.
- **SX-8** (unit, D-sharedexit-4). The 8-member mixed payout pays A 200,380 under the per-stock rule, and 150,380 under #508's. The coverage follows.

## 10. Decisions, tagged

- `D-sharedexit-1 [OPTIONS] The shape of a shared slot — designer: channels and the stock as sibling outputs of one transaction (1242/1:713-731; 1143/16:39-60), that transaction a replaceable state; 02 today: a leaf kickoff and a leaf transaction under one shared output (Y) — options: X (siblings on the last fixed tree transaction, no leaf kickoff, no leaf transaction); Y (one shared output per slot, a leaf transaction below); 02 today (Y plus an arity-1 leaf kickoff) — choice: X: it is S plus one stock output, every original channel is untouched by sales, no multi-signer transaction stands between a member and its original channel, C-16 has no output to sit on, and it costs one transaction and 253 sat less per slot than Y; Y's only gain, isolation of the slot's neighbours, costs them nothing in X because sales continue on a confirmed stock — revisit if E2 shows the import can check Y but not X, or if a replaceable leaf (03) is adopted, which needs a kickoff above the slot anyway.`
- `D-sharedexit-2 [CRITICAL] What a coinless member can lose in X — designer: limited coverage, "account limit plus a share of liquidity-in-stock", unlimited only with an on-chain reserve (1242/2:315-337) — options: (a) the designer's: credit above coverage only with a reserve coin (02 C-5); (b) refuse every purchase above coverage; (c) a member-keyed fee output on each step (REAL-PAYOUT (b) by analogy) — choice: (a), with the wallet refusing coinless credit above coverage; at every stop in section 3, original channels and non-buyers lose nothing, and only bought-room money above coverage is at risk; (c) is bounded by its own value and spends host money per sale, so it is not proposed — revisit if signet shows coinless buyers routinely capped below useful room.`
- `D-sharedexit-3 [UNCLEAR] Sales need I1 + I2 — #215's invariant (exit.md 3.1, 1.0.0) refuses every sale, because every upper payout pays the creation split (REAL-PAYOUT F-1); X removes C-16's payout but not this — options: owner accepts I1 + I2 for the real 1.0; keep #215's invariant (no sales) — choice: fail closed; no sale is signed until the owner accepts I1 + I2; X needs no nSequence-W lock (I2 (i)) — revisit at the owner's answer to REAL-PAYOUT.md 10.`
- `D-sharedexit-4 [OPTIONS] Upper payouts in mixed factories — designer: the stock "split evenly among all clients" (1143/26:14), in trees where every leaf has a stock; Gazpacho: the distribution credits each leaf's stock share (import capacity branch), #508's tree payouts do not (DESIGN-2-BUILD D2B-5) — options: (a) payout capacity = channel outputs + share of each stock under the output, for tree payouts too; (b) #508's equal split of the rest — choice: (a): it matches the distribution, keeps a buyer's coinless coverage at its slot's stock (A 200,380 against 150,380 in the 8-member example), and builds the same bytes for all-solo factories; (b) is safe but gives solo members host money and caps buyers — revisit if the import's distribution rule changes or the owner prefers the literal reading.`
- `D-sharedexit-5 [OPTIONS] P1: chain or units — designer: chained steps, exit cost "proportional to the number of updates", expected rare (1242/1:501-502) — options: (a) chain with max_chain 6 (02 C-9); (b) room units: the stock cut at creation into fixed outputs, a sale spends whole units, every bought channel one step deep; (c) units with change, each unit's chain capped at 2 — choice: (b), pending the owner: it bounds every bought channel's exit at one 124-vB step (2,337 at 10 sat/vB) whatever the number of sales, removes sale serialisation and dust change, and keeps any member able to buy any unit; it departs from the designer's single stock in form only — revisit if hosts find fixed denominations unsellable, then (a).`
- `D-sharedexit-6 [OPTIONS] Folding bought room — designer: cut-through needs a replaceable parent (1143/16:199-200); splicing inside a factory is unsafe (1143/16:197) — options: fold at renewal (04 RL-1); fold in life by an on-chain splice at the host's cost; a replaceable leaf (03) — choice: renewal only — revisit with 03.`
- `D-sharedexit-7 [UNCLEAR] The second build for a shared slot — the import builds a K = 2 leaf under a leaf kickoff, with a stock whose script today carries a host CSV path; X's stock is key path only, and a multi-slot node is not an import shape — options: (a) the prefix rule extended (cut the kickoff, re-point, patch the stock script), proven by E2; (b) a vector-only second build; (c) an upstream option, owner hand-off — choice: (a) gated by E2, (b) if E2 fails or for multi-slot nodes — revisit at E2's result.`
- `D-sharedexit-8 [DEVIATION] Slot kind fixed at creation — owner: shared leaves "attach later" — position: the code attaches without rebuilding S's pieces, but a running factory cannot gain a stock without re-signing from the node above, where an old version stays valid — options: fixed per factory and slot, changed at renewal; a replaceable leaf — choice: fixed at creation, changed at renewal — revisit if the owner meant live conversion, which needs 03.`
- `D-sharedexit-9 [OPTIONS] What the solo design reserves now — options: reserve the nine items of 6.3 (kind field values, child-kind enum, output order, payout-capacity sentence, channel and stock key indexes, several channels per member, nSequence 1 on last-node spends, limits, numbers kept free); reserve nothing and rebuild later — choice: reserve, since none changes S's bytes and each would otherwise force a format or journal migration — revisit when S's spec PR is written.`

## 11. What this study did not check

- **No code was built or run.** Every figure is [X] from this study's calculator, [S-note], or [R].
- **E2 is unproven.** In particular, the import's exact stock script for K = 2 and whether its capacity mode sizes a K = 2 leaf the way X's builder would.
- **The commitment-and-sweep costs** (137 / 4,680 / 24,800) are taken from the solo-leaf study, which fitted the host's commitment cost from three figures.
- **TRUC sibling eviction on a step's anchor** was reasoned from BIP 431 and `exit.md` 5.5, not run.
- **Units' denominations and pricing** are not designed; 50,000 and 25,000 are illustrations.
- **Several slots in one node** were reasoned about, not computed beyond M4's one-slot nodes and the 8-member payout example.
