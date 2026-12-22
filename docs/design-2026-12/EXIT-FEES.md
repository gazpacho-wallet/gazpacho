# Exit and payout fees for a member with no on-chain coins

Design note, **draft 2**, 2026-12-07. Not reviewed. No code. Marks: [V] verified first-hand, [U] unverified, [I] inference or arithmetic done here, [P] proposed (as `README.md` of this folder).

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** The decision this note rests on is row 144: **the host pays**, as the designer intends. It also agrees with the decisions merged in #145: P1, P2, CH-14, CH-17, CH-24, CH-25 and `spec/watchtower.md`.

**In one paragraph.** A pre-signed transaction fixes its fee when it is signed. A keyless pay-to-anchor (P2A) output lets anyone add a fee later. It also lets anyone spend the anchor first with a child of low rate and high absolute fee ("pinning"). A member with no coins cannot outbid that child.

- **When pinning works.** A pin stops only a parent whose **own** rate is below what miners take. A parent that pays the market rate by itself is mined without its child.
- **Two consequences.** The designer's own remedy, "a fee for the kickoff transaction that is reasonable for most times" (1242/1), defeats every pin below that rate. And under TRUC, a pin of a parent that does need a bump is bounded at about r × (V + 1,000) sat.
- **What this note recommends.** The host pays every exit before the end height E by publishing and bumping with its own coins: H6 and H7, H7 sized to the worst pin. From E, the payouts keep their P2A (P2), and an unlocked member bumps from its own output.
- **The one real choice, left to the owner:** the rate R that the host pre-pays on the tree, the payouts and its own commitments.
  - At R = 0.1 sat/vB (today's rule), a locked, coinless member can be stalled from E until blocks clear down to about the minimum relay rate. A pinner chooses the timing.
  - At a higher R, the stall lasts only while the market stays above R, whatever a pinner does. It costs the host R × the vbytes it publishes, and up to R × 6,913 vB of tree fees held in a 16-member funding.
- **Not proposed: a ladder of pre-signed fee levels on payouts.** Draft 1 proposed one. It conflicts with owner decision 3 ("No multiple presigned fee rates"). It would need CH-17's relative locks. The host's commitment would defeat it. And its shared rungs would be paid from the members' surplus.

---

## 1. The threat

### 1.1 What is pre-signed, and with what fee

Under design 2 (`spec/exit.md` 3.1, 5.1, 5.9, P2, CH-2, CH-17, CH-25) [V]:

| Transaction | Fee fixed at signing | How a fee is added later |
|---|---|---|
| Tree transactions: version 3, nSequence 1, lock time 0 | The tree rate (term 32, default 0.1 sat/vB), paid by the host from the funding (5.9) | A child on the keyless 240-sat P2A (P2) |
| Payouts and the distribution transaction: version 3, lock time E, nSequence 1 | The tree rate. On the channel output the host funds it as P(r) above the capacity (5.9, CH-14) | A child on the P2A (P2), or on the member's own output (5.3) |
| The host's commitment, co-signed by the member (H19), nSequence 1 (B-8 of `THREAT-MODEL-2.md`) | Not specified yet (`channel.md`). Its anchor is paid from the host's balance | A child on its P2A (P2) |
| The member's own commitment | Not specified yet | A member-keyed anchor with a pre-signed child; a P2A as fallback (CH-2) |
| The member's HTLC transactions | One per payment output, txid fixed (CH-24) | A 330-sat anchor **keyed to the broadcaster**, funded by the host, with a pre-signed anchor-only child, about 1 sat/vB for a coinless member (CH-25) |
| Penalties | From the swept value, a pre-signed ladder of replacements, rung k of n locked by BIP 68 for ⌊k·L/(n−1)⌋ blocks, no anchor (CH-17, P1, P2) | Replacement only; live re-signing or an own-output child when unlocked (P1) |

### 1.2 When a pin works, and its bound

Facts read at the source [V]:

- **P2A.** The output is the four bytes `51 02 4e 73`. It is spent with an empty witness, since Core refuses a non-empty one as witness stuffing (Core `script.cpp` `IsPayToAnchor`, `policy.cpp`). Spending it is standard from 28.0.
- **TRUC limits** (BIP 431 rules 3 and 5; Core `truc_policy.h`). An unconfirmed TRUC transaction has at most one unconfirmed ancestor and one unconfirmed descendant. A child is at most 1,000 vB, and any TRUC transaction at most 10,000 vB. TRUC gets no CPFP carve-out.
- **Sibling eviction** is checked as a replacement of the sitting child under rules 3, 4 and 6, and only for a child submitted alone (Core `validation.cpp`).
- **Package RBF.** A one-parent, one-child package whose parent has no ancestor in the mempool may replace clusters of size 2 or less (`doc/policy/packages.md`). A transaction submitted alone meets rules 3, 4 and 6 by itself; its child's fees do not count (BIP 431).
- **Defaults.** Minimum relay and incremental relay rates are 0.1 sat/vB from 29.1 (29.1 release notes); they were 1 sat/vB on 28.x and 29.0 (hand-off `2026-11-12-tree-fees.md` F1). Mempool entries expire after 336 hours.
- **Mining and eviction in 29.1** (`src/node/miner.cpp`, `src/txmempool.h` at v29.1):
  - Blocks are assembled by **ancestor score**. A transaction whose inputs are all confirmed is scored by its own rate.
  - The mempool evicts by **max(own rate, rate with descendants)**.
  - So a parent whose own rate is at least the market rate is mined, and kept, **without** its low-rate child. A child can delay only a parent that needs it. (For cluster mempool, Core 31, this is [I]; test F2 checks it on the node we ship against.)

**Correction of draft 1** (review B, H1). Draft 1 said a transaction "that already pays a high fee is still pinned by a child that is low in rate but large in absolute fee". That is wrong. What is true is the following.

**The bound, for a parent that needs a bump.** Let the parent's own rate f_p / V_p be below the market rate r, and let a pinner's child of up to 1,000 vB pay F_a.

- The pin holds only while (f_p + F_a) / (V_p + V_a) < r, so F_a < r × (V_p + 1,000) − f_p.
- A child of V_h vB evicts the pin and confirms if it pays at least max(F_a + incremental × V_h, r × (V_p + V_h) − f_p) and passes rule 6.
- The pinner pays only if its package is mined, and then the pin is over.

At 0.1 sat/vB pre-signed, with V_h = 111 vB [I]:

| Parent | Worst pin / evicting child, at 2 sat/vB | 5 | 10 | 20 | No pin, at 10 |
|---|---|---|---|---|---|
| Leaf kickoff, 124 vB | 2,234 / 2,345 | 5,606 / 5,717 | 11,226 / 11,337 | 22,466 / 22,577 | 2,337 |
| Two-output kickoff or leaf transaction, 167 vB | 2,316 / 2,427 | 5,817 / 5,928 | 11,652 / 11,763 | 23,322 / 23,433 | 2,763 |
| Four-output root kickoff, 253 vB | 2,479 / 2,590 | 6,238 / 6,349 | 12,503 / 12,614 | 25,033 / 25,144 | 3,614 |
| 16-member distribution transaction, 769 vB | 3,460 / 3,571 | 8,767 / 8,878 | 17,612 / 17,723 | 35,302 / 35,413 | 8,723 |

Units: sat; incremental relay at 1 sat/vB.

**The coinless member.** A pin of 234 sat defeats the 240-sat anchor-only child (`exit.md` 5.5, X8; recomputed) [V][I].

**How long a pin can last.** It ends at the first block whose lowest included rate is at or below the pinned package's rate. The pinner chooses that rate, down to the relay minimum: 0.1 sat/vB on 29.1, 1 sat/vB on older nodes. If the parent's own rate is R, the pin is irrelevant while the market is at or below R.

### 1.3 Who can pin, and what each pin is worth

| Moment | What is pinned | By whom | Gain to the pinner | Cost to a coinless member |
|---|---|---|---|---|
| Before E, the member leaving alone | Each tree step's P2A | Anyone | The host: a payment whose claim misses its date | That payment. The member's own HTLC transaction has a **keyed** anchor (CH-25), so no third party can pin it. Its anchor-only child reaches about 1 sat/vB. Everything unenforceable stays within the one `UNPROTECTED_MAX` budget (CH-25 (iv)) |
| Before E, the host's forced exit (H6) | Each tree step | Anyone | Nothing: the host evicts with its own coins (H7) | Nothing |
| From E, a payout's P2A or a co-member's own output on a shared payout (also re-pinned after each rebroadcast) | The payout | Anyone; a co-member, perhaps the host's sock-puppet | Nothing directly | Time: until blocks clear to the pin's rate, or to the payout's own rate (1.2) |
| From E, a conflicting pre-signed spend in the mempool with a pinning child: the next tree transaction, or **the host's commitment** (B-28) | The payout of that output, which must replace the pair (rule 3) | Anyone holding the tree; for the commitment, the host | The host: if its commitment confirms, the member gets its **balance**, not its capacity, plus the spare's payout (B-28) | Time, then possibly the surplus (capacity − balance) and the spare. Never the balance |
| From E, the leaf transaction (its input has no payout: open point 3, closed by the owner 2026-12-03) | Its P2A | Anyone | Nothing | Time. If the market stays above the spare payout's rate for 144 blocks after the leaf transaction confirms, the host's delayed path takes the spare (**a bounded loss of the spare, never the balance**) |
| A revoked host commitment | The penalty | Nobody (no anchor; replacement with locked rungs, CH-17) | — | — |
| Replacement cycling (B-29) | A payout, or a claim | The host with an outside party | Delay | Time. The member's wallet or watcher rebroadcasts every block (6.4); a cycled-out payout returns once the conflict leaves |

**What this shows.** A coinless member's owed balance is at risk only in two places: a payment claim before E, within the budget, and a watcher that does not run (O-1). From E, what is at risk is time, plus the late-host penalty: the surplus and the spare (B-28). No path lets the host take a member's balance alone (`exit.md` 3.1, 5.8) [V].

## 2. What the designer says

Read first-hand [V]:

- **The host's duty.** "The LSP is thus obligated to publish *and pay for* the unilateral exit of the client" (1242/1, "Inversion of Timeout Default"). It is enforced by what the host loses at the timeout: "the LSP always has something to lose at the timeout".
- **Why the host.** "the burden of unilateral close is placed on LSPs"; "The LSP likely has access to more Bitcoin liquidity than the client has" (1242/1, "Digression").
- **The client may pay at the timeout.** "As the clients have unilateral control of the outputs, they can trivially fee-bump this alternate timeout transaction to any level" (1143/26).
- **Incentive, not fee outputs.** "Incentivizing LSP-pays-mining-fee" opens with "clients may not have onchain UTXOs with which to pay for unilateral exit". The state transaction is 0-fee with "a P2A output for feebumping"; the threat of the burn transaction makes the LSP "always publish --- and pay for confirmation of --- the correct latest state" (1143/16).
- **The designer's own fee remedy.** "This can be arranged by putting a fee for the kickoff transaction that is reasonable for most times, but during fee spikes, if the client cannot pay exogenous fees, it cannot initiate a unilateral exit." The inversion of the timeout default covers the spikes (1242/1, "Combining Decker-Wattenhofer Old State Poisoning With Timeout Tree Inversion Of Timeout Default").
- **A client's own reserve, optional.** "the simple solution is for `B` to move some funds onchain and reserve it for paying for unilateral close fees", offered as "deposit insurance" (1242/1, "Old State Poisoning").
- **Pinning.** The four posts do not mention it.

**Reading.** "Host pays" means the host acts, pays from its coins, and loses if it does not. The designer also accepts an **endogenous, host-funded fee at a reasonable rate**, the very lever that defeats pins below that rate. Gazpacho has it: `exit.md` 5.9 lets the host choose a tree rate at or above 0.1 sat/vB. The project rule fixes 0.1 sat/vB unless the owner says otherwise, so the owner chooses (section 10).

## 3. The options

Letters as in draft 1. **I is new.**

### A. A host-funded, member-keyed fee reserve output on every tree transaction

- **What it costs.** It must cover the worst pin of 1.2 on every step: **12,216 / 29,850 / 59,240 / 118,020 sat per member** on the deepest path of T1's 16-member tree (253 + 167 + 167 + 124 + 167 vB) at 2 / 5 / 10 / 20 sat/vB [I]. That is one output per member per shared node, or one shared output a co-member could take.
- **Trust.** Nobody, if the output is per member. If it is shared, the co-members.
- **Verdict.** Rejected: too costly. I does the same job for less (shared nodes are paid once).

### B. A host-keyed speed-up anchor (as P9 for fundings)

- **What it does.** If the P2A is kept, it adds nothing. If it replaces the P2A, only the host can bump, and the coinless member's anchor-only child and the watcher's are gone.
- **Trust.** The host, fully: the very party a `host_fault` exit flees.
- **Verdict.** Rejected. P9's reasoning holds only for the funding, which is the host's own transaction.

### C. A fee from the member's capacity, fixed at signing

- **What it does.** A fixed fee at or above the market defeats pins (corrected, 1.2), so the mechanism works.
- **Why rejected.** The member pays. That conflicts with row 144, C8 and 5.9 ("no fee reduces any member output"). Its variable form already exists: the member's own-output child at exit time (G).

### D1. A ladder of pre-signed fee levels on tree transactions

- **Infeasible.** A taproot signature commits to the outpoints it spends (BIP 341 `sha_prevouts`, or `outpoint` under ANYONECANPAY) [V]. So a path of n steps with k rungs needs about kⁿ signed transactions.
- It also conflicts with owner decision 3.

### D2. A ladder of pre-signed fee levels on payouts (draft 1's recommendation, now withdrawn)

The arithmetic of draft 1 holds: a channel ladder at 0.1 to 20 sat/vB is 13, 138, 263, 625, 1,250 and 2,500 sat [I]. Reviews A and B showed it cannot carry the recommendation:

1. **Owner decision 3** (accepted 2026-12-03): "nSequence = 1 on tree transactions … **No multiple presigned fee rates.**" (`refdocs/owner-decisions-2026-12.md`; `exit.md` 5.5). A ladder is multiple pre-signed rates. The decision's reason was the free pin (B-8), which payout rungs would not bring back: they carry nSequence 1 and spend a confirmed output [I]. Still, adopting a ladder would be a `[DEVIATION]` for the owner.
2. **Rungs need locks.** Without CH-17's BIP 68 locks, the host, a co-member or a thief of the bundle can send the top rung at once and give the member's headroom to miners. With locks, a rung is out of reach until its lock passes, so the ladder is slower than the market.
3. **The shared rungs would be paid by the members.** From E, the surplus in a shared output goes to the members (`exit.md` 5.9 (c); 1242/1). Every satoshi of a shared rung's fee above rung 0 is the members' money, not the host's.
4. **The host's commitment defeats the channel ladder.** Put in mempools with a low-rate child of up to 1,000 vB, it can be replaced only by a rung paying about r × (V_c + 1,000), more than 2,500 sat at 5 sat/vB and above. A co-member can also re-pin each rung of a shared payout.
5. **Towers do not publish payouts in the first milestone** (`watchtower.md`), so a keyless tower would not use the rungs.

**Verdict.** Not proposed. I bounds the same stall with one rate and none of these problems (5).

### E. TRUC one-parent-one-child with the host's child: the host publishes and bumps with its own coins

- **This is H6 and H7** [V]. Sibling eviction lets the host out-pay any pin by at most 1.2's evicting fee per step.
- **Trust.** For the member's money, none: if the host does not act before E, the payouts pay the member, and the host loses the surplus and the spare. For timing before E, the host, as the designer accepts.
- **Verdict.** Recommended (7).

### F. A tower or third party pays the CPFP and is reimbursed by an output

- **Evidence.** BOLT 13's draft has an "on-chain bounty" output that allows "fee-bumping via CPFP by including an output dedicated to the tower" [V]. lnd fixes the justice transaction's rate when it builds the blob (default "10 sat/byte"), and its reward towers are not released [V].
- **Problems.** The tower would be named at signing. The output pays whether or not the tower helped. Its key can pin or skim. And `watchtower.md` makes the first-milestone tower keyless, coinless and penalty-only.
- **Verdict.** Rejected.

### G. A child on the member's own payout output (kept, `exit.md` 5.3)

- It needs an unlocked wallet.
- It evicts any bounded pin with value the member owns.
- It can carry a payout in a one-parent-one-child package RBF against a conflicting pre-signed transaction plus its child (cluster size 2). That answers B-28 while the member is unlocked, paid from its surplus.

### H. An optional member fee coin (kept, owner decision 6, `exit.md` 5.6, open point 9)

The designer's "deposit insurance". Never required.

### I. A host-paid rate R above 0.1 sat/vB on the member's whole exit (new; the designer's remedy)

**Mechanism.** Every transaction on a member's path that someone other than the member could make it wait for carries an **own** rate of at least R, paid by the host:

- the tree transactions: the tree rate R, already allowed by `exit.md` 5.9;
- the payouts: their fee at the tree rate, with P(R) funding the channel payout (5.9, CH-14);
- **the host's commitments**: new. The member co-signs each one (H19) and would refuse one whose own rate is below R. That is a `channel.md` requirement.

The P2A stays on all of them (P2).

**Effect** (1.2) [V for 29.1; I for Core 31]. While the market is at or below R, each of these is mined without any child, so no pin, re-pin or cycling can hold it. A pinner gains nothing. Conflicting pre-signed spends both pay ≥ R, so whichever enters a block first wins, and each pays the member at least its balance.

**The bound it gives** (answers review B, M1):

- A locked, coinless member at E is paid within **one block per remaining level after the market first falls to R**, given the wallet or watcher rebroadcasts every block (6.4).
- Without I (R = 0.1), the stall ends only when blocks clear down to the **pinner's** chosen rate, about the relay minimum.

**Cost** (`exit.md` 5.9's table [V]):

| R | Tree fees in the funding, 16 members (6,913 vB) | Deepest path, paid by the host on a forced exit (878 vB) | Channel payout reserve P(R), per member |
|---|---|---|---|
| 1 sat/vB | 6,913 | 878 | 365 |
| 2 | 13,826 | 1,756 | 490 |
| 5 | 34,565 | 4,390 | 865 |
| 10 | 69,130 | 8,780 | 1,490 |

All figures in sat. Shared nodes are paid once, not per member. In a cooperative close or a rotation the host recovers the unpublished fees.

**Overpayment.** When the market is calm, a published path overpays (R − market) × size. The host pays it on forced exits. A member leaving alone spends the host's prepaid fees (5.9 SHOULD).

**At E it is not strictly host-paid.** Shared payouts pay their fee out of an output whose surplus is the members' from E (5.9 (c)). Every member still gets at least its channel output (C8), but the fee reduces the members' windfall. Strictly, this is a member-funded fee from forfeited host money: `[UNCLEAR]` against row 144 (section 10).

**Above R**, everything falls back to the anchors: pinnable, but bounded by 1.2, and the host still pays its forced exits.

**Trust.** None added. The rate is in the signed bytes, every member checks it (`exit.md` 5.9 reader, C8a), and it creates no new output or key.

**Verdict.** The rate is **the owner's choice** (section 10, `[CRITICAL]`). The mechanism is recommended either way: a term that is 0.1 sat/vB by default, with the member's commitment check ready.

## 4. The trust each option implies

| Option | Who pays | Who can stall it | Whom the member trusts | Works locked, without coins |
|---|---|---|---|---|
| A, reserve per step | Host, up front | Nobody else (shared: co-members) | Nobody, or co-members | Only if the watcher holds the fee key |
| B, host-keyed anchor | Host, at exit | Nobody else | The host, fully | No |
| C, fixed fee from the capacity | Member | Nobody below that rate | Nobody | Yes, below that rate |
| D1, tree ladder | — | — | — | Infeasible |
| D2, payout ladder | Members' surplus (shared); host (channel) | The host, via its commitment; co-members, by re-pinning | Nobody, but stall-able | Only to the top rung, and not against B-28 |
| E, host's child | Host, at exit | Nobody beyond the bound of 1.2 | The host for timing before E; the payouts for money | Yes, as the host's act |
| F, tower reward | Host or member | The tower | The tower | If the tower acts |
| G, own-output child | Member, from its payout | Nobody (it evicts) | Nobody | No (needs the key) |
| H, fee coin | Member's coin | Nobody (it evicts) | Nobody | With 5.6's pre-signed children |
| I, rate R | Host (tree, path, commitments); members' surplus on shared payouts at E | Only the market above R | Nobody | **Yes**, while the market ≤ R |

## 5. Interplay with design 2's payout at E

- **Before E, the host carries the fees.** H6 forces a silent member out, paying every step; H7's coins must cover the worst pin of 1.2 at the host's design rate, for every path it may force at once. With I, H7 is needed only above R. A spike past `host_force_by` is the host's risk: the member is then paid at E.
- **From E, the payouts.** A locked, coinless member's watcher sends each payout with its anchor-only child (6.4) and **rebroadcasts every block**, so a payout cycled or evicted out of mempools comes back (B-29). An unlocked member also bumps from its own output (G).
  - **Without I**, a pinner can hold a payout until blocks clear to its own chosen rate. It can also re-pin after each rebroadcast through a co-member's output on a shared payout. **Delay, not loss of the balance.**
  - **With I**, nothing holds a payout beyond the time the market is above R.
- **The host's commitment against the channel payout (B-28; reviews A-M5, B-M1a).** Both are valid from E, so the host can put its latest commitment with a pinning child in mempools.
  - Without I, that stalls the payout at no cost to the host, and if the commitment later confirms, the member gets its balance.
  - With I's commitment check, the commitment pays its own R and is mined once the market ≤ R. The member then gets its balance on it; whichever of the two enters a block first is final.
  - Only an unlocked member (G, package RBF) or a mined payout keeps the surplus and the spare. **The balance is never at risk; the late-host penalty is** (B-28, open).
- **The leaf transaction** has no payout on its input (open point 3). It is pinnable through its P2A without I, and mined alone with I.
- **Spikes above R** (or above the anchors' rate at R = 0.1): a locked member waits. Payouts have no deadline. The penalty's watch interval (O-1) runs on until the channel output is spent.
- **What the member is owed** is its balance on the latest commitment. The payouts pay at least its capacity (CH-14). The tests assert both, exactly.

## 6. Interplay with the watchtower and the locked watcher

- **The tower** (`watchtower.md`, merged with #145; owner, 2026-12-07: it ships before Slice 2):
  - It is keyless and coinless, and in the first milestone publishes **only penalties and old-state responses**. Each one pays its fee from the value it sweeps, by CH-17's locked rungs. So it needs no fee source, no reward output (F) and no anchor (P2).
  - **Payouts at E are not stored on the tower in the first milestone** (`watchtower.md`, OPTIONS): the member's own watcher publishes them. This note keeps that.
  - With I, a tower that one day stores payouts would need nothing more than the payouts themselves, since they pay their own fee. That is a point for `watchtower.md`'s OPTIONS item, not a change here.
- **The locked watcher** sends the anchor-only child on tree steps and payouts, rebroadcasts every block, and cannot follow a pin (no coin). Its reach is the anchor-only rate (about 1 sat/vB) without I, and max(R, that rate) with I.
- **Relay floor.** At 0.1 sat/vB a step relays alone only through nodes on 29.1 or later, otherwise as a one-parent-one-child package with its anchor child (Core 28.0 floor, `exit.md` 5.9). With R ≥ 1 sat/vB it relays alone through 28.x and 29.0 as well.

## 7. Recommendation

1. **Before E, the host pays** (E: H6 and H7). [P] H7's coin sizes come from 1.2's evicting-fee column at the host's design rate, summed over the paths it may force at once.
2. **From E, the payouts as merged:** P2A on every payout (P2), the member's own-output bump when unlocked (G), and the watcher rebroadcasting every block. No payout ladder (D2 withdrawn: owner decision 3, review A-M2 to A-M5, B-M1).
3. **[P] Option I as a mechanism, the rate for the owner.**
   - The tree rate R is already a term (5.9). Add the member's check that **every host commitment it co-signs pays an own rate ≥ R** (a `channel.md` requirement), so the payout path and its conflicts all pay R.
   - The owner chooses R. Section 10 sets out the trade-off: 0.1 sat/vB with a stall at a pinner's discretion, against a higher R, the stall bounded by the market, at the cost in 3 I.
4. **Before E, a coinless member leaving alone** (`CRITICAL`, section 10):
   - At R = 0.1 its tree steps are pinnable, and the anchor-only child reaches about 1 sat/vB.
   - Its HTLC transactions cannot be pinned (CH-25's keyed anchor).
   - What it can lose stays inside `UNPROTECTED_MAX` (CH-25 (iv)), plus the optional fee coin (H).

     > **Superseded in part by NO-REFUSALS (PR #359):** under the owner's no-refusals package the per-incident bound is one payment per channel, not 10,000; see NO-REFUSALS 2.5. `UNPROTECTED_MAX` is then not a budget for incoming payments below their protection level: a released one is counted in E_rel and bounded by C2 alone, and it can exceed 10,000 (`NO-REFUSALS.md` 2.4, 2.5). Which bound is disclosed waits on the owner's answers in #359 (D-norefuse-14). This line describes the merged rules; it is kept as written.

   - With I, its steps are safe from pins at or below R.
5. **Rejected:** A, B, C, D1, D2, F.
6. **Stale references (not edited here; the owner's DOCS plan keeps older documents unchanged).** `docs/THREAT-MODEL.md` section 3 and `spec/safety-rule.md` section 11 (two items) cite "`spec/exit.md` 6.5" for pinning. In draft 4 the section is **5.5**. To be fixed when those files are next revised.

**Why.** It is the designer's model: the host acts and pays before E, and loses if it does not. It adds the designer's own fee remedy as the one knob that bounds a coinless member's stall against any pinner. It keeps owner decisions 3 and 6 and P1, P2 and CH-25 as merged. Nothing in it lets the host take a balance.

**What would change it.**
- Package relay of larger clusters, or a change to sibling eviction or to Core 31's linearization: test F2 must pass on the node shipped.
- Covenants or ANYPREVOUT, which would make D1 possible.
- The owner's answers on row 144, the tree rate, B-28 and the payouts on the tower.

## 8. Tests that prove it

Shared set-up:

- Regtest with `GZ_BITCOIN_BIN` (Bitcoin Core 29.2 or later, the floor for CVE-2025-62861: mempool corruption on reorg (`tools/core-floor.py`); F2 is repeated on the cluster-mempool release once shipped). One run uses a 28.x node for the 1 sat/vB relay rules.
- **The market** is a mining node started with `-blockmintxfee` = r. Changing r **restarts** that node, which keeps its mempool.
- **The pinner** is a separate wallet. Its child is 1,000 vB at fee F_pin = r × (V_p + 1,000) − f_p − 1 (1.2), whose exact value each test states.
- The member's wallet holds **no coins** unless a test says so.

Each test asserts:

- every confirmed transaction's txid against the one signed in the creation round, or built by the named party;
- every fee to the satoshi;
- the member's received amount exactly.

| # | Name | Set-up | Asserts |
|---|---|---|---|
| F1 | `fees_forced_exit_pinned` | Before E, the host forces a silent member out (H6) on T1, d = 2, r = 10, R = 0.1. The pinner pins each tree step with F_pin: 11,652 sat on the 167-vB steps, 11,226 on the leaf kickoff | Each step's confirmed child spends the P2A and one host coin, with fee exactly F_pin + ⌈incremental × V_h⌉ or the rule-6 minimum, whichever the vector X15 gives (11,763 on 167 vB at 1 sat/vB incremental). Its txid is the host wallet's. The member's commitment output pays exactly its balance to its `payout_script`. **No confirmed transaction has an input from the member's wallet.** The host's total fee is the sum of those exact child fees plus the pre-signed fees |
| F2 | `fees_parent_at_market_ignores_pin` (B-H1) | One tree step signed at R = 10, the pinner's 1,000-vB child on its P2A at package rate 1 sat/vB, market r = 5 | The next block contains the step's txid and not the child's txid. The child stays in the mempool as a transaction of its own. Repeat for a payout and for a host commitment at R |
| F3 | `fees_payout_locked_at_R` | At E, R = 5, r = 5, member locked. The pinner pins the channel payout's P2A, re-pinning after every block | The channel payout confirms in the first block. Its txid is the signed payout's. The member's output is exactly the signed amount (capacity). The pinner's child is not mined |
| F4 | `fees_host_commitment_vs_payout` (A-M5 F3b, B-M1a) | At E the host's latest commitment and a worst-pin child are in the mempool first; the member is locked. Case (a): R = 0.1, r = 5. Case (b): R = 5 | (a) For 20 blocks neither the commitment nor the payout confirms, the channel output stays unspent, and every transaction offered that pays the member less than its balance is refused. After restarting the miner below the pin's package rate: the commitment confirms and the member's output is exactly its balance. (b) The commitment confirms in the first block, the member's output is exactly its balance, and `exit.md` 6.4 records the result. Variant: payout broadcast first, so the payout confirms and the member gets exactly its capacity |
| F5 | `fees_shared_payout_repin` (B-M1b) | A co-member (the host's sock-puppet) pins a two-member tree payout from its own output and re-pins after each rebroadcast. Case (a): R = 0.1. Case (b): R ≥ r | (a) The stall holds for 20 blocks with no output below the members' channel outputs. Unlocked, the member's own-output package evicts it: the member's amount is exactly the payout amount less its child's exact fee. (b) The payout confirms in the first block, and each member gets exactly its signed amount |
| F6 | `fees_leaf_tx_pinned_and_spare` (A-L3) | At E the leaf transaction is pinned (R = 0.1). Then the miner is restarted below the pin's rate, and the market is held above the spare payout's rate for 144 blocks | The leaf transaction confirms, then the channel payout. The member gets exactly its capacity. The host's delayed path takes the spare, so the member's loss against design 2's promise is exactly the spare payout's amount. **No output pays the member below its balance** |
| F7 | `fees_payout_cycling` (B-29, A-L1, B-L3) | At E the pinner replaces the payout with the conflicting next tree transaction plus a child (package RBF), then double-spends that child's own coin | The watcher rebroadcasts the payout in the next block. Either the payout confirms (member: exactly its signed amount), or the tree transaction does and the next level's payout follows. The final txids and the member's amount match the signed set |
| F8 | `fees_coinless_before_E` (the stated gap) | A coinless member leaves alone at R = 0.1 with a 234-sat pin on its first step | `testmempoolaccept` refuses the anchor-only child for an insufficient fee, and `exit_step_held_back` is raised. With R ≥ r, the step confirms in the first block. With a fee coin, the wallet child's fee is exactly the X15 value. The member's HTLC transaction confirms through its keyed anchor-only child at the CH-25 rate while a third party's spend attempt has no input it can sign |
| C1 | `check_host_commitment_rate` (unit, member check) | Host commitments at own rate R − 1 sat/kvB, R, and with a missing anchor | The first and third are refused (no co-signature, channel not updated); R is accepted. Tree and payouts not at the terms' rate are refused (existing C8a) |
| X15 | Vectors (`tools/spec-vectors.py`) | — | 1.2's table, F_pin and the evicting fees, 3 I's cost table, and H7's coin sizes, each asserted |

There are no rung tests: the ladder is withdrawn. The tower's penalty behaviour is WT-T1, WT-T2, WT-T25 and WT-T26 of `watchtower.md`, unchanged.

## 9. Changes this would need, when adopted (no code here)

- **`spec/exit.md`:**
  - 5.5: the pin condition of 1.2 (own rate below the market) and the bound.
  - 5.9: R as the lever, with its overpayment.
  - H7: sized to the worst pin.
  - 6.4: rebroadcast every block, already there; state its purpose against cycling.
  - Section 11: F1 to F8.
- **`channel.md` (not written):** the member refuses a host commitment whose own rate is below the terms' tree rate (C1). CH-14's host-side floor then includes that fee.
- **`spec/terms.md`:** term 32's meaning extends to the host's commitments.
- **`docs/design-2026-12/THREAT-MODEL-2.md`:** B-10 and B-28 cite this note's bound and option I.
- **The stale references** of 7.6.

## 10. Decisions

- `[CRITICAL] A coinless member, before E and when locked from E — designer: "a fee for the kickoff transaction that is reasonable for most times", the inversion covering spikes (1242/1); project rule: 0.1 sat/vB unless the owner says otherwise — options: (a) R = 0.1, stall at a pinner's discretion (until blocks clear to about the relay minimum), losses capped by UNPROTECTED_MAX, optional fee coin; (b) a host-paid R (1, 2, 5 or 10 sat/vB) on tree, payouts and host commitments, stall bounded by the market, cost per 3 I (8,780 sat per 16-member forced path at 10); (c) per-member reserves (59,240 sat per member at 10), rejected — choice: left to the owner; the mechanism of (b) is specified so it costs nothing at R = 0.1 — revisit on the owner's answer, or if test F2 fails on Core 31.`
- `[OPTIONS] The host's commitment rate — designer silent; P2 puts P2A on commitments; B-28 open — options: member requires own rate ≥ R on every host commitment it co-signs; no host-spendable anchor on the host's commitment while a payout is valid (review B); accept the stall — choice: the rate check, because it keeps P2 and works at any R the owner chooses — revisit when channel.md is written.`
- `[UNCLEAR] Shared payouts' fee at R is paid from the members' windfall — row 144: the host pays; exit.md 5.9 (c): the unpublished surplus is the members' at E — options: accept (members still get at least their channel output, C8); have the host add R × V to each shared output on top — choice: accept for now, as it is forfeited host money and needs no new funding rule — revisit on the owner's reading of row 144.`
- `[DEVIATION] withdrawn: draft 1's payout ladder without P2A — it conflicted with owner decision 3 and P2 — no deviation remains: P2A stays on payouts, one pre-signed rate per transaction — revisit only if the owner asks for ladders, which would then need CH-17's BIP 68 locks and host-funded shared headroom.`
- `[UNCLEAR] Pins at the leaf transaction from E — open point 3 closed (no payout on its input) — options: accept the delay; I — choice: accept at R = 0.1, removed by I — revisit if signet shows long pins.`
- `[UNCLEAR] Stale references to exit.md 6.5 in THREAT-MODEL.md section 3 and safety-rule.md section 11 — older documents are not edited (owner's DOCS plan) — options: edit, or list — choice: listed in 7.6 — revisit when those files are next revised.`

## 11. Sources read for this note

| Source | What it settled |
|---|---|
| https://delvingbitcoin.org/raw/1143/1, /1143/16, /1143/26, /1242/1 | The designer's positions (section 2) |
| BIP 431; BIP 341 | TRUC limits, children's fees not counted alone; signatures commit to outpoints |
| Bitcoin Core `doc/policy/mempool-replacements.md`, `doc/policy/packages.md`; `src/policy/truc_policy.h`, `truc_policy.cpp`, `src/validation.cpp`, `src/script/script.cpp`, `src/policy/policy.cpp`, `src/kernel/mempool_options.h` (master); `src/node/miner.cpp`, `src/txmempool.h` (v29.1) | Replacement and package rules, sibling eviction, P2A, expiry, ancestor-score mining, descendant-score eviction |
| bitcoincore.org release notes 28.0, 29.0, 29.1 | P2A, TRUC, package relay; ephemeral dust; 0.1 sat/vB defaults |
| lnd `docs/watchtower.md`; BOLT 13 draft (sr-gi) | Towers' fee rate fixed in the blob; the bounty output |
| `spec/exit.md` (main after #145: 3.1, 5.1 to 5.9, P1, P2, H6, H7, H19, CH-2, CH-14, CH-17, CH-24, CH-25, open point 3), `spec/watchtower.md`, `docs/design-2026-12/THREAT-MODEL-2.md` (B-8, B-10, B-28, B-29), owner decisions of December 2026 (decisions 3, 6; the tower before Slice 2), `tools/spec-vectors.py` X8 | The design as merged |
| Reviews of draft 1: A (M1 to M5, L1 to L3, nit), B (H1, M1, L1 to L5, N1 to N3) | Section 12 |

## 12. Changes in draft 2: each review finding

| Finding | What changed |
|---|---|
| A-M1 (base before #145) | Merged main. 1.1, 1.3, 5, 6, 7 and 10 restated against P1/P2 (decided), CH-14, CH-17 (rung locks), CH-25 (keyed HTLC anchor, one budget) and `watchtower.md` (penalty-only tower; payouts not on the tower; tower before Slice 2). The tower test is dropped; WT-T1, WT-T2, WT-T25 and WT-T26 cover it. P(r) is unchanged (no ladder) |
| A-M2 (owner decision 3) | Payout ladder withdrawn (3 D2, 10). No multiple pre-signed rates remain |
| A-M3 (no rung locks) | Ladder withdrawn. 3 D2 records that any revival needs CH-17's locks |
| A-M4 (shared rungs are the members' money) | Stated in 3 D2. The same point for option I at E is an `[UNCLEAR]` in 10 |
| A-M5 (the host's commitment pins the channel payout) | 1.3, 5 and 3 I. Defence: the member's rate check on host commitments, `[OPTIONS]`. Test F4 |
| A-L1, B-L3 (replacement cycling) | 1.3, 5 (rebroadcast every block), test F7 |
| A-L2 (inexact tests) | Section 8 now asserts exact txids, fees and amounts, with the pin values stated |
| A-L3 (spare) | 1.3, 5, test F6: a bounded loss of the spare, never the balance |
| A nit, D1/D2 versus tower variants | Tower variant letters are no longer used |
| B-H1 (wrong pinning claim; the designer's remedy) | 1.2 corrected, and the mining rule verified at v29.1. Designer's sentence added (2). Option I added. The `[CRITICAL]` item is re-decided and left to the owner. Test F2 |
| B-M1 (free stall from E) | Bounded by option I (one block per level once the market ≤ R); at R = 0.1 the bound is the pinner's chosen rate. Defence against the host's commitment pin (C1). Tests F3, F4, F5 |
| B-L1 (incomplete reference fix; DOCS plan) | The `THREAT-MODEL.md` edit is reverted. Both stale references are listed in 7.6 |
| B-L2 (towers after 1.0) | Updated: the tower ships before Slice 2 (6) |
| B-L4 (spikes above the top rate) | Section 5 |
| B-L5 (relay below 29.1) | Section 6 |
| B-N1, B-N2 (ladder table; `channel.md`) | Ladder withdrawn. The `channel.md` change for C1 is in 9 |
| B-N3 (miner restart) | Section 8 set-up |
