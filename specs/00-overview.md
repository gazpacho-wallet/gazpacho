# 00 Overview: parties, words, the guarantee, and design 2

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 1 (part T2), 2026-12-08, `specs v0.1`; fix round 1 the same day (reviews rev161a, rev161b). Status: **proposed, for review; not in force.** The code follows `spec/` (the proto specs) until this part is approved. Layout, conformance words and traceability rules: `README.md`.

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

**Sockpuppets.** Every member's rules assume that every other member may be the host: "it should assume that `A` is a sockpuppet of the LSP" [D, 1242/1 line 261]. A protection that needs another member's honesty is no protection.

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
| **Capacity** | The member's channel output **less** the reserve P(R) that pays the channel payout's own fee and anchor: at least max(`channel_sat`, the member's own minimum). The channel output carries capacity + P(R); the channel payout pays exactly the capacity at E (`spec/terms.md` 4.4; `spec/exit.md` 5.9). In T1 at 0.1 sat/vB: output 100,253, P(R) 253, capacity 100,000 (`DESIGN-2-BUILD.md` 1.4, computed there and to be fixed by its vectors X10 to X14, piece B6). | "total channel capacity of that client" (1242/1 line 383) |
| **Balance** (b) | What the member owns in its channel now. Its balance plus pending incoming payments never exceed `channel_sat` (CH-14, `spec/channel.md` 7.2), so b ≤ capacity. | — |
| **E** | The end height: the factory's single absolute lock time. | the timeout, `nLockTime` of the tree |
| **Payout** | A transaction locked to E, signed with the tree, spending one shared output to the members under it, nothing to the host. The one on the funding output is the **distribution transaction**. | "alternate, `nLockTime`d transaction" (1242/1 line 351) |
| **Design 2** | The tree with payouts on every shared output and no host timeout (section 5). | inversion of timeout default (1143/26) |
| **INTERIM** | The tree of the current import: host-only timeouts below the root, no payouts. A **zero-balance legacy only** (section 5.3). | the original, LSP-favoured timeout tree (1143/1) |
| **Forcing** | The host publishes a silent member's path and its own latest co-signed commitment before E (H6). | the LSP "must initiate the unilateral exit itself" (1143/26 line 18) |
| **Leaving alone** | The member publishes its own path and its own latest commitment. | unilateral exit |
| **R** | The exit-fee rate pre-paid in every tree transaction and payout: term 32 `tree_feerate` (`spec/terms.md` 3, written r in 4.4), in sat/kvB, floor 100 (0.1 sat/vB). The owner made it a lobby term on which a member may require a floor (row 193, owner); until F1 and L1 rename it, R and term 32 are the same value. | — |
| **P2A**, **TRUC** | The keyless pay-to-anchor output on every tree transaction (240 sat), and version-3 transactions. | P2A, `nVersion=3` (1143/16) |
| **B**, **A**, **M**, **W** | Burial depth, per-transaction confirmation allowance, margin, the member's revocation window on the host's commitments (`spec/exit.md` 4.3). | — |
| **Held set** | The signed tree transactions on the member's path, its leaf transaction and every payout on its path: what it needs to leave or be paid without the host (`spec/safety-rule.md` 2, 11). | — |
| **Watch interval** | W − B − A − M: the longest time the member's wallet, its watcher and its towers may **all** be off (`spec/exit.md` 4.4). | — |
| **Zero-balance gate** | The member's own check that credits nothing in a factory that is not design 2 (`spec/safety-rule.md` 12; `spec/channel.md` CN-17). | — |
| **Counting copy** | An independent copy of the member's penalty data, acknowledged by a tower or the member's own cloud (row 151, owner). This part proposes that it must also hold the member's **held set** before a credit (A8; T2-S1). | — |
| `UNPROTECTED_MAX` | The largest balance a member holds before a counting copy has acknowledged its penalty data (row 151, owner). | — |
| **Exposure** | A record, saved before a partial signature is released, of what that signature could complete (`spec/signing-round.md` 8). | — |

## 4. The guarantee, on one page

**The guarantee.** In a design-2 factory, a member can always get **at least its balance b**, without the host's cooperation, whether the host is honest, gone or hostile, **provided assumptions A1 to A8 hold**. It need not act before E for that, beyond what A1 and A7 ask.

**At E it may get more, but that is not guaranteed.** From block E + 1 the member's payouts pay it up to **its capacity** from any shared output on its path that is still unspent, **if they confirm before the host's competing spends.** The tree transactions carry no lock time, so the host can still publish them after E: the next kickoff against a tree payout, the leaf kickoff (whose output has no payout), the leaf transaction, and then its latest commitment against the channel payout. Each is a fee race from E + 1 (`spec/exit.md` H-2, 5.8, 6.7). Whoever wins, the member keeps at least b: the host's latest commitment pays it b, and a revoked one is answered by the penalty (A1). The designer says a host that does not force in time "risks loss of all funds" (1143/26 line 18); he does not say that nothing else can spend the outputs after E.

**Fees.** R is pre-paid by the host in every tree transaction and payout (row 193, owner). Above R the member pays:
- on paths it starts itself (leaving alone);
- when it chooses to bump a payout, which already pays it at least b;
- when the host published part of its path and stopped where no payout exists (the leaf kickoff's output: only the member's pre-signed leaf transaction moves it on), if the member wants it confirmed during a fee spike;
- the fees `spec/channel.md` 6.1 takes from in-flight payment values and from the member's own sweeps, also on a commitment the host published.

Sources: [D] "sign an `nLockTime`d transaction that sends the funds to the clients" (1143/26 line 11); "The LSP is thus obligated to publish *and pay for* the unilateral exit" (1242/1 line 393); "Standard Poon-Dryja mechanisms then ensure that the LSP publishes its ***latest***" (1242/1 line 442). [P] `spec/exit.md` 0, 1.2, 4.4, 6.1, H-2; `DESIGN-2-BUILD.md` 1.5 "Worst case for the member". [O] owner decision 1 (2026-12-03, owner); rows 1 and 193 (owner); 2a (accepted). [C] **not coded**: today's code signs only INTERIM trees (`core/tree/checks.c:373` refuses any proposal with a distribution), so no member can hold a balance and the guarantee has nothing to protect yet.

**The assumptions, and who bears each if it fails:**

| # | Assumption | If it fails | Bound | Sources |
|---|---|---|---|---|
| A1 | **Something holding the member's penalty file runs at least once per watch interval**, before and after E, until the channel output is spent by a payout or the current commitment: the wallet, its locked watcher, or a tower. | The member can lose **up to the whole channel** to a revoked host commitment (path D2-9). | W − B − A − M blocks: 121 on signet; about 1,990 at W = 2,016. | [P] `exit.md` 4.4, X-4; [O] rows 106, 156, 222 (proposed; 222: "The watch interval does not end at E"); [D] silent on towers |
| A2 | **Transactions confirm within their allowances**: a fee rate at or above R gets in, or someone bumps through P2A within A blocks. | Delay; for a payment in flight past `go_on_chain_by(h)`, the payment; **for a penalty not confirmed by `penalty_send_by`, up to the whole channel** (O-1). Delay alone never costs the balance at E: an unspent output keeps its payout, and the host's own spends pay at least b. | Mass expiry under full blocks is **not bounded** (row 14, open). | [P] `exit.md` 5, X-2, O-1, CH-5; [O] row 14 (open), row 193 (owner) |
| A3 | **The member ran its own checks before signing**: it holds the whole signed tree and every payout on its path, rebuilt byte for byte, before it acks (C11), and the funding is buried B deep in its own view. | Nothing it signs is credited (fail closed). | — | [P] `safety-rule.md` C1, C5, C8, C11; [O] row 2d (owner, Q1), row 30 (proposed) |
| A4 | **No reorganisation deeper than B after burial**, and the host does not double-spend a buried funding. | Everything received in that factory (path C-9). Detection only. | B (3 signet, 6 proposed). | [P] `exit.md` C-9, `safety-rule.md` 11 |
| A5 | **The member's chain view is honest**: burial and spends are counted from its trusted view, not from one possibly lying server. | A false burial or a missed spend. | — | [P] `exit.md` 4.5, 4.6; [O] rows 20, 26 (open) |
| A6 | **The member's penalty data has a copy the host does not control** before the balance exceeds `UNPROTECTED_MAX`. | After a restore from a stale copy, a revoked state the host can publish. | `UNPROTECTED_MAX`. | [O] row 151 (owner, 2026-12-07) |
| A7 | **For payments in flight**, the member (or its watcher with the secret) is on line by `go_on_chain_by(h)`. | That payment. | `UNPROTECTED_MAX` unprotected in flight. | [D] "participants ***MUST*** drop the construction onchain" (1143/16 line 140); [P] `exit.md` P-1, 4.4; [O] row 206 (plan recommendation) |
| A8 | **For every factory in which the member holds a balance, its held set has a copy the host does not control**, acknowledged before the first credit there. | After a restore that lacks a factory's held set (a factory joined after the backup), the member cannot publish its leaf transaction or its payouts. Once the host has put the leaf kickoff (or the leaf transaction) on chain, the member's capacity and balance there depend on the host handing them back. | Proposed: nothing above zero balance in a factory until a copy holds its held set (T2-S1 option a). **Until that is in force, this case is not covered.** | [P] `safety-rule.md` 11, R7; `exit.md` 6.7 item 5, open point 10; `watchtower.md` 2.4 (backup blobs carry penalty data only); `docs/design-2026-12/BACKUPS.md`; [O] row 159 (proposed); T2-S1 (`state-machines.md` 8) |

**What the guarantee does not cover:** the member's own loss of its words and every copy; a member who publishes a revoked state of its own (the host's penalty, O-2); a balance in an INTERIM factory, which the member's gate never allows (section 5.3); the A8 case until T2-S1 is in force; the capacity above b at E, which is a fee race; fees above R in the cases listed under "Fees"; and the host's money. The host can lose its whole funding to payouts if it does nothing; that is the design's incentive, "the LSP always has something to lose at the timeout" (1242/1 line 386). The designer states it assuming "the clients do impose a minimum reserve on the LSP" (same line), and Gazpacho's member does: the host keeps at least max(P(r), 330) plus fees on both commitments (`spec/channel.md` 7.1; OV-28).

**"Online once a month".** superscalar.win promises it; the designer's posts do not; under Gazpacho's channel it holds **only with a tower** (A1). The product MUST say so to the person (rows 106, 156, proposed; GAP, section 7 point OV-19).

## 5. Design 2 is the model

### 5.1 What it is

Every shared output of the tree carries, beside the pre-signed transaction that spends it in normal operation, **a payout locked to E that pays the members under it and nothing to the host**, signed in the same round that creates the tree. There is no host timeout anywhere: "we should use the \"inversion of timeout default\" technique in actual implementations" (1242/1 line 615). Consequences:

- **From E + 1 the members can claim every shared output still unspent, without the host**, racing the host's pre-signed tree transactions and its latest commitment (section 4). The host has no path that pays itself from a shared output except the spare liquidity's relative delay and, as in every Lightning channel, a revoked commitment that the penalty answers (`DESIGN-2-BUILD.md` 1.3). The host's pre-signed spends after E move value down the tree toward the member's channel; they pay the host only through its latest commitment, after the member's b.
- **The host carries the exit.** To recover its liquidity from a silent member it must publish that member's path and its own latest co-signed commitment before E, starting at `host_spare_by(m)` (H6; `spec/exit.md` 4.4).
- **A member owed nothing still publishes its payouts at E**, so that the host's risk is real ("honest wallets that skip it would hand the host design 1 back", `spec/exit.md` 6.1).

The transactions, their lock times, nSequence values, signers and the sat accounting for the signet vector T1-4 are in `DESIGN-2-BUILD.md` 1.2 to 1.5; they move into L1 and L5 of this set.

### 5.2 Who can spend each shared output

| Output | Before E | From block E + 1 | The host alone, ever |
|---|---|---|---|
| Funding | root kickoff; a close every signer signs | also the distribution transaction | never |
| Kickoff output into a child kickoff | the child kickoff | also its tree payout | never |
| Leaf kickoff output into the leaf transaction | the leaf transaction | the same; **no payout** (row 2d, owner Q1; row 30, proposed) | never |
| Channel output | the host's commitment (latest, or a revoked one), the member's commitment | also the channel payout | never, except a revoked commitment, answered by the penalty |
| Spare liquidity | everyone in the leaf | also the spare payout | after `S_spare` blocks |

Source: `DESIGN-2-BUILD.md` 1.3 (a design note, merged in PR #158). "From block E + 1" lists what **also** becomes valid; the "Before E" spends stay valid after E, so every cell of that column is a race (section 4).

### 5.3 INTERIM: a zero-balance legacy

The current import builds INTERIM trees: host-only timeouts below the root, no payouts [C: `core/tree/import/tree_import.c:117` sets the import's `cltv_timeout` to the end height]. This is the designer's original, host-favoured model **below the root** (his original also has `L & CLTV` on the funding outpoint, which INTERIM does not, `spec/exit.md` 3.2), where "the LSP only needs to perform a simple single-input transaction to recover the funds" (1143/1 line 171). Under it, the host takes every unspent output at its timeout, so a member balance there would be the host's to take.

**The member:**
1. **00-M1.** MUST NOT credit any balance in a factory whose design-2 profile it has not derived from its own held tree and payouts (the zero-balance gate). The profile is never taken from a slice flag, from the host, or from payout presence alone. Sources: [D] 1242/1 line 615; [P] `safety-rule.md` 12, `channel.md` CN-17, `exit.md` 1.2; [O] owner decision 1 (owner); row 102 (tentative); rows 17, 154, 187, 223 (proposed; 223: keep the gate as the design-2 re-check); [C] **not coded** (row 154). Class: MATCH (designer), with an open CRITICAL on code (row 154).
2. **00-M2.** On a factory that already holds a balance and then fails the gate (a builder change, a damaged record, a restore), MUST fail closed: credit nothing more, never lower what it is owed, raise `gate_failed`, and leave by its held path. Sources: [D] silent; [P] `safety-rule.md` 12, `channel.md` CN-18; [O] row 35 (taken by the coordinator: proposed); [C] not coded. Class: MATCH (ours; designer silent).
3. **00-M3.** MAY take part in INTERIM factories at zero balance (Slice 1, 1.5), and its wallet MUST leave by `leave_by` on an INTERIM tree whatever the host does. Sources: [P] `exit.md` 1.2, 6.1 `deadline`; [O] row 1 (owner), row 102 (tentative). Class: DEVIATION from the designer's final position, deliberate (owner decision 1), harmless because nothing is owed.

**The host:** host-side INTERIM guards (H15's hold, the fail-closed owed snapshot) are host policy and **never** member protection (row 102, tentative).

**When design 2 is required:** before **any** member holds a balance, so before Slice 2's first payment (owner decision 1; row 187, proposed, takes the stricter of "before any balance" and the tracker's "before Slice 3"; row 205).

## 6. Scope by release

| | 1.0.0 (Slices 1 to 3 and the watchtower) | 1.1.0 and later |
|---|---|---|
| Tree | advanceless: every interior node a fixed kickoff, no Decker-Wattenhofer layer (owner decision 9; row 116, proposed, records it) | timed layers, in-place refresh only behind one (row 128, proposed) |
| Leaf | one member per leaf (K = 1), one state, no sales (owner decisions 5, 9; rows 124, 125, proposed) | pseudo-Spilman chain steps and liquidity sales; stock-output chaining as the designer (row 125, proposed); no sale until the chain-continuation deadline and the poison question are specified (rows 181, 182, proposed) |
| Channel | Poon-Dryja, simple taproot, in Lightning's message flow; members only send and receive | — |
| End | design 2 payouts on every shared output; the host's forced exit; leaving alone | — |
| Cooperative exits | rotation (laddering, pulled forward, row 137, tentative); friendly close with laddering (row 220, proposed) | — |
| Key handover | **none** (owner decision 3, Q4; rows 4, 25, owner; row 177, proposed) | only with a reviewed SIP and X-6's conditions |
| Tower | key-less, before Slice 2 (row 152, owner; row 204, owner's call on the exact order) | payouts on the tower (row 221, proposed) |

## 7. Every point, classified

One row per point the designer makes that this overview relies on. "Code" says what the code does today at `68f9b13`. Register rows carry their status (`README.md` 3): owner, accepted, tentative, or proposed (any coordinator, builder or plan recommendation). IDs are `OV-n`, so they do not collide with `spec/exit.md`'s path P-1.

| # | Point | Designer [D] | Ours [P]/[O] | Code [C] | Class |
|---|---|---|---|---|---|
| OV-1 | The host must not be able to steal | "We must ensure that the LSP cannot steal funds" (1143/1 line 12) | the trust principle (owner, 2026-12-07); `safety-rule.md` 1 | members check every byte before signing (`core/tree/checks.c`) | MATCH |
| OV-2 | The timeout must not favour the host | "does not actually need to have the timeout default to the LSP" (1143/26 line 7); "use the … technique in actual implementations" (1242/1 line 615) | design 2, owner decision 1 (owner); `exit.md` 1.2 | INTERIM only (`tree_import.c:117`; `checks.c:373` refuses payouts) | MATCH in the spec; the code's state is OV-26 and OV-27 |
| OV-3 | A payout on each output of the tree | "at each transaction output of the tree, an alternate, `nLockTime`d transaction" (1242/1 line 351) | every shared output except the leaf kickoff's output into the leaf (row 2d, owner Q1; rows 30, 37, proposed) | not coded | MATCH. The designer's kickoff outputs "do not need the timeout branch" (1242/1 line 692) because the next *state* transaction, which carries the timeout, must consume them. In the advanceless tree the leaf transaction plays that state role, and its outputs (channel, spare) carry payouts |
| OV-4 | Each payout pays the channel capacity | "equal to the total channel capacity of that client" (1242/1 line 383) | the channel output carries capacity + P(R); the channel payout pays the capacity (`terms.md` 4.4, `exit.md` 5.9; row 2a, accepted; row 16, open) | not coded | MATCH |
| OV-5 | The host's stock is split among the clients | "split evenly among all clients" (1143/26 line 14), said of the alternate transaction at each node output (lines 11-14) | split among the members under each output (`exit.md` 3.3) | not coded | MATCH: each node output's alternate transaction can pay only the clients under it. Row 216 (proposed) recorded this as a deviation; T2-O5 proposes withdrawing it |
| OV-6 | Payouts pay "the clients" | "sends the funds to the clients" (1143/26 line 11) | to the member's payout script, not its factory key (`exit.md` 3.4, a decision "pending the owner's confirmation"; row 214, proposed) | not coded | DEVIATION, proposed (row 214): a restore from words must find the coins |
| OV-7 | Signed with the tree | "signed at the same setup stage that creates the tree nodes" (1242/1 line 384) | creation round, same tier as the tree (`exit.md` 3.3) | not coded | MATCH |
| OV-8 | The host must force exits and pay | "the LSP ***must*** initiate the unilateral exit itself, *and* pay" (1143/26 line 18) | H6, `host_spare_by` (`exit.md` 4.4; rows 2b, 2c, accepted) | not coded (the P5 recovery is INTERIM only) | MATCH |
| OV-9 | Clients bump their own payouts | "they can trivially fee-bump this alternate timeout transaction" (1143/26 line 16) | anyone holding a payout publishes; the payee pays above R (row 193, owner; row 219, proposed) | not coded | MATCH |
| OV-10 | Fees pre-paid in the tree | state tx "has 0 fee, and has a P2A output" (1143/16 lines 256-257) | R pre-paid by the host, term 32, default 0.1 sat/vB, plus P2A (row 193, owner) | `GZ_CHK_C8_FEE_RULE`, `C8_FEE_CEILING` (`checks.c:22`) | DEVIATION, deliberate (row 193, owner): a coinless member is never stuck at 0 fee |
| OV-11 | The latest commitment is enforced by Poon-Dryja | "Standard Poon-Dryja mechanisms then ensure that the LSP publishes its ***latest***" (1242/1 line 442) | penalties within W; the watch interval does not end at E (row 222, proposed) | no channel engine (`core/exit/include/gazpacho/exit_engine.h:216`) | MATCH, with the GAP of OV-19 |
| OV-12 | HTLCs force an on-chain drop when time runs short | "participants ***MUST*** drop the construction onchain" (1143/16 line 140) | `go_on_chain_by(h)` (`exit.md` 4.4, P-1); in Slice 2 (row 206, plan recommendation) | not coded | MATCH |
| OV-13 | Any other client may be the host | "it should assume that `A` is a sockpuppet of the LSP" (1242/1 line 261) | every member check stands alone (`safety-rule.md` 1) | `checks.c` | MATCH |
| OV-14 | Decker-Wattenhofer interior layers | the construction is "timeout-tree-structured Decker-Wattenhofer" (1143/1 line 21) | advanceless 1.0.0 (owner decision 9; row 116, proposed, records it) | `GZ_CHK_C8_FIXED_LEVELS` (`checks.c:22`) | DEVIATION, deliberate (owner decision 9) |
| OV-15 | Pseudo-Spilman chained leaf states and sales | "the mechanism *chains* new state on top of old state" (1242/1 line 500) | one state per leaf in 1.0.0 (owner decisions 5, 9; row 124, proposed); stock-output chaining later (row 125, proposed) | creation only | DEVIATION in 1.0.0, deliberate (owner decisions 5, 9); GAP for 1.1.0 (rows 181, 182, proposed) |
| OV-16 | Assisted exit by key handover | "exchanges the client private key used in the tree for onchain funds" (1143/26 line 20) | none in 1.0 (rows 4, 25, owner Q4; row 177, proposed) | none | DEVIATION, deliberate (owner Q4) |
| OV-17 | Cooperative exit by signature to the host | "puts the transaction outputs along the path … to an output controlled solely by the LSP" (1242/1 line 396) | friendly close with laddering (row 220, proposed) | none | GAP, planned |
| OV-18 | Laddering | "a ladder of term deposits in traditional finance" (1242/1 line 868) | design note only (`docs/design-2026-12/LADDERING-DESIGN.md`); pulled forward (row 137, tentative) | none | GAP, planned |
| OV-19 | Watching revoked states while offline | silent; clients' "onlineness … can be reasonably high" (1143/1 line 17) | A1; the tower before Slice 2 (row 152, owner); before balances above the cap (rows 106, 156, 222, proposed) | no tower code | GAP, [CRITICAL] (rows 156, 222) |
| OV-20 | Several pre-signed fee rates for client commitments | "use multiple versions with various feerates" for the client side (1143/21 line 27) | one rate (owner decision 3; row 218, proposed, records the conflict) | none | CONFLICT between the designer and an owner decision |
| OV-21 | "recover … via the timeout branch" in the laddering text | 1242/1 line 868 | read as design 1's leftover (row 225, proposed) | — | UNCLEAR (row 225) |
| OV-22 | Who pays the shared payouts' fee at E | "The LSP is thus obligated to publish *and pay for*" (1242/1 line 393) | from the members' windfall (`exit.md` 5.9 (c); row 228, proposed) against "the host pays" (row 144, tentative) | not coded | CONFLICT between rows 144 and 228 (row 194, proposed) |
| OV-23 | Penalties as ladders of pre-signed rungs | silent | `exit.md` CH-5, CH-17, `channel.md` 10.3 against owner decision 3 | none | CONFLICT between the proto spec and an owner decision (row 209, owner's call, unanswered) |
| OV-24 | A host that restores or loses its data | silent | mirror the member's rules (rows 183, 224, proposed; H22 in `DESIGN-2-BUILD.md` 3.1, SR-10, proposed) | none | GAP |
| OV-25 | Multiple clients per leaf | "The major advantage of this wide leaf" (1143/16 line 129) | K = 1 (owner decision 9) | `GZ_CHK_C8_K` (`checks.c:19`) | DEVIATION, deliberate (owner decision 9) |
| OV-26 | The zero-balance gate exists in code before a channel | — (ours) | owner decision 1; row 102 (tentative); rows 17, 154 (proposed) | **not coded**; harmless today only because no channel engine exists | CONFLICT between owner decision 1 and the code's readiness; [CRITICAL] row 154 |
| OV-27 | A design-2 tree built with the builder's end height 0 | "we should use the \"inversion of timeout default\" technique in actual implementations" (1242/1 line 615) | D2B-2 (row 212, proposed) | `checks.c:403` refuses E = 0 (`GZ_CHK_C8_END_ZERO`) | DEVIATION in code until design 2 is built, by plan; proposed (row 212) |
| OV-28 | The host's incentive needs a reserve the clients impose on it | "the clients do impose a minimum reserve on the LSP" (1242/1 line 386); each node output includes "any channel reserve imposed by clients on the LSP" (1143/26 line 15) | the host keeps at least max(P(r), 330) plus fees on both commitments; the member has no reserve (`channel.md` 7.1, CH-14) | no channel engine | MATCH |

**Counts (28 points):** MATCH 12 (OV-1, OV-2, OV-3, OV-4, OV-5, OV-7, OV-8, OV-9, OV-11, OV-12, OV-13, OV-28), DEVIATION 7 (OV-10, OV-14, OV-15, OV-16, OV-25 deliberate, each on an owner decision; OV-6, OV-27 proposed), GAP 4 (OV-17, OV-18, OV-19, OV-24), CONFLICT 4 (OV-20, OV-22, OV-23, OV-26), UNCLEAR 1 (OV-21). OV-2 is MATCH in the spec; the code's state is carried by OV-26 and OV-27.

## 8. Decision rows

Every non-MATCH point above already has a register row; this part proposes these:

- `[CRITICAL] T2-O1 The guarantee is conditional, and the product must say so — designer: silent on watching; superscalar.win (evidence) "Funds are always safe" with monthly liveness (row 106, proposed) — ours: A1 to A8 (section 4); spec/exit.md 4.4 — options: (a) state the guarantee with its assumptions in 00 and in every user-facing promise; (b) state it unconditionally as the docs do — choice (a): a member who believes it is safe while offline longer than the watch interval and without a tower can lose its channel (D2-9), and a member restored without a held set depends on the host (A8) — revisit when the tower ships and the value of W for real funds is decided — code: none now; the UX text with the tower (Slice 2).`
- `[UNCLEAR] T2-O2 Which party "pays for" the exit when the payouts fire at E — designer: the LSP is "obligated to publish and pay for" the exit (1242/1 line 393) — ours: R pre-paid by the host in every payout (row 193, owner), but rows 144 (tentative) and 228 (proposed) disagree on the shared payouts' fee — options: as row 194 — choice: none here; the guarantee promises only b, which holds under both rows — revisit at the owner's reading of row 144 — code: none.`
- `[OPTIONS] T2-O3 Words: host and member, not LSP and client — designer: LSP, client — ours: host, member (proto specs throughout) — options: the designer's words; ours with a mapping — choice: ours, with the mapping in section 3 and the designer's word beside each quote — revisit never — code: none.`
- `[UNCLEAR] T2-O4 Capacity at E against the host's fee race after E (rev161b M1) — designer: a host that does not force "risks loss of all funds" (1143/26 line 18); silent on spends after E — ours: spec/exit.md H-2 and 6.7 already call it a race — options: promise the capacity; promise b and describe the capacity as a race outcome — choice: promise b, fail closed in what users are told — revisit if tree transactions ever carry a lock time or delay that stops the host's spends after E — code: none.`
- `[UNCLEAR] T2-O5 Row 216 reads as a match — designer: each node output's alternate transaction pays its own clients (1143/26 lines 11-14) — ours: row 216 (proposed) records "split within the subtree" as a deviation — options: keep the deviation; reclassify — choice: reclassify as MATCH (OV-5) and propose withdrawing row 216 — revisit if the designer says the stock of one output should reach clients outside it — code: none.`

## 9. Adversarial self-review

Checked against the designer and every owner decision; each point was looked for and the result is stated.

1. **Does any requirement here rely on the host?** The requirements (00-M1 to 00-M3) bind the member and are enforced by its own checks; section 5.3 says the host's INTERIM guards are policy only (row 102, tentative). **The guarantee did, in one case the first draft missed:** a restore without a factory's held set. Fix round 1 made it assumption A8, with T2-S1 as the proposed fix (rev161a M4, rev161b M2).
2. **Is design 2 overstated as built?** Every design-2 row in section 7 says "not coded", and section 4 says so at the guarantee. Today's code signs only INTERIM trees (`checks.c:373`) and refuses E = 0 (`checks.c:403`).
3. **Is INTERIM allowed a balance anywhere?** No (section 5.3, 00-M1, owner decision 1, row 187: before Slice 2).
4. **Does the guarantee hide the revoked-state risk after E?** No: A1 says "before and after E", citing row 222.
5. **Does the overview promise anything about mass expiry?** No: A2 says it is not bounded (row 14, open).
6. **Key handover:** not offered (OV-16), as owner decision 3 Q4; the designer's offer is recorded as a deliberate deviation.
7. **Quotes:** every quote was checked against the raw posts fetched 2026-12-08; each is 15 words or fewer. OV-20's quote of 1143/21 was fetched and checked too. Fix round 1 replaced a paraphrase shown as a quote (OV-27) and shortened a 16-word quote (section 2).
8. **Capacity:** fix round 1 corrected its definition (rev161a H1): capacity is the channel output less P(R), not plus it; and the guarantee no longer promises the capacity at E, only b (rev161b M1).
9. **Not checked:** 1242/2 (deposit insurance) was not re-read for this part; row 2a's reading is relied on. The register's rows 53 to 101 (P5 and lobby details) were read by title only; they bind INTERIM and the lobby, not the overview.
