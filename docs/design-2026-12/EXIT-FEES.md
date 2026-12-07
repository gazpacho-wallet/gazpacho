# Exit and payout fees for a member with no on-chain coins

Design note, draft 1, 2026-12-07. Not reviewed. No code.

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** The decision this note rests on is row 144: **the host pays**, as the designer intends.

**In one paragraph.** A pre-signed transaction fixes its fee when it is signed. Its keyless pay-to-anchor (P2A) output lets anyone add a fee later, so anyone can also spend it first and keep the transaction from confirming ("pinning"). A member with no coins cannot outbid a pin. Under TRUC (BIP 431) the pinning child is at most 1,000 vB, which bounds the pin: about r × (V + 1,000) sat for a parent of V vB at a market rate of r sat/vB. This note compares six ways for the host to pay. It recommends four things:

- **Before the end height E**, the host pays by publishing the member's path itself, with children from its own wallet. This is H6 and H7 as written, plus a test.
- **From E**, every payout gets a **pre-signed replacement ladder** (several copies at rising fees), funded by the host. Payouts lose their keyless anchor, so a keyless watcher or tower can confirm one, and nobody else can attach a child to a single-member payout.
- **Tree transactions keep their P2A anchor.** A ladder is impossible there, because each copy would change every signature below it.
- **What remains:**
  - **Delay, never loss**, at and after E. No path then pays the member less than its balance, and the host can take nothing alone except its own spare liquidity, 144 blocks after the leaf transaction.
  - **Before E**, a payment claim can be pinned. The payment cap `UNPROTECTED_MAX` already bounds that loss.

The tests in section 8 prove these claims with exact amounts and txids.

Labels: [S] a source read first-hand for this note (section 11); [C] the code or a specification in this repository at `origin/main`; [R] reasoning or arithmetic done here (a scratch script, not committed; the formulas are given so anyone can redo them).

---

## 1. The threat

### 1.1 What is pre-signed, and with what fee

Under design 2 (`spec/exit.md` 3.1, 5.1) [C]:

| Transaction | Fee fixed at signing | How a fee is added later |
|---|---|---|
| Tree transactions (kickoffs, leaf kickoff, leaf transaction): version 3, nSequence 1, lock time 0 | The tree rate (term 32, default 0.1 sat/vB), paid by the host from the funding (5.9) | A child on the keyless 240-sat P2A anchor |
| Payouts and the distribution transaction: version 3, lock time E, nSequence 1 | The tree rate, plus the payout reserve P(r) on the channel output (5.9) | A child on the P2A anchor, or on the member's own output (5.3) |
| The member's commitment | Not specified yet (`channel.md`) | A member-keyed anchor whose child is pre-signed at update time (CH-2) |
| Penalties | From the swept value, a pre-signed ladder of replacements, no anchor (5.4, CH-5, CH-17; pending owner P1 and P2) | Replacement only |

### 1.2 Pinning, as Bitcoin Core's rules make it

The facts this rests on, each read at the source:

- A P2A output is the four bytes `51 02 4e 73`. It is spent with an empty witness: Core treats a non-empty one as witness stuffing and refuses it [S: Core `script.cpp` `IsPayToAnchor`, `policy.cpp`]. So anyone can spend it, with no key. Spending it is standard from 28.0 [S: 28.0 release notes].
- **TRUC limits** [S: BIP 431 rules 3 and 5; Core `truc_policy.h`]:
  - An unconfirmed TRUC transaction has at most one unconfirmed ancestor and one unconfirmed descendant.
  - The child is at most 1,000 vB; a TRUC transaction is at most 10,000 vB.
  - CPFP carve-out is not granted to TRUC transactions.
- **Sibling eviction.** A new child of a TRUC parent that already has one is checked as a replacement of the sitting child, under rules 3 (absolute fee), 4 (the incremental relay fee on its own size) and 6 (the feerate diagram) [S: Core `validation.cpp`, `m_sibling_eviction`; `doc/policy/mempool-replacements.md`]. It is considered only when the child is submitted alone, not inside a package [S: Core `validation.cpp`, "This only occurs in single transaction package settings"].
- **Package RBF.** One parent with one child, whose parent has no ancestor in the mempool, may replace conflicting clusters of size 2 or less [S: Core `doc/policy/packages.md`]. A transaction submitted alone must meet rules 3, 4 and 6 by itself; its child's fees do not count [S: BIP 431].
- **Defaults.** The incremental relay fee is 0.1 sat/vB from 29.1 (1 sat/vB on 28.x and 29.0) [S: 29.1 release notes; the earlier 1 sat/vB is hand-off `2026-11-12-tree-fees.md` F1]. Mempool entries expire after 336 hours [S: Core `kernel/mempool_options.h`].

**The bound.** Let a pinner's child of V_a ≤ 1,000 vB pay F_a. The pin holds only while the package rate (f_p + F_a) / (V_p + V_a) stays below the rate r that miners take. So:

- F_a is below r × (V_p + 1,000) − f_p.
- A child of V_h vB evicts the pin and confirms when it pays at least max(F_a + incremental × V_h, r × (V_p + V_h) − f_p) and passes rule 6.
- The pinner pays nothing unless its package is mined, and once it is mined the pin is over.

BIP 431 gives the same reason for its 1,000-vB cap: it "reduces the upper bound of the additional fees by a factor of 100" [S].

With a 111-vB child (one P2TR key-path input, one P2TR output) [R], the worst pin and the fee needed to beat it are:

| Parent | At 2 sat/vB | 5 | 10 | 20 | Fee to confirm at 10 sat/vB with no pin |
|---|---|---|---|---|---|
| Leaf kickoff, 124 vB | 2,234 / 2,345 | 5,606 / 5,717 | 11,226 / 11,337 | 22,466 / 22,577 | 2,337 |
| Two-output kickoff or leaf transaction, 167 vB | 2,316 / 2,427 | 5,817 / 5,928 | 11,652 / 11,763 | 23,322 / 23,433 | 2,763 |
| Four-output root kickoff, 253 vB | 2,479 / 2,590 | 6,238 / 6,349 | 12,503 / 12,614 | 25,033 / 25,144 | 3,614 |
| 16-member distribution transaction, 769 vB | 3,460 / 3,571 | 8,767 / 8,878 | 17,612 / 17,723 | 35,302 / 35,413 | 8,723 |

Each cell gives the largest pin in sat, then the smallest evicting child's fee (incremental relay 1 sat/vB). Parents pay 0.1 sat/vB. [R]

**The coinless member.** The 65-byte anchor-only child pays 240 sat. A pin of **234 sat** already defeats it (`spec/exit.md` 5.5, vector X8 [C]; recomputed here [R]). Sibling eviction does not help a member that has no coin to add.

### 1.3 Who can pin, and what each pin is worth

| Moment | Step | Who can pin | What the attacker gains | What the member loses |
|---|---|---|---|---|
| Before E, member leaving alone | Each tree step (P2A) | Anyone | The host: an incoming payment whose claim misses its date. Others: nothing | That payment, capped at `UNPROTECTED_MAX` (1% of the channel, at most 10,000 sat; `exit.md` 7.6 [C]); otherwise time |
| Before E, host's forced exit (H6) | Each tree step | Anyone | Nothing: the host evicts with its own coins (H7) | Nothing, if the host pays |
| From E, payouts | A payout's P2A; any member's own output on a shared payout | Anyone (P2A); a co-member, perhaps the host's sock-puppet (own output) | Nothing: a stalled payout stays valid, and the host has no path alone (`exit.md` 5.5) | Time |
| From E, conflicting spends | The next tree transaction, put in a mempool before E with a pinning child, against the payout of the same output | Anyone holding the tree | The host might get its latest commitment confirmed first. That pays the member its **balance**, not its capacity: the host saves capacity − balance | The surplus above the balance; never the balance |
| From E, the leaf transaction (its input has no payout: open point 3, closed by the owner on 2026-12-03) | Its P2A | Anyone | Nothing | Time: the balance waits until the pin's package is mined or expires |
| After a revoked host commitment | The penalty | No anchor, so nobody (CH-17) | — | — |

So the threat to a coinless member's **owed balance** is limited to two cases: a payment claim before E (capped), and a watcher that fails to run (O-1). Pinning at or after E costs time and possibly the surplus, but never the balance. This holds because no path gives the host anything alone except the spare liquidity's 144-block delay, and every end pays the member at least its balance (`exit.md` 3.1, 5.8 [C]).

**Correction found while checking.** `docs/THREAT-MODEL.md` section 3 and this job's brief cite "`spec/exit.md` 6.5" for pinning. In draft 4 that section is "Pause and the planner"; pinning is **5.5**. This branch corrects the threat model's reference.

## 2. What the designer says

Read first-hand (section 11):

- "The LSP is thus obligated to publish *and pay for* the unilateral exit of the client" (topic 1242 post 1, "Inversion of Timeout Default"). Context: a client that drained its channel and then disappeared. The duty is enforced economically: the timeout transaction "distributes the funds among the clients, without any funds going to the LSP", so "the LSP always has something to lose at the timeout".
- "the burden of unilateral close is placed on LSPs", because "the LSP likely has access to more Bitcoin liquidity than the client has" (1242/1, "Digression: The LSP vs Client Difference").
- At the timeout, "As the clients have unilateral control of the outputs, they can trivially fee-bump this alternate timeout transaction to any level" (topic 1143 post 26). At the end date the designer lets **the client pay from its own output**.
- "Incentivizing LSP-pays-mining-fee" (1143/16) opens with "clients may not have onchain UTXOs with which to pay for unilateral exit". Its tool is again an incentive, not a fee output. A 0-fee version-3 state transaction "has a P2A output for feebumping". If the LSP will not pay for it, clients publish a "burn" transaction, so "the LSP has incentive to always publish --- and pay for confirmation of --- the correct latest state".
- On a member with a large balance and a hostile LSP, "the simple solution is for `B` to move some funds onchain and reserve it for paying for unilateral close fees", offered as optional "deposit insurance" (1242/1, "Old State Poisoning").
- The designer's own weakness statement: "if the client has no external UTXO at all, and the kickoff transaction is 0-fee with a P2A output ... the client has no practical way to force the LSP to begin the exit". The inversion of the timeout default "removes this weakness" (1242/1).
- The four posts do not use the word "pinning". This note found no designer position on it.

**Reading.** The designer's "host pays" means the host **acts and pays from its own coins**, forced to by what it loses at the timeout. It does not mean pre-funded fee outputs. At the timeout the member pays from what it is paid. Gazpacho's design 2 already has this shape: H6, H7 and H19 before E, payouts at E. What the designer leaves open is a coinless member that cannot act, such as a locked wallet or a sleeping phone, facing a pinner.

## 3. The options

### A. A host-funded fee reserve output in the tree

**Mechanism.** On every tree transaction, an output that only the member can spend (a member fee key) carries V_res sat, funded by the host from the funding. Without the keyless anchor, nobody else can attach a child. With it, the member's reserve child must evict a P2A pin by sibling eviction.

**Cost.** The reserve must cover the bound of 1.2 on every step of every member's path:
- Kickoffs are shared, so each needs one reserve output per member below it, or one output with a script leaf per member. A co-member could spend that one, and keep the value or pin with it.
- The deepest path of T1's 16-member tree is 253 + 167 + 167 + 124 + 167 vB. Per member it needs **12,216 / 29,850 / 59,240 / 118,020 sat** against the worst pin at 2 / 5 / 10 / 20 sat/vB, and 2,776 / 7,075 / 14,240 / 28,570 sat without pins [R]. Against a 100,000-sat channel this is too much at any useful rate.
- Every output adds 43 vB to its transaction.

**Trust.** Against pins by others, none: only the member's key spends it. A shared reserve output trusts every co-member, who could take it.

**Verdict.** Not for tree transactions. A reduced form survives as recommendation 7.1(b): fee headroom inside a payout's own amounts, where it costs no extra output.

### B. A host-keyed speed-up anchor (as P9 for fundings)

**Mechanism.** A small P2TR output that only the host can spend, as owner decision 17c plans for the funding (`safety-rule.md` H16; `ux/decisions.md` 17c) [C].

**Effect.**
- With the P2A kept, nothing changes: the host can already bump through the P2A, and anyone can still pin it.
- Without the P2A, only the host can add a fee. That removes third-party pins, but it also takes away the coinless member's only keyless lever and the locked watcher's anchor-only child. The member's exit before E would then depend on the host entirely.

**Trust.** Full trust in the host to bump. The host is the very party a member leaving alone may be fleeing (`host_fault`).

**Verdict.** Not for tree transactions or payouts. P9's own reason, that a keyless P2A on a version-2 funding is pinnable, does not carry over. The funding is the host's own transaction, and the host is the party that needs it confirmed.

### C. The member's capacity pays part of the fee, fixed at signing

**Mechanism.** Each payout, or a member output on the path, carries a fee taken from the member's capacity at signing.

**Conflicts.**
- Row 144 (the host pays).
- `safety-rule.md` C8 and `exit.md` 5.9: every payout pays at least the capacity, and no fee reduces any member output.
- Open point 4, closed by the payout reserve P(r).

**Effect.** A fixed fee is right only by chance: it overpays in calm times and underpays in spikes. Nor does it stop a pin. A transaction that already pays a high fee is still pinned by a child that is low in rate but large in absolute fee.

**Trust.** None in others; the member pays.

**Verdict.** Rejected. Its useful, variable form already exists: a child on the member's own payout output (`exit.md` 5.3), at exit time, chosen by the member.

### D. A replacement ladder of pre-signed fee levels

**Mechanism.** Each transaction is signed k times at rising fees. Each copy (rung) replaces the one below: it must pay at least the lower rung's fee plus the incremental relay fee times its size, at a higher rate (rules 3, 4, 6). A watcher needs no key and no coin; it broadcasts the next rung.

**D1, on tree transactions: infeasible.**
- A taproot signature commits to the outpoints it spends, `sha_prevouts` or, under `ANYONECANPAY`, its own `outpoint` [S: BIP 341]. So every rung of a parent needs its own signed copy of every transaction below it.
- A path of n steps with k rungs needs about kⁿ signed transactions. With 6 rungs on a 6-step path that is 46,656, and every channel update would re-sign commitments for each rung of the leaf transaction.
- The design already says "Not in 1.0.0" (`exit.md` 5.9).

**D2, on payouts and the distribution transaction: feasible.**
- Nothing pre-signed spends a payout's outputs. The member's sweep is signed later. So rungs multiply only the payout signatures, k times.
- **Where the fee comes from.**
  - A **tree payout or the distribution transaction** spends an output that already holds the spare liquidity and the unpublished fees of the whole subtree. In T1 at 16 members the distribution transaction's surplus above the capacities exceeds 1,600,000 sat (`exit.md` 5.9) [C]. High rungs there cost the host no new capital: their fee comes out of a surplus the host has already forfeited at E.
  - A **channel payout** spends the channel output. That output holds only the capacity plus P(r), so the top rung's fee must be added there by the host as headroom: P(r) grows from one fee to the top rung's fee. In normal closes the headroom sits on the host's side of the channel and comes back to it (`exit.md` 5.9, writer rule 4) [C].
- **Unused headroom goes to the member.** Every rung pays the host nothing (C8). Rung i pays the member capacity + (top fee − fee_i).
- **No keyless anchor on the rungs.** Without one, a single-member channel payout has **no output anyone but the member can spend**, so it cannot be pinned by a child. Its only conflicting spends are commitments. The latest ones pay the member at least its balance; a revoked one is answered by the penalty (O-1). A shared payout can still get a child from a co-member's own output. A rung must then out-pay that child (rule 3), so the top rungs of shared payouts should sit well above the channel's. The subtree's surplus pays for them.
- **Signing cost.** Each payout is signed k times in the creation round (MuSig2, every signer of the output). A member stores k copies of each payout on its payout path in its journal and bundle.

Ladder fees for rungs at 0.1 (rung 0, today's payout), 1, 2, 5, 10 and 20 sat/vB, each at least the rung below plus 1 sat/vB × size [R]:

| Payout | Rung fees (sat) | Headroom above rung 0 |
|---|---|---|
| One-member channel payout, 125 vB | 13, 138, 263, 625, 1,250, 2,500 | 2,487 (host-funded, on the host's side of the channel) |
| Two-member tree payout, 167 vB | 17, 184, 351, 835, 1,670, 3,340 | 3,323 (from the subtree's surplus) |
| Four-member tree payout, 253 vB | 26, 279, 532, 1,265, 2,530, 5,060 | 5,034 (from the surplus) |
| 16-member distribution transaction, 769 vB | 77, 846, 1,615, 3,845, 7,690, 15,380 | 15,303 (from the surplus) |

Dropping the 240-sat anchor from every payout gives back 240 sat of each P(r).

**Trust.** None. The rungs are fully signed and pay only members. Anyone can broadcast them, and a copy in anyone's hands is harmless.

**Verdict.** **Recommended for payouts** (7.1 b).

### E. TRUC one parent, one child, with the host's child

**Mechanism.** The host publishes the member's path and pays every step with a child of its own coins, spending the P2A plus a host coin. Under a pin it evicts the sitting child by sibling eviction, with the fee of 1.2's table. This is H6 (forced exit, "paying from its wallet") and H7 (a coin per concurrent TRUC child) [C].

**Effect.** Every pin is bounded by 1.2, and the host has coins, so the host always wins at a cost it can plan for. H7's coin sizes should be computed from the worst-pin column, not from the confirming fee (7.2).

**Trust.** For the member's money, none:
- If the host does not pay before E, the member is paid at E by the payouts. The host loses capacity − balance and its spare liquidity under that member, the designer's incentive.
- For timing, the member trusts the host only if it wants out **before** E without coins. That is the designer's acknowledged weakness, covered by the inversion.

**Verdict.** **Recommended as the primary path before E** (7.1 a). It is the designer's model.

### F. A tower or third party pays the CPFP, reimbursed by an output

**Mechanism.** A pre-signed transaction carries an output keyed to a named tower. The tower spends it in its child, paying the fee and keeping the rest. BOLT 13's draft lists this "on-chain bounty" and notes that it allows "fee-bumping via CPFP by including an output dedicated to the tower" [S]. lnd's towers have no such output: the justice fee rate is fixed by the client when the blob is made ("The default value is 10 sat/byte"), and reward towers are not yet released [S: lnd `docs/watchtower.md`].

**Problems.**
- The tower must be named when the factory is signed, since the output is in the signed bytes. Owner decision 16h puts third-party towers (D1) after 1.2.0.
- The output pays whether or not the tower helped.
- The tower's key can spend the output early, as a low-rate pin of its own, and keep the value.
- A keyless "reward" output would be taken by anyone, a miner first.

**Trust.** The member trusts the tower not to pin or skim, up to the reward. It is a smaller version of A's shared-reserve problem.

**Verdict.** Not recommended. D2 lets a tower without keys or rewards confirm a payout by broadcasting rungs (section 6), and penalties already work that way (CH-17).

### Also present, and kept

- **G. A child on the member's own payout output** (`exit.md` 5.3). This is the designer's "trivially fee-bump". It needs an unlocked wallet. It evicts any bounded pin with value the member owns, and it can carry a rung in a 1P1C package RBF against a conflicting tree transaction and its child (cluster size 2). It costs the member only what it chooses to spend of its surplus.
- **H. An optional member fee coin.** This is the designer's "deposit insurance" and `exit.md` 5.6's ladder of children, offered on `exit_needs_fee_coin` (open point 9). It stays optional, as owner decision 6 requires (no reserve required in 1.0.0).

## 4. The trust each option implies

| Option | Who pays | Who can pin it | Whom the member trusts | Works locked, without coins |
|---|---|---|---|---|
| A, member-keyed reserve per step | Host, up front | Nobody else (only via a kept P2A) | Nobody; co-members if the output is shared | Only if the watcher holds the fee key |
| B, host-keyed anchor only | Host, at exit | Nobody else | The host, fully | No |
| C, fixed fee from the capacity | Member, at signing | Anyone, if a P2A is kept | Nobody | Only if the fee happens to suffice |
| D1, ladder on tree transactions | Host, up front | — | Nobody | — (infeasible) |
| D2, ladder on payouts | Host: from the subtree's forfeited surplus, plus the channel's headroom | Single-member payout: nobody. Shared: a co-member's own output | Nobody | **Yes**, up to the top rung |
| E, host's child | Host, at exit | Anyone, but the host out-pays any bounded pin | The host for timing only; the payouts at E for money | Yes, for a forced exit; it is the host's act |
| F, tower reward output | Host or member, up front | The tower | The tower, up to the reward | Yes, if the tower acts |
| G, own-output child | Member, from its payout | — (it evicts) | Nobody | No: needs the key |
| H, member fee coin | Member, its own coin | — (it evicts) | Nobody | Only with a pre-signed child ladder (5.6) |

## 5. Interplay with design 2's payout at E

- **The host's deadline carries the fees.** H6 has the host force a silent member out before E, paying every step. A pin before E costs the host at most the table of 1.2 per step, because sibling eviction lets it out-pay. If it fails, the member is paid by the payouts and the host loses the surplus. Pinning therefore cannot shift the end date's cost onto the member.
- **At E, the cost moves to the member's side only as an option.** The payouts confirm through:
  - the ladder (D2), which is host-funded and works locked;
  - the member's own output (G), when unlocked;
  - the subtree's surplus, through high rungs on shared payouts.
  The member pays from its own value only if it chooses to buy speed above the top rung.
- **The conflicting tree transaction.** Any holder of the tree can put the next tree transaction (nSequence 1, valid once its parent is confirmed) in mempools before E with a pinning child. From E the payout of that output must replace both: fee at least f_tree + F_pin + incremental × V_payout (rules 3 and 4). That is package RBF on a cluster of size 2, or a single high rung. Shared payouts' rungs are paid from the surplus, so the top rung should reach the worst pin on a 167-vB tree transaction at the design rate, for example 11,652 sat at 10 sat/vB (an OPTIONS decision, section 10).
- **The leaf transaction has no payout on its input** (owner, 2026-12-03, open point 3). Anyone can pin it through its P2A. Its input can be spent only by the leaf transaction itself, with all signers, so the pin costs the member time, not money. Once the leaf transaction confirms, the channel payout's ladder cannot be pinned (D2). Revisiting open point 3 would not cure this: the leaf transaction is valid before E, so a pin placed before E would conflict with a new payout exactly as above.
- **The host's commitment against the channel payout** (`exit.md` 6.4) is a fee auction over capacity − balance. Either outcome pays the member at least its balance (6.3 step 5). The ladder adds host-funded rungs to the member's side of that auction.
- **What the member is owed** is its balance on the latest commitment. The payouts pay at least its capacity, which is at least that balance (CH-14). The tests assert both, exactly.

## 6. Interplay with the watchtower and the locked watcher

- **Owner decision 16h** puts every tower variant after 1.2.0 and keeps the built-in locked watcher in 1.0.0. Its item 6 asks for "P2A anchors on everything a tower might publish, even at 0.1 sat/vB" [C].
- **With D2, a watcher or a passive tower (D1, D2) confirms payouts without any key or coin** by broadcasting rungs. Penalties already work this way (CH-5, CH-17).
  - A keyless anchor would add nothing it could use beyond the 240-sat anchor-only child.
  - It would give any third party a child slot that every later rung must out-pay.
  - **Dropping the P2A from payouts departs from item 6 and from #508** (section 10, X1's sibling).
- **What a tower stores grows with k.** Rungs are fully signed transactions paying only members, so a stolen copy can only publish them, which is safe from E on (invariant T, `storage-encryption.md` 8.7.5). The bundle grows by k − 1 copies per payout on the path.
- **The watch interval (O-1) is unchanged.** A penalty's fee comes from what it sweeps, so a coinless member's tower needs no fee source. Neither fee approach in the watchtower research (job rlsp) is needed here: a CPFP output the client planned in advance, or an anchor. Replacement covers both payouts and penalties.
- **Tree transactions keep their P2A** (item 6 holds there). A locked watcher still sends the anchor-only child on tree steps, and pins there cost time only from E, and before E the capped payment.

## 7. Recommendation

### 7.1 For 1.0.0

a. **The host pays the exit before E** (E, as H6 and H7 already say). New: H7's fee coins are sized to the worst-pin column of 1.2 at the host's chosen design rate, summed over each path it may have to force, one coin per concurrent child. The forced exit's tests are those of section 8.

b. **Payout ladders** (D2) on every payout and the distribution transaction, **with no keyless anchor**:
   - The rungs are a term: rung 0 at the tree rate, then by default 1, 2, 5, 10 and 20 sat/vB on channel payouts. Shared payouts go higher, at least to the rate whose fee covers the worst pin on the tree transaction they conflict with (5).
   - The host funds the channel payout's top rung as headroom on its side of the channel, replacing P(r). Shared rungs come from the subtree's surplus.
   - Every rung pays every member at least what C8 requires today, pays the host nothing, and pays any unused headroom to the member.

c. **Tree transactions unchanged**: P2A anchor, anchor-only child, own-output child on payouts.

d. **Before E, a coinless member leaving alone is still exposed to pins.** The payment cap `UNPROTECTED_MAX` bounds what this can cost, and the optional fee coin (H) covers it fully. This stays a stated gap: `THREAT-MODEL.md` section 3, with its reference corrected to 5.5.

e. **Not adopted**: per-member reserve outputs (A), a host-only anchor (B), a member-funded fixed fee (C), ladders on tree transactions (D1), tower reward outputs (F).

### 7.2 Why

- It is the designer's model, made robust: the host pays by acting before E, and loses if it does not.
- It closes the one case the designer leaves open, a coinless member that cannot act (locked, asleep), for everything from E. The ladder needs neither a key nor a coin, and nobody can attach a child to a single-member payout.
- It is cheap:
  - The shared rungs spend surplus the host has already forfeited.
  - The channel's headroom (2,487 sat in T1 at a 20-sat/vB top rung) comes back to the host in every normal close.
  - Option A would lock 59,240 sat per member at 10 sat/vB.
- It removes a third-party pin surface (the payout P2A) instead of adding a new key.

### 7.3 What would change this

- **Better relay.** Package relay for larger clusters, or a lower TRUC child limit, would shrink the bound of 1.2. A change to sibling eviction would also change it.
- **A covenant or `SIGHASH_ANYPREVOUT`.** Either would make ladders on tree transactions possible (D1) and remove the pre-E gap.
- **The owner's final answer on row 144, on 16h item 6, or on open point 3.**
- **Signet measurements** showing the k-fold payout signing too slow for the creation round.

## 8. Tests that prove it

Each test asserts outcomes: amounts, txids, who spends what. A test passes only on exact values computed from the signed transactions. Regtest tests need `GZ_BITCOIN_BIN` (Bitcoin Core 29.1 or later, plus one run against a 28.x node for the 1-sat/vB incremental rule).

**The market.** A miner node with `-blockmintxfee` set to the market rate r stands in for the market, so a package below r is not mined.

**The attacker** is a separate wallet with coins. Its child is built by the test: 1,000 vB at the largest fee that keeps the package below r, the "worst pin" of 1.2. The member's wallet holds **no coins** in every test unless one says otherwise.

| # | Name | Set-up | Asserts |
|---|---|---|---|
| F1 | `fees_forced_exit_pinned` | Before E, the host forces a silent member out (H6) at r = 10 sat/vB. The attacker pins each tree step as it enters the mempool | Every step confirms by `host_force_by`'s schedule. The confirmed child of each step spends the host's coin, and its fee is at least the evicting fee of 1.2 for that parent. The member's commitment output pays exactly its balance to its script. **No confirmed transaction has an input of the member's wallet.** Sum of host fees = sum of its children's fees |
| F2 | `fees_payout_ladder_locked` | At E, the funding unspent, host gone, member wallet locked, r = 5 | The watcher confirms the distribution transaction's rung whose rate is the lowest ≥ r. Its txid equals the rung signed in the creation round. Every member's output = its signed amount for that rung, which is ≥ its channel output (C8). No host output. No member key used |
| F3 | `fees_channel_payout_unpinnable` | Leaf transaction confirmed at E, member locked. The attacker tries to attach any child to the channel payout | The payout has no output but the member's, so the attacker can build no valid child (it cannot sign for that output). The rung confirms. The member gets exactly capacity + headroom − fee_i |
| F4 | `fees_tree_payout_vs_pinned_tree_tx` | Before E, the attacker puts the next tree transaction plus its worst-pin child in the mempool (r = 10). At E the watcher sends rungs | The first rung whose fee ≥ f_tree + F_pin + incremental × V replaces both: the pinning child and the tree transaction are gone, the rung confirms. Every member under the payout gets its signed amount for that rung, ≥ its channel output |
| F5 | `fees_shared_payout_sockpuppet` | A co-member (the host's sock-puppet) pins a shared payout with a 1,000-vB child on its own output | Locked: the next sufficient rung replaces payout and child, and every member's amount = its rung amount. Unlocked, rungs withheld: the member's own-output child evicts it, and the member ends with exactly its payout amount − its own child fee, the fee ≤ 1.2's evicting fee |
| F6 | `fees_leaf_tx_pinned_delay_not_loss` | At E the attacker pins the leaf transaction (worst pin at r) | While pinned: the channel output is unspent, and no transaction that pays the host from it, or pays the member less than its balance, is accepted. After the miner lowers `-blockmintxfee` below the pin's package rate: the leaf transaction confirms, the channel payout rung confirms, and the member gets exactly its rung amount. The spare-liquidity output is spent only by its payout or by the host's 144-block path |
| F7 | `fees_host_commitment_auction` | At E the host's latest commitment is in the mempool against the channel payout | Whichever confirms, the member's output pays ≥ its balance, and exactly the signed value of that transaction |
| F8 | `fees_anchor_only_child_loses_to_pin` (the gap, stated) | Before E, a coinless member leaves alone. Pin of 234 sat on its first step | The anchor-only child is refused (insufficient fee). `exit_step_held_back` is raised. With a fee coin of the 1.2 size the member's wallet child evicts the pin. Incoming payments without a coin stay within the cap of `exit.md` 7.6 (`UNPROTECTED_MAX`) |
| F9 | `fees_penalty_tower_keyless` | Revoked host commitment, member locked, a tower holding only the penalty file | The tower confirms a penalty rung. The member gets exactly the channel total − that rung's fee. The tower's data holds no private key (scan as storage test 12) |
| C1 | `check_payout_ladder_refusals` (unit, the signing check) | Proposals with one defect each | Refused: a rung paying a member below C8's bound, a rung with a host output, a rung with a keyless anchor, a missing rung, rungs not strictly increasing in fee and rate or closer than the incremental fee × size, a channel output below capacity + top-rung fee, a rung with a different lock time or nSequence. Accepted: the T1 vector |
| X15 | Vectors | `tools/spec-vectors.py` | The bound of 1.2 (the table), the ladder fees of D2, and H7's coin sizes, each asserted |

Each new code path gets its mutants listed when it is written, and F1 to F9 run under valgrind as the touched tests.

## 9. Changes this would need, when adopted (no code here)

- `spec/exit.md`:
  - 3.1 and 3.3: payouts as ladders, no P2A on payouts.
  - 5.1: the beneficiary table gains "the host's surplus" for payouts.
  - 5.2 and 5.3: the anchor-only child on tree steps only.
  - 5.5: the bound of 1.2 replaces the 234-sat-only statement.
  - 5.9: P(r) becomes the top rung's fee.
  - 6.4: the watcher sends rungs.
  - H7: sized to the worst pin.
  - 11: tests F1 to F9.
- `spec/safety-rule.md` C8: the ladder checks of C1 above.
- `spec/terms.md`: a new term for the rung rates. `spec/messages.md`: the rung signatures in the creation tier.
- `docs/THREAT-MODEL.md` section 3: the pre-E gap stated with the bound.
- A hand-off to upstream (#508): payouts at k rungs without P2A, and a caller's rung list.

## 10. Decisions

- `[DEVIATION] No keyless anchor on payouts — owner decision 16h item 6 asks for P2A on everything a tower might publish; upstream #508's payouts carry one; the designer's 1143/16 state transaction has one — options: keep P2A on payouts; drop it and use ladders; keep it only on shared payouts — choice: drop it on every payout, because with ladders a tower needs no anchor, a single-member payout then has no third-party child slot, and each rung would otherwise have to out-pay any stranger's child; tree transactions keep theirs — revisit if the owner reaffirms 16h item 6 for payouts, or relay rules make P2A pins cheaper to beat.`
- `[OPTIONS] Who funds the end-date fee — row 144: the host pays; designer: the LSP pays before the timeout, the client may bump its own output at it — options: A reserve outputs, B host-keyed anchor, C member's fixed fee, D1/D2 ladders, E host's child, F tower reward — choice: E before E, D2 from E, G and H as the member's own options — revisit on the owner's final answer to row 144.`
- `[OPTIONS] Rung rates — no source; Core's replacement rules set only the spacing — options: few rungs (signing cost) or many (finer fees); channel top at 20 or 50 sat/vB — choice: channel rungs 0.1, 1, 2, 5, 10, 20; shared payouts higher, to the worst pin on their conflicting tree transaction at 10 sat/vB, paid from the surplus — revisit after signet measurement of the creation round's signing time and the T1 surplus check.`
- `[DEVIATION] Unused ladder headroom goes to the member — the designer's timeout transaction gives the LSP nothing; C8 forbids host outputs on payouts — options: to the member, or to fees on every rung — choice: to the member, as the cheaper and C8-compatible one — revisit if the owner prefers burning it to fees.`
- `[UNCLEAR] Pinning at E costs time, not money, at the leaf transaction — designer silent on pinning; open point 3 closed (no payout on the leaf kickoff's output) — options: accept the delay; ladder the leaf transaction (k-fold commitment signing); add that payout back — choice: accept the delay and test that no loss follows (F6), because a payout there would conflict with a pinned leaf transaction placed before E anyway — revisit if signet shows long-lived pins.`
- `[CRITICAL] The coinless member before E — the designer acknowledges that a client with no UTXO cannot force an exit while the LSP refuses service, and relies on the timeout inversion — options: per-member reserves (A), the payment cap, an optional fee coin — choice: keep the cap and the optional coin; A is too costly (59,240 sat per member at 10 sat/vB in T1's 16-member tree) — revisit if covenants or ANYPREVOUT allow tree ladders, or the owner raises the cap.`
- `[UNCLEAR] Stale reference — THREAT-MODEL.md section 3 cited exit.md 6.5 for pinning; it is 5.5 in draft 4 — options: fix the reference, or leave it — choice: fixed on this branch — revisit never.`

## 11. Sources read for this note

| Source | What it settled |
|---|---|
| https://delvingbitcoin.org/raw/1143/1, /1143/16, /1143/26, /1242/1 | The designer's positions (section 2) |
| https://github.com/bitcoin/bips/blob/master/bip-0431.mediawiki | TRUC limits, the 1,000-vB child, no carve-out, child's fees not counted alone |
| https://github.com/bitcoin/bips/blob/master/bip-0341.mediawiki | A signature commits to the outpoints (D1) |
| https://github.com/bitcoin/bitcoin/blob/master/doc/policy/mempool-replacements.md | Rules 3 to 6, incremental relay fee |
| https://github.com/bitcoin/bitcoin/blob/master/doc/policy/packages.md | 1P1C package RBF, clusters of size 2 |
| Bitcoin Core `src/policy/truc_policy.h`, `truc_policy.cpp`, `src/validation.cpp`, `src/script/script.cpp`, `src/policy/policy.cpp`, `src/kernel/mempool_options.h` (master, 2026-12-07) | TRUC constants, sibling eviction as a replacement and only for a single transaction, the P2A script and empty witness, mempool expiry |
| https://bitcoincore.org/en/releases/28.0/, /29.0/, /29.1/ | P2A, TRUC and package relay from 28.0; ephemeral dust 29.0; 0.1 sat/vB defaults from 29.1 |
| https://github.com/lightningnetwork/lnd/blob/master/docs/watchtower.md | Justice fee fixed by the client, 10 sat/byte default; reward towers not released |
| https://github.com/sr-gi/bolt13/blob/master/13-watchtowers.md | On-chain bounty output, CPFP through it |
| `spec/exit.md` draft 4, `spec/safety-rule.md`, `docs/ux/decisions.md` 6, 16h, 17c, `docs/THREAT-MODEL.md`, `tools/spec-vectors.py` X8 | The design as it stands |
| Research notes of jobs rlsp and rark (build server) | Context only: their watchtower fee caveat (W6, W11) was re-read at its sources above; the Ark notes say nothing on exit fees beyond "slow and expensive" exits |
