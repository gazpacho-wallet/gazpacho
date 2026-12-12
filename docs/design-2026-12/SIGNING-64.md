# Slice 2b: the 64-member signing engine (spec and design pass)

Design pass, 2026-12-12 (job s2bspec). **Proposed, for two SAFE reviews before any code** (plan draft 5, section 4, Slice 2b: "Spec step: 05 section 9, two reviews"). Lane: **SAFE** (the signing engine, the member checks, the journal's bounds). Nothing here changes a rule on `main` until it is reviewed; the spec edits of section 9 land with the code, in the same PR.

This file answers one question: **what changes from today's signing engine so that a 64-member design-2 factory forms as 65 separate processes, and a 65-member one is refused cleanly.** It builds on `docs/full-scope/05-member-cap.md` (the size proposal, draft 2), and does not repeat its accounting. Where the two differ, section 10 says so.

Marks: **[V]** checked here, against the named file or a measurement made for this pass; **[M]** measured for this pass (the method is given); **[I]** inference or model; **[P]** proposed here.

## 0. In one screen

- **The round's structure does not change.** One tier, the same nine steps, the same messages, no new message kind and no new tier (register row 118, re-checked at 64 in section 4). What changes is how many of everything one round holds.
- **At 64 members** (shape [8], design 2, spare rule 1) a creation round has **185 tree transactions and 249 payouts: 434 items, 65 signers on the widest, 1,266 signer slots**. With #215's payout on each leaf kickoff (OD-1 option (a)) it is **498 items and 1,394 slots**. The deepest member signs 13 (14) items [I, section 3; the model reproduces 05's 434 at 64 and 843 and 2,492 at 127].
- **Every member message stays in one envelope.** The largest, the host's `round_all_nonces` to the deepest member, is 22,800 bytes (23,066 with #215), against 65,495. The proposal is about 22.7 KB. **No message needs splitting at 64**, for any shape the terms allow (worst: 36,090 bytes) [I].
- **Today's limits that stop 64** (all fail closed, at the open) [V]: 32 participants and signers (uint32_t masks, `signing.c:24`), 64 items, 32 lobby seats, 64 connections, **4 channels per node** (`internal.h:258`, not in 05), 191 host exit watches, and `internal.h:1060`'s `items × 3 ≤ tree nodes`.
- **Memory is the real design question** [M]. Today the engine is 7.6 MB (`gz_sign_t` 7,602,072 bytes; one round slot 490,880). Raising the constants as they stand (65 signers, 512 items) makes it **72.6 MB per process** (`gz_sign_t` 72,603,056; one round 6,530,232), because every round holds a dense items × signers table. **Recommended: a sparse slot pool** with fixed ceilings (512 items, 2,048 signer slots, 65 participants): about **15.5 MB** per process, no allocator in the core (D-s2bspec-2).
- **The channel part is the second memory question** [M]. A design-2 round needs commitment 0 of every member's channel before the host releases (H1, G2). The host's channel table holds 4; one channel slot is 1,941,104 bytes, so 64 is about **124 MB static** (D-s2bspec-7).
- **Aggregation cost is small** [M, section 6]: aggregating 65 partial signatures takes 1.4 microseconds, and the host's whole attempt at 64 is about 0.31 s of CPU. The time that matters is gathering 65 parties: at 1% failure per member per step, 3.4 attempts on average, 0.8 of them after partial signatures left (section 5).
- **M2 at the open must check every bound at once** (items with payouts, participants, signer slots, the host's step bytes, a member's own items), so a lobby is never accepted that a later step refuses. Today the host's step bound is checked only at sign-begin, after the lobby has filled (`signslot.c:1048`), and it counts tree transactions only; a binary-only shape at 64 would pass M2 and fail there (2.29 MB against 1.97 MB) [V, I] (D-s2bspec-4).
- **Tests:** an engine test at 65 × 498 in one process, a 64-process regtest with seven kill points and exact amounts, a 65-member refusal before any seat, and the memory and time budget recorded in `docs/notes/big-factory.md` (section 8).
- **Decisions:** ten, D-s2bspec-1 to D-s2bspec-10 (section 11). Two markers, MT-61 and MT-62.

## 1. Sources

**The designer, first-hand** (Delving Bitcoin raw posts 1242/1 and 1143/1, fetched 2026-12-12; line numbers are of the raw post).

- Size is not given as a maximum. The one scale word is "several dozen clients" (1242/1:502), about the cost of a unilateral exit through a tree, not about signing. The worked examples use 8 clients (1242/1:281, :552).
- Signing is n-of-n: the timeout-sig-tree is "enforced by consensus signing of all participants" (1242/1:275). Every client of a node must sign it.
- Gathering parties is the scaling problem he names: "As the number of users sharing a single UTXO increases, the probability of one or more of them being offline increases. Thus, when scaling to large numbers of end-users, resilience against some of the end-users not being able to come online is a necessity" (1242/1:17); mobile clients can be woken by notifications, "nevertheless" may be offline (1242/1:18). Clients "need to come online on the specific times that the LSP is constructing the new factory" (1242/1:895).
- Grouping by uptime: "bin them according to what time of a 24-hour day they are most likely to be online" (1242/1:947); "group together clients with high uptime and put them into higher-arity nodes" (1242/1:974).
- Nonce reuse: a client that reuses `R` "can leak a private key" (1242/1:406). His context is retained nonces for later signing; ours keeps secret nonces in memory only and never recreates one (`signing-round.md` 8), which is stricter and unchanged here.
- Order against the channel: the factory protocol "would need to pre-sign any offchain transactions *before* the `open_channel` message is sent" (1242/1:995). Our order (partial signatures, then the opening exchange, then the release) is unchanged at 64.
- **Silent:** message sizes, splitting, timeouts, memory, aggregation cost, and how many parties one round can gather. Those are ours.

**SuperScalar** (the upstream project; evidence only, `docs/design-2026-12/SOURCES.md`): 127 members as "the design maximum", tied to "128 MuSig2 signers" (saved copy of superscalar.win, 2026-12-06, as `05-member-cap.md` 2 cites it) [U]. BIP 327 has no such limit; our own check signed one root with 1,001 signers (`docs/notes/tree-scale-check.md`). The import's distribution builder refuses more than 230 members (`FACTORY_MAX_DIST_CLIENTS`, `GZ_PAYOUT_MAX_MEMBERS`, `tree.h:888`) [V].

**Ours:** `spec/signing-round.md` (draft 5 and its dated changes), `spec/messages.md` 5 and 7, `spec/journal.md` 7 and 9, `spec/terms.md` 4.1, 4.2, 4.2a, 7; `docs/full-scope/05-member-cap.md`; `docs/notes/big-factory.md`; plan draft 5 section 4 Slice 2b; register rows 19, 111, 117, 118, 180; the code on `main` at `ac7f794b`.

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
| Lobby seats | 32 | `core/lobby/include/gazpacho/lobby.h:69`; `SLOT_MAX_SEATS` `internal.h:650` | target + standbys | 64 + standbys |
| Connections | 64 | `GZ_NODE_MAX_CONNS`, `GZ_LOBBY_MAX_CONNS` (asserted equal, `internal.h:705`) | Peers at once, 16 of them unseated | seats + 16 |
| Channels per node | **4** | `GZ_NODE_MAX_CHANNELS`, `internal.h:258` ("smaller until the opening (SL2-B9) ... set the real number"); the signer binds `GZ_SG_CH_MAX` 16 | The host's live channels | 64 per factory |
| Host exit watches | 191 | `GZ_NODE_EXIT_HOST_WATCHES`, `node.h:515` | Outpoints per factory | 2T + 2n − 1 = 497 (tree only, the static assert's formula) |
| The host's step | 2 MiB, less 128 KiB (1,966,080 bytes) | `SG_MAX_STEP_BYTES`, `internal.h:244`; checked at sign-begin, `signslot.c:1048`, counting tree nodes only | One step's sends | 1.48 MB at [8]; 2.29 MB for a binary-only shape |
| Journal `round_started` items | 1 to 256 | `journal.md` 9; field 12 in `signing.h` | The host lists every item it sends nonces for | 434-510 |
| Work area for small records | 512 bytes | `GZ_SIGN_WORK_REC2`, `signing.h:166` | `round_started` and the rest | `round_started` grows to 2,169 at 512 items |

### 2.2 Memory, measured

Method [M]: a two-line C program that includes `gazpacho/signing.h` and prints `sizeof`, built with gcc-13 against the pinned secp256k1-zkp headers; then the same with a copy of the header whose three constants are set to 65, 65 and 512.

| Structure | Today (32, 32, 64) | Constants raised (65, 65, 512) |
|---|---|---|
| `gz_sign_t` (the whole engine, one per node) | 7,602,072 | **72,603,056** |
| `struct gz_sign_round` (one of 8 slots) | 490,880 | 6,530,232 |
| `gz_sign_def_t` | 58,176 | 455,168 |
| `gz_sign_kept_t` (one of 64) | 5,888 | 37,888 |
| `GZ_SIGN_MAX_MSG` (the engine's scratch message) | 266,726 | 4,329,574 |
| `GZ_SIGN_MAX_NONCES_MSG` | 8,678 | 68,710 (above one envelope) |
| `GZ_SIGN_REC_EXPOSURE_MAX` | 17,452 | 80,172 |

The secp256k1-zkp objects held per item: key-aggregation cache 197 bytes, session 133, secret nonce 132, partial signature 36 [M].

**Where the bytes go.** A round holds `nonce[items][signers][66]`, `nonce_sig[...][64]` and `psig[...][32]`: 162 bytes for every (item, signer) pair, used or not. At 64 members only 1,394 of 32,370 pairs exist (4.3%), because most items are signed by the host and one to eight members [I, section 3].

The channel part [M, same method on `core/node/internal.h`]: `chp_t` is 9,110,056 bytes at 4 channels; one `chp_chan_t` is 1,941,104. Member processes measured 42 MB RSS each at 16 and 23 members (`big-factory.md`, "Memory").

## 3. What a 64-member round holds

The model applies `terms.md` 4.2's split rule and `exit.md` 3.1's payout set: a distribution transaction on the funding output, a payout on every tree output into a child tree transaction except the leaf kickoff's output into its leaf transaction (that one too under #215), a channel payout and a spare payout per member (spare rule 1 keeps a 799-sat spare with its payout, `terms.md` 4.2a option (b)). Message sizes are `messages.md` 7.3-7.6's entry sizes plus a 102-byte envelope allowance and the 67-byte signature record. The model reproduces `05-member-cap.md`'s 434 items at 64 and 843 items and 2,492 slots at 127 [I].

| Members, shape | Tree T | Items (with #215) | Signer slots (with #215) | Deepest member: items, slots | `round_nonces` | `round_all_nonces` to the deepest | All `round_all_nonces` of one attempt | `round_propose` (8 KB funding) |
|---|---|---|---|---|---|---|---|---|
| 16, [4] | 45 | 106 (122) | 282 (314) | 11, 60 | 1,576 | 7,968 | 127,488 | 12,759 |
| 23, [8] | 62 | 147 (170) | 382 (428) | 11, 72 | 1,576 | 9,528 | 211,496 | 14,208 |
| 32, [8] | 89 | 210 (242) | 562 (626) | 11, 92 | 1,576 | 12,128 | 388,096 | 16,071 |
| **64, [8]** | **185** | **434 (498)** | **1,266 (1,394)** | **13, 174** (14, 176) | **1,844** | **22,800** (23,066) | **1,459,200** (1,476,224) | **22,695** |
| 65, [8] | 188 | 441 (506) | 1,290 (1,420) | 15, 188 | 2,112 | 24,632 | 1,504,904 | 22,902 |
| 127, [8, 4] (reference) | 358 | 843 (970) | 2,492 (2,746) | 13, 316 | 1,844 | 41,260 | 5,234,548 | 35,736 |

**Every shape the terms allow at 64** (`terms.md` 4.1: no interior level, or one or two levels of width 4 to 15; 55 valid shapes) [I]:

| | Least | Most |
|---|---|---|
| Items, without / with #215 | 338 / 402 ([4, 15]) | 446 / **510** (no interior level, binary all the way) |
| Signer slots, with #215 | 1,058 | 1,662 |
| A member's own items, with #215 | 12 | 18 |
| `round_all_nonces` to the deepest, with #215 | 23,834 | 36,090 |
| The host's step (all `round_all_nonces`), with #215 | 1,481,024 | **2,309,760** |

So **512 items and 2,048 slots** cover every shape at 64 members with #215's payouts, a member signs at most 18 items, and every member message fits one envelope. Only the host's step can pass its bound (`SG_MAX_STEP_BYTES`), for the deepest shapes; M2 must refuse those at the open (D-s2bspec-4).

## 4. The round's structure at 64

**Unchanged.** One creation tier; propose, check, nonces, distribute, verify and sign, verify, (the opening exchange for commitment 0 under design 2), result, accept, acknowledge (`signing-round.md` 5, 6). Each step is one message each way per member; the host waits for the slowest member of each step.

**Row 118 re-checked at 64: one tier stays right.** Tiers by depth would add one round trip per level (5 at 64) and wait for the slowest member five times, for no safety gain: nothing is at stake until the funding is buried, and the host funds last (H1). The designer's own order (pre-sign everything before `open_channel`, 1242/1:995) is one batch. No change.

**What the host does per attempt** (with #215, shape [8]) [I]:

| Step | Host receives | Host sends | Host CPU |
|---|---|---|---|
| Propose | — | 64 × 22.7 KB = 1.45 MB | 64 BIP 340 signatures |
| Nonces | 64 × ≤ 1,978 B | — | 896 nonce-signature checks |
| Distribute | — | 1,476,224 B in one step | — |
| Partials | 64 × ≤ 1,121 B | — | 896 partial-signature checks; 498 nonce aggregations and session setups |
| Opening exchange (design 2) | 64 commitment-0 exchanges | | 64 channels' commitment 0 (`channel.md` 8) |
| Result | — | 64 × ≤ 1,121 B | 498 aggregations and final BIP 340 verifications |
| Complete, ack | 64 acks | 64 completes | 128 signatures |

A member at 64 does what it did at 23 plus two or three items: 14 nonces, about 162 nonce-signature checks, 14 partial signatures.

**Where the round can now break** (kill points, each a regtest case in section 8.3):

| # | Who stops, when | What each side holds | Expected outcome |
|---|---|---|---|
| K1 | A member, after saving the proposal, before its nonces leave | Its `round_started` only | Host's nonce deadline; the member is left out; the next attempt reuses the outpoint (no partial signature left anyone) |
| K2 | A member, after its nonces, before `round_all_nonces` | Nonces sent, none signed | As K1; on restart the member answers the round only with `round_abort` (S2) |
| K3 | A member, after its partial signatures, before its commitment 0 | Exposure record (C7) | Host lacks that commitment 0 and releases nothing (G2); the attempt fails; the next is on a **new funding outpoint** spending the old input 0 (H11), without the member; the stopped member's round becomes Unfinished, then Dead when the new funding is buried |
| K4 | A member, after commitment 0, before the result | Exposure, commitment 0 | The host releases (every commitment 0 is stored); after restart the member's `round_status_request` gets the saved result; it acks; the factory goes Live with all 64 |
| K5 | A member, after its ack, before burial | Ack, the whole signed tree | Restart; funding buried; Live |
| K6 | The host, after every partial signature, before release | Partials from 64 members | H13: a new attempt on a new outpoint; every member's old round is Unfinished, then Dead at the new burial |
| K7 | The host, after broadcasting the funding, before burial | Every ack | Restart; the funding engine follows the saved funding; Live |

K3 is the 64-member case of plan draft 5's "one dropping mid-round": the new attempt has fresh nonces, a new round identifier, 63 members, and its limits checked again at the proposal.

## 5. Timeouts, attempts and the creation cap

**Step timeout.** The terms allow 60,000 to 600,000 ms (`terms.md` 3, term 22); the host uses it for `nonces_due_ms` and `sigs_due_ms` (`signslot.c:1044-1045`). Nothing in a 64-member step needs more: the host's largest send (1.48 MB) takes about 1.5 s at 1 MB/s [I]. **Recommended: no change to the range**; the 64-process regtest records each step's wall time, and signet (Slice 7) measures it over Tor (D-s2bspec-5).

**Attempts** [I, a Monte Carlo of 20,000 rounds per row: each member fails each of two steps independently with probability q; failed members are left out of the next attempt; only a failure after partial signatures were released moves to a new outpoint and adds to a member's unresolved creations]:

| Members | q per step | Attempts, mean | Attempts after a release, mean | Most after a release seen | 16 or more after a release | Members at the end: median, 5th percentile |
|---|---|---|---|---|---|---|
| 23 | 1% | 1.56 | 0.25 | 5 | 0 | 23, 20 |
| 64 | 0.5% | 1.87 | 0.37 | 7 | 0 | 64, 60 |
| 64 | 1% | 3.39 | 0.84 | 15 | 0 | 62, 54 |
| 64 | 2% | 8.59 | 1.89 | 17 | 0.02% | 53, 34 |
| 64 | 5% | 19.39 | 2.53 | 13 | 0 | 20, 9 |
| 127 | 1% | 9.83 | 2.10 | 20 | 0.055% | 115, 88 |

At 99% reliability per member per step, a 64-member round needs about 3.4 attempts, each at most four step timeouts long (about 4 minutes at 60 s), so a **30-minute signing budget** covers it with room [I]. At 95% the round shrinks to about 20 members before it succeeds: the honest answer at that reliability is standbys and uptime grouping (1242/1:947), not a longer budget.

**Row 180, the 17th-creation cap, re-checked at 64.** A member holds at most 16 unresolved creations of one lobby (`GZ_SIGN_ARCHIVE_MAX`, C7). The table's "16 or more after a release" column is that cap's reach: zero at 1% and 0.02% at 2%. The cap stays at 16; a lobby that reaches it refuses the attempt (reason 129), fail closed (D-s2bspec-6).

## 6. Aggregation and verification cost

Method [M]: a C benchmark against the pinned secp256k1-zkp static library (`-O2`), test keys, timing key aggregation, nonce generation, nonce aggregation, session setup, partial signing, partial-signature verification, partial-signature aggregation and BIP 340 verification at n signers; run through the server's heavy-run gate so that other jobs do not inflate it.

Results (microseconds per call; 50 repetitions, one signer set; secp256k1-zkp at the pinned commit):

| Signers n | Key aggregation | Nonce generation | Nonce aggregation | Session setup | Partial sign | Partial verify | Partial aggregation | BIP 340 verify |
|---|---|---|---|---|---|---|---|---|
| 2 | 48.7 | 65.3 | 7.4 | 52.7 | 1.3 | 192.2 | 0.1 | 49.2 |
| 3 | 90.3 | 68.0 | 8.2 | 53.2 | 1.7 | 144.0 | 0.1 | 49.4 |
| 5 | 181.4 | 74.3 | 9.7 | 55.9 | 1.5 | 136.4 | 0.1 | 48.8 |
| 9 | 336.9 | 68.1 | 11.2 | 55.1 | 1.2 | 128.5 | 0.2 | 55.4 |
| 65 | 2,782.9 | 69.9 | 47.3 | 55.1 | 1.4 | 100.0 | 1.4 | 48.1 |
| 129 | 5,435.3 | 62.5 | 81.4 | 50.6 | 1.1 | 88.1 | 2.8 | 49.4 |

Key aggregation costs about 43 microseconds per key and is the only operation that grows with the signer count; partial verification and BIP 340 verification do not grow. **Partial-signature aggregation is negligible**: 1.4 microseconds for 65 partial signatures.

**The host's CPU per attempt at 64** (shape [8], with #215) [I, from the table]: key aggregation over all 1,394 slots about 60 ms; 896 nonce-signature checks 44 ms; 498 own nonces 33 ms; 498 nonce aggregations and session setups 32 ms; 896 partial verifications about 120 ms; 498 final verifications 24 ms: **about 0.31 s**. A member's share is under 20 ms beyond rebuilding the tree, which `big-factory.md` measured at 0.35 s for every key of a 358-transaction tree in one process. CPU is not what limits a 64-member round; gathering the members is (section 5).

## 7. Changes, one by one

### 7.1 Sets: 256-bit participant sets

Every uint32_t participant mask becomes a 32-byte set type with `set`, `has`, `count` and `and-not`, the same width as `exit_plan`'s owed bitmap and `GZ_TREE_MAX_MEMBERS` (256) [P]. Touched: `struct gz_sign_round` (`have_nonce`, `have_psig` per item become per-slot bits, section 7.3; `blamed`, `acked`, `excused`), `gz_sign_kept_t` (`blamed`, `acked`, `excused`, `item_signers`), `gz_sign_retry_in_t.blamed`, the `commit0` hook's `missing`, `gz_sign_partials_missing`, `members_mask` and `members_missing` in `signing.c`, `round_ended` field 8 (`blamed`, u32 today: becomes up to 32 bytes, section 7.6), the node's `closeslot.c` `ready` and `answered`, and the lobby host's seat masks. A grep for `uint32_t` in those files is the checklist; a unit test sets participant 64 and 255 in every set and asserts it survives save and start.

### 7.2 Ceilings, and the static-assert split

Three ceilings replace the two constants [P]:

| Ceiling | Value | Replaces | Why this value |
|---|---|---|---|
| `GZ_SIGN_MAX_PARTICIPANTS` | 65 | 32 | Host + 64 members (stage A). One constant, also the signer ceiling of an item |
| `GZ_SIGN_MAX_ITEMS` | 512 | 64 | Every shape at 64 with #215: at most 510 (section 3) |
| `GZ_SIGN_MAX_SLOTS` (new) | 2,048 | items × signers | Every shape at 64 with #215: at most 1,662 |
| `GZ_SIGN_MAX_OWN_ITEMS` (new) | 32 | items, for a member's own messages | A member signs at most 18 at 64; 32 also covers 127's 14 |

`signing.c:24`'s one assertion splits into four, each with its own message:
1. `GZ_SIGN_MAX_OWN_ITEMS <= GZ_RMSG_MAX_ENTRIES`: one party's items fit one message's entry list (256);
2. `GZ_SIGN_MAX_PARTICIPANTS <= 256`: participant sets are 256 bits;
3. `GZ_SIGN_MAX_ITEMS <= 65535`: `n_items` stays a u16;
4. `GZ_SIGN_ARCHIVE_MAX <= GZ_RMSG_MAX_ENTRIES`, as today.

The host signs every item but sends no `round_nonces`; its nonces travel inside `round_all_nonces`, per member, so `GZ_SIGN_MAX_ITEMS` no longer has to fit one message. A member's own item count is checked against `GZ_SIGN_MAX_OWN_ITEMS` when its builder returns (reason 9).

`internal.h:1060` (`GZ_SIGN_MAX_ITEMS * 3u <= GZ_TREE_MAX_NODES`) becomes "a signed tree's nodes fit the exit engine": the tree prefix of a design-2 round (items 0 .. T − 1, `propose.c:102-105`) is at most `GZ_TREE_MAX_NODES`, checked where the exit plan is made. `exitslot.c:1058` compares the tree prefix (`n_nodes <= n_items`, the payouts after it), and `zbgate.c:56` takes `n_nodes` from the tree, not from `n_items`. Both belong to SL2-B9's design-2 round in the node; 2b only states the rule they follow.

### 7.3 Memory: a sparse slot pool, static

[P, D-s2bspec-2] A round keeps:
- per item (512): its definition (`gz_sign_item_t`, 840 bytes, the unsigned transaction dominating), cache, digest, tweak, session, final signature, secret nonce and serial (about 600 bytes), and `first_slot`, a u16 index into the round's slot table;
- per slot (2,048): participant index, public nonce (66), nonce signature (64), partial signature (32), two flag bits: about 164 bytes;
- the proposal (bounded by the formula of 7.4, 22,729 bytes at 65 participants), and a member's own saved messages, bounded by `GZ_SIGN_MAX_OWN_ITEMS`.

Slots are laid out item by item, in the item's signer order, when the builder's definition is accepted; `first_slot[i] + k` is signer k of item i. A round whose slots would pass 2,048 is refused before any nonce (reason 9; M2 has already refused such terms at the open, 7.5).

Estimated sizes [I]: one round about 1.12 MB (446 KB of definitions, 308 KB of per-item crypto state, 336 KB of slots, the rest messages); 8 round slots 9.0 MB; the 64 kept rounds 3.2 MB (finals of 512 items, 256-bit item signer sets); the exposure set and the rest unchanged, 3.3 MB (7,602,072 − 8 × 490,880 − 64 × 5,888 bytes, measured). **About 15.5 MB per process**, against 7.6 MB today and 72.6 MB for the constants raised as they stand. The code PR states the measured figure in `big-factory.md` with the same `sizeof` method.

`GZ_SIGN_MAX_MSG`, the scratch for the largest message the engine builds (a host's `round_all_nonces` to one member), becomes `38 + 64 + GZ_SIGN_MAX_OWN_ITEMS × 6 + 130 × GZ_SIGN_MAX_OWN_ITEMS × GZ_SIGN_MAX_PARTICIPANTS` = 270,694 bytes, about today's 266,726.

### 7.4 Message bounds as formulas

Every bound in `signing.h` is written in the four ceilings, P = 65, I = 512, S = 2,048, I_m = 32 [P]:

| Bound | Formula | At the ceilings | Limit it must meet |
|---|---|---|---|
| `GZ_SIGN_MAX_PROPOSAL` | 38 + 1,024 + 8,192 + 130·P + (16 + 4 + 43·P + 34·P) | 22,729 | 1 MiB (the host may split, `messages.md` 5) |
| `GZ_SIGN_MAX_NONCES_MSG` | 38 + 64 + 134·I_m | 4,390 | 65,495 (members never split) |
| `GZ_SIGN_MAX_LIST68_MSG` (partials, results) | 38 + 64 + 68·I_m + 67 | 2,345 | 65,495 |
| `GZ_SIGN_MAX_MSG` (all nonces to one member) | 38 + 64 + 6·I_m + 130·I_m·P | 270,694 | 1 MiB |
| A tier result's finals saved by the host | 68·I | 34,816 | The journal's 8 MiB entry |

A member's actual messages are far below these (section 3). Each bound gets a static assertion against its limit. The host's own split path is the transport's (`ports/net/peers.h:145`: "only the host splits"); at 64 it is not used by any round message, and section 8.1's size test asserts that.

### 7.5 M2 at the open: one limits check

[P, D-s2bspec-4] `gz_terms_check_tree_size(t, max_nodes)` (`core/tree/terms.c:252`) becomes `gz_terms_check_round_size(t, limits)`, called where M2 is called today (`core/lobby/fit.c:95` for the host, `core/lobby/member.c:387` for a member; the cap comes from `core/node/lobbyslot.c:294`, `:317`). For the target's tree it computes and compares:
- participants: target + 1 ≤ P;
- items: tree transactions + payouts (+ the kickoff payouts under #215) ≤ I, the count of `05-member-cap.md` 3.2, which balance-gate item **B0-2** lands first;
- signer slots ≤ S;
- the most items any one member signs ≤ I_m;
- the host's step bytes (every member's `round_all_nonces`) ≤ `SG_MAX_STEP_BYTES` − 128 KiB, by the formula `signslot.c:945` uses today, extended with the payouts.

A host refuses its own terms (`400 bad_terms`), and a member refuses the lobby on receipt, before any seat and before any coin moves, as M2 does today. `signslot.c:1048`'s check stays as a second, independent refusal.

### 7.6 Journal bounds

[P] Every Round-area bound in `signing.h:151-166` is restated in the ceilings:
- `round_started` field 12 (item indices, u32 each): 1 to I (`journal.md` 9 says 1 to 256); the record grows to 2,169 bytes at I = 512, so `GZ_SIGN_WORK_REC2` becomes a formula (≥ `GZ_SIGN_REC_STARTED_MAX`) instead of 512;
- `exposure` field 12 (72 bytes per own item) and field 16: in I_m, not I (a member saves only its own items);
- `round_signed` field 6 (68 bytes per final): in I;
- `round_ended` field 8 (blamed): a participant set of up to 32 bytes; a start reads the old u32 form as the first 32 bits, so a journal written before 2b still starts.

Nothing approaches `journal.md` 7's 8 MiB entry: the host's largest batch at 64 is the tier result plus 64 saved results and completes, about 34.8 KB + 64 × (1,121 + 233) ≈ 121 KB [I].

### 7.7 Lobby seats, connections, channels, exit watches

[P, D-s2bspec-7]
- `GZ_LOBBY_MAX_SEATS` and `SLOT_MAX_SEATS`: 32 → 80 (64 + 16 standbys). The static assertions allow it: a `start_sent` list of 80 × 419 bytes fits its 16-bit length (`act.c:34`, at most 156 seats), and 88 × (record + 8) = 2.96 MB stays under the lobby's 8 MiB (`act.c:38`, at most 137 seats) [V, arithmetic on `lobby.h:76`, `:103`].
- `GZ_NODE_MAX_CONNS` and `GZ_LOBBY_MAX_CONNS`: 64 → 96 (80 seats + 16 unseated).
- `GZ_NODE_EXIT_HOST_WATCHES`: 191 → the static assert's formula at the ceilings, 2·T_max + 2·n − 1 with T_max = 191 at 64 members: 509.
- **`GZ_NODE_MAX_CHANNELS`: 4 → 64 on the host, kept at 4 on a member.** One channel slot is 1.94 MB today; 64 static slots are 124 MB in every process, member processes included. Recommended: the channel table becomes caller-allocated memory like `sign_mem` and `exit_mem` (`node.h` `gz_node_sign_size`, `gz_node_exit_size`), sized by role: 64 slots for a host, 4 for a member, so a member process does not carry the host's table. Why one slot is 1.94 MB is measured in the code PR (the HTLC tables, the penalty entries and the engine state), and shrinking it is a separate FAST/SAFE item. The signer's `GZ_SG_CH_MAX` (16) rises to 64 with it.

### 7.8 The interim size cap

Plan draft 5 (Slice 2b, "Interim cap", B-R2-L3): the code supports 64 from here; the host's term maximum and the member's accepted maximum stay at the largest size proven on signet until Slice 7 graduates.

[MILESTONE-ONLY] MT-62, The interim member maximum. Here: the host's term maximum and the member's accepted maximum stay at the largest size proven on signet while the engine's ceiling is 64. Real 1.0: 64, once Slice 7's 64-member signet run graduates; 127 only after its measurements. Designed: `docs/full-scope/05-member-cap.md` 11.

The member's accepted maximum is one of its conditions (`safety-rule.md` C8 member-count row: "inside its conditions"; `terms.md` 9), defaulting to that proven size; the engine's ceiling (65 participants) is the hard refusal above it.

## 8. Tests that prove it

Each test asserts outcomes: amounts, txids, who can spend, and the refusal's exact reason.

### 8.1 Unit and engine tests (one process, test keys)

- **E-64:** the signing engine at 65 participants and 498 items (shape [8] with the kickoff payouts), and at 510 items (binary, the largest): every final signature verifies against the transaction's bytes; every member's tree digest is equal; the host's nonce count is 498; each member's message sizes equal section 3's table to the byte.
- **E-65:** a 66-participant proposal and a 513-item definition are refused before any nonce (reason 9), with nothing saved but the refusal.
- **E-SETS:** participant 64 blamed, acked and excused; saved and read back at a start; a pre-2b `round_ended` with a u32 `blamed` reads as the same set.
- **E-SLOTS:** a definition whose slots would pass 2,048 is refused; at exactly 2,048 it signs.
- **M2-64:** at shape [8], 64 members accepted and 65 refused at the open, by the host (`bad_terms`) and by a member on receipt; a binary-only 64-member shape refused for the host's step bytes; with B0-2's count, R-B0-2's figure recomputed for the new ceilings. Each refusal before any seat, with the lobby's state and the host's coin unspent asserted.
- **SIZES:** the encoder at 64 for all 55 shapes: every member message within one envelope; the host's step within its bound or refused by M2.
- **MEM:** `sizeof(gz_sign_t)` and the role-sized channel table asserted below stated ceilings (a test, not a comment), so an accidental dense table fails CI.

### 8.2 Simulator

- The signing simulator (`tests/signing/d2world.h`) at 64 members: crash and restart at each of K1 to K7 for one member and for the host, asserting the end state of section 4's table for every party.

### 8.3 The 64-process regtest (`program_big_factory`, nightly, label `slow`)

- **Setup:** host and 64 members as separate `gazpacho-test` processes on regtest, design 2, spare rule 1, 0.1 sat/vB, `channel_sat` 100,000, shape [8]; the owner's resource rule of 2026-12-09 (load and memory checked before each size, members started in batches of 8, a watchdog at 2 GB available). Ramp 16, 32, 64; 65 is refused at the open with no member started.
- **Asserts, the clean run:** the funding amount and txid; every member's tree digest equal; every channel output exactly c = 100,253; the two deepest members' exits with their exact fees; the distribution transaction's outputs, read from the chain after E, paying each member's payout script the amount the rules give; the ledger exact to the satoshi; every coin of the host's recovered.
- **K3 (a member stops after its partial signatures):** the first attempt releases nothing (no final signature on the wire, asserted from the host's log lines); the second attempt spends the first's input 0 on a new txid with 63 members; the stopped member, restarted, ends Dead for the first attempt once the second funding is buried; amounts as above for 63.
- **K4, K6, K7** as section 4's table, each in its own run, with the end states and amounts asserted. K1, K2 and K5 run in the simulator only (8.2), to keep the nightly time down.
- **Recorded, not asserted:** each step's wall time, the attempts, the host's and each member's peak RSS, the host's bytes sent per attempt, into `docs/notes/big-factory.md`.

**Resources** [I]: 65 processes at about 50 MB (today's 42 MB plus the engine's 8 MB growth) are about 3.3 GB, inside the owner's rule on this server. The run takes about 30 minutes, nightly only.

### 8.4 Mutants (the changed lines)

The set operations (an off-by-one at bit 32 and at bit 64), the slot index (`first_slot + k`), each new ceiling comparison in M2 (≤ against <), the four split assertions, the `round_ended` old-form reader, and the role-sized channel table's size. Each is killed by a named test above. The full mutation run is nightly, on GitHub.

## 9. Spec edits (made in the code PR, after this pass is reviewed)

| File, section | Edit |
|---|---|
| `spec/signing-round.md` 11 | Sizes at 64 (section 3's table) in place of the 512-member estimate's role as the planning figure; the engine's ceilings stated as P, I, S, I_m; the attempt model of section 5 |
| `spec/signing-round.md` 15 | The profile states the engine's ceilings as values, not prose |
| `spec/messages.md` 5 | A note: at 64 members no round message needs splitting; the host's split path stays for larger proposals |
| `spec/journal.md` 9 | `round_started` items 1 to I; `round_ended` blamed as a participant set, with the old u32 form read |
| `spec/terms.md` 7 | M2 is the limits check of 7.5 (items with payouts, participants, slots, own items, the host's step) |
| `spec/safety-rule.md` C8 | The member-count row: the one stated maximum stays 230 while the distribution is TRUC (row 19); the engine's ceiling is 64; the accepted maximum is the member's condition (7.8) |
| `docs/notes/big-factory.md` | The 64-process results, and finding 1 corrected (the participant bound is the engine's, not `messages.md`'s) |

[MILESTONE-ONLY] MT-61, Round sizes counted for one-member, advanceless trees. Here: section 3's counts and 7.2's ceilings assume one member per leaf and every interior level fixed. Real 1.0: shared leaves (K > 1) with sale steps, and the timed layer if taken in, change the item and slot counts; the ceilings are recomputed in Slice 6a's spec before any K > 1 round. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

## 10. Where this differs from 05

- **05 3.4 and 13 recommend allocating per round "sized from the frozen terms, under a hard ceiling"**, as plan draft 5 repeats ("per-round allocation under a ceiling"). This pass recommends a fixed, sparse slot pool instead (D-s2bspec-2): the core allocates nothing today (`node.h:406`: caller-allocated, "holds no pointers of its own"), and the sparse layout gives the memory saving without an allocator.
- **05 3.3 lists six limits; this pass adds three** that stop a design-2 round at 64: the channel table of 4 (7.7), the exit-plan and zero-balance code that read items as tree nodes (7.2), and the host's step bound checked only at sign-begin (7.5).
- **05 6.5's sizes are for 127**; section 3 gives them at 64 and for every shape, with and without #215.

## 11. Decisions

- `[OPTIONS] D-s2bspec-1 The participant set's width — designer: silent; 05 10: 256-bit sets; code: uint32_t masks — options: (a) 128-bit sets; (b) 256-bit sets; (c) sorted index lists — choice: (b), the width of exit_plan's owed bitmap and GZ_TREE_MAX_MEMBERS, so one ceiling (256) everywhere, above the design-2 maximum of 230; the 65-participant ceiling stays a separate constant — revisit above 256 members.`
- `[OPTIONS] D-s2bspec-2 How the engine's memory scales (departs from plan draft 5's "per-round allocation" and 05 10 (b)) — measured: 7.6 MB today; 72.6 MB with the constants raised as they stand; designer: silent — options: (a) raise the constants, dense tables (72.6 MB a process, 4.7 GB across a 65-process regtest); (b) an arena in caller memory, each round sized exactly from its definition, offsets not pointers (smallest, a member's round about half a host's; an allocator, fragmentation and compaction in the isolated core); (c) a fixed sparse slot pool per round, ceilings 512 items and 2,048 slots (about 15.5 MB, no allocator) — choice: (c): the saving is in the slots, which (c) captures; the core keeps its rule of fixed, caller-allocated memory with no pointers; a refusal is a ceiling comparison at the open — revisit at stage B (127, 2,746 slots with #215), or if the regtest's measured RSS is above 20 MB a member.`
- `[OPTIONS] D-s2bspec-3 The item ceiling — counts at 64: 434 (shape [8]), 498 with #215, 510 the largest shape — options: (a) 448 (no #215); (b) 512; (c) 1,024 (stage B ready) — choice: (b): covers every shape at 64 under either answer to OD-1, and 127 is not in this slice; (c) doubles the per-item memory for a size not yet measured — revisit at stage B or if OD-1 adds payouts beyond #215's.`
- `[CRITICAL] D-s2bspec-4 M2 must check every round limit at the open — signslot.c:1048 checks the host's step only at sign-begin, counting tree nodes only; a binary-only 64-member shape passes M2 and needs 2.29 MB against 1.97 MB — options: (a) M2 checks items with payouts, participants, slots, a member's own items and the host's step bytes; (b) raise SG_MAX_STEP_BYTES; (c) send round_all_nonces over several steps — choice: (a), with signslot.c:1048 kept as a second check: a lobby is never filled for a round that is then refused, and the refusal costs no seat and no coin; (b) and (c) move the limit without removing the late failure — revisit if a shape the host wants is refused for the step bound alone, then (c).`
- `[OPTIONS] D-s2bspec-5 Timeouts at 64 — terms.md 3: step_timeout 60-600 s, signing budget up to a day; designer: clients come online "on the specific times" (1242/1:895) — options: (a) keep the ranges; (b) raise the minimum step timeout for large lobbies — choice: (a): the host's largest step is about 1.5 s of sending; the step timeout is for a slow or reconnecting member, which does not grow with the count; a host offering 64 should set a signing budget of about 30 minutes (section 5) — revisit with the regtest's step times and Slice 7's signet times over Tor.`
- `[UNCLEAR] D-s2bspec-6 Row 180's cap at 64 — C7: at most 16 unresolved creations of one lobby (GZ_SIGN_ARCHIVE_MAX); the model: reached in 0.02% of 64-member rounds at 2% failure per step, never at 1% — options: (a) keep 16; (b) raise it with the size — choice: (a): a reached cap refuses (reason 129), fail closed, and costs time only; raising it lengthens what a member watches — revisit with signet's measured failure rate (Slice 7).`
- `[OPTIONS] D-s2bspec-7 The host's channel table at 64 — internal.h:258: 4 channels; one channel slot measured 1,941,104 bytes; a design-2 round needs every member's commitment 0 before release (G2) — options: (a) raise the constant to 64 for every process (about 124 MB each, members included); (b) caller-allocated channel memory sized by role (64 slots on a host, 4 on a member); (c) shrink a slot first — choice: (b) now, (c) measured and taken as its own item: a member process must not carry the host's table; (b) follows the existing sign_mem and exit_mem pattern — revisit if (c) brings a slot under about 100 KB, when one static size is simpler.`
- `[UNCLEAR] D-s2bspec-8 "65 × 434 refused cleanly" (plan draft 5, Slice 2b tests) — read as: 65 members refused at the open, or the 65-participant, 434-item round itself — options: (a) the first; (b) the second — choice: both are tested: E-64 signs the 65 × 434 (and 65 × 498) round; M2-64 and E-65 refuse a 65-member lobby (66 participants, 441 items, 506 with #215) and a 66-participant or 513-item definition — revisit if the plan's author meant something else.`
- `[OPTIONS] D-s2bspec-9 Splitting messages at 64 — messages.md 5: the host may split up to 1 MiB, members never; the model: every member message at 64 is at most 36,090 bytes — options: (a) no engine change, the transport's split path left for larger proposals; (b) the engine splits per item — choice: (a): nothing at 64 needs it, and SIZES asserts it for every allowed shape — revisit at stage B (a 127-member proposal is 35.7 KB, still one envelope) or above about 300 participants (messages.md 7.2).`
- `[DEVIATION] D-s2bspec-10 The size, against SuperScalar — designer: no maximum, "several dozen clients" (1242/1:502), 8-client examples; SuperScalar: 127, "128 MuSig2 signers" — options: build to 127 now; build to 64 — choice: 64, the plan's stage A and 05's recommendation, inside the designer's "several dozen"; 127 rests on upstream's figure only and doubles every count here — revisit with the 64-member signet measurements of Slice 7.`

## 12. Pieces and order

One PR, one commit per piece, after Slice 2 (plan draft 5) and after B0-2 (payout counting in M2), and after SL2-B9's design-2 round in the node (B9-2) for the regtest:

1. Sets (7.1), with E-SETS.
2. Ceilings, the split assertions and bounds as formulas (7.2, 7.4, 7.6), with E-65, SIZES.
3. The sparse slot pool (7.3), with E-64, E-SLOTS, MEM.
4. M2's limits check (7.5), with M2-64.
5. Seats, connections, exit watches and the role-sized channel table (7.7).
6. The simulator kill points (8.2) and the 64-process regtest (8.3), with `big-factory.md`.
7. The spec edits of section 9.

Effort [I]: about 19.5 builder-days, as plan draft 5 counts (05's stage A, less the 2 days of spec), plus 2-3 for the role-sized channel table, which neither counted.
