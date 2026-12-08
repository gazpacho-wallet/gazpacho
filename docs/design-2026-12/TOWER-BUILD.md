# The key-less watchtower: how we build it, in pieces

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 1, 2026-12-08. **Proposed, for review. Nothing here is built.** Lane of this document: SAFE (docs only; it plans the tower's blob logic and a program that broadcasts, and it proposes spec edits). It edits no specification and no other note; section 3 lists the spec edits it asks for, each as a piece of its own.

**What this note is.** A build plan, in the style of `DESIGN-2-BUILD.md`, for the tower that `spec/watchtower.md` specifies (draft 2, merged in #145). The owner approved the key-less tower, a public one run by the project and self-hosted ones run by anyone (2026-12-06; `WATCHTOWER.md` 2), the backup design option C (register row 151; `BACKUPS.md`), and its shipping before Slice 2 (row 152). Row 176 (proposed) packages it as a non-root unit with a per-network configuration. Row 204 (the owner's call) and the Slice 2 plan's S2-D1 (b) put the hard line at **Slice 2's signet milestone**: Slice 2's code proceeds in parallel, and no balance above `UNPROTECTED_MAX` is held before a tower or an off-device copy acknowledges it. This note plans for that line.

## Contents

- [0. Sources, pins and marks](#0-sources-pins-and-marks)
- [1. What we are building](#1-what-we-are-building)
- [2. What exists already, and what is new](#2-what-exists-already-and-what-is-new)
- [3. The spec edits still owed](#3-the-spec-edits-still-owed)
- [4. Pieces, dependencies, lanes and tests](#4-pieces-dependencies-lanes-and-tests)
- [5. What Slice 2 needs from the tower](#5-what-slice-2-needs-from-the-tower)
- [6. Regtest scenarios](#6-regtest-scenarios)
- [7. Mutants](#7-mutants)
- [8. Classification against the designer, the docs and upstream](#8-classification-against-the-designer-the-docs-and-upstream)
- [9. Decisions, tagged](#9-decisions-tagged)
- [10. Questions for the owner](#10-questions-for-the-owner)
- [11. Adversarial self-review](#11-adversarial-self-review)
- [12. What this note did not check](#12-what-this-note-did-not-check)

## 0. Sources, pins and marks

**Authority** (owner, 2026-12-06; `SOURCES.md`): the designer's own posts first. superscalar.win, upstream code and other wallets are evidence only.

| Source | Route | Read |
|---|---|---|
| Designer, design post with pseudo-Spilman leaves | `delvingbitcoin.org/raw/1242/1` | First-hand (copy fetched 2026-12-07); searched for tower, watch, poison, burn; lines 149 to 266 (old-state poisoning), 436 to 446 (Poon-Dryja inside the leaf) read |
| Designer, UX notes | `delvingbitcoin.org/raw/1242/2` | First-hand, fetched 2026-12-08; the only tower sentence and the "account limit" passage read verbatim; the last ~8,400 characters came back summarised only |
| Designer, inversion of the timeout default | `delvingbitcoin.org/raw/1143/26` | First-hand, whole post (21 lines) |
| Designer, wide leaves and the burn transaction | `delvingbitcoin.org/raw/1143/16` | First-hand, lines 258 to 292 |
| Designer, first design post | `delvingbitcoin.org/raw/1143/1` | Searched for watch and tower: no hit |
| superscalar.win | Local copy of 2026-12-06: `#deep-dives/watchtower`, `#extensions/pseudo-spilman-leaves`, `#research/research-horizon`, `#context/roadmap`, `#deep-dives/security-model` | The tower page in full; the others at their tower passages |
| Upstream | `8144225309/SuperScalar` at our pin `50f7fa13`: `src/watchtower.c`, `docs/watchtower-trustless-schema.md`, `tools/deploy/superscalar-watchtower.service` | The schema note's first 140 lines, the unit in full, `watchtower.c`'s send and bump functions |
| Our specs on `main` (`68f9b13`) | `spec/watchtower.md` (draft 2), `spec/channel.md` (draft 1.2), `spec/messages.md`, `spec/transport.md`, `spec/PROTOCOL.md` | Sections cited |
| Our notes | `DESIGN-2-BUILD.md` (#158, merged), `BACKUPS.md`, `WATCHTOWER.md`, `THREAT-MODEL-2.md`; `docs/SLICE-2-PLAN.md` on branch `slice2-plan` (**PR #157, open, not on `main`**) | As cited |
| The decisions register | rows 106, 135, 151, 152, 155, 156, 176, 178, 204, 209, 221, 222 | Read 2026-12-08 |
| Our code on `main` (`68f9b13`) | `ports/net/`, `ports/chain/`, `ports/storage/`, `ports/api/session.c` | At the lines cited |

**Marks:** **[Q]** quoted from the named source (at most 15 words); **[C]** read in code at the cited file and line; **[S]** our spec at the cited section; **[R]** computed here, to be fixed by a vector or a test; **[I]** our inference; **[P]** proposed here.

**Names.** Pieces of this note carry the prefix `TB-`. `wt:` cites `spec/watchtower.md` (so `wt:WT-1` is its open point WT-1, `wt:WT-T1` its test). `d2:` cites `DESIGN-2-BUILD.md` (so `d2:WT-1` is that note's spec edit to `watchtower.md`, and `d2:TW1` its tower piece). `SL2-` cites the Slice 2 plan. `WTB-n` are this note's decisions.

## 1. What we are building

### 1.1 In one paragraph

A program, `gazpacho-tower`, that a member's wallet reaches over BOLT 8 (`wt` 3.1). It accepts encrypted **state blobs** (one per revoked host commitment, `wt` 2.1, 2.2) and **backup blobs** (`wt` 2.4), acknowledges each with a signature only once it is on disk (`wt` 5), answers liveness questions (`wt` 6), follows the chain and the mempool through a full node its operator runs (`wt` 4.1), and when a revoked commitment appears, decrypts the blob keyed to it, checks each ladder and broadcasts the rungs on the schedule the rungs' own relative locks allow (`wt` 4.2, 4.3). It holds no key of anyone's coins: its only key is its own identity key (`wt` 1). The member's side, the **tower client**, builds, sends, journals, re-sends, checks and reads back those blobs, and holds updates above `UNPROTECTED_MAX` until a counting copy acknowledges (`wt` 5, 7.2; `exit.md` CH-20).

### 1.2 The three deployments, one binary

| Deployment | Who runs it | Counts for CH-20? | Source |
|---|---|---|---|
| The project's public tower | The Gazpacho project | Yes, unless the person or the wallet marks it as run by the member's host (WTB-17) | `wt` 8 [S]; `WATCHTOWER.md` 2 item 4 |
| Another public tower | Anyone, added by `pubkey@host:port` | Yes, unless keyed by the host or marked as the host's | `wt` 7.2, 8 [S] |
| A self-hosted tower | The person, on an always-on machine | Yes | `wt` 8 [S] |

A host MAY run the same binary for its own penalties against members' revoked commitments (`wt` 7.3). The person's own always-on keyed node is not a tower and is out of scope (`wt` 8).

### 1.3 What the tower does not do in 1.0.0

From `wt` 12, unchanged: no renewal, no claiming, no sweeping, no child bumps, no member commitment, no payouts at E unless the owner answers question 3 of `DESIGN-2-BUILD` 5.3 with (b) (then piece TB-X1, after the milestone), no kind-3 old-leaf-state response (1.1.0).

## 2. What exists already, and what is new

| Need | What we have | Reuse? |
|---|---|---|
| BOLT 8 handshake and encryption | `ports/net/noise.h:80-113` [C]: initiator and responder acts, `gz_noise_remote_static` | Yes, unchanged |
| Accepting connections, handshake budget | `ports/net/peers.h:4` "The host listens and accepts" [C]; `max_handshakes` at `:46` [C] | Yes; the tower is a listener like the host |
| BOLT 1 framing, `init`, ping | `ports/net/lnmsg.h:38-54` [C] | Yes |
| Messages above 65,535 bytes | `ports/net/envelope.h:20-23` [C]: `GZ_ENV_PART_DATA 65000u`, `GZ_ENV_MAX_WHOLE 1048576u`; `gz_env_write_part` at `:101`, reassembly at `:155-167` | Yes: a state blob is up to 68,608 bytes (WTB-3) |
| BIP 340 tagged hashes | `gz_env_tagged_hash`, `ports/net/envelope.h:106` [C] | Yes |
| Tower tags registered | `spec/PROTOCOL.md:286-294` [S]: `gazpacho/tower-session` to `gazpacho/tower-backup-locator` | Yes; two new tags for WTB-5 (E3) |
| ChaCha20-Poly1305 | libsodium is already a dependency of `ports/storage/crypto` (`sc_core.c:196` [C], XChaCha); `crypto_aead_chacha20poly1305_ietf_*` is the RFC 8439 variant `wt` 2.1 names | Yes, a new caller of an existing library |
| Mainnet refusal | `ports/chain/chainw.c:305` [C] "refuses mainnet"; `ports/api/session.c:376` [C] | Pattern reused |
| Chain: every txid of every block, and the mempool | **None.** Our chain port speaks Esplora (`ports/chain/esplora.c:8`, `:1197` [C]) and watches named txids and outpoints only (`ports/chain/watch.h:53-60` [C]) | **New**: a full-node port (TB-P1, WTB-1) |
| Durable blob store, acknowledge after sync | The journal is "ONE FILE PER NODE, ONE WRITER" (`ports/storage/journal.h:13` [C]), with an injectable OS table for crash tests (`:10`) | **New** store; the journal's crash discipline and OS-table pattern reused (WTB-2) |
| Tower protocol, blob codec, ladder scheduler, client | None (`grep -ril tower` over our C finds only the vendored `core/superscalar/`) [C] | **New** |
| Packaging | None | **New** (TB-P5, row 176) |

## 3. The spec edits still owed

`wt` 15 lists what #145 left open. Three of them block code; two are new here.

| # | Edit | Where | Blocks | Piece |
|---|---|---|---|---|
| E1 | **`wt:WT-1`**: the tower's message type, each message of `wt` 3.2 as a record table, the envelope's parts for messages above 65,535 bytes (WTB-3), the network check, registration in `PROTOCOL.md` 10 and `messages.md`. Candidate type: **47999** (0xbb7f), derived as 52791 was (`messages.md:140` [S]) from `SHA256("gazpacho tower message")` = `bb7e…`, OR 0x8001 [R]; to be checked against the bLIP 2 registry as 52791 was (`messages.md:142`) | `messages.md`, `PROTOCOL.md` 10, `watchtower.md` 3 | TB-L5, TB-P3, TB-M1 | TB-S1 |
| E2 | **`wt:WT-2`**: the derivation path of `backup_root` in `docs/notes/keys.md` (it has no entry today [C: no hit for `backup_root` in `docs/notes/keys.md`]), apart from every factory, contribution and revocation branch | `docs/notes/keys.md` | TB-M3 | TB-S2 |
| E3 | **The factory backup blob** (WTB-5): `d2:JR-1`'s contents (every payout of the payout path, the distribution transaction, each with its anchor-only child, and the member's leaf transaction) in a backup blob of their own, written once when the factory goes live, under a locator `TH("gazpacho/tower-factory-backup-locator", backup_root ‖ tower_key ‖ ref)[0..16]` and key `TH("gazpacho/tower-factory-backup-key", …)`; and CH-20 counting: above the cap a factory counts as copied at a tower only once this blob is acknowledged too. This is `d2:WT-1`'s storage half; its publishing half stays TB-X1 | `watchtower.md` 2.4, 5; `PROTOCOL.md` 8.2 (two tags) | TB-M4 (`d2:TW1`) | TB-S2 |
| E4 | **`wt:WT-5`**: attention codes `no_live_tower`, `tower_behind`, `tower_lost_data`; the tower setting (add, remove, mark as the host's); the strip's tower state | `local-api.md` | TB-M6 | TB-S3 |
| E5 | **Reorgs** (WTB-20): `wt` 4 says nothing about a trigger or a second stage that is reorganised out. Add: c and s are read from the active chain at every block; an armed blob stays armed until each ladder's outpoint is spent B deep; a rung already sent is resent after a reorg | `watchtower.md` 4.3 | TB-L4 | TB-S4 |
| E6 | **`wt:WT-3` for 1.0.0**: the public tower's `max_blob` (at least 68,608 bytes, `channel.md:468` [S]), `max_blobs_per_session`, `max_retention`, rate limits (WTB-10) | `watchtower.md` 11; the public tower's configuration | TB-P5 | TB-S4 |
| E7 | **Vectors** (`wt` 16 "Vectors"): locator, key and blob for a test txid; backup and factory-backup locators and keys for a test `backup_root` and two tower keys; every signed digest; a ladder's locks. Before freezing, the txid byte order is checked against the draft's reference implementation (`wt` 14 UNCLEAR, WTB-18) | `tools/spec-vectors.py`; `watchtower.md` 16 | TB-L1, TB-L2, TB-L6 | TB-S5 |

`d2:S4` carries `d2:WT-1` (the payouts as the row-151 backup); E3 is the same edit, made precise. If `d2:S4` lands first, TB-S2 only adds the locator, the tags and the counting rule.

## 4. Pieces, dependencies, lanes and tests

Each piece is at most about half a day, ends in one draft PR, and names its lane (the project's lane rules: SAFE for the tower's blob logic, anything that broadcasts, the journal and storage; FAST for packaging, API plumbing and test tools). Tests are outcome tests: amounts to the satoshi, txids, who can spend, which bytes a tower returns.

### 4.1 Specs

| # | Piece | Lane | Depends on | Checks |
|---|---|---|---|---|
| **TB-S1** | E1: message type and record tables, parts above 65,535 bytes | SAFE (docs, rule-changing) | this note reviewed | spec checks; record tables written so that TB-L5's tests are generated from them |
| **TB-S2** | E2, E3: `backup_root` path; the factory backup blob and its counting rule | SAFE (docs) | this note; `d2:S4` (or carries its `d2:WT-1`) | spec checks; check-tags after the two new tags |
| **TB-S3** | E4: attention codes and the tower setting | FAST (docs, API) | TB-S1 | spec checks |
| **TB-S4** | E5, E6: reorgs; the public tower's limits | SAFE (docs) | this note | spec checks |
| **TB-S5** | E7: vectors in `tools/spec-vectors.py`, after the byte-order check (WTB-18): W1 locator, key and blob; W2 backup locators and keys (two tower keys); W3 factory-backup locator and key; W4 `stored`, `checked`, `tower_status` digests and signatures; W5 session, store, query, extend and delete digests; W6 a ladder's locks for given `send_by_delta`, A and R | SAFE | TB-S1, TB-S2 | the vectors are the test |

### 4.2 The tower library, `core/tower/` (pure: no sockets, no files, no clock)

| # | Piece | Lane | Depends on | Tests |
|---|---|---|---|---|
| **TB-L1** | Blob crypto: locator, key, ChaCha20-Poly1305 with the zero nonce (`wt` 2.1); backup and factory-backup locators and keys (`wt` 2.4, E3) | SAFE | TB-S5 (vectors) | W1 to W3 byte for byte; a blob decrypted under another txid's key fails authentication; two towers' keys for the same channel and counter differ |
| **TB-L2** | State-blob plaintext: canonical build (member) and parse (tower); kinds 0 to 3; padding to `state_blob_size`; a 1.0.0 builder refuses kind 3; a parser ignores unknown kinds | SAFE | TB-L1 | build then parse gives the ladders back byte for byte; a plaintext one byte over `state_blob_size` refused; kind 3 ignored by the tower, refused by the member's builder; `fuzz_tower_blob` (THREAT-MODEL-2 matrix, T row "blob parser fuzzer") |
| **TB-L3** | The record checks of `wt` 4.2: header first and version 1; every rung spends exactly `spent_txid:spent_vout`; for targets 0 and 1 `spent_txid` = T and the output exists in T; locks present and not decreasing; fees rising by at least the incremental relay fee times size, at a higher rate; one input, one output | SAFE | TB-L2 | per check, a record failing it publishes nothing while the blob's other records still publish (`wt:WT-T6`); the fee check computed from T's output value to the satoshi |
| **TB-L4** | The ladder scheduler, a state machine: inputs are "T seen in mempool", "T confirmed at c", tip, "outpoint spent by tx X at height h", reorg; outputs are "send rung k", "stop: done / `spent_by_member` / `second_stage` / `spent_by_other`". Arms on the mempool, sends rung 0 at once on confirmation at the latest, climbs at `lock_k`, resends every block, arms target-2 ladders on their HTLC txid, re-arms after a reorg (E5) | SAFE | TB-L3, TB-S4 | in the simulator: the rung sent at each height equals `⌊k·L/(R−1)⌋`'s schedule for R = 1, 2, 8 and 32; never a rung before its trigger; never a rung whose lock has not passed (mutant 6); a reorg that moves c by one block moves every later rung by one block; stop reasons asserted per spender |
| **TB-L5** | The tower's session and store engine: terms; `session_open` signature; `store` (byte-identical resend acknowledged again, a different blob under a held locator refused `different_blob`, sessions kept apart, **no cap per locator across sessions**); `extend` refuses a lower value; `delete`; expiry at `retain_until`; `backup_read` returns every kind-2 blob under a locator from every session, never a state blob; quotas; reasons 1 to 11 | SAFE | TB-L1, TB-S1 | `wt:WT-T7` (a host's 1,000 sessions under its own locator: the member's blob still stored, acknowledged, decrypted at the match), `wt:WT-T10`, `wt:WT-T11`; `backup_read` of a state blob's locator answers "none" byte for byte as for an unknown locator |
| **TB-L6** | Signed answers: `stored`, `checked`, `tower_status` under the tower's static key (x-only, BIP 340, `wt` 1); every session signature verified first | SAFE | TB-L5, TB-S5 | W4 and W5 vectors; a status over an old challenge refused by the member (`wt:WT-T9`); a check answered from a stored hash alone cannot match a fresh challenge (`wt:WT-T8`) |

### 4.3 The tower program and its ports

| # | Piece | Lane | Depends on | Tests |
|---|---|---|---|---|
| **TB-P1** | Full-node port (WTB-1): Bitcoin Core JSON-RPC over the existing HTTP client (`ports/chain/http_curl.c`), **cookie-file auth, never a password argument**; `getblockchaininfo` (refuse `main`), `getbestblockhash`, `getblock` verbosity 1 (txids) and 2 (for T's outputs), `getrawmempool` polled, `getrawtransaction` with a block hash (no `-txindex` needed), `testmempoolaccept`, `sendrawtransaction`, `submitpackage` | SAFE (it broadcasts) | — | against a regtest node: a tx in a block and one in the mempool each reported once; a mainnet node refused at start (`wt:WT-T23`); a node 3 blocks behind reported as behind |
| **TB-P2** | The tower's durable store (WTB-2): append-only segment files, an entry check per entry, sync before any acknowledgement, an index rebuilt at start, expired blobs compacted away; every OS call through a table so a test can crash at each write and sync | SAFE (storage) | TB-L5 | crash at every write and sync: after restart every acknowledged blob is returned byte for byte by `check`, and no blob is acknowledged that is not; `retain_until` − 1 still returned, `retain_until` + 1 gone |
| **TB-P3** | The server: BOLT 8 listener on `ports/net`, the static key read from a key file the program creates (mode 0600) at first start, messages through the envelope's parts, dispatch to TB-L5 and TB-L6, rate limits per connection and per address (`wt` 11), refuses to run as root and on mainnet | SAFE (the tower's blob logic) | TB-L5, TB-L6, TB-P2, TB-S1 | two members and a stranger: the stranger is refused `check` and `status` with a bad session signature; a burst above the rate limit gets `rate_limited`, never a dropped acknowledged blob; uid 0 refused |
| **TB-P4** | The watch loop: every txid of every new block and every new mempool txid looked up by locator; on a match TB-L3 and TB-L4; sends through TB-P1; the armed state written to TB-P2 so a restart continues; a broadcast log kept until `retain_until` (`wt` 4.3) | SAFE (it broadcasts) | TB-L4, TB-P1, TB-P2, TB-P3 | TWR-1 to TWR-6 (section 6) |
| **TB-P5** | Packaging (row 176, WTB-8): `gazpacho-tower@.service`, a template instance per network (`@signet`, `@testnet4`, `@regtest`), a dedicated non-root user, a configuration file per network and a state directory per network, both outside the program's install directory; `NoNewPrivileges`, `ProtectSystem=strict`, `ProtectHome`, `PrivateTmp`, `ReadWritePaths` only its state, an empty `CapabilityBoundingSet`, `RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX`, `MemoryDenyWriteExecute`; no secret on the command line or in the environment (the node's cookie path and the key file path are in the configuration) | FAST | TB-P3 | `systemd-analyze verify` and `security` on the unit (a threshold in the test); a config naming `main` refused at start; the unit's `User=` is not root; two instances (signet, regtest) run side by side with separate state |

### 4.4 The member's tower client

| # | Piece | Lane | Depends on | Tests |
|---|---|---|---|---|
| **TB-M1** | Client protocol: one random session key per tower and factory, journaled (`wt` 3.1); terms checked (network, `max_blob` ≥ `state_blob_size`, `max_retention`); `store`, `extend`, `check`, `status`; acknowledgements verified and journaled with the blob's hash; resend with backoff until acknowledged (`wt` 5) | SAFE (journal) | TB-L1, TB-L6, TB-S1 | a tower acknowledging with a bad signature: no acknowledgement journaled, the state not counted; a refused blob: the state not counted at that tower; a resend is byte-identical (journal compared) |
| **TB-M2** | State blobs at revocation: the channel's part is **SL2-B7** (Slice 2 plan, track B). This piece is only the glue: SL2-B7's ladders through TB-L2 into TB-M1, in the batch `channel.md` 9.4 S3 names | SAFE | TB-M1, SL2-B7 | the blob rebuilt from the penalty file equals the stored bytes (`wt` 2.2 "rebuilt byte for byte") |
| **TB-M3** | Backup blobs: `backup_root` (E2); per-tower, per-channel counter; the counter **and the ciphertext** journaled in one batch before sending (`wt` 2.4, A-L1); no write for a pre-restore channel; the restore reader (from i = 0 until 8 consecutive locators are missing, at every known tower). The merge and the completeness rule are **SL2-B8**'s | SAFE (keys, journal, backups) | TB-L1, TB-M1, TB-S2 | `wt:WT-T21`; a crash between build and acknowledgement resends the journaled ciphertext byte for byte; `backup_root` signs nothing (a test that no signing call ever receives it, E2) |
| **TB-M4** | **`d2:TW1`**: the factory backup blob (E3) with `d2:JR-1`'s `payouts_held` and the member's leaf transaction, written in the batch that makes the factory live (`d2:J1`), sent to every tower; above the cap the factory counts as copied only when it is acknowledged | SAFE (backups) | TB-M3, TB-S2, `d2:J1` | RD2-13 (`DESIGN-2-BUILD` 4.2): restore from the 24 words and the tower's blob before E; at E the channel and spare payouts pay exactly 100,000 + 100,000; with the blob withheld, nothing above `UNPROTECTED_MAX` was ever credited |
| **TB-M5** | Counting and liveness: counting copies (`wt` 7.2: not the host's node key, not a key the host announced, not marked as the host's); CH-20 (b) hold integrated with the channel engine's L9 (`channel.md` 11.1); status checks at least every quarter of the watch interval and daily, one random `check` each time; `no_live_tower`; `retain_until` extended while the channel output is unspent, past E (D2B-13); `watch_by` ≤ earliest `retain_until` − 144 | SAFE (the safety rule) | TB-M1, TB-M3, SL2-B6b | `wt:WT-T8`, `T9`, `T13`, `T14`, `T16`, `T22`; a tower keyed by the host's node key never lifts the cap |
| **TB-M6** | The local API and screens: the tower setting, the strip's tower state, the codes of E4 | FAST | TB-S3, TB-M5 | each state of `wt` 6 shown with its last-live time; removing the default tower works and leaves the cap of CH-20 (a) |

### 4.5 Tests, tooling and the optional piece

| # | Piece | Lane | Depends on | Tests |
|---|---|---|---|---|
| **TB-T0** | Regtest fixture (WTB-7): a Python builder of `channel.md`-shaped commitments, HTLC transactions and penalty ladders from test keys (4.3's scripts, 10.3's rungs), uploading through `gz-tower-client` (a small test tool over TB-M1). Lets the tower be proven **before** the channel engine exists | FAST (test tool) | TB-M1 | its own rungs accepted by `testmempoolaccept` at the right heights |
| **TB-T1** | Regtest TWR-1 to TWR-6 on the fixture | SAFE | TB-P4, TB-T0 | section 6 |
| **TB-T2** | Regtest TWR-7 to TWR-12 (store, liveness, quotas, restore) | SAFE | TB-T1, TB-M3, TB-M5 | section 6 |
| **TB-T3** | TWR-13 and TWR-14 with the real programs (member offline, host publishes a revoked state, the tower answers) once SL2-B7 and the channel engine exist; RD2-13 with TB-M4 | SAFE | TB-T1, SL2-B7, SL2-D1, TB-M4 | section 6 |
| **TB-T4** | Mutants of every changed line (section 7) in `tools/mutate-tower.py`, with the apply check | SAFE | each code piece | section 7 |
| **TB-T5** | EXP-12 (THREAT-MODEL-2:461): every trigger the tower holds, fired early on regtest, leaves every member's oracle amount unchanged | SAFE | TB-T1 (and TB-X1 if built) | THREAT-MODEL-2 EXP-12 |
| **TB-X1** | **Optional, only if the owner answers `DESIGN-2-BUILD` question 3 with (b)**: payouts published by the tower (`d2:WT-1`, D2B-12): a new blob kind triggered by height ≥ E with the spent output unspent, each payout with its anchor-only child | SAFE | TB-P4, TB-T5, owner | RD2-1 to RD2-3 with every member's device off: each payout script receives exactly the `DESIGN-2-BUILD` 1.4 amounts |

### 4.6 Order and critical path

```
TB-S1 ─┬─ TB-L5 ─ TB-L6 ─ TB-P3 ─┐
TB-S5 ─┴─ TB-L1 ─ TB-L2 ─ TB-L3 ─ TB-L4 ─┐
                     TB-P1 ──────────────┼─ TB-P4 ─ TB-T1 ─ TB-T2 ─┐
                     TB-P2 ──────────────┘                         │
TB-M1 ─ TB-M3 ─ TB-M4 (d2:TW1; needs d2:J1) ─ TB-M5 ──────────────┼─ TB-T3 ─ signet milestone (SN-1, SN-3)
TB-S2 ─┘          TB-M2 (needs SL2-B7) ───────────────────────────┘
TB-S3 ─ TB-M6;  TB-S4 ─ TB-L4, TB-P5;  TB-T0 after TB-M1;  TB-T4, TB-T5 alongside;  TB-X1 after the owner's answer
```

**Critical path to the signet milestone:** TB-S1 → TB-L1 → TB-L2 → TB-L3 → TB-L4 → TB-P4 → TB-T1, with TB-L5 → TB-L6 → TB-P3 and TB-P1, TB-P2 in parallel, then TB-M1 → TB-M3 → TB-M4 → TB-M5 → TB-T3. Two outside dependencies sit on it: `d2:J1` (for TB-M4) and SL2-B7 with the channel engine (for TB-M2 and TB-T3). Everything up to TB-T2 needs neither, so the tower itself can be proven on regtest before Slice 2's channel engine exists.

**Size.** 5 spec pieces, 6 library pieces, 5 program pieces, 6 client pieces, 6 test pieces, 1 optional: **28 pieces, 29 with TB-X1**, about 14 working days for one builder, about 6 to 7 with three in parallel [I].

## 5. What Slice 2 needs from the tower

| Slice 2 need | Source | Pieces | Before |
|---|---|---|---|
| A counting copy that holds every penalty ladder of every revoked state (state blobs) | `wt` 2.2; `channel.md` 11.1; SL2-B7 | TB-L1, TB-L2, TB-M1, TB-M2, TB-P3, TB-P2 | any balance above `UNPROTECTED_MAX` (row 151) |
| The penalty record entries (backup blobs) | `wt` 2.4; CH-19 | TB-M3 | the same |
| **`d2:JR-1`'s `payouts_held` and the leaf transaction** (`d2:TW1`) | `DESIGN-2-BUILD` 3.4 JR-1 and 4.1 ("listed here as TW1") | TB-S2 (E3), TB-M4 | the same; RD2-13 |
| Answering a revoked state while the member is off, before and after E | `wt` 4; D2B-13, row 222 | TB-L3, TB-L4, TB-P1, TB-P4; retention past E in TB-M5 | the signet milestone (S2-D1 (b), row 204) |
| Liveness shown and the cap enforced | `wt` 6, 7.2; CH-20 (b) | TB-L6, TB-M5, TB-M6 | the same |
| `wt:WT-1`: message type, records, vectors (#145 owed) | `wt` 15 | TB-S1, TB-S5 | any code |
| `wt:WT-2`: `backup_root` path (#145 owed) | `wt` 15 | TB-S2 | TB-M3 |
| `wt:WT-5`: attention codes (#145 owed) | `wt` 15 | TB-S3, TB-M6 | the milestone's screens |
| The vectors still owed by #145 | `wt` 16 "Vectors"; `channel.md` V-CH-11 | TB-S5 | TB-L1, TB-L6 |
| Row 178: no new credit without a watcher or a registered tower | SL2-A4 | TB-M1 (a registered tower is one with an open session and live status) | SL2-A4's test R2-14 |
| The tower publishing payouts at E (`d2:WT-1` publishing half) | D2B-12, row 221, owner question 3 | TB-X1 | **not** the milestone (the Slice 2 plan "does not rely on the tower publishing payouts", 9 item 7) |

**What the milestone does not need:** kind 3, paid tiers, tower discovery (`wt:WT-4`), Tor transport (SHOULD in `wt` 9; recorded under blanks below), TB-X1.

## 6. Regtest scenarios

Every scenario: the Slice 1.5 harness (regtest, two `bitcoind` nodes as two operators, `GZ_BITCOIN_BIN`), `gazpacho-tower` run as its own process on the node the host does not use (the designer's "uncorrelated" uptime, point 18 of section 8), a chain ledger that accounts every satoshi of the channel output, fee rate 0.1 sat/vB for everything the harness funds. TWR-1 to TWR-12 use TB-T0's fixture; TWR-13 and TWR-14 the real programs. Amounts below are "to the satoshi", computed from the rungs' own bytes.

| # | Scenario | Asserts | `wt` test |
|---|---|---|---|
| **TWR-1** | **Member offline, host publishes a revoked state, the tower answers.** Two payment outputs on the revoked commitment; the member's process is killed before the host broadcasts | the tower's `to_local` and both payment-output penalties confirm; the member's `payout_script` receives each swept value less that rung's fee; the host's `to_local` gets nothing; no member process ran between the broadcast and the burial | WT-T1 |
| **TWR-2** | The host's HTLC transaction wins a payment output | the target-2 ladder confirms against its fixed txid; the member receives that output less the second-stage rung's fee | WT-T2 |
| **TWR-3** | Trigger first in the mempool | rung 0 of every target-0 and target-1 ladder is in the block that confirms T or earlier | WT-T3 |
| **TWR-4** | A tower patched to send the top rung first | the node refuses it until `lock_top`; rung 0 confirms; the member receives the swept value less rung 0's fee | WT-T4 |
| **TWR-5** | The climb, blocks kept full by the harness | rung k accepted no earlier than `lock_k`; the confirmed rung is the first whose rate clears the block | WT-T5 |
| **TWR-6** | A blob with one bad record (wrong outpoint; decreasing locks) | nothing from that record is sent; the other records' penalties confirm with TWR-1's amounts | WT-T6 |
| **TWR-7** | The host opens 1,000 sessions storing under its own commitment's locator, then publishes it | the member's blob is acknowledged, decrypted and answered with TWR-1's amounts | WT-T7 |
| **TWR-8** | The tower process is killed at every write and sync of a store, and at each step of a ladder | every acknowledged blob survives; a ladder in flight continues after restart from the chain; amounts as TWR-1 | — (TB-P2, TB-P4) |
| **TWR-9** | The tower's node stops following; a tower that kept only hashes | not live within one status interval; `check` fails on a fresh challenge; every blob of the session resent | WT-T8, WT-T9 |
| **TWR-10** | A reorg of the block holding T by one block, then by two | every rung is resent; the schedule follows the new c; amounts as TWR-1 | E5 (new) |
| **TWR-11** | A tower withholds the last two backup blobs; a second tower holds them | with one tower: `restored_channel_at_risk`; with both: `restored_channel_closing` | WT-T19, WT-T20, WT-T21 |
| **TWR-12** | Quotas, sizes, a lowered `extend`, bad session signatures, `backup_read` of a state locator | each refused with its reason; "none" for the state locator | WT-T10, WT-T11 |
| **TWR-13** | **The real programs: member offline, host publishes a revoked state, the tower answers.** Host and member `gazpacho-test` processes; one payment each way above `UNPROTECTED_MAX` (held until the tower acknowledges); the member is killed; the host publishes the commitment before the last payment | as TWR-1 with real channel bytes; the member's balance before the theft attempt is at most what the penalties pay it | WT-T1, WT-T13 |
| **TWR-14** | The same after E (design 2: the channel output still unspent at E) | the tower still answers; the member receives the channel output less the penalty fees; RD2-8 with the device off | RD2-8, D2B-13 |
| **RD2-13** | Device lost before E, host gone after D2-5, restore from the 24 words and the tower | as `DESIGN-2-BUILD` 4.2 | — (`d2:TW1`) |

## 7. Mutants

Each must be killed by a test above; `tools/mutate-tower.py` lists them and the apply check confirms each still applies (TB-T4).

1. Locator from the txid in display order instead of internal order (TB-L1 vectors).
2. Key `SHA256(T)` → `SHA256(locator)` (W1; the tower could decrypt before a breach).
3. Backup key derivation without `tower_key` (TB-L1: two towers' keys equal).
4. `different_blob` not refused: the later store replaces the earlier (TB-L5).
5. A cap per locator across sessions added (TWR-7).
6. Scheduler sends rung k before `lock_k` (TB-L4; TWR-4 shows the node refusing it, the unit test catches the attempt).
7. Scheduler stops after the first rung is sent instead of when the outpoint is spent B deep (TWR-5).
8. No resend every block (TWR-5 with an evicting harness).
9. Target-2 ladders not armed on their HTLC txid (TWR-2).
10. Mempool trigger ignored (TWR-3).
11. Record check "spends exactly the named outpoint" removed (TWR-6).
12. Lock order check `<` → `<=` (TB-L3 boundary).
13. Acknowledgement before sync (TWR-8).
14. `extend` lowering `retain_until` accepted (TWR-12).
15. `backup_read` returns a state blob (TWR-12).
16. Session signature not checked on `check` (TWR-12).
17. Network check removed: a mainnet node accepted (TB-P1).
18. Member counts a refused blob as written (TB-M1).
19. Member counts a host-keyed tower as a counting copy (TB-M5).
20. Member counts a state with only the state blob acknowledged, not the backup blob (`wt:WT-T14`).
21. Member's status check accepts a tip more than 2 blocks behind (TWR-9).
22. Backup counter journaled without the ciphertext (TB-M3 crash test).
23. Factory backup blob left out of the counting rule (RD2-13).
24. Reorg not handled: c kept from the first confirmation (TWR-10).

## 8. Classification against the designer, the docs and upstream

MATCH: we do what the source says. DEVIATION: we do otherwise (deliberately with the decision, or by accident). GAP: the source describes something we have no plan for. CONFLICT: one of our decisions contradicts the source. Points 25 to 31 are among our own documents, counted apart.

| # | Source position (route, quote) | Ours | Class | Code |
|---|---|---|---|---|
| 1 | Key-less: "holds no spending keys and no secrets" (`#deep-dives/watchtower`) [Q] | `wt` 1: no key of any coin; MUST NOT accept keys, nonces, partial signatures | MATCH | now (TB-L5 refuses; TB-P3) |
| 2 | "the worst it can do is fail to act" (`#deep-dives/watchtower`) [Q] | `wt` 1, plus relative locks so it cannot skip the ladder | MATCH | now (TB-L4) |
| 3 | "a client can run several independent watchtowers; only one needs to be alive" (`#deep-dives/watchtower`) [Q] | `wt` 7.1: SHOULD use two operators; one acknowledgement suffices | MATCH | now (TB-M1, TB-M5) |
| 4 | "surfaces a liveness signal" (`#deep-dives/watchtower`) [Q] | `wt` 6: signed tip, blob count, challenge over the bytes | MATCH (stronger) | now (TB-L6, TB-M5) |
| 5 | Responses registered "as part of the same signing ceremony — there is no separate trip" (`#deep-dives/watchtower`) [Q] | A separate connection to a tower the host does not control, after the host's revocation; above the cap the update waits for it (`channel.md` 11.1) | DEVIATION, deliberate (WTB-13) | none |
| 6 | "always one step behind the live state" (`#deep-dives/watchtower`) [Q] | One state blob per revoked state, sent at revocation (`wt` 2.2) | MATCH | now |
| 7 | Revoked inner-channel commitment → penalty (`#deep-dives/watchtower`, table row 1) | Targets 0, 1, 2 (`wt` 2.2; `channel.md` 10.3) | MATCH | now |
| 8 | Stale leaf state → "redistributes the L-stock to the leaf's clients" (`#deep-dives/watchtower`); designer: burn (1143/16:266), poisoning (1242/1:202) | No leaf advances in 1.0.0; kind 3 reserved (`wt` 2.3) | GAP for 1.0.0, deliberate (1.1.0; `wt:WT-7`) | later (1.1.0) |
| 9 | Stale interior DW state → "The newer state (which wins the DW race)" (`#deep-dives/watchtower`) | No DW layers in 1.0.0 (decision 9; advanceless tree) | DEVIATION, deliberate | none |
| 10 | Force-close on the client's commitment → "pre-signed sweep of the client's own output" (`#deep-dives/watchtower`) | A tower cannot sweep the member's outputs (`wt` 12) | DEVIATION, deliberate (WTB-12) | none |
| 11 | Standalone on "separate hardware" is "the important case for self-custody" (`#deep-dives/watchtower`) [Q] | `wt` 8: self-hosted and public towers; the default is the project's | MATCH | now (TB-P5) |
| 12 | "can run embedded with the LSP" (`#deep-dives/watchtower`) [Q] | A host's tower acts but never counts (`wt` 7.2) | MATCH, with a trust gap when one operator runs both host and default tower | WTB-17 (CRITICAL) |
| 13 | A factory tower must "Manage fee-bumping for all these transactions" (`#research/research-horizon`) [Q]; upstream bumps by CPFP "funded from wt->wallet" (`src/watchtower.c:22-23`) [C] | A tower holds no coins and never adds a child; the fee is inside the time-locked ladder (`wt` 10; CH-17) | DEVIATION, deliberate (WTB-11); its safety rests on the ladders, which row 209 has not settled (WTB-4, CRITICAL) | now (TB-L4 handles 1 to 32 rungs) |
| 14 | "Encrypted breach-remedy delivery to independent watchtower operators" (`#context/roadmap`) [Q] | BOLT 13's locator and encryption (`wt` 2.1) | MATCH | now (TB-L1) |
| 15 | "Payment-for-service model (watchtower earns a portion of recovered funds)" (`#context/roadmap`) [Q] | Free with quotas; every output pays the member (`wt` 1, 14) | DEVIATION, deliberate (WTB-14) | none |
| 16 | "Multi-tower redundancy" (`#context/roadmap`) [Q] | `wt` 7 | MATCH | now |
| 17 | "Client comes online once/month" is safe (`#deep-dives/security-model`) [Q] | Something must run every W − B − A − M blocks (121 on signet; `exit.md` 4.3); rows 106, 156 | CONFLICT, existing (Slice 2 plan point 25); **closed only when the tower runs** | now (this plan) |
| 18 | Designer: "watchtowers with uptime uncorrelated with" the LN node (1242/2) [Q], said of the **LSP's** towers | `wt` 4.1 SHOULD for every tower, `wt` 7.3 for the host | MATCH (extended to members' towers) | deployment (section 6; TB-P5's notes) |
| 19 | Designer: Poon-Dryja "ensure that the LSP publishes its ***latest***" (1242/1:442) [Q] | Revoked states stay valid until the channel output is spent, past E (D2B-13); retention and `extend` past E (`wt` 2.5) | MATCH | now (TB-M5) |
| 20 | Designer: the LSP "***must*** initiate the unilateral exit itself, *and* pay" (1143/26:18) [Q] | Every tower transaction pays from the cheater's value (`wt` 10) | MATCH | now |
| 21 | "recover **without** the LSP" (`#how-it-works/client-recovery`, quoted in `BACKUPS.md` 3) | Backup blobs read by locator, no host involved (`wt` 2.4) | MATCH | now (TB-M3) |
| 22 | Upstream: the LSP writes the tower's database; the tower reads plaintext responses (`docs/watchtower-trustless-schema.md`, "LSP writes") [C] | The member uploads encrypted blobs; the host learns nothing from an honest tower (`wt` 9) | DEVIATION from upstream, deliberate | none |
| 23 | Upstream unit runs as `User=superscalar` with `ProtectSystem=strict` [C: `tools/deploy/superscalar-watchtower.service`] | Same, plus no secret on the command line (upstream passes `--rpcpassword`); mainnet refused (upstream allows it with `--i-accept-the-risk`) | MATCH on non-root (row 176); DEVIATION on secrets and mainnet, deliberate (the project's rule: no secret as an argument or variable; mainnet refused) | now (TB-P5) |
| 24 | BOLT 13 draft: per-appointment `to_self_delay` as evidence (`wt` 3.3) | No timing accountability; locks carry the schedule (`wt` 14) | DEVIATION, deliberate (existing) | none |
| 25 | — | `WATCHTOWER.md` 4: payouts "Not stored" in 1.0.0, pending EXP-12; `d2:JR-1` and `d2:WT-1`: the tower holds them as the row-151 backup | **CONFLICT, internal** (WTB-6) | spec now (TB-S2) |
| 26 | — | `wt` 3.2 sends a state blob of up to 68,608 bytes in one message; `messages.md:132`: at most 65,535 | **GAP, internal** (WTB-3) | spec now (TB-S1) |
| 27 | — | `wt` 2.4's backup plaintext has no room for `d2:JR-1`'s contents | **GAP, internal** (WTB-5) | spec now (TB-S2) |
| 28 | — | `wt` 4 silent on reorgs | **GAP, internal** (WTB-20) | spec now (TB-S4), code TB-L4 |
| 29 | — | `wt` 13 and row 152: the tower ships "before Slice 2"; row 204 and S2-D1 (b): in parallel, before the signet milestone | **CONFLICT, internal**, existing, the owner's call (row 204); this plan follows (b) as briefed | none |
| 30 | — | Penalty ladders (CH-17; `channel.md` 10.3) against owner decision 3 (row 209) | **CONFLICT, internal**, existing, the owner's call (WTB-4) | Slice 2 |
| 31 | — | THREAT-MODEL-2 T-1 to T-7: "NOT PLANNED" or "UNKNOWN" (`THREAT-MODEL-2.md:138-144`), all "before Slice 2" or "before mainnet" | **GAP, internal**, closed by this plan's pieces (T-1: TB-M1 sessions; T-2: TB-M5; T-3: TB-M5, TWR-11; T-4: TB-T5; T-5, T-7: TB-L5, E6; T-6: WTB-4) | now |

**Counts.** Against the designer, the docs and upstream (1 to 24): **MATCH 14** (1, 2, 3, 4, 6, 7, 11, 12, 14, 16, 18, 19, 20, 21), **DEVIATION 8** (5, 9, 10, 13, 15, 22, 23, 24; point 23 counted once, as DEVIATION, its non-root half matching row 176), **GAP 1** (8), **CONFLICT 1** (17). Point 12 is MATCH with a CRITICAL decision attached (WTB-17); point 13 is a DEVIATION with a CRITICAL dependency (WTB-4). Among our own documents (25 to 31): **CONFLICT 3** (25, 29, 30), **GAP 4** (26, 27, 28, 31).

**Trustlessness, specifically.** Three places where a member could end up relying on the host in a way the docs say it should not: (i) the default tower and the host run by one operator (point 12, WTB-17); (ii) a single-rung penalty that only the host's fee-market behaviour decides (point 13, WTB-4); (iii) a restored member on a new device, whose completeness rests on "at least one honest copy" (`BACKUPS.md` 5 item 3) — already fail-closed (`at_risk`) by `wt` 2.4 and A-H1, nothing new owed.

## 9. Decisions, tagged

Each in the form `[KIND] title — designer/docs position (route, quote) — our position (spec or code) — options — recommendation and reasoning — revisit`, with when code must change.

- **WTB-1** `[OPTIONS] The tower's chain source — wt 4.1: "a full node it runs or controls"; upstream: bitcoind RPC with --rpcuser/--rpcpassword on the command line (superscalar-watchtower.service) — ours: only an Esplora port that watches named txids (ports/chain/watch.h:53-60) — options: (a) Bitcoin Core JSON-RPC with cookie auth, mempool by polling getrawmempool; (b) ZMQ rawtx/hashblock; (c) an Esplora server over our own node — recommend (a): one dependency the operator already runs, no new library, cookie auth keeps the secret off the command line (the project's rule), polling every few seconds is far inside the watch interval; (b) can be added later for latency — revisit if mempool polling misses triggers on a busy mempool. Code: now (TB-P1).`
- **WTB-2** `[OPTIONS] The tower's durable store — wt 5: acknowledge only after durable storage — ours: the journal is one file per node, one writer (ports/storage/journal.h:13), sized for a wallet — options: (a) the node journal with new record types; (b) a store of the tower's own, append-only segments with entry checks and sync marks, the journal's OS-table pattern for crash tests; (c) SQLite (as upstream) — recommend (b): a public tower holds gigabytes and expires blobs, which the journal's whole-file scan and no-delete design do not fit; (c) adds a dependency — revisit if (b)'s crash tests find a class the journal already solved. Code: now (TB-P2).`
- **WTB-3** `[OPTIONS] Messages above 65,535 bytes — BOLT 1/8 and messages.md:132: at most 65,535 bytes — ours: wt 3.2 puts a state blob of up to 68,608 bytes (channel.md:468, R_rungs = 8) in one store — options: (a) the envelope's parts (ports/net/envelope.h:20-23, up to 1 MiB); (b) cap state_blob_size below one message (R_rungs ≤ 7 or fewer payment outputs); (c) several blobs per locator — recommend (a): code exists and is tested, keeps R_rungs and the HTLC limit independent of the transport; (c) breaks wt 2.1's one plaintext per trigger — revisit never. Code: now (TB-S1, TB-P3, TB-M1).`
- **WTB-4** `[CRITICAL] A key-less tower can raise a penalty's fee only through its ladder — docs: a factory tower must "Manage fee-bumping" (#research/research-horizon); upstream bumps from its own wallet (src/watchtower.c:22-29) — ours: wt 10, no coins and no child; CH-17 ladders; row 209 (owner's call) and the Slice 2 plan's Q2 have not settled ladders, and until answered Slice 2 builds one rung per penalty (SL2-B6b) — options: (a) ladders (Q2 (a)); (d) one rung at a multiplied rate; (e) SIGHASH_ALL|ANYONECANPAY penalties the tower funds (the tower would hold coins) — recommend build the tower for 1 to 32 rungs now (the format and scheduler do not change with the answer), and ask the owner to answer row 209 with (a) before the signet milestone: with one rung, a fee spike while the member is away is a loss the tower cannot prevent — revisit at the owner's answer. Code: now (TB-L3, TB-L4 accept any rung count); the member's rung count is SL2-B6c's.`
- **WTB-5** `[OPTIONS] Where d2:JR-1's payouts and leaf transaction live at a tower — DESIGN-2-BUILD JR-1: "the same contents go to the default tower as a backup blob"; BACKUPS.md 8 [UNCLEAR] recommends extending the copy to every signed tree and payout — ours: wt 2.4's backup plaintext holds the penalty record only — options: (a) inside every per-revocation backup blob; (b) one factory backup blob per factory and tower, written once at Live, own locator and key, counted for CH-20; (c) the folder copy only — recommend (b): the contents never change, so one blob, checked by the random check of wt 6 like any other; (a) multiplies a few kilobytes by every payment; (c) leaves the phone-only member without the default copy — revisit if a tower loses that one blob in practice (then (a) for the newest blob only). Code: now (TB-S2, TB-M4).`
- **WTB-6** `[CONFLICT, internal] Payouts at the tower — WATCHTOWER.md 4 and 7: not stored in 1.0.0, "the safe choice", pending EXP-12 (threat T-4); DESIGN-2-BUILD JR-1, WT-1, D2B-12 (row 221): stored as the row-151 backup, and published if the owner answers question 3 with (b) — options: store and publish; store only; neither — recommend store only now (WTB-5): stored in a backup blob a tower cannot act on, T-4's early-broadcast grief does not arise, and the payouts' lock time E makes an early broadcast invalid anyway; publish only as TB-X1 after EXP-12 (TB-T5) and the owner's answer — revisit at the owner's answer to question 3. Code: TB-M4 now; TB-X1 later. WATCHTOWER.md 4 needs a one-line correction in TB-S2.`
- **WTB-7** `[OPTIONS] Proving the tower before the channel engine — none from the designer — ours: SL2-B7 and the channel engine are Slice 2 track B — options: (a) wait for SL2-B7; (b) a regtest fixture that builds channel.md-shaped commitments and ladders from test keys — recommend (b) (TB-T0): the tower's critical path then needs nothing from track B; TWR-13 repeats TWR-1 with the real programs once they exist, so the fixture is never the only proof — revisit if channel.md's scripts change after the fixture is written (TWR-13 catches a mismatch). Code: now (TB-T0).`
- **WTB-8** `[OPTIONS] Packaging (row 176) — Soup's rendezvous ran as root (row 176); upstream: non-root unit, rpcpassword as an argument, mainnet with an acknowledgement — ours: none — options: (a) a systemd template unit per network, dedicated user, hardening, configuration per network, no secret in arguments or environment, refuses root and mainnet; (b) a container; (c) both — recommend (a) now, (b) when reproducible builds land (row 176's revisit) — revisit at reproducible builds. Code: now (TB-P5).`
- **WTB-9** `[UNCLEAR] The tower's message type number — wt 3.1: "a message type of their own, chosen and registered as type 52791 was" — options: a new odd custom type (candidate 47999, 0xbb7f, from SHA256("gazpacho tower message")); new kinds inside 52791's envelope — recommend the new type, as wt 3.1 says, after the bLIP 2 registry check that 52791 had (messages.md:142); the envelope's record and part code is reused either way — revisit if the registry check finds 47999 taken. Code: now (TB-S1).`
- **WTB-10** `[OPTIONS] The public tower's storage and limits — wt 2.2: every state blob padded to state_blob_size for privacy (B-L5) — ours: 68,608 bytes at R_rungs = 8, 11,264 at one rung [R, channel.md 11.2]; about two host revocations per payment [I], so 1,000 payments ≈ 137 MB (or 23 MB) per member per tower [R] — options: (a) fixed padding, generous quotas on signet; (b) size buckets (leak payment counts, wt 9); (c) a lower max_accepted_htlcs — recommend (a), with signet terms max_blob 131,072, max_blobs_per_session 20,000, max_retention 52,560 (TB-S4), measured on signet — revisit before mainnet with the measured load, and with a paid tier (wt 14). Code: now (TB-S4, TB-P5 configuration).`
- **WTB-11** `[DEVIATION] The tower holds no coins — docs: "Manage fee-bumping" (#research/research-horizon); upstream CPFP from the tower's wallet — ours: wt 10 — options: as upstream; ours — recommend ours (decided in wt 10): a tower with a wallet is a target and must be paid; penalties carry no anchor (exit.md P2) — revisit with WTB-4 if the owner chooses (e). Code: none.`
- **WTB-12** `[DEVIATION] No sweep of the member's own output — docs: the tower holds "pre-signed sweep of the client's own output" after a force-close (#deep-dives/watchtower) — ours: wt 12 — options: hold such sweeps; not — recommend not: the member's output on the host's commitment has no competing spender, so there is no deadline a tower must meet, and holding it would tell the tower the member's outputs before any breach — revisit never. Code: none.`
- **WTB-13** `[DEVIATION] A separate trip to the tower — docs: "no separate trip" — ours: channel.md 11.1, after revoke_and_ack, held above the cap — options: register through the host's ceremony; separately — recommend separately: a tower reached through the host is a tower the host can starve or watch — revisit never. Code: none beyond TB-M1.`
- **WTB-14** `[DEVIATION] No reward output — docs: tower "earns a portion of recovered funds" (#context/roadmap) — ours: wt 1, every output pays the member; free in 1.0.0 (wt 14) — options: a reward output in each rung; a paid tier; free — recommend free with quotas now; a paid tier, not a reward output, later: a reward output makes the tower an interested party in which rung confirms — revisit when the public tower's load is known. Code: none.`
- **WTB-15** `[UNCLEAR] Old leaf states (kind 3) — designer: burn (1143/16:266), poisoning (1242/1:202); docs: redistribution to "the leaf's clients" — ours: wt 2.3, exit.md open point 36 — recommend as wt 14: none in 1.0.0 — revisit at 1.1.0. Code: later (1.1.0).`
- **WTB-17** `[CRITICAL] The default tower and the host under one operator — docs: standalone operation "means a client's safety does not depend on the LSP's watchtower" (#deep-dives/watchtower) — ours: wt 7.2 excludes towers keyed by or marked as the host's; but the project runs the default public tower and, on signet, the hosts too [I] — options: (a) accept on signet, where every wallet is ours; (b) the wallet's built-in list marks the project's tower as the host's for any host the project runs, so it acts but does not count, and above the cap needs a second operator's tower or a folder; (c) the project never runs hosts on the network of its public tower — recommend (a) on signet now, written in TB-S2, and (b) before any outside user or any value (with the operator identity in the host's terms) — revisit before any public binary (row 204). Code: later (before outside users: a field in the terms and TB-M5's counting rule).`
- **WTB-18** `[UNCLEAR] Txid byte order in the locator — wt 14: internal order, to be checked against The Eye of Satoshi before vectors freeze — recommend TB-S5 makes the check part of the piece and records the result in the vector file — revisit if it differs (then follow the reference, before any tower is public). Code: TB-S5, TB-L1.`
- **WTB-20** `[GAP, internal] Reorgs — wt 4 silent — options: re-read c and s from the active chain every block; treat the first confirmation as final — recommend the first: a one-block reorg would otherwise shift a ladder's schedule against consensus and the tower would send rungs the node refuses — revisit never. Code: now (TB-S4, TB-L4; TWR-10).`

(WTB-16 was dropped while drafting: it repeated WTB-11. WTB-19, mempool polling, is folded into WTB-1.)

## 10. Questions for the owner

1. **Ladders (WTB-4, row 209).** The tower is built to send any number of pre-signed rungs. Whether penalties have more than one rung is your answer to row 209 (the Slice 2 plan's Q2). With one rung, a fee spike while the member is away can cost the member the channel. **Recommend (a): penalties keep their ladders**, answered before the signet milestone.
2. **The default tower and our own hosts (WTB-17).** On signet the project runs both. **Recommend:** accept it on signet; before any outside user, the wallet treats the project's tower as the host's for hosts the project runs, so a second, independent copy is needed above the cap.
3. **Payouts on the tower (WTB-6; `DESIGN-2-BUILD` question 3).** **Recommend:** store them now (backup only); publish them (TB-X1) only after EXP-12 and your yes.
4. **Public tower limits on signet (WTB-10).** **Recommend** `max_blob` 128 KiB, 20,000 blobs per session, a year's retention, measured before mainnet.
5. **Packaging (WTB-8, row 176, still "proposed").** **Recommend** the non-root systemd template unit per network now; a container with reproducible builds.

## 11. Adversarial self-review

Read as an adversary looking for a member loss, a trust in the host, a contradiction with an owner decision, or a test that proves nothing.

1. **"The tower answers" proven only on a fixture.** TWR-1 to TWR-12 use test-built commitments (WTB-7). Fixed: TWR-13 and TWR-14 repeat the core claim with the real programs and are on the critical path to the milestone (TB-T3), so the fixture is never the only proof.
2. **A state blob does not fit in a message.** Found while checking `channel.md` 11.2 against `messages.md:132`; it would have made every store at `R_rungs` = 8 fail, and a member would have stayed at the cap forever (fail closed, but no product). WTB-3.
3. **The counting rule for `d2:JR-1`.** The first outline sent the payouts to the tower without saying when they count; a member could have been credited above the cap with only the penalty data acknowledged, which is exactly what RD2-13 forbids. Fixed in E3 and mutant 23.
4. **Rows 151 and 152 against row 204.** This plan follows the brief (before the signet milestone) and records the internal conflict as point 29 rather than resolving it; nothing above the cap happens before the tower acknowledges, which keeps row 151 whichever way row 204 is answered.
5. **Owner decision 3 (no multiple pre-signed rates).** The plan adds no ladder; it builds a tower that can carry one if row 209 allows it (WTB-4). The single-rung risk is stated, not hidden.
6. **A tower that sends early.** Covered by consensus (relative locks, TWR-4) and by TB-T5 (EXP-12); the payouts, if ever published by the tower, are lock-timed at E.
7. **The host learns who is covered.** Only through a tower it runs or colludes with (`wt` 9); WTB-17 addresses the one case where our own deployment would create that.
8. **Secrets on the server.** The tower's static key is generated by the program into its own state directory, never passed as an argument or variable; the node is reached by cookie file. No seed or passphrase is ever on the tower.

## 12. What this note did not check

- **Nothing was built or run.** Sizes and storage figures are [R] from `channel.md` 11.2's formula; the payments-to-revocations ratio is [I].
- **1242/2** was read verbatim up to about 40,000 characters; the rest came back summarised and was not checked.
- **Upstream's tower** was read in its schema note, unit file and send functions only, as evidence.
- **The bLIP 2 registry** was not checked for 47999 (TB-S1 does it).
- **The Eye of Satoshi**'s byte order was not checked (TB-S5 does it).
- **Whether `d2:S4` has landed** was not checked beyond `main` at `68f9b13`: it has not.

**Blanks to fill (non-blocking polish).** Tor for tower traffic (`wt` 9 SHOULD; THREAT-MODEL-2 T-1); tower discovery (`wt:WT-4`); a paid tier (WTB-14); ZMQ for lower latency (WTB-1); a container (WTB-8); a tower dashboard for the operator.
