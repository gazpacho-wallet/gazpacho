# Fee-paying watchtowers through P2A, the wallet's built-in tower, and the LSP service layer (for the owner)

Design study, 2026-12-21, job `towerfee`, **revised the same day (rounds 1, 2 and 3)** after two reviews and three rounds of re-checks (section 15 maps round 1's findings to their fixes, section 16 round 2's, section 17 round 3's), and after the owner's directions of 2026-12-20 (section 0.1). **SAFE lane, documents only.** It proposes rule changes (D-towerfee-1 to D-towerfee-27). It changes no spec, code or test. Proposed, for the owner and for review.

**Built on tentative owner decisions (2026-12-07), to be compared with the owner's final answers, and on the owner's directions of 2026-12-20.** It also leans on two studies that are still open drafts:
- the claim way-out study (`CLAIM-WAYOUT.md`, PR #347, branch `claim-wayout`, **as revised in its rounds 1 and 2**, head `262f0219` (round 2 changed the balance-backing cap X_abs and the FDT wording, and nothing used here)): its hooked TRUC twin of the top rung (D-wayout-3), every claim rung TRUC (D-wayout-14), its OD-35 pinning and cycling analysis (its 4.5), the helper's budget and fresh-child engine (D-wayout-4) and its reconciliation with this study (D-wayout-18). Both reviews of #347's first draft were NACKs (`rev347a` H5 and M1, `rev347b` M5 and M6); this study uses the hook **only as #347's rounds 1 and 2 now allow it**: not in the default package, adopted only after that analysis is reviewed and regtested (2.4);
- the payout fee study (`PAYOUT-FEE-SETTING.md`, PR #344, branch `fee-study`; its presets, D-feestudy-1).

If either changes before it merges, sections 1, 4 and 5 must be checked again.

**What the specs say today.** `spec/watchtower.md` 10: "a tower never pays a fee, holds no coins, and never adds a child: penalties carry no anchor (`exit.md` P2)". `spec/exit.md` open point 49 (D-cyclefix-6) leaves "a tower-funded bump for payouts" to the owner. `THREAT-MODEL-2.md` B-28 (a late host outbids or pins the payout after E) says "a tower-held bump is not specified", and HH-7l keeps B-28 UNKNOWN until that row is answered. `docs/ROADMAP-1.0.md` 1 places "watchtower services (mode D)" after 1.0; the owner's direction 4 moves the fee-paying tower into 1.0 (section 13).

**Scope.** As #310 and #347: the first milestone's advanceless design-2 trees (tree T and the solo tree). The timed layer (`full-scope/03`) needs its own pass.

**Marks.**
- **[S]** The designer's posts (Delving Bitcoin topics 1143 and 1242), as quoted in the specs cited.
- **[C]** Spec or code on main at `b6783e15`.
- **[C-up]** Upstream SuperScalar code at its `main`, commit `50f7fa13` (the imported commit, `core/superscalar/IMPORT.md`), read 2026-12-21.
- **[#310]**, **[#333]**, **[#344]**, **[#347]**: carried over from those studies (#347 at its round-2 head `262f0219`), not checked again.
- **[R]** Reasoned or computed here.
- **[U]** Not checked at a primary source.

---

## 0. The answer, in plain words

**A tower can safely pay fees with its own coins, through P2A, on what it publishes.** It holds keys to its own coins only, never to a member's, so it still cannot steal or redirect anything of the member's. What it adds is money, and money can be drained, so the design is mostly about who holds the money and how far each attack can drain it.

**What money cannot do: close the late-host race (B-28).** A late host replaces the member's payout with its own commitment, which pays the member b instead of its capacity. A tower's spend is capped, and the host's gain G (capacity less b, plus the spare) is usually far above any cap. So a capped tower only **raises the host's price**, from about 240 sat (the anchor-only child) to about the tower's cap. A tower with all of G ready would make a rational host stop, but then a host that merely wants to hurt can push the tower to burn about G at no cost to itself. **What closes B-28 is a design element, not a budget: LH-1, the late-commitment leaf** (1.4). The host's own output on its commitment gets a member-only leaf from a fixed height. A host commitment that confirms late then pays the member the host's share as well, so winning the race gains the host nothing. The member's sweep is pre-signed and anchorless, so any tower can publish it without spending a sat. LH-1 changes the channel's scripts, so it is the owner's call (D-towerfee-15, [CRITICAL]).

**Two parts, which together handle every known attack except three gaps** (section 2; owner direction 1). Exactly (round 2; rev348a M-R1, rev348b M-R2):
- **What they close** (a rational attacker stops, since it gains nothing once a tower pays): the payout hold, pin and occupant at E, and the stall of a step on the member's own ordered path, each up to the order's cap (about 1,167·r per incident; above the cap the payout waits for fees to fall and no balance is lost); claims of a member with a balance, through the built-in tower's balance-backed rungs, up to the backing X = min(balance, k·p, X_abs); and B-28 for the host's side of the channel, **only if the owner adopts LH-1**.
- **What they only raise the price of:** B-28 without LH-1 (from about 240 sat to the tower's cap; MITIGATED up to the cap); the pure griefer, who still drains up to the cap once per incident, bounded per incident, per member, per pool and per factory output; and the claim through the hooked twin (only after #347 D-wayout-3), a deterrent costing the helper about 1.09 × (p − 330) that rescues nothing for the member.
- **The three gaps:**
  1. **The claim floor for an away member with no coin and no balance backing.** A host that closes into a fee stretch can make the payment worth less than block space; "the payment may be lost to the market" (#310's floor, #347 D-wayout-12). What closes it: balance backing (#347 D-wayout-1, off by default) for a member that has a balance, up to X. **Nothing closes it for a member with no balance**; the hook only deters. D-towerfee-26, [CRITICAL].
  2. **The spare under B-28**, even with LH-1. Nothing closes it yet: a late leaf on the spare's competing spend, or a spare payout that does not conflict, are the candidates; until then the payout bump's cap covers it only when the spare is small. D-towerfee-16, [UNCLEAR].
  3. **B-28 itself, unless the owner adopts LH-1.** Only LH-1 closes it (D-towerfee-15, [CRITICAL]); LH-1 costs the honest host D_late + S_host blocks on `host_force_by`, and its whole `to_local` if its sweep is not confirmed by L (1.4, D-towerfee-27).

The two parts:
- **The external fee-paying tower**, run by a third party (often a wallet company). It covers the member who is **away or has no coin**. For that member it must **broadcast**, not only bump: it publishes the payouts from E (the opt-in payout blobs of `watchtower.md` 2.6), the claim ladders it already holds (#310), the late-commitment sweep (LH-1), and the member's ordered tree steps, each with a child from its own coin where needed. It submits each parent with its child as a package, so a parent below the mempool minimum in a spike still relays.
- **The wallet's built-in tower**: the member's own desktop or home node acting as its tower, funded from the member's own wallet coin or its balance backing. It holds the member's keys, so it adds what no third party can: the own-output bump that nobody can pin, live-signed claim rungs backed by the balance (#347 D-wayout-1), and children with no billing at all. It covers the awake or at-home member, and it is the first line for claims.

**What each part bumps** (section 1):
- **Payouts at E: yes, first.** They already carry a keyless P2A, so a tower's child opens no new handle. Against a hold (the free pin), a tower with about 1,167·r sat ready ends it.
- **Claims:** the built-in tower first (balance-backed rungs, or a child on the claim's own output, which nobody else can spend). An external tower through the hooked TRUC twin **only once #347 D-wayout-3 is adopted**. That buys little: a helper must spend about **1.09 × (p − 330)** (more than the payment) before its child beats the plain top rung (1.3). It is a deterrent the member pays for, not insurance that makes it whole: at the top rung the member receives 330 sat either way.
- **Tree steps: only on the member's signed order.** Never the host's forced exit: that is the host's obligation (1143/26).
- **Penalties stay anchorless** (OD-35 (b)).

**How the external tower pays** (section 3). A policy signer, separate from the broadcaster, signs children live at the current rate with a fresh txid each block. A short pre-signed ladder handed over at arming covers a signer outage. **Every child it has ever broadcast can be re-sent** after the parent confirmed alone, so the exposure is the highest fee broadcast per incident. **A re-sent child is never billed to the member:** a debit is valid only for a child confirmed in the same block as its parent, and at most at the fee of the tower's latest child before that block (8.3).

**Per attack** (section 4; owner direction 2): a table of what a tower must have ready to defeat each attack outright, what bounds it, whether a rational attacker stops, what a griefer can still drain, who holds the money, and the absent-member case.

**Who pays** (section 5). Two models, and the invariant is stated for each:
- **strict prefund:** a member's spend never exceeds what it paid in (no pooling, no insurance);
- **pooled cover** (subscription, the provider's reserve; owner direction 3): a member's spend may exceed what it paid, bounded per user, per incident and per pool. A sybil's drain is bounded by the pool's caps times a miner's share. The free tier is bounded per factory output on chain, not per session.

If the reserve's provider is also the member's LSP, **a second independent tower is required** (5.4).

**Orders the tower can check and reserve for** (section 7). A blind bump-only order cannot be checked or provisioned. So each order has a small **readable header**: the kind, the role, the cap and an end-height bucket. The rest is checked at trigger time, failing safe (refuse and log, never pay). Payout orders for an absent member are readable anyway, since publishing them costs 2.6's privacy.

**Day one** (section 13; owner direction 4). Fee-paying towers are in the first release for real money (1.0). The build plan is ten pieces with tests first. LH-1's script decision comes before the owner's go-ahead for design 2 (P-9), and its build in P-7. The rest is built after the payments signet run (P-10), in the safe-exits step, with its own signet set before 0.9. The spec changes start with `watchtower.md` 10, which today says "a tower never pays a fee".

**Every known attack is detected, logged and alerted** (section 9; the owner's rule), on a chain fact or on two servers not run by the host's operator.

### 0.1 The owner's directions (2026-12-20)

- The tower "could have its own coins, its own ready-to-pay wallet, or presigned transactions". Wallet companies run LSP platforms with layered services: reputation and anti-griefing for the LSP, and fee-paying towers for members.
- **1.** Design both the external fee-paying tower and the wallet's own built-in tower part (a desktop or home node acting as the member's own tower, funded from the member's wallet coin or balance backing), so that together they handle every attack. Section 2.
- **2.** A table, per attack: the amount a tower must have ready to defeat it outright, what bounds it, whether a rational attacker then stops, what a griefer can still drain, who holds the money, and the absent-member case. Section 4.
- **3.** The wallet-provider reserve model: a wallet maker funds a pooled tower reserve sold as a subscription, with per-user bounds. If the provider is also the member's LSP, a second independent tower is required. Section 5.3, 5.4.
- **4.** Fee-paying towers are day one: in scope for 1.0, with a build plan and a place on the roadmap (after the payments signet run unless stated otherwise), and the spec changes it needs. Section 13.
- Every known attack is always detected, logged and alerted. Section 9.

---

## 1. What a fee-paying tower can bump

### 1.1 The rules every bump meets (TRUC, 1p1c, P2A)

[C: `exit.md` 5.1 to 5.5; R]
- **One child.** A TRUC (version 3) parent has at most one unconfirmed child, of at most 1,000 vB. A new child replaces the old one by **sibling eviction**. It must pay at least the occupant's fee plus the incremental relay fee on its own size, at a higher package rate.
- **Confirmed coins only.** A TRUC child has no other unconfirmed ancestor, and 1p1c relay takes one parent and one child. So a payer needs **one confirmed coin per concurrent incident**. A child's change cannot fund the next child until it confirms.
- **The child's size.** A P2A input, one P2TR coin in and one P2TR change out: **153 vB** (`exit.md` 5.3, [X7]). It spends the 240-sat anchor as well as its coin, so the payer's own outlay is the child's fee less 240 sat.
- **Who else can attach.** Anyone can spend a keyless P2A. The member can also bump from its own output in a payout or claim (`exit.md` 5.3), a member-only handle. Under TRUC both compete for the same single child slot. Only on a parent with no P2A (the plain claim rungs) is the member's own-output child the only possible child.
- **Mining by chunk.** A parent that pays its own rate forms its own chunk, so a low-rate child cannot drag it down (`CLAIM-SAFETY.md` 1.1) [C].
- **Below the mempool minimum.** In a spike, a TRUC parent at R (0.1 sat/vB by default) is refused alone everywhere. It enters only as a 1p1c package whose child pays enough. **So a payer must hold the parent's bytes and submit parent and child together** (`submitpackage`). A tower that waits to see the parent in mempools never sees it in a spike (rev348b H2).

### 1.2 Target by target

| Target | Handle today | A tower's child: new surface? | Pinning | Cycling | The competing spend | Verdict |
|---|---|---|---|---|---|---|
| **Payouts at E** (6.4, 6.4a) | Keyless 240-sat P2A; the member's own-output bump | **None.** The P2A is already open to anyone | An occupant of up to 1,000 vB holds a coinless member "for free until fees fall to about a quarter of their highest level" (6.4a). A keyless tower ends it for about 1,167·r − 242 against an occupant (sibling eviction through the P2A) and 1,167·r − 226 against a pin (6.4a); 1,167·r − 462 is the built-in tower's own-output child against an occupant (round 2, rev348b L-R1) | Cost only: an evicted child is never mined, and each stalled block costs the cycler at least the tower's child fee (3.4) | **Contested by the host's conflicting spend**: its next tree transaction, or at the channel output its commitment (B-12, B-28). A capped tower raises the host's price to its cap; it does not close the race (1.4) | **Yes, first, with publication from E** (D-towerfee-1) |
| **Claim, hooked TRUC twin of the top rung** (#347 4.5, D-wayout-3, round 1) | None today. With the twin: a 240-sat P2A on a second, TRUC version of the top rung, held only by named helpers | The twin is #347's surface. The tower adds none beyond it and uses it only as #347 allows (2.4) | Before a helper acts, none: the twin is not in mempools. After, an occupant (at most 1,000 vB under TRUC) on the twin also blocks the plain rung's re-push, so a host can hold the claim at the twin's rate (p − 570)/165 until the helper evicts it (#347 4.5) | Cost only, **on the added fee**: the twin pays its own fee and stays, and towers re-push the plain top rung over a lone twin. The helper re-bids a fresh child every block (#260's engine) under a per-incident budget (#347 4.5, D-wayout-4) | None: the claim's input has no other spender during D (#310 1.2) | **Only after D-wayout-3 is adopted** (#347's review and regtest owed); a deterrent the member buys (D-towerfee-2); weak value (1.3) |
| **Claim, plain rungs** (#310 5.1) | None from outside; the member's own output on the claim | Not open to a tower: no P2A | None: the member's own-output child is the only possible child | None | None during D | **The built-in tower's** (2.2): balance-backed rungs, or a live child on the claim's own output |
| **Late-commitment sweep (LH-1, proposed)** | — (new) | None: it is anchorless and spends only the host's `to_local` through the member's late leaf | None: no other spender of that output in its window | None | On a late commitment, none: the host's delay path matures only later. On an honest one, the host's own sweep has S_host blocks alone first; after L the member's leaf is open and the host can lose its whole `to_local` (1.4, D-towerfee-27) | **Publish only**; no fee money needed (D-towerfee-15) |
| **Tree steps** | Keyless 240-sat P2A on every step; nSequence 1 | None (P2A already open) | As payouts | Dated for the host's paths, which are the host's to pay (5.4 scope since 2026-12-19); for the member's drop or leave-alone, the member's | Sibling and parent steps; the host's own path | **Only on the member's signed order**, never for the host's forced exit (D-towerfee-3) |
| **Penalties** (CH-17, P1, P2) | None: the ladder only, and the unlocked member's live rung or own-output child | **A P2A would be a new surface, owned in practice by the cheater**, the party racing the penalty against its own `to_self_delay` | The cheater fills the slot; P1's "cannot be pinned by anyone else" is lost | Would only remove bumps (P5) | The cheater's own delayed spend | **Stay anchorless** (D-towerfee-4, OD-35 (b)) |
| Member's commitment, HTLC-success | Member-keyed anchors (CH-2, CH-25) | Not on an external tower (`exit.md` W2) | — | — | — | **The built-in tower only** (it holds the keys) |
| Host's commitment, host's HTLC-timeout | P2A or the host's keyed anchor | The host's to pay | — | — | — | **Never** (3.6) |

### 1.3 The claim hook: the corrected arithmetic

Round 0 priced the hooked top rung at p − 330 and called the break-even "about 93% of the payment". Both were wrong (rev348a M1, rev348b M1). With #347's round 1 the shape is (#347 4.5):
- the **plain top rung** stays, 152 vB, fee p − 330, rate (p − 330)/152;
- the **hooked twin**, 165 vB, carries a 240-sat P2A, so its fee is **p − 570** and its rate (p − 570)/165;
- a helper's 153-vB child with fee X (outlay X − 240, since it spends the anchor) makes the package rate (p − 570 + X)/318.

**Two baselines** [R]:
- **Against the twin's own rate** (what the child must beat to add anything at all to the twin): X > (318/165 − 1)(p − 570) ≈ **0.93 × (p − 570)**. That is 0.93 of the *hooked rung's fee*, not of the payment.
- **Against the plain top rung** (the right comparison: what the member already has without any hook): the package must beat (p − 330)/152. The helper's outlay T = X − 240 must exceed (318/152 − 1)(p − 330) ≈ **1.09 × (p − 330)**, plus the incremental relay fee on the package. That is **more than the whole payment** before the tower adds any rate (D-wayout-18 agrees).

| Payment p | Twin alone | Plain top rung alone | Child fee to beat the twin (outlay) | Outlay to beat the plain rung (child fee) | Child fee for 100 sat/vB (outlay) | For 200 sat/vB (outlay) |
|---|---|---|---|---|---|---|
| 10,000 | 57.2 sat/vB | 63.6 sat/vB | 8,744 (8,504, 85% of p) | 10,561 (10,801) | 22,370 (22,130) | 54,170 (53,930) |
| 50,000 | 299.6 sat/vB | 326.8 sat/vB | 45,835 (45,595) | 54,245 (54,485) | not needed | not needed (the plain rung pays 326.8) |

So the hook matters only for small payments in a stretch (#310: a payment of 10,000 sat could be waited out in up to 17% of 30-day lives in 2024–2026, 50,000 sat in 5.7%) [#310]. Even there a helper spends more than the payment. **At the top rung the member receives 330 sat either way** (`CLAIM-SAFETY.md` 5.1): a helper's spend rescues nothing for the member; it denies the host the payment. So it is **a deterrent the member pays for**, not insurance that makes the member whole (rev348b M2). The built-in tower's balance-backed rungs (#347 D-wayout-1: +58 vB on the same transaction, no child, nothing to pin or cycle) are far more efficient for a member with a balance. The hook is for a member with neither a balance nor its own node online.

### 1.4 The late-host race (B-28): what a tower can and cannot do, and what closes it

**The race** [C: `THREAT-MODEL-2.md` B-12, B-28, HH-7l; `exit.md` 5.5]. From E the host's latest commitment (and each tree transaction above it) is a valid conflicting spend of the output the payout spends. If the host's spend confirms first, the member receives b instead of its capacity and loses the spare. What the host keeps is **G**: the payout's amount to the member less b, plus the spare. For a typical member that is the host's whole side of the channel, far above any fee cap.

**What a capped tower does** [R] (rev348a H1, rev348b H1):
- Under RBF the host replaces payout + tower child by paying more than their combined fee at a higher rate. Its evicted bids cost it nothing.
- Against a tower capped at K, a rational late host pays about K + the payout's fee + the incremental fee, and keeps G − K. The tower's evicted children cost the tower nothing, and the member receives b.
- Round 0's "it closes B-28" was false. **A capped tower raises the host's price from about 240 sat to about K.** It closes B-28 only for a host whose G is below K.
- A host that keeps its commitment in mempools with a 1,000-vB child makes the tower outbid the whole package: H_8 = 14,404 sat at 10 sat/vB and 71,084 at 50 (`exit.md` 5.10a). Both are above the Normal preset's 12,000-sat cap.

**What a tower with G ready does** [R]:
- A rational host stops, since winning costs it more than G.
- But **a griefing host** (one that will lose G anyway) can bid up to G − ε and then stop. The tower's winning package then pays about G to miners, at no further cost to the host. So defeating B-28 with money needs about G ready per member, and exposes all of it to griefing. That is not a design; it is a pool the size of every member's capacity.

**The conflict response, when a tower does contest** (rev348a H1). Specified for the case where LH-1 is not adopted, or where the late sweep is not held:
- On a competitor reported by two servers (6.4a's rule), the tower re-submits payout + child as a **package RBF** against the competitor's package, within the order's cap.
- Above the cap it stops bidding, pushes its last child at the cap (a fresh txid where the old child is gone; the same bytes where it is still present, since a replacement needs the incremental fee) and raises TF-3.
- If the host's commitment confirms, the tower records b (`exit.md` 6.4a: "the host's commitment pays b") and stops.

**What closes it: LH-1, the late-commitment leaf** (proposed, D-towerfee-15, [CRITICAL] for the owner) [R].
- **The script.** The host's `to_local` on every host commitment (`channel.md` 4.3: a NUMS internal key, a delay leaf and a revoke leaf) gains a third leaf, `<member_late_pubkey> OP_CHECKSIGVERIFY <L> OP_CHECKLOCKTIMEVERIFY`, with **L = E + W − D_late − 1** (round 2: the − 1 corrects round 1's off-by-one, rev348a M-R2). W is the host's `to_self_delay` on its own commitment (the member's revocation window). D_late is the member's sweep window, proposed 144 blocks as #310's D.
- **The heights, exactly** (round 2). A commitment confirmed in block c: the host's delay path is valid in blocks ≥ c + W (BIP 68); the late leaf is valid in blocks ≥ L + 1 (nLockTime ≥ L). So the member has the blocks L + 1 to c + W − 1 alone, **c − E + D_late blocks**, and the host has the blocks c + W to L alone, **E − D_late − c blocks**. Round 1 (L = E + W − D_late, host deadline E − D_late − 1) gave the member at least D_late − 1 blocks and the honest host only 2 (rev348a M-R2, rev348b M-R1).
- **Why it closes the race.** A host commitment confirmed at c ≥ E lets the host spend `to_local` only from c + W. The member can spend it from L + 1 ≤ c + W − D_late. So the member has **at least D_late blocks alone** on the host's share, with no competitor, exactly as a claim has during D: nothing to pin, nothing to cycle. A late host that wins the race gets nothing of its own side. **G falls to the spare** (below), and a rational host has no reason to race.
- **The member's sweep** is pre-signed by the member for each host commitment (its txid is fixed when the member co-signs it), anchorless, with nLockTime L, paying the member's `payout_script`, its fee taken from the swept value. It is signed as a short ladder **stepped by nLockTime** (L, L + k, L + 2k, ... up to L + D_late − k, all inside the member's window for c = E), not by BIP 68 locks, which would count from c and could fall after c + W (round 2, rev348b L-R3). **Its top rung's fee is at most half the swept value**, as the penalty ladder's rule (CH-5). That is the member's own signer policy, which keeps an honest member's tower from paying miners most of the member's gain. **It does not bind a hostile member** (round 3, rev348b M-R3): the leaf needs only the member's key, so from block L + 1 the member can sign a sweep at any fee, up to the whole value. That needs the owner's penalty exception (Q2, 2026-12-17) extended to this sweep, under owner decision 3. Towers hold it as a state blob keyed by the **current** commitment's txid, the way they hold penalties for revoked ones. No tower ever pays a fee for it.
- **The honest host's cost** (corrected in round 2; rev348a M-R2, rev348b M-R1). Round 1 said the host must confirm by E − D_late − 1 and that `host_force_by` moved earlier by at most D_late. That was wrong: a host confirmed at E − D_late − 1 can spend its `to_local` from E + W − D_late − 1, and the member's late sweep could enter a block two blocks later, so the honest host had about 2 blocks alone and then a race, in the very fee conditions that made it late. The cost, stated:
  - **A sweep window S_host** for the host, proposed 144 blocks (#310's D; D-towerfee-25). The host must get its commitment confirmed **by E − D_late − S_host**, which leaves it S_host blocks alone on its `to_local` (E − D_late − c above), and must get its delay-path sweep confirmed **by L**.
  - **`host_force_by` moves earlier by D_late + S_host** (288 blocks, about two days, with the proposed values), not D_late.
  - **A new duty:** under LH-1 any `to_local` on any host commitment that is still unswept at L becomes the member's, however early the commitment confirmed. Today a host may leave it. The host's engine must sweep before L, and a tower that holds the late sweep publishes it at L + 1 for any such output.
  - **The host never answers a `close_request` by publishing after E − D_late − S_host** (`channel.md` 13.1); from then on the payouts are the exit.
  - **A host whose sweep is not confirmed by L can lose its whole `to_local`** (round 3, corrects round 2's "it can still keep about half its side or more"; rev348b M-R3). Against an honest member's ladder it can out-bid the rung final at that height and keep the rest; against a hostile member, who can sign a sweep at any fee, it has no protection. **This is a penalty on a late host, priced:** its stake is its balance on that commitment, about the capacity less b, the same size as the end-date penalty a late host already risks (`exit.md` 4.4 "Whom the end date deters"; KNOWLEDGE-BASE 9: "a member's balance b is safe whoever wins an end-date race"; what changes hands is the late host's penalty). The member's balance is untouched: the leaf is on the host's `to_local` only. It falls on a host that let both its deadline E − D_late − S_host and its S_host-block sweep window pass, as the designer's late host "risks loss of all funds still locked" (1143/26). Enforcing the cap by script instead (a host co-signed leaf with pre-signed capped sweeps) is option (a) of D-towerfee-27, for the owner.
  - **A different trigger does not help.** A script sees only absolute heights (CLTV) and the age of its own input (CSV), not the height its parent confirmed at, so the late leaf cannot be made void for an early commitment. A later L (S_host blocks later, keeping the host deadline at about E − D_late) gives the host the same S_host blocks but cuts the member's window for c ≥ E to D_late − S_host. The margin is therefore paid on `host_force_by` (D-towerfee-15, D-towerfee-25).
- **What it does not cover.** The spare: if the host's competing spend of the spare output is still valid after E, its own late leaf, or a spare payout that does not conflict, is needed (D-towerfee-16, [UNCLEAR]). Payment outputs on a late commitment keep #310's claim rules.
- **With LH-1 the tower's B-28 job is to publish the late sweep.** It does not bid against a host commitment while it holds that sweep. The commitment then pays the member b plus the host's share less the sweep's fee, which is 6.4a's "a competitor that pays the member more" (revssb N-L4). The tower bids only where it holds no sweep for that state (an old blob, or LH-1 not adopted), as above.

**Status for B-28:** a fee-paying tower alone makes it **MITIGATED up to the cap**, not closed. With LH-1 it is **closed for the host's side of the channel**, and open for the spare until D-towerfee-16 is answered.

**Rationale.** Payouts are where a tower's coin does the most for delay: their prepaid fee is small, the child supplies nearly all of it, and the P2A is already open. But money cannot outweigh a stake the size of the channel. Only a script that takes the stake away from the late host ends the incentive. This is the designer's inversion, "or else it risks loss of all funds" (1143/26) [S], applied to the commitment as well as the tree. Penalties already spend up to the whole swept value against a race the cheater cannot cycle; adding a slot there helps only the cheater (OD-35 (b)).

---

## 2. The two parts: the external fee-paying tower and the built-in tower

### 2.1 The external fee-paying tower

A tower as `watchtower.md` describes it (key-less towards the member), plus its own coins in a policy signer (3.2). Run by a third party, at least two of different operators (6.1). **It serves the member who is away or has no coin, and so it must broadcast** (rev348a H2, rev348b H2). Round 0's default, "bump-only, blind", never fires for an absent member: nobody else publishes the payout. The member is away, 2.6 publishing was opt-in and off, and the late host is the adversary.

What it holds and does, for a member who buys the service:
- **Payout blobs (2.6), on by default for the service.** It broadcasts every payout of the member's path from E, as **parent + child packages** (1.1), with a child from its own coin when the prepaid rate is not enough. 2.6's privacy cost applies: the tower learns the path, the amounts and the `payout_script` before any breach (7.1).
- **The claim ladders it already holds** (#310: two towers hold each ladder). It broadcasts them on schedule, as today. A tower named as a helper also holds the hooked twin, and acts on it only as #347 4.5 allows (2.4).
- **The late-commitment sweep** (LH-1), if adopted.
- **The member's ordered tree steps** (never the host's paths, 3.6).
- **Holds, ended by default up to the cap** under pooled cover. Under strict prefund, only up to the amount the person set when buying (D-towerfee-7, revised).

### 2.2 The wallet's built-in tower (the member's own node)

`watchtower.md` 8 already allows "the person's own keyed node": the wallet itself on an always-on machine. **This study makes it a designed part, the built-in tower**, run by the wallet on a desktop or home node. It holds the member's keys, so `watchtower.md`'s key-less limits do not apply to it. It is funded only by the member:
- **A fee account:** one or more of the member's own confirmed coins, in a separate account with its own keys. The node can sign children from it while the main wallet is locked. Its policy is the external signer's (3.2): only children on the member's own allowed parents, within the member's caps, at most one live child per parent, with fresh txids each block. It **cannot** spend channel keys or move the member's balance.
- **Balance backing** (#347 option (b′), D-wayout-1, opt-in): the extra claim rungs that spend the member's `to_remote` on the host's commitment beside the payment output, pre-signed and `SIGHASH_ALL`, so nothing can be pinned on or cycled out of them. Pre-signed at release, they work even if the node is off.
- **The own-output bump** on payouts and claims (`exit.md` 5.3, P1): a child spending the member's own output in the parent. On a plain claim rung nobody else can attach, so it cannot be pinned. On a payout it shares the TRUC slot with the P2A, and with a coin it out-pays any free pin. It needs the payout key, which is unlocked only while the wallet is unlocked (`exit.md` 5.3 "needs an unlock"). Whether a home node may keep a narrow bump key unlocked is D-towerfee-17, [UNCLEAR].
- **Everything an external tower publishes**, signed live: the payouts, the late sweep, the claim ladder (re-signed live at the estimate, avoiding the ladder's overshoot, #310 4.3), and the member's own commitment and HTLC-success (which no external tower may touch, W2).
- **No billing.** Its children are the member's own spends; receipts are not needed.

**What it cannot do:** act while off. A desktop that sleeps, or a home node behind a dead line, is the absent case, which is the external tower's.

### 2.3 How the two divide the work

| Situation | First line | Second line |
|---|---|---|
| Member awake, or its node online, with a coin or a balance | Built-in tower: own-output bump, fee account, balance-backed rungs | External tower as backup (role "backup", 6.2) |
| Member away, node off, coinless | External tower: publish-and-bump, the ladders, the late sweep | The second external tower (6.1) |
| Claim during a stretch | Built-in tower's balance-backed rungs (pre-signed, so they also work while away) | External helper via the hooked twin, only after D-wayout-3 |
| B-28 | LH-1's sweep, published by any of them | A capped bid (mitigation only) where no sweep is held |
| Host's forced exit stalled | The host (its obligation) | Nobody pays for it (3.6) |

**Residuals** (round 2; rev348a M-R1, rev348b M-R2). What neither part closes, as in 0:

| Residual | What is left | What closes it |
|---|---|---|
| Claim floor: an away member, no coin, no balance backing, the hook not adopted | The payment may be lost to a fee stretch (#310's floor, #347 D-wayout-12) | Balance backing up to X for a member with a balance; nothing for a member without one (D-towerfee-26) |
| The spare under B-28 | The late host keeps the spare, with or without LH-1 | Nothing yet; candidates in D-towerfee-16 |
| B-28 without LH-1 | The member receives b; the host keeps G less about the cap | LH-1 (D-towerfee-15) |

The two never bid against each other: the no-contest rule (6.2) applies to the built-in tower as well. An adequate external child is no contest for the member's node, and the other way round.

### 2.4 The claim hook: only as #347 now allows

[#347 4.5, D-wayout-3, D-wayout-4, D-wayout-14, D-wayout-18]
- **Not in the default package.** No tower acts on the hook until D-wayout-3 is adopted: #347's 4.5 reviewed, a regtest showing an occupant, a cycled child and a re-pushed plain rung behaving as stated, and the [U] on v2/v3 replacement answered.
- **Every claim rung TRUC** (D-wayout-14), the twin included. The 1,000-vB occupant bound depends on it.
- **The plain top rung stays**, and the twin goes only to named helpers. A tower holding only the ladder never receives the twin.
- **A helper broadcasts the twin only with its child**, as a 1p1c package that replaces the plain top rung, and only when the market is above the plain top rate.
- **The helper re-bids a fresh child every block** (#260's engine), under the per-incident cap (5.1). It stops at the cap. After it stops, a host can hold the claim at the twin's rate (p − 570)/165 (#347's "hooked twin, worst case"). So **a helper that starts must be funded to the claim's deadline**. Its order states the cap, and the helper reserves it before it acts (7.2).
- **Signals mapped onto the hook** (rev348a M5): TF-1 (the helper's child evicted) and TF-4 (a stale child back) are #347's S18 and S19 for the twin. TF-5 (left out) is #347's S6 rule applied to the twin's package. TF-2 (occupant) covers the twin's occupant.

---

## 3. How the external tower pays

### 3.1 The three options

| | (a) Hot wallet, live children | (b) Pre-signed children from the tower's coins | **(c) Hybrid (recommended)** |
|---|---|---|---|
| **What** | The tower signs a child at each tip, at the estimate or its climb, from a coin it picks | At arming the tower signs children at several rates; the parent's txid is fixed, so this is possible | A policy signer signs live, and hands the broadcaster a short pre-signed ladder at arming |
| **Keys online** | Yes: on an online machine | None on the broadcaster | On the signer only, not on the internet-facing broadcaster |
| **Fresh txid per block** (5.4 rules 1, 5) | Yes | No: one txid per rung, so it is "no cycling defence" (5.4, "Fixed-byte children") | Yes, while the signer is reachable |
| **Re-send exposure per incident** | The highest fee ever broadcast for that incident, unless its coin moves in the parent's own block | The highest disclosed rung | **The highest fee ever broadcast or disclosed for that incident** (live children and ladder alike) |
| **Capital** | One confirmed coin per concurrent incident, picked at the time | One coin **committed per armed parent**, since a child names its coin | **As (b) for armed parents** (the ladder names its coin), plus the live float |
| **Compromise** | The float is stolen | A thief of the broadcaster can only send disclosed children: burns, bounded | The float can be stolen only through the signer's policy (3.2). A thief of the broadcaster burns **the top rung of every armed incident's ladder at once** |

(Corrected in round 1, rev348a M2: live children are as public and re-sendable as pre-signed ones. A breach of the broadcaster burns one top rung per armed incident, up to 1,000 at once at a factory's E, not "at most the short ladder". The hybrid commits a coin per armed parent, not "as (a)".)

### 3.2 The signer's policy (option (c))

**Recommended** (D-towerfee-5). The signer is a separate process with no listening socket, in the shape of Gazpacho's own `signer/` (`watchtower.md` WT-8) [C]. It signs a child only if **all** of these hold:
1. The child spends exactly one P2A output of a parent named by an active order (section 7), plus tower coins only.
2. Every output pays a tower change script.
3. Its fee is at most the least of:
   - what is left of the order's per-incident cap;
   - what is left of the member's (or pool's) allowance (5.2);
   - what is left of the operator's daily cap, **counting every armed incident's highest broadcast fee as already spent** (3.3).
4. Its package rate is at most max(the climb's rate, 2 × the second-highest estimate of at least two fee servers not run by the host's operator). This is the wallet's own estimate rule (`exit.md` 6.4a step 3), so one lying server cannot raise the rate.
5. No other live child of the tower exists on that parent, and no other incident uses that coin.
6. The float never exceeds its configured size. Refills come only from a cold wallet, by the operator's hand, and each refill is logged.
7. Its sequence number in the incident's signed child log is one more than the last (8.3).

### 3.3 The re-send risk, precisely

[R]
- **Every child of one incident**, live or pre-signed, spends the same P2A and the same tower coin. So at most one can ever confirm. The worst case per incident is **the highest fee of any child anyone has seen, paid once**.
- **When a re-send hurts:**
  1. **Fees fell.** Someone re-sends a high child while a lower one would have done. The overpay is up to the difference.
  2. **The parent confirmed alone** (the tower's child was evicted or cycled, or another child carried it) **and its 240-sat P2A is unspent.** Any earlier child is still valid as a child of the confirmed parent and buys nothing: a pure burn. Only a 0-value (ephemeral) anchor, which must be spent with its parent, would void it. Gazpacho's anchors are 240 sat (5.1).
  3. **Cycling** (option (b) only). With no fresh txid left, the ladder is exhausted and the parent waits.
- **What lowers it:**
  - **the handler for the parent's confirmation moves the incident's coin at once** (a self-spend in the next block), so a child not mined in the parent's block becomes invalid as soon as possible (rev348a M2);
  - disclose ladder rungs one at a time, lowest first;
  - one coin per incident, sized to the incident's cap.
- **A cancel after a re-send costs as much as the re-sent child** (replacement rule 3), so the coin move is pre-emptive, not a cancel.
- **Whose loss.** Every re-send loss is the **tower's** (8.3). It counts against the operator's daily cap. After a broadcaster breach, the sum over armed incidents of each one's highest broadcast fee is the bound.

### 3.4 Cycling aimed at the tower

The attacker evicts the tower's child (sibling eviction), then double-spends its own evicting child.
- An evicted child is never mined, so **the tower pays nothing for it**.
- Each stalled block costs the attacker at least the tower's child fee plus about 29 sat, if a miner takes its replacement (5.4's measurement) [C].
- On an undated payout this is a delay the attacker pays for. On a claim it removes only the bump: the twin and the plain top rung stay (#347 4.5).

### 3.5 Sizing the float

[R, illustrative] A tower serving 1,000 members whose factories end in the same week, at the Normal preset of 12,000 sat a payout (#344), needs at most 12,000,000 sat in up to 1,000 confirmed coins at once. Many incidents need nothing beyond the prepaid rate (#344: with no top-up, a payout goes through within a day in 60% of moments at R = 2, 2024–2026, and 16% since 2017). **R = 2 is #344's recommended default, an assumption here**: this study's R is 0.1, where the anchor alone reaches only 1.34 sat/vB, so more incidents need a top-up (round 2, rev348a L-R4). The end-height bucket in each order's readable header (7.2) is what lets the tower see the cluster coming and hold the coins.

### 3.6 What a tower never pays for

**D-towerfee-3.**
- the host's forced exit (H-1), the host's router path, or any host commitment or HTLC-timeout;
- a tree step that is not on the ordering member's own path, or that the member did not order;
- anything whose stake is the host's.

The designer puts those fees on the host: "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes" (1143/26) [S]. A tower that paid them would turn the inversion of timeout default into a subsidy for late hosts.

---

## 4. Per attack: what defeats it, who holds the money, and the absent member

Owner direction 2. Amounts at the market rate r (sat/vB), for T1-4's payout shapes and the 0.1 sat/vB relay floor (`exit.md` 6.4a, 5.10a); p is the payment, G the late host's gain [R].

| Attack | Ready to defeat it outright | What bounds it | Rational attacker then stops? | What a griefer can still drain | Who holds the money | Absent member |
|---|---|---|---|---|---|---|
| **Claim: pin** (an occupant on the hooked twin, after a helper acted) | The occupant's fee plus the incremental fee on the helper's child, ≤ about 1,153·r on a 1,000-vB occupant | TRUC: one child of at most 1,000 vB. Every rung TRUC (D-wayout-14). No pin is possible on the plain rungs | Yes. The host gains the payment only if the claim misses D, and the plain top rung stays in reach unless the helper stopped | Per claim, at most the helper's cap, once (only one child confirms) | Built-in tower: none needed (balance-backed rungs have no P2A). External helper: its cap, from the member's prefund or the pool | The helper must be funded to the deadline (2.4). Otherwise the claim is held at (p − 570)/165 (#347's worst case) |
| **Claim: cycle** (on the helper's child) | One child's fee for the target rate; nothing more, since evicted children are never mined | The cap. Each cycle costs the cycler at least the helper's child fee if mined | Yes. It only removes the bump; the twin and the plain top rung stay | Nothing on chain from cycling itself. The per-incident cap bounds the one confirmed child | As the pin row | Towers re-push the plain top rung over a lone twin (#347 4.5); the helper re-bids every block |
| **Claim: spike** (the payment worth less than block space; natural or bought) | Helper outlay T ≥ 318·s − (p − 330) at spike rate s, and at least 1.09 × (p − 330) before it helps at all (1.3); balance backing X = min(balance, k·p, X_abs), X_abs = 50,000 proposed (#347 round 2) | The member's cap; the spike's height; D. A bought spike costs about D × the block's weight × s | A bought spike: yes, since keeping the claim out for D blocks costs far more than p. A natural stretch has no attacker | Nothing extra: a spike is paid only if the member's cap allows, once | **Built-in tower first:** balance backing (#347 (b′)) or the wallet coin. External: the helper's cap | Pre-signed balance-backed rungs work while away. An external helper only after D-wayout-3. Otherwise the payment may be lost to the market (#310's floor; every layer-2 system has it): **a gap** (0, D-towerfee-26) |
| **Payout: hold** (free pin or occupant at E) | About 1,167·r − 226 against a pin, 1,167·r − 242 against an occupant for a keyless tower (1,167·r − 462 for the built-in tower's own-output child): 5,609 / 23,114 / 116,474 sat at 5 / 20 / 100 sat/vB | TRUC: the 1,000-vB child over a 167-vB payout (1,167 vB). An occupant above r is no contest (it gets the payout mined) | A stranger gains nothing. A host gains only through B-28 (next row) | Up to 1,167·r − 226 per incident, once, at no cost to the pinner (the free pin). Bounded per incident by the cap, per member by its allowance, and per factory output by the free tier (5.2) | External tower (prefund or pool); built-in tower (fee account; the own-output bump with an unlock) | External tower publishes the payout from E and ends the hold up to the cap: by default under pooled cover, as set under strict prefund (2.1). Above the cap the payout waits for fees to fall; **no balance is lost** (6.4a) |
| **B-28: late host** | Without LH-1: **G** (the payout's amount less b, plus the spare), at least the host's pinned commitment package H_8 (14,404 at 10 sat/vB, 71,084 at 50). **With LH-1: nothing for the host's side; up to the spare otherwise (D-towerfee-16)**; the late sweep is anchorless and needs only a publisher | Without LH-1, G: up to the member's capacity plus the spare. With LH-1, the spare only (D-towerfee-16) | Without LH-1: only if the tower has G ready. With LH-1: yes, since winning gains the host nothing of its side | Without LH-1: about G per member at no cost to the host, so **money is the wrong tool**. With LH-1: nothing (no bid is made while the sweep is held) | LH-1: nobody's money. A capped bid without LH-1: tower or pool, up to the cap (mitigation only) | Any tower holding the late sweep publishes it within D_late of L. A capped tower without LH-1 leaves the member with b and the host with G − cap |
| **LH-1: a member races a slow honest host's sweep** (round 2) | Nothing from a tower; the host sweeps its `to_local` within S_host blocks alone (1.4) | The host's deadline E − D_late − S_host and its S_host blocks alone (the ladder's half-value cap binds only an honest member's signer, not this attacker; round 3, rev348b M-R3) | A griefing member gains the host's side only if the host's sweep is not confirmed by L | If the host misses L: **its whole `to_local`** (about the capacity less b), to the member or to miners at any fee the member signs. A late-host penalty, the size of the end-date one; the member's balance is not involved (D-towerfee-27) | The host's own engine (its sweep is its obligation) | n/a (the member is the attacker). The host's engine alerts its operator while its `to_local` is still unswept within S_host blocks of L (TF-11) |
| **Tree-step stall** (on the member's own ordered path) | Per step, as the hold: about 1,167·r − 226 | TRUC per step; the number of steps on the path (log of the tree's width) | A stranger gains nothing. The host's own forced exit is dated and **its own to pay** (3.6) | Per ordered step, at most its cap, once | Built-in tower first; external tower on the member's order | Payouts exist on every output after E, so a stalled step is delay only. The external tower publishes the path's payouts |
| **Pure griefer** (no gain; drains towers) | Not defeated outright: it is bounded | Per incident cap × the incidents it can create. Each incident needs a real factory payout or claim on chain, so a seat with a host and capital. The operator's daily cap; the pool's period cap | n/a: it accepts losses | **The free pins** (row 4); **re-sent children** (the tower's loss, never billed, 8.3); **climb and release** on dated claims (about 0.3 to 0.4 × T of its own money makes the bill reach 0.9 × T, 5.4); **fake estimates** (bounded by the second-highest rule); **order spam** (capital locked, not lost); **free-tier exhaustion** (bounded per factory output, 5.2) | Tower or provider pool; never more of the member's prefund than its allowance | Below the operator's float floor, new incidents get the anchor-only child and an alert (TF-9). The second tower is the fallback |

**Reading the table.** Money defeats the holds, pins and stalls outright at about 1,167·r per incident, and makes a rational attacker stop, because none of them gains anything once the tower pays. What remains is a griefer who drains that once per incident at no cost to itself. The answer is to cap it per incident, per member and per pool, and to tie each incident to a real factory output. Money does not defeat B-28, because the host's stake is the channel; LH-1 does. Claims are best defended by the member's own balance, pre-signed, with the external hook a weak, late addition. The three gaps of section 0 remain: the claim floor without coin or backing, the spare, and B-28 without LH-1.

---

## 5. Budgets, payment models and the provider reserve

### 5.1 Caps and give-up rules

**Recommended** (D-towerfee-6).
- **Per incident.**
  - **Payouts:** the member's preset, as in the fee study's table. The default is Normal: 10% of the payout, at most 12,000 sat, a 50 sat/vB ceiling, a raise only after 3 blocks stuck [#344]. A member may buy a higher cap. The cap needed to end a hold outright is about 1,167·r − 226 (section 4).
  - **Claims (hook only):** the cap the member bought, reserved before the helper acts, at least enough to keep bidding to the claim's deadline (2.4).
  - At the cap the tower stops climbing and keeps pushing **at the cap less the incremental fee per push** (a fresh txid where the old child is gone; the same bytes where it is still present, since replacing it needs the incremental fee; rev348a L5).
- **Per member:** its allowance (5.2), counted at reservation from the order's readable header (7.2).
- **Per operator:** a daily cap and a float floor. Below the floor, new incidents get the anchor-only child and an alert (TF-9).
- **Give up on an incident** when:
  - the parent confirms;
  - a conflicting spend is buried B deep;
  - the order's `retain_until` passes;
  - the cap is spent (then push at the cap until the parent's deadline, then stop).
- **No auto-escalation on repeated evictions.** Three or more evictions in one incident, seen on two servers, mark it `under_attack`. That raises alerts, not the climb: the climb follows 5.4's schedule whether evictions are seen or not.

### 5.2 The payment models and the invariant

Round 0 said "a member's spend never exceeds what it paid in" and also recommended subscriptions, insurance and a free tier. Those contradict each other (rev348a M4, rev348b M3). **The trade, stated** (D-towerfee-8, [OPTIONS]):

| Model | The invariant that holds | D4 (sybils with a miner) | What it buys |
|---|---|---|---|
| **Strict prefund** | A member's spend never exceeds what it paid in, debited only on valid receipts (8.3), refundable | Defeated: a sybil extracts at most its own prefund, times the miner's share | No pooling: a member who wants a hold ended at 100 sat/vB must have prefunded about 116,000 sat itself |
| **Pooled cover** (a subscription, the provider's reserve, 5.3) | A member's spend is at most its per-incident cap, its per-period cap and its share of the pool's period cap. It can exceed what it paid in; that is what the cover is | Bounded only by the pool's caps times the miner's share. Each incident needs a real factory output (below) | Real cover for the absent member at a fixed price |
| **Free tier** (the default tower, payouts only) | None per member. Bounded per **factory output on chain**: one free-tier allowance per payout outpoint, which the tower checks against the chain, not per session | Bounded by the daily free-tier cap times the miner's share. Sybils need real factory seats, which cost a host's liquidity and the seat fee | A floor for everyone; exhaustion is alerted (TF-12). It bumps only a parent that is already published or held: the member's own broadcast, or a 2.6 payout blob the member opted into. **It does not turn 2.6 publishing on by itself** (that costs 2.6's privacy, which a free member has not accepted), so a free-tier member who is away with 2.6 off has nothing published (round 2, rev348a L-R3) |

- **The free tier, made sybil-costly** (rev348a M4, rev348b M3). The 30-day "3 incidents" count of round 0 was per identity, so fresh sessions evaded it. Now the free tier is counted **per payout outpoint**. The tower checks that the payout spends a confirmed tree output, and that its lock time is E: the payout itself proves factory membership. A seat costs a real host's liquidity, so sybils cost money. Exhaustion at E-clustered moments, the denial vector, is alerted (TF-12) and answered by the paid tiers and the second tower.
- **Per-rescue fees** remain an optional add-on: owed only if the parent had been stuck at least N blocks, which the member's wallet checks from the chain.
- **Reimbursement from the rescued amount** (4.3 of round 0, now 5.5) remains a later option.

### 5.3 The wallet-provider reserve (owner direction 3)

A wallet maker funds a **pooled tower reserve** and sells it as a subscription with its wallet. Proposed shape (D-towerfee-18, [OPTIONS]):
- **The pool** is the tower's float plus the cold reserve behind it, owned by the provider. Subscriptions pay into the provider's revenue, not into per-member balances.
- **Per-user bounds**, in the subscription's terms and in `tower_terms` (8.1):
  - a per-incident cap (the preset; Normal by default; higher tiers sell higher caps);
  - a per-user period cap (for example 3 incidents or N sat per 30 days, whichever comes first);
  - a per-factory-output cap (one incident per payout outpoint per period).
- **Pool bounds:** a period cap and a float floor. Below the floor the provider alerts its operator and its subscribers (TF-9), and new incidents get the anchor-only child.
- **Sizing.** From the readable end-height buckets (7.2): the expected E-cluster × the per-incident cap × the share of incidents that need more than the prepaid rate. #344's about 40% is at R = 2, 2024–2026; at this study's R = 0.1 the share is higher, so size to #344's since-2017 figure (about 84%) unless R = 2 is adopted (round 2, rev348a L-R4). The rest is held cold and refilled by hand.
- **Accounting.** Every spend has a receipt (8.3). The provider publishes its pool's period spend and its count of incidents served and refused, so subscribers can compare providers. TF-5 scoring by members' wallets catches a provider that does not bump.
- **Incentive.** Under a subscription every sat not spent is the provider's, so the incentive is not to bump. Receipts, TF-5 scoring, published counts and the second tower answer it.

### 5.4 When the provider is also the member's LSP

A provider whose wallet maker also runs the member's LSP **is the member's host's operator**. Its tower is not independent (`watchtower.md` 7.2, register row 106), and it would gain from not paying. So (D-towerfee-19, [CRITICAL]):
- its tower **does not count** as the member's fee-paying tower for any rule that needs independence;
- the wallet **requires a second, independent fee-paying tower** (another operator, no declared tie to the host) before the service counts as active. Without one the wallet shows "fee cover: not independent" and raises TF-16;
- the provider's own tower may still hold and publish; its children are welcome (the no-contest rule applies), just not relied on.

### 5.5 Can reimbursement be trustless, "only if bumped"?

[R]
- **Not exactly. It cannot be made "only if needed"**: the chain cannot tell whether a bump was needed (rev348a L4).
- **What the chain can enforce** is "only through a transaction that spends the member's own output in the parent": a payout's member output, or a claim rung's.
- **The member-signed template.** The member pre-signs a child template, SIGHASH_ALL, with inputs {the parent's P2A, the member's output o_m, a named tower coin c} and outputs {the member: value(o_m) − X; the tower: change + X}. Only the tower can complete it (it must sign for c). The member's loss is at most X. Faults:
  - it is paid even when no bump was needed, and stays valid after the parent confirms while the P2A is unspent;
  - one rate per template; several would be several pre-signed rates on payouts. **Owner decision 3 and register row 193 cover transactions the member pre-signs**. The tower's own children (3.1) are the tower's spends from its own coins, not pre-signed member rates, so decision 3 does not reach them, but it does reach this template (rev348b L1);
  - it races the member's own sweep of o_m;
  - it adds an output paying someone other than the member, which breaks `watchtower.md` 1's invariant and needs a new signer purpose.
- **An ephemeral-anchor variant** (rev348b L2). With a 0-value P2A, policy requires the anchor to be spent in the same package, so a template is void once anyone else's child carried the parent. That enforces "only if the tower's child carried it" by policy, not "only if needed". It loses the 240-sat anchor-only child, and it is policy only.
- **A pay-for-signature PTLC** (rev348a L4). A Lightning payment locked to the point s·G = R + e·P of the pre-signed child's signature settles only if that child's signature appears on chain. It works for fixed children (option (b)) only, still cannot prove need, and needs the member's channel and an expiry.
- **Rejected:** SIGHASH_SINGLE|ANYONECANPAY or ALL|ANYONECANPAY on o_m (anyone who saw the signature takes X).
- **Verdict:** a later option (D-towerfee-9), not the default.

---

## 6. Independence and the market

### 6.1 Independence

**D-towerfee-10.**
- **The tower defends the member against the host, so it is never the host.** A fee-paying tower MUST NOT be the member's host or run by its operator. This is OQ25 as the brief states it ("the default tower is never the member's own host") and register row 106 ("the default tower is run by no host of the member"). The triage document holding OQ25 was not found; this study takes the brief's wording.
- `watchtower.md` 7.2's test applies: a tower keyed by the host, or marked by the person as the host's, does not count (5.4).
- **At least two towers of different operators** (`watchtower.md` 7.1). The fee-paying role may sit on either; with the provider-LSP case, on the independent one (5.4).
- **The built-in tower** is the member's own and needs no independence test. It does not replace the two external towers for an away member.

### 6.2 Several payers and one child slot

Two honest payers on one parent would evict each other's children and bid each other up. Upstream's `cpfp.h` does exactly that: it outbids "anyone else's" child with a coin of its own [C-up]. **The rule:**
- A payer never evicts a child that already gets the parent mined at its own target rate. This is 6.4a's "no contest", applied by every tower and by the built-in tower.
- The member's order names a **role**:
  - the **primary** acts at once;
  - the **backup** acts only after the parent has stayed out of `CLIMB` (2) blocks it would fit in, with no adequate child seen on two servers.
- The built-in tower is the primary when it is online. It announces itself to the external towers through the order's role field, updated by the wallet when the node goes on or off line.

### 6.3 The market the owner describes

- **A wallet company's tower serves members of other LSPs.** A company that also runs an LSP sells its fee-paying tower to members of *other* hosts. For its own LSP's members it is not independent (5.4). Discovery is `watchtower.md` WT-4; `tower_terms` advertises the service (8.1).
- **The cartel risk.** Two companies serving each other's members could collude. The wallet shows each tower's operator and asks for two operators with no declared tie to the member's host. Beyond that, the member cannot detect collusion, which is the trust stated in `watchtower.md` 7.2.
- **The LSP's own reputation and anti-griefing layer is a different service, protecting the other party.** It is HTLC endorsement or reputation signalling and the jamming mitigations of the Lightning research [U]. It protects the host's liquidity against jamming. It may be run by the same company, for its own LSP, but:
  - with its own keys, processes and data;
  - it never reads the member-serving tower's orders, receipts or blobs (they would tell the host which members are covered, `watchtower.md` 9);
  - a member's standing in it never changes what a fee-paying tower does for that member.

  (D-towerfee-11.)

---

## 7. Privacy, and orders a tower can check and reserve for

### 7.1 What each part reveals

| What | Today's blind tower | External fee-paying tower (D-towerfee-12, revised) |
|---|---|---|
| **Before any trigger** | Session, timing and count of stores, sizes (9) | The same, plus each order's **readable header** (7.2): kind, role, cap, end-height bucket, and the count of covered parents. Paying through blinded tokens (Chaumian e-cash) would separate the Lightning payer from the session [U] |
| **Payouts, publish-and-bump** (the service's default) | Not done (2.6, opt-in, off) | **Readable**: the path, amounts and `payout_script` before any breach, as 2.6 states. It is the price of serving the absent member, shown to the person when it buys the service |
| **Member-triggered bump-only** (an option for an awake member) | — | The body stays encrypted until the member's wallet sends the parent's bytes or txid when it wants a bump; revealed only then |
| **Claims** | Learnt when the host's commitment confirms (#310 6.2) | Nothing new: the order rides in the claim blob; its header is readable for reservation |
| **The late sweep** | — | Learnt when the host's current commitment appears (keyed by its txid, as a penalty) |
| **On chain** | Nothing of the tower | **The tower's child links its coins to the parent.** Chain analysis can cluster "bumped by the same operator". Fresh change scripts help. Stated, not solved |
| **Accounting** | None | Per-session books, which the tower already links. Never shared with the LSP layer (6.3) |

The built-in tower reveals nothing to third parties beyond its own transactions on chain.

### 7.2 The readable header and the checks

Round 0 encrypted bump-only orders whole and still asked the tower to check and reserve for them, which is impossible (rev348a M3, rev348b H2). Now (D-towerfee-20, [OPTIONS]):
- **Readable header, on every order:** the kind (payout, claim twin, tree step, late sweep), the role, the per-incident cap, whether holds may be ended and up to what, and the **end-height bucket** (E rounded down to 1,008 blocks; for a claim, the commitment's bucket is unknown, so the claim's cap is reserved for the claim blob's life). With these the tower reserves the cap against the member's allowance or the pool, plans coins per bucket, and counts quotas.
- **Body:** readable for publish-and-bump payouts (2.6's blob), encrypted for member-triggered bump-only orders and claims.
- **Checks before acknowledging**, on what is readable: the header within `tower_terms`; for a payout blob, 2.6's checks (lock time E; every output a 34-byte P2TR script or a P2A; a keyless child) and the free-tier outpoint check (5.2).
- **Checks at trigger time**, for encrypted bodies, once decrypted: the parent is one 3.6 allows; the kind matches the header; the parent's fee, size and P2A match. **Fail-safe:** on any mismatch the tower refuses, logs and alerts (TF-14); it never pays. A 3.6 refusal of a blind order therefore arrives late, when an away member cannot react. That is stated to the person when it chooses blind orders.
- **The cost of matching:** for encrypted orders the tower hashes every mempool and block transaction and matches the first 16 bytes against its locators, as BOLT 13 does for breaches but on every transaction. It is a hash per transaction; stated, not a blocker.
- **An alternative privacy design**, recorded for the owner: the provider reserves per subscriber (count × cap) and never per order, so orders could stay fully blind. It cannot check 3.6 or 2.6 before acknowledging, and the absent member's payouts must still be readable to be published.

---

## 8. Protocol

These are additions to `watchtower.md` 3, proposed. **Every number (message kind, record type, blob record kind, journal record) is taken under the numbering rule when built.** This study takes none.

### 8.1 Terms

`tower_terms` gains:
- `bump_service`: a bit set of payout publish-and-bump, claim twin (only once D-wayout-3 is adopted), tree-on-order, late sweep;
- the price model (strict prefund, pooled cover, free tier) and unit;
- the per-incident ceiling, the per-user period ceiling, the per-factory-output ceiling and the rate ceiling;
- the free tier's daily remaining capacity;
- the roles it accepts;
- the operator's declared ties (for 5.4's test).

`price` stays 0 for storage.

### 8.2 The order (member to tower)

A **bump order**, per parent, signed by the session key over a tagged hash of its own (`gazpacho/tower-bump-order`). Its readable header is as in 7.2. Its body carries:
- the parent's bytes (or, for a member-triggered order, its txid until triggered), its P2A vout, vsize and fee;
- the kind; dated or not, and the deadline height;
- the stake S;
- the preset (share, sat limit, rate ceiling, blocks stuck before raising; #344);
- the role (primary or backup);
- `retain_until`.

The acknowledgement is signed, as `stored` is. It **reserves** the cap; it does not spend it.

### 8.3 Proof that the tower paid, and what may be billed

**The signed child log.** For each incident the signer keeps an append-only log of every child it signs or discloses: sequence number, child txid, fee. Each entry is signed by the tower's static key. The log is sent with every receipt and is available through `tower_status`.

**A bump receipt**, sent when a child confirms and kept until `retain_until`:
- the session, the parent's txid, the child's txid, its log sequence number, the fee the child paid, and the block hash and height;
- a signature by the **key of the child's tower input** over TH(`gazpacho/tower-bump-proof`, session ‖ parent txid ‖ child txid) (BIP 322 style), proving that this tower controlled the coin;
- the tower's static-key signature over all of it.

**The member's wallet accepts a debit only if, on its own chain view** (D-towerfee-14, revised; rev348a M2, rev348b L4):
1. the child confirmed, spends the parent's P2A, and its fee is as stated;
2. **the child confirmed in the same block as the parent.** A child mined later (a re-send after the parent confirmed alone) bought nothing and **is never billed**: the loss is the tower's;
3. the child is in the signed log, and **the debit is at most the fee of the latest child the tower logged before that block**. A re-sent older, higher child is billed only at the latest child's fee; the difference is the tower's;
4. **the debit is the fee less 240 sat**, the anchor value the child took in;
5. the coin proof verifies.

A receipt that fails is logged against the tower (TF-10's member side), and the tower is shown as "billing disputed". Under pooled cover the same checks apply to the pool's books, so a provider cannot count a re-send against a subscriber's period cap.

### 8.4 What the wallet shows

- **On the payout or claim:** "Confirmed with a fee top-up from *tower name*: 2,340 sat, paid from your tower cover (transaction …)". Or "held: your tower is paying up to 12,000 sat to end it". Or "your tower's cap for this is used up; the payout waits for fees to fall, and your balance is safe".
- **In the tower list:** "pays fees: payouts, late sweep", cover left, last receipt, disputes, and whether the cover is independent (5.4).
- **The built-in tower:** online or not, the fee account's balance, and whether balance backing is on.
- **`tower_status`** gains the cover left, the open incidents and the child logs.

---

## 9. Detection, logging and alerts

**The owner's rule: every known attack is always detected, logged and alerted.** The tower and the built-in tower use the wallet's detection rules unchanged:
- a **chain fact**, or **the same transaction reported by at least two servers not run by the host's operator** (6.4a; 5.4 rule 3);
- every signal is **logged always**, on both sides;
- an **alert** goes to the operator always, and to the member whenever the signal concerns its incident, its cover or its tower (round 0 left some as "logged notices"; now each is alerted).

| Signal | Attack | Meaning | Source needed | Alert |
|---|---|---|---|---|
| TF-1 `tower_child_evicted` | Cycling (payout, claim twin, tree step) | Another child replaced the payer's | Two servers | Operator and member; after 3 in an incident, `under_attack` |
| TF-2 `tower_occupant_seen` | Pin, hold | An occupant holds the parent's P2A below the target rate | Two servers | Member: "held"; operator |
| TF-3 `tower_conflict_seen` | B-28, tree race | A conflicting spend of the parent's input (the host's next tree transaction or its commitment) | Two servers, or a block | Member and operator |
| TF-4 `tower_stale_child_seen` | Re-send | One of the payer's earlier children is back in a mempool | Two servers | Operator and member |
| TF-5 `tower_left_out` | Censorship, a dead or colluding tower | k = 3 blocks clear at or below the package's rate and the parent is not in them | Chain | Member and operator (#347 S6's rule) |
| TF-6 `tower_cap_reached` | Spike, griefing | Per-incident cap or allowance used up | The payer's books | Member and operator |
| TF-7 `tower_estimate_split` | Fake estimates | Fee servers disagree by more than 2× | The servers' answers | Operator and member |
| TF-8 `tower_coin_moved` | Key theft | A tower coin spent by a transaction the signer did not sign | Chain | **Operator at once; the signer freezes**; members with open incidents |
| TF-9 `tower_float_low` | Griefing drain | Float or pool below its floor | The payer's books | Operator and subscribers |
| TF-10 `tower_order_refused` | — | An order the tower cannot serve (no cover, no coin, a 3.6 parent) | Tower | Member, with the reason |
| TF-11 `late_commitment_seen` | B-28 (LH-1) | The host's current commitment confirmed after E − D_late − S_host, or its `to_local` still unswept within S_host blocks of L | Chain | Member and operator (and, on the host side, the host's operator); the late sweep is published at L + 1 |
| TF-12 `free_tier_exhausted` | Sybil drain, denial | The free tier's daily capacity is used up, or one outpoint asked twice | The tower's books | Operator; members refused, with the reason |
| TF-13 `tower_child_burned` | Re-send after confirmation | One of the payer's children confirmed after its parent (a burn) | Chain | Operator (its loss; never billed) |
| TF-14 `tower_order_mismatch` | A blind order that fails its trigger-time checks | Decrypted body disagrees with its header, or names a 3.6 parent | Tower | Operator and member; nothing is paid |
| TF-15 `builtin_tower_offline` | Absent member | The member's node missed its liveness check, or its fee account is below its floor | Wallet | Member |
| TF-16 `cover_not_independent` | Provider-LSP collusion | The only fee-paying tower is the host's operator's | Wallet | Member |
| TF-17 `market_above_cap` | Spike (natural or bought) | The market rate has stayed above what the cap can buy for 3 blocks | Two servers | Member: "your payout waits for fees to fall; your balance is safe" |

**What cannot be detected,** stated plainly as #347 6.1 does: whether a fee stretch is natural or bought, whether a tower is secretly the host's, and a child sent privately to a miner. Each of these is still logged where its effects show (TF-5, TF-17).

---

## 10. Upstream

### 10.1 What upstream has

Read at upstream `main`, commit `50f7fa13` (the imported commit; upstream `main` had not moved by 2026-12-21) [C-up]:
- **A funded bumper wallet.** The standalone watchtower takes `--bump-wallet NAME`, a bitcoind RPC wallet "the CPFP fee-bumper draws UTXOs from". Its comment calls it "the design's 'client-funded bumper' realized as the WT's own RPC wallet" (`tools/superscalar_watchtower.c`).
- **CPFP through P2A** on what it broadcasts: penalties (which upstream gives an anchor, unlike Gazpacho's P2) and factory-node responses. A pre-signed parent goes "alone when it pays enough, else as a package with a CPFP child on its P2A anchor" (`src/watchtower.c` `watchtower_send_presigned`; `include/superscalar/cpfp.h`). Without a wallet it falls back to an anchor-only child. `cpfp.h` also outbids anyone else's child with a coin of its own.
- **A deadline-aware budget:** 50% of the penalty's value (`--bump-budget-pct`), at most 50,000 sat per bump (`--max-bump-fee`), escalating toward the CSV deadline (`htlc_fee_bump`). Each escalation replaces the tower's own earlier child with a new txid, and it re-bumps every block inside its urgent window.
- **A pre-signed-child column that is never filled** (rev348a L1, rev348b M4). The schema has `wt_responses.fee_bump_anchor` ("pre-signed CPFP child TX hex if applicable"), `fee_bump_budget` and `fee_bump_deadline` (`docs/watchtower-trustless-schema.md`). **The writer always stores `fee_bump_anchor` as NULL** (`src/persist_wt.c`, `VALUES (?, ?, NULL, ?, ?)`), and nothing reads it back. That is why the pre-signed path is unused. The budget and deadline columns are unused for a separate reason: the loader takes the budget basis from `parent_value_sat` and the deadline from `csv_delay` (the hydrate callback's "#52" comment), and discards the stored columns (`(void)fee_bump_budget_sat; (void)fee_bump_deadline_height;`).
- **Who it serves:** the LSP writes `watchtower.db`, so it is the LSP's tower. **Clients bump too**: the client binary embeds a watchtower that funds CPFP from the client's own HD wallet (`tools/superscalar_client.c`). Neither is a fee service for other members.

**What upstream does not have:**
- payouts at E published and bumped for absent members;
- per-member orders, budgets, caps or receipts;
- a deliberate fresh-txid push at a constant rate, and the re-send of a parent that left the mempool (it skips the bump: "CPFP skipped: parent … not in mempool");
- a no-contest rule between payers;
- detection on two independent servers;
- independence rules;
- a late-commitment leaf.

**Upstream issue #320**, "Pre-Sign Pool — Conditional Broadcast Network (cross-repo with wallet#28)", open, sets the opposite goal: "No fee opex for WT operators — users pre-sign all fee levels; WTs never fund a TX from their own pocket". It also mentions `SIGHASH_ANYONECANPAY` sibling substitution, which #347 rejects for rungs because an added input can be double-spent away.

### 10.2 The draft issue

`docs/design-2026-12/drafts/upstream-issue-towerfee.md` holds a draft for the owner to post. Nothing has been posted, commented or opened on any repository other than this one.

---

## 11. Decisions

Each is tentative, for the owner and review. All rest on tentative owner decisions of 2026-12-07 and the owner's directions of 2026-12-20.

- **D-towerfee-1** `[OPTIONS] Payouts at E are the first thing a tower pays for, and it publishes them` — position: open point 49; round 0's bump-only default never fired for an absent member, and its "closes B-28" was false (rev348a H1, H2; rev348b H1, H2). Options: none (today); bump-only (round 0); publish-and-bump (2.6 payout blobs) with parent + child packages. Choice: publish-and-bump as the service's default, with 2.6's privacy warning; bump-only only as a member-triggered option for an awake member. Against B-28 it is a mitigation up to the cap; LH-1 closes it (D-towerfee-15). Revisit if signet shows occupants on payouts more often than the caps can afford.
- **D-towerfee-2** `[OPTIONS] A tower on the claim's hooked twin` — position: #347 D-wayout-3 (round 1): a TRUC twin beside the plain top rung, held only by named helpers, not in the default package. A helper's outlay must exceed about 1.09 × (p − 330) before its child beats the plain rung (1.3). Options: none; the hooked twin as #347 allows; a tower-keyed anchor (+43 vB, 330 sat per tower); an ephemeral 0-sat P2A variant; P2A on every rung (rejected by #347). Choice: the twin, **only after D-wayout-3 is adopted** (its review, its regtest of an occupant, a cycled child and a re-pushed plain rung, and the v2/v3 [U]), every rung TRUC (D-wayout-14). Sold as a deterrent with a cap reserved to the claim's deadline, not as insurance. The built-in tower's balance-backed rungs come first. Revisit with #347's regtest.
- **D-towerfee-3** `[CRITICAL] A tower never pays a host obligation` — position: the designer puts the forced exit's fees on the host (1143/26). Options: bump any P2A; restrict to the ordering member's own path, payouts and the late sweep. Choice: restrict. Otherwise towers subsidise late hosts. Revisit never before mainnet.
- **D-towerfee-4** `[OPTIONS] Penalties stay anchorless (OD-35 (b) governs)` — position: the owner's OD-35 (b) keeps penalty rungs without an anchor; this agrees with it and deviates from nothing (rev348b N2). Options: keep (b); a top-rung P2A (OD-35 (c)); a tower-keyed anchor. Choice: keep (b). A P2A gives the cheater a slot and removes P1's unpinnable own-output bump. Revisit with OD-35 (c)'s regtest.
- **D-towerfee-5** `[OPTIONS] How the external tower signs` — position: the owner names three forms. Options: (a) hot wallet; (b) pre-signed children; (c) hybrid. Choice: (c): a policy signer signing live with fresh txids, plus a short pre-signed ladder at arming. Exposure per incident is the highest fee ever broadcast; a broadcaster breach burns the top rung of every armed incident; capital is one coin per armed parent (rev348a M2). Revisit if a signer outage stalls incidents, or if sponsors or ephemeral anchors change the trade.
- **D-towerfee-6** `[OPTIONS] Caps and give-up rules` — position: the owner wants budgets that cannot be drained. Options: one cap per incident; caps per incident, per member and per operator. Choice: all three, plus a per-factory-output cap; push at the cap less the incremental fee; no auto-escalation on seen evictions. Revisit with signet counts of TF-1 to TF-4.
- **D-towerfee-7** `[CRITICAL] Does a tower end a hold by itself?` — position: round 0 defaulted to off, which left the absent member held (rev348a H2). Rule (iv) (6.4a) forbids the *wallet* from paying a contest from the member's balance without the person's action. Options: never; under pooled cover up to the cap by default; under strict prefund only up to the amount the person set when buying. Choice: the last two: on by default under pooled cover (the provider's money); under strict prefund the purchase screen asks, which is the person's own action in advance. Revisit when the owner answers D-solospec-13.
- **D-towerfee-8** `[OPTIONS] Who pays, and which invariant holds` — position: "a member's spend never exceeds what it paid in" contradicted subscriptions, insurance and the free tier (rev348a M4, rev348b M3). Options: strict prefund (the invariant holds; no cover); pooled cover (spend may exceed payment, bounded per user, per incident and per pool); both offered. Choice: both, with pooled cover as the wallet companies' product and strict prefund for members who want no pooling; the free tier bounded per factory output on chain. Revisit when a real operator prices it.
- **D-towerfee-9** `[DEVIATION] Reimbursement from the rescued amount` — position: `watchtower.md` 1's invariant. Options: none; a member-signed SIGHASH_ALL template; an ephemeral-anchor template; a pay-for-signature PTLC; ANYONECANPAY forms (rejected). Choice: later, not now; none can be "only if needed". Revisit with sponsors or if prefunding proves a barrier.
- **D-towerfee-10** `[CRITICAL] Independence` — position: OQ25 as briefed; register row 106. Options: any tower; never the host; never the host and two operators. Choice: never the host or its operator, and two towers of different operators. Revisit if hosts are seen running towers under other names.
- **D-towerfee-11** `[OPTIONS] The LSP's reputation and anti-griefing layer` — position: the owner's layered services. Options: one service and one data set; separate. Choice: separate keys, processes and data; no member-tower data flows to it. Revisit never (the coverage-map leak of `watchtower.md` 9).
- **D-towerfee-12** `[OPTIONS] Privacy` — position: an absent member's payouts cannot be published blind. Options: plaintext orders; blind bump-only orders (round 0); publish-and-bump with 2.6's cost, plus member-triggered blind orders for the awake member. Choice: the last. Revisit if a blind publish becomes possible.
- **D-towerfee-13** `[OPTIONS] Several payers and one child slot` — position: TRUC allows one child; upstream outbids any other child. Options: free-for-all; leader election; the no-contest rule plus a primary or backup role. Choice: the last, applied to the built-in tower too. Revisit if signet shows payers evicting each other.
- **D-towerfee-14** `[OPTIONS] Proof of payment and what may be billed` — position: re-sent children were billable in round 0 (rev348a M2), and the anchor's 240 sat was billed (rev348b L4). Options: the tower's word; a chain check plus coin proof; that plus the same-block rule, the latest-logged-fee cap and anchor netting. Choice: the last. Revisit if BIP 322 tooling is unavailable to the signer (then a tagged Schnorr signature by the coin's key).
- **D-towerfee-15** `[CRITICAL] LH-1, the late-commitment leaf, closes B-28` — position: a capped tower only raises a late host's price to its cap; G is the channel (1.4). Options: (a) accept B-28 as MITIGATED up to the cap; (b) size each member's cap to G (a pool the size of every capacity, all of it exposed to griefing); (c) LH-1: a member leaf on the host's `to_local` at L = E + W − D_late − 1, with a pre-signed anchorless late sweep (a ladder stepped by nLockTime, top fee at most half the swept value as the member's own policy, extending the owner's penalty exception Q2) held by towers. The leaf is member-only, so a host that misses L can lose its whole `to_local` (D-towerfee-27). Choice: (c). It removes the late host's gain and needs no fee money. **Its cost to the honest host, corrected in round 2** (rev348a M-R2, rev348b M-R1): round 1's "only D_late blocks earlier on `host_force_by`" was false; with the host deadline at E − D_late − 1 the honest host had about 2 blocks to sweep its `to_local` before the member could race it. LH-1 therefore needs a larger margin: the host's commitment confirmed by E − D_late − S_host and its sweep confirmed by L, so **`host_force_by` moves earlier by D_late + S_host** (288 blocks with the proposed 144 + 144), plus a new duty to sweep every host commitment's `to_local` before L. A different trigger cannot avoid this (a script cannot see its parent's confirmation height; a later L only moves the cost onto the member's window, 1.4). It is a script departure in `channel.md` 4.3, so it needs the owner, a regtest (HH-7l with LH-1), and a decision **before P-9**, since it changes commitments after the payments signet run otherwise. Revisit with the owner's answer.
- **D-towerfee-16** `[UNCLEAR] The spare under LH-1` — position: B-28 also costs the member the spare; LH-1 covers the host's `to_local` only. Options: a late leaf on the spare's competing spend; a spare payout that does not conflict with the host's path; accept the spare as the residual G. Choice: tentatively accept it as the residual, which the payout bump's cap covers when the spare is small, pending a check of the spare output's spends after E (`SPARE-LIQUIDITY.md`). Revisit with that check.
- **D-towerfee-17** `[UNCLEAR] The built-in tower's keys while locked` — position: the own-output bump needs the payout key, unlocked only while the wallet is unlocked (`exit.md` 5.3). Options: fee account only while locked; a narrow bump key kept unlocked on the home node; unlock on a schedule. Choice: fee account only while locked; own-output bumps and live balance-backed rungs when unlocked; balance backing pre-signed at release so it works locked. Revisit with the idle-lock spec.
- **D-towerfee-18** `[OPTIONS] The wallet-provider reserve` — position: owner direction 3. Options: per-member prefunds held by the provider; a pooled reserve with per-user bounds. Choice: the pool, with per-incident, per-user period and per-factory-output caps, a float floor, published period spend, and receipts checked as in 8.3. Revisit with a provider's numbers.
- **D-towerfee-19** `[CRITICAL] The provider is also the member's LSP` — position: owner direction 3; `watchtower.md` 7.2. Options: allow it as the only fee tower; require a second independent fee-paying tower. Choice: the second tower is required before the cover counts; TF-16 otherwise. Revisit never before mainnet.
- **D-towerfee-20** `[OPTIONS] Orders the tower can check and reserve for` — position: blind orders cannot be checked or provisioned (rev348a M3, rev348b H2). Options: plaintext orders; a readable header (kind, role, cap, end-height bucket) with trigger-time checks that fail safe; per-subscriber reservation with fully blind orders. Choice: the readable header. Revisit if the bucket proves to leak too much.
- **D-towerfee-21** `[DEVIATION] Fee-paying towers in 1.0` — position: `ROADMAP-1.0.md` places "watchtower services (mode D)" after 1.0; the owner's direction 4 puts fee-paying towers in 1.0. Options: after 1.0 (today's roadmap); in 1.0, built after P-10. Choice: in 1.0, after P-10 in the safe-exits step, with LH-1's decision before P-9 and its build (FT-1) in P-7, on P-10's critical path (round 2); other mode-D services (discovery, a public market) stay after 1.0. Revisit when the roadmap is next revised.
- **D-towerfee-22** `[OPTIONS] The conflict response without LH-1` — position: round 0 never said what a tower does once the host's conflict replaced the payout (rev348a H1). Options: stand down; package RBF of payout + child against the competitor, within the cap. Choice: package RBF within the cap; no bid while a late sweep is held (6.4a N-L4). Revisit with HH-7l's regtest.
- **D-towerfee-23** `[OPTIONS] The free tier's unit` — position: per-session counting lets sybils drain it. Options: per session; per proof of factory membership; per payout outpoint. Choice: per payout outpoint, checked on chain. Revisit if one factory's many outpoints prove abusable.
- **D-towerfee-24** `[UNCLEAR] D_late` — position: LH-1's sweep window. Options: 144 (#310's D); 288 (#333 D-cycle-9); W. Choice: 144, tentatively, as #310's analysis of a no-competitor window applies; a longer D_late costs the honest host as much on `host_force_by`. Revisit with #310's signet data.
- **D-towerfee-25** `[UNCLEAR] S_host, the honest host's sweep window under LH-1` (round 2) — position: with round 1's deadline the honest host had about 2 blocks alone (rev348a M-R2, rev348b M-R1). Options: S_host = 144 (#310's D, the same no-competitor reasoning as D_late); 288; a later L instead (cuts the member's window to D_late − S_host). Choice: 144, on `host_force_by` (E − D_late − S_host), **sized on the basis that a host which misses L can lose its whole `to_local`** (round 3, rev348b M-R3; round 2 leaned on the ladder's half-value cap, which binds only an honest member, D-towerfee-27). 144 blocks alone is #310's D for a claim whose whole value is at stake with no competitor, which is the host's position here. Revisit with #310's signet data, the host engine's sweep latency, and the owner's answer to D-towerfee-27 (288 if the owner keeps the member-only leaf and wants more margin).
- **D-towerfee-26** `[CRITICAL] The claim floor for an away member with no coin and no balance backing` (round 2) — position: neither tower part closes it; "the payment may be lost to the market" (#310's floor, #347 D-wayout-12); section 0's round-1 headline overstated direction 1 (rev348a M-R1, rev348b M-R2). Options: (a) balance backing on by default for an absent member (closes it up to X = min(balance, k·p, X_abs) for a member with a balance; #347 D-wayout-1 chose off by default with a consent screen); (b) the hooked twin (a deterrent; rescues nothing at the top rung); (c) accept it as #310's floor. Choice: tentatively (c) with (a) offered at service purchase, since #347 owns the default; nothing closes it for a member with no balance. Revisit with the owner's answer and #347's D-wayout-1.
- **D-towerfee-27** `[OPTIONS] LH-1's late leaf: a penalty on a late host, or a script-enforced cap` (round 3) — position: the leaf `<member_late_pubkey> OP_CHECKSIGVERIFY <L> OP_CHECKLOCKTIMEVERIFY` needs only the member's key, so the ladder's half-value cap binds only an honest member's signer; a host whose sweep misses L can lose its whole `to_local` to a hostile member (rev348b M-R3). The owner's end-date races rule: post-E overlaps are a late-host penalty, the member's balance safe (`exit.md` 4.4, KNOWLEDGE-BASE 9). Options: (a) a 2-of-2 leaf `<member_late_pubkey> OP_CHECKSIGVERIFY <host_late_pubkey> OP_CHECKSIGVERIFY <L> OP_CHECKLOCKTIMEVERIFY`, the host co-signing the member's capped ladder with each commitment (sent before the member's signature makes that commitment valid, as second-stage HTLC signatures are), so the cap is enforced and a slow host can keep up to about half by out-bidding the top rung; costs D_late/k host signatures per update, a host-side signer purpose, vectors, and it leaves a late host about half its side; (b) keep the member-only leaf and state it as a late-host penalty: the host's whole `to_local`, about the capacity less b, the size of the end-date penalty it already risks, the member's balance untouched; (c) a 2-of-2 leaf with pre-signed splits paying the host a fixed share, which weakens B-28's deterrent by that share. Choice: (b), tentatively. It matches the designer's "risks loss of all funds still locked" (1143/26) and the owner's end-date rule, adds no signer purpose or per-update signatures, and the host has S_host blocks alone, its engine's deadline and TF-11's alert before L. Revisit with the owner's answer; take (a) if hosts' operators find the full-loss exposure unacceptable.

---

## 12. What changes where (by later PRs; nothing changes here)

| Where | What |
|---|---|
| `spec/watchtower.md` 1 | "Key-less" stays towards the member; a tower MAY hold coins of its own in a separate policy signer (D-towerfee-5). The invariant "every output of everything it holds pays the member" is kept (D-towerfee-9 not adopted) |
| `spec/watchtower.md` 2.6 | Payout blobs: published from E, **on by default for a member who buys the fee service**, as parent + child packages; the free-tier outpoint check |
| `spec/watchtower.md` 3 | `tower_terms` fields (8.1); the bump order with its readable header (8.2, 7.2); the acknowledgement that reserves; the receipt and child log (8.3); the late-sweep blob |
| `spec/watchtower.md` 8 | The built-in tower as a designed part (2.2); the provider reserve (5.3); the provider-LSP rule (5.4) |
| `spec/watchtower.md` 10 | "a tower never pays a fee, holds no coins, and never adds a child" becomes "a tower pays no fee of the host's, and never adds a child to a penalty; a fee-paying tower MAY add a child from its own coins on a P2A of an allowed parent (3.6), within the caps of 11". The rationale keeps the designer's quote and adds 3.6 |
| `spec/watchtower.md` 11, 12, 13, 14 | Caps and quotas (5.1, 5.2); 12's "cannot bump by a child" and "cannot publish the payouts" amended for the fee service; 13: fee-paying towers ship in 1.0; 14: these decisions |
| `spec/channel.md` 4.3, 13.1 | LH-1's leaf on the host's `to_local`; the host never answers `close_request` by publishing after E − D_late − S_host, and sweeps every host commitment's `to_local` before L (if D-towerfee-15 is taken) |
| `spec/exit.md` 4.4, 5.5, 6.4a, open point 49 | Open point 49 answered (D-towerfee-1, -15); "whom the end date deters" amended; the no-contest rule covers payers' children; the late sweep in 6.4a; `host_force_by` moved by D_late + S_host |
| `THREAT-MODEL-2.md` B-10, B-12, B-28, HH-7l | B-28: MITIGATED up to the cap by a fee tower; CLOSED for the host's side by LH-1; the spare residual (D-towerfee-16). HH-7l gains the tower and LH-1 cases |
| `local-api.md` 11.4, 20.2.1 | TF-1 to TF-17; the tower list's cover, independence and built-in tower fields |
| A new tower-fee signer purpose | 3.2's policy, in the shape of `signer/tower.c` |
| A member-side signer purpose for the late-sweep ladder | The member signs one ladder per host commitment it co-signs, paying only its `payout_script`, rungs stepped by nLockTime from L, top fee at most half the swept value (1.4); a member-side policy that does not bind a hostile member (D-towerfee-27) |
| `spec/safety-rule.md` | Owner decision 3's one-rate rule: the late-sweep ladder joins the penalty exception (Q2, 2026-12-17) |
| `CLAIM-WAYOUT.md` D-wayout-4, D-wayout-18 | Answered: this study adopts the twin and the 1.09 × (p − 330) figure |
| `docs/ROADMAP-1.0.md` 1, 2.2, 4.4, P-7, P-9 | Fee-paying towers move into 1.0 (D-towerfee-21); the build pieces of 13 in step 2; LH-1's decision before P-9 and FT-1 in P-7 |

---

## 13. Day one: the build plan, the roadmap, and the tests

Owner direction 4: fee-paying towers are in scope for 1.0, the first release for real money.

### 13.1 Where on the roadmap

- **LH-1's decision: before P-9** (the owner's go-ahead for design 2 to leave test builds). It changes the host's commitment scripts. Taking it after the payments signet run (P-10) would mean changing commitments that signet already ran. It is the one stated exception to "after the payments signet run". **FT-1's build goes with it** (round 2, rev348b L-R2): the leaf, the late-sweep ladder and their vectors are built in P-7 ("finish design 2"), so that the payments signet run (P-10) already runs on the final commitments. That adds FT-0's `channel.md` 4.3 part and FT-1 to P-10's critical path (D-towerfee-21).
- **Everything else: after P-10**, in step 2 of `ROADMAP-1.0.md` 4.4 (safe exits). It shares the exit engine (#260's fresh-txid push, 6.4a's payout procedure) and Slice 3's forced-exit work. The fee-tower signet set (FT-SN, below) becomes part of **0.9's done-when**, before the public signet binary.
- **The claim hook (FT-9)** waits for D-wayout-3. It is not on 1.0's critical path unless the owner adopts it.

### 13.2 The pieces, in order (each: tests first, written failing, asserting amounts)

| # | Piece | Lane | Depends on | Tests written first |
|---|---|---|---|---|
| FT-0 | **Specs**: `watchtower.md` 1, 2.6, 3, 8, 10 to 14; `exit.md` open point 49, 6.4a; `channel.md` 4.3 (LH-1); `THREAT-MODEL-2.md` B-28; `local-api.md` | SAFE (rule-changing specs) | owner answers on D-towerfee-7, -8, -15, -19 | — (specs; vectors for LH-1's leaf and the late sweep) |
| FT-1 | **LH-1**: the late leaf on the host's `to_local`, the member's late-sweep ladder per host commitment, the late-sweep blob on the existing tower, the host engine's deadline E − D_late − S_host and its sweep before L | SAFE (channel scripts, signing, tower blob logic) | FT-0's LH-1 decision, before P-9; **built in P-7** ("finish design 2"), before P-10 (13.1) | TF-T1a/b (HH-7l with LH-1); TF-T13 (an honest host at the corrected deadline keeps its `to_local`); vectors for the leaf |
| FT-2 | **The tower-fee signer**: 3.2's policy, a separate process, the float, the child log | SAFE (keys, signing) | FT-0 | TF-T7 (every refusal); TF-T4 (re-send bound); TF-T12 (a breach of the broadcaster burns at most the armed incidents' top rungs) |
| FT-3 | **The broadcaster engine**: parent + child packages, fresh txid each tip (#260's engine), the no-contest rule and roles, the conflict response (D-towerfee-22), the coin move on parent confirmation | SAFE (transaction building) | FT-2 | TF-T2 (the eviction and its cap; its pooled-cover and strict-prefund split is FT-5's), TF-T3, TF-T5, TF-T11 (a payout below the mempool minimum relays as a package), TF-T14 (coin moved in the next block) |
| FT-4 | **Publish-and-bump payouts**: 2.6 payout blobs on for the service, from E | SAFE (the tower's blob logic) | FT-3, FT-1 (TF-T10's LH-1 case) | TF-T10 (an absent, coinless member with a default-configured tower: the payout is published and the hold ended up to the cap) |
| FT-5 | **Orders, reservations and accounting**: the readable header, reservations, caps per incident, per user, per factory output and per operator; the free tier per outpoint; receipts | SAFE (budget rules that bound money) | FT-3 | TF-T2's mode split (pooled cover against strict prefund), TF-T8, TF-T9, TF-T15 (sybil sessions on one outpoint get one free allowance), TF-T16 (a blind order failing its trigger check pays nothing) |
| FT-6 | **The wallet side**: order creation, receipt checks (same block, latest logged fee, anchor netting), screens, TF alerts, the two-tower and independence checks | FAST for screens and plumbing; SAFE for the receipt checks | FT-5 | TF-T8 (wallet half); TF-T17 (provider is the LSP: cover not counted, TF-16) |
| FT-7 | **The built-in tower**: the fee account and its policy, live children, the own-output bump when unlocked, balance-backed rungs (with #347 D-wayout-1), the late sweep and ladders published live | SAFE (keys, signing) | FT-2's policy code, FT-1 | TF-T18 (node online: the payout confirms with no external spend; node off: the external tower takes over within `CLIMB` blocks) |
| FT-8 | **The provider reserve**: pool accounting, per-user bounds, published period spend | SAFE (money bounds) | FT-5 | TF-T19 (a pool at its period cap refuses, alerts, and never overspends) |
| FT-9 | **The claim hook** (only after D-wayout-3) | SAFE | #347's regtest | #347's twin regtest; TF-T6b (a helper funded to the deadline) |
| FT-SN | **Regtest suite, then a signet set**: TF-T1 to TF-T19 on regtest; on signet, an away member's payout published and bumped by an external tower, a hold ended, and LH-1's late sweep after a late host (signet runs are not made on this build machine) | — | FT-1 to FT-8 | — |

### 13.3 Tests owed (each asserting amounts, written failing first)

[R]
- **TF-T1a.** A late host replaces an away, coinless member's payout with its commitment. **With LH-1**: the commitment confirms, a tower publishes the late sweep within D_late, and the member receives b plus the host's `to_local` less the sweep's fee, to the satoshi; the tower spends 0.
- **TF-T1b.** The same **without LH-1**, as HH-7l with a tower capped at K. Host budget X < min(G, K): the payout confirms, and the member receives the payout's amount. X ≥ K: the host's commitment confirms, and the member receives exactly b; the tower's on-chain spend is 0 (its children were evicted).
- **TF-T2.** A 1,000-vB occupant on the payout. Under pooled cover the tower evicts it by default when two servers report it, and spends at most its cap; under strict prefund only up to the amount set.
- **TF-T3.** Cycling aimed at the tower's child for 20 blocks. The tower's on-chain spend is 0; the attacker's is at least the sum of the tower's evicted bids that miners took.
- **TF-T4.** A child re-sent after the parent confirmed alone. The tower's loss equals that child's fee less 240; the member's wallet bills 0.
- **TF-T5.** Two towers and the built-in tower on one parent. None evicts another's adequate child. Exactly one child confirms.
- **TF-T6.** An order for the host's forced-exit step is refused (TF-10), and nothing is signed.
- **TF-T6b.** A helper on the hooked twin, funded to the claim's deadline, is cycled every block from its first bid to the deadline: it re-bids a fresh child every block, never spends more than its reserved cap, and the claim is never held below the twin's rate (p − 570)/165 while the helper is bidding.
- **TF-T7.** The signer refuses: a child with a non-tower output, a fee over any cap, a rate over the estimate rule, a second live child on one parent, a gap in the log sequence.
- **TF-T8.** A receipt with a wrong fee, a coin proof by another key, a child mined after its parent, or a fee above the latest logged child's is refused or cut by the member's wallet, and the debit is not accepted (or is cut to the latest logged fee less 240).
- **TF-T9.** Strict prefund: a member with a 10,000-sat budget and five incidents; the tower's total debit on that member is at most 10,000.
- **TF-T10.** An away, coinless member; a tower in the service's default settings; the host pins the payout, then replaces it with its commitment. Assert what the member receives with LH-1 (b plus the host's side, less the sweep's fee) and without it (b, and the host's spend).
- **TF-T11.** A payout at 0.1 sat/vB while the mempool minimum is 5 sat/vB: the tower's package relays and confirms; the parent alone is refused.
- **TF-T12.** A broadcaster breach with 10 armed incidents: the loss is at most the sum of their top rungs; the float is untouched.
- **TF-T13** (corrected in rounds 2 and 3). An honest host confirms its commitment at E − D_late − S_host, at an adverse fee rate. Its delay-path sweep confirms at a height anywhere in its S_host-block window (c + W to L; cases: the first block, the middle and block L), while each rung of the member's late ladder is broadcast from its own lock height (round 3, rev348b L-R4): the lowest (nLockTime L) from block L + 1, the rung with nLockTime L + jk from block L + jk + 1, and none before. Assert: the host receives its `to_local` less its sweep's fee, to the satoshi; every rung is refused before its own height and finds its input spent after. A second case confirms the host's sweep only after L, at height h: the rung it races is the highest one final at h (nLockTime L + jk with L + jk < h), not the top rung; if the host's sweep out-bids that rung it receives its `to_local` less its own fee; otherwise the member receives it less that rung's fee. A third case confirms the commitment at round 1's E − D_late − 1 and shows the host alone for only 1 block (E − D_late − c), so that height is refused by the host engine. A fourth case (round 3, rev348b M-R3) shows the full loss stated in 1.4: at block L + 1 a member-signed sweep outside the ladder, paying any fee up to the whole value, is accepted by the late leaf, and the host's later sweep finds its input spent.
- **TF-T14.** On the parent's confirmation, the incident's coin is moved in the next block, and an older child broadcast afterwards is rejected.
- **TF-T15.** Ten sessions ask the free tier for one payout outpoint: one is served, nine are refused with TF-12.
- **TF-T16.** A blind order whose decrypted body names a host commitment: nothing is signed, TF-14 is raised.
- **TF-T17.** A provider that is the member's LSP is the only fee tower: the wallet does not count the cover, and raises TF-16.
- **TF-T18.** The built-in tower online bumps from the fee account, and the external tower (backup role) spends 0. Offline: the external tower acts after `CLIMB` blocks.
- **TF-T19.** A pool at its period cap refuses new incidents with an alert, and its spend never exceeds the cap.

---

## 14. What this study did not check

- **No regtest run** of any bump, occupant, re-send or LH-1 sweep. Every size and cost is reasoned from the specs' own figures ([R]).
- **LH-1's interplay** with the spare's spends after E (D-towerfee-16), with `host_force_by`'s placement in `exit.md` 4.4, and with restore identification (CH-23) was reasoned, not checked line by line.
- **The 153-vB child** assumes one P2TR coin. A P2WPKH coin is larger. Upstream sizes its child at 264 vB for its own input shapes.
- **HTLC endorsement and the jamming literature** are named, not read [U]. **Blinded-token payment** is named as a direction only [U].
- **The triage document holding OQ25** was not found on main, on any branch or in the reference documents.
- **The upstream wallet repository's issues** cited by #320 were not read.

---

## 15. Changes, round 1

The two reviews (`rev348a`, `rev348b`, both NACK) and the owner's directions of 2026-12-20, and where each is answered.

| Finding | Fix | Where |
|---|---|---|
| A-H1, B-H1: "closes B-28" is false; a capped tower is outbid | Restated as a price floor at the cap (MITIGATED up to the cap). LH-1 named as what closes it. The conflict response specified. TF-T1 split by host budget, with b asserted | 0, 1.2, 1.4, D-towerfee-1, -15, -22, 13.3 |
| A-H2, B-H2: the blind bump-only default never fires for an absent member, nor in a spike | Publish-and-bump is the service's default (2.6 payout blobs, parent + child packages); holds ended by default under pooled cover; bump-only kept only as a member-triggered option. TF-T10, TF-T11 | 1.1, 2.1, 7, D-towerfee-1, -7, -12 |
| A-M1, B-M1: the 93% figure | p − 570 for the twin, the anchor netted. Both baselines: 0.93 × (p − 570) against the twin; 1.09 × (p − 330) against the plain rung. Table redone | 1.3 |
| A-M2, B-L4: re-send bound understated; re-sends billed; the anchor billed | Exposure is the highest fee ever broadcast per incident, summed over armed incidents for a breach. Coin moved on parent confirmation. Debit only for a same-block child, at most the latest logged fee, less 240 | 3.1, 3.3, 8.3 |
| A-M3, B-H2: blind orders cannot be checked or reserved for | A readable header (kind, role, cap, end-height bucket); trigger-time checks that fail safe; the matching cost stated; an alternative design recorded | 7.2, D-towerfee-20 |
| A-M4, B-M3: the invariant against insurance, subscriptions and the free tier | The trade stated: strict prefund or pooled cover. The free tier is counted per payout outpoint on chain | 5.2, D-towerfee-8, -23 |
| A-M5, B-M2: builds on a NACKed D-wayout-3 | Built on #347's round 1: TRUC everywhere, the twin, the OD-35 analysis, a helper funded to the deadline; signals mapped onto the hook; "deterrent", not "insurance" | 2.4, 1.3, D-towerfee-2 |
| A-L1, B-M4: why upstream's pre-signed-child column is unused | The writer stores NULL and nothing reads it; the budget and deadline are taken from other columns | 10.1, the draft issue |
| A-L2, B-L3: upstream described too broadly | Escalation re-bumps with new txids; the real gaps named; client self-funding noted | 10.1 |
| A-L3: D1's constant | Both constants, with the case each applies to | 1.2, 4 |
| A-L4, B-L2: "only if bumped"; ephemeral anchors; PTLC | Reworded "cannot be made only if needed"; both options added | 5.5 |
| A-L5: push at the cap at the same fee | "At the cap less the incremental per push" | 5.1 |
| B-L1: owner decision 3 applied both ways | It covers what the member pre-signs, not the tower's own children | 5.5 |
| B-N1: the 1143/26 quote | Quoted in full | 3.6 |
| B-N2: D-towerfee-4's label | [OPTIONS], OD-35 governing | 11 |
| A-N1, B-N3: a gendered pronoun in "for the owner to post" | Neutral wording | 10.2, the draft issue |
| A-N2: #320's title | Current title used | 10.1 |
| Owner direction 1: the external tower and the built-in tower | Both designed, with the division of work | 2 |
| Owner direction 2: the per-attack table | Seven attacks | 4 |
| Owner direction 3: the provider reserve; the provider-LSP rule | Pool, per-user bounds, a second independent tower required | 5.3, 5.4 |
| Owner direction 4: day one | In 1.0; build plan, roadmap place, spec changes | 12, 13 |
| Owner: every known attack detected, logged and alerted | Every signal now alerts; signals added for B-28, sybil drains, burns, order mismatches, the built-in tower and independence | 9 |

---

## 16. Changes, round 2

The two re-checks of round 1 (`rev348a` and `rev348b`, "Re-check 1", both NACK on the same two Mediums), and where each finding is answered. Nothing else changed.

| Finding | Fix | Where |
|---|---|---|
| A M-R1, B M-R2: "together handle every known attack" overstates direction 1 | Section 0 restated: what the two parts close, what they only raise the price of, and the three gaps (the claim floor for an away member with no coin and no balance backing; the spare under B-28; B-28 without LH-1), each with what closes it or that nothing does yet. A residuals table in 2.3. The claim floor put to the owner | 0, 2.3, 4, D-towerfee-26 |
| A M-R2, B M-R1: under LH-1 the honest host had about 2 blocks to sweep | The heights stated exactly; L = E + W − D_late − 1 (the off-by-one); a host sweep window S_host; the host's deadline E − D_late − S_host and its sweep by L; `host_force_by` moves by D_late + S_host; the new sweep duty; why a different trigger does not help; the late ladder's top fee at most half the swept value. A row in section 4. TF-T13 rewritten to assert the host keeps its `to_local` across its window, with the round-1 height shown to leave 1 block | 1.2, 1.4, 4, 9 (TF-11), 12, 13, D-towerfee-15, -25 |
| A L-R1: build-plan ordering | TF-T6b defined; FT-1 added to FT-4's dependencies; TF-T2's mode split moved to FT-5 | 13.2, 13.3 |
| A L-R2: spec-change table | Rows for `safety-rule.md`, the member-side late-sweep signer purpose, and ROADMAP P-7 / P-9 | 12 |
| A L-R3: the free tier and 2.6 | The free tier bumps only a published or opted-in parent; it does not turn 2.6 on | 5.2 |
| A L-R4: pool sizing at R = 2 | R = 2 stated as #344's assumption; size to the since-2017 share at R = 0.1 | 3.5, 5.3 |
| A L-R5: B-28 row "with LH-1: nothing" | "Nothing for the host's side; up to the spare otherwise" | 4 |
| B L-R1: the occupant constant | 1,167·r − 242 for a keyless tower; − 462 only for the built-in tower's own-output child | 1.2, 4 |
| B L-R2: FT-1's build slot | FT-1 built in P-7, before P-10, on its critical path | 13.1, 13.2, D-towerfee-21 |
| B L-R3: the late ladder's locks | Stepped by nLockTime from L, inside the member's window | 1.4 |
| A N-R1, B N-R2: #347 cited at round 1 | Cited at round 2 (`262f0219`) | header, marks |
| B N-R1: "section 16" | Corrected | header |
| B N-R3: balance backing X | X = min(balance, k·p, X_abs) | 4 |
| A N-R2: #347 4.5 still says "paid insurance" | Not changed here: it is #347's text, for that study's next round | — |


---

## 17. Changes, round 3

Reviewer B's re-check 2 (`rev348b`, NACK on M-R3; reviewer A ACKed round 2), and where each finding is answered. Nothing else changed.

| Finding | Fix | Where |
|---|---|---|
| B M-R3: the late ladder's half-value cap binds only an honest member, so "a slow host keeps about half or more" understated the honest host's loss | Stated plainly: a host whose sweep misses L can lose its whole `to_local` to a hostile member; priced as a late-host penalty the size of the end-date one (about the capacity less b), the member's balance untouched; S_host sized on that basis; a script-enforced cap (host co-signed leaf) put to the owner as an option | 0, 1 (LH-1 row), 1.4, 4 (LH-1 row), D-towerfee-15, -25, -27 (new, [OPTIONS]), 12 |
| B L-R4: TF-T13 broadcast the top rung before its lock height | Each rung broadcast from its own lock height; case 2 asserted against the rung final at the host's sweep height; a case for the full loss | 13.3 |
