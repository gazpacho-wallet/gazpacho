# A payout on the leaf kickoff's output: fixing the coinless member's freeze (verifyscope M2)

Design note, **draft 3, 2026-12-10**, after two rounds of independent review (revkicka, revkickb). Round 1: both CHANGES, no Highs, both recommending option (a) for K = 1 only. Round 2: revkickb APPROVE; revkicka one Medium, the payout invariant's direction. Draft 1 was at `7829d4de`, draft 2 at `e7243879`. Section 11 maps every finding to its change. **For two reviews (keys and money) before any code.** SAFE lane: it changes what a member signs and checks, the exit engine and the payout rules. Docs and spec only.

It **reverses owner decision Q1 (2026-12-03) for one-member leaves**, and it departs from the designer's construction (section 2). **The owner adopted option (a) on 2026-12-12 (OD-1)**; it may now be built. Section 12 restates the amounts under spare rule 1 (#234), which merged first.

**Marks**, as in `spec/exit.md`: **[S]** the designer's own words, cited as topic/post:line of the raw post; **[R]** reasoning or arithmetic done here, to be fixed by vectors. Amounts use T1-4 (4 members, `channel_sat` 100,000, depth 2) at R = 100 sat/kvB unless stated, with the sizes of `DESIGN-2-BUILD.md` 1.4.

## Contents

1. The finding
2. What the designer says
3. Why the gap exists in our tree
4. The options, with their accounting
5. Comparison and recommendation
6. The spec change (option (a), K = 1)
7. Tests
8. Mutants for the code that will follow
9. Decisions, tagged
10. What this note did not check
11. Changes after review
12. Under spare rule 1, and the owner's decision (2026-12-13)

---

## 1. The finding

`verifyscope` M2 (Medium; `spec/exit.md` 3.1 and 3.3, register rows 2d and 30): under design 2 the leaf kickoff's output into the leaf transaction has no payout. If the host publishes a member's path down to the leaf kickoff and then stops (path D2-5 of `DESIGN-2-BUILD.md` 1.5), nothing pays the member from E until the **leaf transaction** confirms. Its value outputs, the channel and the spare, both need the host's key, so the member cannot bump it from an output of its own. nSequence 1 keeps the channel payout out of a package with it, and TRUC forbids a grandchild. A member with no on-chain coin has only the keyless 240-sat anchor-only child (`exit.md` 5.2): a package rate of about 1.1 sat/vB over the 167-vB leaf transaction [X6]. While the market stays above that rate, the member's money is frozen. It is never lost, because nobody else can spend the leaf kickoff's output.

## 2. What the designer says

**His words put no `L & CLTV` branch on a kickoff output; after the inversion he does not draw the combined tree.** (kbsources, 2026-12-17, provenance corrected: draft 3 said "no alternate spend … before or after the inversion". His post-inversion words name only the `L & CLTV` branch, and he leaves the inverted combined tree "as an exercise to the reader" [S 1242/1:615-616]; that no inverted end-date transaction sits on a kickoff output is our reading of :692 with 1143/26:11 [R]. Dates and eras: `docs/KNOWLEDGE-BASE.md` 10.)
- **The inversion replaces `L & CLTV` on state outputs only.** 1143/26 defines it as a replacement for the branch on the outputs of state transactions: "Instead of having an `L & CLTV` branch at the transaction outputs of Decker-Wattenhofer state transactions, we can instead have the signatories sign an `nLockTime`d transaction that sends the funds to the clients" [S 1143/26:11].
- **Kickoff outputs never had that branch.** (kbsources, 2026-12-17: the sentence below is 1143/1:331 of 2024-09-16, written before the inversion and kept word for word in 1242/1; its place after :615 comes from that reuse, not from a new ruling.) In the SuperScalar section, **after** "we should use the 'inversion of timeout default' technique in actual implementations" [S 1242/1:615], he writes: "the outputs of kickoff transactions do not need the timeout branch `L & CLTV`. A kickoff transaction output ***MUST*** be consumed by the latest state transaction for that output, and the state transactions would have the timeout branch anyway" [S 1242/1:692].
- **The arity-1 kickoff that hosts the leaves has none either.** That is our leaf kickoff [S 1143/16:4-27].
- **"At each transaction output of the tree" [S 1242/1:351] is the plain timeout tree.** It belongs to the "Timeout Trees → Inversion" section, where every output carried `L & CLTV`. Kickoff and state layers only alternate from 1242/1:605 on. Draft 1 misread this.

**His answer to a coinless client in a spike is the LSP's incentive, not a client-side spend.**
- He names the weakness: "the client *has* to get the kickoff transaction confirmed onchain first … during fee spikes, if the client cannot pay exogenous fees, it cannot initiate a unilateral exit" [S 1242/1:700-701].
- His remedy is that "the inversion of timeout default … forces the LSP to publish tree nodes … before the end of its lifetime" [S 1242/1:703], and "the LSP ***must*** initiate the unilateral exit itself, *and* pay" [S 1143/26:18].
- Behind that remedy stand the poison [S 1242/1:228-240] and, in his earlier post, the burn transaction of 1143/16 (2024-10-02). (kbsources, 2026-12-17: his full write-up 1242/1 of 2024-11-04 has no burn; there the stock gets an end-date split among its clients and poisons [S 1242/1:615, :799-850], and the later source wins.) In 1143/16 he states the problem, that clients without "an existing onchain UTXO" cannot get newer states confirmed [S 1143/16:244-247], and answers it in the next paragraph with the burn [S 1143/16:249-286]. (kbpodcast, 2026-12-17: draft 3 said he "accepts" it there, which overstated him. He states the coinless weakness and calls it covered: "adding the next ingredient removes this weakness" [S 1242/1:269], and "the combination of both schemes covers that weakness" [S 1242/1:705].)
- **He does treat a host stopping above a leaf, once, as theft.** In 1143/13 (2024-09-26) the host confirms "tree nodes until the parent of the leaf" while a client without external funds "cannot feebump the latest leaf node", to get an older leaf confirmed; his answer makes that unprofitable [S 1143/13:17-40]. A stall that gains the host nothing he does not treat (kbsources, 2026-12-17; `docs/KNOWLEDGE-BASE.md` 10.3).
- A client who needs more than the inversion's coverage needs "an onchain UTXO it can use to pay for P2A exogenous fees" [S 1242/2:226-260].

**His stated goal is what (a) serves:**
- "the goal of SuperScalar is to be able to onboard people … who do not have an existing UTXO they can use to pay exogenous fees" [S 1143/13:9];
- under the inversion a client "does **not** need an external UTXO to pay for onchain fees on unilateral close" [S 1242/2:219-225];
- "As the clients have unilateral control of the outputs, they can trivially fee-bump this alternate timeout transaction to any level" [S 1143/26:16].

**Reading.** The designer relies on the LSP being made to publish [S 1242/1:703; 1143/26:18]. (kbpodcast, 2026-12-17, corrected: draft 3 began "The designer's own tree has the freeze M2 describes", which presented our inference as his position. What is his and what is ours: **his words** are that the inversion forces the LSP to publish tree nodes before the end, that kickoffs are tree nodes, and that the combination covers the coinless weakness [S 1242/1:703-705]. **Neither his posts nor the Bitcoin Optech deep dive of 2024-10-31 treat a host that publishes down to a kickoff output and stops there with nothing to gain** (`docs/KNOWLEDGE-BASE.md` 10; kbsources: the theft variant is in 1143/13:17-40). **Our inference** [R]: his tree can stall at that point too, with only the poison [S 1242/1:240] to push the host on; so the freeze is a case he left unaddressed, not one he accepted.) Two things break that reliance in Gazpacho 1.0.0:
- **No poison or burn.** Gazpacho 1.0.0 has neither (`exit.md` 1.1; `docs/full-scope/02-liquidity-sales.md` C-2, C-3). (kbsources, 2026-12-17: this is not why the gap exists. 1.0.0 never replaces a state, so a poison would have nothing to act on (`MILESTONE-TEMPORARY.md` MT-05), and the burn spends the stock below the leaf transaction, which the spare payout already covers at E. The gap is the missing end-date spend on the leaf kickoff's output while the leaf transaction's value outputs need the host's key: section 3.)
- **The host can stop halfway.** A host that publishes the leaf kickoff and stops loses its spare and its side of the channel (the capacity less b), as any late host does, and leaves the leaf transaction's fee above R to the member. (kbclean, 2026-12-17: "loses only its spare" corrected; in D2-5 the leaf's outputs all go to the member.)

So option (a) is a **deviation from the designer's construction**, made to reach his stated goal. It is not a return to his design. (kbclean, 2026-12-17: that holds for his timed construction, where the leaf is a replaceable state [S 1242/1:692]. `INVERSION-PLACEMENT.md` 0, written after this section, reads 1.0.0's whole tree, whose leaf transaction is fixed and never replaced, as his timeout-sig-tree, where an end-date transaction sits "at each transaction output of the tree" [S 1242/1:351]; on that reading (a) restores his rule for today's leaf. Either way the race it adds at E is of the same kind as the designer's own on the funding and upper outputs: it is over the late host's penalty, not the member's balance, as long as the member's bid stays within that penalty (6.4 step 2 of `exit.md`, "What this budget bids against").) Q1 read the construction correctly; what it did not weigh is the coinless freeze. In 1.0.0, post 692's reason, a race with a newer state, cannot arise: the leaf transaction is never replaced (advanceless, K = 1, no sales; `exit.md` 1.1). (kbpodcast, 2026-12-17: post 692 gives **two** reasons [S 1242/1:692]. The first, that the latest state must consume the kickoff output, is the one just named and does not apply here. The second, that "the state transactions would have the timeout branch anyway", holds for the leaf transaction's own outputs, but those payouts spend the leaf transaction, which must confirm first; that is M2's freeze [R]. His words there name the `L & CLTV` branch; that they withhold the inverted end-date transaction too is our inference [R]. Q-KB-4 in `docs/KNOWLEDGE-BASE.md` 9 asks the owner which tag to keep.)

## 3. Why the gap exists in our tree

Path D2-5, T1-4 [R; `DESIGN-2-BUILD.md` 1.4]:

| Transaction | Size | Pre-signed fee | Outputs | Who can bump it without a wallet coin |
|---|---|---|---|---|
| Leaf kickoff (published by the host) | 124 vB | 13 | 200,763 into the leaf transaction; P2A 240 | (already confirmed) |
| Leaf transaction | 167 vB | 17 | channel 100,253; spare 100,253; P2A 240 | **nobody**: both value outputs need the host's key; only the 240-sat anchor-only child |
| Channel payout (from E) | 124 vB | 13 | 100,000 to the member; P2A 240 | the member, from its own output |
| Spare payout (from E) | 124 vB | 13 | 100,000 to the member; P2A 240 | the member, from its own output |

At r = 10 sat/vB the leaf transaction needs a keyed child of 2,763 sat [R; EXIT-FEES 1.2]. That child is the only part that needs a wallet coin: each payout below can be bumped from its own output (`exit.md` 5.3). The host has frozen its own capital too, since the spare cannot be swept before the leaf transaction confirms. So this is a freeze the host causes at its own cost, not a theft.

## 4. The options, with their accounting

Every amount is to the satoshi at T1-4, R = 100 sat/kvB, and, where a market rate is needed, r = 10,000 sat/kvB (10 sat/vB) with a keyed child of V_c = 111 vB (EXIT-FEES 1.2's V_h). "Coinless" means the member's wallet holds no UTXO.

### (a) A pre-signed payout on the leaf kickoff's output at E, for one-member leaves only

**Scope: K = 1 only.** The kickoff payout is signed only where exactly one member is under the leaf kickoff's output. That covers every 1.0.0 leaf (owner decision 9). It rests on the **payout invariant**, stated in `exit.md` 3.1 and `safety-rule.md` C8 (draft 3: draft 2 stated it the wrong way round, which refused the kickoff payout itself and every upper payout): **a payout may be signed on a shared output only if, for every state that can later spend that output, the payout pays each member under it at least what that member would be paid at E under that state.** Three cases, each a vector (`tools/spec-vectors.py` AC6):
- **K = 1 kickoff payout: holds.** It pays 200,510; the only later state, the leaf transaction, pays the member 200,000 at E through the channel and spare payouts.
- **An upper tree payout of 1.0.0: holds.** The root output's payout pays each of its two members 201,016; the later states pay at most 200,763 (the depth-1 output's payout), 200,510 or 200,000.
- **K = 2 after a sale: fails.** The creation-time kickoff payout pays A 200,255; after A buys 150,000, the sale state pays A 274,616 at E. This is why K ≥ 2 is a blocker for 1.0's receiving-room phase ("Irrevocable" below).

**The transaction (the kickoff payout).**
- Version 3, lock time E, one key-path input spending the leaf kickoff's output 0 with nSequence 1.
- One output to the member's payout script (`exit.md` 3.4), no host output, a 240-sat P2A last.
- Fee ⌈R × 124 / 1000⌉ = 13.
- Its amount follows the existing tree-payout rule of `safety-rule.md` C8, unchanged. With one member under the output: payout capacity 100,253 plus the whole rest, 200,763 − 13 − 240 − 100,253 = 100,257, so **200,510** to the member, 0 to the host, and no division remainder.
- It has the shape and size of the depth-1 output's one-member payout of `DESIGN-2-BUILD.md` 1.4 (124 vB).

**Who signs.**
- The leaf kickoff's output is the BIP 86 key of MuSig2(host, member). Host and member each give one more partial signature in the creation tier (`signing-round.md` 5): one MuSig2 session and one nonce pair each, per leaf.
- It is released in the same tier, after commitment 0 (`exit.md` 3.3).
- The member rebuilds it and compares it byte for byte (C1), as every other payout.
- That output and the channel output share one key (D2B-18). BIP 341's sighash commits to the spent outpoint, amount and script, so a signature for one cannot spend the other [S: BIP 341].
- `channel.md` CN-3a ("the signing round signs the leaf transaction and the channel's payout under it … and nothing else does") gains the kickoff payout as a third allowed signature on that key (6 below). The member also refuses a "kickoff payout" whose input is the channel outpoint (RD2-15e).

**Funding.** Unchanged: 804,835. A payout is a pre-signed spend and adds nothing to the tree.

**Path D2-5 under (a).** The member does not publish the leaf transaction. From E it sends the kickoff payout. In calm fees it uses its anchor-only child. In a spike it bumps from its own 200,510 output (`exit.md` 5.3), which needs no wallet coin:

| | Today (no kickoff payout) | (a) |
|---|---|---|
| Member's transactions | leaf transaction + its child, channel payout + child, spare payout + child | kickoff payout + one own-output child |
| Paid to the member, before its own fees | 100,000 + 100,000 = **200,000** | **200,510** |
| Pre-signed fees and anchors under the leaf kickoff's output | 17 + 240 (leaf tx) + 2 × (13 + 240) = 763 | 13 + 240 = 253 |
| Member's cost at r = 10 sat/vB, no pin | 2,763 for the leaf transaction **from a wallet coin**, plus 2,337 + 2,337 for the two payouts from their own outputs | 2,350 − 13 = **2,337, from the payout itself** |
| Member nets at r = 10 sat/vB | 200,000 − 2,763 − 2 × 2,337 = **192,563** with a coin; **frozen** without one (194,900 if it leaves the spare unbumped until calm) | **198,173**, with or without a coin |
| Worst pin at r = 10 sat/vB | 11,763 from a wallet coin (EXIT-FEES 1.2), plus the payouts' pins from their outputs | **11,680**, from the payout itself (draft 3; revkickb L-R2a): the host's leaf transaction pinned just below r with a 1,000-vB child, 11,669 sat over 1,167 vB, replaced by the member's 235-vB package at 11,669 + 24 (incremental relay 0.1 sat/vB) − 13; 11,891 at a 1 sat/vB incremental fee. The payout's own P2A pin is 11,337, smaller. Vector AC6 |
| Host | 0 (and it loses the spare) | 0 (and it loses the spare) |

Check: 200,763 = 200,510 + 13 + 240; and the leaf kickoff's input 201,016 = 200,763 + 13 + 240.

**A host leaf transaction competing in a mempool at E.** One rule, one budget (it replaces draft 1's "wait A blocks, then replace"):
- **When.** From T_dl ≥ E, while the leaf kickoff's output is spent only by an unconfirmed transaction (the host's leaf transaction, alone or with a child), the member sends the kickoff payout's package **at once**, as a package replacement (one parent, one child; `exit.md` 5.8).
- **The budget** is 5.4's: 25% of the amount recovered, taken as the kickoff payout's whole value, 200,510, so 50,127 sat. The reason is that a competitor stuck in a mempool pays the member nothing while it is stuck. (kbclean, 2026-12-17, a description of this rule, not a change: once that competitor confirms, the member still gets at least b before its own fees, so only the kickoff payout less b is the host's penalty. A bid above it comes out of the member's own balance. Under spare rule 1 at T1-4 (ceiling 25,264, penalty 101,056 − b) that happens unasked in two cases: with b known to the engine, only for b > 91,069, where the penalty is below the 9,987-sat bid within the 10,000-sat fee cap, and by at most the cap less the penalty (for 75,792 < b ≤ 91,069 such a bid is over the cap and the person is asked, `exit.md` 6.4 step 2); with b unknown to the engine (after a start, until the channel tells it), for b > 75,792, up to 25,264, over the cap too. The question for the owner is in `docs/KNOWLEDGE-BASE.md` 9, Q-KB-1.) `exit.md` 6.4's "gain" budget, made for a competing host commitment that pays the member b, **does not apply** to this output.
- **In calm fees** the anchor-only child is enough. The package 13 + 240 = 253 sat over 124 + 65 = 189 vB beats a 17-sat leaf transaction alone under every incremental relay fee in use (17 + 189 = 206 < 253 at 1 sat/vB). So even a locked watcher replaces an unbumped leaf transaction.
- **Against a pin** (the host's leaf transaction with a TRUC child of up to 1,000 vB at a rate just below the market, unmined, so free to the host): the member must pay more than the host's package, about 17 + 1,000 × r_pin plus the incremental fee on 235 vB. Within 50,127 sat that covers a pin up to about 50 sat/vB.
- **What a host can do above that.** A host pinning just below a market above about 50 sat/vB delays the member until the market falls below its pin, while keeping a ~50,000-sat child in mempools that is spent if mined. While the pin holds this is a delay. It is not "never a loss": the host chooses when its leaf transaction confirms (it pays its child's fee), and the member then walks down as in the last bullet, to at least b before its own fees (B0-1 fix round 4, revkp4a H1). It is recorded as the residual of section 9.
- **What the fee cap judges the bid against** (B0-1 fix rounds 2 and 4; D-b012-14; revkp4a H1): what waiting for the host's leaf transaction can lose, `risk` = the kickoff payout less what the member secures **without the host** once that transaction confirms. That is b, what the host's commitment pays it, never more than the channel payout (0 while the wallet has not told the engine b), and **not** the spare payout: the spare races the host's 144-block CSV, and a host can pin its anchor (revkp4b L1). At T1-4 with b = 30,000: 200,510 − 30,000 = **170,510**; with b unknown, 200,510. This is above 50,127 for every rule-0 tree, so over the fee cap the bid still goes (FC-2: it rescues more than it costs), and the `exit_spend` record (field 14) and any ask show this figure. Round 2's 510 (the kickoff payout less the channel and spare payouts at face value) counted the leaf's payouts as certain, and is withdrawn.
- **[REVERTED] D-b012-21** (B0-1 fix round 3, 2026-12-14; reverted in fix round 4, 2026-12-15, after reviews revkp4a H1 and revkp4b M1 of #247). Round 3 capped this bid at 510 sat and otherwise waited for the host's leaf transaction. Both reviews showed that unsafe. The host controls when its leaf transaction confirms; it can then take the channel output by its commitment and race the never-bumped spare payout's 144-block CSV, so a member waiting under that rule keeps b + 97,663 (127,663 at b = 30,000) or, with the spare lost, 30,000, where this section's budget leaves it 194,436 at 5 sat/vB (revkp4a H1). And a 289-sat pin (0.25 sat/vB) froze the member for as long as the host liked, at any cap, with no bid and no ask (revkp4b M1). The bid is 5.4's budget again, as the bullets above say.
- **If the host's leaf transaction confirms first** (it out-bid the member, so it paid the real fee), the member walks down: the channel payout against the host's commitment (6.4's existing gain rule) and the spare payout against the spare's 144-block CSV. The member ends with **at least b before its own fees** (the host's commitment pays b; the channel payout pays 100,000 ≥ b), plus the spare payout if it confirms within 144 blocks (from B0-1 fix round 4 the engine bumps it from its own output, as `exit.md` 6.4 step 3 allows while that output exceeds ten times the child's fee: 2,337 at 10 sat/vB, at most 9,999 under rule 0, never under rule 1's 546; revkp4a H1; from fix round 5 it climbs to that cap on refusals without 5.4's stop after A, D-b012-27). A host can still defeat the spare payout (tentative, D-b012-27): a child of 9,889 sat or more on its P2A anchor cannot be evicted under the 9,999 cap (one of 9,888 is), so in a market above about 9 sat/vB sustained for the 144 blocks the host's CSV sweep takes the 100,000-sat rule-0 spare for about 10,000 sat (revkp5a L1, revkp5b M1; the documented limit). The host chooses when those 144 blocks start, by when its leaf transaction confirms: confirmed within 144 blocks before E, it shortens the member's race and can take the spare cheaply in any market (revkp6b L1). A pin between about 7,020 and 9,888 is evicted, but it makes the member pay up to 9,999 without asking (D-b012-28), at no cost to the host (revkp6b L2). Draft 1's "at least as much as the kickoff payout" was wrong: with the host's commitment the member gets b + 97,663 at 10 sat/vB (RD2-15c′).

**The host returns after E and confirms the leaf transaction first, with no commitment.** The member sends the channel and spare payouts, each bumpable from its own output. At r = 10 sat/vB it gets 97,663 + 97,663 = 195,326. The channel payout alone pays the capacity, 100,000, **before the member's own fees**. After them it can be below a b near the capacity (b = 99,000: 97,663 < b). The beneficiary pays above R (row 193), and the spare payout, a windfall, covers it while it confirms within 144 blocks (RD2-15c, b = 99,000).

**Other paths.** Unchanged:
- **H6 (forcing before E).** The host confirms the leaf transaction by about E − 160 at d = 3 (`exit.md` 4.4). The kickoff payout is not valid before block E + 1, so it never competes. Placement, `host_spare_by` and `host_force_by` are unchanged.
- **Leaving alone before E (U-1), payment claims before E (P-1).** Unchanged. They need the leaf transaction and the commitment, so the coinless cap `UNPROTECTED_MAX` stays.
- **A reorganisation around E.** The engine re-walks from the confirmed state (6.4). If the kickoff payout is reorganised out in favour of the host's leaf transaction, it goes down to the channel and spare payouts. If a leaf transaction confirmed at E − 1 is reorganised out, the kickoff payout pays (RD2-15g).

**Who publishes from E.** With the leaf kickoff's output unspent at E, every publisher sends the kickoff payout, never the leaf transaction: the wallet, its locked watcher (`exit.md` 6.6) and an opt-in publishing tower (`watchtower.md` 12, WT-1). The bundle keeps the leaf transaction for leaving alone before E.

**Trust.** No new host power: the kickoff payout pays the member only, and the output stays key-path only (D2-13R kept). No new member power before E. A member that publishes its leaf kickoff late, then takes the kickoff payout at E, can do so already today with the channel and spare payouts.

**Liveness.** A coinless, unlocked member is paid at E at any fee rate up to the pin residual above, by bumping from its own output as for every other payout. A locked watcher sends the anchor-only child only (`exit.md` 6.6). In a spike the payout waits for an unlock, never lost.

**Storage.** One more payout per member in `payouts_held`, the bundle and the tower's backup blob (`watchtower.md` 12): about 124 vB plus its child.

**Cost to the host.** Nothing in funding. In D2-5 the host loses 510 sat more than today: the pre-signed fees and anchors the member no longer spends. That case is already the host's failure.

**Irrevocable: why (a) is K = 1 only, and a BLOCKER for K ≥ 2 (1.0's receiving-room phase).** A payout with lock time E, once signed, stays valid for whoever holds it. Signing a new one later does not revoke it, and nothing orders the two (unlike Decker-Wattenhofer states). Draft 1's "re-sign it in every round" was therefore no remedy.

Failure, with sales (1.0's receiving-room phase), K = 2 leaf of A and B (`docs/full-scope/02-liquidity-sales.md` C-16 proposes exactly this payout):
1. A buys 150,000 of a 200,000 stock.
2. The host publishes the leaf kickoff and stops, or B is the host's sockpuppet.
3. At E, B publishes the creation-time kickoff payout. It pays A and B each 100,253 + ⌊(400,767 − 257 − 200,506)/2⌋ = 200,255.
4. Under the sale state A would be paid at E 100,000 + 150,000 + 24,616 = 274,616, and B 100,000 + 24,616 = 124,616. The sale step leaves a stock S₁ = 200,000 − 150,253 − 17 − 240 = 49,490, whose payout pays each ⌊(49,490 − 257)/2⌋ = 24,616. So A loses 74,361 and B gains 75,639 (the difference, 1,278, is the fees the shorter path saves). B may be the host's sockpuppet. Vector AC6, case 3.

02's coverage rule counts that frontier and tells A to publish its chain before E. That needs a reserve coin, which is M2's freeze again for the buyer. The same holds for the existing tree payouts on upper kickoff outputs once sales change any state under them.

**So:** once sales arrive (1.0's receiving-room phase), Gazpacho MUST NOT sign a payout on an output whose split a later state can change, unless that payout can be revoked or ordered: the designer's 1143/13 revocation secret, a poisonable payout, or a Decker-Wattenhofer-ordered construction (the 692 race). K ≥ 2 leaves with sales need another fix for M2 before they ship. Section 9 tags this CRITICAL for the receiving-room phase; it does not block the first milestone.

### (b) A fee reserve inside the leaf that the member can spend

A host-funded output of Q sat to the member's payout script, added to the **leaf transaction**. The member's child spends it directly and pulls the leaf transaction in by CPFP, with no P2A and no wallet coin. A variant puts it on the leaf kickoff, as a confirmed coin for a child on the leaf transaction's anchor; the accounting is the same, one transaction up.

- **Sizes.** The leaf transaction gains a 43-vB P2TR output: 210 vB, fee 21 (from 17).
- **Q, sized for a planning rate r_Q** (a new term): Q(r_Q) = ⌈r_Q × (210 + 111) / 1000⌉ − 21 = **3,189** at r_Q = 10 sat/vB. At lower market rates the child returns the change to the member.
- **Funding.** Each leaf's input grows by Q + 4: 200,763 → 203,956. The leaf kickoff's input becomes 204,209, the depth-1 kickoff's 408,675, and the root's, the funding, **817,607**: 12,772 = 4 × 3,193 more than 804,835.
- **Who gets Q.** The member, on every path where the leaf transaction confirms: the host's forcing (H6), the member leaving alone (U-1), and D2-5. At E, through the tree payouts' equal shares. The host gets it back only from a friendly or rotation close, so Q is a gift per forced member.
- **Who signs.** As today, plus a new output to the member's key in the leaf transaction's bytes. The leaf transaction no longer matches the import's builder byte for byte (`DESIGN-2-BUILD.md` 2.4 (c)), so the builder and `check_import` change.
- **Trust.** No new host power. **Liveness.** Bounded: a spike above r_Q freezes the member again. Spending Q needs the member's key. A pre-signed keyed child at r_Q would let a locked watcher use it, but it is one more pre-signed rate, which owner decision 3 and row 193 forbid. EXIT-FEES 3 (c) rejected per-member reserves on every step (59,240 sat per member at 10 sat/vB); this is the one-step version.

### (c) Keep today's tree; show the case in the join screen's worst-case cost; a mainnet R floor

- **Today's display.** `exit.md` 5.10 shows C_E = 5,100 (no pin) and 23,100 (worst pin) at r = 10 sat/vB, with `coin_for_end_date`. Under (c) the wallet would also say, when it holds no coin of at least the leaf transaction's child: "If the host publishes part of your path and stops, your money waits for fees to fall below about R." `terms.md` 9's join check already counts C_E in `need(f)`.
- **A mainnet R floor.** The member's `min_tree_feerate` defaults to a mainnet floor R_f. The leaf transaction then confirms alone whenever the market is at or below R_f.
  - At R_f = 10 sat/vB in T1-4 the host prepays 16,650 sat of tree fees instead of 171 (5.9's table).
  - P(R) rises from 253 to 1,490 on each of the 4 channel and 4 spare outputs.
  - Total: **26,375 sat more funding per T1-4 factory** (16,479 + 8 × 1,237) [R]. That is prepaid fee: returned to the host on a close, spent on the chain if published, or paid to the members at E.
- **Trust.** Unchanged. **Liveness.** A spike above R_f still freezes a coinless member, and today, at R = 0.1, a spike above about 1.1 sat/vB does. The freeze is a delay, never a loss (`exit.md` 5.10).
- **Who signs.** Unchanged.
- D2B-21's host reserve (`channel.md` 7.2, `host_reserve` ≥ C_E, pending owner question 6) makes the host, not the member, bear C_E's value. It does not unfreeze a coinless member: it is money the member receives at E, not a coin it holds before.

### (d) Drop the leaf kickoff for K = 1 (found here)

- **How it works.** The leaf transaction spends the depth-(d − 1) kickoff's output directly, and that output already has a tree payout.
- **Accounting, T1-4.** That output becomes 200,763, and its one-member payout pays 200,763 − 253 = **200,510**, as (a). The funding falls by 4 × 253 = 1,012 to **803,823**, and the path is one transaction shorter (n = d + 2).
- **Same exposure as (a).** It has the same 692 exposure and the same K = 1 restriction.
- **Why it is not proposed for 1.0.0.** It changes the import's tree shape, every txid and every vector, and breaks the byte-equality check of `DESIGN-2-BUILD.md` 2.4 (c). That alone settles it (draft 1's further reason, that sales need that kickoff, was weak: under a kickoff, the designer's alternation needs no second arity-1 kickoff).

### (e) Others considered and rejected

- **A larger keyless anchor on the leaf transaction.** Anyone can spend a P2A, and a child can pay its value to the child's own output while barely raising the package rate. It is a reserve for whoever comes first, not for the member.
- **A second pre-signed leaf transaction at a higher rate.** That is a multiple pre-signed rate, forbidden by owner decision 3 and row 193.
- **A member-only script path on the channel output after E.** It still needs the leaf transaction confirmed first.
- **nSequence 0 on the channel payout, bumping the leaf transaction through a grandchild.** TRUC forbids grandchildren, and version 2 reopens the free pin that nSequence 1 and TRUC closed (`exit.md` 5.5).
- **A tower paying the leaf transaction's child from its own coins.** It would work, but it puts tower trust and a cost on the member's fee path, and a tower holds no coins (`watchtower.md` 10).

## 5. Comparison and recommendation

| | (a) kickoff payout, K = 1 | (b) reserve Q | (c) accept + R floor | (d) no leaf kickoff |
|---|---|---|---|---|
| Coinless member paid in a spike at E | **Yes** (own-output bump, unlocked; a below-market host pin above ~50 sat/vB delays it) | Up to r_Q only | Up to R_f only | Yes, as (a) |
| Member's D2-5 receipt (before its own fees) | 200,510 | 200,000 + Q change | 200,000 | 200,510 |
| T1-4 funding | 804,835 (unchanged) | 817,607 | 831,210 at R_f = 10 sat/vB | 803,823 |
| New signatures | 1 MuSig2 session per member | none (new bytes) | none | none (new shape) |
| Tree bytes equal to the import | Yes (a payout is outside the tree) | No | Yes | No |
| Departs from | the designer's construction (1143/26:11; 1242/1:692; 1143/16), owner Q1, #508 | owner decision 3 if pre-signed | the designer's endogenous-fee goal (1143/13) | the import's shape |
| Usable with K ≥ 2 and sales (receiving-room phase) | **No** (irrevocable; blocker for that phase) | Yes, bounded | Yes, bounded | No (same as (a)) |
| Code | payout builder, C8 check, the exit engine's walk, CN-3a | builder, checks, terms | join screen text, a default | builder, checks, every vector |

`[OPTIONS] The coinless member frozen at the leaf kickoff (verifyscope M2) — designer: no alternate spend on kickoff outputs (1143/26:11; 1242/1:692, after :615; 1143/16), with the LSP's incentive as his remedy for coinless clients (1242/1:703; 1143/26:18), and no exogenous fees as his goal (1242/2:219-225; 1143/13:9); owner Q1: none on that output — options: (a) a payout on that output for K = 1 leaves; (b) a host-funded fee reserve in the leaf; (c) keep, show it in the worst-case cost, mainnet R floor; (d) drop the leaf kickoff for K = 1 — choice: (a), for one-member leaves only. It is the only option that pays a coinless member at any fee rate short of a costly host pin; it costs the host no funding and leaves the tree's bytes as the import builds them; and with one member and no state change below, the payout invariant holds, so post 692's race cannot arise. Keep (c)'s display with C_E restated (6). Keep D2B-21: it is about who bears C_E, not whether the member can pay it — revisit at 1.0's receiving-room phase (K ≥ 2 needs another fix, section 9 CRITICAL), or if the owner keeps Q1, in which case adopt (c) with its display mandatory and the R floor optional.`

(kbsources, 2026-12-17, provenance note on the tag above; description only: the designer's words withhold the `L & CLTV` branch from kickoff outputs (1143/1:331, kept as 1242/1:692); the inverted combined tree he leaves "as an exercise" (1242/1:615-616), so "no alternate spend" there is our reading. `docs/KNOWLEDGE-BASE.md` 10.3.)

## 6. The spec change (option (a), K = 1)

Made in this pull request, in `spec/exit.md`, `spec/safety-rule.md` and `spec/channel.md`, each marked "(KP, 2026-12-10; PROPOSED)" until the owner adopted (a) on 2026-12-12 (OD-1), and now "(KP, 2026-12-10; owner OD-1 (a), 2026-12-12)". Both reviews passed (ACK on draft 3), so it may be built. The amounts in this section and sections 4, 7 and 8 are spare rule 0's; section 12 restates them under spare rule 1, the tree every new design-2 factory has.

| Where | Change |
|---|---|
| `exit.md`, changes section | Lists the edits below, with draft 2's |
| `exit.md` 3.1 | The leaf kickoff's output in a one-member leaf: "From E, also by: **its payout** (the kickoff payout)". The **payout invariant**, and the blocker for K ≥ 2 (receiving-room phase) |
| `exit.md` 3.3 writer | The payout on every shared output, the leaf kickoff's output included where one member is under it |
| `exit.md` 3.3 reader | The kickoff payout rebuilt and checked like every tree payout. The key-path-only rule on that output stays (a script path for the host would void the payout before E) |
| `exit.md` 5.10 | C_E is the kickoff payout's own-output bump: c(r) = max(0, ⌈r × (124 + 111) / 1000⌉ − 13), 2,337 at r = 10 sat/vB (worst pin 11,680, from the host's pinned leaf transaction; 11,891 at a 1 sat/vB incremental fee), paid from the payout, with no wallet coin |
| `exit.md` 6.4 step 2 | The leaf kickoff's output is walked like any other. A host leaf transaction in a mempool is replaced at once, within 5.4's budget on the whole kickoff payout; 6.4's gain budget does not apply to that output |
| `exit.md` 6.6 | From E, with the leaf kickoff's output unspent, the watcher sends the kickoff payout, never the leaf transaction |
| `exit.md` 11.1, 11.4 | Simulator item 1b; regtest RD2-15a to RD2-15g (7 below) |
| `exit.md` 12 point 3 | Reopened, with this note's recommendation |
| `exit.md` 13 item 1 | No output in a one-member leaf without a payout |
| `safety-rule.md` C5 | The key-path-only rule kept; its reason restated |
| `safety-rule.md` C8 payouts row | The exception limited to leaves with more than one member; the payout invariant (draft 3: its direction corrected) |
| `safety-rule.md` 13 | The refusal tests for a missing or wrong kickoff payout |
| `channel.md` CN-3a | The kickoff payout is the third signature allowed under the shared key |
| `docs/full-scope/02-liquidity-sales.md` | C-16 marked a BLOCKER for the receiving-room phase |

**Owed elsewhere, after the owner's answer** (not changed here, so that no code follows an undecided rule):
- `DESIGN-2-BUILD.md` 1.2, 1.3, 1.5 D2-5, the `payout.c` skip, CH-1 (line 300, as CN-3a), W1's "leaf transaction no earlier than E − S_spare + B" rule and RD2-3. Under (a), RD2-3 becomes RD2-15a's calm-fee case: the member sends the kickoff payout and never the leaf transaction.
- `local-api.md` `exit_cost`: `at_end_date_sat` becomes 2,337 at T1-4, r = 10 sat/vB, and `coin_for_end_date` is dropped or always `enough`. This is a FAST follow-up.
- `terms.md` 9's `need(f)`: C_E leaves the wallet-coin sum.
- `journal.md` `payouts_held`: no format change; one more entry of kind `tree`.
- `watchtower.md` 12 and WT-1: the backup blob carries the kickoff payout. An opt-in publishing tower sends it, never the leaf transaction, while the leaf kickoff's output is unspent at E.
- Vector X11 gains the kickoff payout's bytes, txid, sighash and amount: 200,510, fee 13, anchor 240 at T1-4, R = 100.

## 7. Tests

Every finding becomes a failing test first (owner, 2026-12-08). RD2-15a is written against today's code first, where it **fails**: the member is not paid during the spike. The kickoff payout makes it pass. RD2-15b keeps today's behaviour in the suite through a test-only builder hook.

**Simulating a fee spike on regtest.**
- **The spike.** The test's mining node runs with `-blockmintxfee=0.0001` (10 sat/vB), so its block templates take only packages at or above 10 sat/vB, while the relay floor stays 0.1 sat/vB. Low-fee packages are accepted into the mempool but never mined, which is a spike seen from the member's side, and deterministic.
- **The exact rate passes.** A package at exactly 10.0 sat/vB is included, since block assembly skips only below the minimum.
- **Ending the spike.** The node restarts with the default; the mempool persists. An equivalent without a restart: the harness mines with `generateblock` and picks the transactions itself by package rate.
- **The setup.** Two nodes as two operators (Slice 1.5 harness); `GZ_BITCOIN_BIN` Bitcoin Core 29.1 or later; separate `gazpacho-test` processes; T1-4 at R = 100.
- **The member.** m1 at depth 2 with balance b = 30,000 unless stated. **m1's wallet holds no UTXO**, asserted by `listunspent` before E.
- **The ledger.** A chain ledger accounts every satoshi of the funding.
- **vsizes** are read from the node; the figures below use T1's sizes (payout 124, own-output child 111).

| # | Scenario | Asserts |
|---|---|---|
| **RD2-15a** | **Host publishes m1's path to the leaf kickoff and stops; spike from E − 10 to E + M_spike + 1.** m1 unlocked, coinless | At tip E − 1 the kickoff payout is refused as non-final. From tip E, m1 sends it with its anchor-only child: in the mempool, not mined. Within `CLIMB` blocks m1 replaces that child with a child on its own output of exactly ⌈10,000 × (124 + 111) / 1000⌉ − 13 = **2,337**. The package is mined during the spike. m1's sweep destination holds exactly **198,173**. No confirmed transaction has an input from m1's wallet other than the payout's output. The leaf transaction is never broadcast by m1 and never confirms. The host receives 0. Ledger: the leaf kickoff's 201,016 = 198,173 + 2,337 + 13 + 240 (kickoff payout) + 13 + 240 (leaf kickoff) |
| **RD2-15b** | **Baseline: a tree without the kickoff payout**, built with the test-only hook `--test-no-kickoff-payout` (host side; the members' check runs in its pre-KP form for this test. The hook disables a member-side safety check, so it is compiled out of release builds like every other test hook, and a release-binary test asserts that the flag is refused). The same spike | The leaf transaction with its anchor-only child is accepted into the mempool and **not mined** for M_spike + 1 blocks past E. m1 has 0 confirmed from the factory (frozen); nothing of m1's is spent by anyone else. After the spike ends: leaf transaction, then the channel and spare payouts with anchor-only children; m1 gets exactly 100,000 + 100,000. The same tree under the KP members' check is refused as a missing payout (RD2-15e) |
| **RD2-15c** | **The host returns after E** and gets the leaf transaction confirmed with its own child, at 10 sat/vB, before m1's package (spike on). Run at b = 30,000 and at **b = 99,000** | m1 sends the channel and spare payouts, each bumped from its own output by exactly 2,337. m1 receives exactly 97,663 + 97,663 = 195,326 in both runs (≥ b in both, through the spare). The host receives 0 from that leaf. The host's spare sweep is not valid for 144 blocks and never confirms |
| **RD2-15c′** | As RD2-15c, b = 30,000, and the host also broadcasts its latest commitment as soon as the leaf transaction confirms, with a child paying 10 sat/vB | Either the commitment confirms (m1's output on it holds exactly 30,000; with the spare payout's 97,663, m1 ends with exactly 127,663), or the channel payout confirms (m1 ends with exactly 195,326). Asserted per branch from the chain; never below b + 97,663 |
| **RD2-15d** | **m1 locked through the spike**, watcher on, coinless | The watcher sends the kickoff payout with its anchor-only child only, and **never broadcasts the leaf transaction** (asserted from every node's mempool and the watcher's log). Not mined during the spike, and m1 loses nothing. After unlock, the wallet bumps from the own output; m1 ends with exactly 198,173 |
| **RD2-15e** | **Refusals** at signing, design-2 profile, one-member leaves: the kickoff payout missing; 1 sat short (200,509); 1 sat over (200,511, fee 12); a host output added; lock time E − 1; lock time E + 1; nSequence 0xFFFFFFFE; nSequence 0; paying the factory key instead of the payout script; its input the **channel outpoint** (same scriptPubKey) instead of the leaf kickoff's output 0; its input vout 1 | Each refused with its reason (missing payout: `safety-rule.md` 12 value 1; amounts or bytes: C8; script: 128). Nothing signed; no `round_ack`; the exposure set unchanged |
| **RD2-15f** | **The host's leaf transaction stuck in the mempool at E.** (i) The host broadcasts the leaf transaction alone (17 sat, 0.1 sat/vB) at E − 2; a mild market, `-blockmintxfee=0.00001` (1 sat/vB), so it is not mined while m1's anchor-only package (253 sat over 189 vB, 1.34 sat/vB) is. No `prioritisetransaction`: it would change the fees the replacement rules compare; (ii) spike on, the host's leaf transaction with a TRUC child of exactly 1,000 vB paying 9,500 sat (9.5 sat/vB, below the spike, so never mined); (iii) spike at 100 sat/vB (`-blockmintxfee=0.001`), the host's child of 1,000 vB paying 90,000 sat, above m1's budget of 50,127 | (i) At tip E, in the same block step, m1 broadcasts the kickoff payout with its anchor-only child and it **replaces** the leaf transaction (asserted at tip E, not E + A); m1 ends with exactly 200,510; the leaf transaction never confirms. (ii) At tip E m1's package with an own-output child replaces the host's package, asserted in the **mining node's mempool** after relay from m1's node over the peer-to-peer network (1P1C package relay, Core 28 or later), not only through m1's `submitpackage`: the child's fee is the node's minimum for the replacement and at least the 10 sat/vB rate, at most 50,127; m1 ends with exactly 200,510 less that child fee, read from the chain, and the ledger balances. (iii) m1 does **not** replace (over budget); nothing of m1's is spent; after the spike ends the host's leaf transaction confirms (the host pays 90,017), and m1 gets exactly 100,000 + 100,000 from the payouts below with anchor-only children |
| **RD2-15g** | **Reorganisations around E.** (i) The kickoff payout confirms in block E + 1; at both nodes `invalidateblock` on it; the host's leaf transaction is mined in its place. (ii) The host's leaf transaction confirms at E − 1 and is reorganised out at depth 1, with nothing in its place | (i) m1's engine goes down to the channel and spare payouts; `ended_how` records them; m1 ends with exactly 100,000 + 100,000 (anchor-only children, calm); the ledger balances. (ii) From E, m1 sends the kickoff payout; m1 ends with exactly 200,510; no `exit_ended` was written for the reorganised branch |

**Simulator (`exit.md` 11.1 item 1b).** D2-5 at every depth (1, 2, 3) with a market above the anchor-only rate from E: a coinless, unlocked member ends with exactly the kickoff payout less its own-output child, at least b. With a mutated tree that has no kickoff payout, the member is not paid within the scenario's window. RD2-15f (i) to (iii) as simulator cases, with the replacement decided at tip E.

**If the owner had kept Q1 (option (c); not taken, OD-1 (a), 2026-12-12):** RD2-15b becomes the asserted behaviour, and the join-screen test adds "`coin_for_end_date` = `none` shows the delay sentence" (`local-api.md` 14.1).

## 8. Mutants for the code that will follow

On the changed lines only, each to be killed by the tests above:
1. The builder skips the kickoff payout again (RD2-15e "missing", RD2-15a).
2. The kickoff payout's amount off by one either way (RD2-15e, X11). Draft 1's "remainder sent to the member" variant is equivalent at K = 1, where there is no remainder, and is dropped.
3. The C8 check accepts a host output, lock time E ± 1, nSequence other than 1, or an input other than the leaf kickoff's output 0 (RD2-15e).
4. The exit engine or the watcher publishes the leaf transaction instead of the kickoff payout in D2-5 at E (RD2-15a, RD2-15d).
5. The own-output child not offered for the kickoff payout (RD2-15a).
6. The mempool-competitor rule:
   - waiting A blocks: killed by RD2-15f (i), which asserts the replacement at tip E;
   - never replacing: killed by RD2-15f (i);
   - using 6.4's gain budget: killed by RD2-15f (ii), where the needed child exceeds the gain of about 5,184;
   - no budget: killed by RD2-15f (iii).
7. The K = 1 condition dropped, so a payout is built on a K ≥ 2 leaf kickoff's output: a unit test of the builder and of C8 with a two-member leaf, refused. **The payout invariant's check** gets AC6's three vectors as unit cases: the K = 1 kickoff payout (200,510 against 200,000) accepted; the root output's payout (201,016 against 200,763) accepted; the K = 2 kickoff payout after the sale (200,255 against 274,616) refused. A mutant that reverses the comparison (draft 2's wording) fails the first two; one that drops the check fails the third.

## 9. Decisions, tagged

- `[OPTIONS] The coinless member frozen at the leaf kickoff (verifyscope M2)`: see section 5.
- `[DEVIATION] A payout on a kickoff output — the designer: none on kickoff outputs (1143/26:11 limits the inversion to state-transaction outputs; 1242/1:692, after :615; 1143/16's arity-1 leaf kickoff); owner Q1 and upstream #508: none — options: deviate for one-member leaves; keep the construction and accept the freeze (c) — choice: deviate, pending the owner, to meet the designer's own goal of no exogenous fees for clients (1242/2:219-225; 1143/13:9). His construction leans on poison and burn incentives (1143/16) that Gazpacho 1.0.0 does not have, and in a one-member, advanceless leaf no newer state exists for the payout to race (692's reason) — revisit at the owner's answer, and when INVERSION-PLACEMENT.md lands: this tag's wording depends on its reading (revkicka R2-L1). If it maps Gazpacho's advanceless upper kickoffs to the designer's kickoffs, 1.0.0's existing payouts on upper kickoff outputs (design 2, #508) are the same deviation, pre-existing, and Q1's reversal becomes a consistency fix. If it maps them to his state layers, the leaf kickoff stays his arity-1 kickoff and this tag stands. The mechanics, amounts, tests and the K = 1 limit do not depend on the reading. Ask upstream, by hand-off only, whether #508 should add it for one-member leaves.`
  - Provenance note (kbsources, 2026-12-17; description only, the choice and the tag unchanged): "none on kickoff outputs" is his `L & CLTV` sentence of 1143/1:331, written before the inversion and kept in 1242/1:692; that the inverted payout is withheld there too is our reading (1242/1:615-616 leaves that shape "as an exercise"). "Leans on poison and burn incentives that Gazpacho 1.0.0 does not have" overstates the cause: 1.0.0 replaces no state, so a poison has nothing to act on, and his own 1242/1 has no burn. The freeze comes from the missing end-date spend on that output (section 3). `docs/KNOWLEDGE-BASE.md` 10.3.
- `[CRITICAL] (for 1.0's receiving-room phase, not the first milestone) A kickoff payout is irrevocable — a payout with lock time E stays valid once signed; re-signing does not revoke it, and with K ≥ 2 and sales a creation-time kickoff payout moves value from a buyer to another member, possibly the host's sockpuppet (4 (a), "Irrevocable": A loses 74,361 and B gains 75,639 in the example, vector AC6 case 3) — options: the payout invariant (sign a payout only if it pays each member at least what any later state pays it at E); a revocable or ordered payout (1143/13's secret, a poisonable payout, a Decker-Wattenhofer-ordered construction); coverage plus a reserve coin, which is M2's freeze again — choice: the invariant now, in exit.md 3.1 and C8; K ≥ 2 leaves with sales are blocked until another fix for M2 is specified and reviewed (docs/full-scope/02 C-16) — revisit when the receiving-room phase's leaf rounds are specified. The same invariant binds the existing tree payouts on upper kickoff outputs once sales change any state under them.`
- `[OPTIONS] A host leaf transaction in a mempool at E (the kickoff payout's competitor) — options: wait A blocks, then replace (draft 1); compete at once within 6.4's gain budget; compete at once within 5.4's budget on the whole kickoff payout — choice: at once, 5.4's budget on 200,510 (50,127 sat). A stuck competitor pays the member nothing. The gain budget lets a below-market host pin restore the freeze for free (revkickb M3). Waiting lets a late host's leaf transaction and commitment confirm first (revkicka M3). In calm fees the anchor-only child alone replaces an unbumped leaf transaction — revisit with RD2-15f's figures.`
- `[REVERTED] D-b012-21 (B0-1 fix round 3, 2026-12-14; reverted in fix round 4, 2026-12-15) The bid against the host's leaf transaction — round 3 chose (d), at most the risk (510 sat at T1-4), waiting for the leaf transaction otherwise — reverted to (a), KP 4 as written (5.4's budget on the whole kickoff payout, 50,127 sat), the fee cap judged on what waiting can lose (the kickoff payout less b, the spare not counted): revkp4a H1 showed that a host that controls when its leaf transaction confirms takes the channel output above b by its commitment and races the spare's CSV (the member keeps 127,663 or 30,000 at b = 30,000, against 194,436 under (a) at 5 sat/vB); revkp4b M1 showed a 289-sat pin freezing the member indefinitely, with no bid and no ask — the coordinator's decision, logged; the entry before this one stands.`
- `[UNCLEAR] The pin residual — a host pinning its leaf transaction just below a market above about 50 sat/vB (its child above m1's 50,127-sat budget) delays a coinless member until the market falls below the pin; the host keeps that child in mempools, where it is spent if mined — options: accept (a delay while the pin holds; if the host then confirms its leaf transaction, the walk down of 4 (a), at least b before the member's own fees: not "never a loss", B0-1 fix round 4); raise the budget toward 90% — choice: accept with 5.4's 25%, the same as every other payout — revisit if mainnet fee data shows sustained spikes above 50 sat/vB.`
- `[UNCLEAR] A locked, coinless member in a spike — exit.md 6.6: a locked watcher sends only the anchor-only child — under (a) the kickoff payout waits for an unlock in a spike, as every payout does — options: accept; a pre-signed own-output child (a second pre-signed rate, forbidden by owner decision 3) — choice: accept: the money is delayed until unlock, never lost — revisit if row 193 is reopened.`

## 10. What this note did not check

- No code was built or run. Every amount is [R] until vector X11 fixes it.
- The 111-vB own-output child assumes one P2TR key-path input and one P2TR output, as EXIT-FEES 1.2.
- The replacement fee in RD2-15f (ii) is left to the node's rule (incremental relay fee and package RBF) and read from the chain, not computed here.
- Whether `-blockmintxfee` reproduces a real spike's mempool eviction: it keeps low-fee packages in the mempool, while a real spike may evict them. RD2-15a's pass condition does not depend on which.
- The fix for K ≥ 2 (receiving-room phase) is not designed here (9, CRITICAL).

## 11. Changes after review

Reviews revkicka (A) and revkickb (B) of draft 1 (`7829d4de`), both CHANGES, no Highs.

| Finding | Change in draft 2 | Where |
|---|---|---|
| A-M1, B-M1: the designer misstated (no alternate spend on kickoff outputs; 692 follows 615; 1143/26:11; 351 is the plain timeout tree) | Section 2 rewritten; (a) re-tagged a DEVIATION from the designer, Q1 and #508, justified by his goal; "matches the designer" removed | 2, 5, 9; `exit.md` 12 point 3 |
| A-M2, B-M2: re-signing cannot revoke a kickoff payout; K ≥ 2 with sales moves a buyer's value to another member | (a) restricted to K = 1; the payout invariant stated; K ≥ 2 a BLOCKER for the receiving-room phase (CRITICAL there); 02's C-16 marked blocked | 4 (a), 9; `exit.md` 3.1; `safety-rule.md` C8; `docs/full-scope/02-liquidity-sales.md` |
| A-M3, B-M3: the wait-A rule's false premise, two conflicting budgets, the host's pin route back to the freeze, no killing test | One rule: replace at once, within 5.4's budget on the whole kickoff payout; 6.4's gain budget excluded for this output; the commitment race after a late leaf transaction stated; RD2-15c′ and RD2-15f added; mutant 6 split and each variant killed | 4 (a), 7, 8, 9; `exit.md` 6.4, 11.4 |
| A-L1: no reorganisation test | RD2-15g, both directions | 7; `exit.md` 11.4 |
| A-L2, B-L4: RD2-15b ran on an old build | The test-only hook `--test-no-kickoff-payout` | 7 |
| A-L3, B-N4: refusals for the shared key | RD2-15e gains the channel outpoint, the wrong vout, lock time E + 1, 1 sat over (fee 12) and nSequence 0 | 7; `safety-rule.md` 13 |
| B-L1: "at least b" after fees | Restated as "at least the capacity before the member's own fees"; RD2-15c run at b = 99,000 | 4 (a), 7 |
| B-L2: CN-3a / CH-1 forbid the new signature | CN-3a amended (PROPOSED); CH-1 owed | 6; `channel.md` CN-3a |
| B-L3: the watcher and tower could publish the leaf transaction | Every publisher sends the kickoff payout, never the leaf transaction, from E; RD2-15d asserts it; `watchtower.md` owed | 4 (a), 6, 7; `exit.md` 6.6 |
| A-N1: (d)'s rejection reason | Byte-equality alone; same 692 exposure | 4 (d) |
| A-N2, B-N1: citation lines | 1143/26:16; 1242/1:703 (700-701 the weakness) | 2 |
| B-N2: today's C_E and net | Only the leaf transaction's 2,763 needs a coin; net 192,563 with the spare bumped | 3, 4 (a); `exit.md` 5.10 |
| B-N3, A (section 7): mutant 2's equivalent variant | Dropped | 8 |
| A (section 4): nSequence 0 with a grandchild; a tower paying from coins | Added to the rejected options | 4 (e) |

**Round 2** (revkicka round 2: CHANGES, one Medium; revkickb round 2: APPROVE at `e7243879`, one Low and one Nit). Draft 3:

| Finding | Change in draft 3 | Where |
|---|---|---|
| A-R2-M1: the payout invariant stated the wrong way round (taken literally it refused the kickoff payout and every upper tree payout) | Restated from the payout's side: a payout may be signed only if it pays each member at least what any later state would pay it at E. It holds for K = 1 (200,510 ≥ 200,000) and for 1.0.0's upper payouts (201,016 ≥ 200,763), and fails for the K = 2 sale (200,255 < 274,616). A vector for each of the three cases | 4 (a), 8 (mutant 7), 9; `exit.md` 3.1; `safety-rule.md` C8; `tools/spec-vectors.py` AC6 |
| A-R2-M1, figures: the K = 2 example now compares with what A is paid at E under the sale state (274,616), not its capacity (250,000) | A loses 74,361, B gains 75,639 | 4 (a), 9; `exit.md` 3.1; `docs/full-scope/02-liquidity-sales.md` C-16 |
| B-L-R2a: the worst C_E is the host's pinned leaf transaction, not the payout's own pin | 11,680 at 10 sat/vB (11,891 at a 1 sat/vB incremental fee), in a vector | 4 (a); `exit.md` 5.10; AC6 |
| A-R2-L1: the DEVIATION tags depend on INVERSION-PLACEMENT.md's reading | The tag and `exit.md` 12 point 3 marked "wording subject to INVERSION-PLACEMENT.md"; under the kickoff reading the upper payouts carry the same, pre-existing deviation | 9; `exit.md` 12 point 3 |
| A-R2-N1: RD2-15f (ii) through `submitpackage` only | Asserted in the mining node's mempool after peer-to-peer relay | 7 |
| B-N-R2b: the RD2-15b hook disables a member check | Compiled out of release builds; a release-binary test asserts the flag is refused | 7 |

## 12. Under spare rule 1, and the owner's decision (2026-12-13)

**Decided.** The owner adopted option (a) on 2026-12-12 (OD-1). Reviews revkicka and revkickb both ACK draft 3 (`8926cab6`). Nothing above changes in substance.

**OD-16 decided (b), 2026-12-13.** With this payout in force the owner chose no exit-fee provision for K = 1 leaves, and an opt-in host reserve for the member (2,337 sat at 10 sat/vB in T1-4). The spare, the decision and who pays on every path: `SPARE-LIQUIDITY.md`; the rule: `spec/terms.md` 4.2a "OD-16 decided".

**Why the amounts change.** #234 (spare rule 1, `spec/terms.md` 4.2a) merged before this note. Under it every new design-2 leaf's spare is exactly S_min(R) = P(R) + 546, 799 sat at R = 100, not a copy of the channel output. #234 listed this note's figures as rule 0's and asked whichever of #215, #225 and #234 merged second to restate them. #215 merged second. The rule-0 figures above are kept as the reviews read them. No factory saved before rule 1 carries a kickoff payout, since none was ever signed, so only rule-1 trees will. Every figure below is checked in `tools/spec-vectors.py` section AS, "AC6 under rule 1".

| T1-4, R = 100 sat/kvB | Rule 0 (sections 4 to 8) | **Rule 1 (every new design-2 tree)** |
|---|---|---|
| Leaf kickoff's input; its output 0 (the leaf transaction's input) | 201,016; 200,763 | **101,562; 101,309** |
| Kickoff payout to the member (fee 13, anchor 240) | 200,510 | **101,056** |
| The leaf transaction's state at E (channel payout + spare payout) | 200,000 | **100,546** |
| Invariant, case 1 (K = 1) | 200,510 ≥ 200,000: holds | **101,056 ≥ 100,546: holds** |
| Invariant, case 2 (upper payout) | root output, 201,016 each, against at most 200,763 | **depth-1 output, 101,562 each, against at most 101,309: holds** |
| Invariant, case 3 (K = 2 after a sale) | fails | unchanged: a 200,000 stock, not a rule-1 spare; the receiving-room-phase BLOCKER stands |
| D2-5 at 10 sat/vB: C_E from the payout's own output | 2,337 | **2,337** |
| Member nets, with or without a coin | 198,173 | **98,719** |
| Worst pin (C_E 11,680) | 188,830 | **89,376** |
| Without the kickoff payout: nets with a coin; without one | 192,563; frozen | **94,900** (the 546-sat spare payout waits for calm fees); frozen |
| 5.4's budget against a host leaf transaction in a mempool at E | 50,127 | **25,264** |
| Pin residual begins at about | 50 sat/vB | **25 sat/vB** |

**The tests of section 7 under rule 1** (as `spec/exit.md` 11.4 now states them):
- **RD2-15a:** m1's sweep destination holds exactly 98,719; ledger 101,562 = 98,719 + 2,337 + 13 + 240 + 13 + 240.
- **RD2-15b:** after the spike, m1 gets exactly 100,000 + 546.
- **RD2-15c:** m1 gets 97,663 from the channel payout, bumped from its own output. The 546-sat spare payout cannot pay a 2,337-sat child, so it confirms with its anchor-only child after the spike, within its 144 blocks: 98,209 in all, at b = 30,000 and at b = 99,000. **At b = 99,000 this is below b.** Rule 0's "≥ b through the spare" no longer holds; what holds is the B-L1 wording, "at least the capacity before the member's own fees" (100,546 ≥ b). See D-215-2.
- **RD2-15c′:** 30,000 + 546 or 98,209, per the branch; never below b.
- **RD2-15d:** after unlock, 98,719.
- **RD2-15e:** 1 sat short is 101,055; 1 sat over is 101,057 (fee 12).
- **RD2-15f:** (i) exactly 101,056; (ii) the child fee at most 25,264; (iii) the host's 90,000-sat child is still above the budget; after the spike m1 gets 100,000 + 546.
- **RD2-15g:** (i) 100,000 + 546; (ii) 101,056.
- **Mutant 7's unit cases** add the rule-1 vectors: 101,056 against 100,546 accepted; 101,562 against 101,309 accepted.
- **Vector X11** gains the kickoff payout at 101,056 under rule 1.

**Decisions.**
- `D-215-1 [OPTIONS] Which amounts the KP tests assert — #234: whichever of #215, #225 and #234 merges second restates #215's figures — options: (a) keep rule 0's figures and add rule 1's; (b) replace them — choice: (a) in this note (the reviews read those figures), with rule 1 governing the tests in spec/exit.md 11.4, since only rule-1 trees can carry a kickoff payout — revisit if a rule-0 tree is ever built with a kickoff payout.`
- `D-215-2 [UNCLEAR] RD2-15c under rule 1: a member near its capacity ends below b after its own fees — designer: the beneficiary pays above the prepaid rate (row 193); rule 0's spare payout covered the gap as a windfall; under rule 1 that spare is 546 sat and cannot fund its own bump — options: (a) accept, as the B-L1 wording already states (capacity before the member's own fees); (b) a fee reserve in the leaf (#234's options (d) and (d'), OD-16) — choice: (a), with the exact 98,209 asserted; OD-16's choice of the spare's value decides whether (d) or (d') narrows it — revisit with OD-16.`
