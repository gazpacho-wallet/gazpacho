# The happy path: one factory's life, end to end

Draft 1, 2026-12-09. Docs only. It changes no rule.

**Why this exists.** The specifications are organised by mechanism (terms, signing round, channel, payment, exit) and by failure (the 35 paths of `spec/exit.md` 7). Nothing walks one ordinary life from start to finish. Because of that, the **cooperative close** was never planned. `spec/exit.md` names it in its design brief and in E-1, `spec/safety-rule.md` says honest wallets must co-sign one, and open point 12 asks what happens when one member is missing. But no section specifies its round, its messages or its checks, and no slice owns it. This document walks the normal life of one design-2 factory, step by step, from the person's first screen to coins back in their wallet. Each step is marked by how far it has been carried (specified, built, tested), and the gaps are collected at the end.

**What it covers.** A single factory under **design 2**: at the end height E, pre-signed payouts pay the members and the host gets nothing (`spec/exit.md` 0, 3.1; `docs/design-2026-12/DESIGN-2-BUILD.md`). There is one member per leaf, no liquidity sales, and the steps are seen from the member's side, with the host's actions where the member meets them. The INTERIM trees of Slice 1 and 1.5 appear only where they are what is built today. Failure paths are left to `spec/exit.md` 7. This document links to them and does not repeat them.

**What it does not do.** It specifies nothing. The cooperative close is being specified separately, on branch `coop-close-spec` (job "coopspec"). Step 10 refers to that work and does not duplicate it.

**State as of** main at `bd9d13a1` (2026-12-09) and the pull requests open that day. A step built only in an open pull request is not COVERED.

## Contents

- 1. Marks and sources
- 2. The life at a glance
- 3. The steps
- 4. The three normal endings, and leaving early
- 5. Gap table
- 6. Findings and decisions
- 7. How to keep this document true

## 1. Marks and sources

### 1.1 The four marks

| Mark | Meaning |
|---|---|
| **COVERED** | Specified, built on main, and tested on main: a unit test that asserts outcomes, a regtest scenario (S, R or RD2), or a signet run |
| **SPEC ONLY** | Specified, with its round or steps, messages and checks, but not built on main. The pull request that builds it is named when there is one |
| **MENTIONED ONLY** | Named in a specification, perhaps with a few steps, but its messages, checks or failure rules are missing, so it cannot be built from the text |
| **MISSING** | Not in any specification |

When a step has parts at different marks, each part is marked separately. INTERIM means "for today's zero-balance trees only": design 2 is the version that holds money.

### 1.2 Sources, in the order of authority of `docs/design-2026-12/SOURCES.md`

1. **The designer's posts:** Delving Bitcoin topic 1143 (posts 1, 12, 15, 16, 21, 26) and topic 1242 (posts 1 and 2), read through the project's design studies (`docs/design-2026-12/SOURCES.md` 2.1).
2. **Gazpacho's specifications and code** on main, and the open pull requests.
3. **superscalar.win**, as evidence only: the pages "building-a-factory", "cooperative-close", "client-migration", "laddering" and the signet exhibition (exhibits 1 to 11).

Test names are CTest names unless marked otherwise. The scenario IDs come from these places:
- S1 to S13: `docs/SLICE-1.5-PLAN.md` 2.
- RD2-1 to RD2-13: `DESIGN-2-BUILD.md` 4.2.
- R2a to R2h and R16, R17: `docs/design-2026-12/LADDERING-DESIGN.md` 13.

Regtest tests need `GZ_BITCOIN_BIN`. Without it they are skipped.

## 2. The life at a glance

| # | Step | What the person sees | Mark |
|---|---|---|---|
| 1 | Wallet created | First run: 24 words, a passphrase, unlock | COVERED |
| 2 | Lobby found and joined | Lobbies list; Join | COVERED (direct join); SPEC ONLY (discovery beyond a known host) |
| 3 | Terms checked | Conditions; the join screen with R and the worst-case exit cost | COVERED (INTERIM checks, zero-balance gate); SPEC ONLY (design-2 checks, the cost on the join screen) |
| 4 | Signing round | "Signing", then "Waiting for funding" | COVERED (the tree); SPEC ONLY (the payouts and commitment 0 in the same round) |
| 5 | Funding | "Waiting for funding"; a stuck-funding card if it stalls | COVERED |
| 6 | Live | Factory card turns Live; dates shown | COVERED (INTERIM); SPEC ONLY (design-2 profile saved at Live) |
| 7 | Channel opened | The channel and its capacity on the factory screen | SPEC ONLY |
| 8 | Payments both ways | Receive, Pay, balances move | SPEC ONLY (payments, protection); MENTIONED ONLY (buying inbound liquidity, 1.1.0) |
| 9 | Wind-down | "Renew by …", "Move now", dates | SPEC ONLY (dates, schedule, forcing scheduler); MENTIONED ONLY (host-to-member notices) |
| 10 | Ending A: the cooperative close | "Your factory is closing; your balance will arrive on chain" | **MENTIONED ONLY** |
| 11 | Ending B: rotation into the next factory | "Renewed until …" | MENTIONED ONLY (close-into-next, paying across); SPEC ONLY (left behind) |
| 12 | Ending C: paid at E | "Paid at end date: … sat" | SPEC ONLY |
| 12f | (with C) Forced out by the host before E | "The host closed your channel; … sat on its way" | SPEC ONLY |
| 13 | Leaving early by choice | Leave alone (preview, confirm); ask the host to close | COVERED (tree half, zero balance); SPEC ONLY (with a balance; `close_request`); **MISSING** (a cooperative leave while the factory continues) |
| 14 | Coins back in the wallet | Activity entry, on-chain balance | SPEC ONLY |

Main today runs steps 1 to 6 for real on signet (Slice 1, runs 1 and 2), with zero balances on INTERIM trees, and the tree half of step 13 on regtest. Steps 7, 8, 12 and 14 are specified and being built in open pull requests. Steps 9 to 11 are where the plan is thin. Step 10 and the cooperative part of step 13 are not planned at all.

## 3. The steps

Each step lists what the person sees, what moves on the wire and on chain, the specification, the code, the tests, how it compares with the designer and superscalar.win, and its mark.

### Step 1. The wallet is created

- **The person sees:** the first-run screens (`docs/ux/slice1-screens.md` "Getting in", "First run"). They choose a passphrase, write down the 24 words and confirm them, then unlock.
- **Wire and chain:** nothing. Keys are derived locally.
- **Spec:**
  - `spec/local-api.md` 12 (12.2 making keys, 12.3 the 24 words, 12.4 restore), 4.3 (getting in) and 4.7 (lock);
  - `spec/storage-encryption.md` 4.1 (the passphrase);
  - `docs/notes/wallet-keys.md`.
- **Code:**
  - `wallet/src/phrase.c` `gzw_phrase_to_seed`;
  - `program/store_unlock.c` `gzp_wallet_begin`, `gzp_wallet_finish`, `gzp_wallet_unlock_api`, `gzp_wallet_lock`;
  - `program/keys.c` `gzp_keys_init`;
  - `signer/signer.c` `gz_signer_init`.
- **Tests:**
  - CTest: `wallet_vectors`, `wallet_keys`, `program_unlock`, `program_keys`, `program_store`, `signer_vectors`;
  - Playwright: `tests/web/first-run.spec.mjs`, `signin.spec.mjs`;
  - signet: Slice 1 runs 1 and 2.
- **Designer and superscalar.win:** both are silent here. The designer's aim is to onboard people who have no coins of their own, so no on-chain coin is needed to join. Gazpacho keeps that.
- **Mark: COVERED.** Open pull request #206 adds the signer's Lightning node key for step 8.

### Step 2. A lobby is found and joined

- **The person sees:** Lobbies, then a lobby's card (seats, host, terms in plain words), then Join (`slice1-screens.md` "Lobbies").
- **Wire:**
  - `hello`, then `terms_offer`, then `join`, then `ready`, then `start` (`spec/messages.md` 6);
  - the lobby states are in `docs/LOBBY.md` "Stages".
- **Spec:**
  - `spec/messages.md` 6;
  - `spec/local-api.md` 14;
  - `spec/discovery.md` 8 (the lobby beacon) and 14 (design C, direct);
  - `docs/LOBBY.md`.
- **Code:**
  - `core/lobby/member.c` `gz_lobby_member_connect`, `gz_lobby_member_handle`, `gz_lobby_member_ready`;
  - `core/lobby/host.c` `gz_lobby_host_open`;
  - `core/node/discovery.c` `gz_dq_command`;
  - `program/api_lobby.c` `gzp_api_find`.
- **Tests:**
  - CTest: `lobby`, `lobby_v2`, `lobby_hostile`, `lobby_model`, `node_lobby`, `program_lobby`, `program_keys_join_window`, `api_e2e_fake`;
  - Playwright: `tests/web/flows.spec.mjs`;
  - signet: runs 1 and 2.
- **Designer and superscalar.win:** neither has a lobby. The host invites the members it chooses ("building-a-factory", step 1 "Gather"). The lobby is Gazpacho's own addition, already recorded as such in the deviation audit.
- **Mark: COVERED** for joining a host whose address the member knows (Slice 1). **SPEC ONLY** for finding hosts more widely (`spec/discovery.md`, a later slice, `docs/SLICES.md` "Later slices").

### Step 3. The terms are checked

- **The person sees:**
  - Conditions: their own limits (`slice1-screens.md` "Conditions");
  - the join screen with the host-paid tree fee rate R and the **worst-case exit cost** (SC-13, `docs/ux/SLICE-1.5-2-UX.md`).
  - A lobby outside their conditions is shown as "doesn't fit" and is never joined.
- **Wire:** `terms_offer` and its updates until the ready check freezes them (`spec/terms.md` 7).
- **Checks:**
  - `spec/terms.md` 7 (checks on receipt), 9 (comparing conditions) and 4.5 (E under design 2);
  - `spec/safety-rule.md` 3 (C1 to C13; C8 the term rows) and 12 (the zero-balance gate);
  - `spec/exit.md` 5.10 (the worst-case exit cost);
  - `spec/local-api.md` 13.4 (the fit check).
- **Code:**
  - `core/tree/terms.c` `gz_terms_check_outer`, `gz_terms_check_current`;
  - `core/lobby/fit.c` `gz_lobby_classify`;
  - `core/tree/checks.c` `gz_tree_member_check`, `gz_tree_may_ack`;
  - the zero-balance gate: `core/tree/gate.c` `gz_tree_zb_check` and `core/node/zbgate.c` `gz_c_zb_credit`.
- **Tests:**
  - CTest: `tree_terms`, `tree_checks`, `tree_zero_balance_gate`, `zero_balance_gate_guard`, `fuzz_tree_terms`, `program_refusals`, `program_conditions_start`;
  - signet: run 2 (a member whose conditions did not fit refused).
- **Designer and superscalar.win:** the designer says nothing specific. superscalar.win's "cooperative factories" page has each member check its own allocation and refuse to sign a wrong one. That matches.
- **Mark: COVERED** for the INTERIM term checks and the member-side zero-balance gate. **SPEC ONLY** for the design-2 checks:
  - the payout scripts and amounts, nSequence 1, no host output: `d2:C1`, `C2` in #180, and `B4` in #175;
  - the floor on R and `max_exit_cost`: `d2:F1` in #194;
  - the worst-case cost on the join screen: `d2:F2` in #194;
  - the gate on the held set: `d2:C4` in #193.

  On main, `gate.c` can only ever see INTERIM, because nothing supplies its `design2_payouts` callback, so every factory is held at zero balance. That is the intended fail-closed state until #193.

### Step 4. The signing round

- **The person sees:** "Signing…" on the lobby, then "Waiting for funding". There is nothing to do unless a round fails.
- **Wire:**
  - `round_propose`, `round_nonces`, `round_all_nonces`, `round_partial_sigs` and `round_tier_result` per tier, then `round_complete` and `round_ack` (`spec/messages.md` 7);
  - one creation tier, with nothing final released before commitment 0 is stored (`spec/signing-round.md` 5, `spec/exit.md` 3.3).
- **Spec:**
  - `spec/signing-round.md` 5 (tiers), 6 (steps) and 7 (states);
  - `spec/messages.md` 7;
  - `spec/safety-rule.md` C7 (the exposure record before the first partial signature);
  - payouts in the creation tier: `spec/exit.md` open point 23 (closed).
- **Code:**
  - `core/signing/signing.c` `gz_sign_start`, `gz_sign_handle`, `gz_sign_resolve`;
  - `core/node/signslot.c` `gz_sg_may_ack`;
  - `signer/signer.c` `gz_sg_round_open`, `gz_sg_nonce`, `gz_sg_partial`, `gz_sg_round_close`.
- **Tests:**
  - CTest: `signing_golden`, `signing_honest`, `signing_faults`, `signing_crashes`, `signing_restores`, `signing_bip327`, `signing_c7_audit`, `program_signing`, `program_two_process`;
  - regtest: S9 (`program_abort_partials`), S10 (`program_withhold_ack`), S11 (`program_replay_propose`);
  - signet: runs 1 and 2.
- **Designer and superscalar.win:** the designer has everything pre-signed at setup by everyone beneath it (1143/1), and the payouts signed in the same round (1242/1). superscalar.win ("building-a-factory", step 3) signs from the leaves up, with everything signed before funding. Both match.
- **Mark: COVERED** for the tree. **SPEC ONLY** for the rest:
  - payout nonces and partials in the creation tier: `d2:G1` in #189;
  - the release order and the ack waiting for every payout and commitment 0: `d2:G2` in #205;
  - channel nonces: #192.

### Step 5. Funding

- **The person sees:**
  - "Waiting for funding", with the deadline;
  - if it stalls, the stuck-funding card (SC-9);
  - if the host never funds, "This lobby never funded; nothing was spent" (SC-11).
- **Wire and chain:**
  - the host funds after every `round_ack`, then sends `factory_funded` (`spec/messages.md` 7.11);
  - the funding transaction confirms, then is buried B deep.
- **Spec:**
  - `spec/exit.md` 7.1 C-4 to C-9;
  - stuck funding: `docs/SLICES.md` "A stuck funding" and `spec/local-api.md` 15.7.
- **Code:**
  - `core/funding/funding.c` `gz_fund_host_plan`, `gz_fund_host_apply`, `gz_fund_handle`;
  - `core/funding/speedup.c` `gz_fund_stuck_warning`;
  - `core/node/fundslot.c` `gz_fd_plan`, `gz_fd_apply`;
  - `signer/signer.c` `gz_sg_fund_sign`, `gz_sg_fund_spend_back`.
- **Tests:**
  - CTest: `funding`, `funding_model`, `program_host_funds`, `program_ack_depth`;
  - regtest: S5 `program_never_fund`, S6 `program_fund_late`, S7 `program_stuck_funding` and `program_funding_package`, S8 `program_replace_funding`, S12 `program_packages`;
  - signet: run 2's funding, buried and Live.
- **Designer and superscalar.win:** the LSP funds ("building-a-factory", step 4; exhibit 1). Same.
- **Mark: COVERED.** The member's stuck-funding screen is in #198. The speed-up call still answers `not_in_this_release`.

### Step 6. Live

- **The person sees:** the factory card turns Live, with its dates: end of life, wind-down, end height E (SC-2; `GET /factories`, `/dates`).
- **Chain:** the funding buried B deep, as two chain servers agree (C11, `spec/exit.md` 4.6).
- **Spec:**
  - `spec/safety-rule.md` C11;
  - `spec/signing-round.md` 7 ("Live", "Funded, not live");
  - `spec/exit.md` C-6.
- **Code:**
  - `core/node/fundslot.c`, the report hook to `GZ_LOBBY_ROUND_ACTIVE`;
  - `core/node/exitslot.c` `gz_c_exit_live`;
  - `core/node/view.c` `gz_view_status`.
- **Tests:**
  - CTest: `program_slice1`, `program_journal_restore`, `program_restart_slots`;
  - regtest: S13 in `program_slice15`;
  - signet: `program_slice1_signet`, runs 1 and 2, Live again after a restart.
- **Designer and superscalar.win:** this is the active period of 1143/1 (30 days by his suggestion). superscalar.win names the stages Born, Active, Dying and Gone.
- **Mark: COVERED** (INTERIM). **SPEC ONLY** for saving the design-2 tree profile in the batch that makes the factory Live (`d2:C4`, #193), and for the Home card (#198).

### Step 7. The channel is opened

- **The person sees:** their channel inside the factory, with its capacity and their balance (0 at first; SC-2).
- **Wire:** no separate open. The channel's commitment 0 is signed inside the creation round (`spec/channel.md` 8; `spec/messages.md` 14.2), and `channel_ready` follows Live.
- **Spec:**
  - `spec/channel.md` 8 (opening inside the creation round), 4 (keys and scripts) and 7 (limits and reserves);
  - `spec/exit.md` CH-1 to CH-25 (10.1).
- **Code on main:** none. `core/node/exitslot.c` `gz_c_channel_state` reports "no channel" in release builds.
- **Built in:**
  - #190: commitments, HTLC transactions and channel keys (SL2-B1a, B1b, B2);
  - #192: B3, B4a;
  - #197: B4b to B6b;
  - #200: the channel part in the composite node;
  - #205: commitment 0 stored before release.
- **Tests:** none on main.
- **Designer and superscalar.win:** the channel exists from the start, one per member in its leaf (1143/1, 1242/1). superscalar.win step 5, "Channels Go Live". Same.
- **Mark: SPEC ONLY** (Slice 2, `docs/SLICE-2-PLAN.md` track B). `spec/channel.md` still asks for another review round.

### Step 8. Payments both ways

- **The person sees:**
  - Receive (an invoice) and Pay, with refusals in plain words (SC-14, SC-15);
  - balances move, and an Activity entry is written for each payment (SC-12);
  - protection status: a tower, copies, and the cap on unprotected balance (SC-18).
- **Wire:**
  - the channel updates: `update_add_htlc`, `commitment_signed`, `revoke_and_ack`, fulfil and fail (`spec/channel.md` 9; `spec/messages.md` 14);
  - the host forwards (`spec/payment.md` 5);
  - nothing goes on chain.
- **Spec:**
  - `spec/payment.md` 4 (payer), 5 (host forwarding), 6 (payee);
  - `spec/channel.md` 7 and 9;
  - `spec/local-api.md` 17;
  - protection: `spec/watchtower.md`, `docs/design-2026-12/BACKUPS.md`, `UNPROTECTED_MAX` (`DESIGN-2-BUILD.md` 4.1, row 151).
- **Code on main:** none.
- **Built in:**
  - payments: #201 (payee, payer, forwarding), #202 (BOLT 4 onion, payment states, restore guard), #206 (payments in the node);
  - test harness: #169 (draft);
  - protection: #184 and #196 (the tower), #203 and #207 (the locked watcher).
- **Tests:** none on main. Slice 2's "Done when" (`docs/SLICES.md`) says what must be shown.
- **Designer and superscalar.win:**
  - Ordinary payments never touch the tree. Same here.
  - The designer's normal life also has the member **buying inbound liquidity** from the host's liquidity stock (1143/1, post 16; 1242/1 sales). superscalar.win shows it in exhibit 2 as a just-in-time channel.
  - Gazpacho defers sales to 1.1.0 (`spec/channel.md`; `docs/ux/decisions.md`). In 1.0.0 a member's room to receive is its leaf's initial allocation.
- **Mark: SPEC ONLY** for payments and protection. **MENTIONED ONLY** for buying liquidity (1.1.0, by decision; not a gap for 1.0.0).

### Step 9. The wind-down

- **The person sees** (proposed, `LADDERING-DESIGN.md` 4.3 and 4.4, SC-19):
  - "Renewed until …" when renewal is on;
  - otherwise "Move by …" while the move is optional, then "Must move by …";
  - the dates in the schedule (`GET /schedule`, #198).
  - The app MUST NOT start an exit only because E is near (`spec/exit.md` 4.4).
- **Wire:**
  - the host's wind-down: under design 2 the host must, by each member's `host_force_by`, have moved, closed or forced every member (`spec/exit.md` 0, H6);
  - host-to-member notices ("your factory is entering its dying period") would use kinds 256 to 319, reserved for life-cycle messages (`spec/PROTOCOL.md` 8.1). None is specified.
- **Spec:**
  - `spec/exit.md` 2 (E_life, E_wd), 4.4 (design-2 formulas, `host_spare_by`, `host_force_by`) and 7.4 H-1, H6;
  - `spec/terms.md` 4.5;
  - `spec/local-api.md` 16.2 (dates); the host's wind-down call is in `local-api.md`, marked "With rotation (M4)".
- **Code on main:** only the term:
  - `core/tree/terms.c` (`winddown_blocks`);
  - `core/tree/checks.c` (`GZ_CHK_C8_END_WINDOW`);
  - `program/notify.c` logs codes; it sends no notices.
- **Built in:**
  - the schedule and the dates-first factories view: #198;
  - the host's forcing scheduler: `d2:H2` in #205 (RD2-4).
- **Tests on main:** `tree_terms`, `tree_checks` (the end window only).
- **Designer and superscalar.win:**
  - 30 days active and 3 dying, retried on each day of the dying period; the timelock is the active plus dying period plus the largest Decker-Wattenhofer delay (1143/1, 1143/21).
  - The host wakes apps through LSPS5 webhooks (1242/2).
  - superscalar.win's "client-migration" page pushes "Your factory is entering its dying period. Come online to migrate."
  - superscalar.win's "laddering" page still describes design 1's host timeout at the end; Gazpacho follows the designer's post 26.
- **Mark:**
  - **SPEC ONLY** for the dates, the schedule and the forcing scheduler;
  - **MENTIONED ONLY** for the host's notices and the wake-up: kinds reserved, no message; push notifications are a known gap (`LADDERING-DESIGN.md`).
  - What the person is told is only proposed (LADDERING-DESIGN is unreviewed).

### Step 10. Ending A: the cooperative close (the "friendly close")

See section 4.1. **Mark: MENTIONED ONLY.**

### Step 11. Ending B: rotation into the next factory

See section 4.2. **Mark: MENTIONED ONLY** (close-into-next, paying across); **SPEC ONLY** (left behind).

### Step 12. Ending C: members paid at E

See section 4.3. **Mark: SPEC ONLY.**

### Step 13. Leaving early, by choice

See section 4.4. **Marks:** COVERED, SPEC ONLY and MISSING, by part.

### Step 14. Coins back in the wallet

- **The person sees:**
  - an Activity entry for the ending, saying how it ended (`ended_how`: closed, moved, paid at end date, forced by host, left alone) with the amounts;
  - the coins in their on-chain balance, spendable;
  - after a restore from the 24 words, the same coins found again.
- **Chain:** the member's payout script (a fresh BIP 86 receive key per factory, `spec/exit.md` 3.4) receives the money. Coins on a commitment output are swept with no deadline.
- **Spec:**
  - `spec/journal.md` 9.1 (`payouts_held`, `ended_how`);
  - `spec/exit.md` 3.4 (the restore gap) and 6.3 step 4 (the sweep);
  - the activity ledger (`spec/local-api.md`).
- **Code on main:** none for design 2. The INTERIM wallet's on-chain receive exists (`wallet/`).
- **Built in:**
  - #189 (`d2:J1`: payout records);
  - #186 (activity ledger);
  - #203 (own-commitment claims).
- **Tests:** RD2-11 (restart at each payout step) in #199. RD2-12 (restore after E) is deferred by #199 until the restore gap scan exists.
- **Mark: SPEC ONLY.**

## 4. The three normal endings, and leaving early

Under design 2 the host carries the end date. Before E it must, for each member, do one of three things (`spec/exit.md` 0):
- move the member (rotation, 4.2);
- close cooperatively (4.1);
- or force the member out on its own co-signed commitment (4.3, H-1).

Whatever is left at E is paid to the members by the pre-signed payouts (4.3). For the member every ending is safe. The endings differ in what they cost the host, and in whether the member needs to be online.

### 4.1 Ending A: the cooperative close

- **The person sees** (proposed by this document; the coopspec job owns the wording):
  - "Your host is closing this factory. Your balance of … sat will arrive on chain. Payments are paused until it confirms."
  - Then an Activity entry, "closed by agreement".
- **Wire and chain** (`spec/exit.md` E-1):
  1. The host proposes, before `host_force_by` of every member. Every member must be online.
  2. Both sides pause each channel (C9).
  3. One tier: one transaction spends the funding output, paying each member its balance to a script its own software derived, and the host the rest. It has a P2A anchor, pays at least the tree fee rate (the host pays), and its input has nSequence 1.
  4. Each member records the exposure, then signs. The host combines and broadcasts.
  5. Members refuse payments until the close is buried (C13).
- **Spec, everything that exists:**
  - `spec/exit.md` 0, E-1, E-5, U-2, 5.1, 8 (class S6), 12 open point 12;
  - `spec/safety-rule.md` C7, C13, 5 (what is owed: "the balance, paid to a script the member's software derived"), 11 ("a withheld cooperative close") and 12;
  - `spec/signing-round.md` 5 and 10 ("one tier spends the funding output");
  - `spec/PROTOCOL.md` 8.1: purpose 4, kinds 512 to 575, "Reserved", in a `close.md` that does not exist;
  - `spec/channel.md`: no cooperative close of the channel output in 1.0.0; the close is a factory operation;
  - `specs/02-paths.md` PA-END4; `specs/03-transactions.md` TX-17;
  - `DESIGN-2-BUILD.md` D2-1 and D2B-11 (the gap is recognised, "recommend with laddering").
- **What is missing:**
  - **the messages**: purpose 4 is reserved but has no encoding;
  - **the member's checks**, written as rules: the transaction it rebuilds, its exact amount, its own script, no other output of its own, the anchor, nSequence, the fee from the host's share;
  - **the balance snapshot**: which commitment counts, and what happens to payments in flight;
  - **what the member does if the host never broadcasts** (`safety-rule.md` 11 calls this "a cheap lever for a host");
  - **the rule for one missing member** (open point 12);
  - **the round's deadlines and failure states**;
  - **the API call and screen**;
  - **tests**.
- **Code on main:** none. The imported `core/superscalar/include/superscalar/factory.h` `factory_build_cooperative_close` is not called anywhere, and it has not been checked against E-1's rules (P2A anchor, nSequence 1, the member's own scripts).
- **Tests:** none. The two cooperative-close tests (S26, S27) listed under E-1 depend on "if the owner agrees", which never happened: `docs/OPEN-QUESTIONS.md` and `docs/ux/decisions.md` record "no friendly close in Slice 1". `docs/TESTING.md` lists a cooperative-close scenario as planned.
- **Designer and superscalar.win:**
  - The designer relies on cooperation ("assisted exit", 1143/12 and 1143/15). His normal end is migration, after which the host recovers its coins by key path.
  - superscalar.win's "cooperative-close" page has the host propose final balances, every client verify, and one key-path transaction pay each party. It also has "Close + Fund" and a partial close of the online subtrees. Exhibit 6 shows 1 input to 128 outputs.
  - Gazpacho's E-1 matches the full close. The partial close is only proposed (`LADDERING-DESIGN.md` 7.2, "the cut").
- **Mark: MENTIONED ONLY. Owner of the fix:** the coopspec job (branch `coop-close-spec`). Its specification should answer every item in the "What is missing" list above. Rotation's combined close-and-fund (`LADDERING-DESIGN.md` 5.3) is the same round with more outputs, so the two should share one purpose-4/5 specification (section 6, L-2).

### 4.2 Ending B: rotation into the next factory

There are two ways, plus the case of a member who does not come (`spec/exit.md` E-2 to E-4; `LADDERING-DESIGN.md` 5 to 7):

- **Close into the next factory** (E-3; LADDERING 5.3, the combined close-and-fund transaction):
  - The person sees "Renewed until …" (SC-19), or "Move now" if renewal is off.
  - Tier 1 is the new factory's tree, its payouts, and commitment 0 carrying the balance less the move fee.
  - Tier 2 is one transaction from the old funding output to the new funding output, plus departing outputs and the host's change.
  - The member checks seven things before signing (LADDERING 5.3).
  - **Mark: MENTIONED ONLY.** `spec/exit.md` E-3 has three steps. The member's checks, timing and size bound are in an unreviewed design note. There is no message encoding (purpose 5 is reserved), and opening channel states inside a round is still open (`signing-round.md` 14.2). No code and no test; the imported `core/superscalar/src/ladder.c` is never called. That is correct, because upstream's rotation pays members' balances to the host (`LADDERING.md` L-6).
- **Paying across** (E-2):
  - The member joins the next factory as a new member (steps 2 to 7), then pays its balance across through the host before `move_by`.
  - **Mark: MENTIONED ONLY.** Steps exist. They depend on step 8 (payments). `spec/exit.md` E-2 step 4 says open point 11 (a release the member co-signs alone, so the host recovers the old factory without forcing) MUST be settled before rotation is built. It is not settled. LADDERING D17 records this as a deviation for the owner.
- **Left behind** (E-4):
  - The person sees "left behind", with both amounts: the capacity paid at E, or the balance if the host forces them out.
  - **Mark: SPEC ONLY.** It reduces to 4.3.
- **Designer and superscalar.win:**
  - Moving to the new factory is the normal monthly event; the maintenance fee is paid by moving (1242/2). The LSP funds the new factory from the dying one (1143/1).
  - superscalar.win shows a Lightning payment, a swap to on-chain, a key handover and "refresh in place".
  - Gazpacho excludes key handover in 1.0. Refresh in place conflicts with one tree per funding output (recorded in the 2026-12-06 docs comparison).
- **Slice:** M4, tentatively pulled forward alongside Slice 2 (owner, 2026-12-07; `ROADMAP.md` 3, option b). `SLICE-2-PLAN.md` track G defers to LADDERING-DESIGN.

### 4.3 Ending C: members paid at E, and the host forcing members out before E

**Paid at E** (`spec/exit.md` E-6, E-7, 6.4):
- **The person sees:** nothing to do. "Paid at end date: … sat", then an Activity entry.
- **Chain:**
  - From tip E the member's wallet, its locked watcher or anyone else publishes the distribution transaction (if the funding output is unspent), or else the payouts down its path. Each payout has an anchor-only child.
  - Payouts confirm from block E + 1. Each member gets at least its channel capacity; the host gets nothing.
- **Spec:**
  - `spec/exit.md` 3.1, 4.1, 6.4, 6.6, E-6, E-7;
  - `spec/journal.md` 9.1;
  - `spec/watchtower.md` 2.6. The tower always holds the backup; whether it publishes the payouts at E is proposed, not decided (`DESIGN-2-BUILD.md` 5.3, question 3).
- **Code on main:** none.
- **Built in:**
  - #175 (payout bytes, `d2:B4`), #180 (`C1` to `C3`), #189 (`G1`, `J1`), #193 (`C4`, `W1` the payout procedure, `W2` the conflict package), #194 (`H1` the host's proposal);
  - #199 (RD2-1, 2, 3, 9 and 11 at the engine level);
  - #205 (`G2`, `H2`, RD2-4), #207 (`W3`, the locked watcher).
- **Tests on main:** none. `grep RD2` finds nothing on main.
- **Mark: SPEC ONLY.**

**Forced out by the host before E** (H-1, H6; `DESIGN-2-BUILD.md` D2-2):
- **The person sees:** "The host closed your channel; … sat on its way". Then the member sweeps its output on the host's commitment.
- **Chain:** the member's path, then the host's latest co-signed commitment, confirmed by E − (B − 1).
- **Built in:** `d2:H2` in #205; test RD2-4.
- **Mark: SPEC ONLY.**

**Designer and superscalar.win:**
- Post 26: a lock-time transaction gives each client its channel and splits the liquidity stock among the clients.
- 1242/1: there is a payout on every output, the amount is the channel capacity, and the LSP gets nothing. The LSP must force silent members out and pay for it.
- superscalar.win exhibit 11 pays every client its balance, from the root only, and calls it "the last-resort net, not the default".
- Gazpacho follows the designer: every output, capacity.

**A labelling conflict:** `spec/exit.md` puts E-6 and E-7 in Slice 3, while `DESIGN-2-BUILD.md` 4.1 needs W1 to W3 before Slice 2's signet milestone with balances above the cap. Section 6, L-5.

### 4.4 Leaving early, by choice

The person wants out before the factory ends, while the others stay. What exists:

| Way | The person sees | Wire and chain | Spec | Code and tests | Mark |
|---|---|---|---|---|---|
| **Leave alone**, zero balance (the tree half) | SC-7 preview (fees, blocks, what is published), confirm with the password, SC-8 progress | The member publishes its own path, one level per block, each with an anchor child it pays | `spec/exit.md` 6.3, U-1, U-2; `local-api.md` 16.3 | `core/exit/exit_engine.c` `gz_xe_plan_member`, `gz_xe_begin`, `gz_xe_handle`; `core/node/exitslot.c` `gz_xs_command_inline`; `program/api_calls.c` leave-alone calls. Tests: `exit_engine`, `node_exit`, `tree_exit`, `program_slice15` case B1 (depths 2 and 3, host killed). More in #171 (S2, S3) and #198 (screens) | **COVERED** |
| **Leave alone, with a balance** | As above, then "claim" and "sweep" | The path, then the member's own latest commitment; claims of incoming payments; sweep | `spec/exit.md` 6.3 steps 3 and 4, U-1 | Refused today with `not_tree_half`. Own-commitment and HTLC claims are in #203 | **SPEC ONLY** |
| **Ask the host to close my channel** (`close_request`) | Not designed. There is no screen | The member sends `close_request`. The host answers by publishing the member's path and its current commitment, and pays for it (CH-21) | `spec/exit.md` CH-21; `spec/messages.md` 14.9 (kind 1052); `spec/payment.md`; `close_answer_blocks` missing (open point 39) | None | **SPEC ONLY** (message), **MISSING** (screen, deadline) |
| **Pay out by Lightning, then wait** | Pay to an outside wallet; the channel stays, at zero balance | Ordinary payments (step 8). The member is paid nothing more at E than its zero balance plus the capacity payout it was always owed | `spec/payment.md` | As step 8 | **SPEC ONLY** |
| **Leave on a rotation day** (a departing output of the combined close-and-fund transaction) | "Leave to my wallet" on a rotation day | The member's balance on its own output of the host's day transaction; no fee to the member | `LADDERING-DESIGN.md` 5.3 (proposed) | None | **MENTIONED ONLY** |
| **A cooperative leave while the factory continues**: the member is paid its balance on chain, the host signs, nothing of the tree is published, the others are untouched | — | — | Nowhere | None | **MISSING** |

Why the last row is missing:
- The designer's cooperative ways out are a swap (an on-chain HTLC from the host) and key handover. Key handover is how he re-signs a leaf without a member (1143/15). Gazpacho excludes key handover in 1.0. Swap-out is listed in an owner decision, but `docs/DESIGN.md` excludes it, and the question is still open.
- Gazpacho's trees are advanceless: no state is ever superseded, so there is no cooperative update that drops one member.
- The only cooperative spend of a member's leaf output would need every signer above it, or the host to publish the path first (the "cut" of `LADDERING-DESIGN.md` 7.2).
- So today a person who wants their coins on chain early either leaves alone (they pay the path's fees above the prepaid rate R), asks the host (the host publishes and pays), or waits for the next rotation day or for E.
- Leaving alone is the costly way. It publishes shared levels of the tree, and it ends that branch's chance of a cheap cooperative close (U-2).

## 5. Gap table

Every step that is not COVERED, with the slice it belongs to and a recommendation. "d2:" pieces are `DESIGN-2-BUILD.md` 4.1. "SL2-" pieces are `SLICE-2-PLAN.md`.

| Step | Mark | Belongs to | State | Recommendation |
|---|---|---|---|---|
| 2b Discovery beyond a known host | SPEC ONLY | Later slices (`SLICES.md`) | `spec/discovery.md` specified | Keep later; a known host is enough for 1.0 signet |
| 3b Design-2 checks and the join-screen cost | SPEC ONLY | Slice 2, `d2:` C1 to C4, F1, F2 | #175, #180, #193, #194 | On the critical path; merge in its order |
| 4b Payouts and commitment 0 in the creation round | SPEC ONLY | Slice 2, `d2:` G1, G2 | #189, #205 | On the critical path |
| 6b Design-2 profile at Live | SPEC ONLY | `d2:C4` | #193 | — |
| 7 Channel opened | SPEC ONLY | Slice 2, SL2-B | #190, #192, #197, #200 | `channel.md` needs its further review round before B9 merges |
| 8a Payments both ways | SPEC ONLY | Slice 2, SL2-C, SL2-E | #201, #202, #206, #169 | — |
| 8b Protection before a balance (tower, copies, cap) | SPEC ONLY | Before Slice 2 (`ROADMAP.md` 2.2 to 2.4) | #184, #196, #203, #207 | — |
| 8c Buying inbound liquidity | MENTIONED ONLY | 1.1.0 by decision | — | None for 1.0. Say on the join screen that receiving room is fixed for the factory's life |
| 9a Dates, schedule, what the person is told | SPEC ONLY (proposed) | Laddering track; #198 for the schedule | `LADDERING-DESIGN.md` 4.3, 4.4 unreviewed | Review LADDERING-DESIGN; until then show the end height E and "nothing to do" for design 2 |
| 9b Host's forcing scheduler | SPEC ONLY | `d2:H2` | #205 | — |
| 9c Host-to-member life-cycle notices and wake-up | MENTIONED ONLY | Unowned; kinds 256 to 319 reserved | — | Assign to the laddering track. Specify at least "dying period started", "close proposed", "rotation day open", and a push path (LSPS5 or the tower's notifications) |
| **10 Cooperative close** | **MENTIONED ONLY** | **Unowned until now**; `PROTOCOL.md` says "Slice 1 option, else M4"; D2B-11 says "with laddering" | coopspec job, branch `coop-close-spec` | Specify now as purpose 4, shared with rotation's tier 2. Build it in Slice 2's tail, before laddering's code, because it is the host's cheapest recovery under design 2 and rotation reuses it. Close open point 12 in the same specification |
| 11a Rotation, close into the next factory | MENTIONED ONLY | M4, pulled forward (tentative) | `LADDERING-DESIGN.md` draft 2, unreviewed | Review it after coopspec, so tier 2 extends purpose 4 rather than duplicating it |
| 11b Rotation by paying across | MENTIONED ONLY | M4 | Blocked by open point 11 (`exit.md` E-2 step 4 MUST) | Settle open point 11 with the owner before any rotation code |
| 11c Left behind | SPEC ONLY | M4 / design 2 | Reduces to 12 and 12f | — |
| 12 Paid at E | SPEC ONLY | `d2:` W1 to W3, J1, H1; label conflict Slice 2 / Slice 3 | #175, #180, #189, #193, #194, #199, #205, #207 | Fix the slice label in `exit.md` E-6, E-7 (L-5). Decide whether the tower publishes payouts (DESIGN-2-BUILD question 3) |
| 12f Forced out before E | SPEC ONLY | `d2:H2` | #205 | — |
| 13b Leave alone with a balance | SPEC ONLY | Slice 3; SL2-D3a to D3c | #203 | — |
| 13c `close_request` | SPEC ONLY / MISSING | Slice 2 channel track | No code; no screen; `close_answer_blocks` missing (open point 39) | Add the deadline to `messages.md`; give it a screen, "Ask the host to close", beside "Leave alone", since it costs the member nothing |
| 13e Leave on a rotation day | MENTIONED ONLY | Laddering | Proposed | With 11a |
| **13f A cooperative leave while the factory continues** | **MISSING** | Unowned | The designer's means (swap, key handover) are excluded or open | Owner decision (section 6, L-3). The cheapest safe answer for 1.0 is `close_request` plus a departing output on the next rotation day |
| 14 Coins back, activity, restore | SPEC ONLY | `d2:J1`; activity ledger | #189, #186; RD2-12 deferred by #199 (needs the restore gap scan) | Give the restore gap scan of `exit.md` 3.4 a piece, so RD2-12 can run |
| Test plan index | — | `docs/TESTING.md` | Says "no regtest"; out of date | Update it to point at the S, RD2 and R2 lists and at this document |

## 6. Findings and decisions

Each in the form the project uses for design decisions.

- **L-1. [CRITICAL] The cooperative close has no owner and no specification.**
  - Position: the designer relies on cooperation (1143/12, 1143/15). `spec/exit.md` 0 makes it one of the host's three ways to carry the end date, and E-1 says honest wallets MUST co-sign. But purpose 4 is "Reserved", `close.md` does not exist, and no slice or piece builds it. `PROTOCOL.md` says "Slice 1 option, else M4"; DESIGN-2-BUILD D2B-11 says "with laddering"; `docs/OPEN-QUESTIONS.md` says not in Slice 1.
  - Options: (a) specify and build it with laddering; (b) specify it now and build it as Slice 2's last piece; (c) leave design 2's end to forcing and payouts.
  - Choice: (b). The coopspec job is writing the specification. Without the close, the host's only recoveries are forcing every member (its cost, on chain, one path per member) or paying capacity at E. Rotation's tier 2 is the same round.
  - Revisit if: the owner prefers rotation-only ends, or coopspec finds the close cannot be made safe without the partial-close "cut".
- **L-2. [OPTIONS] One specification for the close and rotation's tier 2.**
  - Position: `signing-round.md` 5 already treats "cooperative close and rotation" as one tier spending the funding output. `LADDERING-DESIGN.md` 5.3 is a superset of E-1: departing outputs equal E-1's member outputs.
  - Options: two purposes specified separately, or one with optional new-funding outputs.
  - Choice: recommend one, with E-1 as the case with no new rung. This is for coopspec and the laddering review to settle.
  - Revisit if: the size bound or the pause rules differ enough to need separate rounds.
- **L-3. [UNCLEAR] A member leaving early by choice has no cooperative way out.**
  - Position: the designer offers swap-out and key handover. Gazpacho excludes key handover in 1.0. Swap-out's status is open (an owner decision lists it; `DESIGN.md` excludes it). CH-21's `close_request` is the host publishing, not a cooperative spend.
  - Options: (a) `close_request` plus a departing output on the next rotation day; (b) a submarine swap-out; (c) a cooperative spend of the member's leaf branch after a cut.
  - Choice: none taken here. This document recommends (a) as the 1.0 default, since it needs nothing new beyond 4.1 and 4.2, and records the gap.
  - Revisit when: the owner decides swap-out, or rotation is built.
- **L-4. [UNCLEAR] The host's life-cycle notices are reserved but unspecified.**
  - Position: the designer wakes apps through LSPS5 (1242/2). superscalar.win pushes a dying-period notice. Kinds 256 to 319 are reserved.
  - Options: host messages, tower notifications, or both.
  - Choice: none here. Assign to the laddering track (gap table, 9c).
  - Revisit when: LADDERING-DESIGN is reviewed.
- **L-5. [DEVIATION] The slice label for the payout at E disagrees.**
  - Position: `spec/exit.md` E-6 and E-7 say Slice 3; `DESIGN-2-BUILD.md` 4.1 needs W1 to W3 before Slice 2's signet milestone with balances above the cap.
  - Options: relabel in `exit.md`, or keep the cap until Slice 3.
  - Choice: the stricter reading. Treat W1 to W3 as needed before balances above `UNPROTECTED_MAX`, as DESIGN-2-BUILD says, and fix `exit.md`'s label in its next pass.
  - Revisit if: the owner moves the cap.
- **L-6. [UNCLEAR] The imported `factory_build_cooperative_close` is unchecked.**
  - Position: the upstream builder exists in the import and is never called.
  - Options: use it, wrap it, or build our own as for the payouts (`exit.md` 3.4 rationale).
  - Choice: fail closed. Never call it until the coopspec rules are written and it is checked against them (P2A anchor, nSequence 1, the member's own scripts, the host paying).
  - Revisit when: coopspec lands.
- **L-7. [UNCLEAR] Receiving room is fixed for a factory's life in 1.0.**
  - Position: the designer's normal life includes buying liquidity (1143/1, post 16). Gazpacho defers sales to 1.1.0.
  - Choice: keep the deferral, and say so on the join screen.
  - Revisit when: 1.1.0 is planned.

## 7. How to keep this document true

- When a pull request named here merges, move its step's mark and replace the pull request number with the file and function on main.
- When coopspec merges, replace 4.1's "What is missing" list with a link to its sections, and set step 10 to SPEC ONLY.
- A new ending, or a new way to leave, gets a row in section 2 and a part in section 4, with its mark, before it is built.
