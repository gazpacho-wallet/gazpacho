# The watchtower: a key-less tower of pre-signed transactions

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Specification draft 2.2, 2026-12-09. Not itself reviewed as a whole.** Draft 2.2 adds the wire format (3.4, the build plan's E1), the `backup_root` path (2.4, E2) and the attention codes (6, E4). Draft 2 answers the two reviews of pull request #145 (A: H1, M1 to M4 and Lows; B: M1, M2 and Lows); each change names its finding. Draft 2.1 makes the spec edits E3, E5, E6 and E8 of the tower's build plan (`docs/design-2026-12/TOWER-BUILD.md` section 3, PR #163, reviewed by both reviewers): each is marked "(the build plan's E3)" and so on where it lands. The first tower code is built on this draft (`core/tower/`, `program/tower/`).

This document specifies Gazpacho's watchtower: what rests on a tower, what it stores, when it acts, how a member knows it is alive, how several towers and public or self-hosted towers fit, what a tower learns, how it limits abuse, who pays the fees of what it publishes, and what it cannot do. It rests on these owner decisions, all tentative as of 2026-12-07:

- **The key-less watchtower** (approved 2026-12-06, and on 2026-12-07 set to ship before Slice 2): a tower holds only pre-signed transactions and acts on chain or mempool conditions. The Gazpacho project runs a public one; anyone may host their own, public or private. A member may run its own keyed always-on node, but a third party never holds a member's keys.
- **Option C of the chain re-check** (`exit.md` 10.1.2): two-stage payment outputs, fixed second-stage txids, one penalty per output, no anchor on penalties, TRUC with an anchor on the HTLC transactions (keyed to the broadcaster and funded by the host, `exit.md` CH-25, a departure from option C's keyless P2A). That is what lets a tower hold every penalty of a revoked state (`exit.md` CH-19, P6).
- **Member backups** (`exit.md` CH-20, option C): the tower is the default independent copy of the penalty data, with one encrypted blob per revoked host state.
- **Fees:** the host pays (section 10).

Companion documents: `exit.md` (O-1, 4.4, 5.4, 6.6, 6.7, CH-5, CH-17 to CH-21, CH-OP-2, 10.1.2), `safety-rule.md` (R6, R8, C12, section 11), `storage-encryption.md` (8.7, the penalty file), `transport.md`, `PROTOCOL.md` (8.2, 10), `local-api.md`. The channel specification (`channel.md`) does not exist yet; where this document needs it, it says so.

**Sources.** The designer's posts (Delving Bitcoin topics 1143 and 1242) say nothing about towers beyond the host's: "watchtowers with uptime uncorrelated with their actual LN node" (topic 1242 post 2 [S], quoted in `exit.md` H14). The old-leaf-state responses are the designer's: the "burn" transaction of topic 1143 post 16 [S] and the poisoning transaction of topic 1242 post 1 [S]. The locator and blob encryption follow the draft BOLT 13 ("Watchtower protocol specification (BOLT DRAFT REV.1)", McCorry and Delgado, `sr-gi/bolt13`, `13-watchtowers.md`) [S]. LND's towers are evidence only: they cover `to_local` only, so their blob format is not used.

**Marks.** As `exit.md`: **[S]** checked in a primary source, **[C]** read in code, **[R]** reasoning, not checked by a source or a test.

**Requirement words.** MUST, MUST NOT, SHOULD, SHOULD NOT and MAY are used as in BOLT 0 (RFC 2119). "The member" is the client wallet that hires a tower: a member, or a host using a tower for its own penalties (section 7.3). "The tower" is the service. Each section ends with its **rationale**.

## Changes, 2026-12-24: the cap's places by network prefix, per block (PR #381 fix round 4)

Re-check 3 (reviews rev381e and rev381f, H-1) found that round 3's cap let a stranger starve an honest ladder for ever: its rounds went by session and, within a round, by the send-by date, a date a stranger picks, and an overdue one counted as the nearest. 4,096 sessions from 16 prefixes, each with one overdue ladder under one transaction, took every place at every block. rev381e also found the program's chain lookups scanning every seen transaction once per ladder per tick (H-2), and the cap counted per tick, not per block (M-1). SAFE lane; no bound of 4.3 changes; D-muttower-8 amended, D-muttower-12 and D-muttower-13 in section 14.

| Change | Where |
|---|---|
| The cap's places go in rounds by network prefix (the /24 or /48 of the admission quotas), then by session within a prefix, each the least recently served first; the send-by date orders only one session's own ladders. A member alone in its prefix gets a place at every block while at most 4,096 prefixes have ladders in flight | 11, 14 |
| The cap is 4,096 places a block, over every tick at that block | 11 |
| The program looks up a transaction's height and an outpoint's spender in constant time | 11 |

## Changes, 2026-12-23: the work per block, and what a stranger can hold put to the owner (PR #381 fix round 3)

Re-check 2 of reviews rev381a and rev381b (M4 = M-1, P-a, P-b, M-2, M-3) found that the restart's bound (fix round 1) asked, at every block and for each blob held past `retain_until`, whether the scheduler held it by scanning every blob ever armed: 41.7 s a block at 100,000 strangers' blobs, longer than a block from about 380,000 to 476,000 (about 0.5 GB of the 8 GiB budget, free to a stranger), and a tower that falls behind the chain misses honest members' deadlines. Arming and expiry, on `main`, were quadratic too. SAFE lane; no bound of 4.3 changes; D-muttower-8 to D-muttower-11 in section 14.

| Change | Where |
|---|---|
| The work per block is linear in what is due: the running ladders' heights and bounds, and the blobs whose `retain_until` or bound comes due; no rescan of every armed blob, ladder or stored blob per blob. A tick gives at most 4,096 ladders their checks and a broadcast, in rounds of one ladder per session, the nearest send-by date first; the rest wait for a later block, their bounds still counted every block | 4.3, 11, 14 |
| The owner's questions on what a stranger can hold: for ever by `extend` (on `main` too), up to about 3.1 years passively against #370's one-year assumption, and #374's late blobs against the pin's bound | 14 |

## Changes, 2026-12-23: the pin's bound is the blob's, from T (PR #381 fix round 2)

Re-check 1 of reviews rev381a and rev381b (H2, M-a, M2, M3) found that a stranger could still get round the pin's bound: 24 second stages on its own transactions, confirmed one after another, renewed it each time (about 26 years at the cap), and a trigger kept in the mempool, anyone's stuck transaction, held a blob for ever at no cost. SAFE lane; built on tentative owner decisions; D-muttower-4 [CRITICAL] in section 14, amended.

| Change | Where |
|---|---|
| Besides each ladder's bound, an armed blob has a bound of its own, from its T alone: T confirmed at c, to c + 2 (min(`send_by_delta`, 52,560) + 2,016); T unconfirmed, 2,016 blocks from the first block it was found so. No later transaction renews it | 4.3 |
| A trigger in the mempool counts as unconfirmed, like one seen nowhere: 2,016 blocks from the first block it was found unconfirmed since its last confirmation, then released (it was held while in the mempool) | 4.3, 14 |
| Blobs that lapse together are released in one pass over the ladders, not one pass per blob | 11 |

## Changes, 2026-12-23: a pin with a bound, the second stage's place, a connection's last request (PR #381 fix round 1)

Reviews rev381a and rev381b (H1, M1) found that a stranger could make a tower hold a blob for ever past `retain_until` and so fill its storage, and could hold a connection slot for ever. SAFE lane; built on tentative owner decisions; D-muttower-4 [CRITICAL] and D-muttower-5 [UNCLEAR] in section 14.

| Change | Where |
|---|---|
| A target-2 ladder that does not come right after a target-1 ladder of its blob (2.2's canonical order) is a `bad_record` | 4.2, 11 |
| E5's hold of an armed blob past `retain_until` has a bound: the trigger confirmed at h, to h + `send_by_delta` + 2,016; seen nowhere, 2,016 blocks; then its ladders lapse and the blob expires (amended by fix round 2 above) | 4.3 |
| The request past a connection's 600 is refused and the connection closed | 3.4 |

## Changes, 2026-12-08: payouts under design 2 (DESIGN-2-BUILD S4)

**A marked, dated exception to the frozen proto specs (2026-12-08):** the owner keeps `spec/` as the proto specs while a new set is written; whether design 2's edits go here or only into the new set is open (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19), and this pass follows the note's recommendation to edit `spec/` and carry each edit into the new set. Built on tentative owner decisions (2026-12-07). Not itself reviewed.

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| A counting tower holds the member's payouts and leaf transaction encrypted, as its payout backup (row 151's independent copy); publishing them from E is a proposed member opt-in, off by default until the owner answers question 3 | 2, 2.6, 12, 14 | WT-1 |

## Contents

1. The model
2. What a tower stores
3. Messages
4. Triggers and what the tower publishes
5. Acknowledgements
6. Liveness
7. Several towers, and which count
8. Public and self-hosted towers
9. Privacy: what a tower learns
10. Fees: who pays, and how
11. Denial of service and quotas
12. What a tower cannot do
13. When it ships
14. Design decisions
15. Open points
16. Tests owed

---

## 1. The model

A tower is **key-less**. It holds no key that can spend, sign for, or move any coin of a member or a host. Everything it may publish is a complete transaction, fully signed and witnessed by the member before upload, encrypted so that the tower can read it only once the transaction it answers is seen. Its only key is its own identity key: the BOLT 8 static key its connections use, which also signs its acknowledgements, checks and status (sections 5 and 6). Those are BIP 340 signatures by the x-only form of that key: its x coordinate, with the secret negated when the full key's y is odd, as BIP 340's key generation does. The one key thus serves BOLT 8's ECDH and BIP 340 signatures; every signed digest is a tagged hash under a `gazpacho/tower-*` tag of its own, so no signature can be confused with another use (review of #145, A-L4; 14, OPTIONS).

**So a misbehaving tower can only fail to act.** It cannot steal: every output of everything it holds pays the member's `payout_script` (`exit.md` CH-OP-1), or, for an old-leaf-state response, is fixed by the designer's construction (2.3), and all of it is signed. It cannot publish early to any effect, since each transaction it holds spends an output of a transaction that exists only if a revoked state is published. **It cannot skip up the ladder:** rung k of every ladder carries a BIP 68 relative lock (`exit.md` 5.4, CH-17), so a tower cannot send the top rung first and give the swept value to miners; consensus holds it to the honest schedule (review of #145, A-M1). It can fail to publish, publish late, lose data, return stale backup blobs, or leak what it learns (section 9). The member's defences against those are acknowledgements and accountability (5), liveness checks (6), several towers (7), its own watcher (`exit.md` 6.6), the restore guard (`safety-rule.md` R6) and the cap of `exit.md` CH-20.

**Requirements.**
- A tower MUST NOT ask for, accept or store a private key, a seed, a passphrase, a partial signature, a nonce, or an unsigned or partly signed transaction of a member.
- A member's wallet MUST upload only complete transactions it built and verified itself, each paying only the member's `payout_script` (penalties) or what the old-state construction fixes (2.3), and MUST NOT upload any transaction that spends from, or completes, a commitment of the member's own (`exit.md` W2).
- A member's wallet MUST NOT upload anything that `storage-encryption.md` 8.7's invariant T forbids in the penalty file: no copy may move value from its rightful owner.

**Rationale.** This is the owner's model ("a place where we can use signed utxos in a mempool watchtower setup"). The safety argument is the same as for the locked watcher's penalty file (`storage-encryption.md` B6): a pre-signed penalty pays only the member and is valid only against a revoked state, so handing it out costs nothing but privacy.

## 2. What a tower stores

A tower stores two kinds of item for each session (3): **state blobs** (2.1 to 2.3), one per revoked state, which it may act on; and **backup blobs** (2.4, and under design 2 the payout backup of 2.6), which it only keeps and returns. A third kind, the **payout blob** of 2.6, which it publishes from E, is proposed and off by default (S4, 2026-12-08).

### 2.1 State blobs: locator and encryption

One blob per revoked state: per revoked host commitment of a member's channel, and, where old leaf states can exist (2.3), per superseded leaf state. Its **trigger** is that state's transaction, identified by its txid T (32 bytes in internal byte order, as in an outpoint).

```
locator         = T[0..16]                                   (the first 16 bytes of T)
key             = SHA256(T)
encrypted_blob  = ChaCha20-Poly1305(key, nonce = 12 zero bytes, no associated data, plaintext)    (RFC 8439)
```

This is BOLT 13's draft [S]: "first half of the commitment transaction id", `SHA256(commitment_txid)`, "A 12-byte long 0". The draft does not say which byte order "transaction id" means; Gazpacho uses internal byte order (14, UNCLEAR).

**Requirements.**
- The member MUST build at most one plaintext per trigger txid and MUST NOT encrypt a different plaintext under the same T. A resend MUST be byte-identical.
- The tower MUST treat a store under a locator it already holds for the same session as a resend: it MUST accept a byte-identical one and acknowledge it again, and MUST refuse a different one (reason `different_blob`, 3.3).
- The tower MUST keep blobs of different sessions under the same locator separately; a store from one session never replaces another's.

**Rationale.** The fixed zero nonce is safe only because each key encrypts one plaintext; two plaintexts under one key and nonce would give the tower their XOR before any breach. Keying by txid means the tower learns nothing until the revoked state appears, and then learns everything it needs at once. Keeping sessions apart stops a stranger from replacing a member's blob with garbage.

### 2.2 State blobs: the plaintext

The plaintext is a list of records, each `kind (u8), length (u32), body`, followed by padding. Integers are big-endian. The whole plaintext MUST be padded with a kind-0 record to the session's fixed `state_blob_size` (3.2, `session_open`): the size of the largest state the channel allows, with every payment output its limits permit (`max_accepted_htlcs`, WT-3), rounded up to a multiple of 1,024 bytes and at most the tower's `max_blob`. Every state blob of a session therefore has the same size (review of #145, B-L5).

| Kind | Name | Body | Sent by 1.0.0 |
|---|---|---|---|
| 0 | `padding` | Zero bytes | Yes |
| 1 | `header` | `version` (u8, = 1); `send_by_delta` (u32): blocks after the trigger's confirmation by which the first rung of every ladder must be out, `W − B − A − M` (`exit.md` 4.4); `rush` (u16): ⌈A/2⌉, the blocks before a ladder's send-by date at which its top rung unlocks | Yes, exactly one, first |
| 2 | `penalty_ladder` | `target` (u8): 0 = the trigger's `to_local` output, 1 = a payment output of the trigger, 2 = the output of a second-stage HTLC transaction; `spent_txid` (32 bytes): the txid of the transaction whose output the ladder spends, which is T for targets 0 and 1 and the HTLC transaction's fixed txid for target 2; `spent_vout` (u32); `rungs` (u8, 1 to 32); then each rung as `length (u32), transaction bytes`, lowest fee first | Yes: one for `to_local`, one per payment output, one second-stage ladder per payment output (`exit.md` O-1, CH-19, P4, P6) |
| 3 | `old_state_response` | `spent_txid`, `spent_vout`, `rungs`, then the rungs, as kind 2: the designer's response to a superseded leaf state (2.3) | **No.** Reserved for the receiving-room phase of 1.0 |

Rungs follow `exit.md` CH-5 and CH-17: each rung spends exactly the one outpoint named, carries no anchor and no output another party can spend, takes its fee from the value it sweeps, replaces the rung below (higher absolute fee by at least the incremental relay fee times its size, and a higher rate), and carries on its input the BIP 68 relative lock `lock_k = ⌊k · L / (R − 1)⌋` blocks, L = `send_by_delta` − `rush` (`exit.md` 5.4). **The one-rung case** (the build plan's E5): the formula is defined for R ≥ 2 only; `lock_0 = 0` for every ladder, and a ladder of R = 1 is rung 0 alone, with no lock. The tower MUST check that the locks are present and do not decrease, but it relies on consensus, not on its own check, for the schedule. A small payment output's ladders may be shorter: rungs that would leave the member less than 330 sat are dropped (`exit.md` CH-25 (ii)), so `rungs` may differ between ladders of one blob.

**Requirements on the member.**
- It MUST build the blob at the revocation it receives (`exit.md` CH-23), from the ladders it has just signed for its own penalty file, taking every second-stage `spent_txid` from its journal record of the one HTLC transaction it signed for that output (`exit.md` CH-24), and MUST upload it to every tower it uses (7). The build is canonical: records in the penalty file's order (`channel.md` 10.3a, "Order": `to_local`, then each untrimmed payment output in output order with its second stage after it), each ladder's rungs lowest first, so the blob can be rebuilt byte for byte from the penalty file for a check (6).
- It MUST include every output of the revoked commitment it holds a penalty for: `to_local`, each payment output, and each payment output's second stage. Under option C every second-stage txid is fixed when the state is signed (`exit.md` CH-OP-2), so every ladder is complete at revocation.
- A 1.0.0 member MUST NOT send kind 3.
- **It MUST NOT send a state blob whose rungs' locks are not the header's** (D-sl2b7-4 [DEVIATION], SL2-B7 fix round 1; built on tentative owner decisions of 2026-12-07): every rung k of every ladder MUST carry exactly `lock_k` for its ladder's R and the header's `send_by_delta` and `rush`. The tower checks only that the locks are present and do not decrease, so a header that disagrees with the rungs would mislead its view of the schedule without any check failing; the member's build refuses it instead (`gz_twc_state_build`). A refused build means the blob is not sent, so that tower does not count for that state (5): the cap holds. It costs nothing in practice, since the penalties are signed with the locks of the same W (`gz_ch_penalties`).

**Requirements on the tower** (when it decrypts a blob, 4.2).
- It MUST parse every record, MUST ignore a kind it does not implement, and MUST publish nothing from a record that fails 4.2's checks.
- A 1.0.0 tower implements kinds 0 to 2. It MUST store a blob it cannot yet read, since it cannot see the kinds before decryption.

**Rationale.** One ladder per output is option C's rule (`exit.md` P4): a combined penalty could be invalidated by the cheater's HTLC transaction. The second-stage ladders name their own `spent_txid`, so the tower, having decrypted the blob, also knows which HTLC transactions to watch; no second locator is needed. Fixed-size padding hides how many payments were in flight (9).

### 2.3 Old leaf states

In the first milestone leaf states never advance: one tree version per funding output (`exit.md` X-I7), one member per leaf, no liquidity sales. **So in the first milestone there is no old leaf state, and no kind-3 record.** From the receiving-room phase of 1.0, when leaf states advance (`exit.md` open point 36), a superseded leaf state is a revoked state with its own trigger txid, and the member's blob for it carries a kind-3 record: the designer's response to that old state, fully signed in advance. Topic 1143 post 16 [S] gives a "burn" transaction ("its fee is effectively the entire value of the liquidity stock"); topic 1242 post 1 [S] makes old state "punishable" by a poisoning transaction. Whether that response redistributes the host's L-stock among the leaf's members or burns it is settled with open point 36, not here (14, UNCLEAR). Whichever it is, it MUST be fully signed before upload and MUST take its fee from the value it spends, since a tower cannot add a child (10).

[MILESTONE-ONLY] MT-24, No penalty or poison on the tree. Here: "no old leaf state": kind 3 reserved and never sent. Real 1.0: no poison on chained sale steps under the current state (02 C-2); with the timed layer, a single-input poison for every output descended from a replaced state (03 TLV-3). Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

### 2.4 Backup blobs: the member's independent copy

A tower is also the default host-independent copy of the member's penalty record (`exit.md` CH-19, CH-20 option C). The member writes **one backup blob per revoked host state**. Each carries every entry of the penalty record that this tower has not yet acknowledged, plus the channel's fixed fields, so each blob stands alone and a lost write is repaired by the next (`exit.md` CH-19).

```
backup_root     = TH("gazpacho/tower-backup-root", k), k the 32-byte secret at
                  m / 254315617' / net' / 8' / 0' (every step hardened; no restore epoch;
                  `docs/notes/keys.md` 13, the build plan's E2): never a signing key
ref             = u32(restore epoch) || u32(channel index)     (the channel's CH-18 pair)
locator_i       = TH("gazpacho/tower-backup-locator", backup_root || tower_key || ref || u64(i))[0..16]
key_i           = TH("gazpacho/tower-backup-key",     backup_root || tower_key || ref || u64(i))
blob_i          = ChaCha20-Poly1305(key_i, nonce = 12 zero bytes, no associated data, plaintext_i)
```

`tower_key` is the tower's 33-byte static key. `i` is the channel's backup counter, one per channel, starting at 0 and raised by one per revoked host state, journaled before blob i is built. Each tower gets its own plaintext (the entries it has not acknowledged), and the tower key in the derivation gives each its own key, so no key ever encrypts two plaintexts. The plaintext holds: `version` (u8, = 1); the channel's reference (factory and channel index); the CH-19 fixed fields (restore epoch and revocation basepoint index of CH-18, the host's delayed-payment and payment basepoints, `use_revocation_leaf`, `to_self_delay`, the channel output, the `payout_script`); the entries `(commitment number, secret)` not yet acknowledged by this tower; the highest commitment number revoked; then padding to the next power of two of at least 1,024 bytes (review of #145, B-L5).

**The bytes** (draft 2.2, TB-S2; big-endian; built on tentative owner decisions of 2026-12-07): `version` (u8, 1) ‖ `ref` (8) ‖ `factory_id` (32) ‖ `channel` (u32, the channel index) ‖ `fixed_len` (u16, at most 4,096) ‖ the CH-19 fixed fields as the channel engine encodes them ‖ `n` (u32, at most 4,096) ‖ n × (`commitment number` (u64) ‖ `secret` (32)) ‖ `highest` (u64) ‖ zero bytes to the padded size. A reader refuses any other version, a length past the end, a `ref` other than the one it asked for, and padding that is not zero or not to the next power of two of at least 1,024 bytes (`core/tower/member.c`).

**The CH-19 fixed fields** (SL2-B7, 2026-12-18; built on tentative owner decisions of 2026-12-07): `fixed_len` = 150, and the bytes are, big-endian, `chan_index` (u32, the revocation basepoint's index of CH-18) ‖ `epoch` (u32, its restore epoch) ‖ the host's delayed-payment basepoint (33) ‖ its payment basepoint (33) ‖ `use_revocation_leaf` (u8, = 1, `channel.md` 10.2) ‖ `to_self_delay` (u32) ‖ the channel output's txid (32) ‖ its index (u32) ‖ `payout_len` (u8, 1 to 34) ‖ the `payout_script`, zero-filled to 34 bytes. A reader refuses any other length, `use_revocation_leaf` other than 1, a basepoint whose first byte is not 2 or 3, a `payout_len` out of range and a non-zero fill (`gz_twc_fixed_decode`, `core/tower/chan.c`). `ref` and `channel` are the fixed fields' own epoch and index. The fields come in CH-18's order (the basepoint's index, then the epoch it was derived under), which is the reverse of `ref`'s (epoch first, so a channel's locators group by restore): the two are separate encodings and each is fixed here (D-sl2b7-5; a vector is owed, V-CH-8).

**Requirements on the member.**
- It MUST NOT use a counter value twice with different plaintexts for one tower. It journals the counter **and the ciphertext** in one batch before sending the blob, and only ever resends the journaled bytes, so a crash between building and an acknowledgement cannot produce a second plaintext under the same key (review of #145, A-L1). It MAY drop a channel's journaled ciphertexts once the channel has left the guard table (`safety-rule.md` R6) and every one of its blobs is past `retain_until`, at every tower; the counter record stays (round 2, R2-N1).
- It MUST give every backup blob of a channel, at every tower, the same `retain_until`, and extend them together (2.5), so a channel's blobs expire together and never leave a gap in its counter.
- **After a restore** it MUST NOT write a backup blob for any channel that existed before the restore: it assumes every such channel stale and closes it (`exit.md` 6.7, CH-21). New channels have a new restore epoch, so a stale journal can never reuse a key.
- **To read after a restore,** for every channel the restore guard lists (`safety-rule.md` R6: its (epoch, channel index) and `revoked_high`) and every channel the restored data knows, it reads blobs from **every** tower it knows (the towers named in the restored data and the built-in default, 8) from i = 0 upwards until 8 consecutive locators are missing at that tower, and from every folder copy. A locator the tower did not answer (refused, `rate_limited`, a dropped connection, an answer that does not parse) is **not** missing: the read stops there as incomplete and is resumed at that locator later; until it completes the restore is not finished and the wallet fails closed (review rev2nd196 F2).
- It MUST treat what it reads as untrusted: it decrypts and checks each blob, **merges** the entries from every tower and folder (their union; the highest revoked number is the largest any copy holds), and counts the record complete only as `exit.md` 6.7 item 3 says: an entry for every number from 0 to the highest, and the highest at least the device guard's `revoked_high` for that channel. With no device guard count for the channel it MUST NOT count the record complete (review of #145, A-H1).

**Requirements on the tower.** It MUST return every backup blob (kind 2 only) it holds under a locator, from every session, to anyone who presents that locator (3.2, `backup_read`; the reader trial-decrypts; review of #145, A-L6), with no session, and MUST rate-limit such reads (11). It MUST NOT answer `backup_read` with a state blob or say whether a state blob exists under a locator; otherwise the host, which knows every txid of its own commitments, could ask whether a member uses this tower.

**Rationale.** `exit.md` 6.7 protects a restored member only if a complete penalty record survives somewhere the host did not choose. Reading by locator needs no key of any epoch, so a restored wallet signs nothing with an old key and `safety-rule.md` C12 is untouched: `backup_root` is a symmetric secret, never a signing key. A locator nobody else can compute is the read capability. Per-channel counters, shared expiry and no writes to pre-restore channels make key reuse impossible after a stale restore, and keep each channel's blobs gap-free for the scan. A tower that answers "none" for its newest blobs cannot pass off a shortened record: the merge takes every other copy's entries, and completeness is judged against the device guard's `revoked_high`, written with every revocation, never against the copy's own highest number. Without the device guard (a new device restored from an export) completeness cannot be proven, so the channel stays `at_risk` (`exit.md` 6.7 item 3); the towers' state blobs still answer a breach meanwhile. What a backup blob would give a thief is the host's revoked secrets, which sign nothing without the member's revocation basepoint secret; invariant T holds.

### 2.4.1 The factory backup blob, findable from the seed alone (the build plan's E3)

A member also writes, for each factory and each tower, **one factory backup blob**, written once when the factory goes live (`DESIGN-2-BUILD.md` JR-1 and WT-1; the build plan's WTB-5, WTB-21). Its locator holds no restore epoch, since epochs are random after a restore (`safety-rule.md` R2) and the device that knew them may be gone.

```
j               = a wallet-wide factory-blob counter, u64, journaled; one value per factory
locator_j       = TH("gazpacho/tower-factory-backup-locator", backup_root || tower_key || u64(j))[0..16]
key_j           = TH("gazpacho/tower-factory-backup-key",     backup_root || tower_key || u64(j))
blob_j          = nonce (24 random bytes) || XChaCha20-Poly1305(key_j, nonce, no associated data, plaintext_j)
```

The plaintext holds `version` (u8, = 1); `j` (u64); a `status` (u8: 1 = live, 2 = ended, the tombstone below); for a live factory, the factory's id and every payout of the payout path, the distribution transaction, each with its anchor-only child, and the member's leaf transaction (`DESIGN-2-BUILD.md` JR-1); and, per channel of the factory, its `ref` (restore epoch, channel index, 2.4) and its backup-counter range, so the blob is also the **index** a seed-only restore follows to that channel's backup blobs; then padding to the next power of two of at least 1,024 bytes. It is stored with `kind` 2, like every backup blob, and is returned by `backup_read` (3.2).

**The bytes** (draft 2.2, TB-S2; big-endian): `version` (u8, 1) ‖ `j` (u64) ‖ `status` (u8); for a live factory then `factory_id` (32) ‖ `held_len` (u32) ‖ **JR-1's `payouts_held` record, byte for byte** as the journal holds it (`journal.md` 9.1, record 0x0007001a: every payout of the path and the distribution transaction, each fully signed with its txid, spent outpoint, own output and anchor-only child, and in its field 10 the member's signed leaf transaction) ‖ `n_chan` (u16, at most 64) ‖ n_chan × (`ref` (8) ‖ `lo` (u64) ‖ `hi` (u64), the backup counters written) ‖ zero bytes to the next power of two of at least 1,024. A tombstone is the first ten bytes and padding. Carrying JR-1's record unchanged means the restored wallet hands the exit engine exactly the bytes it would have journaled, and its own reader (`gz_xe_held_decode`) checks them; the tower blob adds no second encoding of a payout. A reader refuses another version, a `j` other than the one whose key decrypted it, a length past the end, and non-zero or short padding.

**Requirements on the member.**
- It MUST journal `j`, the nonce and the ciphertext in the batch that makes the factory live (`DESIGN-2-BUILD.md` J1), before sending, and MUST only ever resend those journaled bytes.
- **No gaps, ever.** At each tower, every factory blob from `j = 0` to the highest `j` the member has written MUST carry one shared `retain_until`, extended together with the newest live factory's (2.5's rule for a channel's blobs, applied to the whole `j` sequence). The blob of an ended factory is kept, not let expire, while any later factory is live.
- **A tower added later is backfilled** before it counts: it receives a blob for every `j` from 0 upwards, the full blob for each live factory and, for each ended one, its kept ciphertext (or a tombstone).
- **Repair by re-storing.** Whenever a tower lacks a live copy of a lower-`j` blob (a tower added later, a lapse of the shared `retain_until`, or a restore after which no session key can `extend` the old blobs), the member MUST re-store that `j`'s ciphertext byte for byte under a current session: the journaled ciphertext, or after a restore the ciphertext it read back with `backup_read`. The tower keeps sessions apart (2.1), so no new plaintext is made. Only for a `j` whose ciphertext the member no longer has and no tower returns does it write a **tombstone**: `version`, `j`, `status` = 2 and nothing else, a second plaintext under `key_j`, safe because every factory blob carries its own random 24-byte nonce.
- The journal keeps every factory blob's ciphertext, and the session (its number t and public key, never a secret: 3.1) that stored it, while any higher `j` is live.
- **Reading after a restore:** at every tower it knows (the built-in default, the towers in any restored data, any the person enters) it reads `locator_j` from `j = 0` until 8 consecutive locators are missing (a locator not answered is not missing: 2.4), decrypts every blob returned under each (a stale restore may have left two), and follows each live blob's `ref`s to that channel's backup blobs (2.4). New factories then take `j` above the highest found or journaled.
- **Counting** (5, `exit.md` CH-20): above the cap a factory counts as copied at a tower only once its factory blob **and every factory blob or tombstone of lower `j` at that tower** is acknowledged and not past its `retain_until`.

**Requirements on the tower.** None beyond a backup blob's: it cannot tell a factory blob from any other backup blob. The random `check` of 6 draws from these blobs too, so a tower that drops one is caught as lost data.

**Rationale.** A wallet-wide counter is the one name a seed-only restore can enumerate. The random nonce makes a `j` reused after a stale restore harmless, where 2.4's zero nonce relies on a counter never reused. Keeping the whole sequence alive, backfilling and re-storing byte for byte keep the scan's gap rule from stopping before the live factories, at the cost of one small blob per factory ever made (the build plan's WTB-28, WTB-29).

### 2.4.2 The folder copy: the same blobs, and each state's ladders (SL2-B7)

(2026-12-18, `docs/SLICE-2-PLAN.md` SL2-B7 and SL2-D2; fix rounds 1 and 2 the same day. Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Decisions D-sl2b7-1 to D-sl2b7-3 and D-sl2b7-6.)

A folder the person chose (`exit.md` CH-20) holds 2.4.1's factory blobs and, per revoked state, one **copy item**: 2.4's backup fields with that state's penalty-file entry. Its factory blobs use 2.4.1's encoding and reader; its items are their own encoding under their own tags. The folder takes the place of a tower key with a **copy folder key**:

```
folder_id       = TH("gazpacho/folder-id", backup_root || u32(k))
copy_folder_key = 0x00 || folder_id
```

`k` is the **folder index**: a wallet-wide counter, journaled, one value per folder set up, below 64. Nothing of `folder_id` is written in the folder: a restore given only the seed and the folder's files derives the id for every k from 0 to 63 and reads the factory blobs under each (2.4.1's scan), so there is no id file whose loss, truncation or overwrite (a sync conflict, a person's cleanup, a provider restoring an old version) could leave a counting folder unreadable (SL2-B7 fix round 1, rev327a M1). A wallet that has set up 64 folders sets up no more. New folders take k above the highest journaled or found in a restore; a k reused after a stale restore is harmless, as for 2.4.1's `j`: the factory blobs carry random nonces, and the items' keys hold the channel's `ref`, whose restore epoch is new for every channel after a restore. No compressed key starts with 0x00, so no copy folder key is a tower's, and no derivation of 2.4 or 2.4.1 under a copy folder key meets one under a tower key. (`copy_folder_key` is not `diagnostics.md`'s `folder_key`.)

- **The factory blobs**: 2.4.1's, sealed under `copy_folder_key` in the place of `tower_key`, with 2.4.1's rules on the member (journaled before the write, written again only byte for byte, no gaps, tombstones): `d2:JR-1`'s `payouts_held` byte for byte, with the member's leaf transaction in its field 10, and the index to the channel's items. A folder's factory blob is written once, when the factory goes live, before its channels have revoked any state, so its counter range is `lo` = `hi` = 0: a restore from a folder reads a channel's items by counter from i = 0 until 8 are missing and does not rely on `hi`.
- **One copy item per revoked host state**, under the channel's backup counter i (2.4), which equals the state's commitment number (one per revoked state, from 0):

```
locator_i = TH("gazpacho/folder-copy-locator", backup_root || copy_folder_key || ref || u64(i))[0..16]
key_i     = TH("gazpacho/folder-copy-key",     backup_root || copy_folder_key || ref || u64(i))
item_i    = ChaCha20-Poly1305(key_i, nonce = 12 zero bytes, no associated data, plaintext_i)
```

  The plaintext (big-endian): `version` (u8, 1) ‖ `ref` (8) ‖ `factory_id` (32) ‖ `channel` (u32) ‖ `fixed_len` (u16, 150) ‖ the CH-19 fixed fields (2.4) ‖ `n` (u32, at most 8) ‖ n × (`commitment number` (u64) ‖ `secret` (32)): the newest entries this folder has not acknowledged, at most 8, the last this item's own ‖ `highest` (u64), the state this item is for ‖ `pen_len` (u32) ‖ **that state's penalty-file entry**, byte for byte as the penalty file holds it (`channel_pfile.h`: every ladder of the state, `exit.md` CH-19) ‖ zero bytes to **the item size**, one size for every item (below). A reader refuses another length, another version, fixed fields that do not decode or whose epoch and index are not `ref`'s and `channel`'s, a `ref` other than the one it asked for, a `highest` other than the counter i it was read under (an item elsewhere is one a restore's scan by counter may never reach; SL2-B7 fix round 2, rev327a R1-M1), more than 8 entries, entries not strictly ascending or above `highest`, a penalty-file entry that does not decode, is not the entry of `highest`, or is of another channel output, and padding that is not zero (`gz_twc_copy_decode`, `gz_twc_copy_open`). A writer never seals the item of state n under another counter (`gz_twc_copy_seal` refuses it). The tags are their own, so no key of 2.4 ever encrypts this second plaintext; 2.4's rules on the counter (journaled with the ciphertext before the write, only those bytes ever written again, no write for a pre-restore channel) apply unchanged.
  - **Why at most 8 entries** (D-sl2b7-6 [DEVIATION] from `exit.md` CH-19's "each write to a copy carries every entry since the last write that copy acknowledged", for folder items only; built on tentative owner decisions of 2026-12-07), where 2.4 carries every entry not acknowledged: a folder counts for state n only with every item 0 to n (below), and each item carries its own entry, so a counting folder always holds the whole record; the carried tail only repairs the record (not the ladders) of a folder that does not count. Bounding it is what lets every item have one size. Nothing a restore could reach is lost by the bound: entry k is missing from a folder only when items k to k + 7 are all missing (any present item up to k + 7 carries it), and a restore's scan by counter stops at 8 missing in a row, so the items above that gap were out of its reach under CH-19's rule too. **That holds only while the cap (8 entries) is at least the restore's stopping point (8 missing counters)**: a stopping point raised above the cap would let a restore reach an item whose lower entries no present item carries. The two are tied in code (`GZ_TWC_COPY_ENTRIES` must be at least `GZ_TWC_ITEM_GAP`, checked at compile time in `core/tower/chan.c`), and either changes only with the other (SL2-B7 fix round 2, rev327a R1-N1).
- **The item size** (D-sl2b7-3 [OPTIONS], fix round 1; built on tentative owner decisions of 2026-12-07): the plaintext is padded to one fixed size, the largest item the channel profile allows: the head and fixed fields, 8 entries, and a penalty-file entry of the fullest state, bounded as its 128-byte head, 112 bytes per rung beside the rung's own bytes (44 rungs), and the rungs' bytes, which `state_blob_size` (2.2) already bounds; rounded up to a multiple of 1,024. Under the ladder profile that is **15,360 bytes** (15,376 sealed; `gz_twc_copy_size`). An item that would not fit is not written, so the folder does not count for that state (fails closed); none of the profile's states comes near it (the fullest measured needs 13,029 bytes with 8 entries).
- **Counting** (`exit.md` CH-20, SL2-D2 `gz_chc_ack`, `gz_twc_tally`): a folder counts for state n of a channel once, read back after its sync:
  1. it holds the factory blob whose `payouts_held` is the wallet's (and so its leaf transaction), and that blob lists the channel's `ref` (a seed-only restore follows only listed channels);
  2. **it holds a factory blob or tombstone for every lower `j`**, read back, as 2.4.1's counting rule says for a tower: a seed-only restore stops after 8 consecutive missing `j`s, so a blob above a gap is not restorable (SL2-B7 fix round 1, rev327b M1). The tally takes the factory blobs read back by `j` and finds the payouts itself; no caller can skip the rule;
  3. it holds every record entry from 0 to n, and **every state's own item from 0 to n**. A lost write of state k is repaired for the record by the next item, which carries entry k, but not for k's ladders, which only item k holds: the folder then counts through k − 1 until item k is written again from the journaled bytes. Since the items are gap-free and i is the commitment number, a restore's scan by counter reaches every one. The tally takes, with each item read back, the counter it was read under, and refuses an item whose `highest` is not that counter (`gz_twc_tally`; SL2-B7 fix round 2, rev327a R1-M1): a folder whose items sit at other counters does not count, since a restore might stop before them.
- **Backfill.** A folder added later, or one found to lack lower files, is backfilled before it counts: it receives a factory blob for every `j` from 0 upwards (the full blob for each live factory, built from the journaled `payouts_held` and journaled before the write, and a tombstone for each ended one; a folder key is never a tower key, so the towers' ciphertexts cannot be reused), and, for every live channel, an item for every revoked state from 0, built from the journaled penalty-file entries and record and journaled before the write. A lost file of a folder already written is written again from its journaled bytes. Until the backfill is read back, that folder does not count, and the cap of CH-20 (a) holds unless another copy counts.
- **The read-back's cost.** Reading back every item from 0 to n at every update costs O(n) per update (about 31 MB per 1,000 payments at the end). SL2-D2's writer reads back only the new item (and the factory blobs once), and journals what it has read back, so the tally is kept, not recomputed.
- **Sizes** (measured, `tests/channel/test_channel_blob.c`): the factory blob of a four-member design-2 factory 4,136 bytes; every state's item 15,376 bytes sealed, whatever was in flight. At two revoked host states per payment (the ladder test's count), that is **30.8 MB per 1,000 payments**, against the tower's 20.5 MB (9,232 + 1,040 bytes per state); with the earlier power-of-two padding it was about 6.2 MB per 1,000 payments made one at a time (per payment one item with nothing in flight, 2,064 bytes, and one with one payment in flight, 4,112 bytes), and up to 32.8 MB at the fullest. What the folder's holder learns: 9.

**Rationale.** `exit.md` CH-19 asks a folder write to carry the state's ladders, so a restore from the folder alone answers every output, not only `to_local`. The state blob of 2.1 cannot serve: its key is the revoked commitment's txid, which a restored wallet does not know before a breach, and a locked watcher needs the ladders before one. Sealing the penalty-file entry under `backup_root` lets a seed-only restore read it, and rebuild from it byte for byte the state blob a tower holds (6's check). Deriving `folder_id` from the seed keeps the folder's one name where the seed is; counting only what a seed-only restore would reach (no gap below the factory blob, the channel listed, every item) is CH-20's condition that a counting copy be restorable.

### 2.5 Retention

Every stored blob carries `retain_until` (a block height). A tower MUST keep a blob it acknowledged until the tip passes `retain_until`, and MAY delete it after. A member sets `retain_until` for a state blob to the tip plus the tower's `max_retention`; where that falls before the channel's factory end height E plus 2,016 blocks, the `watch_by` cap below covers the gap until it can extend (review of #145, A-L5). It MUST extend it (3.2, `extend`) whenever it runs and the channel output is still unspent by a payout or a current commitment within 2,016 blocks of the old value; for a backup blob, the same for the channel it names; for a factory backup blob (2.4.1), every `j` of the sequence together, while any factory is live. A tower states its longest retention in its terms (3.2; at least 52,560 blocks, about a year) and refuses longer (`retention_too_long`). A tower MUST refuse an `extend` that lowers a blob's `retain_until`. **The member's `watch_by` date** (`exit.md` 10.2) MUST NOT be later than the earliest `retain_until`, less 144 blocks, among the state blobs its counting towers hold for a channel whose output is unspent: past that date nothing guarantees an answer, and the wallet must run.

**Rationale.** A revoked state can be published at any time until the channel output is spent by a payout or the current commitment (`exit.md` 4.4, O-1). Under design 2 the payouts at E spend it, but only once someone publishes them, and a tower does not (12); a host planning to cheat will not. So a tower's cover ends at `retain_until`, and the person is told that date as the latest the wallet must next run. Expiry rather than deletion is the default, since a deletion names the member's blobs together (9).

### 2.6 Payouts under design 2 (proposed)

(S4, 2026-12-08; `docs/design-2026-12/DESIGN-2-BUILD.md` WT-1, D2B-12, its fix round 1 M-2; register row 151. Built on tentative owner decisions (2026-12-07). Not itself reviewed.)

**The payout backup: held, always.** A counting tower (7.2) SHALL hold the member's `payouts_held` (`journal.md` 9.1: every payout of its payout path, the distribution transaction, their anchor-only children and its leaf transaction) as a backup blob of its own: one per acked design-2 attempt, written once, from `payouts_held` as the member saved it before its `round_ack` (`exit.md` 3.3; fix round 1, revd2sa M1); its acknowledgement is what row 151 waits for before any credit above `UNPROTECTED_MAX`. It is encrypted, read by locator and treated on reading exactly as 2.4's backup blobs are (untrusted; merged with every other copy, folder or tower), and kept until `retain_until`, extended while any shared output of the factory on the member's path is unspent. Its locator and key are derived from `backup_root` in a domain of their own, never from a channel's backup counter, so no key ever encrypts two plaintexts; the derivation and its tags (registered in `PROTOCOL.md` 8.2) are fixed with piece TW1 of DESIGN-2-BUILD, and **until they are, no tower counts for this copy**: the member's folder copy (`exit.md` CH-20) is the only one, and without it the wallet credits nothing above `UNPROTECTED_MAX` in that factory (row 151). The tower learns nothing from it: it holds ciphertext under a locator nobody else can compute.

**Payout blobs: published from E, only if the member opts in** (proposed; DESIGN-2-BUILD question 3 is unanswered, and section 14's decision not to publish payouts stands until it is; off by default). A member MAY give a tower, for each payout of its payout path and for the distribution transaction, a payout blob: the signed payout and its pre-built anchor-only child, in plaintext (its message in 3.2 is added with TW1). The tower MUST check, before it stores one, that it is a complete transaction with lock time E, whose every output pays a 34-byte P2TR script or a P2A, and whose child is keyless; and, from the tip E, MUST broadcast it while the outpoint it spends is unspent, rebroadcast every block, and keep it until that outpoint's spend is buried. It adds no trust: the payout pays only the members' payout scripts and the anchor, every one of them pre-signed by the members, and the anchor-only child costs the tower nothing. It costs privacy: the tower learns the member's path, amounts and payout script before any breach (9; 14).

**Rationale.** Without the payout backup, a member whose device is lost before E while the host is gone, after publishing its path to the leaf kickoff, cannot spend its channel or spare output: only its device held those payouts and its leaf transaction (DESIGN-2-BUILD RD2-13). Holding them encrypted costs nothing in trust or privacy. Publishing them would also end the revoked-state window for an absent member by spending the channel output at E (2.5), which is why it is proposed; whether that is worth the privacy cost is the owner's call.

## 3. Messages

### 3.1 Transport and sessions

A tower is reached over Lightning's encrypted, authenticated connection (BOLT 8) with BOLT 1 framing, as in `transport.md`. The member pins the tower's static key from its address, `pubkey@host:port` (or an onion address). Tower messages use a message type of their own, chosen and registered as type 52791 was (`PROTOCOL.md` 10; open point WT-1).

A **session** is a key the member's signer derives for one tower and one factory: the session key t at `m / 254315617' / net' / 9' / epoch' / t'` (every step hardened; `docs/notes/keys.md` 14, `docs/notes/signer-process.md` 5.9). It signs the session's requests, inside the signer only: the member's journal keeps the session number t and the public key, never the secret. It is not a key of any coin. After a restore the epoch is new, so the session keys are new and none can extend or delete the old blobs; backup blobs are read without a session (2.4).

### 3.2 The messages

| Message | From | Fields | Answer |
|---|---|---|---|
| `tower_terms_request` | member | — | `tower_terms` |
| `tower_terms` | tower | network (signet, testnet or regtest; a tower MUST refuse mainnet while Gazpacho does); `max_blob` (u32, bytes); `max_blobs_per_session` (u32); `max_retention` (u32, blocks); `max_sessions_per_connection` (u16); `price` (0 in 1.0.0) | — |
| `session_open` | member | session public key; `state_blob_size` (u32, 2.2); signature by the session key over TH("gazpacho/tower-session", tower key ‖ session key ‖ u32 state_blob_size) | `session_opened` or `tower_reject` |
| `store` | member | session key; `kind` (u8: 1 = state blob, 2 = backup blob); `locator` (16 bytes); `retain_until` (u32); `encrypted_blob`; signature by the session key over TH("gazpacho/tower-store", locator ‖ kind ‖ u32 retain_until ‖ SHA256(encrypted_blob)) | `stored` (5) or `tower_reject` |
| `extend` | member | session key; locator; new `retain_until`; session signature over TH("gazpacho/tower-extend", tower key ‖ session key ‖ locator ‖ u32 retain_until). The tower MUST refuse a value lower than the one it holds | `stored` or `tower_reject` |
| `delete` | member | session key; locator; session signature over TH("gazpacho/tower-delete", tower key ‖ session key ‖ locator) | `deleted` or `tower_reject` |
| `check` | member | session key; locator; a fresh 32-byte `challenge`; session signature over TH("gazpacho/tower-query", tower key ‖ session key ‖ challenge ‖ locator) | `checked` (6): `SHA256(challenge ‖ encrypted_blob)`, or "none", signed by the tower |
| `tower_status_request` | member | session key; a fresh 32-byte `challenge`; session signature over TH("gazpacho/tower-query", tower key ‖ session key ‖ challenge ‖ 16 zero bytes) | `tower_status` (6) |
| `backup_read` | anyone | locator | `backup_blob`: every backup blob held under that locator, from every session, or "none" (2.4) |
| `tower_reject` | tower | the request's locator if any; reason (u16, 3.3); optional text | — |

### 3.3 Reasons

1 `quota_full`; 2 `too_large`; 3 `retention_too_long`; 4 `unknown_session`; 5 `bad_signature`; 6 `rate_limited`; 7 `different_blob`; 8 `wrong_network`; 9 `shutting_down`; 10 `retention_lowered`; 11 `wrong_size` (a state blob whose ciphertext is not the session's `state_blob_size` plus the 16-byte tag); 12 `bad_request`; 13 `not_found` (12 and 13: section 11, draft 2.1). A refused state blob leaves that state unprotected at that tower: for that state the tower does not count (5, 7.2).

**Rationale.** The shape follows BOLT 13's draft (register, add/update appointment, accepted or rejected, delete, a signed receipt) [S], with Gazpacho's backup blobs and liveness added. Unlike the draft's `user_evidence` (`to_self_delay`), Gazpacho's tower cannot check the `send_by_delta` a blob relies on before a breach; the relative locks (2.2) carry the schedule instead, so no timing accountability is claimed (14). Message numbers and TLV encoding are 3.4; vectors are 16's (WT-1).

### 3.4 The wire format (the build plan's E1, WT-1)

Draft 2.2's addition (TB-S1). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

**Connection.** BOLT 8 to the tower's pinned static key, then BOLT 1 `init` both ways. `networks` MUST hold exactly one chain hash, the network the party runs (signet, testnet4 or regtest); a party whose peer names another chain, several, or none closes the connection, and a tower never accepts the main chain's hash (this is the network check; `wrong_network`, reason 8, answers a `session_open` that names another network in its `network` record). After `init` the member sends requests and the tower answers each in order. Either side closes after 30 seconds of silence; there is no keep-alive.

**The message type.** Every tower message is a Lightning message of type **47999** (0xbb7f): the first two bytes of `SHA256("gazpacho tower message")` are 0xbb7e, OR-ed with 0x8001 as `messages.md` 3 derived 52791, so it is odd and in the custom range, and a node that does not speak it ignores it. **Not yet checked** against the bLIP 2 registry (open, WT-1); it must be before release, as 52791 was (`PROTOCOL.md` 8).

**The envelope.** The payload of a type-47999 message:

| Offset | Field | Size | Rule |
|---|---|---|---|
| 0 | `protocol` | 4 | `67 7a 74 01` ("gzt" and 1). Anything else: closed |
| 4 | `kind` | `u16` | The table below |
| 6 | `records` | rest | A BOLT 1 TLV stream: types strictly increasing, BigSize type and length; an unknown even type refuses the message, an unknown odd type is ignored |

A message is at most 65,535 bytes with its type, so `records` is at most 65,527 bytes. An unknown even `kind` is answered `tower_reject` with reason 12 `bad_request`; an unknown odd `kind` is ignored.

**Kinds.**

| Kind | Message | From | Required records | Optional records |
|---|---|---|---|---|
| 2 | `part` | either | 2, 4, 6, 8, 10, 12 below (parts) | — |
| 16 | `tower_terms_request` | member | — | — |
| 18 | `tower_terms` | tower | 36 `network`, 38 `max_blob`, 40 `max_blobs_per_session`, 42 `max_retention`, 44 `max_sessions_per_connection`, 46 `price` | — |
| 20 | `session_open` | member | 2 `session`, 16 `state_blob_size`, 6 `signature`, 36 `network` | — |
| 22 | `session_opened` | tower | 2 `session` | — |
| 24 | `store` | member | 2 `session`, 4 `locator`, 6 `signature`, 8 `retain_until`, 10 `blob_kind`, 12 `blob` | — |
| 26 | `stored` | tower | 4 `locator`, 8 `retain_until`, 10 `blob_kind`, 18 `start_height`, 20 `blob_hash`, 22 `tower_sig` | — |
| 28 | `extend` | member | 2 `session`, 4 `locator`, 6 `signature`, 8 `retain_until` | — |
| 30 | `delete` | member | 2 `session`, 4 `locator`, 6 `signature` | — |
| 32 | `deleted` | tower | 4 `locator` | — |
| 34 | `check` | member | 2 `session`, 4 `locator`, 6 `signature`, 14 `challenge` | — |
| 36 | `checked` | tower | 4 `locator`, 14 `challenge`, 22 `tower_sig`, 24 `answer` | — |
| 38 | `tower_status_request` | member | 2 `session`, 6 `signature`, 14 `challenge` | — |
| 40 | `tower_status` | tower | 14 `challenge`, 22 `tower_sig`, 26 `tip_height`, 28 `tip_hash`, 30 `blob_count` | — |
| 42 | `backup_read` | anyone | 4 `locator` | — |
| 44 | `backup_blob` | tower | 4 `locator`, 50 `blobs` | — |
| 46 | `tower_reject` | tower | 32 `reason`, 48 `request_kind` | 4 `locator`, 35 `text` |

A `stored` answers `store` and `extend` alike; the member matches answers to requests by order. `backup_blob` with an empty `blobs` (count 0) is "none".

**Records.** One type space for every kind; each record has one size, or a range.

| Type | Name | Size | Meaning |
|---|---|---|---|
| 2 | `session` | 32 | The session's x-only public key (BIP 340) |
| 4 | `locator` | 16 | 2.1, 2.4, 2.4.1 |
| 6 | `signature` | 64 | The session's BIP 340 signature over the request's digest (3.2) |
| 8 | `retain_until` | `u32` | 2.5 |
| 10 | `blob_kind` | `u8` | 1 state blob, 2 backup blob |
| 12 | `blob` | 1 to 1,048,000 | `encrypted_blob`; at most the tower's `max_blob` |
| 14 | `challenge` | 32 | 6 |
| 16 | `state_blob_size` | `u32` | 2.2 |
| 18 | `start_height` | `u32` | 5 |
| 20 | `blob_hash` | 32 | `SHA256(encrypted_blob)` |
| 22 | `tower_sig` | 64 | The tower's BIP 340 signature (5, 6) |
| 24 | `answer` | 32 | 6; 32 zero bytes for "none" |
| 26 | `tip_height` | `u32` | 6 |
| 28 | `tip_hash` | 32 | 6 |
| 30 | `blob_count` | `u32` | 6 |
| 32 | `reason` | `u16` | 3.3 |
| 35 | `text` | 0 to 256 | UTF-8, for a person; never parsed |
| 36 | `network` | `u8` | 1 signet, 2 testnet4, 3 regtest. 0 (the main chain) is never valid |
| 38 | `max_blob` | `u32` | 3.2 |
| 40 | `max_blobs_per_session` | `u32` | 3.2 |
| 42 | `max_retention` | `u32` | 3.2 |
| 44 | `max_sessions_per_connection` | `u16` | 3.2 |
| 46 | `price` | `u64` | 0 in 1.0.0 |
| 48 | `request_kind` | `u16` | The kind refused |
| 50 | `blobs` | 2 to 1,048,000 | `u16` count (at most 16), then per blob `u32` length and the bytes; every blob held under the locator up to that count and to 1,048,000 bytes in all, as 2.4 |

**Parts** (messages above 65,535 bytes: a `store` of a large state blob, a `backup_blob`). As `messages.md` 5, with the tower's own bounds: kind 2 carries `transfer_id` (type 2, 32 bytes) = `TH("gazpacho/part", u16 inner_kind ‖ records)`, `inner_kind` (4, `u16`, never 2), `total_len` (6, `u32`), `index` (8, `u16`), `count` (10, `u16`) = ⌈`total_len` / 65,000⌉ and at least 2, and `data` (12, 1 to 65,000 bytes; every part but the last full). The joined message is at most **1,048,576 bytes** both ways (`count` ≤ 17), one transfer in progress per direction per connection, parts of one transfer sent back to back, no other message between them; a part out of order, of another transfer while one is open, with a wrong length, or whose joined bytes do not match `transfer_id` closes the connection. A message that fits whole is never split.

**Limits at the tower** (11). Per connection: at most `max_sessions_per_connection` `session_open`s and 600 requests; the request past the 600th is answered `tower_reject` `rate_limited` and the tower then closes the connection at once, so no peer holds a slot for ever with small requests inside each idle time (D-muttower-5; a member reconnects, its session is unchanged); per network address: at most 60 requests in any 60 seconds, above which every request is answered `tower_reject` `rate_limited` and nothing is stored (a store already acknowledged is never touched); at most 4 connections at once per address and 64 in all, counted on the raw connection before its handshake (which has 10 seconds); an IPv6 address counts by its /64 for these limits; a whole message must arrive within 30 seconds of its first byte, and pings and messages of other types count as requests and never extend a wait (review rev2nd196 F1, F5).

**Rationale.** A type of its own keeps the tower apart from the factory protocol, whose envelope forbids parts from members (`messages.md` 5) where a member's state blob can exceed 65,535 bytes (`max_blob` 131,072, 11). The same TLV and parts rules as the factory messages let one reader serve both. Fixed record sizes make every check a length comparison, and one type space lets a test enumerate the table. The `init` chain hash is the network check BOLT 1 already has; the `network` record repeats it in `session_open`, so a member configured for another network is refused with a reason it can show rather than a closed connection.

## 4. Triggers and what the tower publishes

### 4.1 Watching

A tower MUST follow the chain through a full node it runs or controls, and SHOULD also follow that node's mempool. For every transaction in every new block, and every transaction entering the mempool it follows, it MUST compute the locator from the txid and look it up among its state blobs. A state blob stored after its trigger was seen (in a block of the window the tower would read again at a restart, or in the mempool) MUST be matched at once against what was seen, as a restart would match it: an acknowledgement always means the tower will answer (review rev2nd196 F3). A tower SHOULD run more than one node, in more than one place, so that its uptime is not correlated with any host's (topic 1242 post 2 [S]).

### 4.2 A match

On a match the tower decrypts every state blob held under that locator with `SHA256(T)`. A blob whose authentication fails is not for this transaction: the tower ignores it. For each blob that decrypts, the tower MUST check, before it publishes anything from a record:

- the `header` is present, first, and of a version it implements;
- every rung of a ladder spends exactly the outpoint `spent_txid:spent_vout`, and for targets 0 and 1 `spent_txid` is T and that output exists in T;
- every rung is a complete transaction its node accepts as standard apart from its inputs being unconfirmed or not yet existing;
- the rungs' fees rise as 2.2 requires;
- a target-2 ladder comes right after a target-1 ladder of the same blob that is well formed, 2.2's canonical order, which every member's build already follows (D-muttower-4). The ladder before it is the payment ladder whose output the HTLC transaction spends: when that output is spent B deep other than by a transaction a target-2 ladder of the blob names, the second stage can no longer appear and stops with the same reason.

A record that fails is not published; the tower logs it as `bad_record` against the session. The order of this work, and the bound on it, are section 11's (the build plan's E8).

**Trigger in the mempool.** The tower MUST arm the blob at once: decrypt, check, and start watching every `spent_txid` it names. It MAY submit the first rung of each target-0 and target-1 ladder as soon as its node accepts it (for example as a package with T: TRUC allows a version-3 rung as T's one child, and if another child holds that slot the rung may evict it by sibling eviction, Bitcoin Core 28, by paying more, which also bumps T and does the member no harm; the version of penalties is `channel.md`'s). Rung 0 has no relative lock, so it is the only rung that can go out this early. It MUST broadcast them no later than the first block that confirms T.

**Trigger in a block.** Let c be T's confirmation height. The tower MUST broadcast the first rung of every target-0 and target-1 ladder at once.

**A second stage.** When a transaction with a txid named by a target-2 ladder appears in the mempool or a block, the tower treats it as the trigger for that ladder, as above, with s, its confirmation height, in place of c.

### 4.3 The ladder

For each ladder in flight, the tower MUST rebroadcast the current rung every block, within section 11's cap on the work of one block ("The work per block": the nearest send-by dates first, one ladder per session in each round), and move up to rung k as soon as its relative lock allows (the tip at least `lock_k` blocks past the spent transaction's confirmation, c or s); the top rung unlocks `rush` blocks before the ladder's send-by date (`c + send_by_delta`, or `s + send_by_delta`). It stops when the ladder's outpoint is spent: by one of its rungs buried B deep (done); by the member's own live rung or a child-bumped rung (`exit.md` P1), logged `spent_by_member`; by the host's HTLC transaction for target 1, whose target-2 ladder then runs, logged `second_stage`; otherwise logged `spent_by_other` (review of #145, A-N2). The top rung is the most it can do (10). **Target 1 is best effort:** a payment output is open to the host's HTLC transaction at once, which the time-locked ladder may well lose; the target-2 ladder is the guarantee (`exit.md` 5.4, P5; review of #145, B-L3).

**Reorgs** (the build plan's E5, WTB-20). c and s are read from the active chain at every block, never kept from a first confirmation: when a reorganisation moves or removes the block holding T or an HTLC transaction, every later lock counts from the new height, and a trigger reorganised out of the chain is again a mempool trigger (or not seen). An armed blob stays armed until each of its ladders' outpoints is spent B deep, by any spender, or until the pin's bound below. A rung already sent is sent again after a reorganisation, like every block.

**The pin's bound** (D-muttower-4 [CRITICAL]; reviews rev381a and rev381b H1, and their re-check 1, H2 and M-a). Held for ever, a blob whose ladder can never stop (its trigger replaced and never seen again; a second stage whose HTLC transaction never appears; an outpoint nobody spends; a trigger kept in a mempool) lets any session fill the tower's storage, since a blob is armed on store and nothing caps the blobs under one locator (11). So a tower MUST release an armed blob once the tip is past its `retain_until` and either every running ladder of it is past its own bound or the blob is past its own, and MUST NOT release it earlier. Let sbd' = min(`send_by_delta`, 52,560). "Unconfirmed" means in the tower node's mempool or seen nowhere, counted from the first block the transaction was found so since it was last confirmed.
- **A ladder's bound.** Its trigger is T for targets 0 and 1; for target 2 it is its HTLC transaction once that has been seen, and T until then. The ladder is past its bound when its trigger is confirmed at h and the tip is above h + sbd' + 2,016, or when its trigger has been unconfirmed since a block t and the tip is above t + 2,016.
- **The blob's bound,** from its T alone, so that no other transaction renews it: T confirmed at c, the tip above c + 2 · (sbd' + 2,016); T unconfirmed since t, the tip above t + 2,016.

A released blob's ladders stop, logged `lapsed`; nothing more of it is sent, and it expires as any blob. A blob pinned in the store that no ladder holds after a restart (its trigger older than the window read again and not seen since) is released once the tip is past its `retain_until` and more than 2,016 blocks past the tip the tower started at.

**How the numbers come from the spec's own terms.** An honest ladder needs its spent transaction's confirmation (c, or s for a second stage) plus `send_by_delta` (the send-by date, 2.2) plus the member's slack W − `send_by_delta` = B + A + M (`exit.md` 4.4), plus B for the competing claim to be buried; 2B + A + M is 26 blocks on signet and about 170 with the mainnet proposals (M_spike 144), so 2,016 (W's own mainnet floor proposal, two weeks) covers it more than tenfold. The latest an honest HTLC transaction confirms is while the payment output is still unspent: the payment ladder's top rung unlocks at c + `send_by_delta` − `rush` and is mined within A + M, so s ≤ c + W − B, and the tower promises more, any s up to T's own bound c + sbd' + 2,016. That second stage then needs s + sbd' + 2,016. So c + 2 · (sbd' + 2,016) is the latest block at which any honest ladder of the blob, with any number of pairs confirmed in any order, can still need its broadcast, by the same margin of at least 2,016 − (2B + A + M) blocks on each of the two stages. `retain_until` and 2.5's extension rule only decide when the bound starts (past `retain_until`, which a running member keeps ahead); the factory end date E bounds nothing here (a revoked state stays publishable after E, 2.5), and the bound counts from c, which for a covered blob is at most `retain_until` + 2,016; LH-1's late leaf (TOWER-FEE.md of PR #348, proposed) is the member's own spend, not a stored ladder; the late blobs of the late-host spec (PR #374, proposed, `store` kind 3) are stored ladders whose rungs open at absolute heights near E, which this bound does not cover for a T confirmed long before E (D-muttower-11; nothing of #374 is armed today). 2,016 blocks unconfirmed is the tower's own restart window (`rescan_depth`, a trigger older than it is not armed again after a restart anyway), and about Bitcoin Core's mempool expiry of 336 hours, beyond any reorganisation B contemplates; a transaction kept in a mempool longer, by rebroadcast or a backlog, is treated like one held back, which a host could equally do (a host that broadcasts T only after `retain_until` is unanswered, 2.5). The cap of 52,560 (2.5's floor on `max_retention`) only stops a header naming an absurd `send_by_delta` from holding a blob for decades; the spec states no largest W, so the cap is not lower (D-muttower-4).

**What it costs an honest member:** nothing while it keeps 2.5's rule, since a member that runs by its `watch_by` extends `retain_until` before it passes, and the bound applies only past it. A member that stays off past `watch_by` keeps, past `retain_until`, every breach whose trigger is confirmed for the whole schedule and more, a trigger unconfirmed for less than 2,016 blocks, and the second stage of every HTLC transaction that confirms within T's bound, however many there are. It loses the tower's rung only where 2.5 already says nothing guarantees an answer: a revoked state unconfirmed (dropped from, or stuck in, the tower node's mempool) for more than 2,016 blocks and confirmed later; an HTLC transaction unconfirmed for more than 2,016 blocks, or confirmed after T's bound (the payment output left unspent by the top rung and the host's HTLC transaction that long); or an outpoint left unspent by the top rung for more than 2,016 blocks past its send-by date. A low-fee breach evicted from, or stuck in, the tower's node counts as unconfirmed.

**Requirements.** A tower MUST NOT broadcast any rung before its trigger is seen. It MUST NOT disclose the decrypted contents of a blob to anyone other than by broadcasting them as section 4 says. It SHOULD keep, until `retain_until`, a record of what it published and when, as evidence for the member (5).

**Rationale.** Arming on the mempool costs nothing and gains the time between the revoked state being seen and confirmed. Publishing at once on confirmation leaves the whole delay for the ladder to climb (`exit.md` 5.4). The relative locks make the schedule a consensus rule rather than a promise, so a careless or hostile holder of the ladder cannot burn the swept value in fees. Under TRUC a commitment admits one unconfirmed child, so an early penalty may not be accepted; the MAY leaves it to the node, and the MUST at confirmation is what the safety argument relies on. The same tower and the member's own watcher may broadcast the same rung; identical transactions do not conflict.

## 5. Acknowledgements

A tower acknowledges a store only after the blob is written to durable storage.

```
stored = { locator, retain_until, start_height (u32): the tip when stored,
           tower_sig: BIP 340 signature by the tower's static key over
           TH("gazpacho/tower-ack", session key || locator || u8 kind || u32 retain_until || u32 start_height || SHA256(encrypted_blob)) }
```

**Requirements on the tower.** It MUST NOT acknowledge a blob it has not durably stored, and MUST keep every acknowledged blob until `retain_until` (2.5).

**Requirements on the member.**
- It MUST verify `tower_sig` and keep the acknowledgement in its journal with the blob's hash.
- For `exit.md` CH-20: a state counts as written to a tower when that tower has acknowledged **both** the state blob of that revoked state and a backup blob holding its entry; a refusal of either means it does not. Above the cap a factory counts at a tower only as 2.4.1 says: its factory blob and every lower-`j` factory blob or tombstone acknowledged there and live (the build plan's E3). A folder counts for a state when its write of the state's penalty-file entry (every ladder) and record entry is synced (`exit.md` CH-19). Above `UNPROTECTED_MAX` an update counts as done (`exit.md` CH-12, CH-20 (b)) only once at least one counting copy (7.2) has acknowledged it.
- It MUST resend every blob a tower has not acknowledged (`exit.md` CH-19), with backoff, until acknowledged or the tower is dropped.

**Rationale.** A signed acknowledgement over the exact bytes is BOLT 13's receipt [S]: with it, a member can prove to anyone that a tower took a blob and then failed to act. That is all the accountability a key-less, unpaid tower can offer; reputation does the rest.

## 6. Liveness

```
tower_status = { tip_height (u32), tip_hash (32 bytes), blob_count (u32): state and backup blobs held for this session whose retain_until is not past,
                 tower_sig over TH("gazpacho/tower-status", session key || challenge || u32 tip_height || tip_hash || u32 blob_count) }
checked      = { answer: SHA256(challenge || encrypted_blob), or 32 zero bytes for "none",
                 tower_sig over TH("gazpacho/tower-check", session key || challenge || locator || answer) }
```

A tower is **live** for a member when, at the member's last status check, the signature verified over the member's fresh challenge, `tip_hash` is on the member's own chain view at `tip_height`, `tip_height` is at most 2 blocks behind the member's tip, and `blob_count` is at least the number of blobs the member holds acknowledgements for in that session whose `retain_until` is not past (review of #145, A-L9).

**Requirements on the member.**
- **While it runs,** it MUST check every tower's status at least once per quarter of the watch interval (`exit.md` 4.4: W − B − A − M), and at least once a day, while any channel has something to answer; at start it checks at once (review of #145, A-L9).
- At each status check it MUST also `check` one acknowledged locator chosen at random, with a fresh challenge, and compare the answer with `SHA256(challenge ‖ encrypted_blob)` computed from its own copy of the blob: the journaled ciphertext of a backup blob (2.4), or the state blob rebuilt canonically from the penalty file (2.2). A tower that kept only hashes or an index cannot answer a fresh challenge. A missing or different answer is a lost-data failure: the tower is not live, and every blob of the session is resent (review of #145, A-M2).
- It MUST show each tower's state (live, behind, not answering, lost data) with the time it was last live, in the strip and the tower setting (`local-api.md` 11.4 and 20.2.1).
- It MUST raise `no_live_tower` (`at_risk` while a channel's balance is above `UNPROTECTED_MAX`, `important` otherwise) when no counting copy (7.2) is live, and MUST then hold the next update of such a channel as `exit.md` CH-20 (b) says.
- It MUST NOT treat a live tower as a reason to skip its own watching: the member's watcher (`exit.md` 6.6) runs whenever the device does.

**Rationale.** A tower that silently stopped is the main failure of a key-less design. A signed, challenge-bound tip proves the tower is following the chain now; the blob count catches dropped blobs, and a challenge over the blob's bytes proves the tower still holds them, which a stored hash cannot fake. The strip tells the person whether "Gazpacho or your tower runs at least every <watch interval>" (`exit.md` 10.2) is actually true.

## 7. Several towers, and which count

### 7.1 Several towers per member

A member MAY use several towers and SHOULD use at least two, of different operators. It sends every state blob and every backup blob to each, with a session per tower and factory (3.1). Each tower acts alone; nothing is coordinated between towers.

### 7.2 Which copies count for `exit.md` CH-20

A **counting copy** is a tower, or a folder the person chose (`exit.md` CH-19), that the host does not control. A tower does not count when its static key is the host's node key or any key the host has announced, or when the person marked it as run by the host. The member cannot detect a host that runs a tower under another identity; the default public tower (8) is run by the Gazpacho project, not by a host. Such a tower still acts (its blobs are valid answers), but it tells the host which members are covered (9), which is a further reason to use two operators. One counting copy's acknowledgement suffices for CH-20 (b); the rest add availability.

### 7.3 The host's own penalties

The protocol is symmetric. A host MAY use any tower for its penalties against members' revoked commitments (`exit.md` H14, O-2), and SHOULD use one whose uptime is uncorrelated with its node (topic 1242 post 2 [S]).

**Rationale.** Several towers turn "a tower failed to act" into "every tower failed". One acknowledgement is enough for the cap rule because each tower already holds the complete answer; waiting for all would let the slowest tower stall payments.

## 8. Public and self-hosted towers

The tower software is the same in every deployment.

- **The Gazpacho public tower.** The project runs one, offered at joining and preselected as the member's first independent copy (`exit.md` CH-20). It is free in 1.0.0, within its quotas (11).
- **Public towers run by others.** Anyone MAY run a tower open to the public. A member adds one by address (3.1). Discovery of towers is not specified (WT-4).
- **Self-hosted towers.** A person MAY run a tower for themselves on an always-on machine, private or public. It counts as an independent copy (7.2).
- **Not a tower: the person's own keyed node.** A person MAY run their own always-on Gazpacho node holding their keys. That is the wallet itself, not a tower, and none of this document's limits apply to it. A third party never holds a member's keys.

A member's wallet MUST work, with the cap of `exit.md` CH-20 (a), when no tower is reachable, and MUST let the person remove the default tower.

**Rationale.** The owner asked for a product tower and for people to host their own, public ones included. Making the default a tower rather than a folder is what lets a phone that is off for weeks still be answered for (`exit.md` 4.4's watch interval).

## 9. Privacy: what a tower learns

**Before any breach, a tower learns:** that a session exists, from which network address unless the member uses Tor; when each revocation happened (each store); how many blobs each session holds; the size of each blob (every state blob of a session has the same size, so nothing about how many payments a state had; backup blobs fall in power-of-two buckets); and `retain_until`, which hints at the factory's end height. It does not learn the channel, the amounts, the host, or any txid. Backup blobs reveal nothing but their count and bucket. **The timing of stores still shows each session's payment activity**, one store per update (review of #145, B-L5).

**After a breach, the tower learns** everything about that state: the revoked commitment, the channel output, the amounts, the payment outputs, and the member's `payout_script`. It can then link the session's other blobs to that channel.

**After a restore,** the sequence of `backup_read` calls links that wallet's backup blobs together, and to the reader's network address.

**A tower run by, or colluding with, the host learns much more.** The host knows the txid of every commitment of its own, so before any breach such a tower can map each locator to a member's channel, time each update, and decrypt every state blob (the key is `SHA256(T)`). It learns exactly which members are covered, which defeats the deterrence of `exit.md` 6.7 and CH-OP-5 for that tower's users. This is inherent to BOLT 13's keying; the defence is a second tower of another operator (7). Its blobs remain valid answers, so it still protects (review of #145, B-L6).

**What a folder's holder learns** (SL2-B7 fix round 1, rev327a M2, rev327b M2). A counting folder is off the device (7.2), so in practice it is a cloud provider's (iCloud, Google Drive, Dropbox) or another party's, and that operator sees, without any key: (a) **one new file per revoked host state, with its upload time**, so the count and timing of the channel's updates, roughly how many payments and when; (b) nothing of how many payments were in flight, since every item has one size (2.4.2; under the power-of-two option it would see 0, 1, 2 to 4 or 5 to 8 in flight per state, and, near the bucket edges, a hint of amounts through shortened ladders); (c) one file per factory, the factory blob, whose power-of-two bucket hints at the tree's size; (d) that all of these belong to one wallet, from the folder they share. It does not learn the amounts, the channel, the host, any txid or any secret: everything is under keys derived from `backup_root`, and nothing of the folder's id is in the folder. Item (a) is the tower's own timing leak above, now with an operator the person may not think of as an observer. **Mitigation, cheap and optional:** at or below `UNPROTECTED_MAX` nothing waits on a folder write (`exit.md` CH-20), so a member MAY batch them (for example once an hour, or when the app goes to the background), which hides each payment's timing to the batch's interval but not the count; above the cap each update waits for its write, so timing shows. The file names are locators, which reveal nothing, and the member SHOULD NOT set file times of its own.

**An honest tower tells the host nothing.** The host may see timing: above `UNPROTECTED_MAX` the member waits for an acknowledgement before an update counts (5), which adds the tower's round trip to each payment. `exit.md` CH-OP-5's aim that "the host cannot tell whether one is used" therefore holds only at or below the cap (14, OPTIONS).

**Requirements.**
- A member MUST use a separate session per tower and factory, and SHOULD reach towers over Tor where it can.
- A member SHOULD let blobs expire rather than delete them (2.5), and MUST NOT delete a factory's blobs in one batch.
- When the person chooses a folder (`exit.md` CH-20), the wallet MUST say, before the first write: "Whoever stores this folder (your cloud provider, for example) cannot read it, but can see when you make payments and roughly how many."
- A tower MUST NOT publish, sell or share what it stores or learns, and SHOULD keep connection logs no longer than it needs for rate limiting.

**Rationale.** These are BOLT 13's privacy properties [S]: "the Watchtower does not learn any information about the client's channel unless there is a channel breach", and bulk deletion "could result in a privacy leak". Padding and per-factory sessions narrow the rest.

## 10. Fees: who pays, and how

**The host pays** (tentative owner decision 2026-12-07). This document coordinates with that decision; it does not design the fee mechanism, which is specified separately with `exit.md` 5.9 (the host-paid tree fee rate) and the host's obligations of `exit.md` H6 and H7.

What a tower publishes pays for itself out of the host's value:
- a **penalty** takes its fee from the value it sweeps (`exit.md` CH-17), which is what the cheating host would otherwise have kept;
- an **old-state response** (the receiving-room phase of 1.0) takes its fee from the value it spends, the host's L-stock (2.3).

So a tower never pays a fee, holds no coins, and never adds a child: penalties carry no anchor (`exit.md` P2). Above its top rung it can do nothing more; an unlocked member can (`exit.md` P1: a live re-signed rung, or a child spending the penalty's own output). A tower does not publish tree, payout, commitment or HTLC transactions in 1.0.0; their fees are the host's under the separate mechanism, and the member's anchors and wallet children are `exit.md` section 5's.

**Rationale.** The designer puts fees on the host ("forcing the LSP to provide onchain services on behalf of clients", topic 1242 post 1 [S]; "the LSP *must* initiate the unilateral exit itself, and pay", topic 1143 post 26 [S]). A key-less tower can only honour that if every fee is inside the transaction it holds.

## 11. Denial of service and quotas

A tower is a public service that stores data for strangers and runs a trial decryption per locator match.

**Requirements on the tower.**
- It MUST state its limits in `tower_terms` (3.2) and MUST refuse a request beyond them with the reason, never by silently dropping a blob it acknowledged.
- It MUST refuse a blob larger than `max_blob` and a session beyond `max_blobs_per_session`.
- It MUST NOT cap the blobs held under one locator across sessions. The host knows the txid of every commitment of its own before it is revoked, so such a cap would let it fill a locator with its own sessions and lock a member's blob out. The cost of trial decryption at a match is bounded by the per-session quotas and the rate limit on sessions instead.
- It MUST rate-limit `session_open`, `store`, `check`, `tower_status_request` and `backup_read` per connection and per network address, and MUST refuse a `check` or `tower_status_request` whose session signature does not verify, so a stranger who learns a session key cannot probe it (review of #145, A-N3, B-N4).
- It SHOULD admit stores in order of arrival and MAY refuse new sessions when near its storage limit; it MUST keep serving existing sessions.

**Limits and admission for 1.0.0** (the build plan's E6, WTB-10, WTB-25).
- **The public tower's terms on signet:** `max_blob` 131,072 bytes (at least 68,608, `channel.md` 11.2), `max_blobs_per_session` 20,000, `max_retention` 52,560 blocks. A self-hosted tower MAY state others within 2.5's floor.
- **A total storage budget, with a reserve.** The tower counts the bytes of every blob it holds. It MUST refuse `session_open` (`quota_full`) when the free part of its budget is below a reserve kept for existing sessions' growth, and MUST keep accepting existing sessions' stores until the whole budget is used.
- **Live sessions per network address and per prefix** (/24 for IPv4, /48 for IPv6) are capped; `session_open` beyond either cap is refused `quota_full`.
- **Empty sessions expire:** a session that has never held a blob 144 blocks after it was opened is forgotten. A session whose blobs have all expired is kept, so a member's `check` is answered "none" rather than `unknown_session`.
- A store whose `retain_until` is not above the tip is refused `retention_lowered`. A request the tower cannot use (an unknown `kind`, a malformed field) is refused with reason 12 `bad_request`; an `extend`, `delete` or `check` of a locator the session does not hold is answered `checked` "none" for `check` and refused with reason 13 `not_found` otherwise (this PR's addition, not the plan's).

**The work after a match** (the build plan's E8, WTB-24). 4.2 bounds trial decryption; this bounds what follows it.
- A state blob holds at most 1 + 2·24 = 49 ladders, at most 24 of them target 2 (the 1.0.0 maximum of `channel.md` 7.5); a blob with more is a `bad_record` as a whole and publishes nothing.
- Every ladder's state is kept per (session, blob, record), never per outpoint: no record of one session stops, replaces or delays another's.
- On a match the tower first runs the cheap structural checks (4.2's first, second and fourth items) on every blob, then sends rung 0 of every target-0 and target-1 record, **interleaved across sessions in a random order**, and only then anything else.
- The node's acceptance of a rung when it is due is 4.2's "accepts as standard" check: no up-front `testmempoolaccept` of every rung.
- A target-2 ladder's fee check runs when its HTLC transaction appears, against that transaction's output value.
- A target-2 ladder that does not come right after a well-formed target-1 ladder of its blob is a `bad_record` when the blob is armed (4.2), and an armed blob's hold past `retain_until` is bounded by the blob's own bound from T (4.3, "The pin's bound"): held through at most `retain_until` + 2,016 + 2 · (52,560 + 2,016) = `retain_until` + 111,168 blocks (gone the block after), whatever its ladders and their transactions do, plus about 2,016 blocks for each reorganisation that takes T's block out (a miner's lever). Blobs that lapse at one block are released in one pass over the ladders, so a mass release costs about one block's pass, not one pass per blob.

**The work per block** (reviews rev381a M4, P-a and P-b, rev381b M-1 and M-4; D-muttower-8). A stranger's blobs cost nothing to store, so no step of a block may cost more than linear in what is due at it, or a stranger with a fraction of the budget makes one block's work outlast a block, and a tower that falls behind the chain answers every member's breach late.
- **Per block, the tower reads each running ladder's heights and bounds** (a few lookups each, so the bounds of 4.3 hold whatever the cap below leaves waiting), **looks at the stored blobs whose `retain_until` comes due** (an index by date, not a scan of every blob), and asks of each blob held past `retain_until` whether a ladder still holds it in constant time. Arming finds a blob already armed, and a store, `extend` or `delete` finds a session's blob, in constant time; a blob leaves its locator's list in constant time.
- **The program's chain lookups** (a transaction's height, an outpoint's spender), asked once or more per running ladder per tick, are constant time through an index, never a scan of what it has seen (rev381e H-2).
- **At most 4,096 ladders a block** (`GZ_TW_TICK_CAP`) are given their checks and a broadcast (each a call to the node), counted over every pass at that block: a pass between blocks (a watched mempool transaction changed) gets only what the block's passes left (rev381e M-1). When more are in flight, the tower gives the places **in rounds by network prefix** (the /24 or /48 the admission quotas count): one ladder per prefix in each round, and in a round the prefixes served least recently first. A prefix's places go to its sessions the same way: one per session in each round, the session served least recently first. Only within one session does the send-by date order the ladders (c or s + `send_by_delta`, 4.3, past dates the nearest; a ladder whose trigger is in the mempool after every confirmed one, 4.2's MAY; ties in a random order): a stranger picks its dates and its triggers for free, so neither ranks its ladders over another session's (rev381e, rev381f H-1). A prefix or session first seen comes after every one seen before it. The rest wait for a later block; their bounds are counted every block. The order of what it sends within a block is as above.
- **The bound.** With C = 4,096, P the prefixes with a ladder in flight and S the sessions with a ladder in flight in a member's prefix: while P <= C, every prefix gets at least floor(C / P) places at every block, and a member's session gets a place at least once in every ceil(S / floor(C / P)) blocks; when P > C, its prefix gets one at least once in every ceil(P / C) blocks, and its session at least once in every S · ceil(P / C). A member alone in its prefix (S = 1) is served at every block while P <= 4,096, with up to floor(4,096 / P) of its own ladders.
- **What it costs an honest member:** nothing while at most 4,096 prefixes have ladders in flight and the member's prefix holds no stranger's session; the stranger of re-check 3 (16 prefixes, any number of sessions and overdue ladders) delays it by no block. To delay a member alone in its prefix by d blocks, a stranger needs more than d · 4,096 prefixes with ladders in flight; to delay it past a 121-block `send_by_delta`, about 500,000. A stranger inside the member's own /24 or /48 (a shared carrier NAT, a shared host) shares its places: at most 256 sessions a prefix (the default terms) and P <= 16 still serve it at every block; with P up to 4,096, at worst once in 256 blocks (D-muttower-13).
- **Measured** (`test_tower_sched perf`, ctest `tower_sched_perf` and `tower_sched_perf_1m`): with 100,000 strangers' blobs, a block's work takes about 19 ms and the block at which half of them lapse about 35 ms (41.7 s and 64 s before); with 1,000,000, about 180 ms and 350 ms (fix round 3; with round 4's rounds by prefix, two sorts of the ladders in flight when they are more than the cap, about 75 ms and 85 ms at 100,000 on a loaded build server, the 1,000,000 case not measured again); the honest member's rung due at the next block goes out at every block. Overdue strangers' ladders (`send_by_delta` 1) over 16 prefixes, 4,352, 20,000 and 100,000 of them (`test_tower_sched hostile`, ctest `hostile_tower_overdue`): the member's due rung goes out at each of 130 blocks.

**Requirements on the member.**
- It MUST keep each state blob within the smallest `max_blob` of its counting towers. Since a blob grows with the number of payment outputs, the member MUST NOT accept more pending payments on a channel than the blob limit allows (open point WT-3, with `channel.md`'s `max_accepted_htlcs`).
- On `quota_full`, `rate_limited` or `shutting_down` it MUST tell the person and offer another tower; such a tower does not count until it acknowledges.

**Rationale.** BOLT 13's draft uses paid slots to price storage and to make "locator reuse" attacks costly [S]. 1.0.0's public tower is free, so the same protection comes from quotas and rate limits; a paid tier can come later (14, OPTIONS). A stranger can only make a tower refuse new work, never lose a member's accepted blob, which is the property the member depends on.

## 12. What a tower cannot do

A tower holds no keys, so it cannot:
- **renew or migrate a member.** Moving to a new factory (rotation, laddering), a friendly or cooperative close, or a channel update needs the member's signatures, fresh keys and nonces (`safety-rule.md` C7, C12). A member that misses a factory's end still gets its payouts at E (`exit.md` 6.4), not a place in the next factory;
- **claim an incoming payment** whose secret was released, or sign anything that needs the member's key;
- **sweep the member's outputs** after a penalty or payout, or **bump by a child**;
- **publish or complete the member's own commitment** (`exit.md` W2) or leave a factory for the member;
- **publish the payouts at E,** unless the member gave it payout blobs (2.6, proposed, off by default). It holds them otherwise only as the member's encrypted payout backup (2.6), which it cannot read; the member's watcher publishes them (`exit.md` 6.4, 6.6; 14, OPTIONS) (S4, 2026-12-08);
- **answer a revoked state whose blob it never acknowledged**, or a breach of a state revoked after its last acknowledgement;
- **change where anything pays.**

**Rationale.** These follow from holding only pre-signed transactions. A member who wants any of them done while away needs its own keyed always-on node (8).

## 13. When it ships

The tower, and the member's tower client for state blobs and backup blobs, ship before Slice 2 (`docs/SLICES.md`: the first slice in which a member holds a channel balance) (tentative owner decision 2026-12-07). Until a channel exists, a member has nothing to upload. From Slice 2 on, CH-20 option C applies from the first payment: no balance above `UNPROTECTED_MAX` without a counting copy's acknowledgement.

## 14. Design decisions

Each is recorded for the coordinator. All rest on tentative owner decisions of 2026-12-07.

- [OPTIONS] Blob format — BOLT 13's draft and LND define towers; LND covers `to_local` only — options: LND's format, BOLT 13's draft unchanged, BOLT 13's locator and encryption with Gazpacho's own plaintext — chosen: the last, because option C needs every output's ladder and second stages in one blob — revisit if BOLT 13 is merged with a plaintext format that carries per-output ladders.
- [UNCLEAR] Txid byte order in the locator and key — BOLT 13's draft says "commitment transaction id" without a byte order — options: internal order, display order — chosen: internal (as in an outpoint), the bytes the hash produces — revisit when the draft settles it, a second implementation differs, or before vectors are frozen: check against the draft authors' reference implementation, The Eye of Satoshi (review of #145, B-N5).
- [UNCLEAR] The old-leaf-state response — the designer gives a burn (1143/16) and a poisoning transaction (1242/1); the owner's brief says "L-stock redistribution" — options: burn, redistribute, poison only channel outputs — chosen: none in 1.0.0 (no old leaf states exist); kind 3 reserved; decided with `exit.md` open point 36 — revisit in the receiving-room phase of 1.0.
- [CRITICAL] Backup blobs read without a session — none from the designer — options: authenticate reads with a seed key of some epoch (touches C12), or read by an unguessable locator — chosen: the locator, with `backup_root` outside the restore epochs and never a signing key — revisit if `safety-rule.md` C12's review objects to an epoch-independent secret.
- [CRITICAL] Backup key reuse — a wallet-wide counter would give two towers, or a stale restore, the same key and zero nonce over different plaintexts (XOR and forgery) — options: random nonces (XChaCha20), per-tower and per-channel derivation — chosen: the tower key and the channel's (epoch, index) in the derivation, one expiry per channel, and no writes to pre-restore channels — revisit if channels can continue across a restore.
- [CRITICAL] Restore completeness against a withholding tower (review of #145, A-H1) — nothing in the designer; `exit.md` 6.7 item 3 named a guard count that did not exist — options: trust the copies' own highest number, merge copies, count revocations in the restore guard — chosen: the guard (`safety-rule.md` R6, format 3) lists every open channel with its `revoked_high`, written with every revocation; a restore merges every tower and folder and counts a record complete only against the device guard's count, failing closed (`at_risk`) without it — revisit if the guard file's own durability proves weaker than the journal's.
- [CRITICAL] Ladder skipping (review of #145, A-M1) — `exit.md` CH-17 trusted the sender's schedule — options: BIP 68 relative locks per rung, absolute lock times per rung (impossible: the trigger height is unknown at signing), a tower promise with evidence only — chosen: relative locks `⌊k · L / (R − 1)⌋`, top rung at `send_by_delta − ⌈A/2⌉`, enforced by consensus against any holder — revisit if early fee spikes show the ladder unlocks too slowly; then a denser ladder, not a looser lock.
- [DEVIATION] HTLC transactions' shape (review of #145, B-M2) — BOLT 3: SIGHASH_SINGLE|ANYONECANPAY, zero fee, no anchor (or legacy SIGHASH_ALL paying its own fee); the designer: standard BOLT channels in the factory — options: BOLT's shape (second stages need an unlock, towers cover `to_local` only), SIGHASH_ALL with fixed txids and an anchor (option C), single-stage (upstream) — chosen: option C, exactly one per output (`exit.md` CH-24), for pre-signed second-stage penalties and a key-less tower — revisit if a tower protocol covers SINGLE|ACP second stages or stock-Lightning interoperation becomes a goal.
- [DEVIATION] The HTLC transaction's anchor (review of #145, B-M1) — option C as the owner chose it names a keyless P2A — options: keyless P2A (0 or 240 sat), broadcaster-keyed 330 sat — chosen: keyed to the broadcaster, 330 sat, funded from the host's balance, anchor-only child pre-signed (`exit.md` CH-25), because a keyless anchor lets the host pin the member's HTLC-success until the payment expires and a 0-value one leaves a coinless member no way to confirm; floor Bitcoin Core 28 — revisit if the owner keeps a keyless P2A, or with Core's ephemeral-anchor policy.
- [OPTIONS] Restore bound for payment outputs (review of #145, A-M3) — `exit.md` CH-OP-4 left `max_htlc_value_in_flight` open — options: a default in-flight limit, or every counting copy holding the ladders — chosen: folder copies carry the ladders like towers, so a surviving copy answers every output and the in-flight default is the capacity — revisit if a record-only copy is ever allowed to count.
- [OPTIONS] Small payments (round 2 of the review of #145, R2-M1, B-L7) — BOLT 3 trims at dust and bounds the dust with an exposure limit; CH-25's first `htlc_min` used the top rung's fee, which was circular and too high — options: a high trim threshold, shorter ladders with a low threshold, a budget for what no output enforces — chosen: trim at rung 0 (`htlc_min` ≈ 346 sat at 0.1 sat/vB), drop rungs that would leave under 330 sat, and one budget of `UNPROTECTED_MAX` per channel for trimmed, unprotected (below `htlc_safe` at `htlc_protect_rate` = 10 sat/vB) and coinless-uncovered payments, refused beyond it — revisit when mainnet fees and the share of small payments are measured; the rate is the owner's to confirm.
- [OPTIONS] The tower's signing key (review of #145, A-L4) — BOLT 8 static key reused for BIP 340, with domain-separated tags — options: reuse, a separate key bound in `tower_terms` — chosen: reuse, x-only conversion as BIP 340 — revisit if a review finds a cross-protocol issue between ECDH and Schnorr use.
- [OPTIONS] No timing accountability — BOLT 13's draft carries `to_self_delay` as evidence — chosen: none; the relative locks carry the schedule (3.3) — revisit never.
- [CRITICAL] No cap per locator — a cross-session cap lets the host, which knows its own txids, crowd out a member's blob — chosen: no such cap; per-session quotas bound the work — revisit if trial decryption load becomes a real cost.
- [OPTIONS] What counts as independent — `exit.md` CH-20 option C — options: every tower, towers not keyed by the host, only the person's choice — chosen: any tower not keyed or marked as the host's, one acknowledgement enough — revisit if hosts are seen running towers under other keys.
- [OPTIONS] Hiding tower use from the host — `exit.md` CH-OP-5 recommends that the host cannot tell — options: always wait for acknowledgements, never wait, wait only above the cap — chosen: above the cap only (option C), accepting a timing signal there — revisit if timing becomes a real concern.
- [OPTIONS] Payouts at E on the tower — the payouts are pre-signed and key-less to publish with an anchor-only child; until someone publishes them, a revoked state can still appear, so a tower's cover ends at `retain_until` — options: store them (the tower publishes from E and the channel output is closed for good, but it learns the member's path, amounts and `payout_script` before any breach), do not — chosen: not in 1.0.0, with long retention and `watch_by` capped by it (2.5) — revisit if members stay off past `retain_until` in practice. **Amended (S4, 2026-12-08; DESIGN-2-BUILD WT-1, D2B-12):** a counting tower now holds the payouts encrypted, as the member's payout backup (2.6, row 151), which costs no privacy; publishing them from plaintext payout blobs is proposed as a member opt-in, off by default, until the owner answers DESIGN-2-BUILD question 3.
- [OPTIONS] Paying for a tower — BOLT 13's draft has paid slots — options: free with quotas, paid — chosen: free with quotas in 1.0.0 — revisit when the public tower's load is known.
- [CRITICAL] D-muttower-4 A bound on E5's pin, and the second stage's place (reviews rev381a and rev381b H1; amended after their re-check 1, H2 and M-a) — E5 held an armed blob until each outpoint was spent B deep, which a stranger's blob can avoid for ever (a lone second stage, one placed before its payment ladder, a trigger replaced and never seen again, an outpoint nobody spends, a trigger kept in a mempool), so it could fill the tower's storage; a bound per ladder alone was renewed by each second stage's own transaction (24 pairs: 1,368,401 blocks, about 26 years) — options: (a) a hard ceiling past `retain_until` whatever the ladders do (simple, but cuts a breach in flight at a fixed date); (b) refuse non-canonical second stages and bound each ladder by its trigger's state, from the spec's windows; (c) leave E5 and cap pinned bytes per session (a stranger opens many sessions); (d) (b) plus a bound on the blob from its T alone, derived from the latest block any honest ladder of the blob can need, and a mempool trigger counted as unconfirmed — chosen: (d): a target-2 ladder not right after a well-formed target-1 ladder is a `bad_record` (honest builds already follow 2.2's order, `gz_ch_ladders_ok`); past `retain_until` a ladder is released at its trigger's h + sbd' + 2,016, or 2,016 blocks unconfirmed (mempool or nowhere); the blob at T's c + 2 · (sbd' + 2,016), or T unconfirmed 2,016 blocks, sbd' = min(`send_by_delta`, 52,560); a store pin no scheduler holds after a restart released 2,016 blocks after the start (4.3 derives each number). **What a stranger can still hold, at the default terms (`max_retention` 52,560, `storage_budget` 8 GiB, `max_blob` 131,072, 20,000 blobs a session):** up to the whole budget, 8,589,934,592 bytes (a session holds at most 2,621,440,000; new sessions stop with less than 512 MiB free, existing ones may fill the rest), for: `retain_until`, at most 52,560 blocks after the store, with plain stores as on `main`; `retain_until` + 2,016 under a trigger that never confirms; at most `retain_until` + 2,016 + 109,152 = 163,728 blocks after its last store or `extend` (about 3.1 years; for ever while it keeps extending, D-muttower-9) under a T that is first seen at `retain_until`, stays unconfirmed 2,016 blocks and then confirms, with a header at the cap (with an honest-sized `send_by_delta` of 2,016 or less: `retain_until` + 10,080). **What it costs:** no coins for the first two, and about `retain_until` + 54,576 with others' transactions only: T can be anyone's transaction the stranger sees in a mempool (a blob is sealed under a txid only), and a stuck one serves for the unconfirmed case; the 163,728 needs T and an HTLC transaction confirmed at dates the stranger picks, so two of its own transactions (two small fees, shared by every blob under that T); beyond that only the quotas and rate limits (60 requests a minute per address) bound it (D-muttower-10). Residuals: as above, bounded; a member off past `watch_by` loses the tower's rung, past `retain_until` only, for a trigger or an HTLC transaction unconfirmed more than 2,016 blocks, an HTLC transaction confirmed after T's bound, or an outpoint left unspent by the top rung more than 2,016 blocks past its send-by date (4.3) — revisit if the owner prefers (a) as well, a different margin, a lower cap (D-muttower-6), or storage priced (14, paid towers).
- [OPTIONS] D-muttower-8 The cap on a block's work and its order (reviews rev381a M4, rev381b M-1; amended after re-check 3, rev381e and rev381f H-1, rev381e M-1; 11, "The work per block") — a stranger's ladders cost nothing, and each broadcast is a call to the node, so a block's work needs a cap whose places a stranger cannot buy — options: (a) no cap, the work linear only (a stranger's 1,000,000 ladders in flight are 1,000,000 calls a block); (b) a cap, nearest send-by date first across all ladders (a stranger's ladders with nearer dates take every place); (c) round 3's cap in rounds of one ladder per session, nearest send-by date first in each round (re-check 3: 4,096 sessions from 16 prefixes with overdue dates take every place at every block, for ever); (d) a cap per session; (e) a cap in rounds by network prefix, then by session within a prefix, each the least recently served first, the send-by date only within a session — chosen: (e), 4,096 a block over every pass at that block (about 4 to 20 s of calls to a local node, well within a block): a stranger's sessions, dates and triggers are free, its prefixes are the one thing the admission quotas already price, and the bound of 11 follows (a member alone in its prefix served at every block while at most 4,096 prefixes have ladders in flight; d blocks of delay cost more than d · 4,096 prefixes) — revisit if a public tower sees more than 4,096 prefixes with ladders in flight at once, or if the owner wants the cap a term, or with D-muttower-12.
- [OPTIONS] D-muttower-12 Ladders with nothing behind them before ladders with a channel behind them? (rev381f H-1's fix; 11) — the tower is key-less and free (14, paid towers): it cannot tell a member's ladder from a stranger's, every check of 4.2 before broadcast is structural, and a stranger's T can be any transaction — options: (a) as chosen, no preference, fairness by prefix only; (b) a ladder whose rungs the node refused as invalid (not for a conflict, a fee or a missing input) goes after every other in its session's and its prefix's order, or is stopped as a `bad_record` (needs the node's reasons read reliably, and a node's policy may refuse an honest rung for a while); (c) priority for sessions that paid, or that a host vouches for (needs paid towers or a voucher, not in 1.0.0: AF-38's paid tier) — chosen: (a), the minimal safe one: it needs no trust in what the node says and is already bounded (11) — revisit with paid towers, or if (b)'s reasons prove reliable on Core 28+.
- [UNCLEAR] D-muttower-13 A stranger in the member's own prefix (11, "The bound") — rounds by prefix make a member share its places with every session from its /24 or /48: behind one carrier NAT or cloud host, a stranger with sessions there and up to 4,096 prefixes elsewhere delays it at worst once in ceil(256 / floor(4,096 / P)) blocks, up to 256 at P = 4,096 — options: (a) as chosen; (b) a smaller prefix unit for the rounds than for the quotas (/32 or /56: more units for a stranger too); (c) a per-session floor of one place every k blocks (a stranger's sessions get it too) — chosen: (a): the quota unit is the attacker's real cost, and the residual needs both a foothold in the member's own prefix and thousands of prefixes — revisit if members are often behind shared prefixes.
- [OPTIONS][CRITICAL] D-muttower-9 Holds for ever by `extend` (rev381b M-3, rev381a L-c; on `main` too, not changed here) — any session may `extend` its own live blobs, a pinned one included, to tip + `max_retention` (52,560) as often as it likes, and a resend under its locator with a later `retain_until` does the same; it costs no coins, one signed request per blob per 52,560 blocks, counted in the 60 requests a minute per address that every request shares. So a stranger holds what it stores for ever: the whole 8 GiB budget as 65,536 blobs of 131,072 bytes needs 65,536 requests a year (about 18 hours of one address's rate), as about 8.26 million blobs of 1,040 bytes about 96 days of one address's rate (a few addresses together). Nothing bounds it; the pin's bound of 4.3 adds at most 111,168 blocks after the last `extend`, so it limits only a hold nobody tends, and a lower `send_by_delta` cap (D-muttower-6 (ii)) shortens only that — options, with their costs: (a) as now (free; a stranger can keep a free tower full for as long as it keeps sending); (b) a lifetime per blob, `extend` refused past its store + N blocks, N at least the longest factory plus its exit (for example 2 × 52,560; a stranger must store again, which the quotas and rate limits already price, and a member must re-store a blob older than N); (c) a quota of held bytes per network prefix (bounds a stranger by the prefixes it controls; members behind one carrier NAT share it); (d) priced storage past a small free quota (14, paid towers; costs every member a payment channel to the tower, or the host pays) — recommendation: (b) and (c) for the free public tower now, (d) when paid towers ship; owner to choose.
- [OPTIONS][CRITICAL] D-muttower-10 A stranger's passive hold against the griefing audit's one-year assumption (rev381a (3), rev381b M-3; PR #370, Q6, V8b, D-grief-15) — #370 sizes a free public tower at 100 GB or 1,000 GB and names the operator's budget and the one-year retention (52,560 blocks) as the binding limits; the program's default budget is 8 GiB (8,589,934,592 bytes). Under 4.3 a stranger's armed blob is held through at most 163,728 blocks after its last store or `extend` (`retain_until` ≤ store + 52,560, plus 2,016 + 2 · (52,560 + 2,016) = 111,168), about 3.1 years, so recovery from a filled tower is about 3.1 years, not one; the worst needs a T first seen at `retain_until`, unconfirmed 2,016 blocks and then confirmed, and an HTLC transaction confirmed at c + 54,576, so two of the stranger's own transactions (two small fees, shared by every blob); with only others' transactions, about `retain_until` + 54,576 (about two years from the store). With `extend` (D-muttower-9) it is for ever, and #370's one-year limit never binds — options, with their costs: (a) accept, and amend #370 to "held for ever by `extend`, at most about 3.1 years untended" (no code); (b) a `send_by_delta` cap of 4,032 (66,672 blocks, about 1.3 years; a member with W above about 4,200 that stays off past `watch_by` loses the late rungs of a breach confirmed near `retain_until`); (c) a hard ceiling, no pin past `retain_until` + 52,560 (about two years untended; cuts the late second stages of an offline member whose breach confirms near `retain_until` with W above about 24,000); (d) D-muttower-9's (b) to (d), which bound the bytes or the time a stranger can tend; (e) a default budget at #370's 100 GB (raises what an operator commits, not what a stranger can take) — recommendation: (a) with D-muttower-9's (b) and (c), since a time bound alone does not bound a stranger who extends; keep D-muttower-6 (i); owner to choose.
- [OPTIONS][CRITICAL] D-muttower-11 The late-host spec's late blobs against the pin's bound (rev381a L-b, rev381b L-3; PR #374 at 14e170f9, 2.7; nothing of #374 is in code) — #374 stores late ladders as `store` kind 3 and requires a tower to keep a confirmed T's late blob past `retain_until` "until (ii) holds" (every output of T it claims spent, buried), with no fixed end; 4.3 here releases any armed blob past `retain_until` at T's c + 2 · (sbd' + 2,016) (signet's `send_by_delta` 121: c + 4,274), or 2,016 blocks with T unconfirmed. The dates: a late blob's rungs open at absolute heights, L + 1 = E + W − D_late (E on signet) for `to_local` and L_h + 1 = E + D − D_late for a payment output, the last at L + 132 (R = 12, k = 12), whatever c is. So (1) for a punctual T confirmed at c < L + 1 − 2 · (sbd' + 2,016) (on signet, more than 4,274 blocks, about 30 days, before E), 4.3's bound ends before the first late rung opens, and an offline member past `watch_by` would lose its late sweep if the bound applied; (2) #374's hold has no end where (ii) never holds (an output nobody spends, a rung that never confirms), which is 4.3's H1 again: a stranger's kind-3 blob under any confirmed T holds storage for ever — options, with their costs: (a) 4.3's bound for late blobs as it is (cuts case 1); (b) a late blob's own bound from its rungs' lock times: held to max(c, the last rung's nLockTime) + 2,016, the lock times capped at c + 52,560 (covers case 1 and ends case 2; the tower reads the lock times from the rungs it holds; to build in #374's code); (c) #374's open hold with a quota on pinned late bytes per session (case 2 bounded only in bytes; a stranger opens sessions); (d) no hold past `retain_until` for late blobs (the member keeps extending, as #374's `watch_by` rule already makes it) — recommendation: (b), applied by whichever of #381 and #374 lands second, with 4.3's sentence on LH-1 corrected then; owner and coordinator to choose.
- [OPTIONS] D-muttower-6 The `send_by_delta` the pin's bound counts (re-check 1, rev381b L-c, rev381a H2) — the blob's bound is c + 2 · (sbd' + 2,016) and the spec states no largest W (`exit.md` CH-15 gives a floor only), so a header may claim up to the cap — options, with what a stranger can hold under each (bytes: the 8 GiB budget in every case; blocks after its store at the default `max_retention` 52,560): (i) cap 52,560, 2.5's floor on `max_retention` (163,728 blocks; no honest W up to a year is cut); (ii) cap 4,032, twice W's mainnet floor (66,672 blocks; a member with W above about 4,200 that stays off past `watch_by` loses the late rungs of a breach confirmed near `retain_until`); (iii) a largest W as a channel term, the cap set to it (between the two, by that term); (iv) a pinned-bytes quota per session or paid storage (bytes per session bounded, blocks as (i); a stranger opens more sessions, up to 64 per address) — chosen: (i), no honest member cut — revisit when W gets a largest value (`exit.md` open point 21).
- [UNCLEAR] D-muttower-5 How long a connection may live (reviews rev381a and rev381b M1) — 3.4 capped requests per connection but kept a refused peer connected, so one small request per idle time held a slot for ever — options: close after the 600th request, a lifetime cap, a cap for sessionless connections — chosen: refuse the 601st `rate_limited` and close at once; a refusal by the per-address rate stays a refusal on an open connection — revisit if members' long sessions near 600 requests in practice.
- [DEVIATION] P2A on what a tower publishes — owner decision 16h item 6 asks for "P2A anchors on everything a tower might publish" — chosen: no anchor on penalties, as `exit.md` P2 decides under option C, so a tower cannot bump; its fee is inside the time-locked ladder — revisit with `exit.md` P2.

## 15. Open points

| # | Point | Owner |
|---|---|---|
| WT-1 | **Answered in draft 2.2** (3.4): type 47999, kinds and records, parts, registered in `PROTOCOL.md` and `messages.md` 3. Still open: the check against the bLIP 2 registry | Specification |
| WT-2 | **Answered in draft 2.2:** `m / 254315617' / net' / 8' / 0'`, hashed under `gazpacho/tower-backup-root` (`docs/notes/keys.md` 13); the test is `tests/program/test_keys.c` `tower_root` (only a hash leaves the derivation; no key, public key or signature is made from it) | `docs/notes/keys.md` |
| WT-3 | `max_blob`'s default, the matching limit on pending payments per channel (`max_accepted_htlcs`), and with it the session's `state_blob_size`; `htlc_min`, `htlc_safe` and the unprotected budget are set (`exit.md` CH-25), `htlc_protect_rate` = 10 sat/vB proposed, owner to confirm. **2026-12-17 (owner, the ladder profile, `channel.md` 7.5, 10.3a, 11.2):** 4 pending payments each way; `state_blob_size` 9,216 bytes, so a counting tower's `max_blob` must be at least 9,232; 18.46 MB of state blobs per 1,000 payments | `channel.md`, owner |
| WT-4 | Tower discovery beyond a typed address and the built-in default | Later |
| WT-5 | **Answered in draft 2.2:** `local-api.md` 11.4 (the three codes) and 20.2.1 (the tower setting and list) | `local-api.md` |
| WT-6 | **Closed (review of #145, A-H1):** the restore guard's format 3 lists every open channel with its `revoked_high` (`safety-rule.md` R6, `journal.md` 8.3, `storage-encryption.md` 10.1); vector E9 for format 3 owed | — |
| WT-7 | Kind 3, the old-leaf-state response | The receiving-room phase of 1.0, `exit.md` open point 36 |
| WT-8 | (Independent verification 2026-12-09, `docs/reviews/verifyscope-2026-12-09.md` M3, Medium; gap G18.) The member's tower key signs outside `signer/` (`gz_tw_sign` in the tower code, on the tower branches), though `signer/` is the one library allowed to hold secrets and sign. Whoever steals that key can act as the member toward its tower: delete or replace backups, exhaust the quota. Not counting a tower as a backup copy fails closed (balances stay at `UNPROTECTED_MAX`), so today it costs liveness only. Recommendation: a signer path for the tower key, or a written exemption showing the key is non-seed and scoped, before any balance relies on the tower. **Built (B0-6, 2026-12-12; built on tentative owner decisions of 2026-12-07):** the signer path. `signer/tower.c` (`gazpacho/signer_tower.h`) holds the tower's static key and each member session key in guarded memory and is the only code that signs with them. Its operations are typed: the caller names one of the eight tower kinds of 3.2, 5 and 6 and gives its preimage; the signer checks the length and that the kind belongs to the key's role (session keys: `session_open`, `store`, `extend`, `delete`, `query`; the tower key: `ack`, `check`, `status`), and makes the tagged hash itself, so neither key can sign a bare digest. A key enters from the store that keeps it (the tower's key file; the member's journal), as the seed enters from its seed source, and no call gives it back. **B0-6 (2026-12-15), the tower message of `docs/notes/signer-process.md` 5.9:** a member's session key is no longer imported (`gz_sg_tw_key_import` refuses the session role); it is the wallet signer's session key t (3.1), used through `gz_sg_tw_session_sign` and `gz_sg_tw_session_pub`, and the signer also gives `backup_root` (`gz_sg_tw_backup_root`). Every signature, the tower key's included, draws 32 fresh bytes of `aux_rand` (K20) and is verified before it leaves; the tower key's context counts libsecp256k1's illegal-argument callback and refuses the call (signer-process.md 9). The BOLT 8 static-key ECDH of the listener (3.4) is not part of this: it follows `docs/notes/signer.md` 1's transport-key rule | Owner; `docs/notes/keys.md`; WT-2 |

## 16. Tests owed

Each asserts an outcome (amounts, txids, who can spend), not only that a check ran. Numbered WT-T1 to WT-T27 so that `exit.md` 11 and later test plans can cite them (review of #145, A-M4).

**The tower on regtest**
- **WT-T1.** A host publishes a revoked commitment with two payment outputs while the member's wallet is off. A tower alone confirms the `to_local` penalty and both payment-output penalties. The member's `payout_script` receives each swept amount less that rung's fee, to the satoshi.
- **WT-T2.** The host's HTLC transaction wins the race for a payment output. The tower publishes the second-stage ladder against the HTLC transaction's fixed txid, and the member's `payout_script` receives that output's value less the second-stage rung's fee, to the satoshi.
- **WT-T3.** The trigger is seen first in the mempool. Rung 0 of every target-0 and target-1 ladder is out no later than the block that confirms it.
- **WT-T4 (M1).** A tower that broadcasts the top rung first: the node refuses it until `lock_top` blocks after the trigger's confirmation. Rung 0 confirms. The member receives the swept value less rung 0's fee, not less the top rung's.
- **WT-T5.** The climb: with blocks too full for rung 0, each rung k is accepted no earlier than `lock_k` and replaces rung k − 1. The confirmed rung's index matches the first rung whose rate clears the regtest block.
- **WT-T6.** A blob that decrypts but whose rung spends another outpoint, or whose locks decrease: the tower publishes nothing from that record and still publishes the valid records.
- **WT-T7.** A host opens many sessions under its own commitment's locator. The member's blob is still stored, acknowledged and acted on (the amounts of WT-T1).

**Acknowledgements, liveness and checks**
- **WT-T8 (M2).** A tower that keeps only each blob's hash, or only its index, fails `check` against a fresh challenge. The member reports it not live and resends every blob of the session.
- **WT-T9.** A tower whose node stops following the chain is reported not live within one status interval. A status signed over an old challenge is refused.
- **WT-T10.** A store beyond quota, an oversized blob, or a blob not of `state_blob_size` is refused with its reason and never acknowledged. An acknowledged blob is still returned by `check` at `retain_until` − 1. An `extend` lowering `retain_until` is refused.
- **WT-T11.** `check`, `tower_status_request`, `extend` and `delete` with a bad session signature are refused. `backup_read` of a state blob's locator answers "none".

**The cap and the update gate (`exit.md` CH-20)**
- **WT-T12 (CH-20 (a)).** With no counting copy, an incoming payment that would take balance plus pending incoming payments to `UNPROTECTED_MAX` + 1 sat is refused. The balance stays at its value before the payment, to the satoshi, and the payer's HTLC fails back with its full amount.
- **WT-T13 (CH-20 (b)).** Above the cap, with the only tower stalled (it never acknowledges): the member releases no payment secret. The incoming HTLC times out back to the payer. The member's balance is unchanged. The host's revocation is journaled, but no received payment is counted.
- **WT-T14 (CH-20 (b)).** The tower acknowledges the state blob but refuses the backup blob, or the reverse. The update is held as in WT-T13.
- **WT-T15.** A folder as the only counting copy: the update counts only once the folder write holding the state's ladders and record entry is synced. A restore from that folder alone answers a revoked commitment with every payment output: each amount reaches the member's `payout_script`.
- **WT-T16.** `no_live_tower` is raised when every counting tower fails its status check. The next update of a channel above the cap is held until a tower is live again.

**The ladder and the member (`exit.md` P1)**
- **WT-T17.** The unlocked member re-signs a live rung above the top rung. It confirms and pays the member. A live rung below the top rung, or a child on a lower rung, is refused by the wallet before broadcast.
- **WT-T18.** The member adds a child to the top rung, then locks and goes offline. The package confirms, or, if evicted from the mempool, the tower's top rung confirms. The member receives the swept value less the fees paid, in either case.

**Restores (`exit.md` 6.7; `safety-rule.md` R6)**
- **WT-T19 (H1).** A tower withholds the last two backup blobs of a channel. The device guard's `revoked_high` is above what that tower returns. With no other copy, the restored channel is `restored_channel_at_risk`, not `restored_channel_closing`. With a second tower holding them, the merged record is complete and the code is `restored_channel_closing`.
- **WT-T20 (H1).** A restore on a new device from an export, with no device guard: every channel stays `at_risk` whatever the towers return.
- **WT-T21.** A restore from a stale journal writes no backup blob for any pre-restore channel. No two blobs ever share a key: two towers with the same channel and counter get different keys, and a crash before an acknowledgement resends the journaled ciphertext byte for byte.

**Small payments (`exit.md` CH-25; round 2, R2-M1)**
- **WT-T25.** With trimmed and unprotected pending payments, incoming and outgoing, summing to exactly `UNPROTECTED_MAX`, one more payment of 1 sat above `htlc_min` but below `htlc_safe` is refused by the member's wallet, and a host offering it has the update refused. The host then force-closes with a revoked state: the member's loss, against its balance before, is at most `UNPROTECTED_MAX`, to the satoshi.
- **WT-T26.** A payment output just above `htlc_min` gets ladders whose every rung leaves the member at least 330 sat. The tower publishes rung 0 and the member's `payout_script` receives the amount less rung 0's fee. The ladder's relative locks are those of CH-17 over the rungs that remain.
- **WT-T27.** The host's output cannot fund one more HTLC anchor: the member refuses the update, and no commitment is signed.

**Other rules**
- **WT-T22.** The `watch_by` date shown is never later than the earliest `retain_until` − 144 among the counting towers' state blobs of an unspent channel output.
- **WT-T23.** A tower started on mainnet refuses to run, and a member refuses a tower whose terms name mainnet.
- **WT-T24 (`exit.md` CH-24, CH-25).** A second `commitment_signed` for the same number with different HTLC transactions is refused, and the channel fails. A coinless member's own HTLC-success confirms with its pre-signed anchor-only child at the regtest floor, and the member receives the payment amount.

**Vectors.** Locator, key and blob for a test txid and plaintext. Backup locators and keys for a test `backup_root` and two tower keys. The acknowledgement, check, status, extend and delete digests and signatures. A ladder's relative locks for given `send_by_delta`, A and R. **Written (draft 2.2, TB-S5):** `tools/spec-vectors.py` W0 to W7 (the type; W1 locator, key and blob; W2 backup locators and keys under two tower keys; W3 factory-backup locators and keys for j = 0 and 1 and an XChaCha20 tombstone under a fixed test nonce; W4 the tower's three signed answers; W5 the member's six request digests and signatures; W6 locks for R = 1, 2, 4, 32; W7 a `session_open` and a store in parts), checked byte for byte by `tests/tower/test_tower_vectors.c`. The txid byte order is still to be checked against the draft's reference implementation (14, UNCLEAR; WTB-18) before the vectors are frozen.
