# Slice 2: a payment, planned piece by piece

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Plan, draft 2, 2026-12-07.** Draft 1 had two independent reviews (rev157a, rev157b; ten Mediums, no High); draft 2 applies them, carries register rows 171 to 209, and is not itself reviewed. Planning only: no code, no rule changed. This document changes no specification; where it finds a rule missing or in conflict, it proposes a decision in the tagged form and names the specification that must change. Lane of this document: FAST (docs, no rule changed). The lane of each piece is given with the piece.

**Slice 2, as `docs/SLICES.md` defines it.** "What you see: one member pays another through the host, and both balances change on the screen." It "Needs the channel engine on Lightning's standard taproot format and the payment engine (M2)." **Done when:** "payments in both directions succeed, a payment with too little time before its deadline is refused, and killing either program in the middle of a payment loses nothing after restart."

**The short answer.**
1. **Slice 2 is blocked on design 2.** No member may hold a balance in an INTERIM factory (owner decision 1; row 187: design 2 "before Slice 2"; `spec/channel.md` CN-19, CN-D9), and every factory the current import builds is INTERIM. Upstream #508 is still an open draft, last updated 2026-11-14. **Design 2 is now planned on its own, in job design2 (`docs/design-2026-12/DESIGN-2-BUILD.md`, not yet on `main`)**; this plan does not repeat that plan and treats its pieces as track A's A1 to A3. Until design 2 lands, payments with a balance run only in the simulator; signet and regtest can run the channel at zero member balance.
2. **The channel is specified** (`spec/channel.md`, merged with #152). **The payment engine is not:** onion, invoice, the host's forwarding and its restart rules have no specification (`channel.md` CN-OP-10). Writing it is the first SAFE piece.
3. **One new CRITICAL finding:** our own sequencing puts the on-chain claim of a released payment in Slice 3 (`spec/exit.md` 7.6 P-1: "Slice 2 (acceptance), Slice 3 (on chain)"), while Slice 2 releases payment secrets. The designer says participants "***MUST*** drop the construction onchain" when an HTLC runs short of time (topic 1143 post 16). The plan moves the minimal on-chain responders into Slice 2 (decision S2-D3), and keeps `exit.md` P-1's cap for coinless members permanently: a member with no coin cannot pay a claim above the anchor-only rate.
4. **One owner question on penalties (Q2, row 209).** Owner decision 3, restated on 2026-12-07 with row 193, says no multiple pre-signed fee rates; the tentative P1 (row 10) keeps pre-signed ladders for penalties (`exit.md` CH-5, CH-17). Whether decision 3 reaches penalties is UNCLEAR, and it matters more than for exits: **a late penalty loses money, a late exit only delays it.** Until the owner answers, Slice 2 builds one rung per penalty and fails closed. Separately, `exit.md` 5.6's pre-signed CPFP child ladder for tree steps and payouts does contradict decision 3; Slice 2 does not build it (point 21a).
5. **Exit fees follow row 193 (owner, 2026-12-07):** "whoever has a real economic interest in getting the coins out pays to push them out through the P2A anchor"; the host pre-pays R, a lobby term, and above R the host bumps before E and the payee after. Slice 2 adds the member's floor on R (F1) and the worst-case exit-cost preview with its refusal (F2).
6. **The watchtower can move after Slice 2's regtest work, but not after its signet milestone with balances above the cap, and never past Slice 3 or a public binary.** A folder copy (`spec/watchtower.md` 7.2) is enough to meet Slice 2's done criteria. Recommendation in section 5.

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
| Design 2 (upstream #508) | Open draft upstream, last updated 2026-11-14 [S: `gh pr view 508`, 2026-12-07]. Our own plan for it: job design2, `docs/design-2026-12/DESIGN-2-BUILD.md` (draft, not yet in a PR) |
| Exit engine, tree half | Merged (P3, #104); P4 open (#135, #136); P5 open (#154, #155) |
| Watchtower | Specified; no code, no open PR |
| A locked wallet's watcher | Not built: "A locked Slice 1 wallet watches nothing" (`local-api.md` 4.7, line 559; review R11) |

**What must exist before any member balance exceeds zero** (owner decision 1; `docs/design-2026-12/ROADMAP.md` 2): design 2 imported and checked by the member (A1 to A3), the zero-balance gate (A4), the member's on-chain responders (D1 to D3), a counting copy (D2, or the tower), and a running watcher or registered tower, checked by the gate (row 178, "No funding without a watcher"). The pieces of section 3 are ordered so that everything that does not need a balance (the channel engine at zero balance, the payment engine in the simulator, the program wiring) proceeds now.

---

## 1. Sources, and how each was read

**The designer, first-hand, 2026-12-07** (raw Markdown from Delving Bitcoin): topic 1143 posts 1, 16 and 26; topic 1242 post 1. Topic 1242 post 2 is quoted only through `spec/channel.md` (not re-read here).

**Decisions:** the decisions register (every row, 1 to 209, and the second row numbered 194) and the owner-decisions file (to its 5:10 pm ET entry of 2026-12-07), both local. Draft 1 had read rows 1 to 170 only; draft 2 carries rows 171 to 209 (section 6; S2-D14 closed).

**The design-2 plan** of job design2 (`docs/design-2026-12/DESIGN-2-BUILD.md`, draft 1, 2026-12-07) was read for its contents list only; track A points to it rather than repeating it.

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
| 7 | 1242/1: "for incoming payments *to* clients, the total Decker-Wattenhofer `nSequence` locktimes, plus margin" must be the `final_cltv_delta` | `min_final_cltv_delta ≥ (n + 1)·A + (B − 1) + M`, and the member accepts an incoming payment only if `h ≥ tip + (n + 1)·A + (B − 1) + M` (`exit.md` 4.4; `channel.md` 7.3 L8). Our tree has no DW layer (row 116), so the designer's DW sum becomes the relative delay along the path: nSequence 1 on every tree transaction (owner decision 3) gives n blocks, already inside `(n + 1)·A`; the rest is "margin deemed necessary by the receiving side" (1143/16): the TRUC path, one level per block (`exit.md` 4.2) | MATCH |
| 8 | 1143/16: a CLTV-delta "at least the total maximum Decker-Wattenhofer locktime, plus any margin" | As 7 | MATCH |
| 9 | 1143/16: "if the remaining time in a pending HTLC or PTLC is less than" that, "participants ***MUST*** drop the construction onchain" | `go_on_chain_by(h) = h − (B − 1) − (n + 1)·A − M` starts leaving alone (`exit.md` 4.4, 6.1 `payment_on_chain`, P-1 step 4). But P-1 is tagged "Slice 3 (on chain)", and Slice 2 credits balances. BOLT 2 says the same for a fulfilled HTLC past its deadline: "MUST fail the channel" [S: bolts `02-peer-protocol.md:2721-2724`]. Ours applies to released incoming payments only (a narrowing, 7.3) | **CRITICAL** (decision S2-D3) |
| 10 | 1242/1: "This has less impact for outgoing payments from clients" | Outgoing payments "need no cap of the member's own" (`channel.md` 7.3) | MATCH |
| 11 | 1143/1: the delay "forces HTLCs terminating at the client to have their minimum final CLTV delta" raised | As 7; the invoice carries it (`channel.md` L8; `exit.md` CH-9) | MATCH |
| 12 | Upstream: the client accepts an invoice payment 18 blocks before expiry [C: upstream `include/superscalar/client.h:582`, `src/client.c:1342-1345`; `src/htlc_accept.c:85-87`] | Ours is path-based (7) | Upstream disagrees with the designer; we follow the designer. MATCH for us |
| 13 | Upstream: the LSP's delta toward a client is the DW layers' sum, 6 per layer, plus 36 (default 40), and it refuses an HTLC expiring at or past the factory timeout [C: upstream `src/lsp_channels.c:1284-1298`, `:1311-1312`; `include/superscalar/lsp_channels.h:18`] | H18: the host's delta toward m is at least `(n + 1)·A + (B − 1) + M_host` (40, 46, 52 at d = 1, 2, 3); the host offers nothing after `host_stop_credit(m)` (`exit.md` 4.4, 9) | MATCH in purpose |
| 14 | superscalar.win `#blip-56/overview`: "all HTLCs must resolve before the factory's CLTV timeout expires", via `factory_early_warning_time` | Design 2: a channel output unspent at E pays the member everything, "payments in flight are resolved in the member's favour" (`exit.md` P-1 step 6) | CONFLICT between the docs page (LSP-timeout model) and our design 2 (row 1, row 109). Already decided: ours. No code change |
| 15 | The host's delta on the **incoming** side (payer member's path): not in the designer's posts; BOLT 4: "`cltv_expiry` - `cltv_expiry_delta` >= `outgoing_cltv_value`" [S: bolts `04-onion-routing.md:1361`] | H18 names only the delta toward the payee. A host that learns the secret from B must claim from a silent A on chain before A's expiry, which needs A's path | GAP, host's own money only (decision S2-D9) |
| 16 | BOLT 2: "MUST fail (and not forward) an HTLC whose fulfillment deadline is already past" [S: bolts `02-peer-protocol.md:2720`] | The rule binds the fulfilling and forwarding node: the payee's L8 "fail back" and the host's H18 and `host_stop_credit` checks (C3). `local-api.md` 17 `too_close_to_end` is the sender's own check, separate | MATCH |

### 2.3 Fees

| # | Source position | Ours | Class |
|---|---|---|---|
| 17 | 1242/1: "the burden of unilateral close is placed on LSPs"; 1143/26: the LSP "***must*** initiate the unilateral exit itself, *and* pay" | Row 193 (owner, 2026-12-07): "whoever has a real economic interest in getting the coins out pays to push them out through the P2A anchor". The host pre-pays every pre-signed channel transaction at R and funds its anchors (`channel.md` 6.1; row 144); above R the host bumps before E and the payee from its own payout from E. A member leaving alone pays its own claims (`exit.md` 5.1, P-1 step 4) | MATCH up to R and before E; above R by row 193's principle, which the owner chose deliberately (DEVIATION, deliberate, row 193) |
| 18 | 1242/1: "With 0-fee commitment transactions, *which* participant pretends to be the initiator" | `commit_feerate` ≥ R, from the host's side (`channel.md` CN-15, CN-D5) | DEVIATION, deliberate (CN-D5) |
| 19 | Row 193: "the host's commitments also at >= R" | CN-15a: the member refuses a host commitment whose own rate is below R | MATCH |
| 20 | Row 193: R is a lobby term, default 0.1 sat/vB; "a member's join conditions may require a higher floor" (owner, 5:10 pm ET) | Term 32 `tree_feerate` exists (`terms.md` 3, row 32); no member condition sets a floor on it | GAP (piece F1) |
| 20a | Row 193: "show each member its worst-case exit cost before joining, and let it refuse" | No preview, no member condition | GAP (piece F2) |
| 20b | Row 186: a per-wallet fee order, one coin per concurrent child; refuse a join the wallet cannot fund | `exit.md` 5.1: the member pays to leave alone, no reserve (owner decision 6); no order, no join check | GAP (pieces D3, F2) |
| 21 | Owner decision 3 (2026-12-03, restated 2026-12-07 with row 193): "No multiple pre-signed fee rates" | Penalties are ladders of member-signed rungs at rising rates, locked by BIP 68 (`exit.md` CH-5, CH-17; `channel.md` 10.3), kept by the tentative P1 (row 10; `exit.md` lines 23, 469). Decision 3's text is about tree transactions; row 193 is about exit fees, where a pin is "delay, never loss". A penalty is different: **a late penalty loses money** once the host's `to_local` delay ends | **UNCLEAR**: does decision 3 reach penalties? Owner's call (row 209, question Q2) |
| 21a | Owner decision 3 and row 193 | `exit.md` 5.6: a pre-signed ladder of CPFP children at 2 to 200 sat/vB for tree steps; "Under design 2 the payouts get the same ladder". EXIT-FEES D1 and D2 rejected both ladders | **CONFLICT** with an owner decision. Slice 2 does not build 5.6; spec edit owed (A5e: withdraw 5.6) |

### 2.4 Safety of the balance and of old states

| # | Source position | Ours | Class |
|---|---|---|---|
| 22 | 1242/1 "Inversion of Timeout Default For Hosted Poon-Dryja Channels": an `nLockTime`d transaction sends the channel to the client | Design 2's channel payout at E (`exit.md` 3.1); a balance only in a design-2 factory (CN-17 to CN-19) | MATCH |
| 23 | 1242/1: old backups "may cause the client to reuse `R`, which can leak a private key" | Random, memory-only nonces; completion on receipt (`channel.md` CN-7 to CN-9) | MATCH |
| 24 | 1242/1: a client without coins cannot act "if the LSP refuses service (e.g. always fails HTLCs of the client)"; the inversion covers it | Design 2's payout at E pays the member without any coin. Before E, leaving alone (P4, D3) is member-paid (`exit.md` 5.1); a coinless member can use only the anchor-only children, and its released payments are capped (`UNPROTECTED_MAX`, P-1) | MATCH at E; **GAP before E** for coinless members, bounded by the cap (S2-D3, S2-D15) |
| 25 | superscalar.win `#deep-dives/security-model`: "Client comes online once/month" is safe | The watch interval: something holding the penalty file runs every W − B − A − M blocks, 121 on signet (`exit.md` 4.3) | CONFLICT (rows 106, 156), **open until the tower lands** (track H, section 5); alternative: a longer `to_self_delay` W lengthens the interval |
| 26 | The designer's posts read here never mention a watchtower (row 156) | A key-less tower, before Slice 2 (owner 2026-12-06 and 2026-12-07; row 152) | DEVIATION, deliberate: our addition (rows 151, 152, 155, 156) |
| 27 | superscalar.win `#deep-dives/lsp-misbehavior`: a persistent "poisoned" marker for the LSP after detected forgery | Row 114: keep "close", add the marker | GAP until coded (piece B6d) |
| 28 | Pseudo-Spilman chain steps (1242/1: "each new state must strictly depend on old state") | Not in 1.0.0 (D22); the path audit marks all 14 pseudo-Spilman paths N, PS-4 CRITICAL | GAP for 1.1.0, not Slice 2 |

### 2.5 Surviving a restart mid-payment

| # | Source position | Ours | Class |
|---|---|---|---|
| 29 | BOLT 2: "a single persistent write to disk for each `commitment_signed` sent or received" [S: bolts `02-peer-protocol.md:3597-3598`]; "MUST retransmit `revoke_and_ack` and `commitment_signed` in the same relative order" [S: `:3509`] | `channel.md` 9.4 (S1 to S5, save before send) and 12.1 | MATCH |
| 30 | LDK: monitors "must be updated and the update persisted" before use [S: rust-lightning `lightning/src/chain/mod.rs:376-377`]; CLN: "Tell master to save this next commit to database, then wait." [S: `channeld/channeld.c:1346`] | Same: S1 to S3 before the message they guard | MATCH |
| 31 | lnd's circuit map, "persistent storage of circuit routing information" [S: `htlcswitch/circuit_map.go:169-170`]; Eclair's PendingCommandsDb, "persistence to handle all corner cases where we disconnect or restart" [S: `db/PendingCommandsDb.scala:31`] | The host's link from an incoming payment to its outgoing one, and the preimage it learns, have no journal record | GAP (pieces A5a, C3) |
| 32 | lnd: preimages committed "just before accepting the new remote commitment" [S: `htlcswitch/link.go:4464-4465`] | The payee's S4 release record (`channel.md` 9.4); nothing for the host's learned preimage | Same GAP |

**Counts over the 35 points (32 numbered, plus 20a, 20b and 21a):** MATCH 15, DEVIATION 4, GAP 11 (9 distinct: 3 and 4 are one, 31 and 32 are one), CONFLICT 3, UNCLEAR 1, CRITICAL 1. Point 17 is MATCH below R with a deliberate DEVIATION above it, and point 24 MATCH at E with a GAP before it; each is counted once, under its first class, in section 7.4.

---

## 3. The pieces, in order

Each piece is one pull request, aimed at about half a day, test first (the failing test is the first commit). Draft 1's larger pieces (B4a, B6, C3, C4, D3) are split below; a piece that still overruns is split again when it is started, never merged half-tested. Times are estimates [R]. **Lane:** SAFE for anything that can lose money or keys (the build server's lane rules); FAST otherwise. **Spec:** the sections it implements. Every new `--test-*` option is in the test build only and added to `TEST_STRINGS` (`tests/program/release_build.py`).

### Track A: prerequisites (nothing credits a balance before A1 to A4)

**A1 to A3. Design 2: the tree, its import or our own build, and the member's checks.** SAFE. **Planned in full by job design2, `docs/design-2026-12/DESIGN-2-BUILD.md`** (its sections 2, import or build; 3, the spec changes; 4, pieces, tests and mutants). This plan does not repeat that plan's pieces; it needs from it only three outcomes, named here so that the critical path is visible:
- **A1**, design-2 tree bytes: from upstream #508 as decision 5 prefers, or built or forked by us with two reviews if #508 does not move (S2-D2 option (c), row 205);
- **A2**, the pinned import or build, with vectors X10 to X14 in `tools/spec-vectors.py` (`exit.md` 11.5) and the flip of `core/tree/checks.c:263-265` (row 119);
- **A3**, the member's design-2 checks (`exit.md` 3.3; `safety-rule.md` C5, C8; rows 1, 2a, 2d, 16, 30, 37, 40), each refusal with an exact reason and the accepted tree's payout amounts asserted to the satoshi.

*Depends on:* nothing. *Spec and tests:* as `DESIGN-2-BUILD.md` sets them.

**A4. The zero-balance gate** (open #153). SAFE. *Depends on:* nothing (refuses everything until A3 exists). *Spec:* `safety-rule.md` 12, `channel.md` 14 (rows 17, 102, 108, 154). **Row 178** ("No funding without a watcher", CRITICAL): the gate also refuses a balance unless a watcher runs (D1) or a tower is registered (track H); under S2-D1 (b) that means D1. *Test:* SIM-CH-13, SIM-CH-14, SIM-CH-22, plus: with D1 stopped and no tower, an incoming payment to a design-2 channel is refused and the balance stays 0 on every commitment signed.

**A7. Design-2 outcomes in the records** (row 185: "now, before any Slice 2 code"). SAFE (journal and exit records). Extend `exit_ended` (`exit.md` lines 831-832; `ended_how = paid_at_end_date` is already written at line 630 and missing from the enum) and `spend_seen` with the outcomes Slice 2 can reach: paid at the end date, a penalty, a payment claim, a channel payout, a channel close. Spec in A5d and A5e; code before D3. *Depends on:* A5d. *Test:* each outcome recorded from a confirmed transaction in the simulator, none as `unexplained_spend`; journal replay rebuilds the same values.

**A5. Specification passes** (docs only, each half a day; rule-changing, so SAFE lane for review):
- **A5a `spec/payment.md` (new; `channel.md` CN-OP-10).** Invoices (BOLT 11 through the imported `bolt11.c`), the route (the host as the single hop, by a route hint naming the host's alias for the payee's channel), the onion (decision S2-D6), the payee's final-hop checks (amount, `payment_secret`, L8), the host's forwarding checks (H18, `host_stop_credit`, the incoming-side delta of S2-D9), the sender's `too_close_to_end`, BOLT 4 failure codes, the host's forwarding record and learned-preimage record (points 31, 32; the preimage journaled on receipt of `update_fulfill_htlc`, S2-D4), the host's restore rule (row 183: a restored host publishes nothing of its own and forces no one until its guard proves its records current), who publishes a requested cooperative close (row 184: the host, as for a forced exit), the payment states of `local-api.md` 17, and the restart rules for all three roles (section 4.2's matrix is its test list).
- **A5b `messages.md`** (CN-OP-1: message numbers and TLVs for the channel messages, `update_refused`, `close_request`), and the invitation and approval messages of invitation-only lobbies, with a signed answer to the joiner (row 173).
- **A5c `docs/notes/keys.md`** (CN-OP-2: the member's channel key branches, CH-18's family, the anchor key, the per-commitment seed).
- **A5d `journal.md`**: channel records (S1 to S5), payment records (payer, payee, host forwarding, host learned preimage), their anchored-batch marks (`journal.md` 4 step 4), and the design-2 values of `exit_ended` and `spend_seen` (row 185, piece A7).
- **A5e `exit.md`**: CH-23 amendment (CN-OP-3); P-1 retagged (decision S2-D3 moves its on-chain claims into Slice 2; the coinless cap stays); D3's fee source (anchor-only children, then wallet coins in row 186's order); **5.6's pre-signed child ladder withdrawn** (point 21a); the record values of A7.
- **A5f `terms.md`**: the member's floor on R and the member condition "maximum exit cost" with the worst-case computation (row 193; pieces F1, F2); row 186's join check; payment limits as host terms checked against the member's conditions (row 171: smallest and largest payment, most in flight); and whether Slice 2 needs a new terms vector at all (decision S2-D10).
- **A5g `channel.md`, the further review round its header asks for** ("Nothing should be built from it before a further review round"). Two reviews, SAFE. It also carries row 193 into the channel spec (the host's commitments at least R is CN-15a already; the exit-cost preview is new) and Q2's answer when it comes.

**A6. Prerequisites named by earlier decisions.** BUG-10 fixed, now rated Medium (row 163); the independent review of the restore rules (row 165, "before Slice 2"); "Keys for one lobby only, before Slice 2" (`docs/SLICES.md`; status not verified here, decision S2-D13). SAFE.

### Track B: the channel engine, simulator first (M2)

All SAFE. Each brings its simulator tests (`channel.md` 19) and vectors (`channel.md` 18), with every rule's test also run with the rule switched off to show the loss.

| Piece | What | Depends on | Spec | Test |
|---|---|---|---|---|
| B1a | Commitment builders: 4.1 to 4.6 (values, `topup`, trimming, order, anchors, nSequence 1 on the host's) | A5c, A5g | `channel.md` 4 | V-CH-1, V-CH-4, V-CH-6, V-CH-9; SIM-CH-24 |
| B1b | HTLC transactions and their anchors, `SIGHASH_ALL` (5) | B1a | 5 | V-CH-5, V-CH-13; SIM-CH-19 |
| B2 | Keys and secrets in `signer/`: basepoints, the member's shachain, the host's random secrets and their check (3.1 to 3.3) | A5c, A5g | 3.1 to 3.3, CH-18, CH-OP-3 | V-CH-2, V-CH-3 |
| B3 | Nonces and completion on receipt in `signer/` (CN-7 to CN-10) | B2, A5g | 3.4 | SIM-CH-7; V-CH-10 transcript; the signer boundary check |
| B4a1 | Update protocol, first half: `update_add_htlc` and `commitment_signed`, with S1 and S2 saved before sending (9.1 to 9.3) | B1, B3, A5d | 9 | SIM-CH-1; SIM-CH-4 (S1, S2) |
| B4a2 | Update protocol, second half: `revoke_and_ack` in BOLT 2's order, S3 saved before sending (9.4) | B4a1 | 9 | SIM-CH-4 (S3), SIM-CH-25 |
| B4b | Fulfil, fail, `update_fee` (host only, CN-15), `update_refused` and rollback (7.4) | B4a2 | 6.2, 7.4, 9 | SIM-CH-10, SIM-CH-20 |
| B4c | Reconnection and retransmission; one side behind (12.1, 12.2) | B4a2 | 12.1, 12.2 | SIM-CH-16; SIM-CH-7 (c) |
| B5 | The limits L1 to L10, including L8 (the deadline), CN-15a (rate ≥ R) and P-1's coinless cap within CH-25's one budget | B4a2, A4 | 7 | SIM-CH-8, SIM-CH-9, SIM-CH-15, SIM-CH-18, SIM-CH-21, SIM-CH-22 |
| B6a | Revocation: secrets received and checked, the penalty record (CH-19), the guard's `revoked_high` | B4a2, B2 | 10, CH-19 | V-CH-7 (record part) |
| B6b | The penalty transactions with **one rung each**, at `htlc_protect_rate` (Q2's fail-closed default) | B6a | 10, CH-5 rung 0 | SIM-CH-5 (with D1): every output of a revoked commitment swept, amounts asserted |
| B6c | **Blocked on Q2.** The further rungs and CH-17's locks, built only if the owner answers Q2 (a); under (d) a live re-sign instead | B6b, Q2 | 10, CH-5, CH-17 | V-CH-7 (ladder part); no rung broadcast before its lock |
| B6d | The poisoned-host marker (row 114) | B6a | `exit.md` 6.1 | The marker set on a detected breach, kept across restart, shown |
| B7 | The penalty-file entry, state blobs and backup blobs (11), shared by the folder copy and the tower | B6b | 11; `watchtower.md` 2 | V-CH-8, V-CH-11 |
| B8 | Restore (12.3, CN-9): `close_request` only (the host publishes and pays the requested close, row 184), merge of copies | B6a, B7 | 12.3; `exit.md` 6.7 | SIM-CH-11, SIM-CH-12, SIM-CH-23 |
| B9 | Opening inside the creation round (8) | B4a2 | 8; `safety-rule.md` 4.3 | SIM-CH-21; S5 save before the first partial |

### Track C: the payment engine

All SAFE (a forwarding bug moves money).

| Piece | What | Depends on | Spec | Test |
|---|---|---|---|---|
| C1 | Payee: invoice with `min_final_cltv_expiry_delta` ≥ `(n + 1)·A + (B − 1) + M`; preimage generated and journaled before the invoice is returned; final-hop checks; release record (S4) before `update_fulfill_htlc` | A5a, B4b | `payment.md`; `channel.md` L8, L9, S4 | Three-node simulator: an invoice paid once; paid twice (second failed); paid short, late or with a wrong secret (each failed back, balances unchanged) |
| C2 | Payer: the payment record, idempotent by `request_id`, journaled before `update_add_htlc`; `too_close_to_end`; the routing-fee limit | A5a, B4b | `payment.md`; `local-api.md` 17 | A repeated `request_id` sends once; a crash before and after the add |
| C3a | Host forwarding, outgoing: the onion read, the forwarding record (in channel and id → out channel and id) journaled before the outgoing add; H18 and the incoming-side delta (S2-D9); `host_stop_credit`; the payment limits of the terms (row 171) | A5a, B4b, C4b | `payment.md`; `exit.md` H6, H18 | No outgoing add without its forwarding record; R2-4's host-side loss in the simulator |
| C3b | Host forwarding, back: the learned preimage journaled **on receipt of `update_fulfill_htlc`, before the host's next `revoke_and_ack` or `commitment_signed`** on that channel (S2-D4); upstream fulfil; fail propagation | C3a | `payment.md` | The three-node kill matrix (4.2) in the simulator; the host never removes a downstream payment without the secret on record |
| C3c | The host's restore guard (row 183): after a restore the host publishes nothing of its own and forces no one until its guard proves its records current | C3b, B8 | `payment.md`; host side of `exit.md` 6.7 | R2-13 |
| C4a | The onion: review of upstream's onion code against BOLT 4 (read only, S2-D6) | A5a | BOLT 4 | A written review with every difference |
| C4b | The onion: the pinned import and its glue | C4a | BOLT 4 | BOLT 4 test vectors |
| C5 | Payment states and replay at start (`pending`, `done`, `failed`, `stuck`, `back_by`) | C1, C2, C3b | `local-api.md` 17 | Every state reached and rebuilt from the journal alone |

### Track D: what protects a balance on chain (pulled forward from Slice 3, decision S2-D3)

All SAFE.

| Piece | What | Depends on | Spec | Test |
|---|---|---|---|---|
| D1 | The watcher runs while locked: holds the penalty file and the watch bundle, broadcasts the penalties (`watching.state = watcher_locked`) | B6b, B7 | `exit.md` 6.6; `local-api.md` 4.7; `storage-encryption.md` 8.7 | SIM-CH-5; regtest R2-9 |
| D2 | The folder copy, a counting copy (`watchtower.md` 7.2): the penalty-file entry and record entry written and synced to a folder the person chose; its acknowledgement for L5 and L9 | B7 | `exit.md` CH-19, CH-20; `watchtower.md` 5, 7.2 | L9 waits for the sync; a folder that fails stops receiving above the cap; restore merges it (SIM-CH-12) |
| D3a | The channel half of leaving alone, own commitment: the latest commitment and its anchor-only child after P4's path, on a design-2 path (P4 re-checked after the re-import) | B1b, A2, A3, A7, P4 (#135, #136) | `exit.md` 6.1, 6.3; `channel.md` 13.1 | SIM-CH-2; R2-10 (part) |
| D3b | Payment claims: HTLC-success through the 2-of-2 HTLC transaction; the direct claim on the host's commitment; the `payment_on_chain` trigger at `go_on_chain_by(h)` | D3a | `exit.md` P-1 | SIM-CH-3; R2-10, R2-10c |
| D3c | **Fee source** (S2-D15): anchor-only children first (`exit.md` 5.2), then wallet coins in row 186's order (penalty, then payment claim, then payout, then exit step), one coin per concurrent child; a member with no coin keeps P-1's cap | D3b | `exit.md` 5.1, P-1; row 186 | Two concurrent claims with one coin: the penalty is funded first; amounts asserted |

### Track E: the program, the API and the screens

| Piece | What | Lane | Depends on | Test |
|---|---|---|---|---|
| E1a | Composite node: a channel engine per live seat and hosted leaf; channel messages over the transport | FAST (wiring) | B4a2 | `tests/program/composite.py` gains channel cases |
| E1b | The chain port's watches on channel outputs (commitments, HTLC transactions, the funding output): what triggers penalties (S5), second-stage penalties and payment claims | **SAFE** (a missed watch misses a breach) | E1a, B6a | A revoked commitment seen by the chain port reaches the watch engine and its penalty is broadcast; with the watch removed, the test fails |
| E2 | Local API 17 (payments, invoices), channel balances on `GET /payments`, attention codes (`gate_failed`, `restored_channel_at_risk`, "not protected on chain") | FAST | C5, E1a | API tests for every error code of 17 |
| E3 | Screens: pay (decode, review, confirm with the passphrase), receive (invoice, "needs the app open"), balance, payment list with states, the protection strip (counting copy, watcher); on the join screen, the worst-case exit cost and the member's limit (F2) | FAST (the refusal itself is F2's, SAFE) | E2, F2 | The walkthrough of section 4.4 |
| E4 | Test switches (test build only): `--test-final-cltv-short N` (payer), `--test-host-accept-short-delta N` (host accepts an incoming payment N blocks short of its own delta, S2-D9), `--test-host-no-remove` (host keeps a fulfilled payment), `--test-host-publish-revoked N` (host), `--test-payee-hold` (payee withholds the secret), **`--test-kill-after-send M`** (exit at once after sending the M-th channel message of the given type, before any later storage write). The record kill points use the existing `--test-crash-after-record T` and `--test-kill-at K` [C: `program/options.c:164`, `:174`] | FAST | E1a | Each switch shown to act; the release build refuses each (`TEST_STRINGS`) |
| E5 | Harness: `tests/program/slice2.py` (multi-process, regtest); an off-chain ledger check (every channel's outputs sum to its funding output, every payment's three balance changes agree) beside P1's on-chain `tools/chain-ledger.py` | FAST | E1a | The ledger check fails on one altered satoshi |

### Track F: exit fees (row 193, owner 2026-12-07, carried in full)

Row 193, as the owner decided it (5:10 pm ET): "whoever has a real economic interest in getting the coins out pays to push them out through the P2A anchor". **R is a lobby term** (EXIT-FEES option I), enforceable because it is in the signed bytes and every member checks it before signing; **default 0.1 sat/vB**, and **a member's join conditions may require a floor**. Above R, the P2A anchor lets anyone who wants the coins out pay: **the host before E, the payee from its own payout output from E**; a pin under TRUC is bounded (about r × (V + 1,000 vB) per step) and is delay, never loss of the balance. **No multiple pre-signed rates** (owner decision 3 stands; the coordinator's ladder suggestion of C226 is withdrawn). **Each member is shown its worst-case exit cost before joining and may refuse** a lobby where that cost exceeds its limit. **The host's commitments also pay at least R** (CN-15a). This plan therefore never says "the host pays" without "up to R".

**F1. The member's floor on R.** SAFE. A member condition "minimum tree rate", checked at proposal against term 32, and the same floor on `commit_feerate` (CN-15). *Depends on:* A5f. *Test:* a proposal one sat/kvB below the floor refused with its reason; at the floor accepted; the host's commitment co-signed only at or above R (SIM-CH-18).

**F2. The worst-case exit cost, and row 186's join check.** SAFE (it refuses or accepts a lobby). At proposal the member computes, from the terms (R, `channel_sat`, W), its depth and its own fee assumption, the worst case it may pay to get its coins out before E: its path's steps above R through P2A, its commitment and claims above the anchor-only rate, as `exit.md` 5.1 and P-1 count them. It shows the figure, and refuses the lobby when it exceeds the member condition "maximum exit cost". It also refuses a new join when the wallet cannot fund the worst-case concurrent claims of all its factories in row 186's order. *Depends on:* A5f, F1. *Test:* the figure asserted to the satoshi for host + 3 at d = 2 and R = 0.1 sat/vB; a limit equal to the figure accepted, one sat below refused with its reason; a second join refused when the wallet's coins cover the first factory's claims only.

### Track G: laddering (tentative row 137), in parallel, not on Slice 2's critical path

Laddering moves a balance; it needs payments to exist. Only the same-host path of `LADDERING.md` is pulled forward: G1, the host's successor lobby; G2, the member's roll-forward as a payment from its old channel to its new one through the same host (a Slice 2 payment, C1 to C3), or a co-signed close into the new funding (purpose 5, `LADDERING-DESIGN.md`). Never upstream's rotation (row 148, row 168). Every piece SAFE. Started only after the owner's final answer on row 137 and after C3b; its own plan is `LADDERING-DESIGN.md`. Its paths are rated N* until `exit.md` and `safety-rule.md` carry X1 to X12 (row 188), and no move is built before then. Host-sent wake-ups are pulled forward with it (row 179). A member in two factories at once falls under row 186's join check (F2).

### Track H: the tower

Its own plan, per `spec/watchtower.md`, packaged as a non-root unit with a per-network configuration (row 176). Slice 2 needs from it only the counting-copy interface that D2 also uses (B7's blobs). Timing: section 5.

### 3.1 Order and parallelism

1. **Now:** A5 (specs, A5g first), A6, A7, C4a, E1a, E4, E5.
2. **After A5g, at zero balance:** B1 to B4, B9, C4b. The channel runs on signet at zero member balance in INTERIM factories (CN-19).
3. **In parallel:** A1 to A3 (design 2, job design2), A4 (#153, with row 178's watcher check).
4. **Then:** B5, B6a, B6b, B6d, B7, B8, C1 to C3, C5, D1 to D3, E1b, F1, F2, E2, E3. **B6c only after the owner answers Q2.**
5. **Regtest with balances** once A2 and A3 land (design-2 trees); signet milestone after that (4.4).
6. **G** after C3b and the owner's answer on row 137; **H** per section 5.

---

## 4. Regtest scenarios and the signet milestone set

Every scenario runs as separate `gazpacho-test` processes (host + members), on regtest with two nodes as two operators (the Slice 1.5 harness, `docs/SLICE-1.5-PLAN.md` 1.2), on design-2 trees (A2), with T1 terms at their `channel_sat` of 100,000 (S2-D10). Each asserts outcomes: balances to the satoshi, the payment's state, txids where anything reaches the chain, and the off-chain and on-chain ledgers (E5, P1).

### 4.1 Payments and deadlines

| # | Scenario | Pass when |
|---|---|---|
| R2-1 | m1 pays m2 5,000 sat through the host, then m2 pays m1 3,000 | Each step: payer −(amount + host fee), payee +amount, host +fee, on every party's screen and API; the folder copy acknowledged before each release above the cap |
| R2-2 | 20 payments alternating both ways, with 12 in flight at once | All `done`; balances as the sum; the 13th in flight refused (7.5) |
| R2-3 | A payment whose final expiry is one block short of L8 (`--test-final-cltv-short 1`) | m2 fails it back (L8); every balance unchanged; failure code `incorrect_or_unknown_payment_details`; at exactly L8 it succeeds |
| R2-4 | **Host-side.** The host accepts an incoming payment one block short of its own delta (S2-D9) (`--test-host-accept-short-delta 1`); the payee withholds the secret until its own expiry (`--test-payee-hold`), then claims on chain | The host's claim from the payer loses the race: the host is out the amount, the payer and payee whole, all asserted to the satoshi from the confirmed transactions (in the simulator per PR, on regtest nightly). Without the switch the host refuses the payment. The payee's acceptance depends only on L8 (R2-3); no member check is involved |
| R2-5 | m1 pays m2 after `host_stop_credit(m2)` | The host refuses at once (no add toward m2); m1's API shows `too_close_to_end`; nothing moved |
| R2-6 | A payment above `UNPROTECTED_MAX` with the folder copy failing | m2 does not release; the payment fails back at L8's date; balances unchanged; the strip shows the copy down |
| R2-7 | A payment toward a member of an INTERIM factory (a factory built before A2) | Refused (L1); m2's balance 0 on every commitment signed |
| R2-8 | The host stopped while a payment is pending | Pending, then `failed` or `done` after the host returns; nothing lost |
| R2-13 | The host restored from a backup older than its last payment (row 183) | The restored host publishes no commitment of its own and forces no member out until its guard proves its records current; members' balances unchanged; the host's attention code shown |
| R2-14 | A member's watcher stopped and no tower registered (row 178) | An incoming payment is refused (A4); the member's balance stays 0 on every commitment signed |
| R2-15 | A member whose worst-case exit cost (F2) is one sat above its limit is invited | The join is refused with its reason, before any signature; at the limit it joins |

### 4.2 Killing a program at every step

For each payment direction, each of payer, host and payee is killed (SIGKILL) at two kinds of point:
- **after a record:** at every journal batch of the payment, by record type with `--test-crash-after-record T` for each channel record (S1 to S5) and each payment record (A5d), and nightly by `--test-kill-at K` for every K up to the payment's last storage write. Save before send means these kills land before the guarded message goes out;
- **after a send:** with `--test-kill-after-send M` (E4), just after the program sent `commitment_signed`, `revoke_and_ack`, `update_fulfill_htlc` or `update_fail_htlc` and before any later write. The peer has the message; the killed side must retransmit in BOLT 2's order (`02-peer-protocol.md:3509`) and must not sign the same commitment with fresh nonces (CN-7 to CN-9).

The killed program is restarted; the others keep running. One case per cell; two kills in one payment as a second pass.

| Killed | Points | Pass when |
|---|---|---|
| Payer | after: payment record; its S1, S2, S3 on the payer–host channel; the fulfil's removal round. After send: each `commitment_signed` and `revoke_and_ack` | The payment ends `done` or `failed`, never both, and is never sent twice for one `request_id`; balances as R2-1 or unchanged |
| Host | after: every S1 to S3 on both channels; the forwarding record; the learned preimage; each fail and fulfil. After send: each of the four messages on each channel. **After receiving the payee's `update_fulfill_htlc`, before the host's next `revoke_and_ack` or `commitment_signed`** (S2-D4) | No incoming payment is fulfilled upstream without the secret journaled first; no downstream payment is removed without it; no outgoing add exists without its forwarding record; after restart every pending payment resolves; the off-chain ledger balances on both channels |
| Payee | after: S1 to S3; the release record S4. After send: `update_fulfill_htlc`, each `commitment_signed` and `revoke_and_ack` | Never a fulfil without S4 on record; after restart the payee still holds every credited payment; no member secret nonce appears twice in the transcript (SIM-CH-7) |
| Payee, late | killed with a released secret and the host not removing it (`--test-host-no-remove`), restarted **after `go_on_chain_by(h)` has passed** | At once on restart the payee goes on chain (D3) and receives balance + payment; amounts and txids asserted; the record ends with A7's outcome |

Each cell also checks: no channel failed (except the late cell), no commitment broadcast, no tower or folder entry missing for a revoked state. Count: about 3 parties × (12 record points + 6 send points) × 2 directions ≈ 108 cells per pass [R], each a minute on regtest; per PR the simulator runs them, regtest runs them nightly (S2-D11).

### 4.3 What reaches the chain

| # | Scenario | Pass when |
|---|---|---|
| R2-9 | The host publishes a revoked commitment with two payments (`--test-host-publish-revoked N`) while the member's wallet is locked | The locked watcher (D1) broadcasts the penalties; the member receives every output at `payout_script` less the penalty fees; txids and amounts asserted; recorded as a penalty (A7) |
| R2-10 | m2, with a wallet coin, released a secret; the host never removes the payment (`--test-host-no-remove`) | At `go_on_chain_by(h)` m2 leaves alone (P4 path, then its commitment, then HTLC-success) and receives balance + payment at its scripts, its fees paid from its coin in row 186's order; asserted from the confirmed transactions; recorded as a payment claim (A7) |
| R2-10c | As R2-10, **m2 with no wallet coin** | A payment that would put m2's coinless claims above `UNPROTECTED_MAX` is refused before release (B5); one at or below the cap is claimed with anchor-only children at 0.1 sat/vB; amounts asserted |
| R2-11 | The host forces m2 out with a payment pending (H6) | SIM-CH-3's outcome on chain: `to_remote` equals the balance at m2's receive-chain script; recorded as a channel close (A7) |
| R2-12 | Nobody acts; E passes with a payment in flight | The design-2 payout pays m2 the whole channel output less P(r) (`exit.md` P-1 step 6); recorded `ended_how = paid_at_end_date`, never `unexplained_spend` (A7) |

R2-9 to R2-12 are the Slice 3 tests brought forward by S2-D3; each asserts the recorded `ended_how` and `spend_seen` classes (row 185).

### 4.4 The signet milestone set

At the end of Slice 2, on design-2 trees, through the interface (walkthrough) and through the API (automated), twice:
- **SG-1:** host + 3, T1 at `channel_sat` 100,000; R2-1 both ways; each member's join screen shows its worst-case exit cost (F2).
- **SG-2:** R2-3 and R2-5 (a refusal for too little time, on the screen).
- **SG-3:** R2-1 with the payer, then the host, then the payee killed once each mid-payment (one record point and one after-send point each), restarted; balances checked.
- **SG-4:** one factory left to its end date with balances, payouts asserted and recorded `paid_at_end_date` (it doubles as the funds recovery).

Capital and cost [R]: T1 at host + 3 locks about 0.8 million sat per factory (`terms.md` 4.2: 802,811 at 4 members and 100,000-sat channels, without the payout reserve); fees at 0.1 sat/vB are the funding and the payouts, a few hundred sat. Moved only within the owner's standing approval, logged in `FUNDS.md`, and every coin recovered by the payouts at E or by host recovery.

---

## 5. The watchtower question

**The owner's position.** 2026-12-06: the key-less tower is part of the product. 2026-12-07: "yes ship the watchtower before slice 2" (row 152; row 176 packages it "before Slice 2" too). The suggestion that the tower, and the backups that depend on it, may move after Slice 2 came to this job through the coordinator's brief; the owner-decisions file records only "before Slice 2". Row 204 now records the question as the owner's call. This section evaluates it.

**What in Slice 2 depends on a tower or a backup.**
1. **CH-20 option C** (owner-approved, row 151): above `UNPROTECTED_MAX` a member releases no secret until a **counting copy** acknowledged (`channel.md` L5, L9). A counting copy "is a tower, or a folder the person chose" (`watchtower.md` 7.2). So Slice 2 needs a counting copy, not necessarily a tower. Piece D2 gives one.
2. **Answering a revoked host state while the app is closed** needs something holding the penalty file to run every watch interval, W − B − A − M = 121 blocks (about 20 hours) on signet (`exit.md` 4.3). The member's own watcher running while locked (D1) answers it while the device runs; the tower answers it while the device is off.
3. **A restore after a lost device** is complete only with a copy the host does not control (BACKUPS 5). The folder copy is that copy if it is off the device; a folder on the same disk does not survive the device's loss.

**The risk without a tower, while members are online during demos.** All parties are ours, on signet. A member whose program runs (D1) answers a breach itself; the residual risk is a member switched off for more than 121 blocks while its host is hostile, and a lost device whose folder copy was on it. On signet with our own host, neither loses real value. **The cap binds hard** (S2-D10): `UNPROTECTED_MAX` is 1% of the channel (1,000 sat at T1's 100,000; 100 sat on Slice 1.5's 10,000-sat signet override), so a counting copy is needed for most payments, which D2 supplies.

**The latest point the tower must land.** It must land before the earliest of: (a) any build given to people outside the project (a public signet binary; threat model SC-5); (b) Slice 3's signet milestone, whose done criteria have the host stopped and members leaving alone, where an offline member's protection is the tower's job; (c) any member holding a balance above `UNPROTECTED_MAX` without a counting copy off its device; (d) any real value. Before real value, the claim "online once a month" (superscalar.win) is false without it (rows 106, 156).

**Decision S2-D1** (row 204, owner's call). `[OPTIONS] When the tower ships — owner 2026-12-07: before Slice 2 (rows 152, 176); later suggestion, through the coordinator's brief: after Slice 2 — options: (a) keep: the tower before Slice 2 starts, (b) the tower in parallel: Slice 2 proceeds with the locked watcher (D1) and the folder copy (D2) as its counting copy; the tower must land before Slice 2's signet milestone with any balance above the cap held by a member whose copy is on the same device, and in any case before Slice 3's milestone and before any public binary; (c) after Slice 2 entirely, before Slice 3 — recommendation (b): Slice 2's done criteria need a counting copy, which D2 gives in half a day, and the locked watcher, which D1 gives; nothing in Slice 2 is unsafe without the tower once L5 and L9 are coded (they fail closed: no release above the cap without an acknowledged copy); (b) keeps the tower ahead of every point where an offline member or an outside user relies on it; (c) risks Slice 3's milestone and the monthly-liveness claim — under (b), row 178's gate refuses any balance while the member's watcher (D1) is not running, so no balance is ever held with neither watcher nor tower; CONFLICT 25 (monthly liveness) stays open until the tower lands — revisit if D2 slips (then (a)), or if any outside user is to run Slice 2 (then the tower first). Code now: D1, D2 and L5/L9 in Slice 2 regardless; the tower's code, as a non-root unit (row 176), on its own track.`

---

## 6. Traceability

| # | Requirement | Designer | Specification | Decision rows |
|---|---|---|---|---|
| RQ1 | Payments both ways through the host | 1143/1 (HTLCs on hosted channels) | `channel.md` 9.3; `payment.md` (A5a) | 1, 10, 144 |
| RQ2 | Refuse a payment with too little time | 1242/1 (`final_cltv_delta`); 1143/16 (delta plus margin); 1143/1 | `exit.md` 4.4, CH-9, H18; `channel.md` L8; `local-api.md` 17 `too_close_to_end` | 1, 2c, 10 (P8), 116 |
| RQ3 | Go on chain before a released payment expires | 1143/16 ("MUST drop the construction onchain"); BOLT 2 ("MUST fail the channel", `02-peer-protocol.md:2721-2724`) | `exit.md` 4.4 `go_on_chain_by`, 6.1, P-1 | 15, 185, 206; S2-D3 |
| RQ4 | A kill mid-payment loses nothing | 1242/1 (old backups and nonce reuse) | `channel.md` 9.4, 12, CN-7 to CN-9; `payment.md`; `journal.md` | 29, 151, 165, 183, 207 |
| RQ5 | Exit fees: the host pre-pays R; above R whoever wants the coins out pays through P2A (the host before E, the payee from E) | 1242/1; 1143/26 | `channel.md` 6, CN-15a; EXIT-FEES; `terms.md` (A5f) | 193, 144, 3, 186 |
| RQ5a | Each member sees its worst-case exit cost before joining and may refuse | — (row 193) | `terms.md`, `channel.md` (A5f, A5g); F2 | 193, 186 |
| RQ6 | The balance is paid at E if nothing else happens | 1143/26; 1242/1 (hosted Poon-Dryja inversion) | `exit.md` 3.1, P-1 step 6 | 1, 2a, 16, 110 |
| RQ7 | Old states punished | 1242/1 (old-state poisoning, for DW only; Poon-Dryja revocation for channels) | `channel.md` 10; `exit.md` CH-5, CH-17, CH-19 | 9, 10, 18, 27, 129, 133, 161, 209 (Q2) |
| RQ8 | An independent copy of the penalty data | Not in the designer's posts (row 156) | `watchtower.md`; BACKUPS | 106, 107, 151, 152, 155, 156, 158, 159, 176, 204 |
| RQ9 | No balance outside design 2, nor without a watcher | 1143/26 and 1242/1 recommend the inversion; binding: owner decision 1 | `safety-rule.md` 12; `channel.md` 14 | 1, 17, 102, 108, 154, 178, 187, 205 |
| RQ10 | One pre-signed rate per transaction | — | `exit.md` 5.5; 5.6 withdrawn (A5e) | 3, 193 (penalties: UNCLEAR, Q2) |
| RQ11 | nSequence 1 on the host's commitment | — | `channel.md` 4.1; `safety-rule.md` C8 | 3, 18, 28 |
| RQ12 | Commitment rate at least R; the member's floor on R | — | `channel.md` CN-15a; `terms.md` (A5f) | 193 |
| RQ13 | Local multipath | 1242/1; 1143/16 | none (D22); S2-D8 | 124, 125, 137 |
| RQ14 | Release a secret only when irrevocably committed and copied | BOLT 2 | `channel.md` L9, CH-12 | 151 |
| RQ15 | Laddering pulled forward | 1143/1; 1242/1 | `LADDERING-DESIGN.md` | 137, 141, 148, 149, 150, 168, 179, 188 |
| RQ16 | Payouts to the member's own receive-chain script | — | `exit.md` 3.4; `channel.md` CH-16 | 4, 22, 43 |
| RQ17 | Invitation-only lobbies while seats are free | — | `safety-rule.md` 14; `messages.md` (A5b) | 7, 160, 173 |
| RQ17a | Payment limits a member can bound before signing | — | `terms.md` (A5f) | 171 |
| RQ17b | Design-2 outcomes recorded, never `unexplained_spend` | — | `exit.md` `exit_ended`, `spend_seen` (A7) | 185 |
| RQ17c | A restored host forces no one until its records are proved current | — | `payment.md`, host side (A5a, C3c) | 183 |
| RQ18 | Factory size within the tested maximum | — | C8 | 19, 111, 117 |
| RQ19 | A poisoned-host marker after a host fault | — (superscalar.win) | `exit.md` 6.1 | 114 |

**Every register row this plan depends on, and how it is honoured.**
- **Design 2 and the gate:** 1 (design 2 before any balance: A1 to A4 gate every balance), 2a, 2b, 2c (`host_stop_credit` in C3a), 2d and 30 and 37 (D2-13R in A3), 16 (capacity floor in A3), 17, 102, 108, 154 (gate, A4), 40 and 109 (no host-alone path: A3), 110, 119 (checks flip at A2), 120 (per-output payouts).
- **Channel and penalties:** 9 (C12 exception for the revocation basepoint: B2), 10 (option C, and the tentative P1 that keeps penalty ladders: B1b, B6b, B6c; P1 is Q2's option (a)), 18 and 28 (nSequence 1: B1a), 24 and 27 (no obscured number: B1a), 129 (shachain for the member: B2), 133 (no P2A on penalties: B6b), 161 (fixed second-stage txids: B1b), 209 (Q2, owner's call: B6c blocked).
- **Fees:** 3 (owner decision 3, restated with 193: one rate per transaction; 5.6 withdrawn; penalties Q2), 112 and 122 (P2A on tree transactions, always on), 144 and 193 (carried in full in track F: R a lobby term, the host pre-pays R, above R whoever wants the coins out pays through P2A, the member's floor F1, the worst-case exit cost F2, the host's commitments at least R: B5), 186 (fee order and join check: D3c, F2), the second row 194 (shared payouts' fees from the members' surplus against row 144: a design-2 question, open for the owner's review; Slice 2 adds no shared payout of its own).
- **Copies and tower:** 8 (resolved by 151), 106, 107, 151, 152, 155, 156, 158, 159 (section 5; D1, D2, B7, B8), 135 (two towers, liveness: track H), 176 (non-root unit: track H), 178 (no balance without a watcher: A4), 204 (S2-D1, owner's call).
- **Payments and safety:** 15 (claim dates kept: D3), 114 (marker: B6d), 138 (exit must fit: L8 and `go_on_chain_by`), 163 (BUG-10: A6), 165 (restore review: A6), 171 (payment limits in the terms: A5f, C3a), 183 (host restore guard: A5a, C3c, R2-13), 184 (the host publishes and pays a requested close: A5a, B8), 185 (design-2 outcomes recorded: A7), 206, 207, 208 (S2-D3, S2-D4, S2-D5).
- **Design 2:** 187 (design 2 before Slice 2: S2-D2), 205 (build or import it ourselves rather than wait: S2-D2 (c), job design2).
- **Scope and laddering:** 4 and 25 (no key handover), 177 (never Soup's key turnover: nothing in Slice 2 hands over a key), 7 and 160 (free seats; invitation only), 173 (invitation and approval messages: A5b), 111, 117, 19 (size), 116, 124, 125, 126, 127, 128, 132 (advanceless, one member per leaf: no leaf change in Slice 2), 136 (JIT, async: not in Slice 2), 137, 141, 148, 149, 150, 168, 179, 188 (laddering: track G).
- **Restore and indexes:** 22, 36, 38, 43 (receive-chain allocator: the CH-16 key K and `payout_script` come from it).
- **Not touched by Slice 2:** rows 5, 6 (process), 11 to 13, 20, 21, 23, 26, 29, 31 to 35, 39, 41, 42, 44 to 55 (Slice 1 lobby and watch-budget mechanics, unchanged), 56 to 101 and 103 to 105 (P5, INTERIM host recovery; only 87's byte-derived profile is shared with A4, and 90's channel-output height must be re-derived once A2 supplies a channel script), 113, 115, 118, 121, 123, 130, 131, 134, 139, 140, 142, 143, 145 to 147, 153, 157, 162, 164, 166, 167, 169, 170; 172, 174, 175 (lobby rate limits, invitation expiry, host ladder preview: lobby and laddering work, not Slice 2's payments); 180 (creation cap); 181, 182 (pseudo-Spilman, 1.1.0, point 28); 189 to 192 (spec layout and model tooling); the first row 194, 195 (P5); 196 to 200 (P9); 201 to 203 (P5 signer).

---

## 7. Design decisions, tagged

Form: `[TAG] title — designer/docs position (route, quote) — our position (spec/code) — options — recommendation and reasoning — revisit — code: now / later (which slice) / never`.

### 7.1 Critical, and the owner's calls on penalties and ladders

- **S2-D2** (row 205). `[CRITICAL] Slice 2 waits for design 2 — binding: owner decision 1 ("before any member holds a balance") and row 187 ("before Slice 2"); the designer recommends the inversion (1143/26; 1242/1: "we should use … in actual implementations") but does not forbid balances under the LSP-favoured timeout — channel.md CN-D9, CN-19: no balance in an INTERIM factory; upstream #508 open, unchanged since 2026-11-14 — options: (a) wait for upstream #508, then A2 and A3; (b) relax the gate on signet; (c) build or fork design 2 ourselves, with two reviews, keeping an upstream PR open (decision 5 prefers upstream; row 205's coordinator note: "build or import it ourselves rather than wait on upstream") — (c), now being planned by job design2 (DESIGN-2-BUILD.md, its section 2 weighs import against build); (a) leaves Slice 2 on a stale upstream draft; (b) breaks owner decision 1 — revisit if #508 is reviewed and merged upstream before our build lands (then import it) — code: now (A1 to A4 are on the critical path).`
- **S2-D3** (row 206). `[CRITICAL] On-chain claims of released payments move into Slice 2 — 1143/16: when an HTLC runs short, "participants ***MUST*** drop the construction onchain"; BOLT 2: past the fulfilment deadline, "MUST fail the channel" — exit.md 7.6 P-1 tags on-chain claims "Slice 3", while channel.md L9 releases secrets in Slice 2; without D3, a host that keeps a fulfilled payment and closes on its commitment after h takes it back by the timeout path — options: (a) D1 to D3 in Slice 2, with P-1's coinless cap kept permanently; (b) keep Slice 3, and until then cap all released-but-unremoved value at UNPROTECTED_MAX per channel; (c) accept the risk on signet — (a): it is what the designer requires and what makes "loses nothing" true when a host misbehaves; the cap stays for coinless members whatever D3 does, because a member with no coin can confirm its claim only through the anchor-only child (exit.md 5.1, P-1, CH-25); (c) contradicts the trust principle (owner, 2026-12-07) — revisit never; amend exit.md P-1's tag (A5e) — code: now (D1 to D3; the cap in B5).`
- **S2-D4** (row 207). `[CRITICAL] The host's forwarding record and learned preimage are journaled before they are acted on — lnd's circuit map, "persistent storage of circuit routing information"; lnd: preimages committed "just before accepting the new remote commitment"; Eclair's PendingCommandsDb — channel.md 9.4 covers one channel only — options: (a) a forwarding record before the outgoing add, and the learned preimage on receipt of update_fulfill_htlc, before the host's next revoke_and_ack or commitment_signed on that channel (after it the payee will not resend the fulfil), both anchored batches; (b) rebuild links from both channels' states at start — (a): (b) cannot tell a payment the host never forwarded from one whose outgoing add was lost, and a host that forgets a learned preimage loses the payment; the member side is already covered by S4; this is the host's money only — revisit if the journal's write cost per payment matters — code: now (A5a, A5d, C3a, C3b).`
- **S2-D5** (row 208). `[CRITICAL] The locked watcher is part of Slice 2 — local-api.md 4.7: "A locked Slice 1 wallet watches nothing"; ROADMAP 2.4: "That must change before Slice 2"; row 178: "No funding without a watcher" — options: (a) build D1 in Slice 2, and A4 refuses a balance while neither D1 runs nor a tower is registered; (b) refuse every balance while locked — (a): (b) would make every payment wait for the person, and a revoked state can appear at any time — revisit never before mainnet — code: now (D1, A4).`

- **S2-D17** (row 209, owner's call; question Q2). `[UNCLEAR] Penalties and owner decision 3 — decision 3 (2026-12-03): "No multiple presigned fee rates", restated on 2026-12-07 with row 193, which withdrew the coordinator's locktime-staggered ladder (C226) for exit fees because there a pin is "delay, never loss"; the tentative P1 (row 10; exit.md lines 23, 469) keeps pre-signed penalty ladders — ours: exit.md CH-5, CH-17, channel.md 10.3 — the difference that matters: a late exit only delays the coins, but a late penalty loses them, because once the host's to_local delay ends the host takes its revoked output — options: Q2 (a) to (e) — recommendation (a), as the owner's decision, not as our reading — until answered, B6b builds one rung per penalty and B6c waits (fail closed: a single rung is inside decision 3 under any reading) — revisit at the owner's answer — code: B6b now; B6c on the answer.`
- **S2-D18.** `[CONFLICT] exit.md 5.6's pre-signed child ladder — owner decision 3 and row 193: no multiple pre-signed rates; EXIT-FEES D1 and D2 rejected ladders on tree transactions and payouts — exit.md 5.6 still specifies CPFP children at 2 to 200 sat/vB for tree steps, and "Under design 2 the payouts get the same ladder" — options: (a) withdraw 5.6; (b) keep it off by default — (a): it contradicts an owner decision, and row 193's P2A bump covers the same need — revisit never unless the owner reopens decision 3 — code: never; spec edit in A5e.`

### 7.2 Options and unclear points

- **S2-D6.** `[OPTIONS] The onion — designer: payments are ordinary Lightning ("a plugin (CLN, Eclair), client-provided trait structure (LDK)", 1242/1) — ours: no onion code; upstream has onion.c and onion_last_hop.c [C: upstream src/], not imported — options: (a) BOLT 4 onion from the first payment, importing upstream's onion code pinned and reviewed like the tree builder; (b) write our own BOLT 4 onion; (c) a Gazpacho "next member" field, onion later — (a): the payee's privacy toward the host is the same as Lightning's, the later "wider network" slice needs BOLT 4 anyway, and BOLT 4 has vectors; (c) would be thrown away, against SLICES rule 4 — revisit if the import's onion code fails review, then (b) — code: now (C4).`
- **S2-D7.** `[OPTIONS] The host's fee on a member-to-member payment — designer: routing fees are one of the LSP's earnings (1143/1); ux-decisions: a per-payment fee (row 149) — ours: local-api 17 shows host_fee_sat — options: zero in Slice 2; the host's terms' fee — the terms' fee, shown before confirming, default 0 on signet: it exercises the field without deciding row 149 — revisit with row 149 — code: now (C2, C3).`
- **S2-D8.** `[UNCLEAR] Multipath across two factories of one host — 1242/1: "the LSP and client now have to implement local multipath" — ours: one channel per member per factory (D22); laddering (row 137) gives a member two at once — options: (a) no multipath in Slice 2: can_send and can_receive are per channel, and a payment larger than one channel is refused with above_receivable; (b) local multipath at the host — (a) for Slice 2, (b) with laddering's G2 if moves need it — revisit at G2 — code: later (track G, if at all).`
- **S2-D9.** `[UNCLEAR] The host's incoming-side delta — BOLT 4: "cltv_expiry - cltv_expiry_delta >= outgoing_cltv_value" — exit.md H18 names only the delta toward the payee — options: (a) two conditions, a sum: incoming expiry − outgoing expiry ≥ (n_A + 1)·A + (B − 1) + M_host, the payer's path; and incoming expiry ≥ tip + H18 + that delta; (b) H18 only — (a): after the payee releases, the host must be able to claim from a silent payer on chain before the payer's expiry; this is the host's money only, so a member's safety never rests on it (exit.md 9, "its safety MUST NOT depend on them"), and R2-4 tests it on the host's side — revisit never — code: now (C3a), spec in A5a.`
- **S2-D10.** `[UNCLEAR] Terms for Slice 2 — channel.md: UNPROTECTED_MAX is 1% of the channel; htlc_min is about 346 sat and htlc_safe about 3,000 sat at 0.1 sat/vB (4.6) — T1's channel_sat is 100,000 (terms.md, T1); the Slice 1.5 signet runs override it to 10,000 (SLICE-1.5-PLAN 1.5), where the cap is 100 sat: every payment between 101 and 2,999 sat breaks L6, and no payment above 100 is received without a counting copy — options: (a) T1 without the override (cap 1,000), test payments of 5,000 (protected) and 500 (inside the budget); (b) a new vector T2 if A5f's new terms (row 171's payment limits, the floor on R) need one; (c) keep the 10,000 override — (a), with (b) only if row 171's limits change T1's bytes; the capital is about 0.8 million sat per factory, inside the standing approval — revisit with the owner's ladder rates (CN-OP-7, Q2), which move htlc_min and htlc_safe — code: none (terms and tests).`
- **S2-D11.** `[OPTIONS] Kill points — BOLT 2 asks one write per commitment_signed and retransmission in order; our journal has numbered batches, saved before each send — options: (a) kill by record type with --test-crash-after-record and after each send with --test-kill-after-send, per PR in the simulator; every storage write with --test-kill-at, nightly on regtest; (b) every write per PR — (a): the after-record kills land before the guarded send, so only the after-send kills reach the retransmission case; per-PR time stays in minutes as the build server's rules require; the nightly farm covers the rest — revisit if a nightly kill finds a bug a record-type kill missed — code: one new switch (E4).`
- **S2-D12.** `[OPTIONS] Laddering in Slice 2 — designer: laddering is core (1143/1, 1242/1); tentative owner yes to pulling it forward (row 137) — options: (a) on the critical path; (b) in parallel after C3, same-host path only — (b): moving a balance needs payments, and the owner's answer is tentative — revisit on the owner's final answer — code: later (track G).`
- **S2-D13.** `[UNCLEAR] "Keys for one lobby only, before Slice 2" — docs/SLICES.md, key exposure step 1 — K1 (#95, #98, merged) derives the factory key per seat; whether the whole step is done was not verified here — options: verify and close, or add a piece — verify in A6 before C1 — revisit at A6 — code: unknown until verified.`
- **S2-D14.** `[UNCLEAR, closed in draft 2] Row 193 and rows 171 to 192 — draft 1 read a register copy ending at row 170 and summarised row 193 from the brief, wrongly as "the host pays through P2A" — the register now runs to row 209 — closed: row 193 is carried in full in track F ("whoever has a real economic interest in getting the coins out pays", R a lobby term, default 0.1 sat/vB, a member's floor, the worst-case exit cost before joining, no multiple pre-signed rates, the host's commitments at least R), and rows 171 to 209 are placed in section 6 — revisit if the register changes again — code: F1, F2, B5.`
- **S2-D15.** `[UNCLEAR] Who pays D3's on-chain claims — designer: "the burden of unilateral close is placed on LSPs" (1242/1), yet a client with no coins cannot force the LSP (1242/1); row 193: above R whoever wants the coins out pays — exit.md 5.1: the member pays to leave alone, with no reserve (owner decision 6) — options: (a) anchor-only children first, then wallet coins in row 186's order (penalty, payment claim, payout, exit step), one coin per concurrent child, with P-1's cap kept permanently for coinless members; (b) a host-funded claim — (a), fail closed by the cap: (b) asks the party being claimed against to fund the claim, and contradicts row 193's principle — revisit if row 186 or owner decision 6 changes — code: now (D3c, F2, B5).`
- **S2-D16.** `[DEVIATION] Point 9 narrowed to released incoming payments — 1143/16: "participants ***MUST*** drop the construction onchain" for any pending HTLC short of time — ours (exit.md P-1): the member goes on chain only for an incoming payment whose secret it released; an outgoing payment has no deadline for the member (P-1 step 5) — kept: an unresolved outgoing payment can cost the member only money it already agreed to pay, and going on chain for it would spend fees to protect the host's side; the host's own deadlines are its rules (H6, H18) — revisit if a case is found where an outgoing payment's timeout loses the member more than the amount it sent — code: as specified.`

### 7.3 Deviations recorded (none new in code; each already decided)

- `[DEVIATION] Non-zero commitment fee — 1242/1 "0-fee commitment transactions" — channel.md CN-D5 — kept (owner to confirm) — code: as specified.`
- `[DEVIATION] No factory TLV, no push_msat, no extender split — 1242/1 "Necessary BOLT Extensions" — channel.md D20 — kept — code: as specified.`
- `[DEVIATION] No cut-through, no chaining, one member per leaf — 1143/16, 1242/1 — channel.md D22; rows 116, 124 — kept for 1.0.0 — code: never in 1.0.0.`
- `[DEVIATION] A key-less tower, absent from the designer's posts — rows 151, 152 — kept (owner) — code: track H.`
- `[DEVIATION] Above R, whoever wants the coins out pays through P2A — 1242/1 "the burden of unilateral close is placed on LSPs" — row 193 (owner, 2026-12-07) — kept (owner's principle) — code: F1, F2, D3c.`
- `[DEVIATION] The designer's MUST narrowed to released incoming payments — 1143/16 — S2-D16 — kept — code: as specified.`

### 7.4 Classification summary

| Class | Count | Points (section 2) |
|---|---|---|
| MATCH | 15 | 1, 7, 8, 10, 11, 12, 13, 16, 17 (up to R; above R a deliberate DEVIATION, row 193), 19, 22, 23, 24 (at E; a GAP before E for coinless members, S2-D15), 29, 30 |
| DEVIATION | 4 | 2, 5, 18, 26, all deliberate with their rows (7.3); none by accident. Also recorded in 7.3: point 17 above R, and point 9's narrowing (S2-D16) |
| GAP | 11 points, 9 distinct | 3 and 4, 6, 15, 20, 20a, 20b, 27, 28, 31 and 32 |
| CONFLICT | 3 | 14 (superscalar.win vs design 2, already decided: ours), 21a (`exit.md` 5.6's child ladder vs owner decision 3: not built, 5.6 withdrawn, S2-D18), 25 (superscalar.win's monthly liveness vs the watch interval, rows 106, 156; **open until the tower lands**) |
| UNCLEAR | 1 | 21 (does decision 3 reach member-signed penalties? Owner's call, row 209, Q2, S2-D17) |
| CRITICAL | 1 point, 4 decisions | Point 9 (S2-D3); decisions S2-D2, S2-D3, S2-D4, S2-D5 (7.1) |

Beyond the 35 points, one fact was not verified (S2-D13); S2-D14 is closed.

### 7.5 What must change in code, and when

- **Now (Slice 2):** A1 to A4, A7, B1 to B9 (B6c only after Q2), C1 to C5, D1 to D3, E1 to E5, F1, F2. None of these changes existing code's behaviour except A2's flip of `core/tree/checks.c:263-265` (row 119) and the locked state of `local-api.md` 4.7 (D1).
- **Later:** track G (after the owner's answer), track H (before Slice 3's milestone, section 5), multipath (S2-D8), cut-through and chaining (1.1.0).
- **Not at all:** the LSP-timeout HTLC rule of superscalar.win (point 14), upstream's 18-block final delta (point 12), `exit.md` 5.6's pre-signed child ladder (S2-D18).

---

## 8. Questions for the owner

- **Q1. The tower's timing** (S2-D1, row 204). Options (a) before Slice 2, (b) in parallel, landing before Slice 2's signet milestone with balances above the cap on same-device copies and before Slice 3 and any public binary, (c) after Slice 2. **Recommendation: (b).**
- **Q2. Do penalties get pre-signed fee ladders?** (point 21; S2-D17; register row 209, your call.)
  - **Why it is a separate question.** You restated on 2026-12-07 (row 193) that there are no multiple pre-signed fee rates, and for exits that is safe: a pin or a low fee there only **delays** the coins. A penalty is different. When the host publishes an old state, the member's penalty must confirm before the host's own delay ends; **if the penalty is late, the host takes the output and the member loses that money.** And the member may be away or have no coins, with only a tower or its locked watcher able to act. The tentative P1 (row 10) kept pre-signed ladders for penalties for this reason. The rungs are signed by the member alone, nothing pre-signed spends them, and BIP 68 locks stop anyone sending a high rung early; the coordinator's 4:45 pm reading (variants only where nothing pre-signed spends the transaction, staggered by locktime) fits them. But only you can say whether decision 3 covers them.
  - **Options.**
    - (a) **Keep penalty ladders** under P1: several member-signed rungs per penalty, rising rates, locked by CH-17. A tower can raise the fee with no coin and no key. Decision 3 then covers tree transactions, payouts and commitments, not penalties.
    - (b) **One rung only, at `htlc_protect_rate`** (10 sat/vB proposed). Inside decision 3 under any reading. Small payment outputs lose their penalty (they count toward `UNPROTECTED_MAX`), and a fee spike above the rung makes the penalty late: a loss.
    - (d) **One rung, at a rate chosen at each revocation** (the estimate times a multiplier), plus live re-signing when the member is unlocked (P1 already allows it). One pre-signed rate per transaction; a tower holds only that rung, so a spike while the member is away is still a loss.
    - (e) **Penalties signed `SIGHASH_ALL|ANYONECANPAY`**, which a tower or the member funds with an added input. One signature, outputs fixed, any fee; but the tower then needs coins, and the pinning and replacement analysis is not done.
    - (c) One rung plus a P2A anchor: ruled out, CH-17 and row 133 forbid it because anyone can take the child slot.
  - **Recommendation: (a)**, as your decision, because a late penalty is a loss and (a) is the only option where a key-less tower can always raise the fee. Until you answer, Slice 2 builds one rung per penalty (B6b, fail closed) and the further rungs wait (B6c).
  - Separately, and not a question: `exit.md` 5.6's pre-signed child ladder for tree steps and payouts contradicts decision 3; Slice 2 does not build it and A5e withdraws it (S2-D18).
- **Q3. On-chain claims in Slice 2** (S2-D3, S2-D15). **Recommendation:** move D1 to D3 into Slice 2; D3's fees come from anchor-only children, then the wallet's coins in row 186's order; a member with no coin keeps P-1's cap on released value permanently.
- **Q4. Slice 2's terms** (S2-D10). **Recommendation:** T1 without the Slice 1.5 override (`channel_sat` 100,000); a new vector only if row 171's payment limits change T1's bytes.
- **Q5. The host's per-payment fee** (S2-D7, row 149). **Recommendation:** the terms' fee, 0 on signet, until row 149 is decided.
- **Q6. Laddering's place** (S2-D12, row 137). **Recommendation:** in parallel, after C3b, same host only, its paths N* until X1 to X12 are specified (row 188).
- **Q7. Design 2: build it ourselves?** (S2-D2, rows 187, 205.) **Recommendation:** (c), build or fork it with two reviews, as job design2 plans, keeping an upstream PR open; import upstream's instead only if #508 is reviewed and merged first.

---

## 9. The adversarial review of this plan, and what it changed

The draft was read against the designer's four posts and every owner decision, looking for anything that contradicts them. Found and fixed:

1. **The first outline left on-chain claims in Slice 3**, as `exit.md` P-1 does. That contradicts 1143/16's "MUST drop the construction onchain" and the trust principle: a host could keep a fulfilled payment and take it back after its expiry. Fixed: S2-D3, track D, R2-9 to R2-12.
2. **The first outline moved the tower after Slice 2 outright.** That contradicts the owner's decision of 2026-12-07 (row 152). Fixed: section 5 presents it as the owner's question with the default unchanged, and option (b) keeps the tower ahead of every point where someone relies on it.
3. **A signet run with balances on the current (INTERIM) import** was considered to speed things up. It contradicts owner decision 1 and `channel.md` CN-19. Removed: signet runs at zero balance until A2.
4. **The first outline used Slice 1.5's signet channel of 10,000 sat** (an override of T1's 100,000), under which almost no payment passes L5 and L6. Fixed: S2-D10.
5. **Host-side checks as member protection.** H18 and `host_stop_credit` are the host's rules; row 102 and `exit.md` 9 say a member's safety must not depend on them. Checked: every member protection in the plan is a member-side check (L1 to L10, CN-15a, D1 to D3).
6. **A fee ladder on HTLC transactions** was considered for coinless claims. It contradicts owner decision 3. Not proposed: the HTLC transactions keep one anchor (CH-25).
7. **Payouts held by the tower** would make a tower-less Slice 2 simpler to argue. It contradicts `watchtower.md` 12 and threat model T-4. Not proposed.
8. **Upstream's rotation for laddering's moves.** It pays balances to the LSP's wallet (row 148). Not proposed: track G uses payments or a co-signed close.
9. **The designer's DW delta read as small, so a small final delta.** Our tree has no DW layer; nSequence 1 gives n blocks of relative delay, and every level needs a block under TRUC; taking a DW-only sum would copy upstream's 18 blocks. Kept the path-based delta (point 7), which already holds the n blocks.

**Round 1 (rev157a, rev157b), what it changed.** Both reviews were NACK with no High; every Medium is fixed:
10. **The penalty question was framed as a settled conflict** and its recommendation as "the owner's reading". Fixed: point 21 is UNCLEAR, Q2 is one owner question with five options and the plain statement that a late penalty loses money while a late exit only delays it; B6 builds one rung until the answer (B6b, B6c). The real conflict, `exit.md` 5.6's child ladder, is now point 21a and S2-D18.
11. **Row 193 was summarised as "the host pays".** Fixed: track F carries it in full; F2 adds the worst-case exit cost and its refusal; row 186's fee order and join check are in D3c and F2; point 17 and RQ5 say "up to R".
12. **The coinless cap was a temporary fallback.** It cannot be: a member with no coin cannot pay a claim above the anchor-only rate. Fixed: permanent (S2-D3, S2-D15), with R2-10c; point 24 is a GAP before E.
13. **No kill landed after a send.** Fixed: `--test-kill-after-send`, the send points and the late-restart cell in 4.2.
14. **Code was scheduled against `channel.md` before its further review round.** Fixed: A5g, with B1a, B2 and B3 behind it.
15. **Design-2 outcomes had no record values** (row 185). Fixed: A7, and R2-9 to R2-12 and SG-4 assert them.
16. **The chain port's watches were in the FAST lane.** Fixed: E1b, SAFE.
17. **R2-4 asked the payee to enforce the host's delta**, which it cannot see. Fixed: R2-4 is a host-side test of the host's own loss.

What remains open: Q2 (the owner's call on penalties, row 209), Q1 and Q7 (owner's calls), S2-D13 (a fact not verified here).

---

## 10. What this plan did not check

- Nothing was built or run for it. Every time and capital figure is an estimate [R], except the T1 funding amount quoted from `terms.md`.
- Topic 1242 post 2 was not re-read; its quotes come through `channel.md`.
- The contents of `DESIGN-2-BUILD.md` beyond its contents list (job design2's plan, not yet reviewed or merged); track A relies on its outcomes only.
- Whether upstream's `onion.c` would pass our review (C4a, S2-D6), and whether #508's current text matches `exit.md` 3.1 (job design2).
- Whether "Keys for one lobby only" is complete (S2-D13).
- The exact record types of A5d and message types of `--test-kill-after-send`, which fix the kill matrix's size (4.2's 108 cells is an estimate).
- F2's worst-case formula: its inputs are named, its sizes are left to A5f.
