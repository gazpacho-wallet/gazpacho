# 10. Covenant-ready interfaces

Design proposal, draft 2, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** Gazpacho's tree is a timeout-sig-tree: every interior transaction is pre-signed by everyone under it, n-of-n, in one signing round. A covenant (CTV, BIP 119; or ANYPREVOUT, BIP 118; or variants built on CHECKSIGFROMSTACK or OP_CAT) would let the same transactions be fixed by script instead of by signatures. None is active on Bitcoin, and the designer expects none to be. **Deferred: not in the real 1.0** (after the independent check of 2026-12-10, which found the design target explicitly covenant-free: "covenants will not achieve consensus in practice", 1143/1). This file is kept as a reference for later work. It finds the places in our code and specs where "the tree is pre-signed" is assumed, and describes one boundary, a **tree backend**, that a later version could introduce so that a covenant tree becomes a new module and not a rewrite of the wallet. For the real 1.0 the only seam kept is the one that exists anyway: all transaction building goes through one builder per kind of transaction (the tree builder, the close builder), and no new code bypasses them. **No transaction changes today.** The covenant version's transactions, who signs them (nobody, for CTV templates), and the byte and fee difference per exit are described for planning only. Lane: **SAFE** for the refactor (signing, transaction building, the safety rule's checks); this document itself is docs-only.

Marks: [V] verified first-hand, with the source; [U] unverified; [I] our inference; [P] proposed here.

## 1. What it is and why

Today a factory exists only after every member and the host complete one signing round. At 127 members that is 843 group-signature items and about 10 MB of host traffic per attempt (`05-member-cap.md` 6.5) [I], and every member must be online at that moment. A covenant fixes each transaction by a hash in the output it spends. Nobody signs it; anyone can complete it. So:

- the host can build and fund a tree alone;
- a member need not be online when its factory is made;
- the round's size limits (`05-member-cap.md`) mostly vanish;
- the "two trees on one outpoint" danger the safety rule guards against (C7, H11) cannot arise, since the output commits to exactly one tree.

**Who gains.** Members who are often offline (phones). Hosts running large factories and ladders. **Why write it down now, and not build it.** The code that would change is being reworked for the member cap (`05-member-cap.md`) and design 2. Draft 1 argued for drawing the boundary during that rework; that is withdrawn for the real 1.0 (section 10, first line): with no covenant in sight, the rework should stay as small as its own purpose. Writing the seams down now means the later work starts from a map.

## 2. The designer's version

**No consensus changes, and covenants are not expected.** "We must do so without any blockchain consensus changes." And: "If a consensus change cannot achieve practical consensus within a time shorter than a halvening period, it will not ever happen, thus leading to ossification in practice (smaller and more easily-digestible changes may still push through, but more complex changes, like covenants, will never reach consensus)." (Delving 1242/1, section Introduction) [V]. The first version is blunter: "covenants will not achieve consensus in practice, as pointed out above (`OP_CTV` was largely finalized in 2020, and has not achieved consensus in 2024, thus will never achieve consensus due to exceeding the halvening period; `SIGHASH_NOINPUT` has even worse prognosis)." (Delving 1143/1, section Introduction) [V].

**The tree is an emulated CTV tree.** "Timeout trees are a mechanism that combines `OP_CTV`-trees with a timeout. Without `OP_CTV`, a variant can be created where the `OP_CTV` covenant is enforced by consensus signing of all participants. This variant (which I call timeout-sig-trees) is what I will focus on here." (Delving 1242/1, section Timeout Trees) [V]. So a CTV tree is the designer's own starting point, and our tree is its stand-in. The transactions are the same; only what enforces them differs.

**What CTV would buy, and its drawback** (laddering): "Unfortunately, due to a lack of covenants, clients need to come online on the specific times that the LSP is constructing the new factory. If they miss the exact time, they need to try on the next day of the dying period; if they miss the last day of the dying period they ***MUST*** exit the mechanism, with all the costs implied by the exit. `OP_CTV` would allow LSPs to preemptively add the client to the new factory without the client needing to be online immediately (the client can come online at *any* time within the dying period, unlike the non-covenants style where the client has to come at *one* of the specific times a channel is opened within the dying period). However, this has the drawback that if the client actually *does* exit instead of going to the new factory, the LSP is forced to lock up its funds for the next active period, and since the client has left the LSP, will not be able to get a signature needed to reallocate funds inside the offchain mechanism, impacting neighboring clients in the tree (i.e. the *other* clients in the same tree cannot buy cheap liquidity offchain either, due to the LSP preemptively adding the client but the client exited the LSP and presumably wants nothing to do with the LSP or its service)." (Delving 1242/1, section The SuperScalar Mechanism, Laddering) [V].

**OP_CAT.** A pointer the designer relayed: "possible constructions that ***might*** be workable for sign-only-once today without `OP_CAT`" (Delving 1143/11) [V]. He gives no OP_CAT design.

**Where the designer is silent:** ANYPREVOUT for the tree (he mentions `SIGHASH_NOINPUT` only to dismiss its chances), CHECKSIGFROMSTACK, script forms, byte costs, and how a wallet should be built to switch. Those are ours.

**Upstream, as evidence only.** The saved copy of superscalar.win (2026-12-06) says a CTV factory would not need all clients online at construction, and that APO would replace the Decker-Wattenhofer layers with eltoo: "APO would supersede the Decker-Wattenhofer component, but the rest of SuperScalar (timeout-sig-trees, laddering, tree topology) would remain" [U: evidence only].

## 3. Where Gazpacho stands today

No covenant code exists, and no spec mentions one beyond quoting the designer (`docs/design-2026-12/LADDERING.md`, `LADDERING-DESIGN.md` D10, `EXIT-FEES.md`) [V]. What matters is where "pre-signed" is built in. Read on main, 2026-12-10 [V]:

| Seam | Where | What assumes signatures today |
|---|---|---|
| Shape, sizes, fees | `core/tree/shape.c`: `gz_tree_params`, `gz_tree_requirement`, `gz_tree_node_count`; `core/tree/include/gazpacho/tree.h`: `gz_tree_vsize`, `gz_tree_fee` | `vsize(k) = 81 + 43·k`, which counts "a witness of one 64-byte signature" (`spec/terms.md` 4.2) |
| Building the tree | `core/tree`: `gz_tree_build` (the rules); `core/tree/import/tree_import.c`: `gz_tree_import_build` (the imported SuperScalar code); `gz_tree_import_compare` | Each `gz_tree_node_t` carries `internal`, `merkle`, `tweak` and a key-path `sighash` |
| Two builders already | `gz_tree_build` and `gz_tree_import_build`, compared byte for byte (`spec/safety-rule.md` C1) | **This is already a backend seam**: two implementations of one job, one checked against the other |
| Payouts (design 2) | `core/tree/payout.c`: `gz_tree_payouts`, `gz_payout_tx` | Payouts are pre-signed items of the creation tier (`spec/signing-round.md` 5) |
| The member's checks | `core/tree/checks.c`: `gz_tree_member_check`, `gz_tree_d2_*`; `spec/safety-rule.md` C1 to C11 | C1: the funding script "must be the BIP 86 key of the MuSig2 aggregate of the participant keys"; C6, C7, C10, C11 speak of partial and final signatures |
| The signing engine | `core/signing`: `gz_sign_build_fn` fills `gz_sign_def_t.items`; "each node i of the tree is one item" (`tree_import.h`) | Every tree node and payout is an item |
| The tree digest | `gz_tree_digest`; `spec/messages.md` 7.12 | Covers every item's signature digest |
| The exit engine | `core/exit/include/gazpacho/exit_engine.h`: `gz_xe_tree_in_t` (`tree`, `sigs`, `verify`), `gz_xe_plan_member`, `gz_xe_plan_host`; `GZ_XE_MAX_SIGNED` | A step is the unsigned bytes plus one 64-byte witness; `verify` is "the program's BIP 340 check" |
| What a spend means | `spec/exit.md` 8, classes S1 to S9 | Which transactions can spend a tree output |
| Journal | `spec/journal.md`: `exposure` (`0x00020006`), `round_signed` (`0x00020008`), `exit_plan` (`0x00070002`, field 18 "the derived tree profile"), `tree_profile` (`0x00030008`: "the builder pin (the import's commit id ...)") | Exposure exists because partial signatures are released; `tree_profile` already names the builder |
| Tower | `spec/watchtower.md` | Channel penalties only; the payout blob (2.6) is a complete transaction. **Not tree-specific** |

Owner decisions in force that touch this: design 2 (2026-12-03); nSequence 1 on every design-2 tree transaction (decision 3); one pre-signed rate per transaction, no ladders (decision 3; `terms.md` 4.4); signet, testnet and regtest only.

## 4. Transactions and who signs each

**Today: no transaction changes.** The rest of this section describes the covenant version, for planning.

### 4.1 The CTV version of a design-2 factory [I]

CTV (BIP 119) checks that the spending transaction matches a 32-byte template hash. The hash commits to the version, the lock time, the input count, the sequences, the outputs and the input's index, but not to the outpoint spent [U: BIP 119's text, not re-read for this file]. So a template can carry TRUC version 3, nSequence 1 and lock time E, as design 2 needs. The tree is built **bottom up**: a node's template hash depends on its outputs' scripts, which contain its children's hashes.

| Transaction | Inputs | Outputs | Signers | Lock time / nSequence | Fee source |
|---|---|---|---|---|---|
| Funding | The host's coins | P2TR: internal key the MuSig2 aggregate of host and members (cooperative close only), leaf A `<h(root kickoff)> OP_CTV`, leaf B `<h(distribution)> OP_CTV` | Host alone | Host's choice | Host |
| Root, interior and leaf kickoffs | One parent output, by its CTV leaf | Child outputs (each with its own child-template and payout-template leaves), P2A | **Nobody**: the witness is the leaf script and its control block | 0 / 1 (fixed by the template) | Prepaid in the template at R, as today; above R a child on the P2A |
| Leaf transaction | Leaf kickoff output, by its leaf | Channel output: key MuSig2(host, member), leaf `<h(channel payout)> OP_CTV`. Spare output: the host's CSV leaf and a payout leaf | Nobody | 0 / 1 | Same |
| Distribution, tree, channel and spare payouts | One shared output, by its payout leaf | As today (`spec/exit.md` 3.1) | **Nobody** | E / as today | From the spent output, as today |
| Commitments, penalties, HTLC transactions | The channel output, key path | `spec/channel.md` | Host and member, as today | `spec/channel.md` | `spec/channel.md` |
| Later pseudo-Spilman leaf updates (`02-liquidity-sales.md`) | The leaf's outputs, key path | As today | Host and member | As today | As today |
| Cooperative close (PR #210) | Funding, key path | As #210 | Everyone, as #210 | As #210 | As #210 |

So the CTV version removes every **group** signature from creation. Two-party signatures stay: each channel's commitments, and each leaf's later updates. A member signs only its own channel, and only when it arrives.

### 4.2 Other covenants

| Covenant | How the tree would be enforced | Who signs at creation | Note |
|---|---|---|---|
| CTV (BIP 119) | Template hash per output, as 4.1 | Nobody | The closest fit: the designer's own "OP_CTV-trees" |
| APO (BIP 118), signed by the members | Each node signed with ANYPREVOUT by everyone under it | Everyone, as today | Signatures do not commit to the outpoint, so a tree could be signed before the funding txid is fixed. Not an onlineness gain. Its use for us is eltoo for timed layers (`03-timed-levels.md`) and channels [I] |
| APO "known key" | A signature with a key whose secret is public, fixed in the script; anyone can reproduce it, so it acts as a template | Nobody | Larger witness (4.3); same shape as CTV [U] |
| CTV + CHECKSIGFROMSTACK | Templates for the tree; rebindable signatures for state layers | Nobody for the tree | Proposed together in some soft-fork bundles [U]; same tree as CTV |
| OP_CAT (BIP 347) with Schnorr tricks | Introspection by script | Nobody | Witnesses of hundreds of bytes [U]; no design from the designer |

### 4.3 What every backend must still deliver

Whatever enforces the tree, the wallet needs the same things from it: the list of transactions; which of them a member holds for its path and its payout path; for each, complete bytes that a node will accept; who can spend each output and from when; and a digest that names the tree. Section 6 of `exit.md`, the bundle, the tower and the interface depend only on those.

## 5. States and paths

### 5.1 Today

No new state. The refactor of section 9 must leave every path of `spec/exit.md` 7 and `signing-round.md` 7 unchanged, byte for byte.

### 5.2 The CTV version, for planning [I]

| Path | Trigger | Who acts | End state | Worst loss per party |
|---|---|---|---|---|
| CV-1 Creation | Host builds the templates and funds | Host alone | Funded, waiting for members | Host: its capital is committed before anyone joins |
| CV-2 Member arrives | Member online in the window | Member checks the funding script against the templates it rebuilds (C1), then signs commitment 0 with the host | Live for that member | None |
| CV-3 Member never arrives (preemptive add) | Member stays away or exits elsewhere | Host | Under design 2 the member's channel payout at E pays it its capacity, though it never joined | **Host:** each absent member's capacity plus spare share at E, unless the host forces that path before E at its own cost. This is the designer's drawback made worse by design 2 |
| CV-4 Funding does not match the templates | Hostile or faulty host | Member | Refuses: never credits anything (C1, C11) | Member: none; it signed nothing |
| CV-5 Leaving alone | Member | Member broadcasts its path: templates need no signature | As today | As today, with the byte difference of section 6 |
| CV-6 Host silent to E | — | Anyone | Every member paid by the distribution or the payouts | Host: as `05-member-cap.md` 6.2 |
| CV-7 Restart mid-creation | Any party | — | Nothing to resume for the tree: no nonces, no partial signatures | None |
| CV-8 Reorganisation | Chain | Engines | Template txids are fixed by the bytes, as today's are | As today |
| CV-9 Old state | — | — | No timed layer in the first milestone; with timed layers, see `03-timed-levels.md` | — |
| CV-10 Same funding script used twice | Host error or griefing | Host | Both outputs carry valid, identical trees | Host: pays twice. Members: gain |

## 6. Accounting to the satoshi

### 6.1 Conservation

Unchanged by the backend. `funding_amount = Σ (channel + spare) + Σ (fee + 240)` over the tree (`05-member-cap.md` 6.1). What changes is each transaction's virtual size, and so its fee at R, by the witness.

### 6.2 Bytes per tree transaction

A tree transaction with k P2TR outputs and its P2A has 64 + 43·k bytes without witness (`spec/terms.md` 4.2) [V]. Its weight is 4 × (64 + 43·k) plus the witness and, when there is a witness, 2 bytes of marker and flag. Every output stays 43 bytes (a 34-byte script), so only the input's witness differs [I]:

| Form | Witness (bytes) | Extra weight | vsize | vs today | 2-output node | Fee at 0.1 sat/vB |
|---|---|---|---|---|---|---|
| **Today: pre-signed, key path** | 1 + (1 + 64) = 66 | 68 | 81 + 43·k | — | 167 | 17 |
| CTV, taproot, one leaf | 1 + (1 + 34) + (1 + 33) = 70 | 72 | 82 + 43·k | +1 | 168 | 17 |
| CTV, taproot, two leaves (child template; payout at E) | 1 + 35 + (1 + 65) = 102 | 104 | 90 + 43·k | +9 | 176 | 18 |
| CTV, P2WSH `OP_IF <h1> OP_ELSE <h2> OP_ENDIF OP_CTV` (70-byte script) | 1 + 2 + 71 = 74 | 76 | 83 + 43·k | +2 | 169 | 17 |
| CTV, bare output (`<h> OP_CTV` as the output script) | none | 0 | 64 + 43·k | −17 | 150 | 15 |
| APO "known key", taproot, two leaves | about 1 + 101 + 66 = 168 [U] | about 170 | about 107 + 43·k | about +26 | about 193 | 20 |

The script is `OP_PUSHBYTES_32 <hash> OP_CTV`, 34 bytes. A control block is 33 bytes plus 32 per level of the script tree. Under design 2 every interior output has two ways out (its child and its payout at E), so the two-leaf row is the realistic taproot form. The bare form allows only one way out per output, so it cannot carry design 2's payout leaf; whether nodes relay bare CTV outputs is not settled [U].

### 6.3 Per exit: the deepest member of a 127-member factory

Shape [8, 4], D = 4: six tree transactions of 425, 253, 167, 167, 124 and 167 vB today, 1,303 vB, fees 43 + 26 + 17 + 17 + 13 + 17 = 133 sat at 0.1 sat/vB (`05-member-cap.md` 6.3) [I]. Each fee is ⌈rate × vsize⌉ per transaction:

| Form | Path vsize | Δ vB | Fees at 0.1 sat/vB | Δ sat | Fees at 10 sat/vB | Δ sat |
|---|---|---|---|---|---|---|
| Today, pre-signed | 1,303 | — | 133 | — | 13,030 | — |
| CTV, taproot, one leaf | 1,309 | +6 | 133 | 0 | 13,090 | +60 |
| CTV, taproot, two leaves | 1,357 | +54 | 139 | +6 | 13,570 | +540 |
| CTV, P2WSH two-branch | 1,315 | +12 | 133 | 0 | 13,150 | +120 |
| CTV, bare | 1,201 | −102 | 121 | −12 | 12,010 | −1,020 |

All [I]. Anchors (6 × 240 = 1,440 sat) and the commitment are the same in every form. **Per exit the difference is a few satoshis at 0.1 sat/vB, and under 8% of the path's bytes either way (+4% for two taproot leaves, −8% for bare CTV).** A channel payout spending a channel output by its one payout leaf would be 125 vB against today's 124 [I].

### 6.4 Where the real difference is: creation

At 127 members (design 2), creation today is 843 items, 2,492 nonces, about 10 MB of host traffic per attempt and every member online (`05-member-cap.md` 6.5) [I]. The CTV version has no group-signature items at all: the host computes 843 template hashes, and each member checks its own path's by rebuilding them. No on-chain byte changes for that; the saving is time, traffic and the members' presence.

## 7. What must be online when

- **Today:** unchanged.
- **CTV version [I]:** the host, to build and fund; each member, once, at any time before it wants a balance in the factory, to check the funding and sign commitment 0 with the host. Members need not be online together. For exits and the end date, as today.
- **Tower:** unchanged; it keeps channel penalties and payout blobs, both complete transactions.

## 8. Threat model

For the CTV version [I]:

- **Hostile host.** It can fund an output whose script does not match the templates it announced. Answer: the member rebuilds every template on its path and payout path from the terms and checks the funding script's leaves (C1, rewritten per backend), and credits nothing before that and burial (C11). It can add a member who never agreed (preemptive add). The member loses nothing; the host bears the drawback the designer names, and under design 2 pays that member its capacity at E.
- **Sockpuppet members.** Today they can stall a signing round. With templates there is no round to stall for the tree. They can still refuse commitments for their own channels only.
- **Hostile third party.** Anyone can broadcast a template transaction, as anyone holding today's signed tree can (every member). Pinning on P2A anchors is unchanged (`exit.md` 5.5).
- **Rebinding (APO).** ANYPREVOUT signatures bind to outputs, not outpoints, so a tree signed for one funding output could be replayed on another output with the same script. Our C7 and H11 assume each tree belongs to one outpoint. An APO backend must use per-factory keys (already true: fresh factory keys per lobby, `signing-round.md` 2) and the spec must say why replay gains nothing [I].
- **Stealing or censoring server.** Unchanged.

## 9. Spec changes

**No spec change is needed for the real 1.0.** The interface below is for a later version, adopted only if a covenant nears activation.

### 9.1 The tree backend [P]

One boundary in `core/tree`, which the signing engine, the member checks, the exit engine and the journal call. Today's pre-signed tree becomes its first and only implementation, byte for byte the same.

| Operation | In | Out | Pre-signed backend (today's code) | A covenant backend |
|---|---|---|---|---|
| `size` | Frozen terms, member count | Shape, D, tree transactions, **items**, funding amount, each transaction's vsize | `gz_tree_params`, `gz_tree_node_count`, `gz_tree_requirement`, `gz_tree_vsize` | Same split rules; its own vsize per witness form (6.2) |
| `funding_script` | Participants, tree | The funding output's script | BIP 86 key of the MuSig2 aggregate (C1) | MuSig2 key path plus the root and distribution template leaves |
| `build` | `gz_tree_build_in_t` | Every transaction | `gz_tree_build`, checked by `gz_tree_import_build` and `gz_tree_import_compare` | Templates, bottom up |
| `payouts` | Tree, E, R, payout scripts | Payouts and the distribution | `gz_tree_payouts`, `gz_payout_tx` | The same transactions, committed by leaves |
| `check` | Proposal, own keys, conditions | Verdict (`gz_chk_t`) | `gz_tree_member_check`, `gz_tree_d2_*` | Rebuild and compare template hashes; the C8 rows unchanged |
| `items` | Tree, payouts | Group-signature items for the round | Every tree node and payout | None |
| `digest` | Tree, payouts | The tree digest | `gz_tree_digest` (`messages.md` 7.12) | Over template hashes |
| `complete` | Tree, finals (if any) | Broadcastable bytes for every held transaction | Unsigned bytes + the final signature | Unsigned bytes + leaf script + control block |
| `held` | Tree, member or host | Path steps and payout path | `gz_xe_plan_member`, `gz_xe_plan_host` | Same |
| `verify_spend` | Transaction, spent amount and script | Valid or not | `gz_xe_tree_in_t.verify` (BIP 340) | Template hash and control block check |
| `spenders` | A tree output | Every transaction that can spend it, and from when | C5's list; `exit.md` 8's classes | The leaves of that output |

Rules for the boundary [P]:

1. The backend is a frozen term of the lobby (a new term, number assigned at spec time), with one valid value today. A member refuses any other (C8, fail closed).
2. The journal names it: `tree_profile` gains a backend field beside its builder pin, and `exit_plan` field 18 is read together with it (new field numbers assigned at spec time). An unknown backend at load is a corrupt journal, as an unknown profile is today.
3. Nothing outside `core/tree` reads `internal`, `merkle`, `tweak` or `sighash` of a node. The signing engine gets items from `items`; the exit engine gets bytes from `complete` and checks with `verify_spend`.
4. Witness sizes are never constants outside the backend (`GZ_XE_MAX_SIGNED` and `vsize(k)` become backend values).
5. The safety rule's checks stay the member's own: each backend implements C1, C2 and C5 for its form; C6, C7, C10 apply to whatever items the backend has, and are vacuous when it has none.

### 9.2 Spec sections that would change when the boundary is adopted

| Spec file and section | Change |
|---|---|
| `spec/terms.md` 4.2, 7 | vsize and fee per backend; the backend term; M2 counts the backend's items |
| `spec/safety-rule.md` C1, C5, C6, C7, C11 | "Signed" read as "complete under the backend"; the funding-script check per backend; exposure only for items that exist |
| `spec/signing-round.md` 5, 13 | Items come from the backend; a backend with no tree items makes the creation tier channel-only |
| `spec/messages.md` 7.2, 7.12 | The proposal names the backend; the digest's definition per backend (a new digest tag, assigned at spec time) |
| `spec/exit.md` 3, 6.8, 8 | Steps are "complete bytes from the backend"; spend classes from `spenders` |
| `spec/journal.md` | `tree_profile` and `exit_plan`: the backend field |
| `spec/watchtower.md` | None |

## 10. Options and recommendation

- `[OPTIONS] Covenant interfaces in the real 1.0 — designer: "covenants will not achieve consensus in practice" (1143/1), and the design target is covenant-free; independent check of 2026-12-10: drop for 1.0 — options: (a) nothing; (b) document the seams only; (c) the interface of 9.1 with today's tree as its only backend; (d) build a covenant backend — choice: (b), and **not** (c) in the real 1.0: draft 1 proposed folding (c) into 05's engine rework, which is withdrawn, since an unused abstraction in the SAFE signing path is review cost with no user benefit. The only seam kept is the cheap one that exists anyway: every transaction is built by one builder (the tree builder and the close builder), so a later backend replaces a module, not the wallet. This file stays as the reference for that later work — revisit if a covenant soft fork gets a release with activation parameters, or the owner asks for a test-network experiment.`
- `[OPTIONS] Which covenant shapes the interface — designer: "OP_CTV-trees" are the original; upstream: CTV for construction, APO for state layers — options: shape it for CTV; for APO; generic — shape it on what every backend must deliver (4.3) and test it against a CTV mock, since CTV is the designer's own model and the smallest change — revisit if APO or CAT gains activation first.`
- `[OPTIONS] Script form of a CTV node — none from the designer — options: taproot two leaves (+9 vB a node), P2WSH two-branch (+2 vB), bare CTV (−17 vB, one way out only, relay unsettled) — taproot two leaves: P2TR everywhere matches C8's payout-script rule and keeps a key path for cooperative spends; the cost is about 6 sat per exit at 0.1 sat/vB — revisit with real fee data or if bare CTV becomes standard and design 2 is re-cut to one payout per path.`
- `[CRITICAL] Preemptive add under design 2 pays absent members — designer: preemptive add locks the LSP's funds (1242/1, Laddering); design 2 (owner, 2026-12-03): every member paid at E — options: (a) no preemptive add; (b) preemptive add with a host-only reclaim before E for members who never activated; (c) accept the cost — (a) for any first covenant backend: (b) puts a host-only path back on outputs members rely on, which is what design 2 removed; (c) is a host business decision the owner must make — revisit when the owner prices preemptive add, or a template scheme lets activation change the payout without a host-only path.`
- `[OPTIONS] What C7's exposure record means without group signatures — safety-rule.md C7: recorded before partial signatures are released — options: drop it for template trees; keep a "known factory" record so the member still follows the factory — keep a record (kind assigned at spec time), because the member must still watch a factory it may hold a channel in, but drop the one-tree-per-outpoint check, which a template output enforces by itself — revisit at the covenant backend's spec.`
- `[UNCLEAR] The tree digest for a template tree — messages.md 7.12: over item signature digests — options: hash of the template hashes in node order; the root template hash alone — the root hash commits to the whole tree, but a list keeps per-node comparison for diagnostics; choose the list, tagged with a new tag — revisit at spec time.`
- `[UNCLEAR] APO replay across outputs — no spec covers outpoint-free signatures — options: forbid APO backends; allow with per-factory keys and a replay argument — forbid until a reviewed argument exists (fail closed) — revisit if APO activates.`
- `[OPTIONS] Testing a covenant backend — no covenant on our networks; a covenant-enabled signet exists through a separate node implementation [U] — options: unit mocks only; a separate covenant-enabled test node — unit mocks only, since the shared signet node must not be touched and a new node is an owner decision — revisit if the owner approves a separate test node.`

## 11. Tests and signet proofs

**Now (with the 9.1 refactor):**
- Golden tests: for each vector of `tools/spec-vectors.py` (T1 at 3 to 16 members, 64 and 127 in one process), the backend interface produces the same transactions, txids, amounts, items and tree digest as today's code, byte for byte.
- The member's checks through the interface refuse exactly what they refuse today (every existing C1 to C11 test, unchanged; no test loosened).
- An unknown backend in the terms is refused on receipt; in the journal at load it is a corrupt journal. Assert the refusal reason and that no seat or coin moved.
- A **mock template backend** in unit tests only: zero items; the exit engine accepts its complete bytes via `verify_spend`; a path built from it has the txids the mock computed; the signing engine runs a creation tier with channel items only. It proves the seams, not a covenant.

**Later (a real covenant backend):** regtest on a covenant-enabled node; outcomes asserted as in `05-member-cap.md` 11 (amounts to each payout script, txids, who can spend each output and from when); the byte table of 6.2 measured.

**Signet:** none until a covenant is active on a network the owner approves.

## 12. Dependencies

- `05-member-cap.md`: its signing-engine rework does **not** take on this boundary in the real 1.0; a later backend reuses its per-round sizing.
- `04-rotation-laddering.md`: preemptive add and the dying period.
- `03-timed-levels.md`: APO's eltoo would replace Decker-Wattenhofer layers.
- `02-liquidity-sales.md`: leaf updates stay two-party signatures under any backend.
- `08-phone-wake.md`: what offline members gain.
- `11-release.md`: the backend term in the release's version rules.
- Specs: `spec/safety-rule.md` C1 to C11, `spec/signing-round.md` 5 and 13, `spec/messages.md` 7.2 and 7.12, `spec/exit.md` 3, 6.8 and 8, `spec/journal.md` (`tree_profile`, `exit_plan`), `spec/terms.md` 4.2.
- PR #210 (cooperative close: the funding's key path stays a signature by everyone).
- Owner decisions: design 2 (2026-12-03); decision 3 (nSequence 1, one rate); the scope decision of 2026-12-09 naming covenant-ready interfaces.

## 13. Effort estimate

| Work | Lane | Builder-days |
|---|---|---|
| This document | Docs only | done |
| Later: spec text for the boundary (9.1, 9.2), two reviews | SAFE (rule-changing specs) | 3 |
| Later: refactor to the interface, today's tree its only backend, no byte change | SAFE | 7 |
| Later: golden tests and the mock template backend | SAFE | 3 |
| Later: reviews (two), mutants of changed lines, fixes | SAFE | 2 |
| **For the real 1.0** | | **0**: deferred; the one-builder rule costs nothing extra |
| Later, if a covenant nears activation: the interface work above | | about 15 |
| A real CTV backend (only after activation on a usable network) | SAFE | 20 or more, not estimated further |
