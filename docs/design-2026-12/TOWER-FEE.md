# Fee-paying watchtowers through P2A, and the LSP service layer (for the owner)

Design study, 2026-12-21, job `towerfee`. **SAFE lane, documents only.** It proposes rule changes (D-towerfee-1 to D-towerfee-14). It changes no spec, code or test. Proposed, for the owner and for review.

**Built on tentative owner decisions (2026-12-07), to be compared with the owner's final answers, and on the owner's direction of 2026-12-20.** It also leans on two studies that are still open drafts: the claim way-out study (`CLAIM-WAYOUT.md`, PR #347, branch `claim-wayout`; its top-rung P2A hook, D-wayout-3, and its tower-coin option, D-wayout-4) and the payout fee study (`PAYOUT-FEE-SETTING.md`, PR #344, branch `fee-study`; its presets, D-feestudy-1). If either changes before it merges, sections 1 and 3 must be checked again.

**The owner's direction (2026-12-20).** Watchtowers should be able to pay fees through P2A with their own coins: "the tower could have its own coins, its own ready-to-pay wallet, or presigned transactions". Wallet companies run LSP platforms with layered services: reputation and anti-griefing for the LSP, and fee-paying towers for members.

**What the specs say today.** `spec/watchtower.md` 10: "a tower never pays a fee, holds no coins, and never adds a child: penalties carry no anchor (`exit.md` P2)". `spec/exit.md` open point 49 (D-cyclefix-6) leaves "a tower-funded bump for payouts" to the owner. `THREAT-MODEL-2.md` B-28 (a late host outbids or pins the payout after E) says "a tower-held bump is not specified".

**Scope.** As #310 and #347: the first milestone's advanceless design-2 trees (tree T and the solo tree). The timed layer (`full-scope/03`) needs its own pass.

**Marks.**
- **[S]** The designer's posts (Delving Bitcoin topics 1143 and 1242), as quoted in the specs cited.
- **[C]** Spec or code on main at `b6783e15`.
- **[C-up]** Upstream SuperScalar code, read at its `main`, commit `50f7fa13` (the commit this repository imports, `core/superscalar/IMPORT.md`), on 2026-12-21.
- **[#310]**, **[#333]**, **[#344]**, **[#347]**: carried over from those studies, not checked again.
- **[R]** Reasoned or computed here.
- **[U]** Not checked at a primary source.

---

## 0. The answer, in plain words

**Yes, a tower can safely pay fees with its own coins, through P2A, on some of what it publishes.** It holds keys to its own coins only, never to a member's. So it still cannot steal or redirect anything of the member's. What it adds is money, and money can be drained, so the design is mostly about budgets.

**What it should bump** (section 1):
- **Payouts at E: yes, first.** They already carry a keyless P2A, so a tower's child opens no new handle. It closes B-28 and open point 49 for a member who is away or has no coin: a late host can no longer replace the payout with its own commitment for the price of out-paying a 240-sat anchor child.
- **Claim ladders (the proposed top-rung hook): yes, but it buys little.** A child must first pay for its own 153 vB. On a 165-vB top rung that means the tower must spend about 93% of the payment again before it adds any rate at all. So it is worth it only as paid insurance for small payments in a fee spike.
- **Tree steps: only on the member's own signed order.** A tower never pays for the host's forced exit. That is the host's obligation, and paying it would invite the host to let towers pay.
- **Penalties: stay anchorless.** A P2A on a penalty would give the cheater, the very party racing the penalty, a child slot to fill. It would also take away the unlocked member's unpinnable own-output bump.

**How it pays** (section 2). **A hybrid.** A small hot float is held by a policy signer that is separate from the broadcaster, and children are signed live at the current rate, with a fresh txid each block. At arming, the signer also hands the broadcaster a short pre-signed ladder, so that a signer outage cannot stall an incident. Pure pre-signing works, but it cannot answer cycling, and every disclosed rung can be sent again at a bad moment. The tower's loss there is the highest disclosed rung, once per parent.

**Budgets and griefing** (section 3).
- Cycling aimed at the tower costs the tower nothing: an evicted child is never mined. Each stalled block costs the attacker at least the tower's child fee.
- The real drains are four:
  - **the free pin:** ending a hold costs about 3.5 times the unpinned bill;
  - **climb and release** on dated claims;
  - **re-sent pre-signed children;**
  - **sybil members working with a miner.**
- Answers:
  - caps per incident, per member and per operator;
  - a member's spend never above what that member funded, plus a small, globally capped free tier;
  - the wallet's own detection rules: a chain fact, or two independent servers not run by the host's operator;
  - every signal logged always and alerted.

**Who pays the tower** (section 4).
- **The default is a member-prefunded budget** (paid over Lightning, spent only on confirmed children, with receipts), or a subscription bundled by the wallet company.
- **Reimbursement from the rescued amount can be made trust-minimised, but not "only if bumped".** A member-signed child template can pay the tower at most X from the member's own output, and only through a transaction that spends that output. The chain cannot tell whether the bump was needed. It also breaks today's tower invariant (everything a tower holds pays only the member), so it is a later option.

**Independence and the market** (section 5).
- A fee-paying tower is never the member's host or its operator (OQ25 as the brief gives it; the design-decision register, row 106).
- At least two towers of different operators.
- Two honest towers never bid against each other: a tower never evicts a child that already gets the parent mined at its target rate.
- The LSP's own reputation and anti-jamming layer is a separate service with its own keys and data, and it never sees what the member-serving tower holds.

**Privacy** (section 6). A bump-only order can stay blind until its parent appears, keyed by the parent's txid as BOLT 13 keys a state blob. Publishing payouts for an absent member cannot be blind: it costs what `watchtower.md` 2.6's payout blob costs.

**Upstream** (section 8). Upstream's watchtower already CPFPs through P2A from a funded bitcoind wallet (`--bump-wallet`, a 50% budget, a 50,000-sat ceiling per bump) [C-up]. It does so for the LSP's own penalties and tree responses, not as a service to members. It has no per-member accounting, no proof of payment, no fresh-txid push and no two-server detection. Its schema has a pre-signed-child column that it does not use. Upstream's open issue #320 says the opposite of the owner's direction: "WTs never fund a TX from their own pocket". A draft issue text for the owner is at `docs/design-2026-12/drafts/upstream-issue-towerfee.md`.

---

## 1. What a fee-paying tower can bump

### 1.1 The rules every bump meets (TRUC, 1p1c, P2A)

[C: `exit.md` 5.1 to 5.5; R]
- **One child.** A TRUC (version 3) parent has at most one unconfirmed child, of at most 1,000 vB. A new child replaces the old one by **sibling eviction**: it pays at least the occupant's fee plus the incremental relay fee on its own size, at a higher package rate.
- **Confirmed coins only.** The child's other inputs must be confirmed, since a TRUC child has no other unconfirmed ancestor and 1p1c package relay takes one parent and one child. So the tower needs **one confirmed coin per concurrent incident**. A child's change cannot fund the next child until it confirms.
- **The child's size.** A P2A input and one P2TR coin in, one P2TR change out: **153 vB** (`exit.md` 5.3, [X7]). It must pay for itself before it adds anything to the parent.
- **Who else can attach.** Anyone can spend a keyless P2A: the host, any member, any stranger. The member can also bump from its own output in a payout or claim (`exit.md` 5.3). That is a second, member-only handle, but under TRUC it competes for the same single child slot.
- **Mining by chunk.** A parent that pays its own rate forms its own chunk, so a low-rate child cannot drag it down (`CLAIM-SAFETY.md` 1.1) [C].

### 1.2 Target by target

| Target | Handle today | A tower's child: new surface? | Pinning | Cycling | Verdict |
|---|---|---|---|---|---|
| **Payouts at E** (6.4, 6.4a) | Keyless 240-sat P2A; the member's own-output bump | **None.** The P2A is already open to anyone | An occupant up to 1,000 vB can hold a coinless member "for free until fees fall to about a quarter of their highest level" (6.4a). The tower breaks it, at about 1,167·r − 226 sat (3.2) | Undated: delay only, paid by the attacker (5.4: "an undated step … is only delayed, at the attacker's cost") | **Yes, first** (D-towerfee-1) |
| **Claim top rung** (#310 5.1, with #347's proposed hook D-wayout-3) | None today. With the hook: a 240-sat P2A on the top rung | The hook itself is the new surface (#347's choice); the tower adds none beyond it | An occupant cannot drag the self-paying top rung below its rate (chunk mining). It only blocks a helper, who evicts it at the occupant's fee plus the incremental fee. **But** it also raises the unlocked member's live re-sign above the top rung (replacement rule 3 counts descendants) by the occupant's fee | The claim's input has no other spender during D (#310 1.2), so cycling can only remove the bump, never the claim. Each removal costs the attacker at least the tower's child fee | **Yes, if D-wayout-3 is adopted**, as paid insurance (D-towerfee-2); weak value, 1.3 |
| **Tree steps** | Keyless 240-sat P2A on every step; nSequence 1 | None (P2A already open) | As payouts | Dated for the host's paths, which are the host's to pay (5.4 scope since 2026-12-19); for the member's drop or leave-alone, the member's | **Only on the member's signed order**, never for the host's forced exit (D-towerfee-3) |
| **Penalties** (CH-17, P1, P2) | None: the ladder only, and the unlocked member's live rung or own-output child | **A P2A would be a new surface, owned in practice by the cheater**, the party racing the penalty against its own `to_self_delay` | The cheater fills the slot. The unlocked member's live rung must then out-pay the occupant, and its own-output child must sibling-evict it (P1's "cannot be pinned by anyone else" is lost) | The penalty's input has no other spender before the delay ends (P5), so cycling would only remove bumps | **Stay anchorless** (D-towerfee-4) |
| Member's commitment, HTLC-success | Member-keyed anchors (CH-2, CH-25) | Not on a tower at all (`exit.md` W2) | — | — | **Out of scope** |
| Host's commitment, host's HTLC-timeout | P2A or the host's keyed anchor | The host's to pay | — | — | **Never** (3.4) |

### 1.3 Why the claim hook buys little: the arithmetic

The top rung with #347's hook is 152 + 13 = **165 vB** and pays p − 330 sat (#310 5.1). A tower's 153-vB child paying X makes the package rate (p − 330 + X) / 318. That is above the top rung's own rate (p − 330) / 165 only when

  **X > (p − 330) × (318/165 − 1) ≈ 0.93 × (p − 330)** [R].

Below that, the child adds nothing: the top rung is mined on its own chunk at its own rate. Examples [R]:

| Payment p | Top rung alone | Tower spend to break even | Tower spend for 100 sat/vB | For 200 sat/vB |
|---|---|---|---|---|
| 10,000 | 58.6 sat/vB | 8,967 | 22,130 | 53,930 |
| 50,000 | 301 sat/vB | 46,058 | none needed | none needed |

So the hook matters only for small payments (#310 places their exposure: in 2024–2026 a payment of 10,000 sat could be waited out in up to 17% of 30-day lives, 50,000 sat in 5.7%) [#310]. Even there the tower must spend more than the payment to protect it. That is rational only as insurance a member has paid for, or as a platform's deterrent: a thief that knows the tower will out-bid gains nothing by waiting. **The member's own balance-backed rungs** (#347 D-wayout-1: +58 vB on the same transaction, no child) are far more efficient for a member that has a balance. The hook is for members that do not.

**Rationale.** Payouts are where a tower's coin does the most: their prepaid fee is small (R), the child supplies nearly all of it, and an absent member's alternative is a late host keeping its own lateness penalty (B-28). Penalties already spend up to the whole swept value against a race the cheater cannot cycle. Adding a slot there helps nobody but the cheater. The owner's OD-35 (b) keeps penalty rungs without an anchor, and allows "P2A plus rungs (c) only after its own pinning analysis". Section 1.2 is that analysis's first pass, and it finds no gain that outweighs the lost property.

---

## 2. How the tower pays

### 2.1 The three options

| | (a) Hot wallet, live children | (b) Pre-signed children from the tower's coins | **(c) Hybrid (recommended)** |
|---|---|---|---|
| **What** | The tower signs a child at each tip, at the estimate or its climb, from a coin it picks | At registration (or arming) the tower signs children at several rates; the parent's txid is fixed, so this is possible | A policy signer signs live, and hands the broadcaster a short pre-signed ladder at arming |
| **Keys online** | Yes: the float's keys are on a machine that is online | None on the broadcaster; the signing can be offline | On the signer only, not on the internet-facing broadcaster |
| **Fresh txid per block** (5.4 rules 1, 5) | Yes | No: one txid per rung, so it is "no cycling defence" (5.4, "Fixed-byte children") | Yes, while the signer is reachable |
| **Re-send risk** | Low: a stale child can be cancelled by spending its coin before anyone re-sends it | **The tower's, bounded** (2.2) | Bounded by the short ladder only |
| **Capital** | One confirmed coin per concurrent incident, picked at the time | One coin **committed per registered parent**, since a child must name its coin. At E every payout of a factory fires at once | As (a) |
| **Compromise** | The float is stolen | A thief of the broadcaster can only send disclosed or held children: burns, bounded | The float can be stolen only through the signer's policy (2.3); the broadcaster alone can only burn the short ladder |

### 2.2 The re-send risk, precisely (option (b))

[R]
- **Every rung of one parent spends the same P2A and the same tower coin**, so at most one can ever confirm. The tower's worst case per parent is therefore **the fee of the highest rung anyone has seen, paid once**, not the sum of the rungs.
- **When a re-send hurts:**
  1. **Fees fell.** Someone re-sends a high rung while a lower one would have done. The tower overpays by up to the difference.
  2. **The parent confirmed and its 240-sat P2A was left unspent.** A disclosed child is still valid and now buys nothing: a pure burn of its fee. Only a 0-value (ephemeral) anchor, which must be spent with its parent, would void it. Gazpacho's anchors are 240 sat (5.1).
  3. **Cycling.** The attacker evicts each rung in turn. With no fresh txid left, the ladder is exhausted and the parent waits.
- **What lowers it:**
  - disclose rungs one at a time, lowest first;
  - give each incident its own coin, sized to the ladder's top;
  - with a key (option (c)), move the coin at once when the parent confirms, before anyone re-sends.
- **A cancel after a re-send costs as much as the re-sent child** (replacement rule 3 against a child already in the mempool). So the cancel has to be pre-emptive.

### 2.3 The signer's policy (option (c))

**Recommended** (D-towerfee-5). The signer is a separate process with no listening socket, following the shape of Gazpacho's own `signer/` (`watchtower.md` WT-8) [C]. It signs a child only if **all** of these hold:
1. The child spends exactly one P2A output of a parent named by an active order (section 7), plus tower coins only.
2. Every output pays a tower change script.
3. Its fee is at most the least of:
   - what is left of the order's per-incident cap;
   - what is left of the member's budget;
   - what is left of the operator's daily cap.
4. Its package rate is at most max(the climb's rate, 2 × the second-highest estimate of at least two fee servers not run by the host's operator). This is the wallet's own estimate rule (`exit.md` 6.4a step 3), so one lying server cannot raise the rate.
5. No other live child of the tower exists on that parent, and no other incident uses that coin.
6. The float never exceeds its configured size. Refills come only from a cold wallet, by the operator's hand, and each refill is logged.

**Why the hybrid.** Live signing is the only form that keeps 5.4's push working (a fresh txid every block). Pre-signed children alone are "lost to cycling at a cost of about 2,000 sat per window" (5.4) [C]. Splitting signer from broadcaster means a breach of the internet-facing machine burns at most the short ladder and steals nothing. The short ladder keeps an incident moving through a signer outage.

**Sizing the float** [R, illustrative]. A tower serving 1,000 members whose factories end in the same week, at the fee study's Normal limit of 12,000 sat a payout (#344), needs at most 12,000,000 sat in up to 1,000 confirmed coins at once. Most incidents need nothing beyond the prepaid rate (#344: with no top-up, a payout goes through within a day in 60% of moments at R = 2).

---

## 3. Budgets and griefing

### 3.1 What does not drain the tower

**Cycling aimed at the tower.** The attacker evicts the tower's child (sibling eviction), then double-spends its own evicting child.
- An evicted child is never mined, so **the tower pays nothing for it**.
- Each stalled block costs the attacker at least the tower's child fee plus about 29 sat (5.4's measurement, "the attacker's spend is the sum of the honest bids it had to beat") [C].
- On an undated payout this is a delay the attacker pays for. On a claim it removes only the bump: the self-paying top rung stays in the mempool.

### 3.2 What does drain it

| Drain | How | Size | Answer |
|---|---|---|---|
| **D1. The free pin** | An occupant child of up to 1,000 vB on a payout's P2A, at about a quarter of the market. It costs its sender nothing until fees fall to it (6.4a) | Ending it costs about 1,167·r − 226 sat at the 0.1 relay floor: 5,609 sat at 5 sat/vB, against about 1,583 unpinned for the same 320-vB package (a 167-vB payout and the 153-vB child). **About 3.5 times**, at no cost to the pinner [R, from 6.4a's figures] | Per-incident cap. Act only on a hold that two servers report (6.4a's rule). The person's own setting decides whether the tower ends holds at all (D-towerfee-7) |
| **D2. Climb and release** (dated claims) | Hold the bump down while the climb doubles, then release it, so the tower's child confirms at an inflated rate | 5.4: "about 0.3 to 0.4 × T" of the attacker's money makes the honest bill reach 90% of T [C] | T is the per-incident cap. Share rules as 5.4 |
| **D3. Re-sent children** | 2.2 | The highest disclosed rung, once per parent | The hybrid; one coin per incident; pre-emptive coin moves |
| **D4. Sybils with a miner** | Members working with the host or a miner make incidents at high-fee moments so the tower's fees reach that miner | Up to every cap, times the miner's hash share | **A member's spend never exceeds what that member funded** (4.2), plus a globally capped free tier |
| **D5. Host subsidy** | A host lets towers pay what it owes: its forced exit, its commitments | Unbounded if allowed | **Never bump a host obligation** (3.4) |
| **D6. Fake estimates** | One server inflates the fee estimate | Up to the cap | The second-highest of at least two servers (2.3 item 4) |
| **D7. Order spam** | Many orders, so the tower ties up coins | Capital locked, not lost | Orders count against the member's budget at reservation; quotas per session (`watchtower.md` 11) |

### 3.3 Caps and give-up rules

**Recommended** (D-towerfee-6).
- **Per incident.**
  - **Payouts:** the member's preset, as in the fee study's table. The default is Normal: 10% of the payout, at most 12,000 sat, a 50 sat/vB ceiling, a raise only after 3 blocks stuck [#344]. Here it is paid from the tower's coins under the member's budget.
  - **Claims:** the cap the member bought, at most its budget.
  - At the cap the tower keeps pushing a fresh txid at the same fee every tip (5.4 rule 5) and stops climbing.
- **Per member:** the funded budget (4.2), counted at reservation. A member whose incidents in 30 days pass a count the operator sets (proposed: 3) gets no free-tier spend until the person confirms.
- **Per operator:** a daily cap and a float floor. Below the floor, new incidents get the anchor-only child and an alert.
- **Give up on an incident** when:
  - the parent confirms;
  - a conflicting spend is buried B deep;
  - the order's `retain_until` passes;
  - the budget is spent (then push at the cap until the parent's deadline, then stop).
- **No auto-escalation on repeated evictions.** Three or more evictions in one incident, seen on two servers, mark it `under_attack`. That raises alerts, not the climb: the climb follows 5.4's schedule whether evictions are seen or not.

### 3.4 What a tower never pays for

**D-towerfee-3.**
- the host's forced exit (H-1), the host's router path, or any host commitment or HTLC-timeout;
- a tree step that is not on the ordering member's own path, or that the member did not order;
- anything whose stake is the host's.

The designer puts those fees on the host: "the LSP *must* initiate the unilateral exit itself, and pay" (1143/26) [S]. A tower that paid them would turn the inversion of timeout default into a subsidy for late hosts.

### 3.5 Detection, logging and alerts

The owner's rule is that every known attack is always detected, logged and alerted. The tower uses the wallet's detection rules unchanged:
- a **chain fact**, or **the same transaction reported by at least two servers not run by the host's operator** (6.4a; 5.4 rule 3);
- every signal is **logged always**, on both sides;
- an **alert** goes to the operator always, and to the member when the signal concerns its incident or its budget.

| Signal | Meaning | Source needed | Alert |
|---|---|---|---|
| TF-1 `tower_child_evicted` | Another child replaced the tower's | Two servers | Logged; after 3 in an incident, `under_attack` (operator and member) |
| TF-2 `tower_occupant_seen` | An occupant holds the parent's P2A below the target rate | Two servers | Member: "held"; operator |
| TF-3 `tower_conflict_seen` | A conflicting spend of the parent's input (for a payout, the host's next tree transaction or commitment) | Two servers, or a block | Member and operator |
| TF-4 `tower_stale_child_seen` | One of the tower's own earlier children is back in a mempool | Two servers | Operator: a re-send |
| TF-5 `tower_left_out` | k = 3 blocks clear at or below the package's rate and the parent is not in them | Chain | Member and operator (#347 S6's rule) |
| TF-6 `tower_cap_reached` | Per-incident or member budget used up | Tower's own books | Member: "your tower's budget for this payout is used up" |
| TF-7 `tower_estimate_split` | Fee servers disagree by more than 2× | The servers' answers | Operator |
| TF-8 `tower_coin_moved` | A tower coin spent by a transaction the signer did not sign | Chain | **Operator, at once: possible key compromise.** The signer freezes |
| TF-9 `tower_float_low` | Float below its floor | Tower's own books | Operator |
| TF-10 `tower_order_refused` | An order the tower cannot serve (no budget, no coin, a parent it may not bump under 3.4) | Tower | Member, with the reason |

**What cannot be detected,** stated plainly as #347 6.1 does: whether a fee stretch is natural or bought, whether a tower is secretly the host's, and a child sent privately to a miner.

---

## 4. Who pays the tower

### 4.1 The models

| Model | How | Trust | Incentive | Fit |
|---|---|---|---|---|
| **Subscription** | A flat fee per period, for example bundled by the wallet company into its LSP's service fee | The member trusts the tower to bump when needed | **Misaligned:** every sat not spent is the tower's. Answered by receipts, TF-5 scoring by the member's wallet, and two towers | The default for wallet companies (5.3) |
| **Per-rescue fee** | Paid after a confirmed child, over Lightning | The tower trusts the member to pay | Aligned toward bumping, even needlessly. The fee can be owed only if the parent had been stuck at least N blocks, which the member's wallet checks from the chain | An add-on |
| **Reimbursement from the rescued amount** | 4.3 | Trust-minimised, bounded by X | Aligned, but the tower is paid even when the bump was not needed | Later option |
| **Member-prefunded budget** | The member pays sats in advance; the tower spends them only on confirmed children, with receipts; the unspent rest can be refunded | The member trusts the tower with the prefund, limited to its size | Neutral: the tower spends the member's money, not its own. Caps on rate and size bound collusion with miners (D4) | **The default for paid service** |

### 4.2 Recommendation

**D-towerfee-8.**
- A **member-prefunded budget** is the accounting base. It is debited only on confirmed children, each with its receipt (7.3), and refunded on request.
- A wallet company may **sell it as a subscription** that tops the budget up each period.
- A **free tier** for the default tower is capped globally per day. It applies only to payouts at E.
- **Per-rescue fees** are an optional add-on.

Tying each member's spend to what that member funded is what defeats D4: a sybil can extract no more than it paid in.

### 4.3 Can reimbursement be trustless, "only if bumped"?

[R]
- **Not exactly.** The chain cannot tell whether a bump was needed.
- **What the chain can enforce** is "only through a transaction that spends the member's own output in the parent": a payout's member output, or a claim rung's.
- **Construction:**
  - The member pre-signs a child template, SIGHASH_ALL, with inputs {the parent's P2A, the member's output o_m, a named tower coin c} and outputs {the member: value(o_m) − X; the tower: change + X}.
  - Only the tower can complete it, since it must sign for c.
  - It confirms as a child while the parent is unconfirmed.
  - The member's loss is at most X.
- **Its faults:**
  - **The tower is paid even when no bump was needed.** The template stays valid after the parent confirms, while the 240-sat P2A is unspent.
  - **One rate per template**, since SIGHASH_ALL fixes the fee. Several templates over coins of graded value would be **several pre-signed rates**, which owner decision 3 and register row 193 forbid on payouts.
  - **It races the member's own sweep** of o_m.
  - **It adds an output that pays someone other than the member** to what a tower holds. That breaks `watchtower.md` 1's invariant ("every output of everything it holds pays the member's `payout_script`") and needs a new signer purpose.
- **Rejected forms.** SIGHASH_SINGLE|ANYONECANPAY or ALL|ANYONECANPAY on o_m lets anyone who has seen the signature take X: it becomes public at the first broadcast.
- **Verdict:** a later option (D-towerfee-9), not the default.

---

## 5. Independence and the market

### 5.1 Independence

**D-towerfee-10.**
- **The tower defends the member against the host, so it is never the host.** A fee-paying tower MUST NOT be the member's host or run by its operator. The default tower offered at joining is chosen accordingly. This is OQ25 as the brief states it ("the default tower is never the member's own host") and the design-decision register's row 106 ("the default tower is run by no host of the member"). The triage document holding OQ25 was not found on main or any branch; this study takes the brief's wording.
- `watchtower.md` 7.2's test applies: a tower keyed by the host, or marked by the person as the host's, does not count. A host-run fee tower would simply not pay, which is useless but harmless.
- **At least two towers of different operators** (`watchtower.md` 7.1). The fee-paying role may sit on either.

### 5.2 Two towers and one child slot

Two honest towers on one parent would evict each other's children and pay each other up: a bidding war with no attacker. **The rule:**
- A tower never evicts a child that already gets the parent mined at its own target rate. This is 6.4a's "no contest", applied by the tower.
- The member's order names a **role**:
  - the **primary** acts at once;
  - the **backup** acts only after the parent has stayed out of `CLIMB` (2) blocks it would fit in, with no adequate child seen on two servers.
- The member's own wallet applies the same rule to a tower's child: an adequate tower child is no contest, so the wallet does not evict it.

### 5.3 The market the owner describes

- **A wallet company's tower serves members of other LSPs.** A company that also runs an LSP sells its fee-paying tower to members of *other* hosts, never to its own LSP's members (5.1). Its own members buy from another company. Discovery is `watchtower.md` WT-4. `tower_terms` advertises the service (7.1).
- **The cartel risk.** Two companies serving each other's members could collude. The wallet shows each tower's operator and asks for two operators with no declared tie to the member's host. Beyond that, the member cannot detect collusion, which is the trust stated in `watchtower.md` 7.2.
- **The LSP's own reputation and anti-griefing layer is a different service, protecting the other party.** It is HTLC endorsement or reputation signalling and the jamming mitigations of the Lightning research (upfront fees, reputation buckets) [U]. It protects the host's liquidity against jamming by members and peers. It may be run by the same company, for its own LSP, but:
  - with its own keys, processes and data;
  - it never reads the member-serving tower's orders, receipts or blobs. Those would tell the host which members are covered (`watchtower.md` 9) and when they pay;
  - a member's standing in it never changes what a fee-paying tower does for that member.

  (D-towerfee-11.)

**Rationale.** The two services face opposite ways: one defends the LSP against its users, the other defends users against the LSP. Running them on one data set would hand the LSP the coverage map that BOLT 13's keying and `watchtower.md` 9 work to hide.

---

## 6. Privacy

| What | Today's blind tower | Fee-paying tower, minimised (D-towerfee-12) |
|---|---|---|
| **Before any trigger** | Session, timing and count of stores, sizes (9) | The same, plus the order's existence and the budget's size. Paying through blinded tokens (Chaumian e-cash) would separate the Lightning payer from the session [U: no such design here yet] |
| **The parent** | Learnt at a breach | **Bump-only order:** encrypted under SHA256(parent txid), locator its first 16 bytes, exactly as a state blob (2.1). Learnt only when the parent appears. A host-run tower knows payout txids early, as it knows commitment txids: 7.2's caveat, unchanged |
| **Publishing a payout for an absent member** | Not done (2.6, opt-in, off) | **Cannot be blind.** The tower must act at height E without a txid trigger. A key derived from the funding txid is public from the funding's confirmation. So it costs 2.6's privacy (path, amounts, `payout_script`). A member may choose bump-only (blind) or publish-and-bump (2.6) |
| **Claims** | Learnt when the host's commitment confirms (#310 6.2) | Nothing new: the order rides in the claim blob |
| **On chain** | Nothing of the tower | **The tower's child links its coins to the parent.** Chain analysis can cluster "bumped by the same operator". Fresh change scripts help; reuse of the float's change chain does not. Stated, not solved |
| **Accounting** | None | Per-session books, which the tower already links. Never shared with the LSP layer (5.3) |

---

## 7. Protocol

These are additions to `watchtower.md` 3, proposed. **Every number (message kind, record type, blob record kind, journal record) is taken under the numbering rule when built.** This study takes none.

### 7.1 Terms

`tower_terms` gains:
- `bump_service`: a bit set of payout, claim-top and tree-on-order;
- the price model and unit;
- the per-incident ceiling, the per-session 30-day ceiling, and the rate ceiling;
- the free tier's daily remaining capacity;
- the roles it accepts.

`price` stays 0 for storage.

### 7.2 The order (member to tower)

A **bump order**, per parent, signed by the session key over a tagged hash of its own (`gazpacho/tower-bump-order`). Encrypted as a state blob keyed by the parent's txid for bump-only; in the clear inside 2.6's payout blob for publish-and-bump. It carries:
- the parent's txid, its P2A vout, its vsize and fee;
- the kind (payout, claim top, tree step);
- dated or not, and the deadline height;
- the stake S;
- the per-incident cap and the preset (share, sat limit, rate ceiling, blocks stuck before raising; #344);
- whether the tower may end a two-server-reported hold, and up to what;
- the role (primary or backup);
- `retain_until`.

**The tower checks before acknowledging:**
- the parent is one 3.4 allows;
- for a payout, the 2.6 checks (lock time E; every output a 34-byte P2TR script or a P2A).

The acknowledgement is signed, as `stored` is. It reserves budget; it does not spend it.

### 7.3 Proof that the tower paid

A **bump receipt**, sent when a child confirms and kept until `retain_until`:
- the session, the parent's txid, the child's txid, the fee the child paid, and the block hash and height;
- a signature by the **key of the child's tower input** over TH(`gazpacho/tower-bump-proof`, session ‖ parent txid ‖ child txid) (BIP 322 style). It proves that this tower controlled the coin, so no tower can claim another's child;
- the tower's static-key signature over all of it.

**The member's wallet checks on its own chain view** that:
- the child confirmed;
- it spends the parent's P2A;
- its fee is as stated;
- the proof verifies.

Only then does it accept the debit. A receipt that fails is logged against the tower (TF-10's member side) and the tower is shown as "billing disputed".

### 7.4 What the wallet shows

- **On the payout or claim:** "Confirmed with a fee top-up from *tower name*: 2,340 sat, paid from your tower budget (transaction …)". Or "held: your tower is paying up to 12,000 sat to end it". Or "your tower's budget for this is used up".
- **In the tower list:** "pays fees: payouts, claims", budget left, last receipt, disputes.
- **`tower_status`** gains the budget left and the open incidents, so the liveness check also shows the service.
- **The attention codes:**
  - TF-3, TF-5 and TF-6 surface to the person;
  - the rest are logged notices;
  - a TF-10 refusal on a payout the person counted on is `important`.

---

## 8. Upstream

### 8.1 What upstream has

Read at upstream `main`, commit `50f7fa13` (the imported commit; upstream `main` had not moved by 2026-12-21) [C-up]:
- **A funded bumper wallet.** The standalone watchtower takes `--bump-wallet NAME`, a bitcoind RPC wallet "the CPFP fee-bumper draws UTXOs from". Its comment calls it "the design's 'client-funded bumper' realized as the WT's own RPC wallet". Keys live in bitcoind on the tower host (`tools/superscalar_watchtower.c`).
- **CPFP through P2A** on what it broadcasts: penalties (which upstream gives an anchor, unlike Gazpacho's P2) and factory-node responses. A pre-signed parent goes "alone when it pays enough, else as a package with a CPFP child on its P2A anchor" (`src/watchtower.c` `watchtower_send_presigned`; `include/superscalar/cpfp.h`). Without a wallet, it falls back to an anchor-only child.
- **A deadline-aware budget:** 50% of the penalty's value (`--bump-budget-pct`), at most 50,000 sat per bump (`--max-bump-fee`), escalating toward the CSV deadline (`htlc_fee_bump`). A re-bump replaces the tower's own earlier child.
- **A schema with pre-signed children:** `wt_responses.fee_bump_anchor` ("pre-signed CPFP child TX hex if applicable"), `fee_bump_budget` and `fee_bump_deadline` (`docs/watchtower-trustless-schema.md`). The loader discards the budget and deadline columns (`(void)fee_bump_budget_sat; (void)fee_bump_deadline_height;` in `wt_hydrate_row_cb`), so the pre-signed path is not used.
- **Who it serves:** the LSP writes `watchtower.db`. It is the LSP's tower, not a service for members.

**What upstream does not have:**
- payouts at E bumped for members;
- per-member orders, budgets or caps;
- payment for the tower;
- proof of payment;
- a fresh txid each block or any cycling defence;
- detection on two independent servers;
- independence rules;
- coordination between towers.

**Upstream issue #320** ("Pre-Sign Pool", open, an RFC) sets the opposite goal: "No fee opex for WT operators — users pre-sign all fee levels; WTs never fund a TX from their own pocket". It also mentions `SIGHASH_ANYONECANPAY` sibling substitution for fee laddering, which #347 rejects for rungs because an added input can be double-spent away.

### 8.2 The draft issue

`docs/design-2026-12/drafts/upstream-issue-towerfee.md` holds a draft for the owner to post himself. Nothing has been posted, commented or opened on any repository other than this one.

---

## 9. Decisions

Each is tentative, for the owner and review. All rest on tentative owner decisions of 2026-12-07 and the owner's direction of 2026-12-20.

- **D-towerfee-1** `[OPTIONS] Payouts at E are the first thing a tower pays for` — position: open point 49 and B-28 leave a late host able to replace an absent or coinless member's payout for the price of out-paying a 240-sat anchor child. Options: none (today); a tower bump on payouts; also tree steps. Choice: payouts, bump-only by default and publish-and-bump by opt-in (2.6). The P2A is already open, so nothing new is exposed. Revisit if signet shows occupants on payouts more often than the free tier can afford.
- **D-towerfee-2** `[OPTIONS] A tower on the claim's top-rung hook` — position: #347 D-wayout-3 proposes the hook; a child must pay about 0.93 × (p − 330) before it adds rate (1.3). Options: none; paid insurance via the hook; a tower-keyed anchor (only named towers attach; +43 vB and 330 sat per tower). Choice: paid insurance via the P2A hook, only if D-wayout-3 is adopted, sold as a cap the member buys. The member's balance-backed rungs come first. Revisit if D-wayout-3 is dropped, or signet shows occupants on claims.
- **D-towerfee-3** `[CRITICAL] A tower never pays a host obligation` — position: the designer puts the forced exit's fees on the host (1143/26). Options: let towers bump any P2A they see; restrict them to the ordering member's own path and to payouts. Choice: restrict; never the host's forced exit, router path, commitments or HTLC-timeouts. Otherwise towers subsidise late hosts (D5). Revisit never before mainnet.
- **D-towerfee-4** `[DEVIATION] Penalties stay anchorless, against the owner's "P2A on everything a tower might publish" (16h item 6)` — position: `exit.md` P2 and OD-35 (b) already keep them anchorless. Options: keep (b); a top-rung P2A (OD-35 (c)); a top-rung tower-keyed anchor. Choice: keep (b). A P2A gives the cheater a slot and removes P1's unpinnable own-output bump; the ladder already spends up to the whole swept value. Revisit with OD-35 (c)'s regtest pinning test, and with the tower-keyed variant if small penalties prove material.
- **D-towerfee-5** `[OPTIONS] How the tower signs` — position: the owner names three forms. Options: (a) hot wallet; (b) pre-signed children; (c) hybrid. Choice: (c). A policy signer separate from the broadcaster signs live with fresh txids (5.4) and hands over a short pre-signed ladder at arming. A breach of the broadcaster burns at most that ladder. Pure (b) is no cycling defence and commits a coin per registered parent. Revisit if a signer outage is seen to stall incidents, or if sponsors or ephemeral anchors change the trade.
- **D-towerfee-6** `[OPTIONS] Caps and give-up rules` — position: the owner wants budgets that cannot be drained. Options: one cap per incident; caps per incident, per member and per operator. Choice: all three. Payouts follow the member's #344 preset; no auto-escalation on seen evictions; push at the cap. Revisit with signet counts of TF-1 to TF-4.
- **D-towerfee-7** `[UNCLEAR] Does a tower end a hold by itself?` — position: the fee study and rule (iv) never outbid a hold automatically from the member's balance; a tower pays from its own coins. Options: never; within the per-incident cap when two servers report the hold; only if the person opted in. Choice: only if the person opted in, up to a cap they set. The default is off, since D1 makes the tower pay about 3.5 times. Revisit when the owner answers D-solospec-13.
- **D-towerfee-8** `[OPTIONS] Who pays the tower` — position: the owner wants wallet companies selling layered services. Options: subscription; per-rescue; reimbursement; prefunded budget. Choice: prefunded budget as the accounting base, sold as a subscription, with a capped free tier for payouts; per-rescue as an add-on. A member's spend never exceeds what it funded (D4). Revisit when a real operator prices it.
- **D-towerfee-9** `[DEVIATION] Reimbursement from the rescued amount` — position: `watchtower.md` 1, "every output … pays the member's `payout_script`". Options: none; a member-signed SIGHASH_ALL child template paying the tower at most X; ANYONECANPAY forms (rejected: anyone takes X). Choice: later, not now. It is paid even when unneeded, has one rate per template (owner decision 3), races the member's sweep, and needs a new signer purpose. Revisit with sponsors or if prefunding proves a barrier.
- **D-towerfee-10** `[CRITICAL] Independence` — position: OQ25 as briefed; the register's row 106. Options: any tower; never the host; never the host and two operators. Choice: never the host or its operator, and two towers of different operators. A company's fee tower serves other LSPs' members only. Revisit if hosts are seen running towers under other names.
- **D-towerfee-11** `[OPTIONS] The LSP's reputation and anti-griefing layer` — position: the owner's layered services. Options: one service and one data set; separate services. Choice: separate keys, processes and data; no flow of member-tower data to it. Revisit never; it is the coverage-map leak of `watchtower.md` 9.
- **D-towerfee-12** `[OPTIONS] Privacy` — position: today's towers are blind until a breach. Options: plaintext orders; bump-only orders keyed by the parent's txid; publish-and-bump with 2.6's cost. Choice: bump-only by default; publish-and-bump by opt-in, with 2.6's warning. Revisit if a blind publish becomes possible.
- **D-towerfee-13** `[OPTIONS] Two towers and one child slot` — position: TRUC allows one child. Options: free-for-all; leader election between towers; the no-contest rule plus a primary or backup role in the order. Choice: the last; no tower-to-tower protocol. Revisit if signet shows towers evicting each other.
- **D-towerfee-14** `[OPTIONS] Proof of payment` — position: the member must be able to check every debit. Options: the tower's word; a chain check plus a coin-key proof and a tower signature. Choice: the last (7.3). Revisit if BIP 322 tooling is unavailable to the signer; then a tagged Schnorr signature by the coin's key.

---

## 10. What changes where (by later PRs; nothing changes here)

| Where | What |
|---|---|
| `spec/watchtower.md` 1, 10, 12, 14 | "Holds no coins, never adds a child" becomes "holds no key of a member's; MAY hold its own coins and add a child on a P2A of an allowed parent (3.4)". The bump order and receipt go in 3. Caps go in 11. The invariant of 1 is kept (D-towerfee-9 not adopted) |
| `spec/exit.md` 5.4, 6.4, 6.4a, open point 49 | Open point 49 answered by D-towerfee-1. The no-contest rule covers a tower child. Penalties unchanged (P2) |
| `THREAT-MODEL-2.md` B-10, B-28 | Mitigation: a fee-paying tower; status PLANNED |
| `local-api.md` 11.4, 20.2.1 | TF-3, TF-5, TF-6 and TF-10; the tower list's service and budget fields |
| A new tower signer purpose | 2.3's policy, in the shape of `signer/tower.c` |
| `CLAIM-WAYOUT.md` D-wayout-4 | Answered by D-towerfee-2 if D-wayout-3 is adopted |

**Tests owed, each asserting amounts, written failing first** [R]:
- **TF-T1.** A late host replaces an absent member's payout with its commitment. With a fee-paying tower, the payout confirms and the member receives its capacity, to the satoshi. Without one, it receives b.
- **TF-T2.** A 1,000-vB occupant on the payout. The tower evicts it only with the hold opt-in on and two servers reporting it, and spends at most its cap.
- **TF-T3.** Cycling aimed at the tower's child for 20 blocks. The tower's on-chain spend is 0, and the attacker's is at least the sum of the tower's evicted bids.
- **TF-T4.** A disclosed pre-signed child re-sent after the parent confirmed. The tower's loss equals that child's fee and no more. Every other rung is invalid.
- **TF-T5.** Two towers on one parent. Neither evicts the other's adequate child. Exactly one child confirms.
- **TF-T6.** An order for the host's forced-exit step is refused (TF-10), and nothing is signed.
- **TF-T7.** The signer refuses: a child with a non-tower output, a fee over any cap, a rate over the estimate rule, a second live child on one parent.
- **TF-T8.** A receipt with a wrong fee, or a coin proof by another key, is refused by the member's wallet, and the debit is not accepted.
- **TF-T9.** A member with a 10,000-sat budget and five incidents. The tower's total spend on that member is at most 10,000.

---

## 11. What this study did not check

- **No regtest run** of any bump, occupant or re-send in this study. Every size and cost is reasoned from the specs' own figures ([R]).
- **The 153-vB child** assumes one P2TR coin. A P2WPKH coin is larger. Upstream sizes its child at 264 vB for its own input shapes.
- **HTLC endorsement and the jamming literature** are named, not read here [U].
- **Blinded-token payment** is named as a direction only [U].
- **The triage document holding OQ25** was not found on main, on any branch or in the reference documents. The rule is taken from the brief and from register row 106.
- **The upstream wallet repository's issues** cited by #320 (`superscalar-wallet` #10, #28) were not read.
