# Slice 2b: the 64-member signing engine (spec and design pass)

Design pass, 2026-12-12 (job s2bspec); fix rounds 1 to 3, 2026-12-13. **Proposed, for two SAFE reviews before any code** (plan draft 5, section 4, Slice 2b: "Spec step: 05 section 9, two reviews"). Lane: **SAFE** (the signing engine, the member checks, the journal's bounds). Nothing here changes a rule on `main` until it is reviewed; the spec edits of section 9 land with the code, in the same PR.

This file answers one question: **what changes from today's signing engine so that a 64-member design-2 factory forms as 65 separate processes, and a 65-member one is refused cleanly.** It builds on `docs/full-scope/05-member-cap.md` (the size proposal, draft 2), and does not repeat its accounting. Where the two differ, section 10 says so.

Marks: **[V]** checked here, against the named file or a measurement made for this pass; **[M]** measured for this pass (the programs are in `docs/notes/s2b-measure/`, with how to run them); **[I]** inference or model; **[P]** proposed here.

## Changes

**Fix round 3** (2026-12-13), answering the third reviews (A: R3-M1, R3-M2, R3-L1, R3-L2; B: R3-M1, L-c, L-d). Every Medium and Low is fixed in section 7.11 and its tests; none is deferred. No measurement changed (the record and table sizes stay [I], for the code PR to measure).

| Finding | Change | Where |
|---|---|---|
| A-R3-M1 (b), B-R3-M1 (a) | **The host's random per-commitment secrets are kept.** The host's secrets for commitments 0 and 1 (CH-OP-3, `chan_engine.c:103-115`) cannot be derived again, so the host's parked record carries both, with their points; a restore loads them and never redraws. Deterministic derivation was weighed and not taken: it would change CH-OP-3, a decided SAFE rule (D-13). What each side needs is listed field by field | 7.11, D-13 |
| B-R3-M1 (b) | **The signer's part.** A park saves the record, then releases the signer binding, then frees the slot; a restore swaps the signer's held tree for the scope to the funded attempt's (one tree per scope, C10; C569's check at the bind), binds again, and re-runs `cmd_open`'s checks. Live channels and bindings never pass 64 | 7.11, 8.1 |
| A-R3-M1 (a) | **The journal side.** One record type, `channel_park`, with park, restore and erase operations; the channel's earlier records stay; load replays in order, moving a channel between its slot and the parked table, so it never needs more slots than were live (`load_open`'s `GZ_ERR_CORRUPT`, `chanpart.c:525`, stays unreachable without corruption); a compaction writes a parked channel as its last record only. CH-PARK restarts the host after K3 at 64 slots and a member after five parks | 7.11, 8.1, 9 |
| A-R3-M2, B-L-c | **Bounded parked records on a member.** A member erases a parked record at Dead, Abandoned (the unfinished or the funding deadline), or one signing budget after the failure when it has no unfinished deadline; at most 16 per lobby and **16 per host key** (passing it refuses that host's next attempt only); the member's table grows to 128 entries (128 KB). The host erases at Dead, which it brings about by spending input 0 back to itself when a lobby ends without a factory. Test CH-ABANDON. New decision D-14 | 7.11, 8.1, D-14 |
| A-R3-L1, B-L-d | No nonce of either kind in the record (CN-7, CN-8, CN-10); a restore runs `channel_reestablish` with fresh nonces (CN-9) and never signs against a saved nonce (a mutant). The reuse invariant is stated (shared factory key, index or seed are safe because nothing is revoked before burial and only one attempt can be funded through input 0) and CH-SWAP asserts no per-commitment secret is revealed before burial | 7.11, 8.1, 8.4 |
| A-R3-L2 | A restore happens on the first **confirmation** of a parked attempt's funding, never on mempool sight; a reorganisation swaps back at most once per block | 7.11, 8.1 |
| CH-SWAP | Extended: after burial the restored channel completes commitment 1 with one payment in each direction, the host revokes commitment 0 with a secret that passes the member's CH-23 check, and the host sweeps its `to_local` from a commitment 0 broadcast | 8.1 |

**Fix round 2** (2026-12-13), answering the second reviews (A: R2-M1, R2-L1, R2-L2, R2-N1; B: N-1, N-2, L-a, L-b, N-c, N-d). Every Medium and Low is fixed in the text; none is deferred. No measurement changed in this round (the figures it adds are marked [I]).

| Finding | Change | Where |
|---|---|---|
| A-R2-M1, B-N-1 | **A failed attempt's channels give their slots back.** When an attempt fails after its opening exchange, each side **parks** each of that attempt's channels: a compact record (the opening's inputs and the signed commitment 0, at most 1 KB) saved to the journal and kept in a role-sized parked table, and the live slot freed. A parked channel is restored only if that attempt's funding is seen, and the lobby's current channels are then parked in its place; the record is erased when the attempt is Dead or no longer followed (C7). The host's reservation now lasts the lobby's life, not one attempt; a member checks for a free slot in M2 and needs one slot per lobby. Parked channels count neither in the host's 64 nor in a member's 4. Tests M2-CH (K3 at a 64-slot host), CH-PARK, CH-SWAP, CH-FULL, M2-CH-M; regtest K3 and K4b assert attempt 2's channels open. New decision D-s2bspec-13 | 0, 4, 7.5, 7.7, 7.11, 8, 9, 12, D-13 |
| B-N-2, A-R2-L1 | **7.10's deadline no longer outlasts the member's.** A member's wait for the result after its partials, in a design-2 creation round, becomes 3 × `step_timeout` (the host's commitment-0 deadline is at most 2 × `step_timeout` after the member's partials, plus the nonce step's one-step margin), so the R1 rule "an honest member never gives up before the host" holds for this step too, stated and tested (E-C0's early-member case: no Retry, the member acks) | 7.10, 8.1, D-5 |
| A-R2-L2, B-L-b | The life-long bar has its own list, sized (256 keys a lobby) and **fail closed when full**: no new seat is given, never an overwrite. The bar is per lobby: an honestly offline member may join a later lobby under the same key. Section 9 adds the lobby's spec (`local-api.md` 14.5, 15.2) | 5, 8.1, 8.4, 9, D-6 |
| B-L-a | The release cap's number: 2b's code PR adds `Release cap: n` to MT-62's row, n from the coordinator's record of graduated signet runs; REL-CAP reads it and fails when it is missing | 7.9 |
| A-R2-N1, B-N-c | `gz_sign_item_t` is 840 bytes today, 872 with the ceilings raised (its signer list grows with P) | 2.2 |
| A-R2-N1 | "Most after a release seen: 16" is the model's own stop at the cap, not an observed maximum | 5 |
| B-N-d | `final-variant.patch` leaves `GZ_NODE_CHAN_WATCHES` at 264 (asserts off); 4,224 is `CHP_MAX_WATCHES`, which the constant must equal | 7.7 |

**Fix round 1** (2026-12-13), answering the two reviews of the first draft (A: M1 to M5, L1 to L6, N1; B: M-1 to M-4, L-1 to L-7 and two nits). Every Medium and Low is fixed in the text; none is deferred.

| Finding | Change | Where |
|---|---|---|
| A-M1 | The [V] claim "all fail closed at the open" is corrected: the channel table trips at `cmd_open`, after partial signatures. Free channel slots ≥ target are now reserved at the freeze and checked by M2 and again at sign-begin; stage A states one limit on a host's live channels across factories (64), and a lobby that would pass it is refused before any seat. Test M2-CH | 0, 2.1, 7.5, 7.7, 8.1, D-7 |
| A-M2, B-M-1 | The node's compile-time step budgets are measured for every change: raising `GZ_SIGN_MAX_ITEMS` to 512 makes the exit engines need 8,304 actions (list total 9,854 against 3,008); re-keyed to 191 tree transactions they need 3,168; 64 channels add 3,300 actions and 5.5 MB. New `GZ_NODE_LIST_ACTIONS` 8,192, `GZ_NODE_LIST_BYTES` 10.5 MiB, `GZ_NODE_CHAN_WATCHES` 4,224 (a public `node.h` change). Every `GZ_SIGN_MAX_*` use under `core/node` is listed and keyed to P, I or T_max. MEM extended to these bounds; the effort counts it | 2.1, 7.2, 7.7, 8.1, 12 |
| A-M3, B-L-4 | The attempts model takes the four steps separately (nonces; then partials, commitment 0 and the ack, all after release) and adds k colluding seats and a common overrun. At 1%: 8.4 attempts, 3.9 after release, the cap of 16 reached in 0.46% of rounds; k seats force k attempts after release and 16 reach the cap every time. Signing budget about 60 minutes, not 30. Blamed keys are barred for the lobby's life. 1143/16:112-127 cited | 5, D-5, D-6 |
| A-M4, B-L-7 | New kill points K4b (a member does not return after release, before its ack), K6b (the host stops after sending some results) and K6c (the host stops after every ack, before the funding broadcast); simulator for all three, K4b also in the 64-process regtest | 4, 8.2, 8.3 |
| A-M5, B-M-4 | Plan draft 5's release rule 4 designed: every ceiling derives from one build constant, `GZ_SIGN_MAX_MEMBERS` (N); the release build sets N to the interim cap; a release-configuration test asserts the compiled ceilings and that the engine itself refuses N + 1. Reported as a DEVIATION (a value, not absent entry points) | 7.2, 7.9, D-11 |
| B-M-2 | The commitment-0 phase is modelled (the overrun rows of section 5) and gets its own deadline (one `step_timeout` from the last partial signature); the regtest asserts the phase takes ≤ 25% of `step_timeout` and records it apart | 4, 5, 7.10, 8.3, D-5 |
| B-M-3, A-L5 | K3 asserts fresh nonces for every member, the limits check run again for 63 members, nothing of attempt 1 saved by any member (receiving side), and every member's attempt-1 round Unfinished, then Dead, with each unresolved count back to 0. K3 and K6 rows say "every member" | 4, 8.3 |
| A-L1, B-L-1 | Memory restated with the ninth round (`pending`), `scratch_def`, `prop`, both message buffers and the work area: **about 16.6 MB**. `gz_sign_item_t` is 872 bytes | 0, 7.3, D-2 |
| A-L2 | `GZ_SIGN_WORK_RECORDS` becomes the largest of the large records (`round_signed` at I: 37,206 bytes), not the exposure record | 7.6 |
| A-L3, B-L-3 | The harness is committed (`docs/notes/s2b-measure/`); partial verification is timed after a warm-up pass, 50 repetitions: flat at about 88 µs. Host CPU per attempt about 0.27 s | 6 |
| A-L4, B-L-5 | The 127 ramp step is dropped from the 64-process regtest and reported as a DEVIATION; the one-process 127 measurement in `big-factory.md` stays the stage-B input | 8.3, 10, D-12 |
| A-L6, B-L-2 | Exit watches: the assert's own formula with participants gives 511, not 509; design 2 adds the payout outputs (at most T_max + 2n = 319), about 830; the final figure is SL2-B9's | 7.7 |
| B-L-6 | M2 also bounds the largest `round_all_nonces` to one member at ≤ 65,495 bytes, so the "no split at 64" claim is a check, not a model result | 7.5 |
| A-N1 | 1143/1:440, :454-457 and 1242/1:868, :872 cited | 1 |
| B nits | "Ten steps" with the opening exchange; K5 holds its own signed path, not the whole tree | 4 |

## 0. In one screen

- **The round's structure does not change.** One tier, the same ten steps (nine, plus design 2's opening exchange), the same messages, no new message kind and no new tier (register row 118, re-checked at 64 in section 4). What changes is how many of everything one round holds, and one deadline: the commitment-0 wait gets its own (7.10).
- **At 64 members** (shape [8], design 2, spare rule 1) a creation round has **185 tree transactions and 249 payouts: 434 items, 65 signers on the widest, 1,266 signer slots**. With #215's payout on each leaf kickoff (OD-1 option (a)) it is **498 items and 1,394 slots**. The deepest member signs 13 (14) items [I, section 3; the model reproduces 05's 434 at 64 and 843 and 2,492 at 127].
- **Every member message stays in one envelope.** The largest, the host's `round_all_nonces` to the deepest member, is 22,800 bytes (23,066 with #215), against 65,495. The proposal is about 22.7 KB. **No message needs splitting at 64**, for any shape the terms allow (worst: 36,090 bytes) [I]; M2 checks it per lobby (7.5).
- **Today's limits that stop 64** [V]: 32 participants and signers (uint32_t masks, `signing.c:24`), 64 items, 32 lobby seats, 64 connections, 191 host exit watches, `internal.h:1060`'s `items × 3 ≤ tree nodes` and the node's step budgets (`composite.c:42-43`): these fail closed at the open or at build time. **The channel table of 4 (`internal.h:258`, not in 05) does not**: it trips at `cmd_open`, during the opening exchange, after partial signatures have left (`chanpart.c:2727`, 409). This pass reserves channel slots at the freeze for the lobby's life, checks them in M2 on both sides, and gives a failed attempt's slots back by parking its channels in compact journaled form (the host's random per-commitment secrets included), restored on a confirmed late funding and erased at Dead, or on a member also at Abandoned, at most 16 per host (7.5, 7.11, D-s2bspec-7, D-s2bspec-13, D-s2bspec-14).
- **Memory is the real design question** [M]. Today the engine is 7.6 MB (`gz_sign_t` 7,602,072 bytes; one round slot 490,880). Raising the constants as they stand (65 signers, 512 items) makes it **72.6 MB per process** (`gz_sign_t` 72,603,056; one round 6,530,232), because every round holds a dense items × signers table. **Recommended: a sparse slot pool** with fixed ceilings (512 items, 2,048 signer slots, 65 participants): about **16.6 MB** per process, no allocator in the core (D-s2bspec-2).
- **The channel part and the node's step budgets are the second question** [M]. A design-2 round needs commitment 0 of every member's channel before the host releases (H1, G2). The host's channel table holds 4; at 64 it is 128.2 MB (`chp_t` 128,176,456 bytes), and the node's per-call action list grows from 3,008 actions and 4.5 MiB to 8,192 and 10.5 MiB once the exit bounds are keyed to the tree, not to the item count (7.7, D-s2bspec-7).
- **Aggregation cost is small** [M, section 6]: aggregating 65 partial signatures takes 1.4 microseconds, and the host's whole attempt at 64 is about 0.27 s of CPU. The time that matters is gathering 65 parties: at 1% failure per member per step, 8.4 attempts on average, 3.9 of them after partial signatures left; 16 colluding seats reach row 180's cap every time (section 5).
- **M2 at the open must check every bound at once** (items with payouts, participants, signer slots, the host's step bytes, a member's own items, the largest message to one member, free channel slots), so a lobby is never accepted that a later step refuses. Today the host's step bound is checked only at sign-begin, after the lobby has filled (`signslot.c:1048`), and it counts tree transactions only; a binary-only shape at 64 would pass M2 and fail there (2.29 MB against 1.97 MB) [V, I] (D-s2bspec-4).
- **The release build carries only the interim cap**: every ceiling derives from one build constant N; the release build sets N to the proven size and a test proves the engine refuses N + 1 (7.9, D-s2bspec-11).
- **Tests:** an engine test at 65 × 498 in one process, a 64-process regtest with exact amounts and kill points K3, K4, K4b, K6 and K7 (attempt 2's channels opening on a 64-slot host), a 65-member refusal before any seat, a refused lobby when channel slots are short, a parked channel restored when its attempt is funded, and the memory and time budget recorded in `docs/notes/big-factory.md` (section 8).
- **Decisions:** fourteen, D-s2bspec-1 to D-s2bspec-14 (section 11). Two markers, MT-61 and MT-62.

## 1. Sources

**The designer, first-hand** (Delving Bitcoin raw posts 1242/1, 1143/1 and 1143/16, fetched 2026-12-12; line numbers are of the raw post).

- Size is not given as a maximum. The one scale word is "several dozen clients" (1242/1:502), about the cost of a unilateral exit through a tree, not about signing. The worked examples use 8 clients (1242/1:281, :552).
- Signing is n-of-n: the timeout-sig-tree is "enforced by consensus signing of all participants" (1242/1:275). Every client of a node must sign it.
- Gathering parties is the scaling problem he names: "As the number of users sharing a single UTXO increases, the probability of one or more of them being offline increases. Thus, when scaling to large numbers of end-users, resilience against some of the end-users not being able to come online is a necessity" (1242/1:17); mobile clients can be woken by notifications, "nevertheless" may be offline (1242/1:18). Clients "need to come online on the specific times that the LSP is constructing the new factory" (1242/1:895). Of a large group that must be awoken: "the probability all of them come online is low enough that you could double or quadruple the size of that group with little impact" (1143/1:454-457). Leaves of arity 2 "can be updated with only three online participants" (1143/1:440). Section 5's model is this point in numbers.
- Grouping by uptime: "bin them according to what time of a 24-hour day they are most likely to be online" (1242/1:947); "group together clients with high uptime and put them into higher-arity nodes" (1242/1:974).
- Many factories at once: "a ladder of 9 ... factories" in his example, and with a 30-day active period "an LSP would then need to maintain 33 different factories at any time" (1242/1:868, :872). Moving members from a dying factory to a new one needs both factories' channels live together; that bears on the channel table (7.7, D-s2bspec-7).
- Co-signers may be the host's own: "the other participants could actually be sockpuppets of `L`. In that case, `L` can get a complete set of signatures for all versions" (1143/16:112-127). At 64 a failed attempt after release leaves the host holding a fully signed tree it may not fund; H11's new funding outpoint (every attempt spends the same input 0) is what keeps those trees mutually exclusive (section 4, K3), and k colluding seats are section 5's adversarial row.
- Nonce reuse: a client that reuses `R` "can leak a private key" (1242/1:406). His context is retained nonces for later signing; ours keeps secret nonces in memory only and never recreates one (`signing-round.md` 8), which is stricter and unchanged here.
- Order against the channel: the factory protocol "would need to pre-sign any offchain transactions *before* the `open_channel` message is sent" (1242/1:995). Our order (partial signatures, then the opening exchange, then the release) is unchanged at 64.
- **Silent:** message sizes, splitting, timeouts, memory, aggregation cost, and how many parties one round can gather. Those are ours.

**SuperScalar** (the upstream project; evidence only, `docs/design-2026-12/SOURCES.md`): 127 members as "the design maximum", tied to "128 MuSig2 signers" (saved copy of superscalar.win, 2026-12-06, as `05-member-cap.md` 2 cites it) [U]. BIP 327 has no such limit; our own check signed one root with 1,001 signers (`docs/notes/tree-scale-check.md`). The import's distribution builder refuses more than 230 members (`FACTORY_MAX_DIST_CLIENTS`, `GZ_PAYOUT_MAX_MEMBERS`, `tree.h:888`) [V].

**Ours:** `spec/signing-round.md` (draft 5 and its dated changes), `spec/messages.md` 5 and 7, `spec/journal.md` 7 and 9, `spec/terms.md` 4.1, 4.2, 4.2a, 7; `docs/full-scope/05-member-cap.md`; `docs/notes/big-factory.md`; plan draft 5 section 4 Slice 2b and its release-branch rules; register rows 19, 111, 117, 118, 180; the code on `main` at `ac7f794b`.

## 2. Today's engine, measured

### 2.1 Limits, where they are, and what they cost

| Limit | Value | Where | What it bounds | At 64 (design 2) |
|---|---|---|---|---|
| Participants, signers per item | 32 | `core/signing/include/gazpacho/signing.h:74-75`; asserted `signing.c:24` ("the bit masks are too small") | uint32_t bit masks: `have_nonce`, `have_psig`, `blamed`, `acked`, `excused`, `members_mask`, the `commit0` and retry hooks' `missing` and `blamed`, `gz_sign_kept_t.item_signers` | 65 |
| Items per round | 64 | `signing.h:76`; asserted ≤ 256 entries `signing.c:24` | `gz_sign_def_t.items[]` and every per-item array of `struct gz_sign_round` | 434 (498 with #215) |
| Engine's decoded participants | 32 | `round_msg.h:61` | `gz_rmsg_propose_t.parts[]` | 65 |
| Entries per message | 256 | `round_msg.h:63`; `messages.md` 7.3-7.6 | One party's items in one message | 13-18 per member: fits |
| Static tie to the tree | `items × 3 ≤ 800` | `core/node/internal.h:1060` | Assumes items are tree nodes | False under design 2 (items = nodes + payouts) |
| Items equal tree nodes | — | `core/node/exitslot.c:1058` (`n_nodes != n_items` refuses the exit plan); `core/node/zbgate.c:56` (`n_nodes = n_items`) | Both read every item as a tree node | Fail closed under design 2 today; must read the tree prefix (items 0 .. T − 1, `core/tree/propose.c:102-105`) |
| Exit engine's step | `XS_STEP_ACTIONS` = 4·I + 28; `XS_STEP_BYTES` 64 KiB ("a plan record of 64 nodes") | `core/node/internal.h:1058-1059`, times `GZ_NODE_EXIT_SLOTS` (4) | One exit engine's sends per node call | Keyed to I = 512: 8,304 actions for the four engines [M]; keyed to T_max = 191: 3,168 (7.2) |
| The node's action list | 3,008 actions; 4,718,592 bytes when measured for this pass (5,242,880 since 2026-12-27, pull request #421: the journaled ladders and a member's leaving brought a test build's need to 4,749,250; then 4,096 actions and 6,291,456 bytes, when a channel's resend set was given room for five revoked commitments, `spec/channel.md` 10.3b rule 8: a test build's need 3,457 and 5,443,522; then 6,815,744 bytes, merged with the host recovery's step, 2026-12-30: a test build's need 3,649 and 6,336,674; then 7,340,032 bytes, merged with a member's exits changed to another attempt, #451, and the host's recovery in the node, #449, 2026-12-31: a test build's need 3,649 and 6,881,185, 6.25 % free, D-fix427s-1; the figures of this row and of 7.7 are the pass's own and were not measured again) | `GZ_NODE_LIST_ACTIONS`, `GZ_NODE_LIST_BYTES`, `node.h:104-105`; asserted `composite.c:42-43` against every part's worst step | One node call's sends (the embedder allocates the buffer) | Needs 2,587 / 2,635 actions and 4,179,298 / 4,615,682 bytes today (normal / test build) [M]; 8,018 / 8,066 and 10,295,490 / 10,731,874 at 64 (7.7) |
| Lobby seats | 32 | `core/lobby/include/gazpacho/lobby.h:69`; `SLOT_MAX_SEATS` `internal.h:650` | target + standbys | 64 + standbys |
| Connections | 64 | `GZ_NODE_MAX_CONNS`, `GZ_LOBBY_MAX_CONNS` (asserted equal, `internal.h:705`) | Peers at once, 16 of them unseated | seats + 16 |
| Channels per node | **4** | `GZ_NODE_MAX_CHANNELS`, `internal.h:258` ("smaller until the opening (SL2-B9) ... set the real number"); the signer binds `GZ_SG_CH_MAX` 16 | The host's live channels, across all its factories. **Checked at `cmd_open` (`chanpart.c:2727`, 409 `too_many_channels`), after partial signatures**, not at the open | 64 per factory |
| The channel part's step and watches | 760 actions, 1,032,344 bytes; 264 watches | `CHP_PART_STEP_*`, `CHP_MAX_WATCHES == GZ_NODE_CHAN_WATCHES` (`internal.h:272`), each with terms in `GZ_NODE_MAX_CHANNELS` | One node call's channel sends; the chain port's watch table | 4,060 actions, 6,510,584 bytes, 4,224 watches at 64 channels [M] |
| Host exit watches | 191 | `GZ_NODE_EXIT_HOST_WATCHES`, `node.h:515` | Outpoints per factory | 2T + 2P − 1 = 511 (tree only, the static assert's formula); about 830 with design 2's payouts (7.7) |
| The host's step | 2 MiB, less 128 KiB (1,966,080 bytes) | `SG_MAX_STEP_BYTES`, `internal.h:244`; checked at sign-begin, `signslot.c:1048`, counting tree nodes only | One step's sends | 1.48 MB at [8]; 2.29 MB for a binary-only shape |
| Journal `round_started` items | 1 to 256 | `journal.md` 9; field 12 in `signing.h` | The host lists every item it sends nonces for | 434-510 |
| Work areas | 512 bytes (small records); the exposure record's bound (large records) | `GZ_SIGN_WORK_REC2`, `GZ_SIGN_WORK_RECORDS`, `signing.h:166` | `round_started` and the rest; `exposure`, `round_signed` | `round_started` 2,169 bytes at 512 items; `round_signed` 37,206, above the exposure record once that is bounded by I_m (7.6) |

### 2.2 Memory, measured

Method [M]: a short C program (`docs/notes/s2b-measure/sizes.c`) that includes `gazpacho/signing.h` and prints `sizeof`, built with gcc-13 against the pinned secp256k1-zkp headers; then the same with a copy of the header whose three constants are set to 65, 65 and 512.

| Structure | Today (32, 32, 64) | Constants raised (65, 65, 512) |
|---|---|---|
| `gz_sign_t` (the whole engine, one per node) | 7,602,072 | **72,603,056** |
| `struct gz_sign_round` (one of 8 slots, and `pending`) | 490,880 | 6,530,232 |
| `gz_sign_def_t` (in every round, and `scratch_def`) | 58,176 | 455,168 |
| `gz_sign_item_t` | 840 | 872 (its signer list grows with P) |
| `gz_sign_kept_t` (one of 64) | 5,888 | 37,888 |
| `GZ_SIGN_MAX_MSG` (the engine's scratch message; `scratch` and `work_env`) | 266,726 | 4,329,574 |
| `GZ_SIGN_MAX_NONCES_MSG` | 8,678 | 68,710 (above one envelope) |
| `GZ_SIGN_REC_EXPOSURE_MAX` (and today `GZ_SIGN_WORK_RECORDS`) | 17,452 | 80,172 |

The secp256k1-zkp objects held per item: key-aggregation cache 197 bytes, session 133, secret nonce 132, partial signature 36 [M].

**Where the bytes go.** A round holds `nonce[items][signers][66]`, `nonce_sig[...][64]` and `psig[...][32]`: 162 bytes for every (item, signer) pair, used or not. At 64 members only 1,394 of 32,370 pairs exist (4.3%), because most items are signed by the host and one to eight members [I, section 3]. `gz_sign_t` holds nine such rounds (eight slots and `pending`, where "a round is checked here before it takes a slot", `signing.h:606`), `scratch_def`, `prop`, the 64 kept rounds, two message buffers and the work area.

The channel part [M, `docs/notes/s2b-measure/budget.c` on `core/node/internal.h`]: `chp_t` is 9,110,056 bytes at 4 channels and 128,176,456 at 64; one `chp_chan_t` is 1,941,104. Member processes measured 42 MB RSS each at 16 and 23 members (`big-factory.md`, "Memory").

## 3. What a 64-member round holds

The model (`docs/notes/s2b-measure/model.py`) applies `terms.md` 4.2's split rule and `exit.md` 3.1's payout set: a distribution transaction on the funding output, a payout on every tree output into a child tree transaction except the leaf kickoff's output into its leaf transaction (that one too under #215), a channel payout and a spare payout per member (spare rule 1 keeps a 799-sat spare with its payout, `terms.md` 4.2a option (b)). Message sizes are `messages.md` 7.3-7.6's entry sizes plus a 102-byte envelope allowance and the 67-byte signature record. The model reproduces `05-member-cap.md`'s 434 items at 64 and 843 items and 2,492 slots at 127 [I].

| Members, shape | Tree T | Items (with #215) | Signer slots (with #215) | Deepest member: items, slots | `round_nonces` | `round_all_nonces` to the deepest | All `round_all_nonces` of one attempt | `round_propose` (8 KB funding) |
|---|---|---|---|---|---|---|---|---|
| 16, [4] | 45 | 106 (122) | 282 (314) | 11, 60 | 1,576 | 7,968 | 127,488 | 12,759 |
| 23, [8] | 62 | 147 (170) | 382 (428) | 11, 72 | 1,576 | 9,528 | 211,496 | 14,208 |
| 32, [8] | 89 | 210 (242) | 562 (626) | 11, 92 | 1,576 | 12,128 | 388,096 | 16,071 |
| **64, [8]** | **185** | **434 (498)** | **1,266 (1,394)** | **13, 174** (14, 176) | **1,844** | **22,800** (23,066) | **1,459,200** (1,476,224) | **22,695** |
| 65, [8] | 188 | 441 (506) | 1,290 (1,420) | 15, 188 | 2,112 | 24,632 | 1,504,904 | 22,902 |
| 127, [8, 4] (reference) | 358 | 843 (970) | 2,492 (2,746) | 13, 316 | 1,844 | 41,260 | 5,234,548 | 35,736 |

**Every shape the terms allow at 64** (`terms.md` 4.1: no interior level, or one or two levels of width 4 to 15; 55 valid shapes; `shapes.py`) [I]:

| | Least | Most |
|---|---|---|
| Items, without / with #215 | 338 / 402 ([4, 15]) | 446 / **510** (no interior level, binary all the way) |
| Tree transactions T | — | 191 (binary) |
| Signer slots, with #215 | 1,058 | 1,662 |
| A member's own items, with #215 | 12 | 18 |
| `round_all_nonces` to the deepest, with #215 | 23,834 | 36,090 |
| The host's step (all `round_all_nonces`), with #215 | 1,481,024 | **2,309,760** |

So **512 items and 2,048 slots** cover every shape at 64 members with #215's payouts, a member signs at most 18 items, the tree has at most 191 transactions, and every member message fits one envelope. Only the host's step can pass its bound (`SG_MAX_STEP_BYTES`), for the deepest shapes; M2 must refuse those at the open (D-s2bspec-4). Each count is monotone in the member count for every shape (checked n = 3 to 65 by review A), so checking at the target covers every smaller attempt of the lobby.

## 4. The round's structure at 64

**Unchanged.** One creation tier; ten steps: propose, check, nonces, distribute, verify and sign, verify, the opening exchange for commitment 0 (design 2), result, accept, acknowledge (`signing-round.md` 5, 6). Each step is one message each way per member; the host waits for the slowest member of each step. One timing change: the opening exchange gets its own deadline instead of sharing the partial-signature step's (7.10).

**Row 118 re-checked at 64: one tier stays right.** Tiers by depth would add one round trip per level (5 at 64) and wait for the slowest member five times, for no safety gain: nothing is at stake until the funding is buried, and the host funds last (H1). The designer's own order (pre-sign everything before `open_channel`, 1242/1:995) is one batch. No change.

**What the host does per attempt** (with #215, shape [8]) [I]:

| Step | Host receives | Host sends | Host CPU |
|---|---|---|---|
| Propose | — | 64 × 22.7 KB = 1.45 MB | 64 BIP 340 signatures |
| Nonces | 64 × ≤ 1,978 B | — | 896 nonce-signature checks |
| Distribute | — | 1,476,224 B in one step | — |
| Partials | 64 × ≤ 1,121 B | — | 896 partial-signature checks; 498 nonce aggregations and session setups |
| Opening exchange (design 2) | 64 commitment-0 exchanges | | 64 channels' commitment 0 (`channel.md` 8), each with signer calls and a member round trip; timed apart in the regtest (8.3) |
| Result | — | 64 × ≤ 1,121 B | 498 aggregations and final BIP 340 verifications |
| Complete, ack | 64 acks | 64 completes | 128 signatures |

A member at 64 does what it did at 23 plus two or three items: 14 nonces, about 162 nonce-signature checks, 14 partial signatures.

**Where the round can now break** (kill points; section 8 says where each is tested). "Every member" means every member of the attempt; "release" means the host sending its first `round_tier_result`.

| # | Who stops, when | What each side holds | Expected outcome |
|---|---|---|---|
| K1 | A member, after saving the proposal, before its nonces leave | Its `round_started` only | Host's nonce deadline; the member is left out; the next attempt reuses the outpoint (no partial signature left anyone) |
| K2 | A member, after its nonces, before `round_all_nonces` | Nonces sent, none signed | As K1; on restart the member answers the round only with `round_abort` (S2) |
| K3 | A member, after its partial signatures, before its commitment 0 | Every member: an exposure record (C7) for attempt 1 | Host lacks that commitment 0 and releases nothing (G2); the attempt fails at the commitment-0 deadline; the next attempt is on a **new funding outpoint** spending the old input 0 (H11), without the member, with fresh nonces and the limits checked again for 63; each side parks its attempt-1 channels (7.11: the 63 members who finished the opening exchange and the host's 63), so attempt 2's 63 channels open in the freed slots; **every member's** attempt-1 round (the 63 and the stopped one) becomes Unfinished, then Dead when the new funding is buried, and each member's unresolved count returns to 0, and every parked attempt-1 channel is erased. The host holds partials enough for a signed attempt-1 tree; input 0 makes it unfundable once the new funding is buried (1143/16:112-127) |
| K4 | A member, after commitment 0, before the result, and back before the ack deadline | Exposure, commitment 0 | The host releases (every commitment 0 is stored); after restart the member's `round_status_request` gets the saved result; it acks; the factory goes Live with all 64 |
| K4b | A member, after the release, before its ack, and not back before the ack deadline | Every other member: its signed path and its ack; the stopped member: maybe the result, no ack | H1: the host does not fund. The attempt fails after release; every attempt-1 channel is parked on both sides (7.11); the next is on a new outpoint spending the old input 0, without the member, its channels in the freed slots. **Every acked member's** attempt-1 round, Awaiting funding, ends Dead when the new funding is buried; the stopped member's ends Dead too (Unfinished or Awaiting funding before it); unresolved counts return to 0; parked channels erased |
| K5 | A member, after its ack, before burial | Ack, its own signed path (the finals of its items and its payouts) | Restart; funding buried; Live |
| K6 | The host, after every partial signature, before release | Every member: partials sent, an exposure record | H13: a new attempt on a new outpoint; the restarted host parks every attempt-1 channel before the new sign-begin (7.11), members park theirs when they take the new proposal; **every member's** old round is Unfinished, then Dead at the new burial |
| K6b | The host, after sending some `round_tier_result`s, before every ack | Some members: the result, perhaps an ack; the rest: an exposure record | H13 (`signing-round.md` 6: "on a new funding outpoint if any partial signature had been released"): a new attempt spending the old input 0, with attempt 1's channels parked on both sides. Every member's attempt-1 round, whatever state it reached, ends Dead at the new burial; no attempt-1 funding is ever broadcast |
| K6c | The host, after every ack, before the funding broadcast | Every member: Awaiting funding | The boundary with K7 is the host's journal: if its funding broadcast was not saved, H13 applies as in K6b (a new attempt; every member's attempt-1 round ends Dead at that burial; attempt 1's funding is never broadcast); if it was saved, K7's outcome. No other end state is acceptable, and no coin of the host's moves except through one funding transaction |
| K7 | The host, after broadcasting the funding, before burial | Every ack | Restart; the funding engine follows the saved funding; Live |

K3 is the 64-member case of plan draft 5's "one dropping mid-round": the new attempt has fresh nonces, a new round identifier, 63 members, and its limits checked again at the proposal. K4b is the costliest likely failure at 64 (section 5): 63 members carry a C7 entry and a funding deadline for an outpoint that will not be funded, and it exercises C7, C11 and H11 together.

## 5. Timeouts, attempts and the creation cap

**Step timeout.** The terms allow 60,000 to 600,000 ms (`terms.md` 3, term 22); the host uses it for `nonces_due_ms` and `sigs_due_ms` (`signslot.c:1044-1045`). Nothing in a 64-member step's sending needs more: the host's largest send (1.48 MB) takes about 1.5 s at 1 MB/s [I]. **Recommended: no change to the range** (D-s2bspec-5). The commitment-0 phase is the one step whose length grows with the count (64 opening exchanges with signer calls), and it shares the partials' deadline today (`signing.c:2122-2130`, `:2608-2614`: with every partial in and a commitment 0 missing, the host fails the round at the step's deadline and blames the members whose commitment 0 is not stored). 7.10 gives it its own deadline; the regtest asserts it takes at most 25% of `step_timeout` and records it.

**Attempts** [I, `docs/notes/s2b-measure/attempts.py`, 20,000 rounds per row, seed 7]. Each attempt has four steps where a member can fail, each independently with probability q: the nonces (nothing released; the next attempt reuses the outpoint), then the partial signatures, the commitment 0 and the ack, all three after the partials have left: a failure there moves to a new outpoint and adds one unresolved creation for every member of the attempt (C7). Failed members are left out of every later attempt of the lobby. A lobby whose members hold 16 unresolved creations refuses the next attempt (reason 129).

| Members | q per step | Attempts, mean | Attempts after a release, mean | Most after a release seen (16 is the model's stop at the cap) | Cap of 16 reached | Members at the end: median, 5th percentile |
|---|---|---|---|---|---|---|
| 23 | 1% | 2.35 | 0.88 | 9 | 0 | 22, 17 |
| 64 | 0.5% | 3.40 | 1.51 | 16 | 0.01% | 62, 53 |
| 64 | 1% | 8.42 | 3.87 | 16 | 0.46% | 53, 34 |
| 64 | 2% | 18.42 | 6.94 | 16 | 1.67% | 28, 13 |

**Adversarial: k colluding seats** (q = 0 for the rest). Each seat signs its partials, then withholds its commitment 0 or its ack, one seat per attempt (the costliest order for the honest members). Each forces exactly one attempt after release: k + 1 attempts, k after a release, and **k = 16 reaches the cap every time** (the model's rows k = 1, 4, 8, 15, 16 give exactly that). A blamed key is barred from the lobby for its life (today a blamed member sits out the next check only and is then free again, `core/lobby/host.c:438`, `:503`; 2b makes the bar last the lobby's life, as the model assumes, and tests it). Today's skip list holds `GZ_LOBBY_MAX_SEATS` keys and overwrites entry 0 when full (`host.c:446`), which would un-bar the oldest key; the bar gets its own list of 256 keys a lobby (8.4 KB), and a lobby whose list is full gives no new seat (it goes on with the seats it has, or ends at the budget), never an overwrite. The bar is per lobby: a member that was honestly offline may join a later lobby under the same key. So each forced attempt costs the attacker a seat, that is a joining step under a new key; no money moves and the lobby fails closed.

**A common overrun** (the commitment-0 phase, or the network, too slow for the whole attempt, with probability o per attempt; it blames the members not yet stored, modelled as 10% of the remaining): o = 0.1 gives 1.11 attempts and 0.11 after a release; o = 0.5 gives 2.0 and 1.0 (worst 12); **o = 1.0 gives 17 attempts, every one after a release, and the cap**. A systematic overrun is the one ordinary cause that drives a lobby into row 180's cap; hence 7.10's own deadline and 8.3's 25% assertion.

**Budget.** A failed attempt costs about one step timeout (the step that waits out its deadline) plus the earlier steps' seconds; one that fails at the commitment-0 deadline costs up to two (7.10). At 1% per member per step a 64-member round needs 8.4 attempts on average, about 9 to 10 minutes at a 60-second step timeout; at 2%, 18.4 attempts and about 20 minutes, and the round shrinks to about 28 members. **A host offering 64 should set a signing budget of about 60 minutes** [I]: it covers the 2% mean with room, and a lobby on track to pass it is better served by standbys and uptime grouping (1242/1:947, 1143/1:454-457) than by a longer budget.

**Row 180, the 17th-creation cap, re-checked at 64.** A member holds at most 16 unresolved creations of one lobby (`GZ_SIGN_ARCHIVE_MAX`, C7). Above: reached in 0.46% of 64-member rounds at 1% failure per step, 1.67% at 2%, always by 16 colluding seats or a systematic overrun. The cap stays at 16; a lobby that reaches it refuses the attempt (reason 129), fail closed (D-s2bspec-6).

## 6. Aggregation and verification cost

Method [M]: `docs/notes/s2b-measure/bench.md` (a C program kept as text), against the pinned secp256k1-zkp static library (`-O2`), test keys, timing key aggregation, nonce generation, nonce aggregation, session setup, partial signing, partial-signature verification, partial-signature aggregation and BIP 340 verification at n signers; run through the server's heavy-run gate so that other jobs do not inflate it. Partial verification runs one untimed pass over every signer first, then 50 timed repetitions (the first draft timed one pass, and its falling column, 192 µs at n = 2 to 88 µs at 129, was warm-up).

Results (microseconds per call; 50 repetitions, one signer set; secp256k1-zkp at the pinned commit):

| Signers n | Key aggregation | Nonce generation | Nonce aggregation | Session setup | Partial sign | Partial verify | Partial aggregation | BIP 340 verify |
|---|---|---|---|---|---|---|---|---|
| 2 | 89.4 | 78.6 | 8.8 | 67.1 | 2.4 | 89.5 | 0.1 | 50.2 |
| 3 | 106.1 | 74.4 | 7.8 | 54.1 | 1.6 | 91.8 | 0.1 | 50.1 |
| 5 | 227.9 | 70.4 | 8.8 | 53.2 | 1.6 | 85.1 | 0.2 | 46.2 |
| 9 | 348.0 | 83.6 | 11.1 | 54.3 | 1.4 | 87.6 | 0.3 | 55.5 |
| 65 | 2,779.1 | 63.0 | 44.5 | 51.3 | 1.1 | 87.8 | 1.4 | 46.6 |
| 129 | 5,447.1 | 62.8 | 84.8 | 50.7 | 1.2 | 88.9 | 2.7 | 47.0 |

Key aggregation costs about 43 microseconds per key and is the only operation that grows with the signer count; partial verification (about 88 µs) and BIP 340 verification do not grow. **Partial-signature aggregation is negligible**: 1.4 microseconds for 65 partial signatures.

**The host's CPU per attempt at 64** (shape [8], with #215) [I, from the table]: key aggregation over all 1,394 slots about 60 ms; 896 nonce-signature checks 44 ms; 498 own nonces 33 ms; 498 nonce aggregations and session setups 32 ms; 896 partial verifications about 79 ms; 498 final verifications 24 ms: **about 0.27 s**. A member's share is under 20 ms beyond rebuilding the tree, which `big-factory.md` measured at 0.35 s for every key of a 358-transaction tree in one process. CPU is not what limits a 64-member round; gathering the members is (section 5).

## 7. Changes, one by one

### 7.1 Sets: 256-bit participant sets

Every uint32_t participant mask becomes a 32-byte set type with `set`, `has`, `count` and `and-not`, the same width as `exit_plan`'s owed bitmap and `GZ_TREE_MAX_MEMBERS` (256) [P]. Touched: `struct gz_sign_round` (`have_nonce`, `have_psig` per item become per-slot bits, section 7.3; `blamed`, `acked`, `excused`), `gz_sign_kept_t` (`blamed`, `acked`, `excused`, `item_signers`), `gz_sign_retry_in_t.blamed`, the `commit0` hook's `missing`, `gz_sign_partials_missing`, `members_mask` and `members_missing` in `signing.c`, `round_ended` field 8 (`blamed`, u32 today: becomes up to 32 bytes, section 7.6), the node's `closeslot.c` `ready` and `answered`, `fundslot.c:208`'s `acked`, and the lobby host's seat masks. A grep for `uint32_t` in those files is the checklist; a unit test sets participant 64 and 255 in every set and asserts it survives save and start.

### 7.2 Ceilings from one build constant, and the static-assert split

Every ceiling derives from one build constant, **`GZ_SIGN_MAX_MEMBERS` (N, default 64)**, so that the release build can set a smaller one (7.9) and nothing drifts [P]:

| Ceiling | Formula | At N = 64 | Replaces | Why this formula |
|---|---|---|---|---|
| `GZ_SIGN_MAX_PARTICIPANTS` (P) | N + 1 | 65 | 32 | Host + N members. One constant, also the signer ceiling of an item |
| `GZ_SIGN_MAX_TREE` (T_max, new) | 3N − 1 | 191 | `GZ_SIGN_MAX_ITEMS` wherever the node means tree transactions | The binary shape is the largest tree (`terms.md` 4.1; section 3) |
| `GZ_SIGN_MAX_ITEMS` (I) | 8N | 512 | 64 | Items ≤ T + payouts ≤ 2T + 2n ≤ 8n − 2; at 64 the largest shape has 510 (section 3) |
| `GZ_SIGN_MAX_SLOTS` (S, new) | 32N | 2,048 | items × signers | ≥ 8N + N(2⌈log2 N⌉ + 6) for N ≤ 512 (the host on every item, each member on its path); the largest shape at 64 has 1,662 |
| `GZ_SIGN_MAX_OWN_ITEMS` (I_m, new) | 32 | 32 | items, for a member's own messages | A member signs at most 2⌈log2 n⌉ + 6 (18 at 64); 32 covers every N up to 8,192 |

`signing.c:24`'s one assertion splits into four, each with its own message:
1. `GZ_SIGN_MAX_OWN_ITEMS <= GZ_RMSG_MAX_ENTRIES`: one party's items fit one message's entry list (256);
2. `GZ_SIGN_MAX_PARTICIPANTS <= 256`: participant sets are 256 bits;
3. `GZ_SIGN_MAX_ITEMS <= 65535`: `n_items` stays a u16;
4. `GZ_SIGN_ARCHIVE_MAX <= GZ_RMSG_MAX_ENTRIES`, as today.

`GZ_RMSG_MAX_PARTICIPANTS` (`round_msg.h:61`) becomes P. The host signs every item but sends no `round_nonces`; its nonces travel inside `round_all_nonces`, per member, so `GZ_SIGN_MAX_ITEMS` no longer has to fit one message. A member's own item count is checked against `GZ_SIGN_MAX_OWN_ITEMS` when its builder returns (reason 9).

**The node's uses, keyed one by one** [V, a grep for `GZ_SIGN_MAX_` under `core/node` at `ac7f794b`]. Each use is restated in the ceiling it means; the code PR re-greps and the list must come out the same:

| Use | Today keyed to | Becomes |
|---|---|---|
| `internal.h:1058-1059` `XS_STEP_ACTIONS` (4·I + 28) and `XS_STEP_BYTES` (64 KiB, "a plan record of 64 nodes ... 3 × 64 inputs") | I, and 64 by hand | T_max: 4·T_max + 28 actions; T_max KiB (191 KiB). Measured: the four exit engines need 3,168 actions, not 8,304 |
| `internal.h:1060` `GZ_SIGN_MAX_ITEMS * 3u <= GZ_TREE_MAX_NODES` | I | "a signed tree's nodes fit the exit engine": T_max ≤ `GZ_TREE_MAX_NODES`; the tree prefix of a design-2 round (items 0 .. T − 1, `propose.c:102-105`) is checked where the exit plan is made |
| `internal.h:1061` exit watches, 2·I + 2·P − 1 ≤ `GZ_NODE_EXIT_HOST_WATCHES` | I, P | 2·T_max + 2·P − 1 = 511, plus design 2's payouts (7.7) |
| `internal.h:1106-1107` `xs_hmem.sigs[GZ_SIGN_MAX_ITEMS][64]` | I | T_max: about 1,444,072 bytes per `xs_hmem` [I] (1,416,224 today; 1,464,616 measured at P = 65 with `sigs` keyed to I, less 321 × 64) |
| `internal.h:1028-1030`, `:1054`, `:1076` (the exit hold's member keys and counts) | P | P (unchanged meaning) |
| `exitslot.c:951`, `:1048`, `:1053`, `:1058` | I (`n_nodes != n_items`) | T_max for nodes; the tree prefix compared, payouts after it |
| `zbgate.c:54`, `:60` | I (`n_nodes = n_items`) | T_max, `n_nodes` from the tree |
| `fundslot.c:208` `acked[P]`, `ok[GZ_SIGN_MAX_ITEMS]` | P, I | `acked` from a participant set (7.1); `ok` stays over I: H1 checks a final for every item, payouts included (`:217`) |
| `chanpart.c:337` | P | P |
| `internal.h:243`, `:455`, `:1453`; `node.h:509` | P, I | as named in the code; each keeps the ceiling it means, re-checked against section 3 |
| `signslot.c:362`, `:363`, `:387`, `:528`, `:558`, `:567`, `:826`, `:980` | P, I | P and I (the signing slot holds a whole round) |
| `closeslot.c:74-76`, `:103`, `:106`, `:107`, `:112`, `:340`, `:803`, `:804`, `:1074`, `:1096`, `:1683`, `:1685` | P, I | P and I; the masks among them become participant sets (7.1) |
| `lobbyslot.c:294`, `:317` | P (M2's cap) | P, through 7.5's limits check |

`exitslot.c:1058` and `zbgate.c:56` belong to SL2-B9's design-2 round in the node; 2b states the rule they follow and re-keys their bounds.

### 7.3 Memory: a sparse slot pool, static

[P, D-s2bspec-2] A round keeps:
- per item (I = 512): its definition (`gz_sign_item_t`, 872 bytes measured, the unsigned transaction dominating), cache, digest, tweak, session, final signature, secret nonce and serial (about 600 bytes), and `first_slot`, a u16 index into the round's slot table;
- per slot (S = 2,048): participant index, public nonce (66), nonce signature (64), partial signature (32), two flag bits: about 164 bytes;
- the proposal (bounded by the formula of 7.4, 22,729 bytes at 65 participants), and a member's own saved messages, bounded by `GZ_SIGN_MAX_OWN_ITEMS`.

Slots are laid out item by item, in the item's signer order, when the builder's definition is accepted; `first_slot[i] + k` is signer k of item i. A round whose slots would pass S is refused before any nonce (reason 9; M2 has already refused such terms at the open, 7.5).

Estimated sizes [I, from the measured parts]:

| Part | Size |
|---|---|
| One round: definitions 446 KB (512 × 872), per-item crypto state 308 KB, slots 336 KB, messages | about 1.12 MB |
| Nine rounds (eight slots and `pending`) | 10.08 MB |
| `scratch_def` (a `gz_sign_def_t`: 512 × 872 + header) | 0.46 MB |
| `scratch` and `work_env` (`GZ_SIGN_MAX_MSG` each, 270,694, 7.4) | 0.54 MB |
| `work_records` (`round_signed` at I, 37,206, 7.6) | 0.04 MB |
| The 64 kept rounds (finals of 512 items, 256-bit item signer sets) | 3.28 MB |
| The rest, unchanged (the exposure set, `prop` and the engine's own state): 7,602,072 − 9 × 490,880 − 64 × 5,888 − 58,176 − 2 × 266,726 − 17,452, measured; `prop` grows by about 4 KB for 33 more participants | 2.20 MB |
| **Total** | **about 16.6 MB** |

Against 7.6 MB today and 72.6 MB for the constants raised as they stand. The code PR states the measured figure in `big-factory.md` with the same `sizeof` method, and MEM's bound is set from it (8.1). Not in this figure: the node's action list (the embedder's buffer, 10.5 MiB at 64, 7.7), the channel table (7.7) and the parked table (1 MiB on a host, 128 KB on a member, 7.11).

`GZ_SIGN_MAX_MSG`, the scratch for the largest message the engine builds (a host's `round_all_nonces` to one member), becomes `38 + 64 + GZ_SIGN_MAX_OWN_ITEMS × 6 + 130 × GZ_SIGN_MAX_OWN_ITEMS × GZ_SIGN_MAX_PARTICIPANTS` = 270,694 bytes, about today's 266,726.

### 7.4 Message bounds as formulas

Every bound in `signing.h` is written in the ceilings, P = 65, I = 512, S = 2,048, I_m = 32 [P]:

| Bound | Formula | At the ceilings | Limit it must meet |
|---|---|---|---|
| `GZ_SIGN_MAX_PROPOSAL` | 38 + 1,024 + 8,192 + 130·P + (16 + 4 + 43·P + 34·P) | 22,729 | 1 MiB (the host may split, `messages.md` 5) |
| `GZ_SIGN_MAX_NONCES_MSG` | 38 + 64 + 134·I_m | 4,390 | 65,495 (members never split) |
| `GZ_SIGN_MAX_LIST68_MSG` (partials, results) | 38 + 64 + 68·I_m + 67 | 2,345 | 65,495 |
| `GZ_SIGN_MAX_MSG` (all nonces to one member) | 38 + 64 + 6·I_m + 130·I_m·P | 270,694 | 1 MiB; one envelope (65,495) is M2's per-lobby check (7.5) |
| A tier result's finals saved by the host | 68·I | 34,816 | The journal's 8 MiB entry |

A member's actual messages are far below these (section 3). Each bound gets a static assertion against its limit. The host's own split path is the transport's (`ports/net/peers.h:145`: "only the host splits"); at 64 no round message uses it, because M2 refuses a lobby whose largest `round_all_nonces` to one member would pass one envelope (7.5), and section 8.1's size test asserts it for every allowed shape.

### 7.5 M2 at the open: one limits check

[P, D-s2bspec-4] `gz_terms_check_tree_size(t, max_nodes)` (`core/tree/terms.c:252`) becomes `gz_terms_check_round_size(t, limits)`, called where M2 is called today (`core/lobby/fit.c:95` for the host, `core/lobby/member.c:387` for a member; the cap comes from `core/node/lobbyslot.c:294`, `:317`). For the target's tree it computes and compares:
- participants: target + 1 ≤ P;
- tree transactions ≤ T_max;
- items: tree transactions + payouts (+ the kickoff payouts under #215) ≤ I, the count of `05-member-cap.md` 3.2, which balance-gate item **B0-2** lands first;
- signer slots ≤ S;
- the most items any one member signs ≤ I_m;
- the largest `round_all_nonces` to one member (38 + 64 + 6·k + 130·(that member's slots), for the member with the most) ≤ 65,495, one envelope;
- the host's step bytes (every member's `round_all_nonces`) ≤ `SG_MAX_STEP_BYTES` − 128 KiB, by the formula `signslot.c:945` uses today, extended with the payouts.

The host also checks one thing that is its own, not the terms': **free channel slots** (D-s2bspec-7). At the open, the host's free channel slots, less those reserved by its other lobbies, must be ≥ the target; at the freeze the host reserves target slots for the lobby, **for the lobby's life**, not for one attempt: an attempt's channels open inside the reservation, a failed attempt's channels are parked and their slots return to it (7.11), and a restored attempt's channels come back into it. The reservation ends when the factory goes Live (its channels keep their slots and the rest of the reservation is freed) or when the lobby ends without a factory. Sign-begin (`signslot.c:1048`'s place) checks that the lobby's reservation is whole: target slots, live channels of the lobby's earlier attempts none (they are parked).

**The member's free slot.** A member's M2, on receipt of the lobby, also checks that its channel table has a slot free and not reserved by another of its lobbies; it reserves one slot per lobby at the freeze, on the same terms as the host (for the lobby's life; a failed attempt's channel parked, 7.11). A member already holding 4 live channels or reservations refuses the lobby before any seat (`409 too_many_channels`). Without this, a member in 4 factories would fail its own `cmd_open` after its partials, on its first attempt. A lobby that fails it is refused before any seat (`409 too_many_channels`, the reason `cmd_open` uses today), so the open can never pass a lobby whose opening exchange will fail after release.

A host refuses its own terms (`400 bad_terms`), and a member refuses the lobby on receipt, before any seat and before any coin moves, as M2 does today. `signslot.c:1048`'s check stays as a second, independent refusal. M2 runs again at every attempt's proposal for the attempt's members (the "limits re-checked" of plan draft 5), and the host logs the check with the participant count, which 8.3's K3 asserts.

### 7.6 Journal bounds

[P] Every Round-area bound in `signing.h:151-166` is restated in the ceilings:
- `round_started` field 12 (item indices, u32 each): 1 to I (`journal.md` 9 says 1 to 256); the record grows to 2,169 bytes at I = 512, so `GZ_SIGN_WORK_REC2` becomes a formula (≥ `GZ_SIGN_REC_STARTED_MAX`) instead of 512;
- `exposure` field 12 (72 bytes per own item) and field 16: in I_m, not I (a member saves only its own items);
- `round_signed` field 6 (68 bytes per final): in I;
- **`GZ_SIGN_WORK_RECORDS` becomes the largest of the large records**, max(`GZ_SIGN_REC_EXPOSURE_MAX`, `GZ_SIGN_REC_SIGNED_MAX`, any other record built in that area), not `GZ_SIGN_REC_EXPOSURE_MAX` alone: once the exposure record is bounded by I_m (about 13 KB), `round_signed` at I (37,206 bytes) is the largest, and `signing.c:15-18`'s assertion holds only with the maximum;
- `round_ended` field 8 (blamed): a participant set of up to 32 bytes; a start reads the old u32 form as the first 32 bits, so a journal written before 2b still starts.

Nothing approaches `journal.md` 7's 8 MiB entry: the host's largest batch at 64 is the tier result plus 64 saved results and completes, about 34.8 KB + 64 × (1,121 + 233) ≈ 121 KB [I].

### 7.7 Lobby seats, connections, channels, exit watches, the node's step budgets

[P, D-s2bspec-7]
- `GZ_LOBBY_MAX_SEATS` and `SLOT_MAX_SEATS`: 32 → 80 (64 + 16 standbys). The static assertions allow it: a `start_sent` list of 80 × 419 bytes fits its 16-bit length (`act.c:34`, at most 156 seats), and 88 × (record + 8) = 2.96 MB stays under the lobby's 8 MiB (`act.c:38`, at most 137 seats) [V, arithmetic on `lobby.h:76`, `:103`].
- `GZ_NODE_MAX_CONNS` and `GZ_LOBBY_MAX_CONNS`: 64 → 96 (80 seats + 16 unseated).
- `GZ_NODE_EXIT_HOST_WATCHES`: 191 → at least the static assert's formula at the ceilings, 2·T_max + 2·P − 1 = 2·191 + 2·65 − 1 = **511** (tree outputs). Design 2 adds the payout and distribution outputs a host exit watches: at most T_max + 2n = 319 more, so **about 830**. The final figure and its assert are SL2-B9's (its design-2 exit engine), which 2b hands over explicitly; 2b's ceilings must not land before it is stated.
- **`GZ_NODE_MAX_CHANNELS`: 4 → 64 on the host, kept at 4 on a member.** One channel slot is 1.94 MB today; 64 static slots are 128.2 MB [M] in every process, member processes included. Recommended: the channel table becomes caller-allocated memory like `sign_mem` and `exit_mem` (`node.h` `gz_node_sign_size`, `gz_node_exit_size`), sized by role: 64 slots for a host, 4 for a member, so a member process does not carry the host's table. Why one slot is 1.94 MB is measured in the code PR (the HTLC tables, the penalty entries and the engine state), and shrinking it is a separate FAST/SAFE item. The signer's `GZ_SG_CH_MAX` (16) rises to 64 with it.
- **Stage A's channel limit, stated:** the host's live channels and reservations across all its factories are at most 64; parked channels of failed attempts (7.11) count neither here nor in a member's 4. So a host runs one live 64-member factory, or several whose members sum to at most 64, and 7.5's reservation refuses a lobby that would pass it, before any seat. The designer's ladder (1242/1:868, :872: 9 to 33 factories alive) needs more; the table is resized for concurrent factories when the ladder is built (Slice 4a, plan draft 5), not here.
- **The node's step budgets** [M, `docs/notes/s2b-measure/budget.c` with `final-variant.patch`, static asserts off so the totals print]. The run-time table sized by role does not shrink the compile-time worst cases, which are summed at `composite.c:42-43`:

| Variant (normal build / test build) | Actions needed | Bytes needed |
|---|---|---|
| Today (4 channels, I = 64) | 2,587 / 2,635 (limit 3,008) | 4,179,298 / 4,615,682 (limit 4,718,592) |
| P = 65, I = 512, exit bounds keyed to I | 9,854 / 9,902 | unchanged |
| Exit bounds keyed to T_max = 191 (actions) | 4,718 / 4,766 | unchanged |
| And 16 channels | 5,378 / 5,426 | 5,274,946 / — |
| And 64 channels | 8,018 / 8,066 | 9,657,538 / 10,093,922 |
| **Final: 64 channels, `XS_STEP_BYTES` = 191 KiB, `GZ_NODE_LIST_ACTIONS` = 8,192** (its merge bytes count too) | **8,018 / 8,066** | **10,295,490 / 10,731,874** |

  At 64 channels the channel part needs 4,060 actions and 6,510,584 bytes per call (`CHP_MAX_STEP_BYTES` 3,172,032, `CHP_PAY_STEP_BYTES` 3,207,480), and `CHP_MAX_WATCHES` is 4,224. **New public constants (`node.h`, an API change for the embedder):** `GZ_NODE_LIST_ACTIONS` 3,008 → **8,192**; `GZ_NODE_LIST_BYTES` 4.5 MiB (5 MiB since 2026-12-27, see 2.1's row) → **10.5 MiB** (11,010,048, above the test build's 10,731,874); `GZ_NODE_CHAN_WATCHES` 264 → **4,224**, which grows the chain port's watch table (`final-variant.patch` leaves the constant at 264, with the asserts off; 4,224 is `CHP_MAX_WATCHES`, which `internal.h:272` requires it to equal); the total-watch assertion (`internal.h:866`) is recomputed in the code PR. The program's action buffer grows by 6 MiB in every process; a member, whose table holds 4 channels, still pays it, because the bound is compile-time (D-s2bspec-7 weighs bounding the channel part's work per call instead).

### 7.8 The interim size cap

Plan draft 5 (Slice 2b, "Interim cap", B-R2-L3): the code supports 64 from here; the host's term maximum and the member's accepted maximum stay at the largest size proven on signet until Slice 7 graduates.

[MILESTONE-ONLY] MT-62, The interim member maximum. Here: the host's term maximum and the member's accepted maximum stay at the largest size proven on signet while the engine's ceiling is 64. Real 1.0: 64, once Slice 7's 64-member signet run graduates; 127 only after its measurements. Designed: `docs/full-scope/05-member-cap.md` 11.

The member's accepted maximum is one of its conditions (`safety-rule.md` C8 member-count row: "inside its conditions"; `terms.md` 9), defaulting to that proven size; the engine's ceiling (65 participants) is the hard refusal above it. In the release build that ceiling is the interim cap itself (7.9).

### 7.9 The release build (plan draft 5, release-branch rule 4)

Plan draft 5's release-branch rule 4 (A-R3-M2, B-R3-M3) switches off in the release build "any 2b bound above the interim member cap", and "A build check asserts that those entry points are absent from the release executable." Its A2 row also says 2b's engine rewrite "cannot be compiled out", because every factory uses it. So the code stays and the bounds go [P, D-s2bspec-11]:

- **One build option.** A CMake cache variable `GZ_MAX_MEMBERS` sets `GZ_SIGN_MAX_MEMBERS` (N, 7.2) for every target; the default build uses 64. The release configuration (the release branch's CI job and the reproducible-build recipe, RG10 and RG11) sets it to the interim cap recorded in `docs/MILESTONE-TEMPORARY.md` row MT-62. Every ceiling of 7.2 (P, T_max, I, S), every bound of 7.4 and 7.6, the seats, connections, exit watches and the channel table of 7.7 are formulas in N, so none of the 64-member bounds exists in the release executable.
- **The build check** (a test that runs only in the release configuration): (1) the compiled `GZ_SIGN_MAX_MEMBERS` equals the cap read from MT-62's row (a script reads the row; the test fails on a mismatch, so the two cannot drift). The row names no number today ("the largest size proven on signet"): 2b's code PR adds `Release cap: n` to it, n being the largest member count of a graduated signet run in the coordinator's record at that time, and the script fails when the entry is missing or not a number (fail closed); (2) the engine itself, not only the terms check, refuses a proposal of N + 1 members (N + 2 participants) with reason 9 before any nonce, and M2 refuses the lobby at the open; (3) the binary signs an N-member round (E-64's test at the release N). (2) is what "absent" means for a bound: no code path in the release executable accepts a round above the cap.
- **What it changes elsewhere.** MEM's bounds (8.1) are stated per configuration; the mutants of 8.4 include the build option's plumbing; the 64-process regtest runs on `main`'s default build only.

### 7.10 The commitment-0 wait: its own deadline

[P, D-s2bspec-5] Today the host's wait for every member's commitment 0 shares the partial-signature step's deadline (`signing.c:2122-2130`, `:2608-2614`). At 64 the opening exchange is 64 channel exchanges, each with signer calls and a member round trip, and it starts only after the slowest member's partials; a slow partials step leaves the exchange whatever is left of the same timeout. Section 5's overrun rows show what a systematic shortfall does: every attempt fails after release, and the lobby reaches row 180's cap.

Proposed: the host's round gets `commit0_due_ms`, set when the last partial signature of the tier is in, to that time plus `step_timeout`; the round fails at it, blaming exactly the members whose commitment 0 is not stored (as today). No new term: the step timeout is reused.

**The member's deadline moves with it (the R1 rule).** The engine keeps one ordering rule: an honest member never gives up before the host does (`signing.c:3145-3146`, N1, N1b, R1; for the nonce step the member waits the proposal's deadline and a whole step timeout more). Today a member that has sent its partials waits `deadline_ticks` (one step timeout) from its own send (`signing.c:1659-1661`, `:3150-3157`), then reports Retry to its lobby and goes Unfinished; that is later than the host's partials deadline, which runs from the host's own `round_all_nonces` send. With `commit0_due_ms` it would not be: an early member (partials at 5 s, the slowest at 50 s, a 60 s timeout) would give up at 65 s while the host rightly waits until 110 s. So, in a design-2 creation round, the member's result wait after its partials becomes **3 × `step_timeout`**. The bound: the host's partials deadline is at most one `step_timeout` after its `round_all_nonces` send, which precedes every member's partials, so `commit0_due_ms` is at most 2 × `step_timeout` after any member's partials; the third is the same one-step margin the nonce step keeps against clock and tick differences. The host's ack wait (one step timeout after the release, `signing.c:2603`) ends no later than a member's result wait could. Rounds without channels keep today's one step timeout. A late `round_tier_result` is still taken in Unfinished (`signing.c:1725`), so nothing else changes: the member's ack still waits for its own commitment 0 (`signing.c:1818`).

The 64-process regtest asserts the phase takes at most 25% of `step_timeout` and records it apart (8.3); if a measured run passes that, D-s2bspec-5's option (b), a higher minimum step timeout for large lobbies, is taken.

### 7.11 A failed attempt's channels: parked, then restored or erased

[P, D-s2bspec-13] Today a channel slot, once `cmd_open` succeeds (`chanpart.c:2757`, `used = 1`), is freed only on `cmd_open`'s own error paths (`:2728-2792`). Under 7.5's limits that blocks every retry after an opening exchange: in K3 the host holds 63 attempt-1 channels and attempt 2 needs 63 more against 64, and each member, holding 4 slots, would run out after its fourth such failure (the model expects 3.87 failures after release per 64-member round at 1%, section 5). The signer has the same limit one process over (`GZ_SG_CH_MAX` bindings, `signer/internal.h:87`). A failed attempt's channel cannot simply be dropped either: until the attempt is Dead its funding can still appear (the host holds every partial; 1143/16:112-127), and the channel is then a channel of a live factory.

**What is at stake in one.** A failed attempt never went Live (C11: Live only at burial), so its channel is at commitment 0: no payment, no revoked state, nothing to penalise; the member's balance is 0 and the host's is the whole channel output (`channel.md` 8.3). What each side needs to carry it on from commitment 0:
- **The member:** its basepoints and per-commitment secrets come from its seed under (restore epoch, channel index) (`channel.md` 3.1, 3.3), so they are derived again; it needs the opening's inputs, the host's basepoints and its first two per-commitment points, and its own completed commitment 0.
- **The host:** its basepoints are derived again through the signer from (scope, key epoch, key index, c), as `cmd_open` does; but **its per-commitment secrets are random** (CH-OP-3; drawn by `host_draw`, `core/channel/chan_engine.c:103-115`, through the signer's `host_pcs`, and journaled as `local_secret`). The secrets for commitments 0 and 1, whose points the member holds from `open_channel` (`channel.md` 8.2), cannot be derived again. Without them a restored host channel could never revoke commitment 0 (so never advance: the member's CH-23 check would fail at the first payment) and could not sweep its `to_local` from a commitment 0 on chain, which is the host's whole channel balance. **So the host's parked record carries both secrets.**

**The parked record (`channel_park`, one journal record type with an operation field: 1 park, 2 restore, 3 erase).** A park carries everything the side needs, and a restore never redraws or re-derives anything that was random:
- both sides: the channel id; the attempt's round identifier and the lobby; what `cmd_open` took (the peer's key, scope, key epoch and index, c, the other side's factory key and five basepoints, the member's K, the payout script, the leaf outpoint); the other side's per-commitment points for commitments 0 and 1; the side's own completed commitment 0 (its transaction's digest and the final signature); the signer binding's index (for the unbind and the log);
- the host also: its per-commitment secrets and points for commitments 0 and 1 (2 × 65 bytes), its link key's identity;
- **no nonce of either kind**: secret nonces are never stored (CN-7, CN-10), and the peer's public nonces were spent on commitment 0 (CN-8). A restore goes through `channel_reestablish` with fresh nonces on both sides (CN-9) and never signs against a saved nonce.

At most 1,024 bytes [I; the code PR measures the layout]. The journal is encrypted (`storage-encryption.md`), so the host's two secrets are stored as `local_secret` already is. The leaf transaction is not stored: it is rebuilt from the attempt's saved proposal, as at a start.

**The rule, the same on both sides:**
1. **Park.** When an attempt fails after its opening exchange (the host: at the move to a new outpoint, H11, or at a restart's new attempt, H13, before the next sign-begin; a member: when it takes the next attempt's proposal of the same lobby, before its first partial signature, or when its attempt round goes Unfinished, whichever is first), for each of the attempt's channels, in this order: the `channel_park` record is saved (journal-first), then the signer binding is released (`gz_sg_ch_unbind`, `signer/chan_sign.c:162`), then the entry moves to the parked table and the live slot returns to the lobby's reservation (7.5). The channel's earlier records stay in the journal untouched. A park refuses (the slot stays used, so the next attempt is refused before any partial, fail closed) if the channel is past commitment 0; by C11 that cannot happen, and a test asserts the refusal.
2. **Restore, on the first confirmation.** If the funding of a parked attempt is **confirmed** (one block; seen through the input-0 watch every member keeps, `signing-round.md` 12.1), the lobby's live channels of the current attempt, which can no longer be funded with the same input 0, are parked (rule 1), and the funded attempt's channels are restored: a `channel_park` record (restore) is saved; the signer's held tree for the scope is swapped to the funded attempt's tree (`sg_sweep_forget`, then `gz_sg_sweep_hold` with the tree rebuilt from that attempt's saved proposal: one tree per scope, C10, and C569's held-tree check at the bind, `chan_sign.c:142-144`, then names the restored kickoff and leaf); the channel is bound again (`gz_sg_ch_bind`, with C569's checks); `cmd_open`'s checks run again on the saved inputs (keys derived again, the channel id compared, the saved commitment 0 checked against the rebuilt leaf); the host's engine takes its saved secrets for 0 and 1 and draws nothing for them; then `channel_reestablish` with fresh nonces. The lobby's reservation always covers it (an attempt has at most target channels). A funding seen only in the mempool changes nothing: nothing is spendable or paid before C11's burial, and swapping on mempool sight would let a host make every member park and restore at will by replacing conflicting fundings. A reorganisation that removes the confirmed funding before burial swaps back on the next confirmation; each swap is two journal records per channel, at most one per block.
3. **Erase.** A `channel_park` record (erase) ends the entry. The **host** erases at Dead; it makes its own attempts Dead by spending input 0, its own coin, back to itself when a lobby ends without a factory (which also ends the members' C7 watches), so its parked table does not outlive its lobbies. A **member** erases at the first of: Dead; Abandoned (the unfinished deadline, one signing budget after its partials, or the funding deadline, 36 blocks after its ack, `messages.md` 6.4); and, for a member configured with no unfinished deadline (`unfinished_ticks` 0, `signing.h:420`), one signing budget after the attempt failed, for the parked record only. Erasing at Abandoned costs the member nothing: at commitment 0 its balance is 0 and nothing is revoked, so if that attempt is funded later the member's channel is gone but its money is not (it is paid by the payouts, `exit.md` 3.3; the round goes Funded, not live, as `signing-round.md` 7 allows). The host keeps its record to Dead, because the channel holds the host's money.

**The journal at a start.** Records load in order, as today: a channel's `channel_open` and engine records rebuild it in a live slot, a later `channel_park` (park) moves it to the parked table with the record's contents, a later restore moves it back into a slot, and an erase drops it. Because the journal is written in the order things happened, the live count at each record of the replay equals the live count of the run at that moment, which never passed the table: so load never needs more slots than were live, and `load_open`'s `GZ_ERR_CORRUPT` on a full table (`chanpart.c:525`) stays an error that only a corrupt journal can reach. The engine records of a parked channel are not applied after its park (a parked channel has none). A journal compaction, if one is added later, must write a parked channel as its last `channel_park` record only. The record's type number is taken in the code PR and added to the journal's known types (`gz_journal_type_known`).

**Bounds.**
- **Live:** the host's live channels and signer bindings stay at or below its 64 (7.5, 7.7); a member's at or below 4. Parked channels hold neither a slot nor a binding.
- **Parked, per lobby:** at most 16, one per failed attempt after an opening exchange (C7's cap, row 180).
- **Parked, per host on a member:** at most 16 from one host key across all its lobbies. A host that would pass it has its next attempt refused before any partial signature (reason 129), **that host's only**; other hosts' lobbies are unaffected.
- **Parked table:** role-sized like the channel table. Host: 16 × 64 = 1,024 entries (1 MiB). Member: 128 entries (128 KB), so 8 hosts at their per-host bound. A full table refuses the next attempt before any partial signature (reason 129), never by dropping an entry.
- **In time:** every member entry ends at most one signing budget after its partials or 36 blocks after its ack (rule 3), so neither one host nor several colluding hosts can hold a member's table full for longer than that, and never without leaving one parked channel per failed attempt, each costing the host a failed signing round of its own lobby.

**Why reuse is safe.** A parked channel and its replacement may share the member's factory key, and the member's channel index and per-commitment seed if the new attempt reuses them. That is safe because no per-commitment secret of either is revealed before C11's burial (no revocation happens before a channel is Live), only one attempt can be funded through input 0, and no nonce is ever stored or recreated (CN-7, CN-10). CH-SWAP asserts that no per-commitment secret is revealed on either channel before burial.

The opening exchange itself is SL2-B9's (the design-2 round in the node), and so is the held tree's hold for each attempt; 2b states the lifecycle, the record, the signer's part and the bounds.


## 8. Tests that prove it

Each test asserts outcomes: amounts, txids, who can spend, and the refusal's exact reason.

### 8.1 Unit and engine tests (one process, test keys)

- **E-64:** the signing engine at 65 participants and 498 items (shape [8] with the kickoff payouts), and at 510 items (binary, the largest): every final signature verifies against the transaction's bytes; every member's tree digest is equal; the host's nonce count is 498; each member's message sizes equal section 3's table to the byte.
- **E-65:** a 66-participant proposal and a 513-item definition are refused before any nonce (reason 9), with nothing saved but the refusal.
- **E-SETS:** participant 64 blamed, acked and excused; saved and read back at a start; a pre-2b `round_ended` with a u32 `blamed` reads as the same set.
- **E-SLOTS:** a definition whose slots would pass 2,048 is refused; at exactly 2,048 it signs.
- **E-C0:** with every partial in and one member's commitment 0 stored late, the round fails at `commit0_due_ms` (last partial + `step_timeout`), not at the partials' deadline, blaming exactly that member; stored one tick before, it releases. **Early member:** a member sends its partials at the start of the step, the slowest almost at its end, and the release comes one tick before `commit0_due_ms`: the early member stays Active (no Retry reaches its lobby), takes the result, acks, and its lobby ends on Funding; and at 3 × `step_timeout` with no result it goes Unfinished, never before the host's deadline.
- **E-BAR:** a key blamed in attempt 1 is refused a seat in every later attempt of the lobby (the lobby's life), and a new key takes a standby seat; with the bar list full (256 keys), a new key is refused a seat and no barred key is let back in (the overflow case); the same key joins a new lobby.
- **M2-64:** at shape [8], 64 members accepted and 65 refused at the open, by the host (`bad_terms`) and by a member on receipt; a binary-only 64-member shape refused for the host's step bytes; a terms set whose largest `round_all_nonces` to one member passes 65,495 refused; with B0-2's count, R-B0-2's figure recomputed for the new ceilings. Each refusal before any seat, with the lobby's state and the host's coin unspent asserted.
- **M2-CH:** the host holds a live factory with 40 channels; a second lobby with a target of 32 is refused at the open (`409 too_many_channels`) before any seat, and one of 24 is accepted and reserves 24 slots; a third of 1 is then refused; when the second lobby ends without a factory its reservation is freed and the third is accepted. Sign-begin refuses an attempt whose reservation was lost. **At a 64-slot host:** a 64-member lobby runs K3 (simulator): attempt 1's 63 channels are parked, attempt 2 is accepted and opens its 63 channels, and the host's live count never passes 64.
- **M2-CH-M:** a member with 4 live channels refuses a fifth lobby on receipt, before any seat; with 3, it accepts and reserves one.
- **CH-PARK:** a member through five failed attempts of one lobby, each after its opening exchange, opens attempt 6's channel in its one slot; the parked table holds 5 entries; the member restarts and starts with 1 live and 5 parked channels, the same entries; when the winning funding is buried, all 5 are erased and the attempts are Dead. The host after K3 at a 64-slot table restarts and starts with 63 live and 63 parked channels (no `GZ_ERR_CORRUPT`). The signer's bound count never passes the live count. A park of a channel past commitment 0 is refused. Each park's record precedes its unbind and its slot's release in the journal and the action list.
- **CH-SWAP:** the host (simulated misbehaviour) broadcasts attempt 1's funding while attempt 2 is live. In the mempool nothing changes; at its first confirmation each side parks its attempt-2 channels and restores attempt 1's: the signer's held tree for the scope is attempt 1's and every restored channel binds; the restored channel's id and commitment 0 equal the saved ones; `channel_reestablish` carries fresh nonces and no signature uses a saved nonce. No per-commitment secret is revealed on either attempt's channels before burial. After burial attempt 1 goes Live with every channel at the exact commitment-0 amounts, attempt 2 is Dead and its parked records erased; then, on one restored channel, a payment each way completes commitment 1 and 2, the host revokes commitment 0 with the secret saved in its parked record and the member's CH-23 check passes; and in a second run the member broadcasts commitment 0 after burial and the host sweeps its `to_local` to its own script, amount exact. A reorganisation of the confirming block swaps back once.
- **CH-FULL:** a parked table full refuses the next attempt before any partial signature, with reason 129; nothing is dropped. A host at 16 parked entries on a member has its next attempt refused (reason 129) while a second host's lobby is accepted.
- **CH-ABANDON:** one host runs 4 lobbies with a member and fails 16 attempts in each after the opening exchange (the per-host bound refuses the 17th attempt overall, so 16 are parked), never spending input 0; at each attempt's unfinished deadline, and for a member with no unfinished deadline at one signing budget, its parked record is erased; the member's parked table empties, and a lobby from a second host is accepted. A host lobby ending without a factory spends input 0 back to the host, and the host's parked records are erased at that burial.
- **SIZES:** the encoder at 64 for all 55 shapes: every member message within one envelope; the host's step within its bound or refused by M2.
- **MEM:** `sizeof(gz_sign_t)` and the role-sized channel table asserted below stated ceilings (set from the code PR's measured sizes), and `LIST_ACTIONS_NEEDED`, `LIST_BYTES_NEEDED` and `CHP_MAX_WATCHES` asserted equal to section 7.7's figures (a test, not a comment), so an accidental dense table or a budget that grows unnoticed fails CI. Per build configuration (7.9).
- **REL-CAP** (release configuration only, 7.9): the compiled ceiling equals MT-62's `Release cap`; a missing or malformed entry fails; the engine refuses N + 1; the binary signs N.

### 8.2 Simulator

- The signing simulator (`tests/signing/d2world.h`) at 64 members: crash and restart at each of K1 to K7, with K4b, K6b and K6c, for one member and for the host as the table names, asserting the end state of section 4's table for **every** party: each member's state for attempt 1, its unresolved count, which outpoint is funded, that no attempt-1 funding is broadcast after K6b or K6c, and each side's live and parked channel counts (K3 and K4b with a 64-slot host table).

### 8.3 The 64-process regtest (`program_big_factory`, nightly, label `slow`)

- **Setup:** host and 64 members as separate `gazpacho-test` processes on regtest, design 2, spare rule 1, 0.1 sat/vB, `channel_sat` 100,000, shape [8]; the owner's resource rule of 2026-12-09 (load and memory checked before each size, members started in batches of 8, a watchdog at 2 GB available). Ramp 16, 32, 64; 65 is refused at the open with no member started. No 127 step (D-s2bspec-12).
- **Asserts, the clean run:** the funding amount and txid; every member's tree digest equal; every channel output exactly c = 100,253; the two deepest members' exits with their exact fees; the distribution transaction's outputs, read from the chain after E, paying each member's payout script the amount the rules give; the ledger exact to the satoshi; every coin of the host's recovered; **the commitment-0 phase (last partial in to the release) at most 25% of `step_timeout`** (15 s at 60 s), from the host's log lines.
- **K3 (a member stops after its partial signatures):**
  - nothing of attempt 1 released: no `round_tier_result` sent, from the host's log lines, **and** none of the 63 others saved a `round_tier_result` or `round_signed` for attempt 1, read from each member's journal;
  - the second attempt spends the first's input 0 on a new txid with 63 members;
  - fresh nonces: for every member, no public nonce of attempt 2 equals any public nonce of attempt 1;
  - limits re-checked: the host's limits-check line for attempt 2 shows 63 members (64 participants);
  - every member's attempt-1 round, the 63 and the restarted stopped member, is Unfinished, then Dead once the second funding is buried, and every member's unresolved-creation count is back to 0;
  - attempt 2's 63 channels open (the host's 63 `cmd_open` succeed on its 64-slot table), and once the second funding is buried no member and not the host holds a parked channel;
  - amounts as above for 63.
- **K4b (a member does not return after the release, before its ack):** the host does not fund attempt 1 (no attempt-1 funding in the mempool or a block); the second attempt spends the first's input 0 on a new txid, without the member; every acked member's attempt-1 round ends Dead at the second burial, the stopped member's too after it restarts; unresolved counts back to 0; attempt 2's channels open after attempt 1's 64 are parked, and no parked channel is left after the burial; amounts exact for 63.
- **K4, K6, K7** as section 4's table, each in its own run, with the end states for every member and the amounts asserted. K1, K2, K5, K6b and K6c run in the simulator only (8.2), to keep the nightly time down.
- **Recorded, not asserted:** each step's wall time (the commitment-0 phase apart), the attempts, the host's and each member's peak RSS, the host's bytes sent per attempt, into `docs/notes/big-factory.md`.

**Resources** [I]: 65 processes at about 60 MB (today's 42 MB, the engine's 9 MB growth and the action buffer's 6 MiB) are about 3.9 GB, inside the owner's rule on this server. The run takes about 40 minutes with K4b, nightly only.

### 8.4 Mutants (the changed lines)

The set operations (an off-by-one at bit 32 and at bit 64), the slot index (`first_slot + k`), each new ceiling comparison in M2 (≤ against <, including the channel reservation and the one-envelope bound), the four split assertions, the `round_ended` old-form reader, the role-sized channel table's size, the commitment-0 deadline (`commit0_due_ms` set from the wrong time) and the member's 3 × `step_timeout` (2 ×, 1 ×), the blamed-key bar and its full-list refusal (the replace line of `host.c:446` restored), park, restore and erase (each skipped; the journal-first order swapped; the unbind skipped; the host's saved secrets replaced by a fresh draw at restore; a restore on mempool sight; a restore that signs with a saved nonce; the erase at Abandoned skipped; the per-host bound off by one), the parked table's full refusal, the member's free-slot check, and the release build option's plumbing. Each is killed by a named test above. The full mutation run is nightly, on GitHub.

## 9. Spec edits (made in the code PR, after this pass is reviewed)

| File, section | Edit |
|---|---|
| `spec/signing-round.md` 11 | Sizes at 64 (section 3's table) in place of the 512-member estimate's role as the planning figure; the engine's ceilings stated as formulas in N; the attempt model of section 5 |
| `spec/signing-round.md` 6, 7 | The host's commitment-0 wait has its own deadline, one step timeout from the last partial signature, and the member's result wait in a design-2 creation round is 3 × the step timeout (7.10); a blamed key is barred for the lobby's life |
| `spec/channel.md` 8 (a new 8.5) | A failed attempt's channels: parked, restored, erased (7.11); the member's one reserved slot per lobby |
| `spec/journal.md` (the channel area) | The `channel_park` record (park, restore, erase), its fields including the host's two secrets, and the load rule (7.11) |
| `spec/channel.md` 3.3 | CH-OP-3: the host's secrets for commitments 0 and 1 of a parked channel are kept in its parked record and loaded at a restore, never redrawn |
| `spec/local-api.md` 14.5, 15.2 | The lobby's bar on blamed keys: for its life, its own list of 256 keys, no new seat when full; per lobby only (section 5) |
| `spec/signing-round.md` 15 | The profile states the engine's ceilings as values, not prose |
| `spec/messages.md` 5 | A note: at 64 members no round message needs splitting, because M2 bounds the largest to one envelope; the host's split path stays for larger proposals |
| `spec/journal.md` 9 | `round_started` items 1 to I; `round_ended` blamed as a participant set, with the old u32 form read |
| `spec/terms.md` 7 | M2 is the limits check of 7.5 (items with payouts, participants, tree transactions, slots, own items, the largest message to one member, the host's step), the host's channel reservation for the lobby's life, and the member's free slot |
| `spec/safety-rule.md` C8 | The member-count row: the one stated maximum stays 230 while the distribution is TRUC (row 19); the engine's ceiling is 64 (the interim cap in the release build, 7.9); the accepted maximum is the member's condition (7.8) |
| `docs/notes/big-factory.md` | The 64-process results, and finding 1 corrected (the participant bound is the engine's, not `messages.md`'s) |

[MILESTONE-ONLY] MT-61, Round sizes counted for one-member, advanceless trees. Here: section 3's counts and 7.2's ceilings assume one member per leaf and every interior level fixed. Real 1.0: shared leaves (K > 1) with sale steps, and the timed layer if taken in, change the item and slot counts; the ceilings are recomputed in Slice 6a's spec before any K > 1 round. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

## 10. Where this differs from 05 and from plan draft 5

- **05 3.4 and 13 recommend allocating per round "sized from the frozen terms, under a hard ceiling"**, as plan draft 5 repeats ("per-round allocation under a ceiling"). This pass recommends a fixed, sparse slot pool instead (D-s2bspec-2): the core allocates nothing today (`node.h:406`: caller-allocated, "holds no pointers of its own"), and the sparse layout gives the memory saving without an allocator.
- **05 3.3 lists six limits; this pass adds six** that stop a design-2 round at 64: the channel table of 4, which trips after release, not at the open (7.5, 7.7); the channel part's step budgets and watches, and the node's action list (7.7); the exit engine's step bounds keyed to the item count (7.2); the exit-plan and zero-balance code that read items as tree nodes (7.2); the host's step bound checked only at sign-begin (7.5); and the commitment-0 wait sharing the partials' deadline (7.10). It also states what neither 05 nor the code has: when a failed attempt's channels give their slots back (7.11).
- **05 6.5's sizes are for 127**; section 3 gives them at 64 and for every shape, with and without #215.
- **Plan draft 5's release rule 4** asks for entry points absent from the release executable; 2b meets it with a release value of one build constant and a check that the engine refuses above it (7.9, D-s2bspec-11).
- **Plan draft 5's regtest ramp** is 16, 32, 64 and 127; this pass ramps 16, 32 and 64, because the engine's ceiling is 65 participants; the 127 figures stay the one-process measurement of `big-factory.md` (D-s2bspec-12).

## 11. Decisions

- `[OPTIONS] D-s2bspec-1 The participant set's width — designer: silent; 05 10: 256-bit sets; code: uint32_t masks — options: (a) 128-bit sets; (b) 256-bit sets; (c) sorted index lists — choice: (b), the width of exit_plan's owed bitmap and GZ_TREE_MAX_MEMBERS, so one ceiling (256) everywhere, above the design-2 maximum of 230; the 65-participant ceiling stays a separate constant — revisit above 256 members.`
- `[OPTIONS] D-s2bspec-2 How the engine's memory scales (departs from plan draft 5's "per-round allocation" and 05 10 (b)) — measured: 7.6 MB today; 72.6 MB with the constants raised as they stand; designer: silent — options: (a) raise the constants, dense tables (72.6 MB a process, 4.7 GB across a 65-process regtest); (b) an arena in caller memory, each round sized exactly from its definition, offsets not pointers (smallest, a member's round about half a host's; an allocator, fragmentation and compaction in the isolated core); (c) a fixed sparse slot pool per round, ceilings 512 items and 2,048 slots (about 16.6 MB with the ninth round, scratch definition and buffers counted; no allocator) — choice: (c): the saving is in the slots, which (c) captures; the core keeps its rule of fixed, caller-allocated memory with no pointers; a refusal is a ceiling comparison at the open — revisit at stage B (127, 2,746 slots with #215), or if the regtest's measured RSS is above 20 MB of engine a member.`
- `[OPTIONS] D-s2bspec-3 The item ceiling — counts at 64: 434 (shape [8]), 498 with #215, 510 the largest shape — options: (a) 448 (no #215); (b) 512, written 8N; (c) 1,024 (stage B ready) — choice: (b): covers every shape at 64 under either answer to OD-1, and 127 is not in this slice; (c) doubles the per-item memory for a size not yet measured; the node's exit bounds key to T_max = 3N − 1, not to I, so the item ceiling does not grow the exit engines' budgets — revisit at stage B or if OD-1 adds payouts beyond #215's.`
- `[CRITICAL] D-s2bspec-4 M2 must check every round limit at the open — signslot.c:1048 checks the host's step only at sign-begin, counting tree nodes only; a binary-only 64-member shape passes M2 and needs 2.29 MB against 1.97 MB; cmd_open's channel limit trips after release — options: (a) M2 checks items with payouts, participants, tree transactions, slots, a member's own items, the largest message to one member and the host's step bytes, and the host reserves channel slots at the freeze; (b) raise SG_MAX_STEP_BYTES; (c) send round_all_nonces over several steps — choice: (a), with signslot.c:1048 kept as a second check: a lobby is never filled for a round that is then refused, and the refusal costs no seat and no coin; (b) and (c) move the limit without removing the late failure — revisit if a shape the host wants is refused for the step bound alone, then (c).`
- `[OPTIONS] D-s2bspec-5 Timeouts at 64 — terms.md 3: step_timeout 60-600 s, signing budget up to a day; code: the commitment-0 wait shares the partials' deadline (signing.c:2122-2130, :2608-2614); designer: clients come online "on the specific times" (1242/1:895) — options: (a) keep the ranges and the shared deadline; (b) raise the minimum step timeout for large lobbies; (c) keep the ranges, give the commitment-0 wait its own deadline (last partial + step_timeout) — choice: (c): the host's largest send is about 1.5 s; the step timeout is for a slow or reconnecting member, which does not grow with the count, but the opening exchange does, and a shortfall common to every attempt is the one ordinary path to row 180's cap (section 5); the member's result wait becomes 3 × step_timeout in a design-2 creation round so that the host still gives up first (R1); a host offering 64 should set a signing budget of about 60 minutes (8.4 attempts at 1% per step) — revisit: if the regtest's commitment-0 phase passes 25% of step_timeout, take (b) as well; Slice 7's signet times over Tor.`
- `[OPTIONS] D-s2bspec-6 Row 180's cap at 64 — C7: at most 16 unresolved creations of one lobby (GZ_SIGN_ARCHIVE_MAX); the model with four steps: reached in 0.46% of 64-member rounds at 1% per step, 1.67% at 2%; 16 colluding seats or a systematic overrun reach it every time (1143/16:112-127: co-signers may be the host's sockpuppets, here the members' attackers) — options: (a) keep 16, bar a blamed key for the lobby's life, refill from standbys; (b) a lower cap on attempts after release per lobby (say 8); (c) raise it with the size — choice: (a): a reached cap refuses (reason 129), fail closed, and costs time only; the bar makes each forced attempt cost the attacker a new key and a seat; the bar's own list (256 keys a lobby) gives no new seat when full rather than overwriting, so it never fails open; it is per lobby, so an honestly offline member may join a later lobby; (b) refuses honest lobbies at 1-2% failure more often for no safety gain, (c) lengthens what a member watches — revisit with signet's measured failure rate (Slice 7) and track L's joining fee, which prices a seat.`
- `[OPTIONS] D-s2bspec-7 The host's channel table and the node's budgets at 64 — internal.h:258: 4 channels, checked at cmd_open after release; one channel slot measured 1,941,104 bytes; the node's list needs 8,018 actions and 10.3 MB at 64 channels; designer: an LSP keeps a ladder of 9 to 33 factories alive (1242/1:868, :872) — options: (a) raise the constant to 64 for every process (128.2 MB each, members included); (b) caller-allocated channel memory sized by role (64 slots on a host, 4 on a member), the list constants raised to 8,192 actions and 10.5 MiB, slots reserved at the freeze, at most 64 live channels per host in stage A; (c) shrink a slot first; (d) bound the channel part's work per node call to a batch of channels, keeping the list constants near today's — choice: (b) now, (c) measured and taken as its own item: a member process must not carry the host's table, the reservation turns a failure after release into a refusal at the open, and the list constants are measured, not estimated; (d) changes the channel engine's step logic in a SAFE area for 6 MiB per process — revisit if (c) brings a slot under about 100 KB, when one static size is simpler; if the 6 MiB buffer matters on a member, take (d); and at Slice 4a's ladder, which needs more than 64 live channels.`
- `[UNCLEAR] D-s2bspec-8 "65 × 434 refused cleanly" (plan draft 5, Slice 2b tests) — read as: 65 members refused at the open, or the 65-participant, 434-item round itself — options: (a) the first; (b) the second — choice: both are tested: E-64 signs the 65 × 434 (and 65 × 498) round; M2-64 and E-65 refuse a 65-member lobby (66 participants, 441 items, 506 with #215) and a 66-participant or 513-item definition — revisit if the plan's author meant something else.`
- `[OPTIONS] D-s2bspec-9 Splitting messages at 64 — messages.md 5: the host may split up to 1 MiB, members never; the model: every member message at 64 is at most 36,090 bytes — options: (a) no engine change, M2 bounds the largest message to one member at one envelope, the transport's split path left for larger proposals; (b) the engine splits per item — choice: (a): nothing at 64 needs it, M2 checks it per lobby and SIZES asserts it for every allowed shape — revisit at stage B (a 127-member proposal is 35.7 KB, still one envelope) or above about 300 participants (messages.md 7.2).`
- `[DEVIATION] D-s2bspec-10 The size, against SuperScalar — designer: no maximum, "several dozen clients" (1242/1:502), 8-client examples; SuperScalar: 127, "128 MuSig2 signers" — options: build to 127 now; build to 64 — choice: 64, the plan's stage A and 05's recommendation, inside the designer's "several dozen"; 127 rests on upstream's figure only and doubles every count here — revisit with the 64-member signet measurements of Slice 7.`
- `[DEVIATION] D-s2bspec-11 Release rule 4 met by a value, not by absent entry points — plan draft 5, release-branch rule 4: "any 2b bound above the interim member cap" compiled out, "A build check asserts that those entry points are absent"; its A2 row: 2b "cannot be compiled out" — options: (a) one build constant N, the release build sets N to MT-62's cap, a release-configuration test asserts the compiled ceiling equals the recorded cap and the engine refuses N + 1; (b) separate 64-member entry points behind a compile flag, checked absent by symbol; (c) the run-time cap only (the terms and the member's condition) — choice: (a): 2b adds no entry points, only bounds, so "absent" can only mean "no path accepts a round above the cap", which (a) tests directly at the engine; (b) duplicates the SAFE engine for the audit; (c) breaks the rule — revisit if the coordinator or audit A2 reads rule 4 as requiring absent symbols.`
- `[DEVIATION] D-s2bspec-12 No 127 step in the 64-process regtest — plan draft 5: "The regtest ramp of 16, 32, 64 and 127 feeds it" — options: (a) ramp 16, 32, 64 and keep 127 as the one-process measurement of big-factory.md (358-transaction tree, every key in one process); (b) build the engine to 127 for one measurement; (c) a 127-process run of the tree only, without signing — choice: (a): the engine's ceiling is 65 participants (D-s2bspec-10), so a 127-member round cannot run; (b) doubles every bound for a size not in stage A; (c) measures little that the one-process run lacks — revisit at stage B, whose own spec makes the 127-process run its gate.`

- `[OPTIONS] D-s2bspec-13 A failed attempt's channels — code: a channel slot is freed only on cmd_open's error paths (chanpart.c:2728-2792, :2757); the attempt's funding stays possible until it is Dead (H11; 1143/16:112-127); at commitment 0 the member's balance is 0 (channel.md 8.3); designer: silent — options: (a) park each channel in a compact journaled record (at most 1 KB) and free the slot, restore it if that attempt's funding is seen, erase at Dead; (b) keep the live slots and size for them (a member 1 + 16 slots a lobby, a host target × 17: 2 GB of slots); (c) the host drops its attempt-1 channels at the move, members keep theirs live; (d) free the slots at the failure and keep nothing — choice: (a): retries work at stage A's limits, nothing a funded attempt needs is lost, and a full parked table refuses the next attempt before any partial (fail closed); (b) is the memory 05 sought to avoid; (c) leaves members blocked and the host without its side if a superseded attempt is funded; (d) gives up a live factory's channels on the chance that never happens. The host's random per-commitment secrets (CH-OP-3) for commitments 0 and 1 go in its parked record; the other way, deriving the host's secrets per channel from its seed (as BOLT 3 does for the member), would make them reproducible but changes CH-OP-3, decided 2026-12-03 (CN-D3), and gains nothing here, since two 32-byte secrets in an encrypted record cost no more than the `local_secret` records already kept. A restore happens on the first confirmation, never on mempool sight; the signer unbinds at park and swaps its held tree and binds again at restore — revisit if the code PR's measured record passes 1 KB, or when channels may carry state before C11's burial.`
- `[OPTIONS] D-s2bspec-14 How many parked channels a member holds, and for how long — the parked record is for a funding that may appear late; a host that never spends input 0 never makes its attempts Dead; designer: silent — options: (a) erase only at Dead (unbounded in time; one host can fill a member's table for good); (b) also erase at Abandoned, and at one signing budget after the failure when no unfinished deadline is set, with at most 16 parked per host key and a table of 128; (c) give a full table's oldest entry way to the newest lobby — choice: (b): at commitment 0 the member's balance is 0 and nothing is revoked, so erasing at Abandoned loses nothing of the member's (a late funding is Funded, not live, paid by the payouts); the per-host bound confines a hostile host to refusing its own lobbies; the host keeps (a) for its own channels, which hold its money, and ends them itself by spending input 0; (c) drops a channel whose attempt can still be funded — revisit if a channel may hold a member balance before C11's burial (then (a) on the member as well, with the per-host bound).`

## 12. Pieces and order

One PR, one commit per piece, after Slice 2 (plan draft 5) and after B0-2 (payout counting in M2), and after SL2-B9's design-2 round in the node (B9-2) for the regtest and its design-2 exit-watch figure (7.7):

1. Sets (7.1), with E-SETS.
2. Ceilings from N, the split assertions, the node's uses re-keyed (exit bounds to T_max), bounds as formulas (7.2, 7.4, 7.6), with E-65, SIZES.
3. The sparse slot pool (7.3), with E-64, E-SLOTS, MEM.
4. M2's limits check and the channel reservation (7.5), with M2-64, M2-CH.
5. Seats, connections, exit watches, the role-sized channel table and the node's list constants (7.7), with MEM's budget asserts.
6. The commitment-0 deadline with the member's wait, and the blamed-key bar with its own list (7.10, section 5), with E-C0, E-BAR.
7. Parking a failed attempt's channels (the record, the journal's load rule, the signer's unbind, held-tree swap and bind, the host's saved secrets, the bounds) and the member's free slot (7.5, 7.11), with M2-CH at 64, M2-CH-M, CH-PARK, CH-SWAP, CH-FULL, CH-ABANDON; after SL2-B9's opening exchange.
8. The release build option and its check (7.9), with REL-CAP.
9. The simulator kill points (8.2) and the 64-process regtest (8.3), with `big-factory.md`.
10. The spec edits of section 9.

Effort [I]: about 19.5 builder-days, as plan draft 5 counts (05's stage A, less the 2 days of spec), plus 2-3 for the role-sized channel table, 1.5 for the node's uses re-keyed and the list constants, 1 for the channel reservation, 1 for the commitment-0 deadline and the bar, 1.5 for the release build option and its check, 1.5 for K4b, K6b and K6c, 4.5 for parking and restoring a failed attempt's channels with their record, the journal's load rule, the signer's part, the bounds and tests, and 0.5 for the bar's own list and the member's deadline: **about 33-34 builder-days**, none of which plan draft 5 or 05 counted beyond the first 19.5.
