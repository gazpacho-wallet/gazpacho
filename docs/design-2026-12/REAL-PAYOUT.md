# The real 1.0's payouts and the coinless member frozen at the leaf kickoff

Design proposal, 2026-12-10. **PROPOSED, for two reviews and the owner. Not in force. Docs only; nothing here is built.** SAFE lane: it concerns payouts, the safety rule's payout checks and the exit engine.

**The question.** In the real 1.0 (`docs/full-scope` 02 sales with K ≥ 2, 03 one timed layer at the leaf), what stands on the leaf kickoff's output, and how does a member with no on-chain coin get its money when the host publishes the path down to that kickoff and stops (verifyscope M2, PR #215)? The designer's way is the baseline. Every candidate is checked for:
- **P1, the freeze:** does a coinless member get paid, at what fee rates, and by when?
- **P2, under-payment:** can a payout pay a member less than a later state does, and who gains?
- **P3, relative locks:** can any spend become valid before the newest state can?
- **P4, abuse:** can it lose a member money, or let the host steal, grief or freeze?
- **Cost:** vbytes, fees, signing rounds, TRUC/P2A, K ≥ 2 and sales; and whether it departs from the designer.

**Marks.** [S] the designer's words, topic/post:line of the raw markdown (`delvingbitcoin.org/raw/<topic>/<post>`, first line = 1; the same files and sha256 as INVERSION-PLACEMENT.md 1). [V] our docs or code: `origin/main` at `fb3ad16c` unless a PR head is named. [I] inference made here.

**Heads read.** main `fb3ad16c`; PR #222 (`INVERSION-PLACEMENT.md`) at **`777d75c6`** (drafts 3 and 4 of this note; draft 2 read `e5138b99`, which makes the same choice; draft 1 read `71a31eda` and the fix round that became `dc75c1f9`; section 6.1 lists what each head changed); this draft 4 answers the reviews revpaya and revpayb of draft 3 (`8d16d675`; section 11); PR #215 (`KICKOFF-PAYOUT.md`, `spec/exit.md` 3.1, `spec/safety-rule.md` C8) at `8926cab6`; reviews revinva, revinvb (of #222), revkicka, revkickb (of #215, all rounds) and the report coinlesscheck (local notes).

## Contents

0. Summary for the owner
1. The designer's baseline, quoted
2. The setting and two findings that every candidate depends on
3. The candidates
4. Comparison
5. Recommendation, ranked
6. Claims checked against the study
7. Changes to 02 and 03 (PROPOSED, in those files)
8. Tests to write first
9. Decisions, tagged
10. The owner's question
11. Changes after review (revpaya, revpayb on `8d16d675`)

---

## 0. Summary for the owner

**The designer's way.** He puts no end-date payout on a kickoff output whose child is a state transaction (1242/1:692; 1143/26:11). Against a host that misbehaves he relies on four things:
- the poison of old states, which a member can CPFP from its own output (1242/1:236-240);
- a higher fee on each newer state (1143/13:13);
- the inversion above the kickoff, which forces the host to publish before the end date E (1242/1:703-704);
- an on-chain reserve coin for a member whose balance is above its coverage (1242/1:263-266; 1242/2:327-337).

**He does treat a host that withholds the newest state from a coinless client,** and he answers it by deterrence:
- 1143/13:19-21 is this setup: the host waits for "a high-fee period", confirms "tree nodes until the parent of the leaf", and the client "cannot feebump the latest leaf node". His conclusion (1143/13:40) is that the LSP is given "incentive … to always assist in confirming the latest version of a tree node if a client wants to unilaterally exit".
- His burn is an answer to exactly such a stall at the stock level: "The LSP may attempt to claw back the original state by simply not feebumping the 0-fee state transaction. However, if so, the clients can retaliate by simply publishing the burn transaction" (1143/16:276-286). It is an end-date transaction any client can confirm, staggered after the other timeouts (:288-291). (kbsources, 2026-12-17: the burn is from 2024-10-02; his full write-up 1242/1 of 2024-11-04 has none, and gives the stock an end-date split among its clients plus poisons instead (1242/1:615, :799-850). The later source wins; `docs/KNOWLEDGE-BASE.md` 10.1.)
- A destitute client can also hand the tree signatures to a competitor LSP, which bumps and punishes (1143/27:5). (kbsources, 2026-12-17: a hedged aside, "might", about a timed-out HTLC, offered as no guarantee. Three weeks later, in the Bitcoin Optech deep dive of 2024-10-31, he says a client cannot trustlessly pay anyone else for its exit, since a host refusing service also refuses that payment. Neither source counts on a third party; `docs/KNOWLEDGE-BASE.md` 10.3.)

So his rule is: **the stall must gain the host nothing.** Our C-1 (no host path below the leaf kickoff) and the payouts at E keep that rule. What he does not treat is a stall that gains the host nothing and is pure griefing, or a coinless member who needs its money during it. None of his remedies lets a coinless member push the newest leaf state through a fee spike by itself. **That is the gap here** (coinlesscheck F4, narrowed by revpaya M1 and revpayb M2; D-realpayout-9).

**What the money risk really is.** Below that kickoff nothing pays the host without the members (02 C-1; 03:84). So a stalled kickoff is a **delay** of the settled balance while the version waits for fees to fall to what it carries (section 2.2). Payments in flight are the exception, bounded as today: an outgoing payment whose secret a coinless member has released counts toward `spec/exit.md` P-1's `UNPROTECTED_MAX`, and a member keeps no incoming payment in flight across a stall (section 2.2).
- **Draft 1 said "never a loss". That was wrong for room bought through chain steps** (#222 at `e5138b99`, from revinva R2-M1 and revinvb H2). When the version confirms after E, each stock's payout at E and the step that spends it become valid in the same block. That is a fee race a sockpuppet can win. The same race recurs one level up, between each sub-factory output's payout at E and the sub-factory's first transaction (#222 at `777d75c6`, from revinva R3-M1).
- **The fix is #222's, stated by the child:** under a timed leaf every end-date payout whose output a pre-signed transaction other than a channel's or a poison also spends (each sub-factory output, spent by its first transaction; each stock, spent by the next step) carries nSequence W (at least one step, a term), so each such transaction has a window after its parent confirms. Channel outputs and the version's own host stock keep nSequence 1.
- **With it,** a stall is a delay of the settled balance for every member within coverage. A member above coverage keeps its excess only if its own coin confirms each of its transactions within its window.
- **The lock is independent of the floor.** Every option below, the build target included, needs it.

**A finding and a question every candidate depends on (section 2):**
1. **#215's payout invariant cannot be the rule for the real 1.0.** As written (`spec/exit.md` 3.1 at `8926cab6`), it refuses every K ≥ 2 sale, not only #215's kickoff payout: the funding distribution and every upper tree payout pay the creation split too, and a buyer is owed more after a sale (02's own example: B 221,733 at E against 200,381 from the payout above its leaf kickoff). The designer accepts exactly this as "limited coverage" (1242/2:315-337). The real rule needs two parts instead:
   - **I1, coverage.** No credit above coverage without the member's own reserve coin and deadline. This is 02 6.3 and C-5 today.
   - **I2, ordering.** No payout may become valid less than W blocks after the pre-signed transaction it competes with, wherever that transaction can be forced to confirm after E. Under a timed leaf this means the floor carries nSequence d_max + W, and every end-date payout whose output a pre-signed transaction other than a channel's or a poison also spends (each sub-factory output, spent by its first transaction; each stock, spent by the next step) nSequence W.
   - **I1 and I2 are, in substance, #222's D-inversiondeep-5 at `777d75c6`.** What this note adds is the consequence for #215's invariant.
2. **A question for the owner, not a default: may coverage skip a "delay only" frontier? (F-2.)** 02 6.3 counts the "leaf kickoff only" frontier without a payout as paying 0, and so does #222. Nothing else can spend that output, so with I2's locks below the version the money only waits; counting it as a delay would let a coinless member be credited without a coin. **But that loosens the coverage rule, and #222 rejects it.** So this note does **not** adopt it. Until the owner answers, coverage stays by-E (fail closed): without a floor, that frontier counts 0, so coverage is 0 and every sale to a member needs C-5's coin (02:242). With the floor (a′) the question disappears: the frontier becomes a loss frontier at the creation split, which costs only fees in coverage (200,255 against 200,381 above it). The owner is asked in section 10, with both consequences; test RP-11 pins either reading.

**The candidates in one line each (section 3):**
- **(a) A floor payout at E + maximum delay + margin.** Safe only for a member who already meets the deadline the payout above the kickoff imposes. It departs from the designer.
- **(a′) The same floor, locked instead by lock time E plus nSequence d_max + W** (576 blocks by default: 432 + one step), which is #222's choice at `e5138b99` and `777d75c6`. It never races a version, and it departs from the designer and from C8's nSequence 1.
- **(g) nSequence W on every end-date payout under a timed leaf whose output a pre-signed transaction other than a channel's or a poison also spends** (each sub-factory output and each stock; #222 at `777d75c6`). The first transaction and each chain step then have a window after their parent confirms. It is needed in every option; it departs only from our C8's nSequence 1.
- **(b) A member-keyed output on every leaf version.** The member can CPFP alone. It changes no placement, but it adds an output type the designer never proposes. It is bounded by its own value: about 4,400 sat per member at 10 sat/vB, or about 13,300 if it must beat a host's pin (26,542 per K = 2 leaf, 13% of its 200,000 stock).
- **(c) Each version signed at several fee rates.** Multiplies every signature below the leaf, every channel update included, and lets anyone holding a high-rate copy burn the shared stock to fees.
- **(d) A reserve coin.** Already required above coverage (C-5). Requiring it of everyone contradicts "start out with 0 Bitcoins" (1242/1:19).
- **(e) The designer's baseline only.** It keeps his deterrence (the stall gains the host nothing), but the delay is unbounded, and without (g) bought room can be lost in a fee race after a late version.
- **(f6) A burn of the kickoff output after E + d_max + W,** by analogy with his burn of the stock. Rejected: that output holds the members' channels, so it would burn members' money, not host-only stock.

**Recommendation (section 5):**
- **Build target:** (e) + (b) + (g) + a higher pre-signed fee on each newer version, with C-5 kept, **coverage by-E** (F-2 not adopted) and the possible delay shown. It puts no payout where the designer puts none, adds no new way to lose money, and turns the freeze into a delay that happens only above a stated fee rate. Without F-2 or a floor, though, a coinless member cannot buy room: coverage is 0, so every sale needs C-5's coin.
- **(a′) on top, only if the owner accepts the deviation.** It bounds that remaining delay at any fee rate, and it makes coinless sales possible without F-2, because the stall frontier becomes a loss frontier at the creation split. It costs almost nothing in coverage (200,255 against the 200,381 above it in 02's example). Since (g) already brings the C8 exception and the window duty, (a′)'s only added cost is the departure from 1242/1:692's sentence; its shape, an end-date transaction ordered after the Decker-Wattenhofer delays, follows his own stall answer (1143/16:274-291; 1143/21:9). revpayb would rank it first; section 5 sets out both.
- **#222 at `777d75c6` covers most of this.** It recommends (a′) + (b) + (g) together, and these are the same transactions. **One difference remains, gating:** #222 makes (a′) part of its recommendation; this note builds without it until the owner accepts the deviation. (Draft 3's second difference, F-2, is gone: it is now put to the owner, and the default reads coverage as #222 does.) Section 3 marks what each #222 option covers.
- **Until the owner decides, fail closed** (`KICKOFF-PAYOUT.md`:143: no payout on an output "whose split a later state can change"). By F-1 that reaches the upper payouts once a sale exists, so until the owner accepts I1 + I2: **no K ≥ 2 sale is signed, and no payout stands on a timed leaf's kickoff output.** Until the owner answers F-2, coverage is by-E.

---

## 1. The designer's baseline, quoted

### 1.0 Reading note

1.2 lists every remedy he gives against a host that misbehaves. Two of them (1143/13:19-40; 1143/16:276-286) treat a host that withholds the newest state, which draft 3 of this note wrongly said he never discusses (revpaya M1, revpayb M2). His answer is deterrence, not a member's own bump. Read in full, his stall answers also show a pattern: an end-date transaction any client can confirm, ordered after the other paths (1143/16:274-291; "+ maximum Decker-Wattenhofer delay", 1143/21:9). That is (a′)'s shape. Member-keyed outputs on a state transaction appear nowhere in his posts.

### 1.1 Where inverted payouts go (from INVERSION-PLACEMENT.md 3.1; re-read here)

| Output | His end-date transaction | [S] |
|---|---|---|
| Funding output; every output of a fixed ("root timeout-sig-tree") level | Yes, at every output | 1242/1:351 ("at each transaction output of the tree, an alternate, `nLockTime`d transaction"), :971 |
| Outputs of state transactions, including the leaf's channels and stock | Yes | 1143/26:11 ("Instead of having an `L & CLTV` branch at the transaction outputs of Decker-Wattenhofer state transactions, we can instead have the signatories sign an `nLockTime`d transaction that sends the funds to the clients"); 1242/1:615, :802 |
| **Outputs of a kickoff (the parent of a state transaction)** | **None** | [S] for `L & CLTV`, [I] for the inverted payout: :692 speaks of the `L & CLTV` branch of the pre-inversion diagrams; that no `nLockTime`d payout stands there either is inferred through 1143/26:11, which replaces that branch by such a transaction only "at the transaction outputs of Decker-Wattenhofer state transactions". 1242/1:692: "the outputs of kickoff transactions do not need the timeout branch `L & CLTV`. A kickoff transaction output ***MUST*** be consumed by the latest state transaction for that output, and the state transactions would have the timeout branch anyway." (after the inversion is adopted at :615) |
| Outputs of a replaced state | The poison, valid at once | 1242/1:236-237, :828 |

**Amounts are fixed when signed.** "The Inversion protection cannot be increased without adding further Decker-Wattenhofer layers in the Inversion protection transaction, which weakens the protection --- the protection itself would require further protection of its own mutable state" (1242/2:244-249). The coverage is "of fixed amount at the start of a SuperScalar mechanism" (1242/2:716-717).

### 1.2 His remedies against a host that misbehaves

| Remedy | [S] | What it does for a coinless member after a stalled leaf kickoff |
|---|---|---|
| **Poison of an old state** | 1242/1:236-238 ("any client can trivially CPFP the "poisoning" transaction"), :240 ("once it sees the Decker-Wattenhofer kickoff transaction, the LSP has a strong incentive to ensure that the latest, unpoisoned state is confirmed"); 1143/13:35-39 (`<secret> \| L`) | Deters the host from confirming an **old** state. In version 0 there is no old state. Gives no way to push the **newest** state |
| **Incentive to confirm the newest state, against a withheld one** | 1143/13:19-21: the LSP waits for "a high-fee period", confirms "tree nodes until the parent of the leaf", and the client "cannot feebump the latest leaf node"; answered at :40: "incentive for the LSP to always assist in confirming the latest version of a tree node if a client wants to unilaterally exit" | **His treatment of this stall**, in the form where the host uses it to confirm an older state after its lock (:22-23); by deterrence: a stall must gain the host nothing. Our C-1 and the payouts at E keep that. It does not help a coinless member against a stall that gains the host nothing (griefing) |
| **Burn of the stock, as stall retaliation** | 1143/16:276-286: "The LSP may attempt to claw back the original state by simply not feebumping the 0-fee state transaction. However, if so, the clients can retaliate by simply publishing the burn transaction. … the LSP has incentive to always publish --- and pay for confirmation of --- the correct latest state"; staggering at :288-291 (the burn at the tree's `nLockTime`, `L & CLTV` "a little later") | **His stall answer at the stock level**: an end-date transaction any client can confirm, ordered after the other paths. It burns host-only stock. Its analogue on the kickoff output would burn members' channels: (f6), rejected. **Superseded:** his 1242/1 (2024-11-04) has no burn and gives the stock an end-date split instead (:615, :799-850) |
| **A competitor LSP bumps for a destitute client** | 1143/27:5: "a truly destitute client might go to a competitor LSP, give them the signatures of the tree nodes, and let the competitor LSP punish the misbehaving LSP" | A third party pays the fee through the P2A. Written for an outgoing HTLC, not a stall; it needs a willing competitor, and the newest version's P2A is already bumpable by anyone [I]. A hedged aside ("might"); the later Bitcoin Optech deep dive (2024-10-31) says a client cannot trustlessly pay anyone else for its exit (`docs/KNOWLEDGE-BASE.md` 10.3) |
| **Higher fee on each newer state** | 1143/13:13: "When modifying a node, we reduce the `nSequence`. In addition, we can **also** increase the feerate of that node. Thus, even in a high feerate environment, we have a minor assurance that the latest state version is the one that is most likely to confirm." | Helps up to the rate pre-signed into the newest state; "a minor assurance" |
| **The inversion forces publication before E** | 1242/1:703-704: "the inversion of timeout default of timeout trees forces the LSP to publish tree nodes of the timeout tree before the end of its lifetime. And with timeout-tree-structured Decker-Wattenhofer factories, Decker-Wattenhofer kickoff transactions are *also* tree nodes." 1143/26:18: "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes" | Pushes the host to confirm the kickoff; the pressure stops at the kickoff's output, which has no payout (coinlesscheck §6) |
| **Member reserve coin** ("unlimited deposit insurance") | 1242/1:263-266: "the simple solution is for `B` to move some funds onchain and reserve it for paying for unilateral close fees"; 1242/2:327-337: "the client can move some funds onchain (the deposit coverage reserve) … In that case, the client can always enforce its account balance"; 1242/2:719-729 | Solves it, for a member who has a coin |
| **Non-zero fees on every tree node, host-paid** | 1143/13:7-11: "I intend that all tree nodes pay non-0 fee. … the goal of SuperScalar is to be able to onboard people, possibly people who do not have an existing UTXO" | Up to the pre-signed rate |
| **No P2A on state transactions, if the attack matters** | 1143/13:17-25: the host waits for "a high-fee period", the client "cannot feebump the latest leaf node", the host "attaches a higher feerate to [the previous leaf node] via the P2A output"; "we need to have state transactions without P2A outputs if we are worried about such an attack" | The same scenario; he withdraws this remedy at :40 in favour of the poison (`<secret> \| L`), so P2A stays on every node |
| **Multi-feerate copies, Poon-Dryja only** | 1143/21:21: "multiple commitment transactions per commitment state with different feerates … kept incentive compatible by taking advantage of the asymmetry of Poon-Dryja commitment transactions: the side that holds that commitment transaction is the one whose funds are deducted from for fees" | Not offered for state transactions, which are symmetric [I] |

**The acknowledged weakness.** "if we assume that clients will most likely not have an external UTXO … then clients have no practical ability to publish the latest state" (1242/1:155); "If clients do not have an existing onchain UTXO … the clients will not be able to have the newer states confirmed" (1143/16:244-247). His goal: "New users should be able to start out with 0 Bitcoins" (1242/1:19). (kbpodcast, 2026-12-17: "acknowledged" is his word for the Decker-Wattenhofer stage alone, followed by "adding the next ingredient removes this weakness" (1242/1:269); he later says the combination "covers that weakness" (1242/1:705), and 1143/16 answers :244-247 with the burn. He states the weakness; he does not accept it. `docs/KNOWLEDGE-BASE.md` 10.)

---

## 2. The setting, and two findings every candidate depends on

### 2.1 The setting

The real 1.0 of `03-timed-levels.md` (TLV-1): every level above the leaf fixed, with payouts at every output (1242/1:351, :971). The leaf is one state transaction ("version") of k² members over k pseudo-Spilman sub-factories, under an arity-1 leaf kickoff (1143/16:23-26), with step 144 and 4 states, so versions carry nSequence 432, 288, 144, 0. The maximum delay is d_max = 432. W is #222's margin, a factory term of at least one step; the default W = 144 is used here.
- **The last version.** #222 (from revinvb L3) proposes step × (states − 1 − v) + 1 for 03, so that the last version is not an nSequence-0 transaction that could take the kickoff's only TRUC child slot. Under that proposal d_max becomes 433 and every figure d_max + W below moves by 1. This note agrees. The child slot matters to (b) only while the kickoff is unconfirmed: an nSequence-0 version could then sit as the kickoff's only TRUC child and block a package of the kickoff with a member's bump. Once the kickoff confirms (TL-13), the slot concern is gone (D-realpayout-6). Sales are chain steps inside the sub-factories (02), at nSequence 1. Every transaction is version 3 (TRUC) with a 240-sat P2A, and fees are pre-paid at R = 0.1 sat/vB.

The amounts used below are 02's K = 2 example (02 6.2, 6.3; `tools/spec-vectors.py` AC6 on #215), carried into a timed leaf of the same amounts [I]:
- the output into the leaf kickoff carries 401,020;
- the leaf kickoff's output carries 400,767;
- a payout of that output to A and B pays each 200,255;
- the payout of the output above it pays each 200,381.

### 2.2 Below the leaf kickoff a stall is a delay, provided the payouts below the version are locked (designer baseline plus (g))

What can spend the leaf kickoff's output in the designer's construction: each version of the leaf state, and nothing else.
- No host path: 03:84 and 02 C-1 remove the stock's `L&CSV`.
- No payout: 1242/1:692.

**Coinless member, host stalls after the kickoff.**
- Every version waits until fees fall to what it carries. Nobody can take the output in the meantime.
- When the newest version confirms after E, its outputs' payouts (lock time E) are valid at once:
  - **Channel outputs.** The payout pays the capacity, the host's commitment pays the balance. Neither underpays the member.
  - **Stock outputs.** Their payouts pay the version's creation split of the stock, and the chain step that spends that stock (nSequence 1) becomes valid in the same block. A member whose credit sits in later steps is then in a **pure fee race that a sockpuppet can win** (#222 at `e5138b99`; revinva R2-M1, revinvb H2). Draft 1 of this note wrongly called this "already in coverage": in a fixed leaf (02) the member avoids the race by publishing its chain before E, but under a timed leaf a host that confirms the kickoff late makes that impossible.
  - **Sub-factory outputs.** The same race one level up (#222 at `777d75c6`; revinva R3-M1). Each sub-factory output (03:21) is spent by the sub-factory's pre-signed first transaction, which creates the channels and S₀. 03 names that transaction only inside its poison row (03:72); section 4 has no row for it, and 03's editor is asked to add one, with nSequence 1, so that (g)'s window is anchored to a specified transaction (revpaya N3; 03 section 15.1). That layer is 03's own: the designer puts the channels and the stock directly on the leaf state (1242/1:716-732; 1143/16:46-61), D-realpayout-10. Its payout at E (03:71) pays the sub-factory's creation split and, at nSequence 1, becomes valid in the same block as that first transaction.
  - **The fix, (g), stated by the child.** Every end-date payout under a timed leaf on an output O that a pre-signed transaction other than a channel's or a poison also spends carries nSequence W, so it is valid only from max(E, h(O) + W). The competing transaction (the first transaction, or the step P_{k+1}) has W − 1 blocks after O confirms, wherever that is. Channel outputs and the version's own host stock keep nSequence 1. Members within coverage lose nothing either way. A member above coverage keeps its excess if its coin confirms the first transaction and each step within its window.
- **What can turn the delay into a loss.** The host confirms an **older** version after its longer lock, paying the fee itself through the P2A (1143/13:17-23). The poison then fires (1242/1:237; 03 TLV-3) and pays the members that version's split. A member credited above that is short by the excess: 03 TL-5, already inside 03's coverage.
- **Payments in flight.** A coinless member cannot go on chain while the version is stalled.
  - An outgoing payment whose secret it has released counts toward `spec/exit.md` P-1's `UNPROTECTED_MAX`, as today.
  - An incoming payment is worse: the host can confirm the version after that payment's expiry, still before E, and race its timeout against the member's claim. The designer covers only the outgoing direction (1143/27:3-5). So a member keeps no incoming payment in flight across a stall: once the leaf kickoff is on chain and the newest version is not, its wallet releases no secret for an incoming payment that it would have to claim on chain, and fails it instead (the timed-level form of 03 TL-9). Once the version confirms, what is left of the member's keyed output (b) can fund a claim [I].
- **What "within coverage" means in "never a loss".** The bound is the minimum over the **loss** frontiers (the upper payouts, every older version's poison split, the payouts below the version): A 199,871 and B 174,616 in RP-11's example. Under the by-E default coverage is lower (0 without a floor), so a member within by-E coverage is within that bound too; a coinless member with only its starting balance is within it even though its by-E coverage is 0.
- So with (g) the stall itself adds no loss frontier to the **settled balance** of a member within coverage. It adds a **delay** with no bound while the spike lasts ("blocks clear down to about the minimum relay rate", `EXIT-FEES.md`:13). This is coinlesscheck's result for #508 (§2: "frozen until fees fall … no deadline and no theft path") and INVERSION-PLACEMENT 5.3.

### 2.3 Finding F-1: #215's payout invariant refuses every K ≥ 2 sale, not only the kickoff payout

**The rule.** `spec/exit.md` 3.1 at `8926cab6`: "a payout MUST be signed on a shared output only if, for every state that can later spend that output, the payout pays each member under it at least what that member would be paid at E under that state". AC6 case 2 shows that "later states" include every frontier below the output (the root payout is compared against 200,763, 200,510 and 200,000).

**What it does in 02's own example.**
- The payout of the output into the leaf kickoff (signed at creation, the first milestone's tree payout, not #215's) pays B 200,381.
- After sale 2, the P₂ frontier pays B 221,733 at E (02 6.3).
- The invariant therefore refuses that payout, and by the same arithmetic the funding distribution and every upper payout above any leaf with a sale.

**When it bites.** The invariant binds when a later state is signed [I: C8's text refuses a *payout*; that a member must also refuse a state that would leave a payout it holds paying it less follows from "every state that can later spend that output"]. A sale of c gives the buyer about its creation amount plus c/2 at E (its new channel, plus half of the smaller stock). The creation-time payouts above it pay only the creation split. So every sale larger than a few hundred sat (about twice the fees) is refused [I: from 02 6.3's rows; sale 1, A buys 50,000: A's P₁ frontier 224,616 against 200,381].

**The consequence.**
- **K ≥ 2 sales cannot be signed at all** under this invariant. Not only C-16's kickoff payout is blocked, as #215 and 02's #215 edits say, but every sale.
- #215 notices the direction ("the same holds for the existing tree payouts on upper kickoff outputs once 1.1.0 [now: sales, in 1.0's receiving-room phase; there is no 1.1] changes any state under them", `KICKOFF-PAYOUT.md`:141). It does not draw the consequence.
- The designer accepts exactly this under-payment as limited coverage (1242/2:315-337: "if the current balance becomes greater than the coverage … the client can move some funds onchain").

**The real 1.0 needs I1 + I2 instead (D-realpayout-1):**
- **I1, coverage** (02 6.3 and C-5, extended to every version and poison in 03). A member's wallet refuses credit above the least it is paid over every frontier on its path (by E, as 02 6.3 counts it today; whether a delay-only frontier may be skipped is the owner's question F-2), unless it holds its own reserve coin and keeps its deadline.
- **I2, ordering.** A payout may spend an output only if it cannot become valid less than W blocks after the pre-signed transaction it competes with, wherever that transaction can be forced to confirm after E. Either:
  - (i) nothing above the output can be forced past E by more than its one-block locks (02's fixed leaf), and the member deadline of I1 covers the one-block race; or
  - (ii) under a timed leaf, the payout's own nSequence gives the window: d_max + W for the floor on the kickoff output, and W for every end-date payout whose output a pre-signed transaction other than a channel's or a poison also spends (each sub-factory output, spent by its first transaction; each stock, spent by the next step).

This is #222's D-inversiondeep-5 at `777d75c6` in substance. Draft 1 of this note had only the floor in (ii); the stock payouts were missing (2.2), and draft 2 still lacked the sub-factory outputs (revinva R3-M1).

**Where #215's invariant still applies.** For the first milestone (K = 1, advanceless) it is equivalent to I1 + I2 and can stay. It is for that milestone only (its milestone marker belongs on #215's text in `exit.md` 3.1): in the real 1.0 it is replaced by I1 + I2.

### 2.4 Finding F-2, put to the owner: may coverage skip a "delay only" frontier?

02:242 says that without C-16's payout "the 'leaf kickoff only' row pays **0** to both members … so both coverages would be 0 and every credit would need C-5's reserve coin". That is true **by E**. By 2.2 it is not a loss of settled balance:
- the output can only be spent by the leaf transaction (fixed, in 02) or by its versions (03);
- once those confirm, the member is paid by the rows below, which are already in the minimum. Under a timed leaf this holds only with (g), which keeps the payouts below the version from racing the first transaction and the steps.

**The reading this would allow (option "loss-only").** Keep two figures apart:
- **coverage**, over loss frontiers only (it decides C-5's reserve coin);
- **the by-E guarantee**, which also counts delay frontiers. It decides what the wallet shows as "may wait for fees to fall" and the worst-case wait.

Then choosing no payout on the leaf kickoff's output no longer forces a reserve coin on every buyer. It costs a possible delay, shown to the member.

**Why it is not the default (revpaya M2, revpayb M1).**
- It **loosens a member-side safety check**: fewer reserve coins are required. #222 at `777d75c6` counts the frontier as 0 (its fallback at 5.4: above (d)'s rate every credit needs a coin), and so does 02:242.
- It is safe only while the classification is right. A wallet that counts a frontier as "delay only" when the output has any other spender would credit a member above what it can be paid: a loss of money. The spenders that make the frontier a loss again are:
  - a payout on the kickoff output, at nSequence 1 or at any nSequence below d_max + W (it pays the creation split, 200,255 each in 02's example, and races the newest version);
  - a host-alone path on that output (it pays the members 0);
  - an end-date payout below the version without its lock W (credit held in the sub-factory or a step races it).

  RP-11 pins that list with exact figures.
- In 02's example it decides everything for a coinless buyer: with it, B may be credited up to 174,616 (sale 2 up to 74,616) without a coin; without it, B's coverage is 0 and every sale to B needs a coin.

**So (D-realpayout-2):** coverage stays **by-E** (fail closed) until the owner answers section 10's question B. The loss-only reading is a term the owner may switch on, and only together with (g) and RP-11's classification. With the floor (a′) adopted the question disappears: the frontier then pays the creation split and is a loss frontier like any other.

---

## 3. The candidates

Each candidate lists what it fixes (P1-P3), its cost, its abuse paths (P4) and its relation to the designer.

**What #222 covers** (its choice is the same at `e5138b99` and `777d75c6`; the table reads `777d75c6`).

| This note | #222 at `777d75c6` (5.4, D-inversiondeep-4) | Status |
|---|---|---|
| (a0) payout at E | Its (a), marked unsafe | **Covered**, same verdict |
| (a) absolute E_f | Its (a″), not recommended | **Covered**; this note narrows the gap it names (row 11 of 6.2) |
| (a′) floor, nSequence d_max + W | Its (a′), recommended | **Covered, identical** (W a term) |
| member deadline at E | Its (a‴), rejected (early exit) | **Covered**; listed here only by reference |
| (b) member-keyed output | Its (d), recommended with (a′); the fallback with no deviation | **Covered**; this note adds pin-proof sizing, the TLV-3 exception and the cost table |
| (c) fee ladder | Its (c), a mitigation | **Covered**; this note adds the signing and griefing costs |
| (e) baseline, no payout | Its (b), "frontier counted 0" | **Covered, same coverage reading by default.** This note puts the loss-only reading (F-2) to the owner as a separate option and does not adopt it |
| (g) nSequence W below the version | Its lock by the child (sub-factory outputs and stocks), part of (a′) | **Covered, identical**. This note makes it independent of the floor and required in every option |
| I1 + I2 | D-inversiondeep-5 | **Covered in substance**; F-1's consequence for #215's invariant is this note's |
| (d) a reserve coin for all, (f1)-(f6) | Not listed (C-5's coin appears in its rule 2) | **Not covered** |
| Gating of (a′) | (a′) + (d) recommended together | **Differs**: this note builds without (a′) until the owner accepts it |

### (a0) For reference: 02's C-16 payout at E carried unchanged into a timed leaf. **Unsafe.**

This is a payout on the leaf kickoff's output, lock time E, nSequence 1.
- **P3, the race.** If the host confirms the kickoff at E − 100, the newest version (say nSequence 144) cannot be valid before E + 44. At E the payout wins (revinvb H1, revinva M1).
- **P2.** That payout pays the creation split. For A after buying 150,000: 200,255 against 274,616, and B (the host's sockpuppet) gains 75,639 (AC6 case 3).
- **No fee can help:** the relative lock is consensus.
- **Not available.** #508 drops it for this reason: it "would race the state's relative lock" (coinlesscheck §2).

### (a) Floor payout at an absolute lock time E_f = E + d_max + margin, nSequence 1 (revinvb fix (i); the job's candidate (a))

This is the same transaction as (a0), but locked at E_f = E + 432 + 144 = E + 576 with a margin of one step.

- **P1, the freeze.** A coinless member is paid the creation split from E_f at any fee rate: it CPFPs from its own payout output (1 parent + 1 child, TRUC), as #215's kickoff payout does. The wait is bounded at E_f while no version confirms; a host that confirms the version and then paces the first transaction and a chain to the end of each window can stretch it, as for (a′) below.
- **P3, the race.**
  - The newest version is valid at h_k + d_newest, where h_k is the kickoff's confirmation height.
  - The member's window is [h_k + d_newest, E_f). It is at least one step whenever h_k ≤ E + (d_max − d_newest).
  - The payouts on the output **above** the kickoff (lock time E) already require a member above coverage to have the kickoff confirmed before E (02's deadline E − (n + L + 1)·A − M). A member who keeps that deadline always has at least d_max − d_newest + 144 blocks.
  - **The gap.** If nobody publishes the upper payout and the host confirms the kickoff after E, the window can close. For example, with h_k = E + 300 and the newest version still version 0 (d = 432, possible with chain sales under version 0), the newest version is valid at E + 732 and the floor at E + 576. A coin-holding member above the floor then loses its excess.
  - That member had already missed its own deadline, so the gap only bites a member who is already exposed to the upper payout. It is still a gap that (a′) does not have.
  - Like (a′), it protects only the version's own outputs. Credit in the sub-factory and its chain steps also needs (g).
- **P2.** It pays the creation split; I1 caps coinless credit at it. In 02's example the upper payout already caps coverage at 200,381 against the floor's 200,255, so **the floor tightens coverage by 126 sat per member**, which is only fees [I: per shape; the wallet computes every frontier].
- **Cost.**
  - One more pre-signed transaction per leaf kickoff, signed once at creation in the existing creation round, never re-signed.
  - One input, k² member outputs and a P2A: 167 vB for K = 2 (fee 17 at R), 253 vB for a wide leaf of 4 (fee 26).
  - No funding is added: the fee and anchor come from the output.
  - TRUC/P2A as every payout. Works unchanged with K ≥ 2 and sales.
- **P4, abuse.**
  - Members within coverage lose nothing.
  - The host can force the creation split only by leaving every version unconfirmed until E_f, which costs it its sides: this is the designer's pressure (1242/1:386).
  - A hostile member can publish the kickoff late. The host then has until E_f to confirm the newest version; that is its duty under 1143/21:9.
  - A sockpuppet can publish the floor, but gains only from the excess of a member who missed its deadline.
- **Designer.** It departs from 1242/1:692. It keeps C8's nSequence 1, and follows his staggering of a timeout "a little later than" the formal end (1143/16:288-291) and "+ maximum Decker-Wattenhofer delay" (1143/21:9).

### (a′) Floor payout with lock time E and nSequence d_max + W (#222 at `e5138b99` and `777d75c6`, `D-inversiondeep-4`)

576 blocks with the defaults (432 + 144). Draft 1 of this note wrote it as step × states, which is the same number at W = step.
- **P3, the race.**
  - It is valid from max(E, h_k + d_max + W), measured from the kickoff, wherever the kickoff confirms.
  - Every version is valid by h_k + d_max, so a member with a coin always has d_max + W − d_newest ≥ W blocks to confirm the newest version before the floor can be valid. With W = one step, that is the designer's own congestion margin (1242/1:100).
  - There is no gap like (a)'s: a kickoff confirmed after E only moves the floor later.
  - This protects the version's **own** outputs. Credit held below them (the sub-factory's first transaction and its chain steps) also needs (g).
- **P1, the freeze.** A coinless member is paid the creation split at most d_max + W blocks after the kickoff confirms, or at E if that is later, at any fee rate, less the fee it bumps from its own output up to that output's value. If the kickoff confirmed before E − (d_max + W), the payment comes at E itself, which is earlier than (a)'s E + 576. **That bound holds while no version confirms** (#222 at `777d75c6`; revinva R3-L1). If the host confirms the version at the last block before the floor, then the first transaction and each step at the last block of its window, each level adds up to W: at worst about d_max + (L_max + 3)·W after the kickoff, some 1,700 blocks (about 12 days) for 4 states at 144, W = 144 and a chain of 6, not 576 (4 days). The host pays for every confirmation in it.
- **P2.** As (a).
- **Cost.**
  - As (a), plus one rule: the payout's input carries nSequence d_max + W. BIP 68 applies, since the payout is version 3. BIP 68 limits the whole lock: d_max + W ≤ 65,535 (d_max + 1 + W with 03's proposed +1), and lock time E stays enforced.
  - **C8 needs an exception** to its "nSequence 1" for exactly this payout. With (g), C8 already has a second exception, for the end-date payouts (g) locks.
  - A builder mistake that sets 1 instead of d_max + W recreates (a0)'s theft, so the check must rebuild and compare the nSequence (C1) and have a mutant test.
- **P4, abuse.**
  - As (a), without the late-kickoff gap.
  - **Duty for a member above the floor:** confirm the newest version, buried M deep with M at least the reorg depth, within d_max + W − d_v − M blocks. (g) already brings the same kind of duty for each chain step (W − 1 − M). Both are of 03 TL-6's class: a member above coverage must be online once per step, which 03 section 7 already requires.
  - **The host chooses when the window opens,** for example at the start of a spike. C-5's coin must therefore be sized to confirm the version and the member's chain within these windows at C-5's stated rate. A longer spike costs the excess, which is the protection's stated limit (#222 rule 2; revinva R2-L1). A longer W widens every window and delays a coinless member's floor by as much.
  - Its tower can broadcast the newest version but holds no coins (`watchtower.md` 10), so in a spike an offline member above the floor relies on its own coin. That is C-5 again.
- **Designer.** It departs from 1242/1:692's sentence and from C8. Its shape follows his own stall answer: an end-date transaction any client can confirm, ordered after the Decker-Wattenhofer delays (the burn's staggering, 1143/16:274-291; "+ maximum Decker-Wattenhofer delay", 1143/21:9). Unlike his burn, it pays the members rather than miners. The floor behaves like one more, oldest state in his countdown that pays members only [I]. The designer himself declines to make the inversion transaction stateful (1242/2:244-249). (a′) adds no state, only a later validity.

### (b) A member-keyed output on every leaf version (coinlesscheck F1 (a); #222's (d); revinvb M2)

Every version of the leaf state carries, for each member, a small P2TR output worth V_key to the key of that member's `payout_script`, derived from its seed (BIP 86, no script tree). It must not pay a factory or channel key: 03 TLV-4 moved the poison from the factory key to the `payout_script` for this reason: a restored wallet could not spend the factory key. RP-3 has a restore variant. A coinless member CPFPs the version from it: the version and one child, which TRUC and 1p1c package relay allow. This is the designer's pattern for the poison ("each client has unilateral control of an output, any client can trivially CPFP", 1242/1:238).

- **P1, the freeze.**
  - Once the kickoff is on chain, a coinless member confirms the newest version itself, at any time and not only at E, up to the rate r_key that V_key was sized for.
  - Above r_key it is still a delay (2.2): never a loss of settled balance within coverage; payments in flight as 2.2.
  - It does not help publish the kickoffs above; those are pushed by the upper payouts at E.
- **P3.** None. Nothing new spends the kickoff output.
- **P2.** None. The output belongs to the member in every version.
- **Cost** (exact formula; figures at R = 0.1 sat/vB, child 111 vB, incremental relay 0.1 sat/vB, child output 330 sat):

  | Leaf | Version size without → with keyed outputs | Pre-signed fee | V_key at 10 sat/vB, no pin | V_key at 10 sat/vB, beating a 1,000-vB pin on the P2A | Per leaf (no pin / pin) |
  |---|---|---|---|---|---|
  | 02's K = 2 leaf (3 P2TR) | 210 → 296 vB | 21 → 30 | 4,370 | 13,271 | 8,740 / 26,542 |
  | 1242/1 wide leaf k = 2, 4 members (6 P2TR) | 339 → 511 vB | 34 → 52 | 6,498 | 15,399 | 25,992 / 61,596 |

  - No pin: V_key = ⌈r_key × (V_ver + 111)⌉ − fee_ver + 330.
  - Pin: the host's child sits on the P2A just below the market rate and is evicted under TRUC sibling eviction, so V_key = ⌈r_key × (V_ver + 1,000)⌉ − fee_ver − 1 + ⌈inc × 111⌉ + 330. With incremental relay at 1 sat/vB, add 99.
  - At 50 sat/vB the per-member figures are about five times larger (20,650 / 65,111 for K = 2).
  - The host's pin works only if it acts first: a later low-rate pin cannot replace the member's higher-rate child, because a replacement must pay a higher fee and a higher rate [I: Core's replacement rules].
  - **Where V_key comes from.** The stock (host capital), locked for the factory's life. It is paid out only if that version goes on chain, and then to the members, so it is a transfer, not a burn.
  - **Signing.** No extra transaction and no extra round: the outputs are part of each version, which is signed anyway.
  - **Poisons.** A replaced version's keyed outputs pay a member alone, so there is nothing to poison: 03 TLV-3's "every output under a replaced version" needs an exception for them.
  - **TRUC/P2A.** The P2A stays (the host has no output of its own on the version to bump from).
  - **K ≥ 2 and sales.** Unchanged. Chain steps under a sub-factory carry no keyed output: a coinless buyer stuck below a step is covered by I1 and C-5, as in 02.
- **P4, abuse.**
  - **One uncooperative member costs the host k²·V_key per leaf.** A member that refuses assisted exit forces the host to put the leaf on chain (1143/26:18), and that pays V_key to **every** member under the leaf: 26,542 sat for 02's K = 2 leaf, 61,596 for a wide leaf of 4, with the pin sizing. It is paid by the host, not by any member, and the host prices it into its terms. No member loses.
  - A hostile member could use its keyed output to bump an **old** version after its lock; (b) makes that bump free for a coinless hostile member. The poison then pays members that version's split. That is the host's risk (its sides, as 03 TL-4) **and the risk of every member credited above that old version's poison split** (03 TL-5's class). I1 already bounds the second: coverage is the minimum over every version's poison split (03 section 15.3).
  - Nothing new for the host to steal.
- **Designer.** It changes no placement and no lock, but it adds an output type he never proposes: his leaf state has channels and stock only, and his stall answers are deterrence and staggered end-date transactions (1.0). A [DEVIATION] (D-realpayout-4); smaller than (a′)'s in placement, not in kind.

### (c) Each version pre-signed at several fee rates (coinlesscheck F1 (b))

Each version is signed at n_r rates (for example R, 2 and 10 sat/vB), all with the same nSequence.
- **P1.** Bounded at the top rate.
- **P3.** None new.
- **Cost.**
  - Each rate is a different txid, so **everything below must be signed n_r times**: every payout, every poison at the next update, and, for the channel engine, **every commitment on every rate's anchor at every channel update** (03 already signs every channel on every live state).
  - The fee of the top rate, for example 2,100 sat on a 210-vB version at 10 sat/vB, comes from shared funds, normally the stock.
- **P4, abuse.**
  - **Griefing:** anyone holding the top-rate copy (a member, or the host's sockpuppet) can publish it in calm fees and burn the top fee from shared funds.
  - The designer's multi-rate idea is incentive-compatible only for Poon-Dryja's asymmetric commitments, where the holder pays (1143/21:21). A state transaction is symmetric [I].
- **Designer.** Departs from 1143/21:21's scope. His own version of this, one higher rate per newer state (1143/13:13), is cheap and kept as a complement (f2).

### (d) A reserve coin: warning or requirement (coinlesscheck F1 (c); 1242/1:263-266; 1242/2:327-337)

- **Required above coverage:** already 02 C-5, and 03's online duty for members above coverage (03 section 7). Kept.
- **Required of every member:** fixes P1 completely, but contradicts "start out with 0 Bitcoins" (1242/1:19) and 1143/13:9. Rejected.
- **Warning for a coinless member:** costs nothing and fixes nothing. Kept as the display of the by-E guarantee and its worst-case wait (F-2), like #215's (c) display.
- **Designer.** It is his own remedy.

### (e) The designer's baseline only

No payout on the leaf kickoff's output; the poison; a higher fee per newer version; the upper payouts' pressure; and C-5's coin above coverage.
- **P1.** An unbounded delay in a spike for a coinless member (2.2), including in version 0.
- **P2.** No new under-payment.
- **P3.** On its own, the baseline leaves the races between an end-date payout and the pre-signed transaction spending the same output (the sub-factory's first transaction, a step) when the version confirms after E (2.2). **It is safe only with (g).**
- **P4.** The designer's own position holds: a stall must gain the host nothing (1143/13:40; the burn, 1143/16:276-286, superseded: his 1242/1 of 2024-11-04 has no burn and gives the stock an end-date split instead, :615, :799-850). Our C-1 (no host path below the kickoff) and the payouts at E keep it: a stalling host recovers no stock and no sides. What is left is a stall that gains it nothing: pure griefing, which costs the host its own locked stock and sides for the same time and can be used to extort a coinless member who wants its money now [I]. No theft.
- **Cost:** none.

### (g) nSequence W on every end-date payout below the version whose output a pre-signed transaction other than a channel's or a poison also spends (#222 at `777d75c6`; revinva R2-M1, R3-M1, revinvb H2)

The rule is stated by the child, not by the output's name. Under the timed leaf, the payout at E on an output O carries input nSequence W instead of 1 whenever O is also spent by a pre-signed transaction other than a channel's or a poison:
- **each sub-factory output** (03:21), spent by the sub-factory's first transaction, which creates the channels and S₀ (named in 03:72's poison row; 03 has no row of its own for it, which its editor is asked to add, with nSequence 1);
- **each stock S_k** (S₀ created by the first transaction, each later S_k by a step, 02:109), spent by the step P_{k+1};
- **any further intermediate output** a later design adds.

The first transaction and P_{k+1} keep nSequence 1. Channel outputs keep nSequence 1 (a channel's close pays its members in full), and so does the version's own host stock: no step spends it, and its only other pre-signed spender is the poison, which exists only once that version is replaced and is meant to win (03 TLV-3). The poison is excluded from the rule for that reason: it competes only with outputs of a replaced version.
- **P3.**
  - The payout is valid from max(E, h(O) + W), so the transaction that spends O has W − 1 blocks first, wherever O confirms, after E included.
  - The other way out was a longer member deadline: confirm the kickoff by E − d_newest − (L_m + 1)·A − M. #222 rejects it (its (a‴)), because it forces every member above the floor out up to about three days before E even when the host behaves. This note agrees.
- **P1.** A coinless member's payout comes up to W blocks later per level after a host-paced chain (the bound in (a′) P1).
- **P2.** None new. Its amounts are unchanged.
- **Cost.**
  - No funding.
  - A second exception to C8's nSequence 1, for these payouts only and only under a timed leaf. 02's fixed leaf keeps nSequence 1 on its end-date payouts.
  - Pinning: a lock of W ≥ 1 keeps these payouts out of the mempool while their parent is unconfirmed, which is what nSequence 1 is for. That still needs pinval P2's confirmation, as #222 notes.
- **P4.** A member above coverage must confirm its sub-factory's first transaction and each of its steps within W − 1 − M blocks, with a coin sized for it (C-5).
- **Designer.** His payouts below a state are plain `nLockTime`d transactions (1143/26:11, :14). The added relative lock departs from that shape in detail, and from our C8. It does not change where payouts go.
- **The sub-factory half comes from 03's own layer (revpayb L2; D-realpayout-10).** In the designer's drawings the leaf state's outputs are the channels and the stock directly (1242/1:716-732; 1143/16:46-61), with no sub-factory first transaction. 03:21 says "as 1242/1 draws it", but 03:72 has a first transaction creating the channels and S₀. The race at the sub-factory output (revinva R3-M1), its lock, and one W in the coinless bound exist only because of that layer.
  - **Option: flatten,** putting the channels and S₀ directly on the version. Then no sub-factory output needs the lock, and the host-paced bound becomes d_max + (L_max + 2)·W instead of d_max + (L_max + 3)·W, at the cost of a larger version (every channel and stock of every sub-factory on it, so a larger V_ver, a larger keyed output and more poisons per update).
  - **Choice here:** record it for 03's review to decide, and keep (g) on the sub-factory outputs while the layer exists.
- **Status.** Required in every option for a timed leaf, the build target included (D-realpayout-8).

### (f) Others found

- **(f1) A floor with a relative lock only (nSequence 576, lock time 0).** It bounds a stall at any time of the term, not only at E: the creation split is paid 576 blocks after the kickoff whenever no version confirms. But it is a new mid-term exit at the creation split that is not an inversion transaction at all, and it makes every honest host and every member above the floor answer within a step all term. **Not recommended now**; revisit if stalls mid-term are seen on signet.
- **(f2) A higher pre-signed fee on each newer version (1143/13:13).** Each update raises the version's fee from the stock, so the newest version stays the most likely to confirm. The cost is the extra fee, paid from the stock and only if that version goes on chain. **Recommended as a complement**; it is the designer's own.
- **(f3) A revocable floor (1143/13's `<secret> | L`).** Not possible: the output is key-path only (C5), and a pre-signed key-path spend cannot be revoked. Rejected.
- **(f4) Drop the arity-1 leaf kickoff and let the fixed parent's output feed the versions.** The race moves to the parent's output, which carries a payout at E (1242/1:351): the same hazard as (a0), one level up. Rejected.
- **(f5) A larger keyless anchor.** Anyone can spend it, so it is a bounty for the first taker, not a reserve for the member (revkicka §4). Rejected.
- **(f6) A burn of the kickoff output, by analogy with his burn of the stock (1143/16:276-286; revpaya M1).** A pre-signed transaction sending the leaf kickoff's output to fees, any member able to publish it, valid at E + d_max + W (or by nSequence d_max + W), so that a stalling host loses what it withholds.
  - **P4.** That output holds the members' channels and sub-factories, not host-only stock. A burn destroys the members' money along with the host's, and a hostile member (or the host's sockpuppet) can fire it after the lock. His burn deters because it costs only the party that stalls; this one costs the victims more.
  - **P1.** It gives a coinless member nothing: it only punishes.
  - **Rejected.** (a′) is the same timing with the money paid to the members instead of miners.

---

## 4. Comparison

| | P1 freeze ended for a coinless member | P2 can pay less than a later state | P3 races a relative lock | New loss path | Cost | Departs from the designer |
|---|---|---|---|---|---|---|
| (a0) payout at E | At E | Yes (creation split) | **Yes: theft from a member above the floor** | **Yes** | 1 tx/leaf | Yes |
| (a) floor at E + 576 | At E + 576, any rate | Yes, capped by I1 (≈ the upper payout's cap) | Only after a missed deadline (chain credit needs (g)) | Small gap (late kickoff after E) | 1 tx/leaf | Yes (692) |
| (a′) floor, nSequence d_max + W (576) | At max(E, h_k + d_max + W), any rate | Yes, capped by I1 | **No** (with (g) for chain credit) | Window duty for a member above the floor (as TL-6) | 1 tx/leaf; C8 exception | Yes (692, C8) |
| (b) keyed output | Any time, up to r_key; above it a delay | No | No | No | k² × V_key of stock (26,542 per K = 2 leaf, 13% of its stock); +43 vB per member per version | Yes: an output type he never proposes (no placement change) |
| (c) fee ladder | Up to the top rate | No | No | Griefing burn of the stock | × n_r signatures under the leaf, every channel update included | Yes (1143/21:21's scope) |
| (d) coin for all | Yes | No | No | No | Excludes coinless members | Contradicts 1242/1:19 |
| (e) baseline | Delay, unbounded (his answer: deterrence) | No | **Yes without (g)**: payout against first transaction or step after a late version | Without (g), the excess of step-held credit | None | No |
| (g) nSequence W below the version | — (W later per level for a coinless member) | No | Removes those races | Window duty above coverage (first transaction, steps) | C8 exception; no funding | Detail of payout shape; C8 |
| (f2) higher fee per version | Up to the newest version's rate | No | No | No | Extra fee from the stock per update | No (1143/13:13) |
| (f6) burn of the kickoff output | No (punishes only) | — | No | **Yes: burns members' channels** | 1 tx/leaf | Analogue of his stock burn, on members' money |

---

## 5. Recommendation, ranked

1. **Build target, real 1.0:** (e) + (b) + (g) + (f2), with (d) as the display and C-5 kept.
   - **Rules.** No payout on the timed leaf's kickoff output. Every version carries one keyed output per member, to the member's `payout_script` key, sized at the term `key_bump_rate` (proposed default 10 sat/vB, pin-proof sizing; the owner sets it, section 10). Each newer version carries a strictly higher pre-signed fee from the stock. A member refuses a version that breaks either rule (RP-12). Under the timed leaf, every end-date payout whose output a pre-signed transaction other than a channel's or a poison also spends (each sub-factory output, spent by its first transaction; each stock, spent by the next step) carries nSequence W (g); a member above coverage confirms its first transaction and each of its steps within W − 1 − M with its coin. **Coverage by-E** (the stall frontier counts 0) until the owner answers F-2, with the by-E guarantee and the worst-case wait shown. I1 + I2 replace #215's invariant once sales arrive, in 1.0's receiving-room phase (F-1).
   - **What it does not give.** With coverage by-E and no floor, a coinless member's coverage is 0: it keeps its creation balance (a delay in a spike, never a loss: its starting balance is within the loss-frontier minimum, 2.2) but cannot buy room without C-5's coin. Coinless sales need either F-2 (the owner's question B) or the floor (item 2).
   - **Why first.** It adds no way to lose money; it puts no payout where the designer puts none; it turns the M2 freeze into a delay that happens only above a stated rate. Its departures: the keyed outputs, an output type the designer never proposes, and (g)'s relative lock on the payouts below the version, which every option needs anyway.
2. **Owner option on top: (a′), nSequence d_max + W.** It bounds the remaining delay at any fee rate, at almost no coverage cost (section 3 (a)), and it makes coinless sales possible without F-2: the stall frontier becomes a loss frontier at the creation split. Given (g), its only added departure is from 1242/1:692's `L & CLTV` sentence; its shape, an end-date transaction any client can confirm ordered after the Decker-Wattenhofer delays, follows his own stall answer (1143/16:274-291; 1143/21:9). **Recommended if the owner accepts that deviation**, with the four rules of INVERSION-PLACEMENT 5.4 at `777d75c6`:
   - coverage over every version;
   - member deadlines with windows of at least W − 1 − M (the version, the first transaction, each step), M at least the reorg depth, and a coin sized to them;
   - `host_force_by` with d_max (1143/21:9);
   - the poison unchanged.
   - **This is #222's recommendation at `777d75c6`, transaction for transaction.** Only the gating differs.
   - **revpayb's view** is that (a′) + (b) is the safer first choice, since (g) already brings a C8 exception and (a′) removes the dependence on F-2. This note keeps the gating because (a′) is the one option that puts a payout where the designer's :692 puts none, and the owner should accept that knowingly; the owner sees both orders in section 10.
3. **(a), the absolute E_f:** weaker than (a′) after a late kickoff. Its one advantage, keeping C8's nSequence 1, is gone now that (g) needs a C8 exception anyway. Not recommended.
4. **(d) as a requirement for all members:** rejected.
5. **(c):** rejected (signing explosion, griefing).
6. **(f6):** rejected (burns members' money).
7. **(a0):** rejected as unsafe.

**Fail closed until the owner decides** (`KICKOFF-PAYOUT.md`:143, read in full: no payout on an output "whose split a later state can change"). By F-1 that includes the upper payouts once a sale exists. So until the owner accepts I1 + I2, **no K ≥ 2 sale is signed and no payout stands on a timed leaf's kickoff output**; until the owner answers F-2, coverage is by-E; until the owner accepts (a′), no floor.

**For 02 (fixed K > 1 leaf, before 03):** C-16 (a), a payout at E on the leaf kickoff's output, meets I2 (i). Its race is one block, covered by 02's deadline (INVERSION-PLACEMENT 4). 02's end-date payouts keep nSequence 1: (g) applies only under a timed leaf, and #222 agrees. Under I1 + I2 it is no longer blocked, but it MUST NOT be carried into a timed leaf (D-realpayout-3).

---

## 6. Claims checked against the study

### 6.1 What #222 changed since draft 1 of this note

**`dc75c1f9`** (fixes after revinva and revinvb). In substance this is the fix round draft 1 read before it was pushed:
- The floor at E is marked unsafe.
- (a′) with nSequence step × states is recommended; (a″) and (a‴) are compared.
- (d), the member-keyed output, is added and recommended with (a′).
- Four rules, tests RIP-1 to RIP-3, and D-inversiondeep-5 rewritten.

**`e5138b99`** (round 2: revinva R2-M1, R2-L1, R2-N1; revinvb H2, N2, L3):
- **The stock payout lock.** Under a timed leaf every stock payout (S₀ and each S_k) carries nSequence W, so each chain step has W − 1 blocks after its parent confirms. Without it, room bought through steps is a fee race after a late version. This is (g) here.
- **The floor's nSequence is now d_max + W,** with W ≥ one step a term (≤ 65,535). It is 576 by default, the same number as before.
- **Rule 2's windows are stated:** d_max + W − d_v − M for the version, W − 1 − M for each step. M is at least the reorg depth. C-5's coin is sized for the windows at its stated rate, and a longer spike costs the excess.
- **(a‴)** now includes the chain depth and is rejected for its early exit of up to about three days.
- **D-inversiondeep-5's MUST** covers the stock payouts too.
- **The last version's nSequence 0** is recorded as a pin; +1 is proposed for 03.
- **Test RIP-4** for the stock lock.
- **The floor's guarantee** reads "less fees bumped from the member's own output up to its value".

**`777d75c6`** (round 3: revinva R3-M1, R3-L1, R3-N1; revinvb ACKed `e5138b99`):
- **The lock is stated by the child.** Under a timed leaf every end-date payout on an output also spent by a pre-signed non-channel transaction carries nSequence W: each sub-factory output (spent by its first transaction) as well as each stock. Channel outputs and the version's host stock keep 1. Test RIP-5.
- **The coinless bound** is d_max + W only while no version confirms; under a host-paced chain about d_max + (L_max + 3)·W (about 12 days by default). Test RIP-3b.
- **BIP 68's limit** applies to d_max + W.

**What this changes here.** (g) is added, required in every option, and now covers the sub-factory outputs too (2.2, 3 (g), 9 D-realpayout-8, 03 section 15). 2.2's "never a loss" is corrected. I2 and every "576" or "step × states" are restated as d_max + W. 02 section 14 and 03 section 15 are updated, and section 3 marks what #222 covers.

### 6.2 The table

A source marked `e5138b99` is where the claim was first read; each such claim is unchanged at `777d75c6` unless its row says otherwise.

| # | Claim | Source | This note |
|---|---|---|---|
| 1 | The designer puts no inverted payout on a kickoff output whose child is a state | IP 3.1 (both heads); revkicka/b M1; coinlesscheck §6; 1242/1:692, 1143/26:11 | **Agrees, as an inference** [I]: :692 speaks of `L & CLTV`; the inverted reading comes through 1143/26:11 (1.1; revpayb M2) |
| 2 | 1242/1:351 governs the funding and fixed levels, so today's tree payouts are his | IP 3.2, D-inversiondeep-2; revinva/b agree | **Agrees**. revkicka/b M1 differ (written before #222) |
| 3 | A creation-time floor at E "cannot hurt anyone" / "does no harm" under the coverage invariant | IP `71a31eda` 5.4, D-4 | **Differs** (revinva M1, revinvb H1; withdrawn in the fix round): it races the relative lock (a0) |
| 4 | The hazard on a kickoff output is the race with the child's relative lock, not irrevocability alone | IP `e5138b99` 5.2; revinvb H1, M1; coinlesscheck §2 (#508's reason) | **Agrees** |
| 5 | Creation-time payouts above replaceable states (funding, upper outputs) are inherent to the inversion | IP `e5138b99` D-5; revinvb M1; 1242/2:244-249, :315-326 | **Agrees**; F-1 draws the consequence for #215's invariant |
| 6 | #215's payout invariant: sign a payout only if it pays each member at least what any later state pays at E | `exit.md` 3.1 and C8 at `8926cab6`; revkicka R2-M1 and R3 (direction) | **Differs for the real 1.0**: it refuses every K ≥ 2 sale (F-1). Right for 1.0.0 only (a milestone-only rule) |
| 7 | "The same holds for the existing tree payouts on upper kickoff outputs once 1.1.0 [now: sales] changes any state under them" | `KICKOFF-PAYOUT.md`:141; revkicka M2 | **Agrees**, and adds: so every sale is blocked, not only C-16 |
| 8 | K ≥ 2 sales are a BLOCKER for 1.0's receiving-room phase until C-16 is fixed | 02 status and C-16 as edited by #215 | **Differs in scope**: the block comes from the invariant, which also blocks the upper payouts. With I1 + I2, 02's fixed-leaf C-16 (a) is safe |
| 9 | Without C-16's payout the leaf-kickoff frontier pays 0, so every coverage is 0 | 02:242 | **Agrees by default** (by-E, fail closed). Whether the frontier may instead count as a delay is put to the owner (F-2, question B); not adopted here |
| 10 | Below the kickoff a stall is a delay, not a loss | IP 5.3; coinlesscheck §2 (#508); 03:84; 02 C-1; this note's draft 1 | **Agrees only with (g)**. Without the stock payout lock, step-held credit races the stock payout after a late version (IP `e5138b99`; revinva R2-M1, revinvb H2). Draft 1 of this note was wrong here |
| 11 | The absolute floor E_f (a″) "gaps if the kickoff confirms after E" | IP `e5138b99` 5.4 | **Agrees, narrowed**: the gap reaches only a member who already missed the kickoff deadline set by the upper payouts |
| 12 | Under (a′) every version can mature at least W before the floor | IP `e5138b99` 5.4 | **Agrees**: (d_max + W) − d_max = W (144 by default) |
| 13 | Under (a′) "a coinless member is still paid, a few days after E at worst" | IP `e5138b99` 0 | **Differed** at `e5138b99`; at `777d75c6` IP states the bound from the kickoff, both ways (row 35) |
| 14 | The keyed output needs no deviation and helps before E | IP `e5138b99` (d); coinlesscheck F1 (a); revinvb M2; revinva L2 | **Agrees on placement only.** It adds an output type the designer never proposes (revpayb M2), a [DEVIATION] (D-realpayout-4). Adds: pin-proof sizing; the `payout_script` key; poison exception; refusal checks (RP-12) |
| 15 | The keyed output costs 43 vB per member per version | IP `e5138b99` (d) | **Agrees** |
| 16 | A member-keyed reserve is inferior to the payout | revkicka §4, revkickb §4 (for the first milestone's fixed K = 1 leaf) | **Agrees there; differs here**: in a timed leaf the payout at E is unsafe, so the comparison turns |
| 17 | The fee ladder is the second-safest option | coinlesscheck F1 (b) | **Differs**: × n_r signing including every channel update, and a griefing burn; 1143/21:21's incentive argument is for asymmetric commitments |
| 18 | The fee ladder is a mitigation that multiplies signing | IP (c) (both heads) | **Agrees** |
| 19 | A reserve coin above coverage is the designer's "unlimited deposit insurance" | 02 C-5; 1242/1:263-266; 1242/2:327-337 | **Agrees** |
| 20 | The host's deadline must include the **maximum** delay | IP `e5138b99` rule 3; revinva L1; 1143/21:9 | **Agrees** |
| 21 | A member above the floor needs window deadlines (version: d_max + W − d_v − M; each step: W − 1 − M; M ≥ reorg depth; coin sized to them) | IP `e5138b99` rule 2; revinva M1, R2-L1; revinvb H1 (ii), N2 | **Agrees**. Draft 1 said none was needed under the build target; with (g), a member above coverage has the step windows in every option |
| 22 | The designer never treats a host that confirms the kickoff and stops | coinlesscheck §6, F4 | **Partly; differs on the source.** He treats a host that withholds the newest state from a coinless client (1143/13:19-21, answered at :40) and answers a stall with the burn (1143/16:276-286), by deterrence: the stall must gain the host nothing. coinlesscheck §6 itself calls that "His remedy". What he does not treat is a griefing stall that gains the host nothing, or a coinless member's need for money during it (revpaya M1, revpayb M2; D-realpayout-9) |
| 23 | 1143/13:25 suggests state transactions without P2A | 1143/13:25; 03 section 4 is silent | **Unclear**: with keyed outputs the host still needs the P2A to bump; kept, with the pin priced into V_key (D-realpayout-6) |
| 24 | Re-signing a payout does not revoke it | revkicka M2, revkickb M2 | **Agrees** |
| 25 | 03 has no row for the leaf kickoff's output | IP 5.1 | **Agrees**; 03 section 15 adds it |
| 26 | Every output under a replaced version is poisoned | 03 TLV-3 | **Agrees, with an exception** for member-keyed outputs (nothing to poison) |
| 27 | Under a timed leaf, a stock payout at E and the step spending it race when the version confirms after E; fix: nSequence W on stock payouts | IP `e5138b99` 5.4; revinva R2-M1; revinvb H2 | **Agrees**; adopted as (g), and required without the floor too. Generalised in row 34 |
| 28 | The longer member deadline E − d_newest − (L_m + 1)·A − M is safe but forces an early exit | IP `e5138b99` (a‴) | **Agrees**; rejected here too |
| 29 | 03's last version has nSequence 0, a pin C8 forbids; use + 1 | IP `e5138b99` 5.5; revinvb L3; revinva R2.1 | **Agrees**; it also protects the child slot that (b)'s keyed bump needs (2.1) |
| 30 | The floor's margin is a term W (≥ one step; BIP 68 limits d_max + W ≤ 65,535, revinva R3-N1); a longer W widens windows and delays the coinless floor | IP `e5138b99`; revinva R2-L1 | **Agrees** |
| 31 | The floor's protection is the creation split "less fees bumped from the member's own output up to its value" | IP `e5138b99`; revinva R2-N1 | **Agrees** |
| 32 | 02's fixed leaf keeps nSequence 1 on stock payouts | IP `e5138b99` 5.4 | **Agrees** (02 section 14) |
| 33 | Option (b), no payout: the frontier is counted 0, so every credit needs a reserve coin | IP `e5138b99` (b); IP `777d75c6` 5.4 fallback | **Agrees by default**; the loss-only reading is put to the owner (F-2) |
| 34 | The lock W is stated by the child: every end-date payout under a timed leaf whose output a pre-signed non-channel transaction also spends (each sub-factory output, each stock, any intermediate output); channel outputs and the version's host stock keep 1 | IP `777d75c6` 5.4, D-5; revinva R3-M1 | **Agrees**; (g) generalised the same way; RP-10 |
| 35 | A coinless member is paid at most d_max + W after the kickoff while no version confirms, and at most about d_max + (L_max + 3)·W under a host-paced chain (about 12 days by default) | IP `777d75c6` 0, 5.4, D-4; revinva R3-L1 | **Agrees**; (a′) P1 and RP-7b |
| 36 | The burn of the stock answers a host that stops bumping the newest state | 1143/16:276-286; revpaya M1, revpayb M2 | **Agrees, for 2024-10-02; superseded**: his 1242/1 (2024-11-04) has no burn and gives the stock an end-date split instead (`docs/KNOWLEDGE-BASE.md` 10.1). Draft 3 filed it under old states. Its analogue on the kickoff output is (f6), rejected |
| 37 | A destitute client can let a competitor LSP bump and punish | 1143/27:5; revpayb M2 | **Agrees** it is his; written for an outgoing HTLC, not a stall (1.2). A hedged aside; the later Bitcoin Optech deep dive (2024-10-31) says a client cannot trustlessly pay anyone else for its exit (`docs/KNOWLEDGE-BASE.md` 10.3) |
| 38 | (a′) follows the designer's stall pattern (end-date transaction ordered after the delays) and departs only from :692's sentence; (b) adds an output type he never proposes | revpayb M2; 1143/16:274-291, 1143/21:9 | **Agrees** (1.0, 3 (a′), 3 (b), D-realpayout-3, -4) |
| 39 | 03's sub-factory first transaction is 03's own layer; the designer puts channels and stock on the leaf state | revpayb L2; 1242/1:716-732, 1143/16:46-61 | **Agrees**; recorded as D-realpayout-10 for 03's review |

---

## 7. Changes to 02 and 03 (PROPOSED, in those files)

Both are appended as a new last section of each file, marked PROPOSED, so that they do not edit text that the open PRs #215 and #222 also change:
- **`02-liquidity-sales.md` section 14:**
  - F-1, the payout invariant replaced by I1 + I2 once sales arrive (1.0's receiving-room phase);
  - F-2 as an owner question: coverage stays by-E (fail closed) unless the owner switches on the loss-only reading, which RP-11 pins;
  - C-16 (a) safe for the fixed leaf under I1 + I2, and never carried into a timed leaf;
  - the full fail-closed position (no K ≥ 2 sale until I1 + I2 is accepted).
- **`03-timed-levels.md` section 15:**
  - the leaf kickoff's output row (no payout by default; (a′) only as an owner option);
  - a request for a row for the sub-factory's first transaction (nSequence 1), and the flattening option (D-realpayout-10);
  - the keyed outputs (to the `payout_script` key; the incremental relay fee as a term), the rising fee, the lock W below the version (g: sub-factory outputs and stocks), and the TLV-3 exception;
  - coverage and deadlines;
  - paths TL-13 to TL-15;
  - the tests;
  - TLV-9.

---

## 8. Tests to write first

Each fails until its rule exists, and asserts amounts, txids and who can spend. Regtest tests need GZ_BITCOIN_BIN, and fee spikes use `-blockmintxfee` as in #215's RD2-15a. Amounts are 02's K = 2 example. The test ids RP-1 to RP-10 were free on main and on every open branch when taken; RP-11 and RP-12 were checked the same way in draft 4.

- **RP-1 (unit, I2).** A proposal with a payout on a kickoff output whose child is a timed version is refused: with nSequence 1 (a0), and with nSequence d_max + W − 1 (575). With d_max + W (576) it is refused unless the owner option is on in the terms, and accepted when it is on. Nothing is signed on refusal.
- **RP-2 (unit, F-1).** The vectors of 02 6.3 with sale 2:
  - #215's invariant refuses the payout of the output into the leaf kickoff (B: 200,381 against 221,733);
  - I1 + I2 accept it, with B's coverage 174,616 and sale 2 capped at 74,616 without a reserve coin (02's figures).
- **RP-3 (regtest, (b)).** K = 2 timed leaf; the host confirms the leaf kickoff and stops; spike at 10 sat/vB; A has no wallet coin (`listunspent` empty).
  - A's package (the newest version plus a child from A's keyed output) confirms.
  - Assert the version's txid, A's keyed output fully spent to its child, the payouts of the newest version at E paying the version's split exactly, and the host receiving 0 from the leaf.
  - **Restore variant (revpaya L3).** A's wallet is restored from its seed alone (no factory state, no backup) and spends its keyed output: the keyed output pays A's `payout_script` key, not a factory or channel key. Assert the child confirms and pays A's restored wallet.
- **RP-4 (regtest, (b) pinned).** As RP-3, but the host first attaches a 1,000-vB child to the P2A at just below 10 sat/vB.
  - A's child sized as in section 3 (b) evicts it and confirms.
  - Assert A's child fee, A's final amounts, and that the host's pin is not mined.
- **RP-5 (regtest, delay not loss).** As RP-3, at 50 sat/vB with V_key sized for 10.
  - A cannot confirm. Assert that no transaction other than a version can spend the kickoff output (scan every held record).
  - Lower the spike; the newest version confirms; assert A's exact split, as if no spike had happened.
- **RP-6 (regtest and unit, (a′), if adopted; split after revpaya L4, revpayb L5).** The host confirms the kickoff at E − 100.
  - **(i) regtest.** A holds a coin and is credited above the floor in version 1 (nSequence 288): 274,616, AC6 case 3.
    - The floor is refused by `testmempoolaccept` as non-BIP68-final until h_k + d_max + W.
    - Run 1: A confirms version 1 within its window, and A is paid by version 1's outputs exactly (274,616 at E).
    - Run 2: A misses its window. The floor confirms and pays A exactly 200,255, so A loses exactly the excess, 74,361, the protection's stated limit; B (the sockpuppet) is paid 200,255.
  - **(ii) unit.** Once A's remaining window is shorter than M, A's wallet refuses a new sale that would lift A above the floor's 200,255 without a reserve coin; nothing is signed.
- **RP-7 (regtest, (a′)).** A coinless member in version 0, the spike above r_key: the floor confirms at max(E, h_k + d_max + W) with the member's own-output child, paying 200,255 each.
- **RP-7b (regtest, host-paced chain; #222's RIP-3b).** A coinless member C in a sub-factory with a chain of L_max steps; the host confirms the version at h_k + d_max + W − 1, then the first transaction and each step at the last block of its window. Assert each locked payout is non-BIP68-final until h(O) + W, and that C is paid its exact share no later than h_k + d_max + (L_max + 3)·W.
- **RP-8 (unit, TLV-3 exception).** At an update, no poison is built for a keyed output of the replaced version. A proposal that includes one is refused.
- **RP-9 (regtest, (g), no floor).** The same case as #222's RIP-4, run under the build target, so (g) is shown to stand without (a′).
  - Setup: K = 2, B the host's sockpuppet, version 0 current. A bought room through P₁ and holds a coin. The host confirms the kickoff at E − 100, so version 0 confirms after E.
  - Assert that S₀'s payout is non-BIP68-final until h(S₀) + W, that A's P₁ confirms within its window (exact txid), and that A's balance is paid exactly by P₁'s channel and payouts.
  - Unit part: a stock payout under a timed leaf with nSequence 1, or W − 1, is refused.
- **RP-10 (regtest, (g) at the sub-factory level, no floor; #222's RIP-5).** As RP-9, version 0 confirming after E at height h.
  - Assert that the sub-factory output's payout at E is non-BIP68-final until h + W; A confirms the first transaction and then P₁ within their windows (exact txids); A is paid its full balance and B only its share.
  - A variant with that payout signed at nSequence 1 must fail: B's payout confirms first and A receives only its creation split.
  - Unit part: a sub-factory output's payout under a timed leaf with nSequence 1, or W − 1, is refused; a channel output's payout keeps nSequence 1.

- **RP-11 (unit, F-2's classification; revpaya M2, revpayb M1).** 02 6.3's K = 2 example carried into a timed leaf under the build target (no floor, (g) locks, keyed outputs), after sale 1, with B proposing sale 2. Frontier figures as 02 6.3: 200,381 (output into the kickoff); the kickoff frontier; 199,871 (leaf transaction); P₁ A 224,616, B 174,616.
  - **(i) Default, by-E (fail closed).** The kickoff frontier counts 0. Coverage A = B = 0; the wallet shows the by-E guarantee 0 and the worst-case wait. Sale 2 of any size (1 sat included) by a coinless B is refused and nothing is signed.
  - **(ii) Loss-only, only with the owner's term switched on.** The kickoff frontier is classified delay-only. Coverage A = 199,871 and B = 174,616 exactly; the by-E guarantee is reported apart, 0, with the worst-case wait. Sale 2 of 74,616 (lifting B's capacity to its coverage, 02 6.3 rule 1) is accepted without a coin; 74,617, and 02's 100,000, are refused and nothing is signed.
  - **(iii) Any other spender makes it a loss again.** With the term on, the frontier falls back to by-E counting (0, so coverage A = B = 0, and sale 2 by a coinless B refused, nothing signed) whenever the held records contain any of:
    - a payout on the kickoff output at nSequence 1;
    - a payout on it with nSequence d_max + W − 1 (575);
    - a host-alone path on that output;
    - an end-date payout below the version on S₀ or a sub-factory output at nSequence 1 or W − 1.

    Falling back to 0 is stricter than "what the spender pays": a race's winner is not known in advance. A floor at exactly d_max + W makes the frontier a loss frontier at 200,255 each, so coverage is A 199,871, B 174,616 with or without the term (the lower frontiers bind), and sale 2 of 74,616 is accepted without a coin: the floor removes the question.
  - **Mutants that must fail it:** the default set to loss-only (fails (i)); the stall frontier counted as 0 under the term (fails (ii)); the host-path check removed, and the lock check relaxed from ≥ W to ≥ 1 (each fails (iii)).
- **RP-12 (unit, the build target's version checks; revpayb M3).** 02's K = 2 leaf, `key_bump_rate` 10 sat/vB, incremental relay 0.1 sat/vB. At an update the host proposes a new version. Each of these is refused, with nothing signed:
  - one member's keyed output missing;
  - a keyed output of 13,270 sat, 1 sat short;
  - a keyed output paying the host's key, or the factory key, instead of the member's `payout_script` key;
  - a version fee equal to, or lower than, the version it replaces.

  The well-formed version (each keyed output exactly 13,271, fee strictly higher) is accepted and signed. **Mutants that must fail it:** the presence check dropped; `<` changed to `<=` on the fee comparison; the key check removed; the amount check off by one.
---

## 9. Decisions, tagged

- **D-realpayout-1** `[CRITICAL] #215's payout invariant refuses every K ≥ 2 sale — #215 (exit.md 3.1, C8 at 8926cab6): sign a payout only if it pays each member at least what any later state pays it at E; designer: creation-time payouts above replaceable states pay a fixed "limited coverage", and a member above it uses its own coin (1242/2:244-249, :315-337) — options: (a) keep the invariant (no K ≥ 2 sale can ever be signed, since the funding and upper payouts fail it: B 200,381 against 221,733 in 02 6.3); (b) replace it, once sales arrive (1.0's receiving-room phase), by I1 coverage (02 6.3, C-5, by-E unless the owner adopts F-2, every version and poison in 03) plus I2 ordering (no payout valid less than W blocks after the pre-signed transaction it competes with, wherever that can be forced past E: nSequence d_max + W on the floor, W under a timed leaf on every end-date payout whose output a pre-signed transaction other than a channel's or a poison also spends; = D-inversiondeep-5 at 777d75c6 in substance); (c) drop all upper payouts when sales exist (abandons the inversion) — choice: (b); until the owner accepts it, fail closed: no K ≥ 2 sale is signed (KICKOFF-PAYOUT.md:143 read in full); keep #215's invariant for the first milestone only, where it equals I1 + I2 ([MILESTONE-ONLY]: replaced by I1 + I2 in the real 1.0) — revisit if a sale design is found that keeps every creation-time payout above every later state.`
- **D-realpayout-2** `[OPTIONS] What coverage counts (F-2) — 02 6.3:242 and #222 at 777d75c6 (5.4 fallback) count a frontier that pays nothing by E as 0 — options: (a) by-E only (today): without a floor, coverage 0 and every sale needs C-5's coin; (b) loss-only, with the by-E guarantee and worst-case wait shown apart: no coin needed below the loss frontiers (B 174,616, sale 2 up to 74,616 in 02 6.3), safe only while the classification is right; (c) eventual payment only (hides the delay); (d) adopt the floor (a′), so the frontier becomes a loss frontier and the question disappears — choice: (a), fail closed, until the owner answers section 10 question B; (b) only as an owner-set term, only with (g), and only behind RP-11's classification (any other spender of the output, a host-alone path or an unlocked payout below the version makes the frontier count 0 again). Draft 3 adopted (b) by default, which loosened the coverage rule (revpaya M2, revpayb M1) — revisit when the owner answers, or if any path is found that lets a party other than the members take value at a frontier counted as delay-only.`
- **D-realpayout-3** `[DEVIATION] The leaf kickoff's output above the timed leaf (real 1.0) — designer: no payout on a kickoff output (1242/1:692 for the `L & CLTV` branch; for the inverted payout our inference, through 1143/26:11); remedies: the poison (1242/1:236-240), a higher fee per newer state (1143/13:13), pressure from above (1242/1:703-704), a reserve coin above coverage (1242/2:327-337) — options: (a0) payout at E (unsafe: races the relative lock, revinvb H1); (a) floor at E + d_max + margin, nSequence 1; (a′) floor with lock time E and nSequence d_max + W (#222 at e5138b99 and 777d75c6), whose shape follows his own stall answer (an end-date transaction ordered after the delays, 1143/16:274-291, 1143/21:9) and departs only from :692's sentence; (b) member-keyed output per version; (c) fee ladder; (d) reserve coin for all; (e) baseline, his deterrence (1143/13:40, 1143/16:276-286); (f1) floor with a relative lock only; (f6) a burn of the kickoff output (burns members' channels) — choice: build (e) + (b) + (g) + (f2) by default; (a′) added only if the owner accepts the deviation from 692, under INVERSION-PLACEMENT 5.4's four rules (777d75c6); until then, failing closed under KICKOFF-PAYOUT.md:143 read in full, no K ≥ 2 sale until I1 + I2 is accepted, and no payout on that output; coverage by-E until F-2 is answered. 02's fixed-leaf C-16 (a) at E is kept under I1 + I2 and MUST NOT be carried into a timed leaf. #222 at 777d75c6 covers every transaction of this choice ((a′), its (d) = (b), its lock by the child = (g)); it differs only in gating: it recommends (a′) with (b) together, this note builds without (a′) until the owner accepts it; revpayb would put (a′) + (b) first, and the owner sees both — revisit if signet shows stalls above key_bump_rate, or if RP-1 to RP-12 fail.`
- **D-realpayout-4** `[DEVIATION] Member-keyed bump outputs on every leaf version — designer: his leaf state has channels and sub-factories only (1242/1:711-735); he never proposes a member-keyed output on a state transaction, and his stall answers are deterrence and staggered end-date transactions (1143/13:40, 1143/16:274-291); his poison uses the same unilateral-output pattern, "each client has unilateral control of an output, any client can trivially CPFP" (1242/1:238) — options: none; a keyed output per member, to the member's payout_script key from its seed (not a factory key, as 03 TLV-4 decides for the poison), sized at a term key_bump_rate, host-funded from the stock; the same funded from the member's balance — choice: per member, from the stock, sized pin-proof at key_bump_rate (default 10 sat/vB: 13,271 sat per member for 02's K = 2 leaf, 15,399 for a wide leaf of 4), shown in the host's terms; per leaf k²·V_key (26,542, 13% of 02's 200,000 stock; 61,596 for a wide leaf), the cost to the host of one uncooperative member; the rate is the owner's to set (section 10, question C), since it is a fee rate other than 0.1 sat/vB; a member refuses a version without a well-formed keyed output or with a fee not above its predecessor's (RP-12); the member's own balance is 0 at onboarding, so it cannot fund version 0 — revisit with signet fee data, or if package relay ever lets a member bump through a grandchild.`
- **D-realpayout-5** `[OPTIONS] The fee ladder — coinlesscheck F1 (b) ranks it second; designer: multi-rate copies only for asymmetric Poon-Dryja commitments (1143/21:21), one higher rate per newer state (1143/13:13) — options: ladder each version at n_r rates; one higher rate per newer version; none — choice: one higher rate per newer version (f2); the ladder multiplies every signature under the leaf by n_r, every channel update included, and lets any holder burn shared funds to fees — revisit never for state transactions.`
- **D-realpayout-6** `[UNCLEAR] P2A on the leaf versions — designer: "we need to have state transactions without P2A outputs if we are worried about such an attack" (1143/13:25); 03 section 4 silent — options: keep the P2A; drop it and give the host a keyed output too — choice: keep it: the host must be able to bump the newest version, and a host-keyed output would let it bump an old one just the same; the pin it allows is priced into V_key (D-realpayout-4) and the poison answers old versions (03 TLV-3) — revisit if 03's own review asks for P2A-free versions.`
- **D-realpayout-7** `[UNCLEAR] The floor's window duty under (a′) — a member above the floor must confirm the newest version, M deep, within d_max + W − d_v − M blocks (576 − d_v − M by default), and with (g) its first transaction and each of its steps within W − 1 − M in every option; its tower holds no coins (watchtower.md 10) — options: accept as 03 TL-6's class; forbid credit above the floor under (a′) — choice: accept, with W a term (#222 e5138b99), since 03 section 7 already requires a member above coverage to be online once per step with a coin, and I1 already caps coinless credit — revisit if the owner keeps desktop-first (Q16 (a)) for members above coverage.`
- **D-realpayout-8** `[DEVIATION] A relative lock W on every end-date payout under a timed leaf whose output a pre-signed transaction other than a channel's or a poison also spends — designer: payouts below a state are plain nLockTime transactions (1143/26:11, :14); our C8: payouts carry nSequence 1; #222 e5138b99 and 777d75c6 (revinva R2-M1, R3-M1, revinvb H2): when a version confirms after E, a stock payout and the step spending it, and a sub-factory output's payout and the first transaction spending it, race in the same block, which a sockpuppet can win — options: nSequence W stated by the child (each sub-factory output, each stock, any intermediate output; channel outputs and the version's host stock keep 1; W ≥ one step, a term); nSequence W on stock payouts only (leaves the sub-factory race); a longer member deadline E − d_newest − (L_m + 1)·A − M (early exit of up to about three days); accept the race — choice: nSequence W, required for a timed leaf in every option, floor or not; 02's fixed leaf keeps nSequence 1 — the sub-factory half exists only because of 03's first-transaction layer (D-realpayout-10) — revisit if pinval P2 finds that a locked stock payout can pin its step, or if 03 flattens the layer.`
- **D-realpayout-9** `[UNCLEAR] The designer's answer to a withheld newest state — designer: deterrence; the stall must gain the host nothing (1143/13:19-21 answered at :40, "incentive for the LSP to always assist in confirming the latest version"; the burn as stall retaliation, 1143/16:276-286, superseded: his 1242/1 of 2024-11-04 has no burn and gives the stock an end-date split instead, :615, :799-850); a client's own coin for larger balances (1242/2:327-337); a competitor LSP for a destitute client (1143/27:5) — options: record deterrence as the baseline, kept by C-1 and the payouts at E, and treat (b) and (a′) as our additions for a griefing stall and a coinless member's need for money; read the baseline as "no answer" (draft 3) — choice: the former (revpaya M1, revpayb M2); row 22 becomes "Partly"; (f6), the burn's analogue on the kickoff output, is rejected because it would burn members' channels — revisit if the designer writes on griefing stalls at a kickoff output.`
- **D-realpayout-10** `[UNCLEAR] 03's sub-factory first transaction — designer: the leaf state's outputs are the channels and the stock directly (1242/1:716-732; 1143/16:46-61); 03:21 says "as 1242/1 draws it", but 03:72 has a first transaction creating the channels and S₀, and 03's section 4 has no row of its own for it — options: keep the layer (it needs (g) on each sub-factory output and adds one W to the host-paced bound, d_max + (L_max + 3)·W); flatten (channels and S₀ directly on the version: no sub-factory lock, bound d_max + (L_max + 2)·W, a larger version, keyed output and poison set) — choice: record it for 03's review to decide; keep (g) on the sub-factory outputs while the layer exists; ask 03's editor for a row for the first transaction, with nSequence 1 (revpaya N3, revpayb L2) — revisit at 03's next draft.`

---

## 10. The owner's question

**A. For the real 1.0's timed leaf, how should a member with no on-chain coin get its money when the host publishes the leaf kickoff and stops?**

The designer's own answer is deterrence: the stall must gain the host nothing (1143/13:40; his burn, 1143/16:276-286, superseded: his 1242/1 of 2024-11-04 has no burn and gives the stock an end-date split instead, :615, :799-850), which our design keeps. The options below add a way for a coinless member to get its money during a stall that gains the host nothing.

1. **Recommended default: the designer's construction plus a member-keyed bump output on every leaf version, a higher fee on each newer version, and a relative lock (W, default one day) on every end-date payout under the timed leaf whose output another pre-signed transaction (not a channel's or a poison) also spends (each sub-factory output, each stock).**
   - No payout on the kickoff output, as the designer has it. The keyed output is an output type he never proposes.
   - A coinless member can push the newest version itself up to a stated rate (question C). That costs the host about 13,300 sat of stock per member, locked for the factory's life and paid to members only if the leaf goes on chain.
   - Above that rate the money waits for fees to fall. Its settled balance is never lost up to the least it is paid over the loss frontiers (its starting balance always is); payments in flight are bounded as today (`spec/exit.md` P-1, `UNPROTECTED_MAX`), and it keeps no incoming payment in flight across a stall. A member above coverage keeps its excess by confirming its sub-factory's first transaction and its own steps, each within W − 1 blocks, with its coin. The wallet shows the possible wait.
   - **It depends on question B.** With coverage by-E (the default), a coinless member's coverage is 0, so it keeps its starting balance but cannot buy room without a coin. With the loss-only reading, it can buy room up to its coverage (B: 74,616 in 02's example).
2. **The same, plus a floor payout on the kickoff output, valid d_max + W blocks (576 by default) after the kickoff, or at E if later.** This is #222's recommendation at `777d75c6`, and a reviewer (revpayb) would rank it first.
   - It pays every member its creation split if nobody confirms any version in time, so the wait is bounded at any fee rate: d_max + W after the kickoff if no version confirms, and about d_max + (L_max + 3)·W (about 12 days by default) if the host confirms the version and paces the chain below it.
   - It makes question B unnecessary: a coinless member can buy room up to its coverage with coverage counted by-E.
   - It departs from the designer's sentence at 1242/1:692 (no end-date branch on a kickoff output), but its shape follows his own stall answer: an end-date transaction any client can confirm, ordered after the delays (1143/16:274-291; 1143/21:9). The nSequence-1 exception is already needed for option 1's lock.
   - A member credited above its creation split, which needs its own coin anyway, must confirm the newest version within W of it becoming valid.
3. **The designer's construction only:** deterrence, but an unbounded wait in a spike for a coinless member; without the lock below the version, a member's bought room can be lost in a fee race after a late version.

**B. Coverage: may a frontier that pays nothing by E, but that nothing else can spend, be left out of coverage (F-2)?** Only matters without the floor.
- **No (by-E; #222 and 02:242; the default until you answer):** every sale to a coinless member needs its own reserve coin.
- **Yes (loss-only):** no coin needed up to the loss frontiers, with the possible wait shown. Safe only while the wallet classifies the frontier right; test RP-11 pins that any other spender of the output makes it count 0 again.

**C. `key_bump_rate`, the rate a coinless member can bump at by itself (proposed 10 sat/vB).** It decides how much host stock the keyed outputs lock: per K = 2 leaf 26,542 sat, 13% of 02's 200,000 stock, and 61,596 for a wide leaf of 4 (pin-proof sizing; 8,740 and 25,992 without the pin). That stock cannot be sold as room. A higher rate costs proportionally more (about five times at 50 sat/vB).

**D. The value of W,** where a longer W gives members with coins wider windows and makes coinless members wait longer for the floor and for every locked payout below the version.

**E. May #215's payout invariant be replaced, for the real 1.0 only, by coverage (no credit above coverage without the member's own coin) plus ordering (no payout valid before the state it competes with can confirm)?** As written, it forbids every K ≥ 2 sale. Until you answer, no K ≥ 2 sale is signed.

---

## 11. Changes after review (revpaya, revpayb on `8d16d675`)

Both reviews NACKed draft 3 with no High. Draft 4 answers every finding:

| Finding | Change | Where |
|---|---|---|
| revpaya M1, revpayb M2 (1), N5: the baseline misstated the designer on a stall; the burn was filed under old states and cited at :251-266 | §0 rewritten: he treats a withheld newest state (1143/13:19-21, answered at :40) and answers a stall with the burn (1143/16:276-286), by deterrence; the gap is a griefing stall and a coinless member's need for money. 1.2 splits the poison row from a burn row (cited :276-286, as a stall deterrent) and adds the :19-40 row; new reading note 1.0 | §0, 1.0, 1.2; D-realpayout-9 |
| revpaya M1: row 22 "Agrees" | Row 22 → "Partly; differs on the source" | 6.2 row 22, new row 36 |
| revpaya M1: (e) P4 should cite his "no gain from a stall" | (e) P4 cites 1143/13:40 and 1143/16:276-286, kept by C-1 and the payouts at E | 3 (e) |
| revpaya M1: add (f6) | (f6), a burn of the kickoff output after d_max + W, evaluated and rejected (it burns members' channels) | §0, 3 (f6), 4, 5 item 6, D-realpayout-3 |
| revpaya M2, revpayb M1: F-2 loosens the coverage rule; not asked of the owner; no test | F-2 dropped from the default: coverage stays by-E (fail closed). Loss-only put to the owner as question B with both consequences; option 1 marked as depending on it; (a′) noted as removing the question | §0, 2.3 I1, 2.4, 5, 10 B; D-realpayout-2; 02 14.1, 14.2; 03 15.1, 15.3, 15.6 |
| revpaya M2, revpayb M1 (3): RP-11 | RP-11 (unit) with exact figures: by-E A = B = 0; loss-only A 199,871, B 174,616, sale 2 of 74,616 accepted, 74,617 refused; the frontier counts 0 again with any other spender (nSequence-1 or 575 payout, host path, unlocked payout below the version); mutants | 8; 02 14.4; 03 15.5 |
| revpayb M2 (2): 1143/27:5 missing | Row added to 1.2; claim row 37 | 1.2, 6.2 |
| revpayb M2 (3): 1.1 kickoff row [S] on :692 alone | Marked [S] for `L & CLTV`, [I] via 1143/26:11; row 1 marked [I] | 1.1, 6.2 row 1 |
| revpayb M2 (4), (5): (a′) follows his stall pattern; (b) adds an output type he never proposes | Stated in §0, 3 (a′), 3 (b), 4, 5 item 2, 10 A; D-realpayout-3 and -4 updated; revpayb's preferred order shown to the owner | as listed; row 38 |
| revpayb M3: no refusal tests for the version checks | RP-12 (unit): missing keyed output, 1 sat short, host or factory key, equal or lower fee refused with nothing signed; well-formed accepted at 13,271; mutants | 8; 5 item 1; 03 15.1, 15.5; D-realpayout-4 |
| revpaya L1, revpayb L1: "never a loss" unqualified; in-flight payments | "never a loss of settled balance within coverage; payments in flight as `exit.md` P-1 (`UNPROTECTED_MAX`)"; a member keeps no incoming payment in flight across a stall; the keyed output's remainder can fund a claim | §0, 2.2, 3 (b), 10 A; 03 15.1 row 1, TL-13 |
| revpaya L2: `key_bump_rate` and its stock share | Owner question C: 26,542 per K = 2 leaf (13% of the 200,000 stock), 61,596 for a wide leaf | §0, 4, 10 C; D-realpayout-4 |
| revpaya L3: the keyed output's key | The `payout_script` key from the seed, never a factory key (as 03 TLV-4); RP-3 restore variant | 3 (b), 8 RP-3; 03 15.1, 15.5 |
| revpaya L4, revpayb L5: RP-6 contradictory | Split into (i) regtest (credited 274,616, misses its window, paid exactly 200,255, loses exactly 74,361) and (ii) unit (refusal of new credit past the window) | 8 RP-6; 03 15.5 |
| revpaya L5: old-version bump also risks members above the poison split | Stated, bounded by I1 over every poison split | 3 (b) P4; 03 15.3 |
| revpayb L2: the sub-factory layer is 03's own | [UNCLEAR] D-realpayout-10 with the flattening option (bound d_max + (L_max + 2)·W); claim row 39 | 2.2, 3 (g), 9; 03 15.1 note |
| revpayb L3: fail-closed narrower than :143 | Full position: no K ≥ 2 sale and no payout on that output until I1 + I2 is accepted; coverage by-E until F-2 is answered | §0, 5, 10 E; D-realpayout-1, -3; 02 14.1; 03 15.1 note, 15.6 |
| revpayb L4: (b)'s abuse cost | k²·V_key per leaf for one uncooperative member (26,542 / 61,596) | 3 (b) P4; D-realpayout-4 |
| revpaya N1, revpayb L6: stale heads | Heads read → `777d75c6`; section 3 table and (a′) headers name both heads; 6.2 note; D-realpayout-3; 03 15.1 floor row | header, 3, 6.2, 9; 03 15.1 |
| revpaya N2: TL-13 contradicts (g) | TL-13's end state: channel and host-stock payouts at once; each locked payout waits W | 03 15.4 |
| revpaya N3: no row for the first transaction | 03's editor asked for a row with nSequence 1 | 2.2, 3 (g); 03 15.1 note |
| revpaya N4: the child slot | Applies only while the kickoff is unconfirmed | 2.1; 03 15 intro |
| revpayb N1: "or a poison" | Added wherever the rule is stated; the host stock's exemption explained by the poison | §0, 2.2, 2.3, 3 (g), 5, 10; D-realpayout-1, -8; 02 14.1; 03 15.1, 15.6 |
| revpayb N2: D-8 before D-7 | Reordered | 9 |
| revpayb N3: inc hard-coded | `inc` a term variable in 03's formula, with the +99 at 1 sat/vB | 03 15.1 |
| revpayb N4: F-1's C8 step | Marked [I] | 2.3 |
| revpaya decision ([UNCLEAR] deterrence as baseline) | Recorded as D-realpayout-9 | 9 |
| revpayb decisions ([OPTIONS] coverage reading; [UNCLEAR] sub-factory layer) | D-realpayout-2 (rewritten), D-realpayout-10 | 9 |

New ids taken: RP-11, RP-12, D-realpayout-9, D-realpayout-10, each checked free on main and on every open branch.
