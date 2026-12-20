# Slice 2: a payment, planned piece by piece

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Plan, draft 3, 2026-12-08.** Draft 1 had two independent reviews (rev157a, rev157b; ten Mediums, no High); draft 2 applied them. Round 2 of the same reviews found draft 2 out of step with `docs/design-2026-12/DESIGN-2-BUILD.md`, merged since (#158); draft 3 defers to it wherever the two overlap, carries register rows 171 to 228, and is not itself reviewed. Planning only: no code, no rule changed.

**How this plan relates to DESIGN-2-BUILD.md (#158).** That note owns design 2: its tree and payouts, the member's design-2 checks, R and the member's floor, **the worst-case exit cost (TM-3, with C_E and C_leave)**, **the `exit_ended` enumeration (JR-4)**, **the backup contents (JR-1: `payouts_held` and the leaf transaction)**, payouts on the tower (WT-1), CH-1 and CH-2, and **the tower's timing for Slice 2 (its 4.1 and row 222)**. This plan cites those by section and piece and does not restate them. Its pieces are cited as `d2:` plus their id (`d2:B1`, `d2:F1`, `d2:JR-4`); this plan's own pieces carry the prefix `SL2-` (`SL2-B1a`), so no id means two things. This plan's signet milestones are SN-1 to SN-4 (DESIGN-2-BUILD's SG-1 to SG-4 are signing-spec edits). This document changes no specification; where it finds a rule missing or in conflict, it proposes a decision in the tagged form and names the specification that must change. Lane of this document: FAST (docs, no rule changed). The lane of each piece is given with the piece.

**Slice 2, as `docs/SLICES.md` defines it.** "What you see: one member pays another through the host, and both balances change on the screen." It "Needs the channel engine on Lightning's standard taproot format and the payment engine (M2)." **Done when:** "payments in both directions succeed, a payment with too little time before its deadline is refused, and killing either program in the middle of a payment loses nothing after restart."

**The short answer.**
1. **Slice 2 is blocked on design 2.** No member may hold a balance in an INTERIM factory (owner decision 1; row 187: design 2 "before Slice 2"; `spec/channel.md` CN-19, CN-D9), and every factory the current import builds is INTERIM. Upstream #508 is still an open draft, last updated 2026-11-14. **Design 2 is planned in `docs/design-2026-12/DESIGN-2-BUILD.md` (merged, #158)**, which recommends building it on the current pin (D2B-1); track A of this plan is that note's critical path, by reference. Until design 2 lands, payments with a balance run only in the simulator; signet and regtest can run the channel at zero member balance.
2. **The channel is specified** (`spec/channel.md`, merged with #152). **The payment engine is not:** onion, invoice, the host's forwarding and its restart rules have no specification (`channel.md` CN-OP-10). Writing it is the first SAFE piece.
3. **One new CRITICAL finding:** our own sequencing puts the on-chain claim of a released payment in Slice 3 (`spec/exit.md` 7.6 P-1: "Slice 2 (acceptance), Slice 3 (on chain)"), while Slice 2 releases payment secrets. The designer says participants "***MUST*** drop the construction onchain" when an HTLC runs short of time (topic 1143 post 16). The plan moves the minimal on-chain responders into Slice 2 (decision S2-D3), and keeps `exit.md` P-1's cap for coinless members permanently: a member with no coin cannot pay a claim above the anchor-only rate.
4. **One owner question on the member's own transactions (Q2, rows 209 and 218).** Owner decision 3, restated on 2026-12-07 with row 193, says no multiple pre-signed fee rates; the tentative P1 (row 10) keeps pre-signed ladders for penalties (`exit.md` CH-5, CH-17); the designer proposes several rates on the client's commitment (1143/21). Whether decision 3 reaches penalties and the member's commitment is UNCLEAR, and it matters more than for exits: **a late penalty loses money, a late exit only delays it.** Until the owner answers, Slice 2 builds one rung per penalty and fails closed. Separately, `exit.md` 5.6's pre-signed CPFP child ladder for tree steps and payouts does contradict decision 3; Slice 2 does not build it (point 21a).
5. **Exit fees follow row 193 (owner, 2026-12-07):** "whoever has a real economic interest in getting the coins out pays to push them out through the P2A anchor"; the host pre-pays R, a lobby term, and above R the host bumps before E and the payee after. The member's floor on R and the worst-case exit cost, `max(C_E, C_leave)`, with the refusal, are DESIGN-2-BUILD's (TM-1 to TM-4; `d2:C3`, `d2:F1`, `d2:F2`); this plan adds only row 186's join check and the commitment's own cost (SL2-F3).
6. **The tower: Slice 2's milestone waits for it** (DESIGN-2-BUILD 4.1, rows 152 and 222). Code proceeds in parallel; until the tower or an off-device cloud copy acknowledges a member's `payouts_held`, leaf transaction and penalty data (`d2:JR-1`), that member's balance stays at or below `UNPROTECTED_MAX`. Watching does not end at E (D2B-13). Section 5; owner's call, row 204.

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

**On `main` at `68f9b13` (2026-12-08):**

| Item | State |
|---|---|
| `spec/channel.md` | Merged (#152), draft 1.2, reviewed twice; "Nothing should be built from it before a further review round" (its header) |
| `spec/watchtower.md`, `docs/design-2026-12/EXIT-FEES.md` | Merged (#145, #150) |
| `docs/design-2026-12/LADDERING-DESIGN.md` | Merged (#148), draft 2 |
| Channel engine, payment engine | No code. No file outside the import mentions HTLCs; the import carries upstream's `channel.h` header and `bolt11.c`, not its `channel.c` [C: `core/superscalar/IMPORT.md:60`] |
| Zero-balance gate | Open draft PR #153 |
| Design 2 | Upstream #508: open draft, last updated 2026-11-14 [S: `gh pr view 508`, 2026-12-07]. Our plan: `docs/design-2026-12/DESIGN-2-BUILD.md`, merged (#158); no code yet |
| Exit engine, tree half | Merged (P3, #104); P4 open (#135, #136); P5 steps 2 and 3 merged (#154, #155) |
| Watchtower | Specified; no code, no open PR |
| A locked wallet's watcher | Not built: "A locked Slice 1 wallet watches nothing" (`local-api.md` 4.7, line 559; review R11) |

**What must exist before any member balance exceeds zero** (owner decision 1; `docs/design-2026-12/ROADMAP.md` 2): design 2 built and checked by the member (DESIGN-2-BUILD's critical path, 4.1), the zero-balance gate on the held set (`d2:C4` on #153), the member's on-chain responders (SL2-D1 to SL2-D3), above the cap a counting copy acknowledging `d2:JR-1`'s contents and the penalty data (SL2-D2 off the device, or the tower), and a running watcher or registered tower, checked by the gate (row 178, "No funding without a watcher"). The pieces of section 3 are ordered so that everything that does not need a balance (the channel engine at zero balance, the payment engine in the simulator, the program wiring) proceeds now.

**B0-3 gate condition (2026-12-12, #234 fix round 1).** Spare rule 1, the minimum spare (`spec/terms.md` 4.2a), may be built, signed and exited at zero balance. A rule-1 factory holds no member balance until the M2 fix is built: #215's kickoff payout, adopted by the owner on 2026-12-12 (OD-1 (a)) and landed as spec (`spec/exit.md` 3.1, `spec/safety-rule.md` C8), not yet built. It pays a coinless member at least its capacity at E without a wallet coin. The zero-balance gate enforces this (`spec/safety-rule.md` 12, "The gate in code"). The owner chose among `terms.md` D-b03spec-1's options on 2026-12-13: OD-16 (b), no host reserve by default, with the member's opt-in `require_host_reserve` (2,337 sat at 10 sat/vB in T1-4), built with B0-3 and SL2-B5 (`terms.md` 4.2a "OD-16 decided"; `docs/design-2026-12/SPARE-LIQUIDITY.md`; `docs/SLICES.md` "The spare"). The opt-in is not a gate item: B0-3 still closes when rule 1 and #215 are built. Balance gate B0-3 closes only when both are built. **2026-12-17:** both halves are built: #215's kickoff payout (B0-1, #247) and spare rule 1 (B0-3's rule-1 pull request: the host proposes record 52 = 1 at R1(root), the member checks every amount on the signed bytes with both builders). The gate in code asks for the held kickoff payout in every design-2 factory, whatever its rule. Still owed for B0-3: `terms.md` 12 tests 26, 27, 30 and 31 as their own runs, the `tree_profile` builder version (test 32), and the opt-in reserve with the rule-1 exit-cost display (tests 33 to 39).

**B9-3 gate condition (2026-12-15, #259 fix round 1, rev259a M-1).** Until S1-9b (`docs/notes/signer-process.md`) the signer's tree hold (`docs/notes/d2-open.md` 7) takes the `round_id` its party signed from the node's journal (`gz_sg_hold_in_t.signed_round_id`, D-b93-1), not from a record of its own. A compromised node can then have another attempt of the same scope held while no channel of the scope is bound. No member balance exceeds zero until S1-9b has the signer record the `round_id` in `gz_sg_partial` and `signed_round_id` is removed from `gz_sg_hold_in_t` (MT-69 in `docs/MILESTONE-TEMPORARY.md`). This is a balance-gate item: the zero-balance gate stays closed until it is done. The signer also recomputes the proposal's own `round_id` from its build (fix round 2, rev259b M-1), and at S1-9b it keeps the recorded `round_id` durably on its own side (rev259b L-1).

**B9-3 host proposal condition (2026-12-15, #259 fix round 2, rev259b M-2).** The host signer signs any well-formed `round_propose` its node asks for (`gz_sg_sign_envelope`, kind 64), so on the host the tree hold's host-signature check (`docs/notes/d2-open.md` 7, TH-2) binds the hold only to what the host's own node had signed. No member balance exceeds zero until the host signer signs a `round_propose` only when its tree is the one it rebuilt from its own terms (`docs/notes/signer-process.md` 5.10, P-1, the host's steps; MT-70 in `docs/MILESTONE-TEMPORARY.md`). This is a balance-gate item.

**P-6 creation-checks condition (2026-12-17, `docs/notes/signer-process.md` fix round 1, revsgna M1).** Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Removing MT-69 and MT-70 does not by itself meet the two B9-3 conditions above: while the program holds the seed, a hacked program signs a tree itself and the signer's checks bind nothing. No signet member balance exceeds zero until S1-A's **A3** (A3a and A3b: the separate process, `program_release_build` asserting the client link, SP-1 green), **A4** (the signer's records across a restart) **and A5** (the HTLC rule, CH-14 and the sealed cap in the signer, which binds across restarts only with A4) have merged (`docs/notes/signer-process.md` 11.1; A5 added in fix round 2, revsgna R1-L1). The B9-3 host proposal condition above also still applies: since fix round 2 its A1b is not in S1-A, so the first balance waits for A1b as well unless the owner moves that item (`signer-process.md` D-signerspec-23). This is a balance-gate item. The roadmap's step P-6 (`docs/ROADMAP-1.0.md` on #294) should cite this item.

**Signet cap condition, pending the owner (2026-12-17, `docs/notes/signer-process.md` D-signerspec-10, revsgna M4).** Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. The question to the owner (fix round 2, revsgna R1-M1, revsgnb R1-M1): may signet members hold more than `UNPROTECTED_MAX` (i) when the balance gate closes, as approved (S1-A and A1b); (ii) once the signer's page (S1-11), A1b, S1-14, S1-10's rest and S1-15 have merged, about 24-33 builder-days after S1-A; or (iii) only at gate (a), all of S1, about 45.5-64.5 builder-days after S1-A? What each leaves open is listed in `signer-process.md` D-signerspec-10 and 1.5. Until the owner answers, every signet member stays at or below `UNPROTECTED_MAX`, fail closed, and the signer's sealed cap (S1-A's A5) enforces it. Test builds (roadmap step P-8) are not affected. This is a balance-gate item until the owner's answer replaces it.

---

## 1. Sources, and how each was read

**The designer, first-hand, 2026-12-07** (raw Markdown from Delving Bitcoin): topic 1143 posts 1, 16 and 26; topic 1242 post 1. Topic 1242 post 2 is quoted only through `spec/channel.md` (not re-read here).

**The designer, 1143/21** ("CLTV Locktime Extended"), raw Markdown fetched on 2026-12-07 for DESIGN-2-BUILD, its lines 20 and 27 read here, for its proposal of several fee rates on the client's commitment (Q2).

**Decisions:** the decisions register (every row, 1 to 228, and the second row numbered 194) and the owner-decisions file (to its 5:10 pm ET entry of 2026-12-07), both local. Draft 1 had read rows 1 to 170, draft 2 rows 171 to 209; draft 3 adds rows 210 to 228 (section 6).

**DESIGN-2-BUILD.md** as merged (#158, `68f9b13`): sections 3.3 to 3.5, 4.1 and 5 in full, the rest for cross-references.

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
| 3 | 1242/1: "the LSP and client now have to implement local multipath" (once a client has several channels) | One member per leaf, no sales in the first milestone, so one channel per member per factory (`channel.md` D22; rows 116, 124). With laddering pulled forward (row 137), a member holds channels in two factories of one host during a move | GAP: no multipath rule for two factories (decision S2-D8) |
| 4 | 1143/16: "forwarded HTLCs from the LSP to client may need to be split at that hop" | As 3 | Same GAP |
| 5 | 1143/16: "any hosted HTLCs would need to be put in the same single new channel" (cut-through) | No cut-through in the first milestone; the funding output never moves (`exit.md` CH-22) | DEVIATION, deliberate (row 124, owner decision 9) |
| 6 | Upstream: the LSP forwards with `lsp_validate_cltv_for_forward` and a crash-checkpoint harness [C: upstream `src/lsp_channels.c:1301-1316`, `src/crash_inject.c:51`] | No payment engine specified (`channel.md` CN-OP-10) | GAP (piece SL2-A5a) |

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
| 16 | BOLT 2: "MUST fail (and not forward) an HTLC whose fulfillment deadline is already past" [S: bolts `02-peer-protocol.md:2720`] | The rule binds the fulfilling and forwarding node: the payee's L8 "fail back" and the host's H18 and `host_stop_credit` checks (SL2-C3). `local-api.md` 17 `too_close_to_end` is the sender's own check, separate | MATCH |

### 2.3 Fees

| # | Source position | Ours | Class |
|---|---|---|---|
| 17 | 1242/1: "the burden of unilateral close is placed on LSPs"; 1143/26: the LSP "***must*** initiate the unilateral exit itself, *and* pay" | Row 193 (owner, 2026-12-07): "whoever has a real economic interest in getting the coins out pays to push them out through the P2A anchor". The host pre-pays every pre-signed channel transaction at R and funds its anchors (`channel.md` 6.1; row 144); above R the host bumps before E and the payee from its own payout from E. A member leaving alone pays its own claims (`exit.md` 5.1, P-1 step 4) | MATCH up to R and before E; above R by row 193's principle, which the owner chose deliberately (DEVIATION, deliberate, row 193) |
| 18 | 1242/1: "With 0-fee commitment transactions, *which* participant pretends to be the initiator" | `commit_feerate` ≥ R, from the host's side (`channel.md` CN-15, CN-D5) | DEVIATION, deliberate (CN-D5) |
| 19 | Row 193: "the host's commitments also at >= R" | CN-15a: the member refuses a host commitment whose own rate is below R | MATCH |
| 20 | Row 193: R is a lobby term, default 0.1 sat/vB; "a member's join conditions may require a higher floor" (owner, 5:10 pm ET) | Term 32 `tree_feerate` exists (`terms.md` 3, row 32); no member condition sets a floor on it | GAP; planned by DESIGN-2-BUILD (TM-2, `d2:C3`, `d2:F1`) |
| 20a | Row 193: "show each member its worst-case exit cost before joining, and let it refuse" | No preview, no member condition | GAP; planned by DESIGN-2-BUILD: `max(C_E, C_leave)` (TM-3, TM-4; `d2:F1`, `d2:F2`). The commitment's own cost is left to `channel.md` there; SL2-F3 adds it |
| 20b | Row 186: a per-wallet fee order, one coin per concurrent child; refuse a join the wallet cannot fund | `exit.md` 5.1: the member pays to leave alone, no reserve (owner decision 6); no order, no join check | GAP (pieces SL2-D3c, SL2-F3) |
| 21 | Owner decision 3 (2026-12-03, restated 2026-12-07 with row 193): "No multiple pre-signed fee rates". **The designer, 1143/21, for the client side:** "use multiple versions with various feerates" (line 27); HTLC transactions take "the same feerate as the commitment transactions" (line 20) | Penalties are ladders of member-signed rungs at rising rates, locked by BIP 68 (`exit.md` CH-5, CH-17; `channel.md` 10.3), kept by the tentative P1 (row 10; `exit.md` lines 23, 469). Decision 3's text is about tree transactions; row 193 is about exit fees, where a pin is "delay, never loss". A penalty is different: **a late penalty loses money** once the host's `to_local` delay ends | **UNCLEAR**: does decision 3 reach member-side transactions (penalties; the member's own commitment, row 218 / D2B-9)? One owner question, Q2 (rows 209 and 218) |
| 21a | Owner decision 3 and row 193 | `exit.md` 5.6: a pre-signed ladder of CPFP children at 2 to 200 sat/vB for tree steps; "Under design 2 the payouts get the same ladder". EXIT-FEES D1 and D2 rejected both ladders | **CONFLICT** with an owner decision. Slice 2 does not build 5.6; spec edit owed (SL2-A5e: withdraw 5.6) |

### 2.4 Safety of the balance and of old states

| # | Source position | Ours | Class |
|---|---|---|---|
| 22 | 1242/1 "Inversion of Timeout Default For Hosted Poon-Dryja Channels": an `nLockTime`d transaction sends the channel to the client | Design 2's channel payout at E (`exit.md` 3.1); a balance only in a design-2 factory (CN-17 to CN-19) | MATCH |
| 23 | 1242/1: old backups "may cause the client to reuse `R`, which can leak a private key" | Random, memory-only nonces; completion on receipt (`channel.md` CN-7 to CN-9) | MATCH |
| 24 | 1242/1: a client without coins cannot act "if the LSP refuses service (e.g. always fails HTLCs of the client)"; the inversion covers it | Design 2's payout at E pays the member without any coin. Before E, leaving alone (P4, SL2-D3) is member-paid (`exit.md` 5.1); a coinless member can use only the anchor-only children, and its released payments are capped (`UNPROTECTED_MAX`, P-1) | MATCH at E; **GAP before E** for coinless members, bounded by the cap (S2-D3, S2-D15) |
| 25 | superscalar.win `#deep-dives/security-model`: "Client comes online once/month" is safe | The watch interval: something holding the penalty file runs every W − B − A − M blocks, 121 on signet (`exit.md` 4.3) | CONFLICT (rows 106, 156), **open until the tower lands** (track H, section 5); alternative: a longer `to_self_delay` W lengthens the interval |
| 26 | The designer's posts read here never mention a watchtower (row 156) | A key-less tower, before Slice 2 (owner 2026-12-06 and 2026-12-07; row 152) | DEVIATION, deliberate: our addition (rows 151, 152, 155, 156) |
| 27 | superscalar.win `#deep-dives/lsp-misbehavior`: a persistent "poisoned" marker for the LSP after detected forgery | Row 114: keep "close", add the marker | GAP until coded (piece SL2-B6d) |
| 28 | Pseudo-Spilman chain steps (1242/1: "each new state must strictly depend on old state") | Not in the first milestone (D22); the path audit marks all 14 pseudo-Spilman paths N, PS-4 CRITICAL | GAP for 1.0's receiving-room phase, not Slice 2 |

### 2.5 Surviving a restart mid-payment

| # | Source position | Ours | Class |
|---|---|---|---|
| 29 | BOLT 2: "a single persistent write to disk for each `commitment_signed` sent or received" [S: bolts `02-peer-protocol.md:3597-3598`]; "MUST retransmit `revoke_and_ack` and `commitment_signed` in the same relative order" [S: `:3509`] | `channel.md` 9.4 (S1 to S5, save before send) and 12.1 | MATCH |
| 30 | LDK: monitors "must be updated and the update persisted" before use [S: rust-lightning `lightning/src/chain/mod.rs:376-377`]; CLN: "Tell master to save this next commit to database, then wait." [S: `channeld/channeld.c:1346`] | Same: S1 to S3 before the message they guard | MATCH |
| 31 | lnd's circuit map, "persistent storage of circuit routing information" [S: `htlcswitch/circuit_map.go:169-170`]; Eclair's PendingCommandsDb, "persistence to handle all corner cases where we disconnect or restart" [S: `db/PendingCommandsDb.scala:31`] | The host's link from an incoming payment to its outgoing one, and the preimage it learns, have no journal record | GAP (pieces SL2-A5a, SL2-C3) |
| 32 | lnd: preimages committed "just before accepting the new remote commitment" [S: `htlcswitch/link.go:4464-4465`] | The payee's S4 release record (`channel.md` 9.4); nothing for the host's learned preimage | Same GAP |

**Counts over the 35 points (32 numbered, plus 20a, 20b and 21a):** MATCH 15, DEVIATION 4, GAP 11 (9 distinct: 3 and 4 are one, 31 and 32 are one), CONFLICT 3, UNCLEAR 1, CRITICAL 1. Point 17 is MATCH below R with a deliberate DEVIATION above it, and point 24 MATCH at E with a GAP before it; each is counted once, under its first class, in section 7.4.

---

## 3. The pieces, in order

Each piece is one pull request, aimed at about half a day, test first (the failing test is the first commit). Draft 1's larger pieces (SL2-B4a, SL2-B6, SL2-C3, SL2-C4, SL2-D3) are split below; a piece that still overruns is split again when it is started, never merged half-tested. Times are estimates [R]. **Lane:** SAFE for anything that can lose money or keys (the build server's lane rules); FAST otherwise. **Spec:** the sections it implements. Every new `--test-*` option is in the test build only and added to `TEST_STRINGS` (`tests/program/release_build.py`).

### Track A: prerequisites (nothing credits a balance before design 2 and the gate)

**Design 2 is DESIGN-2-BUILD's, not this plan's.** Its section 4.1 gives the pieces, lanes, tests and the critical path to Slice 2's first credited payment: `d2:S1` → `d2:S2` → `d2:B1` → `d2:B2` → `d2:B3` → `d2:B4` → `d2:C1` → `d2:C2` → `d2:C4` → `d2:G1` → `d2:G2` → `d2:J1`, with `d2:S3`, `d2:S4`, `d2:B5`, `d2:B6`, `d2:C3`, `d2:F1` in parallel and `d2:W1` to `d2:W3`, `d2:T1`, `d2:T2` and `d2:TW1` before Slice 2's signet milestone. Decision D2B-1 (row 211) recommends building on the current pin, which settles this plan's S2-D2 option (c). This plan adds nothing to those pieces. Draft 2's SL2-A1 to SL2-A3 are withdrawn in their favour.

**The cross-dependencies, both ways** (rev157b R2-L4):
- design 2 needs this plan: `d2:G2` (no ack before commitment 0 is stored) needs SL2-B9 and the commitment builders (SL2-B1a, SL2-B4a2); `d2:W3` (the locked watcher runs the payouts) needs SL2-D1; `d2:H2` needs the channel engine's H19;
- this plan needs design 2: every balance above zero needs `d2:C4`; SL2-D3a needs `d2:W1`; SL2-A7 needs `d2:J1`; SL2-D2 and SL2-B7 carry `d2:JR-1`'s contents.

**SL2-A4. The zero-balance gate** (open #153; on the held set as `d2:C4`). SAFE. *Depends on:* nothing (refuses everything until `d2:C2` exists). *Spec:* `safety-rule.md` 12, `channel.md` 14 (rows 17, 102, 108, 154; D2B-15, row 223: the gate stays as the design-2 re-check). **Row 178** ("No funding without a watcher", CRITICAL): the gate also refuses new credit unless a watcher runs (SL2-D1) or a tower is registered (track H). It acts only at crediting; a balance already held is protected while the device is off only by the tower (section 5). *Test:* SIM-CH-13, SIM-CH-14, SIM-CH-22 (with `d2:C4`), plus: with SL2-D1 stopped and no tower, an incoming payment to a design-2 channel is refused and the balance stays 0 on every commitment signed.

**SL2-A7. The outcomes Slice 2 adds to the records** (row 185). SAFE (journal and exit records). `d2:JR-4` defines the `exit_ended.ended_how` enumeration (values 1 to 10, including `forced_by_host`, `paid_at_end_date`, `host_commitment_after_end`, `penalty_taken`) and `d2:J1` codes it; this piece does not redefine it. It adds only what JR-4 lacks: an `ended_how` value for **a payment claimed on chain** (the next free number after JR-4's, assigned in `d2:S4`'s numbering), and the `spend_seen` classes for a payment claim (HTLC-success, the direct claim on the host's commitment) and a second-stage penalty. *Depends on:* `d2:J1`, SL2-A5d. *Test:* each new outcome recorded from a confirmed transaction in the simulator, none as `unexplained_spend`; journal replay rebuilds the same values; JR-4's values unchanged.

**SL2-A5. Specification passes** (docs only, each half a day; rule-changing, so SAFE lane for review). They edit `spec/` while it is frozen as the proto specs: row 227 (D2B-19) is the owner's call; until it is answered, they follow D2B-19's recommendation (edit `spec/`, which governs the code, and carry each edit into the new set):
- **SL2-A5a `spec/payment.md` (new; `channel.md` CN-OP-10).** Invoices (BOLT 11 through the imported `bolt11.c`), the route (the host as the single hop, by a route hint naming the host's alias for the payee's channel), the onion (decision S2-D6), the payee's final-hop checks (amount, `payment_secret`, L8), the host's forwarding checks (H18, `host_stop_credit`, the incoming-side delta of S2-D9), the sender's `too_close_to_end`, BOLT 4 failure codes, the host's forwarding record and learned-preimage record (points 31, 32; the preimage journaled on receipt of `update_fulfill_htlc`, S2-D4), the host's restore rule (row 183; DESIGN-2-BUILD's SR-10, new H22, specifies it as a host rule, and this pass refers to it), who publishes a requested cooperative close (row 184: the host, as for a forced exit), the payment states of `local-api.md` 17, and the restart rules for all three roles (section 4.2's matrix is its test list).
- **SL2-A5b `messages.md`** (CN-OP-1: message numbers and TLVs for the channel messages, `update_refused`, `close_request`), and the invitation and approval messages of invitation-only lobbies, with a signed answer to the joiner (row 173).
- **SL2-A5c `docs/notes/keys.md`** (CN-OP-2: the member's channel key branches, CH-18's family, the anchor key, the per-commitment seed).
- **SL2-A5d `journal.md`**: channel records (S1 to S5), payment records (payer, payee, host forwarding, host learned preimage), their anchored-batch marks (`journal.md` 4 step 4), and SL2-A7's additions to `d2:JR-4` and `spend_seen` (row 185).
- **SL2-A5e `exit.md`**: CH-23 amendment (CN-OP-3); P-1 retagged (decision S2-D3 moves its on-chain claims into Slice 2; the coinless cap stays); SL2-D3's fee source (anchor-only children, then wallet coins in row 186's order); **5.6's pre-signed child ladder withdrawn** (point 21a); the record values of SL2-A7. (DESIGN-2-BUILD's EX-1 to EX-9 are its own `d2:S1` to `d2:S4`; this pass does not touch them.)
- **SL2-A5f `terms.md`**: row 186's join check (SL2-F3) and the commitment's own cost in `C_leave` (left to `channel.md` by TM-3); the floor on R, `max_exit_cost` and `max(C_E, C_leave)` are `d2:S3`'s (TM-1 to TM-4, EX-4), not this pass's; payment limits as host terms checked against the member's conditions (row 171: smallest and largest payment, most in flight); and whether Slice 2 needs a new terms vector at all (decision S2-D10).
- **SL2-A5g `channel.md`, the further review round its header asks for** ("Nothing should be built from it before a further review round"). Two reviews, SAFE. It also carries row 193 into the channel spec (the host's commitments at least R is CN-15a already), the commitment's own cost for TM-3, DESIGN-2-BUILD's CH-1 and CH-2 (CH-2 pending the owner's answer to D2B-21, DESIGN-2-BUILD's question 6, which has no register row yet), and Q2's answer when it comes.

**SL2-A6. Prerequisites named by earlier decisions.** BUG-10 fixed, now rated Medium (row 163); the independent review of the restore rules (row 165, "before Slice 2"); "Keys for one lobby only, before Slice 2" (`docs/SLICES.md`; status not verified here, decision S2-D13). SAFE.

### Track B: the channel engine, simulator first (M2)

All SAFE. Each brings its simulator tests (`channel.md` 19) and vectors (`channel.md` 18), with every rule's test also run with the rule switched off to show the loss.

| Piece | What | Depends on | Spec | Test |
|---|---|---|---|---|
| SL2-B1a | Commitment builders: 4.1 to 4.6 (values, `topup`, trimming, order, anchors, nSequence 1 on the host's) | SL2-A5c, SL2-A5g | `channel.md` 4 | V-CH-1, V-CH-4, V-CH-6, V-CH-9; SIM-CH-24 |
| SL2-B1b | HTLC transactions and their anchors, `SIGHASH_ALL` (5) | SL2-B1a | 5 | V-CH-5, V-CH-13; SIM-CH-19 |
| SL2-B2 | Keys and secrets in `signer/`: basepoints, the member's shachain, the host's random secrets and their check (3.1 to 3.3) | SL2-A5c, SL2-A5g | 3.1 to 3.3, CH-18, CH-OP-3 | V-CH-2, V-CH-3 |
| SL2-B3 | Nonces and completion on receipt in `signer/` (CN-7 to CN-10); **CH-1** (D2B-18, row 226): the member derives the channel outpoint from its held tree and signs no spend of any other outpoint under the MuSig2(host, member) key, which the leaf kickoff's output shares | SL2-B2, SL2-A5g, `d2:B2` | 3.4; DESIGN-2-BUILD 3.5 CH-1 | SIM-CH-7; V-CH-10 transcript; the signer boundary check; a `commitment_signed` or signing request spending the leaf kickoff's output (or any outpoint other than the derived one) is refused and no partial signature is produced; with the check removed, the test shows the leaf spent |
| SL2-B4a1 | Update protocol, first half: `update_add_htlc` and `commitment_signed`, with S1 and S2 saved before sending (9.1 to 9.3) | SL2-B1, SL2-B3, SL2-A5d | 9 | SIM-CH-1; SIM-CH-4 (S1, S2) |
| SL2-B4a2 | Update protocol, second half: `revoke_and_ack` in BOLT 2's order, S3 saved before sending (9.4) | SL2-B4a1 | 9 | SIM-CH-4 (S3), SIM-CH-25 |
| SL2-B4b | Fulfil, fail, `update_fee` (host only, CN-15), `update_refused` and rollback (7.4) | SL2-B4a2 | 6.2, 7.4, 9 | SIM-CH-10, SIM-CH-20 |
| SL2-B4c | Reconnection and retransmission; one side behind (12.1, 12.2) | SL2-B4a2 | 12.1, 12.2 | SIM-CH-16; SIM-CH-7 (c) |
| SL2-B5 | The limits L1 to L10, including L8 (the deadline), CN-15a (rate ≥ R) and P-1's coinless cap within CH-25's one budget; **CH-2 as decided** (owner OD-16 (b), 2026-12-13; `terms.md` 4.2a "The opt-in host reserve"): `host_reserve` 0 by default; with the member's opt-in `require_host_reserve`, `host_reserve` = C_leaf(`planning_feerate` at `join`), declared in `join` record 10 (the host refuses one above ⌊`channel_sat` / 2⌋ with reason 20, before signing, and accepts any value within it), repeated in `accept_channel` record 34; no update leaves the member's balance plus pending incoming above `channel_sat` − `host_reserve` (L2a, already in the engine with 0 meaning none) | SL2-B4a2, SL2-A4 | 7; DESIGN-2-BUILD 3.5 CH-2 | SIM-CH-8, SIM-CH-9, SIM-CH-15, SIM-CH-18, SIM-CH-21, SIM-CH-22; under CH-2, with `host_reserve` 2,337 an update bringing the balance to 97,664 refused and to 97,663 accepted, and with the default 0 to 100,001 refused and 100,000 accepted (`terms.md` tests 34 to 36) |
| SL2-B6a | Revocation: secrets received and checked, the penalty record (CH-19), the guard's `revoked_high` | SL2-B4a2, SL2-B2 | 10, CH-19 | V-CH-7 (record part) |
| SL2-B6b | The penalty transactions with **one rung each**, at `htlc_protect_rate` (Q2's fail-closed default) | SL2-B6a | 10, CH-5 rung 0 | SIM-CH-5 (with SL2-D1): every output of a revoked commitment swept, amounts asserted |
| SL2-B6c | **Built 2026-12-17 on the owner's answer to Q2 for penalties** (the pensize study's option 7, `channel.md` 10.3a): 4 rungs at 10, 20, 50, 200 sat/vB on targets 0 and 2, one on target 1, CH-17's locks, no fee above half the output, 4 pending payments each way, `state_blob_size` 9,216 bytes. Owed apart: the tower blobs (SL2-B7), the wake (D-presign-9 (b)), a tower closing a finished session | SL2-B6b, Q2 | 10, 10.3a, CH-5, CH-17 | `tests/channel/test_channel_ladder.c`: sizes, ladders, the chain race at 5, 15, 40, 150 and 250 sat/vB; no rung mined before its lock |
| SL2-B6d | The poisoned-host marker (row 114) | SL2-B6a | `exit.md` 6.1 | The marker set on a detected breach, kept across restart, shown |
| SL2-B7 | The penalty-file entry, state blobs and backup blobs (11), shared by the folder copy and the tower. **The backup contents are `d2:JR-1`'s** (`payouts_held` and the member's leaf transaction) plus the penalty data; this piece adds the channel's part and does not define them again | SL2-B6b, `d2:J1` | 11; `watchtower.md` 2; DESIGN-2-BUILD JR-1 | V-CH-8, V-CH-11; the blob decoded holds the payouts, the leaf transaction and every penalty entry |
| SL2-B8 | Restore (12.3, CN-9): `close_request` only (the host publishes and pays the requested close, row 184), merge of copies | SL2-B6a, SL2-B7 | 12.3; `exit.md` 6.7 | SIM-CH-11, SIM-CH-12, SIM-CH-23 |
| SL2-B9 | Opening inside the creation round (8): commitment 0 stored before the member acks and before the host releases the creation tier. **On design 2's critical path:** `d2:G2` and DESIGN-2-BUILD's SG-3 wait for it | SL2-B4a2 | 8; `safety-rule.md` 4.3; DESIGN-2-BUILD SG-3 | SIM-CH-21; S5 save before the first partial; no ack while commitment 0 is unstored (with `d2:G2`) |

### Track C: the payment engine

All SAFE (a forwarding bug moves money).

| Piece | What | Depends on | Spec | Test |
|---|---|---|---|---|
| SL2-C1 | Payee: invoice with `min_final_cltv_expiry_delta` ≥ `(n + 1)·A + (B − 1) + M`; preimage generated and journaled before the invoice is returned; final-hop checks; release record (S4) before `update_fulfill_htlc` | SL2-A5a, SL2-B4b | `payment.md`; `channel.md` L8, L9, S4 | Three-node simulator: an invoice paid once; paid twice (second failed); paid short, late or with a wrong secret (each failed back, balances unchanged) |
| SL2-C2 | Payer: the payment record, idempotent by `request_id`, journaled before `update_add_htlc`; `too_close_to_end`; the routing-fee limit | SL2-A5a, SL2-B4b | `payment.md`; `local-api.md` 17 | A repeated `request_id` sends once; a crash before and after the add |
| SL2-C3a | Host forwarding, outgoing: the onion read, the forwarding record (in channel and id → out channel and id) journaled before the outgoing add; H18 and the incoming-side delta (S2-D9); `host_stop_credit`; the payment limits of the terms (row 171) | SL2-A5a, SL2-B4b, SL2-C4b | `payment.md`; `exit.md` H6, H18 | No outgoing add without its forwarding record; R2-4's host-side loss in the simulator |
| SL2-C3b | Host forwarding, back: the learned preimage journaled **on receipt of `update_fulfill_htlc`, before the host's next `revoke_and_ack` or `commitment_signed`** on that channel (S2-D4); upstream fulfil; fail propagation | SL2-C3a | `payment.md` | The three-node kill matrix (4.2) in the simulator; the host never removes a downstream payment without the secret on record |
| SL2-C3c | The host's restore guard (row 183): after a restore the host publishes nothing of its own and forces no one until its guard proves its records current | SL2-C3b, SL2-B8 | `payment.md`; host side of `exit.md` 6.7 | R2-13 |
| SL2-C4a | The onion: review of upstream's onion code against BOLT 4 (read only, S2-D6) | SL2-A5a | BOLT 4 | A written review with every difference |
| SL2-C4b | The onion: the pinned import and its glue | SL2-C4a | BOLT 4 | BOLT 4 test vectors |
| SL2-C5 | Payment states and replay at start (`pending`, `done`, `failed`, `stuck`, `back_by`) | SL2-C1, SL2-C2, SL2-C3b | `local-api.md` 17 | Every state reached and rebuilt from the journal alone |

### Track D: what protects a balance on chain (pulled forward from Slice 3, decision S2-D3)

All SAFE.

| Piece | What | Depends on | Spec | Test |
|---|---|---|---|---|
| SL2-D1 | The watcher runs while locked: holds the penalty file and the watch bundle, broadcasts the penalties (`watching.state = watcher_locked`). **It keeps watching after E**, until the channel output is spent: a revoked host commitment stays valid until then (D2B-13, row 222). `d2:W3` runs the payouts from it | SL2-B6b, SL2-B7 | `exit.md` 4.4, 6.6; `local-api.md` 4.7; `storage-encryption.md` 8.7 | SIM-CH-5; regtest R2-9, R2-16 |
| SL2-D2 | The folder copy, a counting copy (`watchtower.md` 7.2): **the same contents as the tower's backup blob** (SL2-B7: `d2:JR-1`'s payouts and leaf transaction, and the penalty-file and record entries), written and synced to a folder the person chose; its acknowledgement is what L5 and L9 and DESIGN-2-BUILD 4.1's cap wait for. A folder on the device's own disk is shown as such and does not lift the cap (it does not survive the device). The copy is kept until the channel output is spent, past E | SL2-B7 | `exit.md` CH-19, CH-20; `watchtower.md` 5, 7.2; DESIGN-2-BUILD JR-1, 4.1 | L9 waits for the sync; a copy missing the payouts or the leaf transaction does not count (the balance stays at the cap); a folder that fails stops receiving above the cap; restore merges it (SIM-CH-12) and holds the payouts and leaf transaction (as DESIGN-2-BUILD's RD2-13) |
| SL2-D3a | The channel half of leaving alone, own commitment: the latest commitment and its anchor-only child after P4's path, on a design-2 path (P4 re-checked after the re-import) | SL2-B1b, `d2:C2`, `d2:W1`, SL2-A7, P4 (#135, #136) | `exit.md` 6.1, 6.3; `channel.md` 13.1 | SIM-CH-2; R2-10 (part) |
| SL2-D3b | Payment claims: HTLC-success through the 2-of-2 HTLC transaction; the direct claim on the host's commitment; the `payment_on_chain` trigger at `go_on_chain_by(h)` | SL2-D3a | `exit.md` P-1 | SIM-CH-3; R2-10, R2-10c |
| SL2-D3c | **Fee source** (S2-D15): anchor-only children first (`exit.md` 5.2), then wallet coins in row 186's order (penalty, then payment claim, then payout, then exit step), one coin per concurrent child; a member with no coin keeps P-1's cap | SL2-D3b | `exit.md` 5.1, P-1; row 186 | Two concurrent claims with one coin: the penalty is funded first; amounts asserted |

### Track E: the program, the API and the screens

| Piece | What | Lane | Depends on | Test |
|---|---|---|---|---|
| SL2-E1a | Composite node: a channel engine per live seat and hosted leaf; channel messages over the transport | FAST (wiring) | SL2-B4a2 | `tests/program/composite.py` gains channel cases |
| SL2-E1b | The chain port's watches on channel outputs (commitments, HTLC transactions, the funding output): what triggers penalties (S5), second-stage penalties and payment claims | **SAFE** (a missed watch misses a breach) | SL2-E1a, SL2-B6a | A revoked commitment seen by the chain port reaches the watch engine and its penalty is broadcast; with the watch removed, the test fails |
| SL2-E2 | Local API 17 (payments, invoices), channel balances on `GET /payments`, attention codes (`gate_failed`, `restored_channel_at_risk`, "not protected on chain") | FAST | SL2-C5, SL2-E1a | API tests for every error code of 17 |
| SL2-E3 | Screens: pay (decode, review, confirm with the passphrase), receive (invoice, "needs the app open"), balance, payment list with states, the protection strip (counting copy, watcher); the join screen's exit cost is `d2:F2`'s (FAST), with SL2-F3's commitment cost added when it exists | FAST | SL2-E2, `d2:F2` | The walkthrough of section 4.4 |
| SL2-E4 | Test switches (test build only): `--test-final-cltv-short N` (payer), `--test-host-accept-short-delta N` (host accepts an incoming payment N blocks short of its own delta, S2-D9), `--test-host-no-remove` (host keeps a fulfilled payment), `--test-host-publish-revoked N` (host), `--test-payee-hold` (payee withholds the secret), `--test-payer-claim-timeout` (payer refuses the host's fulfil and claims by timeout at its expiry), **`--test-kill-after-send M`** (exit at once after sending the M-th channel message of the given type, before any later storage write). The record kill points use the existing `--test-crash-after-record T` and `--test-kill-at K` [C: `program/options.c:164`, `:174`] | FAST | SL2-E1a | Each switch shown to act; the release build refuses each (`TEST_STRINGS`) |
| SL2-E5 | Harness: `tests/program/slice2.py` (multi-process, regtest); an off-chain ledger check (every channel's outputs sum to its funding output, every payment's three balance changes agree) beside P1's on-chain `tools/chain-ledger.py` | FAST | SL2-E1a | The ledger check fails on one altered satoshi |

### Track F: exit fees (row 193, owner 2026-12-07, carried in full)

Row 193, as the owner decided it (5:10 pm ET): "whoever has a real economic interest in getting the coins out pays to push them out through the P2A anchor". **R is a lobby term** (EXIT-FEES option I), enforceable because it is in the signed bytes and every member checks it before signing; **default 0.1 sat/vB**, and **a member's join conditions may require a floor**. Above R, the P2A anchor lets anyone who wants the coins out pay: **the host before E, the payee from its own payout output from E**; a pin under TRUC is bounded (about r × (V + 1,000 vB) per step) and is delay, never loss of the balance. **No multiple pre-signed rates** (owner decision 3 stands; the coordinator's ladder suggestion of C226 is withdrawn). **Each member is shown its worst-case exit cost before joining and may refuse** a lobby where that cost exceeds its limit. **The host's commitments also pay at least R** (CN-15a). This plan therefore never says "the host pays" without "up to R".

**The pieces are DESIGN-2-BUILD's** (3.3, 4.1; D2B-8, row 217): the floor on R and `max_exit_cost` as member conditions (TM-2; `d2:C3`, `d2:F1`, SAFE); the worst-case cost **`max(C_E, C_leave)`** at the member's planning rate r, where C_E is the cost at E if the host is gone (the leaf transaction and the channel payout above R) and C_leave the cost of leaving alone before E (TM-3, EX-4); its display on the join screen (`d2:F2`, FAST); the refusal (TM-4). In T1-4 at R = 0.1 and r = 10 sat/vB, C_E = 5,100 sat and C_leave = 10,626 sat without the commitment (DESIGN-2-BUILD 3.3). This plan uses that one definition. Draft 2's SL2-F1 and SL2-F2 are withdrawn in favour of `d2:F1` and `d2:F2`.

**SL2-F3. What Slice 2 adds: the commitment's cost, and row 186's join check.** SAFE (it refuses or accepts a lobby). (i) The commitment's own cost, which TM-3 leaves to `channel.md`: the member's commitment and its claims above the anchor-only rate, added to `C_leave` once SL2-A5g fixes it. (ii) Row 186: refuse a new join when the wallet cannot fund the worst-case concurrent claims of all its factories in row 186's order. *Depends on:* `d2:F1`, SL2-A5f, SL2-A5g. *Test:* `max(C_E, C_leave)` with the commitment added, asserted to the satoshi for T1-4 at r = 10 (5,100 and 10,626 sat plus the commitment's figure); a `max_exit_cost` equal to it accepted, one sat below refused with its reason; a second join refused when the wallet's coins cover the first factory's claims only.

### Track G: laddering (tentative row 137), in parallel, not on Slice 2's critical path

Laddering moves a balance; it needs payments to exist. Only the same-host path of `LADDERING.md` is pulled forward: SL2-G1, the host's successor lobby; SL2-G2, the member's roll-forward as a payment from its old channel to its new one through the same host (a Slice 2 payment, SL2-C1 to SL2-C3), or a co-signed close into the new funding (purpose 5, `LADDERING-DESIGN.md`). Never upstream's rotation (row 148, row 168). Every piece SAFE. Started only after the owner's final answer on row 137 and after SL2-C3b; its own plan is `LADDERING-DESIGN.md`. Its paths are rated N* until `exit.md` and `safety-rule.md` carry X1 to X12 (row 188), and no move is built before then. Host-sent wake-ups are pulled forward with it (row 179). A member in two factories at once falls under row 186's join check (SL2-F3).

### Track H: the tower

Its own plan, per `spec/watchtower.md`, packaged as a non-root unit with a per-network configuration (row 176). For Slice 2 it holds SL2-B7's blobs, including `d2:JR-1`'s payouts and leaf transaction (`d2:TW1`), and, if the owner answers DESIGN-2-BUILD question 3 (b), publishes the payouts at E (WT-1, D2B-12, row 221). Timing: section 5 and DESIGN-2-BUILD 4.1: Slice 2's milestone waits for it.

### 3.1 Order and parallelism

1. **Now:** SL2-A5 (specs, SL2-A5g first), SL2-A6, SL2-C4a, SL2-E1a, SL2-E4, SL2-E5.
2. **After SL2-A5g, at zero balance:** SL2-B1 to SL2-B4, **SL2-B9** (on design 2's critical path: `d2:G2` waits for it), SL2-C4b. The channel runs on signet at zero member balance in INTERIM factories (CN-19).
3. **In parallel:** DESIGN-2-BUILD's critical path (4.1), SL2-A4 (#153 and `d2:C4`, with row 178's watcher check), SL2-A7 after `d2:J1`.
4. **Then:** SL2-B5, SL2-B6a, SL2-B6b, SL2-B6d, SL2-B7, SL2-B8, SL2-C1 to SL2-C3, SL2-C5, **SL2-D1** (before `d2:W3`), SL2-D2, SL2-D3, SL2-E1b, SL2-F3, SL2-E2, SL2-E3. **SL2-B6c only after the owner answers Q2.**
5. **Regtest with balances** once `d2:G2` and `d2:J1` land (design-2 trees credited); balances above `UNPROTECTED_MAX` only once the tower or an off-device copy acknowledges (section 5). The signet milestone (4.4) after the tower and `d2:W1` to `d2:W3`, `d2:T1`, `d2:T2`.
6. **G** after SL2-C3b and the owner's answer on row 137; **H** in parallel, before the milestone (section 5).

---

## 4. Regtest scenarios and the signet milestone set

Every scenario runs as separate `gazpacho-test` processes (host + members), on regtest with two nodes as two operators (the Slice 1.5 harness, `docs/SLICE-1.5-PLAN.md` 1.2), on design-2 trees (`d2:B4`, `d2:C2`), with T1 terms at their `channel_sat` of 100,000 (S2-D10). Each asserts outcomes: balances to the satoshi, the payment's state, txids where anything reaches the chain, and the off-chain and on-chain ledgers (SL2-E5, P1).

### 4.1 Payments and deadlines

| # | Scenario | Pass when |
|---|---|---|
| R2-1 | m1 pays m2 5,000 sat through the host, then m2 pays m1 3,000 | Each step: payer −(amount + host fee), payee +amount, host +fee, on every party's screen and API; the folder copy acknowledged before each release above the cap |
| R2-2 | 20 payments alternating both ways, with 12 in flight at once | All `done`; balances as the sum; the 13th in flight refused (7.5) |
| R2-3 | A payment whose final expiry is one block short of L8 (`--test-final-cltv-short 1`) | m2 fails it back (L8); every balance unchanged; failure code `incorrect_or_unknown_payment_details`; at exactly L8 it succeeds |
| R2-4 | **Host-side, the host's own money.** The host accepts an incoming payment `M_host + 1` blocks short of its own delta (S2-D9) (`--test-host-accept-short-delta N`, N = M_host + 1). The payee holds the payment and goes on chain at `go_on_chain_by(h)` (its own rule, D3b), revealing the secret by HTLC-success. The payer is scripted (`--test-payer-claim-timeout`): it refuses the host's fulfil and claims its HTLC by timeout at its expiry `h_in` | The host learns the secret too late to claim from the payer before `h_in`: the host is out the amount, the payer and the payee are whole, all asserted to the satoshi from the confirmed transactions. Per PR the arithmetic boundary is asserted in the simulator with each step delayed to its allowance (one block short of the delta: still loses; at the delta: the host wins); on regtest nightly. Without the switch the host refuses the payment. The payee's acceptance depends only on L8 (R2-3); no member check is involved |
| R2-5 | m1 pays m2 after `host_stop_credit(m2)` | The host refuses at once (no add toward m2); m1's API shows `too_close_to_end`; nothing moved |
| R2-6 | A payment above `UNPROTECTED_MAX` with the folder copy failing, and, separately, with a copy that acknowledged the penalty data but not `d2:JR-1`'s payouts and leaf transaction | In both, m2 does not release; the payment fails back at L8's date; balances unchanged (at or below the cap); the strip shows the copy down or incomplete. Once all three are acknowledged, the same payment succeeds |
| R2-7 | A payment toward a member of an INTERIM factory (a factory built before design 2) | Refused (L1); m2's balance 0 on every commitment signed |
| R2-8 | The host stopped while a payment is pending | Pending, then `failed` or `done` after the host returns; nothing lost |
| R2-13 | The host restored from a backup older than its last payment (row 183) | The restored host publishes no commitment of its own and forces no member out until its guard proves its records current; members' balances unchanged; the host's attention code shown |
| R2-14 | A member's watcher stopped and no tower registered (row 178) | An incoming payment is refused (SL2-A4); the member's balance stays 0 on every commitment signed |
| R2-15 | A member whose `max(C_E, C_leave)` (TM-3, with SL2-F3's commitment cost) is one sat above its `max_exit_cost` is invited, T1-4 at r = 10 sat/vB | The join is refused with its reason, before any signature; at the limit it joins; the figures shown are DESIGN-2-BUILD 3.3's (C_E 5,100 sat, C_leave 10,626 sat plus the commitment) |
| R2-16 | The host publishes a revoked commitment **after E**, the member's wallet locked, its watcher on (as DESIGN-2-BUILD's RD2-8, here with a payment output) | The locked watcher's penalty confirms; m2 receives the channel output less the penalty fee, amounts and txid asserted; recorded `penalty_taken` (`d2:JR-4`) |

### 4.2 Killing a program at every step

For each payment direction, each of payer, host and payee is killed (SIGKILL) at two kinds of point:
- **after a record:** at every journal batch of the payment, by record type with `--test-crash-after-record T` for each channel record (S1 to S5) and each payment record (SL2-A5d), and nightly by `--test-kill-at K` for every K up to the payment's last storage write. Save before send means these kills land before the guarded message goes out;
- **after a send:** with `--test-kill-after-send M` (SL2-E4), just after the program sent `commitment_signed`, `revoke_and_ack`, `update_fulfill_htlc` or `update_fail_htlc` and before any later write. The peer has the message; the killed side must retransmit in BOLT 2's order (`02-peer-protocol.md:3509`) and must not sign the same commitment with fresh nonces (CN-7 to CN-9).

The killed program is restarted; the others keep running. One case per cell; two kills in one payment as a second pass.

| Killed | Points | Pass when |
|---|---|---|
| Payer | after: payment record; its S1, S2, S3 on the payer–host channel; the fulfil's removal round. After send: each `commitment_signed` and `revoke_and_ack` | The payment ends `done` or `failed`, never both, and is never sent twice for one `request_id`; balances as R2-1 or unchanged |
| Host | after: every S1 to S3 on both channels; the forwarding record; the learned preimage; each fail and fulfil. After send: each of the four messages on each channel. **After receiving the payee's `update_fulfill_htlc`, before the host's next `revoke_and_ack` or `commitment_signed`** (S2-D4) | No incoming payment is fulfilled upstream without the secret journaled first; no downstream payment is removed without it; no outgoing add exists without its forwarding record; after restart every pending payment resolves; the off-chain ledger balances on both channels |
| Payee | after: S1 to S3; the release record S4. After send: `update_fulfill_htlc`, each `commitment_signed` and `revoke_and_ack` | Never a fulfil without S4 on record; after restart the payee still holds every credited payment; no member secret nonce appears twice in the transcript (SIM-CH-7) |
| Payee, late | killed with a released secret and the host not removing it (`--test-host-no-remove`), restarted **after `go_on_chain_by(h)` has passed** | At once on restart the payee goes on chain (SL2-D3) and receives balance + payment; amounts and txids asserted; the record ends with SL2-A7's outcome |

Each cell also checks: no channel failed (except the late cell), no commitment broadcast, no tower or folder entry missing for a revoked state. Count: about 3 parties × (12 record points + 6 send points) × 2 directions ≈ 108 cells per pass [R], each a minute on regtest; per PR the simulator runs them, regtest runs them nightly (S2-D11).

### 4.3 What reaches the chain

| # | Scenario | Pass when |
|---|---|---|
| R2-9 | The host publishes a revoked commitment with two payments (`--test-host-publish-revoked N`) while the member's wallet is locked | The locked watcher (SL2-D1) broadcasts the penalties; the member receives every output at `payout_script` less the penalty fees; txids and amounts asserted; recorded `penalty_taken` (`d2:JR-4`) |
| R2-10 | m2, with a wallet coin, released a secret; the host never removes the payment (`--test-host-no-remove`) | At `go_on_chain_by(h)` m2 leaves alone (P4 path, then its commitment, then HTLC-success) and receives balance + payment at its scripts, its fees paid from its coin in row 186's order; asserted from the confirmed transactions; recorded as a payment claimed on chain (SL2-A7's value) |
| R2-10c | As R2-10, **m2 with no wallet coin** | A payment that would put m2's coinless claims above `UNPROTECTED_MAX` is refused before release (SL2-B5); one at or below the cap is claimed with anchor-only children at 0.1 sat/vB; amounts asserted |
| R2-11 | The host forces m2 out with a payment pending (H6) | SIM-CH-3's outcome on chain: `to_remote` equals the balance at m2's receive-chain script; recorded `forced_by_host` (`d2:JR-4`) |
| R2-12 | Nobody acts; E passes with a payment in flight | The design-2 payout pays m2 the whole channel output less P(r) (`exit.md` P-1 step 6); recorded `ended_how = paid_at_end_date`, never `unexplained_spend` (SL2-A7) |

R2-9 to R2-12 are the Slice 3 tests brought forward by S2-D3; each asserts the recorded `ended_how` (`d2:JR-4`, plus SL2-A7's payment claim) and `spend_seen` classes (row 185).

### 4.4 The signet milestone set

At the end of Slice 2, on design-2 trees, through the interface (walkthrough) and through the API (automated), twice:
- **SN-1:** host + 3, T1 at `channel_sat` 100,000; R2-1 both ways; each member's join screen shows `max(C_E, C_leave)` (`d2:F2`; DESIGN-2-BUILD 3.3's figures for the shape used, plus SL2-F3's commitment cost); each member's balance stays at the cap until the tower acknowledges its blob.
- **SN-2:** R2-3 and R2-5 (a refusal for too little time, on the screen).
- **SN-3:** R2-1 with the payer, then the host, then the payee killed once each mid-payment (one record point and one after-send point each), restarted; balances checked; above the cap only after the tower acknowledged `d2:JR-1`'s contents and the penalty data, and the cap shown holding before that.
- **SN-4:** one factory left to its end date with balances, payouts asserted and recorded `paid_at_end_date` (it doubles as the funds recovery).

Capital and cost [R]: T1 at host + 3 locks about 0.8 million sat per factory (`terms.md` 4.2: 802,811 at 4 members and 100,000-sat channels, without the payout reserve); fees at 0.1 sat/vB are the funding and the payouts, a few hundred sat. Moved only within the owner's standing approval, logged in `FUNDS.md`, and every coin recovered by the payouts at E or by host recovery.

---

## 5. The watchtower question

**The positions.** The owner, 2026-12-06: the key-less tower is part of the product; 2026-12-07: "yes ship the watchtower before slice 2" (row 152; row 176 packages it "before Slice 2" too). **DESIGN-2-BUILD 4.1** (merged, #158): every balance is capped at `UNPROTECTED_MAX` until the tower or the cloud copy acknowledges the member's `payouts_held`, leaf transaction and penalty data (row 151), and "Slice 2's milestone waits for" the tower (row 152). **Row 222** (D2B-13, CRITICAL): the watch interval does not end at E, so the tower comes before balances above the cap. The suggestion that the tower may move after Slice 2 came to this job through the coordinator's brief; the owner-decisions file records only "before Slice 2". Row 204 records the timing as the owner's call. This plan now agrees with DESIGN-2-BUILD 4.1 and row 222; draft 2's option (b), which let the milestone proceed without the tower in some cases, is withdrawn.

**Two different needs, which draft 2 ran together** (rev157b R2-M1):
1. **A counting copy, for a restore.** Above `UNPROTECTED_MAX` a member releases no secret until a copy the host does not control has acknowledged (CH-20 option C, row 151; `channel.md` L5, L9). For design 2 that copy must hold `d2:JR-1`'s payouts and leaf transaction as well as the penalty data: without them a member whose device is lost before E while the host is gone cannot spend its channel or spare output. The tower, or a folder or cloud copy off the device (SL2-D2), can be that copy; a folder on the device's own disk cannot.
2. **Watching, while the device is off.** A revoked host commitment must be answered within the watch interval, W − B − A − M = 121 blocks (about 20 hours) on signet (`exit.md` 4.3), **before and after E**, until the channel output is spent (D2B-13). The member's locked watcher (SL2-D1) does it while the device runs. While the device is off, only a tower does. A copy in a folder watches nothing.

Row 178's gate (SL2-A4) acts at crediting: it refuses new credit while neither a watcher runs nor a tower is registered. It does not protect a balance already held once the device is switched off; draft 2's sentence saying "no balance is ever held with neither" was wrong and is removed. That exposure, a member off for more than 121 blocks while its host is hostile, is what the tower closes. Until a copy acknowledges, the member's balance is at most `UNPROTECTED_MAX`, which bounds it; above the cap only the tower closes it. Hence the milestone waits for the tower.

**The cap binds hard** (S2-D10): `UNPROTECTED_MAX` is 1% of the channel (1,000 sat at T1's 100,000), so without an acknowledged copy almost every test payment above 1,000 sat waits.

**Decision S2-D1** (row 204, owner's call). `[OPTIONS] When the tower ships — owner 2026-12-07: before Slice 2 (rows 152, 176); DESIGN-2-BUILD 4.1 and row 222: Slice 2's milestone waits for it, no balance above the cap before a tower or cloud copy acknowledges; later suggestion, through the coordinator's brief: after Slice 2 — options: (a) the tower before any Slice 2 code; (b) the tower built in parallel with Slice 2's code; regtest at or below the cap, and above it only once a tower or an off-device copy has acknowledged d2:JR-1's contents and the penalty data; the signet milestone waits for the tower; (c) after Slice 2 entirely — recommendation (b): it is DESIGN-2-BUILD 4.1 and row 222 restated; it keeps the owner's "before Slice 2" for everything that relies on the tower (the milestone, any balance held while the device may be off), while Slice 2's code, which does not need the tower to be written or tested at or below the cap, does not wait; (c) leaves an offline member's balance unwatched after E and contradicts rows 152 and 222 — revisit if the tower slips past the rest of Slice 2 (then the milestone waits, nothing else changes), or if any outside user is to run Slice 2 (then the tower first). CONFLICT 25 (monthly liveness) stays open until the tower lands. Code now: SL2-D1, SL2-D2 and L5/L9 in Slice 2; the tower, as a non-root unit (row 176) with d2:TW1, on its own track, before the milestone.`

---

## 6. Traceability

| # | Requirement | Designer | Specification | Decision rows |
|---|---|---|---|---|
| RQ1 | Payments both ways through the host | 1143/1 (HTLCs on hosted channels) | `channel.md` 9.3; `payment.md` (SL2-A5a) | 1, 10, 144 |
| RQ2 | Refuse a payment with too little time | 1242/1 (`final_cltv_delta`); 1143/16 (delta plus margin); 1143/1 | `exit.md` 4.4, CH-9, H18; `channel.md` L8; `local-api.md` 17 `too_close_to_end` | 1, 2c, 10 (P8), 116 |
| RQ3 | Go on chain before a released payment expires | 1143/16 ("MUST drop the construction onchain"); BOLT 2 ("MUST fail the channel", `02-peer-protocol.md:2721-2724`) | `exit.md` 4.4 `go_on_chain_by`, 6.1, P-1 | 15, 185, 206; S2-D3 |
| RQ4 | A kill mid-payment loses nothing | 1242/1 (old backups and nonce reuse) | `channel.md` 9.4, 12, CN-7 to CN-9; `payment.md`; `journal.md` | 29, 151, 165, 183, 207 |
| RQ5 | Exit fees: the host pre-pays R; above R whoever wants the coins out pays through P2A (the host before E, the payee from E) | 1242/1; 1143/26 | `channel.md` 6, CN-15a; EXIT-FEES; `terms.md` (SL2-A5f) | 193, 144, 3, 186 |
| RQ5a | Each member sees its worst-case exit cost, `max(C_E, C_leave)`, before joining and may refuse | — (row 193) | DESIGN-2-BUILD TM-3, TM-4, EX-4 (`d2:S3`, `d2:F1`, `d2:F2`); the commitment's cost and row 186 (SL2-A5f, SL2-A5g, SL2-F3) | 193, 186, 217 |
| RQ6 | The balance is paid at E if nothing else happens | 1143/26; 1242/1 (hosted Poon-Dryja inversion) | `exit.md` 3.1, P-1 step 6 | 1, 2a, 16, 110 |
| RQ7 | Old states punished | 1242/1 (old-state poisoning, for DW only; Poon-Dryja revocation for channels) | `channel.md` 10; `exit.md` CH-5, CH-17, CH-19 | 9, 10, 18, 27, 129, 133, 161, 209 (Q2) |
| RQ8 | An independent copy of the penalty data, the payouts and the leaf transaction; watching past E | Not in the designer's posts (row 156) | `watchtower.md`; BACKUPS; DESIGN-2-BUILD JR-1, WT-1, 4.1 | 106, 107, 151, 152, 155, 156, 158, 159, 176, 204, 221, 222 |
| RQ9 | No balance outside design 2, nor without a watcher | 1143/26 and 1242/1 recommend the inversion; binding: owner decision 1 | `safety-rule.md` 12; `channel.md` 14 | 1, 17, 102, 108, 154, 178, 187, 205 |
| RQ10 | One pre-signed rate per transaction | — | `exit.md` 5.5; 5.6 withdrawn (SL2-A5e) | 3, 193 (penalties: UNCLEAR, Q2) |
| RQ11 | nSequence 1 on the host's commitment | — | `channel.md` 4.1; `safety-rule.md` C8 | 3, 18, 28 |
| RQ12 | Commitment rate at least R; the member's floor on R | — | `channel.md` CN-15a; `terms.md` (SL2-A5f) | 193 |
| RQ13 | Local multipath | 1242/1; 1143/16 | none (D22); S2-D8 | 124, 125, 137 |
| RQ14 | Release a secret only when irrevocably committed and copied | BOLT 2 | `channel.md` L9, CH-12 | 151 |
| RQ15 | Laddering pulled forward | 1143/1; 1242/1 | `LADDERING-DESIGN.md` | 137, 141, 148, 149, 150, 168, 179, 188 |
| RQ16 | Payouts to the member's own receive-chain script | — | `exit.md` 3.4; `channel.md` CH-16 | 4, 22, 43 |
| RQ17 | Invitation-only lobbies while seats are free | — | `safety-rule.md` 14; `messages.md` (SL2-A5b) | 7, 160, 173 |
| RQ17a | Payment limits a member can bound before signing | — | `terms.md` (SL2-A5f) | 171 |
| RQ17b | Design-2 outcomes recorded, never `unexplained_spend` | — | DESIGN-2-BUILD JR-4 (`d2:J1`); SL2-A7's additions | 185 |
| RQ17d | The member signs no spend of an outpoint other than its derived channel outpoint | — | DESIGN-2-BUILD CH-1 (SL2-B3) | 226 |
| RQ17e | A host reserve in the member's channel: 0 by default, the member's opt-in at C_leaf (owner OD-16 (b), 2026-12-13) | 1242/1 (the clients "impose a minimum reserve on the LSP") | `terms.md` 4.2a; DESIGN-2-BUILD CH-2 (SL2-B5) | OD-16 (b); D2B-21 answered |
| RQ17c | A restored host forces no one until its records are proved current | — | `payment.md`, host side (SL2-A5a, SL2-C3c) | 183 |
| RQ18 | Factory size within the tested maximum | — | C8 | 19, 111, 117 |
| RQ19 | A poisoned-host marker after a host fault | — (superscalar.win) | `exit.md` 6.1 | 114 |

**Every register row this plan depends on, and how it is honoured.**
- **Design 2 and the gate:** 1 (design 2 before any balance: DESIGN-2-BUILD's critical path and SL2-A4 gate every balance), 2a, 2b, 2d, 16, 30, 37, 40, 109, 110, 119, 120 (design 2's bytes and the member's checks: DESIGN-2-BUILD, `d2:B1` to `d2:C2`), 2c (`host_stop_credit` in SL2-C3a), 17, 102, 108, 154 (gate, SL2-A4).
- **Channel and penalties:** 9 (C12 exception for the revocation basepoint: SL2-B2), 10 (option C, and the tentative P1 that keeps penalty ladders: SL2-B1b, SL2-B6b, SL2-B6c; P1 is Q2's option (a)), 18 and 28 (nSequence 1: SL2-B1a), 24 and 27 (no obscured number: SL2-B1a), 129 (shachain for the member: SL2-B2), 133 (no P2A on penalties: SL2-B6b), 161 (fixed second-stage txids: SL2-B1b), 209 (Q2, owner's call: SL2-B6c blocked).
- **Fees:** 3 (owner decision 3, restated with 193: one rate per transaction; 5.6 withdrawn; penalties Q2), 112 and 122 (P2A on tree transactions, always on), 144 and 193 (carried in full in track F: R a lobby term, the host pre-pays R, above R whoever wants the coins out pays through P2A, the member's floor and the worst-case exit cost `max(C_E, C_leave)`: `d2:F1`, `d2:F2`, plus SL2-F3, the host's commitments at least R: SL2-B5), 186 (fee order and join check: SL2-D3c, SL2-F3), the second row 194 (shared payouts' fees from the members' surplus against row 144: a design-2 question, open for the owner's review; Slice 2 adds no shared payout of its own).
- **Copies and tower:** 8 (resolved by 151), 106, 107, 151, 152, 155, 156, 158, 159 (section 5; SL2-D1, SL2-D2, SL2-B7, SL2-B8), 135 (two towers, liveness: track H), 176 (non-root unit: track H), 178 (no balance without a watcher: SL2-A4), 204 (S2-D1, owner's call).
- **Payments and safety:** 15 (claim dates kept: SL2-D3), 114 (marker: SL2-B6d), 138 (exit must fit: L8 and `go_on_chain_by`), 163 (BUG-10: SL2-A6), 165 (restore review: SL2-A6), 171 (payment limits in the terms: SL2-A5f, SL2-C3a), 183 (host restore guard: SL2-A5a, SL2-C3c, R2-13), 184 (the host publishes and pays a requested close: SL2-A5a, SL2-B8), 185 (design-2 outcomes recorded: SL2-A7), 206, 207, 208 (S2-D3, S2-D4, S2-D5).
- **Design 2:** 187 (design 2 before Slice 2: S2-D2), 205 (build or import it ourselves rather than wait: S2-D2 (c)), and rows 211 to 228, which are DESIGN-2-BUILD's decisions D2B-1 to D2B-20: this plan defers to them and carries those that touch Slice 2's pieces: 211 (build: track A), 217 (floor and cost: track F), 218 (client commitments at several rates: Q2), 221 (payouts on the tower: track H), 222 (watching past E, the tower before balances above the cap: section 5, SL2-D1, SL2-D2, R2-16), 223 (the gate stays: SL2-A4), 224 (the host's restore rule: SL2-C3c builds it earlier than D2B-16's "Code: later"; harmless, members never rely on it), 226 (CH-1: SL2-B3), 227 (editing `spec/`: SL2-A5), 228 (shared payouts' fee at E: as row 194, not Slice 2's). Rows 212 to 216, 219, 220 and 225 concern design 2's own bytes and paths and touch no Slice 2 piece.
- **Scope and laddering:** 4 and 25 (no key handover), 177 (never Soup's key turnover: nothing in Slice 2 hands over a key), 7 and 160 (free seats; invitation only), 173 (invitation and approval messages: SL2-A5b), 111, 117, 19 (size), 116, 124, 125, 126, 127, 128, 132 (advanceless, one member per leaf: no leaf change in Slice 2), 136 (JIT, async: not in Slice 2), 137, 141, 148, 149, 150, 168, 179, 188 (laddering: track G).
- **Restore and indexes:** 22, 36, 38, 43 (receive-chain allocator: the CH-16 key K and `payout_script` come from it).
- **Not touched by Slice 2:** rows 5, 6 (process), 11 to 13, 20, 21, 23, 26, 29, 31 to 35, 39, 41, 42, 44 to 55 (Slice 1 lobby and watch-budget mechanics, unchanged), 56 to 101 and 103 to 105 (P5, INTERIM host recovery; only 87's byte-derived profile is shared with SL2-A4, and 90's channel-output height must be re-derived once design 2 supplies a channel script), 113, 115, 118, 121, 123, 130, 131, 134, 139, 140, 142, 143, 145 to 147, 153, 157, 162, 164, 166, 167, 169, 170; 172, 174, 175 (lobby rate limits, invitation expiry, host ladder preview: lobby and laddering work, not Slice 2's payments); 180 (creation cap); 181, 182 (pseudo-Spilman, 1.0's receiving-room phase, point 28); 189 to 192 (spec layout and model tooling); the first row 194, 195 (P5); 196 to 200 (P9); 201 to 203 (P5 signer); 210 (P5 sweep script).

---

## 7. Design decisions, tagged

Form: `[TAG] title — designer/docs position (route, quote) — our position (spec/code) — options — recommendation and reasoning — revisit — code: now / later (which slice) / never`.

### 7.1 Critical, and the owner's calls on penalties and ladders

- **S2-D2** (row 205). `[CRITICAL] Slice 2 waits for design 2 — binding: owner decision 1 ("before any member holds a balance") and row 187 ("before Slice 2"); the designer recommends the inversion (1143/26; 1242/1: "we should use … in actual implementations") but does not forbid balances under the LSP-favoured timeout — channel.md CN-D9, CN-19: no balance in an INTERIM factory; upstream #508 open, unchanged since 2026-11-14 — options: (a) wait for upstream #508, then import it and add the member's checks; (b) relax the gate on signet; (c) build or fork design 2 ourselves, with two reviews, keeping an upstream PR open (decision 5 prefers upstream; row 205's coordinator note: "build or import it ourselves rather than wait on upstream") — (c), now being planned by job design2 (DESIGN-2-BUILD.md, its section 2 weighs import against build); (a) leaves Slice 2 on a stale upstream draft; (b) breaks owner decision 1 — DESIGN-2-BUILD's D2B-1 (row 211) now plans (c) in full: build on the current pin with end height 0 and our own payout builder, #508's payout file as a test oracle — revisit if #508 is reviewed and merged upstream before our build lands (then import it and compare by X10 to X14) — code: now (DESIGN-2-BUILD's critical path and SL2-A4).`
- **S2-D3** (row 206). `[CRITICAL] On-chain claims of released payments move into Slice 2 — 1143/16: when an HTLC runs short, "participants ***MUST*** drop the construction onchain"; BOLT 2: past the fulfilment deadline, "MUST fail the channel" — exit.md 7.6 P-1 tags on-chain claims "Slice 3", while channel.md L9 releases secrets in Slice 2; without SL2-D3, a host that keeps a fulfilled payment and closes on its commitment after h takes it back by the timeout path — options: (a) SL2-D1 to SL2-D3 in Slice 2, with P-1's coinless cap kept permanently; (b) keep Slice 3, and until then cap all released-but-unremoved value at UNPROTECTED_MAX per channel; (c) accept the risk on signet — (a): it is what the designer requires and what makes "loses nothing" true when a host misbehaves; the cap stays for coinless members whatever SL2-D3 does, because a member with no coin can confirm its claim only through the anchor-only child (exit.md 5.1, P-1, CH-25); (c) contradicts the trust principle (owner, 2026-12-07) — revisit never; amend exit.md P-1's tag (SL2-A5e) — code: now (SL2-D1 to SL2-D3; the cap in SL2-B5).`
- **S2-D4** (row 207). `[CRITICAL] The host's forwarding record and learned preimage are journaled before they are acted on — lnd's circuit map, "persistent storage of circuit routing information"; lnd: preimages committed "just before accepting the new remote commitment"; Eclair's PendingCommandsDb — channel.md 9.4 covers one channel only — options: (a) a forwarding record before the outgoing add, and the learned preimage on receipt of update_fulfill_htlc, before the host's next revoke_and_ack or commitment_signed on that channel (after it the payee will not resend the fulfil), both anchored batches; (b) rebuild links from both channels' states at start — (a): (b) cannot tell a payment the host never forwarded from one whose outgoing add was lost, and a host that forgets a learned preimage loses the payment; the member side is already covered by S4; this is the host's money only — revisit if the journal's write cost per payment matters — code: now (SL2-A5a, SL2-A5d, SL2-C3a, SL2-C3b).`
- **S2-D5** (row 208). `[CRITICAL] The locked watcher is part of Slice 2 — local-api.md 4.7: "A locked Slice 1 wallet watches nothing"; ROADMAP 2.4: "That must change before Slice 2"; row 178: "No funding without a watcher" — options: (a) build SL2-D1 in Slice 2, and SL2-A4 refuses a balance while neither SL2-D1 runs nor a tower is registered; (b) refuse every balance while locked — (a): (b) would make every payment wait for the person, and a revoked state can appear at any time — revisit never before mainnet — code: now (SL2-D1, SL2-A4).`

- **S2-D17** (rows 209 and 218, owner's call; question Q2). `[UNCLEAR] Member-side transactions and owner decision 3 — designer, 1143/21: for the client side commitment, "use multiple versions with various feerates" (line 27), its HTLC transactions at "the same feerate as the commitment transactions" (line 20); owner decision 3 (2026-12-03): "No multiple presigned fee rates", restated on 2026-12-07 with row 193, which withdrew the coordinator's locktime-staggered ladder (C226) for exit fees because there a pin is "delay, never loss"; the tentative P1 (row 10; exit.md lines 23, 469) keeps pre-signed penalty ladders; row 218 (D2B-9) records the designer's several-rate client commitment as a CONFLICT with decision 3, "revisit with row 209" — ours: exit.md CH-5, CH-17, channel.md 10.3 (penalty ladders); channel.md one rate on the member's commitment — the difference that matters for penalties: a late exit only delays the coins, but a late penalty loses them, because once the host's to_local delay ends the host takes its revoked output — options: Q2 (a) to (e), each with its effect on both the penalties and the member's commitment — recommendation (a), penalties only, as the owner's decision, not as our reading; the member's commitment keeps one rate (D2B-9's recommendation) unless the owner chooses the wider scope — until answered, SL2-B6b builds one rung per penalty and SL2-B6c waits, and the member's commitment has one rate (fail closed: one rate is inside decision 3 under any reading) — revisit at the owner's answer — code: SL2-B6b now; SL2-B6c and any member-commitment variants on the answer (SL2-A5g carries it into channel.md).`
- **S2-D18.** `[CONFLICT] exit.md 5.6's pre-signed child ladder — owner decision 3 and row 193: no multiple pre-signed rates; EXIT-FEES D1 and D2 rejected ladders on tree transactions and payouts — exit.md 5.6 still specifies CPFP children at 2 to 200 sat/vB for tree steps, and "Under design 2 the payouts get the same ladder" — options: (a) withdraw 5.6; (b) keep it off by default — (a): it contradicts an owner decision, and row 193's P2A bump covers the same need — revisit never unless the owner reopens decision 3 — code: never; spec edit in SL2-A5e.`

### 7.2 Options and unclear points

- **S2-D6.** `[OPTIONS] The onion — designer: payments are ordinary Lightning ("a plugin (CLN, Eclair), client-provided trait structure (LDK)", 1242/1) — ours: no onion code; upstream has onion.c and onion_last_hop.c [C: upstream src/], not imported — options: (a) BOLT 4 onion from the first payment, importing upstream's onion code pinned and reviewed like the tree builder; (b) write our own BOLT 4 onion; (c) a Gazpacho "next member" field, onion later — (a): the payee's privacy toward the host is the same as Lightning's, the later "wider network" slice needs BOLT 4 anyway, and BOLT 4 has vectors; (c) would be thrown away, against SLICES rule 4 — revisit if the import's onion code fails review, then (b) — code: now (SL2-C4).`
- **S2-D7.** `[OPTIONS] The host's fee on a member-to-member payment — designer: routing fees are one of the LSP's earnings (1143/1); ux-decisions: a per-payment fee (row 149) — ours: local-api 17 shows host_fee_sat — options: zero in Slice 2; the host's terms' fee — the terms' fee, shown before confirming, default 0 on signet: it exercises the field without deciding row 149 — revisit with row 149 — code: now (SL2-C2, SL2-C3).`
- **S2-D8.** `[UNCLEAR] Multipath across two factories of one host — 1242/1: "the LSP and client now have to implement local multipath" — ours: one channel per member per factory (D22); laddering (row 137) gives a member two at once — options: (a) no multipath in Slice 2: can_send and can_receive are per channel, and a payment larger than one channel is refused with above_receivable; (b) local multipath at the host — (a) for Slice 2, (b) with laddering's SL2-G2 if moves need it — revisit at SL2-G2 — code: later (track G, if at all).`
- **S2-D9.** `[UNCLEAR] The host's incoming-side delta — BOLT 4: "cltv_expiry - cltv_expiry_delta >= outgoing_cltv_value" — exit.md H18 names only the delta toward the payee — options: (a) two conditions, a sum: incoming expiry − outgoing expiry ≥ (n_A + 1)·A + (B − 1) + M_host, the payer's path; and incoming expiry ≥ tip + H18 + that delta; (b) H18 only — (a): after the payee releases, the host must be able to claim from a silent payer on chain before the payer's expiry; this is the host's money only, so a member's safety never rests on it (exit.md 9, "its safety MUST NOT depend on them"), and R2-4 tests it on the host's side — revisit never — code: now (SL2-C3a), spec in SL2-A5a.`
- **S2-D10.** `[UNCLEAR] Terms for Slice 2 — channel.md: UNPROTECTED_MAX is 1% of the channel; htlc_min is about 346 sat and htlc_safe about 3,000 sat at 0.1 sat/vB (4.6) — T1's channel_sat is 100,000 (terms.md, T1); the Slice 1.5 signet runs override it to 10,000 (SLICE-1.5-PLAN 1.5), where the cap is 100 sat: every payment between 101 and 2,999 sat breaks L6, and no payment above 100 is received without a counting copy — options: (a) T1 without the override (cap 1,000), test payments of 5,000 (protected) and 500 (inside the budget); (b) a new vector T2 if SL2-A5f's new terms (row 171's payment limits, the floor on R) need one; (c) keep the 10,000 override — (a), with (b) only if row 171's limits change T1's bytes; the capital is about 0.8 million sat per factory, inside the standing approval — revisit with the owner's ladder rates (CN-OP-7, Q2), which move htlc_min and htlc_safe — code: none (terms and tests).`
- **S2-D11.** `[OPTIONS] Kill points — BOLT 2 asks one write per commitment_signed and retransmission in order; our journal has numbered batches, saved before each send — options: (a) kill by record type with --test-crash-after-record and after each send with --test-kill-after-send, per PR in the simulator; every storage write with --test-kill-at, nightly on regtest; (b) every write per PR — (a): the after-record kills land before the guarded send, so only the after-send kills reach the retransmission case; per-PR time stays in minutes as the build server's rules require; the nightly farm covers the rest — revisit if a nightly kill finds a bug a record-type kill missed — code: one new switch (SL2-E4).`
- **S2-D12.** `[OPTIONS] Laddering in Slice 2 — designer: laddering is core (1143/1, 1242/1); tentative owner yes to pulling it forward (row 137) — options: (a) on the critical path; (b) in parallel after SL2-C3, same-host path only — (b): moving a balance needs payments, and the owner's answer is tentative — revisit on the owner's final answer — code: later (track G).`
- **S2-D13.** `[UNCLEAR] "Keys for one lobby only, before Slice 2" — docs/SLICES.md, key exposure step 1 — K1 (#95, #98, merged) derives the factory key per seat; whether the whole step is done was not verified here — options: verify and close, or add a piece — verify in SL2-A6 before SL2-C1 — revisit at SL2-A6 — code: unknown until verified.`
- **S2-D14.** `[UNCLEAR, closed in draft 2] Row 193 and rows 171 to 192 — draft 1 read a register copy ending at row 170 and summarised row 193 from the brief, wrongly as "the host pays through P2A" — the register now runs to row 209 — closed: row 193 is carried in full in track F ("whoever has a real economic interest in getting the coins out pays", R a lobby term, default 0.1 sat/vB, a member's floor, the worst-case exit cost before joining, no multiple pre-signed rates, the host's commitments at least R), and rows 171 to 209 are placed in section 6 — revisit if the register changes again — code: `d2:F1`, `d2:F2`, SL2-F3, SL2-B5.`
- **S2-D15.** `[UNCLEAR] Who pays SL2-D3's on-chain claims — designer: "the burden of unilateral close is placed on LSPs" (1242/1), yet a client with no coins cannot force the LSP (1242/1); row 193: above R whoever wants the coins out pays — exit.md 5.1: the member pays to leave alone, with no reserve (owner decision 6) — options: (a) anchor-only children first, then wallet coins in row 186's order (penalty, payment claim, payout, exit step), one coin per concurrent child, with P-1's cap kept permanently for coinless members; (b) a host-funded claim — (a), fail closed by the cap: (b) asks the party being claimed against to fund the claim, and contradicts row 193's principle — revisit if row 186 or owner decision 6 changes — code: now (SL2-D3c, SL2-F2, SL2-B5).`
- **S2-D16.** `[DEVIATION] Point 9 narrowed to released incoming payments — 1143/16: "participants ***MUST*** drop the construction onchain" for any pending HTLC short of time — ours (exit.md P-1): the member goes on chain only for an incoming payment whose secret it released; an outgoing payment has no deadline for the member (P-1 step 5) — kept: an unresolved outgoing payment can cost the member only money it already agreed to pay, and going on chain for it would spend fees to protect the host's side; the host's own deadlines are its rules (H6, H18) — revisit if a case is found where an outgoing payment's timeout loses the member more than the amount it sent — code: as specified.`

### 7.3 Deviations recorded (none new in code; each already decided)

- `[DEVIATION] Non-zero commitment fee — 1242/1 "0-fee commitment transactions" — channel.md CN-D5 — kept (owner to confirm) — code: as specified.`
- `[DEVIATION] No factory TLV, no push_msat, no extender split — 1242/1 "Necessary BOLT Extensions" — channel.md D20 — kept — code: as specified.`
- `[DEVIATION] No cut-through, no chaining, one member per leaf — 1143/16, 1242/1 — channel.md D22; rows 116, 124 — kept for 1.0.0 — code: never in 1.0.0.`
- `[DEVIATION] A key-less tower, absent from the designer's posts — rows 151, 152 — kept (owner) — code: track H.`
- `[DEVIATION] Above R, whoever wants the coins out pays through P2A — 1242/1 "the burden of unilateral close is placed on LSPs" — row 193 (owner, 2026-12-07) — kept (owner's principle) — code: `d2:F1`, `d2:F2`, SL2-F3, SL2-D3c.`
- `[DEVIATION] The designer's MUST narrowed to released incoming payments — 1143/16 — S2-D16 — kept — code: as specified.`

### 7.4 Classification summary

| Class | Count | Points (section 2) |
|---|---|---|
| MATCH | 15 | 1, 7, 8, 10, 11, 12, 13, 16, 17 (up to R; above R a deliberate DEVIATION, row 193), 19, 22, 23, 24 (at E; a GAP before E for coinless members, S2-D15), 29, 30 |
| DEVIATION | 4 | 2, 5, 18, 26, all deliberate with their rows (7.3); none by accident. Also recorded in 7.3: point 17 above R, and point 9's narrowing (S2-D16) |
| GAP | 11 points, 9 distinct | 3 and 4, 6, 15, 20, 20a, 20b, 27, 28, 31 and 32 |
| CONFLICT | 3 | 14 (superscalar.win vs design 2, already decided: ours), 21a (`exit.md` 5.6's child ladder vs owner decision 3: not built, 5.6 withdrawn, S2-D18), 25 (superscalar.win's monthly liveness vs the watch interval, rows 106, 156; **open until the tower lands**) |
| UNCLEAR | 1 | 21 (does decision 3 reach member-side transactions: penalties, and the member's commitment that the designer would give several rates? Owner's call, rows 209 and 218, Q2, S2-D17) |
| CRITICAL | 1 point, 4 decisions | Point 9 (S2-D3); decisions S2-D2, S2-D3, S2-D4, S2-D5 (7.1) |

Beyond the 35 points, one fact was not verified (S2-D13); S2-D14 is closed.

### 7.5 What must change in code, and when

- **Now (Slice 2):** DESIGN-2-BUILD's pieces (its 4.1), SL2-A4, SL2-A7, SL2-B1 to SL2-B9 (SL2-B6c only after Q2), SL2-C1 to SL2-C5, SL2-D1 to SL2-D3, SL2-E1 to SL2-E5, SL2-F3. Of this plan's pieces, none changes existing code's behaviour except the locked state of `local-api.md` 4.7 (SL2-D1); design 2's changes (row 119's flip among them) are DESIGN-2-BUILD's.
- **Later:** track G (after the owner's answer), track H (before Slice 3's milestone, section 5), multipath (S2-D8), cut-through and chaining (later in 1.0).
- **Not at all:** the LSP-timeout HTLC rule of superscalar.win (point 14), upstream's 18-block final delta (point 12), `exit.md` 5.6's pre-signed child ladder (S2-D18).

---

## 8. Questions for the owner

- **Q1. The tower's timing** (S2-D1, row 204). DESIGN-2-BUILD 4.1 and row 222 say Slice 2's milestone waits for the tower, and no balance above the cap until a tower or an off-device copy acknowledges the payouts, the leaf transaction and the penalty data. Options (a) the tower before any Slice 2 code, (b) the tower in parallel with Slice 2's code, the milestone and every above-cap balance waiting for it as 4.1 says, (c) after Slice 2. **Recommendation: (b)**, which agrees with DESIGN-2-BUILD and with your "before Slice 2" for everything that relies on the tower.
- **Q2. Several pre-signed fee rates on the member's own transactions?** One question for register rows 209 (penalty ladders) and 218 (D2B-9: the member's commitment at several rates); point 21; S2-D17. **Answered for penalties on 2026-12-17:** ladders, in the small form of `docs/reviews/pensize-study.md` (option 7; the 8-level design refused for its storage), on condition that a tower stores about 20 MB per 1,000 payments and the sizes are tested (`channel.md` 10.3a, 11.2; SL2-B6c). The member's commitment keeps one rate.
  - **What decision 3 settles, and what it does not.** You restated on 2026-12-07 (row 193) that there are no multiple pre-signed fee rates. For tree transactions, payouts and the host's commitments that is safe: a pin or a low fee there only **delays** the coins. Two member-side cases are not settled by it:
    - **penalties.** When the host publishes an old state, the member's penalty must confirm before the host's own delay ends; **if the penalty is late, the host takes the output and the member loses that money.** The member may be away or have no coins, with only a tower or its locked watcher able to act. The tentative P1 (row 10) kept pre-signed ladders for penalties for this reason;
    - **the member's own commitment.** The designer proposes exactly several rates here: for the client side commitment, "use multiple versions with various feerates", funded from the client's own funds (1143/21, line 27), with its HTLC transactions at "the same feerate as the commitment transactions" (line 20). DESIGN-2-BUILD recorded this as a CONFLICT with decision 3 and recommended one rate (D2B-9, row 218), pending this question.
  - In both cases the variants are signed for the member, spend nothing a pre-signed transaction depends on, and (for penalties) are kept apart by BIP 68 locks. The coordinator's 4:45 pm reading ("variants only where nothing pre-signed spends the transaction, staggered by locktime") would cover them, but row 193 withdrew that reading's ladder for exit fees, so it is cited here only as an argument, not as a decision.
  - **Options**, each with its effect on penalties (SL2-B6c) and on the member's commitment (`channel.md`, through SL2-A5g):
    - (a) **Penalties keep their ladders; the member's commitment keeps one rate.** Decision 3 is read as not reaching member-signed penalties. A key-less tower can always raise a penalty's fee. SL2-B6c is built.
    - (b) **One rung only, at `htlc_protect_rate`** (10 sat/vB proposed), and one rate on the commitment. Inside decision 3 under any reading. Small payment outputs lose their penalty (they count toward `UNPROTECTED_MAX`), and a fee spike above the rung makes the penalty late: a loss. SL2-B6c is not built.
    - (c) **One rung plus a P2A anchor:** ruled out. CH-17 and row 133 forbid it because anyone can take the child slot.
    - (d) **One rung, at a rate chosen at each revocation** (the estimate times a multiplier), plus live re-signing when the member is unlocked (P1 already allows it); one rate on the commitment. One pre-signed rate per transaction. A tower holds only that rung, so a spike while the member is away is still a loss. SL2-B6c becomes the live re-sign.
    - (e) **Penalties signed `SIGHASH_ALL|ANYONECANPAY`**, which a tower or the member funds with an added input; one rate on the commitment. One signature, outputs fixed, any fee; but the tower then needs coins, and the pinning and replacement analysis is not done.
    - (f) **The wider scope: member-side variants allowed wherever nothing pre-signed spends them.** This means penalty ladders as (a), and the member's commitment at several rates as the designer proposes (1143/21). That settles row 218 too, and `channel.md` gains the commitment variants, each with its HTLC transactions at its own rate.
  - **Recommendation: (a)**, as your decision. A late penalty is a loss, and (a) is the only option where a key-less tower can always raise the fee. The member's commitment is the member's own choice to publish and the host pays its anchors, so one rate there loses nothing (D2B-9). Choose (f) if you prefer to follow the designer on the commitment as well. Until you answer, Slice 2 builds one rung per penalty (SL2-B6b, fail closed), the further rungs wait (SL2-B6c), and the commitment has one rate.
  - Separately, and not a question: `exit.md` 5.6's pre-signed child ladder for tree steps and payouts contradicts decision 3; Slice 2 does not build it, and SL2-A5e withdraws it (S2-D18).
- **Q3. On-chain claims in Slice 2** (S2-D3, S2-D15). **Recommendation:** move SL2-D1 to SL2-D3 into Slice 2; SL2-D3's fees come from anchor-only children, then the wallet's coins in row 186's order; a member with no coin keeps P-1's cap on released value permanently.
- **Q4. Slice 2's terms** (S2-D10). **Recommendation:** T1 without the Slice 1.5 override (`channel_sat` 100,000); a new vector only if row 171's payment limits change T1's bytes.
- **Q5. The host's per-payment fee** (S2-D7, row 149). **Recommendation:** the terms' fee, 0 on signet, until row 149 is decided.
- **Q6. Laddering's place** (S2-D12, row 137). **Recommendation:** in parallel, after SL2-C3b, same host only, its paths N* until X1 to X12 are specified (row 188).
- **Q7. Design 2: build it ourselves?** (S2-D2, rows 187, 205, 211.) This is DESIGN-2-BUILD's question 1 (D2B-1); **its recommendation (c), build on the current pin, is this plan's too.** It is listed here only so the two plans do not appear to ask it differently.

---

## 9. The adversarial review of this plan, and what it changed

The draft was read against the designer's four posts and every owner decision, looking for anything that contradicts them. Found and fixed:

1. **The first outline left on-chain claims in Slice 3**, as `exit.md` P-1 does. That contradicts 1143/16's "MUST drop the construction onchain" and the trust principle: a host could keep a fulfilled payment and take it back after its expiry. Fixed: S2-D3, track D, R2-9 to R2-12.
2. **The first outline moved the tower after Slice 2 outright.** That contradicts the owner's decision of 2026-12-07 (row 152). Fixed: section 5 presents it as the owner's question with the default unchanged, and option (b) keeps the tower ahead of every point where someone relies on it.
3. **A signet run with balances on the current (INTERIM) import** was considered to speed things up. It contradicts owner decision 1 and `channel.md` CN-19. Removed: signet runs at zero balance until design 2 is credited (`d2:C4`).
4. **The first outline used Slice 1.5's signet channel of 10,000 sat** (an override of T1's 100,000), under which almost no payment passes L5 and L6. Fixed: S2-D10.
5. **Host-side checks as member protection.** H18 and `host_stop_credit` are the host's rules; row 102 and `exit.md` 9 say a member's safety must not depend on them. Checked: every member protection in the plan is a member-side check (L1 to L10, CN-15a, SL2-D1 to SL2-D3).
6. **A fee ladder on HTLC transactions** was considered for coinless claims. It contradicts owner decision 3. Not proposed: the HTLC transactions keep one anchor (CH-25).
7. **Payouts held by the tower.** Draft 2 said this contradicted `watchtower.md` 12 and threat model T-4. DESIGN-2-BUILD has since proposed it (WT-1, D2B-12, row 221: the tower holds each payout with a keyless anchor-only child, which adds no trust since every output pays the member's payout script), and its backup blob already carries the payouts (JR-1). This plan defers to D2B-12 and its owner question 3; it does not rely on the tower publishing payouts, only on it holding them as part of the counting copy.
8. **Upstream's rotation for laddering's moves.** It pays balances to the LSP's wallet (row 148). Not proposed: track G uses payments or a co-signed close.
9. **The designer's DW delta read as small, so a small final delta.** Our tree has no DW layer; nSequence 1 gives n blocks of relative delay, and every level needs a block under TRUC; taking a DW-only sum would copy upstream's 18 blocks. Kept the path-based delta (point 7), which already holds the n blocks.

**Round 1 (rev157a, rev157b), what it changed.** Both reviews were NACK with no High; every Medium is fixed:
10. **The penalty question was framed as a settled conflict** and its recommendation as "the owner's reading". Fixed: point 21 is UNCLEAR, Q2 is one owner question with five options and the plain statement that a late penalty loses money while a late exit only delays it; SL2-B6 builds one rung until the answer (SL2-B6b, SL2-B6c). The real conflict, `exit.md` 5.6's child ladder, is now point 21a and S2-D18.
11. **Row 193 was summarised as "the host pays".** Fixed: track F carries it in full; draft 2's SL2-F2 added the worst-case exit cost and its refusal (now `d2:F1`, `d2:F2`, item 18); row 186's fee order and join check are in SL2-D3c and SL2-F3; point 17 and RQ5 say "up to R".
12. **The coinless cap was a temporary fallback.** It cannot be: a member with no coin cannot pay a claim above the anchor-only rate. Fixed: permanent (S2-D3, S2-D15), with R2-10c; point 24 is a GAP before E.
13. **No kill landed after a send.** Fixed: `--test-kill-after-send`, the send points and the late-restart cell in 4.2.
14. **Code was scheduled against `channel.md` before its further review round.** Fixed: SL2-A5g, with SL2-B1a, SL2-B2 and SL2-B3 behind it.
15. **Design-2 outcomes had no record values** (row 185). Fixed: SL2-A7, and R2-9 to R2-12 and SN-4 assert them.
16. **The chain port's watches were in the FAST lane.** Fixed: SL2-E1b, SAFE.
17. **R2-4 asked the payee to enforce the host's delta**, which it cannot see. Fixed: R2-4 is a host-side test of the host's own loss.

**Round 2 (rev157a, rev157b), what it changed.** Every new Medium came from DESIGN-2-BUILD.md (#158), merged after draft 2:
18. **Two plans defined the same things differently.** Fixed: this plan defers to DESIGN-2-BUILD for design 2's pieces, the worst-case exit cost `max(C_E, C_leave)`, `exit_ended` (JR-4), the backup contents (JR-1) and the tower's timing (4.1, row 222); SL2-A1 to SL2-A3, SL2-F1 and SL2-F2 are withdrawn; its own ids carry `SL2-`.
19. **The counting copy left out the payouts and the leaf transaction**, which would have lifted the cap that DESIGN-2-BUILD keeps. Fixed in SL2-B7, SL2-D2, R2-6 and SN-3.
20. **Draft 2 ran together a copy for restore and watching while the device is off**, and claimed no balance is ever held with neither watcher nor tower. That was false. Fixed: section 5 separates the two needs, the claim is removed, S2-D1 agrees with 4.1 and row 222, and watching continues past E (SL2-D1, R2-16).
21. **Q2 asked about penalties while row 218 asked the same principle about the commitment**, and the designer's 1143/21 was missing. Fixed: Q2 is one question for both, with the designer's position and option (f).
22. **CH-1 and CH-2 were missing** from the channel engine. Fixed: SL2-B3, SL2-B5.

What remains open: Q2 (rows 209 and 218), Q1 and Q7 (owner's calls, both agreeing with DESIGN-2-BUILD), D2B-21 (CH-2, DESIGN-2-BUILD's question 6), row 227 (editing `spec/`), S2-D13 (a fact not verified here).

---

## 10. What this plan did not check

- Nothing was built or run for it. Every time and capital figure is an estimate [R], except the T1 funding amount quoted from `terms.md`.
- Topic 1242 post 2 was not re-read; its quotes come through `channel.md`.
- `DESIGN-2-BUILD.md` outside its sections 3.3 to 3.5, 4.1 and 5 (read for cross-references only); its figures (C_E, C_leave) are taken from it, not recomputed here.
- Whether upstream's `onion.c` would pass our review (SL2-C4a, S2-D6); #508 is DESIGN-2-BUILD's to compare (its 2.1, 2.2).
- Whether "Keys for one lobby only" is complete (S2-D13).
- The exact record types of SL2-A5d and message types of `--test-kill-after-send`, which fix the kill matrix's size (4.2's 108 cells is an estimate).
- The commitment's own cost that SL2-F3 adds to `C_leave`: its sizes are left to SL2-A5g.

---

## Independent verification, 2026-12-09

An independent check of the full-scope feature list (`docs/reviews/verifyscope-2026-12-09.md`) has findings that bear on this plan:
- **Q2, penalty fee levels** (gap G20): the review recommends option (a), the rungs, as this plan does: a key-less tower and a coinless, locked member can raise a penalty's fee only by pre-signed rungs. Elsewhere this question was called "Q1" (N4); in this plan it is Q2.
- **The tower** (Q1, track H; M3): the member's tower key signs outside `signer/` on the tower branches. A signer path, or a written exemption showing the key is non-seed and scoped, is needed before any balance relies on the tower (`spec/watchtower.md` WT-8).
- **The member's channel limits in the node** (register row 264; M5): `fee_ceiling` must not be the absolute spend cap; `min_expiry_delta` comes from the held tree; the tip is the counted tip, failing closed (`spec/channel.md` CN-OP-14).
- **The watch interval** (point 25 above; M4): the release must disclose it (`spec/exit.md` open point 43).
- **CI reds** (M6): `exit_mutants` failing on two pull-request branches, and the nightly node mutants and one valgrind shard failing on main (run 48331615352), were not in the register.
