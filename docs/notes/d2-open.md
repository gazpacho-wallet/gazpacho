# The production channel open from a design-2 factory (SL2-B9): the spec pass

**Spec pass S0 of SL2-B9, draft 1, 2026-12-12. SAFE lane:** keys, the signer, signing, transaction building and the safety rule. **Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed.** Two reviews come before any SL2-B9 code (the project rule for specs and designs touching keys, signatures or money).

**What governs.** This note governs SL2-B9's code together with the spec edits it lists in section 14. Where a spec section points here, this note is that section's text. It follows the precedent of `docs/notes/keys.md` 12. It is a marked, dated exception to the frozen proto specs (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19, register row 227).

**Source.** The planning review `sl2b9plan` (2026-12-12, on `origin/main` `93a6ba2a`): findings H-1 to H-3 and M-1 to M-7, items S-1 to S-9, and its PR order S0 → B9a → B9b → B9c → B9d. Each section below names the findings and items it answers.

**Marks.** [S]: a primary source was read for this draft (the designer's posts, fetched raw from delvingbitcoin.org on 2026-12-12, cited as topic/post:line). [C]: code read on `93a6ba2a` (file:line). [R]: reasoning, not yet checked by a test.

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
- **The channel index c is reserved in its own journal record, `channel_index` (`0x0005001c`).** The record is saved before any key of c is derived. It is never reused, and it is rebuilt from the journal at every start. K comes from the one receive allocator. The channel's payout is the seat's record-64 script (section 4).
- **The opening uses the spec's four messages (1024, 1026, 1028, 1030), and the engine changes to match them.** The engine's stand-in, which signs commitment 0 in 1044, is withdrawn. `open_channel` gains the host's two stop dates (records 36 and 38) (section 5).
- **S5 moves.** It is saved before `funding_signed`, not "before the first partial signature", which contradicted `channel.md` 8.1. The `channel_index` reservation takes S5's old place in the round's partial-signature batch (section 6).
- **Every kill point is listed for both roles** (section 6). A host restart resumes an attempt only if its tier result was saved before the opening started. Otherwise the attempt fails, and the next attempt uses a new outpoint (H11).
- **The signer builds its own tree hold** for both roles. It builds it from the saved proposal by core/tree's rules, never from tree bytes the node hands it. With no hold, there is no bind (section 7).
- **Every channel term has one stated source** (section 8): a lobby term, a member condition, the held tree, or a protocol constant. The member's `min_expiry_delta` is (d + 4)·A + (B − 1) + M, with d its leaf depth saved at the ack. The tip used is the counted tip.
- **`design2` is derived** per channel from the gate's answer at every start (section 9). It is never saved and never set by a flag. A transient UNKNOWN starts no exit.
- **Off until the balance gate closes** (section 10): `cc->design2` stays 0 in release, and the L8 stand-in stop stays as a second lock. The PR that changes either is B9d, and B9d merges only when every precondition in section 11 holds. `UNPROTECTED_MAX` is lifted by no SL2-B9 PR.

## 1. What the designer and SuperScalar say

**The designer, first-hand** [S]:

- **The order of the opening against the tree.** "The channel factory protocol would need to pre-sign any offchain transactions *before* the `open_channel` message is sent. Once the `funding_signed` message is exchanged, the participants can sign and publish the funding transaction of the actual channel factory" (1242/1:995-996).
  - **Ours** (section 3) keeps this order and is stricter. The members' partial signatures come first, then the channel exchange. The host releases the final signatures only after every commitment 0 is stored, and funds only after every ack (D-sl2b9spec-5).
- **`funding_created`** "only specifies the transaction ID and output index that hosts the actual channel" (1242/1:994).
  - **Ours:** neither side sends the outpoint. Both compute it from the held tree, and `channel_id` (the leaf txid) is the check (`channel.md` 8.2, CN-1).
- **The opening balance.** "The channels start with all funds owned by the LSP" (1242/1:386). "`push_msat` can be used" for a different start (1242/1:993).
  - **Ours:** the member starts at 0 (`channel.md` 8.4), and `push_msat` is not used.
- **A `channel_factory_identifier` TLV in `open_channel`,** with `protocol_id`, `factory_id` and `csv_delta`, for a base node with a factory plugin (1242/1:987, :1000-1006).
  - **Ours:** the carrier is Gazpacho's own message type, on the lobby's own connection. `scope` (the lobby identifier) names the factory (`messages.md` 14.1), so no such TLV is needed. The designer's `csv_delta` corresponds to our `min_expiry_delta`, computed per member from its leaf depth (section 8). D-sl2b9spec-6 records this.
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
3. **`gz_tree_member_profile(o)`** returns `GZ_TREE_PROFILE_DESIGN2` when `o` carries `tree_design` = 2, and `GZ_TREE_PROFILE_INTERIM` otherwise. It reads nothing else: no build flag, no slice, no saved value, no proposal field. The member passes its answer to `gz_tree_member_check` as `mi.profile` (today `signslot.c:728`, which returns INTERIM whatever the argument [C: `core/tree/propose.c:109-113`]). The proposal must then be of that profile.
   - A design-2 lobby with an INTERIM proposal is refused, reason 9, before any nonce.
   - An INTERIM lobby with a proposal carrying records 44, 52 or 64 is refused, reason 9 (`safety-rule.md` 12 value 1).
4. **The host's builder** reads the same term. With `tree_design` = 2, `sg_tree` and `sg_def` build through `gz_tree_d2_propose` (`core/tree/propose.c:26`). The tier then lists every tree transaction and every payout, with the payout items after the tree items (G1). Without the term, they build the INTERIM tree as today.
5. **`ready` record 64** is sent exactly when the lobby is design 2 (`messages.md` 6.4).
   - A host refuses a `ready` in a design-2 lobby without it (`lobby_status` reason 5).
   - A host refuses a `ready` in an INTERIM lobby with it, also reason 5. The member never allocates a payout index for an INTERIM seat.
6. **Records 44, 52 and 64 of `round_propose`** are present exactly when the lobby is design 2 (`messages.md` 7.2). Record 52's value is 1, as `messages.md` 7.2 already requires of every new design-2 proposal. The spare rule is therefore set from the same place: a design-2 lobby proposes rule 1, and an INTERIM one carries no record 52. A design-2 lobby cannot be formed before the rule-1 builder exists (`terms.md` 4.2a; D-sl2b9spec-3).
7. **The zero-balance gate is unchanged.** It still derives the profile from the held set (`safety-rule.md` 12), never from term 40. Term 40 decides what is *proposed and signed*. The held bytes decide what is *credited*. A design-2 lobby whose held set fails the gate credits nothing.

**INTERIM lobbies after Slice 2.** They still form, with no term 40, and hold no balance (MT-19). The host program opens a new lobby as design 2 only from B9b on (section 10, switch S-A).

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
  - It then sends `ready` with record 64 = the BIP 86 script at that index.
  - On `lobby_status` reason 130, the member retires the index and readies again with a fresh one (`messages.md` 6.4).
  - An index is never reused, including after reason 130 or a failed attempt.
- **H-a. The host fixes the script.** It keeps each seat's script fixed from the seat's first *accepted* `ready`, and refuses duplicates with reason 130 (`messages.md` 6.4). Record 64 of each proposal lists those fixed scripts.

### 3.2 The round, step by step

| # | Host | Member | Saved first (journal) | Who may move money after it |
|---|---|---|---|---|
| R1 | Builds the design-2 proposal through `gz_tree_d2_propose` (rule 1, records 44, 52, 64) and sends it | Checks it (C1 to C11, G1's payouts, `exit.md` 3.3), with `mi.profile` from term 40 | Member: `round_started` (S1 of `signing-round.md`) | Nobody |
| R2 | Collects nonces, sends `round_all_nonces` | Sends nonces for every tree item and every payout it signs | — | Nobody |
| R3 | Verifies every partial signature as it arrives (H2) | Saves, in one batch: the exposure record (C7, payouts listed), the `round_partial_sigs` bytes, and **the `channel_index` reservation of its channel** (section 4). Then sends the partial signatures | Member: that batch (`round_signed`) | Nobody: no final signature exists outside the host |
| R4 | With every partial signature verified: combines, verifies every final signature, and **saves the tier result** (`signing-round.md` 6 step 7's "saves the result"). **Releases nothing** | Waits (Signed) | Host: the tier result, with one `channel_index` record per member channel and its own `local_secret` | Nobody: the host holds results but G2 forbids their release |
| R5 | Runs one opening per member channel (section 5) | Takes part only for the channel of the proposal it accepted (`safety-rule.md` 4.3) | Section 6's table | Nobody |
| R6 | When the `commit0` hook says yes for **every** member (no bit of `missing` set): sends `round_tier_result`, then `round_complete` | Verifies the final signatures. Refuses the attempt if its own commitment 0 is not stored (G2: no ack, Abandoned at its unfinished deadline). Builds `payouts_held` and `bundle_written` (`held` hook) | Member: `round_completed` with `payouts_held`, `bundle_written` and its ack tip and depth | Nobody |
| R7 | Collects acks | Sends `round_ack` | (as R6) | Nobody |
| R8 | **Funds only with every chosen member's ack** (H1), the exact funding transaction of the proposal | Watches the funding (C11) | Host: its funding records | The host's funding. Members' money: none until Live and the gate (section 10) |
| R9 | — | At burial: Live (C11). Writes `tree_profile` = the profile derived on the held set (`safety-rule.md` 12). Sends `channel_ready` when `channel.md` 8.2 allows | Member: the Live batch with `tree_profile` | Payments: still refused until B9d (section 10) |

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
  | 16 | the member's participant position (`u16`, in the host's records) |
  | 18 | `u8` state: 1 reserved, 2 used (a `channel_open` names it), 3 retired. A later state is a new record of the same `channel_id`, and states only rise |

- **Saved before any key of c is derived.**
  - The member saves it in R3's batch, before its first partial signature, so the record exists before `accept_channel` can carry a key of c.
  - The host saves one per member channel in R4's batch, before the first `open_channel` of the attempt.
- **Allocation.** c = 1 + the highest c in the current epoch's `channel_index` and `channel_open` records for the role, counting every state, starting at 1. It is taken from the journal, never from the signer's table. A node-side check compares the new c with every loaded `channel_open` and `channel_index` record, bound or not, and refuses a duplicate as a corrupt journal.
- **One channel per c, never reused.**
  - A reservation names one `channel_id`. Two reservations of one (epoch, role, c) with different `channel_id`s are a corrupt journal.
  - A restart or a resend for the same `channel_id` uses the same c (the same channel, not a reuse).
  - Any other `channel_id` gets a fresh c, even if the attempt that held the old reservation failed.
  - A failed attempt's reservations are marked retired (state 3), in the batch that saves the attempt's end (`round_ended`, or the host's attempt failure). They stay retired.
  - A channel whose rebind fails at start does not free its c (#241 §5 item 2).
- **The signer is told before `p_keys` answers** (D-lobbykeys-4 (b)). At start, and after each reservation is durable, the node calls a signer operation that records (scope, epoch, c, role). From then on the signer derives a per-c key (basepoints, node id, onion ECDH, invoice) only for a c reserved for the caller's scope, and answers 0 otherwise. Defence in depth: the guard is the journal record.
- **After a restore,** a new epoch begins (`journal.md` 8.2) and c starts again at 1 under it. No old (epoch, c) is reachable except under `keys.md` 12.2's two exceptions.

`keys.md` 12.2's "saved in the `channel_open` record" becomes "reserved in the `channel_index` record" (section 14). **`channel_open`** keeps its contents and is saved later, when both openings are known:
- the member saves it before `accept_channel`;
- the host saves it before `funding_created`.

It gains the funding outpoint as a field (B9-5 (e)), so `chp_factory` no longer searches rounds by leaf bytes [C: `core/node/chanpart.c:322-345`].

[MILESTONE-ONLY] MT-57, One channel per member per factory, opened only inside the creation round. Here: each member channel's c is reserved in the creation round's batch and its opening runs between steps 6 and 7; no later round opens a channel. Real 1.0: liquidity sales open further channels for a member in later rounds of the same factory, each with its own fresh c. Designed: `docs/full-scope/02-liquidity-sales.md` 4.

### 4.2 K and the channel payout (P-2, P-3, P-4)

- **P-2.** K, the member's `to_remote_key` in `accept_channel` record 36, is a BIP 86 key from the one receive allocator (`keys.md` 5 and 12.1, "What is not here"). Its index is saved in `channel_open`, and in the guard's receive mark before `accept_channel` is sent. It is never a basepoint and never tweaked. Each channel gets its own index.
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
  - The second implies the first, which was checked at the ack. `channel_ready` is not checked against the payouts again with other inputs. It reads the Live state that C11 wrote.
- **`max_htlc_value_in_flight_msat`, `fwd_delta` and the stop dates** come from section 8's sources, never from the engine's stand-in constants.
- **The host's own checks** of `accept_channel` (`channel.md` 8.3, second half) refuse an `R_rungs` other than 1, or a `penalty_rate` below `htlc_protect_rate`. A refused opening is H9's abort, with that member blamed.

## 6. Opening failure and kill points (M-3, S-3)

These rules replace `safety-rule.md` 4.3 and `signing-round.md` 14.2 ("Not specified yet"). Both sections are retitled and now point here and to `channel.md` 8 (section 14).

### 6.1 The rules

- **OF-1. One opening fails, all fail (H9).** If any member's opening is refused, or does not reach "commitment 0 stored" within the step timeout, the host releases no result to anyone in that attempt.
  - "Within the step timeout" means each opening message within `step_timeout_ms` of the previous one, counted from the host's O1.
  - The host saves the attempt's failure, with the `missing` bitmap from the `commit0` hook as its blame list.
  - It sends `round_abort` reason 4 (a deadline passed) to every member, or reason 131 to a member whose opening failed the host's checks.
  - Its next attempt drops the blamed members and uses a new funding outpoint (H11), because partial signatures were released.
- **OF-2. The member refuses a bad opening** (`channel.md` 8.3; SIM-CH-21). It sends `round_abort` **reason 131** (new: "the channel opening failed this party's checks"), sends no further opening message, and is Unfinished (partial signatures are out), then Abandoned at its unfinished deadline. It never acks.
- **OF-3. Evidence.** A silent member, or one that refuses, is blamed only on the host's word. A third party cannot check it: `signing-round.md` 9, "someone did not answer". A host's `open_channel` that fails a member's private bound (W, `W_host`, feerate) is the member's choice, not a provable host fault, as C8 is.
- **OF-4. Late openings.** An Unfinished member still takes part in its channel's opening until its unfinished deadline (`signing-round.md` 6 step 8). A late exchange, like a late result, is accepted.
- **OF-5. Saved bytes are resent byte for byte, never signed again.** O3 and O4 each carry a partial signature under a fresh signing nonce.
  - The sender saves the message's bytes before sending: the host in `channel_open`'s batch (O3's bytes added), the member in S5's batch (O4's bytes).
  - After a restart it resends them byte for byte, and never signs commitment 0 again with a new nonce.
  - A receiver that already stored commitment 0 ignores a different O3 or O4 for it (as SIM-CH-7 (a)).
- **OF-6. A host restart (not a restore).**
  - If the attempt's tier result is saved (R4), the host resumes the attempt after a restart. It reloads the reservations, `channel_open`, O3 bytes and `commit0` records, resends what is unanswered, and releases only under R6's condition. This contributes nothing new, so no nonce is drawn again.
  - If the tier result is not saved, the attempt has failed. It is saved as failed, its reservations are retired, and the next attempt follows H11.
  - **A restored host never resumes** (H13): the attempt fails.
- **OF-7. A member restart.** The round is Signed again (`signing-round.md` 7) and asks for the result. The channel engine reloads the `channel_index`, `channel_open` and `commit0` records of the attempt, and resends saved bytes when asked. The member never acks without its own commitment 0 stored, re-checked before the ack (G2).
- **OF-8. The member's S5** is "its commitment 0 complete, the host's partial signature on it verified, and the `funding_signed` bytes", saved before `funding_signed` is sent. It is no longer "before its first partial signature in the creation round" (`channel.md` 9.4, `journal.md` 9.2, `messages.md` 14.2), which contradicted 8.1: the exchange starts only after the partial signatures. The reservation takes that slot (4.1).

### 6.2 Kill points: what each side holds, and what happens after a restart

**Member.** "Funds" means the member's money; it has none in the factory before Live.

| Kill after | Durable at the kill | After restart | Outcome |
|---|---|---|---|
| K-M1: proposal checked, before `round_signed` is durable | `round_started` only | No partial signature was sent, so the round is Aborted (`signing-round.md` 7). No c reserved | Nothing exposed. The attempt goes on without it, or fails at the host |
| K-M2: `round_signed` durable, partial signatures maybe sent, no O1 yet | Exposure record, partial-signature bytes, `channel_index` (reserved) | Signed; resends the partial signatures when asked; waits for O1 until the unfinished deadline | Opening completes (OF-4), or Abandoned with c retired. No key of c was sent |
| K-M3: O1 received and checked, `channel_open` durable, O2 maybe sent | Plus `channel_open` (its fields, K's index) | Resends O2 byte for byte | As K-M2 |
| K-M4: O3 verified, S5 durable, O4 maybe sent | Plus `commit0`, O4's bytes | Resends O4 (OF-5); waits for the result | Released → acks (R6 and R7). Not released → Abandoned at the unfinished deadline, never funded by its ack |
| K-M5: result verified, `round_completed` durable, ack maybe sent | Plus `payouts_held`, `bundle_written`, the ack | Resends the ack (H12 answers) | The host funds with every ack (H1), or the attempt is Abandoned at the funding deadline |
| K-M6: funding buried | Plus the Live batch, `tree_profile` | Re-derives the profile on the held set (`safety-rule.md` 12) | Live; the channel at commitment 0, member balance 0 |

**Host.**

| Kill after | Durable at the kill | After restart | Outcome |
|---|---|---|---|
| K-H1: before R4's batch | Partial signatures received (in memory only) | The attempt failed (OF-6); new attempt on a new outpoint (H11) | No result was released, no funding. The members end Abandoned |
| K-H2: R4 durable, openings partway | Tier result, reservations, `local_secret`, some `channel_open`, O3 bytes, `commit0` | Resumes (OF-6). Resends O1 and O3 byte for byte, and collects the missing O2 and O4 within a fresh step timeout | Every commitment 0 stored → release (R6). Otherwise H9 abort (OF-1) |
| K-H3: every `commit0` durable, before release | All of the above | Resumes and releases (R6) | Members ack. The host funds the proposal's txid (H1) |
| K-H4: release sent, acks partway | Plus `round_tier_result` and `round_complete` bytes (H12) | Answers status requests with the saved bytes; collects acks | Funds only with every ack (H1) |
| K-H5: funding signed or broadcast | Plus the funding records | The funding engine's own recovery (`composite-node.md` 14) | Live, or spent back (H16) |
| Any point, restored from a backup | — | H13: no resume; the attempt fails; reservations stay as restored, and a new epoch begins | No result is released from the old attempt |

## 7. The signer's tree hold for both roles (M-4, S-7; row 591 (b))

This is C569 (b), which `docs/MILESTONE-TEMPORARY.md` MT-54 lists as "not yet designed". It replaces (c): today the signer binds unchecked when it holds no tree [C: `signer/sweep.c:49-69`].

- **TH-1. The signer builds the hold itself.** The node hands it the round's inputs, never a tree:
  - the saved `round_propose` bytes;
  - the outer and frozen terms of the scope;
  - the scope's slot role.

  The signer verifies the host's record-240 signature on the proposal and the terms' signatures. It then builds the tree and the payouts with core/tree's builders (`gz_tree_build` through `gz_tree_d2_propose`'s rules for design 2), linked into the signer as `gz_sg_sweep_hold`'s builder is today. It keeps, for the scope: every tree txid, every payout txid, the member's own leaf index (member role: the leaf whose channel output is 2-of-2 of its own factory key and the host's), and for each leaf the kickoff → leaf pair. A design-2 hold requires `tree_design` = 2 in the terms it was given.
- **TH-2. It is not circular.** The node's word is not trusted for the tree. A node that hands a forged proposal fails the host-signature check. A node that hands a real proposal of another scope fails the scope check. The proposal's bytes are what the member checked and signed for in R1 to R3, so the signer's tree is the one the round signed.
- **TH-3. When the hold is built.**
  - At R3 the node hands the proposal before the member's first partial signature, and the signer builds the hold then.
  - At every start the node hands it the saved proposal of every acked or Live round, and the signer rebuilds the hold before any `gz_sg_ch_bind`.
  - A hold that fails to build leaves no hold. The channel stays inactive, its watcher still runs, and the node says why (`chan-hold-missing`).
- **TH-4. A bind needs a hold and the caller's own leaf.** `gz_sg_ch_bind` refuses unless:
  - a hold exists for the scope;
  - the bind's kickoff and leaf txids are a kickoff → leaf pair of that hold;
  - for the member role, the leaf is the member's own leaf of TH-1;
  - for the host role, the leaf's channel output names the member whose channel this is (the participant position of the `channel_index` record).

  "Any transaction of the tree" no longer suffices. With no hold there is no bind, whatever the role and whatever the build.
- **TH-5. The mutants that must die:**
  - (c) restored (no hold → yes);
  - the own-leaf test removed;
  - the kickoff → leaf pairing removed;
  - the hold built from node-supplied tree bytes.

  T4 kills each of them (section 13).
- **TH-6. Scope.** The hold covers creation trees only (purpose 1). Under K = 1 a factory has one channel per member, opened in its creation round (MT-57). The INTERIM sweep hold (`gz_sg_sweep_hold`) stays as it is for INTERIM factories.

## 8. The channel's terms and dates from the factory (B0-8, M-7, S-5)

**Source table.** Every channel term has exactly one source. "Refuses" names the side (reader) that refuses an opening otherwise.

| Term | Source | Bound | Who refuses |
|---|---|---|---|
| Channel amount | The held tree: leaf output 0 = c = `channel_sat` + P(R) under rule 1 (`terms.md` 4.2a). Never sent | Equal to the rebuild | Both: their own rebuild |
| `channel_id` | The held tree: the leaf txid (CN-1) | Equal to O1's record 2 | Member |
| W (`to_self_delay` from the member) | Member condition (CH-15) | ≥ 144 on signet, ≥ 2,016 on the network the programs refuse (CN-OP-6, row 309) | Member does not send less; host refuses above its own maximum |
| `W_host` | Host's choice, in O1 | ≤ the member's maximum, 144 on signet (CN-OP-6, row 309) | Member |
| `commit_feerate` | Host's choice, in O1 | ≥ R (CN-15); ≤ the member's `max_channel_feerate`, default its `max_tree_feerate` (C463, row 264) | Member |
| `max_accepted_htlcs` | Protocol | ≤ 12 each way (7.5) | Both |
| `max_htlc_value_in_flight` toward the member | Lobby term 78 `max_in_flight_sat` when present, else the channel amount (`terms.md` 4.6; L4) | ≤ the channel amount | Member |
| Payment sizes | Lobby terms 74 and 76 (`terms.md` 4.6) | As 4.6 | Both |
| The host's reserve on the member | Protocol: 0 (`channel.md` 7.1) | Exactly 0 | Member |
| `channel_reserve_satoshis` from the member (`host_reserve`) | Member condition (7.2, CH-2; row 307/308) | 0 while owner question 6 is open | Host |
| P(r), R | Lobby `tree_feerate` (R) and the exit-fee function (`terms.md` 4.4) | As `terms.md` | Both |
| `penalty_terms` | Member (its own); host (its own) | `R_rungs` = 1, rate ≥ `htlc_protect_rate` (10.3a; rows 209/267, OD-35) | Both |
| `fwd_delta` | Host's choice, in O1 | ≥ H18's largest value for the factory's deepest leaf: (D + 4)·A + (B − 1) + M_host | Member |
| A, B, M | The member's own constants (`exit.md` 4.3: signet 6, 3, 14) | — | — |
| `M_host` | The host's own constant (`exit.md` 4.3: signet 8) | — | — |
| d (the member's leaf depth) | Saved at the ack, in `round_completed` (`signing.h` `may_ack` `*depth`) | Not `GZ_SIGN_DEPTH_UNKNOWN`: an unknown depth opens no channel | Member |
| n | d + 3 (`payment.md`) | — | — |
| `min_expiry_delta` | (n + 1)·A + (B − 1) + M = **(d + 4)·A + (B − 1) + M**, from d above. Never `GZ_NODE_EXIT_MAX_DEPTH` once B9c lands | — | Member (L8) |
| `path_seq1` | The held tree's bytes: 1 when every input on the member's path has nSequence 1 (C8, design 2) | Never a constant | Member |
| `host_force_by`, `host_stop_credit` | Host: from its `force_plan` (#205; `exit.md` 4.4), sent in O1 records 36 and 38. Member: its own bound, see SD-1 | SD-1 | Member |
| The tip | The counted tip T_dl (`exit.md` 4.6), never one server's claim | Unknown tip: refuse every credit and every incoming commit | Member |

**SD-1. The member's stop dates.**
- The member computes its own bound from E (the saved proposal), its depth d (saved at the ack) and the whole path missing, n_host = d + 3:
  - `force_bound` = E − (B − 1) − (d + 3)·A − M_host_floor;
  - `stop_bound` = `force_bound` − PAY_STOP.
- `M_host_floor` is `exit.md` 4.3's signet `M_host` (8) as a protocol floor, because the host's own constants are not published (`exit.md` open point 2).
- The member refuses O1 when `host_force_by` > `force_bound`, or when `host_stop_credit` > `host_force_by` − PAY_STOP.
- Its L8 uses **min(`host_stop_credit`, `stop_bound`)**. A host that claims later dates is refused (T7). A host that claims earlier dates only stops payments sooner.

**Until B9d**, `host_stop_credit` feeds the host's forcing and the screens only. For payments, the L8 stand-in stop stays (section 10, S-C).

## 9. `design2` for the payment engine (M-5, S-6)

- **DZ-1. Derived, not saved.** At every start, and before every credit, the channel part sets `design2` for a channel from `gz_c_zb_credit`'s profile answer for its factory: 1 only for `GZ_PROFILE_DESIGN2`. Nothing else sets it: no build flag, no slice, no saved value. `test_pay_live`'s forced value stays in test builds only.
- **DZ-2. The UNKNOWN split** (D-cn18-6).
  - **Positive failure:** the held set is derived as not design 2, or fails its checks. With a balance, this is CN-18's fail-closed path: freeze, `gate_failed`, leave alone.
  - **Transient UNKNOWN:** the answer cannot be derived now. Causes include the signing engine being busy (`zbgate.c:76`), the work space in use, or the round not loaded yet. The credit is refused, and the question is asked again on the next tick and at the next credit. **No freeze, no `gate_failed`, no exit** starts from a transient UNKNOWN.
  - The gate's answer names which case it is. A cause not listed as transient is a positive failure (fail closed).
- **DZ-3. FORCE is consumed.** A release build in which `design2` can be 1 must consume `GZ_PAY_ACT_FORCE` (row 289). B9d's PR carries an assertion test.

## 10. What stays switched off until the balance gate closes, and the exact switch (S-8)

| # | Switch | Where (on `93a6ba2a`) | Off until | The PR that may turn it |
|---|---|---|---|---|
| S-A | The host program offers a design-2 lobby (term 40 = 2) | New lobby option of the host program | B9b (before it, every design-2 attempt fails closed for want of commitment 0, so B9a uses it in test builds only) | B9b |
| S-B | **`cc->design2`** | `core/node/chanpart.c:1179` (`= 0`) | Every row of section 11 marked "B9d" closed | **B9d only**: the line becomes DZ-1's derivation |
| S-C | **The L8 stand-in stop for payments**, the second lock | `host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN` (`channel_standin.h`; `chanpart.c:1176-1179`) | As S-B | B9d only, in the same commit as S-B |
| S-D | `UNPROTECTED_MAX` | `channel_engine.h:390` | The cap-lift gate (plan draft 5 §3), not SL2-B9 | None of SL2-B9's PRs |
| S-E | Test-only commands: `CHP_CMD_OPEN`, `--test-pay-live`, `CHP_CMD_GATE`, `--test-gate-failed`, `il-holds` | `GZ_TEST_KINDS` / `GZP_TEST_BUILD` | Never in release | — (`release_build`'s TEST_STRINGS check) |
| S-F | The K and payout stand-ins | `program/chan_signer.c` (#241's tripwire) | Never in release | — (P-4) |
| S-G | Counting copy claimed | `copy_any = 0`, `copy_through = NONE` (`chanpart.c:315-316`) | The tower (B0-6, row 151) | Not SL2-B9 |
| S-H | Signet balance steps | Runbooks SN-1 to SN-5 | As S-B | B9d's runbook |

**The exact switch.** The member balance is turned on by one commit in B9d. That commit:
1. replaces `cc->design2 = 0` with DZ-1's derivation;
2. replaces the payment use of `GZ_CH_STANDIN_STOP_UNKNOWN` with min(`host_stop_credit`, `stop_bound`) (SD-1).

No other commit of SL2-B9 changes either line. A test asserts this from B9b on: a host offer is failed back while the gate answers DESIGN2, because S-C is still in place. The B9d PR body lists, with PR numbers, each precondition of section 11 as merged.

[MILESTONE-ONLY] MT-58, The payment stop stand-in kept as a second lock. Here: from B9b to B9d a design-2 channel's payments stay refused by the L8 stand-in stop although the real stop dates are computed, so a member balance needs two independent changes. Real 1.0: the factory's own `host_stop_credit` (min with the member's bound) bounds payments, with no stand-in. Designed: `docs/notes/d2-open.md` 8.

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
| Every balance | **Row 590 (#236, CN-18)** and **D-cn18-6** | Freeze and leave; the UNKNOWN split | No balance; DZ-2 is this note's answer to D-cn18-6 |
| Every balance | **SL2-D3b**, the claim broadcast (row 590 precondition) | Released payments claimed on chain | No balance |
| Every balance | **#235, OD-30/OD-37** (idle lock, B0-4/B0-13) | The lock waits for claims | No balance |
| Section 2 (a new outer term) | **Row 227** (D2B-19, the exception to the frozen proto specs) | Editing `spec/` | As every spec pass since 2026-12-08 |
| Section 4.2 | **Row 214** (decided) | The payout is never the factory key | — |

## 12. The PRs that build it

The plan's split (D-sl2b9plan-1 (b)) stands, with two changes: B9a needs the rule-1 builder (D-sl2b9spec-3), and B9a carries the reservation record unused (it lands with the round's batch).

| PR | Pieces | Turns on | Its multi-process regtest |
|---|---|---|---|
| B9a `d2-round` | Section 2; 3.1; 3.2 R1 to R4 with the `held` hook; `zbgate.c`; `channel_index` written at R3 and R4 | A design-2 round that fails closed: no `commit0` hook yet, so the hook answers no | T0 |
| B9b `d2-open` | Sections 4, 5, 6, 7 | Factories go live with channels at member balance 0; S-A | T1 to T5 |
| B9c `d2-terms` | Section 8 | The factory's terms and dates; still no balance | T6, T7 |
| B9d `d2-balance` | Section 9; switches S-B, S-C | Balances up to `UNPROTECTED_MAX`, only with section 11's B9d rows closed | T8 to T16 of the plan |

## 13. Outcome tests, per rule

Every test runs on regtest with real programs (host and members as separate processes, `GZ_BITCOIN_BIN` ≥ 29.2) unless marked unit. Each asserts amounts to the satoshi and txids, and each has a switched-off variant or a listed mutant that shows the loss. The values below are T1-D2 at 4 members, R = 0.1 sat/vB (`tree_feerate` 100), spare rule 1: funding 407,019 sat, and each channel c = 100,000 + 253 = 100,253 sat (`terms.md` 4.2a).

| Rule | Test | Pass when | Switched off / mutant |
|---|---|---|---|
| Section 2 items 1 and 3 | **U-1** (unit) `gz_tree_member_profile` over T1 and T1-D2, and with term 40 = 3 | INTERIM, DESIGN2, refused on receipt | Profile hard-coded DESIGN2: U-1 and T15 fail |
| Section 2 item 3 | **U-2** (unit) a design-2 lobby given an INTERIM proposal, and the reverse | Each refused, reason 9; no nonce; no `round_signed` record | Check removed: a nonce is sent |
| Section 2 item 5 | **U-3** (unit) `ready` without record 64 in a design-2 lobby, and with it in an INTERIM lobby | `lobby_status` reason 5; the seat's state unchanged | — |
| 3.2 R6 (G2), host | **T0** (B9a) host + 4 members form a design-2 round | Every member's `sign` verdict OK on one `round_id`. The `tools/` rebuild gives the same tree and payout txids. The host logs `release-held commit0`, then the attempt fails at the step timeout with `missing` = all four. **Funding inputs unspent** (UTXO query). No `round_ack`. Each payout pays its member's record-64 script, the four scripts pairwise distinct | `RULE:D2_HOST_RELEASE_ORDER` mutant: results are released with no commitment 0, a member acks a factory with no channel, and the test fails |
| 3.2, 4, 5 | **T1** formation | Funding txid = the proposal's; funding output 407,019 sat. Every held tree and payout txid equals the `tools/` rebuild. `channel_id` = the leaf txid. Leaf output 0 = 100,253 sat on both sides. Commitment 0: the same txid on both sides, paying the host 100,253 less the commitment's fee and anchors, the member 0. Each member's c distinct, its `channel_index` record in the `round_signed` batch (journal read, before `accept_channel`'s send). K at a recorded receive index, not equal to any basepoint. `payout_script` = record 64. `gz_c_zb_credit` answers DESIGN2. A payment is refused `not_live`/stop (S-C) | c reused, K = basepoint, payout = factory key: each fails T1 |
| OF-6, OF-7 | **T2** kill points: K-M2, K-M4 (restart within the step timeout); K-M4 restarted after the unfinished deadline; K-H1; K-H2; K-H3 | K-M2/K-M4 in time: live with T1's txids. K-M4 late: Abandoned, no ack, **funding inputs unspent**, c retired. K-H1: new attempt on a new funding outpoint; the old outpoint's inputs unspent. K-H2/K-H3: resumes, funds T1's txid. Across every run, no O3 or O4 for one commitment 0 with two different nonces (transcript) | OF-5 removed: a second host nonce for one commitment 0 appears, and the test fails |
| OF-1, OF-2 | **T3** SIM-CH-21 at the program, through a test-build host fault: funding script, W, `W_host`, feerate, 13 HTLCs, a non-zero member balance, host ladder terms, and `host_force_by` later than SD-1's bound | Each: the member sends reason 131, no ack, the host releases nothing, **funding inputs unspent**; the other three members' openings, though complete, released nothing | The member's 8.3 check removed: the faulty factory funds |
| Section 7 | **T4** the hold: a member signer with no hold (the saved proposal withheld, test fault); a bind naming another member's leaf; one naming a leaf of another tree | Each refused; the channel inactive; no signature; the watcher running | Each TH-5 mutant: the bind goes through, and the test fails |
| 4.1 | **T5** two lobbies, two channels; then a saved channel whose rebind fails, then a third opening | c distinct (1, 2, then 3); basepoints, node ids and K distinct; the failed rebind's c is never given again | Allocation from the signer's table: c reused, and the test fails |
| SD-1, section 8 | **T6** a member at depth d: `min_expiry_delta` = (d + 4)·6 + 2 + 14. A payment whose final CLTV is one block short (counted tip) | Refused, balances unchanged | `GZ_NODE_EXIT_MAX_DEPTH` stand-in kept: the delta differs, and the test fails |
| SD-1 | **T7** stop dates | Host's O1 values equal `exit.md` 4.4's from E. A host whose O1 claims a later `host_force_by` is refused (reason 131) | Check removed: it opens |
| Section 10 | **T-S** (B9b and B9c) the gate answers DESIGN2 and the host offers a payment | Failed back; member balance 0 on every signed commitment | S-C removed without S-B: still refused (S-B). Both removed outside B9d: the test fails |
| DZ-2 | **T-U** (B9d, unit and regtest) the gate asked while `busy[ENG_SIGN]`, with a balance held | Credit refused, then retried and accepted. No `gate_failed`, no freeze, no exit transaction | UNKNOWN treated as failure: an exit starts, and the test fails |

T8 to T16 of `sl2b9plan` §6 stand as B9d's graduation set, unchanged.

## 14. Spec edits made with this note, and the numbers taken

| File | Edit |
|---|---|
| `spec/terms.md` | Outer term **40 `tree_design`**; MT-56; T1-D2 owed; a dated change section |
| `spec/messages.md` | 6.4 record 64 keyed on term 40; 7.2 records 44, 52 and 64 keyed on term 40; 7.9 reason **131**; 14.2: `open_channel` records **36 `host_force_by`** and **38 `host_stop_credit`**, the strict order, 1044 not for commitment 0, S5 before `funding_signed`; a dated change section |
| `spec/safety-rule.md` | 4.3 retitled and pointing here; 4.1's "not specified yet" pointer fixed; 12's design-2 profile source; a dated change section |
| `spec/signing-round.md` | 14.2 retitled and pointing here; 6 step 7, the result saved before the opening; a dated change section |
| `spec/channel.md` | 8.1 to 8.3 pointing here; 9.4 S5 moved; CN-19 names "then"; MT-54's "Designed:"; a dated change section |
| `spec/journal.md` | 9.2: **`channel_index` `0x0005001c`**; `channel_open` saved later, with the funding outpoint; `commit0` saved before `funding_signed` |
| `docs/notes/keys.md` | 12.2: c reserved in `channel_index` |
| `docs/MILESTONE-TEMPORARY.md` | MT-54 designed here; **MT-56, MT-57, MT-58** |

**Numbers taken** (each checked free on `origin/main` and on every open branch on 2026-12-12):
- **Outer term 40.**
- **Journal type `0x0005001c`.** `0x0005001a` is free but is the first-unknown sentinel of `tests/journal/test_journal_edges.c`, so it is skipped.
- **`round_abort` reason 131.**
- **`open_channel` records 36 and 38.**
- **MT-56 to MT-58.**

## 15. Decisions

- `[OPTIONS] D-sl2b9spec-1 What makes a lobby design 2 (H-2) — designer: silent; safety-rule.md 12: the profile "never from a slice flag"; signslot.c:728 waits for "a design-2 lobby profile" — options: (a) a signed outer term (type 40); (b) every lobby from a software version on; (c) record 64's presence in readies or proposals — (a): it is inside scope and every saved round, so the host cannot change the profile per attempt and a tower or restored copy reads the same answer; absent = INTERIM fails closed; (b) is a flag by another name; (c) lets the host choose after members join — revisit at the reviews, or when INTERIM retires (then absent is refused, MT-56).`
- `[OPTIONS] D-sl2b9spec-2 Where c is saved before use (M-1) — keys.md 12.2: "in the channel_open record … before the opening message" — options: (a) a reservation record, journal type 0x0005001c, saved before the first partial signature (member) or the first open_channel (host); (b) a two-phase channel_open — (a): one record with one meaning, saved before any key of c is derived, keyed by channel_id so a resend is not a reuse; (b) gives one record type two shapes that every reader must tell apart — revisit if the journal gains versioned records.`
- `[DEVIATION] D-sl2b9spec-3 B9a needs the rule-1 builder (departs from the plan's OD-16 interim "rule 0 at zero balance") — messages.md 7.2 record 52 and D-b03spec-7: a new design-2 proposal must name rule 1 — options: (a) B9a waits for, or includes, B0-3's builder; (b) allow rule-0 design-2 proposals at zero balance until then, with a new rule that they never credit — (a): no spec is loosened and no second encoding of a design-2 tree enters the code; (b) creates factories saved under rule 0 for their whole life, outside the B0-3 gate condition — revisit if the coordinator prefers speed: then (b), with "a rule-0 design-2 factory never credits" written into safety-rule.md 12 first.`
- `[OPTIONS] D-sl2b9spec-4 The opening messages (M-2) — designer: BOLT 2's open_channel … funding_signed (1242/1:987-996); messages.md 14.2 defines 1028/1030; the engine signs commitment 0 in 1044 — options: (a) the spec's four messages, the engine changed; (b) 1044 for commitment 0, 1028/1030 withdrawn — (a): it matches BOLT 2 and the designer, keeps 1044's meaning (commitment n ≥ 1, with HTLC signatures), and gives the round a distinct event (funding_signed) for the commit0 hook — revisit never, unless a BOLT factory extension standardises another order.`
- `[DEVIATION] D-sl2b9spec-5 Results released only after every commitment 0 (stricter than the designer) — designer: pre-sign the tree before open_channel, publish the funding after funding_signed (1242/1:995-996) — ours: the final signatures are also held back until commitment 0 is stored (G2), and the host funds only with every ack (H1) — keep: a host cannot hand out a signed tree whose channel cannot be closed on — revisit never.`
- `[DEVIATION] D-sl2b9spec-6 No channel_factory_identifier TLV — designer: open_channel carries protocol_id, factory_id and csv_delta (1242/1:987, :1000-1006) — ours: Gazpacho's own message type on the lobby's connection, scope as the factory id, min_expiry_delta per member from its depth (section 8) — keep: no base node or plugin split exists in Gazpacho, and a single factory-wide csv_delta would be wrong for members at shallower depths — revisit if Gazpacho channels are ever carried by a third-party Lightning node (messages.md 10's bLIP-56 adapter).`
- `[OPTIONS] D-sl2b9spec-7 A host restart during the opening (M-3; plan T2(c)) — signing-round.md 7: a host that restarts mid-attempt starts a new attempt — options: (a) resume when the tier result was saved before the opening (OF-6); (b) always a new attempt — (a): resuming contributes no new nonce, since the result is already combined; it saves a whole attempt and members' Abandoned records; a restored host still never resumes (H13) — revisit if any resumed path is found to draw a signing nonce again.`
- `[OPTIONS] D-sl2b9spec-8 The member's stop dates (M-7) — exit.md 4.4: the host's force_plan; the host's constants are unpublished (exit.md open point 2) — options: (a) the host sends them in open_channel and the member bounds them by its own computation with a protocol floor M_host_floor = 8; (b) the member computes them alone; (c) the member trusts the host's — (a): the member refuses later dates and uses the earlier of the two, so a host can only stop payments sooner — revisit when exit.md open point 2 publishes the host's constants (then bound with them).`
- `[OPTIONS] D-sl2b9spec-9 A transient UNKNOWN from the gate (M-5, D-cn18-6) — safety-rule.md 12: fail closed; #236: UNKNOWN with a balance → freeze and leave — options: (a) every UNKNOWN is a failure; (b) split: a listed transient cause refuses the credit and retries, starting no exit; everything else fails closed — (b): (a) turns a busy signing engine into a unilateral exit of a funded channel; unlisted causes still fail closed — revisit if a transient cause is found to persist (then a bound after which it counts as failure).`
- `[OPTIONS] D-sl2b9spec-10 The second lock (S-C) — options: (a) design2 = 0 alone; (b) also keep the L8 stand-in stop for payments until B9d, turned with S-B in one commit — (b): real factories hold real channels from B9b, and two independent changes are needed before a member can hold a balance — revisit at B9d.`
- `[UNCLEAR] D-sl2b9spec-11 The host's opening timeout — signing-round.md 6 step 8 gives the member's waits but not the host's — options: (a) each opening message within step_timeout_ms of the previous one, from the host's O1; (b) one step timeout for all openings together — (a): one slow member is blamed alone and a large factory is not cut short by its own size — revisit with signet timings at 16+ members.`
