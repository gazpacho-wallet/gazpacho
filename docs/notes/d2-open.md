# The production channel open from a design-2 factory (SL2-B9): the spec pass

**Spec pass S0 of SL2-B9, draft 2, 2026-12-13 (fix round 1; draft 1, 2026-12-12). SAFE lane:** keys, the signer, signing, transaction building and the safety rule. **Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed.** Two reviews come before any SL2-B9 code (the project rule for specs and designs touching keys, signatures or money).

**What governs.** This note governs SL2-B9's code together with the spec edits it lists in section 14. Where a spec section points here, this note is that section's text. It follows the precedent of `docs/notes/keys.md` 12. It is a marked, dated exception to the frozen proto specs (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19, register row 227).

**Source.** The planning review `sl2b9plan` (2026-12-12, on `origin/main` `93a6ba2a`): findings H-1 to H-3 and M-1 to M-7, items S-1 to S-9, and its PR order S0 → B9a → B9b → B9c → B9d. Each section below names the findings and items it answers.

**Marks.** [S]: a primary source was read for this draft (the designer's posts, fetched raw from delvingbitcoin.org on 2026-12-12, cited as topic/post:line). [C]: code read on `93a6ba2a` (file:line). [R]: reasoning, not yet checked by a test.

## Changes, 2026-12-13: fix round 1 (reviews revbsa and revbsb, both NACK)

| Finding | Change | Where |
|---|---|---|
| revbsa H-1 | Restart and resend rules rewritten to fit CN-7 (verification nonces in memory only). An opening interrupted by a restart, a lock or a reconnection after O1 is aborted, never resumed. Nothing carrying a nonce is resent after its sender lost the nonce, and no nonce is recreated. The host resumes only at K-H3 (every commitment 0 fully signed in the journal). T2 rewritten (D-sl2b9spec-12) | 6; 13 T2; `messages.md` 14.2; `signing-round.md` 7 |
| revbsa M-1 | The signer rebuilds a hold at start for every round holding a `channel_index` reservation not ended by Dead, not only acked or Live rounds | 7 TH-3; 13 T4 |
| revbsa M-2 | "Retired" affects allocation only. A reservation is retired only when its attempt is Dead, never at Abandoned. The signer derives for every reservation not ended by Dead | 4.1; `journal.md` 9.2 |
| revbsa M-3, revbsb M-3 | Transient UNKNOWN is only "signing engine busy" or "start not finished", and is bounded. After start, a missing round is a positive failure (D-sl2b9spec-9 revised) | 9 DZ-2; 13 T-U |
| revbsb M-1 | One in-memory allocator per (epoch, role), seeded from the journal and advanced when a reservation enters a batch. The signer refuses an (epoch, role, c) already recorded for another scope; a refusal is a storage fault (D-sl2b9spec-13) | 4.1; 13 T5; `keys.md` 12.2 |
| revbsb M-2 | The member's leaf depth d is computed at R1, saved in `round_signed` (field 20 of `channel_index`) and used at O1. `may_ack`'s depth must equal it | 3.2; 4.1; 8 |
| revbsa L-1, revbsb N-2 | SD-1's refusal of O1 dropped; the clamp min(`host_stop_credit`, `stop_bound`) kept, with the member's own M. No `M_host_floor` | 8; 13 T7; `messages.md` 14.2 |
| revbsa L-2 | `channel_ready`, and any credit, need the member's own `commit0` record. A late-Live factory without one opens no channel | 3.2 R9; 5 |
| revbsa L-3 | A reservation is reused only for the same (`channel_id`, `round_id`) | 4.1 |
| revbsa L-4, revbsb L-5 | The signer recomputes `scope` from the terms bytes, checks it against its slot's scope, takes the host key from those terms, and builds the hold only from the proposal whose `round_id` it signed | 7 |
| revbsa L-5 | S5's batch is anchored by the channel engine itself | 6 OF-8; `journal.md`; `channel.md` 9.4 |
| revbsa L-6 | S-C cites `chanpart.c:403`. B9c removes the payment engine's stop-date stand-in and `path_seq1 = 0`; S-B and S-C are the last two locks | 10 |
| revbsa L-7 | The journal order rule is keyed on `channel_open`'s funding-outpoint field | `journal.md` 9.2 |
| revbsa L-8 | Term 40 governs purpose-1 proposals only. Later rounds take the profile from the held set | 2 |
| revbsa L-9, revbsb L-6 | MT-56 to MT-58 moved to section 2 of `docs/MILESTONE-TEMPORARY.md` | — |
| revbsb L-1 | Moot under OF-5 (O1 is never resent). A second, different O1 is refused with reason 131 | 6 OF-2 |
| revbsb L-2 | Before release, a status request gets no result (OF-9) | 6; 13 T0 |
| revbsb L-3 | Member-side S-A: a release member accepts term 40 only from B9b | 10 |
| revbsb L-4 | "Both removed outside B9d" becomes a repository check, owed with B9b: while MT-58's marker exists, both lock lines must be present | 10; 13 |
| revbsb L-7, revbsa N-2 | `gz_journal_type_known` gains `0x0005001c`; opening such a journal with an older binary is unsupported (it fails `unknown_record`, closed) | `journal.md` 9.2 |
| revbsa N-1 | The channel amount is called the capacity (`chan_amt`), never "c" | 8; 13 |
| revbsa N-3, revbsb N-1 | Citations: the TLV is at 1242/1:988, `csv_delta` at :1004-1005. `option_zeroconf` (:997) is recorded as a deviation (D-sl2b9spec-14) | 1 |
| revbsb N-3 | `safety-rule.md` 4.3's kept bullets were checked against the new texts and agree; none is superseded | `safety-rule.md` 4.3 |

## Changes, 2026-12-28: the openings O1 to O4 in code (SL2-B9 B9b's rest, part one)

SAFE lane; not itself reviewed. In code: the host's hold and reservations after the last partial signature, O1 to O4 as real messages (`core/node/chanpart.c`), K the key of the seat's payout script (`payout_key` of `node.h`; D-b9b3-13), OF-1, OF-2, OF-4, OF-5, OF-7 and OF-8, and the step timeout (`gz_sign_opening_step`). A failed opening is `signing.opening` (rule 733, reason 131). Left to part two: R4's save of the result and K-H3 (OF-6), D-b92-10, `channel_ready` at Live, T2 to T5 and T-S, and MT-54's removal. Table 6.2 holds with one difference: at K-H3 the attempt still fails. No design-2 factory is funded yet: `spec/exit.md` 6.8 refuses the host's exit plan until the host's design-2 recovery is built (D-b9b3-9), so T1 stops after the complete, acked opening. Rows D-b9b3-1 to D-b9b3-20 in section 15.

## Changes, 2026-12-30: `channel_ready` at Live, and the host's resume (SL2-B9 B9b's rest, part two)

SAFE lane; not itself reviewed. In code: R4's save of the tier result before the first O1, and the host's resume at K-H3 and nowhere else (OF-6; `host_resumes` in `core/signing/signing.c`, `gz_chp_commit0_saved` in `core/node/chanpart.c`); R9 on both sides, with the record `channel_live` (`journal.md` 9.2), the payment address the host draws (`payment.md` 1), `channel_ready` after every `channel_reestablish` at commitment 0 (`messages.md` 14.3), and the channel of an earlier attempt that is funded after all bound at once (D-b9b3-15's (b)). Table 6.2 holds whole. Still left: D-b92-10, T2 to T5 and T-S between separate programs, and MT-54's removal. No design-2 factory is funded yet (D-b9b3-9), so between separate programs no factory goes Live either. Rows D-openpart2-1 to D-openpart2-7 and D-fix458-1 to D-fix458-5 in section 15.

## Contents

0. Summary
1. What the designer and SuperScalar say
2. What makes a lobby design 2 (H-2, S-1)
3. The design-2 round in the program (B9-1, B9-2)
4. The channel index, the receive key K and the channel payout (M-1, S-2, P-1 to P-4)
5. The opening messages: the spec and the engine made to agree (M-2, S-4)
6. Opening failure and kill points (M-3, S-3)
7. The signer's tree hold for both roles (M-4, S-7; row 591 (b))
8. The channel's terms and dates from the factory (B0-8, M-7, S-5)
9. `design2` for the payment engine (M-5, S-6)
10. What stays switched off until the balance gate closes, and the exact switch (S-8)
11. Owner decisions each part depends on (H-3)
12. The PRs that build it
13. Outcome tests, per rule
14. Spec edits made with this note, and the numbers taken
15. Decisions

## 0. Summary

- **A lobby is design 2 when its signed outer terms carry `tree_design` = 2** (new outer term, type 40, `terms.md` 3). Absent, the lobby is INTERIM: it holds no balance, ever. The host's proposal builder, the member's `gz_tree_member_profile`, record 64 in `ready`, records 44, 52 and 64 in `round_propose`, and the zero-balance gate all read this one term. None reads a flag (section 2).
- **The host never funds and never releases a result before the rules allow it.** It funds only with every ack (H1). It releases no final signature until every member's commitment 0 is stored (G2). The member acks only with its own commitment 0 stored and every payout held and journaled (section 3).
- **The channel index c is reserved in its own journal record, `channel_index` (`0x0005001c`).** The record is saved before any key of c is derived. It is taken from one allocator per (epoch, role), never reused, and rebuilt from the journal at every start. The signer refuses one c for two scopes. K comes from the one receive allocator. The channel's payout is the seat's record-64 script (section 4).
- **The opening uses the spec's four messages (1024, 1026, 1028, 1030), and the engine changes to match them.** The engine's stand-in, which signs commitment 0 in 1044, is withdrawn. `open_channel` gains the host's two stop dates (records 36 and 38) (section 5).
- **S5 moves.** It is saved before `funding_signed`, not "before the first partial signature", which contradicted `channel.md` 8.1. The `channel_index` reservation takes S5's old place in the round's partial-signature batch (section 6).
- **Every kill point is listed for both roles** (section 6). Verification nonces live in memory only (CN-7), so an opening interrupted after O1 is aborted, never resumed, and no nonce is ever recreated. A host restart resumes an attempt only when every commitment 0 is already fully signed in the journal. Otherwise the attempt fails, and the next attempt uses a new outpoint (H11).
- **The signer builds its own tree hold** for both roles. It builds it from the saved proposal by core/tree's rules, never from tree bytes the node hands it. With no hold, there is no bind (section 7).
- **Every channel term has one stated source** (section 8): a lobby term, a member condition, the held tree, or a protocol constant. The member's `min_expiry_delta` is (d + 4)·A + (B − 1) + M, with d its leaf depth, computed at R1 and saved before the first partial signature. The tip used is the counted tip.
- **`design2` is derived** per channel from the gate's answer at every start (section 9). It is never saved and never set by a flag. A transient UNKNOWN (a busy signing engine, or a start not finished) starts no exit, and is bounded.
- **Off until the balance gate closes** (section 10): `cc->design2` stays 0 in release, and the L8 stand-in stop stays as a second lock. The PR that changes either is B9d, and B9d merges only when every precondition in section 11 holds. `UNPROTECTED_MAX` is lifted by no SL2-B9 PR.

## 1. What the designer and SuperScalar say

**The designer, first-hand** [S]:

- **The order of the opening against the tree.** "The channel factory protocol would need to pre-sign any offchain transactions *before* the `open_channel` message is sent. Once the `funding_signed` message is exchanged, the participants can sign and publish the funding transaction of the actual channel factory" (1242/1:995-996).
  - **Ours** (section 3) keeps this order and is stricter. The members' partial signatures come first, then the channel exchange. The host releases the final signatures only after every commitment 0 is stored, and funds only after every ack (D-sl2b9spec-5).
- **`funding_created`** "only specifies the transaction ID and output index that hosts the actual channel" (1242/1:994).
  - **Ours:** neither side sends the outpoint. Both compute it from the held tree, and `channel_id` (the leaf txid) is the check (`channel.md` 8.2, CN-1).
- **The opening balance.** "The channels start with all funds owned by the LSP" (1242/1:386). "`push_msat` can be used" for a different start (1242/1:993).
  - **Ours:** the member starts at 0 (`channel.md` 8.4), and `push_msat` is not used.
- **A `channel_factory_identifier` TLV in `open_channel`,** with `protocol_id`, `factory_id` and `csv_delta`, for a base node with a factory plugin (1242/1:988, :1000-1005; `csv_delta` at :1004-1005).
  - **Ours:** the carrier is Gazpacho's own message type, on the lobby's own connection. `scope` (the lobby identifier) names the factory (`messages.md` 14.1), so no such TLV is needed. The designer's `csv_delta` corresponds to our `min_expiry_delta`, computed per member from its leaf depth (section 8). D-sl2b9spec-6 records this.
- **`option_zeroconf`.** "The initiator would indicate `option_zeroconf`", because the channel's funding may never be published (1242/1:997).
  - **Ours:** `channel_ready` waits until the factory's funding is buried and the member is Live (C11; `channel.md` 8.2). That is stricter. D-sl2b9spec-14 records this.
- **A limited channel lifetime.** "The hosted Poon-Dryja channels must also have limited lifetime" (1242/1:421).
  - **Ours:** the stop dates `host_stop_credit` and `host_force_by` (`exit.md` 4.4), taken from the factory in section 8.
- **Exit.** "Publishing the path from the root to their Lightning channel output, then unilaterally exiting the Lightning channel" (1242/1:318; 1143/1:167).
  - **Ours:** the channel's commitments must be completable from `channel_ready` on (C6's "holds"; `channel.md` CN-5).
- **Keys.** The client "must select new keys at each timeout tree" (1242/1:412).
  - **Ours:** per-lobby factory keys, and one fresh c per opening (section 4).

**SuperScalar (the import):** channels are set up after the tree by the import's own messages, with nonce pools exchanged by `MSG_CHANNEL_NONCES` [C: `core/superscalar/include/superscalar/channel.h:375-381`]. The import has no opening inside the creation round. Gazpacho does not use its channel code (`channel.md` 15). The design-2 payouts are Gazpacho's own (`core/tree/payout.c`). Nothing here comes from upstream draft PRs #508 or #512.

**Not said by the designer:** the leaf channel's script, the commitment-0 exchange, the client's receive key and the channel index. They are ours: `channel.md` CN-2/CN-3a, `keys.md` 12, and owner decision 16h(2) (row 214: the payout is never the factory key).

## 2. What makes a lobby design 2 (H-2, S-1)

**The rule** (`terms.md` 3, type 40, `tree_design`):

1. **The source of the profile.** A lobby is design 2 exactly when its outer terms carry `tree_design` = 2. The value is signed by the host with the terms, so it lies inside `scope` and every digest. Absent, the lobby is INTERIM. Any other value is refused on receipt, as an even record out of bounds.
2. **Fail closed.** An INTERIM lobby's factory never credits a member (`safety-rule.md` 12). Removing the term cannot turn a design-2 lobby into an INTERIM one under the same identifier, because `scope` changes.
3. **`gz_tree_member_profile(o)`** returns `GZ_TREE_PROFILE_DESIGN2` when `o` carries `tree_design` = 2, and `GZ_TREE_PROFILE_INTERIM` otherwise. It reads nothing else: no build flag, no slice, no saved value, no proposal field. The member passes its answer to `gz_tree_member_check` as `mi.profile` (today `signslot.c:728`, which returns INTERIM whatever the argument [C: `core/tree/propose.c:109-113`]). The proposal must then be of that profile. **Term 40 governs purpose-1 (creation) proposals only.** A later round on a held factory, and a purpose-4 close, take the profile from the held set (`safety-rule.md` 12), never from the terms. A held design-2 factory is never re-judged as INTERIM because its lobby's terms lack term 40, as a factory saved before term 40 under MT-55 does (fix round 1, revbsa L-8).
   - A design-2 lobby with an INTERIM proposal is refused, reason 9, before any nonce.
   - An INTERIM lobby with a proposal carrying records 44, 52 or 64 is refused, reason 9 (`safety-rule.md` 12 value 1).
4. **The host's builder** reads the same term. With `tree_design` = 2, `sg_tree` and `sg_def` build through `gz_tree_d2_propose` (`core/tree/propose.c:26`). The tier then lists every tree transaction and every payout, with the payout items after the tree items (G1). Without the term, they build the INTERIM tree as today.
5. **`ready` record 64** is sent exactly when the lobby is design 2 (`messages.md` 6.4).
   - A host refuses a `ready` in a design-2 lobby without it (`lobby_status` reason 5).
   - A host refuses a `ready` in an INTERIM lobby with it, also reason 5. The member never allocates a payout index for an INTERIM seat.
6. **Records 44, 52 and 64 of `round_propose`** are present exactly when the lobby is design 2 (`messages.md` 7.2). Record 52's value is 1, as `messages.md` 7.2 already requires of every new design-2 proposal. The spare rule is therefore set from the same place: a design-2 lobby proposes rule 1, and an INTERIM one carries no record 52. A design-2 lobby cannot be formed before the rule-1 builder exists (`terms.md` 4.2a; D-sl2b9spec-3).
7. **The zero-balance gate is unchanged.** It still derives the profile from the held set (`safety-rule.md` 12), never from term 40. Term 40 decides what is *proposed and signed*. The held bytes decide what is *credited*. A design-2 lobby whose held set fails the gate credits nothing.

**INTERIM lobbies after Slice 2.** They still form, with no term 40, and hold no balance (MT-19). The host program opens a new lobby as design 2 only from B9b on, and a release member accepts term 40 only from B9b on (section 10, switch S-A).

This is a first-milestone measure, MT-56, marked at `terms.md` 3 (type 40).

**Why a term and not the alternatives** (D-sl2b9spec-1):
- Keying on the software version (every lobby from version X on) is a flag in all but name.
- Keying on the presence of record 64 in readies or proposals lets the host choose the profile per attempt after members have joined. It also does not bind what a tower or a restored copy holds, since the outer terms are in every saved round.

**Cost:** D-b03spec-9 noted that a new outer term changes T1's bytes. T1 stays as it is (INTERIM, no term 40). A new vector, **T1-D2**, is T1 plus `tree_design` = 2, with its own digests (`terms.md` 11, owed).

## 3. The design-2 round in the program (B9-1, B9-2)

The round is `signing-round.md` 6's, with G1 and G2 (`DESIGN-2-BUILD.md` 4.1) and the opening of section 5 between steps 6 and 7.

### 3.1 Before the round (B9-1)

- **M-a. The payout index.** At the seat's first `ready` in a design-2 lobby, the member allocates its payout index from the one receive allocator (`exit.md` 3.4; `keys.md` 5 and 12.1, "one allocator").
  - It saves the index in the journal and as the guard's `payout_high` (`safety-rule.md` R6), in the batch before that `ready` is sent.
  - *In code from B9-1:* the journal's `payout_index` record and the node's receive floor. *From B9b's first piece (2026-12-16):* the guard's `payout_high` too, in that same batch (the guard's format 2, `storage-encryption.md` 10.1), and the node's receive floor is one past it after a restore from an older backup (D-b91-2 closed; revb9a L-1, revb9b L-4). The node tells that floor to the program at every start (`node.h` `payout_floor`); the wallet's receive allocator gives no address before it, nor below it, and reads the receive chain to it plus the gap, so an import or a restore that lost `receive.gzm` never hands out an index promised as a payout script (rev286a M-1). Format 3 (the channel list) is still not built.
  - It then sends `ready` with record 64 = the BIP 86 script at that index.
  - On `lobby_status` reason 130, the member retires the index and readies again with a fresh one (`messages.md` 6.4).
  - An index is never reused, including after reason 130 or a failed attempt.
- **H-a. The host fixes the script.** It keeps each seat's script fixed from the seat's first *accepted* `ready`, and refuses duplicates with reason 130 (`messages.md` 6.4). Record 64 of each proposal lists those fixed scripts.

### 3.2 The round, step by step

| # | Host | Member | Saved first (journal) | Who may move money after it |
|---|---|---|---|---|
| R1 | Builds the design-2 proposal through `gz_tree_d2_propose` (rule 1, records 44, 52, 64) and sends it | Checks it (C1 to C11, G1's payouts, `exit.md` 3.3), with `mi.profile` from term 40 | Member: `round_started` (S1 of `signing-round.md`) | Nobody |
| R2 | Collects nonces, sends `round_all_nonces` | Sends nonces for every tree item and every payout it signs | — | Nobody |
| R3 | Verifies every partial signature as it arrives (H2) | Saves, in one batch: the exposure record (C7, payouts listed), the `round_partial_sigs` bytes, and **the `channel_index` reservation of its channel**, with its own leaf depth d computed from the proposal it checked at R1 (section 4). Then sends the partial signatures | Member: that batch (`round_signed`) | Nobody: no final signature exists outside the host |
| R4 | With every partial signature verified: combines, verifies every final signature, and **saves the tier result** (`signing-round.md` 6 step 7's "saves the result"). **Releases nothing**, and answers status requests with no result (OF-9) | Waits (Signed) | Host: the tier result, with one `channel_index` record per member channel and its own `local_secret` | Nobody: the host holds results but G2 forbids their release |
| R5 | Runs one opening per member channel (section 5) | Takes part only for the channel of the proposal it accepted (`safety-rule.md` 4.3) | Section 6's table | Nobody |
| R6 | When the `commit0` hook says yes for **every** member (no bit of `missing` set): sends `round_tier_result`, then `round_complete` | Verifies the final signatures. Refuses the attempt if its own commitment 0 is not stored (G2: no ack, Abandoned at its unfinished deadline). Builds `payouts_held` and `bundle_written` (`held` hook). `may_ack`'s depth MUST equal the d saved at R3, else no ack | Member: `round_completed` with `payouts_held`, `bundle_written` and its ack tip and depth | Nobody |
| R7 | Collects acks | Sends `round_ack` | (as R6) | Nobody |
| R8 | **Funds only with every chosen member's ack** (H1), the exact funding transaction of the proposal | Watches the funding (C11) | Host: its funding records | The host's funding. Members' money: none until Live and the gate (section 10) |
| R9 | — | At burial: Live (C11). Writes `tree_profile` = the profile derived on the held set (`safety-rule.md` 12). Sends `channel_ready` when `channel.md` 8.2 allows **and its own `commit0` record exists**. A factory that goes Live without one (C11's late-Live path) opens no channel and credits nothing | Member: the Live batch with `tree_profile` | Payments: still refused until B9d (section 10) |

**The host holds back results.**
- It never sends `round_tier_result` or `round_complete` of a design-2 creation tier before the `commit0` hook answers yes for every member channel.
- It never signs or broadcasts the funding before every ack (H1).
- Both rules stand in every PR of section 12. In B9a, which has no opening, the hook answers no, so the attempt fails closed at the step timeout. That failure is what B9a's regtest asserts.

**`zbgate.c` reads a design-2 round** (B9-2 (d); M-6):
- It splits the round's items by the proposal's tree size: items 0 to n_nodes − 1 are tree transactions, and the rest are payouts.
- It passes the payouts to `gz_tree_held_d2_payouts`.
- It keeps the B0-3 gate condition: a rule-1 factory credits nothing without #215's kickoff payout held.
- A design-2 round whose items are not split this way answers UNKNOWN, and credits nothing.

## 4. The channel index, the receive key K and the channel payout (M-1, S-2, P-1 to P-4)

### 4.1 The reservation record

- **`channel_index` (`0x0005001c`, journal area 0x0005, `journal.md` 9.2).** Kept by both roles. It is anchored. Both sides know the channel's `channel_id` when they reserve: it is the leaf txid of the proposal's tree, which each side builds itself. Field 2 is that `channel_id`, as in every Channel record. It is the one Channel record allowed before its channel's `channel_open` (`journal.md` 9.2 order rules):

  | Field | Contents |
  |---|---|
  | 2 | `channel_id` (32): the leaf txid of the channel it is for, from the proposal's tree |
  | 4 | `u32` epoch |
  | 6 | `u32` c |
  | 8 | `u8` role (1 host, 2 member) |
  | 10 | `scope` (32) |
  | 12 | `round_id` (32) |
  | 14 | `u32` the slot's key index: the signer's slot (`scope`, epoch, key index) that c is recorded under at every start (B9-4, D-b94-1; rev270a L-1) |
  | 16 | the member's participant position (`u16`, in the host's records) |
  | 18 | `u8` state: 1 reserved, 2 used (a `channel_open` names it), 3 retired (its attempt Dead, C4(d)). A later state is a new record of the same `channel_id`, and states only rise |
  | 20 | `u8` d: the member's own leaf depth, computed from the proposal checked at R1 (member records; section 8) |

- **Saved before any key of c is derived.**
  - The member saves it in R3's batch, before its first partial signature, so the record exists before `accept_channel` can carry a key of c.
  - The host saves one per member channel in R4's batch, before the first `open_channel` of the attempt. *In code: in a batch of their own at the same point (D-b9b3-1).*
- **One allocator per (epoch, role)** (fix round 1, revbsb M-1; D-sl2b9spec-13). A member can be in creation rounds of several lobbies at once, and a host runs many factories. Two batches built before either is confirmed must not take the same c.
  - The node keeps one in-memory counter per (epoch, role), seeded at start to the highest c in the epoch's `channel_index` and `channel_open` records for the role, counting every state.
  - A reservation takes the counter plus 1, and the counter advances **when the reservation is put into a batch**, not when the batch is confirmed. A failed or unconfirmed batch never lowers it. Its c is simply skipped.
  - c is never taken from the signer's table.
  - Before the batch is written, a node-side check compares the new c with every loaded `channel_open` and `channel_index` record, bound or not, and with every reservation in batches not yet confirmed. A duplicate stops the operation as a storage fault.
- **One channel per c, never reused.**
  - A reservation names one (`channel_id`, `round_id`). Two reservations of one (epoch, role, c) with different `channel_id`s are a corrupt journal.
  - A restart for the same (`channel_id`, `round_id`) finds the same reservation and the same c. That is the same channel, not a reuse. Any other match on `channel_id` alone (another `round_id`, or a retired reservation) is refused as a corrupt or hostile state (fix round 1, revbsa L-3).
  - Any other channel gets a fresh c, even if the attempt that held an old reservation failed.
- **"Retired" affects allocation only** (fix round 1, revbsa M-2). Allocation already counts every state. A reservation is marked retired (state 3) only when its attempt is Dead (C4(d)), or when the member stops following it under C7's watch budget. It is never retired at Abandoned: an Abandoned creation can still go Live if its funding is buried later (C11; `signing-round.md` 7), and its channel then needs every key of c, for its own commitment and for its penalties. *In code (2026-12-28, D-b9b3-3): retired sooner in the one case with no such commitment: the opening failed while the member had completed no commitment 0 and signed none, or, at the host, the attempt's funding was never signed (6.3). At Dead both sides retire it.*
- A channel whose rebind fails at start does not free its c (#241 §5 item 2).
- **The signer is told, and refuses a second scope** (D-lobbykeys-4 (b); fix round 1, revbsb M-1). At start, and when each reservation enters a batch, the node calls a signer operation that records (scope, epoch, role, c).
  - The signer MUST refuse to record an (epoch, role, c) already recorded for a different scope. This is the same rule #241 applies to binds (`bind_c_once`), applied before any key of c is derived.
  - It derives a per-c key (basepoints, node id, onion ECDH, invoice, completion) only for a c recorded for the caller's scope whose reservation is not ended by Dead.
  - Either refusal is a storage fault: the node stops that channel's operation, says why (`chan-index-refused`), and derives nothing. It never answers 0 and continues.
  - The journal record is the guard, and the signer is defence in depth.
- **After a restore,** a new epoch begins (`journal.md` 8.2) and c starts again at 1 under it. No old (epoch, c) is reachable except under `keys.md` 12.2's two exceptions.

`keys.md` 12.2's "saved in the `channel_open` record" becomes "reserved in the `channel_index` record" (section 14). **`channel_open`** keeps its contents and is saved later, when both openings are known:
- the member saves it before `accept_channel`;
- the host saves it before `funding_created`.

It gains the funding outpoint as a field (B9-5 (e)), so `chp_factory` no longer searches rounds by leaf bytes [C: `core/node/chanpart.c:322-345`].

[MILESTONE-ONLY] MT-57, One channel per member per factory, opened only inside the creation round. Here: each member channel's c is reserved in the creation round's batch and its opening runs between steps 6 and 7; no later round opens a channel. Real 1.0: liquidity sales open further channels for a member in later rounds of the same factory, each with its own fresh c. Designed: `docs/full-scope/02-liquidity-sales.md` 4.

### 4.2 K and the channel payout (P-2, P-3, P-4)

- **P-2.** K, the member's `to_remote_key` in `accept_channel` record 36, is a BIP 86 key from the one receive allocator (`keys.md` 5 and 12.1, "What is not here"). Its index is saved in `channel_open`, and in the guard's receive mark before `accept_channel` is sent. It is never a basepoint and never tweaked. *In code (2026-12-28, D-b9b3-13): it is the key of the seat's own payout script (P-3), at the seat's payout index, which the guard has had since the seat's `payout_index` record. The member's signer signs for no other key.*
- **P-3.** The channel's `payout_script` is the seat's record-64 script (3.1 M-a), the script the round's payouts pay. It is never the factory key (row 214; owner 16h(2)). The penalty record's header (`penalty_record`) names the same script.
- **P-4.** The production channel port is new code, compiled into the release program and the test builds. `program/chan_signer.c` and its two stand-ins stay test-only behind #241's tripwire, or are deleted. The tripwire is removed only when P-2 and P-3 are in the same PR (#241 §6).

## 5. The opening messages: the spec and the engine made to agree (M-2, S-4)

**One answer: the spec's four messages.** The engine changes, and `messages.md` 14.2 keeps its kinds.

| Step | Kind | From | Carries | The engine today [C] | Change |
|---|---|---|---|---|---|
| O1 | `open_channel` 1024 | host | 14.2's records 2 to 34, plus **36 `host_force_by` and 38 `host_stop_credit`** (`u32` each, heights, for this member, `exit.md` 4.4) | Keys, points and nonce only (`chanpart.c:668-680`) | Engine sends and checks records 20 to 38 |
| O2 | `accept_channel` 1026 | member | 14.2's records, with 36 `to_remote_key` = K | As O1 | Engine sends 20 to 36 |
| O3 | `funding_created` 1028 | host | `psig_nonce` on the member's commitment 0 | No kind (`kind_of`, `chanpart.c:633-648`) | New kind |
| O4 | `funding_signed` 1030 | member | `psig_nonce` on the host's commitment 0 | No kind | New kind |
| — | `commitment_signed` 1044 for commitment 0 | — | — | The stand-in's commitment-0 exchange | **Withdrawn.** A 1044 that would complete commitment 0 is refused, and the channel fails (13.3) |

- **The order is strict:** O1, then O2, then O3, then O4. A message out of order is refused, and the channel fails. In the creation round the failure is H9's abort (section 6).
- **No 1044 before `channel_ready`.** 1044 begins at commitment 1, after both sides have sent `channel_ready` (`channel.md` 8.2).
- **`channel_ready` and the ack are judged separately.**
  - The ack's condition is G2: commitment 0 stored, and every payout held, journaled and in the bundle.
  - `channel_ready`'s condition is C11: the funding buried and the factory Live for this member (`channel.md` 8.2).
  - The second does not imply the first: on C11's late-Live path (Abandoned, then funding buried) there was no ack (fix round 1, revbsa L-2). So `channel_ready` also requires the member's own `commit0` record. A factory Live without one opens no channel and credits nothing. `channel_ready` is not checked against the payouts again with other inputs. It reads the Live state that C11 wrote.
- **`max_htlc_value_in_flight_msat`, `fwd_delta` and the stop dates** come from section 8's sources, never from the engine's stand-in constants.
- **The host's own checks** of `accept_channel` (`channel.md` 8.3, second half) refuse an `R_rungs` other than 1, or a `penalty_rate` below `htlc_protect_rate`. A refused opening is H9's abort, with that member blamed.

## 6. Opening failure and kill points (M-3, S-3)

These rules replace `safety-rule.md` 4.3 and `signing-round.md` 14.2 ("Not specified yet"). Both sections are retitled and now point here and to `channel.md` 8 (section 14).

**The nonce constraint** (fix round 1, revbsa H-1). O1 and O2 each carry the sender's verification nonce for its own commitment 0 (record 18). Under `channel.md` CN-7 that nonce is random and lives in memory only: it is never derived, stored, journaled or recreated. A restart or a lock loses it (CN-9). A reconnection erases it, since every reconnection draws fresh nonces (CN-9). O3 and O4 are partial signatures made against the receiver's verification nonce, so they are useful only while the receiver still holds that nonce. Each side completes its own commitment 0 at once on receiving the other's partial signature, and journals it fully signed (CN-8): the host on O4, the member on O3. From then on that side needs no nonce for commitment 0. Hence the rules below. **No rule here resends a message that carries a nonce after its sender lost the nonce, and no rule recreates one.**

### 6.1 The rules

- **OF-1. One opening fails, all fail (H9).** If any member's opening is refused, aborted (OF-5), or does not reach "commitment 0 stored" on both sides in time, the host releases no result to anyone in that attempt.
  - "In time" means each opening message within `step_timeout_ms` of the previous one, counted from the host's O1 (D-sl2b9spec-11).
  - The host saves the attempt's failure, with the `missing` bitmap from the `commit0` hook as its blame list.
  - It sends `round_abort` reason 4 (a deadline passed) to every member, or reason 131 to a member whose opening failed the host's checks.
  - Its next attempt drops the blamed members and uses a new funding outpoint (H11), because partial signatures were released.
- **OF-2. The member refuses a bad opening** (`channel.md` 8.3; SIM-CH-21). It sends `round_abort` **reason 131** (new: "the channel opening failed this party's checks"), sends no further opening message, and is Unfinished (partial signatures are out), then Abandoned at its unfinished deadline. It never acks. A second, different O1 for a channel whose O1 it already took is refused the same way. **With term 44 (2026-12-30):** signed terms without a claim delay the member may open under (`terms.md` 9) are such an opening too. It is the member's own reading of the terms that refuses, not a field of O1 (D-cdelay-4): `chan-open-refused why=claim_delay`, reason 131. A host whose own terms fail the same reading sends no O1, and its attempt fails (OF-1). An honest program reaches neither: the join and the signing refuse such terms first.
- **OF-3. Evidence.** A silent member, or one that refuses, is blamed only on the host's word. A third party cannot check it: `signing-round.md` 9, "someone did not answer". A host's `open_channel` that fails a member's private bound (W, `W_host`, feerate) is the member's choice, not a provable host fault, as C8 is.
- **OF-4. Late start.** An opening not yet started (the host has not sent O1) can still start after a member's restart, until the member's unfinished deadline (`signing-round.md` 6 step 8). The member draws its verification nonce only when it builds O2. A late exchange, like a late result, is accepted.
- **OF-5. An interrupted opening is aborted, never resumed** (D-sl2b9spec-12). Once the host has sent O1 for a channel, any of the following before both commitment 0s of that channel are journaled fully signed aborts that opening, and with it the attempt (OF-1):
  - a restart of either side;
  - a lock of either side (the idle lock of #235 included, CN-9);
  - a reconnection of the member's link.

  On an abort:
  - neither side resends O1 or O2;
  - neither side signs O3 or O4 against a nonce it did not receive on the current connection;
  - neither side derives or recreates a nonce.

  A member whose opening was aborted is Unfinished, then Abandoned at its unfinished deadline. A party may send no opening message for that channel again; the next attempt is a new channel with a new c (4.1). Within one connection no resend is needed: messages arrive once, in order.
- **OF-6. A host restart (not a restore)** resumes an attempt **only at K-H3**: its tier result is saved (R4) and every member channel's `commit0` record is durable. It then releases under R6's condition. This needs no nonce: every commitment 0 is fully signed in the journal, and the result is already combined. In every other case the attempt has failed. It is saved as failed, and the next attempt follows H11. **A restored host never resumes** (H13).
- **OF-7. A member restart.** The round is Signed again (`signing-round.md` 7) and asks for the result. If its channel's opening had started, it was aborted (OF-5), and the member never acks. If it had not started, OF-4 applies. If its `commit0` is durable and the host resumes at K-H3, the member verifies the result and acks. Its commitment 0 is fully signed in the journal, so it needs no nonce. The member never acks without its own commitment 0 stored, re-checked before the ack (G2).
- **OF-8. The member's S5** is "its commitment 0 complete and fully signed (CN-8), with the host's partial signature on it verified", saved in an **anchored** batch before `funding_signed` is sent. It is no longer "before its first partial signature in the creation round" (`channel.md` 9.4, `journal.md` 9.2, `messages.md` 14.2), which contradicted 8.1: the exchange starts only after the partial signatures. The reservation takes that slot (4.1).
- **OF-9. No result before release.** Before R6, the host answers a `round_status_request` for the attempt with no `round_tier_result` and no `round_complete` (H12 answers only with results it *sent*; a result saved at R4 and not yet released is not one of them) (fix round 1, revbsb L-2).

### 6.2 Kill points: what each side holds, and what happens after a restart

**Member.** It has no money in the factory before Live (the funding is the host's coins, H1), so no row can cost it money.

| Kill after | Durable at the kill | After restart | Outcome |
|---|---|---|---|
| K-M1: proposal checked, before `round_signed` is durable | `round_started` only | No partial signature was sent, so the round is Aborted (`signing-round.md` 7). No c reserved | Nothing exposed. The attempt goes on without it, or fails at the host |
| K-M2: `round_signed` durable, partial signatures maybe sent, O1 not yet sent by the host | Exposure record, partial-signature bytes, `channel_index` (reserved, with d) | Signed; resends the partial-signature bytes when asked (they carry no channel nonce); rebuilds the hold (TH-3); waits for O1 until the unfinished deadline | The opening completes (OF-4), or Abandoned. No key of c was sent |
| K-M2': as K-M2, but the host had already sent O1 | As K-M2 | The opening was aborted (OF-5): the restart broke the link | Attempt fails at the host (OF-1); Abandoned; **funding inputs unspent** |
| K-M3: O1 received, `channel_open` durable, O2 maybe sent | Plus `channel_open` | Aborted (OF-5); no O2 resent | As K-M2' |
| K-M4: O3 verified, S5 durable, O4 maybe sent | Plus `commit0` (fully signed) | If the host's `commit0` was not stored, the opening was aborted (OF-5). If it was (O4 arrived before the kill), the opening is complete and needs no nonce; the member asks for the result | Released → acks. Otherwise Abandoned at the unfinished deadline, never funded by its ack |
| K-M5: result verified, `round_completed` durable, ack maybe sent | Plus `payouts_held`, `bundle_written`, the ack | Resends the ack (H12 answers) | The host funds with every ack (H1), or the attempt is Abandoned at the funding deadline |
| K-M6: funding buried | Plus the Live batch, `tree_profile` | Re-derives the profile on the held set (`safety-rule.md` 12) | Live; the channel at commitment 0, member balance 0 |

**Host.**

| Kill after | Durable at the kill | After restart | Outcome |
|---|---|---|---|
| K-H1: before R4's batch | Partial signatures received (in memory only) | The attempt failed (OF-6); new attempt on a new outpoint (H11) | No result released, no funding. The members end Abandoned |
| K-H2: R4 durable, openings partway (some `commit0` missing) | Tier result, reservations, `local_secret`, some `channel_open`, some `commit0` | The attempt failed (OF-5, OF-6); no O1 or O3 resent | No result released (OF-9). New attempt on a new outpoint (H11); **funding inputs of the failed attempt unspent** |
| K-H3: every `commit0` durable, before release | Tier result and every `commit0` (fully signed) | Resumes and releases (OF-6) | Members ack. The host funds the proposal's txid (H1) |
| K-H4: release sent, acks partway | Plus `round_tier_result` and `round_complete` bytes (H12) | Answers status requests with the sent bytes; collects acks | Funds only with every ack (H1) |
| K-H5: funding signed or broadcast | Plus the funding records | The funding engine's own recovery (`composite-node.md` 14) | Live, or spent back (H16) |
| Any point, restored from a backup | — | H13: no resume; the attempt fails; reservations stay as restored, and a new epoch begins | No result is released from the old attempt |

### 6.3 When a place and a hold are free again

*In code, 2026-12-28 (review of #439: a member that withholds its ack, and the attempt after one that failed).*

An attempt is **over for sure** when its funding output can never exist. Each side judges that from what it knows itself:

| Side | Over for sure when | Then |
|---|---|---|
| Host | The round failed: it fails only before the lobby's Funding outcome, and only at that outcome does the host's wallet sign the funding. Or the lobby's funding ended Failed (the plan released, never signed) or Dead (an input spent by another transaction and buried). A funding that was signed, or waits for the person, is never over by its round's word | Reservation retired (state 3), signer let go, place free: in the same step, or at the next start |
| Member, no commitment 0 stored | The opening ended, or its round did | The same, at once |
| Member, commitment 0 stored | Dead: an input of that funding was spent by another transaction, buried at its own chain view (C4(d)). Nothing else: not the host's abort, not its deadline, not a lobby that ended | The same |

An index c is never given again, and no record is removed. All attempts of a lobby spend one input 0 (H11), so one buried spend of it, the next attempt's funding or the host's spend-back, ends every other attempt.

The **hold** passes to the lobby's next attempt when the member is about to sign in it (R3): its node first lets go of the earlier attempts' channels, each of which has nothing left to sign (D-b9b3-14). They keep their records, watches and places. At a start the signer holds the tree of the attempt that is Live, else the newest's, and only its channels are bound; the others are named (`chan-parked`). A channel of a Live factory, or one partway, never lets go.

A member with no place free takes part in no design-2 round (D-b9b3-16). A host counts the channels its running rounds will still open, so two lobbies cannot begin on the same places.

### 6.4 Several completed attempts of one lobby

*In code, 2026-12-29 (review C of #439, H-1).* A member may complete, and acknowledge, one attempt after another before any is funded: another member's acknowledgement is missing, or the host fails the attempt after them. **Any of them can still be the one that is funded**, so "one lobby, one record" is false for a member's payouts and exit plan. What it holds, by attempt, each named by its own funding outpoint:

| After | The member's own ack was sent, or lost on the way | The attempt ended before the member completed it |
|---|---|---|
| Attempt 1 | `payouts_held` 1 and `exit_plan` 1, one batch, before the ack leaves | Neither |
| Attempt 2 | The same for 2, beside those of 1 | Those of 1 only |
| Attempt 3 | The same for 3, beside those of 1 and 2 | Those of the completed ones only |

An acknowledgement that is lost, or that another member withholds, changes nothing on this member's record: it saved both before it sent its own. A kill before that batch is whole leaves the row above; after it, the row itself.

Rules, member:
- **AT-1.** `payouts_held` is one record a funding outpoint. A second for the same outpoint is damage, as is one that does not fit that attempt's plan, or one that comes after the exit on that same attempt has started. Such a journal does not start. So the member takes no payouts of an attempt whose exit already runs (Live, with none held): nothing is saved and nothing acked (D-fix460e-2). Payouts of the attempt whose plan the exit engine already has, its exit not started, are taken and saved, but the engine gets them only when it next takes a plan or starts again: until then it counts as holding none.
- **AT-2.** The exit engine of the lobby holds one attempt at a time, plan and payouts of the same funding: the newest completed one until a funding is Live, then the one that went Live. Never the plan of one with the payouts of another.
- **AT-2a.** Which attempt's exit starts by itself at E is section 6.5.
- **AT-3.** An attempt's records are forgotten in memory only when its channel's index is retired (its funding is Dead, 6.3), or when the lobby's exit has ended. There are 20 places: one for each factory the exit engine's table holds (16), and four for further attempts, as many as the channel places allow. If none is free, the member does not acknowledge.
- **AT-4.** The bundle has an entry for each such attempt, so a wallet that is locked when one of them is funded can still send its payouts at E. The entry of an attempt whose channel's index is retired goes, and no other. A bundle holds 16 entries (`GZ_XB_MAX_FACTORIES`): past that the earliest E are kept and the rest are said, so many failed attempts could push out a funded factory with a later E until funded ones are ranked first (#446).
- **AT-5.** A wallet saved by a program from before this has the plan of its first attempt only, and the payouts of all. It starts, and makes the newest attempt's plan at the next tip while the round and the lobby are held. If they are not, the plan of an attempt without one is made when it goes Live, as before.

### 6.5 Whose exit starts at the end date

*Written before its code, 2026-12-29.* A member that completed several attempts of one lobby holds the payouts of each (6.4), and at most one of them is ever funded: every attempt spends the lobby's one input 0 (H11). The exit of a factory starts by itself at E. This section says for which attempt. It is judged at each tip the chain view has answered whole, from the first E of any attempt on, and again after every start.

What is known of an attempt:

| Word | Meaning | Kept over a restart |
|---|---|---|
| Live | The lobby's Live record names its funding | Yes, saved |
| Dead | Its channel's index is retired: a spend of its input by another transaction is buried | Yes, saved |
| Buried, proved | Asked by the exit slot itself: its funding has B confirmations now, in a block on the checked headers | No, asked again |
| Buried, unproved | The chain view says the funding is deeper than it follows (a failed watch). It says so from the height its sources claim, before any proof is asked | No, asked again |
| Open | None of these. Unfinished, complete, abandoned, or "funded, not live": each can still be the one funded, or already is | |

The rule. "Not Dead" counts the attempts held that are not Dead; the first line that fits decides:

| Live | Not Dead | Buried | The exit that starts | Certain |
|---|---|---|---|---|
| One | any | any | That one's. If its payouts are not held here: only a plan of that funding, else none; an exit begun on another attempt is set aside | Yes |
| None | 0, some held | - | None: nothing can be funded any more | Yes |
| None | 1 | any | That one's, at once, as with a single attempt | Yes |
| None | 2 to 4 | 0 | None yet. The funding of each is watched | No |
| None | 2 to 4 | 1 proved, any number unproved | The proved one's | Yes |
| None | 2 to 4 | 0 proved, 1 unproved | That one's, until a burial is proved | Yes |
| None | 2 to 4 | 2 or more proved; or 0 proved and 2 or more unproved | None: the chain view contradicts itself. Said once, watched on | No |
| - | none ever held | - | As before this section: the plan held (design 1 has no payouts and starts nothing at E) | |

- **EA-1. Its own plan, or none.** The engine takes the tip only with the plan and payouts of the certain attempt. If it holds another's (the newest's, or one that has since become Dead), they are changed first; if that plan was never saved and cannot be made, no exit starts.
- **EA-1a. The wait is said.** When an exit is due and does not start, the member sees one line when the wait begins (`exit-waits-attempt`: the funded attempt is not known; `exit-attempt-no-plan`: no plan of it) and the attention item `exit_not_started` (`at_risk`, `local-api.md` 11.4) while it lasts. Nothing is said when no attempt is left that could be funded.
- **EA-2. A wrong start is not final.** If an exit has started and another attempt is certain, by Live, by burial or as the only one not Dead, the engine sets the started one aside and starts the certain one's. It drops the watches of the first; what it had sent spends an output that is not in the chain, so it cannot confirm. In the journal this is an `exit_plan` of another funding after `exit_started`, which only an attempt whose payouts are on record can have, or the funding on record as Live (2027-01-01, D-fix460e-2; `journal.md` 9.1). Nothing certain, or the same attempt: the exit goes on as it is. If the certain attempt has no saved plan, one is made first from the signing records; if that fails, the exit begun stays and `exit-attempt-no-plan` is said once. An exit begun before E for a reason of its own (the person's leave, a gate failure) begins again on the certain attempt at once, with that reason; whether a gate failure can come before the Live record is on record was not ruled out (the two are saved by one funding report, in separate steps, and the Live table forgets its oldest entry past 32), so the reason is kept.
- **EA-3. Watches.** From the first E until Live is known or the exit has ended, also while an exit runs, so that EA-2 can see a mistake; not for a lobby with a single attempt, and not once no attempt is left that could be funded. One transaction an attempt, the Dead ones too, counted beside the exits' own watch budget. A Dead attempt's place is used again only once its watch is dropped.
- **EA-3a. A Dead attempt said buried.** Dead is final, so nothing changes; the member sees `exit-dead-attempt-buried` once an attempt. It is the one sign of a false Dead it can get. When an ended exit gives its place back, the watches of its lobby's attempts are dropped at the next answered tip.
- **EA-4. Buried is not a latch.** A funding reorganised out no longer counts. The chain view asks no more about a failed watch, so the exit slot sets that watch again at each answered tip: the answer is a proved burial, the same failure, or nothing, which withdraws the word.
- **EA-5. Proved before unproved.** A failed watch counts as buried only while no other attempt of the lobby has a proved burial. No factory lives as long as the view follows (52,560 blocks), so an honest view never says it.

What a source can do:

| The chain view | What happens |
|---|---|
| Is late, does not answer, or puts the answer off | No start while two or more are not Dead; the exit starts at the first answered tip after it knows. The locked wallet's bundle has every attempt and does not wait |
| Hides the funding | The same; no other attempt's exit starts |
| Says another attempt is buried, then the truth | That one's exit starts and can take nothing; at the truth EA-2 changes to the right one |
| Says an attempt is too deep to follow (a failed watch), then the truth, or never the truth | Alone, that one's exit starts and can take nothing. Once the funded one's burial is proved, that one is certain and EA-2 changes to it, whether or not the false word is withdrawn (`exit-attempt-unproved`) |
| Says two are buried, both proved or both unproved | None starts, `exit-attempts-conflict`, until one is withdrawn |
| Reorganises a funding out below B, and another attempt is mined | Nothing had started; the one that is buried in the end does |
| The same, deeper than B | EA-2 |
| Gives a false burial of the input's spend, so that the funded attempt is Dead here | Not cured: Dead is final (C4(d), H11). The bundle drops it too (AT-4). Said once if the view also says that attempt's funding is buried, while another attempt is left (EA-3a) |

After a restart the engine has the plan and payouts saved last; Live and Dead are read back, Buried is asked again at the next tip, and the table is applied anew. A stop between the plan saved by EA-2 and its start leaves a plan not started: its exit starts once the chain view has said again which attempt is certain.

**If two attempts were both funded.** They cannot both be in one chain: they spend the same input. If the chain view proved one burial and only says the other is too deep to follow, the proved one's exit starts, and gives way under EA-2 like any other start (EA-5, D-b9b3-19). If it proved both, or proved neither, the member sees no exit start and the line `exit-attempts-conflict` with the number of attempts; its factory stays as it was, and no money moves until the view agrees with itself. If one replaced the other in a reorganisation, the member is paid by the one that is buried now, also when the first one's exit had already started: it sees that exit begin again (`exit-attempt-changed`).

## 7. The signer's tree hold for both roles (M-4, S-7; row 591 (b))

This is C569 (b), which `docs/MILESTONE-TEMPORARY.md` MT-54 lists as "not yet designed". It replaces (c): today the signer binds unchecked when it holds no tree [C: `signer/sweep.c:49-69`].

- **TH-1. The signer builds the hold itself.** The node hands it the round's inputs, never a tree:
  - the saved `round_propose` bytes;
  - the outer and frozen terms records of the scope, as bytes;
  - the scope's slot role.

  The signer recomputes `scope` itself, as the outer digest of the terms bytes it was given (`terms.md` 6). It checks that against the scope its slot was bound to: the seat binding it signed (member) or the lobby it signed the terms of (host). It takes the host key from those terms, never from the node. Only then does it verify the terms' signatures and the host's record-240 signature on the proposal (fix round 1, revbsa L-4). It builds the hold only from the proposal whose `round_id` it partially signed at R3. The signer records that `round_id` when it makes the partial signatures, and refuses a proposal of any other attempt of the scope (fix round 1, revbsb L-5). It then builds the tree and the payouts with core/tree's builders (`gz_tree_build` through `gz_tree_d2_propose`'s rules for design 2), linked into the signer as `gz_sg_sweep_hold`'s builder is today. It keeps, for the scope: every tree txid, every payout txid, the member's own leaf index (member role: the leaf whose channel output is 2-of-2 of its own factory key and the host's), and for each leaf the kickoff → leaf pair. A design-2 hold requires `tree_design` = 2 in the terms it was given.
- **TH-2. It is not circular.** The node's word is not trusted for the tree. A node that hands forged terms fails the scope check, because the scope is the signer's own computation. A forged proposal fails the host-signature check, under a host key taken from those terms. A real proposal of another scope fails the scope check. A real proposal of another attempt of the same scope fails the `round_id` check, and the signer recomputes that `round_id` from its own build of the tree (`spec/signing-round.md` 3), so no attempt can carry another's (fix round 2, rev259b M-1). The proposal's bytes are what the member checked and signed for in R1 to R3, so the signer's tree is the one the round signed. **Caveat on the host** (rev259b M-2, MT-70): until the host signer signs only proposals it built itself, it signs any well-formed `round_propose` its node asks for, so on the host this check binds the hold only to what the host's own node had signed; this is bounded by the zero-balance gate.
- **TH-3. When the hold is built.**
  - At R3 the node hands the proposal before the member's first partial signature, and the signer builds the hold then.
  - At every start the node hands it the saved proposal of **every round that holds a `channel_index` reservation not ended by Dead**: Signed, Unfinished, Complete, Awaiting funding, Abandoned, Live and Funded-not-live (the last for exits and penalties). The signer rebuilds each hold before any `gz_sg_ch_bind`. An opening that has not started yet (OF-4) can therefore still bind after a restart, through the rebuilt hold and only through it (fix round 1, revbsa M-1).
  - A hold that fails to build leaves no hold. The channel stays inactive, its watcher still runs, and the node says why (`chan-hold-missing`).
  - *In code from B9b's TH-3 piece (2026-12-21):* the channel port's `hold` (`chan_port.h`, `gz_chan_hold_t`) carries the saved `round_propose`, the lobby's stored outer and current records with their signatures, the `round_id` signed (MT-69) and a member's payout index; the program's port calls `gz_sg_tree_hold`. The member asks it in `sg_reserve`, before the reservation and the first partial signature, and signs nothing when it is refused (D-b9b-1). At every start `chp_resume` asks it once per (scope, round) of every reservation not retired and not refused, before any bind (`chan-hold` / `chan-hold-missing ... why=round|lobby|signer`). The host's R4 hold comes with R4's reservations. The test builds' stand-in hold (MT-54) is used only on a scope with no real hold.
    - The R3 refusal is the only signing gate. A start-time refusal gates binds only: a round whose first partial signatures were already out before the restart still signs its later tiers. That protects nothing less, because the member's ack still needs G2's `commit0`, which no channel without a hold gives (review A of #349 L-1, review B L-3).
    - Open (D-b9b-4): when one scope has several reservations not ended, the start asks for each round in turn, and the signer keeps the one asked last, by journal order rather than by which attempt is live. It fails closed, with no bind (review A of #349 L-2, review B L-1).
    - Open (with D-b92-10): in process mode, a signer that outlives the program keeps a hold the node no longer backs (`why=round|lobby`). The program's signer is in-process today and starts empty (review A of #349 L-3).
- **TH-4. A bind needs a hold and the caller's own leaf.** `gz_sg_ch_bind` refuses unless:
  - a hold exists for the scope;
  - the bind's kickoff and leaf txids are a kickoff → leaf pair of that hold;
  - for the member role, the leaf is the member's own leaf of TH-1;
  - for the host role, the leaf's channel output names the member whose channel this is (the participant position of the `channel_index` record).

  "Any transaction of the tree" no longer suffices. With no hold there is no bind, whatever the role and whatever the build.

  *In code from B9b's TH-3 piece:* the host's bind carries the position from its `channel_index` record (`gz_chan_bind_t.member`); a channel no reservation names binds with position 0, which no hold names.
- **TH-5. The mutants that must die:**
  - (c) restored (no hold → yes);
  - the own-leaf test removed;
  - the kickoff → leaf pairing removed;
  - the hold built from node-supplied tree bytes;
  - the scope taken from the node instead of recomputed from the terms;
  - a hold built from another attempt's proposal of the same scope;
  - the start-time rebuild limited to acked or Live rounds.

  T4 kills each of them (section 13).
- **TH-6. Scope.** The hold covers creation trees only (purpose 1). Under K = 1 a factory has one channel per member, opened in its creation round (MT-57). The INTERIM sweep hold (`gz_sg_sweep_hold`) stays as it is for INTERIM factories.

[MILESTONE-ONLY] MT-69, The signer takes the signed round_id from the node until S1-9b. Here: `gz_sg_tree_hold` compares the proposal's `round_id` with `gz_sg_hold_in_t.signed_round_id`, the node's journal word (D-b93-1, SL2-B9 B9-3), because the signer makes no creation-round partial signature before S1-9b (`docs/notes/signer-process.md`); TH-1's and TH-2's `round_id` check, and TH-5's mutant "a hold built from another attempt's proposal", hold only against the node's word until then; allowed only while the zero-balance gate keeps every member at zero. Real 1.0: as TH-1 says, the signer records the `round_id` when it makes the partial signatures (`gz_sg_partial`, S1-9b), keeps it durably on its own side so that no restart loses or replaces it (rev259b L-1), and refuses a proposal of any other attempt; `signed_round_id` removed from `gz_sg_hold_in_t`. Designed: `docs/notes/d2-open.md` 7.

[MILESTONE-ONLY] MT-70, The host signer signs any well-formed round_propose its node asks for. Here: `gz_sg_sign_envelope` under the host's long-term key signs a kind-64 `round_propose` without rebuilding its tree from the host's own terms, so TH-2's host-signature check binds a host's tree hold only to what its own node had signed (rev259b M-2); allowed only while the zero-balance gate keeps every member at zero; a compromised host node can have its signer sign, then hold, a tree of member keys it chose. Real 1.0: the host signer signs a `round_propose` only when its tree is the one it rebuilt from its own terms (P-1, the host's steps) (`docs/notes/signer-process.md` 5.10). Designed: `docs/notes/signer-process.md` 5.10.

## 8. The channel's terms and dates from the factory (B0-8, M-7, S-5)

**Source table.** Every channel term has exactly one source. "Refuses" names the side (reader) that refuses an opening otherwise.

| Term | Source | Bound | Who refuses |
|---|---|---|---|
| The capacity `chan_amt` (the channel amount) | The held tree: leaf output 0 = `channel_sat` + P(R) under rule 1 (`terms.md` 4.2a, which calls it c; here c is only the channel index). Never sent | Equal to the rebuild | Both: their own rebuild |
| `channel_id` | The held tree: the leaf txid (CN-1). In a solo tree (2026-12-30; `channel.md` CN-1a, CN-1d): the BOLT 2 id of the member's own output of its last tree transaction, the txid XOR the output index; the index is saved in the channel's terms, n is d + 1 and there is no kickoff. Not reachable before the switch | Equal to O1's record 2 | Member |
| W (`to_self_delay` from the member) | Member condition (CH-15) | ≥ 144 on signet, ≥ 2,016 on the network the programs refuse (CN-OP-6, row 309) | Member does not send less; host refuses above its own maximum |
| `W_host` | Host's choice, in O1 | ≤ the member's maximum, 144 on signet (CN-OP-6, row 309) | Member |
| `commit_feerate` | Host's choice, in O1. As built: exactly R (D-b9c-3) | ≥ R (CN-15); ≤ the member's `max_channel_feerate`, default its `max_tree_feerate` (C463, row 264) | Member |
| `max_accepted_htlcs` | Protocol | ≤ 12 each way (7.5). As built: exactly this build's own number, 4 (D-b9c-7) | Both |
| `max_htlc_value_in_flight` toward the member | Lobby term 78 `max_in_flight_sat` when present, else `chan_amt` (`terms.md` 4.6; L4) | ≤ `chan_amt` | Member |
| Payment sizes | Lobby terms 74 and 76 (`terms.md` 4.6) | As 4.6 | Both |
| The host's reserve on the member | Protocol: 0 (`channel.md` 7.1) | Exactly 0 | Member |
| `channel_reserve_satoshis` from the member (`host_reserve`) | Member condition (7.2, CH-2; row 307/308; OD-16 (b)): the `host_reserve` of its `join`, record 10, 0 without one (`spec/terms.md` 4.2a) | None at the open: the host never refuses it there; another value than the `join`'s is saved as evidence (`channel_reserve`) and routed by the larger. The bound, ⌊`channel_sat` / 2⌋, is kept at the `join` | Nobody (the member's L2a binds) |
| P(r), R | Lobby `tree_feerate` (R) and the exit-fee function (`terms.md` 4.4) | As `terms.md` | Both |
| The claim delay D | Lobby term 44 `claim_delay` (`terms.md` 9), the host's signature | Signet: 144 to the lower of 1,008 and the factory's life. Any other network: none, refused | Both, and both signers |
| `penalty_terms` | Member (its own); host (its own) | `R_rungs` = 1, rate ≥ `htlc_protect_rate` (10.3a; rows 209/267, OD-35) | Both |
| `fwd_delta` | Host's choice, in O1. As built: exactly the bound (D-b9c-2) | ≥ H18's largest value for the factory's deepest leaf: (D + 5)·A + (B − 1) + M_host + the claim delay (`payment.md` PM-7) | Member |
| A, B, M | The member's own constants (`exit.md` 4.3: signet 6, 3, 14) | — | — |
| `M_host` | The host's own constant (`exit.md` 4.3: signet 8) | — | — |
| d (the member's leaf depth) | Computed from the proposal checked at R1, and saved in the `round_signed` batch (`channel_index` field 20) before the first partial signature. At the ack, `may_ack`'s `*depth` MUST equal it, else no ack (fix round 1, revbsb M-2) | Not `GZ_SIGN_DEPTH_UNKNOWN`: an unknown depth sends no partial signature | Member |
| n | d + 3 (`payment.md`) | — | — |
| `min_expiry_delta` | (n + 1)·A + (B − 1) + M = **(d + 4)·A + (B − 1) + M**, from d above. Never `GZ_NODE_EXIT_MAX_DEPTH` once B9c lands | — | Member (L8) |
| `path_seq1` | The held tree's bytes: 1 when every input on the member's path has nSequence 1 (C8, design 2) | Never a constant | Member |
| `host_force_by`, `host_stop_credit` | Host: from its `force_plan` (#205; `exit.md` 4.4), sent in O1 records 36 and 38. Member: the clamp of SD-1 | None refused (SD-1). As built: any other value than the factory's is refused, and the clamp stays (D-b9c-1) | As built: both |
| The tip | The counted tip T_dl (`exit.md` 4.6), never one server's claim | Unknown tip: refuse every credit and every incoming commit. As built: no opening, and the channel engine is given no tip at all, so no payment is committed or released; a member sends no `channel_reestablish` before its first tip since the start, so the host offers it none (`channel.md` 12.1) | Member |

**SD-1. The member's stop dates: a clamp, not a refusal** (fix round 1, revbsa L-1, revbsb N-2).
- `exit.md` 4.4 holds: under design 2 the member needs no stop date of its own. A `host_force_by` that is too late is the host's loss (H20), not the member's. The host's constants are not published (`exit.md` open point 2), so the member cannot judge them.
- The member therefore **refuses no O1 for its dates**. It computes a bound from E (the saved proposal), its depth d (saved at R3), the whole path missing (n_host = d + 3), and **its own** constants, with its own M (at least any `M_host`, `exit.md` 4.3):
  - `stop_bound` = E − (B − 1) − (d + 3)·A − M − PAY_STOP.
- Its L8 uses **min(`host_stop_credit`, `stop_bound`)**. A host claiming later dates gains nothing at the member. Earlier dates only stop payments sooner.
- This is no departure from `exit.md` 4.4: the clamp only makes the member stop accepting earlier.

**Until B9d**, `host_stop_credit` feeds the host's forcing and the screens only. For payments, the L8 stand-in stop stays (section 10, S-C).

**As built (B9c, 2026-12-28;** `core/node/chanterms.h`, `core/node/chanpart.c`**).** Each side works the table out from the round it holds: the proposal it checked, the terms both signed, and the tree's own bytes. No term is taken from the other side's message or the clock. W, `W_host`, A, B, M and `M_host` are this build's constants, not signed terms (D-b9c-4). **The claim delay D is the host-signed term 44** (2026-12-29; `terms.md` 9 "The claim delay"): an opening under terms without a D inside the bounds is refused (`why=claim_delay`); at every start the saved D must be the terms', which for a factory saved before the term is 144.

- **At the opening**, the channel is opened only at its reservation and over a held design-2 round: the leaf, the kickoff, d, D, E, R, the capacity and `path_seq1` are that tree's. The funding outpoint, the leaf's txid and the member's saved d must agree. Otherwise nothing is bound, sent, signed or saved (`chan-terms-refused`, with why).
- **In the opening messages**, every value that is not this side's own is refused by whichever side reads it, before it signs: W and `W_host`, `commit_feerate` (here exactly R), the in-flight cap, `max_accepted_htlcs`, `fwd_delta`, both dates, the host's reserve on the member (0) and the ladder. The member's reserve on the host is no ground to refuse (2026-12-29, D-hostres-2). An opening at or past the stop date, or with no tip known, is refused (`late`).
- **At the ack**, the depth must equal the reservation's d (`channel_index` field 20), else no ack.
- **Saved** in a record of their own, `channel_terms` (`0x00050022`, `spec/journal.md` 9.2), in the `channel_open`'s batch. A program from before B9c does not know the type and does not start on such a journal. At every start, before the signer is bound, the saved terms are compared with the round while the node holds it, and with the saved commitments. The host reserve is among them: compared with the seat's `join` record 10 (2026-12-31, D-fix450m-5). A difference, or a factory's channel saved without terms (an older journal), is refused: the channel is not set up, nothing is signed, it stays watched and its penalties stay armed. No terms are ever made up, or mixed.

**What the member does at each date** (n = d + 3; signet at d = 1, 2, 3):

| Date | d = 1 / 2 / 3 | The member |
|---|---|---|
| before `stop_bound` | — | May open the channel. From B9d it keeps a payment whose expiry is at least tip + (d + 4)·A + (B − 1) + M_host + A (46 / 52 / 58 blocks); one block less is failed back. Until B9d it fails every payment back (S-C) |
| `stop_bound` = E − (B − 1) − n·A − M − PAY_STOP | E − 46 / 52 / 58 | Opens no channel and keeps no new payment, whatever its expiry; it fails it back. A payment already in flight whose secret it has not released is failed back too, however far its expiry: the date is asked again at the release. One whose secret it released goes on: fulfilled, or claimed on chain |
| `host_stop_credit` | E − 40 / 46 / 52 | Nothing changes. An honest host offers nothing from here |
| `host_force_by` | E − 34 / 40 / 46 | Nothing to do. An honest host has started to publish the member's path, and the member's balance is paid by the commitment |
| `go_on_chain_by(h)` = h − (B − 1) − (n + 1)·A − M | each payment's own | For a payment whose secret it has released and the host has not removed: goes on chain (`exit.md` 4.4; unchanged by B9c) |
| after E | — | A channel output still unspent pays the member everything, payments in flight included (`exit.md` 4.4, P-1; unchanged by B9c). It keeps its watch until that output is spent |

## 9. `design2` for the payment engine (M-5, S-6)

- **DZ-1. Derived, not saved.** At every start, and before every credit, the channel part sets `design2` for a channel from `gz_c_zb_credit`'s profile answer for its factory: 1 only for `GZ_PROFILE_DESIGN2`. Nothing else sets it: no build flag, no slice, no saved value. `test_pay_live`'s forced value stays in test builds only.
- **DZ-2. The UNKNOWN split, bounded** (D-cn18-6; fix round 1, revbsa M-3, revbsb M-3).
  - **Transient** causes are exactly two, each named in the gate's answer:
    - (a) the signing engine busy (`busy[ENG_SIGN]`, `zbgate.c:76`);
    - (b) the node's start not yet finished (`sign_on` unset, before the start's load completes).
  - **Positive failure:** every other cause. That includes a round not found, unparsable, or held in another state after the start has finished, a held set derived as not design 2, and a held set that fails its checks. With a balance, this is CN-18's fail-closed path: freeze, `gate_failed`, leave alone.
  - On a transient answer, the credit is refused, and the question is asked again on the next tick and at the next credit. No freeze, no `gate_failed`, no exit starts from it.
  - **The bound.** A transient answer for one factory that persists for `ZB_TRANSIENT_MAX` consecutive ticks (proposed: the ticks of one `step_timeout_ms`), or at a counted tip at or past min(`host_stop_credit`, `stop_bound`) − A, counts as a positive failure. It raises `at_risk` at once when the bound starts to run.
  - **With #236:** #236 (CN-18) carries `gate_failed`, the freeze and the leave. B9d adds the split to `gz_c_zb_credit`'s answer, a cause code beside `GZ_PROFILE_UNKNOWN`, and `chp_gate` consumes it. Until B9d nothing holds a balance, so #236's "UNKNOWN with a balance → leave" never fires on a transient cause.
- **DZ-3. FORCE is consumed.** A release build in which `design2` can be 1 must consume `GZ_PAY_ACT_FORCE` (row 289). B9d's PR carries an assertion test.

## 10. What stays switched off until the balance gate closes, and the exact switch (S-8)

| # | Switch | Where (on `93a6ba2a`) | Off until | The PR that may turn it |
|---|---|---|---|---|
| S-A | The host program offers a design-2 lobby (term 40 = 2); **a release member accepts term 40** | New lobby option of the host program; the member's terms reader | B9b. Before it, every design-2 attempt fails closed for want of commitment 0, so B9a uses term 40 in test builds only, on both sides. A B9a release member refuses term 40 as an unknown even record, so it is never locked out of a B9b host's lobby by reason 129 (fix round 1, revbsb L-3) | B9b |
| S-B | **`cc->design2`** | `core/node/chanpart.c:1183` (`= 0`) | Every row of section 11 marked "B9d" closed | **B9d only**: the line becomes DZ-1's derivation |
| S-C | **The L8 stand-in stop for payments**, the second lock | the channel engine's `cfg->host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN` (`core/node/chanpart.c:403`; `channel_standin.h`) | As S-B | B9d only, in the same commit as S-B |
| S-D | `UNPROTECTED_MAX` | `channel_engine.h:390` | The cap-lift gate (plan draft 5 §3), not SL2-B9 | None of SL2-B9's PRs |
| S-E | Test-only commands: `CHP_CMD_OPEN`, `--test-pay-live`, `CHP_CMD_GATE`, `--test-gate-failed`, `il-holds` | `GZ_TEST_KINDS` / `GZP_TEST_BUILD` | Never in release | — (`release_build`'s TEST_STRINGS check) |
| S-F | The K and payout stand-ins | `program/chan_signer.c` (#241's tripwire) | Never in release | — (P-4) |
| S-G | Counting copy claimed | `copy_any = 0`, `copy_through = NONE` (`chanpart.c:315-316`) | The tower (B0-6, row 151) | Not SL2-B9 |
| S-H | Signet balance steps | Runbooks SN-1 to SN-5 | As S-B | B9d's runbook |

**The exact switch.** The member balance is turned on by one commit in B9d. That commit:
1. replaces `cc->design2 = 0` with DZ-1's derivation;
2. replaces the payment use of `GZ_CH_STANDIN_STOP_UNKNOWN` with min(`host_stop_credit`, `stop_bound`) (SD-1).

No other commit of SL2-B9 changes either line. The B9d PR body lists, with PR numbers, each precondition of section 11 as merged.

**The other locks are B9c's** (fix round 1, revbsa L-6; done 2026-12-28). B9c removes two other stand-ins, so S-B and S-C are the last two locks:
- the payment engine's stop dates, left 0 so that a payer is `too_close_to_end` (`chanpart.c:1176-1177`), which B9c replaces with section 8's dates;
- `cc->path_seq1 = 0` (`chanpart.c:1184`), which B9c derives from the held tree.

T-S asserts at B9b and again at B9c that a host offer is failed back while the gate answers DESIGN2.

**In a capped test build the gate opens both** (2026-12-31, piece P6 of the real-payment test; tentative, D-payon-1 to D-payon-5). Under `GZ_TEST_KINDS` alone, `core/node/chanpart.c` `pay_opens` asks the zero-balance gate on the factory this side saved, and a yes opens S-B and S-C together for that run: when the channel is bound, when its funding is found Live, and at each tip while the answer is no. Rules:
- only a **solo tree** opens payments; a leaf-pair factory stays shut whatever its gate says;
- the **host asks for itself**, on its own round, with the script record 64 names for that member (`core/node/zbgate.c` `gz_c_zb_credit_host`), and offers nothing a member may not hold;
- each payment call asks again, and the channel engine asks before each credit. A no refuses; a member that holds a balance is frozen (CN-18) and keeps it. A payment offered to a member whose own gate says no and that holds nothing is the host's breach (L1): the channel fails, with nothing credited;
- **the fee** is the one in the current terms whose digest the round's signers froze (types 66 and 68; 0 in every lobby the program opens today). A side that no longer has those bytes opens nothing;
- `UNPROTECTED_MAX`, balance 0 at commitment 0, and every stop date hold as before;
- **the factory's round stays in memory** while a channel of this node is over it (D-fix462-1): the gate reads it there, and a node holds eight;
- **a host watches each such channel's output** and stops the channel for good when it is spent; at a start it re-establishes the channel only once the watch is answered, and while the view puts it off it forwards nothing from or to that member (D-fix462-3). A member can still cost the host up to the cap, by a payment made before the host's view speaks or before it publishes a revoked commitment, which nothing on the host's side answers. A watch that fails is not asked for again in that run, so it holds that member until the host starts again; the log says so once (`chan-watch-lost`);
- **a payment the host left pending on such a channel** frees its record once the spend is buried and its dates have passed (`spec/payment.md` D-fix462b-2);
- **what every test build prints**: the decoded invoice (`pay-test-invoice decoded=`), and at a member as at the host its own signed commitment (`chan-own-raw`), so a test reads what it pays without this program's account of it;
- **`--test-pay-live` opens none of this**: it fakes a stand-in channel, which is over no factory (D-fix462-2).

A release build compiles none of it: both lines stand there, and `program_release_payments` checks that on the release program and on the text its compiler sees. B9d still owes a release its own switch, with section 11's rows.

**A repository check, not a test, guards the switch** (fix round 1, revbsb L-4): `tools/check-milestone-marks.py` rule 5 (built with B9b's first pieces, 2026-12-16). While MT-58's marker exists in this note, `core/node/chanpart.c` must contain both `cc->design2 = 0` and the channel engine's `GZ_CH_STANDIN_STOP_UNKNOWN` assignment. Removing either therefore needs MT-58 removed in the same change, which is B9d's.

[MILESTONE-ONLY] MT-58, The payment stop stand-in kept as a second lock. Here: from B9b to B9d a design-2 channel's payments stay refused by the L8 stand-in stop although the real stop dates are computed, so a member balance needs two independent changes; a test build opens both by the zero-balance gate's answer (P6), a release build neither. Real 1.0: the factory's own `host_stop_credit` (min with the member's bound) bounds payments, with no stand-in. Designed: `docs/notes/d2-open.md` 8.

## 11. Owner decisions each part depends on (H-3)

| Part | Decision (register row) | What it decides here | Interim if unanswered (fail closed) |
|---|---|---|---|
| Every balance (S-B, S-C) | **OD-1: #215, the leaf-kickoff payout (row 271; row 509)** | Under spare rule 1, the gate refuses every credit without #215's payout held (`safety-rule.md` 12, B0-3 condition, D-b03spec-8). Under rule 0, row 271's coinless-member stall is live | No balance. B9a to B9c are unaffected (zero balance) |
| Section 2, item 6 (the spare rule proposed) | **OD-16** (B0-3; `terms.md` 4.2a) | Rule 1's amounts (options b, d, d', e) | Rule 1 at (b)'s amounts, as `terms.md` 4.2a is written; no design-2 lobby before the rule-1 builder (D-sl2b9spec-3) |
| Every balance | **D-lobbykeys-1** (SLICES step 1, G35, S2-D13) | Whether "keys for one lobby only" means unlock scope | (b) applies: no balance before per-lobby key scoping, or the owner's (a) |
| Section 8, the opening checks | **Row 307** (D2B-21/CN-D18, host reserve ≥ C_E), **row 308** (CH-2), owner question 6 | `host_reserve` | 0 while Q6 is open, as `messages.md` 14.2 |
| Section 8, W and `W_host` | **Row 309 / CN-OP-6**, `close_answer_blocks` (CN-OP-5) | The delays | W ≥ 144 and `W_host` ≤ 144 on signet |
| Section 5, `penalty_terms` | **Rows 209/267 (Q2/Q18), OD-35** | Rungs | `R_rungs` = 1 (`channel.md` 10.3a) |
| Section 8, `fee_ceiling` and `min_expiry_delta` | **Row 264 / C463** (tentative, coordinator) | Their sources | As section 8; refuse when unset |
| Section 7 | **Row 591 / C569** (tentative, coordinator) | (b), the hold | Section 7; no fallback to (c) once B9b merges |
| Every balance | **Row 289** (dectrack H4) | FORCE consumed by the node | No balance (DZ-3) |
| Every balance | **Row 590 (#236, CN-18)** and **D-cn18-6** | Freeze and leave; the UNKNOWN split | No balance; DZ-2 is this note's answer to D-cn18-6. #236 keeps the leave; B9d adds the cause code (DZ-2) |
| Every balance | **SL2-D3b**, the claim broadcast (row 590 precondition) | Released payments claimed on chain; a channel locked down to its exit (`spec/journal.md` 9.4) goes on chain at `go_on_chain_by` too | No balance |
| Every balance above `UNPROTECTED_MAX` | **D-upcmp-7** [CRITICAL] (`docs/design-2026-12/UPSTREAM-COMPARE.md` X-9, X-10, section 3a; added by #387's fix round 1, tentative) | The member's own `to_local` sweep and its second-stage HTLC output sweeps (signer purpose 0x0612), tested on regtest with exact amounts; SL2-D3a lands with or after them | No balance above the cap |
| Every balance | **#235, OD-30/OD-37** (idle lock, B0-4/B0-13) | The lock waits for claims | No balance |
| Every balance (B9d) | None: owed by B9b's second part (#439), else by B9d | An opening at a reservation between two real programs with the real signer, asserting commitment 0 and the journal on both sides. `program_chan_index` case 9 did it until B9c, which refuses a channel with no round held; since then only whole nodes with a stand-in signer do | No balance |
| Every balance (B9d) | **D-b9c-5** | The on-chain claims of a channel refused at the start | No balance |
| Section 2 (a new outer term) | **Row 227** (D2B-19, the exception to the frozen proto specs) | Editing `spec/` | As every spec pass since 2026-12-08 |
| Section 4.2 | **Row 214** (decided) | The payout is never the factory key | — |

## 12. The PRs that build it

The plan's split (D-sl2b9plan-1 (b)) stands, with two changes: B9a needs the rule-1 builder (D-sl2b9spec-3), and B9a carries the reservation record unused (it lands with the round's batch).

| PR | Pieces | Turns on | Its multi-process regtest |
|---|---|---|---|
| B9a `d2-round` | Section 2; 3.1; 3.2 R1 to R4 with the `held` hook; `zbgate.c`; `channel_index` written at R3 and R4 | A design-2 round that fails closed: no `commit0` hook yet, so the hook answers no | T0 |
| B9b `d2-open` | Sections 4, 5, 6, 7; the repository check of section 10; first, the guard's `payout_high` of 3.1 M-a | Factories go live with channels at member balance 0; S-A | T1 to T5, T-S |
| B9c `d2-terms` | Section 8; the payment engine's stop-date stand-in and `path_seq1 = 0` removed (section 10) | The factory's terms and dates; still no balance (S-B, S-C hold) | T6, T7, T-S |
| B9d `d2-balance` | Section 9; switches S-B, S-C | Balances up to `UNPROTECTED_MAX`, only with section 11's B9d rows closed | T8 to T16 of the plan |

## 13. Outcome tests, per rule

Every test runs on regtest with real programs (host and members as separate processes, `GZ_BITCOIN_BIN` ≥ 29.2) unless marked unit. Each asserts amounts to the satoshi and txids, and each has a switched-off variant or a listed mutant that shows the loss. The values below are T1-D2 at 4 members, R = 0.1 sat/vB (`tree_feerate` 100), spare rule 1: funding 407,019 sat, and each channel's capacity `chan_amt` = 100,000 + 253 = 100,253 sat (`terms.md` 4.2a).

| Rule | Test | Pass when | Switched off / mutant |
|---|---|---|---|
| Section 2 items 1 and 3 | **U-1** (unit) `gz_tree_member_profile` over T1 and T1-D2, and with term 40 = 3 | INTERIM, DESIGN2, refused on receipt | Profile hard-coded DESIGN2: U-1 and T15 fail |
| Section 2 item 3 | **U-2** (unit) a design-2 lobby given an INTERIM proposal, and the reverse | Each refused, reason 9; no nonce; no `round_signed` record | Check removed: a nonce is sent |
| Section 2 item 5 | **U-3** (unit) `ready` without record 64 in a design-2 lobby, and with it in an INTERIM lobby | `lobby_status` reason 5; the seat's state unchanged | — |
| 3.2 R6 (G2), host | **T0** (B9a) host + 4 members form a design-2 round; one member restarted during the step timeout | Every member's `sign` verdict OK on one `round_id`. The restarted member's `round_status_request` gets no `round_tier_result` (OF-9). The `tools/` rebuild gives the same tree and payout txids. The host logs `release-held commit0`, then the attempt fails at the step timeout with `missing` = all four. **Funding inputs unspent** (UTXO query). No `round_ack`. Each payout pays its member's record-64 script, the four scripts pairwise distinct | `RULE:D2_HOST_RELEASE_ORDER` mutant: results are released with no commitment 0, a member acks a factory with no channel, and the test fails |
| 3.2, 4, 5 | **T1** formation | Funding txid = the proposal's; funding output 407,019 sat. Every held tree and payout txid equals the `tools/` rebuild. `channel_id` = the leaf txid. Leaf output 0 = 100,253 sat on both sides. Commitment 0: the same txid on both sides, paying the host 100,253 less the commitment's fee and anchors, the member 0. Each member's c distinct, its `channel_index` record in the `round_signed` batch (journal read, before `accept_channel`'s send). K at a recorded receive index, not equal to any basepoint. `payout_script` = record 64. `gz_c_zb_credit` answers DESIGN2. A payment is refused `not_live`/stop (S-C) | c reused, K = basepoint, payout = factory key: each fails T1 |
| OF-4 to OF-7 | **T2** kill points: K-M2 (host not yet at O1, restart within the step timeout); K-M2' and K-M3 (restart after O1); K-M4 with the host's `commit0` missing; an idle lock of a member between O1 and O3; K-H1; K-H2; K-H3 | K-M2: the opening completes after the restart, through the rebuilt hold; live with T1's txids. K-M2', K-M3, K-M4 (host `commit0` missing), the lock, K-H1 and K-H2: the attempt fails, no result is released, no ack, **funding inputs of that attempt unspent**, and the next attempt runs on a new funding outpoint with fresh c. K-H3: resumes, releases, funds T1's txid. Across every run: no O1, O2, O3 or O4 is ever sent twice for one channel, no verification nonce is sent twice, and no completion uses a recreated nonce. The signer answers `GZ_SG_E_NONCE` and signs nothing when asked to complete without a held nonce | A resume path added at K-M3 or K-H2: the signer has no nonce and the test fails on `GZ_SG_E_NONCE`, or a nonce is recreated and the transcript check fails |
| OF-1, OF-2 | **T3** SIM-CH-21 at the program, through a test-build host fault: funding script, W, `W_host`, feerate, 13 HTLCs, a non-zero member balance, host ladder terms, and a second, different O1 | Each: the member sends reason 131, no ack, the host releases nothing, **funding inputs unspent**; the other three members' openings, though complete, released nothing | The member's 8.3 check removed: the faulty factory funds |
| OF-2, `terms.md` 9 | **U-4** (unit, `tests/node/chan_opening.h`) the round's opening under D = 180; then the member's terms, and the host's, with D absent, 36, 143, 181 or 65,535 when O1 is due | At 180: both channels, `fwd_delta` and the commitment 0 each signer signed carry 180. Otherwise: reason 131, no ack and no channel at the member; no O1 and a failed attempt at the host | `cdelay-constant` (D a constant of the build at the opening): U-4 fails |
| Section 7 | **T4** the hold: a member signer with no hold (the saved proposal withheld, test fault); a bind naming another member's leaf; one naming a leaf of another tree; a hold offered from another attempt of the same scope; terms bytes whose digest is not the slot's scope; a member restarted at K-M2 with its proposal withheld | Each refused; the restarted member's opening aborts (OF-1); with the proposal present it binds only through the rebuilt hold; the channel inactive; no signature; the watcher running | Each TH-5 mutant: the bind goes through, and the test fails |
| 4.1 | **T5** two lobbies whose R3 batches are built in the same tick; then a saved channel whose rebind fails; then a third opening; then an acked attempt that goes Abandoned at its funding deadline and is funded later (late Live) | c distinct (1, 2, then 3); basepoints, node ids and K distinct; the failed rebind's c is never given again. The late-Live channel binds, commitment 0 is fully signed in the journal, and a penalty key derives at its (epoch, c). A node call recording an (epoch, role, c) for a second scope is refused by the signer (`chan-index-refused`), and nothing is derived | Allocation from the signer's table, or from confirmed records only: c reused, and the test fails. Retire at Abandoned: the late-Live channel cannot derive its keys, and the test fails |
| Section 8 | **T6** a member at depth d: `min_expiry_delta` = (d + 4)·6 + 2 + 14, with d from the `round_signed` batch, used at O1 with no ack yet saved. A payment whose final CLTV is one block short (counted tip). A `may_ack` depth different from the saved d | Refused, balances unchanged; no ack in the last case | `GZ_NODE_EXIT_MAX_DEPTH` stand-in kept: the delta differs, and the test fails |
| SD-1 | **T7** stop dates | The host's O1 values equal `exit.md` 4.4's from E. With a host claiming a `host_stop_credit` later than `stop_bound`, a payment offered at `stop_bound` is failed back at the member (B9d; before it, S-C refuses it anyway) and balances are unchanged | Clamp removed: the payment is committed after `stop_bound`, and the test fails |
| Section 10 | **T-S** (B9b and B9c) the gate answers DESIGN2 and the host offers a payment | Failed back; member balance 0 on every signed commitment | S-C removed without S-B: still refused (S-B). That both remain until B9d is the repository check's job (section 10), not this test's |
| DZ-2 | **T-U** (B9d, unit and regtest) the gate asked while `busy[ENG_SIGN]`, with a balance held; busy held for `ZB_TRANSIENT_MAX` + 1 ticks; the round record removed after start | Busy briefly: credit refused, then retried and accepted; no `gate_failed`, no freeze, no exit transaction. Busy past the bound, and the removed round: `gate_failed`, freeze, and the leave, with the exit amount equal to the held balance less its own fees | UNKNOWN always treated as failure: an exit starts in the first case. Transient unbounded, or a missing round counted as transient: no `gate_failed`, and the test fails |

T8 to T16 of `sl2b9plan` §6 stand as B9d's graduation set, unchanged.

## 14. Spec edits made with this note, and the numbers taken

| File | Edit |
|---|---|
| `spec/terms.md` | Outer term **40 `tree_design`**; MT-56; T1-D2 owed; a dated change section |
| `spec/messages.md` | 6.4 record 64 keyed on term 40; 7.2 records 44, 52 and 64 keyed on term 40 (purpose 1); 7.9 reason **131**; 14.2: `open_channel` records **36 `host_force_by`** and **38 `host_stop_credit`** (clamped, not refused), the strict order, 1044 not for commitment 0, S5 before `funding_signed`, an interrupted opening aborted (never resent); dated change sections |
| `spec/safety-rule.md` | 4.3 retitled and pointing here; 4.1's "not specified yet" pointer fixed; 12's design-2 profile source; a dated change section |
| `spec/signing-round.md` | 14.2 retitled and pointing here; 6 step 7, the result saved before the opening; 7, the host resumes only with every commitment 0 stored; dated change sections |
| `spec/channel.md` | 8.1 to 8.3 pointing here; 9.4 S5 moved and anchored; CN-19 names "then"; MT-54's "Designed:"; dated change sections |
| `spec/journal.md` | 9.2: **`channel_index` `0x0005001c`** (one allocator, retired only at Dead, `gz_journal_type_known`); `channel_open` saved later, with the funding outpoint; `commit0` saved before `funding_signed`, anchored by the channel engine; the order rule keyed on the funding-outpoint field |
| `docs/notes/keys.md` | 12.2: c reserved in `channel_index` |
| `docs/MILESTONE-TEMPORARY.md` | MT-54 designed here; **MT-56, MT-57, MT-58** |

**Numbers taken** (each checked free on `origin/main` and on every open branch on 2026-12-12):
- **Outer term 40.**
- **Journal type `0x0005001c`.** `0x0005001a` is free but is the first-unknown sentinel of `tests/journal/test_journal_edges.c`, so it is skipped.
- **`round_abort` reason 131.**
- **`open_channel` records 36 and 38.**
- **MT-56 to MT-58.**
- **Journal type `0x00050022`, `channel_terms`** (B9c; checked the same way on 2026-12-28).
- **Outer term 44, `claim_delay`**, the fit code `0xf2` and HH-38 (checked the same way on 2026-12-29).
- **Journal type `0x00050024`, `channel_reserve`, and `channel_terms` field 6** (the opt-in host reserve; checked the same way on 2026-12-29).
- **Journal type `0x00050026`, `channel_live`** (B9b's part two; checked the same way on 2026-12-30).

## 15. Decisions

- `[OPTIONS] D-sl2b9spec-1 What makes a lobby design 2 (H-2) — designer: silent; safety-rule.md 12: the profile "never from a slice flag"; signslot.c:728 waits for "a design-2 lobby profile" — options: (a) a signed outer term (type 40); (b) every lobby from a software version on; (c) record 64's presence in readies or proposals — (a): it is inside scope and every saved round, so the host cannot change the profile per attempt and a tower or restored copy reads the same answer; absent = INTERIM fails closed; (b) is a flag by another name; (c) lets the host choose after members join — revisit at the reviews, or when INTERIM retires (then absent is refused, MT-56).`
- `[OPTIONS] D-sl2b9spec-2 Where c is saved before use (M-1) — keys.md 12.2: "in the channel_open record … before the opening message" — options: (a) a reservation record, journal type 0x0005001c, saved before the first partial signature (member) or the first open_channel (host); (b) a two-phase channel_open — (a): one record with one meaning, saved before any key of c is derived, keyed by (channel_id, round_id) so a restart is not a reuse; (b) gives one record type two shapes that every reader must tell apart — revisit if the journal gains versioned records.`
- `[DEVIATION] D-sl2b9spec-3 B9a needs the rule-1 builder (departs from the plan's OD-16 interim "rule 0 at zero balance") — messages.md 7.2 record 52 and D-b03spec-7: a new design-2 proposal must name rule 1 — options: (a) B9a waits for, or includes, B0-3's builder; (b) allow rule-0 design-2 proposals at zero balance until then, with a new rule that they never credit — (a): no spec is loosened and no second encoding of a design-2 tree enters the code; (b) creates factories saved under rule 0 for their whole life, outside the B0-3 gate condition — revisit if the coordinator prefers speed: then (b), with "a rule-0 design-2 factory never credits" written into safety-rule.md 12 first.`
- `[OPTIONS] D-sl2b9spec-4 The opening messages (M-2) — designer: BOLT 2's open_channel … funding_signed (1242/1:988-996); messages.md 14.2 defines 1028/1030; the engine signs commitment 0 in 1044 — options: (a) the spec's four messages, the engine changed; (b) 1044 for commitment 0, 1028/1030 withdrawn — (a): it matches BOLT 2 and the designer, keeps 1044's meaning (commitment n ≥ 1, with HTLC signatures), and gives the round a distinct event (funding_signed) for the commit0 hook — revisit never, unless a BOLT factory extension standardises another order.`
- `[DEVIATION] D-sl2b9spec-5 Results released only after every commitment 0 (stricter than the designer) — designer: pre-sign the tree before open_channel, publish the funding after funding_signed (1242/1:995-996) — ours: the final signatures are also held back until commitment 0 is stored (G2), and the host funds only with every ack (H1) — keep: a host cannot hand out a signed tree whose channel cannot be closed on — revisit never.`
- `[DEVIATION] D-sl2b9spec-6 No channel_factory_identifier TLV — designer: open_channel carries protocol_id, factory_id and csv_delta (1242/1:988, :1000-1005; csv_delta :1004-1005) — ours: Gazpacho's own message type on the lobby's connection, scope as the factory id, min_expiry_delta per member from its depth (section 8) — keep: no base node or plugin split exists in Gazpacho, and a single factory-wide csv_delta would be wrong for members at shallower depths — revisit if Gazpacho channels are ever carried by a third-party Lightning node (messages.md 10's bLIP-56 adapter).`
- `[OPTIONS] D-sl2b9spec-7 A host restart during the opening (M-3; plan T2(c); revised in fix round 1, revbsa H-1) — signing-round.md 7: a host that restarts mid-attempt starts a new attempt; channel.md CN-7: verification nonces in memory only — options: (a) resume whenever the tier result was saved; (b) resume only when the tier result and every commitment 0 (fully signed, CN-8) are durable (K-H3); (c) always a new attempt — (b): it needs no nonce at all, so no nonce can be recreated; (a) would need O1 or O3 resent against nonces lost at the restart; a restored host still never resumes (H13) — revisit if any resumed path is found to need a nonce.`
- `[OPTIONS] D-sl2b9spec-8 The member's stop dates (M-7; revised in fix round 1, revbsa L-1) — exit.md 4.4: the member needs no stop date of its own, and a late host_force_by is the host's loss (H20); the host's constants are unpublished (exit.md open point 2) — options: (a) refuse an open_channel whose dates exceed a member bound with an invented M_host floor; (b) send them, refuse nothing, and clamp L8 to min(host_stop_credit, stop_bound) with the member's own constants; (c) the member trusts the host's — (b): it keeps exit.md 4.4 unchanged, refuses no honest host with other constants, and a host can only stop payments sooner — revisit when exit.md open point 2 publishes the host's constants.`
- `[OPTIONS] D-sl2b9spec-9 A transient UNKNOWN from the gate (M-5, D-cn18-6; revised in fix round 1, revbsa M-3, revbsb M-3) — safety-rule.md 12: fail closed; #236: UNKNOWN with a balance → freeze and leave — options: (a) every UNKNOWN is a failure; (b) an unbounded split; (c) exactly two transient causes (signing engine busy, start not finished), bounded by ZB_TRANSIENT_MAX ticks and by a height margin before min(host_stop_credit, stop_bound), with every other cause, a missing round after start included, a positive failure — (c): (a) turns a busy signing engine into a unilateral exit of a funded channel; (b) silently disables CN-18 in the restore case it was written for — revisit with signet timings for ZB_TRANSIENT_MAX.`
- `[OPTIONS] D-sl2b9spec-10 The second lock (S-C) — options: (a) design2 = 0 alone; (b) also keep the L8 stand-in stop for payments until B9d, turned with S-B in one commit — (b): real factories hold real channels from B9b, and two independent changes are needed before a member can hold a balance — revisit at B9d.`
- `[UNCLEAR] D-sl2b9spec-11 The host's opening timeout — signing-round.md 6 step 8 gives the member's waits but not the host's — options: (a) each opening message within step_timeout_ms of the previous one, from the host's O1; (b) one step timeout for all openings together — (a): one slow member is blamed alone and a large factory is not cut short by its own size — revisit with signet timings at 16+ members.`
- `[OPTIONS] D-sl2b9spec-12 An interrupted opening (fix round 1, revbsa H-1, D-revbsa-1) — channel.md CN-7/CN-9/CN-10: verification nonces random, in memory only, never recreated; fresh nonces at every reconnection — options: (a) an opening re-establish: fresh verification nonces both ways and re-signing commitment 0 until that side's own commitment 0 is stored; (b) a restart, lock or reconnection of either side after O1 and before both commitment 0s are fully signed aborts that opening and the attempt (H9, H11) — (b): the smallest rule that can never resend or recreate a nonce; members have no money in a forming factory, so an abort costs an attempt, not coins — revisit with signet restart and abort measurements; then (a), specified as its own exchange.`
- `[CRITICAL] D-sl2b9spec-13 One c, one channel, under concurrency (fix round 1, revbsb M-1, D-revbsb-2) — keys.md 12.2: never reused; a member may be in several lobbies' rounds at once — options: (a) one in-memory allocator per (epoch, role), seeded from the journal and advanced when a reservation enters a batch, plus a signer refusal of one (epoch, role, c) for a second scope; (b) the journal's confirmed records only — (a): (b) gives two concurrent rounds the same c, so the channels share basepoints and the per-commitment seed's key input, linking the member and putting revocation material at risk — revisit never.`
- `[DEVIATION] D-sl2b9spec-14 channel_ready waits for burial, not option_zeroconf — designer: "The initiator would indicate option_zeroconf", since the channel's funding may never be published (1242/1:997) — ours: channel_ready only once the factory's funding is buried and the member is Live (C11; channel.md 8.2) — keep: a factory whose funding can still be replaced must not carry payments — revisit never.`
- `[DEVIATION] D-b9c-1 A date that is not the factory's is refused — SD-1: the member refuses no open_channel for its dates and clamps — options: (a) the clamp alone; (b) refuse any other host_force_by or host_stop_credit, and keep the clamp — (b): both sides know E, d and the constants of this build, so another value is a fault or an attack, and B9c's brief asks for a refusal on both sides; the cost is that a host with another M_host cannot open — revisit when the host's constants are published (exit.md open point 2)`
- `[DEVIATION] D-b9c-2 fwd_delta is exactly the factory's — payment.md PM-7 and section 8: at least H18's value for the deepest payer the host forwards from, which may be in another factory — options: (a) at least; (b) equal to (D + 5)·A + (B − 1) + M_host + the claim delay, D this factory's deepest leaf — (b): one source for every term; a payer in a deeper factory uses its own larger delta (PM-6), so it still pays — revisit with forwarding across factories`
- `[OPTIONS] D-b9c-3 commit_feerate at the opening is R — section 8: the host's choice, at least R and at most the member's ceiling — options: (a) any value in that range; (b) R exactly — (b): R is signed, the host's choice is not; the member's ceiling still refuses an R above it, and update_fee moves it later — revisit in B9d`
- `[OPTIONS] D-b9c-4 The delays and the in-flight cap — section 8: W and W_host by each side's condition, the cap from term 78 — options: (a) new signed terms now; (b) W = W_host = 144, the claim delay 144 and A, B, M, M_host as this build's constants, saved with the channel; the cap and the payment sizes the channel's own (1 sat to its capacity), since this build refuses a lobby carrying terms 74, 76 or 78 — (b): the claim delay as a signed term is its own item after B9c (D-354-9) — revisit there`
- `[CRITICAL] D-b9c-5 A factory's channel saved without terms — nothing written — options: (a) stand-ins; (b) terms made up from the round, if held; (c) refused: not set up, still watched — (c): a mix of old and new terms could sign a commitment the factory does not back; no release build has opened such a channel. The cost: a refused channel is not bound to the signer, so a payment whose secret was already released gets no claim if the host's commitment confirms; nothing is at stake while every balance is 0. The other way round, a build before B9c refuses to start on a journal with channel_terms (fix round 1; as field 32 of channel_open, the terms were passed over and the channel resumed on the stand-ins) — revisit in B9d, before a balance: a refused channel must keep its on-chain claims`
- `[OPTIONS] D-b9c-6 The round is no longer held at a start — nothing written — options: (a) refuse the channel; (b) the saved terms stand, compared with the saved commitments and the signer's own leaf amount — (b): a round may end while its channel lives, and refusing would cost the member its channel; the terms are written once, with the channel's first record. What then goes unchecked: the saved commitments confirm only the capacity, P(R), W, W_host and the claim delay; E, D, A, B, M and M_host, so every date, rest on the saved record alone (d is still held to the member's reservation) — revisit in B9d`
- `[UNCLEAR] D-b9c-7 Two table rows differ from the code — section 8: R_rungs 1 and at most 12 payments each way; the code: the 4-rung ladder of channel.md 10.3a and GZ_CH_MAX_PENDING — options: (a) change the code; (b) keep the code, which follows the later channel.md — (b): both are protocol constants and not a factory's terms; an opening that names another payment count is refused, so they are equal on both sides — revisit in the next spec pass`

**B9b's rest, part one (2026-12-28).**

- `[DEVIATION] D-b9b3-1 The host's reservations in a batch of their own — 4.1 puts them in R4's batch — options: (a) build R4's save here; (b) save them alone, after the last partial signature and before the first O1 — (b): c is saved before any key of it is derived, as 4.1 wants; without K-H3 a saved result would have no reader. A host restart before the release fails the attempt and spends nothing — revisit in part two, with R4 and K-H3`
- `[DEVIATION] D-b9b3-2 channel_ready is not sent before Live — the engine sent it as soon as commitment 0 was stored — options: (a) keep; (b) hold it back in a channel opened in a round, and drop one that comes — (b): channel.md 8.2 wants the funding buried first. A round not held in memory counts as not Live, so the channel stays quiet — revisit in part two (channel_ready at Live)`
- `[DEVIATION] D-b9b3-3 A reservation retired before its attempt is Dead — 4.1: only at Dead, since an Abandoned creation can still go Live — options: (a) keep every failed one until Dead; (b) retire at once where no commitment 0 can matter: the member has completed none and signed none, or the host never signed the attempt's funding, so that no transaction of its tree can ever be valid, whatever the members hold of it — (b): there is nothing for the keys of c to spend or punish, and kept ones would fill the few channel places (6.3). c is never given again either way — revisit in part two`
- `[OPTIONS] D-b9b3-4 An O1 that names no opening the member waits for — 14.2 says a message out of order fails the opening — options: (a) refuse with 131; (b) drop it, with a log line — (b): nothing is open yet, and a late message of an older attempt must not end the present one. Once an opening has begun, any wrong message ends it — revisit never`
- `[OPTIONS] D-b9b3-5 One step timer for all openings of a round — D-sl2b9spec-11: each message within the step timeout of the previous one — options: (a) a timer per member; (b) the round's one timer, set back by any opening message — (b): the wait is bounded, four messages a member and each taken once; a silent member can be found later than with (a), by at most the others' messages — revisit with larger rounds`
- `[CRITICAL] D-b9b3-6 Few channel places — GZ_NODE_MAX_CHANNELS is 4, on both sides — options: (a) raise it now; (b) keep 4 and free a place as soon as that is safe (6.3): the host's at once when an attempt fails, since it never signed the funding; a member's, once its commitment 0 is stored, only at Dead — (b). What is left: each failed attempt after that costs an honest member one place, so four of them in one or more lobbies, by a hostile host alone or by a member that withholds its ack or stops, leave the honest members no place. They then answer ready checks unready (reason 4) and are not blamed, until a buried spend of the lobby's funding input 0 frees them; a host that never spends it holds them for good. No coin is at risk, and the host loses nothing. (c) for a member, not to count a channel whose lobby has ended — needs the owner's number, and (c) decided, before balances`
- `[UNCLEAR] D-b9b3-7 The reservation table has 256 places for the wallet's life — a host uses one a member in every attempt, a member one an attempt it signs in. Freed places do not give them back: about 64 failed attempts of four members (85 of three) end design-2 rounds for that host, and one hostile member can cause them, named each time — options: (a) keep; (b) drop retired ones from memory, their highest c kept — (a) here; when full, a round fails closed — (b) before balances`
- `[OPTIONS] D-b9b3-8 A member with no fee ceiling refuses only at O1 — local-api.md 13.1: no ceiling, no channel — options: (a) refuse at O1, after its partial signatures, which fails the attempt for all; (b) refuse a design-2 lobby at the join, or not be ready — (a) is built, fail closed; (b) is recommended: such a member spoils every attempt — revisit before S-A turns on`
- `[CRITICAL] D-b9b3-9 No design-2 factory is funded yet — exit.md 6.8: the host funds only with an exit plan, and the plan refuses a design-2 tree (exit-plan-refused-tree) until M4's item "the host's design-2 recovery" is built — options: (a) fund without the plan; (b) keep the refusal, so the lobby ends Failed after a complete, acked opening — (b): (a) would leave the host's coins with no way back. T1's "goes live", channel_ready and T2 to T5 wait on that item — the owner orders it before part two`
- `[UNCLEAR] D-b9b3-10 A member whose lobby was cancelled after its ack, then restarted — its signer cannot rebuild the hold without the lobby's terms (chan-hold-missing why=lobby), so the channel is not bound — options: (a) fail closed; (b) keep the terms while a commitment 0 is held — (a) here, harmless while the balance is 0; (b) before balances, since a host could fund the tree later — revisit in part two`
- `[DEVIATION] D-b9b3-11 A lobby that ends on the signing engine's own outcome cancels its round after that call — it was cancelled inside it, which is a node error (U1); any refused host plan met it — options: (a) allow the nested call; (b) note it and cancel in the engine's next bracket — (b): engines never enter each other — revisit never`
- `[OPTIONS] D-b9b3-12 Test programs that still use the stand-in hold (MT-54) — the opening no longer needs it — options: (a) delete it here; (b) keep it for the older test-command tests until they open through a round — (b): it is in no release program — part two deletes it`
- `[DEVIATION] D-b9b3-13 K is the key of the seat's payout script — P-2 gave each channel its own receive index; channel.md CH-16 allows either, and the member's signer (A5, #433) signs only for the payout script's — options: (a) an index of its own, and a signer that is told it; (b) the payout script's key — (b): the signer already derives and checks it for the hold, so it needs no word of the program's. The cost: a commitment's output to the member and its payouts pay one script; at most one attempt's are ever on chain. A host cannot tell which option a member uses and refuses neither — revisit never`
- `[DEVIATION] D-b9b3-14 A later attempt takes the lobby's tree hold while an earlier one is not Dead — the signer keeps one tree a lobby and refuses another while a channel of the lobby is bound — options: (a) no further attempt until Dead: every lobby ends with its first failed attempt after S5; (b) one tree an attempt in the signer: a wider rule; (c) the node lets go of the earlier attempts' channels first, and the signer's rule stays as it is; (d) as (c), and the signer also wants to see that both proposals spend one input 0 — (c): nothing in the signer is changed or loosened. An earlier channel has nothing left to sign: its commitment 0 is complete, and it moves only if its factory goes Live, which at most one attempt's can (H11). What a program that is hacked can do is what it could before: unbind, and have another tree of the same lobby held, each of them checked whole by the signer; the round signer's one tree a funding output (C7) does not depend on this hold. (d) is a further check for the owner to choose; it would refuse a next attempt on another input 0 after a Dead one until the signer restarts — revisit in part two, with Live`
- `[UNCLEAR] D-b9b3-15 An earlier attempt that is funded after all is bound at the next start only — the start holds a Live attempt's tree before any other, else the newest's — options: (a) at the next start; (b) at Live at once — (a) here, since nothing yet acts on Live; until then the channel is watched and signs nothing — (b) in part two, with channel_ready at Live`
- `[OPTIONS] D-b9b3-16 A member with no channel place — options: (a) take part and refuse at O1, blamed; (b) answer the ready check unready with reason 4, as for the watch budget, and refuse a proposal the same way (chan-places-full); (c) a reason of its own — (b): the host's lobby shows it, the person sees watch_budget_full (all) — (c) with the next change of the lobby's messages`
- `[DEVIATION] D-b9b3-17 Several completed attempts of one lobby, each with its own payouts and plan — the exit engine keeps one plan and one payout set a lobby and took a second set for damage, so a wallet that had completed two attempts never started again — options: (a) the later set replaces the earlier: an earlier attempt that is funded after all is then without an exit; (b) no further attempt after a completed one until that is Dead: one withheld ack ends a lobby; (c) every attempt's set and plan are kept by funding outpoint until its funding is Dead, and the engine is given the one that counts — (c), 6.4; the cost is about 9 MB more memory in a member's program; the journal's format is unchanged (journal.md already says one an acked attempt) — revisit never`
- `[UNCLEAR] D-b9b3-18 A factory voided after it was Live — a double spend deeper than the burial depth ends the lobby's exit for good (exit_ended), its other attempts with it, though one of them may be the transaction that replaced it — options: (a) as today; (b) end the exit of that one attempt and take up the other's — (a): not reached without a reorganisation deeper than B, and the person is told of it — revisit with funded design-2 factories`
- `[DEVIATION] D-b9b3-19 Whose exit starts at E, with several completed attempts — the exit engine started the newest's and an exit started stayed on its attempt, so the one funded could be refused for good (reviews E and G of #439) — options: (a) as it was; (b) start only the one Live, buried, or alone not Dead, for good; (c) the same, and change to the certain one if a wrong one has started — (c), section 6.5: a wrong start costs nothing, a lost right one costs the member's payout; the cost is one watch an attempt from E on, up to B blocks of waiting for a funding mined just before E, and one more journal order (an exit_plan of another held attempt after exit_started) — revisit with funded design-2 factories. Two attempts both said buried (review A of #451) — options: (a) none starts, as it was; (b) every buried attempt's exit starts: safest for the money, since an exit of an attempt that is not in the chain can take nothing, but the engine holds one plan a lobby (AT-2) and two starts take two of the exit budget and twice the path's watches; (c) the one whose burial is proved starts, and gives way under EA-2 — (c), EA-5: a proved burial needs a block on the checked headers, a failed watch needs only a claimed height, so the proved one is the better word and the member no longer waits on a view that says both; two proved, or two unproved, still start none (a): there is nothing to choose by. (b) when the engine can hold more than one plan a lobby — revisit with funded design-2 factories`
- `[OPTIONS] D-451-1 A Dead attempt whose funding the chain view says is buried — the watch was dropped at Dead, so the contradiction was never seen (review A of #451) — options: (a) as it was; (b) keep watching and say it once — (b), EA-3a, within the watches of EA-3: one watch a Dead attempt, which it had before it was Dead, and its place is kept until the lobby's watches end. Not when every attempt of the lobby is Dead: no exit will ever end there, so the watches would never be dropped and the 20 places would fill; that case is a follow-up — revisit with funded design-2 factories`
- `[UNCLEAR] D-451-2 A failed watch is never asked again by the chain view — 6.5, EA-4 — options: (a) leave it: the unproved word stands until a restart; (b) set the watch again at each answered tip — (b): a later proved word, or none, must be able to replace it; the cost is one watch request a tip for a word an honest view never says — revisit never`
- `[OPTIONS] D-451-3 Two burials both proved, or both unproved — 6.5, EA-5 — options: (a) none starts; (b) every buried attempt's exit starts; (c) choose by depth or by the newer word — (a): nothing to choose by, and (b) needs an engine that holds more than one plan a lobby — revisit with funded design-2 factories`
- `[DEVIATION] D-451-4 The attention item exit_not_started, code 14, at_risk — spec/local-api.md 11.4 — options: (a) a log line only; (b) an item — (b), as review A of #451 asked; at_risk because the factory is past its end date with no exit running, though the payouts do not expire — revisit with the interface's wording`
- `[UNCLEAR] D-451-5 The reason of an exit set aside — 6.5, EA-2 — options: (a) the new plan waits for E; (b) begin again with the reason — (b) for the person's leave and a gate failure. A stop between the changed plan's save and its new start loses the person's reason (a gate failure is found again at the start) — revisit with the leave's journal`
- `[UNCLEAR] D-451-6 The unproved state in the table test — tests/node/chan_exit_choice.h — options: (a) four states for one to four attempts (three times the cases with four); (b) four states up to three attempts, three states with four — (b): the rule counts proved and unproved burials, and three attempts hold every count that decides — revisit if the test's time allows`
- `[UNCLEAR] D-b9b3-20 Several attempts and the solo tree's end-date walk — the walk's state of each payout is made once, for the first payouts the engine is given (`x->solo->ready`), and a solo payouts_held is not read by the node's load by attempt — options: (a) clear it in gz_xe_use_payouts and let xs_att_load read a solo set now; (b) with the part that gives the node's engines the walk (solo-4 part 2d), where it can be tested — (b): no program or node turns the walk on yet, so neither is reached — revisit in part 2d, before it lands`
  **Closed 2026-12-30** (part 2d, first half): (b) as chosen. A new payout set, and an exit set aside, start the walk's state and b anew (`core/exit/exit_engine.c` `solo_forget`); `xs_att_load` reads a solo set through `gz_xe_held_read`. Tests: `tests/node/solo_walk.h` `sw_attempts`, `tests/node/chan_exit_choice.h`.

**`channel_ready` at Live and the host's resume (2026-12-30; B9b's part two).** D-b9b3-2 and D-b9b3-15 are closed by it, D-solochan-1 (`SOLO-TREE.md` 8) too; D-b9b3-1 stands (the reservations keep a batch of their own, now after the saved result).

- `[OPTIONS] D-openpart2-1 How channel_ready is said for a channel whose opening is long over — channel.md 8.2, CN-7, CN-9: the opening's nonces live in memory only, and a burial takes hours — options: (a) channel_ready alone at Live, with a fresh nonce: a second way to replace a nonce, beside channel_reestablish; (b) channel_reestablish first, at every connection and at Live, and channel_ready after it while both sides are at commitment 0 — (b): one path for the first time, a new connection and a start, and a lost message is said again as in BOLT 2. Each side re-establishes once a connection; a second one would only be answered by a second one, without end — revisit never`
- `[CRITICAL] D-openpart2-2 The payment address is the host's random word, not derived — payment.md 1, messages.md 14.3 record 8 — options: (a) keep the derived address (D-solochan-1), which both sides compute; (b) the spec's: drawn by the host, saved, sent in channel_ready — (b): the derived one is a digest of the channel's outpoint, an output of a tree transaction that is not on the chain: an invoice would name the member's output to anyone who knows the tree, and to everyone once that path is published; and only (b) is unique by a check. The member refuses 0, a changed one, and one that another of its channels has — revisit never`
- `[CRITICAL] D-openpart2-3 What Live means to a channel — the round's own state, as part one had it, is Live only at a member and is let go with the round — options: (a) keep it; (b) a record of the channel, written at both sides from the side's own chain view, for that very funding, and only with both commitments 0 saved and the funding under the live-funding guard — (b). A start repairs the record from the guard — revisit never`
- `[OPTIONS] D-openpart2-4 The funding reorganised away — options: (a) stop the channel at once at any commitment; (b) before channel_ready went both ways: nothing sent or taken until it is buried again; after it: the exchange goes on, and the payments stop as for every factory (exit.md C-9) — (b): past channel_ready a revocation held back protects nobody — revisit with funded design-2 factories`
- `[CRITICAL] D-openpart2-5 When the host may take its attempt up again — OF-6, H13 — options: (a) on the saved result alone; (b) only with every member's commitment 0, both sides signed, in this journal's own part: none loaded before the last restore — (b): after a restore from a backup a member may hold a newer state — revisit never`
- `[UNCLEAR] D-openpart2-6 A Live funding the guard has no room for — funding.c's guard holds a fixed number — options: (a) channel_ready all the same; (b) none: the channel stays at commitment 0, watched, and is never used (chan-live-refused why=unguarded) — (b): a reorganisation of it would not be seen. Only a funding the guard never had room for: one the guard let go of after 100 blocks, or for a newer one's room, counts as final, and its channel runs — revisit when the guard's size is`
- `[CRITICAL] D-openpart2-7 A channel that came with a restored backup — channel.md 12.3, CH-21: its saved state may be old — options: (a) re-establish as after any start, and answer by the other side's numbers; (b) never send channel_reestablish for it, on either side: the channel is stopped, on record with its reason, the other side is told with close_request and stops too, and both persons are shown it (made whole by D-fix458-1 and -2) — (b), the spec's: an old state told to the other side is answered as one, and channel_ready would open it for payments again. A backup taken before the channel's commitment 0 holds no state of it, so nothing is stopped and nobody is told: no payment can run, and the payouts at E stand (safety-rule.md 11's restore exclusion) — revisit never`
- `[DEVIATION] D-fix458-1 A restored host says close_request to its members — messages.md 14.9 had the message from the member only — options: (a) stay silent, as before: the member goes on offering its invoices, and what is paid to them waits at the host; (b) a new message kind; (c) the same message, once a connection, that asks for nothing and sets no date — (c): the member's program knows already what to do with a stopped channel, and nothing it says tells a number of the host's state — revisit with the owner's answers on restore`
- `[CRITICAL] D-fix458-2 What a stopped channel costs whom — safety-rule.md H22, exit.md CH-21 — options: (a) the restored host publishes its commitments at once; (b) it publishes nothing for this reason alone: the member may leave, or is paid by the payouts at E — (b), the spec's H22: a restored host may hold a revoked commitment, and publishing one loses the channel. A restored member's close request is made by itself at its first tip, as exit.md 6.7 says — revisit never`
- `[OPTIONS] D-fix458-3 How the person is told — local-api.md 11.4 — options: (a) one code for everything; (b) restored_channel_at_risk for the restored member, whose money may be claimed by an old state's publisher, and channel_not_usable with a reason for every other Live channel that carries no payment, the refusals at Live (no guard, no address, not bound) included — (b): the first asks for attention now, the second explains — revisit with the screens`
- `[OPTIONS] D-fix458-4 A channel of an earlier attempt whose tree the signer refuses at Live — options: (a) not until the next start; (b) asked again at every new block, and shown meanwhile — (b): a start is not a thing the person knows to do — revisit never`
- `[OPTIONS] D-fix458-5 A host's round taken up at K-H3 that reaches its deadline before the release — options: (a) blame the members whose commitment 0 the running node does not find; (b) blame nobody — (b): at the resume every commitment 0 was on record, so one that is missing later is the host's own doing — revisit never`
- `[OPTIONS] D-fix458t-1 A close_request for a channel the signer has not bound yet — messages.md 14.9 — options: (a) drop it, as every message for a channel that is not bound; (b) save it; (c) keep it in memory and stop the channel as it is bound — (c): a restored host says it again on every connection, and a start ends every connection, so nothing is lost with the memory; no payment runs before the binding — revisit never`
- `[OPTIONS] D-fix458t-2 A restored host whose backup is older than the channel's Live record — local-api.md 11.4 — options: (a) show channel_not_usable at once; (b) only when its own chain view reports the funding Live — (b): the item speaks of a channel of a Live factory, and before that nobody expects a payment over it; the channel is stopped and the member is told all the same — revisit with the screens`
- `[OPTIONS] D-fix458t-3 The reason not_bound for a channel whose terms the start refused — local-api.md 11.4 says it is tried again at every block, and this one can only be bound by another start — options: (a) a reason of its own; (b) not_bound for both — (b), for now: the log names it (chan-terms-refused), no payment runs either way, and a new reason needs its words on the screen — revisit with the screens`

**The claim delay as a signed term (2026-12-29; `terms.md` 9; built on main and #435).**

- **[CRITICAL] D-cdelay-1 The floor on signet is 144 blocks, not 36** — `terms.md` 9; settles D-fixaf-3 — options: **144** (ruling 1's value on real factories, and what every build has signed until now); 36 (CLAIM-SAFETY 9.5, signet's faster tests); 288 — 36 blocks is six hours in which the member's app must be awake to claim a payment before the host may take it back, and signet's times are meant to rehearse the real ones. The longer floor costs a host nothing but a longer lock of its own money. A lower floor is a one-line change (with the signer's hold floor, D-fix447-1); a raised one never touches a factory already signed (D-cdelay-6). **Decided by the owner on 2026-12-22 (D-chat-22, D-chat-60): 144 on signet**, the same as on real factories, so that signet tests what ships. The register's row 1062 (D-claimsafe-11), "36 on signet (owner)", was the question (D-chat-58); 36 was not chosen. Revisit: the main network's floor, with ruling 2.
- **[CRITICAL] D-cdelay-2 The main network has no floor, so nothing of design 2 is joined, signed or opened there** — `terms.md` 9 — options: **no value, refused until the owner's ruling 2 at M14** (the shape of D-joinr-1); 144 for every network; 288 — a money rule nobody has decided is not given a default. The same holds for every other chain. Revisit: M14.
- **[OPTIONS] D-cdelay-3 The ceiling: 1,008 blocks, and never more than `lifetime_blocks` + `winddown_blocks`** — `terms.md` 9 — options: 1,008 alone; **the lower of 1,008 and the factory's life**; the wind-down alone; 65,535 — D runs from the block that confirms the host's commitment. If that commitment confirms, the channel's output is spent, so the payout at the end date cannot touch it and the member's D blocks are whole whatever the end date is; if it never confirms, the payout pays the member everything. So no D takes a claim away from a member at the end date: a longer D only favours the member, and locks payers' and the host's money for longer. The ceiling bounds that lock: a claim opened with the channel is over within the factory's life. "At most the wind-down" would refuse every D on the example terms (wind-down 36, floor 144). The payment expiry limit (2,016 blocks) still leaves room at 1,008. Revisit: with the main network's lifetimes.
- **[OPTIONS] D-cdelay-4 The record: outer type 44, `claim_delay`, two bytes, fixed for the lobby** — `terms.md` 3 — options: an adjustable value; a value in the opening message; **a fixed outer term** — D is a safety term, so it is part of the lobby's identity (the scope is the digest of these terms) and cannot move under a member. Read from 1 to 65,535; 0 and a record without term 40 = 2 are refused as malformed. A value outside the bounds is read, shown and refused by the rule, so the person sees the reason. Even, so an older app that does not know it refuses the lobby. Number 44: 42 is taken by the open work on the host's late buffer, 36 is reserved. Revisit: no.
- **[OPTIONS] D-cdelay-5 A saved factory without the term has D = 144, for ever** — `channel.md` 5.1 — options: refuse it (its channel would be left unwatched); this build's default (a later build could change it); **the fixed value every earlier build signed** — it is a fact about those records, not a default, and has its own name in the code. No factory without the term is joined, signed or opened anew. No signature moves between two values: the scope is the digest of the terms, so each funding output has one D for its whole life, and the signer refuses a state, a claim or a commitment with any other. A factory without the term whose channel was not yet open stays closed (D-fix447-3). Revisit: when no such factory is left.
- **[OPTIONS] D-cdelay-6 A live channel is not judged by the floor again** — `channel.md` 5.1 — options: judge at every start; **only at the join, before signing and at the opening** — a floor raised later would otherwise refuse the start or the signer's hold of a channel that is already open, and take the member's claims away with it. At every start the saved D must still be the signed terms'. Revisit: no.
- **[DEVIATION] D-cdelay-7 The signer's `claim_delay` setting is removed** — `channel.md` CN-14a; D-claim1-2 retired — options: keep it as a second check; **take D from the held terms alone** — a setting is a second source of D that can disagree with the signed one. The check is stricter (one value per factory, not one per program), inside the existing purpose; no new purpose, and the allow list does not grow. Revisit: no.
- **[UNCLEAR] D-cdelay-8 A payment between two factories with different D can be refused** — `payment.md` 6 — options: carry the payee's D in the invoice; **leave it: the forward fails closed with `incorrect_cltv_expiry`** — the payer's app adds the larger of its own delta and the invoice's hint. When the payee's factory has a larger D than the payer's app counts on, the host refuses to forward; the payment goes back and nobody loses anything. Revisit: with the first host that runs two factories with different D.
- **[OPTIONS] D-cdelay-9 The host chooses D only in a test build** — `local-api.md` 15.1 — options: offer the field now; **refuse a draft that has it, in a release build** — a release build opens no design-2 lobby until switch S-A, and must never open another lobby than the one asked for. The test build reads `claim_delay_blocks`, and its preview warns with the bound and the value. Revisit: when S-A is turned.

**Fix round of 2026-12-29 (rev447a, rev447b).**

- **[OPTIONS] D-fix447-1 The signer's hold keeps its own floor and ceiling of D** — `signer/hold.c`; `channel.md` CN-14a; rev447a L-1 — the signer knows its network at the hold: the terms it has just verified name the chain, and its reader takes signet's alone — options: (a) ask today's join rule at the hold: a floor raised later would refuse the hold of a live channel and take its claims away (against D-cdelay-6); **(b) two numbers of the signer's own, the lowest floor and the highest ceiling any release shipped for that network (signet: 144 and 1,008), and no hold on a network that never had a floor**; (c) leave the hold open and record the gap — (b): without it a hacked member program with terms a hostile host signed at 36 got HTLC-timeouts signed at 36, where before the term the signer signed 144 and nothing else. No new signer purpose, no new call; the allow list does not grow. The build fails if the join rule's floor ever goes under the hold's, or its ceiling over. Revisit: with ruling 2, and whenever the floor is lowered.
- **[OPTIONS] D-fix447-2 A factory's channel with no D is refused by the channel engine** — `core/channel/chan_engine.c`; rev447a N-2 — options: (a) refuse 0 for every channel: the test channel over no factory and every simulator would have to name one; **(b) refuse 0 where the zero-balance gate has passed, the only channels that can carry a payment to a member**; (c) leave 0 as "144" — (b): no factory's channel can fall back to a constant of the build, and the default serves the test command alone. Revisit: when the stand-in channel is removed.
- **[OPTIONS] D-fix447-3 A factory signed before the term whose channel is not yet open never opens** — `core/node/chanterms.c`; rev447a L-2 — options: **(a) refused: it ends by its payout at the end date**; (b) accept 144 at the opening when the round is one this node already signed — (a): it fails closed, the member loses nothing (the payout pays its whole capacity), only test factories on signet are concerned, and (b) would be a second way round the floor that every later reader has to reason about. Revisit: no.
- **[OPTIONS] D-fix447-4 The round's check of D stays asked of every purpose, with a note where purposes are admitted** — `signer/round.c`; rev447a L-3 — options: (a) ask it only of creation now; **(b) keep it, and write at `purpose_check` that a closing round must not be asked it** — (b): creation is the only purpose admitted, so (a) is a branch no test can reach and a mutant of it would survive; the note sits on the line piece A1b has to change. Revisit: A1b.
