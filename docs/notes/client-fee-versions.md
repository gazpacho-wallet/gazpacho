# The member's own commitment at several fee rates? (design study)

Design note, draft 1, 2026-12-17. **Design only: no code, no spec rule change, no new fee rule.** Nothing here changes `spec/channel.md` or `spec/exit.md`; where the note sketches how versions would be built (section 7), that is a sketch for the owner's answer, not a proposal in force.

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Owner question, 2026-12-17: "should we implement this part you talked about from the designer". The part is the designer's "multiple versions with various feerates" for the client's own commitment (1143/21). In our registers it is D2B-9 (`docs/design-2026-12/DESIGN-2-BUILD.md`, recorded as a conflict with owner decision 3), S2-D17 and question Q2 (f) (`docs/SLICE-2-PLAN.md` 8), D24 and CN-D17 (`spec/channel.md` 6.1).

**Marks.** **[designer]**: quoted from his posts, read first-hand. **[inferred]**: our reading of what his posts imply for our construction. **[ours]**: Gazpacho's specs as merged on main. **[R]**: arithmetic done here from formulas in our specs; exact sizes come with the vectors those specs owe.

## Contents

1. Answer in brief
2. What the designer says
3. What we have today
4. Where versions would help, and where they would not
5. Incoming payments, replacement cycling and pinning
6. What versions would cost
7. Who pays, what the member can lose, and a dishonest host
8. Other ways to the same end
9. Fit with 1.0.0, liquidity sales and replaceable leaves
10. Options
11. Recommendation, when to build, and the question for the owner
12. Decisions, tagged
13. Sources

## 1. Answer in brief

- **Not for 1.0.0.** Signing the member's commitment at several fee rates would raise the fee a coinless member can pay on **one step** of its exit: the last one. Inside a factory that step is not the problem. A coinless member has to confirm the tree levels above its channel first. Each tree level is pre-signed at the tree rate and bumped only through a keyless 240-sat anchor, so without a coin it confirms at about 0.84 to 1.34 sat/vB, and anyone can pin it for about 234 sat. Our member commitment already reaches about 1.25 sat/vB without a coin, roughly the same as the tree levels. Raising the last step's ceiling while the steps before it keep theirs buys almost nothing [R, inferred].
- **The one case it helps:** before the end date, when the tree path down to the channel is **already confirmed** (the host published it and stopped before its own commitment), the member has no coin, fees are above about 1.25 sat/vB, **and** the member either wants its money before E or has a dated incoming payment. In every other case the member already has a way out that costs it nothing (the host's forced exit, `close_request`, the payout at E) [R].
- **It does not make a coinless member's incoming payment safe.** The deadline path still includes the tree levels, and fixed-byte transactions are not a defence against replacement cycling (`exit.md` 5.4). Payments that need an on-chain claim stay inside `UNPROTECTED_MAX` with or without versions (section 5).
- **It costs n times the host's MuSig2 signatures, n times the nonces, and n·k HTLC signatures per update (k = payment outputs).** It needs a per-version nonce rule on the member's **factory key**, where a mistake leaks that key, and n times as many host penalty data. The member's own tower does not change (section 6).
- **Recommendation: keep one rate (D2B-9 stands).** Rebuild the question when coinless members can get the tree levels confirmed above the anchor-only rate, or when channels keep running with their leaf already on chain. The question for the owner is in section 11.

## 2. What the designer says

### 2.1 The proposal (1143/21, "Asymmetric Onchain Fee Schemes For Poon-Dryja") [designer]

- :17: the summit's "next step" is "0-fee commitment transactions, with a common P2A output that either side can use to fee-bump."
- :19: "This has the drawback that it requires exogenous fees. If our base assumption is that clients do not afford their own UTXO (which is why they are sharing one with many other clients and the LSP in SuperScalar), then 0-fee commitment transactions are not good for clients."
- :21: "have multiple commitment transactions per commitment state with different feerates (dependent transactions such as HTLC-success and HTLC-failure would have the same feerate as the commitment transactions). This is kept incentive compatible by taking advantage of the asymmetry of Poon-Dryja commitment transactions: the side that holds that commitment transaction is the one whose funds are deducted from for fees of that commitment transaction. Obviously this means that clients with 0 funds in the channel cannot pay for the commitment transaction, but if the client has 0 funds, it does not matter if the client cannot unilaterally close anyway. The extended drawback, however, is that the maximum fee the client can pay is limited by how much money they have in the channel (HTLCs they offerred may be garnished similarly)."
- :25-27: "For the LSP side commitment transaction, use a P2A output so that onchain fees are paid exogenously" … "For the client side commitment transasction, use multiple versions with various feerates, funded endogenously by the client-side owned funds and possibly the HTLCs they offered."

(`docs/SLICE-2-PLAN.md` cites the HTLC clause as "line 20"; in the raw post fetched today it is line 21, the same paragraph. The post is unchanged since 2026-12-10: section 13.)

### 2.2 The context he gives elsewhere [designer]

- **Tree levels pay a small fee, paid by the LSP** (1143/13:7-11): "I intend that all tree nodes pay non-0 fee." "***tree node fees are default-paid by the LSP***." He also adds P2A outputs to tree nodes (1143/13:15-25). He does **not** propose fee versions for tree levels in his posts.
- **Coinless clients and the kickoff** (1242/1:700-701): "the client *has* to get the kickoff transaction confirmed onchain first. … during fee spikes, if the client cannot pay exogenous fees, it cannot initiate a unilateral exit." His answer is the inversion (1242/1:703-705): the timeout "forces the LSP to publish tree nodes of the timeout tree before the end of its lifetime."
- **The inversion reaches the channel** (1242/1:441-442): it "also forces the LSP to publish its commitment transaction before the end-of-lifetime. Standard Poon-Dryja mechanisms then ensure that the LSP publishes its ***latest*** commitment transaction."
- **A client with no coin waits** (1143/27): the client "can simply force a passive unilateral exit and recover its funds, including the outgoing HTLC"; "a truly destitute client might go to a competitor LSP, give them the signatures of the tree nodes".
- **Large balances keep a reserve coin** (1242/1:263-266; 1242/2:250-253): "the simple solution is for `B` to move some funds onchain and reserve it for paying for unilateral close fees", presented as "unlimited deposit insurance".
- **Versions are costly** (Bitcoin Optech podcast, 2024-10-31, at 20:21, about endogenous fees for the tree): "What we could do is that you could create multiple transaction trees and multiple versions of those transaction trees", and "it's going to require a lot of storage on clients because all of the possible paths need to be handled"; "we don't have any good ways to use endogenous fees without greatly increasing the number of transactions"; "the channel itself will have multiple funding outpoints and we'll need to be signing multiple versions of those." The podcast does not discuss fee versions of the client's commitment as such.

### 2.3 Reading [inferred]

1143/21 is titled for Poon-Dryja channels in general. In a channel whose funding is on chain, the client's commitment is the **whole** of its exit, so versions give a coinless client a complete exit at any rate its balance can pay. In SuperScalar the commitment is the **last** step of a path whose earlier steps are tree levels with LSP-paid fees and P2A. For those, the designer relies on the inversion (the LSP must publish) and on the client's reserve coin, not on versions. So the proposal carries over to a factory only for the last step. The rest of this note measures what that one step is worth.

## 3. What we have today [ours]

| Transaction | Pre-signed fee | Anchor | Coinless rate | Source |
|---|---|---|---|---|
| Tree levels (fixed kickoffs, leaf kickoff, leaf transaction) | R, default 0.1 sat/vB, host-paid | keyless 240-sat P2A | about 0.84 to 1.34 sat/vB by the anchor-only child; pinnable for about 234 sat | `exit.md` 5.1, 5.2, 5.5 |
| Host's commitment | `commit_feerate` ≥ R, host-paid | keyless 240-sat P2A | n/a (the host pays) | `channel.md` 4.4, 6.1 |
| **Member's commitment** | `commit_feerate` ≥ R, **host-paid** | **member-keyed 330-sat anchor, host-funded** (CH-2), anchor-only child pre-signed at every update | (f_cm + 330) / (V_cm(k) + 82): **1.25** sat/vB at k = 0, 0.51 at k = 12, 0.35 at k = 24 [R: f_cm = 20, 72, 123 sat at R; V_cm(k) = 197 + 43k vB, `channel.md` 6.4] | `channel.md` 4.1, 4.4, 4.5 |
| Member's HTLC transactions | 0 | broadcaster-keyed 330-sat anchor, host-funded, anchor-only child | about 1 sat/vB | `channel.md` 5.1, 5.3; CH-25 |
| Payouts at E | R, host-paid | keyless 240-sat P2A | anchor-only; **or any rate from the payout's own output** (unlocked, no coin) | `exit.md` 5.3 |

**What one rate costs a coinless member today**, worked in `channel.md` 6.4 for T1-4 at 10 sat/vB: leaving alone costs `C_leave` = 10,626 sat for the tree levels + 3,310 for the commitment + 1,370 for the sweep = 15,306 sat [ours]. Versions would pay the **3,310** from the member's balance; the **10,626** for the tree levels still needs a coin or calm fees [R].

**What decision 3 says.** "No multiple pre-signed fee rates" (owner decision 3, 2026-12-03, restated with register row 193 on 2026-12-07). Row 193's reasoning, that a low fee is "delay, never loss", holds for the member's commitment except where a dated payment rides on it (section 5). DESIGN-2-BUILD D2B-9 recommends one rate and records the conflict; Q2 (f) asks whether the owner wants the wider scope.

## 4. Where versions would help, and where they would not

"Helps" means a coinless member gets something it could not get without versions. Assumptions: 1.0.0 (K = 1, advanceless tree, no sales), design-2 payouts at E, fees above the coinless rates of section 3.

| # | Situation | Without versions | With versions | Helps? |
|---|---|---|---|---|
| 1 | Before E, host present; the member asks to leave (`close_request`, CH-21) | The host must publish the path and **its** commitment and pay every fee; the member's balance arrives on the host's commitment | Same | **No** [ours] |
| 2 | Before E, host present, it forces the member out (H-1, H6) | The host pays | Same | **No** |
| 3 | Before E, member **leaving alone**, host silent, path **not** on chain | Tree levels confirm at the anchor-only rate (0.84 to 1.34 sat/vB), or with a coin. The commitment comes last | The tree levels are unchanged and still block. The commitment was never the limiting step | **No** [R]: the first unconfirmed tree level is the limit |
| 4 | Before E, path **already on chain** (the host published it and stopped before its commitment, or fees rose between the leaf transaction and the commitment), no dated payment | The member's commitment confirms at about 1.25 sat/vB without a coin. Otherwise the member waits: for calm fees, for the host's commitment, or for E, when the channel payout pays it its **capacity** (≥ balance, CH-14) | Any rate the member's balance can pay (section 7), at once | **Yes, as speed only**: nothing is lost without it [R] |
| 5 | As 4, with a **released incoming payment** whose date is near | Coinless claim at about 1 sat/vB; counted in `UNPROTECTED_MAX` (L7 (a)) | Commitment and HTLC-success at the version rate, from the member's own funds | **Partly**: only if the path is already on chain; still exposed to the host's pin (section 5) |
| 6 | From E, channel output unspent | The channel payout pays the capacity and can be bumped from its own output with no coin (`exit.md` 5.3). The member never wants its commitment here, since it pays only the balance | Same | **No**: the payout is better for the member |
| 7 | From E, the host's late commitment races the payout (B-28) | The member bumps the payout from its own output | Same | **No** |
| 8 | Member with zero balance | Nothing to claim | No version can be funded (1143/21:21: "it does not matter") | **No** |
| 9 | Penalties against the host | One rung under the Slice 2 profile (`channel.md` 10.3a); Q2 (a) to (e) | Unaffected: penalties are a separate question | **No** (separate: Q2) |
| 10 | Locked wallet, member away | Locked watcher sends pre-signed bytes only | A locked watcher could pick a higher version without a key: the one real gain over a live child | **Only within case 4 or 5** |

**When does case 4 arise in 1.0.0?** With one member per leaf, only that member's exit or the host's forcing of it puts that leaf on chain. So the leaf transaction is confirmed but the commitment is not only if (a) the host started H-1 or answered `close_request` and then stopped before its commitment (the host is late, and the payout at E punishes it), or (b) fees rose in the blocks between the member's own leaf transaction and its commitment. Under nSequence 1 the commitment can follow one block after the leaf; a spike that lets the tree levels confirm at about 1.3 sat/vB and then blocks the commitment at 1.25 sat/vB one block later is narrow [R].

## 5. Incoming payments, replacement cycling and pinning

### 5.1 The deadline

A released incoming payment must be claimed by `go_on_chain_by(h)` (`exit.md` 4.4). The claim path is: the missing tree levels, the commitment, then the HTLC-success (`exit.md` 5.4, "dated path"). With versions as the designer describes them, the commitment and the HTLC-success would carry the version's rate. **The tree levels would not.** So a coinless member's dated path keeps its weakest steps [R].

### 5.2 Replacement cycling

`exit.md` 5.4 and 5.5 [ours]: cycling works on a transaction that has an output another party can spend while it is unconfirmed, or a conflicting spend of its input. "Fixed-byte children are not a cycling defence": a coinless or locked member's dated claim is "lost to cycling at a cost of about 2,000 sat per window".

- **The tree levels** keep their keyless P2A anchors. An attacker cycles there, at the old cost, whatever the commitment carries [ours].
- **The member's commitment.** No output of it can be spent by anyone else while it is unconfirmed (`channel.md` 4.4). Its only rivals are the **host's** commitments on the same funding outpoint. The host can conflict with any version by sending its current or a revoked commitment with a child on its P2A, then double-spend that child's coin. Each round costs the host about the fee of the member's version it displaced [R]. Versions give the member **n distinct txids**: a bounded climb of n rungs, never a fresh txid every block. So they raise the host's cost per stalled block up to the top version's fee, and no further [R, inferred from `exit.md` 5.4 rule 5].
- **If the host's current commitment confirms instead**, the member loses nothing. Its balance is on that commitment, and it claims the payment from it by the direct leaf, the fee coming from the payment (`channel.md` 6.1 table). If a revoked one confirms, the penalty answers it [ours].
- **The HTLC-success.** Before h, nobody but the member can spend the payment output of the member's own commitment (the host's timeout path waits for the expiry; the revoke path needs the member's secret). So this step is not open to cycling before h [ours, `channel.md` 4.3].

### 5.3 Pinning with fixed bytes

A version's fee is fixed when it is signed. To replace the host's conflicting commitment in a mempool, a version must pay more in **absolute** fee than that commitment and its child together, plus the incremental relay fee (replacement rule 3). Under TRUC the host's child can be 1,000 vB at a rate just below the market m, so the version must pay about m × 1,000 sat. On a commitment of about 280 vB with its child, that is a version at about 3.6 × m [R]. A live child funded by a coin can be sized for the pin; a pre-signed version cannot. The keyed anchor stops strangers, but this pin is the **host's**, and it comes through the conflict, not the anchor.

### 5.4 Conclusion for incoming payments [R]

Versions do not let a coinless member's dated claim leave `UNPROTECTED_MAX`. L7 (a) is evaluated when the payment is committed, while the tree is still off chain, so the tree levels decide it. In 1.0.0 no channel runs with its leaf on chain (section 4), so there is no state in which versions would change L6 or L7.

## 6. What versions would cost

Per new member commitment number (each payment moves it twice: once to add, once to settle). n is the number of versions including version 0 (today's, host-paid), and k the number of payment outputs (at most 24: `channel.md` 7.5). Sizes are [R] estimates from `channel.md` 4.1 to 5.3: a member commitment of about 248 + 43k bytes signed, a 64-byte BIP 340 signature, a 98-byte `partial_signature_with_nonce`, a 66-byte public nonce, an anchor-only child of about 131 bytes signed. HTLC transactions follow the designer: one set per version, at the version's rate.

| n | Host MuSig2 partials | Host HTLC signatures (k = 12 / 24) | Member signatures (anchor-only children) | Verification nonces the member sends | Extra wire bytes per update (k = 0 / 24) | Latest set the member stores (k = 0 / 24) | Journal written per payment, k = 24 |
|---|---|---|---|---|---|---|---|
| 1 (today) | 1 | 12 / 24 | 1 | 1 | 0 / 0 | 379 / 2,947 B | about 5.9 KB |
| 2 | 2 | 24 / 48 | 2 | 2 | 164 / 1,700 B | 758 / 5,894 B | about 11.8 KB |
| 4 | 4 | 48 / 96 | 4 | 4 | 492 / 5,100 B | 1,516 / 11,788 B | about 23.6 KB |
| 8 | 8 | 96 / 192 | 8 | 8 | 1,148 / 11,900 B | 3,032 / 23,576 B | about 47.2 KB |

The member's HTLC-transaction anchor children (CH-25) add n·k more member signatures if the HTLC transactions keep their keyed anchors. With the designer's same-rate HTLC transactions they could drop them.

**MuSig2 nonce safety.** The commitment is signed with the **member's factory key** (CN-2), the key that also signs its leaf transaction and payouts. Today each (commitment number n, side) has one verification nonce, completed at once and erased (CN-7, CN-8). With versions:
- every (n, v) needs its own verification nonce, and `extra_input32` must bind v (today: `funding_txid ‖ u64(n) ‖ side`);
- CN-8's "once" and "never at or below a number it has completed" become per (n, v);
- CN-13's "one commitment per number" becomes "exactly the n versions fixed by (n, v)";
- a bug that completes two versions with one secret nonce reveals the factory key.

The rules can be written, and the nonces stay random and in memory only, but this is new SAFE-lane surface in `signer/` for a small gain [R].

**Penalties the host needs.** Each version of a revoked member commitment has its own txid and its own `to_local` amount, so the host needs a penalty per version: n × (1 + 2k) transactions per revoked state. A host online with its keys builds them live from the shachain secret. **The host's** towers (`watchtower.md` 7.3) would hold n blobs per revoked member state, each about 11 KiB under the Slice 2 profile (`channel.md` 11.2) [R]. **The member's tower is unchanged**: it guards only against the host's commitment, which keeps one version (1143/21:25).

**Offline rounds.** None added. All versions travel in the same `commitment_signed`, and only the host and the member take part. `update_fee` still moves only version 0.

**Spec surface if built** [R]: `channel.md` 3.4 (nonces), 4.1, 4.5 (the member's `to_local` less the version's fee), 4.6 (trimming per version, since an HTLC transaction that pays a rate can trim a small payment, as BOLT 3 does), 5 (HTLC transactions per version), 6.1 (it reverses "Nothing pre-signed takes a fee from the member's balance"), 9.4 S2, 10.4, 11; `exit.md` 5.1, 5.10 and 6.3; `safety-rule.md` C8; the host's tower blobs. Two reviews, SAFE lane.

## 7. Who pays, what the member can lose, and a dishonest host

- **Who pays.** Version 0 stays as today: `commit_feerate` and the anchor, paid by the host. Version v pays its fee above version 0 **from the member's own balance**, as the designer says (1143/21:21, :27). HTLC transactions at the version's rate pay from the payment they claim. That departs from our rule that the member's balance never pays a pre-signed fee (`channel.md` 6.1), but it is the member's own choice to publish, and row 193's "whoever wants the coins out pays" covers it [inferred].
- **The most the member can lose.** The top version's fee, and only if that version is broadcast when a cheaper one would have done (a bug, or a thief who already holds the OS key store and can do worse). A revoked version costs the member its `to_local` to the host's penalty, as today; the version's fee comes out of the member's side, so the host loses nothing from a cheating member choosing a higher version [R].
- **Small balances.** A version must leave the member's `to_local` at 330 sat or more, so its rate is at most about (B_m − 330 + f_cm) / V_cm(k). At k = 0: **3.5 sat/vB at 1,000 sat, 23.8 at 5,000, 99.9 at 20,000, 506 at 100,000** [R]. A version the balance cannot fund is left out by a fixed rule, as `channel.md` 4.6 drops rungs, so both sides build the same set. At zero balance only version 0 exists (1143/21:21).
- **A dishonest host that co-signs only some versions.** The member MUST treat the set as one: it completes every version, verifies every partial and every HTLC signature, and journals them in one S2 batch **before** it revokes its previous commitment. A partial set is refused like any failed check (`channel.md` 7.4; the channel fails, 13.3, and the member sends `close_request`). It never revokes while holding only the cheap versions. A host that stops co-signing at a later update leaves the last complete set valid. The version rates must be a fixed table from the terms, never the host's choice per update, so both sides build identical bytes (`channel.md` 4.2's principle) [R].
- **Recognition.** The host's watcher must recognise any of n txids per revoked number. It can match by the `to_local` script, which is the same across a number's versions [R].

## 8. Other ways to the same end

| Alternative | What it gives a coinless member | Limits | Status |
|---|---|---|---|
| **One rate, keyed anchor (today)** | About 1.25 sat/vB at k = 0, no coin, no stranger can pin the child slot | Low ceiling, as the tree levels | [ours] CH-2, D2B-9 |
| **A larger host-funded member-keyed anchor** (say 5,000 sat instead of 330) | A higher coinless rate through the same one transaction, inside decision 3 | The anchor pays the member's key, so a member that closes alone with a coin child keeps it: the **host gives away** the anchor value at every unilateral close, an incentive to close. Its child is still pre-signed fixed bytes | Not recommended [R] |
| **A member-funded keyed fee output** (part of the member's balance moved into an immediately spendable keyed output on its own commitment) | Any rate, from its own balance, with **no coin**, through a live child: the designer's endogenous fee with one transaction | Needs an unlocked wallet. The output has no delay, so on a **revoked** commitment the member keeps it: the host's exposure grows by its value, which would need a cap (as `UNPROTECTED_MAX`) or a revocation leaf the host can race | A sketch only; not studied further here |
| **The host reserve, opt-in** (OD-16 (b), `terms.md` 4.2a) | Keeps the host something to lose at E, so the inversion (the host must publish) stays credible | Not a fee mechanism | [ours] decided |
| **`close_request`** (CH-21) | The host must publish the path and its commitment and pay for both by `CLOSE_ANSWER_BLOCKS` | Needs a host that answers; a silent host is case 3 or 4 | [ours] |
| **The payouts at E** | The capacity (≥ balance), bumpable from its own output with no coin | Waits for E | [ours] `exit.md` 5.3, 6.4; the designer's inversion (1143/26) |
| **A small confirmed coin** | Every step, live, climbable: the only cycling defence (`exit.md` 5.4 rule 6) | The member must get one on chain | [ours] `docs/notes/get-unstuck.md` (branch get-unstuck) 4; the designer's reserve coin (1242/1:263-266) |
| **A helper** | The tree levels and payouts through their P2A anchors | Never the commitment: it is revocable, so it is never shared, **with or without versions**; trust for timing | [ours] get-unstuck 5; the designer's competitor LSP (1143/27) |

## 9. Fit with 1.0.0, liquidity sales and replaceable leaves

- **1.0.0** (K = 1, advanceless, no sales). Section 4 finds one narrow case (4 and 5), and section 5 finds it does not change the payment caps. Versions would add SAFE-lane signer work and n-fold signing to every payment for a speed-up in a state that, in 1.0.0, arises only when the host stops halfway or fees spike between two consecutive blocks [R].
- **Liquidity sales** (`docs/full-scope` 02, K ≥ 2). Every sale step creates new channel outputs, and each channel signs its commitments again on the new outpoint. Versions multiply that work by n. If the tree ever gets its own fee versions (`docs/design-2026-12/INVERSION-PLACEMENT.md` option (c)), the commitments must be signed on every tree version's outputs too: n_tree × n_commit. That is the growth the designer warns of on the podcast ("all of the possible paths need to be handled") [designer, inferred].
- **Replaceable leaves** (03, a timed leaf). Each live leaf version is a different funding outpoint for the channel, and 03 already signs every channel on every live state. Versions multiply that by n again [R]. On the other hand, a replaceable leaf is exactly where a coinless member may find the tree on chain while its channel still runs, which is the case versions help. **That is the trigger to look again** (section 11).

## 10. Options

| | Option | Coinless gain | Cost | Decision 3 | Designer |
|---|---|---|---|---|---|
| A | **One rate, keyed host-funded anchor (today)** | About 1.25 sat/vB on the commitment, the same ceiling as the tree levels | None | Inside | Departs (D2B-9) |
| B | **Two versions:** version 0 as today plus one member-funded version at a fixed high rate | Case 4 and 5 up to that rate, balance permitting | 2× partials, nonces and HTLC signatures; per-version nonce rules on the factory key; the host's penalty data 2× | Outside: needs the owner's carve-out for the member's commitment | Follows, minimally |
| C | **Four versions** (version 0 + three member-funded) | A climb of 4 rungs in cases 4 and 5 | 4× (section 6) | Outside | Follows |
| D | **Eight versions** | A finer climb | 8×: about 47 KB of journal per payment at k = 24 | Outside | Follows |
| E | **A larger host-funded keyed anchor** | A higher fixed coinless rate | The host pays the member the anchor at every unilateral close | Inside | Neither |
| F | **A member-funded keyed fee output** | Any rate, live, unlocked only | The host's revoked-state exposure grows; new script | Inside (one transaction) | Follows his "endogenous" aim, not his mechanism |

## 11. Recommendation, when to build, and the question for the owner

**Recommendation: A, keep one rate in 1.0.0 (D2B-9 stands).** The member's commitment is not the coinless member's bottleneck inside a factory; the tree levels are. Versions do not move any payment out of `UNPROTECTED_MAX`. The one case they help is a speed-up the member can already get by waiting for the host's commitment or the payout at E. The cost is new signing surface on the member's factory key at every payment [R].

**When to build (B or C, never D first):** look again when **any** of these holds:
1. a coinless member can get the tree levels above its channel confirmed above the anchor-only rate (a member-keyed output on each leaf version, `INVERSION-PLACEMENT.md` (a′), or tree fee versions). The commitment then becomes the bottleneck;
2. channels keep running with their leaf on chain (03's timed leaf, or any 1.1 design where the leaf confirms before the channel ends). Then L7 could credit a version's rate, because the tree would no longer be in the claim's path;
3. the owner answers Q2 with (f), the wider scope;
4. signet or regtest measurements show members stuck in case 4.

If built, start with **C** (four versions), the rates a fixed table in the terms, the set refused unless complete, HTLC transactions at the version's rate. SAFE lane: two reviews, mutants, the signer boundary.

**The question for the owner, exactly:**

> Should the member's own commitment be signed at several fee rates, the extra fee paid from the member's own balance, as the designer proposes in 1143/21 (`D2B-9`, Q2 (f))?
> - **(A) No, keep one host-paid rate for 1.0.0** (recommended). Inside a factory the member must first confirm the tree levels above its channel, which have the same coinless ceiling (about 1.25 sat/vB), so versions help only when the host has already published the path and stopped, and they do not make an incoming payment safe without a coin. Revisit when one of section 11's four triggers holds.
> - **(C) Yes, four versions now**, which reads decision 3 as not reaching the member's own commitment. It costs four times the signatures and nonces on every payment, new nonce rules on the member's factory key, and four times the host's penalty data.

## 12. Decisions, tagged

- **D-clientfees-1** `[OPTIONS] The member's commitment at several fee rates — designer: "use multiple versions with various feerates, funded endogenously by the client-side owned funds" (1143/21:27), HTLC transactions at "the same feerate" (:21) — options: A one rate (today), B two versions, C four, D eight, E a larger host-funded keyed anchor, F a member-funded keyed fee output — choice: A for 1.0.0, recommended to the owner (section 11), since inside a factory the tree levels, not the commitment, bound a coinless member, versions leave every dated claim in UNPROTECTED_MAX, and they add per-version nonce rules on the factory key — revisit at any of section 11's triggers 1 to 4; if built, C first, SAFE lane.`
- **D-clientfees-2** `[DEVIATION] One rate on the member's commitment departs from 1143/21 (restates D2B-9 with its reason) — designer: versions for the client side; ours: one host-paid rate with a member-keyed 330-sat anchor and a pre-signed anchor-only child (CH-2, channel.md 6.1) — options: follow him; keep ours — keep ours: his proposal is for a Poon-Dryja channel whose commitment is the whole exit; in SuperScalar he leaves the tree levels to LSP-paid fees, P2A and the inversion (1143/13, 1242/1:700-705), and the inversion's payout at E pays our member its capacity — revisit as D-clientfees-1.`
- **D-clientfees-3** `[CRITICAL] If versions are ever built, one MuSig2 nonce per (commitment number, version) on the factory key — channel.md CN-7, CN-8, CN-13 assume one commitment per number — options: bind the version index in extra_input32 and make CN-8's "once" per (n, v); derive versions from one nonce (forbidden: two messages under one secret nonce reveal the key) — the first, with the version set completed, verified and journaled as one S2 batch before revocation, and a partial set refused — revisit never: this is a precondition of building B, C or D, not an option.`
- **D-clientfees-4** `[OPTIONS] A larger host-funded member-keyed anchor as a cheaper alternative — position: none from the designer; CH-2 fixes 330 sat — options: raise it; keep 330 — keep 330: the anchor pays the member's key, so a larger one is a gift from the host at every unilateral close and an incentive to close, while its pre-signed child stays fixed bytes — revisit if the host is willing to fund a fee allowance as a term, with the value counted against the member's balance.`
- **D-clientfees-5** `[UNCLEAR] A member-funded keyed fee output (option F) — designer: endogenous fees from client funds (1143/21:19, :27); ours: every member output on its own commitment is delayed or revocable — options: study it as a one-transaction alternative to versions; drop it — record it only: it moves revoked-state value out of the penalty's reach unless capped or given a revocation leaf, which needs its own review — revisit with trigger 1 or 2 of section 11.`

## 13. Sources

Fetched raw on 2026-12-17 by this job. Every hash equals the one `docs/design-2026-12/INVERSION-PLACEMENT.md` recorded on 2026-12-10, so the posts are unchanged.

| Post | sha256 of the raw text |
|---|---|
| 1143/13, implementation notes (fees, P2A) | `723eaf108ac7796768f945006e715bc1e992c862542659f8d06b170db40d3ee2` |
| 1143/21, CLTV extension and asymmetric fee schemes | `53d6f3c635871db28aa2dc979388e63df5382ff59f7f132adc8103fc9cd5beb1` |
| 1143/26, inversion of timelock default | `3686ea394d2eab1915693a11215b503fe59dbef60564fef0bf20c848244eb4a0` |
| 1143/27, inversion and HTLC timeouts | `ec3fad986098f48575dcf9b9f2d3e6eb92c119a8f4c00d77e91f63842026bf27` |
| 1242/1, SuperScalar with pseudo-Spilman leaves | `824d53c3fcfbf506913644ae94a58fe407d3137ab4299980b06dd0ce109f7fc6` |
| 1242/2, the client's account (deposit insurance) | `fb076336378f8880b38d1c60bb6bbf788ab6e7fdaae2c824a09a2845dd411ab2` |
| Bitcoin Optech, SuperScalar deep dive podcast, 2024-10-31 | the page, read for the passages at 15:22 and 20:21 quoted in 2.2 |

Ours, on main at the time of writing: `spec/channel.md` 3.4, 4.1 to 4.6, 5, 6.1 to 6.4, 7.3, 7.5, 9.4, 10.3a, 11.2; `spec/exit.md` 4.4, 5.1 to 5.6, CH-21; `docs/design-2026-12/DESIGN-2-BUILD.md` D2B-9, D2B-21; `docs/design-2026-12/EXIT-FEES.md` 1.1; `docs/design-2026-12/INVERSION-PLACEMENT.md` 2.7, 5, option (c); `docs/design-2026-12/REAL-PAYOUT.md`; `docs/SLICE-2-PLAN.md` S2-D17, Q2; `docs/notes/get-unstuck.md` on branch get-unstuck, section 3 row 4 and sections 4 and 5.
