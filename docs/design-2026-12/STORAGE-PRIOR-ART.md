# How mature systems store channel and payment state, and whether our journal is the right design

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Research note, 2026-12-17 (job storeprior). **Docs only**: nothing here changes code, a record, a rule or a spec. It asks for decisions, which are listed in section 8.
- **Lane: SAFE.** It concerns the journal, storage and backups, and the penalty data.
- **Why it exists.** The owner asked on 2026-12-17: "do we know how to do this better moving forward and have we researched the properly engineered design for this?" PR #302 (`docs/design-2026-12/JOURNAL-COMPACTION.md` and `JOURNAL-STEP1.md`, branch `journal-compaction`, head `444f399b`) was designed from our own code, with no study of prior art. This note is that study.
- **What it answers.**
  - How LDK, LND, Core Lightning and Eclair store channel and payment state (section 2).
  - What general storage practice says about our case (section 3).
  - Four designs compared honestly, with sizes and effort (section 4).
  - A verdict on #302 and its step 1 (section 5).
  - Why nobody saw that a save writes everything, and the small rules that would have caught it (section 6).

## Changes, fix round 1 (review revstore, 2026-12-17)

| Finding | Change | Where |
|---|---|---|
| M1: (c) was refused first on bytes, which the note says do not matter; syncs, which it says do matter, favour SQLite | The reasons for not choosing (c) are now ranked as the analysis ranks them: sealing and rollback, then fit, then effort. Syncs are compared like for like, with and without a rollback mark, and SQLite is said to be ahead on them | 0, 4.3, 4.5, 4.6, D-storeprior-1 |
| M2: our own compaction's writes were not counted; SQLite's checkpoint copy was counted at its upper bound | W2's amortised rewrite is added to (a) and (b); (c) is given as a range with checkpoint coalescing. Bytes no longer separate (a) from (c) | 4.1, 4.2, 4.3, 4.5 |
| M3: R4 and R8 described our design, not the user's need; no effort or bug-risk row | R4 and R8 restated as outcomes. Effort and bug-risk rows added. The homegrown parts with no outside equivalent are named, each with its test. A residual-risk paragraph | 1, 4.5, 4.6 |
| M4: "little of step 1 is thrown away" contradicted change 3 | Restated: once the versioned encoding lands, step 1's encoder, layout tag and CI check become a reader for legacy journals. What survives is W2-0. Step 1 is justified by urgency and low cost, not by reuse | 0, 5, D-storeprior-2 |
| M5: raw structs are not portable, yet phones and backups are in scope | The versioned encoding is now a gate before any phone build and before any restore on another device, not only before a non-test network. Padding bytes noted | 0, 5, D-storeprior-5 |
| L1 to L6 | "Largest vendored dependency" (OpenSSL is larger); LDK's mismatch check is the same kind as our mark; "larger per state", all but CLN are linear; syncs per channel and per process; the LND quote moved to the revocation log; 53 MB | 0, 2.2, 3.5, 3.6, 4.3, 4.5, 5 |
| Process rules | P-1 waits for #300, keeps the test as the one source, and uses a ratchet near 1.2 × for bytes; P-2 exempts W2's checkpoint record | 6 |

**Marks.** Every claim carries one of these:
- **[V]** verified: read in the source at a pinned commit or tag, or on the page named, on 2026-12-17;
- **[M]** measured: by #302's run (its appendix), re-checked by review revjca;
- **[C]** read in our own code or specs on `main` at `9d67a820`;
- **[I]** inferred: an estimate or a reasoning step, with its basis.

**Sources pinned** (section 9 has the full list):

| Source | Version | Commit |
|---|---|---|
| LDK (rust-lightning) | v0.2.9 | `cef9b40f` |
| LND | v0.21.8-beta | `59dd7908` |
| Core Lightning | v26.12.1 | `5022ec69` |
| Eclair | v0.14.9 | `685cea54` |
| lightning-kmp (Phoenix's core) | v1.14.1 | `4d9eb47f` |
| Upstream SuperScalar, evidence only | — | `50f7fa13` |

Each was read, never built or run. The designer's posts 1143/1, 1143/16, 1143/26, 1143/34 and 1242/1 were read raw, and their local copies' SHA-256 equal the live `delvingbitcoin.org/raw/<topic>/<post>` today.

## 0. The answer on one page

1. **Nobody in the field writes the whole payment state at every save** [V].
   - Every mature implementation splits state by how often it changes, and writes payments as small per-payment rows or records.
   - Our 129 KB payment snapshot, saved 4 times per member payment and 11 times per routed payment [M], is 85 to 88 % of our journal [M]. It has no precedent.
2. **Writing the whole channel state at every update does have a precedent: Eclair** [V].
   - Eclair writes one compact, versioned blob of 8 to 24 KB per channel update.
   - It overwrites one row in SQLite, so the file does not grow with the number of updates.
   - Our channel snapshot (18 KB) is the same order of size. Two things differ: ours is a raw C struct, and it is appended to a log that never shrinks.
3. **What is kept for old states is small and explicit everywhere** [V]:
   - LND's revocation log: about 60 B plus 19 to 58 B per HTLC per revoked state, after a migration that removed full commitments of up to 747 KB each;
   - LDK: about 40 B plus about 51 B per HTLC per state;
   - CLN: one row per HTLC for the channel's life, with no per-state rows at all;
   - revocation secrets: a fixed ~2 KB shachain store in all four.

   All of these are linear in the number of states except CLN's. Ours is larger per state: about 400 B per revocation [M, I]. Two reasons, both deliberate:
   - the host's secrets are random (the designer advises "storing all the revocation keys", 1143/34 [V]);
   - we keep signed penalties for the locked watcher and the tower (CH-19, CH-20 option C [C]).

   That is defensible. It must stay a separate, never-compacted stream, which #302's W2-0 makes it.
4. **The textbook answer for our case** (one writer, sealed records, small changes, never lose a penalty) [V, I]:
   - a redo-only log of small typed records;
   - a periodic checkpoint (snapshot) of the current state, written as one atomic unit;
   - the log before the checkpoint dropped, by writing a new file and switching to it atomically;
   - the evidence set (secrets, penalties) carried forward explicitly and never dropped.

   Raft's snapshotting, LDK's `MonitorUpdatingPersister`, Kafka's keyed compaction and event-sourcing snapshots are all this shape. Our spec already says it: `DESIGN.md` 9 has "an append-only journal of typed records with periodic snapshots" [C], and `spec/journal.md` 9.2 lists small per-record contents [C].
5. **Verdict: #302 is the right architecture, with changes** (section 5).
   - Its compaction W2 (checkpoint, explicit evidence set, file switch, lineage) is the textbook design and survives any record format.
   - What is not right is the record: the engines' raw C structs, saved whole.
   - Changes:
     - make the payment records per payment and small, as spec 9.2 already says;
     - stop the host's per-batch payment snapshot, which exists only to carry H22's counter;
     - give the snapshot a versioned encoding before any phone build and before any restore on another device (raw structs are not portable across ABIs);
     - drop W1c's XOR deltas in favour of those.
6. **Step 1 (sparse whole snapshots) is safe to build now. Most of it becomes legacy once the versioned encoding lands.**
   - It is additive and fail-closed, and it keeps records independent.
   - It removes 91 to 97 % of the bytes [M], and moves the limit from 649 to about 23,600 routed payments.
   - When the versioned encoding arrives (change 3), the sparse encoder, the layout tag and its CI check stop writing anything. They remain only as a reader for journals written before it, until a W2 compaction rewrites those. W2-0 survives as a typed field.
   - It is justified by urgency (the host stops at 649 routed payments today) and by being small, not by reuse.
   - Build it, with W2-0, then W2.
7. **SQLite with page encryption (SQLCipher and the like) is not chosen, but it is deferred rather than refused** (sections 4.3 to 4.6). The fair comparison still favours our journal, but not on every axis.
   - **Against it, in order:**
     - sealing and rollback: page MACs bind the page number but no version, so pages or whole files from an older copy under the same key are accepted [V source, I consequence], and our anti-rollback would have to be rebuilt per row above it;
     - fit: the core hands over record batches and replays them at start, so SQLite becomes either a log in a table or a port that interprets engine records;
     - effort: a new port, a new sealing layer, and our crash and rollback tests redone.
   - **Where SQLite is ahead:**
     - syncs per payment, which set phone latency: about 6 and 11 in WAL with `FULL`, against our measured 31 and 49 [I, M];
     - the maturity of its engine (100 % branch and MC/DC coverage, 590 × as much test code as library [V sqlite.org/testing.html]);
     - a bounded file without our own compaction code.
   - **Even:** bytes written per payment. (c) and (a) are in the same range once our own compaction is counted; (b) is lower than both [I].
8. **Process** (section 6):
   - The spec described small records. The build saved whole structs as a stand-in "until open point 3" (SL2-E1a, `143a729d`, 2026-12-09) [C], and nothing measured it.
   - The 129 KB save was seen in review (rev285a L-2: "0.5 to 0.8 MB of journal per payment") and graded Low, "fine for signet".
   - Two small rules would have caught it:
     - a per-payment write budget, checked in CI;
     - a required prior-art section in every storage, protocol or money design.

## 1. Our case, stated as requirements

| # | Requirement | Where it comes from |
|---|---|---|
| R1 | **One writer.** One process, one file lock | `journal.md` 2 [C] |
| R2 | **Save before send.** No message, broadcast or notice leaves before the save it rests on is durable | `DESIGN.md` 4; `journal.md` 4 step 5 [C] |
| R3 | **Never lose a penalty.** Every revoked host state stays punishable for the channel's life, from the journal, from a backup and from the locked watcher; one (n, secret) entry per revocation, complete from 0 | CH-19, CH-20 option C, `exit.md` 10.1 [C] |
| R4 | **Nothing stale, moved, spliced or altered is accepted, and nothing is readable at rest without the passphrase or the words.** Today: every entry is AEAD-sealed and bound to its file and offset | storage 5.4, 5.6 [C] |
| R5 | **Rollback is detected where it can be.** A cut or older journal is caught by the mark file, guard and store record; a whole-folder rollback is a known residual | storage 6.2 to 6.4 [C] |
| R6 | **Small changes.** What changes between two saves is a few hundred bytes to 1.5 KB | #302 section 2 [M] |
| R7 | **Phones and desktops,** and a host with up to 64 members (tens of thousands of routed payments) | `SIGNING-64.md`; #302 section 9 [C] |
| R8 | **A backup restores the wallet's records, every penalty included, on this device or another; a backup older than the newest state is treated as a restore** (new epoch, no stale broadcast). Today: an export is the journal; the tower and the folder copy are written from the batches | `DESIGN.md` 9; storage 11; `journal.md` 8.2 [C] |
| R9 | **Few dependencies.** Today libsodium, OpenSSL's libcrypto, libsecp256k1-zkp and llhttp; a new library needs the owner's yes | storage 2 and 13 [C] |

What the designer says about storage [V, 1143/1, 1143/34, 1242/1]:
- Poon-Dryja allows "practically unlimited" state changes (1143/1).
- Shachain should be removed "in favor of simply storing all the revocation keys", because no multi-signer shachain is known (1143/34).
- Old backups (for example "automated cloud backups of mobile phone data") are a hazard for nonce reuse (1242/1).

The designer prescribes no storage format. Everything else here is prior art, not authority (`SOURCES.md` 1).

## 2. How the Lightning implementations store state

### 2.1 LDK (v0.2.9)

**Two objects, two rules** [V `lightning/src/ln/channelmanager.rs:2572-2587`, `chain/chainmonitor.rs:145-175`]:
- The **ChannelMonitor** (one per channel) holds what on-chain enforcement needs. It must be durable before any message that depends on it.
- The **ChannelManager** (all channels and payments) is written whole and lazily, and may be stale:
  - if it is behind a monitor at load, that channel is force-closed from the monitor's state;
  - if it is ahead, the load fails with `DangerousValue` (`channelmanager.rs:16998-17040`, `17576-17593`).

**Per update** [V `chain/channelmonitor.rs:637-790`]:
- A `ChannelMonitorUpdate` is a numbered list of steps: a new holder or counterparty commitment, a revocation secret (`CommitmentSecret`, about 45 B), a preimage, and others.
- LDK's docs: updates "can be as small as a few hundred bytes", while full monitors "can be tens of megabytes (or more)" on routing nodes (`util/persist.rs:530-533`).
- Estimate: low single-digit KB per payment per channel [I, from the step encodings].

**MonitorUpdatingPersister** [V `util/persist.rs:526-604, 1075-1480`; added in 0.0.117, #2359]:
- Writes each update under its own key, and the full monitor every `maximum_pending_updates` updates (LDK Node uses 100 [V, ldk-node `builder.rs`]). Older updates are then deleted lazily.
- Reading takes the full monitor and applies updates `id+1, id+2, …` until "not found". A gap ends replay, which is safe because an update is acknowledged only once durable (`chainmonitor.rs:152-165`).
- **This is snapshot plus redo log plus consolidation, the textbook shape.**

**Save before send** [V `ln/channel.rs:9428-9439`, `chain/mod.rs:207-284`]:
- A monitor update returns `Completed` only when durable, "including any fsync() calls".
- While `InProgress`, the channel is frozen and the messages generated with the update "must *not* have been sent … and must instead have been dropped" and regenerated.
- After a persistence failure: do not force-close, since the latest monitor may exist only in memory.

**Old states** [V `channelmonitor.rs:1157-1167, 1596-1622`; `ln/chan_utils.rs:405-522`]:
- Revocation secrets are a 49-slot BOLT 3 shachain: 1,961 B for the channel's life.
- But `counterparty_claimable_outpoints` keeps one entry per counterparty commitment, for ever: about 40 B plus about 51 B per HTLC [I, from the writer].
- `chainmonitor.rs:170-172` says monitors grow "`O(number of state updates)`". A proposal to move this data out (discussion #3050) had not shipped at this tag [V by absence].

**Schema** [V `util/ser_macros.rs:645-800`]:
- Every object starts with (version, minimum reader version).
- Fields are TLV: an unknown even type fails, an unknown odd type is skipped.
- Each release states its downgrade limits.

**Failures and lessons** [V, CHANGELOG]:
- Async persistence ("beta … may lead to funds loss") had a long tail of fixes: preimages not persisted on every MPP part (#3120); updates released too early (#3907); an unloadable manager (#5787).
- Archiving lost a preimage (#3450).
- Unfunded channels bloated storage (#4081).
- Per-block re-persistence caused load spikes (0.0.124).

**Encryption**: none in core LDK [V, by grep]. VSS and peer storage encrypt with ChaCha20-Poly1305. VSS's versions are compare-and-swap against a second writer, not rollback protection, and LDK Node sends version −1 to skip them [V, ldk-node `vss_store.rs`].

### 2.2 LND (v0.21.8-beta)

**Split by change rate, overwritten in place** [V `channeldb/channel.go:2513-2655, 3320-3391, 3544-3704`]:
- The channel's bbolt bucket holds separate keys: static info, the local and the remote commitment, the pending "commit diff", the revocation state, and the update lists.
- Each of the three writes of a commitment round is one transaction:
  - `AppendRemoteCommitChain` before `commit_sig`;
  - `UpdateCommitment` before `revoke_and_ack`;
  - `AdvanceCommitChainTail` on receiving `revoke_and_ack`.
  Each rewrites only its keys.
- Estimate: about 10 to 20 KB of logical writes for a one-HTLC payment, almost all overwritten. Only about 100 B per state remains [I, from the serializers].

**The revocation log is the only append-only per-state structure** [V `channeldb/revocation_log.go:123-390`; PR #6347]:
- Before 0.15, each entry was a full `ChannelCommitment` with every HTLC's 1,366-byte onion: 747,573 B per commitment at the HTLC maximum.
- Since 0.15: the commitment txid, two output indexes, optional balances, and 19 to 58 B per non-dust HTLC (28,057 B at the maximum).
- At the append of the old remote commitment to this log, the code notes: "could make the deltas relative, would save space, but then tradeoff for more disk-seeks" (`channel.go:3588-3590`) [V].
- `--db.prune-revocation` converts old entries in chunks of 20,000.
- `--db.no-rev-log-amt-data` drops the balances, and is refused when the watchtower client runs, because the tower needs them (`config.go:1253`).

**Secrets** [V `shachain/producer.go:32-36`, `shachain/store.go:43-185`]:
- Our own: one 32-byte root.
- The peer's: the BOLT 3 compact store, at most about 1.93 KB.

**Payments and forwards** [V `payments/db/kv_store.go:43-79, 287-297, 354-415`; `channeldb/forwarding_package.go`]:
- Each payment attempt is its own small keys (attempt, settle, fail). The payment is never rewritten whole.
- Failed attempts of a settled payment are deleted.
- Forwarding packages hold the incoming updates (with onions) until completed, and are collected at link start, hourly, and at close.
- Exception: KV invoices are rewritten whole on every update (`channeldb/invoices.go:1053-1060`).

**Growth and lessons** [V, issues]:
- channel.db above 20 GB, with the revocation log dominant (#3703: 89.5 of 122.6 MiB in one channel's log, 32,828 states).
- 7 to 11 GB growing about 100 MB an hour (#6737).
- bbolt never shrinks. Its compaction is off by default and needs the database's size again plus 10 % free (`kvdb/config.go:26-44`).
- On 32-bit systems, about 1 GB cannot be opened (#10207).
- Epic #10680 (open) still calls the revocation log "the dominant storage consumer".
- Closing long channels on the SQL backend held the write lock "for many seconds" and is now tombstoned (release notes 0.21.0).

**Crash safety and upgrades** [V `channeldb/db.go:117-357, 1889-1985`]:
- One bbolt transaction per state change, persisted before the message (`htlcswitch/link.go:2098-2156, 4476-4512`).
- Numbered migrations 1 to 35 run in one transaction. A newer database is refused ("Refusing to revert").
- Optional migrations are chunked and re-runnable.

**Backups** [V `docs/safety.md:242-256`]: "Restoring/using an old version of … channel.db is what is very risky and should _never_ be done." Static channel backups change only at open and close, and recover through the peer's data-loss-protect.

### 2.3 Core Lightning (v26.12.1)

**Rows, one transaction per event** [V `wallet/migrations.c`, `wallet/wallet.c:2673-2936, 3523-3603`, `lightningd/io_loop_with_timers.c:26-33`]:
- `wallet_channel_save` rewrites the whole `channels` row (about 60 columns, with the last commitment as a PSBT) at every save. That is a few hundred bytes to about 2 KB, without HTLCs, signatures or secrets [I].
- The other writes per event:
  - an HTLC is inserted once into `channel_htlcs`, with its 1,366-byte onion, and its state is updated in place;
  - `htlc_sigs` holds only the latest commitment's signatures;
  - shachain updates touch one of at most 49 rows (`-DSHACHAIN_BITS=48`).

**Old states: no per-state rows at all** [V `wallet/wallet.c:3594-3601, 3907-3917`]:
- When an HTLC ends, its row records `max_commit_num`, and the onion, secrets and failure messages are set to NULL.
- The row stays for the channel's life. Punishing revoked commitment N selects the HTLCs with `min_commit_num ≤ N ≤ max_commit_num`.
- Penalties are built on demand from the secret. `penalty_bases` rows exist only until the tower hook took the penalty.
- **Retained growth is O(HTLCs), not O(states × HTLCs).**

**Pruning** [V `plugins/autoclean.c`, release notes v0.10.2]:
- `delpay`, `delforward` and `delinvoice`.
- `autoclean`: all ages default to never, deleting in batches of 100.
- `channel_htlcs` of closed channels is deleted at the next restart, because "deleting it can take a while".
- v0.10.2: "Removal of old HTLC information and vacuuming shrinks large lightningd.sqlite3 by a factor of 2-3".

**Replication and a version counter** [V `db/exec.c:127-213`, `lightningd/plugin_hook.c:446-549`; docs `hook-db_write`]:
- At commit, `data_version` is increased inside the transaction (an optimistic lock against a second writer).
- The `db_write` hook hands every SQL statement, with the new version, to plugins *before* the commit. Any answer but "continue" is `fatal()`.
- The backup plugin kills the node on a gap, allowing one rewind for a write reported but never committed.
- `--wallet=sqlite3://main:backup` replays every statement on a second file, committing main first. A crash between the two commits leaves the copy one transaction behind [V `db/db_sqlite3.c:29-57, 318-349`].

**Settings, upgrades, restore** [V]:
- SQLite defaults: rollback journal, `synchronous=FULL`.
- About 290 numbered one-way migrations in one transaction, then VACUUM (`wallet/db.c:23-125`).
- A peer's proof that we are behind stops us broadcasting ("Awaiting unilateral close", `lightningd/channel_control.c:1440`).
- Docs: "Only recover from database if you are sure that it is latest". File snapshots are "the least desirable … can lead to loss of all in-channel funds".

### 2.4 Eclair (v0.14.9) and Phoenix

**The whole channel state per update, compactly encoded, overwritten** [V `db/sqlite/SqliteChannelsDb.scala:34-101`, `channel/fsm/CommonHandlers.scala:70-81`, `channel/fsm/Channel.scala:694-711`]:
- `local_channels(channel_id, data BLOB, …)`. Every commitment step calls `storing()`, which runs `UPDATE local_channels SET data=?`, before `commit_sig` is sent.
- The blob is 8 to 24 KB in the codec fixtures, about 84 KB with many HTLCs [I, from the fixtures].
- The shachain (about 2 KB) is inside it.
- PostgreSQL also writes a JSONB copy of the same state at every update [V `db/pg/PgChannelsDb.scala:114-133`].
- **Payments are not in this path**: they are separate small rows, written at start and at end [V, schema].

**Old states: per-commitment HTLC rows, a known growth problem** [V `Channel.scala:694-706`, `SqliteChannelsDb.scala:192-218`, `resources/reference.conf:647-657`; PR #2705]:
- `htlc_infos(channel_id, commitment_number, payment_hash, cltv_expiry)` gets one row per HTLC per signed remote commitment.
- It is never pruned while the channel is open.
- One operator reported about 250 million rows. Deletion was moved to a background cleaner (500 rows a second) because it stalled closes.
- No penalty is stored in advance.

**Versioning** [V `wire/internal/channel/ChannelCodecs.scala:55-75`, `db/jdbc/JdbcUtils.scala:83-111`]:
- The blob's first byte is its codec version. Only version 5 is live; older ones say "run v0.13.0 first".
- Non-regression fixtures pin the exact bytes of every state type.
- Lesson: a whole-snapshot codec can drop old versions only by forcing operators through intermediate releases.

**Backups** [V `db/FileBackupHandler.scala:68-128`; lightning-kmp `serialization/channel/Encryption.kt`]:
- SQLite's online backup every 10 s, then a rename. So a copy can be 10 s behind.
- PostgreSQL uses a lease row against a second instance.
- Phoenix stores channels as SQLite blobs on the phone. It sends all channel states, encrypted with ChaCha20-Poly1305, as BOLT 1 `peer_storage` (at most 65,531 bytes), dropping closing channels first if they do not fit.

### 2.5 Upstream SuperScalar (`50f7fa13`; evidence only)

- SQLite in WAL mode with `synchronous=FULL` (`src/persist.c:540-555`) [V].
- Rows per entity:
  - `revocation_secrets(channel_id, commit_num, secret)`: flat secrets, one row per revocation;
  - `old_commitments`: txid, `to_local` output and amount, and the **signed penalty transaction** as hex;
  - `old_commitment_htlcs`: per HTLC, with a signed sweep as hex (`src/persist.c:85-166`) [V].
- So upstream also keeps signed penalties per revoked state, as we do, and stores them as hex text (twice the bytes) [V].
- It is at schema version 36 or later, migrated by `ALTER` [V].
- Encryption only of sensitive columns under `--encrypt-db`, with metadata in the clear, "exactly as CLN/LND do" (`src/persist_crypto.c:1-16`) [V].

### 2.6 Side by side

| | Per payment, written (one channel side) | Kept per revoked state | Secrets | How old data goes | Format |
|---|---|---|---|---|---|
| LDK | Low single-digit KB of update records [I]; full monitor every 100 updates [V] | ~40 B + ~51 B/HTLC, for ever [V, I] | Shachain, 1,961 B [V] | Updates deleted after each full write [V]; monitor archived after close [V] | (ver, min_ver) + TLV [V] |
| LND | ~10–20 KB logical, overwritten in place [I]; ~100 B lasting [I] | ~60 B + 19–58 B/HTLC (was ≤747 KB) [V] | Root + ≤1.93 KB [V] | fwd packages collected [V]; bbolt never shrinks [V] | Numbered migrations [V] |
| CLN | Row updates, page-granular: tens of KB of I/O [I]; ~0.3–1 KB lasting [I] | **Nothing per state**; one row per HTLC with a commit-number range [V] | Shachain, ≤49 rows [V] | `del*`, autoclean, HTLCs at restart, VACUUM after migration [V] | ~290 numbered migrations [V] |
| Eclair | Whole blob 8–24 KB × 4–8 updates, overwritten [V, I] | One row per HTLC per commitment (250 M rows seen) [V] | Shachain in the blob [V] | Batched cleaner after close [V] | Versioned codec, stepping-stone upgrades [V] |
| Upstream SuperScalar | Rows [V] | Signed penalty + per-HTLC sweep, as hex [V] | Flat, one row per revocation [V] | — | `ALTER` migrations [V] |
| **Gazpacho today** | **617 KB member, 1,654 KB routed, appended** [M] | Secret (in the snapshot) + signed penalties at 512 B each [M, C] | Flat (CH-OP-3, 1143/34) [C, V] | None [C] | Raw C structs, refused at another size [C] |
| Gazpacho after #302 step 1 | 53 KB, 45 KB, appended [M] | as today | as today | None until W2 | Raw structs with a layout tag [C] |
| Gazpacho after #302 W2 | as step 1, compacted at start | ~400 B a revocation, explicit [I] | Explicit field 22 | Checkpoint + switch | as step 1 |

## 3. General practice

### 3.1 Write-ahead logs with checkpoints

**SQLite WAL** [V sqlite.org/wal.html, /pragma.html, /fileformat2.html, version 3.55.0]:
- Each commit appends whole pages, each with a 24-byte header, to the `-wal` file. A checkpoint copies them back into the database, by default at 1,000 pages.
- Durability before a message leaves needs `synchronous=FULL`: "with NORMAL … transactions are no longer durable and might rollback following a power failure".
- Frame validity rests on salts and a cumulative checksum, which is our sync mark's idea without the cryptography.

**PostgreSQL** [V postgresql.org runtime-config-wal]: `full_page_writes` logs a whole page on its first change after a checkpoint, because a torn in-place page cannot be repaired from row records. An append-only file that never overwrites avoids that class: it has only a torn tail, which we already cut [I].

**fsyncgate** [V wiki.postgresql.org/wiki/Fsync_Errors; Pillai et al., OSDI 2014]:
- After a failed fsync, PostgreSQL now panics rather than retrying.
- ALICE found crash bugs from missing directory syncs and from garbage in appended regions.
- Our journal already follows both lessons (`journal.md` 4 "Failures", 5 step 2) [C].

### 3.2 Append-only logs with snapshots

**Raft** [V Raft paper §7; Ongaro's thesis §5.1.2, §5.4]:
- "the entire current system state is written to a snapshot on stable storage, then the entire log up to that point is discarded."
- Snapshot when the log exceeds the last snapshot × an expansion factor. Factor 4 uses about 20 % of disk bandwidth and about 6 × the state on disk.
- For states up to about 1 MB, the snapshot may be one log entry. A snapshot split across entries is "not viable in practice".
- #302's W2 trigger ("four times the retained size") is the same rule [C, V].

**Event sourcing** [V martinfowler.com/eaaDev/EventSourcing.html, 2005]:
- State is rebuilt by replaying events. A snapshot is a cache to start from.
- Snapshot formats bring their own versioning cost [I, from secondary sources].

**Kafka log compaction** [V docs.confluent.io, Kafka design]:
- Keeps the last value per key, never reorders, and never changes an offset.
- Lesson for us: a "last value wins" compaction must exempt the evidence set. #302 W2-0 and `revocation_kept` do exactly that [C, I].

### 3.3 Log-structured and copy-on-write stores

- **LMDB** and **bbolt** [V `lmdb.h` mdb.master; bbolt README]:
  - copy-on-write B+trees with one writer, alternating meta pages and two syncs per commit (our data sync plus sync mark is the same shape);
  - the file never shrinks without a compacting copy.
- **LevelDB and RocksDB** [V LevelDB `doc/impl.md`; RocksDB wiki]:
  - a log, a memtable, SST files and background compaction, with write amplification "often larger than 10";
  - several files must stay paired, which is more rollback surface;
  - overkill for kilobytes-to-megabytes of single-writer state [I].

### 3.4 Encrypted databases

**SQLCipher** (community edition 4.22.0, BSD-style with attribution) [V zetetic.net design page; `sqlcipher.c`]:
- AES-256-CBC per page, with an HMAC over "the ciphertext and the initialization vector" and the **page number**.
- No transaction counter, file id or version enters the MAC [V source].
- So a page, or a whole file, from an older copy under the same key verifies [I, from the MAC inputs; the design page does not mention rollback, V absence].
- **SQLite3MultipleCiphers** (MIT, ChaCha20-Poly1305 from sqleet) mixes in the page number only [V source].
- **SEE** is commercial [V].
- All of them encrypt at the pager. They see pages, not our records, so they cannot bind our epoch, file id or high-water mark [I].

**SQLite itself** [V sqlite.org/copyright.html; amalgamation 3.55.0]: public domain. `sqlite3.c` is 276,609 lines (9.8 MB). Android ships a platform SQLite whose version follows the API level, without encryption [V developer.android.com]. An encrypted variant must be bundled [I].

### 3.5 Anti-rollback for sealed storage

- **The general result** [V Brandenburger et al., LCM, DSN 2017, §4.4, §8]:
  - a sealed store "cannot distinguish a reboot after a crash from an attack";
  - without trusted non-volatile memory or a remote witness, no protocol both survives crashes and prevents rollback.
- **Counters are slow and wear out** [V LCM §6.5, §7]: an SGX monotonic counter took about 60 ms to increment, TPM counters 35 to 95 ms. That is not usable per save.
- **Phones** [V source.android.com keystore implementer reference; Apple Platform Security, Secure Enclave]:
  - Android's `ROLLBACK_RESISTANCE` protects keys, not app data;
  - Apple's counter lockboxes are not offered to apps.
- **What this means for us** [I]:
  - our journal-plus-mark-file design catches a mismatched pair (a cut journal against a newer mark), which is what local storage can do;
  - a whole-folder rollback needs the witness we already have: the peer (`option_data_loss_protect`) and the chain;
  - storage 6.4 says exactly this [C].
- No prior-art Lightning implementation does better locally:
  - LDK checks its manager against its monitors at load (`DangerousValue`, or a force-close; 2.1). That is the same kind of mismatched-pair check our mark gives, and it does not catch both rolled back together;
  - CLN's `data_version` detects a second writer, not an old file;
  - LND refuses only a newer schema [V].

### 3.6 Phones and flash

- **fsyncs dominate** [V Hwang et al., USENIX ATC 2024; Jeong et al., ATC 2013]:
  - a 100-byte SQLite insert in rollback mode costs 4 fsyncs on Android;
  - an F2FS fsync may write twice the blocks ext4 does;
  - ext4 journaling SQLite's journal was a known overhead.
- **Android's SQLite** uses F2FS atomic-write ioctls in DELETE mode, and WAL adds 10 to 15 % writes there [V source.android.com compatibility-wal]. Our own journal cannot use those ioctls [I].
- **Apple**: plain `fsync` neither guarantees durability nor order. `F_FULLFSYNC` does, and both our syncs already use it (`journal.md` 4) [V Apple fsync(2), C].
- **Wear is not our problem at these sizes** [I]: 1,000 member payments at step 1's 53 KB is 53 MB written, far below any flash's endurance. Latency is set by the sync count: 31 syncs a member payment (one channel) and 49 a routed payment (the host, two channels), as #302 LW-2 states them [M]; this note did not re-count how they split. Per channel side and payment, LDK makes about 8 (about 4 monitor writes × a file sync and a folder sync) and LND about 6 to 8 (3 to 4 bbolt commits × 2) [I]. So a member makes about 4 times LDK's count, and the host about 3 times (about 16 for two channels).

### 3.7 The textbook answer for our case

Hellerstein, Stonebraker and Hamilton (2007), Rosenblum and Ousterhout's LFS (1992), Ongaro (2014) and Helland's "The truth is the log" (CIDR 2015) agree [V, each read; synthesis I]:
1. **A redo-only log of small logical records**, synced before anything depends on them (the WAL rule: "log record must be flushed … before the database page"). There is no undo: one writer, nothing overwritten.
2. **A periodic checkpoint**, one atomic unit of the current state, triggered by log size against the last checkpoint.
3. **Recovery** loads the newest complete checkpoint and replays what follows, stopping at the first bad record (a torn tail).
4. **The evidence set is never compacted away.** It is carried into every checkpoint or kept in a stream compaction does not touch.
5. **Compaction rewrites** by new file, sync, folder sync, atomic rename, folder sync. Replay equivalence is checked before the switch.
6. **ARIES** (undo, compensation records, fuzzy checkpoints) serves many concurrent transactions over overwritten pages, and is not needed here.

Points 2 to 5 are #302's W2 nearly word for word. Point 1 is spec 9.2. The gap is that the build's records are whole states, not small logical records.

## 4. Four designs compared

All sizes are per member payment and per routed payment (one hop through the host, two channels), from #302's 20-payment run [M] or estimated [I]. "Retained" is what a start needs after compaction.

### 4.1 (a) #302 as designed: step 1, W2-0, W2, then W1c, W3 to W7

| | Member | Routed (host) | Basis |
|---|---|---|---|
| Written, step 1 | 53 KB | 45 KB | [M] |
| Written, step 1, with W2's rewrite amortised | ~55–70 KB | ~47–60 KB | [I]: W2 compacts at 32 MiB and 4 × the retained size R. With R of 1.4 to 1.8 MB, a rewrite of R per ~30 MiB appended adds ~5 %; where the 4 × rule binds, at most R per 3R, so +33 % |
| Written, with W1c deltas | 5.8 KB | 7.1 KB | [M], before W2's rewrite |
| Limit before W2 | ~20,200 payments (the penalty cap of 2,048 comes first) | ~23,600 routed | [M] |
| Retained after W2 | ~1.4 MB at 1,000 payments | ~0.3–1.8 MB, 4–64 members | [I, #302 §9] |
| Syncs | 31 | 49 | [M] unchanged |

- **For.**
  - Matches the textbook in W2: checkpoint, explicit evidence set, atomic switch, lineage, full-disk handling.
  - Step 1 is small, additive and fail-closed. Records stay independent.
  - It keeps the journal's existing tests: the memfs crash model (`tests/journal/test_journal_crash.c`), three fuzzers (`journal_fuzz_model`, `journal_fuzz_open`, `journal_fuzz_sealed`), the power-cut and kill program tests (`program_journal_powercut`, `program_journal_kill`), and an independent reader (`journal_crosscheck`) [C].
- **Against.**
  - Every record is still an engine's whole raw C struct.
  - No prior-art implementation persists in-memory structs: all use versioned codecs or TLV with odd/even rules (LDK, Eclair, LND) or numbered schemas (CLN, LND) [V].
  - A struct change refuses every older journal (D-jcompact-10). Step 1's layout tag makes that refusal reliable, which is the right fail-closed behaviour, but the coupling remains.
  - W1c's XOR deltas inherit that coupling and add a chain between records.
  - The host writes its payment snapshot at every batch only to carry H22's counter (`chanpart.c:1778-1792`) [C]: 224 whole payment snapshots in its 228 batches of the run, 164 of them `payment_state` records with no P-record [M].
- **Effort** [I]:
  - step 1: one PR of three commits (codec, records, W2-0);
  - W2: two PRs (pure compactor; switch and start rule), the larger part being crash and rollback tests;
  - W1c: one PR.

### 4.2 (b) Typed small change records plus checkpoints

What spec 9.2 already describes [C]: each P- and S-record carries its own contents. The newest checkpoint of each engine is written by W2's compaction, or every N saves.

| | Member | Routed (host) | Basis |
|---|---|---|---|
| Written | ~4–8 KB | ~6–15 KB | [I]: see below; W1c's measured 5.8 / 7.1 KB bound the information that changes |
| Written, with W2's rewrite amortised | ~4–11 KB | ~6–20 KB | [I]: the same +5 to +33 % as (a) |
| Framing floor (entry, sync mark) | ~0.8 KB | ~1.4 KB | [M]: 6.2 and 11.4 batches a payment × (57 + 69) B |
| Retained after compaction | as (a) | as (a) | The same evidence set |
| Syncs | 31 | 49 | [M] today; the floor with today's format is about 2 a batch, ~12 and ~23 [I], unless groups cover several batches |

Where the estimate comes from [I, from spec 9.2's contents]:
- S1: txids and signatures sent, plus the add's 1,366-byte onion until it is answered.
- S2: the signed own commitment (~0.4 KB) plus HTLC signatures.
- S3: the 40 B entry plus ~0.36 KB of compact penalty.
- S4: ~0.1 KB.
- P1 or P2: the invoice string (0.3 to 1 KB).
- This is LDK's and CLN's order of magnitude.

- **For.**
  - It is what every mature implementation does for payments (LND per-attempt keys, CLN rows, Eclair payment rows, LDK update steps) [V].
  - It is what our spec says.
  - Records are versionable fields, not struct bytes.
  - It needs the same W2 checkpoint, so nothing in W2 is lost.
- **Against.**
  - Every record type needs an "apply" path at load, and replay must equal the state the engine held. That is a new class of bug (LDK's #3196, an update after a monitor that already held it [V]).
  - The mitigation is a test that replays every journal the tests produce and compares with a checkpoint, and a writer self-check.
- **Effort** [I]: large.
  - Both engines' record writers and appliers, the channel part's loaders, and the equivalence tests.
  - The payment engine first, where 85 to 88 % of the bytes are.
  - Two to four PRs, each SAFE.

### 4.3 (c) SQLite, encrypted, as the store, with our mark and guard on top

In the order the analysis ranks them (revstore M1): sealing and rollback, fit, effort; then where SQLite is ahead, and then what is even.

- **Sealing and rollback** [V source, I consequence]:
  - SQLCipher and SQLite3MultipleCiphers authenticate pages with the page number only, so pages or whole files from an older copy under the same key are accepted.
  - R4 would be lost as page encryption gives it: a selective rollback becomes possible, such as a new counter page beside an old channel page.
  - Closing that means sealing each row ourselves with its (table, key, version) as associated data, and keeping a database-wide high-water mark that our mark file anchors. That is our journal's sealing, rebuilt per row inside SQLite. It is homegrown in (c) as in (a).
  - The `-wal`, `-shm` and temp files are more paired files to roll back or lose. "How To Corrupt" lists separating a database from its WAL or journal [V].
- **Fit to the core's contract** [C]:
  - The core hands over typed record batches and, at start, takes "every stored record, oldest first" (`journal.md` 1).
  - SQLite as a log store gives a log in a table, which is our journal with more code.
  - SQLite as a state store means the port interprets the core's records into rows. That moves engine knowledge out of the core, against `DESIGN.md` 3.
- **Effort** [I]: very large.
  - A new storage port, and the per-row sealing and high-water mark.
  - The start rule, mark, guard and penalty-file reconciliation, all re-done against a database.
  - The crash and rollback tests redone: the memfs crash model does not reach SQLite's file layer without a test VFS.
  - The record-to-row mapping, and the dependency review with builds for three desktops and two phone platforms.
  - Most of today's journal code and its tests would be retired.
- **Where SQLite is ahead:**
  - **Syncs per payment** [V for the rule, I for the counts]:
    - WAL with `synchronous=FULL` syncs once per commit, about 6 a member payment and 11 a routed payment at our batch counts, plus checkpoints (amortised: about 2 per 1,000 pages);
    - ours are 31 and 49 measured, and about 12 and 23 at the floor of today's format;
    - with a rollback mark appended and synced per anchored transaction, as ours is, (c) pays the same floor of about 2 per transaction. SQLite's lead is then the gap between our measured count and that floor, which nothing in our plan has yet measured or closed.
    - CLN's rollback-journal default costs 3 to 4 syncs per transaction [V Hwang et al. for the pattern], so the mode matters.
  - **Maturity:** four independent test harnesses, 100 % branch and MC/DC coverage of the core library (TH3), crash, I/O-error and power-loss tests, fuzzing, and 590 times as much test code as library code [V sqlite.org/testing.html]. Nothing of ours compares. The encryption codecs on top do not share that record [I].
  - **A bounded file** without compaction code of our own. Pages are reused; W2 gives the same, at the cost of building it.
- **Even: bytes written** [I, from the WAL format]:
  - A small change dirties 1 to 4 pages of 4 KiB, appended to the WAL with a 24-byte header each: 4 to 16.5 KB per commit.
  - The checkpoint copies each distinct page once per checkpoint (by default every 1,000 frames). Hot pages, such as a channel's row and a payment row, are updated many times between checkpoints, so the copy costs between nearly 0 and 1 × the WAL bytes.
  - That is 4 to 33 KB per commit, and **~25–360 KB per payment**, most likely ~25–100 KB. Compare (a)'s ~47–70 KB and (b)'s ~4–20 KB.
  - Wear is not a constraint for any of them (3.6).
- **Licences** [V]: SQLite is public domain; SQLCipher community is BSD-style with attribution, using OpenSSL's libcrypto (already linked); SQLite3MultipleCiphers is MIT. All are compatible with MIT.
- **Dependencies** [V size; C rule]:
  - 277,000 lines of C, which would be our largest vendored dependency (the system OpenSSL we link is larger).
  - It needs the owner's yes (storage 13).
  - Phones: Android's platform SQLite has no encryption, so we would bundle our own [I].
- **Who does it** [V]: upstream SuperScalar, CLN, Eclair, LDK Node by default, and Bitcoin Core's wallet. None of them seals the whole database with an anti-rollback mark. Upstream and CLN leave metadata in the clear.

### 4.4 (d) Keep today's journal and only stop saving empty slots

This is step 1 alone, or its "used slots only" variant (125 KB and 141 KB [M]), with no compaction.
- Member: about 110 MB at the 2,048-payment penalty cap [M].
- Host: stops at about 23,600 routed payments, which a 64-member factory passes at about 370 payments per member [M, #302 §9].
- Start memory and backup size grow without bound.
- It meets the signet run's need. It does not meet R7 (tens of thousands of routed payments), and it has no answer for an export's size.
- Effort: smallest.

### 4.5 Across phones, the tower, backups and save-before-send

| Concern | (a) #302 | (b) typed + checkpoints | (c) SQLite encrypted | (d) sparse only |
|---|---|---|---|---|
| Save durable before a message leaves (R2) | Unchanged | Unchanged | Needs `synchronous=FULL` (or EXTRA in rollback mode) [V] | Unchanged |
| Never lose a penalty (R3) | Explicit stream (W2-0, `revocation_kept`) | Same | Rows; must be kept out of every cleanup | Nothing is dropped |
| Sealing and rollback (R4, R5) | Unchanged | Unchanged | Weaker; must be rebuilt per row | Unchanged |
| Syncs per payment, member / host (phone latency) | 31 / 49 measured; floor ~12 / ~23 | Same | ~6 / ~11 without a rollback mark; ~12 / ~23 with one per anchored transaction, like ours | 31 / 49 |
| Bytes written per payment, member / host, compaction or checkpoint included | ~55–70 / ~47–60 KB | ~4–11 / ~6–20 KB | ~25–360 KB, most likely ~25–100 KB | 53 / 45 KB, no rewrite |
| Backup or export size | Retained, ~1.4 MB member | Same | Live database, but must be copied with the online backup API [V] | Grows: 53 MB per 1,000 member payments |
| Peer storage (65,531 B, Phoenix) | Too big for the host's copy at any design: secrets and penalties grow per payment | Same | Same | Same |
| Tower | Its own log (W5); unaffected | Unaffected | Unaffected | Unaffected |
| Dependencies (R9) | None new | None new | +277k lines vendored | None new |
| Effort [I] | Step 1: one PR. W2: two PRs, mostly crash and rollback tests | Large: 2 to 4 PRs on top of W2 | Very large: new port, per-row sealing, start rule against a database, tests redone, dependency review | Step 1 only |
| Bug risk [I] | New recovery code of our own: W2's switch, completion rule, lineage and reserve. The base journal is already covered by a crash model, fuzzers and power-cut tests | (a)'s, plus every record's apply path (replay must equal the saved state) | The engine is the best-tested in the field. Our layer on top is new: per-row sealing, the database high-water mark, the start rule, backups. Anti-rollback stays homegrown | Lowest: the base journal plus one codec |

### 4.6 Residual risk, and whether the comparison still favours the journal

**The homegrown parts with no outside equivalent,** and the test that covers each (from #302; none is built yet):

| Part | What it does | Test |
|---|---|---|
| W2's file switch and completion rule | Moves from F1 to F2 without a state judged "behind" | T2.3, a crash at every step under LOSE, KEEP and REORDER, including a dropped `.new` name; T2.4 rollback cases |
| The lineage | Keeps positions in older journals valid for the bundle and the penalty file | T2.5, including 40 compactions |
| The reserve file and ENOSPC handling | Lets a full journal compact | T2.10 |
| The sparse codec and its layout tag | Byte-exact snapshots, refused on any other layout | T1.1, T1.6, the writer self-check |
| (b)'s record appliers | Replay equals the state the engine held | A replay-equivalence test over every journal the tests produce (to be written) |

**What this means.** With (a) and (b), we are building a small storage engine, and its recovery code is where its bugs will be. That is the strongest argument for (c). Two things weigh against it:
- the anti-rollback layer is homegrown in every option, and in (c) it has to be rebuilt per row, which is less natural than per entry;
- the journal's base (scan, torn tail, sealing) already exists with a crash model, three fuzzers and power-cut tests.

So (c) would trade our compaction code for a new sealing layer, not remove our own recovery code.

**Does the fair comparison still favour the journal?**
- **Yes, on three grounds:** sealing and rollback, fit to the core's contract, and effort now.
- **No, on two:**
  - syncs per payment, where SQLite is ahead of our measured count and even with our floor;
  - the maturity of the engine, where SQLite is far ahead.
- **Even on bytes.**

A reader who weights phone latency or the bug risk of new recovery code above sealing could reasonably choose (c). This note does not choose it, and does not refuse it: it is **deferred**, with the triggers in D-storeprior-1.

## 5. Verdict

**#302 is the properly engineered architecture, right with changes.** Its compaction is the textbook checkpoint-plus-log design. Its explicit evidence set is what LND's revocation log and our CH-19 need. Its file switch and lineage are more careful than anything in the prior art about rollback, which is our extra requirement. What the prior art shows is wrong is not the journal but the record.

**Changes, in order of value:**
1. **Payment records per payment, small** [the biggest win; (b) for the payment engine].
   - The payment snapshot is 85 to 88 % of the bytes [M], and no implementation saves payment state whole [V].
   - Write P1 to P12 with their own contents, as spec 9.2 and 9.3 say. Keep the engine's whole state only in W2's checkpoint.
2. **The host's H22 counter as its own record.**
   - The host saves its payment snapshot at every batch only because H22's guard counts the engine's `seq` (`chanpart.c:1778-1792`) [C].
   - An 8-byte counter record, or the counter in the batch's existing record, removes most of the host's 164 `payment_state` snapshots per 20 routed payments (21 MB of its 33 MB) [M].
   - This can come before change 1 and is small.
3. **A versioned snapshot encoding before any phone build, before any restore on another device, and before any non-test network** (D-jcompact-10; revstore M5).
   - Raw structs are not portable. A journal written on one ABI or compiler (alignment, padding, a 32-bit target) is refused on another: with step 1's tag it fails closed, but the person cannot restore.
   - Padding bytes are sealed into the records too. `chanpart.c`'s `memcmp` of the payment snapshot can therefore see a difference that is only padding. That costs at most an extra save, but it is not a sound equality.
   - The channel snapshot can stay whole per save, as Eclair's does, once it is a versioned codec with (version, minimum reader) and TLV odd/even, as LDK's is.
   - This replaces the layout tag, which then only guards old journals.
4. **Drop W1c (XOR deltas).** Changes 1 to 3 give the same order of bytes without chaining records to raw struct bytes. Wear is not a constraint at these sizes (3.6).
5. **A sync budget alongside the byte budget.**
   - 31 syncs a member payment are about 4 times LDK's count for one channel; 49 for the host's two channels are about 3 times [M, I] (3.6).
   - This is the metric on which SQLite is ahead (4.3).
   - The levers already exist: group syncing (`journal.md` 4), and one mark-file entry per group.
   - Measure on a phone before changing anything (#302 §13 already lists it).
6. **Keep the evidence stream per revocation, not per HTLC per commitment.**
   - Eclair's per-commitment HTLC rows reached about 250 million [V]. CLN's per-HTLC range form is the compact one [V].
   - Our `revocation_kept` is per revocation with compact signed penalties, which is fine.
   - When the host's own penalties (`channel.md` 10.4) land, store per-HTLC data CLN's way.

**Is step 1 safe to build now, whatever the long-term answer?** Yes.
- It changes no rule, keeps records independent, refuses any foreign layout (H3's fix), and self-checks before each save.
- It is needed now: the host stops at 649 routed payments today [M].
- **What is thrown away** (revstore M4), once change 3 lands:
  - The sparse encoder, the layout tag, its generator and its CI check stop being written. W2's checkpoints are then written in the versioned encoding.
  - What stays is a reader for journals written by step 1, kept until each such journal has been rewritten by a W2 compaction. On test networks it could instead be dropped and such journals refused, which is closed.
  - W2-0 (S3's field 22) survives as a typed field.
  - So most of step 1, an estimated few hundred lines of codec and generator plus their tests [I], is legacy within a few PRs.
- **Why build it anyway:** the host stops at 649 routed payments today [M], step 1 is one PR, and the versioned encoding with per-payment records is several SAFE PRs. Building only change 2 (the H22 counter) first would leave the host at about 1,800 routed payments (11.9 MB of the 33.1 MB in the run is not `payment_state` [M], about 594 KB a routed payment) and members at 617 KB a payment. Not enough.
- If (c) were chosen, all of step 1 but its lesson would be thrown away.

**What to build, in order:**
1. Step 1 with W2-0 (as #302's `JOURNAL-STEP1.md` 6).
2. Change 2, the H22 counter: small.
3. W2.
4. Change 1, payment records, with the replay-equivalence test.
5. Change 3, the versioned encoding, before any phone build or restore on another device.
6. W3 to W7 as #302 plans.
7. W1c dropped.

## 6. Process: why nobody saw that a save writes everything

**What happened** [C, from the history]:
1. `spec/journal.md` 9.2 (SL2-A5d, 2026-12-08) gave each channel and payment record small contents: "S3: the `(n, secret)` entry of the penalty record; the penalty ladders …".
2. The channel part was built the next day (SL2-E1a, `143a729d`). Its comment says "the saved state is the engine's gz_che_persist_t as bytes" (`chanpart.c`), with field numbers left to open point 3. The record's type became a label on a whole snapshot. The stand-in was never marked as one and had no trigger to revisit it.
3. `spec/journal.md` 4 had estimated that "the journal writes kilobytes per user action". No test ever checked that estimate.
4. #285 doubled the payment struct to 129,272 bytes. Review rev285a saw it (L-2: "about 0.5 to 0.8 MB of journal per payment per side … I found no compaction"). It was graded Low, "fine for signet and the milestone. Revisit before phones", under D-s5p3-6.
5. Under the build-forward workflow, quick reads look for Highs only (the owner's workflow rule of 2026-12-08). A resource cost is never a High until it stops something.
6. PR #300 measured the limits by running to them: 649 routed payments.
7. The design of the store had no prior-art section. A five-minute look at LND's revocation-log migration (#6347, a 747 KB to 28 KB per-state lesson) or Eclair's `htlc_infos` cleaner would have put a number on our records.

**Rules that would have caught it** (proposals, for the owner):
- **P-1. A write budget per payment, checked in CI.** It waits for #300, which is still open.
  - `program_resource_pay` (#300) asserts bytes written per member payment and per routed payment, and syncs per payment.
  - The test is the one source of the figures. `spec/journal.md` 7 quotes it rather than keeping a second table.
  - #300's ratchets fail at 1.5 × the recorded figure. That would have caught #285's doubling, but not growth of up to 50 % at a time, so use about 1.2 × for bytes.
  - A PR that raises a figure must say why in its body.
  - Start at step 1's ratchets (64 KB and 56 KB, T1.5) and the measured 31 / 49 syncs. Lower them as changes 1 and 2 land.
  - Cost: one assertion block in an existing test, run in PR CI when `core/`, `ports/storage` or `program/` change.
- **P-2. A record size table.** Every journal record type gets a maximum encoded size in `spec/journal.md` 9. A unit test saves each type from a full engine and asserts the size. A record above 4 KB, or one holding an engine's whole state, needs a line in the spec saying so and why. That would have flagged SL2-E1a on its first day. W2's checkpoint record holds an engine's whole state by design and is named as the exemption.
- **P-3. A prior-art section in every storage, protocol or money design.**
  - At least two mature implementations, each pinned by version or commit.
  - What they write, what they keep, and how they fail.
  - How ours differs, and why.
  - Reviewers ask for it as a Medium finding when it is missing.
  - A docs check could look for a heading `## Prior art` in new files under `docs/design-*` whose name or lane is SAFE [I: a simple grep in the existing docs checks].
- **P-4. Stand-ins are marked.** A build that stores or sends something other than what the spec says carries a marker, as `[MILESTONE-ONLY]` does, naming the spec line and the trigger to revisit. `tools/check-milestone-marks.py` already shows the pattern.
- **P-5. Grading resource findings.** A finding that puts a stated product goal (thousands of payments, phones, 64 members) out of reach within 10 times of the goal is at least Medium, and gets a register row with a test that measures it. rev285a L-2 would then have been Medium with a ratchet.

## 7. What this note does not settle

- **Phone fsync latency** was not measured. No published figure for current UFS phones was found [V gap]. The sync budget (change 5) waits on a measurement.
- **The (b) sizes are estimates** from spec 9.2's contents and W1c's measurement. The first payment-record PR should measure them with P-1's test.
- **Per-HTLC evidence for the host's own penalties** (`channel.md` 10.4) is not designed. The CLN interval form is the prior art to start from.
- **A host copy in peer storage**: no design fits 65,531 bytes once secrets and penalties grow per payment. That stays with the backup specification (`journal.md` open point 4).

## 8. Decisions

- `[OPTIONS] D-storeprior-1 The long-term store — the designer prescribes no format; DESIGN.md 9 says "an append-only journal of typed records with periodic snapshots"; prior art uses rows or keyed records in SQLite, bbolt or a KV store, plus checkpoints — options: (a) #302 as designed; (b) typed small records plus W2's checkpoints; (c) SQLite encrypted under our mark; (d) sparse snapshots only — choice: (a)'s step 1 and W2, then (b) for the payment engine, then a versioned snapshot encoding (sections 4, 5). (c) is deferred, not refused: it is not shown better for us. It loses on sealing and rollback (page MACs without a version, so per-row sealing would be rebuilt above it), on fit to the core's record contract, and on effort now. It wins on syncs per payment and on the maturity of its engine, and it is even on bytes (revstore M1 to M3). (d) is not enough for 64 members — revisit if W2's crash tests find a class SQLite solves and we do not, if a phone measurement shows syncs dominate and group syncing cannot reach SQLite's count, or if W2's recovery code shows a bug rate that its tests did not catch.`
- `[OPTIONS] D-storeprior-2 Build step 1 now — options: build now; wait for (b) — choice: build now with W2-0. It is additive, fail-closed and independent, and the host stops at 649 routed payments today. It is justified by urgency and low cost. Most of it becomes a legacy reader once the versioned encoding lands; W2-0 survives (revstore M4) — revisit if the owner chooses (c), or if the versioned encoding can land before a signet run needs more than 649 routed payments.`
- `[DEVIATION] D-storeprior-3 Drop W1c (XOR deltas) from #302's plan — #302 D-jcompact-1 and D-jcompact-12 plan deltas for wear — options: keep W1c; replace it with per-payment records and the H22 counter record — choice: replace. No prior art chains whole-struct deltas, wear is not a constraint at 53 KB a payment, and typed records give the same bytes with versionable fields — revisit if typed payment records are measured above 15 KB a payment.`
- `[OPTIONS] D-storeprior-4 The host's per-batch payment snapshot — chanpart.c saves the whole payment state at every host batch because H22's guard counts seq — options: keep; write seq as its own small record; put seq in the batch's existing record — choice: its own small record, anchored as today. It removes most of the host's snapshots while H22 reads the same number. It is a SAFE change of the H22 guard's input and needs its own review — revisit if H22's guard needs more than the counter.`
- `[UNCLEAR] D-storeprior-5 Raw C structs as records (D-jcompact-10) — no prior-art implementation persists in-memory structs; all use versioned codecs or TLV with odd/even rules (LDK, Eclair, LND) or numbered schemas (CLN, LND) — options: keep for test networks with step 1's layout tag; a versioned encoding now; a versioned encoding before any non-test network; before any phone build or restore on another device — choice: the last (revstore M5, D-revstore-2). Raw structs are not portable across ABIs and compilers, and phones and portable backups are in scope (R7, R8). It is a gate, no longer "revisit at the next struct change" — revisit if exports are declared tied to one device.`
- `[OPTIONS] D-storeprior-6 Evidence kept per revoked state — ours: secret plus signed penalties, about 400 B a revocation; LDK about 40 B + 51 B/HTLC, LND about 60 B + 19–58 B/HTLC, CLN nothing per state, all with a shachain — options: keep signed penalties; keep only secrets and rebuild penalties — choice: keep them. Random host secrets follow the designer (1143/34), and signed penalties serve the locked watcher and option C's tower. When the host's own penalties land, store per-HTLC data in CLN's interval form, not per commitment (Eclair's 250 M-row lesson) — revisit when channel.md 10.4 is designed.`
- `[OPTIONS] D-storeprior-7 Process rules P-1 to P-5 — options: none; the CI write budget only; all five — choice: P-1, P-2 and P-3 now (small, mechanical), P-4 and P-5 for the owner — revisit after the next storage or protocol design that uses them.`

## 9. Sources

Read on 2026-12-17. Clones were shallow, at the tag, read only.

| Source | Pin | What was read |
|---|---|---|
| LDK, github.com/lightningdevkit/rust-lightning | v0.2.9, `cef9b40f0507ead1633473c4b42b52d06d291c35` | `lightning/src/chain/{channelmonitor,chainmonitor,mod}.rs`, `ln/{channel,channelmanager,chan_utils,our_peer_storage}.rs`, `util/{persist,ser_macros}.rs`, `lightning-persister/src/fs_store.rs`, CHANGELOG.md; discussion #3050; ldk-node `main` (`builder.rs`, `src/io/vss_store.rs`); docs.rs vss-client 0.3.1 |
| LND, github.com/lightningnetwork/lnd | v0.21.8-beta, `59dd7908b33710b511c960d848ecb24c47916c3a` | `channeldb/{channel,revocation_log,forwarding_package,invoices,db,meta}.go`, `channeldb/migration30`, `shachain/`, `payments/db/kv_store.go`, `kvdb/`, `htlcswitch/link.go`, `chanbackup/`, `lncfg/db.go`, `docs/{safety,recovery}.md`, release notes; PR #6347; issues #3703, #6737, #8461, #10207, #10680, #11816; lndinit `docs/data-migration.md` |
| Core Lightning, github.com/ElementsProject/lightning | v26.12.1, `5022ec69fb1e6e288924717ce12d306c5b25779f` | `wallet/{migrations,wallet,db}.c`, `db/{exec,db_sqlite3,db_postgres}.c`, `lightningd/{peer_htlcs,channel_control,plugin_hook,io_loop_with_timers}.c`, `channeld/channeld.c`, `plugins/autoclean.c`, `doc/beginners-guide/backup-and-recovery/advanced-db-backup.md`; docs.corelightning.org (hook-db_write, delpay, delforward, delinvoice, recovery); release v0.10.2 |
| Eclair, github.com/ACINQ/eclair | v0.14.9, `685cea541fbb7a0699610d25afd6a6eb6d52eb51` | `eclair-core/src/main/scala/fr/acinq/eclair/db/{Databases,FileBackupHandler}.scala`, `db/sqlite/SqliteChannelsDb.scala`, `db/pg/{PgChannelsDb,PgUtils}.scala`, `db/jdbc/JdbcUtils.scala`, `channel/fsm/{Channel,CommonHandlers,CommonFundingHandlers}.scala`, `channel/{Commitments,Helpers}.scala`, `wire/internal/channel/`, `resources/reference.conf`, codec fixtures; PR #2705; release notes v0.10.0 |
| lightning-kmp | v1.14.1, `4d9eb47fe332bcf9069c335253a3821dc39e9fdb` | `modules/core/src/commonMain/kotlin/fr/acinq/lightning/serialization/channel/Encryption.kt` |
| Upstream SuperScalar | `50f7fa13` | `src/persist.c`, `src/persist_crypto.c` |
| SQLite | 3.55.0 docs and amalgamation | wal.html, pragma.html, fileformat2.html, atomiccommit.html, howtocorrupt.html, copyright.html, lpc2019 briefing |
| SQLCipher | 4.22.0 community | zetetic.net design, API and licence pages; `sqlcipher.c` (`sqlcipher_page_hmac`) |
| SQLite3MultipleCiphers | 2.8.0 | README, cipher_chacha20 docs, `cipher_chacha20.c` |
| SQLite SEE | current | sqlite.org/see readme |
| PostgreSQL | 19 docs | runtime-config-wal; wiki Fsync_Errors |
| Raft | paper; Ongaro thesis 2014 | §7; §5.1.2, §5.4 |
| Fowler | 2005 | "Event Sourcing" |
| Kafka | Confluent mirror of the design docs | log compaction |
| LMDB, bbolt, LevelDB, RocksDB | mdb.master `lmdb.h`; bbolt README; LevelDB `doc/impl.md`; RocksDB wiki | as cited |
| Bitcoin Core | master; release notes 0.21.0, 30.0 | `src/dbwrapper.cpp`, `src/txdb.cpp`, `src/wallet/{sqlite,walletdb}.cpp`, `doc/managing-wallets.md` |
| Papers | — | Pillai et al., OSDI 2014; Brandenburger et al., LCM, DSN 2017; Matetic et al., ROTE, USENIX Security 2017 (abstract); Hellerstein, Stonebraker and Hamilton 2007; Rosenblum and Ousterhout 1992; Helland, CIDR 2015; Jeong et al., ATC 2013 (abstract); Hwang et al., ATC 2024; Won et al., FAST 2018 (abstract) |
| Platforms | — | developer.android.com SQLite package summary; source.android.com keystore implementer reference and compatibility-wal; Apple Platform Security (Secure Enclave); Apple fsync(2) |
| The designer | delvingbitcoin.org/raw | 1143/1, 1143/16, 1143/26, 1143/34, 1242/1 (raw; local copies' SHA-256 equal to live, 2026-12-17) |
| Gazpacho | `main` `9d67a820`; branch `journal-compaction` `444f399b` | `docs/DESIGN.md` 4, 9; `spec/journal.md` 1–7, 9.2, 9.3, 13; `spec/storage-encryption.md` 5, 6, 7, 10, 13; `spec/channel.md` 116, 211, CN-D3; `spec/exit.md` CH-19, CH-OP-3; `core/node/chanpart.c`; commit `143a729d`; `JOURNAL-COMPACTION.md`, `JOURNAL-STEP1.md`; reviews revjca, rev285a |
