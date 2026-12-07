# Slice 2: a payment, planned piece by piece

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Plan, draft 1, 2026-12-07. Not reviewed.** Planning only: no code, no rule changed. This document changes no specification; where it finds a rule missing or in conflict, it proposes a decision in the tagged form and names the specification that must change. Lane of this document: FAST (docs, no rule changed). The lane of each piece is given with the piece.

**Slice 2, as `docs/SLICES.md` defines it.** "What you see: one member pays another through the host, and both balances change on the screen." It "Needs the channel engine on Lightning's standard taproot format and the payment engine (M2)." **Done when:** "payments in both directions succeed, a payment with too little time before its deadline is refused, and killing either program in the middle of a payment loses nothing after restart."

**The short answer.**
1. **Slice 2 is blocked on design 2.** No member may hold a balance in an INTERIM factory (owner decision 1; `spec/channel.md` CN-19, CN-D9), and every factory the current import builds is INTERIM. Upstream #508 is still an open draft, last updated 2026-11-14. Until it is fixed and re-imported, payments with a balance run only in the simulator; signet and regtest can run the channel at zero member balance.
2. **The channel is specified** (`spec/channel.md`, merged with #152). **The payment engine is not:** onion, invoice, the host's forwarding and its restart rules have no specification (`channel.md` CN-OP-10). Writing it is the first SAFE piece.
3. **One new CRITICAL finding:** our own sequencing puts the on-chain claim of a released payment in Slice 3 (`spec/exit.md` 7.6 P-1: "Slice 2 (acceptance), Slice 3 (on chain)"), while Slice 2 releases payment secrets. The designer says participants "***MUST*** drop the construction onchain" when an HTLC runs short of time (topic 1143 post 16). Either the minimal on-chain responders move into Slice 2, or released value stays capped. The plan recommends moving them (decision S2-D3).
4. **One CONFLICT with an owner decision:** owner decision 3 says "No multiple presigned fee rates"; our penalty ladders (`exit.md` CH-5, CH-17) are exactly that. Question Q2.
5. **The watchtower can move after Slice 2's regtest work, but not after its signet milestone with balances above the cap, and never past Slice 3 or a public binary.** A folder copy (`spec/watchtower.md` 7.2) is enough to meet Slice 2's done criteria. Recommendation in section 5.

## Contents

0. Status and what blocks the slice
1. Sources, and how each was read
2. What the designer says, point by point (MATCH, DEVIATION, GAP, CONFLICT)
3. The pieces, in order
4. Regtest scenarios and the signet milestone set
5. The watchtower question
6. Traceability: requirement, designer, specification, decision row
7. Design decisions, tagged
8. Questions for the owner
9. The adversarial review of this plan, and what it changed
10. What this plan did not check

Marks, as in the specifications: **[S]** a primary source checked first-hand; **[C]** read in code (file and line); **[R]** reasoning or estimate, not checked; **[D]** the owner's decisions register, a local file kept outside the repository (row number given).

---

## 0. Status and what blocks the slice

**On `main` at `43ab188` (2026-12-07):**

| Item | State |
|---|---|
| `spec/channel.md` | Merged (#152), draft 1.2, reviewed twice; "Nothing should be built from it before a further review round" (its header) |
| `spec/watchtower.md`, `docs/design-2026-12/EXIT-FEES.md` | Merged (#145, #150) |
| `docs/design-2026-12/LADDERING-DESIGN.md` | Merged (#148), draft 2 |
| Channel engine, payment engine | No code. No file outside the import mentions HTLCs; the import carries upstream's `channel.h` header and `bolt11.c`, not its `channel.c` [C: `core/superscalar/IMPORT.md:60`] |
| Zero-balance gate | Open draft PR #153 |
| Design 2 (upstream #508) | Open draft upstream, last updated 2026-11-14 [S: `gh pr view 508`, 2026-12-07] |
| Exit engine, tree half | Merged (P3, #104); P4 open (#135, #136); P5 open (#154, #155) |
| Watchtower | Specified; no code, no open PR |
| A locked wallet's watcher | Not built: "A locked Slice 1 wallet watches nothing" (`local-api.md` 4.7, line 559; review R11) |

**What must exist before any member balance exceeds zero** (owner decision 1; `docs/design-2026-12/ROADMAP.md` 2): design 2 imported and checked by the member (A1 to A3), the zero-balance gate (A4), the member's on-chain responders (D1 to D3), and a counting copy (D2, or the tower). The pieces of section 3 are ordered so that everything that does not need a balance (the channel engine at zero balance, the payment engine in the simulator, the program wiring) proceeds now.

---

## 1. Sources, and how each was read

**The designer, first-hand, 2026-12-07** (raw Markdown from Delving Bitcoin): topic 1143 posts 1, 16 and 26; topic 1242 post 1. Topic 1242 post 2 is quoted only through `spec/channel.md` (not re-read here).

**Decisions:** the decisions register (every row, 1 to 170) and the owner-decisions file, both local. **The register copy read ends at row 170.** The job brief quotes row 193 (exit fees, decided 2026-12-07); its text is taken from the brief, and rows 171 to 192 were not seen (decision S2-D14).

**Our specifications on `main`:** `spec/channel.md`, `spec/exit.md` (4.3, 4.4, 7.6, 9, 10.1), `spec/watchtower.md`, `spec/safety-rule.md` (12, C8, H17), `spec/local-api.md` (4.7, 17), `spec/journal.md`, `spec/terms.md`, `docs/SLICES.md`, `docs/SLICE-1.5-PLAN.md`, `docs/design-2026-12/` (EXIT-FEES, WATCHTOWER, BACKUPS, ROADMAP, LADDERING, LADDERING-DESIGN), and the path audit of 2026-12-07 (local notes; its pseudo-Spilman paths are all N).

**Evidence only:** superscalar.win (the 2026-12-06 copy), upstream SuperScalar at the pinned `50f7fa13`, and four Lightning implementations and the BOLTs at their heads of 2026-12-07 (bolts `1914628`, rust-lightning `ee899b6`, CLN `a2c7a1d`, lnd `b217d19`, eclair `fc831cc`).

---

## 2. What the designer says, point by point

Each point: the designer's words (route, at most 15 words), ours (specification or code), then the class. **MATCH**: we do the same. **DEVIATION**: we do otherwise (deliberate with its row, or by accident). **GAP**: a source describes something we have no plan for. **CONFLICT**: one of our decisions contradicts a source or an owner decision.

### 2.1 Payments through the host

| # | Source position | Ours | Class |
|---|---|---|---|
| 1 | 1143/1: "`B`, `C`, and `D` can still transact HTLCs on their respective channels" (channels inside the tree are ordinary Lightning channels with the LSP) | One Poon-Dryja channel per leaf between host and member, BOLT 2 flow (`channel.md` 0, 9) | MATCH |
| 2 | 1242/1 "Necessary BOLT Extensions": a factory TLV in `open_channel`, `option_zeroconf`, `push_msat`, a plugin or side-daemon split | BOLT 2 messages inside Gazpacho's own type, no factory TLV, no `push_msat`, one program on both sides (`channel.md` D20) | DEVIATION, deliberate (D20) |
| 3 | 1242/1: "the LSP and client now have to implement local multipath" (once a client has several channels) | One member per leaf, no sales in 1.0.0, so one channel per member per factory (`channel.md` D22; rows 116, 124). With laddering pulled forward (row 137), a member holds channels in two factories of one host during a move | GAP: no multipath rule for two factories (decision S2-D8) |
| 4 | 1143/16: "forwarded HTLCs from the LSP to client may need to be split at that hop" | As 3 | Same GAP |
| 5 | 1143/16: "any hosted HTLCs would need to be put in the same single new channel" (cut-through) | No cut-through in 1.0.0; the funding output never moves (`exit.md` CH-22) | DEVIATION, deliberate (row 124, owner decision 9) |
| 6 | Upstream: the LSP forwards with `lsp_validate_cltv_for_forward` and a crash-checkpoint harness [C: upstream `src/lsp_channels.c:1301-1316`, `src/crash_inject.c:51`] | No payment engine specified (`channel.md` CN-OP-10) | GAP (piece A5a) |

### 2.2 Deadlines and margins

| # | Source position | Ours | Class |
|---|---|---|---|
| 7 | 1242/1: "for incoming payments *to* clients, the total Decker-Wattenhofer `nSequence` locktimes, plus margin" must be the `final_cltv_delta` | `min_final_cltv_delta ≥ (n + 1)·A + (B − 1) + M`, and the member accepts an incoming payment only if `h ≥ tip + (n + 1)·A + (B − 1) + M` (`exit.md` 4.4; `channel.md` 7.3 L8). Our tree has no DW layer (row 116), so the designer's sum is 0 and the whole delta is "margin deemed necessary by the receiving side" (1143/16): the TRUC path, one level per block (`exit.md` 4.2) | MATCH |
| 8 | 1143/16: a CLTV-delta "at least the total maximum Decker-Wattenhofer locktime, plus any margin" | As 7 | MATCH |
| 9 | 1143/16: "if the remaining time in a pending HTLC or PTLC is less than" that, "participants ***MUST*** drop the construction onchain" | `go_on_chain_by(h) = h − (B − 1) − (n + 1)·A − M` starts leaving alone (`exit.md` 4.4, 6.1 `payment_on_chain`, P-1 step 4). But P-1 is tagged "Slice 3 (on chain)", and Slice 2 credits balances | **CRITICAL** (decision S2-D3) |
| 10 | 1242/1: "This has less impact for outgoing payments from clients" | Outgoing payments "need no cap of the member's own" (`channel.md` 7.3) | MATCH |
| 11 | 1143/1: the delay "forces HTLCs terminating at the client to have their minimum final CLTV delta" raised | As 7; the invoice carries it (`channel.md` L8; `exit.md` CH-9) | MATCH |
| 12 | Upstream: the client accepts an invoice payment 18 blocks before expiry [C: upstream `include/superscalar/client.h:582`, `src/client.c:1342-1345`; `src/htlc_accept.c:85-87`] | Ours is path-based (7) | Upstream disagrees with the designer; we follow the designer. MATCH for us |
| 13 | Upstream: the LSP's delta toward a client is the DW layers' sum, 6 per layer, plus 36 (default 40), and it refuses an HTLC expiring at or past the factory timeout [C: upstream `src/lsp_channels.c:1284-1298`, `:1311-1312`; `include/superscalar/lsp_channels.h:18`] | H18: the host's delta toward m is at least `(n + 1)·A + (B − 1) + M_host` (40, 46, 52 at d = 1, 2, 3); the host offers nothing after `host_stop_credit(m)` (`exit.md` 4.4, 9) | MATCH in purpose |
| 14 | superscalar.win `#blip-56/overview`: "all HTLCs must resolve before the factory's CLTV timeout expires", via `factory_early_warning_time` | Design 2: a channel output unspent at E pays the member everything, "payments in flight are resolved in the member's favour" (`exit.md` P-1 step 6) | CONFLICT between the docs page (LSP-timeout model) and our design 2 (row 1, row 109). Already decided: ours. No code change |
| 15 | The host's delta on the **incoming** side (payer member's path): not in the designer's posts; BOLT 4: "`cltv_expiry` - `cltv_expiry_delta` >= `outgoing_cltv_value`" [S: bolts `04-onion-routing.md:1361`] | H18 names only the delta toward the payee. A host that learns the secret from B must claim from a silent A on chain before A's expiry, which needs A's path | GAP, host's own money only (decision S2-D9) |
| 16 | BOLT 2: "MUST fail (and not forward) an HTLC whose fulfillment deadline is already past" [S: bolts `02-peer-protocol.md:2720`] | `local-api.md` 17 `too_close_to_end`; L8 "fail back" | MATCH |

### 2.3 Fees

| # | Source position | Ours | Class |
|---|---|---|---|
| 17 | 1242/1: "the burden of unilateral close is placed on LSPs"; 1143/26: the LSP "***must*** initiate the unilateral exit itself, *and* pay" | The host pays every fee and anchor of every pre-signed channel transaction (`channel.md` 6.1; rows 144, 193) | MATCH |
| 18 | 1242/1: "With 0-fee commitment transactions, *which* participant pretends to be the initiator" | `commit_feerate` ≥ R, from the host's side (`channel.md` CN-15, CN-D5) | DEVIATION, deliberate (CN-D5) |
| 19 | Row 193 (brief): the host's commitments must also pay at least R | CN-15a: the member refuses a host commitment whose own rate is below R | MATCH |
| 20 | Row 193 (brief): R is a lobby term, default 0.1 sat/vB, "a member may require a floor" | Term 32 `tree_feerate` exists (`terms.md` 3, row 32); no member condition sets a floor on it | GAP (piece F1) |
| 21 | Owner decision 3: "No multiple presigned fee rates" | Penalties are ladders of pre-signed rungs at rising rates (`exit.md` CH-5, CH-17; `channel.md` 10.3). EXIT-FEES withdrew only the payout ladder for this reason | **CONFLICT** with an owner decision (question Q2) |

### 2.4 Safety of the balance and of old states

| # | Source position | Ours | Class |
|---|---|---|---|
| 22 | 1242/1 "Inversion of Timeout Default For Hosted Poon-Dryja Channels": an `nLockTime`d transaction sends the channel to the client | Design 2's channel payout at E (`exit.md` 3.1); a balance only in a design-2 factory (CN-17 to CN-19) | MATCH |
| 23 | 1242/1: old backups "may cause the client to reuse `R`, which can leak a private key" | Random, memory-only nonces; completion on receipt (`channel.md` CN-7 to CN-9) | MATCH |
| 24 | 1242/1: a client without coins cannot act "if the LSP refuses service (e.g. always fails HTLCs of the client)"; the inversion covers it | Leaving alone (P4) and design 2's payout | MATCH |
| 25 | superscalar.win `#deep-dives/security-model`: "Client comes online once/month" is safe | The watch interval: something holding the penalty file runs every W − B − A − M blocks, 121 on signet (`exit.md` 4.3) | CONFLICT (rows 106, 156), resolved by the tower (section 5) |
| 26 | The designer's posts read here never mention a watchtower (row 156) | A key-less tower, before Slice 2 (owner 2026-12-06 and 2026-12-07; row 152) | DEVIATION, deliberate: our addition (rows 151, 152, 155, 156) |
| 27 | superscalar.win `#deep-dives/lsp-misbehavior`: a persistent "poisoned" marker for the LSP after detected forgery | Row 114: keep "close", add the marker | GAP until coded (piece B6) |
| 28 | Pseudo-Spilman chain steps (1242/1: "each new state must strictly depend on old state") | Not in 1.0.0 (D22); the path audit marks all 14 pseudo-Spilman paths N, PS-4 CRITICAL | GAP for 1.1.0, not Slice 2 |

### 2.5 Surviving a restart mid-payment

| # | Source position | Ours | Class |
|---|---|---|---|
| 29 | BOLT 2: "a single persistent write to disk for each `commitment_signed` sent or received" [S: bolts `02-peer-protocol.md:3597-3598`]; "MUST retransmit `revoke_and_ack` and `commitment_signed` in the same relative order" [S: `:3509`] | `channel.md` 9.4 (S1 to S5, save before send) and 12.1 | MATCH |
| 30 | LDK: monitors "must be updated and the update persisted" before use [S: rust-lightning `lightning/src/chain/mod.rs:376-377`]; CLN: "Tell master to save this next commit to database, then wait." [S: `channeld/channeld.c:1346`] | Same: S1 to S3 before the message they guard | MATCH |
| 31 | lnd's circuit map, "persistent storage of circuit routing information" [S: `htlcswitch/circuit_map.go:169-170`]; Eclair's PendingCommandsDb, "persistence to handle all corner cases where we disconnect or restart" [S: `db/PendingCommandsDb.scala:31`] | The host's link from an incoming payment to its outgoing one, and the preimage it learns, have no journal record | GAP (pieces A5a, C3) |
| 32 | lnd: preimages committed "just before accepting the new remote commitment" [S: `htlcswitch/link.go:4464-4465`] | The payee's S4 release record (`channel.md` 9.4); nothing for the host's learned preimage | Same GAP |

**Counts over the 32 points:** MATCH 15, DEVIATION 4, GAP 9 (7 distinct: 3 and 4 are one, 31 and 32 are one), CONFLICT 3, CRITICAL 1. Section 7.4 lists them.

---

## 3. The pieces, in order

Each piece is one pull request of at most about half a day, test first (the failing test is the first commit). **Lane:** SAFE for anything that can lose money or keys (the build server's lane rules); FAST otherwise. **Spec:** the sections it implements. Every new `--test-*` option is in the test build only and added to `TEST_STRINGS` (`tests/program/release_build.py`).

### Track A: prerequisites (nothing credits a balance before A1 to A4)

**A1. Design 2 upstream (#508), as decision 5 says.** SAFE. External track with its own plan; listed so that the critical path is visible. Pieces: A1a, review #508 against `exit.md` 3.1 and 3.3 and record every difference (read only); A1b, a caller's payout script per member (`exit.md` 3.4, open point 5); A1c, nSequence 1 on every tree transaction and payout (owner decision 3, `safety-rule.md` C8); A1d, upstream's own tests. *Depends on:* nothing. *Test:* upstream regtest plus our X10 to X14 vectors (A2b).

**A2. Re-import pinned.** SAFE. A2a, the import and its glue (`core/tree/import/tree_import.c`), `IMPORT.md` hashes; A2b, vectors X10 to X14 in `tools/spec-vectors.py` (`exit.md` 11.5, open point 15). *Depends on:* A1. *Spec:* `exit.md` 1.2, 3.1, 11.5. *Test:* vectors byte for byte; `tree_shapes`; the INTERIM tests marked and rerun as design-2 counterparts (row 86). Row 119: `core/tree/checks.c:263-265` must flip at the re-import or every design-2 tree is refused.

**A3. The member's design-2 checks** (`exit.md` 3.3: rebuild every payout on the path; lock time exactly E; pays the member's own script at least its capacity; pays the host nothing; E placement; D2-13R; nSequence 1). SAFE. Three pieces (A3a payouts, A3b E and placement, A3c nSequence and D2-13R). *Depends on:* A2. *Spec:* `exit.md` 3.3, `safety-rule.md` C5, C8 (rows 1, 2a, 2d, 16, 30, 37, 40). *Test:* each check's refusal with an exact reason, and the accepted tree's payout amounts asserted to the satoshi; a mutant per check.

**A4. The zero-balance gate** (open #153). SAFE. *Depends on:* nothing (refuses everything until A3 exists). *Spec:* `safety-rule.md` 12, `channel.md` 14 (rows 17, 102, 108, 154). *Test:* SIM-CH-13, SIM-CH-14, SIM-CH-22.

**A5. Specification passes** (docs only, each half a day; rule-changing, so SAFE lane for review):
- **A5a `spec/payment.md` (new; `channel.md` CN-OP-10).** Invoices (BOLT 11 through the imported `bolt11.c`), the route (the host as the single hop, by a route hint naming the host's alias for the payee's channel), the onion (decision S2-D6), the payee's final-hop checks (amount, `payment_secret`, L8), the host's forwarding checks (H18, `host_stop_credit`, the incoming-side delta of S2-D9), the sender's `too_close_to_end`, BOLT 4 failure codes, the host's forwarding record and learned-preimage record (points 31, 32), the payment states of `local-api.md` 17, and the restart rules for all three roles (section 4.2's matrix is its test list).
- **A5b `messages.md`** (CN-OP-1: message numbers and TLVs for the channel messages, `update_refused`, `close_request`).
- **A5c `docs/notes/keys.md`** (CN-OP-2: the member's channel key branches, CH-18's family, the anchor key, the per-commitment seed).
- **A5d `journal.md`**: channel records (S1 to S5) and payment records (payer, payee, host forwarding), their anchored-batch marks (`journal.md` 4 step 4).
- **A5e `exit.md` CH-23 amendment and P-1 retag** (CN-OP-3; decision S2-D3 moves P-1's on-chain claims into Slice 2).
- **A5f `terms.md`**: the member's floor on R (row 193; piece F1) and a terms vector **T2** for Slice 2 (decision S2-D10).

**A6. Prerequisites named by earlier decisions.** BUG-10 fixed, now rated Medium (row 163); the independent review of the restore rules (row 165, "before Slice 2"); "Keys for one lobby only, before Slice 2" (`docs/SLICES.md`; status not verified here, decision S2-D13). SAFE.

### Track B: the channel engine, simulator first (M2)

All SAFE. Each brings its simulator tests (`channel.md` 19) and vectors (`channel.md` 18), with every rule's test also run with the rule switched off to show the loss.

| Piece | What | Depends on | Spec | Test |
|---|---|---|---|---|
| B1a | Commitment builders: 4.1 to 4.6 (values, `topup`, trimming, order, anchors, nSequence 1 on the host's) | A5c | `channel.md` 4 | V-CH-1, V-CH-4, V-CH-6, V-CH-9; SIM-CH-24 |
| B1b | HTLC transactions and their anchors, `SIGHASH_ALL` (5) | B1a | 5 | V-CH-5, V-CH-13; SIM-CH-19 |
| B2 | Keys and secrets in `signer/`: basepoints, the member's shachain, the host's random secrets and their check (3.1 to 3.3) | A5c | 3.1 to 3.3, CH-18, CH-OP-3 | V-CH-2, V-CH-3 |
| B3 | Nonces and completion on receipt in `signer/` (CN-7 to CN-10) | B2 | 3.4 | SIM-CH-7; V-CH-10 transcript; the signer boundary check |
| B4a | Update protocol: add, `commitment_signed`, `revoke_and_ack`, in BOLT 2's order, with S1 to S3 saved before sending (9.1 to 9.4) | B1, B3, A5d | 9 | SIM-CH-1, SIM-CH-4 (S1 to S3), SIM-CH-25 |
| B4b | Fulfil, fail, `update_fee` (host only, CN-15), `update_refused` and rollback (7.4) | B4a | 6.2, 7.4, 9 | SIM-CH-10, SIM-CH-20 |
| B4c | Reconnection and retransmission; one side behind (12.1, 12.2) | B4a | 12.1, 12.2 | SIM-CH-16; SIM-CH-7 (c) |
| B5 | The limits L1 to L10, including L8 (the deadline) and CN-15a (rate ≥ R) | B4a, A4 | 7 | SIM-CH-8, SIM-CH-9, SIM-CH-15, SIM-CH-18, SIM-CH-21, SIM-CH-22 |
| B6 | Revocation, the penalty record, the ladders (10), the guard's `revoked_high`, the poisoned-host marker (row 114) | B4a, B2 | 10, CH-19 | V-CH-7; SIM-CH-5 (with D1) |
| B7 | The penalty-file entry, state blobs and backup blobs (11), shared by the folder copy and the tower | B6 | 11; `watchtower.md` 2 | V-CH-8, V-CH-11 |
| B8 | Restore (12.3, CN-9): `close_request` only, merge of copies | B6, B7 | 12.3; `exit.md` 6.7 | SIM-CH-11, SIM-CH-12, SIM-CH-23 |
| B9 | Opening inside the creation round (8) | B4a | 8; `safety-rule.md` 4.3 | SIM-CH-21; S5 save before the first partial |

### Track C: the payment engine

All SAFE (a forwarding bug moves money).

| Piece | What | Depends on | Spec | Test |
|---|---|---|---|---|
| C1 | Payee: invoice with `min_final_cltv_expiry_delta` ≥ `(n + 1)·A + (B − 1) + M`; preimage generated and journaled before the invoice is returned; final-hop checks; release record (S4) before `update_fulfill_htlc` | A5a, B4a | `payment.md`; `channel.md` L8, L9, S4 | Three-node simulator: an invoice paid once; paid twice (second failed); paid short, late or with a wrong secret (each failed back, balances unchanged) |
| C2 | Payer: the payment record, idempotent by `request_id`, journaled before `update_add_htlc`; `too_close_to_end`; the routing-fee limit | A5a, B4a | `payment.md`; `local-api.md` 17 | A repeated `request_id` sends once; a crash before and after the add |
| C3 | Host forwarding: the onion, the forwarding record (in channel and id → out channel and id) journaled before the outgoing add; H18 and the incoming-side delta (S2-D9); `host_stop_credit`; the learned preimage journaled before the upstream fulfil; fail propagation | A5a, B4a, C4 | `payment.md`; `exit.md` H6, H18 | The three-node kill matrix (4.2) in the simulator; the host never pays out without holding the means to collect |
| C4 | The onion (decision S2-D6) | A5a | BOLT 4 | BOLT 4 test vectors |
| C5 | Payment states and replay at start (`pending`, `done`, `failed`, `stuck`, `back_by`) | C1 to C3 | `local-api.md` 17 | Every state reached and rebuilt from the journal alone |

### Track D: what protects a balance on chain (pulled forward from Slice 3, decision S2-D3)

All SAFE.

| Piece | What | Depends on | Spec | Test |
|---|---|---|---|---|
| D1 | The watcher runs while locked: holds the penalty file and the watch bundle, broadcasts ladders (`watching.state = watcher_locked`) | B6, B7 | `exit.md` 6.6; `local-api.md` 4.7; `storage-encryption.md` 8.7 | SIM-CH-5; regtest R2-9 |
| D2 | The folder copy, a counting copy (`watchtower.md` 7.2): the penalty-file entry and record entry written and synced to a folder the person chose; its acknowledgement for L5 and L9 | B7 | `exit.md` CH-19, CH-20; `watchtower.md` 5, 7.2 | L9 waits for the sync; a folder that fails stops receiving above the cap; restore merges it (SIM-CH-12) |
| D3 | The channel half of leaving alone: the own latest commitment and its anchor-only child after P4's path; HTLC-success through the 2-of-2 HTLC transaction; the direct claim on the host's commitment; the `payment_on_chain` trigger at `go_on_chain_by(h)` | B1, P4 (#135, #136) | `exit.md` 6.1, 6.3, P-1; `channel.md` 13.1 | SIM-CH-2, SIM-CH-3; regtest R2-10 |

### Track E: the program, the API and the screens

| Piece | What | Lane | Depends on | Test |
|---|---|---|---|---|
| E1 | Composite node: a channel engine per live seat and hosted leaf; channel messages over the transport; the chain port's watches on channel outputs | FAST (wiring) | B4a | `tests/program/composite.py` gains channel cases |
| E2 | Local API 17 (payments, invoices), channel balances on `GET /payments`, attention codes (`gate_failed`, `restored_channel_at_risk`, "not protected on chain") | FAST | C5, E1 | API tests for every error code of 17 |
| E3 | Screens: pay (decode, review, confirm with the passphrase), receive (invoice, "needs the app open"), balance, payment list with states, the protection strip (counting copy, watcher) | FAST | E2 | The walkthrough of section 4.4 |
| E4 | Test switches (test build only): `--test-final-cltv-short N` (payer), `--test-host-delta-short N` (host), `--test-host-no-remove` (host keeps a fulfilled payment), `--test-host-publish-revoked N` (host), `--test-payee-hold` (payee withholds the secret). The kill points use the existing `--test-crash-after-record T` and `--test-kill-at K` [C: `program/options.c:164`, `:174`] | FAST | E1 | Each switch shown to act; the release build refuses each |
| E5 | Harness: `tests/program/slice2.py` (multi-process, regtest); an off-chain ledger check (every channel's outputs sum to its funding output, every payment's three balance changes agree) beside P1's on-chain `tools/chain-ledger.py` | FAST | E1 | The ledger check fails on one altered satoshi |

### Track F: exit-fee hooks (row 193)

**F1. The member's floor on R.** SAFE. A member condition "minimum tree rate", checked at proposal against term 32, and the same floor on `commit_feerate` (CN-15). *Depends on:* A5f. *Test:* a proposal one sat/kvB below the floor refused with its reason; at the floor accepted; the host's commitment co-signed only at or above R (SIM-CH-18).

### Track G: laddering (tentative row 137), in parallel, not on Slice 2's critical path

Laddering moves a balance; it needs payments to exist. Only the same-host path of `LADDERING.md` is pulled forward: G1, the host's successor lobby; G2, the member's roll-forward as a payment from its old channel to its new one through the same host (a Slice 2 payment, C1 to C3), or a co-signed close into the new funding (purpose 5, `LADDERING-DESIGN.md`). Never upstream's rotation (row 148, row 168). Every piece SAFE. Started only after the owner's final answer on row 137 and after C3; its own plan is `LADDERING-DESIGN.md`.

### Track H: the tower

Its own plan, per `spec/watchtower.md`. Slice 2 needs from it only the counting-copy interface that D2 also uses (B7's blobs). Timing: section 5.

### 3.1 Order and parallelism

1. **Now, at zero balance:** A5 (specs), A6, B1 to B4, B9, C4, E1, E4, E5. The channel runs on signet at zero member balance in INTERIM factories (CN-19).
2. **In parallel:** A1 to A3 (design 2), A4 (#153).
3. **Then:** B5 to B8, C1 to C3, C5, D1 to D3, F1, E2, E3.
4. **Regtest with balances** once A2 and A3 land (design-2 trees); signet milestone after that (4.3).
5. **G** after C3 and the owner's answer; **H** per section 5.

---

## 4. Regtest scenarios and the signet milestone set

Every scenario runs as separate `gazpacho-test` processes (host + members), on regtest with two nodes as two operators (the Slice 1.5 harness, `docs/SLICE-1.5-PLAN.md` 1.2), on design-2 trees (A2), with T2 terms (S2-D10). Each asserts outcomes: balances to the satoshi, the payment's state, txids where anything reaches the chain, and the off-chain and on-chain ledgers (E5, P1).

### 4.1 Payments and deadlines

| # | Scenario | Pass when |
|---|---|---|
| R2-1 | m1 pays m2 5,000 sat through the host, then m2 pays m1 3,000 | Each step: payer −(amount + host fee), payee +amount, host +fee, on every party's screen and API; the folder copy acknowledged before each release above the cap |
| R2-2 | 20 payments alternating both ways, with 12 in flight at once | All `done`; balances as the sum; the 13th in flight refused (7.5) |
| R2-3 | A payment whose final expiry is one block short of L8 (`--test-final-cltv-short 1`) | m2 fails it back (L8); every balance unchanged; failure code `incorrect_or_unknown_payment_details`; at exactly L8 it succeeds |
| R2-4 | The host forwards with a delta one block below H18 (`--test-host-delta-short 1`) | m2 fails it back; the payer's balance unchanged |
| R2-5 | m1 pays m2 after `host_stop_credit(m2)` | The host refuses at once (no add toward m2); m1's API shows `too_close_to_end`; nothing moved |
| R2-6 | A payment above `UNPROTECTED_MAX` with the folder copy failing | m2 does not release; the payment fails back at L8's date; balances unchanged; the strip shows the copy down |
| R2-7 | A payment toward a member of an INTERIM factory (a factory built before A2) | Refused (L1); m2's balance 0 on every commitment signed |
| R2-8 | The host stopped while a payment is pending | Pending, then `failed` or `done` after the host returns; nothing lost |

### 4.2 Killing a program at every step

For each payment direction, each of payer, host and payee is killed (SIGKILL) at every journal batch of the payment: by record type with `--test-crash-after-record T` for each channel record (S1 to S5) and each payment record (A5d), and nightly by `--test-kill-at K` for every K up to the payment's last storage write. The killed program is restarted; the others keep running. One case per cell; two kills in one payment as a second pass.

| Killed | Points (record types) | Pass when |
|---|---|---|
| Payer | payment record; its S1, S2, S3 on the payer–host channel; the fulfil's removal round | The payment ends `done` or `failed`, never both, and is never sent twice for one `request_id`; balances as R2-1 or unchanged |
| Host | every S1 to S3 on both channels; the forwarding record; the learned preimage; each fail and fulfil | No incoming payment is fulfilled upstream without the secret journaled first; no outgoing add exists without its forwarding record; after restart every pending payment resolves; the off-chain ledger balances on both channels |
| Payee | S1 to S3; the release record S4; after the fulfil was sent | Never a fulfil without S4 on record; after restart the payee still holds every credited payment; no member secret nonce appears twice in the transcript (SIM-CH-7) |

Each cell also checks: no channel failed, no commitment broadcast, no tower or folder entry missing for a revoked state. Count: about 3 parties × 12 record points × 2 directions ≈ 72 cells per pass [R], each a minute on regtest.

### 4.3 What reaches the chain

| # | Scenario | Pass when |
|---|---|---|
| R2-9 | The host publishes a revoked commitment with two payments (`--test-host-publish-revoked N`) while the member's wallet is locked | The locked watcher (D1) broadcasts the ladders; the member receives every output at `payout_script` less ladder fees; txids and amounts asserted |
| R2-10 | m2 released a secret; the host never removes the payment (`--test-host-no-remove`) | At `go_on_chain_by(h)` m2 leaves alone (P4 path, then its commitment, then HTLC-success) and receives balance + payment at its scripts; asserted from the confirmed transactions |
| R2-11 | The host forces m2 out with a payment pending (H6) | SIM-CH-3's outcome on chain: `to_remote` equals the balance at m2's receive-chain script |
| R2-12 | Nobody acts; E passes with a payment in flight | The design-2 payout pays m2 the whole channel output less P(r) (`exit.md` P-1 step 6) |

R2-9 to R2-12 are the Slice 3 tests brought forward by S2-D3.

### 4.4 The signet milestone set

At the end of Slice 2, on design-2 trees, through the interface (walkthrough) and through the API (automated), twice:
- **SG-1:** host + 3, T2; R2-1 both ways.
- **SG-2:** R2-3 and R2-5 (a refusal for too little time, on the screen).
- **SG-3:** R2-1 with the payer, then the host, then the payee killed once each mid-payment (three record points), restarted; balances checked.
- **SG-4:** one factory left to its end date with balances, payouts asserted (it doubles as the funds recovery).

Capital and cost [R]: T2 at host + 3 locks about 0.8 million sat per factory (`terms.md` 4.2: 802,811 at 4 members and 100,000-sat channels, without the payout reserve); fees at 0.1 sat/vB are the funding and the payouts, a few hundred sat. Moved only within the owner's standing approval, logged in `FUNDS.md`, and every coin recovered by the payouts at E or by host recovery.

---

## 5. The watchtower question

**The owner's position.** 2026-12-06: the key-less tower is part of the product. 2026-12-07: "yes ship the watchtower before slice 2" (row 152). Since then the owner has suggested the tower, and the backups that depend on it, may move after Slice 2. This section evaluates that.

**What in Slice 2 depends on a tower or a backup.**
1. **CH-20 option C** (owner-approved, row 151): above `UNPROTECTED_MAX` a member releases no secret until a **counting copy** acknowledged (`channel.md` L5, L9). A counting copy "is a tower, or a folder the person chose" (`watchtower.md` 7.2). So Slice 2 needs a counting copy, not necessarily a tower. Piece D2 gives one.
2. **Answering a revoked host state while the app is closed** needs something holding the penalty file to run every watch interval, W − B − A − M = 121 blocks (about 20 hours) on signet (`exit.md` 4.3). The member's own watcher running while locked (D1) answers it while the device runs; the tower answers it while the device is off.
3. **A restore after a lost device** is complete only with a copy the host does not control (BACKUPS 5). The folder copy is that copy if it is off the device; a folder on the same disk does not survive the device's loss.

**The risk without a tower, while members are online during demos.** All parties are ours, on signet. A member whose program runs (D1) answers a breach itself; the residual risk is a member switched off for more than 121 blocks while its host is hostile, and a lost device whose folder copy was on it. On signet with our own host, neither loses real value. **On T1's small channels the cap binds hard** (S2-D10): `UNPROTECTED_MAX` is 1% of the channel, so a counting copy is needed for almost every payment, which D2 supplies.

**The latest point the tower must land.** It must land before the earliest of: (a) any build given to people outside the project (a public signet binary; threat model SC-5); (b) Slice 3's signet milestone, whose done criteria have the host stopped and members leaving alone, where an offline member's protection is the tower's job; (c) any member holding a balance above `UNPROTECTED_MAX` without a counting copy off its device; (d) any real value. Before real value, the claim "online once a month" (superscalar.win) is false without it (rows 106, 156).

**Decision S2-D1.** `[OPTIONS] When the tower ships — owner 2026-12-07: before Slice 2 (row 152); owner's later suggestion: after Slice 2 — options: (a) keep: the tower before Slice 2 starts, (b) the tower in parallel: Slice 2 proceeds with the locked watcher (D1) and the folder copy (D2) as its counting copy; the tower must land before Slice 2's signet milestone with any balance above the cap held by a member whose copy is on the same device, and in any case before Slice 3's milestone and before any public binary; (c) after Slice 2 entirely, before Slice 3 — recommendation (b): Slice 2's done criteria need a counting copy, which D2 gives in half a day, and the locked watcher, which D1 gives; nothing in Slice 2 is unsafe without the tower once L5 and L9 are coded (they fail closed: no release above the cap without an acknowledged copy); (b) keeps the tower ahead of every point where an offline member or an outside user relies on it; (c) risks Slice 3's milestone and the monthly-liveness claim — revisit if D2 slips (then (a)), or if any outside user is to run Slice 2 (then the tower first). Code now: D1, D2 and L5/L9 in Slice 2 regardless; the tower's code on its own track.`

---

## 6. Traceability

| # | Requirement | Designer | Specification | Decision rows |
|---|---|---|---|---|
| RQ1 | Payments both ways through the host | 1143/1 (HTLCs on hosted channels) | `channel.md` 9.3; `payment.md` (A5a) | 1, 10, 144 |
| RQ2 | Refuse a payment with too little time | 1242/1 (`final_cltv_delta`); 1143/16 (delta plus margin); 1143/1 | `exit.md` 4.4, CH-9, H18; `channel.md` L8; `local-api.md` 17 `too_close_to_end` | 1, 2c, 10 (P8), 116 |
| RQ3 | Go on chain before a released payment expires | 1143/16 ("MUST drop the construction onchain") | `exit.md` 4.4 `go_on_chain_by`, 6.1, P-1 | 15; S2-D3 |
| RQ4 | A kill mid-payment loses nothing | 1242/1 (old backups and nonce reuse) | `channel.md` 9.4, 12, CN-7 to CN-9; `payment.md`; `journal.md` | 29, 151, 165 |
| RQ5 | The host pays every fee | 1242/1; 1143/26 | `channel.md` 6; EXIT-FEES | 144, 193, 3 |
| RQ6 | The balance is paid at E if nothing else happens | 1143/26; 1242/1 (hosted Poon-Dryja inversion) | `exit.md` 3.1, P-1 step 6 | 1, 2a, 16, 110 |
| RQ7 | Old states punished | 1242/1 (old-state poisoning, for DW only; Poon-Dryja revocation for channels) | `channel.md` 10; `exit.md` CH-5, CH-17, CH-19 | 9, 10, 18, 27, 129, 133, 161 |
| RQ8 | An independent copy of the penalty data | Not in the designer's posts (row 156) | `watchtower.md`; BACKUPS | 106, 107, 151, 152, 155, 156, 158, 159 |
| RQ9 | No balance outside design 2 | 1143/26 | `safety-rule.md` 12; `channel.md` 14 | 1, 17, 102, 108, 154 |
| RQ10 | One pre-signed rate per transaction | — | `exit.md` 5.5 | 3 (and CONFLICT, Q2) |
| RQ11 | nSequence 1 on the host's commitment | — | `channel.md` 4.1; `safety-rule.md` C8 | 3, 18, 28 |
| RQ12 | Commitment rate at least R; the member's floor on R | — | `channel.md` CN-15a; `terms.md` (A5f) | 193 |
| RQ13 | Local multipath | 1242/1; 1143/16 | none (D22); S2-D8 | 124, 125, 137 |
| RQ14 | Release a secret only when irrevocably committed and copied | BOLT 2 | `channel.md` L9, CH-12 | 151 |
| RQ15 | Laddering pulled forward | 1143/1; 1242/1 | `LADDERING-DESIGN.md` | 137, 141, 148, 149, 150, 168 |
| RQ16 | Payouts to the member's own receive-chain script | — | `exit.md` 3.4; `channel.md` CH-16 | 4, 22, 43 |
| RQ17 | Invitation-only lobbies while seats are free | — | `safety-rule.md` 14 | 7, 160 |
| RQ18 | Factory size within the tested maximum | — | C8 | 19, 111, 117 |
| RQ19 | A poisoned-host marker after a host fault | — (superscalar.win) | `exit.md` 6.1 | 114 |

**Every register row this plan depends on, and how it is honoured.**
- **Design 2 and the gate:** 1 (design 2 before any balance: A1 to A4 gate every balance), 2a, 2b, 2c (`host_stop_credit` in C3), 2d and 30 and 37 (D2-13R in A3c), 16 (capacity floor in A3a), 17, 102, 108, 154 (gate, A4), 40 and 109 (no host-alone path: A3), 110, 119 (checks flip at A2a), 120 (per-output payouts).
- **Channel and penalties:** 9 (C12 exception for the revocation basepoint: B2), 10 (option C: B1b, B6), 18 and 28 (nSequence 1: B1a), 24 and 27 (no obscured number: B1a), 129 (shachain for the member: B2), 133 (no P2A on penalties: B6), 161 (fixed second-stage txids: B1b).
- **Fees:** 3 (owner decision 3: see Q2), 112 and 122 (P2A on tree transactions, always on), 144 and 193 (the host pays; R: F1, B5).
- **Copies and tower:** 8 (resolved by 151), 106, 107, 151, 152, 155, 156, 158, 159 (section 5; D1, D2, B7, B8), 135 (two towers, liveness: track H).
- **Payments and safety:** 15 (claim dates kept: D3), 114 (marker: B6), 138 (exit must fit: L8 and `go_on_chain_by`), 163 (BUG-10: A6), 165 (restore review: A6).
- **Scope and laddering:** 4 and 25 (no key handover), 7 and 160 (free seats; invitation only), 111, 117, 19 (size), 116, 124, 125, 126, 127, 128, 132 (advanceless, one member per leaf: no leaf change in Slice 2), 136 (JIT, async: not in Slice 2), 137, 141, 148, 149, 150, 168 (laddering: track G).
- **Restore and indexes:** 22, 36, 38, 43 (receive-chain allocator: the CH-16 key K and `payout_script` come from it).
- **Not touched by Slice 2:** rows 5, 6 (process), 11 to 13, 20, 21, 23, 26, 29, 31 to 35, 39, 41, 42, 44 to 55 (Slice 1 lobby and watch-budget mechanics, unchanged), 56 to 101 and 103 to 105 (P5, INTERIM host recovery; only 87's byte-derived profile is shared with A4, and 90's channel-output height must be re-derived once A2 supplies a channel script), 113, 115, 118, 121, 123, 130, 131, 134, 139, 140, 142, 143, 145 to 147, 153, 157, 162, 164, 166, 167, 169, 170.

---

## 7. Design decisions, tagged

Form: `[TAG] title — designer/docs position (route, quote) — our position (spec/code) — options — recommendation and reasoning — revisit — code: now / later (which slice) / never`.

### 7.1 Critical

- **S2-D2.** `[CRITICAL] Slice 2 waits for design 2 — 1143/26: the LSP "***must*** initiate the unilateral exit itself"; owner decision 1 — channel.md CN-D9, CN-19: no balance in an INTERIM factory; upstream #508 open since 2026-11-14 — options: (a) wait for A1 to A3; (b) relax the gate on signet — (a), fail closed; (b) breaks owner decision 1 — revisit when #508 lands — code: now (A1 to A4 are on the critical path).`
- **S2-D3.** `[CRITICAL] On-chain claims of released payments move into Slice 2 — 1143/16: when an HTLC runs short, "participants ***MUST*** drop the construction onchain" — exit.md 7.6 P-1 tags on-chain claims "Slice 3", while channel.md L9 releases secrets in Slice 2; without D3, a host that keeps a fulfilled payment and closes on its commitment after h takes it back by the timeout path — options: (a) D1 to D3 in Slice 2; (b) keep Slice 3, and until then cap released-but-unremoved value at UNPROTECTED_MAX per channel (fail back above it); (c) accept the risk on signet — (a): it is what the designer requires and what makes "loses nothing" true when a host misbehaves; (b) as the fallback while D3 is unfinished, enforced in B5; (c) contradicts the trust principle (owner, 2026-12-07) — revisit never; amend exit.md P-1's tag (A5e) — code: now (D1 to D3; B5's fallback cap).`
- **S2-D4.** `[CRITICAL] The host's forwarding record and learned preimage are journaled before they are acted on — lnd's circuit map, "persistent storage of circuit routing information"; Eclair's PendingCommandsDb; BOLT 2 "MUST fail (and not forward)" a late HTLC — channel.md 9.4 covers one channel only — options: (a) a forwarding record before the outgoing add and a preimage record before the upstream fulfil, both anchored batches; (b) rebuild links from both channels' states at start — (a): (b) cannot tell a payment the host never forwarded from one whose outgoing add was lost, and a host that forgets a learned preimage loses the payment; the member side is already covered by S4 — revisit if the journal's write cost per payment matters — code: now (A5a, A5d, C3).`
- **S2-D5.** `[CRITICAL] The locked watcher is part of Slice 2 — local-api.md 4.7: "A locked Slice 1 wallet watches nothing"; ROADMAP 2.4: "That must change before Slice 2" — options: (a) build D1 in Slice 2; (b) refuse every balance while locked — (a): (b) would make every payment wait for the person, and a revoked state can appear at any time — revisit never — code: now (D1).`

### 7.2 Options and unclear points

- **S2-D6.** `[OPTIONS] The onion — designer: payments are ordinary Lightning ("a plugin (CLN, Eclair), client-provided trait structure (LDK)", 1242/1) — ours: no onion code; upstream has onion.c and onion_last_hop.c [C: upstream src/], not imported — options: (a) BOLT 4 onion from the first payment, importing upstream's onion code pinned and reviewed like the tree builder; (b) write our own BOLT 4 onion; (c) a Gazpacho "next member" field, onion later — (a): the payee's privacy toward the host is the same as Lightning's, the later "wider network" slice needs BOLT 4 anyway, and BOLT 4 has vectors; (c) would be thrown away, against SLICES rule 4 — revisit if the import's onion code fails review, then (b) — code: now (C4).`
- **S2-D7.** `[OPTIONS] The host's fee on a member-to-member payment — designer: routing fees are one of the LSP's earnings (1143/1); ux-decisions: a per-payment fee (row 149) — ours: local-api 17 shows host_fee_sat — options: zero in Slice 2; the host's terms' fee — the terms' fee, shown before confirming, default 0 on signet: it exercises the field without deciding row 149 — revisit with row 149 — code: now (C2, C3).`
- **S2-D8.** `[UNCLEAR] Multipath across two factories of one host — 1242/1: "the LSP and client now have to implement local multipath" — ours: one channel per member per factory (D22); laddering (row 137) gives a member two at once — options: (a) no multipath in Slice 2: can_send and can_receive are per channel, and a payment larger than one channel is refused with above_receivable; (b) local multipath at the host — (a) for Slice 2, (b) with laddering's G2 if moves need it — revisit at G2 — code: later (track G, if at all).`
- **S2-D9.** `[UNCLEAR] The host's incoming-side delta — BOLT 4: incoming expiry minus delta at least the outgoing — exit.md H18 names only the delta toward the payee — options: (a) the host's delta on a member-to-member payment is at least max over both members' paths, (n_A + 1)·A + (B − 1) + M_host for the payer's side plus H18 for the payee's; (b) H18 only — (a): after the payee releases, the host must be able to claim from a silent payer on chain before the payer's expiry; this is the host's money only, so a member's safety never rests on it (exit.md 9, "its safety MUST NOT depend on them") — revisit never — code: now (C3), spec in A5a.`
- **S2-D10.** `[UNCLEAR] Terms for Slice 2 — channel.md: UNPROTECTED_MAX is 1% of the channel; htlc_min is about 346 sat and htlc_safe about 3,000 sat at 0.1 sat/vB (4.6) — the Slice 1.5 signet runs use channel_sat 10,000 (SLICE-1.5-PLAN 1.5), where the cap is 100 sat: every payment between 101 and 2,999 sat breaks L6, and no payment above 100 is received without a counting copy — options: (a) T2: channel_sat 100,000 (cap 1,000), test payments of 5,000 (protected) and 500 (inside the budget); (b) keep T1's 10,000 — (a), a terms vector in A5f — revisit with the owner's ladder rates (CN-OP-7), which move htlc_min and htlc_safe — code: none (terms and tests).`
- **S2-D11.** `[OPTIONS] Kill points — BOLT 2 asks one write per commitment_signed; our journal has numbered batches — options: (a) kill by record type with --test-crash-after-record for each channel and payment record, per PR; every storage write with --test-kill-at, nightly; (b) every write per PR — (a): per-PR time stays in minutes as the build server's rules require; the nightly farm covers the rest — revisit if a nightly kill finds a bug a record-type kill missed — code: none new (both switches exist).`
- **S2-D12.** `[OPTIONS] Laddering in Slice 2 — designer: laddering is core (1143/1, 1242/1); tentative owner yes to pulling it forward (row 137) — options: (a) on the critical path; (b) in parallel after C3, same-host path only — (b): moving a balance needs payments, and the owner's answer is tentative — revisit on the owner's final answer — code: later (track G).`
- **S2-D13.** `[UNCLEAR] "Keys for one lobby only, before Slice 2" — docs/SLICES.md, key exposure step 1 — K1 (#95, #98, merged) derives the factory key per seat; whether the whole step is done was not verified here — options: verify and close, or add a piece — verify in A6 before C1 — revisit at A6 — code: unknown until verified.`
- **S2-D14.** `[UNCLEAR] Row 193 and rows 171 to 192 not in the register copy read — the brief quotes row 193; the local register ends at row 170 — options: take the brief's text; wait for the register — take the brief's text (the host pays through P2A; R a lobby term, default 0.1 sat/vB, a member may require a floor; no multiple pre-signed rates; the host's commitments pay at least R), and recheck when the register is updated — revisit at the review of this plan — code: F1, B5.`

### 7.3 Deviations recorded (none new in code; each already decided)

- `[DEVIATION] Non-zero commitment fee — 1242/1 "0-fee commitment transactions" — channel.md CN-D5 — kept (owner to confirm) — code: as specified.`
- `[DEVIATION] No factory TLV, no push_msat, no extender split — 1242/1 "Necessary BOLT Extensions" — channel.md D20 — kept — code: as specified.`
- `[DEVIATION] No cut-through, no chaining, one member per leaf — 1143/16, 1242/1 — channel.md D22; rows 116, 124 — kept for 1.0.0 — code: never in 1.0.0.`
- `[DEVIATION] A key-less tower, absent from the designer's posts — rows 151, 152 — kept (owner) — code: track H.`

### 7.4 Classification summary

| Class | Count | Points (section 2) |
|---|---|---|
| MATCH | 15 | 1, 7, 8, 10, 11, 12, 13, 16, 17, 19, 22, 23, 24, 29, 30 |
| DEVIATION | 4 | 2, 5, 18, 26, all deliberate with their rows (7.3); none by accident |
| GAP | 9 points, 7 distinct | 3 and 4, 6, 15, 20, 27, 28, 31 and 32 |
| CONFLICT | 3 | 14 (superscalar.win vs design 2, already decided: ours), 21 (owner decision 3 vs penalty ladders, open: Q2), 25 (superscalar.win's monthly liveness vs the watch interval, rows 106, 156; closed by the tower) |
| CRITICAL | 1 point, 4 decisions | Point 9 (S2-D3); decisions S2-D2, S2-D3, S2-D4, S2-D5 (7.1) |

Beyond the 32 points, two facts were not verified (S2-D13, S2-D14).

### 7.5 What must change in code, and when

- **Now (Slice 2):** A1 to A4, B1 to B9, C1 to C5, D1 to D3, E1 to E5, F1. None of these changes existing code's behaviour except A2's flip of `core/tree/checks.c:263-265` (row 119) and the locked state of `local-api.md` 4.7 (D1).
- **Later:** track G (after the owner's answer), track H (before Slice 3's milestone, section 5), multipath (S2-D8), cut-through and chaining (1.1.0).
- **Not at all:** the LSP-timeout HTLC rule of superscalar.win (point 14), upstream's 18-block final delta (point 12).

---

## 8. Questions for the owner

- **Q1. The tower's timing** (S2-D1). Options (a) before Slice 2, (b) in parallel, landing before Slice 2's signet milestone with balances above the cap on same-device copies and before Slice 3 and any public binary, (c) after Slice 2. **Recommendation: (b).**
- **Q2. Owner decision 3 and penalty ladders** (point 21). Decision 3 says "No multiple presigned fee rates"; its reason was the free pin on tree transactions. Penalty ladders are pre-signed rungs at rising rates, time-locked so no holder can skip ahead (`exit.md` CH-17). Options: (a) read decision 3 as covering tree transactions and payouts only, and keep penalty ladders (a key-less tower has no other way to raise a penalty's fee, and CH-17 bars an anchor on penalties); (b) one rung only, at `htlc_protect_rate`, which drops small outputs' penalties; (c) one rung plus a P2A, which CH-17 forbids because anyone can take the child slot. **Recommendation: (a)**, recorded as the owner's reading of decision 3. Code: B6 builds ladders under (a), one rung under (b).
- **Q3. On-chain claims in Slice 2** (S2-D3). **Recommendation:** move D1 to D3 into Slice 2; until D3 lands, cap released-but-unremoved value at `UNPROTECTED_MAX`.
- **Q4. Slice 2's terms** (S2-D10). **Recommendation:** T2 with `channel_sat` 100,000.
- **Q5. The host's per-payment fee** (S2-D7, row 149). **Recommendation:** the terms' fee, 0 on signet, until row 149 is decided.
- **Q6. Laddering's place** (S2-D12, row 137). **Recommendation:** in parallel, after C3, same host only.

---

## 9. The adversarial review of this plan, and what it changed

The draft was read against the designer's four posts and every owner decision, looking for anything that contradicts them. Found and fixed:

1. **The first outline left on-chain claims in Slice 3**, as `exit.md` P-1 does. That contradicts 1143/16's "MUST drop the construction onchain" and the trust principle: a host could keep a fulfilled payment and take it back after its expiry. Fixed: S2-D3, track D, R2-9 to R2-12.
2. **The first outline moved the tower after Slice 2 outright.** That contradicts the owner's decision of 2026-12-07 (row 152). Fixed: section 5 presents it as the owner's question with the default unchanged, and option (b) keeps the tower ahead of every point where someone relies on it.
3. **A signet run with balances on the current (INTERIM) import** was considered to speed things up. It contradicts owner decision 1 and `channel.md` CN-19. Removed: signet runs at zero balance until A2.
4. **The first outline used T1's signet channel of 10,000 sat**, under which almost no payment passes L5 and L6. Fixed: S2-D10.
5. **Host-side checks as member protection.** H18 and `host_stop_credit` are the host's rules; row 102 and `exit.md` 9 say a member's safety must not depend on them. Checked: every member protection in the plan is a member-side check (L1 to L10, CN-15a, D1 to D3).
6. **A fee ladder on HTLC transactions** was considered for coinless claims. It contradicts owner decision 3. Not proposed: the HTLC transactions keep one anchor (CH-25).
7. **Payouts held by the tower** would make a tower-less Slice 2 simpler to argue. It contradicts `watchtower.md` 12 and threat model T-4. Not proposed.
8. **Upstream's rotation for laddering's moves.** It pays balances to the LSP's wallet (row 148). Not proposed: track G uses payments or a co-signed close.
9. **The designer's DW delta read as zero, so a small final delta.** Our tree has no DW layer, but every level needs a block under TRUC; taking the designer's sum alone would copy upstream's 18 blocks. Kept the path-based delta (point 7).

What remains open after the review: Q2 (a real conflict with an owner decision), S2-D13 and S2-D14 (facts not verified here).

---

## 10. What this plan did not check

- Nothing was built or run for it. Every time and capital figure is an estimate [R], except the T1 funding amount quoted from `terms.md`.
- Topic 1242 post 2 was not re-read; its quotes come through `channel.md`.
- Rows 171 to 192 of the register, and row 193 except as quoted in the brief.
- Whether upstream's `onion.c` would pass our review (S2-D6), and whether #508's current text matches `exit.md` 3.1 (A1a's job).
- Whether "Keys for one lobby only" is complete (S2-D13).
- The exact record types of A5d, which fix the kill matrix's size (4.2's 72 cells is an estimate).
