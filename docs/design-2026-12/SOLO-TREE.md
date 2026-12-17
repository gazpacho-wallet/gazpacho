# The solo tree: a solo member's channel on the last tree transaction

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Specification pass, 2026-12-17, job `solospec`. **SAFE lane** (it changes the tree, the member's checks, the payouts, the exit engine, the channel's commitment and the journal's builder version). Specs and vectors only; no product code. It specifies what the owner approved on 2026-12-17 (question 1, "okay, yes on 1"): **in every new design-2 factory a solo member's channel sits directly on the last tree transaction**, with no leaf kickoff, leaf transaction, spare, kickoff payout or spare payout. A slot's kind is fixed when the factory is created. The same slot shape later takes a shared pair plus a stock.

Sources, read in this order: the designer's posts (section 1); `docs/notes/solo-leaf.md` (#295, ACK) and `docs/notes/shared-leaf-slot.md` (#297, ACK, its sixteen reservations); the second review of #295 (revsolo2, ACK at its fourth round); experiments E1 (job soloe1: PASS, the measured floors) and E2 (job soloe2: two-member slots only, one per last transaction, few mixed layouts); #301 (spare rule 1, whose capacity-mode import glue and bottom-up sizing this reuses).

**What is OPEN and not decided here:** the end-date bid rule in a contest (owner question 7). Its place is `exit.md` 6.4a. The text in force there is the approved rule (i), marked **[OPEN: owner question 7]** (section 5).

Where each rule lives:

| Topic | Normative text |
|---|---|
| Shape, amounts, the receipt floor, the proposal records | `spec/terms.md` 4.2b; `spec/messages.md` 7.2 records 54 and 56 |
| Spend rules, payouts at E, dates, fees, the payout procedure, what goes | `spec/exit.md` 3.1a, 4.4a, 5.10a, 6.4a |
| The channel: its outpoint, its index, its keys, nSequence 1 | `spec/channel.md` 2a |
| C1 to C11 for this tree, the zero-balance gate | `spec/safety-rule.md` 3a |
| Items, tiers, the import's use (the prefix check) | `spec/signing-round.md` 13a |
| The cooperative close | `spec/close.md` 3.2 |
| The builder version, the held payouts, the bundle, backups | `spec/journal.md` 9.4 |
| Vectors | `tools/spec-vectors.py` section SOLO (SOLO-A, -F, -P, -D, -C, -X, -R) |
| Milestone markers | MT-78, MT-79 (`docs/MILESTONE-TEMPORARY.md`) |

## Contents

0. The design in brief
1. Prior art, the designer first
2. Old trees: how each is told apart, and a mismatch fails closed
3. The reservations for shared slots, each proved to leave all-solo bytes unchanged
4. What the vectors fix
5. The end-date bid: where it goes, and the text in force
6. The code: added, changed and deleted, in small PRs, tests first
7. #298, and the code of #247 and #261
8. Decisions
9. What this pass did not do

---

## 0. The design in brief

T1-4 (4 members, shape [3], `channel_sat` 100,000, R = 0.1 sat/vB):

```
funding 401,783 ─ root ─┬─ N.0 (167 vB): channel m1 100,253 | channel m2 100,253 | P2A 240
                        └─ N.1 (167 vB): channel m3 100,253 | channel m4 100,253 | P2A 240
payouts at E: the distribution (253 vB: 100,380 / 100,379 / 100,379 / 100,379);
              each root output's payout (167 vB, its two members, 100,253 each);
              each channel's payout (124 vB, 100,000)
```

- **The split rule is unchanged** (`terms.md` 4.2). Where it meets one member under the leaf kind 3, it makes a **channel output on the parent**, not a leaf pair.
- **Every channel output is exactly c = `channel_sat` + P(R).** Every output into a child node is exactly that child's need. The tree is sized bottom-up (`terms.md` 4.2b). Every tree transaction is version 3, nSequence 1, lock time 0, with a 240-sat P2A last, and pays R for its own size.
- **Every pre-signed spend of a channel outpoint has nSequence 1**, the member's own commitment included (`channel.md` CN-1b). A sibling's commitment can then never take the shared last transaction's one TRUC child.
- **Against today's leaf-pair tree under spare rule 1** (T, #301): 1,309 sat less host capital per member at 0.1 sat/vB; 10 signing items against 30 in T1-4 (170 against 490 at 64 members); paths two transactions shorter; the end date 28 blocks after the wind-down instead of 184 at depth 2 on signet; leaving alone 5,100 sat cheaper at 10 sat/vB.
- **What it costs.** A coinless member's worst stop (C_factory) rises from 2,337 to 3,235 sat at 10 sat/vB in T1-4, because the shared stops carry 1,309 sat less surplus (`exit.md` 5.10a). Terms whose channels are very small are refused on receipt (1,470 to 1,828 sat at 0.1 to 1 sat/vB, `terms.md` 4.2b), so that the import's second build always runs.
- **The second build** is E1's prefix rule: the import, in capacity mode, builds the leaf-pair tree whose top is the solo tree byte for byte; the member cuts the leaf pairs and compares (`signing-round.md` 13a). E1 passed on 96 configurations.

## 1. Prior art, the designer first

**The designer.** Read first-hand from `https://delvingbitcoin.org/raw/<topic>/<post>` (copies of 2026-12-07 and 2026-12-13, identical per `docs/design-2026-12/SOURCES.md`); cited topic/post:line.

1. **The plain timeout tree ends in channels.** His first SuperScalar post draws a timeout tree whose last transactions pay the channels directly: each two-client node pays `A&L` "LN channel" and `B&L` "LN channel" [1143/1:132-157]. His second writes it out: "The leafmost outputs of the timeout tree then have four channels between the clients and the LSP" [1242/1:335]. **The solo tree is this construction, node for node.**
2. **An end-date transaction on every tree output, the channel outputs included.** "at each transaction output of the tree, an alternate, `nLockTime`d transaction" [1242/1:351]; "the same technique that we use on timeout tree node inputs can be applied to the channel funding outpoints", drawn as a channel output `A&L` on a tree transaction, spent either by the commitment or by an `nLockTime`d transaction to `A` [1242/1:424-442]; it "forces the LSP to publish its commitment transaction before the end-of-lifetime" [1242/1:441]. That is the solo tree's channel payout.
3. **The coinless client bumps its own output.** The end-date transaction sends "the funds to the clients" and "As the clients have unilateral control of the outputs, they can trivially fee-bump this alternate timeout transaction to any level" [1143/26:11-16].
4. **The leaf pair exists for state changes, which 1.0.0 does not have.** "Leaf nodes are always state transactions" [1242/1:599]; their kickoffs exist so that one participant's exit publishes O(log N) transactions while states race [1242/1:690]; "Transactions that are not state transactions do not have a relative timelock" [1242/1:973]. Owner decision 9 makes every level fixed, so the leaf kickoff keeps no state race at bay.
5. **A one-client stock is pointless.** "If there is only one client, such a construction is pointless, as all the money the LSP has in the construction can only go to that client" [1242/1:452]. The solo slot has no stock.
6. **Shared slots are siblings of channels.** "we instead have "wide" leaves … and have pseudo-Spilman factories in addition to client-LSP channels" [1242/1:711], drawn as one transaction with `A&L`, `B&L`, the stock `A&B&L or(L&CLTV)`, `C&L`, `D&L`, `C&D&L or(L&CLTV)` [1242/1:713-731]; first in 1143/16:39-60, which removes "one Decker-Wattenhofer layer". A solo slot is that transaction with a group of one and no stock; the reservations of section 3 keep that shape open.

**Where Gazpacho departs from him** (unchanged by this pass, owner decisions 3 and 9): no timed (state) layer, nSequence 1 on every pre-signed tree spend, no host CLTV path, no poison. New in this pass: the member's own commitment also takes nSequence 1 (`channel.md` CN-1b, departure D3 narrowed).

**Evidence, not authority.**
- **Upstream SuperScalar** (the import, pin `50f7fa13`) always ends a one-member subtree with a leaf kickoff and a pseudo-Spilman leaf state [C: `src/factory.c:1659-1669`]. It cannot build the solo tree itself. Its capacity mode (#495) builds the leaf-pair tree whose top the solo tree is, which is what the prefix check uses (E1).
- **The superscalar.win documentation** (copy of 2026-12-06) describes the leaf-pair tree of the upstream code. It is evidence of upstream's shape, not of the designer's plain timeout tree.
- **Other systems.** Shared-UTXO trees whose last transactions pay each user's output directly are the common form of timeout trees outside SuperScalar; they are evidence that the form works, not a source for any rule here.

## 2. Old trees: how each is told apart, and a mismatch fails closed

One wallet may hold, open, restore and exit factories of four kinds. Each is told apart **only from the saved, signed proposal and the frozen terms**, never from a software default or a flag:

| Tree | Terms type 40 | `round_propose` record 52 | Record 54 `leaf_form` | Record 56 `slot_kinds` | `tree_profile` builder version (`journal.md`) | Member commitment nSequence |
|---|---|---|---|---|---|---|
| INTERIM | absent | absent | absent | absent | 1 | 0xFFFFFFFE |
| Design 2, spare rule 0 (saved before rule 1) | 2 | absent | absent | absent | 1 | 0xFFFFFFFE |
| Design 2, spare rule 1 (saved before this tree, if #301 runs first) | 2 | 1 | absent | absent | 2 | 0xFFFFFFFE |
| **Design 2, the solo tree (every new design-2 factory)** | 2 | **absent** | **1** | **absent = every member solo** | **3** | **1** |

- **New proposals.** A member running this software accepts, in a new design-2 creation proposal, only record 54 = 1 with record 52 absent and record 56 absent (`messages.md` 7.2). Record 52 present, record 54 absent, record 54 with any other value, or record 56 present: refused with reason 9 before any nonce. A host on older software (one that proposes rule 1) is therefore refused by every new member; an older member refuses record 54 as an unknown even record. Nothing is signed either way.
- **Saved factories.** A restart, the zero-balance gate's re-run, the exit engine, the tower's blobs and a restored copy each rebuild the tree from the saved proposal's records and nothing else. A saved proposal whose records match no row (for example both 52 and 54, or 54 with 56 present, or 54 under INTERIM terms) is refused: the factory is not loaded, its exit engine does not run, nothing is signed or written, and the person is told "this factory's saved records do not match any tree this software knows". The wallet then offers only what the held set already allows (the bundle's pre-signed transactions, which need no rebuild).
- **The builder version** in `tree_profile` is written once, at Live, from the same records. On every later start the records are read again; a `tree_profile` whose version differs from the version its records give is refused the same way (fail closed). A version above 3 is refused with "this factory needs newer software" and writes nothing (D-b03spec-10's mechanism).
- **Older software** (built before this tree) refuses record 54 in a restored backup as an unknown even record: it cannot load a solo-tree factory, so it fails closed and moves no money (test RS-7).
- **The commitment's nSequence** is derived independently by the channel engine and the signer from the saved record 54 of the factory each holds (`channel.md` CN-1b). A commitment whose nSequence does not match is refused by the signer, and nothing is signed (test RS-6).

## 3. The reservations for shared slots, each proved to leave all-solo bytes unchanged

"All-solo bytes" are every signed byte of an all-solo factory: tree transactions, payouts, distribution and commitments. Each reservation is in one of three groups: **(i)** never serialised into anything signed; **(ii)** evaluates to the solo value when no stock exists; **(iii)** already the solo tree's own rule or key. Section SOLO-R of `tools/spec-vectors.py` builds T1-4 with reservations 2, 3, 4, 6 and 10 in place and no group, and asserts that the root and both last nodes are byte for byte SOLO-X's and that each member's payout capacity is its channel output; with #297's M4 (m1 and m2 sharing a 200,000 stock) it gives #297's figures: funding 601,787, the output into N_AB 400,767, its payout 200,255 each, the stock's payout 99,871.

#297's sixteen items (its 1.2), as amended by #295 (its 7.3) and by E2, are:

| # | Reservation | Exact form here | Group, and why all-solo bytes are unchanged |
|---|---|---|---|
| 1 | Slot kind per member | `round_propose` record 56 `slot_kinds` (`messages.md` 7.2): one `u8` per member in participant order, the host excluded; 0 solo, g ≥ 1 a member of shared group g. **Absent means every member is solo.** Present is refused in this stage (reason 9), even all zeros, so an all-solo tree has one encoding. Replaces #297's `leaf_kind` value and #295's "required in every slot proposal" (D-solospec-1) | (i): an all-solo proposal carries no record 56, so its bytes, `round_id` and every item are those of a proposal without it |
| 2 | Child kinds in the builder | An internal enum: node 0, channel 1, stock 2. This stage builds 0 and 1 and refuses 2 | (i): never serialised |
| 3 | Output order on a last node | Channels in member order; a group's stock immediately after its last channel; the P2A last. E2 matched it for two-member slots | (ii): with no stock each output is a channel, in member order (SOLO-R) |
| 4 | Payout capacity | A member's channel output plus ⌊stock / K⌋ of each stock under the output (D-sharedexit-4) | (ii): with no stock it is the channel output, the solo tree's own (SOLO-R) |
| 5 | Channel index | The original channel is index c = 0 of the member's channel family `…/4'/epoch'/c'` (and the host's at `6'`); bought channels take 1 and up (`channel.md` CN-1c) | (iii): the solo channel already takes its index from that family |
| 6 | The stock's signing key | A key of its own per member and slot, apart from the factory key and every channel key; a hardened branch under `m/254315617'/net'`, next after 7', its number taken when stocks are specified | (i): the solo tree derives nothing on it |
| 7 | nSequence 1 on every pre-signed spend of a last-node output | The member's commitment, the host's, the channel payout, the release; later every sale step and stock payout | (iii): the solo tree already requires it (`channel.md` CN-1b) |
| 8 | Timing per channel path | `exit.md` 4.4a's n, allowance, `host_force_by` and placement per channel path; the member's force-by is the earliest over its channels | (i), and (ii): one channel |
| 9 | Coverage net of end-date fees | Computed per row at a planning rate | (i): a display and a credit check; for a solo member it is the solo figures |
| 10 | The stock guard and its copy acknowledgement; the group's place | A journal record "stock bound to txid" (number taken when used, and added to `gz_journal_type_known`); **a group sits inside one last node at contiguous positions** (D-sololeaf-10; SOLO-R refuses the rest) | (i): the solo tree writes no such record; the split rule is unchanged when every kind is 0 |
| 11 | Signer policy rows for sale steps and stock payouts | New transaction kinds in the signer's own table, outside the signer-boundary list, which does not grow | (i) |
| 12 | Several channels per member in stored formats | The journal, tower blobs, the backup and the exit-cost display key each channel by its index c (`u32`) from format version 1 (`journal.md` 9.4) | (i): stored, never signed |
| 13 | Creation-round item order | A node's stock payouts follow its channel payouts | (ii): no stock payouts |
| 14 | Stock payout dust rule | A stock payout exists only if each share is at least 546 after fee and anchor | (ii): no stock |
| 15 | Limits | `GZ_SIGN_MAX_ITEMS` plus one item per stock; TRUC's 10,000 vB allows over 200 outputs per node | (i) |
| 16 | Numbers kept free | Round purpose 2, message kinds 320 to 383 (`PROTOCOL.md` 10); a bundle step kind for a sale step; a tower blob kind "forward step"; terms types 42 to 62 | (i) |

**E2's limit, carried as a receipt rule for later:** when record 56 is accepted (stage 2), a slot layout the import's second build cannot check (any slot of three or more members; a two-member slot not where the import's split puts it; several slots on one last node) is refused on receipt, unless the owner accepts vectors alone for it (D-soloe2-1, -3, -5). Mixed and multi-stock distributions have vectors only (D-soloe2-4). Nothing of this binds an all-solo tree.

## 4. What the vectors fix

`tools/spec-vectors.py` section SOLO, written from the rules alone (its own splitter, sizing, BIP 327 KeyAgg checked against BIP 327's first key-aggregation vector, BIP 86 tweak, serialiser and txids; it shares nothing with sections AC and AS or with the C code):

- **SOLO-A** amounts: 401,783 at T1-4, 2,310,968 at 23 members ([4, 3]), 6,429,858 at 64 ([4, 4, 3]), 53 tree transactions there; c′ = 99,197 for the prefix check. E1's figures.
- **SOLO-F** the receipt floor: every one of E1's twelve measured floors reproduced and refused one sat below; the T1 lobby vectors (1,531 refused, 1,532 accepted at 0.1 sat/vB; 3,349 and 3,350 at 10 sat/vB; 1,629 and 1,630 at 64 members); 1,000,000 sat/kvB refused at `channel_sat` 100,000; the highest accepted rate 535,983 sat/kvB at 4 members and 442,991 at 64.
- **SOLO-P** payouts: the distribution 100,380 / 100,379 / 100,379 / 100,379; the root output's payout 100,253 each; the channel payout 100,000; signing items 10, 63 and 170; the payout invariant.
- **SOLO-D** dates at depth 1 to 4 (signet constants).
- **SOLO-C** C_leaf, C_factory and C_leave, each equal to #295's own calculator.
- **SOLO-X** bytes and txids of T1-4's three tree transactions, its distribution, one tree payout and one channel payout, unsigned, with test keys. At E = 300,000 with the funding outpoint (sha256("gazpacho test solo funding"), 0):
  - root N `24488400285fe01ef5d0c6d2c9ce37bb3e90e48d309070e316e8e416e3da67e6`;
  - N.0 (m1, m2) `453e91d51887dbfcc0a4313aaf143c1e42a883941dba55ee234f17b52b9f5dfd`; N.1 (m3, m4) `930464f4657642fb05d6b1e3858fb791a18f7dbf7f16954c0d3c9c9d8587ea9c`;
  - the distribution `37bdb22e0a649781179af81f4f46db8ce451e82cbff91616b5efee8cb5164a05`; the payout of N's output 0 `30f72bdcc137a474d0256462200b3537dc393c89900ef057f1bb0b1d716decbb`; m1's channel payout `f092fcbd9c9ba0fc412b47658e8019fb9ebd1dd01079ce864213e412744f53b4`.
- **SOLO-R** the reservations (section 3).

## 5. The end-date bid: where it goes, and the text in force

**[OPEN: owner question 7]** How much the wallet may spend automatically when its end-date payout is held back by a competitor or an occupant. #295 sections 4 to 4.3d set out six rules and the free hold that every capped rule allows; revsolo2's ACK closes the study. This pass decides nothing.

- **The place:** `spec/exit.md` 6.4a, step "a contest at E".
- **The text in force:** the approved rule (i), the bid against a competitor capped at the host's share, which is m's output in the payout less b, floored at 0 (owner, 2026-12-17). Against an occupant: the larger of the share and o(r), within 25% of the payout (D-sololeaf-11, written as #295's choice for every rule but (iv)). With no contest, the ordinary fee o(r) from 5.4's budget, as under every rule.
- **What the bid code needs under (i):** the member's balance b. The program does not yet tell the exit engine b (`gz_xe_set_owed` is called only by tests, D-kickcap-2), so the share counts as 0 and (i) degenerates to the anchor alone. That fails toward waiting, never toward spending; the code PR wires b (section 6, piece solo-4).
- **Marked** in `exit.md` 6.4a as `[OPEN: owner question 7]`. When the owner answers, only that step and its tests change; nothing else in this pass depends on the rule.

## 6. The code: added, changed and deleted, in small PRs, tests first

Six pieces. By the stacks rule they go as **one PR with one commit per piece**, unless the coordinator asks for separate PRs; each piece is small enough for its own PR. In every piece the tests below are written first and fail, then the code makes them pass. Every test asserts amounts, txids and who can spend, not only a refusal. Lanes: SAFE for solo-1 to solo-5, FAST for solo-6.

**Nothing of the leaf-pair tree is deleted while a saved leaf-pair design-2 factory may be live** (MT-78). Deleted now means: no longer reachable for a **new** factory.

### solo-1: the format (records 54 and 56, builder version 3)

- **Tests first.** `tests/signing/test_round_msg.c`: record 54 encodes and decodes; a design-2 creation proposal without it, with value 0 or 2, with record 52 beside it, or with record 56 present (all zeros included) is refused reason 9 before any nonce; record 54 in an INTERIM proposal and in purposes 2 to 5 is refused. `tests/net/test_envelope.c`: records 54 and 56 in the envelope schema; a new record must be in the envelope's schema, or a real host or member refuses it as unknown. A journal test: `tree_profile` version 3 written for a record-54 factory; version 4 refused with "needs newer software", nothing written; a version that disagrees with the saved records refused.
- **Added.** Records 54 and 56 in `core/signing/round_msg.c` and `ports/net/envelope.c`; `GZ_TREE_LEAF_FORM_SOLO` and the profile enum in `core/tree/include/gazpacho/tree.h`; builder version 3 in the `tree_profile` writer.
- **Changed.** The proposal's record table (52 required only for saved rule-1 rebuilds).
- **Deleted.** Nothing.

### solo-2: the builder, the payouts and the prefix check (`core/tree`)

- **Tests first.**
  - **E1 becomes permanent:** `tests/tree/test_tree_solo_e1.c` from job soloe1's branch `solo-e1-experiment`, unchanged except that its independent builder now runs against the product builder as well as against the import; registered in `core/tree/CMakeLists.txt`; its 8,664 checks kept.
  - **The six cut mutants** of #295 6.1, each killed: drop one node fewer; drop one more; skip the label check; skip the outpoint check; skip the remap; compare amounts only (`tests/tree/mutants.txt`).
  - **SOLO-X's bytes and txids** and **SOLO-P's amounts** asserted from the product builder and payout builder.
  - **SOLO-F's floors** asserted from `core/tree/terms.c` (refused one sat below, accepted at).
  - **RS-5** refusals at signing, each with its reason and nothing signed: a channel output 1 sat short or over; a spare output; a leaf kickoff; any script path on a channel output; a missing channel payout; a payout paying the host; record 52 present; record 56 present.
- **Added.** In `core/tree/shape.c` and `model.c`: the solo builder (child kinds node and channel; stock refused), bottom-up sizing R_S. In `payout.c`: payouts on node outputs and channel outputs only. In `import/tree_import.c`: the prefix check (capacity mode with c′ and stock 546, every interior level fixed, the cut with its assertions, then today's nSequence and outpoint patches and the byte compare); `gz_tree_import_distribution` in capacity mode for the solo tree (it refuses `member_capacity` today). In `checks.c`: C8's solo rows (`safety-rule.md` 3a). In `terms.c`: the receipt floor of `terms.md` 4.2b.
- **Changed.** `propose.c`: a new design-2 proposal is the solo tree (record 54), never rule 1. #301's capacity-mode glue is reused, its rule-1 amounts kept only for saved rule-1 rebuilds.
- **Deleted for new factories.** The leaf branch's spare, its CSV leaf and the leaf state's split (`model.c`); the kickoff payout and spare payout (`payout.c`); the kickoff payout's C8 rows, rule 1's spare checks and the leaf-kind row (`checks.c`): each now reached only through a saved rule-0 or rule-1 proposal.

### solo-3: the channel and the signer

- **Tests first.**
  - **RS-6** (unit, signer and channel engine): one wallet holding a rule-1 factory and a solo factory; the member's commitment is signed with nSequence 0xFFFFFFFE for the first and 1 for the second, and each is refused with the other value, nothing signed.
  - **RS-2** (regtest): a sibling broadcasts its own commitment while the shared last transaction is unconfirmed; it is refused as not BIP 68 final; m's anchor child then confirms the node, and m's channel output carries exactly 100,253.
  - **RS-2b** (regtest): the host broadcasts m's signed release at b = 0 while the last transaction is unconfirmed; refused the same way.
  - The channel's funding outpoint is (txid of the last tree transaction, m's output index) and its amount exactly c, from the held tree (`channel.md` CN-1a).
- **Changed.** `core/channel/include/gazpacho/channel.h`: `GZ_CH_SEQ_MEMBER` becomes a value derived per factory from its saved record 54; `chan_commit.c` uses it. `signer/hold.c`: the tree hold of a solo factory binds the channel to a (last tree transaction, output) pair, not to a kickoff → leaf pair, and derives the commitment's nSequence from the hold's own proposal; `signer/chan_sign.c` refuses a commitment whose nSequence differs. `core/node/chanpart.c`: the channel outpoint from CN-1a.
- **Deleted.** Nothing (rule-0 and rule-1 holds stay for saved factories, MT-78).

### solo-4: the exit engine, the host's forcing and the gate

- **Tests first.**
  - **RS-1** (regtest): the host publishes m's path to the last tree transaction and stops, during a spike; coinless m with b = 100,000 and no host commitment sends the channel payout with an own-output child of exactly ⌈10 × 235⌉ − 13 = 2,337 and nets exactly 97,663; no wallet input is spent.
  - **RS-3** (regtest), under the rule in force (i): at b = 30,000 m's root-output payout replaces the host's pin within the share and m gets exactly 100,253 less its child; at b = 100,000 m's wallet spends exactly the anchor, and after the pin mines m gets exactly 100,000. RS-3c to RS-3f (#295 4.7) are written for whichever rule the owner picks.
  - **RS-4** (regtest): a sibling's exit puts m's channel on chain; payments continue; at E, m gets exactly 100,000 from the channel payout, or exactly b from the host's forcing started before `host_force_by(m)` = E − 16 (T1-4).
  - **The gate** (unit): a solo factory credits only when the member holds, fully signed, the distribution, every tree payout of its path and its channel payout; a solo factory missing any one credits nothing.
  - The RD2 host-gone regtests (`exit.md` 11.4) run under the solo tree; the rule-0 and rule-1 runs are kept for saved factories.
- **Changed.** `core/exit/exit_engine.c`: the end-date walk of 6.4a (no leaf pair; the one contest rule of 6.4a at every shared payout; b told by the program, wiring `gz_xe_set_owed` from the channel's balance, D-kickcap-2). `core/exit/exit_force.c`: forcing starts at `host_force_by(m)` with the placement of 4.4a. `core/node/zbgate.c`: the gate condition of `safety-rule.md` 3a. `core/exit/exit_bundle.c`: no step kinds 2 and 3 for a solo factory.
- **Deleted for new factories.** `pay_vs_leaf`, the spare's bid and publishing the leaf transaction (`exit_engine.c`); the spare sweep and `host_spare_by` (`exit_force.c`); the signer's spare sweep for design 2 (`signer/sweep.c`); the gate's kickoff-payout condition. Each stays reachable for a saved leaf-pair factory only.

### solo-5: the round in the node and the program

- **Tests first.** The node's design-2 round tests (`tests/node/`) propose and sign a solo tree of 4 and 23 members, with the item counts 10 and 63; the program's design-2 regtest (create, fund, pay, exit at E) runs under the solo tree and asserts every payout amount and txid against SOLO-X's shape.
- **Changed.** `core/node/signslot.c`: the host proposes record 54; the member's checks call solo-2's. Any new core source is added to the node isolation archive.
- **Deleted.** The host's rule-1 proposal path (`GZ_TREE_SPARE_RULE_1` in `signslot.c` for new proposals).

### solo-6: the exit-cost display (FAST)

- **Tests first.** `C_E`, `C_leave` and `C_factory` for a solo factory equal SOLO-C's figures.
- **Changed.** #276's formulas: `C_E` is the channel payout's bump; `C_leave` over two fewer steps; `C_factory` shown as `exit.md` 5.10a says.

## 7. #298, and the code of #247 and #261

- **#298 (job kickcap, draft, not merged): do not merge it as it stands.** It caps the bid at T's kickoff payout, an output no new factory has. Its limit is rule (i′) of question 7, not the approved (i). Its useful parts move into solo-4: the share as "m's output less b", the 25% ceiling, the occupant/competitor split, and its tests reworded for the solo tree's payouts. Wiring b (D-kickcap-2) is needed under any rule and is owed by solo-4. The coordinator closes or parks #298; this pass does not touch it (D-solospec-7).
- **#247 (merged: B0-1/B0-2, the kickoff payout and payouts in M2).** Its kickoff payout (`payout.c`, `checks.c`, `exit_engine.c` `pay_vs_leaf`, the gate's condition) stays for saved leaf-pair factories and is never built for a new one (MT-78). Its generic parts stay and are reused: the end-date walk, the own-output bump, 5.4's budget, the payouts-in-M2 counting (smaller counts) and the chain watch and `pchain.c` work. It is deleted when MT-78 is removed.
- **#261 (merged: #247's Lows).** Follows #247: its tests of the kickoff payout stay for saved trees; its exit-engine fixes in the generic walk stay.
- **#276 (exit-cost display).** Stays; its formulas change in solo-6.
- **#282 and #301.** Stay; #282's round is generic over items, and #301's capacity-mode glue and sizing are reused by solo-2.

## 8. Decisions

- `D-solospec-1 [DEVIATION] The slot-kind record — #295 6.3: a slot-kind record required in every slot proposal; #297 1.2 item 1: a new leaf_kind value; the brief: the record absent means all solo — options: (a) record 54 leaf_form = 1 marks the solo tree and record 56 slot_kinds is absent for an all-solo factory, present refused in this stage even all zeros; (b) record 56 required, all zeros for all solo; (c) a leaf_kind value in the terms — choice: (a): the tree needs a positive marker distinct from rule 0's absence, and one all-solo tree keeps one encoding; old members refuse record 54 as unknown even, old hosts are refused for record 52 — revisit at stage 2's spec, which accepts record 56.`
- `D-solospec-2 [CRITICAL] The receipt floor — E1: the import's minimum funding binds first under the solo tree (1,470 to 1,630 sat at 0.1 sat/vB); terms.md 4.2a's "never binds" is false here — options: refuse on receipt for every member count from 3 to min(target, 230); a vector-only second build below the floor; ask upstream to size its minimum by capacity — choice: refuse on receipt, every subtraction checked, no fallback; vectors at E1's twelve measured points (SOLO-F) — revisit if upstream changes its minimum or small channels are wanted.`
- `D-solospec-3 [CRITICAL] nSequence 1 on every pre-signed spend of a channel outpoint, the member's commitment and the release included — a sibling's commitment at 0xFFFFFFFE could take the shared last transaction's one TRUC child — options: nSequence 1, derived per factory from the saved record 54 independently by channel engine and signer, a mismatch refused; accept a bounded pin — choice: nSequence 1 (exit.md 5.5 mitigation 1; no cost, CN-5 already waits for confirmation); departure D3 narrowed — revisit never while the solo tree stands.`
- `D-solospec-4 [UNCLEAR] The end-date bid in a contest — owner question 7 open; owner approved (i) on 2026-12-17 before the free hold was shown — options: #295's six rules and four structural options — choice: none; exit.md 6.4a keeps (i) as the text in force, marked [OPEN: owner question 7], with the occupant limit of D-sololeaf-11 — revisit at the owner's answer.`
- `D-solospec-5 [OPTIONS] The spare-liquidity records in a solo proposal — records 32 and 34 are required and the import's prefix build reads its CSV for leaf states it then drops — options: fix 32 at 144 and 34 empty; drop both from the proposal — choice: fixed at 144 and empty (one tree, one encoding; the record table unchanged) — revisit when stocks are specified.`
- `D-solospec-6 [OPTIONS] The opt-in host reserve — OD-16 (b): 2,337 sat at 10 sat/vB, which is C_leaf; under the solo tree C_factory is 3,235 in T1-4 — options: keep the reserve at C_leaf and show C_factory (the owner's figure); raise it to C_factory — choice: keep C_leaf, show both before joining; the owner may raise it (D-sololeaf-5) — revisit at the owner's answer.`
- `D-solospec-7 [OPTIONS] #298 — options: merge it for saved leaf-pair trees; close it; fold its limit and tests into solo-4 — choice: fold, and park #298 unmerged (the coordinator's act): its rule is (i′), not the approved (i), and it guards an output no new factory has — revisit if saved leaf-pair factories are allowed balances before solo-4 lands.`
- `D-solospec-8 [UNCLEAR] A saved proposal whose records match no tree — none of the table's rows — options: refuse to load (fail closed, offer only the held bundle); guess the nearest tree — choice: refuse to load, nothing signed or written, the person told — revisit never.`
- `D-solospec-9 [OPTIONS] Leaf-pair code for saved factories — options: delete it now (no saved design-2 factory holds a balance); keep it until no saved leaf-pair design-2 factory is live — choice: keep it (MT-78): saved zero-balance factories must still exit and restore, as the brief requires — revisit when no such factory is live.`

## 9. What this pass did not do

- **No product code.** E1's test is not yet on any pushed branch; solo-2 brings it.
- **No bid rule** (section 5).
- **Shared slots** are reserved, not specified: record 56 is refused in this stage (MT-79).
- **Payouts and commitments** still have no second build (#508's oracle, piece B5), as in the leaf-pair tree.
- **The SOLO-X vectors are unsigned.** BIP 341 digests and signatures are owed with the product builder's test.
