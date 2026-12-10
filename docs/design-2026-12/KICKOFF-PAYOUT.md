# A payout on the leaf kickoff's output: fixing the coinless member's freeze (verifyscope M2)

Design note, 2026-12-10. **For two reviews (keys and money) before any code.** SAFE lane: it changes what a member signs and checks, the exit engine and the payout rules. Docs and spec only. It **proposes reversing owner decision Q1 (2026-12-03)**, so the owner decides; until then nothing here is built.

**Marks**, as in `spec/exit.md`: **[S]** the designer's own words, cited as topic/post:line of the raw post; **[R]** reasoning or arithmetic done here, to be fixed by vectors; **[C]** read in code. Amounts use T1-4 (4 members, `channel_sat` 100,000, depth 2) at R = 100 sat/kvB unless stated, with the sizes of `DESIGN-2-BUILD.md` 1.4.

## Contents

1. The finding
2. What the designer says
3. Why the gap exists in our tree
4. The options, with their accounting
5. Comparison and recommendation
6. The spec change (option (a))
7. Tests
8. Mutants for the code that will follow
9. Decisions, tagged
10. What this note did not check

---

## 1. The finding

`verifyscope` M2 (Medium; `spec/exit.md` 3.1 and 3.3, register rows 2d and 30): under design 2 the leaf kickoff's output into the leaf transaction has no payout. If the host publishes a member's path down to the leaf kickoff and then stops (path D2-5 of `DESIGN-2-BUILD.md` 1.5), nothing pays the member from E until the **leaf transaction** confirms. Its outputs (the channel, host + member; the spare, host + member) are both two-key, so the member cannot bump it from an output of its own. nSequence 1 keeps the channel payout out of a package with it. A member with no on-chain coin has only the keyless 240-sat anchor-only child (`exit.md` 5.2), a package rate of about 1.1 sat/vB over the 167-vB leaf transaction [X6]. While the market stays above that rate, the member's money is frozen. It is never lost: nobody else can spend the leaf kickoff's output.

`exit.md` 5.10 already admits this ("C_E needs a wallet coin of at least C_E … a coinless member … waits for calm fees"). The finding asks for a decision: restore the payout, or accept the case explicitly with a mainnet R floor.

## 2. What the designer says

- The inversion puts a timeout transaction "at each transaction output of the tree" [S 1242/1:351], a transaction that "distributes channels to sole control of clients" [S 1242/1:615].
- Its purpose for coinless clients: "Provided the client does not ever upgrade its account limit … then it does **not** need an external UTXO to pay for onchain fees on unilateral close (i.e. it does not require exogenous fees, as the LSP is the one at risk of loss if it does not unilaterally exit before timeout)" [S 1242/2:219-225]. And from 1143/26: "As the clients have unilateral control of the outputs, they can trivially fee-bump this alternate timeout transaction to any level" [S 1143/26:15].
- His goal for fees: "the goal of SuperScalar is to be able to onboard people … who do not have an existing UTXO they can use to pay exogenous fees" [S 1143/13:9].
- His remedy for a client who cannot pay exogenous fees in a spike is the inversion itself: "Fortunately, the inversion of timeout default of timeout trees forces the LSP to publish tree nodes of the timeout tree before the end of its lifetime" [S 1242/1:700-703].
- **What owner Q1 rested on.** In the pre-inversion text: "the outputs of kickoff transactions do not need the timeout branch `L & CLTV`. A kickoff transaction output ***MUST*** be consumed by the latest state transaction for that output, and the state transactions would have the timeout branch anyway" [S 1242/1:692]; and topic 1143 post 1, also pre-inversion. Upstream's #508 builds no payout there either [PR].

**Reading.** Post 692's reason is about Decker-Wattenhofer: a kickoff output must be consumed by the latest **state**, so a timeout on it would race the state mechanism. It assumes the state transaction gets published. Under the inversion, the host is the party that must publish it, and post 700-703 relies on that. When the host publishes the kickoff and stops, the state transaction (our leaf transaction) is the client's to publish, with exogenous fees: exactly the case 1242/2:219-225 says the inversion removes. So post 692 does not cover this case, and 1242/1:351 does [R].

In 1.0.0 the leaf transaction is never replaced (advanceless, K = 1, no sales; `exit.md` 1.1), so post 692's race cannot occur: no newer state exists for a payout on the kickoff output to race with.

## 3. Why the gap exists in our tree

Path D2-5, T1-4 [R; `DESIGN-2-BUILD.md` 1.4]:

| Transaction | Size | Pre-signed fee | Outputs | Who can bump it without a wallet coin |
|---|---|---|---|---|
| Leaf kickoff (published by the host) | 124 vB | 13 | 200,763 into the leaf transaction; P2A 240 | (already confirmed) |
| Leaf transaction | 167 vB | 17 | channel 100,253; spare 100,253; P2A 240 | **nobody**: both value outputs need the host's key; only the 240-sat anchor-only child |
| Channel payout (from E) | 124 vB | 13 | 100,000 to the member; P2A 240 | the member, from its own output |
| Spare payout (from E) | 124 vB | 13 | 100,000 to the member; P2A 240 | the member, from its own output |

At r = 10 sat/vB the leaf transaction needs a keyed child of 2,763 sat [R; EXIT-FEES 1.2] that a coinless member cannot fund. The host has frozen its own capital too (the spare cannot be swept before the leaf transaction confirms), so this is a freeze the host causes at its own cost, not a theft.

## 4. The options, with their accounting

Every amount is to the satoshi at T1-4, R = 100 sat/kvB, and, where a market rate is needed, r = 10,000 sat/kvB (10 sat/vB) with a keyed child of V_c = 111 vB (EXIT-FEES 1.2's V_h). "Coinless" means the member's wallet holds no UTXO.

### (a) Restore a pre-signed payout on the leaf kickoff's output at E

**The transaction (the kickoff payout).** Version 3, lock time E, one key-path input spending the leaf kickoff's output 0 with nSequence 1, one output to the member's payout script (`exit.md` 3.4), no host output, a 240-sat P2A last. Fee ⌈R × 124 / 1000⌉ = 13. Its amount follows the existing tree-payout rule of `safety-rule.md` C8 unchanged (K = 1, one member under the output): payout capacity 100,253 plus the whole rest, 200,763 − 13 − 240 − 100,253 = 100,257, so **200,510** to the member, 0 to the host, no division remainder. It has the shape and size of the depth-1 output's one-member payout of `DESIGN-2-BUILD.md` 1.4 (124 vB).

**Who signs.** The leaf kickoff's output is the BIP 86 key of MuSig2(host, member). Host and member each give one more partial signature in the creation tier (`signing-round.md` 5), one MuSig2 session and one nonce pair each, per leaf: one extra signature session per member per factory. Released in the same tier, after commitment 0 (`exit.md` 3.3). The member rebuilds it and compares it byte for byte (C1), as every other payout. That output and the channel output already share one key (D2B-18). BIP 341's sighash commits to the spent outpoint, amount and script, so a signature for one cannot spend the other [S: BIP 341].

**Funding.** Unchanged: 804,835. A payout is a pre-signed spend and adds nothing to the tree. The host funds nothing new.

**Path D2-5 under (a).** The member does not publish the leaf transaction. From E it sends the kickoff payout. In calm fees it uses its anchor-only child. In a spike it bumps from its own 200,510 output (`exit.md` 5.3), which needs no wallet coin:

| | Today (no kickoff payout) | (a) |
|---|---|---|
| Member's transactions | leaf transaction + its child, channel payout + child, spare payout + child | kickoff payout + one own-output child |
| Paid to the member, before its own fees | 100,000 + 100,000 = **200,000** | **200,510** |
| Pre-signed fees and anchors under the leaf kickoff's output | 17 + 240 (leaf tx) + 2 × (13 + 240) = 763 | 13 + 240 = 253 |
| Member's cost at r = 10 sat/vB, no pin | C_E = 2,763 + 2,337 = **5,100, from a wallet coin** | ⌈10 × (124 + 111)⌉ − 13 = **2,337, from the payout itself** |
| Member nets at r = 10 sat/vB | 194,900 with a coin; **frozen** without | **198,173**, with or without a coin |
| Worst pin at r = 10 sat/vB (EXIT-FEES 1.2) | 23,100, from a wallet coin | 11,337, from the payout itself |
| Host | 0 (and it loses the spare) | 0 (and it loses the spare) |

Check: 200,763 = 200,510 + 13 + 240; and the leaf kickoff's input 201,016 = 200,763 + 13 + 240.

**Other paths.** Unchanged in amounts:
- **H6 (forcing before E).** The host confirms the leaf transaction by about E − 160 at d = 3 (`exit.md` 4.4). The kickoff payout is not valid before block E + 1, so it never competes. Placement, `host_spare_by` and `host_force_by` are unchanged.
- **The host's leaf transaction unconfirmed at E.** The member lets it confirm and goes down (the channel and spare payouts below pay at least as much), unless it is still unconfirmed A blocks after the tip reached E. Then the member replaces it with the kickoff payout's package (package RBF, `exit.md` 5.8), within 5.4's budget.
- **The host returns after E and gets the leaf transaction confirmed first.** The member sends the channel and spare payouts, each bumpable from its own output: at r = 10 sat/vB it gets 97,663 + 97,663 = 195,326, at least b, since b ≤ 100,000 (CH-14). The spare's CSV leaf needs 144 blocks, so the spare payout confirms first unless a spike lasts that long. Even then the member loses only the spare, a windfall above what it is owed.
- **Leaving alone before E (U-1), payment claims before E (P-1).** Unchanged. They need the leaf transaction and the commitment, so the coinless cap `UNPROTECTED_MAX` stays.

**Trust.** No new host power: the kickoff payout pays the member only, and the output stays key-path only (D2-13R kept). No new member power before E. **Liveness.** A coinless member is paid at E at any fee rate by bumping from its own output, as for every other payout. That needs an unlocked wallet; a locked watcher sends the anchor-only child only, as it does for every payout (`exit.md` 6.6). **Storage.** One more payout per member in `payouts_held`, the bundle and the tower's backup blob (`watchtower.md` 12): about 124 vB plus its child.

**Cost to the host.** Nothing in funding. In D2-5 the host loses 510 sat more than today, the pre-signed fees and anchors the member no longer spends. That case is already the host's failure.

**Forward compatibility.** In 1.1.0, where leaf states advance or sales spend the stock, a payout fixed at creation on the kickoff output would pay creation-time amounts. Each such round must re-sign the payouts it changes, which `exit.md` 1.1 already requires of new shared outputs ("each will need its own payouts signed in that round"). Post 692's race with the latest state comes back with Decker-Wattenhofer leaves, and 1.1.0 must decide it again (9, UNCLEAR).

### (b) A fee reserve inside the leaf that the member can spend

A host-funded output of Q sat to the member's payout script, added to the **leaf transaction**. The member's child spends it directly and pulls the leaf transaction in by CPFP, with no P2A and no wallet coin. A variant puts it on the leaf kickoff, as a confirmed coin for a child on the leaf transaction's anchor; the accounting is the same, one transaction up.

- **Sizes.** The leaf transaction gains a 43-vB P2TR output: 210 vB, fee 21 (from 17).
- **Q, sized for a planning rate r_Q** (a new term): Q(r_Q) = ⌈r_Q × (210 + 111) / 1000⌉ − 21 = **3,189** at r_Q = 10 sat/vB. At lower market rates the child returns the change to the member.
- **Funding.** Each leaf's input grows by Q + 4: 200,763 → 203,956. The leaf kickoff's input becomes 204,209, the depth-1 kickoff's 408,675, and the root's, the funding, **817,607**: 12,772 = 4 × 3,193 more than 804,835.
- **Who gets Q.** The member, on every path where the leaf transaction confirms: the host's forcing (H6), the member leaving alone (U-1), and D2-5. At E, through the tree payouts' equal shares. The host gets it back only from a friendly or rotation close. So Q is a gift per forced member, 12,772 sat per T1-4 factory forced in full.
- **Who signs.** As today, plus a new output to the member's key in the leaf transaction's bytes. The leaf transaction no longer matches the import's builder byte for byte (`DESIGN-2-BUILD.md` 2.4 (c)), so the builder and `check_import` change.
- **Trust.** No new host power. **Liveness.** Bounded: a spike above r_Q freezes the member again. Spending Q needs the member's key. A pre-signed keyed child at r_Q would let a locked watcher use it, but it is one more pre-signed rate, which owner decision 3 and row 193 forbid. EXIT-FEES 3 (c) rejected per-member reserves on every step (59,240 sat per member at 10 sat/vB); this is the one-step version.

### (c) Keep today's tree; show the case in the join screen's worst-case cost; a mainnet R floor

- **Today's display.** `exit.md` 5.10 shows C_E = 5,100 (no pin) and 23,100 (worst pin) at r = 10 sat/vB, with `coin_for_end_date`. Under (c) the wallet would also say, when the wallet holds no coin of at least C_E: "If the host publishes part of your path and stops, your money waits for fees to fall below about R." `terms.md` 9's join check already counts C_E in `need(f)`.
- **A mainnet R floor.** The member's `min_tree_feerate` defaults to a mainnet floor R_f. The leaf transaction then confirms alone whenever the market is at or below R_f. At R_f = 10 sat/vB in T1-4 the host prepays 16,650 sat of tree fees instead of 171 (5.9's table), and P(R) rises from 253 to 1,490 on each of the 4 channel and 4 spare outputs: **26,375 sat more funding per T1-4 factory** (16,479 + 8 × 1,237) [R]. That is prepaid fee, returned to the host on a close, spent on the chain if published, or paid to the members at E.
- **Trust.** Unchanged. **Liveness.** A spike above R_f still freezes a coinless member, and above about 1.1 sat/vB at today's R = 0.1. The freeze is a delay, never a loss (`exit.md` 5.10).
- **Who signs.** Unchanged.
- D2B-21's host reserve (`channel.md` 7.2, `host_reserve` ≥ C_E, pending owner question 6) makes the host, not the member, bear C_E's value. It does not unfreeze a coinless member: it is money the member receives at E, not a coin it holds before.

### (d) Drop the leaf kickoff for K = 1 (found here)

The leaf transaction spends the depth-(d − 1) kickoff's output directly, and that output already has a tree payout. T1-4: that output becomes 200,763, and its one-member payout pays 200,763 − 253 = **200,510**, as (a). The funding falls by 4 × 253 = 1,012 to **803,823**, and the path is one transaction shorter (n = d + 2). But it changes the import's tree shape, every txid and every vector, breaks the byte-equality check of `DESIGN-2-BUILD.md` 2.4 (c), and removes the kickoff that 1.1.0's timed layers and K > 1 leaves need. It is not proposed for 1.0.0; revisit it with 1.1.0's tree shape.

### (e) Others considered and rejected

- **A larger keyless anchor on the leaf transaction.** Anyone can spend a P2A, and a child can pay its value to the child's own output while barely raising the package rate. It is a reserve for whoever comes first, not for the member.
- **A second pre-signed leaf transaction at a higher rate.** That is a multiple pre-signed rate, forbidden by owner decision 3 and row 193.
- **A member-only script path on the channel output after E.** It still needs the leaf transaction confirmed first, so it does not help.

## 5. Comparison and recommendation

| | (a) kickoff payout | (b) reserve Q | (c) accept + R floor | (d) no leaf kickoff |
|---|---|---|---|---|
| Coinless member paid in a spike at E | **Yes, at any rate** (own-output bump, unlocked) | Up to r_Q only | Up to R_f only | Yes, as (a) |
| Member's D2-5 receipt (before its own fees) | 200,510 | 200,000 + Q change | 200,000 | 200,510 |
| T1-4 funding | 804,835 (unchanged) | 817,607 | 831,210 at R_f = 10 sat/vB | 803,823 |
| New signatures | 1 MuSig2 session per member | none (new bytes) | none | none (new shape) |
| Tree bytes equal to the import | Yes (a payout is outside the tree) | No | Yes | No |
| Departs from | owner Q1, #508 | owner decision 3 if pre-signed | the designer's endogenous-fee goal (1143/13) | the import's shape |
| Code | payout builder, C8 check, the exit engine's walk | builder, checks, terms | join screen text, a default | builder, checks, every vector |

`[OPTIONS] The coinless member frozen at the leaf kickoff (verifyscope M2) — designer: a timeout transaction "at each transaction output of the tree" (1242/1:351) so that clients need no exogenous fees (1242/2:219-225); owner Q1 (2026-12-03): none on the leaf kickoff's output, as #508 and 1143/1 — options: (a) restore a pre-signed payout there; (b) a host-funded fee reserve in the leaf; (c) keep, show it in the worst-case cost, mainnet R floor; (d) drop the leaf kickoff for K = 1 — choice: (a). It is the only option that lets a coinless member be paid at any fee rate, it costs the host no funding and leaves the tree's bytes as the import builds them, and it matches the designer. The case Q1 relied on (1242/1:692, a kickoff output racing the latest state) cannot arise in an advanceless, K = 1, no-sales tree. Keep (c)'s display, with C_E restated (6 below). Keep D2B-21 as it is: it is about who bears C_E, not whether the member can pay it — revisit with 1.1.0's leaf advances or timed layers (the 692 race returns), or if the owner keeps Q1, in which case adopt (c) with a mainnet R floor.`

## 6. The spec change (option (a))

Made in this pull request, in `spec/exit.md` and `spec/safety-rule.md`, each marked "(KP, 2026-12-10; PROPOSED, reverses owner Q1)". Nothing is built until the owner answers and both reviews pass.

| Where | Change |
|---|---|
| `exit.md`, new changes section | Lists the edits below |
| `exit.md` 3.1 | The leaf kickoff's output: "From E, also by: **its payout** (the kickoff payout) to the leaf's member: its payout capacity plus the rest, as every tree payout" |
| `exit.md` 3.3 writer | The payout on every shared output, with no exception |
| `exit.md` 3.3 reader | The kickoff payout rebuilt and checked like every tree payout. The key-path-only rule on that output stays (a script path for the host would void the payout before E), restated without "has no payout" |
| `exit.md` 5.10 | C_E is now the kickoff payout's own-output bump: c(r) = max(0, ⌈r × (124 + 111) / 1000⌉ − 13), 2,337 at r = 10 sat/vB (worst pin 11,337), paid from the payout, with no wallet coin. `coin_for_end_date` is no longer needed for C_E |
| `exit.md` 6.4 step 2 | The leaf kickoff's output is walked like any other; the bullet "where an output has no payout" is removed; a host leaf transaction in a mempool is waited for A blocks, then replaced |
| `exit.md` 11.1, 11.4 | Simulator item 1b; regtest RD2-15a to RD2-15e (7 below) |
| `exit.md` 12 point 3 | Reopened, with this note's recommendation |
| `exit.md` 13 item 1 | No output is without a payout |
| `safety-rule.md` C5 | The key-path-only rule kept; its reason restated |
| `safety-rule.md` C8 payouts row | "except the leaf kickoff's output into the leaf transaction" removed |
| `safety-rule.md` 13 | The refusal test for a missing or wrong kickoff payout |

**Owed elsewhere, after the owner's answer** (not changed here, so that no code follows an undecided rule):
- `DESIGN-2-BUILD.md` 1.2, 1.3, 1.5 D2-5, the `payout.c` skip, W1's "leaf transaction no earlier than E − S_spare + B" rule and RD2-3. Under (a), RD2-3 becomes RD2-15a's calm-fee case: the member sends the kickoff payout and never the leaf transaction.
- `local-api.md` `exit_cost`: `at_end_date_sat` becomes 2,337 at T1-4, r = 10 sat/vB, and `coin_for_end_date` is dropped or always `enough`. This is a FAST follow-up.
- `terms.md` 9's `need(f)`: C_E leaves the wallet-coin sum.
- `journal.md` `payouts_held`: no format change; one more entry of kind `tree`.
- `watchtower.md` 12: the backup blob carries it, as every payout.
- Vector X11 gains the kickoff payout's bytes, txid, sighash and amount: 200,510, fee 13, anchor 240 at T1-4, R = 100.

## 7. Tests

Every finding becomes a failing test first (owner, 2026-12-08). RD2-15a is written against today's code first, where it **fails**: the member is not paid during the spike. The kickoff payout makes it pass. RD2-15b keeps today's behaviour on record.

**Simulating a fee spike on regtest.** The test's mining node runs with `-blockmintxfee=0.0001` (10 sat/vB), so its block templates take only packages at or above 10 sat/vB, while the relay floor stays 0.1 sat/vB. Low-fee packages are accepted into the mempool but never mined, which is a spike seen from the member's side, and deterministic. The spike ends when the node restarts with the default (the mempool persists). An equivalent without a restart: the harness mines with `generateblock` and picks the transactions itself by package rate. Two nodes as two operators (Slice 1.5 harness); `GZ_BITCOIN_BIN` Bitcoin Core 29.1 or later; separate `gazpacho-test` processes; T1-4 at R = 100; m1 at depth 2 with balance b = 30,000; **m1's wallet holds no UTXO** (asserted by `listunspent` before E). A chain ledger accounts every satoshi of the funding.

| # | Scenario | Asserts |
|---|---|---|
| **RD2-15a** | **Host publishes m1's path to the leaf kickoff and stops; spike from E − 10 to E + M_spike + 1.** m1 unlocked, coinless | At tip E − 1 the kickoff payout is refused as non-final. From tip E, m1 sends it with its anchor-only child: in the mempool, not mined. Within `CLIMB` blocks m1 replaces that child with a child on its own output: exactly ⌈10,000 × (vsize_payout + vsize_child) / 1000⌉ − 13 sat, **2,337** with T1's sizes (124 + 111). The package is mined during the spike. m1's sweep destination holds exactly **200,510 − 2,337 = 198,173**, at least b. No confirmed transaction has an input from m1's wallet other than the payout's output. The leaf transaction never confirms. The host receives 0. Ledger: the leaf kickoff's 201,016 = 198,173 + 2,337 + 13 + 240 (kickoff payout) + 13 + 240 (leaf kickoff) |
| **RD2-15b** | **Today's rules** (a tree without the kickoff payout, on a build of `main` before this change; the baseline) | During the same spike the leaf transaction with its anchor-only child is accepted into the mempool and **not mined** for M_spike + 1 blocks past E. m1 has 0 confirmed from the factory (frozen); nothing of m1's is spent by anyone else. After the spike ends: leaf transaction, then the channel and spare payouts with anchor-only children; m1 gets exactly 100,000 + 100,000. The run states this as the known delay, not a pass of RD2-15a |
| **RD2-15c** | **The host returns after E** and gets the leaf transaction confirmed with its own child before the kickoff payout confirms (spike on) | The kickoff payout's input is spent; m1 sends the channel and spare payouts, each bumped from its own output by exactly 2,337. m1 receives exactly 97,663 + 97,663 = 195,326, at least b. The host receives 0 from that leaf. The host's spare sweep is not valid before 144 blocks and never confirms |
| **RD2-15d** | **m1 locked through the spike**, watcher on, coinless | The watcher sends the kickoff payout with its anchor-only child only. Not mined during the spike, and m1 loses nothing. After unlock, the wallet bumps from the own output; m1 ends with exactly 198,173 |
| **RD2-15e** | **Refusals** at signing, design-2 profile: the kickoff payout missing; its amount 1 sat short (200,509); a host output added; lock time E − 1; nSequence 0xFFFFFFFE; paying the factory key instead of the payout script | Each refused with its reason (missing payout: `safety-rule.md` 12 value 1; amounts or bytes: C8; script: 128). Nothing signed; no `round_ack`; the exposure set unchanged |

**Simulator (`exit.md` 11.1 item 1b).** D2-5 at every depth (1, 2, 3) with a market above the anchor-only rate from E: a coinless member, unlocked, ends with exactly the kickoff payout less its own-output child, at least b. With a mutated tree that has no kickoff payout, the member is not paid within the scenario's window.

**If the owner keeps Q1 (option (c)):** RD2-15b becomes the asserted behaviour, and the join-screen test adds "`coin_for_end_date` = `none` shows the delay sentence" (`local-api.md` 14.1).

## 8. Mutants for the code that will follow

On the changed lines only, each to be killed by the tests above:
1. The builder skips the kickoff payout again (RD2-15e "missing", RD2-15a).
2. The kickoff payout's amount off by one, or the remainder sent to the member instead of the fee (RD2-15e, X11).
3. The C8 check accepts a host output, lock time E − 1 or nSequence other than 1 on it (RD2-15e).
4. The exit engine publishes the leaf transaction instead of the kickoff payout in D2-5 at E (RD2-15a: the leaf transaction must never confirm).
5. The own-output child not offered for the kickoff payout (RD2-15a).
6. The waiting rule for a host leaf transaction in a mempool: replaced at once, or never (RD2-15c and a simulator case).

## 9. Decisions, tagged

- `[OPTIONS] The coinless member frozen at the leaf kickoff (verifyscope M2)` — see section 5.
- `[DEVIATION] Reverses owner decision Q1 (2026-12-03) and departs from upstream #508 — owner: no payout on the leaf kickoff's output, as #508 and 1143/1; designer: a timeout transaction at each output (1242/1:351) — options: reverse Q1 for 1.0.0, or keep it — choice: reverse, pending the owner, because Q1's source (1242/1:692) assumes the latest state is published, which the host stopping prevents, and in 1.0.0 no newer state exists for the payout to race — revisit at the owner's answer; ask upstream, by hand-off only, whether #508 should add it.`
- `[UNCLEAR] Post 692's race in 1.1.0 — designer: a kickoff output "MUST be consumed by the latest state transaction" (1242/1:692) — with Decker-Wattenhofer leaves or sales, a payout on the kickoff output signed at creation would pay creation-time amounts — options: re-sign it in every round that changes the state below; drop it once leaves advance and accept (c) for those factories — choice: deferred to the 1.1.0 specification (exit.md 1.1 already requires each round to sign its own payouts) — revisit when 1.1.0's leaf rounds are specified.`
- `[UNCLEAR] A locked, coinless member in a spike — exit.md 6.6: a locked watcher sends only the anchor-only child — under (a) the kickoff payout waits for an unlock in a spike, as every payout does — options: accept; a pre-signed own-output child (a second pre-signed rate, forbidden by owner decision 3) — choice: accept: the money is delayed until unlock, never lost — revisit if row 193 is reopened.`
- `[OPTIONS] D2-5 with the host's leaf transaction in a mempool at E — options: compete at once; wait A blocks, then replace; never compete — choice: wait A blocks, then replace within 5.4's budget: the leaf transaction leads to payouts worth at least as much, so competing at once wastes fees, while never competing leaves a coinless member behind a stuck host transaction — revisit with the regtest figures of RD2-15c.`

## 10. What this note did not check

- No code was built or run. Every amount is [R] until vector X11 fixes it.
- The 111-vB own-output child assumes one P2TR key-path input and one P2TR output, as EXIT-FEES 1.2.
- Whether `-blockmintxfee` reproduces a real spike's mempool eviction: it keeps low-fee packages in the mempool, while a real spike may evict them. RD2-15a's pass condition does not depend on which.
- The 1.1.0 interaction is only outlined (9).
