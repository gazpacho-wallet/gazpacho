# 5. Lifting the 23-member cap: 64 first, then by measurement

Design proposal, draft 2, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** The program forms, funds and runs a factory of at most 23 members. From 24 members on, the host refuses its own terms when the lobby opens (`400 bad_terms`), before any seat is taken and before any coin moves (`docs/notes/big-factory.md`, PR #213, merged) [V]. The tree code itself already builds, signs, funds and exits at 64 and 127 members in one process. The cap is not a protocol limit. It is the signing engine's array of 64 items, with two caps of 32 behind it (participants and lobby seats). This file says where each limit sits in the code, why the real cap under design 2 is about 10 members and not 23, and what raising the limit needs (signing round, nonces, memory, messages, TRUC limits, exit path, payouts, mass exit, the host's capital). After the independent check of the full scope (2026-12-10) the raise is **staged**: stage A, for the real 1.0, is **64 members**; stage B, toward 127, comes only after signet measurements at 64. 127 is superscalar.win's figure, not the designer's, who works with 8-client examples and speaks of "several dozen clients" (1242/1). The project's three different maxima (512 in `docs/DESIGN.md`, 256 in `GZ_TREE_MAX_MEMBERS`, 230 for the design-2 distribution) are reconciled to **one stated maximum, 230, while the distribution transaction is TRUC**. Accounting is given to the satoshi at 64 (stage A) and at 127 (stage B, for reference). Lane: **SAFE** (the signing engine, the safety rule's member checks, transaction building).

Marks: [V] verified first-hand, with the source; [U] unverified; [I] our inference; [P] proposed here.

## 1. What it is and why

A factory shares one on-chain output among many members. The cost of that output, its funding transaction and the host's coins tied up behind it, is spread over the members. More members per factory means a lower cost per member, and fewer factories for the host to run. The designer's whole aim is to amortise on-chain cost "across multiple new users to keep the cost of each one low" (Delving 1242/1, section Introduction) [V].

Today a host can seat at most 23 members. A host that wants 100 customers runs five factories, pays five funding transactions, and runs five signing rounds. The upstream project's site states 127 members per factory as its "design maximum" and says it has run that size on regtest and signet (saved copy of superscalar.win, 2026-12-06) [U: evidence only].

**Who gains.** The host: fewer factories, fewer funding transactions, fewer rotations per member. Members: a lower share of the fixed costs. **Who pays.** Every member waits for a larger signing round, and one more tree level sits on each member's exit path at 127 members (section 6).

## 2. The designer's version

**The designer states no maximum.** His scale words are "several dozen clients" as the size at which chained exits stay reasonable (1242/1) [V: as read by the independent check, 1242/1 line 502] and "dozen millions" of users overall across many factories (1143/3). Delving 1242/1 works its examples with 8 clients ("if the LSP `L` has 8 clients `A` to `H`", section Timeout Trees) and notes that 16 clients at arity 2 still need "4 transactions, plus the Poon-Dryja unilateral close transaction" (section Timeout-tree-structured Decker-Wattenhofer) [V]. No post we hold names a maximum. The "127" comes from the upstream site, which ties it to "128 MuSig2 signers = LSP + 127 clients" [U]. BIP 327 has no such limit, and our own check signed a root with 1,001 signers (`docs/notes/tree-scale-check.md`, table "Limits", `MUSIG_SESSION_MAX_SIGNERS`) [V].

**What the designer does say about size.**

- Scale is why offline members matter: "As the number of users sharing a single UTXO increases, the probability of one or more of them being offline increases. Thus, when scaling to large numbers of end-users, resilience against some of the end-users not being able to come online is a necessity." (Delving 1242/1, section Introduction) [V].
- Tree height costs exits: "Greater tree height means more transactions published onchain in a unilateral exit case." (Delving 1242/1, section Arity and Tree Structuring Decisions) [V].
- Wide upper levels are his answer: "The tree can have low arity near the leaves, then increase the arity when building nodes a few levels away from the leaves." and "Beyond a few layers away from the leaves, we could entirely remove state transactions" (same section) [V]. Gazpacho's 1.0 trees are exactly that: every interior level fixed (advanceless), wide near the root.
- High-uptime grouping: "The LSP can group together clients with high uptime and put them into higher-arity nodes." (same section) [V].

**Where the designer is silent:** how many members one signing round can gather, message sizes, the host's capital per factory, and the end-date distribution's TRUC limit. Those are ours.

## 3. Where Gazpacho stands today

### 3.1 The limit that binds: 64 items, hence 23 members

The check is **M2**, `gz_terms_check_tree_size` in `core/tree/terms.c`. It computes the tree for the terms' target member count and refuses when the tree has more transactions than `max_nodes` [V: read 2026-12-10]. The host calls it at the lobby's open through `gz_la_decode_terms_cap` in `core/lobby/fit.c`, and a member calls it on receipt in `core/lobby/member.c`. The cap passed in is `GZ_SIGN_MAX_ITEMS`, set in `core/node/lobbyslot.c` ("the engine signs at most so many (M2)") [V].

`GZ_SIGN_MAX_ITEMS` is **64**, in `core/signing/include/gazpacho/signing.h`. The comment above it gives the reason: "Participant and signer sets are uint32_t bit masks, so 32 is the ceiling; Slice 1's T1 at 16 members needs 17 participants and 45 items" [V]. So 64 is a size chosen for Slice 1's 16-member test, with room to spare. It is not a protocol number.

**Why 64 items means 23 members.** The tree counter is `node_count` in `core/tree/shape.c` (`gz_tree_node_count`) [V]. With one member per pseudo-Spilman leaf and two-way levels under the wide levels (`spec/terms.md` 4.2's split rule):

- a one-member leaf is 2 transactions (its kickoff and its leaf transaction);
- a two-way subtree of m members is 3m − 1 transactions (2m for the leaves, m − 1 two-way nodes);
- a root of width k over such subtrees is 1 + Σ(3mᵢ − 1) = 3n − k + 1 transactions.

The shape table the large-factory test uses gives width 8 from 17 to 64 members (`tests/program/big_factory.py`: "up to 4: no interior level; 16: [4]; 64: [8]; 128: [8, 4]") [V]. With k = 8 the tree has 3n − 7 transactions: 62 at 23 members, 65 at 24 [I; agrees with the test's 62 at 23 and with its refusal at 24, `docs/notes/big-factory.md` table "Results"] [V]. So **23 = ⌊(64 + 7) / 3⌋**. With the widest level that keeps its anchor (15, `tree-scale-check.md` reading 5), the same 64 items would allow 26 members [I].

### 3.2 Under design 2 the real cap is about 10, not 23

**M2 counts tree transactions only.** Under design 2 the creation tier also holds every payout and the distribution transaction: "The creation tier holds every payout and the distribution transaction under design 2" (`spec/signing-round.md` 5, and the change log of 2026-12-08) [V]; "a signer gives one nonce per item it signs, so one per payout" (same section) [V]. A payout exists on every shared output (`spec/exit.md` 2, "Shared output"; `spec/safety-rule.md` C8 payouts row): the funding output (the distribution transaction), every tree output into a child tree transaction except the leaf kickoff's output into its leaf transaction, every channel output, and every spare-liquidity output large enough [V].

So under design 2, with T tree transactions and n members [I]:

- payouts = 1 + (T − 1 − n) + 2n = T + n;
- items = T + payouts = 2T + n.

With the test's shape [4] for up to 16 members, T = 3n − 3 and items = 7n − 6: **64 items hold 10 members** (64 items exactly), 11 members need 71 [I]. With [8], items = 7n − 14, so 11 members [I].

**With the kickoff payout (B0-1, 2026-12-13; `exit.md` 3.1, owner OD-1 (a)).** The leaf kickoff's output into a one-member leaf now has a payout too, so every tree input below the root has one: payouts = 1 + (T − 1) + 2n = T + 2n, items = 2T + 2n. Shape [4]: items = 8n − 6, so **64 items hold 8 members** (58), and 9 need 66; 10 need 74 and 11 need 82. T1-4: 11 transactions, 19 payouts (15 before), 30 items. M2 counts exactly this under design 2 (`gz_tree_item_count`, `gz_terms_check_tree_items`; the test `tree_d2`, R-B0-2, reconciles it with the builder at every T1 size) [V]. Payout items are not yet built into `core/signing` on main or on the open design-2 branches (#193, #194, #205; checked by search 2026-12-10) [V]. When they are, M2 must count them, or a lobby that M2 accepted fails at signing (section 10, first line).

### 3.3 Every limit on the way to 127

| Limit | Value | Where (file, symbol) | What it bounds | At 127 members, design 2 |
|---|---|---|---|---|
| Items per round | 64 | `core/signing/include/gazpacho/signing.h`, `GZ_SIGN_MAX_ITEMS`; `gz_sign_def_t.items[]` | Transactions signed in one round | 843 needed [I] |
| Participants, signers per item | 32 | `signing.h`, `GZ_SIGN_MAX_PARTICIPANTS`, `GZ_SIGN_MAX_SIGNERS` (uint32_t bit masks) | Host + members; signers of the root and the distribution | 128 needed |
| Count fields | uint8_t | `signing.h`, `gz_sign_item_t.n_signers`, `gz_sign_def_t.n_participants` | At most 255 | Fits 128; not 257 |
| Engine's wire copy | 32 | `core/signing/include/gazpacho/round_msg.h`, `GZ_RMSG_MAX_PARTICIPANTS` ("What this engine holds at most (the messages allow more)") | Participants the decoder keeps | 128 needed |
| Entries per message | 256 | `round_msg.h`, `GZ_RMSG_MAX_ENTRIES`; `spec/messages.md` 7.3 to 7.6 | A member's items in one message | About 13 [I]: fits |
| Payout scripts | 230 | `round_msg.h`, `GZ_RMSG_MAX_PAYOUT_SCRIPTS`; `messages.md` 7.2 record 64 | Members under design 2 | Fits |
| Largest engine message | 266,726 bytes | `signing.h`, `GZ_SIGN_MAX_MSG` (64 items × 32 signers) | Static bound | Must be recomputed (section 3.4) |
| Lobby seats | 32 | `core/lobby/include/gazpacho/lobby.h`, `GZ_LOBBY_MAX_SEATS` ("target + standbys") | Members a host seats | 127 + standbys |
| Host connections | 64 | `core/gazpacho/include/gazpacho/node.h`, `GZ_NODE_MAX_CONNS` (16 of them without a seat) | Peers at once | Above 127 + 16 |
| Host exit watches | 191 | `node.h`, `GZ_NODE_EXIT_HOST_WATCHES` ("A tree is at most GZ_SIGN_MAX_ITEMS (64) transactions") | Outpoints a host's exit engine watches per factory | 2 × 358 + 2 × 128 − 1 = 971 by the formula of `internal.h`'s static assert (every node's input and txid, every leaf's two outputs, the root's anchor) [I] |
| Static assert | 3 × 64 ≤ 800 | `core/node/internal.h`, `GZ_SIGN_MAX_ITEMS * 3u <= GZ_TREE_MAX_NODES` | Ties items to tree nodes | Must split: items are no longer tree nodes |
| Tree members, nodes | 256, 800 | `core/tree/include/gazpacho/tree.h`, `GZ_TREE_MAX_MEMBERS`, `GZ_TREE_MAX_NODES` | The rules' tree | Fits (358 nodes) |
| Owed bitmap | 32 bytes | `core/exit/include/gazpacho/exit_engine.h`, `gz_xe_plan_t.owed`; `spec/exit.md` record `exit_plan` field 16 | One bit per member | Fits (256) |
| Terms target | 3 to 1,000 | `core/tree/terms.c`, `gz_terms_check_outer` | The outer terms | Fits |
| Member count, design 2 | 230 | `spec/safety-rule.md` C8 member-count row | One TRUC distribution must pay every member | Fits. **The one stated maximum** (section 10) |
| Target size in prose | 512 | `docs/DESIGN.md` 7 ("Target size 512 members") | Nothing in code | Stale; corrected to 230 (section 9) |
| Wire participants | 2 to 1,001 | `spec/messages.md` 7.2, record 20 and `n_participants` | The protocol | Fits: **no wire change needed** |

`docs/notes/big-factory.md` finding 1 lists the same set and calls the participant bound "a messages.md change" [V]. It is not: `messages.md` already allows 1,001 participants; only the engine's own copy is 32 [V].

### 3.4 What is proven, and what is not

- **Proven at 64 and 127 in one process** (`program_big_factory`, nightly, label `slow`; PR #213) [V]: the tree built by the rules and by the import, equal byte for byte; signed with every key in 0.35 s; funded; the two deepest members' paths published; the host's root-output sweeps; a ledger exact to the satoshi. Shape [8, 4], depth 4, 358 transactions, funding 25,692,363 sat (INTERIM, no payouts) [V].
- **Proven at 23 as separate processes** [V]: every member a separate process, 42 MB each; the whole 23-member factory took about 1 GB.
- **Not proven:** a signing round with 128 separate parties, design-2 payouts at any size above the engine's limit, and a 127-member factory on signet.
- **Owner decision in force:** large-factory regtest at 64 and 127 members approved, "be careful on resources, ramp up slowly" (owner decisions record, 2026-12-09) [V]. Decisions register rows 111 and 117 (proposed, owner to confirm): 127 for 1.0.0 as "the tested maximum", 230 only after a regtest run at that size [V].

## 4. Transactions and who signs each

Raising the cap adds no new kind of transaction. It makes each kind more numerous. The table is a design-2 factory of n members (`spec/exit.md` 3.1, `spec/safety-rule.md` C8), with the counts at 127 members, shape [8, 4] [I].

| Transaction | Inputs | Outputs | Signers | Lock time / nSequence | Fee source | Count at 127 |
|---|---|---|---|---|---|---|
| Funding | The host's coins | The factory output (MuSig2 key of host + all members), change | Host alone | Host's choice | Host's coins | 1 |
| Root kickoff | Funding output | 8 child outputs, P2A | Host + 127 members (128) | 0 / 1 (owner decision 3) | Pre-signed at R from the funding | 1 |
| Interior kickoffs | One parent output | 2 or 4 child outputs, P2A | Host + the members under it | 0 / 1 | Same | 8 four-way, 95 two-way |
| Leaf kickoff | One parent output | One output, P2A | Host + its member | 0 / 1 | Same | 127 |
| Leaf transaction | Leaf kickoff output | Channel, spare liquidity, P2A | Host + its member | 0 / 1 | Same | 127 |
| Distribution transaction | Funding output | One output per member (its payout script), P2A | Host + 127 members | E / 0xFFFFFFFE | ⌈R × size / 1000⌉ from the funding output | 1 |
| Tree payouts | One tree output | One output per member under it, P2A | Host + the members under it | E / 1 | From the spent output | 230 |
| Channel payouts | Channel output | The member's payout script, P2A | Host + its member | E / 1 | From the spent output (the reserve P(R)) | 127 |
| Spare payouts | Spare output | The member's payout script, P2A | Host + its member | E / 1 | From the spent output | 127 |
| Commitments, penalties, HTLC transactions | The channel | `spec/channel.md` | Host and member | `spec/channel.md` | `spec/channel.md` | Per channel, unchanged |

Totals at 127: 358 tree transactions, 485 payouts (the distribution included), **843 group-signature items** [I].

## 5. States and paths

The feature changes no state machine. It changes sizes, and so the odds of each path. States: lobby open (terms accepted by M2), lobby filling, ready check, signing attempt (nonces, partial signatures, finals), awaiting funding, Live, leaving (single exits), forced exits, end height E.

| Path | Trigger | Who acts | End state | Worst loss per party |
|---|---|---|---|---|
| Z-1 Terms too big | Target needs more items or participants than the engine holds | Host at open; member on receipt | Lobby refused (`bad_terms`) | None; no coin moved |
| Z-2 Lobby short | Fewer than the minimum ready within the window | Host | `on_shortfall` (`spec/terms.md`) | None |
| Z-3 One member silent in an attempt | Nonce or partial-signature deadline missed | Host retries without it (`signing-round.md` 11, time budget) | New attempt; a new funding outpoint after any release (H11) | Members: time. Host: none (it funds last) |
| Z-4 Budget exhausted | Attempts keep failing at 128 parties | Host | Round failed; exposure records resolve Dead | None; no coin moved |
| Z-5 Host stalls after members released partials | Hostile or crashed host | Members | Abandoned, watched within the watch budget (C7, C10, C11) | None while the funding is unconfirmed; members may rely only on what they hold (C11) |
| Z-6 Funded, Live | Funding buried | All | Live | — |
| Z-7 One member leaves alone | Member's own choice | Member | Its path of D + 3 = 7 transactions on chain (D = 4) | Member: fees above R (section 6.3). Host: its pre-paid fees |
| Z-8 Many leave at once | Fee spike, host failure | Members, each its own path | Shared upper levels confirm once; each member's lower levels | Members: congestion; one level per block under TRUC (`exit.md` 4.2) |
| Z-9 Host forces silent members before E | Members neither moved nor answered | Host, at its own cost (H6) | Their paths and the host's commitments on chain | Host: the fees of up to the whole tree (section 6.4) |
| Z-10 Nobody moves before E | Host does nothing | Anyone holding the distribution transaction | Every member paid at E (design 2) | Host: its whole stake (section 6.2) |
| Z-11 Restart or crash mid-round | Any party | That party | Round resumed from the journal (`signing-round.md` 10) | None; journal sizes grow (section 6.5) |
| Z-12 Reorganisation of the funding or of exit steps | Chain | Engines | Re-derived from the counted tip (`exit.md` 4.6) | Unchanged by size |
| Z-13 Old state | — | — | None above the leaves at any size; the one timed leaf layer of `03-timed-levels.md` (with K > 1 sales) adds old leaf states whose cost does not grow with the member count | — |

## 6. Accounting to the satoshi

### 6.1 Conservation

For a design-2 factory built by `spec/terms.md` 4.2 (every interior node fixed; c = `channel_sat` + P(R)):

```
funding_amount = Σ members (channel output + spare output)
               + Σ tree transactions (fee + 240)
```

At E, if the tree was never published:

```
funding_amount = Σ distribution outputs + distribution fee + 240 (its P2A)
```

### 6.2 Stage A worked example: 64 members, design 2, 0.1 sat/vB

Terms as below (`channel_sat` 100,000, R = 100, P(R) = 253, c = 100,253; **a spare equal to the channel output under every leaf**, as `spec/exit.md` builds today; `02-liquidity-sales.md` C-13 and `04-rotation-laddering.md` RL-C8 recommend the minimum spare instead, whose figures follow the tables); shape [8], then two-way levels: eight subtrees of 8 members. T = 3n − 7 = 185 tree transactions; payouts T + n = 249; **434 items**; 65 participants [I; a vector is owed].

| Node | Requirement |
|---|---|
| Leaf | 2 × 100,253 + 13 + 17 + 2 × 240 = 201,016 |
| Two-member node | 2 × 201,016 + 257 = 402,289 |
| Four-member node | 2 × 402,289 + 257 = 804,835 |
| Eight-member node | 2 × 804,835 + 257 = 1,609,927 |
| Root (eight-way) | 8 × 1,609,927 + 43 + 240 = **12,879,699** |

| Item | Count | Each (sat) | Total (sat) |
|---|---|---|---|
| Channel + spare | 64 | 100,253 + 100,253 | 12,832,384 |
| Root kickoff: fee + anchor | 1 | 43 + 240 | 283 |
| Two-way kickoffs | 56 | 17 + 240 | 14,392 |
| Leaf kickoffs | 64 | 13 + 240 | 16,192 |
| Leaf transactions | 64 | 17 + 240 | 16,448 |
| **Total** | | | **12,879,699** |

**With the minimum spare (none) instead** [I; a vector is owed]: a leaf needs 100,253 + 13 + 13 + 2 × 240 = 100,759 (as in 04); a two-member node 2 × 100,759 + 257 = 201,775; a four-member node 403,807; an eight-member node 807,871; the root 8 × 807,871 + 43 + 240 = **6,463,251**, about half. The item count changes too: with no spare output there are no spare payouts, so a 64-item engine fits about 16 members at shape [8] rather than about 10 (the cap that payout counting gives today); limits allocated per round from the frozen terms (section 10) cover both counts.

**At E, nobody moved.** The distribution transaction is 81 + 43 × 64 = 2,833 vB, fee 284, P2A 240. It pays 12,879,699 − 524 = 12,879,175: each member 200,506 plus an equal share of the remaining 46,791 = 64 × 731 + 7. Member 1 receives 201,244, the other 63 receive 201,237 each (12,677,931); 201,244 + 12,677,931 + 284 + 240 = 12,879,699 ✓.

**The deepest exit** is root kickoff 425 vB, three two-way kickoffs 3 × 167, leaf kickoff 124, leaf transaction 167: 1,217 vB, one level more than at 23 members (1,050 vB), one level fewer than at 127 (1,303 vB).

### 6.2b Stage B, for reference: 127 members, design 2, 0.1 sat/vB

Terms: `channel_sat` 100,000; R = 100 sat/kvB; shape [8, 4] then two-way levels; P(100) = ⌈100 × 125 / 1000⌉ + 240 = 253; c = 100,253 (`terms.md` 4.4) [V: formulas]. Every number below is computed from those rules [I; a vector is owed with `tools/spec-vectors.py`].

**Requirements, bottom up** (fee(k) at 0.1 sat/vB: 13 for one output, 17 for two, 26 for four, 43 for eight):

| Node | Requirement |
|---|---|
| Leaf | 2 × 100,253 + 13 + 17 + 2 × 240 = 201,016 |
| Two-member node | 2 × 201,016 + 17 + 240 = 402,289 |
| Four-member node | 2 × 402,289 + 257 = 804,835 |
| Sixteen-member node (four-way) | 4 × 804,835 + 26 + 240 = 3,219,606 |
| Root (eight-way) | 8 × 3,219,606 + 43 + 240 = **25,757,131** |

The INTERIM version of the same tree (P = 0) gives 25,692,363, the figure the large-factory test funded and balanced on regtest [V: `docs/notes/big-factory.md`]. The formula reproduces it [I].

**Where the 25,757,131 sat go.** The root splits 127 members as seven subtrees of 16 and one of 15; the 15 splits as 4, 4, 4, 3; the 3 as 1 and 2 (`terms.md` 4.2). The equal split between children gives the member alone under the 3 more than the others (`terms.md` 4.2, "Leaves under smaller subtrees get more").

| Item | Count | Each (sat) | Total (sat) |
|---|---|---|---|
| Channel + spare, ordinary members | 126 | 100,253 + 100,253 | 25,263,756 |
| Channel + spare, the member alone under the 3-member node | 1 | 200,889 + 200,890 | 401,779 |
| Root kickoff: fee + anchor | 1 | 43 + 240 | 283 |
| Four-way kickoffs | 8 | 26 + 240 | 2,128 |
| Two-way kickoffs | 95 | 17 + 240 | 24,415 |
| Leaf kickoffs | 127 | 13 + 240 | 32,131 |
| Leaf transactions | 127 | 17 + 240 | 32,639 |
| **Total** | | | **25,757,131** |

Fees 5,676 sat, anchors 358 × 240 = 85,920 sat. 25,263,756 + 401,779 + 5,676 + 85,920 = 25,757,131 [I].

**At E, nobody moved (path Z-10).** The distribution transaction is 81 + 43 × 127 = 5,542 vB, under TRUC's 10,000 vB (`exit.md` 4.2) [I]. Its fee is ⌈554.2⌉ = 555 sat, its P2A 240. It pays 25,757,131 − 795 = 25,756,336 sat to members, by the capacity branch (`safety-rule.md` C8 distribution row): each member its channel output and its own leaf's spare, then an equal share of the rest, the remainder to the first member. The rest is 25,756,336 − 25,665,535 = 90,801; 90,801 = 127 × 714 + 123.

| Member | Paid (sat) |
|---|---|
| Member 1 (ordinary, takes the remainder) | 100,253 + 100,253 + 714 + 123 = 201,343 |
| 125 other ordinary members | 201,220 each, 25,152,500 in all |
| The member alone under the 3-member node | 200,889 + 200,890 + 714 = 402,493 |
| Fee + P2A | 555 + 240 = 795 |
| **Total** | **25,757,131** |

The host receives nothing. That is design 2: the whole 25,757,131 sat, the host's own coins, goes to the members if the host lets E pass without moving them.

### 6.3 One member's exit at 127 members

The deepest member's path: root kickoff (425 vB), a four-way kickoff (253), two two-way kickoffs (167 each), its leaf kickoff (124) and leaf transaction (167): 1,303 vB, 133 sat of pre-signed fees and 6 × 240 = 1,440 sat of anchors, all paid by the host inside the funding [I]. At 23 members (shape [8], D = 3) the same path is 1,050 vB: the 127-member tree adds one four-way level, 253 vB and 26 sat at 0.1 sat/vB [I]. At 0.1 sat/vB the member pays nothing; the anchor-only child burns each anchor as fee, as the test saw ("each spent by the engine's anchor-only child", `big-factory.md`) [V]. At a market rate r above R the beneficiary pays the difference by children (`exit.md` 5.1); at 10 sat/vB about (10 − 0.1) × (1,303 + 6 × 65) ≈ 16,760 sat before the anchors' 1,440 are counted [I]. The commitment's cost is `spec/channel.md`'s and does not depend on size.

**Exit time.** D + 3 = 7 transactions; the placement need is 196 blocks at D = 4 against 190 at D = 3 (`big-factory.md`, "Exit delay against the bounds") [V]. Far below the 2,016-block ceiling.

### 6.4 The whole tree on chain (mass exit, or the host forcing everyone)

358 transactions, 55,271 vB: 425 + 8 × 253 + 95 × 167 + 127 × 124 + 127 × 167 [I]. Pre-signed: 5,676 sat of fees and 85,920 sat of anchors, all already in the funding. Under TRUC each level confirms before the next (`exit.md` 4.2), so the tree needs at least 6 blocks, then 127 commitments. At 10 sat/vB, paying market rate on the tree alone costs about 9.9 × (55,271 + 358 × 65) ≈ 777,600 sat, less the anchors [I]. The distribution transaction at E costs 5,542 vB for the same 127 members, one tenth of the tree's bytes [I]. This is the host's reason to move members, and its bill if it must force silent ones (H6, H7; `exit.md` open point 31 asks for the coin count).

### 6.5 Signing round sizes at 127 (design 2) [I]

Signer slots (one nonce each): tree 1,119, payouts 1,373, total 2,492; the host's own 843.

| Quantity | Value |
|---|---|
| Items | 843 (358 tree, 485 payouts) |
| Items a deepest member signs | 13 (6 tree, 7 payouts) |
| `round_propose` | about 36 KB: 128 × 130 participants, 127 × 34 payout scripts, the distribution record 4 + 43 × 128, a funding transaction up to 8,192, headers |
| A member's `round_nonces` | 13 × 134 ≈ 1.8 KB |
| `round_all_nonces` to one deepest member | 316 signer slots × 130 ≈ 41 KB (tree only, measured bound: 20,548 at 127, `big-factory.md`) |
| The host's sent bytes per attempt | about 5.2 MB of nonce blocks plus 127 × 36 KB proposals ≈ 10 MB |
| Host secret nonces held | 843 × 132 bytes ≈ 111 KB |
| `gz_sign_def_t` if items stay static | about 843 × 830 bytes ≈ 700 KB per round, × 8 round slots (`GZ_SIGN_MAX_ROUNDS`) ≈ 5.6 MB |
| `exit_plan` field 12 (host) | 358 × 74 = 26,492 bytes |

Every member message stays in one envelope (65,495 bytes); host messages stay under the 1 MiB split bound (`messages.md` 5). `signing-round.md` 11 estimated 70 MB per attempt at 512 members; 127 is far below it.

### 6.6 The host's capital

Stage A: one 64-member factory at `channel_sat` 100,000 ties up 12,879,699 sat; a 33-rung ladder of such factories ties up 33 × 12,879,699 = 425,030,067 sat, about 4.25 BTC [I], with a spare equal to the channel; with the minimum spare, 33 × 6,463,251 = 213,287,283 sat, about 2.13 BTC [I]. Stage B: one 127-member factory at `channel_sat` 100,000 ties up 25,757,131 sat for its lifetime plus wind-down (4,320 + wind-down blocks in the test terms). The designer's suggested ladder of "an active period of 30 days and a dying period of 3 days; an LSP would then need to maintain 33 different factories at any time" (Delving 1242/1, section The SuperScalar Mechanism, Laddering) [V] means 33 × 25,757,131 = 849,985,323 sat, about 8.5 BTC, for 127 members per rung [I]. See `04-rotation-laddering.md`. The fee reserve H7 (one coin per concurrent TRUC child) grows with the members the host may have to force in one window.

## 7. What must be online when

- **Member:** at the ready check and through the signing round of each attempt (nonces, then partial signatures, then the ack), as today. With 65 parties (stage A) the chance that all finish one attempt is, at 99% per member per attempt, about 0.99⁶⁴ ≈ 53%; with 128 parties (stage B) about 0.99¹²⁷ ≈ 28% [I]. The time budget and retries without the failed members (`signing-round.md` 11) carry it; phone wake-ups help (`08-phone-wake.md`).
- **Host:** throughout the round and from funding to burial; at 127 it holds 127 connections and about 10 MB of traffic per attempt [I].
- **Watcher or tower:** unchanged per member. The host's own exit engine watches about 971 outpoints and transactions per factory [I].
- **Nothing new** is needed from a phone-push service beyond `08-phone-wake.md`.

## 8. Threat model

- **Hostile host, big trees as a weapon.** A host could offer huge trees to tire members' devices. The member's own conditions bound the count (C8 member-count row: "Inside its conditions") and M2 refuses on receipt what the engine cannot sign [V]. At 127 a member does 13 items and downloads about 41 KB per attempt [I]: cheap.
- **Sockpuppet members.** More seats means room for more of the host's own keys. They cannot steal: every output a member relies on needs that member's own signature (n-of-n) [V: C1, C2]. They can drop out on purpose to force retries. Blame (`signing-round.md` 9) and the time budget bound the harm to time; no coin moves before the host funds, and the host funds last.
- **One member griefing the round.** Same as today; each failed attempt removes the failed parties. A new funding outpoint after any release (H11) keeps an old partial-signature set useless.
- **Hostile third party.** Pinning on payouts and anchors is unchanged per transaction (`exit.md` 5.5). A mass exit congests blocks: 55 kvB for the whole tree, small against a block, but under TRUC one level per block per path [I]. The designer's answer to mass-exit cost is the end-date payout, here the 5,542 vB distribution.
- **Censoring or stealing operator** (a server that hides members' transactions): unchanged by size; `exit.md` 5.9's server rules apply.
- **Host that never moves members (design 2).** It loses its stake (section 6.2). Members are paid.

## 9. Spec changes

| Spec file and section | Change |
|---|---|
| `spec/terms.md` 4.1, 4.2 | Shape entries for 17 to 127 members ([8] to 64, [8, 4] to 127, as the test); the counting rules of section 3 above written out (tree transactions, payouts, items) for a reader to check |
| `spec/terms.md` 7 | M2 counts **items** (tree transactions + payouts + distribution under design 2), not tree transactions |
| `spec/signing-round.md` 11 | Sizes at 127 (section 6.5), participants and signers up to 128 in the engine; attempts and the time budget at that size |
| `spec/signing-round.md` 15 / profile | The engine's limits stated as a profile value, not a constant in prose |
| `spec/messages.md` 5, 7 | No format change. A note that 127 members fit one envelope per member message and the host's messages stay under 1 MiB |
| `spec/safety-rule.md` C8 | Member-count row: one stated maximum, 230 while the distribution is TRUC; the host's tested size (64 in the real 1.0) is a term below it |
| `docs/DESIGN.md` 7 | "Target size 512 members" replaced by the stated maximum 230 and the staged tested sizes; `GZ_TREE_MAX_MEMBERS` 256 described as an array bound above the maximum, not a second maximum |
| `spec/exit.md` 4.2, 4.4, 11.4 | Path length at D = 4; the mass-exit and forcing costs at 127; regtest at 127 added beside 128 and 230 |
| `spec/journal.md` | Record bounds that grow with items (`round_started`, `exposure`, `round_signed`, `exit_plan`) restated as formulas |
| `docs/notes/big-factory.md` | Finding 1 corrected: no `messages.md` change is needed for participants |

## 10. Options and recommendation

- `[CRITICAL] M2 must count payouts under design 2 — signing-round.md 5: payouts are items of the creation tier; code: gz_terms_check_tree_size counts tree transactions only — options: (a) M2 counts tree + payouts + distribution; (b) a separate payout tier with its own count; (c) leave M2 and let signing fail — (a): it refuses at the open, before any seat, as today; without it the design-2 cap is about 10 members and a lobby M2 accepted at 11 to 23 would fail mid-round — revisit if payouts move out of the creation tier.`
- `[OPTIONS] Staged sizes — designer: 8-client examples, "several dozen clients" (1242/1), no maximum; upstream: 127, "the design maximum"; register rows 111 and 117 (127 proposed); independent check of 2026-12-10: 64 first — options: 64, 127, 230 as the real 1.0's tested size — 64 for the real 1.0 (stage A), the largest size within the designer's "several dozen", half the signing cost of 127, and one tree level fewer on every exit; 127 (stage B) only after signet runs at 64 measure attempt success, round time and host memory. Draft 1 proposed 127 for 1.0; that is withdrawn because 127 rests only on upstream's figure — revisit with the stage A measurements.`
- `[OPTIONS] One stated maximum — DESIGN.md 7: 512; tree.h: GZ_TREE_MAX_MEMBERS 256; safety-rule C8: 230 for the design-2 distribution — options: keep three numbers; state one — one stated maximum of 230 while the distribution transaction is TRUC (a choice of ours: the designer's timeout transaction needs no TRUC, 1242/1); 256 stays only as an array bound; DESIGN.md's 512 is corrected — revisit if the distribution leaves TRUC or splits.`
- `[DEVIATION] "128 MuSig2 signers" is not a limit — upstream site: 127 because 128 MuSig2 signers; BIP 327 and our scale check (1,001 signers at the root): no such limit — options: treat 127 as a protocol limit, or as a tested size — a tested size; the code's ceiling is set by the engine's own sizes and the TRUC distribution limit — revisit if upstream names a protocol reason.`
- `[OPTIONS] How to raise the engine's limits — signing.h: static arrays sized by constants — options: (a) raise the constants to 128 participants and 1,024 items, static; (b) allocate per round, sized from the frozen terms, under a hard ceiling — (b): static arrays at that size cost about 5.6 MB for the round slots alone and much more for nonce state, and the terms already fix the size before the round; the ceiling keeps the fail-closed refusal — revisit if allocation in the isolated core is refused by review.`
- `[OPTIONS] Signer sets — signing.h: uint32_t bit masks, hence 32 — options: 128-bit sets, 256-bit sets, sorted index lists — 256-bit sets (32 bytes): the same width as exit_plan's owed bitmap and GZ_TREE_MAX_MEMBERS, so one ceiling (256) everywhere below the 230 of design 2 — revisit above 256 members.`
- `[UNCLEAR] The shape at 127 — designer: wide near the root, low arity near the leaves; upstream: "2,4,8 with static-near-root 2"; ours: [8, 4] then two-way, all fixed (the R6 shapes) — options: [8, 4]; [16 limited to 15, 8]; upstream's — [8, 4] with every level fixed, the shape the test proved: depth 4, anchors on every node, every interior level fixed (the only timed layer proposed is the leaf's, `03-timed-levels.md`) — revisit with 03-timed-levels.md, where timed layers change depth and exit delay.`
- `[OPTIONS] Gathering 65 (later 128) parties — signing-round.md 11: a time budget, retries without the failed — options: standbys (seats beyond the target), retries only, member grouping by uptime (designer, Client Grouping) — standbys plus the time budget, with the uptime grouping left to the host — revisit with signet measurements of attempt success at 64.`
- `[UNCLEAR] Forcing many silent members — exit.md H6, H7, open point 31 — options: no bound; a per-factory bound on members forced in one window, stated in the terms — state the host's forcing capacity in the terms (number assigned at spec time) and refuse targets beyond it — revisit when 04-rotation-laddering.md gives the rotation success rate.`
- `[UNCLEAR] The spare-liquidity hash at node index 512 or more — signing-round.md 12: about 128 members when the hashlock poison is on — options: cap members when the poison is on; wait for upstream's fix — at 127 [8, 4] the tree has 358 transactions, under 512, so no cap is needed for 1.0; recheck before any size above about 128 with the poison of 02-liquidity-sales.md — revisit when upstream's fix lands.`

## 11. Tests and signet proofs

### 11.1 Unit and simulator

- M2 with payouts: at shape [4], 10 members accepted and 11 refused at a 64-item cap (before the kickoff payout; with it, B0-1, 8 accepted and 9 refused, and 10 accepted at 74 items, 11 refused); after stage A, 64 accepted and 65 refused at the host's 64 term, and 231 refused by the stated maximum; each refusal before any seat, with no coin moved (assert the lobby's state and the host's coin unspent).
- `tools/spec-vectors.py`: the 64-member design-2 funding 12,879,699 and its distribution (201,244; 201,237 × 63; fee 284); the 127-member design-2 funding 25,757,131 and every channel and spare amount of section 6.2; the INTERIM 25,692,363; the distribution's 127 outputs (201,343; 201,220 × 125; 402,493), fee 555, P2A 240.
- The signing engine at 65 signers and 434 items (stage A), and at 128 signers and 843 items (stage B), in one process with test keys: every final signature verifies; every member's tree digest equal; the host's nonce count 843.
- Message sizes: the encoder at 127 produces envelopes within the bounds of section 6.5.

### 11.2 Regtest

`program_big_factory`, nightly, owner's resource gate of 2026-12-09.
- Stage A: program at 64 members as separate processes, ramped as today (about 2.7 GB of members' memory at 42 MB each [I]). Stage B: the same at 127. Assert: funding amount and txid; every member holds the same tree digest; every member's channel output equals 100,253 (one 200,889); two deepest exits with their exact fees; the distribution at E pays the exact amounts of section 6.2 to each member's payout script, read from the chain; the ledger exact to the satoshi.
- At 127 as separate processes about 5.3 GB of members' memory (`big-factory.md`, "Memory") [V]: run only under the owner's rule (load, memory, swap checked; batches of 8; watchdog).
- One forced-everyone run at 127: every member's path and the host's commitments, with block counts and fees asserted.

### 11.3 Signet

Stage A: one 64-member factory at `channel_sat` 10,000: funding 1,359,699 sat at 0.1 sat/vB [I], with attempt success, round time and host memory measured; these numbers decide stage B. Stage B: one 127-member factory at 10,000 sat, funding 2,717,131 sat [I]. Each run has every sat recovered and logged in the funds log, under the owner's standing approval for signet runs. Proof: the funding txid, the signing round's attempts and duration, two exits, the distribution or the moves before E.

### 11.4 Resource limits: what grows, and the limits [P]

Added 2026-12-17 at the owner's request ("make sure we add checking those to our planned large factory tests so we know we don't blow out anybody's pc's resource"). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. The limits below are **proposals [P], for the owner to confirm**. The designer's posts state no resource figures for a client, host or tower; the one point that bears on this section is that a Poon-Dryja leaf channel allows "an infinite number of state changes" (Delving 1242/1, section Decker-Wattenhofer) [V], which the member's penalty-file cap below departs from.

**Notation.** n members; P payments per member over the factory's life (each a member-to-member payment through the host, so the host routes n·P/2); "small machine": 4 GB of memory, 2 cores, a 32 GB disk shared with everything else the person runs. [M] measured by the tests of 11.4.4 on the build server (gcc 13 Release, 2026-12-17); [C] from the code's constants; [I] inferred.

#### 11.4.1 What grows

Per-payment figures are from `program_resource_pay` (three real programs, 20 payments of 1,000 sat alternating between two members, no chain) on main after #285 (merged 2026-12-17), with the figure before #285 where it changed [M]; static sizes from `resource_sizes` [M, C].

| What | Member (one channel) | Host | Tower |
|---|---|---|---|
| **Disk: journal** | 610 KB a payment [M] (355 KB before #285): each save appends the whole channel record (`gz_che_persist_t`, 18,200 bytes) and, when the payment state changed, the whole payment record (`gz_pay_persist_t`, 129,272 bytes since #285; 65,528 before) [C]. Append-only, no compaction (`spec/journal.md` open point 2) | 1,625 KB a **routed** payment [M] (924 KB before #285): the host saves its whole payment record with every batch, always (H22, `core/node/chanpart.c` `pay_apply`) [C] | — |
| **Disk: penalty file** (`watch.gzp`) | One entry a host revocation, 2 a payment [M]; at most 4,096 entries, 5,120 penalties, 1 MiB of penalty bytes per channel (`channel_watch.h`) [C] | None | — |
| **Disk: tower store** | — | — | Every blob: 2 a revocation, 4 a payment per member: 24,608 bytes a payment [M, C] (`tower.log`, expired blobs dropped at compaction) |
| **Disk: per factory** | About 0.5 MB (proposal, exposure, payouts held; `journal.md` 7) [C] | About 1.5 MB per 64-member attempt of nonces and proposals (SIGNING-64 3) [I] | One factory blob per member |
| **Memory: static** | 54.3 MB of node parts (`gz_node_size` + sign + exit + close) [M]; 78 MB peak resident with one channel [M] | The same, plus 1.94 MB a channel slot beyond 4 (`chp_chan_t`, 1.82 MB of it an unused penalty file on the host's side): 171 MB of parts at 64 [M, C] | 11,432 bytes of heap per stored 11,280-byte state blob [M]: **every blob is held in memory** (`core/tower/engine.c`) |
| **Memory: at a start** | Plus 2 × the journal: it is read whole, then decrypted into a buffer of the same size (`ports/storage/journal.c` `read_device`, `scan_buffer`) [C] | The same | Plus the whole store, replayed |
| **Processor** | 41 ms a payment [M]; a signing attempt: at most 18 items (I_m 32) | 66 ms a routed payment [M]; a 64-member attempt: the host and 64 engines took 57 s in one process (E-64, #281) [M] | A signature check and a hash a store; trial decryption at a match |
| **Writes a payment** | 612 KB in 31 write calls [M] (357 KB before #285) | 1,629 KB in 49 write calls a routed payment [M] | 2 synced appends a revocation |
| **Traffic** | About 2.5 KB of channel messages a payment (`update_add_htlc` with its 1,366-byte onion, two commitment rounds) [I], plus 24,608 bytes to each tower [C]; per signing attempt at 64: `round_all_nonces` 23 KB + `round_propose` 23 KB [C, SIGNING-64 3] | Twice a member's channel traffic per routed payment [I]; per 64-member attempt about 1.5 MB of nonces plus 64 proposals [C] | Receives every member's uploads |
| **Connections** | 1 to the host, 1 per tower | n + standbys; `GZ_NODE_MAX_CONNS` 64 [C] | One session per member channel; 20,000 blobs a session = 5,000 payments [C] |

**By members and payments** [M, projected linearly from the per-payment figures; the host part waits for 64-member factories, since the host holds 4 channels today, `GZ_NODE_MAX_CHANNELS`]:

| n | P each | Member journal | Host routes | Host journal | Host written | Tower memory |
|---|---|---|---|---|---|---|
| 3 | 1,000 | 582 MiB | 1,500 | 2.3 GiB | 2.3 GiB | 71 MiB |
| 16 | 1,000 | 582 MiB | 8,000 | 12.1 GiB | 12.1 GiB | 380 MiB |
| 32 | 1,000 | 582 MiB | 16,000 | 24.2 GiB | 24.3 GiB | 761 MiB |
| 64 | 1,000 | 582 MiB | 32,000 | 48.4 GiB | 48.5 GiB | 1.5 GiB |
| 3 | 10,000 | 5.7 GiB | 15,000 | 22.7 GiB | 22.8 GiB | 713 MiB |
| 64 | 10,000 | 5.7 GiB | 320,000 | 484 GiB | 485 GiB | 14.9 GiB |

#### 11.4.2 What could hurt a small machine

1. **The host's journal stops the host after about 660 routed payments, at any factory size** [M]. At 1,625 KB a routed payment it passes the soft limit (768 MiB: new lobbies refused) after about 495 and the hard limit (1 GiB: "storage full", the node stops) after about 660 (before #285: 870 and 1,160). A 3-member factory reaches it at about 440 payments each (the soft limit at about 330). Nothing is lost (`journal.md` 7: nothing unconfirmed was released), but the host stops serving. This binds long before any member count matters.
2. **A member's channel stops at 2,048 payments at most** [M, C]: the penalty file holds 4,096 revoked host states, two a payment. Then the channel refuses payments (`409 not_live`, `chan-watch-full`), fail closed, nothing lost. The designer's Poon-Dryja leaves allow unbounded updates (1242/1). With six payments in flight a commitment carries several payments: 1.62 revocations a payment, about 2,520. **It does not bind today**: the host's journal (item 1) and the member's journal (item 3) stop the programs first.
3. **A member's journal stops the member after about 1,760 payments** [M]: the soft limit after about 1,320, the hard limit after about 1,760 (before #285: 2,270 and 3,020, when item 2 bound first). Since #285 the journal binds before the penalty file.
4. **A start holds the whole journal once** [C]: `gz_journal_open` reads the file whole (`read_device`), decrypts entry by entry into a buffer of at most `GZ_JOURNAL_ENTRY_MAX` (8 MiB) and frees the file's copy at the end of the open. At the hard limit that is about 1.03 GiB of a 4 GB machine (1 GiB + 8 MiB + the program's 78 MB), and the start time grows with the journal (the long run measures a start near its cap). The only second whole read is an import (`gzp_journal_store_import`), not a start.
5. **A tower holds every blob in memory** [M]: one 64-member factory at 1,000 payments each needs about 1.5 GiB; the public tower's default budget (8 GiB) would need 8 GiB of memory.
6. **Disk wear** [M]: a member writes 612 KB a payment (6.1 GB over 10,000; 357 KB before #285), within a small flash disk's rated writes but over LW-1; the host writes 1.63 MB a routed payment (485 GiB at 64 × 10,000), fine for an SSD, heavy for an SD card or eMMC. The 31 write calls a member payment, each batch synced, cost more on slow flash than the bytes.
7. **Tower sessions** [C]: 20,000 blobs a session is 5,000 payments; the member must then open another session.
8. **A member can receive only 16 payments in its channel's life** [M, C]: it keeps 16 invoices (`GZ_PAY_MAX_INV`) and reuses only an unused slot or an expired unpaid one (`core/payment/pay_payee.c`), so a paid invoice holds its slot for good; the 17th invoice is refused `503 node_busy`. Not a resource limit but a cap found by these tests, and the one that binds first today: it stops the long run at 32 payments (16 received by each member). It is reported for a fix in the payment engine (SAFE lane), not changed here.

#### 11.4.3 Proposed limits [P]

Each limit is per program, on the small machine. "Source" is why the number.

| Id | Limit [P] | Source | Today |
|---|---|---|---|
| LM-1 | Member program peak resident memory ≤ 256 MiB | A wallet beside a browser on 4 GB; 3.3 × today's 78 MB | Within (78 MB) [M] |
| LM-1s | The same at a start after 10,000 payments | Item 4 | **Known over** (about 1.09 GiB: one copy of the journal, projected no further than the hard limit, plus 8 MiB) |
| LM-2 | Host program ≤ 1 GiB at 64 members | A home host on a 4 GB machine keeps 3 GB for the OS and its Bitcoin node | Projected within (171 MB of static parts) |
| LM-3 | Tower program ≤ 1 GiB whatever it stores | The same | **Known over** (item 5) |
| LD-1 | Member data folder ≤ 512 MiB after 10,000 payments | 1.6 % of a 32 GB disk | **Known over** (5.7 GiB) |
| LD-2 | Member journal below the soft limit for 10,000 payments | `journal.md` 7 | **Known over** |
| LD-3 | Host journal below the soft limit at 64 × 1,000 | The same | **Known over** (item 1) |
| LW-1 | Member writes ≤ 512 KiB a payment (`wchar`: files, the log and the sockets together; the journal alone is 610 KB of the 612 KB) | Wear: 5 GB per 10,000 payments | **Known over since #285** (612 KB; 357 KB before): caught by `program_resource_pay` on the merge of #285 |
| LW-2 | Member ≤ 200 write calls a payment | Latency on slow flash | Within (31) |
| LT-1 | Member ≤ 100 ms processor a payment | One of two cores, 10 payments a second | Within (41 ms); checked on Release builds only |
| LT-2 | Host ≤ 100 ms processor a routed payment | The same | Within (66 ms); checked on Release builds only |
| LT-3 | Member start ≤ 60 s after 10,000 payments | A person waits for the wallet to open | Reported today (0.5 s at a 12 MiB journal; too small to project); measured by the long run at 90 % of its first cap once LP-2 is fixed (a journal of about 400 MB); projected no further than the hard limit |
| LS-1 | One payment call's records ≤ 256 KiB | Bounds a batch; holds with #285's 129 KB record | Within (216,424; 152,680 before #285) [C] |
| LP-1 | A member channel carries ≥ 10,000 payments | The designer's unbounded Poon-Dryja leaves; a year of daily use | **Known over** (2,048, item 2) |
| LR-1 | Tower upload ≤ 64 KiB a payment | Mobile data | Within (24,608) |
| LP-2 | A member channel receives ≥ 10,000 payments | As LP-1 | **Known over** (16, item 8) |

**Known over** limits are asserted to be still over by the tests: when a fix lands, the test fails until the entry moves to the checked set, here and in the test (never the other way). Each also has a **ratchet** (rev300a H1): the value recorded on 2026-12-17 plus about 10 % (a floor for LP-1 and LP-2, where lower is worse), and the test fails above it, "worse than recorded": find the cause, or raise the ratchet in the same PR and say why there. So a regression like #285's (the host's journal per routed payment from 880 KB to 1,625 KB, the host's stop from 1,160 to 660 payments, which nothing caught) now fails. The ratchets: LD-1 and LD-2 6.72 GB, LD-3 57.2 GB, LM-1s 1.26 GB, LW-1 673,000 bytes, LP-1 at least 1,843, LP-2 at least 16, LM-3 9.45 GB at the default budget (read from `program/tower/main.c` and checked against every deploy example) and 1.76 GB at 64 × 1,000. `program_resource_ratchet` proves they bite: the recorded figures pass, and a run with the per-payment journal, folder or write figures 1.5 times the recorded ones fails. The fixes they wait for: journal compaction and snapshots (`journal.md` open point 2) and a host payment record saved per change, not whole (LD-1 to LD-3, LM-1s); penalty-file compaction or a larger file (LP-1); freeing a paid invoice's slot once it is resolved (LP-2); saving the payment record per change rather than whole (LW-1, and most of LD-1 to LD-3); a disk-backed tower store (LM-3). Under way: job invslots frees a paid invoice's slot (LP-2); job jcompact designs the journal's fix (LD-1 to LD-3, LM-1s, LW-1). **The cheap first step** (rev300a): do not save the host-only arrays #285 added to the payment record (`quote[8]`, `ext[8]`, `xhold[8]`, 63,744 bytes of the 129,272, zeroed on every member) in every record, or save only the used slots; that alone undoes #285's doubling (the host's stop back to about 1,160 routed payments, a member's writes back to about 357 KB a payment).

#### 11.4.4 The tests

| Test | Where | What it asserts |
|---|---|---|
| `resource_sizes` (`tests/scale/test_resource_sizes.c`) | ctest, every CI build, deterministic, about 0.1 s | The node's static parts against LM-1's half and LM-2 at 3 to 64 channel slots (projected); one call's records (LS-1); the penalty-file cap (LP-1, known over; 2,048 exactly); the tower: 64 blobs stored with a persist that keeps nothing all read back byte for byte (so held in memory), the upload per payment (LR-1), LM-3 known over at the default budget read from the program's source and its deploy examples; every known-over entry under its ratchet |
| `program_resource_ratchet` (`resource_pay.py --self-test`) | ctest, every CI build, well under 1 s, no programs | The evaluation on the recorded figures: they pass; 1.5 times the per-payment journal, folder or writes fails LD-1 to LD-3 or LW-1; 1.5 times the revocations fails LP-1; one invoice slot fewer fails LP-2; a met limit fails until moved; processor time is checked on Release only; LM-1s is one journal copy at most the hard limit; the first cap projected is the invoice slots (32), and the host's journal (about 660) once LP-2 is fixed, both journals before the penalty file |
| `program_resource_pay` (`tests/program/resource_pay.py`, 20 payments) | ctest, every CI build, about 25 s | Every payment settled; LP-2 exactly (member B, paid 10 times, issues 6 more invoices and the 7th is refused); the test's own status calls measured and subtracted; all four channel ends equal to the sat every 10 payments and at the end; per payment: folder, journal, bytes and calls written, processor time, peak memory, revocations; a member restarted before and after; the table of 11.4.1 projected; every limit above checked or known over, under its ratchet (with payments in flight a known-over limit met is reported, not failed: a member writes 518 KB a payment six in flight, 612 KB one at a time; memory not checked under the sanitizers; processor time checked on Release builds only, `GZ_RESOURCE_BUILD`) |
| The long run (`resource_pay.py --to-cap --batch 6`, six payments in flight) | Deep checks, regtest job, Release build | The first 20 payments measured, and from them the first cap projected: the invoice slots while LP-2 stands, the host's journal, the member's journal, the penalty file. Member A restarted at 90 % of it (LT-3 and LM-1s at that journal), then payments until the programs refuse; the test asserts the stop is the projected cap, with its own evidence. **Today**: the invoice slots, after exactly 32 payments, each member's 17th invoice refused `503 node_busy`, all four ends exact. **Once LP-2 is fixed**: the host's journal at about 660 (about 800 to 840 with six in flight, measured), `fatal why=storage-failed` in the host's log and in no other, the count within 3 % (or two batches), and on the members every sat in a balance or in an HTLC of the last batch, whole payments. The penalty file (`409 not_live`, `chan-watch-full`, within 2 %) binds only once both journals are fixed |

**Waits for 64-member factories** (Slice 2b piece 5 and the host's channel slots): the host measured with 16, 32 and 64 channels (LM-2, LD-3, LT-2 at size, connections); a 64-member signing attempt's memory, time and traffic measured as separate processes (the regtest of 11.2, which should record peak memory, processor time and journal size per process); a tower serving a 64-member factory's members. Until then those rows are projections from the per-payment and per-channel figures above.

## 12. Dependencies

- Specs: `spec/signing-round.md` 5, 11; `spec/terms.md` 4, 7; `spec/safety-rule.md` C8; `spec/exit.md` 3, 4, 11.4; `spec/messages.md` 5, 7.
- Design 2 payouts in the signing engine (`docs/design-2026-12/DESIGN-2-BUILD.md`; PRs #193, #194, #205): the item count of section 3.2 exists only once payouts are items.
- `03-timed-levels.md` (depth and delay change with timed layers), `04-rotation-laddering.md` (capital per rung, moving 127 members before E), `08-phone-wake.md` (gathering 128 parties), `02-liquidity-sales.md` (the poison's node-index limit), `10-covenant-ready.md` (a covenant tree needs no group signatures, so most of this file's signing cost disappears), `11-release.md`.
- PR #213 (the large-factory test, merged); PR #105 (open: the import's layer-counter write above 256 members is fixed at the current pin `50f7fa13` by upstream #486; not needed at 127) [V].
- Owner decisions: large-factory regtest approved (2026-12-09); register rows 111 and 117 (proposed).

## 13. Effort estimate

Lane **SAFE** (signing engine, member checks, transaction building).

| Work | Stage A (64), builder-days | Stage B (127), builder-days |
|---|---|---|
| Spec changes (section 9), two reviews; one stated maximum | 3 | 0.5 |
| M2 counting items; terms shapes | 1.5 | 0.5 |
| Signing engine: 256-bit sets, per-round allocation under a ceiling, message bounds as formulas | 6 | — |
| Lobby seats, host connections, exit watches, the static assert split | 2 | 0.5 |
| Journal record bounds | 1 | — |
| Tests: unit, vectors, engine at 65 × 434 (B: 128 × 843) | 2.5 | 1 |
| Regtest as processes, design 2 | 2 | 2 |
| Reviews (two), mutants of changed lines, fixes | 3 | 1 |
| **Total** | **about 21** | **about 5.5** |

Each signet proof adds about 2 days of running and recovery. Stage B is not in the real 1.0 unless stage A's measurements support it.
