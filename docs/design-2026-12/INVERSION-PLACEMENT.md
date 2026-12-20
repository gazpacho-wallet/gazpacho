# Where the end-date payouts belong: the designer's words, today's build, and the real 1.0

Research note, 2026-12-10. Docs only, FAST lane. **Nothing here changes a rule, an amount or a check.** It settles a disagreement between our own reviews about how to read the designer, and says what follows for today's build and for the real 1.0.

**The disagreement.**
- Review psconform (section 2, row "Inversion shape") takes "a payout at each output" (1242/1:351) to be the designer's design for SuperScalar.
- Reviews revkicka and revkickb (M1 in both, on PR #215) and qr220 (M1, on PR #220) say 351 is about plain timeout trees. They say the designer puts no end-date spend on kickoff outputs (1242/1:692, which comes after the inversion is adopted at :615), and that 1143/26:11 limits the inversion to the outputs of state transactions. On that reading every Gazpacho tree payout departs from him. (The funding output is not a state output, yet it has an inverted transaction (1242/1:351-367), so 1143/26:11 cannot be the whole rule: 3.3, row "Does 1143/26:11 limit the inversion".)

**Marks.**
- **[S]**: the designer's own words, cited as topic/post:line of the raw markdown (`delvingbitcoin.org/raw/<topic>/<post>`, first line = 1).
- **[V]**: our code or spec, as file:line on `origin/main` at `fb3ad16c` unless another head is named.
- **[I]**: inference, made here.

Confidence levels are **high** (the text says it directly), **medium-high** (two or more passages agree and none contradicts), **medium** (one passage, or an inference across sections) and **low** (the text is silent and this is our best reading).

## Contents

0. Summary for the owner
1. Sources read
2. Every passage, quoted
3. The answers: which outputs get an end-date transaction, and how to read 351
4. Today's build (advanceless, K = 1)
5. The real 1.0 (sales with K > 1, one timed layer at the leaf, rotation)
6. What to change now
7. Decisions, tagged

---

## 0. Summary for the owner

**What the designer builds.** The construction has two kinds of shared levels, and the end-date transaction sits differently on each:
- **Fixed levels: a payout at every output.** These are the funding output, and the "root timeout-sig-tree" he allows above the timed part (1242/1:971). Every output there had the host's `L & CLTV` branch (1242/1:279, :284). The inversion replaces "an `L & CLTV` branch at each output" with "an alternate, `nLockTime`d transaction" at "each transaction output of the tree" (1242/1:331, :351).
- **Timed (Decker-Wattenhofer) levels: payouts on state outputs, none on kickoff outputs.** He puts the payout on the outputs of **state** transactions (1143/26:11), including the leaf's channels and stock (1242/1:615, :424, :802). He puts **none** on **kickoff** outputs, because "A kickoff transaction output ***MUST*** be consumed by the latest state transaction for that output" (1242/1:692). In his vocabulary a kickoff is the parent of a state transaction (1242/1:602).

**Where the two review camps differ.** They disagree on one word: "kickoff".
- psconform applied 351 to every output. That is right for fixed levels and wrong for real kickoffs.
- revkick and qr220 applied 692 to every node that Gazpacho (following upstream) *calls* a kickoff. In the designer's terms, a node whose child is not a state transaction is not a kickoff. It is a timeout-sig-tree node, and 351 applies to it.

**What Gazpacho does today, and how it compares.** Gazpacho's first milestone has no state transactions at all (owner decision 9). Its whole tree is therefore what he calls a timeout-sig-tree, which is his first, "lousy" SuperScalar of plain laddered timeout trees (1143/29:5).
- **His construction (medium-high confidence):** the distribution transaction on the funding output, the payout on every output into a fixed node, and the channel and spare payouts.
- **The deviations are elsewhere:**
  - no state layers at all (decision 9);
  - a one-member leaf (K = 1), which he calls pointless as a factory (1242/1:452);
  - nSequence 1 on fixed nodes, where his fixed nodes "do not have a relative timelock" (1242/1:973);
  - and the one hole we chose ourselves: **no payout on the leaf kickoff's output** (D2-13R).
- **PR #215 option (a)**, a payout on the leaf kickoff's output, therefore **restores** his rule for today's fixed leaf. It is not a departure, as long as the leaf transaction is never replaced. One condition: today's leaf transaction has nSequence 1, so that payout races it for one block if the host confirms the leaf kickoff at E − 1. That is harmless at K = 1, where the payout pays the capacity plus the spare, at least the balance (section 4).

**The real 1.0.** When the leaf becomes a state transaction (`03-timed-levels.md`), the leaf kickoff becomes a real kickoff.
- **What the designer puts there:** nothing. A payout at lock time E on that output would be valid **before** the newest state can be, because the state waits its relative lock (nSequence up to 432) after the kickoff confirms. That race, not irrevocability as such, is what sets a kickoff output apart (#508 drops this payout for the same reason).
- **A payout at E there is unsafe.** A host that confirms the kickoff late (say at E − 100) makes the newest state unconfirmable before E; at E a sockpuppet publishes the payout, and a member credited above it with its own reserve coin (02 C-5 allows this) loses the excess. No fee can help: the relative lock is consensus. (Reviews revinva M1, revinvb H1; the first draft of this note called that harmless, which was wrong.)
- **What we recommend: a floor payout with its own relative lock (`D-inversiondeep-4`).** Lock time E **and** nSequence d_max + W: the oldest version's delay plus a margin W of at least one step, a factory term (576 for 4 states at 144 with W = 144). It becomes valid only at max(E, kickoff + d_max + W). Every version can then mature, and a member with a coin can confirm the newest one first; the floor wins only when nobody confirms any version for W blocks after the oldest could. It behaves like one more, oldest state in the countdown, so it stays inside the designer's own ordering. A coinless member is still paid within a bounded time: d_max + W after the kickoff if no version confirms, and up to about d_max + (L_max + 3)·W if the host paces the version and a chain to the last block of each window (about 1,700 blocks, some 12 days, for 4 states at 144, W = 144 and a chain of 6; 5.4).
- **The same race one level down, and its fix.** Room bought by chain steps under the version has the same problem: if the version confirms after E, each stock's payout at E and the step that spends it become valid in the same block, a pure fee race a sockpuppet can win (revinva R2-M1, revinvb H2). The same holds one level up, for each sub-factory output and the sub-factory's first transaction that spends it (revinva R3-M1). So the rule is stated by the child: under a timed leaf, every end-date payout on an output that a pre-signed transaction other than a channel's also spends gets a relative lock (nSequence W, at least one step), and that transaction has a window after its parent confirms. A late kickoff then costs a member above the floor time, not money, provided its coin confirms each transaction within its window (5.4, rule 2).
- **Record it as a deviation** from 1242/1:692 and from C8's nSequence 1, made because his remedy for a stalled kickoff (the poison threat, 1242/1:240) does nothing for a coinless member in version 0 or in a fee spike. **Our inference, not his words:** :692 speaks of the pre-inversion `L & CLTV` branch; that no inverted (`nLockTime`d) payout belongs on a kickoff output either is our reading through 1143/26:11, which places that transaction only on state outputs [I] (rev292a L1). A non-deviating complement exists: a member-keyed output on each leaf version, so a coinless member can bump the newest version itself before E (coinlesscheck F1 (a)). The floor covers E; the keyed output covers the time before it.
- **Until the owner accepts it, #215's rule governs:** "1.1.0 [now: 1.0 once sales arrive, its receiving-room phase; there is no 1.1, owner 2026-12-09 and 2026-12-17] MUST NOT sign a payout on an output whose split a later state can change, unless that payout can be revoked or ordered" (`KICKOFF-PAYOUT.md`:140 at `e7243879`). The floor is the "ordered" case.
- **03 must be updated:** it is silent on this output. It needs the floor row, coverage over every version, the payouts on the parent outputs kept at E, the host's deadline including the **maximum** delay (1143/21:9), and two new paths (5.5).

**What to change now.** No code.
- **Docs.** Correct the wording that calls today's tree payouts a departure from the designer: DESIGN-2-BUILD 1.1 item 3, and 2.4a with D-d2record-3 on PR #220. Correct the provenance #215 gives for its own option (a). Add to 02 C-16 that its payout is safe only under C-5 and only while the leaf is fixed. Add the missing leaf-kickoff rows to 03.
- **When #215 is built,** the payout builder should classify each output by its child: a fixed child (relative lock at most 1) gets a payout at E; a replaceable child (a timed state) gets the floor of 5.4 only where its rules are enforced, and otherwise none (section 6).
- **Nothing built today blocks the real design.** The fixed-level payouts stay correct once 03 lands, because 03 keeps every level above the leaf fixed (03 TLV-1; 1242/1:971).

---

## 1. Sources read

Fetched raw on 2026-12-10 by this job, every post by ZmnSCPxj in both topics. The topic indexes list his posts as 1143/1, 3, 5, 7, 9, 11, 12, 13, 15, 16, 19, 21, 22, 25, 26, 27, 29, 31 and 34, and 1242/1 and 2. 1242/3 and 1143/33 and 35 are by 8144225309, not the designer, and are not used.

| Post | Date | Lines | sha256 of the raw text as fetched |
|---|---|---|---|
| 1242/1, the pseudo-Spilman design post | 2024-11-04 | 1,026 | `824d53c3fcfbf506913644ae94a58fe407d3137ab4299980b06dd0ce109f7fc6` |
| 1242/2, UX notes | 2024-11-25 | 1,143 | `fb076336378f8880b38d1c60bb6bbf788ab6e7fdaae2c824a09a2845dd411ab2` |
| 1143/1, the first design post | 2024-09-16 | 460 | `733deed4f49fbe9663e713ebd0c52fa525c395b20ea3669e27869d19793afba2` |
| 1143/13, implementation notes (fees, P2A, `<secret> \| L`) | 2024-09-26 | 39 | `723eaf108ac7796768f945006e715bc1e992c862542659f8d06b170db40d3ee2` |
| 1143/16, wide leaves, the burn | 2024-10-02 | 290 | `eeaf0eb5b057ba6fcb248f35c84b32aa9a17799eecf3a492d1c2d5d8e8756513` |
| 1143/21, CLTV extended by DW delays | 2024-10-07 | 26 | `53d6f3c635871db28aa2dc979388e63df5382ff59f7f132adc8103fc9cd5beb1` |
| 1143/26, Inversion of Timelock Default | 2024-10-09 | 21 | `3686ea394d2eab1915693a11215b503fe59dbef60564fef0bf20c848244eb4a0` |
| 1143/27, inversion and HTLC timeouts | 2024-10-09 | 8 | `ec3fad986098f48575dcf9b9f2d3e6eb92c119a8f4c00d77e91f63842026bf27` |
| 1143/29, history of the design | 2024-10-09 | 22 | `6e37fc571b664460b6dbfb4812c567bb0544de9983723372d9d04c72f60ac25a` |
| 1143/3, 5, 7, 9, 11, 12, 15, 19, 22, 25, 31, 34 | 2024-09-16 to 2026-02-13 | 2 to 22 each | read in full; quoted below where they touch the topics |

1242/1 is the latest design post and repeats 1143/1's construction text, so 1143/1 is cited only where it differs. 1143/1 has no inversion section; its :331 is 1242/1:692, its :248 is 1242/1:605, and its :456 is 1242/1:971. Where a later post changes an earlier one, the later one wins (`SOURCES.md` 1).

---

## 2. Every passage, quoted

### 2.1 The inversion of timeout default

| Where | Quote [S] | What it fixes |
|---|---|---|
| 1143/26:5, :7 | "Existing timeout tree discussion has the timeout default in the favor of the LSP." / "the construction needs a timeout … but does not actually need to have the timeout default to the LSP." | The goal |
| 1143/26:9 | "What we need is a way to force the LSP to handle unilateral closes and pay for them if the client is so unsatisfied" | Why |
| **1143/26:11** | "Instead of having an `L & CLTV` branch at the transaction outputs of Decker-Wattenhofer state transactions, we can instead have the signatories sign an `nLockTime`d transaction that sends the funds to the clients, with the timelock being the timeout of the tree. Thus, each node output that goes would have gone to an `(A & ... & Z & L) or (L & CLTV)` would instead have just `A & ... & Z & L` and ***two*** transactions signed" | **Placement, in the combined tree**: where `L & CLTV` stood, on state outputs |
| 1143/26:14 | "An alternate transaction, locked at `nLockTime`, which distributes the funds so that the initial channels of `A`...`Z` are given solely to the respective client, and with `L`-funds (i.e. the liquidity stock) split evenly among all clients." | Amounts |
| 1143/26:15 | "Each node output that eventually leads to the client channel must, by necessity, include the total value of the client channel, plus any channel reserve … plus any fellow client channels, plus the liquidity stock" | Amounts |
| 1143/26:16 | "As the clients have unilateral control of the outputs, they can trivially fee-bump this alternate timeout transaction to any level." | Fees |
| 1242/1:324-332 | "In the original scheme, `L & CLTV` is used to enforce the timeout" … "An alternative is to instead enforce the timeout *against* the LSP" … "That is, instead of an `L & CLTV` branch at each output, we have an alternate `nLockTime`d transaction, with `nLockTime` being the timeout of the timeout branch. The transaction distributes the funds among the clients, without any funds going to the LSP." | The rule, in the **timeout-tree** section (1242/1:271-442) |
| **1242/1:351** | "In addition to the above tree of transactions, we also have, at each transaction output of the tree, an alternate, `nLockTime`d transaction" | **Placement, in a timeout-sig-tree**: every output. The diagram (:353-380) draws it on the funding output (to A, B, C, D) and on each of `A&B&L` and `C&D&L` (to A, B and to C, D) |
| 1242/1:382-384 | "The `TO` is the timeout of the mechanism, encoded in the `nLockTime` of the transactions. The amounts of the unilateral client outputs in the `nLockTime`d transactions would be equal to the total channel capacity of that client with the LSP. The `nLockTime`d transactions are signed at the same setup stage that creates the tree nodes." | Amounts; signed once, at creation |
| 1242/1:386-388 | "the LSP always has something to lose at the timeout. This means that the LSP has to ensure proper exit by the time of the timeout. In the worst case, the LSP has to publish the tree towards a client that has not cooperatively exited." | The pressure |
| 1242/1:419-424, :441-442 | "the same technique that we use on timeout tree node inputs can be applied to the channel funding outpoints" … "reaching into the hosted channel also forces the LSP to publish its commitment transaction before the end-of-lifetime. Standard Poon-Dryja mechanisms then ensure that the LSP publishes its ***latest*** commitment transaction." | Channel outputs get one too |
| **1242/1:614-616** | "The above diagram shows the "standard" timeout-sig-tree. However, we should use the "inversion of timeout default" technique in actual implementations, i.e. timeouts are implemented as an `nLockTime`d transaction that distributes channels to sole control of clients, and LSP-unilateral `L` outputs are split among clients. How this looks is left as an exercise to the reader." | Adopted for SuperScalar; the shape is not drawn |
| 1242/1:698-705 | "Combining Decker-Wattenhofer Old State Poisoning With Timeout Tree Inversion Of Timeout Default" … "the inversion of timeout default of timeout trees forces the LSP to publish tree nodes of the timeout tree before the end of its lifetime. And with timeout-tree-structured Decker-Wattenhofer factories, Decker-Wattenhofer kickoff transactions are *also* tree nodes. Thus, the combination of both schemes covers that weakness of old state poisoning." | Why a kickoff gets published: the pressure comes from the output **above** it [I, see 3.1] |
| 1242/1:799-802 | "One can consider the pseudo-Spilman channel factory as a dynamically extendable part of the timeout tree. Thus, when co-signing for the new transaction that spends from the channel factory, the clients and LSP also create an `nLockTime`d transaction that redistributes that output to the clients" | Pseudo-Spilman outputs; the diagram (:804-823) puts it on the leaf state's `A&B&L` output |
| 1242/1:826 | "Similarly, the new channel can also have the same treatment." | New channels |
| 1242/2:123-128 | "If we can use the SuperScalar addendum [Inversion of Timeout Default][], then the client app simply disconnects from the LSP … so that the LSP is forced to evict the unresponsive client by paying for the publication of the path to their unilateral exit." | Client UX of the inversion |
| 1242/2:244-249 | "The Inversion protection cannot be increased without adding further Decker-Wattenhofer layers in the Inversion protection transaction, which weakens the protection --- the protection itself would require further protection of its own mutable state." | **The payout's amounts are fixed when it is signed** |
| 1242/2:710-723 | "the [Inversion of Timeout Default][] addendum provides the mechanism for the deposit insurance. The addendum has the deposit insurance coverage --- actually the branch where the LSP is punished if it does not provide an exit … --- of fixed amount at the start of a SuperScalar mechanism." | Fixed at the start |
| 1143/27:1-5 | "if the client performs unilateral exit by passively waiting for the timelock default so that the LSP is forced to perform (and pay for) unilateral exit … how can the client enforce HTLC timeouts" … "the client can simply force a passive unilateral exit and recover its funds, including the outgoing HTLC." | Passive exit through the inversion |

### 2.2 Timeout branches on outputs before the inversion (what the inversion replaces)

| Where | Quote [S] | Placement |
|---|---|---|
| 1242/1:279 | "Non-leaf nodes have outputs where the clients involved in the branch of that tree, plus the LSP, have an n-of-n multisignature. … timeout trees also add an alternative spending condition: the LSP can spend by itself after a particular timeout. The same alternative condition also exists on the funding outpoint." | Timeout-sig-tree: **every** output and the funding |
| 1242/1:283-284, :554-555 | "1. `A & B &`...`& H & L` 2. `L & CLTV`" (the funding, both in the timeout tree and in SuperScalar) | The funding output |
| 1242/1:322 | "the LSP only needs to perform a simple single-input transaction to recover the funds … via the `L & CLTV` spending condition on the funding outpoint. Even if some clients also perform unilateral exit, much of the funds can be recovered via the `L & CLTV` spending conditions on each intermediate output." | Every intermediate output |
| 1242/1:461, :465 | Spilman funding `or(S&CLTV)`; "The `CLTV` can be a `CSV` instead, and put as an output of another offchain transaction that serves similarly to the kickoff transaction of Decker-Wattenhofer" | Spilman |
| 1242/1:510-512 | The pseudo-Spilman chain drawn with `A&B&L or(L&CLTV)` on each stock output | Pseudo-Spilman stock (pre-inversion) |
| 1242/1:605 (1143/1:248) | "State transaction outputs have an `or (L & CLTV)` alternate condition in addition to the n-of-n of the owners in that branch." | **State outputs** |
| 1242/1:603 | Kickoff outputs: "Their outputs are simply the owners in the respective child in an n-of-n." | **Kickoff outputs: none** |
| **1242/1:692** (1143/1:331) | "This is also the reason why the outputs of kickoff transactions do not need the timeout branch `L & CLTV`. A kickoff transaction output ***MUST*** be consumed by the latest state transaction for that output, and the state transactions would have the timeout branch anyway." | **Kickoff outputs: none, and why** |
| 1143/16:12-16, :51-59 | The arity-1 kickoff above each leaf has outputs `A&B&L` with no `L&CLTV`; the state transaction above it has `(A&B&L) or(L&CLTV)`; the wide leaf's stocks `(A&B&L) or(L&CLTV)` | Same split, in a drawing |

### 2.3 Kickoff and state transactions, and which outputs carry what

| Where | Quote [S] |
|---|---|
| 1242/1:82-83 | "1. A "kickoff" transaction, spending the funding outpoint, and outputting to a n-of-n multisignature. 2. A "state" transaction, spending the output of the kickoff transaction, and which has an `nSequence` that requires a specific relative locktime." |
| 1242/1:98 | "Because the latest state has a lower relative locktime than any previous state, it can confirm earlier than earlier states." |
| 1242/1:104-106 | "the "state" transaction of the first in the chain serves as the "kickoff" transaction for the next mechanism … In effect, the "state" transaction of the previous mechanism is cut-through with the "kickoff" transaction of the next mechanism." |
| 1242/1:597-608 | Rules (each quote one bullet of the list): "Leaf nodes are always state transactions." "They have decrementing `nSequence`." "Parents of state transactions are kickoff transactions." "Their outputs are simply the owners in the respective child in an n-of-n." "Parents of kickoff transactions are state transactions." "State transaction outputs have an `or (L & CLTV)` alternate condition in addition to the n-of-n of the owners in that branch." "State transaction inputs have decrementing `nSequence`." "If the resulting single root node is a state transaction, add a single-input single-output kickoff transaction." |
| 1242/1:662 | "any outputs of a confirmed kickoff transaction ***MUST*** be consumed by a state transaction that gets confirmed. This is because state transactions with smaller `nSequence` relative delays need to be confirmed first … or else the Decker-Wattenhofer mechanism gets broken" |
| 1242/1:690 | "The layers of "kickoff" transactions serve as a backstop, ensuring that a single participant doing unilateral exit only publishes O(log N) transactions" |
| 1242/1:957 | "Kickoff nodes may also have an arity of 1. Since all outputs of a kickoff transaction ***MUST*** be spent if the kickoff transaction is spent, this reduces the number of affected clients" |
| 1143/16:23-26 | "the only real change is that the kickoff hosting the leaves have an arity of 1 rather than 2" |

So a kickoff is defined by its role: it begins a Decker-Wattenhofer close and is the parent of a state transaction (:82, :602). This definition is what decides 3.1.

### 2.4 The fixed (non-state) upper levels

| Where | Quote [S] |
|---|---|
| **1242/1:971** (1143/1:456) | "Beyond a few layers away from the leaves, we could entirely remove state transactions (i.e. those with decrementing `nSequence`s). In effect, it would be a root timeout-sig-tree that backs multiple timeout-tree-structured Decker-Wattenhofer mechanisms with pseudo-Spilman leaves, which itself backs actual channels to clients." |
| 1242/1:972 | "if the LSP has to actually "go up a level" by more than one or two state tx layers from the leaves, then the group of clients that need to be awoken can be large enough that it is very unlikely all of them are online anyway" |
| 1242/1:973 | "Transactions that are not state transactions do not have a relative timelock, thus would not cause additional time delays in exit." |
| 1242/1:275 | "Without `OP_CTV`, a variant can be created where the `OP_CTV` covenant is enforced by consensus signing of all participants. This variant (which I call timeout-sig-trees)" |
| 1143/29:5 | "The initial SuperScalar was lousy --- it was just laddered timeout trees, without the Decker-Wattenhofer." |

A "timeout-sig-tree" is the structure of 2.2's first rows, with the host's timeout at every output (:279). Under the inversion that becomes a payout at every output (:331, :351).

### 2.5 The leaf state transaction and the pseudo-Spilman leaf

| Where | Quote [S] |
|---|---|
| 1242/1:598-600 | Leaf outputs: "a channel between the LSP `L` and the respective client, and also an additional fund that is owned only by `L`." "Leaf nodes are always state transactions." "They have decrementing `nSequence`." |
| 1242/1:628 | "it is possible that the `L`-only output has been depleted, or the final state change (i.e. `nSequence = 0`) has been reached … the LSP can move up the tree to the next higher state transaction" |
| 1242/1:711-735 | "Instead of having leaf tree nodes that are Decker-Wattenhofer mechanisms, we instead have "wide" leaves … and have pseudo-Spilman factories in addition to client-LSP channels"; the leaf drawn as a state transaction (nSequence 432) with outputs `A&L`, `B&L`, `A&B&L or(L&CSV)` "pseudo-Spilman factory", and the same for C, D; "for arity of `k`, leaves would have `k^2` clients and `k` pseudo-Spilman channel factories with `k` clients each." |
| 1242/1:758 | "if the leaf node needs to be updated anyway … the LSP can cut-through the state of the pseudo-Spilman factory" |
| 1242/1:781 | "the pseudo-Spilman factory does not require an additional decrementing-`nSequence` layer." |
| 1242/1:452 | "If there is only one client, such a construction is pointless, as all the money the LSP has in the construction can only go to that client" |
| 1242/1:500, :524 | "instead of *replacing* old state, the mechanism *chains* new state on top of old state." "each new state must strictly depend on old state" |
| 1143/16:121-124 | "the above scheme forces the LSP to only spend each of the liquidity stock UTXOs at most once, and protects against double-spending by clients simply refusing to sign" |

### 2.6 The stock and its spend paths

| Path | Where | Quote [S] |
|---|---|---|
| All signers, a sale step (chain) | 1242/1:737; 1143/16:82 | "the LSP can use the pseudo-Spilman factory to create a new channel with `A`"; "The new transaction takes the `A & B & L` branch." |
| Host alone, relative | 1242/1:168-169, :722-723, :815 | `A&B&L or(L&CSV)` "LSP liquidity stock" / "pseudo-Spilman factory", still drawn so after the inversion is adopted at :615 |
| Host alone, absolute (pre-inversion) | 1143/16:288-291 | "the actual `L & CLTV` locktime should be a little later than the formal end of the timeout tree, while the burn transaction should have the `nLockTime` of the timeout tree." |
| Burn at the timeout (pre-inversion) | 1143/16:251-266 | "Another version is a `nLockTime`d transaction, with timelock equal to the timeout of the tree, and with a single `OP_RETURN` output … its fee is effectively the entire value of the liquidity stock." |
| Split among clients at the timeout | 1143/26:14; 1242/1:615 | "`L`-funds (i.e. the liquidity stock) split evenly among all clients"; "LSP-unilateral `L` outputs are split among clients" |
| Poison of a replaced state | 1242/1:236-237, :828 | "The LSP liquidity stock cannot be spent unilaterally by the LSP until the `CSV` condition is met." (:236) "However, the "poisoning" transaction which splits the LSP liquidity stock amongst all the clients is valid ebfore [sic] the `CSV` condition is met." (:237) "in addition to the root pseudo-Spilman factory output being poisoned, the sub-factory and the new channel needs to be poisoned as well" |
| Revealed secret (earlier alternative) | 1143/13:35-38 | "we can have the script `<secret> \| L`. Whenever we invalidate a leaf node … the LSP shares the `<secret>` of every `L` liquidity stock output of the OLD version" |
| Why the stock exists | 1242/1:929 | "the only way for the LSP to provide actual inbound liquidity is to lock up funds in an `L`-only output, effectively the "sales stock" of liquidity." |

### 2.7 Fees and coinless clients

| Where | Quote [S] |
|---|---|
| 1242/1:19 | "New users should be able to start out with 0 Bitcoins." |
| 1242/1:44-46 | "this writeup will also focus on forcing the LSP to provide onchain services on behalf of clients … the burden of unilateral close is placed on LSPs." |
| 1242/1:155 | "if we assume that clients will most likely not have an external UTXO with which to pay for unilateral exit exogenous fees, then clients have no practical ability to publish the latest state." |
| 1242/1:240 | "once it sees the Decker-Wattenhofer kickoff transaction, the LSP has a strong incentive to ensure that the latest, unpoisoned state is confirmed, and will be willing to pay onchain fees to ensure that." |
| 1242/1:244-266 | "because the poisoning is fixed, the protection it provides is limited" … "`B` only gets 20 units" … "the simple solution is for `B` to move some funds onchain and reserve it for paying for unilateral close fees" … ""limited deposit insurance"" … ""unlimited deposit insurance"" |
| 1242/1:268-269 | "if the client has no external UTXO at all, and the kickoff transaction is 0-fee with a P2A output … the client has no practical way to force the LSP to begin the exit by publishing the kickoff transaction. This weakness is acknowledged, as adding the next ingredient removes this weakness." |
| 1242/1:700-701 | "the client *has* to get the kickoff transaction confirmed onchain first. This can be arranged by putting a fee for the kickoff transaction that is reasonable for most times, but during fee spikes, if the client cannot pay exogenous fees, it cannot initiate a unilateral exit." |
| 1143/13:7-11 | "for the implementation of SuperScalar, I intend that all tree nodes pay non-0 fee." "the goal of SuperScalar is to be able to onboard people, possibly people who do not have an existing UTXO" "***tree node fees are default-paid by the LSP***." |
| 1143/13:13 | "When modifying a node, we reduce the `nSequence`. In addition, we can **also** increase the feerate of that node." |
| 1143/13:15-25 | P2A on state transactions: the LSP "waits for the ***previous*** leaf node to be broadcastable … and attaches a higher feerate to it via the P2A output" … "we need to have state transactions without P2A outputs if we are worried about such an attack." |
| 1143/16:240-247 | "the LSP has an incentive to claw back its funds in case of a unilateral exit, by waiting for older states to be publishable onchain … If clients do not have an existing onchain UTXO … the clients will not be able to have the newer states confirmed." |
| 1143/16:256-257 | Pseudo-Spilman state transaction: "`nVersion=3`, has 0 fee, and has a P2A output for feebumping." |
| 1143/21:19 | "If our base assumption is that clients do not afford their own UTXO … then 0-fee commitment transactions are not good for clients." |
| 1143/27:5 | "the client ***might*** still have onchain funds to pay for exogenous fees, and the nodes have P2A outputs that the client can use (a truly destitute client might go to a competitor LSP …)" |
| 1242/2:215-257 | "the LSP has to lock in funds equal to *or greater than* the account limit … then it does **not** need an external UTXO to pay for onchain fees on unilateral close … the LSP cannot have "fractional reserve" of the account limit" … "the Inversion protection that `B` has only covers up to 7 units" … "The only way for `B` to protect itself fully would be to move some funds onchain" |
| 1242/2:315-341 | "the limited coverage comes from the "Inversion of Timeout Defaults" addendum … This total amount (which is the account limit plus a share of liquidity-in-stock) … ***is*** the deposit insurance coverage. However, if the current balance becomes greater than the coverage … the LSP has an incentive to not pay for unilateral exit of the client … the client can move some funds onchain (the deposit coverage reserve)" |
| 1242/2:719-729 | "the client may not have an external UTXO with which to pay exogenous fees for unilateral exit, and must rely on the punishment branch to force the LSP to give it a unilateral exit. By reserving some funds into an onchain address controlled solely by the client, the client can enforce the unilateral exit directly" |

### 2.8 The LSP's duty to exit before the timeout

| Where | Quote [S] |
|---|---|
| 1143/26:18 | "If the blockheight approaches the `nLockTime` of the tree, the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds still locked in that part of the sub-tree." |
| 1143/26:20 | "it only needs to publish enough nodes until it reaches an output with `(A & ... & M & L)` where it already got the client private keys `A`...`M` via assisted exit." |
| 1242/1:392-393 | "the LSP can always publish the timeout-tree path to that channel before the timeout. The LSP is thus obligated to publish *and pay for* the unilateral exit of the client." |
| 1242/1:396-398 | Cooperative exit: "The exiting client can provide a signature for transactions that puts the transaction outputs along the path to its channel to an output controlled solely by the LSP `L`, without any `nLockTime`." |
| 1143/21:7, :9 | "the LSP has to unilaterally close "early" if clients have not done an assisted exit … and the specific SuperScalar tree is approaching the current Decker-Wattenhofer delay to the timelock." "the timelock of the timeout trees would be active period + dying period … + maximum Decker-Wattenhofer delay." |
| 1143/3:7 | "if you do *not* do a *unilateral* exit, you *must* come online during the "dying period" … at which point you ***MUST*** decide to unilateral exit, assisted exit … or move to a new factory" (written before the inversion) |
| 1143/5:1 | "If most unilateral exit costs are borne by the LSP, it has an incentive to (1) provide very good service … (2) to come online ASAP to batch at timeout maturity" |
| 1143/12:5, 1143/15:5-7 | Key handover lets the LSP "claim using the `A & B & ... & G & H` branch"; "once a subset is reached that is a strict subset of the clients that *have* performed assisted exit, the LSP can recover the rest of its funds from that output using the "everyone signs" branch" |
| 1242/2:907-915 | "If the LSP does not resolve the HTLC of the pending send before the old SuperScalar dies, the LSP is forced to unilaterally close the old SuperScalar under the [Inversion of Timeout Defaults][] addendum" |

### 2.9 Leftovers from the pre-inversion design

| Where | Quote [S] | Reading |
|---|---|---|
| 1242/1:696 | "then `L` can reap their output on the state transaction via the `L & CLTV` branch" | Pre-inversion text, kept from 1143/1:335 [I]; the same as `DESIGN-2-BUILD.md` D2B-17's reading of :868 |
| 1242/1:862, :868 | "because of the timeout branches, the LSP cannot easily recover its funds until the end of the term"; "the LSP can recover the funds from the terminating mechanism via the timeout branch, onchain" | Same [I] |

---

## 3. The answers

### 3.1 (a) Which outputs get an end-date transaction to the clients, in his pseudo-Spilman SuperScalar

| Output | His end-date transaction | Basis | Confidence |
|---|---|---|---|
| **Funding output** | **Yes**: an `nLockTime`d transaction to all clients, no LSP output | It carries `L & CLTV` (1242/1:555); the inversion replaces each such branch (1242/1:331, :615); the diagram puts one on the funding (1242/1:351-367) | **High** |
| **Outputs of fixed upper levels** (the "root timeout-sig-tree", 1242/1:971) | **Yes**, at every output | A timeout-sig-tree has `L & CLTV` at every output (1242/1:279, :322); inverted, "at each transaction output of the tree" (1242/1:351). He never draws this combined shape, so this is a reading of :971 with :351 [I] | **Medium-high** |
| **Outputs of state transactions** (non-leaf) | **Yes** | 1143/26:11 names exactly these; 1242/1:605. Note that an upper state's outputs, and the funding, sit **above** the replaceable leaf: their payouts are signed at creation and pay the creation split whatever later leaf versions do (1242/2:244-249) | **High** |
| **Outputs of kickoff transactions** (parents of state transactions) | **No** | 1242/1:603, :692 (after :615 in the same section); 1143/26:11 names state outputs only; 1143/16:12-16 draws none; the reason, "***MUST*** be consumed by the latest state transaction", holds unchanged under the inversion [I] | **Medium-high**. He never says "no inverted transaction on kickoff outputs" after the inversion, and leaves the shape "as an exercise" (1242/1:616). But both his placement rule (1143/26:11) and his reason (:692) exclude it |
| **The leaf state's channel outputs** | **Yes**, to the channel's client | 1242/1:615 ("distributes channels to sole control of clients"), :419-442 (channel funding outpoints), :826 | **High** |
| **The leaf state's stock / pseudo-Spilman factory outputs** | **Yes**, split evenly among the clients of that factory | 1242/1:615 ("LSP-unilateral `L` outputs are split among clients"), :801-823 (drawn on the leaf's `A&B&L`, paying A and B), 1143/26:14 | **High** for "yes"; **medium** for the split being within the sub-factory rather than among all clients (the diagram pays only A and B, while 1143/26:14 says "all clients"; `DESIGN-2-BUILD.md`:458, D2B-6, already follows the diagram) |
| **New outputs of a pseudo-Spilman step** (new channel, change stock) | **Yes**, signed in the step's round | 1242/1:802, :826 | **High** |
| **Outputs of a replaced state** | Not a payout: the **poison**, valid at once | 1242/1:202-242, :828 | **High** |

**How amounts are fixed.** Each end-date transaction is signed once, with the transaction it hangs off, and is never updated (1242/1:384; 1242/2:244-249, :717). Where a later state changes the split, the protection changes only because the state transaction itself is replaced: the new version's outputs get new payouts (1242/1:802), and the old version is poisoned (1242/1:828) [I from these lines]. Payouts **above** a replaceable state (the funding's, an upper state's) are never re-signed when the leaf advances: they pay the creation split, which is why he calls the protection fixed and "limited" (1242/2:244-249, :315-341). Creation-time payouts above replaceable states are therefore inherent to his inversion; a member's safety against them comes from coverage, and above coverage from its own coin.

**What pushes the LSP to publish a kickoff.** The kickoff's own outputs carry no payout (our inference for the inverted payout: :692 names only the `L & CLTV` branch, and 1143/26:11 places the `nLockTime`d transaction on state outputs only [I]). The pressure comes from the output it spends, which does carry one: the funding output, or a state or fixed output above (1242/1:703-704: "kickoff transactions are *also* tree nodes"). Once a kickoff is on chain, the pressure on the LSP to confirm the newest state is the poison (1242/1:240) [I].

### 3.2 (b) Does 1242/1:351 apply to SuperScalar or only to plain timeout trees?

**To the timeout-sig-tree parts of SuperScalar**: the funding output and any fixed level (1242/1:971). It does **not** apply to Decker-Wattenhofer kickoff outputs, where :692 and 1143/26:11 govern. Confidence: **medium-high**.
- **Where 351 sits.** It is in the "Timeout Trees" section (1242/1:271-442), before kickoff and state layers are introduced (:548 onwards). So the reviews are right that, read alone, it describes plain timeout trees.
- **Why it still reaches SuperScalar.** In SuperScalar the designer keeps a plain timeout-sig-tree on top: "a root timeout-sig-tree that backs multiple timeout-tree-structured Decker-Wattenhofer mechanisms" (1242/1:971). Under the inversion, the rule for that part is 351's.
- **Where it stops.** Below the root tree, a kickoff output is consumed only by the latest state (:692). It gets no end-date transaction.

### 3.3 (c) Where the two camps differ, and which reading the text supports

| Point | psconform (row "Inversion shape") | revkicka/b M1, qr220 M1 | The text |
|---|---|---|---|
| Is 351 a rule for SuperScalar? | Yes, everywhere | No: plain timeout trees only | Yes for the timeout-sig-tree part (:971), no for DW kickoffs (:692) |
| What is a kickoff? | Not discussed | Every node Gazpacho and upstream call a kickoff, every fixed node included | The parent of a state transaction (1242/1:82, :602). A node whose child is not a state transaction is a timeout-sig-tree node |
| Does 1143/26:11 limit the inversion to state outputs? | Not cited | Yes | Yes for the Decker-Wattenhofer part of the tree. 1143/26 came after the root timeout-sig-tree text (1143/1:456, three weeks earlier) and does not discuss fixed levels. The funding output has an inverted transaction (1242/1:351) although it is not a state output, so :11 is not exhaustive [I] |
| Do Gazpacho's tree payouts depart from him? | No | Yes, every one | **No for today's tree.** Gazpacho's first milestone has no state transactions, so its fixed nodes are timeout-sig-tree nodes and 351 is the rule for them. The departure is having no timed levels at all (owner decision 9), not where the payouts sit |
| Is #215's leaf kickoff payout a departure? | (not discussed) | Yes (revkicka M1, revkickb M1) | **Not while the leaf transaction is fixed**: it is then a timeout-sig-tree output. **Yes once the leaf is a state transaction**: then :692 applies (section 5) |
| Can a payout fixed at creation follow later states? | (not discussed) | No (revkicka M2, revkickb M2) | Agreed: 1242/2:244-249, :717. But his own funding and upper-state payouts are creation-time payouts above replaceable states too, so irrevocability alone is not what keeps them off kickoff outputs. What differs on a kickoff output is the race with the child state's **relative lock**: a payout there at E can be valid before the newest state can (5.2) |

**Verdict.** Each camp is right about the outputs it was looking at.
- **psconform's row** is right for the funding output and for fixed levels. It overstates when it applies 351 to every output of the combined tree: a Decker-Wattenhofer kickoff output gets nothing.
- **The revkick and qr220 M1 findings** are right about Decker-Wattenhofer kickoffs. They overreach when they carry that over to Gazpacho's fixed nodes, which share only the name "kickoff".
- **The text's key move is 1242/1:971.** Without it, 351 and 692 look like they contradict each other; with it, they cover different layers.

Confidence in the verdict: **medium-high**. He never draws the inverted combined tree (1242/1:616), so the reading of 351 with 971 is ours [I]. It rests on his own definitions (:82, :602), his own placement rule (1143/26:11: the payout goes where `L & CLTV` stood) and his own timeout-sig-tree (:279).

---

## 4. Today's build (advanceless, K = 1, no state transactions)

The first-milestone shape: every interior level fixed, one member per leaf, the leaf transaction never replaced, nSequence 1 everywhere [V `DESIGN-2-BUILD.md`:67; owner decision 9]. In the designer's taxonomy this whole tree is a timeout-sig-tree whose leaves are channel-plus-stock transactions: his "initial" SuperScalar of laddered timeout trees (1143/29:5), with the inversion.

| Our payout [V] | Spends | His construction? | Basis |
|---|---|---|---|
| Distribution transaction (`core/tree/payout.c`:150-155; `spec/exit.md`:281) | Funding output | **His** (high) | 1242/1:351-367 draws exactly this; no LSP output (:332) |
| Tree payout of an output into a child fixed node (`payout.c`:161-170; `exit.md`:282) | Output of the root or a fixed node | **His** (medium-high) | Timeout-sig-tree output (1242/1:279, :971); inverted (:351). Amounts: capacity plus an equal share of the rest (1143/26:14-15; 1242/1:383) |
| **None** on the leaf kickoff's output into the leaf transaction (`payout.c`:177; `exit.md`:283; D2-13R; owner Q1) | Output into the leaf transaction | **Departs** (medium-high). The leaf transaction is not a state transaction (no decrementing nSequence, never replaced, 1242/1:599-600), so this output is a timeout-sig-tree output and 351 gives it a payout | Our choice (Q1), as #508 |
| Channel payout (`payout.c`:171-172; `exit.md`:284) | Channel output | **His** (high) | 1242/1:419-442, :615 |
| Spare payout (`payout.c`:174-175; `exit.md`:285) | Spare-liquidity output | **His, adapted to K = 1** (high): "split among clients" with one client pays it all to the one member | 1242/1:615; 1143/26:14 |
| Spare's host path, 144 blocks after the leaf confirms (`exit.md`:285) | Spare-liquidity output | **His drawing** (1242/1:723, `or(L&CSV)`) | The protection he pairs with it, the poison (1242/1:236-237), does not exist here; harmless only because nothing is ever sold from a K = 1 spare (02 C-1, RL-C8) [I] |

**Adaptations that do not change where payouts sit.**
- **No timed layer at all** (decision 9). He makes leaves state transactions (1242/1:599). This is the real departure, and it is recorded (`03-timed-levels.md` TLV-1).
- **K = 1**, against "If there is only one client, such a construction is pointless" (1242/1:452) (`02-liquidity-sales.md`:93).
- **nSequence 1 on fixed nodes and payouts**, where his non-state transactions "do not have a relative timelock" (1242/1:973). The pin defence (owner decision 3, `safety-rule.md` C8); it changes timing, not placement.
- **The fee at R pre-paid inside the tree, plus a P2A on every node.** This matches 1143/13:7-11 (non-zero, endogenous, host-paid). 1143/13:15-25's warning against P2A applies to **state** transactions, and there are none here [I].

**Is #215 option (a) consistent with him, given that his leaf is a state transaction and ours is not?** **Yes, for today's tree.** Confidence: medium-high.
- **Why :692 does not apply.** The rule that removes the payout is tied to the child being a state transaction: the kickoff output "***MUST*** be consumed by the latest state transaction for that output, and the state transactions would have the timeout branch anyway" (1242/1:692). Our leaf transaction is the only version there will ever be.
- **What the payout competes with.** At E it competes only with that fixed child, which is exactly what every other payout in a timeout-sig-tree does (1242/1:351). The child has nSequence 1 (`DESIGN-2-BUILD.md`:67), so if the host confirms the leaf kickoff at E − 1 the payout races it for one block. At K = 1 that is harmless: the payout pays the capacity plus the spare, at least the balance. In 02 at K > 1 it matters only for a member above coverage, whom 02's deadline (02:245) already makes publish first. The race grows to the whole relative lock only when the child becomes a timed state (5.2).
- **What the reviews got wrong.** #215's own reasoning (revkicka M2 and revkickb M2 on irrevocability) holds, but it only matters once something under the output can change.
- **Today's freeze is our own.** The coinless freeze that #215 fixes (verifyscope M2) arises only because Gazpacho, unlike his timeout-sig-tree, left this one output without its payout.
- **Option (d) does the same.** Dropping the leaf kickoff (#215 4(d)) would also match him: the arity-1 kickoff exists to host a state leaf (1143/16:23-26), and an arity-1 fixed node adds nothing.

**Consequences for the records.**
- **#215.** Its `[DEVIATION]` tag on (a) should become "restores the designer's timeout-sig-tree rule (1242/1:351, :971) for a fixed leaf; a deviation only if the leaf ever becomes a state transaction (1242/1:692)". See `D-inversiondeep-3`.
- **PR #220.** D-d2record-3 should change in the same way (`D-inversiondeep-2`). These are text changes, for those PRs, not made here.

---

## 5. The real 1.0 (`docs/full-scope` 02 sales with K > 1, 03 one timed layer at the leaf, 04 rotation)

### 5.1 Where payouts must sit to follow him

| Output in the real 1.0 | Follows him if | Today's docs [V] | Status |
|---|---|---|---|
| Funding | Distribution transaction | `exit.md`:281 | ✓ |
| Outputs of fixed levels above the leaf (all of them, 03 TLV-1) | A payout at every output | `exit.md`:282 | ✓ (1242/1:971 with :351) |
| 02 (fixed K > 1 leaf, chained sales): the leaf kickoff's output | A payout (it is a timeout-sig-tree output while the leaf is fixed) | 02:112, C-16 (a) | ✓ as written; the "deviation" framing should go (6) |
| 02: channel outputs, stock S_k, every new channel and change stock of a step | A payout on each, signed in the step's round | 02:108-109 | ✓ (1242/1:802, :826) |
| 02: no poison on chain steps | No poison where nothing is replaced | 02 C-2 | ✓ (poison is for replaced DW states only, 1242/1:828) |
| 03 (timed leaf): every output of every version, and every step under it | A payout on each, signed with that version or step | 03:71 | ✓ (1143/26:11; 1242/1:802) |
| 03: outputs of a replaced version | Poison, one per output | 03:72, TLV-3 | ✓ (1242/1:828) |
| **03: the leaf kickoff's output (now a real kickoff)** | **No payout** in his construction | **Not mentioned in 03** | **Gap**: 02's C-16 payout at E would carry over silently and race the relative lock (5.2); 5.4 replaces it by a floor with nSequence d_max + W, or none, and gives nSequence W to every end-date payout under the leaf whose output a pre-signed non-channel transaction also spends (sub-factory outputs, stocks) |
| 04: release R_m on the output into m's leaf kickoff, lock time 0 | His cooperative-exit signature (1242/1:396-398) | 04:51 | ✓ |

### 5.2 How the leaf state's payouts are replaced when the state advances

In his construction a payout is **never** replaced or revoked. What is replaced is the **state transaction** it hangs off:
1. **A new version brings new payouts.** It is a new state transaction, with lower nSequence (1242/1:87, :98), new outputs, and new payouts signed in the same round (1242/1:802, :826).
2. **The old version's payouts stay valid, but only if the old version confirms.** The old version loses the race to the newer one by nSequence (1242/1:98, :662).
3. **If an old version confirms anyway, the poison fires at once.** It pays the members before E, while the old payouts wait for E (1242/1:236-240, :828).

From E both the old version's payouts and its poisons pay only members, never the host [I]. So the payouts **on the leaf's own outputs** follow the newest state, because they hang below the replaceable transaction. The payouts **above** it (the funding's, an upper state's) do not: they pay the creation split, and the designer accepts that as limited coverage (1242/2:244-249, :315-341). Creation-time payouts above replaceable states are inherent to his inversion (revinvb M1).

**Why a payout at E on a kickoff output is different** (revkicka M2, revkickb M2; revinva M1, revinvb H1):
- **It cannot be replaced.** Re-signing adds a second valid spend and revokes nothing; no poison spends the kickoff's output.
- **That alone is not the hazard**, since the funding's payout cannot be replaced either. The funding's payout competes with the root kickoff, which has no relative lock, so anyone who wants the tree published can publish it before E.
- **The hazard is the race with the child's relative lock.** The only other spends of a kickoff output are the state versions, valid only nSequence blocks after the kickoff confirms (up to 432). A payout valid at E wins whenever the kickoff confirmed less than that before E, and the host chooses when it confirms. Then the payout pays the **creation** split however the newest version stands, and no fee can make the newest version valid sooner.
- **The designer's reason (1242/1:692) is redundancy:** "the state transactions would have the timeout branch anyway". In his tree no transaction spends the kickoff output except a state, so the race never arises: a late kickoff costs a member time, never money.

A payout on a kickoff output is therefore safe only if it cannot become valid before every version can: the relative-lock floor of 5.4 [I].

### 5.3 The coinless frontier at the kickoff above a timed leaf

**Case.** The host publishes the path down to the leaf kickoff (now a real kickoff) and stops, and the newest version is stuck: a fee spike, a coinless member, the version's pre-paid fee at R.

**What the designer relies on:**
- **The poison threat.** "once it sees the Decker-Wattenhofer kickoff transaction, the LSP has a strong incentive to ensure that the latest, unpoisoned state is confirmed" (1242/1:240).
- **Fees that rise with each version** (1143/13:13).
- **Pressure from above.** The inversion forces publication before the end (1242/1:703).
- **A coin for large balances.** Clients holding more than their coverage keep one (1242/1:263-266; 1242/2:327-341).

**What that leaves for a coinless member in Gazpacho:**
- **In version 0 the threat is empty.** There is no older version to publish, so the poison cannot be used.
- **In a spike a member cannot use the threat anyway.** It cannot publish an older version either (same fee problem as the newest).
- **What protects the money: no host-alone path.** 02 C-1 and 03:84 leave no host-alone path below the kickoff. Nothing below it pays the host without the members, so the outcome is a **delay, not a loss**: the funds wait until fees fall to the version's pre-paid rate, and then the newest version and its payouts follow [I].
- **The delay can be very long.** At R = 0.1 sat/vB a coinless member waits until blocks clear down to about the minimum relay rate (`EXIT-FEES.md`:13), and the member's own outputs do not exist until the version confirms. This is the same freeze #215 fixes for today's tree.

### 5.4 The right fix there

**Options.**
- **(a) A payout at E on the kickoff output** (02's C-16 payout carried unchanged into 03). **Unsafe** (revinva M1, revinvb H1). It races the relative lock of 5.2. Failing case: K = 2, A and B, B the host's sockpuppet. A buys room in version 1 and, holding a reserve coin as C-5 allows, is credited above its creation share. The host stalls A's cooperative exit, confirms the kickoff at E − 100, and the newest version (nSequence 144) cannot be valid before E + 44. At E, B broadcasts the payout and bumps it. A receives its creation share; the excess goes to B's side, that is, the host's. A's coin cannot help.
- **(a′) A floor payout with its own relative lock.** The same payout, signed at creation, with lock time E **and** input nSequence **d_max + W**: the oldest version's delay d_max = step × (states − 1), plus a margin W ≥ step, a factory term (default W = step: 576 blocks for 4 states at 144; BIP68 limits the whole lock, d_max + W ≤ 65,535, or d_max + 1 + W ≤ 65,535 with 03's proposed +1 of 5.5). It is valid only from max(E, h_k + d_max + W), h_k being the kickoff's confirmation height.
  - **No race.** Every version is valid by h_k + step × (states − 1), so a member with a coin always has at least W blocks (by default one step, the designer's own margin between states, 1242/1:100) to confirm the newest before the floor can be. For the version's **own outputs**, a late kickoff, at E − 100 or after E, costs time, not money. This holds wherever the kickoff confirms, unlike a fixed later lock time (below). Credit held in **chain steps** under the version needs the stock-payout lock below (revinva R2-M1, revinvb H2).
  - **It is still a floor.** If no version confirms within that window (a coinless member in a spike, version 0), the floor pays every member its creation split, and the member can bump it from its own output (one parent, one child, TRUC). The freeze ends at most d_max + W after the kickoff, not at an unknown fee level, **while no version confirms**. If the host confirms the version at the last block before the floor, then the sub-factory's first transaction and each step at the last block of its window, each level adds up to W before the end-date payout below it can pay a coinless member: at worst about d_max + (L_max + 3)·W after the kickoff (the version, the first transaction, L_max steps and the last payout's lock). For 4 states at 144, W = 144 and max_chain 6 that is about 1,700 blocks, some 12 days, not 576 blocks (4 days) (revinva R3-L1). It is still bounded, and the host pays for every confirmation in it.
  - **It stays inside his ordering.** It behaves like one more, oldest state in the countdown that pays the members (compare 1143/16:288-291, where the host's path is "a little later than" the burn) [I].
  - **Cost.** No funding; one more pre-signed transaction per leaf kickoff. It departs from 1242/1:692 and from `safety-rule.md` C8's nSequence 1 on payouts (C8 must gain an exception for this one output).
- **(a′), below the version: nSequence W on every end-date payout whose output a pre-signed non-channel transaction also spends.** The rule is stated by the child, not by the output's name (revinva R3-M1). Under a timed leaf, the payout at E on an output O carries input nSequence W instead of 1 whenever O is also spent by a pre-signed transaction other than a channel's. That covers:
  - **each sub-factory output** of the version (03:21), spent by the sub-factory's **first transaction**, which creates the channels and S₀ (03:72); its payout is 03's "Payout at E of each new output of version v" (03:71);
  - **each stock S_k** (S₀ created by the first transaction, each later S_k by a step, 02:109), spent by the step P_{k+1};
  - **any further intermediate output** a later design adds between a version and the channels.

  Such a payout is valid only from max(E, h(O) + W). Its competing child (the first transaction, or P_{k+1}) has nSequence 1, so it is valid W − 1 blocks before the payout, wherever O confirms, after E included. **Channel outputs keep nSequence 1**: a channel's own close pays its members in full, so nothing races there. **The version's own host stock** keeps nSequence 1 too: its only pre-signed competitor is the next version, which spends the kickoff output, not the stock.
  - **Why this and not a longer deadline.** The alternative (revinva R2-M1 (i), revinvb H2 (i)) extends rule 2: a member with step-held credit must have the kickoff confirmed by E − d_newest − (L_m + 1)·A − M, so that the version and its whole chain confirm before E. That is (a‴)'s early exit again, d_newest + (L_m + 1)·A blocks before E (up to about three days), for every member under the kickoff, even when the host behaves. The relative lock keeps (a′)'s property, no early exit, and protects every depth of chain with one rule.
  - **Cost.** Nothing in funding. A second exception to C8's nSequence 1, for these payouts only and only under a timed leaf. A coinless member's payout comes up to W blocks later per level after a host-paced chain (the bound of the floor bullet above). 02's fixed leaf is unchanged: there no transaction above the chain can be forced past E by more than its one-block locks, and 02's deadline (02:245) covers the chain.
  - **Pinning.** A lock of W ≥ 1 keeps these payouts out of the mempool while their parent is unconfirmed, the property nSequence 1 exists for (`safety-rule.md` C8), so they cannot take the parent's child slot. Once valid they conflict with the step on one output, the existing keyless-anchor case (to be confirmed by the pin check, pinval P2).
- **(a″) A fixed later lock time,** E_f = E + step × (states − 1) + margin (revinvb's fix (i)). Safe only if the kickoff confirms by E_f − step × (states − 1). The payouts on the parent outputs at E push the host to confirm it before E, but nothing stops a kickoff confirming after E when nobody published the parent payout. (a′) has no such gap, so (a″) is not recommended.
- **(a‴) A payout at E plus a member deadline** (revinva M1's rule 4, revinvb's fix (ii)). Every member above the floor must have the newest version confirmed before E: publish the kickoff by E − d_newest − (path)·A − M, and, for credit held in chain steps, E − d_newest − (L_m + 1)·A − M. Workable, but it forces such a member (and everyone under that kickoff) out that many blocks before E even when the host behaves. (a′) with the stock-payout lock gives the same protection without the early exit.
- **(b) The designer's placement: no payout on that output.** Coverage must then count the frontier as 0 for a coinless member, since a version that cannot confirm pays nothing by E. That is 02's own C-16 (b), under which every credit needs a reserve coin, so no coinless member could be sold anything.
- **(c) Fee-laddered versions.** Sign each version at several fee rates, all with the same nSequence (1143/13:13; the multi-version idea of 1143/21:21). This bounds the freeze only up to the top rate, multiplies the signing, and spends the host's stock on fees. Like #215 (c), it is a mitigation, not a fix.
- **(d) A member-keyed output on each leaf version** (coinlesscheck F1 (a), rated there the safest). A small output to each member's own key in every version, so a coinless member can CPFP the newest version from it (one parent, one child), the designer's pattern for the poison ("any client can trivially CPFP", 1242/1:238).
  - **No deviation.** Nothing spends the kickoff output except the versions.
  - **It helps before E too:** once the kickoff is on chain (the host stalled after publishing it), a coinless member can confirm the newest version during a spike mid-term, which no payout at E does. It does not help the member publish the kickoffs above it; those still need the host or a coin.
  - **Limits.** It is bounded by the output's value: the bump it can pay is fixed when the version is signed. Each version grows by one output per member (43 vB each), and the value, sized at a stated spike rate, comes from the stock.

**Recommendation: (a′) together with (d), for the owner to confirm with 03 (`D-inversiondeep-4`).** They are complementary: (d) lets a coinless member confirm the newest version at any time up to its output's rate; (a′) guarantees the creation split, less fees bumped from the member's own output up to its value, a bounded time after the kickoff. If the owner wants no deviation, (d) alone is the fallback, with coverage then counting the kickoff frontier as 0 above (d)'s rate. Until the owner accepts (a′), #215's fail-closed rule governs: "1.1.0 [now: 1.0 once sales arrive] MUST NOT sign a payout on an output whose split a later state can change, unless that payout can be revoked or ordered" (`KICKOFF-PAYOUT.md`:140 at `e7243879`). (a′) is the "ordered" case, and adopting it amends that rule rather than breaking it.

**(a′), with the stock-payout lock, holds only together with four rules:**
1. **Coverage counts the floor's frontier in every version.** A version that re-splits the stock may raise a coinless member's capacity above what the floor pays it only with the member's reserve coin (C-5). This caps a coinless member's protected credit at its equal creation share of the leaf's stock: the designer's own limit for a coinless client (1242/1:260, "`B` only gets 20 units").
2. **The member above the floor has deadlines, and a coin sized for them.** Its wallet must have the kickoff confirmed before E (02's deadline E − (n + L + 1)·A − M, counted up to the kickoff; after it the parent payouts at E would pay the creation split). Then, whenever the kickoff confirms:
   - the newest version **buried M deep** before h_k + d_max + W, a window of d_max + W − d_v − M ≥ W − M blocks;
   - its sub-factory's first transaction buried M deep before h(O) + W, O being the sub-factory output, a window of W − 1 − M blocks;
   - each chain step P_{k+1} of its own chain buried M deep before h(S_k) + W, a window of W − 1 − M blocks.
   - **M** is at least the reorg depth the wallet assumes (revinvb N2): a transaction confirmed within M of its deadline can be reorged out and replaced by the floor or a locked end-date payout.
   - **Fee spikes.** The host chooses h_k, for example at the start of a spike. C-5's reserve coin must therefore be sized to confirm the version, its sub-factory's first transaction and every step of the member's chain, each within W − 1 − M blocks, at the rate C-5 states; the wallet shows that rate. A spike above it for longer than the window costs the excess: that is the limit of the protection, stated on the join screen, and the reason W is a term (a longer W widens every window, and delays a coinless member's floor by the same amount) (revinva R2-L1).
   - After its first deadline the wallet refuses any sale or version that would put it above the floor (fail closed).
3. **The host's deadline includes the maximum delay.** `host_force_by` must leave room for the **maximum** Decker-Wattenhofer delay plus margin before E, as 1143/21:9 ("+ maximum Decker-Wattenhofer delay") requires, and the host must publish every un-exited leaf kickoff by then. A host that misses it risks its sides through the payouts on the newest version's outputs from E; with (a′) it no longer risks them to the floor unless it also leaves every version unconfirmed for a whole step.
4. **The poison is unchanged** (03 TLV-3). It covers old versions; the floor covers stalls.

**Tests to write first** (they fail until (a′) is built; regtest):
- **RIP-1:** K = 2, B the host's sockpuppet; the host confirms the leaf kickoff at E − 100; A holds a coin and is credited above the floor in version 1. A's wallet confirms version 1 within its window; assert the floor is refused as non-BIP68-final until h_k + d_max + W, version 1's txid confirmed, and A's exact balance paid by version 1's outputs.
- **RIP-2:** as RIP-1 but A waits past its window: assert the floor confirms and A receives exactly its creation share (the loss is exactly the excess, and the wallet had refused further credit after its deadline).
- **RIP-3:** coinless member, version 0, fee spike: assert the floor confirms at h_k + d_max + W with the member's own-output child, with exact amounts.
- **RIP-3b (host-paced chain):** coinless member C in a sub-factory with a chain of L_max steps; the host confirms the version at h_k + d_max + W − 1, then the first transaction and each step at the last block of its window. Assert the end-date payout C depends on is refused as non-BIP68-final until its h(O) + W, confirms with C's own-output child no later than h_k + d_max + (L_max + 3)·W, and pays C its exact share (revinva R3-L1).
- **RIP-4:** K = 2, B the host's sockpuppet, version 0 current; A bought room through P₁ (its excess is in P₁'s channel) and holds a coin. The host confirms the kickoff at E − 100, so version 0 confirms only after E. Assert: S₀'s payout is refused as non-BIP68-final until h(S₀) + W; A's P₁ confirms within its window (exact txid); A's exact balance is paid by P₁'s channel and payouts; B receives only its share of S₁'s payout. A variant with A waiting past h(S₀) + W asserts that S₀'s payout wins and A receives exactly its share of S₀ (the loss is exactly the excess).
- **RIP-5 (sub-factory level):** K = 2 inside a sub-factory, B the host's sockpuppet; A bought room through P₁ from S₀ and holds a coin. The host confirms the kickoff at E − 100, so version 0 confirms only after E, at height h. Assert: the sub-factory output's payout at E is refused as non-BIP68-final until h + W; A's wallet confirms the sub-factory's first transaction and then P₁ within their windows (exact txids); S₀'s payout is refused until h(S₀) + W; A is paid its full balance by P₁'s channel and payouts, and B only its share. A variant with the sub-factory output's payout built at nSequence 1 must fail (B's payout confirms first and A receives only its creation split), showing the test detects the race (revinva R3-M1).

This rests on the [I] marks of 5.2 and 5.3, and is for the owner to confirm with 03. The first draft of this note recommended (a) and said its irrevocability "cannot hurt anyone"; that was wrong for a member above coverage with a coin (revinva M1, revinvb H1).

### 5.5 What must change in 02 and 03

- **02 C-16 (02:328).**
  - Keep (a) for 02's fixed leaf. Re-ground it: for a fixed K > 1 leaf (02 has no timed layer), the leaf kickoff's output is a timeout-sig-tree output, so the payout is the designer's rule (1242/1:351, :971), not a departure from Q1's reading of him.
  - State that it stays safe under later sales **only** because of 6.3's coverage, C-5 and 02's member deadline (02:245). Re-signing never revokes it (revkick M2), and none is needed. The race it has is one block (the leaf transaction's and each step's nSequence 1), which that deadline already covers.
  - Add to C-16's revisit trigger: "when 03 makes the leaf a state transaction, the payout at E becomes unsafe (it races the relative lock); 03 replaces it by the floor of INVERSION-PLACEMENT 5.4 (a′), or none".
- **02 6.3 (02:221-247).** No change in substance. Its table already counts the leaf kickoff's frontier. Add one line: the frontiers are fixed at creation and never move with a sale (1242/2:244-249).
- **03 section 4 (03:66-74).** Add a row for **the floor on the leaf kickoff's output above the timed leaf**: input that output, key path; outputs as 02's C-16 payout (the creation split); lock time E; **nSequence d_max + W** (W a term, default one step); signed at creation, never re-signed; a deviation from 1242/1:692 and from C8's nSequence 1, under `D-inversiondeep-4`'s four rules. If (d) is adopted, add each member's keyed output to the state transaction's outputs.
- **03 section 4, end-date payouts below the version.** State the rule by the child: under the timed leaf, the payout at E (03:71) on any output also spent by a pre-signed transaction other than a channel's carries nSequence W, not 1 (5.4). Today that is each sub-factory output (spent by the first transaction, 03:72) and each stock S₀, S_k (spent by P_{k+1}); channel outputs and the version's own host stock keep nSequence 1. Split 03:71's row in two so the builder cannot sign the locked ones at 1. 02's table row (02:109) stays as it is for fixed leaves.
- **03's last version, nSequence 0 (recorded, not fixed here; revinvb L3, revinva R2.1).** 03's formula step × (states − 1 − v) gives the last version nSequence 0: a pre-signed transaction with no relative lock, the case C8's nSequence 1 forbids, which could sit in the unconfirmed kickoff's only TRUC child slot (sibling eviction weakens this pin but does not remove it; pinval P3). Proposed for 03: step × (states − 1 − v) + 1, so d_max becomes step × (states − 1) + 1 and the floor's nSequence d_max + W moves with it.
- **03 section 4, the parent outputs.** The payouts on the outputs **above** the leaf kickoff stay at lock time E with nSequence 1. They are what pushes the host to confirm the kickoff before E (1242/1:703-704).
- **03 section 4, coverage.** Coverage must be computed over every frontier of every live version, the floor included.
- **03 deadlines (its exit-time text, 03:126, and TL-8).** The host's deadline must include the **maximum** delay (1143/21:9); the member's deadline is rule 2 of 5.4.
- **03 section 5, two new paths.**
  - "Host confirms the leaf kickoff late (E − 100, or after E)": each version still matures at least W before the floor, and the sub-factory's first transaction and each chain step W − 1 before the payout on the output they spend; a member above the floor confirms the newest version, its first transaction and its own chain within those windows (RIP-1, RIP-2, RIP-4, RIP-5); a coinless member is paid within the bound of 5.4 (RIP-3, RIP-3b).
  - "A member publishes the leaf kickoff late": with (a′) this costs the host nothing it would not lose anyway; the host confirms the newest version within the step before the floor. Its duty is to publish every un-exited leaf kickoff by its deadline (rule 3).
- **03 status paragraph (03:5).** "Every level above it stays fixed, as the designer allows" is right. Add that those fixed levels keep their payouts at every output (1242/1:971 with :351). Only the leaf kickoff changes nature.

---

## 6. What to change now, so that nothing built today blocks the real design

**Code: nothing now.**
- `core/tree/payout.c` already puts payouts where 4 says the designer would on a timeout-sig-tree, except the leaf kickoff's output (`payout.c`:177), which is #215's decision.
- When #215 is built, classify each output by **its child**, not by its position ("the leaf kickoff's output"): a child with a relative lock of at most 1 (fixed) gets a payout at E; a child that is a replaceable state (relative lock above 1) gets the floor of 5.4 (a′) only where its four rules are enforced, and otherwise none. The output kind `GZ_OUT_STATE` (`core/tree/include/gazpacho/tree.h`:171) names the output into the leaf transaction, which today is not a state transaction. When 03 lands, that kind will cover a true state input, and the rule should then be stated in terms of 5.4 [I].

**Docs, for the PRs that own them (not edited here):**
- **`DESIGN-2-BUILD.md`:50** ("At every output of the tree", 1242/1:351): add "for the fixed (timeout-sig-tree) levels and the funding (1242/1:971); not on Decker-Wattenhofer kickoff outputs (1242/1:692)".
- **PR #220, `DESIGN-2-BUILD.md` 2.4a (lines 224-227 at `c00fdcb7`) and D-d2record-3 (line 260).** Payouts on outputs into fixed nodes are the designer's timeout-sig-tree rule. The departure is the absence of timed levels (decision 9). Change D-d2record-3 from `[DEVIATION]` to a match, or to `[UNCLEAR]` until the owner reads this note. This is qr220 round 2's dependency list, items 1 to 6.
- **PR #215, `KICKOFF-PAYOUT.md` 2 and 9 (at `e7243879`).** For today's fixed leaf, option (a) restores 351's rule. Its departure is from Q1 and #508, not from the designer. Its line 140 ("MUST NOT sign a payout on an output whose split a later state can change, unless that payout can be revoked or ordered") stands and governs until the owner accepts `D-inversiondeep-4`; 5.4 (a′) is the "ordered" case. #215 should also record that its payout becomes a race once the leaf is timed, so the builder's rule above keys on the child's relative lock.
- **psconform, section 2 row "Inversion shape".** Scope it: "a payout at each output of the fixed (timeout-sig-tree) levels and the funding (1242/1:351, :971); none on Decker-Wattenhofer kickoff outputs (1242/1:692)".
- **`02-liquidity-sales.md` and `03-timed-levels.md`:** as in 5.5.

**Nothing built today blocks the real design:**
- The distribution, the fixed-level payouts, and the channel and spare payouts all keep their place when sales and a timed leaf arrive (5.1).
- The only payout whose nature changes is the one #215 and C-16 add on the leaf kickoff's output. When the leaf becomes timed it must change form: from a payout at E to 5.4's floor with nSequence d_max + W (or none); under a timed leaf, every end-date payout on an output also spent by a pre-signed non-channel transaction (each sub-factory output, each stock) likewise takes nSequence W. It is signed per factory, so a new factory simply signs the new form; nothing already signed has to be revoked.

---

## 7. Decisions, tagged

- **D-inversiondeep-1** `[OPTIONS] Which definition of "kickoff" decides where payouts go — designer: a kickoff is the parent of a state transaction and begins a Decker-Wattenhofer close (1242/1:82, :602); Gazpacho and upstream call every fixed node a kickoff (DESIGN-2-BUILD 1.2) — options: (a) the designer's definition; (b) our label — choice: (a) for every placement question, since his placement rules (1143/26:11; 1242/1:692) are stated in his terms; our fixed nodes are timeout-sig-tree nodes (1242/1:971), where 1242/1:351 applies — revisit if the designer describes an inverted kickoff-only tree differently.`
- **D-inversiondeep-2** `[UNCLEAR] Do today's tree payouts depart from the designer — designer: a payout at each output of a timeout-sig-tree (1242/1:351) and a root timeout-sig-tree above the timed part (1242/1:971); none on Decker-Wattenhofer kickoff outputs (1242/1:692; 1143/26:11) — reviews: revkicka/b M1 and qr220 M1 say every one departs; psconform says 351 applies everywhere — options: departure; match; match for fixed levels only — choice: a match for the funding and fixed levels, medium-high confidence; the real departure is having no timed levels (owner decision 9); D-d2record-3 and DESIGN-2-BUILD:50 to be reworded (6) — revisit if the designer comments, or when a timed layer is specified (03).`
- **D-inversiondeep-3** `[OPTIONS] PR #215 option (a) against the designer — designer: a payout at each timeout-sig-tree output (1242/1:351); none on a kickoff output consumed by a state transaction (1242/1:692) — today: the leaf transaction is fixed (never replaced, nSequence 1), so the leaf kickoff's output is a timeout-sig-tree output — options: call (a) a deviation (draft 2 of #215); call it the designer's rule for a fixed leaf — choice: the designer's rule while the leaf is fixed; it departs from owner Q1 and #508 only; it becomes a deviation from 1242/1:692 if the leaf becomes a state transaction (D-inversiondeep-4) — revisit when 03 is specified.`
- **D-inversiondeep-4** `[DEVIATION] A floor payout on the kickoff output above a timed leaf (real 1.0, 03) — designer: none on kickoff outputs (1242/1:692 for the `L & CLTV` branch; for the inverted payout our inference, through 1143/26:11); his remedies for a stalled kickoff are the poison threat (1242/1:240), rising fees per state (1143/13:13) and a reserve coin above coverage (1242/2:315-341) — options: (a) a payout at lock time E (02's C-16 carried over): unsafe, it races the child's relative lock, so a host that confirms the kickoff late makes a member above the floor with a coin lose its excess (revinva M1, revinvb H1); (a′) the same payout with lock time E and nSequence d_max + W (W ≥ one step, a term), valid only W after every version can be, plus, below the version, nSequence W on every end-date payout whose output a pre-signed non-channel transaction also spends (each sub-factory output, spent by its first transaction; each stock, spent by the next step), so each such transaction has a window too (revinva R2-M1, R3-M1, revinvb H2), under four rules (coverage over every version; member deadlines with windows of at least W − 1 − M and a coin sized to them, M at least the reorg depth; host_force_by with the maximum delay, 1143/21:9; the poison unchanged); (a″) a fixed later lock time E + max delay + margin: gaps if the kickoff confirms after E; (a‴) lock time E plus a member deadline including nSequence and the chain depth (E − d_newest − (L_m + 1)·A − M): safe, but forces members above the floor out up to about three days before E; (b) no payout, that frontier counted 0, so every credit needs a reserve coin (02 C-16 (b)); (c) fee-laddered versions; (d) a member-keyed output on each version so a coinless member can bump the newest (coinlesscheck F1 (a)), no deviation, bounded by its value — choice: (a′) together with (d); (d) alone if the owner wants no deviation. Owner question: accept a floor with its own relative lock on that one output (a departure from 1242/1:692 and from C8's nSequence 1), and nSequence W on those end-date payouts under a timed leaf (two departures from C8's nSequence 1), in exchange for a coinless member being paid, in any fee market, at most d_max + W after the kickoff if no version confirms, and at most about d_max + (L_max + 3)·W if the host paces the version and a chain (about 1,700 blocks, some 12 days, for 4 states at 144, W = 144 and a chain of 6), and for members above the floor needing no early exit? Also: the value of W (longer windows for members with coins against a longer wait for coinless ones)? Until the owner accepts, #215's fail-closed rule (KICKOFF-PAYOUT.md:140) governs — revisit if 03 is not built, if the coverage cap on re-splits proves too tight on signet, or if RIP-1 to RIP-5 fail.`
- **D-inversiondeep-5** `[CRITICAL] (for the real 1.0; nothing in 1.0.0) Creation-time payouts and later states — designer: creation-time payouts above replaceable states are inherent to his inversion (the funding's and every upper state's, 1242/1:351-367; 1143/26:11, :14-15), fixed at signing (1242/2:244-249, :717), and he accepts what they pay as limited coverage (1242/2:315-341); he puts none on kickoff outputs, for redundancy (1242/1:692), and so never meets the race with a child's relative lock — options: (a) a member's safety from coverage over every frontier plus its own coin and deadline above coverage, and no payout that can become valid before the child state it competes with; (b) re-sign payouts in every round (rejected: a second signature does not revoke the first; revkicka M2, revkickb M2) — choice: (a); every member wallet MUST refuse credit above the least that any payout on its path pays it, unless it holds its own reserve coin and keeps its deadline (02 C-5, extended to every version in 03), and no payout may become valid less than W blocks after the pre-signed transaction it competes with becomes valid, wherever that transaction can be forced to confirm after E: the floor above a timed leaf (nSequence d_max + W) and, under it, every end-date payout on an output that a pre-signed transaction other than a channel's also spends (nSequence W: each sub-factory output, each stock, any intermediate output), stated by the child and not by the output's name (D-inversiondeep-4 (a′); revinva R3-M1) — revisit if a timed layer above the leaf is ever proposed.`
- **D-inversiondeep-6** `[UNCLEAR] The stock's host-alone CSV path under the inversion — designer: still drawn as or(L&CSV) after the inversion (1242/1:723, :815), protected by the poison valid before the CSV (1242/1:236-237); but "LSP-unilateral L outputs are split among clients" (1242/1:615) — ours: kept for K = 1 spares (exit.md:285), removed for K > 1 stocks and the timed leaf (02 C-1; 03:84) — options: keep everywhere; remove everywhere; as now — choice: as now; with K = 1 nothing is sold from the spare and its payout is to the one member — revisit if the owner keeps K = 1 spares above their minimum (04 RL-C8).`
- **D-inversiondeep-7** `[UNCLEAR] Pre-inversion leftovers in 1242/1 — designer: the LSP reaps "via the L & CLTV branch" (1242/1:696, :868) after adopting the inversion (:615) — options: read as design 1 leftovers; read as a host path that coexists with the inversion — choice: leftovers, as DESIGN-2-BUILD D2B-17 already reads :868 (fail closed: no host-alone timeout anywhere) — revisit if the designer says otherwise.`

---

## 8. Changes after review (revinva and revinvb on head 71a31eda)

Both reviews found sections 1 to 4 and D-inversiondeep-1, 2, 3, 6 and 7 accurate; those stand. Both NACKed the real-1.0 floor.

| Finding | What it said | Change | Where |
|---|---|---|---|
| revinvb H1, revinva M1 | A floor payout at E on the kickoff above a timed leaf races the leaf's relative lock: a host confirming the kickoff late lets the floor win before the newest version can be valid, so a member above the floor with a reserve coin loses its excess. "Does no harm" was false | The payout at E is now option (a), marked unsafe, with the failing case. Recommended instead: (a′), the same payout with nSequence step × states, valid only a step after every version can be. A fixed later lock time (a″) and a member deadline at E (a‴) are listed and compared. Four rules, a member deadline among them. Tests RIP-1 to RIP-3. "Cannot hurt anyone" and "does no harm" withdrawn | 0, 5.2, 5.4, 5.5, 7 (D-4) |
| revinvb M1 | D-inversiondeep-5 and 5.2 said the designer keeps payouts only below replaceable states; his funding and upper-state payouts are above them, contradicting 5.1. "revisit never" | D-5 rewritten: creation-time payouts above replaceable states are inherent; safety is coverage over every frontier plus a coin and deadline above it; what sets a kickoff output apart is the race with the child's relative lock. 5.2's last part, 3.1's "How amounts are fixed" and 3.3's last row reworded. "revisit never" dropped | 3.1, 3.3, 5.2, 7 (D-5) |
| revinvb M2, revinva L2 | The non-deviating option, a member-keyed output on each leaf version (coinlesscheck F1 (a)), was missing; the floor only ends the freeze at E | Added as option (d), with its cost and limits; recommended together with (a′) as complementary (before E and at E); (d) alone is the no-deviation fallback | 0, 5.4, 7 (D-4) |
| revinvb L1 | 03's change list lacked: parent payouts kept at E; a TL row for a late kickoff by the host; a TL row for a late kickoff by a member, with the host's duty | All three added | 5.5 |
| revinvb L2 | "Never replaced" omits today's one-block relative lock (nSequence 1) | Stated in 0 and 4: a one-block race, harmless at K = 1, covered by 02's deadline at K > 1 | 0, 4 |
| revinva L1 | Rule 2 cited 1143/21:7-9 for the "current" delay, but :9 says "maximum"; it pointed at 03 TLV-2, which is a timing decision | The host's deadline now uses the maximum delay (1143/21:9); the 03 pointer is to its exit-time text (03:126) and TL-8 | 0, 5.4 rule 3, 5.5 |
| revinva L3 | D-4 softened #215's "MUST NOT" (`KICKOFF-PAYOUT.md`:140) without recording the conflict | Stated: #215:140 governs until the owner accepts D-4; (a′) is its "ordered" case | 0, 5.4, 6, 7 (D-4) |
| revinva N1 | Section 6's code guidance said "decide by whether the child can be replaced", then D-4 put a payout on exactly such outputs | Rephrased: classify by the child's relative lock; a fixed child gets a payout at E; a replaceable child gets (a′) only where its rules are enforced, otherwise none | 0, 6 |
| revinvb N1 (first) | Line 7 should cite the 3.3 row showing the funding output is not a state output | Added | Disagreement paragraph |
| revinvb N1 (second) | 3.1's row "Outputs of state transactions" should note those payouts sit above the replaceable leaf | Added | 3.1 |

### Round 2 (revinva and revinvb on head dc75c1f9)

Both reviews accept the floor (a′) and find that its nSequence exception does not reopen C8's pin (subject to the pin check). Above, "step × states" is now written d_max + W with W ≥ one step a term; with the default W = step it is the same 576 blocks.

| Finding | What it said | Change | Where |
|---|---|---|---|
| revinva R2-M1, revinvb H2 | Under a timed leaf, room bought through chain steps still races: if the version confirms after E, each stock's payout at E and the step spending it become valid in the same block, a fee race a sockpuppet can win. Rule 2 counted only to the kickoff, so "a late kickoff costs time, not money" was false for step-held credit | Fix (ii) chosen: under a timed leaf every stock payout (S₀ and each S_k) carries nSequence W, so each step has W − 1 blocks after its parent confirms, wherever that is. Fix (i), the longer deadline, is recorded as (a‴)'s early exit and rejected because it forces every member above the floor out up to about three days before E. "Costs time, not money" scoped to the version's own outputs, and to step-held credit only with the stock lock and a coin confirming within its windows. Test RIP-4 added. D-4 (options, owner question) and D-5 (the MUST now covers stock payouts) updated | 0, 5.4, 5.5, 7 |
| revinva R2-L1 | The one-step window is short in a fee spike the host can time, and a reorg near its end can let the floor in | The margin is now a term W (≥ one step, ≤ 65,535). Windows stated as d_max + W − d_v − M (version) and W − 1 − M (each step). C-5's coin sized to confirm the version and the member's chain within them at its stated rate; a longer spike costs the excess, stated as the protection's limit. "Confirmed" means buried M deep | 5.4 rule 2, D-4 |
| revinvb N2 | Rule 2's M must be at least the assumed reorg depth | Stated | 5.4 rule 2 |
| revinvb L3 (also revinva R2.1) | 03's last version has nSequence 0, the pin C8 forbids | Recorded for 03, not fixed here: use step × (states − 1 − v) + 1; d_max and the floor move with it | 5.5 |
| revinva R2-N1 | "however high fees go" overstated | Now "less fees bumped from the member's own output up to its value" | 5.4 |

### Round 3 (revinva on head e5138b99)

revinvb ACKed e5138b99. revinva found the stock lock correct for chains of steps at any depth, late or after E, under spikes and reorgs, and blocked on its scope.

| Finding | What it said | Change | Where |
|---|---|---|---|
| revinva R3-M1 | The lock named only stocks. In 03 each sub-factory output (03:21) is spent by the sub-factory's pre-signed first transaction (03:72), whose payout at E (03:71) still had nSequence 1, so a version confirming after E reopens the fee race one level up | The rule is now stated by the child: under a timed leaf, every end-date payout on an output also spent by a pre-signed transaction other than a channel's gets nSequence W (each sub-factory output, each stock, any intermediate output); channel outputs and the version's own host stock keep 1. S₀ is now said to be created by the first transaction. Rule 2 gains the first transaction's window and coin sizing. 03's change list asks to split 03:71's row. Test RIP-5 added, with a variant at nSequence 1 that must fail. D-4 and D-5 updated | 0, 3.3, 5.4, 5.5, 6, 7 |
| revinva R3-L1 | The coinless bound d_max + W holds only while no version confirms; a host pacing the version and a chain to the end of each window stretches it to about d_max + (L_max + 3)·W, some 12 days for the default terms, not 4 | Bound stated both ways in 0, 5.4 and D-4's owner question; test RIP-3b asserts it for a host-paced chain | 0, 5.4, 7 (D-4) |
| revinva R3-N1 | BIP68's 65,535 limits the floor's whole nSequence, not W | Now "d_max + W ≤ 65,535" (d_max + 1 + W with 03's proposed +1) | 5.4 |
