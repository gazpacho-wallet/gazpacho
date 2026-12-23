# 02 Paths: every path, with sat-exact accounting and the worst case for each party

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 1 (part T3), 2026-12-08, `specs v0.2`. Status: **proposed, for review; not in force.** Hand-kept, **to be generated** as X2 (`README.md` 1) once the catalogue exists. Layout, marks, conformance words and traceability: `README.md`; parties and words: `00-overview.md`; states: `state-machines.md`; the transactions every path uses, their sizes, fees and vectors: `03-transactions.md`.

**What this is.** Every path a factory, a member, the host or a tower can take, from creation to the last satoshi: its steps, who acts and pays, its deadlines, how it ends, and **where every satoshi of the funding goes**, with the worst case for each party. Paths still undecided are marked **OPEN** with the owner question that decides them.

**Sources, pinned.** `spec/` at `origin/main` `927dde6` (identical, for `spec/`, to T2's base `e6eff85`); the open spec PRs #167 (`d2-s4`, `6feb7cd`) and #176 (`channel-a5g`, `b68febd`) and the open code PR #175 (`d2-b4`, `43fec22`) are **evidence only** until merged, and are cited as such. The designer's posts are T2's first-hand copies, fetched 2026-12-08 (`delvingbitcoin.org/raw/1143/1`, `/1143/16`, `/1143/21`, `/1143/26`, `/1242/1`); line numbers are of those copies. The path audit of 2026-12-07 (94 paths) seeds the catalogue; `docs/design-2026-12/DESIGN-2-BUILD.md` 1.4 and 1.5 give design 2's accounting; `docs/design-2026-12/EXIT-FEES.md` the fees; superscalar.win (the copy of 2026-12-06) is evidence only.

## Contents

1. [Conventions](#1-conventions)
2. [Designer's position](#2-designers-position)
3. [The money in a factory](#3-the-money-in-a-factory)
4. [The paths](#4-the-paths)
5. [Worst case, per party](#5-worst-case-per-party)
6. [Requirements, by actor](#6-requirements-by-actor)
7. [Rationale](#7-rationale)
8. [Enforced versus assumed](#8-enforced-versus-assumed)
9. [Attacks](#9-attacks)
10. [Tests and model coverage](#10-tests-and-model-coverage)
11. [Open items and decisions](#11-open-items-and-decisions)

This part is a cross-cut, not a layer: it uses the layer template's sections (`README.md` 2) where they apply, and its section 4 is what each layer's section 7 will cite by ID.

## 1. Conventions

### 1.1 Path IDs and status

**IDs.** `PA-<group><n>`, never reused: `CR` creation, `END` normal ends, `HOST` the host's actions and recovery, `LEAVE` a member leaving alone, `OLD` old states, `PAY` payments in flight, `PS` pseudo-Spilman advances and sales (1.1.0), `LAD` laddering, `FAIL` failures (chain, fees, restore, towers, several factories, the host's data). Each row names the proto-spec path (`exit.md` §7: C-1 … X-8) and the path-audit row (PS-n, L-n, TB-n, MF-n, HX-n) it replaces, so nothing is counted twice (README 5.4).

**Status.** As `exit.md` 7 and the path audit: **S** specified (every step, transaction and amount has a rule), **G** gaps (some rule missing, named), **N** not specified, **N\*** designed in a note but in no spec (laddering, row 188, proposed), and **OPEN** where the missing rule is the owner's call (named question).

**Classes.** MATCH, DEVIATION, GAP, CONFLICT as `README.md` 6. Every non-MATCH has a decision row (section 11).

### 1.2 Symbols

| Symbol | Meaning | T1 value |
|---|---|---|
| R | The exit-fee rate, term 32, sat/kvB; every pre-signed transaction pays ⌈R × its size / 1000⌉ | 100 (0.1 sat/vB) |
| r | The market rate a party pays above R, by a child | planning rate 10,000 (10 sat/vB) |
| P(R) | The payout reserve, ⌈R × 125 / 1000⌉ + 240 (`terms.md` 4.4) | 253 |
| c | The channel output = the **payout capacity** = `channel_sat` + P(R) | 100,253 |
| cap | The member's **capacity** = c − P(R) = `channel_sat`; the balance cap (CH-14, `channel.md` 7.2) | 100,000 |
| s | The spare-liquidity output (equal split of the leaf: s = c in symmetric shapes) | 100,253 |
| b | The member's balance on its latest commitment; b ≤ cap | worked: 30,000 |
| b_old | The member's balance in a revoked host commitment | worked: 10,000 |
| V_fund | The funding amount = R(root) (`terms.md` 4.2) | 804,835 (T1-4) |
| E, E_wd, W, B, A, M, S_spare | `exit.md` 2 and 4.3 | signet: B 3, A 6, M 14, W 144, S_spare 144 |

### 1.3 How a path is accounted

Every path ends with an **accounting line**: what each party ends with, the pre-signed **fees** (the host's, inside the funding), and the **anchors** (each 240-sat P2A, or the member commitment's 330-sat keyed anchor), **summing to the funding amount** (or, for a path confined to one channel, to the channel output). Fees **above R**, paid by children from coins outside the funding, are listed separately with who pays them. A host's own output (its `to_local`, a spare it sweeps by the CSV leaf) is counted at full value to the host; its sweep fee is the host's.

The **worked factory** is **T1-4**: T1's terms at 4 members (two depth-1 fixed kickoffs, four one-member pseudo-Spilman leaves, D = 2), R = 100, member m1 with b = 30,000 and the others at 0 unless said. Every figure is from vector **AC4** (`tools/spec-vectors.py` section AC, added by this part), which asserts that each ledger sums to the funding. **AC are amounts only**; the bytes and txids of the same transactions are vectors X10 to X14, still owed (DESIGN-2-BUILD piece B6). The amounts agree with the design-2 builder of PR #175 (`tests/tree/test_tree_d2.c:526-573` at `43fec22`, evidence only).

## 2. Designer's position

Quotes are at most 15 words, from the copies named above. superscalar.win is quoted as evidence only (route and line of the local copy).

| # | The designer (route, line, quote) | Ours (spec, code, this part) | Class | Decision |
|---|---|---|---|---|
| PA-D1 | "We must ensure that the LSP cannot steal funds" (1143/1 line 12) | Every path of section 4 ends with the member at **≥ b**, less only fees above R on paths it starts or is left to (PA-LEAVE1, PA-END3) and payments inside `UNPROTECTED_MAX` (PA-PAY1), except where an assumption of `00-overview.md` 4 fails (A1: PA-OLD1, PA-FAIL4; A4: PA-CR9; A8: PA-FAIL7), where a restore finds no counting copy (PA-FAIL5), where the member cheats (PA-OLD2), or in 1.1.0 (PA-PS4) | MATCH | — |
| PA-D2 | "The transaction distributes the funds among the clients, without any funds going to the LSP." (1242/1 line 332) | The distribution transaction and every payout pay the host nothing (`exit.md` 3.1; AC2, AC4: "host 0" in PA-END1 to PA-END3) | MATCH | — |
| PA-D3 | "equal to the total channel capacity of that client with the LSP" (1242/1 line 383) | Every tree payout and the distribution pay at least c; the channel payout pays exactly `channel_sat` at R = 100 (AC2) | MATCH | — |
| PA-D4 | the liquidity stock "split evenly among all clients" (1143/26 line 14) | Split among the members under the spent output (the designer's own diagram, 1242/1 lines 351-380; #508) | MATCH with the diagram | row 216 (D2B-6, proposed) |
| PA-D5 | "The LSP is thus obligated to publish *and pay for* the unilateral exit" (1242/1 line 393), resting on "the LSP always has something to lose at the timeout" (line 386) | The host forces or loses (PA-HOST1, PA-HOST4, PA-END8); but where it publishes a member's path to the leaf kickoff and leaves, the member pays C_E above R (PA-END3) | GAP | row D2B-21 (proposed; #167 CH-2) |
| PA-D6 | Clients "can trivially fee-bump this alternate timeout transaction to any level" (1143/26 line 16) | True of every payout (a child on the member's own output, 111 vB). **Not** of the leaf transaction, which has no payout on its input and no member output: its child is P2A + a wallet coin, 153 vB (vector X7) | MATCH for payouts; CONFLICT internal for the cost shown (T3-2) | T3-2 |
| PA-D7 | Cooperative exit to "an output controlled solely by the LSP" (1242/1 line 396) | The friendly close (PA-END4) has no message (purpose 4); the host recovers by forcing everyone otherwise (PA-HOST4) | GAP | row 220 (D2B-11, proposed) |
| PA-D8 | "Standard Poon-Dryja mechanisms then ensure that the LSP publishes its ***latest***" (1242/1 line 442) | H19's co-signed host commitment (PA-HOST1, PA-HOST2); every revoked one answered by the penalty only (PA-OLD1); watching never ends at E | MATCH; CRITICAL for watching | row 222 (D2B-13, proposed) |
| PA-D9 | "a fee for the kickoff transaction that is reasonable for most times" (1242/1 line 701) | R, a lobby term the member checks, with its own floor (row 193, owner) | MATCH | — |
| PA-D10 | "the LSP ***must*** initiate the unilateral exit itself, *and* pay" (1143/26 line 18) | H6 forcing from `host_spare_by`; above R the host's child (row 193; EXIT-FEES 7) | MATCH | — |
| PA-D11 | "instead of *replacing* old state, the mechanism *chains* new state on top of old state" (1242/1 line 500); each step gets "an `nLockTime`d transaction that redistributes that output to the clients" (line 802) | No sale or chain step in 1.0.0 (owner decision 9); PA-PS1 to PA-PS14 are N | GAP (1.1.0) | rows 124, 125; path-audit CRITICALs (PA-PS4, PA-PS6) |
| PA-D12 | Laddering of term deposits; "The longer the dying period, the more extra funds the LSP has to dedicate" (1242/1 line 899) | `LADDERING-DESIGN.md` only; PA-END6 and PA-LAD2 to PA-LAD16 are N\* | GAP | row 137 (tentative), row 188 (proposed); OPEN |
| PA-D13 | The host recovers "from the terminating mechanism via the timeout branch" (1242/1 line 868) | No timeout branch exists under design 2 (line 615); the host recovers by a close, a rotation or forcing (PA-HOST4) | UNCLEAR (the designer's leftover) | row 225 (D2B-17, proposed) |
| PA-D14 | For the client's commitment, "use multiple versions with various feerates" (1143/21 line 27) | One rate on every pre-signed transaction (owner decision 3); penalties one rung until Q1/Q2 | CONFLICT | rows 209, 218; OPEN |
| PA-D15 | When a payment runs short, participants "***MUST*** drop the construction onchain" (1143/16 line 140) | The member goes on chain only for an incoming payment whose secret it released (PA-PAY1) | DEVIATION, proposed | S2-D16 (Slice 2 plan) |
| PA-D16 | `B` can "put a few units into an onchain UTXO that it holds in reserve" (1242/1 line 263) | An optional member fee coin (owner decision 6); never required | MATCH | — |
| PA-D17 | "the LSP has to unilaterally close \"early\"" (1143/21 line 7) | E placed `host_spare_by` after the wind-down (owner 2b, 2c) | MATCH | — |
| PA-W1 | superscalar.win, evidence: "Client misses dying period and never returns" → "LSP (via CLTV timeout path)" (`#how-it-works/force-close`, copy line 2345) | No host timeout path in a design-2 factory; the member is paid at E (PA-END1 to PA-END3) | DEVIATION from the docs, deliberate (owner decision 1); MATCH with 1242/1 line 615 | — |
| PA-W2 | superscalar.win, evidence: the redistribution "each = (L-stock amount − fee) / n_clients" on a **stale** leaf state (`#core-concepts/l-stock-redistribution`, copy line 128) | No poison on chained steps; a chained ancestor is not stale (PA-PS6) | CONFLICT with the docs (1.1.0) | path-audit CRITICAL, carried as T3-8 |

*Pending under the release gates* (`spec/channel.md` NF-0; job spec359, 2026-12-23): wherever this part bounds a member's loss by "payments inside `UNPROTECTED_MAX`" (PA-D1, PA-PAY1 and the member rows of the worst-case table), an incoming payment below its protection level is instead counted in E_rel, one released payment per channel at a time, and the ceiling per channel and incident is `spec/channel.md` NF-1; `UNPROTECTED_MAX` keeps bounding the member's own sends and dust. Until a build meets NF-0 the text stands as written.

Counts for this table (19 points, each counted once): MATCH 9 (PA-D1, D2, D3, D4, D8, D9, D10, D16, D17), DEVIATION 2 (PA-D15, PA-W1), GAP 4 (PA-D5, D7, D11, D12), CONFLICT 3 (PA-D6, counted by its cost; PA-D14; PA-W2), UNCLEAR 1 (PA-D13). Section 11.1 gives the totals of the part.

## 3. The money in a factory

### 3.1 The conservation equation

Under design 2, all of it the host's coins (`safety-rule.md` C11; `terms.md` 4.2, 4.4):

```
V_fund = Σ_leaves (c_m + s_m) + Σ_tree tx (fee_tx + 240)
c_m    = channel output = channel_sat + P(R)   (more in an unbalanced shape, 3.3)
```

Every transaction, tree or payout, satisfies inputs = outputs + fee; its 240-sat anchor is an output, spent by a child (whose fee it then is) or left on chain (PA-FAIL9). AC1 asserts both for T1 at 3, 4 and 16 members at R = 100, 1,000 and 10,000.

**T1-4 at R = 100** [AC1]: 804,835 = 4 × (100,253 + 100,253) + 171 (eleven tree fees: root 17, two depth-1 kickoffs 17 each, four leaf kickoffs 13 each, four leaf transactions 17 each) + 2,640 (eleven anchors). **T1-16**: 3,219,606 = 3,208,096 + 710 + 10,800. Every pre-signed fee in the funding matches `exit.md` 5.9's table (171, 710 at 0.1 sat/vB).

### 3.2 Every payout, worked

[AC2; the same amounts as PR #175's builder and DESIGN-2-BUILD 1.4.] T1-4, R = 100:

| Payout | Spends | Size, fee, anchor | Each member under it | Host |
|---|---|---|---|---|
| Distribution (funding output) | 804,835 | 253 vB, 26, 240 | 201,142 (the first member 201,143) | 0 |
| Tree payout, a root output (2 members) | 402,289 | 167 vB, 17, 240 | 201,016 | 0 |
| Tree payout, a depth-1 output (1 member) | 201,016 | 124 vB, 13, 240 | 200,763 | 0 |
| (none on the leaf kickoff's output: D2-13R, owner Q1) | 200,763 | — | — | — |
| Channel payout | 100,253 | 124 vB, 13, 240 | **100,000 = `channel_sat`** | 0 |
| Spare payout | 100,253 | 124 vB, 13, 240 | 100,000 | 0 |

At R = 1,000 the channel payout pays 100,001 and at 10,000 pays 100,010: P(R) is sized at 125 vB, the payout is 124 (a 64-byte signature). T1-16's distribution is 769 vB, pays 201,205 each (the first 201,214), and its four-member tree payouts spend 804,835 with fee 27 (26 plus the remainder of the division, #508's rule) [AC2].

### 3.3 An unbalanced shape

At member counts whose split is uneven (T1 at 3, 5 to 7 and 9 to 15 members), the import's equal split gives the smaller subtree's leaf more: T1-3 at R = 100 has channel outputs 200,889 (member 1) and 100,253 (members 2, 3) [AC1], as `terms.md` 4.2's built table shows without P(R) (200,383). `terms.md` 4.4 says "the channel outputs are equal". Member 1 is never worse off: its cap stays `channel_sat` (CH-14), and its channel payout pays c − 253 = 200,636 [AC2]. The difference is host capital the host forfeits at E. Decision T3-3.

## 4. The paths

Each group's table gives, per path: ID (proto, audit), status, steps (who acts; which transactions, from `03-transactions.md`), deadline, who pays above R, how it ends, the **accounting line** and the **worst case** (member / host). States are `state-machines.md`'s IDs.

### 4.1 Creation (states MS1 to MS3, HS1 to HS3, FS1)

Nothing in the factory reaches the chain except the funding; no member output exists until C11. Accounting for every row: **member 0 credited, so 0 lost; the host's coins less the fees it chose to pay.**

| ID (proto) | Status | What happens | Ends with | Worst: member / host |
|---|---|---|---|---|
| PA-CR1 (C-1) | S | Member refuses before any signature (`round_abort`) | nothing | 0 / 0 |
| PA-CR2 (C-2) | S | Aborted after partials; the host re-funds the same input (H11), so the old attempt is Dead | Dead | 0 / its new funding's fee |
| PA-CR3 (C-3) | G | Understudies rerun the round | as PA-CR2 | 0 / fees. Gap: attempt number and standby seats missing from `messages.md`, `journal.md` (open point 13) |
| PA-CR4 (C-4) | S | Host withholds payouts or the tree; member never acks (`exit.md` 3.3 reader rule); funding never sent | Abandoned, Dead | 0 / 0 |
| PA-CR5 (C-5) | G | Host spends the funding's input back before burial | Dead, or live if the funding wins | 0 / spend-back fee. Gap: H16 exception wording; fee vector (`exit.md` 7.1) |
| PA-CR6 (C-6) | S | Funding buried after the member's deadline F | Live after C5/C8 re-check, or Abandoned | 0 / 0 |
| PA-CR7 (C-7) | S | Funding replaced before burial | Dead | 0 / the replacement fee |
| PA-CR8 (C-8) | S | Funding reorganised out before burial | awaiting funding | 0 / 0 |
| PA-CR9 (C-9) | S | Funding reorganised out, or double-spent, **after** burial | void (FS5) | **b: everything credited in the factory** / its funding if double-spent by another. Detection only (assumption A4) |
| PA-CR10 (C-10) | S | Member restores during creation | seat lost | 0 / 0 |

### 4.2 Normal ends (MS9, MS10, MS12; HS5, HS6; FS3)

| ID (proto, audit) | Status | Steps; who pays above R | Accounting, T1-4, R = 100 [AC4] | Worst: member / host |
|---|---|---|---|---|
| **PA-END1** (E-6, E-7, U-3; D2-3) Payouts at E, funding output unspent: the **distribution transaction** | S | From tip E, anyone holding it sends it (6.4); its payees bump, one bump for all; with the host present it MAY send it too and gains nothing | m1 201,143 · m2, m3, m4 201,142 each · host 0 · fees 26 · anchors 240 · **Σ 804,835** | **≥ c, so ≥ b** (the root kickoff can still be published after E and race it: then PA-END2) / **all of V_fund** less the members' balances |
| **PA-END2** (D2-4) Part of the tree published, host gone; the first unspent output's payout on each path | S | As PA-END1, per output; a racing tree transaction (no lock time) moves the payout one level down, **except at the bottom**: a leaf kickoff racing a depth-1 tree payout leaves no payout on its output (D2-13R), and the member is in PA-END3 (C_E above R, a wallet coin, the spare exposed to the CSV sweep) | Root published: m1 to m4 201,016 each · host 0 · fees 51 · anchors 720 · **Σ 804,835**. Deeper: 200,763 (a depth-1 output) ≥ c, or PA-END3's worst case if the host races with the leaf kickoff / everything not spent by its own transactions |
| **PA-END3** (D2-5) Host published m1's path to the **leaf kickoff** and left; the leaf kickoff's output has no payout | S | m1 publishes its leaf transaction (pre-signed, held, `exit.md` 3.3), by default no earlier than E − S_spare + B (X2-M3), then the channel and spare payouts. **Exception (X2-M3):** a deadline of `exit.md` 4.4 (`go_on_chain_by(h)` for an incoming payment whose secret it released, PA-PAY1; `unlock_by`), or m1's own decision to leave (PA-LEAVE1), makes m1 publish at once and accept the risk to the spare; a host that went quiet is not told apart from one that left. **m1 pays above R** (C_E), and also the spare payout's bump (a further 2,337 at r = 10; not in C_E, as #167 leaves it out), which must confirm before the host's CSV sweep if the host returns | m1 100,000 + 100,000 · m2 200,763 · m3, m4 201,016 · host 0 · fees 120 · anchors 1,920 · **Σ 804,835** | m1: **cap = `channel_sat`**, less C_E above R: **5,280 sat at r = 10 sat/vB** (T3-2), more under a pin (EXIT-FEES 1.2), and the spare payout's bump; coinless, held to the anchor-only package rate (X6) for the leaf transaction; the spare if it publishes the leaf transaction early (by the exception or by mistake) and the host returns to sweep after S_spare / **all of V_fund** less the members' balances, as PA-END1 |
| **PA-END4** (E-1) Friendly close: one transaction, every signer, each member its balance, the host the rest | **G** (no purpose-4 message, open point 12, row 220) | Host proposes and pays (`exit.md` 5.1) | m1 30,000 · host 774,578 · fee 17 (167 vB: one member output, the host's, P2A) · anchor 240 · **Σ 804,835** | 0 / the fee |
| **PA-END5** (E-2) Rotation by paying across Lightning | G | Member pays b across to a new factory before `move_by`; co-signs the old factory's close at zero | new factory: b − route fee − move fee; old factory: as PA-END4 at b = 0, or PA-END8 if the member never co-signs | route and move fee / the old capacity c if the member never co-signs (open point 11, row 168's D17) |
| **PA-END6** (E-3; L-1) Close into the next factory: one combined transaction | **N\*, OPEN** (laddering, row 137 tentative; LADDERING-DESIGN 5.3) | Every signer of X; the host broadcasts and pays | V_X (+ host coins) = V_Y + Σ departing b + host change + fee + 240; **carried = b − `move_fee_sat` exactly**; departing output = **b exactly** (LADDERING-DESIGN 5.3 checks 1 to 4) | 0 (refuses one satoshi less) / the fee |
| **PA-END7** (X-7) A silent member owed nothing (b = 0), not forced | S | Payouts at E | as PA-END1 to PA-END3: that member is paid c or more | 0 (gains c) / **c + s** for that member |
| **PA-END8** (E-4) Left behind: never moved or forced | G (rests on H-1) | Host forces (PA-HOST1) or payouts at E | as PA-HOST1 or PA-END1 to PA-END3 | 0 / c − b + s per member left |

### 4.3 The host's actions, and the host's recovery (HS4 to HS7; CS9)

| ID (proto, audit) | Status | Steps; who pays above R | Accounting [AC3, AC4] | Worst: member / host |
|---|---|---|---|---|
| **PA-HOST1** (H-1; D2-2) Host forces m1 on time: m1's path, then its latest co-signed commitment, buried by E − (B − 1); it sweeps m1's spare after S_spare; forces nobody else | S (with `channel.md` draft 1; was G) | Host, from `host_spare_by(m1)`; host pays every child (H7) | m1 30,000 · m2 200,763 · m3, m4 201,016 (paid at E) · host 69,996 (`to_local`, after W) + 100,253 (spare) = **170,249** · fees 111 · anchors 1,680 · **Σ 804,835** | **b** / everything of the members it did not force (here 602,795 over the three others) |
| **PA-HOST2** (H-2; D2-6, D2-7) The race at E: the host's current commitment against the channel payout, both valid from E | S for the payout; G for the race budget | Either confirms; m1 bumps the payout from its own output within its gain c − b (`exit.md` 6.4); the host's commitment pays its own R (CN-15a) | On the channel output (100,253): **commitment wins**: m1 30,000 · host 69,996 · fee 17 · anchor 240. **Payout wins**: m1 100,000 · fee 13 · anchor 240 | **b** either way / cap − b if the payout wins |
| **PA-HOST3** (H-3) The host takes the spare by its CSV leaf, S_spare after the leaf transaction confirms | S | Host; its own sweep (about 130 vB [R], `03-transactions.md` TX-9) | host s (100,253) less its sweep fee; or, if late, m1's spare payout 100,000 | 0 / s if late |
| **PA-HOST4** The host's **recovery** of a whole design-2 factory by forcing every member | G (rests on H6, H7; `channel.md` draft 1) | Host, every step and every child | m1 30,000 · m2 to m4 0 · host **771,008** (four `to_local` and four spares) · fees 227 · anchors 3,600 · **Σ 804,835**: 3,570 sat less than the friendly close (PA-END4), plus every child above R and four spare sweeps | b / its chosen fees. Its other recoveries: PA-END4 (needs every signer), PA-END6 (N\*). **No host timeout path exists** (PA-D13) |
| **PA-HOST5** (E-5) INTERIM recovery by the host-only timeout leaves (Slice 1.5) | S, **INTERIM only**; retires with INTERIM | Host after E − 5·(2j − 1) + 1 | Everything to the host less fees; members hold 0 by the gate (`safety-rule.md` 12) | 0 (no balance can exist) / fees |
| **PA-HOST6** (X-6) A withheld close published later | G | Host | the close's own amounts (C13) | 0 if C13 held / fee |
| **PA-HOST7** (HX-4) The member asks for a cooperative close (`close_request`, CH-21) | G | Who publishes the path first is unwritten; the path audit proposes the host, as for a forced exit | as PA-HOST1 | 0 / path fees |
| **PA-HOST8** (HX-1) The host restores from a backup or lost its data | N; proposed H22 (#167, SR-10) | A host that publishes a revoked commitment loses its side to the member's penalty | as PA-OLD1 with the roles reversed: m1 takes c less the penalty fee | 0 / **its whole side of the channel** (the host's own risk; no member relies on H22) |
| **PA-HOST9** (HX-2) The host's fee coins run out during mass forcing | G | Members not forced are paid at E | as PA-END1 to PA-END3 | 0 / c − b + s per unforced member |

### 4.4 A member leaving alone (MS8; CS7, CS9)

| ID (proto, audit) | Status | Steps; who pays above R | Accounting [AC3, AC4] | Worst: member / host |
|---|---|---|---|---|
| **PA-LEAVE1** (U-1; D2-10) m1 leaves alone before E: its d + 2 tree steps (one block each, TRUC), then **its own** commitment, then its `to_local` after `W_host` | S (with `channel.md` draft 1) | m1; pays above R: **C_leave = 11,346 + C_commit 3,310 + C_sweep 1,370 = 16,026 sat at r = 10 sat/vB** (T3-2; #176's figure 15,306 uses a 111-vB child on tree steps) | m1 30,000 (less its sweep) · m2 200,763 · m3, m4 201,016 (if the host does nothing more) · host 69,903 + 100,253 = **170,156** · fees 114 · anchors 1,770 (six P2A, one 330 keyed) · **Σ 804,835** | b − its fees above R / prepaid path fees it spent (5.9 SHOULD) |
| **PA-LEAVE2** (U-2) Several leave | G (conflicts with the laddering cut, X4) | Each as PA-LEAVE1; a shared step is paid once, by whoever sends it first | as PA-LEAVE1 per member | as PA-LEAVE1 |
| **PA-LEAVE3** A coinless member leaving alone | S (a stated gap, `safety-rule.md` 11) | Only the anchor-only child: a package rate of 0.84 to 1.34 sat/vB [X6]; pinnable for 234 sat [X8] | as PA-LEAVE1, later | **delay**, and a payment in flight within `UNPROTECTED_MAX` (L6, L7) / 0 |

### 4.5 Old states (CS10; MS5, MS6; TS6)

| ID (proto) | Status | Steps | Accounting, on the channel output [AC4] | Worst: member / host |
|---|---|---|---|---|
| **PA-OLD1** (O-1; D2-8, D2-9) Host publishes a revoked commitment (b_old = 10,000), before or after E | S for rung 0; **OPEN for the further rungs** (Q1 of the tower plan #163, Q2 of the Slice 2 plan; rows 209, 218) | m1, its watcher or a tower sends the `to_local` penalty (and per payment output, target 1 best effort, target 2 the guarantee) by `penalty_send_by` = h_c + W − B − A − M (h_c: the confirmation height of the revoked commitment) | **Answered**: m1 10,000 + 89,996 − 15 = **99,981** · host 0 · fees 17 + 15 (rung 0, 145 vB [R]) · anchor 240 · Σ 100,253. **Unanswered within W**: m1 10,000 · host 89,996 · fee 17 · anchor 240 | **up to the whole channel** if nothing holding the penalty file runs within the watch interval (here 20,000 of b) / its whole side if answered |
| **PA-OLD2** (O-2) The member publishes an old state | G (`W_host` not a term, open point 37) | Host's penalty (`channel.md` 10.4) | host takes the channel less its penalty fee | the cheater's balance / 0. A member never does it unasked; a restored wallet broadcasts no pre-restore commitment (CN-9) |
| **PA-OLD3** (O-3) An old or second tree | S | Not a path in 1.0.0 (one tree per funding output, C7) | — | 0 / 0 |

### 4.6 Payments in flight

| ID (proto) | Status | Steps | Accounting [AC3] | Worst: member / host |
|---|---|---|---|---|
| **PA-PAY1** (P-1) An incoming payment whose secret m1 released, not removed by the host | G (claim transactions, CH-6; V-CH-14 owed) | m1 goes on chain by `go_on_chain_by(h)` (`exit.md` 4.4) and claims: on the host's commitment by the direct leaf after one block; on its own by its HTLC-success (330-sat keyed anchor, host-funded) | Host's commitment with a 5,000-sat incoming payment: m1 30,000 · payment output 5,330 · host 64,662 · fee 21 (210 vB) · anchor 240 · Σ 100,253; m1 then claims 5,330 less its claim fee | the payment, within `UNPROTECTED_MAX` when coinless (L6, L7) / its anchors |
| **PA-PAY2** An outgoing payment pending at an exit | S | No deadline for the member (P-1 step 5) | the payment's 5,330 goes to the host by its timeout path, or to m1's balance if failed back | what it agreed to pay / — (S2-D16) |
| **PA-PAY3** A trimmed payment (below `htlc_min`, about 346 sat) | S | Its amount goes to the fee on chain (`channel.md` 4.6) | fee + the trimmed amount | the amount, inside L6's budget / — |

### 4.7 Pseudo-Spilman advances and sales (1.1.0; MS13, LS4, LS5, TS7)

All **N**: no sale and no chain step in 1.0.0 (owner decision 9; row 124). The designer's rule is chaining (PA-D11); every new output gets its own payout at E (1242/1 line 802; `exit.md` 3.1, "each will need its own payouts signed in that round"). The rows keep the path audit's numbering (PS-1 to PS-14 become PA-PS1 to PA-PS14) and add the accounting the specs will need.

| ID | Path | Accounting (formula; no vector until 1.1.0) | Worst: member / host |
|---|---|---|---|
| PA-PS1 | A sale: stock S_k → new channel C_{k+1} + change S_{k+1} | S_k = C_{k+1} + S_{k+1} + fee + 240; payouts at E on C_{k+1} (≥ its cap) and S_{k+1}; the price is paid off chain | the price if the step never reaches the chain / 0 |
| PA-PS2 | A sale fails after partial signatures | the stock unspent; old channels untouched | liveness / — |
| PA-PS3 | A second spend of one stock output | refused (K = 1) | 0 if refused / — |
| PA-PS4 | **The host stops the chain at step k** and sweeps S_k by its CSV | member must publish k + 1 within S_spare of S_k's confirmation | **every channel bought after step k** (CRITICAL, path audit 6.1) / — |
| PA-PS5 | An old timed-layer state (1.1.0 layers) | the poison splits the stock among the members | above coverage / its stock |
| PA-PS6 | **A poison fires on an honest exit's ancestor** | K = 1: the member takes S_k, the host's change stock included | an honest buyer above its share (K > 1) / the change stock (CRITICAL; conflicts with superscalar.win, PA-W2) |
| PA-PS7 to PA-PS14 | Payments across a sale; a long chain; a restore older than the last step; a sale with the member offline; E with a chain in progress; watching chained leaves; the burn; a timed-layer update | as the path audit 4.2 | as the path audit 4.2 |

### 4.8 Laddering (HS8, MS14, FS4): N\*, OPEN

Source: `docs/design-2026-12/LADDERING-DESIGN.md` (draft 2, unreviewed). All sixteen paths of the path audit 4.3 are **N\*** until `exit.md`, `safety-rule.md`, `signing-round.md` and `journal.md` carry its amendments X1 to X12 (row 188, proposed), and **OPEN** on the owner's final answer to row 137 (tentative) and to D17 (open point 11's MUST). They are PA-LAD2 to PA-LAD16 = L-2 to L-16; L-1, the full close into the next factory, is PA-END6 and is not counted twice. Their accounting is exact by construction, from LADDERING-DESIGN 5.3:

```
combined:  V_X (+ host coins) = V_Y (+ further rungs) + Σ departing b_m + host change + fee + 240
carried:   b_m in Y's commitment 0 = b_m in X − move_fee_sat, exactly        (check 3)
departing: output = b_m, exactly, to the member's payout script, no fee      (check 1)
partial:   kickoffs above absent members published (host-paid); absent members keep their payouts at E
```

Worst cases: member 0 (it refuses one satoshi less, and a member left behind is paid at E); host: the move fee forgone, the kickoffs of a cut, and the capital of absent members (L-2, L-5, L-6, L-9). The hard deadline is E + 1 (L-9).

### 4.9 Failures

| ID (proto, audit) | Status | What happens | Accounting effect | Worst: member / host |
|---|---|---|---|---|
| PA-FAIL1 (X-1) | G | Reorganisation during an exit | rebroadcast; amounts unchanged | a reorganisation past burial is undefended / — |
| PA-FAIL2 (X-2) | G | Fee spike, pinning | fees above R only (EXIT-FEES 1.2 bounds a pin at r × (V + 1,000)) | a late penalty or claim / its forcing children |
| PA-FAIL3 (X-3) | G | Locked through a date | the watcher sends from the bundle | claims needing an unlock / — |
| PA-FAIL4 (X-4) | S | Not running past the watch interval | as PA-OLD1 unanswered | **up to the whole channel** / — |
| PA-FAIL5 (X-5) | G | Restore mid-factory | paid at E from held payouts; without a counting copy, `at_risk` | up to b with no counting copy (R7, open point 10) / — |
| PA-FAIL6 (X-8) | S | Unexplained spend | recorded | the recorded amount / — |
| PA-FAIL7 (T2-S1) | G; JR-1 proposed (#167) | Restored without the factory's held set after the host published the leaf kickoff | the member cannot send its leaf transaction or payouts: its c and s depend on the host | **up to c** until the tower or cloud copy holds `payouts_held` and the leaf transaction (row 151) / — |
| PA-FAIL8 (TB-1 to TB-16) | 7 S, 8 G, 1 N (path audit 4.4) | Towers: behind, lost data, stale blobs, quotas, the host as a tower, retention past `retain_until` (TB-9), a rung reorganised out (TB-16) | penalties as PA-OLD1 | as PA-OLD1; TB-9: up to the channel / — |
| PA-FAIL9 (HX-3) | G (this part counts them) | A 240-sat P2A left unspent | it stays on chain, anyone's | 0 / 240 per unspent anchor |
| PA-FAIL10 (MF-1 to MF-9) | 1 S, 4 G, 4 N (path audit 4.5) | Several factories: fee-coin contention (MF-3), a fault in a sibling factory (MF-2), a payment across factories (MF-4) | per factory as above | a late claim or penalty (MF-3) / — |

## 5. Worst case, per party

| Party | Worst case, 1.0.0 design 2 | Path | Bound |
|---|---|---|---|
| **Member**, honest, running once per watch interval, with a counting copy | **b**, less: fees above R on paths it starts (PA-LEAVE1: 16,026 sat at r = 10 in T1-4) or is left to (PA-END3: C_E = 5,280 at r = 10); payments within `UNPROTECTED_MAX`; everything credited if the funding is reorganised after burial (PA-CR9) | PA-LEAVE1, PA-END3, PA-PAY1, PA-CR9 | A1 to A8 of `00-overview.md` 4 |
| Member, off longer than the watch interval | **up to the whole channel** | PA-OLD1 unanswered, PA-FAIL4 | the watch interval, 121 blocks on signet |
| Member restored with no copy of a factory's held set | **up to c** once the host has published its leaf kickoff | PA-FAIL7 | row 151's cap until the copy is acknowledged |
| Member, coinless | delay; payments in flight within `UNPROTECTED_MAX`; in PA-END3 the leaf transaction is held to the anchor-only package rate | PA-LEAVE3, PA-PAY1, PA-END3 | X6, X8 |
| Member restored with no counting copy | **up to b** | PA-FAIL5 | R7, open point 10 |
| Member eclipsed (every server hostile) longer than the maximum safe absence | **up to the whole channel**: it cannot broadcast a penalty or a claim | path audit 5.2; `safety-rule.md` "A false view of the chain" | A1 of `00-overview.md` 4 |
| Member whose tower's retention ended (`retain_until`, TB-9) and who is itself off | **up to the channel** | PA-FAIL8 (TB-9) | the watch interval |
| **Host**, honest | for each member it neither moves nor forces: c − b + s; with the funding unspent at E, **all of V_fund** less the balances | PA-END1, PA-END7, PA-END8 | — |
| Host recovering by forcing | the whole tree's fees and anchors, every child above R and the spare sweeps (771,008 of 804,835 recovered in T1-4 against 774,578 by a friendly close) | PA-HOST4 | — |
| Host, cheating | its whole side of the channel | PA-OLD1 answered | — |
| Host whose data is lost or rolled back | its whole side, if it publishes a revoked commitment | PA-HOST8 | H22, proposed |
| **Tower** | nothing: it holds no key and pays nothing (`watchtower.md` 1) | PA-FAIL8 | — |
| Other members | never affected by one member's path: each is paid its own payout at E or its own balance (AC4: m2 to m4 identical in PA-HOST1 and PA-LEAVE1) | all | — |

## 6. Requirements, by actor

New requirements of this part. Each carries its sources (`README.md` 5.1).

**The member:**
1. **X2-M1.** The member's wallet MUST compute the exit cost it shows and checks (`exit.md` 5.10 as #167 writes it) with the child each step can actually have: a child spending the step's P2A and a wallet coin (153 vB, vector X7), less the 240 sat that anchor brings, for a tree transaction or the leaf transaction; and a child spending its own output (111 vB) only for a payout. Sources: [D] "they can trivially fee-bump this alternate timeout transaction" (1143/26 line 16), which holds only where the client owns an output · [P] `exit.md` 5.3, X7; #167/#176 `exit.md` 5.10 (open) · [O] row 193 (owner: the worst-case cost before joining) · [C] not coded (d2:F1, d2:F2) · Class: CONFLICT internal (T3-2).
2. **X2-M2.** The member's wallet MUST treat its **capacity** for CH-14 as `channel_sat` (its own minimum if higher), and its channel output, whatever its size, as its **payout capacity**; it MUST NOT let a larger channel output from an unbalanced split raise its balance cap. Sources: [D] silent · [P] `terms.md` 4.2 (built table), 4.4; `channel.md` 7.2 · [O] owner decision 2a · [C] not coded · Class: GAP (T3-3).
3. **X2-M3.** In PA-END3 the member SHOULD NOT publish its leaf transaction earlier than E − S_spare + B while the host seems gone (DESIGN-2-BUILD 2.5, `core/exit/`), so that its spare stays claimable by its spare payout, **unless** a deadline of `exit.md` 4.4 (`go_on_chain_by(h)` for an incoming payment whose secret it released, P-1 and the `payment_on_chain` trigger; `unlock_by`) or its own decision to leave (PA-LEAVE1) requires it: then it MUST publish at once and accept the risk to the spare. A wallet cannot tell a host that left from one that went quiet; a host that returns after a delay held past `go_on_chain_by(h)` could publish the leaf transaction and its commitment and race the member's claim with its timeout, so the payment, which is not bounded by `UNPROTECTED_MAX`, outranks the spare, a windfall of the host's liquidity. Test: DESIGN-2-BUILD's RD2-3 with a variant holding a released incoming payment, where the member publishes by `go_on_chain_by(h)` and claims it. Sources: [D] silent · [P] DESIGN-2-BUILD 2.5 (rev158a L-1); `exit.md` P-1, 4.4 · [O] owner 2b ("auto-claim spare at E if the host is late") · [C] not coded (d2:W1) · Class: MATCH with 2b; the exception: T3-11.

**The host:**
1. **X2-H1.** The host SHOULD recover a design-2 factory by the friendly close (PA-END4) or a rotation (PA-END6) where every signer is present, and by forcing (PA-HOST4) otherwise; it has no other path to its capital, and doing nothing forfeits all of it at E (PA-END1). A member's safety never depends on this. Sources: [D] "an output controlled solely by the LSP" (1242/1 line 396) · [P] `exit.md` 5.1, H6, H20 · [O] rows 102 (tentative), 220 (proposed) · [C] not coded · Class: GAP (PA-D7).

**The watcher and the tower:** none new; PA-OLD1 and PA-FAIL8 rest on `exit.md` O-1, `watchtower.md` and `channel.md` 10, unchanged.

## 7. Rationale

A path catalogue earns its keep only if every satoshi is placed: a ledger that sums to the funding cannot hide a fee charged to a member, an output paying the host, or a payout below the capacity, and a vector that asserts the sum stops a later edit from breaking one silently. The worked factory is T1-4 because it is the one shape every earlier note (DESIGN-2-BUILD 1.4, EXIT-FEES, `exit.md` 5.9) and the builder of PR #175 compute; the vectors also cover T1-3 (unbalanced) and T1-16 at three rates.

## 8. Enforced versus assumed

Per path, the enforcement is that of `exit.md` 5.8 and `00-overview.md` 4. What this part adds: **every amount in section 4 is enforced by the member's own byte-for-byte rebuild at signing** (`exit.md` 3.3; C8), except (a) the fees above R, which are market prices; (b) which of two racing valid spends confirms (PA-HOST2, PA-END2), which is a fee race in which the member's floor is b; (c) the penalty's confirmation within W (A1, A2); (d) everything of PA-PS and PA-LAD, specified nowhere yet.

## 9. Attacks

| Attack | It can | Stopped by | Not stopped, or gap |
|---|---|---|---|
| Host publishes a member's path to the leaf kickoff and leaves | make the member pay C_E above R to collect its capacity | the member can wait for calm fees: nothing it is owed expires | the fee itself, unless the host reserve of D2B-21 (proposed) exists; T3-2's shown cost was understated |
| Host publishes a member's path to the leaf kickoff and goes quiet, then returns | make the member hold its leaf transaction past `go_on_chain_by(h)` and race its claim of a released incoming payment with HTLC-timeout | X2-M3's exception: a deadline of `exit.md` 4.4 overrides the delay (T3-11) | the spare, if the host returns within S_spare of the leaf transaction |
| Host publishes the next kickoff after E against a tree payout | push the payout one level down | every level above the leaf kickoff has its own payout (AC2) | at the bottom: a leaf kickoff racing a depth-1 tree payout leaves no payout (D2-13R), and the member is in PA-END3 (C_E above R, a wallet coin, the spare exposed to the CSV sweep); otherwise the member still gets ≥ c |
| Host holds its commitment in mempools at E | stall the channel payout | CN-15a: it pays its own R; payout bumps from the member's output | at R = 0.1 a stall until blocks clear (EXIT-FEES B-28) |
| Host publishes a revoked commitment | take b − b_old | the penalty within W | A1: up to the channel if nothing runs |
| Host sockpuppets members | dilute a split | payouts split within the subtree only, each member ≥ c | 1.1.0 poison shares (1242/1 line 261) |
| Anyone pins a P2A | delay a step | R at the market rate (EXIT-FEES option I), sibling eviction with a coin | a coinless member at R = 0.1 (PA-LEAVE3) |

## 10. Tests and model coverage

| Path | Vector | Test (regtest unless said) | Model property (X1, owed) |
|---|---|---|---|
| PA-END1 | AC2, AC4; X12 owed | RD2-1 | I1 conservation, I2 member safety |
| PA-END2 | AC2, AC4; X11 to X13 owed | RD2-2 | I1, I2 |
| PA-END3 | AC2, AC4, AC5 | RD2-3, RD2-13 | I1, I2 |
| PA-END4 | AC4 | none (no message yet) | I1 |
| PA-HOST1, PA-HOST2 | AC3, AC4 | RD2-4 to RD2-7; EXIT-FEES F1, F4 | I1, I2, I4 |
| PA-HOST4 | AC4 | none | I1, I4 |
| PA-LEAVE1 | AC4, AC5 | Slice 3 (`exit.md` 11.3); EXIT-FEES F8 | I1, I2 |
| PA-OLD1 | AC4 (rung 0); V-CH-7 owed | RD2-8; SIM-CH-5; WT-T1, WT-T2 | I2, I8 |
| PA-PAY1 | AC3; V-CH-14 owed | `channel.md` 19 | I2 |
| PA-CR1 to PA-CR10 | — | `exit.md` 11.1 simulator | I5 |
| PA-PS, PA-LAD | none | none | I9 (1.1.0); laddering extension |
| PA-FAIL7 | — | RD2-13 | I7 |

## 11. Open items and decisions

### 11.1 Counts

Points classified in this part, section 2 here and section 2 of `03-transactions.md` together: see `03-transactions.md` 11.1 for the totals.

Paths: **75 rows: CR 10, END 8, HOST 9, LEAVE 3, OLD 3, PAY 3, PS 14, LAD 15, FAIL 10**, of which two rows (PA-FAIL8, PA-FAIL10) each group the path audit's tower (16) and several-factory (9) rows, kept at the audit's marks. Status of the other 73: **S 23, G 19, N 15** (PA-PS1 to PA-PS14, PA-HOST8), **N\* 16** (PA-END6, PA-LAD2 to PA-LAD16); a row marked both S and G (PA-HOST2) is counted G. OPEN: PA-END6, every PA-LAD, and PA-OLD1's further rungs. Every one of the path audit's 94 paths maps to a row (the 35 of `exit.md` 7, HX-1 to HX-4, PS-1 to PS-14, L-1 to L-16, TB-1 to TB-16, MF-1 to MF-9); new here: PA-END2, PA-END3, PA-HOST4, PA-LEAVE3, PA-PAY2, PA-PAY3, PA-FAIL7. Against the path audit: raised S from G where `channel.md` draft 1 now gives the commitment (PA-HOST1, PA-LEAVE1); every path now has an accounting line or a formula; T2-S1 added as PA-FAIL7.

### 11.2 Open items

1. **OPEN, owner:** the penalty's further rungs (Q1 of #163, Q2 of the Slice 2 plan; rows 209, 218): PA-OLD1 is accounted with rung 0 only.
2. **OPEN, owner:** laddering (row 137 tentative; D17): PA-END6, PA-LAD2 to PA-LAD16.
3. Vectors X10 to X14 (bytes and txids of AC1 and AC2's transactions), V-CH-4 to V-CH-14: owed (DESIGN-2-BUILD B6; `channel.md` 18).
4. The friendly close's message (purpose 4): PA-END4 (row 220).
5. 1.1.0: PA-PS1 to PA-PS14.

### 11.3 Decisions taken in this part

- `[OPTIONS] T3-1 Two hand-kept cross-cut files, 02 and 03 — option D (README 1) plans X2 (paths), X4 (vectors), X5 (fees) as generated, and each layer's §4 for its transactions; the job asks for "02 every path" and "03 transactions" now, before any layer file — options: (a) write L1 to L5 first; (b) 02-paths.md as the hand-kept X2, 03-transactions.md as the layers' §4 collected with X4 and X5 — choice (b): one table per cross-cut is what a reviewer checks and what the generator will reproduce; each transaction and path keeps a stable ID so L1 to L5 cite it when written — revisit when the catalogue (stage 1) exists: then both files become generator output, and the IDs stay — code: none.`
- `[DEVIATION] T3-2 The exit cost prices every tree step with the member's own-output child — designer: clients "can trivially fee-bump this alternate timeout transaction" (1143/26 line 16), true of a payout, which pays the client; the leaf transaction and the kickoffs have no output a member can spend alone — ours: exit.md 5.10 in the open PRs #167 and #176 uses "a keyed child of V_c = 111 vbytes" on every step (C_E 5,100, C_leave 10,626 in T1-4 at r = 10), while vector X7 sizes the only child a tree step can have, P2A plus one wallet coin and change, at 153 vB (a 111-vB child spends an output the member owns, which only a payout has) — options: (a) 153 vB on tree steps and the leaf transaction, less the 240-sat anchor the child spends, and 111 vB on payouts; (b) keep 111 — choice (a): C_E becomes 5,280 and C_leave 11,346 (16,026 with #176's commitment and sweep terms), vector AC5; under (b) the wallet shows a cost 180 and 720 sat low in T1-4 at r = 10 (more at deeper paths and higher r), refuses too few lobbies under max_exit_cost, sizes the coin C_E needs too small, and #167's host_reserve (CH-2) too small; no balance is lost (the member waits for calm fees) — revisit if a child design under 153 vB exists for a two-key output (none does: the step's only member-spendable output is its P2A) — code: later (d2:F1, d2:F2 and the channel engine's host_reserve, when built); spec: fix 5.10 and EXIT-FEES 1.2's "+111" columns in #167 or #176 before merge. By accident; class CONFLICT internal (between those drafts and X7), counted as a CONFLICT in PA-D6 and `03-transactions.md` 11.1, not as a DEVIATION; the tag says only that it departs from the drafts.`
- `[UNCLEAR] T3-3 Unequal channel outputs in unbalanced shapes — designer silent; terms.md 4.4 says "the channel outputs are equal", while terms.md 4.2's built table and AC1 give T1-3 channel outputs 200,889 and 100,253 at R = 100 — options: (a) accept, and define the cap as channel_sat and the payout capacity as the channel output (X2-M2); (b) restrict member counts to balanced shapes; (c) a split by subtree size upstream (terms.md 4.2, open) — choice (a): the member is never worse off, and the extra is host capital the host itself proposed; (b) removes valid lobby sizes; (c) waits on upstream — revisit when upstream offers a split by subtree size — code: none now (a check that the cap is channel_sat belongs to the channel engine's CH-14). Spec: correct terms.md 4.4's sentence in the next proto edit (row 227).`
- `[OPTIONS] T3-4 Unspent anchors in the accounting — path audit HX-3: no spec counts them — options: (a) an "anchors" line in every ledger, each anchor anyone's; (b) attribute each to the host — choice (a): an anchor spent by a child becomes that child's fee, and one left unspent belongs to nobody in particular; the host's cost is 240 per unspent anchor, counted in PA-FAIL9 — revisit never — code: none.`
- `[CRITICAL] T3-5 (carried, rows 209 and 218, Q1 and Q2) The penalty's rungs — designer: several fee versions on the client side (1143/21 line 27); owner decision 3: one pre-signed rate — ours: channel.md 10.3 ladders; the Slice 2 plan builds rung 0 and fails closed — options: as Q2 (a) to (f) — choice: none here; PA-OLD1 is accounted with rung 0 and marked OPEN — revisit at the owner's answer — code: SL2-B6b now, SL2-B6c on the answer.`
- `[OPTIONS] T3-6 Path IDs — README 5.4 asks for IDs that never collide with the proto specs' — options: reuse C-1 to X-8; new prefixed IDs — choice: PA-<group><n>, each row naming its proto and audit IDs — revisit never — code: none.`
- `[CRITICAL] T3-7 (carried, path audit 6.1; superscalar.win, evidence) No poison on chained pseudo-Spilman steps — superscalar.win: a redistribution per stale leaf state, "each = (L-stock amount − fee) / n_clients" (#core-concepts/l-stock-redistribution, copy line 128); designer: chaining, with a redistribution at E per new output (1242/1 lines 500, 802) — ours: none in 1.0.0 — options and choice as the path audit's first decision row: no poison on chained steps; no sale until PA-PS4's deadline is watched — revisit when the 1.1.0 sale spec is written — code: never in 1.0.0.`
- `[UNCLEAR] T3-11 X2-M3's delay of the leaf transaction against the go-on-chain deadline — designer silent; proto: `exit.md` P-1 and 4.4 bind `go_on_chain_by(h)`; DESIGN-2-BUILD 2.5 (RD2-3) states the delay only for a host-gone scenario — options: (a) an unconditional MUST NOT; (b) SHOULD NOT, overridden by any `exit.md` 4.4 deadline or the member's own leave — choice (b): fail closed on the member's payments, which are not bounded by `UNPROTECTED_MAX`; the spare is a windfall of the host's liquidity, and a wallet cannot tell a host that left from one that went quiet (rev179a M1) — revisit if a spare claim is ever made independent of the leaf transaction's timing — code: later (d2:W1, with RD2-3's released-payment variant as its test).`
