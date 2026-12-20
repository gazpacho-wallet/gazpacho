# The solo tree: a solo member's channel on the last tree transaction

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Specification pass, 2026-12-17, job `solospec`. **SAFE lane** (it changes the tree, the member's checks, the payouts, the exit engine, the channel's commitment and the journal's builder version). Specs and vectors only; no product code. It specifies what the owner approved on 2026-12-17 (question 1, "okay, yes on 1"): **in every new design-2 factory a solo member's channel sits directly on the last tree transaction**, with no leaf kickoff, leaf transaction, spare, kickoff payout or spare payout. A slot's kind is fixed when the factory is created. The same slot shape later takes a shared pair plus a stock.

Sources, read in this order: the designer's posts (section 1); `docs/notes/solo-leaf.md` (#295, ACK) and `docs/notes/shared-leaf-slot.md` (#297, ACK, its sixteen reservations); the second review of #295 (revsolo2, ACK at its fourth round); experiments E1 (job soloe1: PASS, the measured floors) and E2 (job soloe2: two-member slots only, one per last transaction, few mixed layouts); #301 (spare rule 1, whose capacity-mode import glue and bottom-up sizing this reuses).

**The end-date bid rule (owner question 7) is decided** (owner, 2026-12-17: "i'm fine with c and having an option in the user's wallet"): rule (iv) of #295 with its hard ceiling, in force in `exit.md` 6.4a step 3 (section 5). **R stays a term** everywhere: every figure here is T1's at R = 100 sat/kvB (0.1 sat/vB) unless marked; section 5a lists what moves with R.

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
5. The end-date bid: rule (iv), decided
6. The code: added, changed and deleted, tests first, the switch last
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
- **Every pre-signed spend of a channel outpoint has nSequence 1**, the member's own commitment included (`channel.md` CN-1b). A sibling's **pre-signed** commitment can then never take the shared last transaction's one TRUC child. It does not stop the host with a sockpuppet sibling, who together hold the whole key of the sockpuppet's channel output and can sign a fresh spend at nSequence 0 as that child (up to 1,000 vB, from host money); that is no worse than the anchor pin anyone can already place, and m's anchor child evicts it by replacement (RS-2c; revssb L1).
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

One wallet may hold, open, restore and exit factories of four kinds. Each is told apart **from the saved, signed proposal and the frozen terms, and checked against the held tree's bytes**, never from a software default or a flag (fix round 1, revssb M5): the records give the row below; `gz_tree_profile` (`core/tree/gate.c`, the profile of `safety-rule.md` 12 recorded at C11) gives a profile from the held bytes, and gains a SOLO profile in solo-2; the two must agree, and any disagreement refuses the factory as a record mismatch does:

| Tree | Terms type 40 | `round_propose` record 52 | Record 54 `leaf_form` | Record 56 `slot_kinds` | `tree_profile` builder version (`journal.md`) | Member commitment nSequence |
|---|---|---|---|---|---|---|
| INTERIM | absent | absent | absent | absent | 1 | 0xFFFFFFFE |
| Design 2, spare rule 0 (saved before rule 1) | 2 | absent | absent | absent | 1 | 0xFFFFFFFE |
| Design 2, spare rule 1 (saved before this tree, if #301 runs first) | 2 | 1 | absent | absent | 2 | 0xFFFFFFFE |
| **Design 2, the solo tree (every new design-2 factory)** | 2 | **absent** | **1** | **absent = every member solo** | **3** | **1** |

- **New proposals.** A member running this software accepts, in a new design-2 creation proposal, only record 54 = 1 with record 52 absent and record 56 absent (`messages.md` 7.2). Record 52 present, record 54 absent, record 54 with any other value, or record 56 present: refused with reason 9 before any nonce. A host on older software (one that proposes rule 1) is therefore refused by every new member; an older member refuses record 54 as an unknown even record. Nothing is signed either way.
- **Saved factories.** A restart, the zero-balance gate's re-run, the exit engine, the tower's blobs and a restored copy each rebuild the tree from the saved proposal's records and nothing else, and then check the byte profile of the **held** bytes (the signed transactions the wallet holds, never its own rebuild, whose profile follows the records by construction) against the records' row, and require the rebuild to equal the held set (fix round 2, revssb N-L2; `journal.md` 9.4). A saved proposal whose records match no row (for example both 52 and 54, or 54 with 56 present, or 54 under INTERIM terms) is refused: the factory is not loaded, its exit engine does not run, nothing is signed or written, and the person is told "this factory's saved records do not match any tree this software knows". The wallet then offers only what the held set already allows (the bundle's pre-signed transactions, which need no rebuild).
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
| 5 | Channel index | The original channel takes the index reserved at creation from the one allocator per (epoch, role) (`journal.md` 0x0005001c; never reused, so not 0 in each factory), in the member's channel family `…/4'/epoch'/index'` (and the host's at `6'`); bought channels take further indexes from the same allocator (`channel.md` CN-1c; revssa L3) | (iii): the solo channel already takes its index from that family |
| 6 | The stock's signing key | A key of its own per member and slot, apart from the factory key and every channel key; a hardened branch under `m/254315617'/net'`, next after 7', its number taken when stocks are specified | (i): the solo tree derives nothing on it |
| 7 | nSequence 1 on every pre-signed spend of a last-node output | The member's commitment, the host's, the channel payout, the release; later every sale step and stock payout | (iii): the solo tree already requires it (`channel.md` CN-1b) |
| 8 | Timing per channel path | `exit.md` 4.4a's n, allowance, `host_force_by` and placement per channel path; the member's force-by is the earliest over its channels | (i), and (ii): one channel |
| 9 | Coverage net of end-date fees | Computed per row at a planning rate | (i): a display and a credit check; for a solo member it is the solo figures |
| 10 | The stock guard and its copy acknowledgement; the group's place | A journal record "stock bound to txid" (number taken when used, and added to `gz_journal_type_known`); **a group sits inside one last node at contiguous positions** (D-sololeaf-10; SOLO-R refuses the rest) | (i): the solo tree writes no such record; the split rule is unchanged when every kind is 0 |
| 11 | Signer policy rows for sale steps and stock payouts | New transaction kinds in the signer's own table, outside the signer-boundary list, which does not grow | (i) |
| 12 | Several channels per member in stored formats | The journal, tower blobs, the backup and the exit-cost display key each channel by its channel index (`u32`) from format version 1 (`journal.md` 9.4) | (i): stored, never signed |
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
- **SOLO-C** C_leaf, C_factory and C_leave, each equal to #295's own calculator; **SOLO-CP** the worst pin at E (`exit.md` 5.10a, D-solo5-5): 1,762 / 15,631 / 77,271 / 308,421 at 1 / 10 / 50 / 200 sat/vB, with the host's commitment sized for 8 payment outputs.
- **SOLO-X** bytes and txids of T1-4's three tree transactions, its distribution, one tree payout and one channel payout, unsigned, with test keys. At E = 300,000 with the funding outpoint (sha256("gazpacho test solo funding"), 0):
  - root N `24488400285fe01ef5d0c6d2c9ce37bb3e90e48d309070e316e8e416e3da67e6`;
  - N.0 (m1, m2) `453e91d51887dbfcc0a4313aaf143c1e42a883941dba55ee234f17b52b9f5dfd`; N.1 (m3, m4) `930464f4657642fb05d6b1e3858fb791a18f7dbf7f16954c0d3c9c9d8587ea9c`;
  - the distribution `37bdb22e0a649781179af81f4f46db8ce451e82cbff91616b5efee8cb5164a05`; the payout of N's output 0 `30f72bdcc137a474d0256462200b3537dc393c89900ef057f1bb0b1d716decbb`; m1's channel payout `f092fcbd9c9ba0fc412b47658e8019fb9ebd1dd01079ce864213e412744f53b4`.
- **SOLO-R** the reservations (section 3).

## 5. The end-date bid: rule (iv), decided

**Decided** (owner, 2026-12-17, question 7: "i'm fine with c and having an option in the user's wallet"; read by the coordinator as rule (iv) of #295 with its hard ceiling). It replaces rule (i) and the old 25% bid for the solo tree; saved leaf-pair factories (rule 0 or 1, MT-78) stay on today's rule, `exit.md` 6.4 and 5.4 as built.

- **The place:** `spec/exit.md` 6.4a step 3.
- **The rule, as #295 states it (fix round 1, revssa M1):** every child the wallet signs by itself on a payout takes at most **L = min(o(r), 25% of the member's output in it)**, o(r) being the ordinary fee at that moment with nobody attacking; against a competitor, an occupant or no contest alike. In a spike where o(r) passes 25%, the payout waits. L is never raised by the host's share and does not depend on b.
- **The hard total, enforceable (revssb M1):** evicted children stay valid and can be rebroadcast, so the total spent automatically on a payout is bounded by **H, the highest L the wallet ever signed at on it** (≤ 25%); the wallet never signs an automatic child below H. The person's choices are bounded the same way by the highest amount confirmed. **[OPEN: owner question, D-solospec-13]** This changes the promise the owner approved ("the ordinary fee at that moment"); the text in force is option (a) below until the owner answers.

**The question for the owner (D-solospec-13), in plain words.** A fee payment the wallet has signed stays valid even after someone pushes it out of the queue, and anyone who saw it can send it again. So the wallet cannot promise "only the normal fee at the moment the payout goes through". It can promise one of these:

Both options start the same way. Take a 100,000-sat channel payout whose transactions already carry 0.1 sat/vB, the lowest relay fee (figures of the example tree T1-4; a payout of the tree itself in brackets). The wallet tries at 2 sat/vB, paying 457 sat (539). Someone pushes that try out, which costs them nothing unless their own transaction is mined. Fees then rise to 20 sat/vB, where the normal fee is 4,687 sat (5,543).

- **(a), as written now:** the wallet keeps trying by itself as fees move, never paying more than a quarter of the payout. *What it costs that (b) does not:* it signs a second try at 20 sat/vB, 4,687 sat. If that try is pushed out too and someone sends it again after fees have fallen back to 2 sat/vB, the payout goes through paying 4,687 sat where 457 would have done. Under (b) the wallet never signs that second try, so it never pays more than 457 by itself.
- **(b), one automatic try per payout:** the wallet tries once and never again by itself. *What it costs that (a) does not:* after the first try is pushed out, the payout waits, until fees fall back near 2 sat/vB or until the person comes back and agrees on the screen to pay about 4,687 sat or more. Under (a) the wallet would have tried again at 20 sat/vB by itself, so the payout could go through without waiting for either.

Either way, anything more needs the person to confirm it on a screen that shows the cost and the wait first, and never more than a quarter of the payout. (b) is a subset of (a)'s code, so solo-4 can be built on (a) and narrowed if the owner picks (b).
- **More only by the person's own action,** on a screen that shows the wait ("held until fees fall to about Z sat/vB") and the cost first: Y, computed from the live conflict (about 1,167·r − 226 at the 0.1 relay floor), at most 25% of the member's output; with the warning that it may prove unnecessary if the holder drops its pin.
- **The estimate (revssb M2, M3; fix round 2, revssa RM-1):** the second highest answer of the wallet's own fee servers (5.4's three push servers); with fewer than two answers, the anchor alone, no automatic child and H never raised, and the person may still enter an amount up to 25%. The absolute fee cap still judges every automatic child.
- **A contest (revssb M6; fix round 2, revssb N-M1, revssa RL-1):** a competitor, or an occupant whose package does not get the payout mined at r, counted only when at least two servers report the same conflicting transaction; Y is the second highest of their values. A sibling's adequate child is no contest, unless it stays unmined for 2 blocks, which makes it a hold the person can end.
- **The state:** the Member record `payout_hold` (`0x0007002e`, `journal.md` 9.1 and 9.4): the contest history, the holder's highest rate Z, H, the highest confirmed amount. `exit_spend` field 2 value 5 marks the chosen child.
- **The API call:** `GET /api/v1/factories/{id}/exit/held`, `POST …/exit/end-hold/preview` and `POST …/exit/end-hold` (kind A, `confirm_amount_sat`), and the attention code `exit_payout_held` (`local-api.md` 16.3a, 11.4).
- **b** plays no part in the limits (revssb M4); solo-4 still wires `gz_xe_set_owed` (D-kickcap-2) so the screen can show what the member gets in each outcome.
- **What a coinless person who is away can still suffer,** stated in `exit.md` 6.4a: a free hold by anyone until fees fall to about a quarter of their highest level (indefinitely in steady or rising fees; 5 days in a calm week at the 0.1 floor; 3 days in #295's drop), with no balance lost and, when fees rose first, the higher ordinary fee of the later moment. An awake person ends it for Y, not within 25% above about 21.7 sat/vB. In a spike above 25% the payout waits even with no attacker. The channel level allows one more round.

### 5a. R stays a term (job claimsafe)

Job claimsafe studies prepaid fees above 0.1 sat/vB on every transaction, and #310 (being fixed) may raise R and add tower duties: this pass leaves room for both and adopts neither. Nothing in this pass bakes R = 100 sat/kvB in: every formula takes R (`terms.md` 4.2b), every refusal is computed from the terms' rate, and the T1 figures are labelled as T1's. **What moves with R:** P(R) and so c; fee(k) and every tree transaction's fee; R_S and the funding; the distribution's and every payout's amounts; the receipt floor (SOLO-F, measured at 0.1, 1 and 10 sat/vB) and the highest accepted rate (not monotone in R, so evaluated exactly at the terms' rate); C_E, C_leaf, C_factory and C_leave; the anchor alone's reach (where o(r) is still 0); o(r) itself; the 25% ceiling (25% of the payout); and the free hold's constant (226, 462), pins and days. **What does not move:** the anchor (240), dust (546), the vsizes, TRUC's 1,000-vB child and so the 1,167-vB holder package, the signing item counts and every date. **Vector SOLO-RT** gives T1-4 at R = 100, 1,000 and 10,000 sat/kvB:

| R (sat/kvB) | c | Funding | Tree payout | Channel payout | Anchor alone reaches (tree / channel payout, sat/kvB) | 25% of the member's output (tree / channel payout) | o at 10 sat/vB, channel payout |
|---|---|---|---|---|---|---|---|
| 100 | 100,253 | 401,783 | 100,253 | 100,000 | 1,107 / 1,338 | 25,063 / 25,000 | 2,337 |
| 1,000 | 100,365 | 402,681 | 100,365 | 100,001 | 1,754 / 1,925 | 25,091 / 25,000 | 2,226 |
| 10,000 | 101,490 | 411,690 | 101,490 | 100,010 | 8,232 / 7,830 | 25,372 / 25,002 | 1,110 |

The 25% column is per payout (revssa L6): 6.4a's "about 21.7 sat/vB" is where Y reaches the tree payout's 25,063; at the channel payout's 25,000 it is a few sat lower.

At R above 100 the channel payout pays a few sat above `channel_sat` from P(R)'s rounding; the payout invariant (distribution ≥ tree payout ≥ channel payout ≥ `channel_sat`) is asserted at each R.

## 6. The code: added, changed and deleted, tests first, the switch last

Six pieces, delivered as **one PR with one commit per piece** (the stacks rule), never as separate PRs unless the coordinator asks. In every piece the tests below are written first and fail, then the code makes them pass. Every test asserts amounts, txids and who can spend, not only a refusal. Lanes: SAFE for solo-1 to solo-4 and solo-6, FAST for solo-5.

**The order rule (fix round 1, revssa M2; owner, 2026-12-17).** Switching new proposals to the solo tree is the **last** piece, solo-6, after the channel, signer, exit and display pieces. Until solo-6 no host proposes record 54 and no member accepts it, so every commit before it signs only trees it can already exit (rule 1 for new design-2 factories, as today), and every commit is independently correct. **No build before the exit piece (solo-4) may load or join a solo factory** (fix round 2, revssb N-L3): before solo-4 a build refuses to load a saved factory whose proposal carries record 54 or whose `tree_profile` is version 3 ("this factory needs newer software"; nothing written, as for an unknown version), and before solo-6 it refuses record 54 on receipt, so it cannot join one. solo-2 to solo-4 build the solo tree in library code, used only by their tests; their regtests build, sign with test keys and fund a solo tree through the test harness, not through the round. **Nothing of the leaf-pair tree is deleted or made unreachable before solo-6**, and after it only for new factories, while a saved leaf-pair design-2 factory may be live (MT-78).

### solo-1: the format (records 54 and 56, builder version 3)

- **Tests first.** `tests/signing/test_round_msg.c`: record 54 encodes and decodes; record 56 encodes and decodes and is refused (reason 9) in every proposal, all zeros included; **until solo-6, record 54 is refused on receipt (reason 9, before any nonce) in every proposal**, and a new design-2 creation proposal still needs record 52 = 1 (today's rule); record 54 in an INTERIM proposal and in purposes 2 to 4 is refused in every later piece too. `tests/net/test_envelope.c`: records 54 and 56 in the envelope schema (a record missing from it is refused by a real host or member as unknown). A journal test: **until solo-4, a saved factory whose proposal carries record 54, or whose `tree_profile` is version 3, is refused to load with "needs newer software"**, nothing written (solo-4 flips it: version 3 written for a fixture factory and loaded); version 4 refused the same way; a version that disagrees with the saved records refused.
- **Added.** Records 54 and 56 in `core/signing/round_msg.c` and `ports/net/envelope.c`; `GZ_TREE_LEAF_FORM_SOLO` and the profile enum in `core/tree/include/gazpacho/tree.h`; builder version 3 in the `tree_profile` writer.
- **Changed.** Nothing a live factory uses. **Deleted.** Nothing.

### solo-2: the builder, the payouts, the prefix check and the byte profile (`core/tree`)

- **Tests first.**
  - **E1 becomes permanent:** `tests/tree/test_tree_solo_e1.c` from job soloe1's branch `solo-e1-experiment`, unchanged except that its independent builder now runs against the product builder as well as against the import; registered in `core/tree/CMakeLists.txt`; its 8,664 checks kept.
  - **The six cut mutants** of #295 6.1, each killed: drop one node fewer; drop one more; skip the label check; skip the outpoint check; skip the remap; compare amounts only (`tests/tree/mutants.txt`).
  - **SOLO-X's bytes and txids** and **SOLO-P's and SOLO-RT's amounts** (R = 100, 1,000, 10,000) asserted from the product builder and payout builder.
  - **SOLO-F's floors** asserted from `core/tree/terms.c` (refused one sat below, accepted at), and the two non-monotone gaps (535,976 refused at 4 members, 442,984 at 64).
  - **RS-5** refusals by the member's checks, each with its reason and nothing signed: a channel output 1 sat short or over; a spare output; a leaf kickoff; any script path on a channel output; a missing channel payout; a payout paying the host; record 52 present; record 56 present.
  - **The byte profile** (revssb M5): `gz_tree_profile` returns SOLO for SOLO-X's tree, and a held solo tree whose records say rule 1 (or the reverse) is refused.
- **Added.** In `core/tree/shape.c` and `model.c`: the solo builder (child kinds node and channel; stock refused), bottom-up sizing R_S. In `payout.c`: payouts on node outputs and channel outputs only. In `import/tree_import.c`: the prefix check (capacity mode with c′ and stock 546, every interior level fixed, the cut with its assertions, then today's nSequence and outpoint patches and the byte compare); `gz_tree_import_distribution` in capacity mode for the solo tree. In `checks.c`: C8's solo rows (`safety-rule.md` 3a). In `terms.c`: the receipt floor of `terms.md` 4.2b, evaluated exactly at the terms' rate. In `gate.c`: the SOLO byte profile.
- **Changed.** Nothing on the path of a rule-1 factory; `propose.c` is not touched (solo-6). **Deleted.** Nothing.

### solo-3: the channel and the signer

- **Tests first.**
  - **RS-6** (unit, signer and channel engine): one wallet holding a rule-1 factory and a solo factory (fixtures); the member's commitment is signed with nSequence 0xFFFFFFFE for the first and 1 for the second, and each is refused with the other value, nothing signed.
  - **RS-2** (regtest, harness-built solo tree): a sibling broadcasts its own commitment while the shared last transaction is unconfirmed; it is refused as not BIP 68 final; m's anchor child then confirms the node, and m's channel output carries exactly 100,253.
  - **RS-2b** (regtest): the host broadcasts m's signed release at b = 0 while the last transaction is unconfirmed; refused the same way.
  - **RS-2c** (regtest; revssb L1): the host and a sockpuppet sibling sign a fresh spend of the sockpuppet's channel output at nSequence 0 as the last transaction's child, 1,000 vB at the relay floor; m's anchor child evicts it, and the test asserts the fee m's child paid (the sockpuppet package's whole fee plus the incremental relay fee on m's child) and that m's channel output then carries exactly 100,253.
  - The channel's funding outpoint is (txid of the last tree transaction, m's output index) and its amount exactly c, from the held tree (`channel.md` CN-1a).
- **Changed.** `core/channel/include/gazpacho/channel.h`: `GZ_CH_SEQ_MEMBER` becomes a value derived per factory from its saved record 54 (0xFFFFFFFE for every factory without it, so live factories are unchanged); `chan_commit.c` uses it. `signer/hold.c`: the tree hold of a solo factory binds the channel to a (last tree transaction, output) pair and derives the commitment's nSequence from the hold's own proposal; `signer/chan_sign.c` refuses a commitment whose nSequence differs. `core/node/chanpart.c`: the channel outpoint from CN-1a for a solo factory.
- **Deleted.** Nothing.

### solo-4: the exit engine, rule (iv), the host's forcing and the gate

- **Tests first.**
  - **RS-1** (regtest, harness-built): the host publishes m's path to the last tree transaction and stops, during a spike; coinless m with b = 100,000 and no host commitment sends the channel payout with an own-output child of exactly ⌈10 × 235⌉ − 13 = 2,337 and nets exactly 97,663; no wallet input is spent.
  - **RS-3** (regtest), rule (iv): with no contest, m's child takes exactly L = o(r) at its signing block from m's output; at 200 sat/vB m's automatic child takes exactly 25,000 from the channel payout's output (25% of it, below o = 46,987), nothing more is spent and the payout waits until the market falls to it; against a host pin at b = 30,000 and at b = 100,000, m's wallet takes at most L (here the anchor alone, o = 0 at the 0.1 floor in a calm market), the same at both balances; after the pin mines m gets exactly 100,000 from the channel payout.
  - **RS-3c** (regtest, #295 4.7), the fee drop, run at `-incrementalrelayfee`/`-minrelaytxfee` 0.1 and 1 sat/vB: each row of #295 4.3 under (iv) exactly: the block at which m is paid, m's spend, the host's spend.
  - **RS-3d** (regtest), an occupant: a stranger's 1,000-vB child below r on m's tree payout; m's limit is L, not the share; either the child is evicted within L, or the payout mines with it and pays m exactly 100,253 less m's child. A sibling's child at or above r is no contest: m signs nothing more, `exit_payout_held` is not raised, and the payout mines with the sibling's child. The same child, reported alike by two servers and left unmined for 2 blocks (`CLIMB`), becomes a hold the person can end: `exit_payout_held` is raised and m's automatic limit is unchanged.
  - **RS-3e** (regtest), the limit under re-pins, a raised pin and rebroadcast (revssb M1): b = 0, 50,000 and 100,000, a rise and a drop; the host re-pins after each eviction at least three times, then raises its pin ahead of m's bid each block; in a further run the host keeps every child of m's it saw and, after fees fall, drops its pin and rebroadcasts m's highest evicted child. Assert: the raised pin holds at #295 4.3c's rate; the payout mines only when the market reaches it; the fee the mined child takes from m's output is at most H, and equals `payout_hold` field 10; the wallet never signed an automatic child below H; m's net is the payout less that fee exactly.
  - **RS-3g** (regtest and API), the person's choice: with a live hold, nothing above L is spent without a confirm; the preview's `end_now_sat` equals the fee the test computes from the live conflicting package, and `held_until_sat_vb` the holder's highest rate; a confirm spends exactly `confirm_amount_sat` from m's output and the hold ends; a confirm at a mismatched amount, an expired preview, a wrong password, or a payout whose conflict is gone (`not_held`) spends nothing; a pin raised above the chosen amount brings back `exit_payout_held` and the wallet does not climb; a second confirm replaces the first and field 12 holds the higher; a restart after a confirm neither asks again nor spends twice; Y above 25% gives `possible` false and `not_possible`. **One server faking a pin** (revssb N-M1): one of three servers reports a conflicting package that the others do not; no `exit_payout_held`, the preview refuses `not_held`, and nothing is spent; two servers reporting the same real pin with different package fees give Y from the second highest of their values. **A stuck adequate child** (revssa RL-1): a child at or above a low r, reported by two servers and unmined for 2 blocks, raises `exit_payout_held` and the preview offers Y; no automatic child above L is signed.
  - **RS-3h** (unit), the estimate: r is the second highest of the answers; one inflated server out of three does not raise r, one deflated out of three does not lower it; **with one answer (however high) or none, the anchor alone, no automatic child, and `payout_hold` field 10 unchanged**, while the preview gives `end_now_sat` null and accepts an amount the person enters up to 25%; the absolute fee cap refuses an automatic child over it (verdict 2) and asks.
  - **RS-3i** (regtest), a saved rule-1 factory: its bid is today's (6.4, 5.4 budget, #247's kickoff payout), unchanged by rule (iv); `payout_hold` is never written for it.
  - **RS-3j** (regtest; revssb N-L4): with b told, at the channel output against the host's commitment paying b ≥ the channel payout's output to m less o(r), m bids nothing and the commitment confirms paying m exactly b; with b not told, m bids at most L.
  - **The load refusal flips** (solo-1's journal test): a saved factory with record 54 and version 3 now loads and its exit engine runs.
  - **RS-4** (regtest): a sibling's exit puts m's channel on chain; payments continue; at E, m gets exactly 100,000 from the channel payout, or exactly b from the host's forcing started before `host_force_by(m)` = E − 16 (T1-4).
  - **The gate** (unit): a solo factory credits only when the member holds, fully signed, every tree transaction of its path, the distribution, every tree payout of its path and its channel payout, and the byte profile equals the records'; a solo factory missing any one credits nothing.
- **Added and changed.** `core/exit/exit_engine.c`: the end-date walk of 6.4a for a solo factory (no leaf pair; rule (iv) at every payout, 5.4's climb capped at L and never below H; b told by the program for the screen, wiring `gz_xe_set_owed`, D-kickcap-2); the leaf-pair walk is unchanged for every other factory. The `payout_hold` record (`0x0007002e`) in `ports/storage/journal.c` `gz_journal_type_known`; `exit_spend` what 5; the calls and attention code of `local-api.md` 16.3a in the program's API and the web screen. `core/exit/exit_force.c`: forcing a solo factory starts at `host_force_by(m)` with the placement of 4.4a. `core/node/zbgate.c`: the gate condition of `safety-rule.md` 3a for a solo factory. `core/exit/exit_bundle.c`: no step kinds 2 and 3 for a solo factory.
- **Deleted.** Nothing.

### solo-5: the exit-cost display (FAST)

- **Tests first.** `C_E`, `C_leave` and `C_factory` for a solo factory equal SOLO-C's figures.
- **Changed.** #276's formulas for a solo factory: `C_E` is the channel payout's bump; `C_leave` over two fewer steps; `C_factory` shown as `exit.md` 5.10a says. Leaf-pair factories unchanged.

### solo-6: the switch, last (the round in the node and the program)

- **Tests first.** solo-1's "record 54 refused" test flips: a new design-2 creation proposal must carry record 54 = 1 with records 52 and 56 absent, and is refused (reason 9) without it, with 52, or with any other value. The node's design-2 round tests (`tests/node/`) propose and sign a solo tree of 4 and 23 members, with the item counts 10 and 63; the program's design-2 regtest (create, fund, pay, exit at E) runs under the solo tree and asserts every payout amount and txid against SOLO-X's shape; the RD2 host-gone regtests (`exit.md` 11.4) run under the solo tree, the rule-0 and rule-1 runs kept for saved factories.
- **Changed.** `core/node/signslot.c` and `core/tree/propose.c`: the host proposes record 54; the member accepts and requires it for new design-2 creation proposals and calls solo-2's checks. Any new core source is added to the node isolation archive.
- **Unreachable for new factories (kept for saved ones, MT-78).** The host's rule-1 proposal path (`GZ_TREE_SPARE_RULE_1` for new proposals); the leaf branch's spare, its CSV leaf and the leaf state's split (`model.c`); the kickoff and spare payouts (`payout.c`); their C8 rows, rule 1's spare checks and the leaf-kind row (`checks.c`); `pay_vs_leaf`, the spare's bid and publishing the leaf transaction (`exit_engine.c`); the spare sweep and `host_spare_by` (`exit_force.c`); the signer's spare sweep for design 2 (`signer/sweep.c`); the gate's kickoff-payout condition.

## 7. #298, and the code of #247 and #261

- **#298 (job kickcap, draft, not merged): do not merge it as it stands.** It caps the bid at T's kickoff payout, an output no new factory has. Its limit is rule (i′) of question 7, not the decided (iv). Its useful parts move into solo-4: the 25% ceiling (now part of L and the limit of the person's choice), the occupant/competitor split, and its tests reworded for the solo tree's payouts and rule (iv). Wiring b (D-kickcap-2) is owed by solo-4 for the screen. The coordinator closes or parks #298; this pass does not touch it (D-solospec-7).
- **#247 (merged: B0-1/B0-2, the kickoff payout and payouts in M2).** Its kickoff payout (`payout.c`, `checks.c`, `exit_engine.c` `pay_vs_leaf`, the gate's condition) stays for saved leaf-pair factories and is never built for a new one (MT-78). Its generic parts stay and are reused: the end-date walk, the own-output bump, 5.4's budget, the payouts-in-M2 counting (smaller counts) and the chain watch and `pchain.c` work. It is deleted when MT-78 is removed.
- **#261 (merged: #247's Lows).** Follows #247: its tests of the kickoff payout stay for saved trees; its exit-engine fixes in the generic walk stay.
- **#276 (exit-cost display).** Stays; its formulas change in solo-6.
- **#282 and #301.** Stay; #282's round is generic over items, and #301's capacity-mode glue and sizing are reused by solo-2.
- **#310 (being fixed: a higher R, the self-paying claim path).** Not adopted and not in the way: every amount here is a formula in R (5a), and rule (iv)'s figures move with R, not its text. Tower duties #310 may add are left room for.

## 8. Decisions

- `D-solospec-1 [DEVIATION] The slot-kind record — #295 6.3: a slot-kind record required in every slot proposal; #297 1.2 item 1: a new leaf_kind value; the brief: the record absent means all solo — options: (a) record 54 leaf_form = 1 marks the solo tree and record 56 slot_kinds is absent for an all-solo factory, present refused in this stage even all zeros; (b) record 56 required, all zeros for all solo; (c) a leaf_kind value in the terms — choice: (a): the tree needs a positive marker distinct from rule 0's absence, and one all-solo tree keeps one encoding; old members refuse record 54 as unknown even, old hosts are refused for record 52 — revisit at stage 2's spec, which accepts record 56.`
- `D-solospec-2 [CRITICAL] The receipt floor — E1: the import's minimum funding binds first under the solo tree (1,470 to 1,630 sat at 0.1 sat/vB); terms.md 4.2a's "never binds" is false here — options: refuse on receipt for every member count from 3 to min(target, 230); a vector-only second build below the floor; ask upstream to size its minimum by capacity — choice: refuse on receipt, every subtraction checked, no fallback; vectors at E1's twelve measured points (SOLO-F) — revisit if upstream changes its minimum or small channels are wanted.`
- `D-solospec-3 [CRITICAL] nSequence 1 on every pre-signed spend of a channel outpoint, the member's commitment and the release included — a sibling's commitment at 0xFFFFFFFE could take the shared last transaction's one TRUC child — options: nSequence 1, derived per factory from the saved record 54 independently by channel engine and signer, a mismatch refused; accept a bounded pin — choice: nSequence 1 (exit.md 5.5 mitigation 1; no cost, CN-5 already waits for confirmation); departure D3 narrowed — revisit never while the solo tree stands.`
- `D-solospec-4 [OPTIONS] The end-date bid in a contest — DECIDED by the owner on 2026-12-17 ("i'm fine with c and having an option in the user's wallet"): rule (iv) — options: #295's six rules and four structural options — choice: (iv) as #295 states it, in exit.md 6.4a step 3: every automatic child at most min(o(r), 25% of the member's output), the total bounded by the highest such limit ever signed on the payout (fix round 1, revssa M1, revssb M1), never raised by the host's share; more only by the person's action through local-api.md 16.3a, on a screen showing the cost and the wait first; saved leaf-pair factories stay on today's rule; the free hold of an away coinless member is stated, not removed — revisit if the free hold is seen in use, or if a structural option of #295 4.3d (a coin for the member) is wanted.`
- `D-solospec-10 [OPTIONS] The state and the call for the person's choice — the owner: "an option in the user's wallet"; #295 4.6 item 7: the screen says what is known, never days — options: a new Member record payout_hold with a preview/confirm pair (kind A, exact amount); reuse exit_step and exit_step_held_back — choice: the new record and calls: the history, the highest pin rate, H and the highest choice must survive a restart; a later confirm replaces an earlier one and the wallet never climbs past the highest by itself; Y comes from the live conflict, and with no live conflict nothing is spent (revssb L4, M6) — revisit if the screen's tests show the preview expiring too fast at one block.`
- `D-solospec-11 [UNCLEAR] The fee estimate at E (replaces the round-1 text; revssb M2, M3) — #295 4.6 item 2: the highest of at least two servers not run by the host's operator, which one server can inflate and which the wallet cannot verify — options: highest; second highest; median; with fewer than two, anchor only or the one answer — choice: the second highest of the wallet's own servers (5.4's three push servers); with fewer than two answers, the anchor alone, no automatic child and H never raised (fix round 2, revssa RM-1, D-revssa-3: the payout is undated and waiting loses no balance, while H would make one inflated answer stick); the person still able to enter an amount up to 25%; L's 25% and the absolute fee cap bound every case — revisit with the program's server list.`
- `D-solospec-12 [OPTIONS] When new proposals switch to the solo tree (revssa M2, D-revssa-2; owner 2026-12-17) — options: in solo-2 as first written; as the last piece — choice: last (solo-6), after the channel, signer, exit and display pieces; no commit before it proposes or accepts record 54, and no leaf-pair code is made unreachable before it — revisit never.`
- `D-solospec-13 [UNCLEAR] OPEN, owner question: the automatic total against rebroadcast evicted children (revssb M1, D-revssb-1, D-revssa-4) — the owner approved "the ordinary fee at that moment", which no option can keep once a signed child can be re-sent — options: (a) the wallet keeps trying by itself, never more than a quarter of the payout (a try at 2 sat/vB pushed out, a second at 20, re-sent after fees fall back: 4,687 paid where 457 would do on a channel payout, which (b) never pays); (b) one automatic try per payout, then waiting for fees to fall back or for the person (in the same case the payout waits, where (a) would have gone through by itself) — choice: (a) is the text in force, marked open in exit.md 6.4a and section 5, until the owner answers; (b) is a subset of its code — revisit at the owner's answer.`
- `D-solospec-14 [OPTIONS] What is a contest (revssb M6) — options: any child the member's must evict; only a conflict that does not get the payout mined at r — choice: the second: a sibling's adequate child is no contest and raises no screen unless it stays unmined for 2 blocks; a conflict counts only when two servers report the same transaction, Y is the second highest of their values, and the recorded history never makes a hold live (fix round 2) — revisit if regtest shows siblings' children often just below r.`
- `D-solospec-15 [UNCLEAR] The lobby's terms carry no tree-form marker (revssb L6) — a member and a host on different software meet only at signing, after join — options: add a terms marker (changes the outer terms and their digest); accept a refusal at signing — choice: accept for now: it is liveness only, nothing is signed and the person is told; after solo-6 every new member and host proposes and accepts the same form — revisit if mixed-version lobbies are seen.`
- `D-solospec-5 [OPTIONS] The spare-liquidity records in a solo proposal — records 32 and 34 are required and the import's prefix build reads its CSV for leaf states it then drops — options: fix 32 at 144 and 34 empty; drop both from the proposal — choice: fixed at 144 and empty (one tree, one encoding; the record table unchanged) — revisit when stocks are specified.`
- `D-solospec-6 [OPTIONS] The opt-in host reserve — OD-16 (b): 2,337 sat at 10 sat/vB, which is C_leaf; under the solo tree C_factory is 3,235 in T1-4 — options: keep the reserve at C_leaf and show C_factory (the owner's figure); raise it to C_factory — choice: keep C_leaf, show both before joining; the owner may raise it (D-sololeaf-5). Listed for the owner as a weakening of OD-16 (b)'s cover (revssa L5): under rule 1 the reserve equalled T1-4's C_factory; under the solo tree it covers 2,337 of 3,235 (T1-4) and of 11,242 (23 members) — revisit at the owner's answer.`
- `D-solospec-7 [OPTIONS] #298 — options: merge it for saved leaf-pair trees; close it; fold its limit and tests into solo-4 — choice: fold, and park #298 unmerged (the coordinator's act): its rule is (i′), not the decided (iv), and it guards an output no new factory has — revisit if saved leaf-pair factories are allowed balances before solo-4 lands.`
- `D-solospec-8 [UNCLEAR] A saved proposal whose records match no tree — none of the table's rows — options: refuse to load (fail closed, offer only the held bundle); guess the nearest tree — choice: refuse to load, nothing signed or written, the person told — revisit never.`
- `D-solospec-9 [OPTIONS] Leaf-pair code for saved factories — options: delete it now (no saved design-2 factory holds a balance); keep it until no saved leaf-pair design-2 factory is live — choice: keep it (MT-78): saved zero-balance factories must still exit and restore, as the brief requires — revisit when no such factory is live.`

## 9. What this pass did not do

- **No product code.** E1's test is not yet on any pushed branch; solo-2 brings it.
- **No code for rule (iv)**: its state, call and tests are specified (section 5, solo-4), not built.
- **No structural answer to the free hold** (#295 4.3d): it is stated, not removed.
- **Shared slots** are reserved, not specified: record 56 is refused in this stage (MT-79).
- **Payouts and commitments** still have no second build (#508's oracle, piece B5), as in the leaf-pair tree.
- **The SOLO-X vectors are unsigned.** BIP 341 digests and signatures are owed with the product builder's test.
