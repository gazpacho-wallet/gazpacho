# 03 Transactions: every format, script, sighash, fee and anchor, with test vectors

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 1 (part T3), 2026-12-08, `specs v0.2`. Status: **proposed, for review; not in force.** Hand-kept: this file collects the "Transactions" section (template §4) of the layers L1 (tree), L2 (leaf), L3 (channel) and L5 (end of life), not yet written, with **X4** (vectors) and **X5** (fees), both to be generated (`README.md` 1). When the layer files are written, each transaction moves to its layer's §4 under the same ID. The paths that use these transactions, and their accounting: `02-paths.md`.

**Sources, pinned** as `02-paths.md`: `spec/` at `origin/main` `927dde6`; open PRs #167 (`6feb7cd`), #175 (`43fec22`), #176 (`b68febd`) as evidence only; the designer's posts as T2's copies of 2026-12-08; superscalar.win's copy of 2026-12-06 as evidence only. Code citations are `origin/main` unless a PR is named.

## Contents

1. [Summary](#1-summary)
2. [Designer's position](#2-designers-position)
3. [States](#3-states)
4. [Transactions](#4-transactions)
5. [Requirements, by actor](#5-requirements-by-actor)
6. [Rationale](#6-rationale)
7. [Paths](#7-paths)
8. [Enforced versus assumed](#8-enforced-versus-assumed)
9. [Attacks](#9-attacks)
10. [Tests and vectors](#10-tests-and-vectors)
11. [Open items and decisions](#11-open-items-and-decisions)

## 1. Summary

A 1.0.0 design-2 factory is a tree of version-3 (TRUC) transactions, each spending one key-path P2TR output of a MuSig2 key, lock time 0, nSequence 1, paying the exit-fee rate R for its own size from the host's funding and carrying a 240-sat P2A anchor last. Beside it, signed in the same round, a payout with lock time E sits on every shared output except the leaf kickoff's output into the leaf transaction, paying only members, to their own payout scripts. Inside each leaf, a Poon-Dryja channel of Lightning's simple-taproot form, profiled: both commitments version 3, the host's nSequence 1 and P2A, the member's nSequence 0xFFFFFFFE with a 330-sat anchor only it can spend, HTLC transactions signed `SIGHASH_ALL` with fixed txids, and penalties with no anchor. Section 4 gives each transaction field by field, with its fee, its anchor, its T1 size and its vector.

## 2. Designer's position

| # | The designer (route, line, quote) or the docs (evidence) | Ours | Class | Decision |
|---|---|---|---|---|
| TX-D1 | Timeouts as "an alternate `nLockTime`d transaction" at "each output" (1242/1 line 331) | TX-5 to TX-8 on every shared output | MATCH | — |
| TX-D2 | Kickoff outputs "do not need the timeout branch" (1242/1 line 692) | no payout on the leaf kickoff's output; every kickoff output is BIP 86 | DEVIATION from line 351's "at each transaction output", deliberate (owner Q1, 2026-12-03); MATCH with line 692 | row 2d (owner, withdrawn by Q1) |
| TX-D3 | "the outputs of kickoff transactions do not need the timeout branch `L & CLTV`" and line 615: no LSP-unilateral `L` outputs | no script path on any shared output except the spare's CSV leaf (TX-4) | MATCH | row 212 (D2B-2, proposed) |
| TX-D4 | The kickoff "0-fee with a P2A output" (1242/1 line 268); "a fee for the kickoff transaction that is reasonable for most times" (line 701) | every tree transaction and payout pays R for its own size **and** carries a 240-sat P2A | MATCH with line 701; DEVIATION from line 268, deliberate (row 193, owner) | — |
| TX-D5 | Decker-Wattenhofer states with decrementing nSequence (1242/1 line 98) | advanceless tree, nSequence 1 everywhere a pre-signed transaction spends a tree output | DEVIATION, deliberate (owner decisions 3 and 9) | rows 116, 213 |
| TX-D6 | "With 0-fee commitment transactions" (1242/1 line 989) | commitments pay `commit_feerate` ≥ R from the host's side (CN-15, CN-16) | DEVIATION, proposed ("owner to confirm", `channel.md` CN-D5) | CN-D5 |
| TX-D7 | Client commitment at "multiple versions with various feerates" (1143/21 line 27) | one rate per transaction | CONFLICT (counted in `02-paths.md` PA-D14, not again) | rows 209, 218; OPEN |
| TX-D8 | HTLC transactions at "the same feerate as the commitment transactions" (1143/21 line 21) | zero-fee HTLC transactions with a 330-sat anchor keyed to the broadcaster, host-funded (CH-25) | DEVIATION, tentative (row 10, option C) | `channel.md` D8 |
| TX-D9 | The payout "sends the funds to the clients" (1143/26 line 11), the key unspecified | each member's payout script, `51 20 <32-byte key>` from its own BIP 86 receive chain (`exit.md` 3.4) | MATCH (the designer is silent on the key; #508's factory key departs) | row 214 (D2B-4, proposed) |
| TX-D10 | Penalties: Poon-Dryja (1242/1 line 442) | no anchor on a penalty; fee from the swept value; one rung until Q1/Q2 | MATCH; the rung count OPEN | P2 (tentative), rows 209, 218 |
| TX-W1 | superscalar.win: "Distribution tx 2 0xFFFFFFFE nLockTime (inverted)" (`#deep-dives/transaction-structure`, copy line 2674) | distribution version 3, nSequence 0xFFFFFFFE, lock time E | DEVIATION from the docs on the version, deliberate (TRUC, `exit.md` 5.5 and 5.9, on which owner decision 3's nSequence 1 rests); MATCH on nSequence | — |
| TX-W2 | superscalar.win: P2A on "channel commitment/penalty transactions" (`#deep-dives/transaction-structure`, copy line 2679) | no anchor on a penalty | CONFLICT with the docs, deliberate (P2, tentative) | row 133 |
| TX-W3 | superscalar.win, two pages: tree nodes "do not carry a P2A output" (`#how-it-works/force-close`, copy line 2443) against "P2A anchors appear on the tree node transactions" (`#deep-dives/transaction-structure`, line 2679) | P2A on every tree transaction | UNCLEAR in the docs; ours follows the second (P2) | T3-10 |
| TX-W4 | superscalar.win: "allows P2A anchors to carry 0 sats via the ephemeral dust exemption" (line 2681) | 240-sat anchors; term 32's floor of 100 sat/kvB rules out a zero-fee tree without a new term version | DEVIATION from the docs, deliberate (`exit.md` 5.9, L6) | — |

Counts (13 points, TX-D7 not counted again): MATCH 4 (TX-D1, D3, D9, D10), DEVIATION 7 (TX-D2, D4, D5, D6, D8, W1, W4), CONFLICT 1 (TX-W2), UNCLEAR 1 (TX-W3). Totals of the part in 11.1.

## 3. States

The transactions below move the shared objects between the states of `state-machines.md` 3: TX-2 FS1 → FS2; TX-3 → LS1; TX-4 → LS2 (and LS3 for the spare); TX-5 to TX-8 → FS3's end; TX-10, TX-11 → CS9; a revoked TX-10 → CS10; TX-13 → CS11. No new state.

## 4. Transactions

### 4.1 Common to every transaction

- **Sizes.** A transaction with one key-path input (a 64-byte signature), k P2TR outputs and a P2A last is **81 + 43·k** vbytes (`terms.md` 4.2: 64 + 43·k non-witness bytes, 68 witness bytes). Each P2TR output is 43 bytes (8 value, 1 length, 34 script); the P2A output 13 (`51 02 4e 73`, value 240).
- **The fee rule.** fee = ⌈rate × vsize / 1000⌉, rate in sat/kvB, for the transaction's own signed size (`terms.md` 4.2; `exit.md` 5.9). "R" below is term 32, `tree_feerate` (default 100, at least the member's floor `max(100, min_tree_feerate)`, row 193).
- **Keys.** "MuSig2(S)" is the BIP 327 aggregate of the signer set S, the host's key first, then the members' factory keys in tree order, tweaked as BIP 86 (no script tree) unless a script tree is named (`core/tree/model.c:112-142`; DESIGN-2-BUILD 1.2).
- **Sighash.** Every MuSig2 key-path signature is `SIGHASH_DEFAULT` (64 bytes). The only other types: HTLC transactions `SIGHASH_ALL` (0x01, 65 bytes, CN-12); no signature on an anchor-only child of a P2A.
- **Anchors.** P2A (keyless, 240 sat) on every tree transaction, payout and host commitment; a P2TR anchor of 330 sat keyed to the member on the member's commitment (CH-2) and keyed to the broadcaster on HTLC transactions (CH-25); **none** on a penalty (P2).

### 4.2 The table

T1 sizes and fees are at R = 100 sat/kvB (0.1 sat/vB). "Vector" names an existing vector of `tools/spec-vectors.py` (reused), AC1 to AC5 (added by this part, amounts and sizes), or one still owed.

| ID | Transaction (layer) | Version · lock time · input nSequence | Input(s) | Outputs, in order | Signers · sighash | Valid from | Fee: source and rate · anchor | T1 size, fee | Vector |
|---|---|---|---|---|---|---|---|---|---|
| **TX-1** | Funding (L1) | 2 · the host's · the host's (H16) | the host's coins | 0: the funding, P2TR key path of MuSig2(everyone); then the host's change | host alone (its wallet) | broadcast last (H1), after every `round_ack` | the host's wallet; never replaced except by the spend-back (H16, C-5) | — | T8 (INTERIM funding txid, test values) |
| **TX-2** | Fixed kickoff, root and interior (L1) | 3 · 0 · **1** | the funding output, or the parent kickoff's output | one P2TR per child subtree, key path of MuSig2(that subtree's signers); P2A | the subtree's signers and the host · DEFAULT | one block after its parent confirms | R from the funding · P2A 240 | k outputs: 81 + 43k; T1: 167 vB 17 sat (2 outputs), 253 vB 26 sat (4) | X2 (sizes); T8 (INTERIM txids); X10 owed (design-2 txids) |
| **TX-3** | Leaf kickoff (L2) | 3 · 0 · **1** | the parent's output | 0: P2TR key path of MuSig2(host, member), **no script path**; P2A | host, member · DEFAULT | one block after its parent | R · P2A 240 | 124 vB, 13 sat | X2; X10 owed |
| **TX-4** | Leaf transaction (L2) | 3 · 0 · **1** | TX-3's output 0 | 0: the **channel**, P2TR key path of MuSig2(host, member), the same key as its input (D2B-18); 1: the **spare liquidity**, the same aggregate tweaked by the one-leaf tree `<S_spare> OP_CHECKSEQUENCEVERIFY OP_DROP <host x-only> OP_CHECKSIG` (39 bytes at S_spare = 144: `02 90 00 b2 75 20 <32> ac`, `core/tree/model.c:56-75`); P2A | host, member · DEFAULT | one block after TX-3 | R · P2A 240 | 167 vB, 17 sat | X2; AC1 (amounts: 100,253 and 100,253 in T1-4); X10 owed |
| **TX-5** | Distribution transaction (L5) | 3 · **E** · **0xFFFFFFFE** | the funding output | one P2TR per member to its **payout script**, in member order; **no host output**; P2A last | everyone · DEFAULT | block E + 1 | from the funding's surplus (the members' windfall at E, row 228, proposed) at R · P2A 240 | 81 + 43m: T1-4 253 vB 26 sat; T1-16 769 vB 77 sat | AC2 (amounts); X12 owed (bytes) |
| **TX-6** | Tree payout, on every fixed kickoff's output (L5) | 3 · **E** · **1** | that output | one P2TR per member under it, to its payout script, in member order; P2A last | that output's signers · DEFAULT | block E + 1, and one block after the transaction holding the output | from the output's surplus at R; the remainder of the division to the fee · P2A 240 | 81 + 43n; T1-4: 167 vB 17 sat (2 members), 124 vB 13 sat (1) | AC2; X13 owed |
| **TX-7** | Channel payout (L5) | 3 · **E** · **1** | the channel output (TX-4 output 0) | 0: the member's payout script; P2A | host, member · DEFAULT | as TX-6 | from P(R) above the capacity, the host's · P2A 240 | 124 vB, 13 sat; pays exactly `channel_sat` at R = 100 | AC2; X14 owed |
| **TX-8** | Spare payout (L5) | 3 · **E** · **1** | the spare output (TX-4 output 1), key path under the CSV leaf's tweak | 0: the member's payout script; P2A; **only if** the output covers fee, anchor and 546 sat | host, member · DEFAULT | as TX-6 | from the host's stock · P2A 240 | 124 vB, 13 sat | AC2; X14 owed |
| **TX-9** | The host's spare sweep (L2) | the host's (2 or 3) · 0 · **S_spare** (BIP 68 blocks) | the spare output, script path of the CSV leaf (control block 33 bytes) | the host's wallet | host alone · DEFAULT | S_spare blocks after TX-4 confirms | from the spare, the host's rate · none needed | about 130 vB [R: 94 non-witness bytes, 142 witness] | none (the host's own transaction) |
| **TX-10** | The host's commitment (L3) | 3 · 0 · **1** (`channel.md` 4.1) | the channel output, key path | `to_local` (host, delayed W, revocable), `to_remote` (member: key path of its receive-chain key, CH-16), payment outputs (BOLT 3 order, amount + 330), P2A last (`channel.md` 4.2, 4.3) | host, member (co-signed at every update, H19) · DEFAULT | any time; one block after TX-4 | `commit_feerate` ≥ R (CN-15, CN-15a), from the host's side · P2A 240, host-funded | 81 + 43k: 124 vB (member at 0), 167 vB (b > 0), 210 vB (one payment); 13, 17, 21 sat | AC3 (values); V-CH-4 owed |
| **TX-11** | The member's commitment (L3) | 3 · 0 · **0xFFFFFFFE** | the channel output, key path | `to_local` (member, delayed `W_host`), `to_remote` (host: `<host payment_basepoint> CHECKSIGVERIFY 1 CSV`), payment outputs, the member's anchor last (330 sat, BIP 86 of `A_m`) | member, host · DEFAULT | any time; after TX-4 confirms | `commit_feerate` ≥ R from the host's side · keyed anchor 330, host-funded | 111 + 43k: 154 vB (b = 0), 197 vB, 240 vB; 16, 20, 24 sat | AC3; V-CH-4, V-CH-6 owed |
| **TX-12** | HTLC-success, HTLC-timeout (L3) | 3 · 0 (success) or `cltv_expiry` (timeout) · **1** | a payment output of the broadcaster's commitment, 2-of-2 leaf | 0: the payment's amount to the second-stage script (`revocation_pubkey` internal key; delay leaf); 1: the broadcaster's 330-sat keyed anchor | both · **`SIGHASH_ALL`** (CN-12) | after the commitment confirms | **0 fee** · keyed anchor 330, host-funded (CH-25) | owed | V-CH-5 owed |
| **TX-13** | Penalties, targets 0, 1, 2 (L3) | 3 · 0 · rung k's BIP 68 lock `⌊k·L/(R_rungs − 1)⌋` (rung 0: none) | `to_local` of a revoked host commitment (revoke leaf), a payment output (key path, `revocation_pubkey` tweaked), or a host HTLC transaction's output 0 | 0: the factory's payout script | the member alone (its revocation key) · DEFAULT | rung 0 at once; rung k after its lock | **from the swept value**; no anchor (P2); the rung count **OPEN** (Q1, Q2) | target 0: 145 vB [R: a 68-byte leaf, a 65-byte control block]; 15 sat at rung 0, 0.1 sat/vB | AC4 (rung 0, one example); V-CH-7 owed |
| **TX-14** | Anchor-only child (exit and channel engines) | 3 · 0 · 0xFFFFFFFD | a P2A (empty witness), or the member's keyed anchor (key path, DEFAULT) | one 0-sat output `6a 03 00 00 00` | none (P2A), or the member | with its parent, as a package | the whole anchor: 240 (P2A) or 330 (keyed) | 65 bytes (P2A); 82 vB (keyed, `channel.md`, #176) | **X6** (bytes, txid; reused) |
| **TX-15** | Wallet-funded children (exit engine) | 3 · 0 · 0xFFFFFFFD | (a) a P2A + one wallet coin; (b) the member's keyed anchor + one coin; (c) **the member's own payout output** | one P2TR change | the member (or the host for its forced exits) | with its parent | r × (V_p + V_c) − f_p | (a) **153 vB** (X7); (b) 169 vB (#176's V_wc); (c) **111 vB** | **X7** (reused); AC5 |
| **TX-16** | Sweeps of `to_local` and second-stage outputs (L3) | 3 · 0 · `to_self_delay` (W or `W_host`) | the delay leaf | the owner's script | its owner · DEFAULT | after the delay | from the output itself | about 137 vB (#176's V_sw) | owed (V-CH-14) |
| **TX-17** | Friendly close, purpose 4 (L5) | 3 · 0 · 1 | the funding output | each member with b > 0 exactly b to its payout script; the host's rest; P2A | everyone · DEFAULT | any time before `host_force_by` | the host's share, at least R · P2A 240 | 81 + 43k; T1-4 with one member paid: 167 vB, 17 sat | AC4 (amounts); **G**: no message (row 220) |
| **TX-18** | Combined close-and-fund (L4) | 3 · 0 · 1 | X's funding output; optional host coins | Y's funding; further rungs; departing outputs, exactly b each; the host's change; P2A | every signer of X · DEFAULT | the rotation day | the host's share, at least R · P2A 240; ≤ 10,000 vB | — | **N\***, OPEN (LADDERING-DESIGN 5.3) |
| **TX-19** | Spend-back of the funding (C-5) | the host's | the funding's input | the host's wallet | host alone | before burial | the host's | — | owed (`exit.md` 7.1 C-5) |
| **TX-20** | INTERIM host timeout sweep (Slice 1.5; retires) | the host's · at least the leaf's CLTV height · the host's (`exit.md` 6.8) | a tree output's host-only CLTV leaf | the host's wallet | host alone | E − 5·(2j − 1) + 1, or H_leaf + 1 | the host's | — | X1 (heights; reused) |
| **TX-21** | 1.1.0: chain step, poison, burn | — | — | — | — | — | — | — | **N** (`02-paths.md` 4.7) |

### 4.3 What each transaction must never carry

- No shared output carries a script path the host can use alone, except TX-4's spare CSV leaf (`exit.md` 3.3; `safety-rule.md` C5, C8; row 212).
- No payout and no distribution transaction carries a host output (`exit.md` 3.1).
- No pre-signed transaction that spends a tree output, other than the member's own commitment and the distribution transaction (whose input, the funding, is long confirmed), has an nSequence other than 1 (owner decision 3; `safety-rule.md` C8).
- No penalty carries an output another party can spend (CH-17, P2).
- No payout script is other than 34 bytes `51 20 <32>` (`exit.md` 3.4; #167 SR-6), so P(R)'s 125-vB size holds.

### 4.4 Fees and anchors: who pays at each step (X5, hand-kept)

| Transaction | Pre-signed fee (in the bytes) | Anchor value, funded by | Above R, paid by |
|---|---|---|---|
| TX-2 to TX-4 | R × own size, from the funding (the host's) | P2A 240, the host's | the member leaving alone (PA-LEAVE1) or left at the leaf kickoff (PA-END3); the host forcing (PA-HOST1) |
| TX-5, TX-6 | R × own size, from the output's surplus | P2A 240, from the surplus | the payees; one bump confirms it for all |
| TX-7 | R × 124 vB, from P(R) (the host's) | P2A 240, from P(R) | the member, from its own output (TX-15 (c)) |
| TX-8 | R × 124 vB, from the host's stock | P2A 240, from the stock | the member, from its own output |
| TX-10 | `commit_feerate` ≥ R, from the host's side | P2A 240, the host's | the host (its forced exit) |
| TX-11 | `commit_feerate` ≥ R, from the host's side | keyed 330, the host's | the member (TX-15 (b)) |
| TX-12 | 0 | keyed 330, the host's | the broadcaster |
| TX-13 | from the swept value | none | — (rungs; an unlocked member may re-sign live, P1) |
| TX-16 | from the swept output | none | its owner |
| TX-17, TX-18 | ≥ R, from the host's share | P2A 240, the host's | the host |

**The member's own cost above R**, worst case, at its planning rate r (`exit.md` 5.10 as #167 and #176 write it, with T3-2's correction): c_t(r) = max(0, ⌈r × (V_t + V_c) / 1000⌉ − ⌈R × V_t / 1000⌉ − anchor_t), with V_c = 153 vB and anchor_t = 240 on TX-2 to TX-4 (TX-15 (a): the child spends the P2A, which the host funded), 169 vB and anchor_t = 330 on TX-11 (TX-15 (b)), 111 vB and anchor_t = 0 on TX-7 and TX-8 (TX-15 (c): the child spends the member's own output). T1-4 at r = 10,000 [AC5]: **C_E = 2,943 + 2,337 = 5,280 sat**; **C_leave = 3 × 2,943 + 2,517 = 11,346 sat**, plus C_commit 3,310 and C_sweep 1,370 = **16,026 sat**. With 111 vB on every step and no anchor, as the open PRs have it: 5,100 and 10,626 (15,306).

**What R costs the host**, T1 (`exit.md` 5.9's table, reproduced by AC1): tree fees in the funding 171 (T1-4) and 710 (T1-16) at 0.1 sat/vB; 1,665 and 6,913 at 1; 16,650 and 69,130 at 10. P(R) per channel: 253, 365, 1,490.

### 4.5 Test vectors: reused, added, owed

| Vector | What it fixes | Status |
|---|---|---|
| T1 to T6 (`terms.md` 11) | the terms record; the shape table; funding amounts 802,811 / 1,605,374 / 3,211,510 without P(R) | reused |
| T8 (`terms.md` 11) | the INTERIM tree T1 builds: every node's txid (`tests/reference/tree-from-terms-txids.txt`) | reused; INTERIM only |
| X1 | the INTERIM host-only timeout heights (TX-20) | reused; INTERIM only |
| X2 | path shapes, sizes and fees of TX-2 to TX-4 for T1 at 3 to 16 members | reused |
| X6 | TX-14's bytes and txid; package rates 0.84 to 1.34 sat/vB | reused |
| X7 | TX-15 (a): 153 vB; rung fees at 2 to 200 sat/vB | reused |
| X8 | the 234-sat pin of a P2A | reused |
| **AC1** | design-2 tree amounts with P(R), T1 at 3, 4 and 16 members, R = 100, 1,000, 10,000; conservation per transaction and per factory | **added** (this part) |
| **AC2** | every payout's spent amount, size, fee and per-member amount (TX-5 to TX-8), same shapes and rates | **added** |
| **AC3** | TX-10 and TX-11 values at b = 0, 30,000, and with a 5,000-sat payment | **added** |
| **AC4** | the ledgers of `02-paths.md`, each summing to the funding (or the channel output) | **added** |
| **AC5** | the member's exit cost with each step's own child size, against 111 vB everywhere | **added** |
| X10 to X14 | the design-2 bytes and txids of TX-2 to TX-8 (DESIGN-2-BUILD B6) | **owed**; must equal AC1, AC2's amounts |
| X15 | EXIT-FEES' pin and eviction table | owed |
| V-CH-1 to V-CH-14 | TX-10 to TX-16 bytes, signatures, ladders (`channel.md` 18) | owed |

AC1 and AC2 agree, to the satoshi, with the design-2 builder of PR #175 (`tests/tree/test_tree_d2.c:526-573` at `43fec22`) and with DESIGN-2-BUILD 1.4; that agreement is evidence until #175 merges and X10 to X14 fix the bytes.

## 5. Requirements, by actor

Each requirement below is the profile this part draws from the proto specs; none changes a rule there except X4-M1 (T3-2). IDs `X4-<actor><n>` (this file holds X4 until the layers are written; T3-1).

**The member (reader):**
1. **X4-M1.** MUST compute every exit cost with the child its transaction admits (4.4): 153 vB for a tree transaction, less the 240-sat P2A it spends; 169 vB for its commitment, less its 330-sat anchor; 111 vB, spending its own output, only for a payout. Sources: [D] "they can trivially fee-bump this alternate timeout transaction" (1143/26 line 16) · [P] `exit.md` 5.3, X7; 5.10 (#167, open) · [O] row 193 (owner) · [C] not coded · Class: CONFLICT internal (T3-2).
2. **X4-M2.** MUST rebuild TX-2 to TX-8 from the proposal and its own keys and refuse unless every byte, amount, lock time, nSequence and script equals 4.2 (version 3; lock time 0 or E; nSequence 1, the distribution's 0xFFFFFFFE; P2A last; no host output in a payout; no script path but the spare's). Sources: [D] "signed at the same setup stage that creates the tree nodes" (1242/1 line 384) · [P] `exit.md` 3.3; `safety-rule.md` C1, C5, C8 · [O] owner decisions 1, 3; Q1 · [C] `core/tree/checks.c` (INTERIM today; the D2 branch in #175) · Class: MATCH.
3. **X4-M3.** MUST refuse a payout script that is not exactly `51 20 <32 bytes>`, and any proposal whose script for itself differs from the one it sent. Sources: [D] silent (the key unspecified, 1143/26 line 11) · [P] `exit.md` 3.4 · [O] row 214 (proposed) · [C] PR #175 (`core/tree/checks.c`, open) · Class: MATCH.
4. **X4-M4.** MUST co-sign a TX-10 only if its own fee rate is at least R and its P2A is present (CN-15a). Sources: [D] silent · [P] `channel.md` CN-15a; EXIT-FEES C1 · [O] row 193 · [C] not coded (channel engine) · Class: MATCH with row 193.
5. **X4-M5.** MUST sign TX-12 only under `SIGHASH_ALL` and journal its txid before revoking (CN-12, CN-13). Sources: [D] "the same feerate as the commitment transactions" (1143/21 line 21) · [P] `channel.md` 5.2; `exit.md` CH-24 · [O] row 10 (tentative) · [C] not coded · Class: DEVIATION (TX-D8).
6. **X4-M6.** MUST NOT sign a penalty with an anchor or any output it does not own, and signs rung 0 at least; further rungs only on the owner's answer. Sources: [D] Poon-Dryja (1242/1 line 442); "use multiple versions with various feerates" (1143/21 line 27) · [P] `exit.md` 5.4, CH-17, P2; `channel.md` 10.3 · [O] rows 209, 218 (owner's call, OPEN); P2 tentative · [C] not coded (SL2-B6b) · Class: CONFLICT (PA-D14), OPEN.

**The host (writer):**
1. **X4-H1.** MUST build TX-2 to TX-8 as 4.2 with R from the frozen terms, every channel output at least `channel_sat` + P(R), every spare at least 546, and the funding exactly R(root) (AC1). Sources: [D] "equal to the total channel capacity" (1242/1 line 383) · [P] `terms.md` 4.2, 4.4; `exit.md` 5.9 · [O] row 193; owner decision 2a · [C] `core/tree/model.c` (INTERIM); PR #175 (D2) · Class: MATCH.
2. **X4-H2.** MUST NOT release a final signature of TX-2 to TX-8 before every member's commitment 0 is stored (`exit.md` 3.3). Sources: [D] silent · [P] `exit.md` 3.3; `safety-rule.md` 4.3 · [O] none (#508's own order) · [C] not coded (d2:G2) · Class: MATCH with upstream.

**The watcher and the tower:**
1. **X4-T1.** A tower publishes only TX-13 (and old-state responses); it never needs a coin, since TX-13 pays from the swept value. Sources: [D] silent (no towers in the posts) · [P] `watchtower.md` 1, 2; `exit.md` P2 · [O] owner 2026-12-06 (key-less tower); row 152 · [C] not coded (tower track) · Class: the designer is silent; MATCH with the owner's decision.

## 6. Rationale

One transaction table, field by field, is what the member's rebuild checks and what the generator will emit; putting the fee source and anchor in the same row as the bytes makes the rule "no member output pays a pre-signed fee" checkable by reading one column. The child sizes are given per transaction because they differ: a payout pays the member, so the member's own output bumps it; a kickoff and the leaf transaction pay nobody the member can sign for alone, so only the P2A takes a child.

## 7. Paths

Every path of `02-paths.md` names the transactions it uses: creation TX-1, TX-19; the normal ends TX-5 to TX-8, TX-17, TX-18; the host's actions TX-2 to TX-4, TX-9, TX-10, TX-14, TX-15, TX-20; leaving alone TX-2 to TX-4, TX-11, TX-14 to TX-16; old states TX-13; payments TX-10 to TX-12.

## 8. Enforced versus assumed

Enforced by the bytes: everything in 4.2 and 4.3 (the member rebuilds and refuses). Assumed: that TRUC and P2A relay (Core 28.0 or later; `exit.md` 5.9); that a transaction at R or with its child confirms within its allowance (A2); that TX-13 confirms before its send-by date (A1); that the sizes marked [R] (TX-9, TX-13, TX-16) are right until their vectors exist.

## 9. Attacks

As `02-paths.md` 9; per transaction: a P2A pin delays TX-2 to TX-8 and TX-10 (bounded, EXIT-FEES 1.2); nobody but the member can attach to TX-11 or its TX-12 (keyed anchors); TX-13 has no child slot to take; a host sending TX-2 after E only moves the payouts down a level.

## 10. Tests and vectors

Section 4.5 lists the vectors. Tests: the reader's refusals per field (RD2-10; `safety-rule.md` C8's named tests); the payouts on regtest at tip E − 1 and E (RD2-1 to RD2-3; PR #175's `tests/regtest/payout_regtest.py`, open); EXIT-FEES F1 to F8 for the children; `channel.md` 19 for TX-10 to TX-13.

## 11. Open items and decisions

### 11.1 Counts, both files of this part

| Class | `02-paths.md` 2 | `03-transactions.md` 2 | Total |
|---|---|---|---|
| MATCH | 9 | 4 | 13 |
| DEVIATION | 2 | 7 | 9 |
| GAP | 4 | 0 | 4 |
| CONFLICT | 3 | 1 | 4 |
| UNCLEAR | 1 | 1 | 2 |
| **Points** | 19 | 13 | **32** |

Of the DEVIATIONs, 6 are deliberate with an owner decision (TX-D2, TX-D4, TX-D5, TX-W1, TX-W4, PA-W1), 2 proposed (PA-D15, TX-D6) and 1 tentative (TX-D8); none by accident. The CONFLICTs: PA-D6 (T3-2, internal, by accident), PA-D14 (rows 209, 218, OPEN), PA-W2 and TX-W2 (superscalar.win against our decisions). Decision rows of the part: T3-1 to T3-7 and T3-11 (`02-paths.md` 11.3) and T3-8 to T3-10 below.

### 11.2 Open items

1. X10 to X14, X15 and V-CH-1 to V-CH-14: owed; AC1 to AC5 fix the amounts they must reproduce.
2. The sizes marked [R]: TX-9 (130 vB), TX-13 (145 vB), TX-16 (137 vB).
3. TX-13's rungs: OPEN (Q1, Q2).
4. TX-17's message (purpose 4): row 220.
5. TX-18: N\*, OPEN (row 137).

### 11.3 Decisions taken in this part

- `[OPTIONS] T3-8 Vectors for amounts before bytes — the job: reuse existing vectors, add new ones only where the repo's tools compute them; DESIGN-2-BUILD reserves X10 to X14 for the design-2 bytes (piece B6) — options: (a) wait for B6; (b) amounts and sizes now as section AC of tools/spec-vectors.py, pure arithmetic from the rules of terms.md 4.2 and 4.4 and exit.md 3.1, asserted against DESIGN-2-BUILD 1.4 and the builder of PR #175 — choice (b): the ledgers need exact amounts now, AC computes them with the tool's own fee and split functions, and B6's vectors must then agree with AC — revisit when X10 to X14 land: AC stays as the amount check, or is folded into them — code: none (tools only).`
- `[UNCLEAR] T3-9 Sizes not yet built — TX-9, TX-13 and TX-16 have no vector; this part computes 130, 145 and 137 vB by serialization arithmetic — options: leave them out; give them marked [R] — choice: give them, marked [R], and use only TX-13's in a ledger (AC4, PA-OLD1), where an error of a few vbytes changes only the penalty's fee — revisit with V-CH-7 and V-CH-14 — code: none.`
- `[UNCLEAR] T3-10 superscalar.win contradicts itself on P2A on tree transactions — #how-it-works/force-close: tree nodes "do not carry a P2A output" (copy line 2443); #deep-dives/transaction-structure: "P2A anchors appear on the tree node transactions" (line 2679) — ours: P2A on every tree transaction (P2, tentative; exit.md 5.1) — options: none needed; record it — choice: ours stands on the designer's P2A kickoff (1242/1 line 268) and row 193; the docs are evidence only — revisit never — code: none.`
- Carried, not re-decided: rows 209 and 218 (T3-5), row 212 (D2B-2), row 213 (D2B-3), row 214 (D2B-4), row 216 (D2B-6), row 220 (D2B-11), row 228 (D2B-20), P2 (tentative), CN-D5 (proposed), row 133.
