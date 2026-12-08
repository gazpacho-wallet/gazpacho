# 00 Overview: parties, words, the guarantee, and design 2

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 1 (part T2), 2026-12-08, `specs v0.1`. Status: **proposed, for review; not in force.** The code follows `spec/` (the proto specs) until this part is approved. Layout, conformance words and traceability rules: `README.md`.

Sources read first-hand for this part, 2026-12-08: the designer's posts `delvingbitcoin.org/raw/1143/1`, `/1143/16`, `/1143/21`, `/1143/26` and `/1242/1` (line numbers below are of that raw text); the register rows 1 to 228 and the owner decisions of December 2026; `docs/design-2026-12/DESIGN-2-BUILD.md`, `EXIT-FEES.md`; `spec/` at `origin/main` `68f9b13`; the path audit of 2026-12-07; the code at the same commit. Marks: **[D]** designer, **[P]** proto spec, **[O]** owner decision or register row, **[C]** code, **[I]** our inference.

## Contents

1. [What Gazpacho is](#1-what-gazpacho-is)
2. [Parties](#2-parties)
3. [Words](#3-words)
4. [The guarantee, on one page](#4-the-guarantee-on-one-page)
5. [Design 2 is the model](#5-design-2-is-the-model)
6. [Scope by release](#6-scope-by-release)
7. [Every point, classified](#7-every-point-classified)
8. [Decision rows](#8-decision-rows)
9. [Adversarial self-review](#9-adversarial-self-review)

## 1. What Gazpacho is

Gazpacho is a wallet for SuperScalar channel factories: one host shares one on-chain coin among many members, each member gets a Lightning channel with the host inside a tree of pre-signed transactions, and every member can leave on its own at any time by publishing its branch of the tree. The design is ZmnSCPxj's, "effectively laddered timeout-tree-structured Decker-Wattenhofer channel factories" (1143/1 line 21). Gazpacho builds the reduced 1.0.0 shape (section 6) with the designer's later "inversion of timeout default" (1143/26, 1242/1 line 615), which Gazpacho calls **design 2**.

## 2. Parties

| Party | Designer's word | Is | Holds | Must never be able to |
|---|---|---|---|---|
| **Host** | LSP, `L` | The operator who funds the factory, sells liquidity and routes payments. One per factory. | Its own key in every MuSig2 aggregate; the funding coin until the funding confirms; its fee coins; its latest co-signed commitment per channel. | Take a member's balance; stop a member from leaving; make a member's money depend on the host's data, honesty or presence. "We must ensure that the LSP cannot steal funds" (1143/1 line 12). |
| **Member** | client (`A` … `Z`) | A wallet that holds a seat, a leaf and a channel in a factory. | Its own factory key (one of the MuSig2 signers on its path), the whole signed tree and every payout on its path, its own commitment, the host's co-signed commitments' revocation secrets, its penalty file. | — (it is the protected party). It may be offline, locked, restored from words, or a sockpuppet of the host. |
| **Tower** | — (the designer never mentions towers) | A key-less service that stores pre-signed transactions and encrypted backup blobs, and publishes on chain or mempool conditions (owner, 2026-12-06; `spec/watchtower.md` 1). Anyone may run one; Gazpacho runs a public one. | Pre-signed penalty transactions and encrypted blobs. **No key** of anyone. | Spend anything except by publishing a transaction someone signed in advance. |
| *Signer* | — | The key-holding half of a Gazpacho program (`signer/`), host or member. Not a separate party on the wire. | Keys. | Sign anything the program cannot show it built and checked. |
| *Watcher* | — | The member's own process that follows the chain for it: the unlocked wallet, or the **locked watcher** that runs with no keys from a pre-signed bundle (`spec/exit.md` 6.6). | Pre-signed transactions. | — |
| *Chain servers* | — | Block and mempool sources (`docs/CHAIN-SERVERS.md`). | Nothing of value. | Make a member credit a coin that is not buried in the member's own trusted view (`spec/exit.md` 4.6). |

**Sockpuppets.** Every member's rules assume that every other member may be the host: "for maximum security for `B`, it should assume that `A` is a sockpuppet of the LSP" [D, 1242/1 line 261]. A protection that needs another member's honesty is no protection.

## 3. Words

| Word | Meaning | Designer's word, if different |
|---|---|---|
| **Factory** | One funding output and the tree of pre-signed transactions that spends it. | channel factory, timeout tree |
| **Lobby** | Where a host and would-be members agree terms before a factory is signed (`docs/LOBBY.md`). | — |
| **Round** | One MuSig2 signing session over a set of transactions, in **tiers** (`spec/signing-round.md` 5). **Attempt**: one try of a creation round, on one funding outpoint. | setup stage |
| **Tree**, **kickoff** | The pre-signed transactions from the funding output to the leaves. In 1.0.0 every interior node is a fixed kickoff (no Decker-Wattenhofer state layer). | kickoff and state transactions |
| **Leaf** | The bottom transaction of a member's path: its **channel output** and its **spare liquidity** output. 1.0.0 has one member per leaf (K = 1). | pseudo-Spilman leaf; the `L`-only output, liquidity stock |
| **Spare liquidity** (L-stock) | The host's liquidity held in the leaf for later sale; the host's after `S_spare` blocks (CSV), the member's payout from E + 1. | liquidity stock |
| **Channel** | The Poon-Dryja channel between host and member on the channel output (`spec/channel.md`). | hosted channel |
| **Capacity** | What a member's channel output pays it at E: `channel_sat`, plus the reserve P(R) that funds its own payout (`spec/terms.md` 4.4). | "total channel capacity of that client" (1242/1 line 383) |
| **Balance** (b) | What the member owns in its channel now, b ≤ capacity (CH-14). | — |
| **E** | The end height: the factory's single absolute lock time. | the timeout, `nLockTime` of the tree |
| **Payout** | A transaction locked to E, signed with the tree, spending one shared output to the members under it, nothing to the host. The one on the funding output is the **distribution transaction**. | "alternate, `nLockTime`d transaction" (1242/1 line 351) |
| **Design 2** | The tree with payouts on every shared output and no host timeout (section 5). | inversion of timeout default (1143/26) |
| **INTERIM** | The tree of the current import: host-only timeouts below the root, no payouts. A **zero-balance legacy only** (section 5.3). | the original, LSP-favoured timeout tree (1143/1) |
| **Forcing** | The host publishes a silent member's path and its own latest co-signed commitment before E (H6). | the LSP "must initiate the unilateral exit itself" (1143/26 line 18) |
| **Leaving alone** | The member publishes its own path and its own latest commitment. | unilateral exit |
| **R** | The exit-fee rate pre-paid in every tree transaction and payout: a lobby term, default 0.1 sat/vB (row 193). | — |
| **P2A**, **TRUC** | The keyless pay-to-anchor output on every tree transaction (240 sat), and version-3 transactions. | P2A, `nVersion=3` (1143/16) |
| **B**, **A**, **M**, **W** | Burial depth, per-transaction confirmation allowance, margin, the member's revocation window on the host's commitments (`spec/exit.md` 4.3). | — |
| **Watch interval** | W − B − A − M: the longest time the member's wallet, its watcher and its towers may **all** be off (`spec/exit.md` 4.4). | — |
| **Zero-balance gate** | The member's own check that credits nothing in a factory that is not design 2 (`spec/safety-rule.md` 12; `spec/channel.md` CN-17). | — |
| **Counting copy** | An independent copy of the member's penalty data, acknowledged by a tower or the member's own cloud (row 151). | — |
| `UNPROTECTED_MAX` | The largest balance a member holds before a counting copy has acknowledged its penalty data (row 151). | — |
| **Exposure** | A record, saved before a partial signature is released, of what that signature could complete (`spec/signing-round.md` 8). | — |

## 4. The guarantee, on one page

**The guarantee.** In a design-2 factory, a member can always get **at least its balance b**, without the host's cooperation, whether the host is honest, gone or hostile, **provided assumptions A1 to A7 hold**. If nobody publishes anything before E, the member is paid **at least its capacity** from block E + 1 by payouts it already holds. The only fees a member pays above R are on paths it starts itself (leaving alone) or where it chooses to bump a payout that already pays it at least its capacity.

Sources: [D] "sign an `nLockTime`d transaction that sends the funds to the clients" (1143/26 line 11); "The LSP is thus obligated to publish *and pay for* the unilateral exit" (1242/1 line 393); "Standard Poon-Dryja mechanisms then ensure that the LSP publishes its ***latest***" (1242/1 line 442). [P] `spec/exit.md` 0, 1.2, 4.4, 6.1; `DESIGN-2-BUILD.md` 1.5 "Worst case for the member". [O] owner decision 1 (2026-12-03), rows 1, 2a, 193. [C] **not coded**: today's code signs only INTERIM trees (`core/tree/checks.c:373` refuses any proposal with a distribution), so no member can hold a balance and the guarantee has nothing to protect yet.

**The assumptions, and who bears each if it fails:**

| # | Assumption | If it fails | Bound | Sources |
|---|---|---|---|---|
| A1 | **Something holding the member's penalty file runs at least once per watch interval**, before and after E, until the channel output is spent by a payout or the current commitment: the wallet, its locked watcher, or a tower. | The member can lose **up to the whole channel** to a revoked host commitment (path D2-9). | W − B − A − M blocks: 121 on signet; about 1,990 at W = 2,016. | [P] `exit.md` 4.4, X-4; [O] rows 106, 156, 222 (D2B-13: "The watch interval does not end at E"); [D] silent on towers |
| A2 | **Transactions confirm within their allowances**: a fee rate at or above R gets in, or someone bumps through P2A within A blocks. | Delay; for a payment in flight past `go_on_chain_by(h)`, the payment. Never the balance at E (an unspent output keeps its payout). | Mass expiry under full blocks is **not bounded** (row 14, open). | [P] `exit.md` 5, X-2; [O] rows 14, 193 |
| A3 | **The member ran its own checks before signing**: it holds the whole signed tree and every payout on its path, rebuilt byte for byte, before it acks (C11), and the funding is buried B deep in its own view. | Nothing it signs is credited (fail closed). | — | [P] `safety-rule.md` C1, C5, C8, C11; [O] rows 2d/Q1, 30 |
| A4 | **No reorganisation deeper than B after burial**, and the host does not double-spend a buried funding. | Everything received in that factory (path C-9). Detection only. | B (3 signet, 6 proposed). | [P] `exit.md` C-9, `safety-rule.md` 11 |
| A5 | **The member's chain view is honest**: burial and spends are counted from its trusted view, not from one possibly lying server. | A false burial or a missed spend. | — | [P] `exit.md` 4.5, 4.6; [O] rows 20, 26 |
| A6 | **The member's penalty data has a copy the host does not control** before the balance exceeds `UNPROTECTED_MAX`. | After a restore from a stale copy, a revoked state the host can publish. | `UNPROTECTED_MAX`. | [O] row 151 (owner, 2026-12-07) |
| A7 | **For payments in flight**, the member (or its watcher with the secret) is on line by `go_on_chain_by(h)`. | That payment. | `UNPROTECTED_MAX` unprotected in flight. | [D] "participants ***MUST*** drop the construction onchain" (1143/16 line 140); [P] `exit.md` P-1, 4.4; [O] row 206 |

**What the guarantee does not cover:** the member's own loss of its words and every copy; a member who publishes a revoked state of its own (the host's penalty, O-2); a balance in an INTERIM factory, which the member's gate never allows (section 5.3); fees on paths the member starts itself; and the host's money (the host can lose its whole funding to payouts if it does nothing, which is the design's incentive: "the LSP always has something to lose at the timeout", 1242/1 line 386).

**"Online once a month".** superscalar.win promises it; the designer's posts do not; under Gazpacho's channel it holds **only with a tower** (A1). The product MUST say so to the person (rows 106, 156; GAP, section 7 point P-19).

## 5. Design 2 is the model

### 5.1 What it is

Every shared output of the tree carries, beside the pre-signed transaction that spends it in normal operation, **a payout locked to E that pays the members under it and nothing to the host**, signed in the same round that creates the tree. There is no host timeout anywhere: "we should use the \"inversion of timeout default\" technique in actual implementations" (1242/1 line 615). Consequences:

- **From E + 1 the members can take every shared output still unspent, without the host.** The host has no path of its own to a shared output except the spare liquidity's relative delay and, as in every Lightning channel, a revoked commitment that the penalty answers (`DESIGN-2-BUILD.md` 1.3).
- **The host carries the exit.** To recover its liquidity from a silent member it must publish that member's path and its own latest co-signed commitment before E, starting at `host_spare_by(m)` (H6; `spec/exit.md` 4.4).
- **A member owed nothing still publishes its payouts at E**, so that the host's risk is real ("honest wallets that skip it would hand the host design 1 back", `spec/exit.md` 6.1).

The transactions, their lock times, nSequence values, signers and the sat accounting for the signet vector T1-4 are in `DESIGN-2-BUILD.md` 1.2 to 1.5; they move into L1 and L5 of this set.

### 5.2 Who can spend each shared output

| Output | Before E | From block E + 1 | The host alone, ever |
|---|---|---|---|
| Funding | root kickoff; a close every signer signs | also the distribution transaction | never |
| Kickoff output into a child kickoff | the child kickoff | also its tree payout | never |
| Leaf kickoff output into the leaf transaction | the leaf transaction | the same; **no payout** (row 2d/Q1, row 30) | never |
| Channel output | the host's commitment (latest, or a revoked one), the member's commitment | also the channel payout | never, except a revoked commitment, answered by the penalty |
| Spare liquidity | everyone in the leaf | also the spare payout | after `S_spare` blocks |

Source: `DESIGN-2-BUILD.md` 1.3 (proposed, under review in PR #158).

### 5.3 INTERIM: a zero-balance legacy

The current import builds INTERIM trees: host-only timeouts below the root, no payouts [C: `core/tree/import/tree_import.c:117` sets the import's `cltv_timeout` to the end height]. This is the designer's original, host-favoured model, where "the LSP only needs to perform a simple single-input transaction to recover the funds" (1143/1 line 171). Under it, the host takes every unspent output at its timeout, so a member balance there would be the host's to take.

**The member:**
1. **00-M1.** MUST NOT credit any balance in a factory whose design-2 profile it has not derived from its own held tree and payouts (the zero-balance gate). The profile is never taken from a slice flag, from the host, or from payout presence alone. Sources: [D] 1242/1 line 615; [P] `safety-rule.md` 12, `channel.md` CN-17, `exit.md` 1.2; [O] owner decision 1, rows 17, 102, 154, 187, 223 (keep the gate as the design-2 re-check); [C] **not coded** (row 154). Class: MATCH (designer), with an open CRITICAL on code (row 154).
2. **00-M2.** On a factory that already holds a balance and then fails the gate (a builder change, a damaged record, a restore), MUST fail closed: credit nothing more, never lower what it is owed, raise `gate_failed`, and leave by its held path. Sources: [D] silent; [P] `safety-rule.md` 12, `channel.md` CN-18; [O] row 35; [C] not coded. Class: MATCH (ours; designer silent).
3. **00-M3.** MAY take part in INTERIM factories at zero balance (Slice 1, 1.5), and its wallet MUST leave by `leave_by` on an INTERIM tree whatever the host does. Sources: [P] `exit.md` 1.2, 6.1 `deadline`; [O] rows 1, 102. Class: DEVIATION from the designer's final position, deliberate (owner decision 1), harmless because nothing is owed.

**The host:** host-side INTERIM guards (H15's hold, the fail-closed owed snapshot) are host policy and **never** member protection (row 102).

**When design 2 is required:** before **any** member holds a balance, so before Slice 2's first payment (owner decision 1; row 187 took the stricter of "before any balance" and the tracker's "before Slice 3"; row 205).

## 6. Scope by release

| | 1.0.0 (Slices 1 to 3 and the watchtower) | 1.1.0 and later |
|---|---|---|
| Tree | advanceless: every interior node a fixed kickoff, no Decker-Wattenhofer layer (owner decision 9; row 116) | timed layers, in-place refresh only behind one (row 128) |
| Leaf | one member per leaf (K = 1), one state, no sales (rows 124, 125) | pseudo-Spilman chain steps and liquidity sales; stock-output chaining as the designer (row 125); no sale until the chain-continuation deadline and the poison question are specified (rows 181, 182) |
| Channel | Poon-Dryja, simple taproot, in Lightning's message flow; members only send and receive | — |
| End | design 2 payouts on every shared output; the host's forced exit; leaving alone | — |
| Cooperative exits | rotation (laddering, pulled forward tentatively, row 137); friendly close with laddering (row 220) | — |
| Key handover | **none** (owner decision 3, Q4; rows 4, 25, 177) | only with a reviewed SIP and X-6's conditions |
| Tower | key-less, before Slice 2 (rows 152, 204: the owner's call on exact order) | payouts on the tower (row 221) |

## 7. Every point, classified

One row per point the designer makes that this overview relies on. "Code" says what the code does today at `68f9b13`.

| # | Point | Designer [D] | Ours [P]/[O] | Code [C] | Class |
|---|---|---|---|---|---|
| P-1 | The host must not be able to steal | "We must ensure that the LSP cannot steal funds" (1143/1 line 12) | the trust principle (owner 2026-12-07); `safety-rule.md` 1 | members check every byte before signing (`core/tree/checks.c`) | MATCH |
| P-2 | The timeout must not favour the host | "does not actually need to have the timeout default to the LSP" (1143/26 line 7); "use the … technique in actual implementations" (1242/1 line 615) | design 2, owner decision 1; `exit.md` 1.2 | INTERIM only (`tree_import.c:117`; `checks.c:373` refuses payouts) | MATCH in spec; code DEVIATION, deliberate and zero-balance (rows 1, 102) |
| P-3 | A payout on each output of the tree | "at each transaction output of the tree, an alternate, `nLockTime`d transaction" (1242/1 line 351) | every shared output except the leaf kickoff's output into the leaf (rows 2d/Q1, 30, 37) | not coded | MATCH: kickoff outputs "do not need the timeout branch" (1242/1 line 692) |
| P-4 | Each payout pays the channel capacity | "equal to the total channel capacity of that client" (1242/1 line 383) | capacity plus P(R) (`terms.md` 4.4; rows 2a, 16) | not coded | MATCH |
| P-5 | The host's stock is split among all clients | "split evenly among all clients" (1143/26 line 14) | within the subtree under each output (row 216) | not coded | DEVIATION, deliberate (row 216): forced by one payout per output |
| P-6 | Payouts pay "the clients" | "sends the funds to the clients" (1143/26 line 11) | to the member's payout script, not its factory key (`exit.md` 3.4; row 214) | not coded | DEVIATION, deliberate (row 214): a restore from words must find the coins |
| P-7 | Signed with the tree | "signed at the same setup stage that creates the tree nodes" (1242/1 line 384) | creation round, same tier as the tree (`exit.md` 3.3) | not coded | MATCH |
| P-8 | The host must force exits and pay | "the LSP ***must*** initiate the unilateral exit itself, *and* pay" (1143/26 line 18) | H6, `host_spare_by` (`exit.md` 4.4; rows 2b, 2c) | not coded (the P5 recovery is INTERIM only) | MATCH |
| P-9 | Clients bump their own payouts | "they can trivially fee-bump this alternate timeout transaction" (1143/26 line 16) | anyone holding a payout publishes; the payee pays above R (rows 193, 219) | not coded | MATCH |
| P-10 | Fees pre-paid in the tree | state tx "has 0 fee, and has a P2A output" (1143/16 line 256) | R pre-paid by the host, a lobby term, default 0.1 sat/vB, plus P2A (row 193) | `GZ_CHK_C8_FEE_RULE`, `C8_FEE_CEILING` (`checks.c:22`) | DEVIATION, deliberate (row 193): a coinless member is never stuck at 0 fee |
| P-11 | The latest commitment is enforced by Poon-Dryja | "Standard Poon-Dryja mechanisms then ensure that the LSP publishes its ***latest***" (1242/1 line 442) | penalties within W; the watch interval does not end at E (row 222) | no channel engine (`core/exit/include/gazpacho/exit_engine.h:216`) | MATCH, with the GAP of P-19 |
| P-12 | HTLCs force an on-chain drop when time runs short | "participants ***MUST*** drop the construction onchain" (1143/16 line 140) | `go_on_chain_by(h)` (`exit.md` 4.4, P-1); in Slice 2 (row 206) | not coded | MATCH |
| P-13 | Any other client may be the host | "it should assume that `A` is a sockpuppet of the LSP" (1242/1 line 261) | every member check stands alone (`safety-rule.md` 1) | `checks.c` | MATCH |
| P-14 | Decker-Wattenhofer interior layers | the construction is "timeout-tree-structured Decker-Wattenhofer" (1143/1 line 21) | advanceless 1.0.0 (owner decision 9; row 116) | `GZ_CHK_C8_FIXED_LEVELS` (`checks.c:22`) | DEVIATION, deliberate (row 116) |
| P-15 | Pseudo-Spilman chained leaf states and sales | "the mechanism *chains* new state on top of old state" (1242/1 line 500) | one state per leaf in 1.0.0 (row 124); stock-output chaining later (row 125) | creation only | DEVIATION in 1.0.0, deliberate (row 124); GAP for 1.1.0 (rows 181, 182) |
| P-16 | Assisted exit by key handover | "exchanges the client private key used in the tree for onchain funds" (1143/26 line 20) | none in 1.0 (Q4; rows 4, 25, 177) | none | DEVIATION, deliberate |
| P-17 | Cooperative exit by signature to the host | "puts the transaction outputs along the path … to an output controlled solely by the LSP" (1242/1 line 396) | friendly close with laddering (row 220) | none | GAP, planned (row 220) |
| P-18 | Laddering | "a ladder of term deposits in traditional finance" (1242/1 line 868) | design note only (`docs/design-2026-12/LADDERING-DESIGN.md`); pulled forward tentatively (row 137) | none | GAP, planned |
| P-19 | Watching revoked states while offline | silent; clients' "onlineness … can be reasonably high" (1143/1 line 17) | A1; tower before balances above the cap (rows 106, 152, 156, 222) | no tower code | GAP, [CRITICAL] (rows 156, 222) |
| P-20 | Several pre-signed fee rates for client commitments | "use multiple versions with various feerates" for the client side (1143/21 line 27) | one rate (owner decision 3) | none | CONFLICT, recorded (row 218) |
| P-21 | "recover … via the timeout branch" in the laddering text | 1242/1 line 868 | read as design 1's leftover (row 225) | — | UNCLEAR (row 225) |
| P-22 | Who pays the shared payouts' fee at E | the LSP pays (row 194's reading) | from the members' windfall (`exit.md` 5.9 (c); row 228) against "the host pays" (row 144, tentative) | not coded | CONFLICT between our own rows 144 and 228 (row 194) |
| P-23 | Penalties as ladders of pre-signed rungs | silent | `exit.md` CH-5, CH-17, `channel.md` 10.3 against owner decision 3 | none | CONFLICT between our own decisions (row 209, owner's call) |
| P-24 | A host that restores or loses its data | silent | mirror the member's rules (rows 183, 224) | none | GAP |
| P-25 | Multiple clients per leaf | the wide leaf (1143/16) | K = 1 (owner decision 9) | `GZ_CHK_C8_K` (`checks.c:19`) | DEVIATION, deliberate |
| P-26 | The zero-balance gate exists in code before a channel | — (ours) | owner decision 1; rows 17, 102, 154 | **not coded**; harmless today only because no channel engine exists | CONFLICT between owner decision 1 and the code's readiness; [CRITICAL] row 154 |
| P-27 | A design-2 tree built with the builder's end height 0 | "no L & CLTV in implementations" (1242/1 line 615) | D2B-2 (row 212) | `checks.c:403` refuses E = 0 (`GZ_CHK_C8_END_ZERO`) | DEVIATION in code until design 2 is built; planned (D2B-2, pieces B1, B2, C1) |

**Counts (27 points):** MATCH 10 (P-1, P-2, P-3, P-4, P-7, P-8, P-9, P-11, P-12, P-13), DEVIATION 8 (P-5, P-6, P-10, P-14, P-15, P-16, P-25, P-27; all deliberate, each with its row), GAP 4 (P-17, P-18, P-19, P-24), CONFLICT 4 (P-20, P-22, P-23, P-26), UNCLEAR 1 (P-21). P-2 is MATCH in the spec; its code state (INTERIM only, deliberate, zero balance) is carried by P-26 and P-27.

## 8. Decision rows

Every non-MATCH point above already has a register row; this part adds none for them and proposes these:

- `[CRITICAL] T2-O1 The guarantee is conditional, and the product must say so — designer: silent on watching; superscalar.win (evidence) "Funds are always safe" with monthly liveness (register row 106) — ours: A1 to A7 (section 4); spec/exit.md 4.4 — options: (a) state the guarantee with its assumptions in 00 and in every user-facing promise; (b) state it unconditionally as the docs do — choice (a): a member who believes it is safe while offline longer than the watch interval and without a tower can lose its channel (D2-9) — revisit when the tower ships and W on mainnet is decided — code: none now; the UX text with the tower (Slice 2).`
- `[UNCLEAR] T2-O2 Which party "pays for" the exit when the payouts fire at E — designer: the LSP is "obligated to publish and pay for" the exit (1242/1 line 393) — ours: R pre-paid by the host in every payout (row 193), but rows 144 and 228 disagree on the shared payouts' fee — options: as row 194 — choice: none here; the stricter reading (the host pays, the member gets at least its capacity either way) is what the guarantee in section 4 relies on, and it holds under both rows — revisit at the owner's reading of row 144 — code: none.`
- `[OPTIONS] T2-O3 Words: host and member, not LSP and client — designer: LSP, client — ours: host, member (proto specs throughout) — options: designer's words; ours with a mapping — choice: ours, with the mapping in section 3 and the designer's word beside each quote — revisit never — code: none.`

## 9. Adversarial self-review

Checked against the designer and every owner decision; each point was looked for and the result is stated.

1. **Does any requirement here rely on the host?** No: 00-M1 to 00-M3 bind the member and are enforced by its own checks; section 5.3 says the host's INTERIM guards are policy only (row 102).
2. **Is design 2 overstated as built?** Every design-2 row in section 7 says "not coded", and section 4 says so at the guarantee. Today's code signs only INTERIM trees (`checks.c:373`) and refuses E = 0 (`checks.c:403`).
3. **Is INTERIM allowed a balance anywhere?** No (section 5.3, 00-M1, owner decision 1, row 187: before Slice 2).
4. **Does the guarantee hide the revoked-state risk after E?** No: A1 says "before and after E", citing row 222.
5. **Does the overview promise anything about mass expiry?** No: A2 says it is not bounded (row 14).
6. **Key handover:** not offered (P-16), as owner decision 3 Q4; the designer's offer is recorded as a deliberate deviation.
7. **Quotes:** every quote was checked against the raw posts fetched 2026-12-08; each is 15 words or fewer. P-20's quote of 1143/21 was fetched and checked too.
8. **Not checked:** 1242/2 (deposit insurance) was not re-read for this part; row 2a's reading is relied on. The register's rows 53 to 101 (P5 and lobby details) were read by title only; they bind INTERIM and the lobby, not the overview.
