# Design 2 (members paid at the end date): what it is, how we build it, and the spec changes

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 1, 2026-12-07. **Proposed, for review. Nothing here is built.** Lane: SAFE (it changes rules: the member's signing checks, the transactions a member signs, the safety rule). This note adds to `spec/` and to the other notes of this folder; it edits none of them. Section 3 lists the spec edits it asks for.

Why now: the Slice 2 plan (PR #157, decision S2-D2) shows that Slice 2's first payment cannot happen until design 2 exists. A payment gives a member a balance, and owner decision 1 (2026-12-03) allows no balance in an INTERIM factory. Upstream's design 2, SuperScalar draft #508, is open, unreviewed and unchanged since 2026-11-14. This note plans design 2 so that code can start as soon as this note is reviewed, without waiting on upstream.

## Contents

- [0. Sources, pins and marks](#0-sources-pins-and-marks)
- [1. What design 2 is, in transactions](#1-what-design-2-is-in-transactions)
- [2. Import or build](#2-import-or-build)
- [3. The spec changes](#3-the-spec-changes)
- [4. Pieces, tests and mutants](#4-pieces-tests-and-mutants)
- [5. Classification, decisions and questions for the owner](#5-classification-decisions-and-questions-for-the-owner)
- [6. Adversarial self-review](#6-adversarial-self-review)
- [7. What this note did not check](#7-what-this-note-did-not-check)

## 0. Sources, pins and marks

**Authority** (owner, 2026-12-06; `SOURCES.md`): the designer's own posts first. Upstream code, superscalar.win and other wallets are evidence only.

| Source | Route | Read |
|---|---|---|
| Designer, "Inversion of Timelock Default" | `delvingbitcoin.org/raw/1143/26` | First-hand, 2026-12-07, whole post (34 lines) |
| Designer, design post with pseudo-Spilman leaves | `delvingbitcoin.org/raw/1242/1` | First-hand, 2026-12-07; lines 1 to 900 read, the inversion (324 to 470), the old-state combination (698 to 712), the hosted pseudo-Spilman inversion (799 to 866) and laddering (868 to 905) in full |
| Designer, first design post | `delvingbitcoin.org/raw/1143/1` | First-hand, 2026-12-07, searched for timeout, kickoff, CLTV and exit terms |
| Designer, wide leaves, burn transaction | `delvingbitcoin.org/raw/1143/16` | First-hand, 2026-12-07, lines 130 to 295 |
| Designer, "CLTV Locktime Extended", asymmetric fees | `delvingbitcoin.org/raw/1143/21` | First-hand, 2026-12-07, whole post |
| Designer, UX notes, "deposit insurance" | `delvingbitcoin.org/raw/1242/2` | First-hand, 2026-12-07, lines 200 to 360 |
| Upstream draft #508, "End-date payouts" | `8144225309/SuperScalar` PR 508, head `6e79b537`, 14 commits, +4,944 −1,967, 62 files, 0 reviews, 0 comments, last updated 2026-11-14 | Body in full; the library diff (`factory.h`, `factory.c`, the new `factory_payout.c`) read; daemon, wire and tool diffs not read |
| Our import | `core/superscalar/IMPORT.md`, pin `50f7fa13` | Vendored `src/factory.c` and `include/superscalar/factory.h` read at the lines cited |
| Our code | `origin/main` at `43ab188` | `core/tree/model.c`, `checks.c`, `exit.c`, `import/tree_import.c` |
| Our specs | `spec/exit.md` (draft 4 and later), `spec/safety-rule.md`, `spec/terms.md`, `spec/journal.md`, `spec/channel.md` (draft 1), `spec/watchtower.md` on `origin/main` | Sections cited |
| Our notes | `docs/design-2026-12/EXIT-FEES.md`; `docs/SLICE-2-PLAN.md` on branch `slice2-plan` (PR #157); the end-date research note of 2026-11-14; the path audits of 2026-12-02 and 2026-12-07; the decisions register (rows by number) and the owner decisions of December 2026 | As cited |

Line numbers of the Delving posts are those of the raw text as fetched on 2026-12-07.

**Marks:** **[Q]** quoted from the named source (at most 15 words); **[C]** read in code at the cited file and line; **[PR]** from #508's own text; **[R]** computed here, to be confirmed by a vector; **[I]** our inference; **[P]** proposed here.

**Names.** E is the end height (the import's `cltv_timeout`). **R is the exit-fee rate**: term 32, `tree_feerate`, in sat/kvB, default 100 (0.1 sat/vB); it is a lobby term (owner, 2026-12-07, row 193). `exit.md` 3.4 also uses the letter R for a count of retired payout indexes; that R does not appear in this note. P(r) is the channel payout reserve of `terms.md` 4.4. T1 is the signet terms vector (channel 100,000 sat). "T1-4" is T1 with 4 members (D = 2).

## 1. What design 2 is, in transactions

### 1.1 What the designer says

1. **The timeout need not favour the host.** "does not actually need to have the timeout default to the LSP" [Q, 1143/26 line 7].
2. **Replace the host's timeout by a locked transaction to the clients.** "sign an `nLockTime`d transaction that sends the funds to the clients" [Q, 1143/26 line 11]; "The transaction distributes the funds among the clients, without any funds going to the LSP." [Q, 1242/1 line 332].
3. **At every output of the tree.** "at each transaction output of the tree, an alternate, `nLockTime`d transaction" [Q, 1242/1 line 351].
4. **Amounts.** "equal to the total channel capacity of that client with the LSP" [Q, 1242/1 line 383]; the host's stock "split evenly among all clients" [Q, 1143/26 line 14].
5. **Signed with the tree.** "signed at the same setup stage that creates the tree nodes" [Q, 1242/1 line 384].
6. **The host carries the exit.** "the LSP ***must*** initiate the unilateral exit itself, *and* pay" [Q, 1143/26 line 18]; "The LSP is thus obligated to publish *and pay for* the unilateral exit" [Q, 1242/1 line 393].
7. **Channels too.** "reaching into the hosted channel also forces the LSP to publish its commitment" [Q, 1242/1 line 441]; "Standard Poon-Dryja mechanisms then ensure that the LSP publishes its ***latest***" [Q, line 442].
8. **Kickoff outputs need no timeout.** "the outputs of kickoff transactions do not need the timeout branch" [Q, 1242/1 line 692; the same in 1143/1].
9. **Clients bump their own payout.** "they can trivially fee-bump this alternate timeout transaction to any level" [Q, 1143/26 line 16].
10. **This is what implementations should do.** "we should use the \"inversion of timeout default\" technique in actual implementations" [Q, 1242/1 line 615], and "How this looks is left as an exercise to the reader." [Q, line 616].
11. **The end date must leave room for the delays.** The timelock is "active period + dying period ... + maximum Decker-Wattenhofer delay" [Q, 1143/21 line 9]; the host must "unilaterally close \"early\"" [Q, line 7].
12. **Coverage.** The host must "lock in funds equal to *or greater than* the account limit" [Q, 1242/2 line 217] and "cannot have \"fractional reserve\"" [Q, line 227].
13. **Pseudo-Spilman extensions get their own payout.** The clients "also create an `nLockTime`d transaction that redistributes that output to the clients" [Q, 1242/1 line 802].
14. **Cooperative exit** is by a signature to an output "controlled solely by the LSP" [Q, 1242/1 line 396] or by handing over the tree key (line 399).

**One place the designer contradicts himself.** The laddering text of the same post still says "Then the LSP can recover the funds from the terminating mechanism via the timeout branch" [Q, 1242/1 line 868], which is design 1's `L & CLTV`. Line 615 says not to build that branch. We read line 868 as left over from design 1 (decision D2B-17 in 5.2).

### 1.2 The transactions of a first-milestone design-2 factory

The first-milestone shape (owner decision 9; `safety-rule.md` C8): advanceless (every interior level a fixed kickoff), one member per pseudo-Spilman leaf (K = 1), no timed layers, no sales, version 3 (TRUC) everywhere, P2A anchors. A member at depth d holds a path of n = d + 3 transactions: d fixed kickoffs, its leaf kickoff, its leaf transaction, and a commitment of its channel (`exit.md` 4.2).

[MILESTONE-ONLY] MT-48, Payouts placed only on the creation round's outputs; balance never above capacity. Here: 1.2's 1.0.0 shape and its payout placement: payouts only on the creation round's outputs. Real 1.0: payouts signed in every round that creates shared outputs (each sale step; each timed-layer state), a payout at E on the K > 1 leaf kickoff's output (C-16), and coverage counted for balances above capacity. Designed: `docs/full-scope/02-liquidity-sales.md` 6.3; `docs/full-scope/03-timed-levels.md` 4.

Every MuSig2 key below is the BIP 327 aggregate of the host's key first, then the members' factory keys in tree order, tweaked as BIP 86 (no script tree) unless a script tree is named [C: `core/tree/model.c:112-142`; import `src/factory.c:266`].

| Transaction | Version | nLockTime | Input nSequence | Input | Outputs, in order | Signers | Valid from |
|---|---|---|---|---|---|---|---|
| Funding | 2 (host's wallet; H16) | host's | host's | host coins | output 0: the funding, BIP 86 key of everyone | host alone | broadcast by the host last (H1) |
| Root kickoff (depth 0) | 3 | 0 | **1** [P: owner decision 3] | funding output | one output per child subtree (BIP 86 key of that subtree's signers), P2A 240 last | everyone | any time |
| Fixed kickoff, depth 1 to d − 1 | 3 | 0 | **1** | parent's output | as the root, for its subtree | its subtree and the host | one block after its parent confirms |
| Leaf kickoff (depth d) | 3 | 0 | **1** | parent's output | output 0 into the leaf transaction (BIP 86 key of host + member), P2A 240 | host, member | one block after its parent |
| Leaf transaction (depth d) | 3 | 0 | **1** | leaf kickoff output 0 | output 0 the channel (BIP 86 key of host + member, the same key as its own input); output 1 spare liquidity (the same aggregate, tweaked with the one-leaf tree `<S_spare> CSV DROP <host> CHECKSIG`); P2A 240 | host, member | one block after the leaf kickoff |
| Host's commitment | per `channel.md` 4 | per `channel.md` | **1** (`safety-rule.md` C8 nSequence row) | channel output | `channel.md` 4.2: host's `to_local` (delayed), member's main output (its key), payments, P2A 240 (host-funded) | host, member (co-signed by the member, H19) | any time; the host holds it fully signed |
| Member's commitment | per `channel.md` 4 | per `channel.md` | 0xFFFFFFFE (`channel.md`; C8 exempts it) | channel output | `channel.md` 4.2, member-keyed 330-sat anchor (host-funded) | member, host | any time |
| **Distribution transaction** | 3 | **E** | 0xFFFFFFFE (C8 distribution row) | funding output | one P2TR output per member to its **payout script** (`exit.md` 3.4), in member order; **no host output**; P2A 240 last | everyone | block E + 1 |
| **Tree payout** of an output into a child kickoff | 3 | **E** | **1** | that output | one output per member under it, to its payout script; no host output; P2A last | that output's signers | block E + 1, and one block after the transaction holding the output confirms |
| **Channel payout** | 3 | **E** | **1** | the channel output | one output to the member's payout script; P2A last | host, member | as above |
| **Spare payout** | 3 | **E** | **1** | the spare-liquidity output (key path, tweaked by its CSV leaf) | one output to the member's payout script; P2A last; only if the output covers fee + anchor + 546 sat per member | host, member | as above |

There is **no payout** on the leaf kickoff's output into the leaf transaction (owner decision 3, Q1, 2026-12-03; D2-13R; #508 the same [PR]); that output is BIP 86 only, and the member holds the leaf transaction fully signed before it acks (`exit.md` 3.3). **Reversed for one-member leaves (2026-12-10; adopted by the owner 2026-12-12, OD-1 (a)):** `KICKOFF-PAYOUT.md` puts a payout there (verifyscope M2: a coinless member is frozen in a fee spike in D2-5). When it is built, this section, D2-5, the `payout.c` skip, W1's leaf-transaction timing rule and RD2-3 change as that note's section 6 lists.

**Absolute timelocks:** exactly one, E, on the distribution transaction and every payout, all equal: "one date for the whole tree" [PR]. **Relative timelocks:** S_spare (default 144) on the spare liquidity's host leaf; nSequence 1 (one block after the parent) on every tree transaction, payout and host commitment; the commitments' own delays (`channel.md`: W on the host's `to_local`, `W_host` on the member's). **No other script path exists on any shared output** (`exit.md` 3.3, `safety-rule.md` C5 and C8). Nothing in a design-2 tree uses `OP_CHECKLOCKTIMEVERIFY`.

**Fees.** Every tree transaction and payout pays exactly ⌈R × its own signed size / 1000⌉ and carries a 240-sat P2A, all out of the funding, which is the host's (`terms.md` 4.4; `exit.md` 5.9). The channel payout's fee and anchor come from the reserve P(R) above the capacity: channel output = max(`channel_sat`, the member's minimum) + P(R) (`terms.md` 4.4). Above R, whoever wants a transaction confirmed pays by a child: the host before E, the payee from E (row 193).

### 1.3 Who can spend each shared output, before and after E

| Output | Before E | From block E + 1 | The host alone, ever |
|---|---|---|---|
| Funding | root kickoff; a close every signer signs (friendly close, rotation close) | also the distribution transaction | never |
| Kickoff output into a child kickoff | the child kickoff (pre-signed) | also its tree payout | never |
| Leaf kickoff output into the leaf transaction | the leaf transaction (pre-signed) | the same; no payout | never |
| Channel output | the host's commitment (latest co-signed, or any revoked one), the member's commitment, a cooperative close | also the channel payout | never; a **revoked** host commitment is a spend the host can make, answered only by the penalty (O-1) |
| Spare liquidity | everyone in the leaf | also the spare payout | after S_spare blocks of the leaf transaction's confirmation |
| P2A anchors | anyone, empty witness | anyone | anyone (240 sat, no value of the member's) |

So from E the members can take every shared output still unspent, without the host, and the host never has a path of its own to a shared output except the spare's relative delay and, as in every Lightning channel, a revoked commitment that a penalty answers.

### 1.4 Sat accounting, worked for T1-4 at R = 0.1 sat/vB

Computed here [R] from the builder's rules (`core/tree/model.c:153-224`; `terms.md` 4.4) and #508's payout rule (`factory_payout.c`, lines 158-200 of the diff); to be fixed by vectors X10 to X14 (piece B6). Sizes: two-output kickoff and leaf transaction 167 vB (fee 17), leaf kickoff 124 vB (13), one-member payout 124 vB (13), two-member 167 vB (17), four-member distribution 253 vB (26). P(R) = 13 + 240 = 253.

**Building the tree, bottom up.**
- Leaf transaction: channel 100,253; spare 100,253; fee 17; anchor 240; input 200,763.
- Leaf kickoff: output 200,763; fee 13; anchor 240; input 201,016.
- Depth-1 fixed kickoff (2 leaves): outputs 2 × 201,016; fee 17; anchor 240; input 402,289.
- Root kickoff (2 subtrees): outputs 2 × 402,289; fee 17; anchor 240; **funding 804,835**. This equals `exit.md` 5.9's figure for T1-4 with the reserve.

**Each payout (each member's capacity is its channel output, 100,253; #508's share; the remainder of the division goes to the fee):**

| Payout | Spends | Value | Fee + anchor | Each member gets | Host gets |
|---|---|---|---|---|---|
| Distribution | funding | 804,835 | 26 + 240 | 201,142 (the first member 201,143) [R; the import's rule: capacity + its leaf's stock share + an equal share of the rest, remainder to the first member, `factory.h:1471-1480`] | 0 |
| Root output's tree payout (2 members) | 402,289 | 402,289 | 17 + 240 | 201,016 | 0 |
| Depth-1 output's tree payout (1 member) | 201,016 | 201,016 | 13 + 240 | 200,763 | 0 |
| Channel payout | channel output | 100,253 | 13 + 240 | **100,000 = `channel_sat`** | 0 |
| Spare payout | spare output | 100,253 | 13 + 240 | 100,000 | 0 |

The deeper the first unspent output, the less "windfall" above the capacity the member collects, but never less than the capacity: at worst the channel payout pays at least `channel_sat`. It pays `channel_sat` + 1 at rates where ⌈R × 125 / 1000⌉ (P(R)'s size, `terms.md` 4.4) exceeds ⌈R × 124 / 1000⌉ (the channel payout's own size); the extra satoshi is the member's (rev2nd175 N2).

### 1.5 Every path: what each party ends with

b is the member's balance in the channel (owed, after reserve), b ≤ capacity by CH-14. "Fees above R" are paid by the named party only when the market is above R.

| # | Path | Member ends with | Host ends with | Who pays fees above R |
|---|---|---|---|---|
| D2-1 | Cooperative close or rotation before E (all sign) | b, by the close or in the new factory | the rest | as agreed; the host by policy |
| D2-2 | Host forces m out (H6): m's path, then the host's latest co-signed commitment, confirmed by E − (B − 1) | b on the commitment's member output (plus pending incoming payments it can claim) | its `to_local` after W; the spare after S_spare | the host (it publishes) |
| D2-3 | Host gone, nothing published, E reached | the distribution: 201,142 in T1-4 | 0 | the payees (one shared transaction) |
| D2-4 | Host gone after publishing part of the tree | the first unspent output's payout on m's path: 201,016, 200,763, or 100,000 + 100,000 (channel and spare) | 0 | the payee(s) |
| D2-5 | Host published m's path down to the leaf kickoff, then left | m publishes its leaf transaction (pre-signed) before or after E, then the channel and spare payouts: 200,000 | 0 (and it loses the spare, unless 144 blocks passed and it swept it) | m |
| D2-6 | Host forces late: its commitment is still unconfirmed at E | the payout package or the commitment, whichever confirms first: ≥ b either way (the commitment pays b; the payout 100,000) | its `to_local` if its commitment wins; 0 if the payout wins | m's payout child is budgeted on the gain, capacity − b (`exit.md` 6.4) |
| D2-7 | Host publishes its **current** commitment after E | b, if the commitment confirms before the payout | its `to_local` | race; m bumps within the gain budget |
| D2-8 | Host publishes a **revoked** commitment, before or after E | the whole channel output less the penalty's fees, if the wallet, its locked watcher or a tower answers within W | nothing from that channel | the penalty's own fee (ladder, CH-17) |
| D2-9 | D2-8 and nothing answers within the watch interval W − B − A − M | **up to the whole channel lost** | the revoked state's share | — |
| D2-10 | m leaves alone before E (its own path and its own commitment) | b, less the fees it chooses to pay above R | the rest after its delays | m (it chose to leave) |
| D2-11 | Funding replaced or spent back before burial (C-5, C-7) | nothing owed (C11: nothing credited before burial) | its coins | the host |

**Worst case for the member**, with something holding its penalty file running at least once per watch interval: **b**, less fees above R only on paths it starts itself (D2-10) or where it chooses to bump (D2-3 to D2-7: at least the capacity where no host commitment confirms, at least b where the host's current commitment wins a race, D2-6 and D2-7; kbclean, 2026-12-17, "at least the capacity" corrected). A bump at E on these paths races only for the late host's penalty, the capacity less b, never for b itself (the kickoff payout's ceiling is the exception: `docs/KNOWLEDGE-BASE.md` 9, Q-KB-1). Without that: D2-9, up to the channel. Design 2 removes the end date as a way to lose money; it does not remove Lightning's revoked-state risk (`exit.md` 4.4; register row 106).

**Worst case for the host**: it does nothing and every member is paid at E: the whole funding less the payouts' fees and anchors (804,569 of 804,835 in T1-4) goes to the members, whatever their balances. This is the designer's incentive: "the LSP always has something to lose at the timeout" [Q, 1242/1 line 386].

### 1.6 What design 2 does not change

The member still needs, before E: its own exit when it wants one (U-1), Lightning's deadlines for payments in flight (`exit.md` 4.4, P-1, S2-D3), and a watcher for revoked states at every time. The tower holds penalties already; it does not hold payouts in the first milestone (`watchtower.md` 12; decision D2B-12 below).

## 2. Import or build

### 2.1 What #508 changes in the files we import

We import 17 translation units and their headers, not the daemons, the channel engine (`channel.c`), the wire code or the payout broadcaster (`IMPORT.md`, "What is taken"). Of #508's 62 files, these touch our import:

| File | #508 change [PR, diff] | Used by Gazpacho? |
|---|---|---|
| `src/factory.c` | Removes the CLTV leaf from `add_node`, `TIMEOUT_STEP_BLOCKS`, `factory_build_timeout_spend_tx`, the channel CLTV leaf; outputs are BIP 86 | Yes: the tree builder |
| `include/superscalar/factory.h` | `factory_payout_t`, `factory_build_payouts` and 20 helpers; drops `has_taptree`, `timeout_leaf` | Yes |
| `src/factory_payout.c` (new, 468 lines of diff) | Enumerates shared outputs and builds one payout each | Would be new to the import |
| `include/superscalar/channel.h` | Host-commitment co-signature fields | Header only; our channel engine is our own (`channel.md`) |
| `src/channel.c`, `client.c`, `lsp_channels.c`, `wire.c`, `persist.c`, tools | Co-signed host commitment, forced exit, payout broadcast, messages 0x9B and 0x9C, schema 48 | **Not imported**; we write these ourselves |

### 2.2 Where #508 differs from our decisions

| Point | #508 | Our decision | Source of ours |
|---|---|---|---|
| nSequence on tree transactions and payouts | 0xFFFFFFFE (kickoffs, PS leaf) and 0xFFFFFFFF (leaf kickoff) unchanged [C: import `src/factory.c:217-230`]; payouts 0xFFFFFFFE [diff `factory_payout.c` lines 203-208] | **1** on every tree transaction, payout and host commitment | Owner decision 3 (2026-12-03); `safety-rule.md` C8 nSequence row |
| Where a payout pays the member | The member's **factory key**, BIP 86 [diff lines 85-104, `factory_member_payout_spk`] | The member's **payout script**, from its own BIP 86 receive chain | `exit.md` 3.4; `safety-rule.md` C2; R3 |
| E placement | `cltv_timeout >= EXPIRED + exit time + 6` [PR] | E at least `host_spare_by` after the wind-down: 178 / 184 / 190 blocks at D = 1 / 2 / 3 on signet | Owner decisions 2b, 2c; `terms.md` 4.5; H6 |
| Forcing starts | `T0 − exit time − 6` [PR] | `host_spare_by(m)`, last start `host_force_by(m)` | 2c; `exit.md` 4.4 |
| Kickoff output into its own state | No payout [diff lines 225-229] | No payout (D2-13R) | Owner Q1, 2026-12-03 |
| Leftover of a tree payout's division | To the fee [diff line 185] | Same | `safety-rule.md` C8 channel-amount row |
| Distribution amounts | The import's `factory_compute_distribution_outputs_balanced` (capacity + leaf stock share + equal rest, remainder to the first member) [C: `factory.h:1471-1480`] | Same | C8 distribution row |
| Members per payout | At most 230 (`FACTORY_MAX_DIST_CLIENTS`) | Same, C8 member-count row | Row 19 |
| Host's commitment | Co-signed by the member at open and in every `REVOKE_AND_ACK`; forced exit by the daemon [PR] | The same rule (H19), in our own channel engine | `channel.md`; `exit.md` H19 |
| Release order | Payouts sent only after every channel's host commitment 0 is co-signed (`FACTORY_PAYOUTS`) [PR] | Same: no final signature of the creation tier before commitment 0 is stored for every member | `exit.md` 3.3; `safety-rule.md` 4.3 |
| Pseudo-Spilman extensions, sales, timed layers | Not covered [PR "Not in this PR"] | Not in the first milestone | Decisions 5, 9 |

So #508 as it stands fails two of our member checks on every factory (nSequence, payout script): an honest Gazpacho member would refuse every #508 proposal.

### 2.3 A finding: the pinned builder already makes design 2's tree bytes when given E = 0

At our pin `50f7fa13`, every CLTV leaf is built only when `cltv_timeout > 0`:
- tree nodes: `node->has_taptree = (node_cltv > 0)` [C: import `src/factory.c:266`], with `ko_cltv` and `st_cltv` both 0 at every depth when `cltv` is 0 [C: `:2058-2070`];
- the channel CLTV leaf: `if (f->cltv_timeout > 0)` [C: `:709`, `:1541`, `:1889`]; `compute_factory_chan_cltv_merkle` returns "key-path only" at 0 [C: `:3905-3913`];
- the spare liquidity's CSV leaf does not depend on E [C: `set_leaf_l_stock_output`, `:1638`].

So the pin, built with `cltv_timeout = 0`, gives every tree output and the channel output as BIP 86 keys, and the spare liquidity with its CSV leaf: the scripts of design 2 as #508 describes them ("the scripts no longer depend on the CLTV" [PR]). Our own model does the same: `add_node` adds the timeout leaf only `if (cltv > 0)` [C: `core/tree/model.c:130-133`]. What the pin does **not** give is nSequence 1, the payouts, and the member's payout script. The distribution transaction **is** in the pin, with caller-chosen outputs and lock time (`factory_build_distribution_tx_unsigned(f, outputs, n, nlocktime)` [C: `factory.h:1424-1440`]).

Today `tree_import.c` passes the real end height to the builder (`f->cltv_timeout = in->end_height` [C: `core/tree/import/tree_import.c:117`]) and our model the same (`core/tree/model.c:160-161`), which is what makes today's trees INTERIM.

### 2.4 The options

**(a) Import #508 as it stands, pinned at `6e79b537`.** Every member check of 2.2 fails, so either we drop owner decision 3 and `exit.md` 3.4 or nothing can be signed. It would also pin an unmerged branch of an unreviewed draft, which no earlier pin has done (every pin so far is a merge to upstream `main`, `IMPORT.md`). **Rejected.**

**(b) Import #508 with our fixes.** The vendored code is never edited (`IMPORT.md`: "Do not edit them"), so the fixes must land upstream first: owner decision 5's plan ("fix #508 upstream ... then re-import pinned"). Upstream has not moved since 2026-11-14 (23 days), and #508 also waits for schema changes 44 to 47 of other open drafts [PR "Merge order"]. A shim cannot fix nSequence: it is inside every txid, so every transaction below would have to be rebuilt anyway. **Blocked on others; not recommended as the path to Slice 2.**

**(c) Build design 2 ourselves on the imported tree builder, at the current pin.** [P, recommended]
- **The tree:** keep pin `50f7fa13`. For a design-2 proposal, build the import with `cltv_timeout = 0` (2.3), and our own model with no timeout leaf and **nSequence 1** on every tree transaction. "Two builds, one tree" (`core/tree/include/gazpacho/tree.h`) stays, with one stated difference: the comparison in `check_import` (`core/tree/checks.c:212-237`) first **rebuilds the import's transactions top-down** (fix round 1, both reviews' M1: overwriting nSequence alone cannot pass, because every child's outpoint is its parent's txid, which covers the parent's nSequence). In parent order, for each import transaction: (1) check that its outpoint is the txid of the import's own **unpatched** parent and vout (this proves the import's links before anything is changed); (2) set its nSequence to 1 (4 bytes at offset 42 of the unsigned, non-witness serialization `core/tree/model.c:233-242` writes: version 4, input count 1, outpoint 36, empty scriptSig 1; it would be 44 with the segwit marker and flag); (3) rewrite its outpoint txid to the **rebuilt** parent's txid; (4) recompute its txid for its children. Then compare every byte of every transaction, outpoints included, and every sighash, with the model's. Each transaction's fee is unchanged (same size).
- **The distribution transaction:** built through the pin's own `factory_build_distribution_tx_unsigned` with outputs we compute from `factory_compute_distribution_outputs_balanced` (amounts) and each member's payout script, and lock time E; our model rebuilds the same bytes independently. Two builds again.
- **The tree, channel and spare payouts:** a new Gazpacho builder (`core/tree/payout.c`), written from `exit.md` 3.1 and #508's rule (2.2), paying payout scripts with nSequence 1. Its second build is a **test oracle**: #508's `factory_payout.c` at `6e79b537`, compiled only into a test target (`tests/oracle/`, not `core/superscalar/`), with its scripts and nSequence normalised by the same top-down rebuild (its payouts spend #508's own tree txids, so each payout's outpoint is rewritten to the rebuilt tree's txid before comparing), compared on every T1 shape from 3 to 16 members at R = 0.1, 1 and 10 sat/vB (piece B5). It cannot be built from `factory_payout.c` alone: it needs #508's `factory.h` and `factory.c` too, built with `cltv_timeout = E` (it builds nothing at 0, diff line 325). So the oracle vendors #508's factory library at `6e79b537` into `tests/oracle/`, with its file set and hashes pinned in a `tests/oracle/IMPORT.md` like `core/superscalar/IMPORT.md` (rev158b L3). It is MIT licensed like the rest of the import.
- **E** enters only what it should: record 24, the payouts' and distribution's lock time, and the deadlines. The builder never sees it.
- **Upstream:** decision 5's hand-off stays useful (nSequence 1 and a payout-script API upstream would let a later pin build everything), but nothing waits on it. When upstream lands design 2, a re-import must produce the same bytes as (c), checked by the same vectors.

**Why (c).** It is the only option that meets every owner decision now, keeps every byte the member signs built twice, needs no vendored edit, and starts today. It is also smaller than it looks: the tree scripts already exist in the pin; what is new is one payout builder (about the size of #508's 468-line file), the nSequence value, and the checks. The cost is ownership: we maintain the payout builder and must keep it equal to upstream's when upstream lands (vectors X10 to X14 and the oracle are the guard). Risk: a later import could give `cltv_timeout = 0` another meaning; #508 itself refuses E = 0 only in its daemons, not in `factory_build_tree` ("No payouts are built for CLTV 0" [PR]; `factory_build_payouts` returns early at 0, diff line 325). The guard is the byte-derived gate (C4 below), which refuses any tree with a script path on a shared output whatever the builder did (decision D2B-2, CRITICAL).

### 2.4a Upstream state and our choice, re-verified 2026-12-10

Added 2026-12-10 at the owner's request. It records why Gazpacho builds its own design-2 payouts instead of importing them. The upstream facts below were checked again on 2026-12-10 against `8144225309/SuperScalar` on GitHub.

**What upstream main has.** Upstream `main` is at `50f7fa13`, the merge of PR #505, dated 2026-11-14. That is our import pin (`core/superscalar/IMPORT.md`), and as of 2026-12-10 main has not moved since.
- **Only a funding-level payout.** Main has the distribution transaction: one transaction spending the funding output, built by `factory_build_distribution_tx` [C: `src/factory.c:5133`; `include/superscalar/factory.h:1416`] and checked by the member with `client_verify_distribution_tx` [C: `src/client.c:1001`; `include/superscalar/client.h:444`]. PR #487 (merged 2026-11-12) lets members publish it without the host.
- **The host-alone timeout leaf is still built.** When an end date is set, every tree node gets the host-alone CLTV timeout leaf: `node->has_taptree = (node_cltv > 0)`, then `tapscript_build_cltv_timeout` with the host's key (index 0), tweaked into the node's output key [C: `src/factory.c:266-289`].
- **The rest is in unmerged drafts.** These exist only in two draft PRs: payouts on every shared output (`factory_build_payouts`, `factory_payout_t`), the host commitment co-signed by the member, and the forced exit.
  - **#508**, "End-date payouts", branch `fix/end-date-payout`, head `6e79b537`. It has 14 commits and changes 62 files (+4,944 / −1,967). It is a draft with no reviews, and nothing has changed on it since 2026-11-14.
  - **#512**, "Channel-update engine, slice 2b-1", branch `feat/chan-update-engine-2b`, head `fd93f1a2`. It is a draft built on #508 and was last updated 2026-11-13.

**Why the distribution transaction alone is not enough.** The distribution transaction spends the funding output. Once the root kickoff is confirmed, the funding output is spent, and the distribution transaction can never confirm. The root kickoff goes out when any one member leaves alone (D2-10) or when the host forces one member (D2-2).
- From then on, every other member's protection at E depends on the shared outputs below the root. On upstream main those outputs have no payout. What they have is the host-alone timeout leaf.
- So one member's exit takes away every other member's protection at the end date, and the host can take what is left once E passes. The design comparison of 2026-12-02 (`design-compare-2026-12-02`, the regtest evidence that `safety-rule.md` C8 cites) recorded this.
- **What the designer builds, read with `INVERSION-PLACEMENT.md` (PR #222).** His tree has two kinds of shared level, and the end-date transaction sits differently on each.
  - **Fixed levels get a payout at every output.** These are the funding output and the "root timeout-sig-tree" he allows above the timed part (1242/1 line 971). On them the inversion replaces the host's `L & CLTV` branch with "an alternate, `nLockTime`d transaction" at "each transaction output of the tree" [Q, 1242/1 lines 331, 351].
  - **Timed (Decker-Wattenhofer) levels get payouts on state outputs only.** He puts the payout on "the transaction outputs of Decker-Wattenhofer **state** transactions" [Q, 1143/26 line 11]. He puts none on the output of a kickoff, which "***MUST*** be consumed by the latest state transaction" [Q, 1242/1 line 692; the same in 1143/1].
  - **What he means by a kickoff.** In his vocabulary a kickoff is the parent of a state transaction (1242/1 line 602).
  - **What he leaves open.** For the combined tree he leaves the inversion's shape open: "How this looks is left as an exercise to the reader." [Q, 1242/1 line 616]. So this placement is our reading of 351, 692, 971 and 1143/26:11 together [I]. `INVERSION-PLACEMENT.md` 0 and 3 rate it medium-high confidence.
- **Where today's payouts stand.** Gazpacho's first milestone has no state transactions (owner decision 9). Every node that we and upstream call a "kickoff" is therefore, in his terms, a timeout-sig-tree node, and 351 applies to it, not 692 (`INVERSION-PLACEMENT.md` 4).
  - **They match his construction.** That holds for the distribution transaction on the funding output, the payout on every output into a child fixed node, and the channel and spare payouts. #508 builds the same placement.
  - **Why the matching payouts are wanted.** They give every member a path at E: "without any funds going to the LSP" [Q, 1242/1 line 332], and no timeout favouring the host (1143/26 line 7). With them, the first unspent output on a member's path always has a payout to the members under it, however much of the tree is published (1.3, 1.5 D2-4). That closes the gap `design-compare-2026-12-02` found.
- **Where today's build departs from the designer.** None of these departures moves a payout that is built.
  - **No timed levels** (owner decision 9). His leaves are state transactions (1242/1 line 599).
  - **One member per leaf (K = 1),** against "If there is only one client, such a construction is pointless" [Q, 1242/1 line 452].
  - **nSequence 1 on fixed nodes and payouts,** where his non-state transactions have no relative timelock (1242/1 line 973). This changes timing, not placement (item 1 below).
  - **The leaf kickoff's output has no payout** (D2-13R, owner Q1, as #508). It is a timeout-sig-tree output, so 351 would give it one. This gap is our own. #215's option (a) fills it with the designer's own rule while the leaf transaction stays fixed (`D-inversiondeep-3`); the owner adopted it on 2026-12-12 (OD-1 (a)) and it has landed as spec. Until it is built the member holds the leaf transaction fully signed, and the channel and spare payouts follow from it (D2-5).
- **Recorded in** the decisions register rows 508 and 509, and in `INVERSION-PLACEMENT.md` 7 (`D-inversiondeep-1` to `-3`). This replaces the earlier wording of this section, which called every tree payout a departure (qr220 M1). The earlier wording followed reviews revkicka and revkickb on #215. `INVERSION-PLACEMENT.md` settles that reading the other way for fixed levels.

**Where #508 differs from Gazpacho, and why we keep our choice** (2.2):
1. **nSequence 1.** #508 leaves the import's 0xFFFFFFFE and 0xFFFFFFFF on tree transactions and uses 0xFFFFFFFE on payouts. Gazpacho puts 1 on every tree transaction, payout and host commitment. The source is owner decision 3 (2026-12-03) and the `safety-rule.md` C8 nSequence row.
   - **The evidence** is the pin experiment of `design-compare-2026-12-02`, 1,104 regtest trials across all its configurations (register row 3). Only some of those trials used nSequence 1. In every nSequence-1 trial, the next level was refused as non-BIP68-final while its parent was unconfirmed. In the trials without nSequence 1, the next level did enter the mempool beside its unconfirmed parent. The nSequence-1 runs used a patched #508, not `core/tree/payout.c`. `spec/exit.md` 11 lists the runs still owed.
   - **Confidence:** high on the outcomes measured. Medium on how far they generalise beyond the nodes, versions and rates tried. A relay-policy change is what would reopen it (D2B-3).
2. **The member's payout script, not its factory key.** #508 pays each member at a BIP 86 output of the member's factory key (`factory_member_payout_spk`). Gazpacho pays the payout script that the member names from its wallet's own BIP 86 receive chain (`spec/exit.md` 3.4).
   - **Why.** A restored wallet cannot find a factory key: restore epochs are random (`safety-rule.md` R2), and it must never derive a key of an earlier epoch (R3). The gap-limit scan finds a receive-chain address (D2B-4).

**How each member still checks every output.**
- Each member rebuilds every payout and the distribution transaction from its own state, the terms and the proposal. It signs only digests it computed itself (`safety-rule.md` C1; `core/tree/checks.c`, `gz_tree_d2_payout_check`).
- At its own position it must find its own script (C2, `gz_tree_d2_scripts`). Other members' scripts are bound into the round (record 64, `messages.md` 7.2).
- Every payout is a MuSig2 spend that needs a partial signature from every signer of the output it spends. So no payout or distribution transaction can be completed unless every member it pays has rebuilt it and found its own output correct.

**What Gazpacho has built** (all on `origin/main`):
- `core/tree/payout.c`: the tree, channel and spare payouts and the distribution transaction, paying payout scripts with nSequence 1.
- The D2 profile in `core/tree/model.c` (`GZ_TREE_PROFILE_D2`): no timeout leaf (E = 0 to the builder) and nSequence `GZ_TREE_D2_NSEQUENCE` on every tree transaction.
- The D2 checks in `core/tree/checks.c`: `gz_tree_d2_tree_check`, `gz_tree_d2_amounts`, `gz_tree_d2_end_height`, `gz_tree_d2_scripts` and `gz_tree_d2_payout_check`, plus the import comparison after the top-down rebuild of 2.4.

**What remains.**
- **#215:** the payout on the leaf kickoff's output (verifyscope M2): adopted by the owner on 2026-12-12 (OD-1 (a)) and landed as spec; its code is still to be built.
- **The cross-check against #508's payout code** (piece B5; job d2oracle). This is a test target that builds #508's library at `6e79b537` and compares its payouts with ours, after normalising nSequence and the scripts. Its PR is not yet open.

**How to reverse course later.** We would switch to importing upstream's payouts only after all four of these steps:
1. #508 (or its successor) is updated upstream to use nSequence 1, to accept a payout script from the caller for each member (as `factory_set_leaf_channel_spk` already accepts a channel script), and to match our decision on the leaf kickoff's output (#215's kickoff payout, adopted 2026-12-12).
2. It is merged to upstream `main`.
3. It is re-imported, pinned, through `tools/update-import.sh`.
4. The cross-check finds the same set of payouts on both sides (their count and the outpoints they spend). It also shows byte-identical payouts (every payout's bytes, amounts and sighashes) against `core/tree/payout.c` on every shape it covers, and vectors X10 to X14 still pass.

Until all four hold, `core/tree/payout.c` stays the builder.

- **D-d2record-1** `[DEVIATION] Gazpacho builds its own design-2 payouts instead of importing upstream's — upstream main (50f7fa13) has only the funding-level distribution transaction and still builds the host-alone CLTV leaf (src/factory.c:266-289); per-output payouts exist only in drafts #508 and #512, idle since 2026-11-14; both #508's payouts and ours sit where the designer puts them for a tree of fixed levels (D-d2record-3) — options: wait for #508; import #508 as it is; build on the current pin — choice: build (D2B-1 (c)), since #508 as it stands fails two member checks (nSequence 1, payout script) and is unmerged — revisit when upstream merges a design 2 with nSequence 1 and payout scripts supplied by the caller, and the cross-check is byte-identical.`
- **D-d2record-2** `[UNCLEAR] How far the nSequence-1 pin evidence generalises — the nSequence-1 trials of design-compare-2026-12-02 (a subset of its 1,104 regtest trials, run on a patched #508); confidence high on the outcomes measured, medium beyond the nodes, versions and rates tried — options: accept; widen the experiment (exit.md 11's list) — choice: accept, with exit.md 11's runs still owed — revisit at a relay-policy change or a failing run.`
- **D-d2record-3** `[UNCLEAR] Do today's payouts on fixed-level outputs follow the designer — designer: a payout at each output of a timeout-sig-tree (1242/1:331, :351) and a root timeout-sig-tree above the timed part (1242/1:971); the payout on Decker-Wattenhofer state outputs (1143/26:11) and none on a kickoff output, which the latest state must consume (1242/1:692; 1143/1); a kickoff is the parent of a state transaction (1242/1:602); goals: no host-alone timeout, funds to the clients (1143/26:7, :11; 1242/1:332); for the combined tree the shape is "left as an exercise to the reader" (1242/1:616) — ours: 1.0.0 has no state transactions (owner decision 9), so every node we call a kickoff is a timeout-sig-tree node; a payout on every output into a child fixed node, the distribution, the channel and spare payouts (1.2), as #508; none on the leaf kickoff's output (D2-13R) — options: a departure (qr220 M1, revkicka/b M1); a match for fixed levels (INVERSION-PLACEMENT, D-inversiondeep-1 and -2) — choice: a match for the funding and fixed levels, medium-high confidence, as INVERSION-PLACEMENT records (register rows 508, 509); the departures are no timed levels, K = 1, nSequence 1 and the leaf-kickoff gap (#215 option (a) fills it with his own rule) — revisit if the designer comments, or when a timed layer is specified (03), where 692 applies to the kickoff above the timed leaf (D-inversiondeep-4).`

### 2.5 The changes, file by file

**`core/superscalar/`: none.** Pin, file set and hashes unchanged (`IMPORT.md`). The notes section gains one paragraph: "Design-2 trees are built with `cltv_timeout = 0`; see DESIGN-2-BUILD.md 2.3."

**`core/tree/`** (SAFE):
- `include/gazpacho/tree.h`: a profile in `gz_tree_build_in_t` (`GZ_TREE_PROFILE_INTERIM` 1, `GZ_TREE_PROFILE_D2` 2; matching `journal.md`'s `tree_profile` values); `GZ_TREE_D2_NSEQUENCE 1`; payout types (`gz_payout_t`: spent node and vout, kind tree/channel/spare/distribution, members, amounts, the unsigned bytes, sighash); `gz_tree_t` gains the payout list; proposal fields for each member's payout script (record 64, already specified) and payout partial signatures (3.6 below).
- `model.c`: under the D2 profile, `subtree` passes 0 as every node's CLTV (lines 160-161), `add_node` sets nSequence 1 (line 129), and the leaf's channel script stays the leaf transaction's own key (BIP 86, no tweak). The INTERIM path is unchanged and still builds today's trees (Slice 1.5 recovery runs on them).
- `payout.c` (new): `gz_tree_payouts(t, E, scripts, rate)`: enumerate the shared outputs of 1.2, skip the leaf kickoff's output into the leaf transaction and every anchor, build each payout (amount rule of 2.2, P2A last, version 3, lock time E, nSequence 1), refuse a payout below dust or above 230 members, and the distribution transaction (amounts by the import's rule, re-derived; nSequence 0xFFFFFFFE). Sighashes by `gz_tx_sighash1` (`model.c:394`), key-path, `SIGHASH_DEFAULT`; the spare payout signs under the CSV leaf's tweak.
- `import/tree_import.c`: under D2, `f->cltv_timeout = 0` (line 117); call `factory_compute_distribution_outputs_balanced` and `factory_build_distribution_tx_unsigned` with our scripts and E, and return the bytes for comparison.
- `checks.c`: (1) `check_path` (lines 240-270) gains a D2 branch: every node's CLTV 0, no Merkle root on any spent output, the channel output equal to the leaf transaction's own BIP 86 script, the spare output exactly the CSV-leaf script, the leaf kickoff's output BIP 86 (D2-13R), nSequence 1 on every tree input; (2) `check_import` compares after the top-down rebuild of 2.4 (link check, nSequence 1, outpoints rewritten, every byte and sighash compared); (3) line 373, `if (p->has_distribution) fail(...)`, becomes: INTERIM profile refuses a payout as today; D2 refuses a proposal **without** the distribution transaction and without every payout of the member's payout path; (4) C8 rows: R ≥ max(100, `cond->min_tree_feerate`) (new condition), R ≤ ceiling (exists), members ≤ 230, every channel output ≥ max(`channel_sat`, own minimum) + P(R), every spare ≥ 546, the payout amounts and bytes equal to the rebuild, the member's own script at its position (C2), no host output in any payout; (5) record 24's design-2 bounds on E (`exit.md` 3.3).
- `exit.c`: the design-2 dates of `exit.md` 4.4 (`host_spare_by`, `host_force_by`, `host_stop_credit`, `go_on_chain_by`, `penalty_send_by`, the watch interval). The INTERIM functions (`gz_exit_path_timeout`, `gz_exit_h_leaf`, `gz_exit_leave_by`, lines 14-58) stay for INTERIM trees.

**`core/signing/`** (SAFE): the creation tier signs the tree transactions, every payout and the distribution transaction (C6: one tier; `exit.md` 3.3). Each member partially signs only the payouts whose spent output it is a signer of (every payout on its path and, for a member under a shared output, that output's tree payout), with one nonce per payout per signer. The exposure record (C7) holds the payouts' txids with the tree digest. The tree digest (`messages.md` 7.12) covers every item's sighash, so once the payouts are items of the tier it covers their scripts, amounts and lock time E; record 64 (`payout_scripts`) is already bound into `round_id` through those items (`messages.md` 7.2).

**`core/node/` and the composite** (SAFE): the member acks (`round_ack`, H1) only when it holds every payout of its payout path, the distribution transaction and its path, fully signed and verified, journaled and in the bundle, and its channel engine reports commitment 0 stored (`exit.md` 3.3). The host releases the creation tier's final signatures only after every member's commitment 0 is stored (needs the channel engine, Slice 2 track B).

**`core/exit/`** (SAFE): the payout procedure of `exit.md` 6.4 in `gz_xe` (member role): from T_dl ≥ E, the distribution transaction if the funding output is unspent, else walk the path and send the first unspent output's payout with its anchor-only child; once its leaf transaction is confirmed, send **both** the channel payout and the spare payout (decision 2b's claim of the spare at E; rev158a L-2); in a host-gone D2-5, publish the leaf transaction no earlier than E − S_spare + B, so that a host that returns cannot sweep the spare by its CSV leaf before the spare payout is valid (rev158a L-1); never the root kickoff while the funding output is unspent; a mempool conflict answered by a package whose budget is the gain; rebroadcast every block; record the outcome (3.4 below). The host role: H6's forcing scheduler, after the channel engine exists.

**`program/`, `ports/`, `api/`** (FAST unless they touch signing): the local API's step kind `payout`, the attention codes, and the worst-case exit cost shown before joining (3.3).

**`tools/`** (SAFE for vectors): `spec-vectors.py` X10 to X14 (design-2 tree txids; every payout's bytes and amounts; the distribution transaction; at T1-4 and T1-16, R = 0.1, 1, 10); `mutate-tree.py` gains the mutants of 4.4.

## 3. The spec changes

These are the edits this note asks of `spec/`. `spec/` is the set that governs today's code (owner, 2026-12-07: the current specs are kept as the proto specs while a new set is written); each edit is to be carried into the new set too (decision D2B-19). Each is one reviewed spec PR in the SAFE lane (piece S1 to S4).

### 3.1 `spec/safety-rule.md`

| # | Section | Old rule | New rule |
|---|---|---|---|
| SR-1 | 12, Slice 1 value 1 | "No distribution transaction in Slice 1 (and Slices 1.5 and 2; from Slice 3 a member refuses a proposal that **lacks** the payouts" | "INTERIM profile only: a member refuses a proposal that carries a payout. From the first design-2 build (Slice 2), a member refuses a design-2 proposal that lacks the distribution transaction or any payout of its payout path (`exit.md` 1.2)." This removes the contradiction with `exit.md` 1.2's Slice 2 row (decision D2B-14) |
| SR-2 | 10, H6 | "H6 applies once the end-date payouts exist, which 1.0.0 requires from Slice 3 (`exit.md` draft 3)" | "H6 applies to every design-2 factory, from Slice 2." |
| SR-3 | 10, H17 | "INTERIM (… and Slice 2 before the #508 re-import …)" | "INTERIM factories only. No INTERIM factory holds a balance (section 12), in any slice." |
| SR-4 | 3, C5, the list of competing claims | Two bullets, both INTERIM (host-only timeouts; the distribution transaction voiding the tree) | Add: "Under design 2 the competing claims on a member's path are the payouts' lock time E, which pays the member at least its capacity and so is harmless while its balance is at most its capacity (CH-14, owner decision 2a), and any revoked host commitment, answered only by the penalty within W (O-1). The two bullets above are INTERIM." |
| SR-5 | 3, C8, tree fee rate row | "at most the member's ceiling, a sanity bound only" | "at least `max(100, min_tree_feerate)`, the member's own floor (its conditions; default 100 sat/kvB), and at most its ceiling. The same floor binds the host's commitments through `channel.md` CN-15 (`commit_feerate` ≥ R)." (row 193) |
| SR-6 | 3, C8, a new row "Payouts (design 2)" | — | "Exactly one payout on every shared output of `exit.md` 3.1 except the leaf kickoff's output into the leaf transaction; version 3, lock time E, one key-path input with nSequence 1, one output per member under the spent output to its payout script in member order, no host output, a 240-sat P2A last, fee ⌈R × size / 1000⌉; amounts: tree payout each member's **payout capacity** (its channel output, `max(channel_sat, its minimum) + P(R)`; #508's `member_capacity`) + an equal share of the rest (remainder to the fee), channel payout value − fee − anchor, spare payout an equal split only when each share is ≥ 546 sat after fee and anchor; rebuilt and compared byte for byte (C1). Every payout script is exactly `OP_1 0x20 <32 bytes>` (P2TR), else refuse (reason 128): P(R) and the 124-vB channel payout assume it (rev158a L-4). Two words, defined once: the **payout capacity** is the channel output; the member's **capacity** is the channel output − P(R) = what the channel payout pays at least (1 sat more where P(R)'s 125 vB round above the payout's 124 vB; rev2nd175 N2) (`terms.md` 4.4; rev158a L-3, rev158b N2)." |
| SR-7 | 3, C8, distribution row | "…outputs from the import's distribution function… Not signed in Slice 1 (proposed…)" | "Required in a design-2 factory, forbidden in an INTERIM one. Built from the import's `factory_compute_distribution_outputs_balanced` amounts with each member's payout script; lock time E; nSequence 0xFFFFFFFE; at most 230 members; rebuilt byte for byte. The member also checks, independently of the import, that its own output is at least its payout capacity." Which branch of that function runs depends on whether member capacities are set: with none (today's `tree_import.c`), it falls back to an equal split (`factory.c:5532-5536`); `factory_build_distribution_tx_unsigned` takes the anchor out of output 0 only when output 0 exceeds it (`:5246-5252`), and takes the lock time as an argument without reading `cltv_timeout` (`:5224-5262`). Piece B4 names the branch and the model reproduces both behaviours (rev158b L1). |
| SR-8 | 3, C8, a new row "Builder end height" | — | "A design-2 tree is built with the builder's end height 0 (no timeout leaf exists to place); E enters only record 24, the payouts, the distribution transaction and the dates. A tree whose bytes carry any script path on a shared output other than the spare's CSV leaf is refused whatever the builder was given." (D2B-2) |
| SR-9 | 12, "The zero-balance gate" | The gate, for every slice | Keep the rule. Add: "For a design-2 factory the gate is the re-run of `exit.md` 3.3's checks on the held set at C11, at every start and after a restore; it never retires while the factory holds a balance. The INTERIM branch (an INTERIM profile never passes) is removed only by a later spec pass, once no supported build can hold an INTERIM factory open; until then INTERIM factories run as in Slice 1.5." (D2B-15) |
| SR-10 | 10, new H22 | — | "**H22. A restored host.** A host that restores from a backup, or lost its journal, MUST NOT publish any commitment it cannot show to be its latest co-signed one (its journal, or a copy it keeps in its own tower); a revoked one is penalised by the member. It recovers by a close the member signs, by forcing out with a commitment shown latest, or it loses that member's capacity at E. A member's safety does not depend on H22." (path audit gap 6; D2B-16) |
| SR-11 | 13, named tests | — | Add the design-2 scenarios of 4.3 below (RD2-1 to RD2-13) and: "a design-2 proposal with a payout paying the factory key instead of the payout script: refused (reason 128)". |

### 3.2 `spec/exit.md`

| # | Section | Old | New |
|---|---|---|---|
| EX-1 | 1.2, the table, Slice 2 row | "The re-import including #508 (design 2)" | "Design 2 as built by DESIGN-2-BUILD 2.4 (c): the pin `50f7fa13` built with end height 0, Gazpacho's payout builder, nSequence 1; or a later pin that builds the same bytes." |
| EX-2 | 3.1, the funding row and the tree rows | Amount text for the distribution; tree payouts "each at least its capacity [PR]" | Add the exact rule of SR-6 and SR-7, and "the remainder of a tree payout's division goes to its fee; of the distribution's, to the first member". |
| EX-3 | 3.4, last rationale paragraph | "Upstream must accept a caller's payout script per member …; until it does, Gazpacho cannot sign #508's payouts as they are (open point 5)." | "Gazpacho builds its payouts itself (DESIGN-2-BUILD 2.4), paying the payout script; open point 5 is closed for Gazpacho and stays a request upstream." |
| EX-4 | 5.10 (new), "The member's worst-case exit cost" | — | The formula of 3.3 below; the member's wallet MUST show it before joining and MUST refuse a lobby whose cost exceeds the member's `max_exit_cost` condition (row 193, "open for the spec"). |
| EX-5 | 6.4 step 4 and 8 | `ended_how = paid_at_end_date` | The full `ended_how` list of 3.4. |
| EX-6 | 6.6, the bundle | — | Every payout of the payout path, the distribution transaction and, for each, its pre-built anchor-only child, in the bundle at C11. |
| EX-7 | 9, H6 | "so that the leaf transaction has 144 confirmations" | "S_spare confirmations (the proposal's value)": the constant is a proposal parameter (4.3). |
| EX-8 | 12, open point 5 | open | closed for Gazpacho by EX-3. |
| EX-9 | 4.5, H17, `leave_by`, M_locked | INTERIM | Unchanged text; a header line: "INTERIM factories only; they hold no balance (SR-3)." |

### 3.3 `spec/terms.md`, `local-api.md`: R, the member's floor and the worst-case cost (row 193)

**TM-1, `terms.md` 4.4.** Name term 32 "the exit-fee rate R" in prose; state that it binds the tree transactions, the payouts, the distribution transaction and (by `channel.md` CN-15) every host commitment; default 100 sat/kvB; **one pre-signed rate per transaction, no ladders** (owner decision 3).

**TM-2, `terms.md` 9 (comparing a member's conditions).** Two new conditions: `min_tree_feerate` (the floor; default 100; a proposal below it is refused, reason 9 at the lobby, C8 at signing) and `max_exit_cost` (sat; default none). A host's terms below a member's floor do not match the member's conditions, so the member never joins that lobby.

**TM-3, `exit.md` 5.10 and `local-api.md` (the join screen).** Before joining, the wallet shows, from the terms and its own depth estimate (D from the shape table; its own depth is known only at the proposal, so the deepest is used):
- its capacity (`channel_sat`, its share of the stock at E: "at least `channel_sat`"), R, and what the host has prepaid;
- **cost to be paid at E if the host is gone**, worst case: the member must publish its leaf transaction and its channel payout (D2-5): `C_E(r) = Σ_{t ∈ {leaf, payout}} max(0, r·(V_t + V_c) − R·V_t)`;
- **cost to leave alone before E**, worst case, no pin: `C_leave(r) = Σ_{steps of the path} max(0, r·(V_t + V_c) − R·V_t)`; with the worst pin, the evicting-child column of EXIT-FEES 1.2;
- at the member's planning rate r (a condition; default 10 sat/vB) and the keyed child V_c = 111 vB.

In T1-4 at R = 0.1 and r = 10 sat/vB [R, agreeing with EXIT-FEES 1.2's "No pin" column]: C_E = 2,763 (leaf transaction) + 2,337 (payout) = **5,100 sat**; C_leave without the commitment = 2,763 + 2,763 + 2,337 + 2,763 = **10,626 sat**, with the worst pins 46,626 sat (the commitment's own cost is `channel.md`'s, added when that is fixed). The screen also says: "If the host does its duty (moves you, or closes your channel itself before the end date), this costs you nothing."

**TM-4.** `max_exit_cost`: the wallet refuses a lobby where `max(C_E, C_leave)` at r exceeds it.

### 3.4 `spec/journal.md` and `local-api.md`: records that can hold design-2 outcomes

| # | Record | New or changed | Contents | Batch |
|---|---|---|---|---|
| JR-1 | `payouts_held` (Exit area; S4 assigns the even type number, so J1's tests can pin it) | New, member | For each payout of the payout path and the distribution transaction: spent outpoint, kind, full signed bytes, txid, the member's own output index and amount, its pre-built anchor-only child; **and the member's leaf transaction** (the only spend of D2-13R's output) | The batch that makes the factory live (C11), with `tree_profile`; never compacted while the factory is not Dead. **Part of row 151's independent copy** (fix round 1, rev158a M-2): the same contents go to the default tower as a backup blob, or to the member's cloud copy, and the wallet credits nothing above `UNPROTECTED_MAX` in that factory until that copy acknowledges them (row 151's rule). Without this, a member whose device is lost before E while the host is gone after D2-5 cannot spend its channel or spare output: only it holds those payouts and its leaf transaction |
| JR-2 | `tree_profile` (`0x00030008`) | Unchanged meaning; value 2 now reachable | Profile 2 = design 2, with the builder pin and the end height 0 rule | As specified |
| JR-3 | `exit_step` | Changed: kind `payout`, `distribution` | As today, plus which payout | As today |
| JR-4 | `exit_ended.ended_how` | Changed: an enumeration | 1 `closed_coop`, 2 `rotated`, 3 `left_alone`, 4 `forced_by_host` (host's current commitment before E), 5 `paid_at_end_date` (payouts), 6 `distribution_paid`, 7 `host_commitment_after_end` (the current commitment won the race after E), 8 `penalty_taken`, 9 `funding_void` (C4(d)), 10 `mixed` (several outputs, each with its own row) and per output the amount the member received, from the confirmed transactions | As today |
| JR-5 | `force_plan` | New, host | m, d, `host_spare_by`, `host_force_by`, `host_stop_credit`, the constants | With the factory going live; replaced on change |
| JR-6 | `end_loss` | New, host (H20) | m, the capacity, m's balance on the host's latest commitment and the spare (it stands to lose capacity minus balance, and the spare, at E) if m is still in at `host_force_by` | At `host_force_by` |

`local-api.md` 16.3 gains step kinds `payout` and `distribution` (already required by `exit.md` 10.2, missing from `local-api.md` per the path audit) and attention codes `payout_due` (E reached and the wallet locked with no bundle), `paid_at_end_date`, `forced_by_host`.

### 3.5 `spec/watchtower.md`, `channel.md`

- **WT-1, `watchtower.md` 12 and 2.** [P, D2B-12] A tower SHALL hold a member's payouts, leaf transaction and path as the row-151 backup blob (JR-1; fix round 1, rev158a M-2), and MAY publish them: a blob per payout (the payout and its pre-built anchor-only child, which is keyless and costs the tower nothing), triggered when the tip reaches E and the spent output is unspent, kept until buried. It adds no trust: every output pays the member's payout script or the anchor. Today: "not stored in 1.0.0" (`watchtower.md` 12).
- **CH-2, `channel.md` 7.2 (CH-14).** [P, D2B-21] Add the member-imposed host reserve: the member accepts no update that leaves b above capacity − `host_reserve`, with `host_reserve` at least C_E (3.3) at its planning rate, or the owner's floor.
- **NODE-1, `exit.md` 5.8.** Name the node policy RD2-6 and W2 rely on: one-parent-one-child package RBF (Bitcoin Core 28 or later), and `-minrelaytxfee` 100 sat/kvB for a transaction sent alone at R = 0.1 sat/vB (default only from Core 29.1) (rev158b N3).
- **CH-1, `channel.md` CN-3.** Mark INTERIM only: under design 2 the channel output is the BIP 86 key of MuSig2(host, member), with no tweak (2.3); the commitments sign under that key. The member's channel engine MUST derive the channel outpoint from its held tree and sign no spend of any other outpoint under that key (the leaf kickoff's output has the same key; decision D2B-18).

### 3.6 `spec/signing-round.md`, `messages.md`

- **SG-1.** The creation tier (section 5) lists: tree transactions, every payout, the distribution transaction. Nonces: one per signer per payout. Partial signatures: in the same message as the tree's.
- **SG-4, `messages.md` 7.2 record 64.** "Even: a member that does not understand it refuses (a Slice 1 or 2 member, which signs no payouts)" becomes "(an INTERIM-only member, which signs no payouts; from Slice 2 every member signs them)" (D2B-14).
- **SG-2, `messages.md` record 44.** "present" means the distribution transaction is in the proposal; in a design-2 proposal its absence is a refusal (reason 9), in an INTERIM one its presence is (today's rule).
- **SG-3.** `round_tier_result` for the creation tier carries the aggregated payout signatures, sent only after every member's commitment 0 is stored (`exit.md` 3.3).

## 4. Pieces, tests and mutants

Each piece is at most about half a day, ends in one draft PR, and is SAFE unless marked. "Tests" are outcome tests: amounts to the satoshi, txids, who can spend.

### 4.1 The pieces

| # | Piece | Lane | Depends on | Tests |
|---|---|---|---|---|
| **S1** | Spec PR: SR-1 to SR-4, SR-9, EX-1, EX-9 (which slice needs design 2; the gate's future) | SAFE (docs) | this note reviewed | spec checks only |
| **S2** | Spec PR: SR-5 to SR-8, EX-2, EX-3, EX-8, SG-1 to SG-4 (the payout rules, the builder's end height) | SAFE (docs) | S1 | spec checks; vectors X10 to X14 named |
| **S3** | Spec PR: TM-1 to TM-4, EX-4 (R, the floor, the worst-case cost) | SAFE (docs) | S1 | spec checks |
| **S4** | Spec PR: JR-1 to JR-6, EX-5 to EX-7, SR-10, WT-1, CH-1, CH-2, NODE-1 | SAFE (docs) | S2 | spec checks |
| **B1** | `tree_import.c`: profile D2 builds with end height 0; a test that no output of any T1 shape (3 to 16) carries a Merkle root except the spare | SAFE | S2 | every output script parsed: BIP 86 or the spare's CSV leaf; same txids as the model (after B2) |
| **B2** | `model.c`: D2 profile (no timeout leaf, nSequence 1); `check_import`'s top-down rebuild (2.4) | SAFE | B1 | after the rebuild, model equals import in every byte and sighash, outpoints included; an import child whose outpoint is not its unpatched parent's txid refused; each fee unchanged; INTERIM trees unchanged (Slice 1.5 vectors still pass) |
| **B3** | `payout.c` part 1: enumerate shared outputs, amounts | SAFE | B2 | T1-4 table of 1.4 to the satoshi; spare with too little stock: no payout; 231 members under one output: refused |
| **B4** | `payout.c` part 2: bytes, sighashes; the distribution transaction through the import, with the branch of SR-7 named | SAFE | B3 | each payout: version 3, lock E, nSequence 1, P2A last, payout scripts in order; distribution amounts equal the import's function; signatures verify on a regtest node (`testmempoolaccept` at tip E) |
| **B5** | Test oracle: #508's factory library (`factory.h`, `factory.c`, `factory_payout.c`) at `6e79b537` in `tests/oracle/`, hashes pinned, built with `cltv_timeout = E` | SAFE | B4 | our tree and payouts equal the oracle's after the top-down rebuild and with scripts normalised, every shape 3 to 16, R = 100, 1,000, 10,000 sat/kvB |
| **B6** | Vectors X10 to X14 in `tools/spec-vectors.py` | SAFE | B4 | the vectors are the test |
| **C1** | `checks.c` `check_path` D2 branch (scripts, D2-13R, nSequence) | SAFE | B2 | refusal per row with its reason; a tree with the INTERIM timeout leaf under a D2 proposal refused (reason 9) |
| **C2** | `checks.c` payouts: rebuild and compare; line 373 flipped; own script; no host output; capacity floor | SAFE | B4, C1 | each refusal; an accepted tree's payouts asserted to the satoshi |
| **C3** | C8 rows: R floor (`min_tree_feerate`), 230, P(R), 546, E bounds (record 24) | SAFE | S3 | boundaries: one sat/kvB below the floor refused, at the floor accepted; E one block outside each bound refused |
| **C4** | The gate on the held set: derive profile 2 at C11 and every start (on #153) | SAFE | C1, C2, #153 | SIM-CH-13, 14, 22; a design-2 factory credited; an INTERIM one never; a held payout corrupted: `gate_failed`, fail closed |
| **G1** | Signing: payout nonces and partial signatures in the creation tier; exposure record lists the payouts | SAFE | B4, S2 | a member signs exactly the payouts it is a signer of; a host asking for one more is refused; C7 record before the first partial |
| **G2** | Release order and the ack: no ack without every payout held, journaled and in the bundle, and commitment 0 stored | SAFE | G1, JR (J1), Slice 2 B-track commitment 0 | a host withholding one payout: no ack, Abandoned at the deadline; a host releasing before commitment 0: refused |
| **J1** | Journal: `payouts_held`, `exit_step` kinds, `ended_how`; bundle entries | SAFE | S4, G1 | replay; compaction never drops `payouts_held` of a live factory; a crash between journal and bundle write: restart finishes the write |
| **W1** | Exit engine, member: the payout procedure (6.4) | SAFE | J1, P4 (#135, #136) | RD2-1 to RD2-5 on regtest (4.3) |
| **W2** | Exit engine, member: mempool conflict package with the gain budget | SAFE | W1 | RD2-6, RD2-7 |
| **W3** | Locked watcher runs W1 from the bundle | SAFE | W1, Slice 2 D1 | RD2-1 with the wallet locked |
| **H1** | Host: design-2 proposal (E placement, P(R) capacities, payouts, distribution) | SAFE | B4, S2 | Gazpacho members accept it; every amount as 1.4 |
| **H2** | Host: H6's forcing scheduler and `force_plan`, `end_loss` | SAFE | H1, channel engine H19 | RD2-4 |
| **F1** | Member's floor on R and `max_exit_cost` in the conditions (Slice 2 plan F1, extended) | SAFE | S3, C3 | as C3; a lobby above `max_exit_cost` not joined |
| **F2** | The worst-case cost on the join screen and in `GET /lobbies/{id}` | FAST | F1 | the T1-4 figures of 3.3 shown exactly |
| **T1** | Regtest program tests RD2-1 to RD2-3 (host gone) | SAFE | W1, H1, G2 | 4.3 |
| **T2** | Regtest program tests RD2-4 to RD2-12 | SAFE | T1, H2, W2 | 4.3 |
| **T3** | Mutants of every changed line (4.4) and the apply check | SAFE | each code piece | 4.4 |

Critical path to Slice 2's first credited payment: S1 → S2 → B1 → B2 → B3 → B4 → C1 → C2 → C4 → G1 → G2 → J1, alongside Slice 2's channel engine (commitment 0). **Rows 151 and 152 bind it** (fix round 1, rev158a M-3): that first payment, and every balance until the tower or the cloud copy acknowledges the member's `payouts_held`, leaf transaction and penalty data, is capped at `UNPROTECTED_MAX` (row 151, owner-approved 2026-12-07); and the tower ships before Slice 2 (row 152, owner: "yes ship the watchtower before slice 2"), so Slice 2's milestone waits for it. The tower's backup blob for JR-1 is a tower-track piece (PR #145), listed here as **TW1** (SAFE; depends on J1 and the tower; test RD2-13). B5, B6, C3, F1 and the spec pieces S3 and S4 run in parallel. W1 to W3 and T1, T2 are needed before Slice 2's signet milestone with balances above the cap (PR #157, 4.4). About 26 pieces, roughly 13 working days for one builder, fewer in parallel [I].

### 4.2 What each regtest scenario proves

Every scenario: separate `gazpacho-test` processes (host and members), regtest with two nodes as two operators (Slice 1.5 harness), T1-4 or T1-16 at R = 0.1 sat/vB unless stated, a chain ledger that accounts every satoshi of the funding.

| # | Scenario | Asserts |
|---|---|---|
| **RD2-1** | **Host gone, nothing published.** Host killed after Live and after one payment (m1 balance b = 30,000). Mine to E | At tip E − 1 the distribution transaction is refused by the node as non-final; at tip E a member's wallet sends it; buried at E + 1 + B − 1: each member's payout script holds exactly 201,142 (the first 201,143) [R, X12], the host 0, fee 26 and anchor 240; m1 received ≥ b. No root kickoff on chain |
| **RD2-2** | **Host gone after publishing the root kickoff only** | Members send the root outputs' tree payouts at E: each member exactly 201,016; the distribution transaction is dead (its input spent) |
| **RD2-3** | **Host gone after publishing m1's path to the leaf kickoff** | m1 publishes its leaf transaction no earlier than E − S_spare + B (pre-signed, accepted one block after its parent), then at E the channel payout (exactly 100,000) and the spare payout (exactly 100,000); no other transaction of m1's spends anything |
| **RD2-4** | **Host forces m1 out on time** (H6 from `host_spare_by`) | Path and host commitment confirmed by E − (B − 1); m1's output on it holds exactly b; at E the channel payout is refused (input spent); the host's spare sweep confirms only after S_spare; `ended_how = forced_by_host` |
| **RD2-5** | **Host forces late** (starts after `host_force_by`) | At E either the commitment (m1 gets b) or the payout (100,000) confirms; m1 never ends below b |
| **RD2-6** | **Host's commitment unconfirmed in the mempool at E** | m1's payout package replaces it within the gain budget (capacity − b) and confirms; with budget 0, the commitment confirms and m1 has b |
| **RD2-7** | **Host publishes its current commitment after E** (race) | m1 ends with b or 100,000, never less than b; `ended_how` records which |
| **RD2-8** | **Host publishes a revoked commitment after E**, wallet locked, watcher on | Penalty confirms; m1 receives the channel output less the penalty fee |
| **RD2-9** | **Host tries to spend any tree or channel output alone** at E − 1, E, E + 1 | The node refuses each (no script path; key path needs the member) |
| **RD2-10** | **Refusals**: a proposal with a payout to the factory key; lock time E − 1; a host output; nSequence 0xFFFFFFFE on a tree transaction; a script path on the leaf kickoff's output; a missing payout; R one below the member's floor | Each refused with its reason; nothing signed; exposure set unchanged |
| **RD2-11** | **Kill each member program at every payout step** (sent, confirmed, buried) | On restart it resumes from the journal; every payout buried; amounts as RD2-1 to RD2-3 |
| **RD2-12** | **Restore from the 24 words after E** | The gap scan of `exit.md` 3.4 finds every payout output; the balance shown equals the sum of RD2-1's amounts for that member |
| **RD2-13** | **Device lost before E, host gone after D2-5** (rev158a M-2): restore from the 24 words and the tower's (or cloud) backup blob before E | The restored wallet holds m1's leaf transaction and payouts from the blob; at E it sends the channel and spare payouts; m1's payout script receives exactly 100,000 + 100,000; with the blob withheld, the wallet credited nothing above `UNPROTECTED_MAX` (row 151) |

RD2-1 to RD2-3 are the proof the brief asks for: with the host gone, each member is paid **exactly** the rebuilt amount at E, and that amount is at least what it is owed.

### 4.3 What is not tested here

Pinning at E (EXIT-FEES F1 to F8, already planned there), mass payouts at 128 and 256 members (the existing R6 harness, once W1 exists), and laddering's rotation into a new design-2 factory (LADDERING-DESIGN).

### 4.4 Mutants to run (changed lines only)

Each must be killed by a test above; `tools/mutate-tree.py` (and `mutate-exit.py` for W1 to W3) lists them, and the apply check confirms each still applies.

1. `model.c` D2 nSequence 1 → 0xFFFFFFFE (killed by B2's byte comparison and RD2-10).
2. `model.c` D2 CLTV 0 → E (C1, B1).
3. `tree_import.c` D2 end height 0 → E (B1).
4. `check_import` rebuild: offset 42 → 41; outpoint not rewritten to the rebuilt parent's txid; outpoints excluded from the comparison; the import's link check (unpatched parent's txid) skipped; sighashes not compared (B2).
5. `checks.c:373` flip: `has_distribution` refusal kept under D2 (C2), or dropped under INTERIM (existing test).
6. Payout lock time `E` → `E − 1` accepted (C2, RD2-10).
7. Host output allowed in a payout (C2).
8. Capacity floor `>=` → `>` and → no check (C2 boundary, 1.4's channel payout exactly 100,000).
9. Payout amount remainder to the first member instead of the fee (B3, B5).
10. Spare payout dust bound 546 → 545 and `<` → `<=` (B3).
11. 230 → 231 (B3).
12. P(R) `⌈⌉` → `⌊⌋` (C3).
13. R floor `<` → `<=`; floor check removed (C3).
14. D2-13R: leaf kickoff output with a script path accepted (C1).
15. Own payout script not compared (C2, RD2-10).
16. Ack sent before the payouts are journaled or in the bundle (G2).
17. W1: root kickoff published while the funding output is unspent (RD2-1).
18. W1: no rebroadcast after a refusal (RD2-1 at E − 1 then E).
19. W2: package budget on the whole amount instead of the gain (RD2-6).
20. H2: forcing starts at `host_force_by` instead of `host_spare_by` (RD2-4's spare assertion).
21. W1: spare payout not sent once the leaf transaction is confirmed (RD2-3).
22. W1: leaf transaction published before E − S_spare + B in a host-gone D2-5 (RD2-3).
23. Payout script not P2TR accepted (RD2-10).
24. J1: `payouts_held` or the leaf transaction left out of the tower or cloud blob; balance credited above `UNPROTECTED_MAX` before its acknowledgement (RD2-13).
25. Distribution output below the member's payout capacity accepted (C2).

## 5. Classification, decisions and questions for the owner

### 5.1 Every point, classified

MATCH: we do what the designer says. DEVIATION: we do otherwise (deliberately, with the decision, or by accident). GAP: the designer describes something we have no plan for. CONFLICT: one of our decisions contradicts the designer. Points 32 to 35 are conflicts among our own documents and decisions, counted apart.

| # | Designer's point (route, line) | Ours | Class | Code |
|---|---|---|---|---|
| 1 | Members paid at the timeout, host nothing (1143/26:11; 1242/1:332) | `exit.md` 3.1; C8 | MATCH | now (B, C pieces) |
| 2 | A payout at each tree output (1242/1:351) | none on the leaf kickoff's output (D2-13R) | DEVIATION, deliberate (owner Q1; supported by 1242/1:692) | now (C1) |
| 3 | Amount: total channel capacity (1242/1:383) | capacity = channel output − P(R), every payout ≥ it (C8) | MATCH | now (C2) |
| 4 | Host stock "split evenly among all clients" (1143/26:14); the designer's own diagram pays only the members under each output (1242/1:351-380) | split within the subtree under the spent output (#508; C8) | MATCH with the diagram (rev158b L4); D2B-6 | none |
| 5 | Signed with the tree (1242/1:384) | one creation tier (C6) | MATCH | now (G1) |
| 6 | Channel payout; host must publish its latest commitment (1242/1:441-442) | H19 co-signed host commitment; channel payout | MATCH | now (channel engine, G2) |
| 7 | Payouts on pseudo-Spilman extensions (1242/1:802) | no extensions in the first milestone | GAP (1.0's receiving-room phase, with sales) | later in 1.0 (receiving-room phase) |
| 8 | No `L & CLTV` (1242/1:331) | C5, C8; but today's code builds it (`model.c:130`, `tree_import.c:117`) | MATCH (spec); code must change | now (B1, B2) |
| 9 | Host must initiate the exit and pay (1143/26:18; 1242/1:393), resting on clients imposing a reserve on the LSP so it "always has something to lose" (1242/1:386) | H6, H7, H20; but b may reach the full capacity (CH-14), so the host can stand to lose nothing at E for a member and leave the fees above R to it (D2-5) | GAP (rev158b M2; D2B-21) | spec now (CH-2), code with the channel engine |
| 10 | Timelock = active + dying + DW delay; close "early" (1143/21:7-9) | E placed `host_spare_by` after the wind-down (2b, 2c); #508 uses exit + 6 | MATCH with the designer; DEVIATION from #508, deliberate (2b, 2c) | now (H1) |
| 11 | Clients bump their payout (1143/26:16) | P2A + own-output child (`exit.md` 5.3, 6.4) | MATCH | now (W1) |
| 12 | Kickoff fee "reasonable for most times" (1242/1:701) | R, a lobby term, member floor (row 193) | MATCH | now (C3, F1) |
| 13 | Cooperative exit by signature to the host (1242/1:396-398) | friendly close (E-1) excluded from Slice 1; no message for it (path audit gap 8) | GAP: the host's economics need it, a member's safety does not | later (before laddering; D2B-11) |
| 14 | Cooperative exit by key handover (1242/1:399) | none in the first milestone | DEVIATION, deliberate (Q4) | none |
| 15 | Coverage: no fractional reserve (1242/2:217, 227) | 2a; CH-14 cap; K = 1 | MATCH | now (channel engine CH-14) |
| 16 | Laddering, dying period (1242/1:868-905) | planned, pulled forward (row 137, tentative) | GAP for this note; planned elsewhere | later (laddering track) |
| 17 | Laddering recovers "via the timeout branch" (1242/1:868) | no timeout branch | MATCH with 1242/1:615; the designer's leftover (D2B-17) | none |
| 18 | Decker-Wattenhofer layers, wide leaves | advanceless, one member per leaf | DEVIATION, deliberate (decisions 9, 5) | none |
| 19 | nSequence: DW states count down; kickoffs silent | 1 on every tree transaction and payout | DEVIATION from upstream, deliberate (decision 3); designer silent for fixed kickoffs | now (B2) |
| 20 | Payout "to the clients" (key unspecified); #508 pays the factory key | member's payout script | DEVIATION from upstream, deliberate (`exit.md` 3.4) | now (B4) |
| 21 | Burn transaction on the stock (1143/16:259-266) | not used | DEVIATION, deliberate (no sales or advances in 1.0.0); kbsources, 2026-12-17, description only: his own full write-up (1242/1, 2024-11-04) has no burn and splits the stock among clients at E instead (1242/1:615, :799-826), as our spare payout does | none |
| 22 | `L & CLTV` "a little later than the formal end" (1143/16:289) | superseded by the inversion; E after the wind-down | MATCH in intent | none |
| 23 | One date for the whole tree (#508; implied by 1242/1:382 "The `TO`") | `exit.md` 4.1 | MATCH | now |
| 24 | One TRUC payout per output (230 members) | C8 member-count row | MATCH | now (B3) |
| 25 | The payee bumps; whoever wants the coins out pays (1143/26:16) | row 193; but the tower does not hold payouts | MATCH; GAP for an absent member (D2B-12) | later (tower) |
| 26 | — (records of outcomes) | journal cannot record design-2 outcomes (path audit gap 7) | GAP | now (J1) |
| 27 | — (a host that loses its data) | no rule (path audit gap 6) | GAP | spec now (SR-10); code later |
| 28 | Coverage by the inversion only for balance ≤ capacity (1242/2) | zero-balance gate and CH-14 | MATCH | now (C4) |
| 29 | The member's fee floor and worst-case cost (row 193, owner) | C8 has a ceiling only | GAP | now (C3, F1, F2) |
| 30 | Revoked states stay a risk (Poon-Dryja, 1242/1:442) | watch interval (`exit.md` 4.4), tower | MATCH; CRITICAL (row 106) | Slice 2 (tower, D1) |
| 31 | Client commitments at several fee rates (1143/21:27) | one rate per transaction (owner decision 3) | **CONFLICT** (D2B-9) | none now |
| 32 | — | `safety-rule.md` 12 value 1 and H6 ("from Slice 3") and `messages.md` 7.2 record 64 ("a Slice 1 or 2 member, which signs no payouts") against `exit.md` 1.2 (Slice 2) | **CONFLICT, internal** (D2B-14) | spec now (S1) |
| 33 | — | owner decision 5 (fix #508 upstream, re-import) against this note's recommendation (c) | **CONFLICT, internal** (D2B-1; owner question Q1) | — |
| 34 | — | penalty ladders (`exit.md` CH-17) against owner decision 3 (row 209) | **CONFLICT, internal**, existing, the owner's call | Slice 2 |
| 35 | — | spec/ kept as the frozen proto specs against this job's request to edit spec/ | **CONFLICT, internal** (D2B-19) | — |

**Counts** (after fix round 1: point 4 MATCH, point 9 GAP). Points against the designer and upstream (1 to 31): **MATCH 17** (1, 3, 4, 5, 6, 8, 10, 11, 12, 15, 17, 22, 23, 24, 25, 28, 30), **DEVIATION 6** (2, 14, 18, 19, 20, 21), **GAP 7** (7, 9, 13, 16, 26, 27, 29), **CONFLICT 1** (31). Point 10 is counted once, as MATCH with the designer; its departure from #508 is decision D2B-7. Point 25's absent-member part is decision D2B-12. Internal conflicts among our own documents and decisions: **4** (32 to 35).

[MILESTONE-ONLY] MT-49, One member per leaf (K = 1). Here: 5.1's rows 7, 14, 18 and 21 (no extensions, no handover, advanceless and K = 1, no burn), deliberate for the first milestone only. Real 1.0: shared leaves (K > 1) with sales; K = 1 leaves keep only a minimum spare. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/04-rotation-laddering.md` 10.

### 5.2 Decisions, tagged

Each in the form `[KIND] title — designer or docs position (route, quote) — our position (spec or code) — options — recommendation and reasoning — revisit`, with when code must change.

- **D2B-1** `[OPTIONS] Import or build design 2 — designer: "How this looks is left as an exercise to the reader." (1242/1:616); upstream #508 open, unreviewed, unchanged 23 days — ours: owner decision 5 (fix #508 upstream, re-import pinned); register row 205's note: build or import it ourselves — options: (a) import #508 as is; (b) import with fixes landed upstream first; (c) build on the current pin with end height 0, our own payout builder, #508's payout file as a test oracle — recommend (c): the only option that meets owner decision 3 and exit.md 3.4 now, keeps two builds of every signed byte and edits no vendored file; (a) is refused by our own checks, (b) waits on others — revisit when upstream merges a design 2 that builds our bytes (then re-import and compare by X10 to X14). Code: now (B1 to B6). Conflicts with accepted decision 5: owner question Q1.`
- **D2B-2** `[CRITICAL] The design-2 tree is built with the builder's end height 0 — designer: no L & CLTV in implementations (1242/1:615) — ours: today tree_import.c:117 passes E, model.c:160-161 places timeouts — options: (a) end height 0 for D2 trees; (b) wait for a builder without timeouts — recommend (a), with the gate checking the bytes (SR-8): if a later import gave 0 another meaning, every member still refuses any script path on a shared output, so a wrong build fails closed, never credits — revisit at every re-import. Code: now (B1, B2, C1).`
- **D2B-3** `[DEVIATION] nSequence 1 on tree transactions and payouts — upstream 0xFFFFFFFE/0xFFFFFFFF (import factory.c:217-230), #508 unchanged; designer silent for fixed kickoffs — ours: owner decision 3, C8 — options: keep upstream's value and the free-pin cap, or 1 — recommend 1 (decided; regtest 1,104 trials, register row 3) — revisit if a relay policy change makes the free pin impossible. Code: now (B2).`
- **D2B-4** `[DEVIATION] Payouts pay the member's payout script, not its factory key — designer: "sends the funds to the clients" (1143/26:11), key unspecified; #508 pays the factory key — ours: exit.md 3.4 — options: factory key (a restore cannot find it, R3), payout script — recommend the payout script (decided) — revisit never. Code: now (B4, C2).`
- **D2B-5** `[UNCLEAR] Which distribution formula — 1143/26:14 "split evenly among all clients"; the import's balanced function (capacity + leaf stock share + equal rest, remainder to the first member); #508's tree payouts (capacity + equal rest, remainder to the fee) — ours: C8 cites the import's function for the distribution and #508's rule for tree payouts — options: one formula for both; keep two — recommend keep two as C8 says, each rebuilt byte for byte and fixed by vectors X12 to X14: both pay at least the capacity, and changing the import's distribution rule would need a vendored change — revisit if the vectors show a member below the other formula by more than rounding.`
- **D2B-6** `[UNCLEAR] Where the host's stock goes — designer: "split evenly among all clients" (1143/26:14), but his diagram (1242/1:351-380) has the payout under A&B&L pay only A and B — ours: each payout pays the members under the output it spends (#508, C8); the distribution gives each member its own leaf's stock share when member capacities are set (factory.c:5461-5471), else an equal split — options: follow the diagram; a global split (impossible within one transaction per output) — recommend the diagram, which our rule matches (rev158b L4) — revisit never. Code: none.`
- **D2B-7** `[DEVIATION from upstream] E placement and forcing start — designer: timelock includes "maximum Decker-Wattenhofer delay" (1143/21:9) and the host closes "early" (1143/21:7); #508: exit + 6 — ours: 2b, 2c (terms.md 4.5, H6) — options: #508's margin, ours — recommend ours (decided): the spare's relative delay plays the DW delay's role, and #508's margin lets forced members collect the spare at E — revisit at the owner's final answers on 2b and 2c. Code: now (H1, H2).`
- **D2B-8** `[OPTIONS] The member's floor on R and the worst-case cost — owner (row 193): R a lobby term, default 0.1 sat/vB, a member may require a floor, show the worst-case exit cost before joining; designer: a kickoff fee "reasonable for most times" (1242/1:701) — ours: C8 has a ceiling only — options: floor and cost as conditions; floor only; nothing — recommend floor and cost (TM-1 to TM-4) — revisit after the signet runs measure real costs. Code: now (C3, F1, F2).`
- **D2B-9** `[CONFLICT] Client commitments at several fee rates — designer: "use multiple versions with various feerates" (1143/21:27) for the client side — ours: owner decision 3, no multiple pre-signed fee rates; channel.md: one rate, host-funded anchors — options: follow the designer for the member's commitment only; keep one rate — recommend keep one rate (owner decision 3), since the member's commitment is the member's own choice to publish and the host pays every anchor; record the conflict — revisit with row 209 (penalty ladders), the owner's call. Code: none now.`
- **D2B-10** `[OPTIONS] Who publishes payouts after E — designer: clients can bump their payout (1143/26:16); owner (row 193): whoever has an economic interest pays via P2A — ours: exit.md 6.4 (the member's wallet or watcher), the host MAY (it gains nothing) — options: members only; anyone holding them; also the tower — recommend anyone holding them may publish, the payee pays above R; no party is bound, and none needs to be: an unspent output keeps its payout valid — revisit with D2B-12. Code: now (W1).`
- **D2B-11** `[GAP] Cooperative exit by signature (friendly close) — designer: the client signs outputs over to the LSP (1242/1:396-398) — ours: E-1 excluded from Slice 1; no message (path audit gap 8) — options: specify it now; with laddering — recommend with laddering (the rotation close is the same round, purpose 4 and 5): without it the host must force every member or let them be paid at E, which costs the host and never a member; on signet the payouts go to our own test wallets and are recovered and logged in FUNDS.md — revisit if Slice 2's signet runs need the host's coins back sooner. Code: later (laddering track).`
- **D2B-12** `[OPTIONS] Payouts on the tower — designer silent; owner: towers trigger on chain or mempool conditions with pre-signed transactions only — ours: watchtower.md 12, not in 1.0.0 — options: (a) leave to the member's watcher; (b) the tower holds each payout with a pre-built keyless anchor-only child, trigger tip ≥ E and output unspent — recommend (b) (WT-1): no trust added, every output pays the payout script; it covers a member whose device is gone — revisit if blob counts strain the tower's quotas. Code: later (tower track).`
- **D2B-13** `[CRITICAL] The watch interval does not end at E — designer: standard Poon-Dryja ensures the latest commitment (1242/1:442) — ours: exit.md 4.4, every revoked host commitment stays valid until the channel output is spent — options: none within design 2; the tower — recommend as the owner decided: the tower ships before Slice 2 (row 152), and until a tower or cloud copy acknowledges, no balance above UNPROTECTED_MAX (row 151); also row 106 — revisit never. Code: Slice 2 (tower, D1).`
- **D2B-14** `[CONFLICT, internal] Which slice needs design 2 — exit.md 1.2: Slice 2; safety-rule.md 12 value 1 and H6: "from Slice 3"; messages.md 7.2 record 64: "a Slice 1 or 2 member, which signs no payouts" — options: Slice 2; Slice 3 — recommend Slice 2 (owner decision 1, S2-D2): a payment is a balance — revisit never. Spec now (S1).`
- **D2B-15** `[OPTIONS] Retiring the zero-balance gate for design-2 factories — owner decision 1 — ours: safety-rule.md 12 — options: (a) delete the gate once design 2 exists; (b) keep it as the design-2 re-check, delete only its INTERIM branch later — recommend (b): the gate is what makes a builder change, a damaged record or a restore fail closed; only the INTERIM rules (4.5, H15's INTERIM gate, H17, Slice 1 values 1 and 2, CN-3) retire, once no supported build holds an INTERIM factory — revisit when Slice 1.5's INTERIM recovery is no longer run. Spec now (S1).`
- **D2B-16** `[OPTIONS] A host that loses its data or restores — designer silent — ours: none (path audit gap 6) — options: a rule now; later — recommend SR-10 now as a host rule (members never depend on it) — revisit with the host's backup design. Code: later (host).`
- **D2B-17** `[UNCLEAR] "recover ... via the timeout branch" in the laddering section (1242/1:868) — the same post says to use the inversion in implementations (1242/1:615) — ours: no timeout branch — recommend read 868 as design 1's leftover; the host recovers by a close every member signs, by forcing, or not at all — revisit if the designer clarifies.`
- **D2B-18** `[UNCLEAR] One key on two outputs — the leaf kickoff's output into the leaf transaction and the channel output are both the BIP 86 key of MuSig2(host, member) (2.3) — designer silent — options: accept, with the member's channel engine deriving the channel outpoint from its held tree and signing no spend of any other outpoint under that key; give the channel output a different key at no cost: BIP 327 KeyAgg depends on key order, and factory_set_leaf_channel_spk accepts MuSig2(member, host) (rev158b N4); the price is a builder setting the model must mirror — recommend accept with the rule (CH-1): signatures commit to the outpoint, so the risk is only a member signing what it did not build, which C1 already forbids — revisit at the channel engine's review.`
- **D2B-19** `[UNCLEAR] Editing spec/ while it is frozen as the proto specs — owner, 2026-12-07: keep the current spec as proto specs and build new ones — ours: spec/ still governs today's code — options: edit spec/; write the edits only into the new set — recommend edit spec/ (it governs the code this note changes) and carry each edit into the new set — revisit at the owner's review.`
- **D2B-20** `[UNCLEAR] Shared payouts' fee at E comes from the members' windfall — row 144 (host pays) against exit.md 5.9 (c) — as EXIT-FEES 10 — recommend accept (members still get at least their capacity) — revisit at the owner's reading of row 144.`
- **D2B-21** (answered 2026-12-13 by OD-16 (b): no reserve by default; the member's opt-in at C_leaf, 2,337 sat at 10 sat/vB at any member count; `spec/terms.md` 4.2a, `SPARE-LIQUIDITY.md` 6) `[GAP] The host's reserve in the member's channel — designer: the host has "always something to lose" only "Assuming ... the clients do impose a minimum reserve on the LSP" (1242/1:386) — ours: CH-14 lets b reach the capacity; with the spare recoverable by its CSV leaf, a host can lose nothing at E for a member and leave the fees above R to it (D2-5, a consequence of owner Q1) — options: (a) a member-imposed host reserve, b ≤ capacity − host_reserve with host_reserve ≥ C_E at the member's planning rate (or an owner floor); (b) accept D2-5's fee shift — recommend (a) as spec edit CH-2, owner question Q6: it restores the designer's incentive at a cost of host_reserve of the member's receiving room; the member's principal is safe either way — revisit at the owner's answer. Code: with the channel engine (CH-14).`

### 5.3 Questions for the owner

1. **Import or build (D2B-1)?** (a) import #508 as is, (b) wait for #508 fixed upstream (your decision 5), (c) build on the current pin with our own payout builder. **Recommend (c).** It starts now, meets decisions 3 and 2b, and keeps two independent builds of everything a member signs.
2. **R and the member's floor (D2B-8).** R default 0.1 sat/vB (your rule); a member's floor default also 0.1 (no stricter); the join screen shows the worst-case cost at 10 sat/vB. **Recommend** these defaults, with a member's own `max_exit_cost` off by default.
3. **Payouts on the tower in the first milestone (D2B-12)?** (a) no; (b) yes. **Recommend (b).**
4. **The friendly close (D2B-11):** with laddering, or before Slice 2's signet milestone? **Recommend with laddering**; Slice 2's signet factories end by payouts at E to our own test wallets, every coin recovered and logged.
5. **Signet coin movement.** A design-2 factory that ends by payouts sends the host's funding to the members' payout scripts (in T1-4 about 201,000 sat each). On signet all of those wallets are ours. **Recommend** treating this as a recovery under the standing approval, each payout and its sweep logged in FUNDS.md.
6. **The host's reserve (D2B-21).** *Answered 2026-12-13 (OD-16 (b)): (b) by default, (a) as the member's opt-in; `SPARE-LIQUIDITY.md` 6.* (a) members require a host reserve ≥ the worst-case cost C_E; (b) accept that a host can leave the fees above R to the member. **Recommend (a)**: it is the designer's own assumption (1242/1:386) and costs the member only a little receiving room.

## 6. Adversarial self-review

Reviewed against the four designer posts and every owner decision of December 2026, as an adversary looking for a member loss, a trust in the host, or a contradiction. What it found and what changed:

1. **"The pin at E = 0 builds design 2" could be wrong for the channel output.** Checked: the channel output copies the leaf transaction's spending script (`factory.c:1631-1632`, the branch with no caller's script), which is BIP 86 at E = 0 (`:266`). Held. The remaining risk, a later import, is D2B-2 with the byte check (SR-8).
2. **Same key on two outputs** (found in review): added D2B-18 and CH-1.
3. **A payout with nSequence 1 needs its parent confirmed one block earlier.** At E a member whose path is fully published sends the channel payout after the leaf transaction has confirmed; one block is never binding there. For the distribution transaction the input is the funding, long confirmed, and C8 keeps 0xFFFFFFFE. Held.
4. **Does the member ever get less than owed when the host is gone?** Walked every path of 1.5: the least is the channel payout, exactly `channel_sat` = capacity ≥ b. Held, provided CH-14 caps b (owner decision 2a); that cap is in the channel engine, so C4's gate depends on it. Added to C4's tests.
5. **Can the host make the member pay at E?** Only by publishing the path down to the leaf kickoff and leaving (D2-5): the member then pays for two transactions above R. Bounded by C_E (3.3) and shown before joining. The member may also wait for calm fees: nothing the member is owed expires; the spare (windfall) can be swept by the host S_spare blocks after the leaf transaction confirms, and the watch interval for revoked states still applies (corrected in fix round 1, rev158b L2). D2B-21 proposes the designer's host reserve so that the host, not the member, bears this cost.
6. **Owner decision 3 (no multiple pre-signed rates).** Nothing here adds a ladder. The designer's own multi-rate idea is recorded as a conflict (D2B-9), not adopted.
7. **Owner decision Q1 (no kickoff payout).** Kept; RD2-3 tests the path that depends on it (the member publishes the leaf transaction itself).
8. **Owner decision Q4 (no key handover).** Kept; assisted exit by signature only (D2B-11).
9. **Owner decision 2c (forcing from `host_spare_by`).** Mutant 20 and RD2-4 pin it.
10. **The first draft counted point 10 twice** (MATCH and DEVIATION). Corrected in 5.1: counted once as MATCH with the designer; its departure from #508 is D2B-7.
11. **The first draft said "the tower publishes payouts"** as if decided. Corrected: it is a proposal (WT-1, D2B-12, question 3).
12. **Trust check (owner, 2026-12-07: "every user is verifying everything").** Every new check is the member's own, on bytes it built; the oracle and the vectors are tests, not trust. The host-side pieces (H1, H2, SR-10) are marked as host duties a member does not rely on.

## 7. What this note did not check

- **Nothing was built or run.** The amounts of 1.4 and 3.3 are computed by hand [R] and must be fixed by vectors X10 to X14 before any code relies on them. The import's distribution remainder rule is read from its header comment, not traced in code.
- **#508's daemon, wire, persistence and tool changes** were not read; only its body and the library files. We do not import them.
- **#508's byte equality with the pin at E = 0** (2.3) is inferred from both codes' text, not compared; piece B5 compares.
- **1143/1** was searched, not read whole; **1242/1** was read in the sections listed in 0.
- **The channel engine's commitment sizes** (for C_leave) are `channel.md`'s and not yet fixed.
