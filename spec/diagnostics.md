# Diagnostics: the diagnostic trace and diagnostic mode

Specification draft 1, 2026-12-08. **Status: not reviewed.** Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. The owner approved this plan on 2026-12-08; it is privacy-relevant, so **two independent reviews come before any code** (phase 2 builds it, section 13).

**A dated addition under the proto-spec freeze.** `spec/` is kept as the proto specs while a new set is written (owner, 2026-12-07); edits follow D2B-19's recommendation (`docs/design-2026-12/DESIGN-2-BUILD.md`): `spec/` governs today's code, and each edit is carried into the new set. This document and its companions (`local-api.md` 20.5, `storage-encryption.md` "Changes, 2026-12-08") are such an addition, dated 2026-12-08.

**Not part of the shared protocol.** Nothing here changes a message, a number or a byte on the wire. The trace is Gazpacho's local record, like the journal (`PROTOCOL.md`, documents table, `journal.md` "Not part of the shared protocol").

**Lane:** SAFE (storage, keys, the signer's and journal's boundaries).

> **LAUNCH NOTE (read before any mainnet release build).** During development diagnostic mode is **on by default in every build, on every network** (owner, 2026-12-08). The default is ONE build setting, **`GZ_DIAG_DEFAULT_ON`** (section 3.2). **At launch it flips to OFF for mainnet release builds.** The test `diag_default_report` prints the current default in every CI run, and the release check DG-T12 fails any build that would accept mainnet with the default on. Do not ship until this note is answered and removed.

## Contents

1. Owner decisions and the rules in one table
2. What the trace is, and what it is not
3. Diagnostic mode
4. Entries: the schema
5. What is recorded, by group
6. Secrets cannot leak: the allow-list
7. Storage: sealed segments, written while locked
8. The writer: never blocks, never stops the wallet
9. Reading it: the screen, the API, the command line
10. Export
11. Threat analysis
12. Comparison with the designer, the docs and our specifications
13. Build plan (phase 2)
14. Tests
15. Decisions
16. Open points

---

## 1. Owner decisions and the rules in one table

| # | Owner choice (recorded) | Date |
|---|---|---|
| DG-O1 | Everything is under diagnostic mode. There is **no always-on trace**: with the mode off nothing is recorded beyond today's ordinary program log lines | 2026-12-08, revised |
| DG-O2 | During development the mode is **on by default in every build and on every network**, so every run is fully traced; one named build setting; a prominent launch note; a test that reports the default; at launch the default flips to off for mainnet release builds | 2026-12-08 |
| DG-O3 | **Encrypted at rest**: written while the wallet is locked (the watcher keeps running), read only when it is unlocked | 2026-12-08 |
| DG-O4 | Full detail when on, amounts, txids, message fields and timings included; bounded and rotating (for example 500 MB); on the device only; exported only by the person's choice, never sent automatically | 2026-12-08 (plan) |

| # | Rule | Section |
|---|---|---|
| DG-R1 | **Write-only for the wallet.** No engine, rule, start or recovery ever reads the trace. Its loss, damage or forgery changes no decision. The journal and the activity record (`local-api.md` 19) stay the only records the wallet decides from | 2 |
| DG-R2 | **Off means off.** With the mode off, no entry is made, buffered or written; only the ordinary log lines (`local-api.md` 20.4, `GET /api/v1/logs`) are | 3 |
| DG-R3 | **An allow-list per entry type.** Each type declares exactly the fields it may write and each field's kind from a closed set (6.2). Undeclared means never written. There is no byte-string kind and no free-text kind | 6 |
| DG-R4 | **Never, at any level:** private keys, public keys, seed, words, passphrase, storage keys, nonces (secret or public), preimages, payment secrets, revocation and per-commitment secrets, partial or final signatures, raw transactions, message payload bytes, request or response bodies, session or socket tokens, journal record contents | 6.1 |
| DG-R5 | **Sealed to a key only the unlocked wallet can derive**, by a public-key construction, so the locked program and the watcher write without being able to read (7.2) | 7 |
| DG-R6 | **A public key is trusted only if authenticated**: derived in this run after an unlock, or read from a file tagged under a KB subkey. Never from an unauthenticated file. Without one, entries wait in memory (7.4) | 7.4 |
| DG-R7 | **Never blocks and never fails the wallet.** A full buffer drops entries and counts them; a writer failure turns tracing off for the run and says so; neither ever stops an engine, the journal, the watcher or a signature | 8 |
| DG-R8 | **Each action is captured once, in one place**: at the five boundaries of 13.1, never inside an engine | 5, 13 |
| DG-R9 | **Never leaves the device by itself.** No upload, no crash reporter, no host's copy, no peer storage; not in any export of `storage-encryption.md` 11 | 10 |
| DG-R10 | **Nothing on the wire.** No trace or correlation id is ever added to a message | 4.3 |

---

## 2. What the trace is, and what it is not

The trace is one entry per internal action of one program: what came in, what the engines decided and by which rule, what went out, what the chain servers, the peers, the signer and the journal answered, and how long each took. It exists so that a developer, or a person reporting a problem, can see why the program did what it did, after the fact, across processes.

| It is | It is not |
|---|---|
| A diagnostic record on the person's device, sealed under a key from the storage key | The journal (`journal.md`): the journal is the wallet's state, backed up and restored. The trace is never backed up, restored or read by the wallet (DG-R1) |
| Full detail while diagnostic mode is on | The activity record (`local-api.md` 19): that is the person's durable account of what happened, with saved copies, always kept. The trace rotates and can be erased |
| Write-only for the program | Evidence for anyone else. Proof of fault is `signing-round.md`'s, from signed messages. A trace proves nothing to a third party: its writer could write anything |
| Bounded, rotating, erasable | The ordinary log (`local-api.md` 20.4 `GET /api/v1/logs`; the program's log lines today), which is unchanged and stays as it is when the mode is off |

**Why the trace must never be an input** (DG-R1). Anyone with folder write access can delete or roll back the trace files; anyone who also holds the storage key could forge entries. The designer warns that key handling is at risk from "attempts to recover from old backups" (Delving t/1242 post 1). The wallet's decisions rest on its own journal, its anchored batches and the chain (`storage-encryption.md` 6). A rule that read the trace would make a rotating, droppable, erasable file part of the money path. So the program has no read path from the trace into the core: the only reader is the diagnostics API (9), which answers the person.

---

## 3. Diagnostic mode

### 3.1 States

| State | Recorded | Banner |
|---|---|---|
| `off` | Nothing beyond the ordinary log lines (DG-R2) | None |
| `on` | Every entry of section 5, full detail | Shown on every screen while on (3.4) |

`on` always has a **source** and an **end**:

| Source | How | Ends |
|---|---|---|
| `build_default` | The build's default is on (`GZ_DIAG_DEFAULT_ON`, 3.2) and nothing turned it off | At stop. Every start turns it on again |
| `person` | The person turned it on in Settings or by the command line (`gazpacho diag on`) | At `until` (1 h or 24 h after it was turned on), or at stop for "until restart" |
| `command_line` | The start flag `--diagnostics=on\|1h\|24h` (headless hosts) | As `person`; `on` means until restart |

**Turning off.** The person can turn the mode off at any time (Settings, `gazpacho diag off`, `--diagnostics=off`). Where the build default is on, "off" lasts **until the next start** (DG-O2: every run is traced during development); where it is off, "off" is simply the state. Turning off closes the open segment (7.3) and writes nothing more. It deletes nothing: erasing is its own action (9.2).

**The time limit, fail toward off.** A timed `on` ends at the earlier of `until` on the wall clock and the chosen duration of monotonic time since it was turned on in this run. The program checks at least every 60 s. A clock set back cannot lengthen the window within a run, and a clock set forward ends it early. At the end: the entry `diag.mode` (to `off`, reason `time_limit`) is the last entry, the segment is closed, the banner goes, an activity entry `settings_changed` is made (`local-api.md` 19).

**Where the choice is kept.** The person's choice (`off`, or `on` with `until`) is a setting saved in the journal (`local-api.md` 7.5, scope `diagnostics`) and, where KB exists, copied into the tagged key file `diag.gzk` (7.4) so the locked program and the watcher know it. At a start the program uses, in order: the command-line flag; the tagged `diag.gzk`; the build default. At unlock the journal's setting is authoritative and replaces the file's and the build default's (never a command-line flag's, which holds for its run). If the result is `off`, entries held in memory since the start are discarded unwritten (7.4).

### 3.2 The build setting `GZ_DIAG_DEFAULT_ON`

- One CMake option, `GZ_DIAG_DEFAULT_ON`, **`ON` during development** for every build type (Release, Debug, sanitizer, test builds) and every network.
- It sets one compile-time constant read by one function, `gzp_diag_default_on()`; nothing else in the code reads the option.
- `gazpacho --version` and `GET /api/v1/about` say `diagnostics_default: on|off`; `program.start` records it (5.7).
- **Launch** (see the LAUNCH NOTE): for a mainnet release build the option is `OFF`. The programs refuse mainnet today; when a build first can accept mainnet, the check DG-T12 makes `GZ_DIAG_DEFAULT_ON=ON` together with mainnet acceptance a configure error.
- `diag_default_report` (DG-T11) prints the value in every CI run, so the default is visible in every build log.

### 3.3 The command line

| Use | Form |
|---|---|
| At start (headless hosts, services) | `--diagnostics=off\|on\|1h\|24h` (`on` = until restart). Overrides the saved choice for this run only |
| While running, on the local socket (`local-api.md` 3.2) | `gazpacho diag status`, `gazpacho diag on 1h\|24h\|restart`, `gazpacho diag off` |
| Reading (unlocked only) | `gazpacho diag show [--factory ID] [--lobby ID] [--channel ID] [--component C] [--type T] [--since SEQ] [--follow]`, `gazpacho diag chain <corr>` |
| Export | `gazpacho diag export --level redacted\|full [--from T] [--to T] [filters] --out FILE` (`full` asks for the passphrase on the terminal with echo off or from `--passphrase-fd`, never an argument) |
| Erase | `gazpacho diag erase` (asks for the passphrase as above) |

These are the calls of `local-api.md` 20.5 over the local socket; nothing reads the trace files directly.

### 3.4 The banner

While the mode is on, `GET /api/v1/status` carries `diagnostics: { "on": true, "source", "until" }` (`local-api.md` 20.5), and the interface shows, on every screen, above the strip: "Diagnostic mode is on. Gazpacho is keeping a detailed record on this device, until {time | it restarts}. [Turn off]" (wording proposed). The banner is not hidden by any setting. A locked program shows it too (status while locked may carry it: it holds no amount, date of a factory, or identifier, `storage-encryption.md` 8.6 item 3). The terminal prints one fixed line at start when the mode is on: `gazpacho: diagnostic mode is on (source)`.

---

## 4. Entries: the schema

### 4.1 Encoding

- **One JSON object per line** (UTF-8, I-JSON, RFC 8259), no line breaks inside. In the sealed file each frame holds one or more lines (7.5); exports are JSON Lines.
- **Schema version** `"v": 1` in every entry. A reader refuses an entry of a version it does not know, and shows it as "from a newer version".
- **Fields in a fixed order**: the common fields (4.2), then the type's fields in the order of its declaration (5). Absent optional fields are omitted, never `null`, except the three scope ids, which are `null` when not set.
- **Values**: integers as JSON numbers (all fit in 2^53; a 64-bit counter that could exceed it is a decimal string); amounts in satoshis (`_sat`) or millisatoshis (`_msat`); times in milliseconds since 1970 UTC (`_ms`) or durations in milliseconds; txids and block hashes as 64 lowercase hex digits in display order (reversed from the order the core keeps, `action.h`); outpoints as `txid:index`; enumerations as the lowercase names the schema lists; reason codes from the program's registered code tables (6.2).

### 4.2 Common fields

| Field | Kind | Meaning |
|---|---|---|
| `v` | u8 | Schema version, 1 |
| `run` | hex | This run's random id, the same as the event stream's `run_id` (`local-api.md` 10.3) |
| `seq` | u64 | Rises by one for every entry made in this run, **assigned when the entry is made**, before it is buffered; a gap means dropped entries (8.2) |
| `t_ms` | u64 | Wall clock at the moment the entry was made |
| `mono_ms` | u64 | Monotonic milliseconds since the run started; orders entries when the wall clock jumps |
| `c` | enum | Component: `engine`, `chain`, `net`, `signer`, `journal`, `timer`, `program`, `api`, `watcher`, `diag` |
| `type` | enum | The entry type, `<component>.<name>` (section 5) |
| `corr` | u64 | Correlation id: the `seq` of the root entry of this chain of cause and effect (4.3) |
| `cause` | u64 | The `seq` of the entry that directly caused this one; omitted on a root |
| `factory`, `lobby`, `channel` | local id or `null` | The scope, as the local ids of `local-api.md` 7.3 (`fac_…`, `lob_…`, `chn_…`). Never a rules fingerprint, funding outpoint or key in these fields |
| `why` | code | A short registered reason code; omitted when the type has none |

### 4.3 Correlation

- **Roots.** An entry is a root, with `corr` equal to its own `seq`, when it records something from outside the program's own chain of decisions: a message received (`net.recv`), a chain answer or a new tip (`chain.answer`, `chain.tip`), a timer firing (`timer.fire`), an API request or command (`api.request`), a start, a lock or unlock (`program.*`), a watcher check (`watcher.check`).
- **Children.** Every other entry names its `cause` and inherits its `corr`. The node's step (`engine.event`) is caused by the root that delivered the event; each `engine.action` by that `engine.event`; the `net.send`, `chain.call`, `journal.batch`, `timer.set` or `signer.request` that carries out an action by that action; their answers by the call. So "follow this chain" (9.1) is every entry with one `corr`, drawn as a tree by `cause`.
- **Across a save.** An action that waits for its batch (`action.h`: a send waits for the saves before it) keeps its own `cause`; the `journal.confirm` that released it is named in its `after` field.
- **Across processes.** Correlation ids never cross the wire (DG-R10): adding one would change the protocol and tell peers about the trace. Entries of two processes are joined after the fact by `msg_digest` (5.3), the first 8 bytes of SHA-256 over the whole message as handed to the transport, which the sender's `net.send` and the receiver's `net.recv` both carry. The tool of DG-T1 joins them this way. [OPTIONS DG-D5]

---

## 5. What is recorded, by group

Every type below is an allow-list: these fields and no others (DG-R3). Kinds are those of 6.2. "ids" means the scope fields of 4.2. Appendix A (section 5.9) is the field registry the code's table is checked against (DG-T10).

### 5.1 Engines (`engine`): at the node's step

The boundary is the program's single delivery of an event to the node, `deliver()` in `program/executor.c:687`, which calls `gz_node_handle` (`program/executor.c:695`) and gets the action list back; and the start, `gz_node_start`. The core does no I/O (`tools/check-core-isolation.sh`), so it does not write entries: it returns, with the action list, a **step explanation** (13.1, piece DG-2) that the boundary turns into entries.

| Type | Fields |
|---|---|
| `engine.event` | ids; `event` (enum: `message`, `timer`, `chain`, `user_command`, `storage_confirmed`, `peer_connected`, and the rest of `GZ_EVENT_*`, `event.h:16`); `area` (the engine the composite routed it to: `lobby`, `sign`, `fund`, `exit`, `channel`, `discovery`, `node`); `sub` (the event's own kind: message kind name, chain report kind, command kind); `actions` (u16, how many actions the step returned); `status` (the step's `gz_status_t` name); `step_us` (u32, time in the core) |
| `engine.state` | ids; `area`; `before`, `after` (state names from the engine's declared state enumeration); `counters` (an object of the engine's **declared public counters** only: for example `seats`, `ready`, `round`, `attempt`, `height_seen`). Written only when `before` differs from `after` or a declared counter changed |
| `engine.action` | ids; `area`; `action` (enum, `GZ_ACTION_*`, `action.h:35`); `rule` (the rule id that chose it, from the engines' rule registry, for example `safety-rule C4d`, `exit W3`, `signing-round S2`, `composite R5`); `why`; then by action: SEND `peer`, `kind`, `size`; BROADCAST and BROADCAST_PACKAGE `txid` (and `child_txid`); SET_TIMER `timer`, `delay_ms`; CANCEL_TIMER `timer`; WATCH_TX `txid`, `depth`; WATCH_OUTPOINT `outpoint`, `depth`; UNWATCH `txid` or `outpoint`; SAVE `batch`, `records` (u16), `record_types` (list of u32); NOTIFY `code`; CONNECT, DISCONNECT `peer`; SET_SEATED `peer`, `seated` (bool) |
| `engine.refused` | ids; `area`; `what` (enum: `message`, `command`, `chain_report`); `kind`; `rule`; `why` (the refusal's code, for example a `round_abort` reason or a `safety-rule.md` check). One entry per refusal the step made, so "refuse the bad message" is always visible (12, point D1) |
| `engine.error` | ids; `area` (`gz_node_error_area`, `node.h:81`); `status`; `fatal` (bool) |

The step explanation is data the engines already hold (state names, the rule a branch implements). An engine that holds a secret in its state (the signing engine holds secret nonces) declares only public counters; the explanation type has no field that can hold bytes (6.2).

### 5.2 Chain (`chain`): at the chain view

The boundary is the program's chain client (`program/pchain.c`: `ask`, `submit`, `refused`, `taken`, lines 103 to 181) and the chain view's reports to the node.

| Type | Fields |
|---|---|
| `chain.call` | `server` (the server's id of `local-api.md` 20.3, never its address); `op` (enum: `tip`, `header`, `block`, `tx_status`, `outspend`, `broadcast`, `package`, `fee_estimate`, …); `subject` (a `txid`, `outpoint` or `height`, by `op`); `call` (u64, this call's number) |
| `chain.answer` | `server`; `op`; `call`; `outcome` (enum: `ok`, `not_found`, `http_error`, `timeout`, `refused`, `malformed`, `too_large`); `http` (u16, when HTTP); `latency_ms`; `size` (bytes received); by `op`: `height`, `hash`, `confirmations`, `spent_by` (txid), `fee_rate_sat_per_kvb` |
| `chain.tip` | `height`; `hash`; `servers_agreeing`; `operators`; `state` (`local-api.md` 11.2's chain states) |
| `chain.reorg` | `from_height`, `from_hash`, `to_height`, `to_hash`, `depth`, `server` |
| `chain.report` | What the chain view told the node: `report` (enum: `tx_confirmed`, `tx_unconfirmed`, `outpoint_spent`, `watch_synced`, `tip_synced`, `watch_failed`, `watch_pending`, `new_tip`, `broadcast_outcome`; `action.h` WATCHES); `txid` or `outpoint`; `confirmations`; `spent_by`; `height` |
| `chain.broadcast` | `txid`, `child_txid`; `vsize`; `fee_sat`; `rate_sat_per_kvb`; `outcome` (`gz_broadcast_outcome_t` names); `why`; `server`. Never the transaction's bytes (DG-R4: they hold signatures) |

### 5.3 Network (`net`): at the transport

The boundary is `program/net.c` (`gzp_net_send`, line 205; the receive path) and the link events.

| Type | Fields |
|---|---|
| `net.send` | ids; `peer`; `kind` (u16) and `kind_name`; `size`; `outcome` (enum: `queued`, `sent`, `no_link`, `too_large`, `failed`); `msg_digest`; then the message's **declared fields** (5.3.1) |
| `net.recv` | ids; `peer`; `kind`, `kind_name`; `size`; `outcome` (enum: `delivered`, `refused`, `duplicate`, `unknown_kind`, `too_large`, `bad_envelope`); `why`; `msg_digest`; the message's declared fields |
| `net.link` | `peer`; `event` (enum: `connecting`, `handshake_ok`, `handshake_failed`, `init_ok`, `init_refused`, `ping_late`, `closed`); `why`; `latency_ms`; on `connecting` only, `address` (the host's network address as configured; a documentation example is `tomato.example:9735`) |

`peer` is the program's peer id: the first 8 bytes of SHA-256 over the peer's 33-byte key, as 16 hex digits (`gzp_peer_id`, `program/net.c:18`), the same id today's log lines print. The key itself is never written (DG-R4).

#### 5.3.1 Declared message fields

Each message kind declares the fields its entries may carry, from `messages.md`'s definitions. The rule: **counts, numbers, stages, reasons, amounts, heights, txids and outpoints may be declared; keys, nonces, signatures, digests that are signed, and free text may not.** Examples (the full table is appendix A, built with phase 2 from `messages.md` 6 to 8 and `channel.md`):

| Message | Declared | Never |
|---|---|---|
| `lobby_status` | `stage`, `seats`, `ready`, `terms_version`, `reason` | — |
| `join`, `leave`, `unready` | `seat`, `reason` | — |
| `ready` | `seat`, `terms_version`, `payout_script` (kind `script`) | the factory key, the contribution key, the binding signature |
| `round_propose` | `round`, `attempt`, `items` (count), `payout_scripts` (count only) | every digest and key in it |
| nonce and partial-signature messages | `round`, `attempt`, `items` (count) | every nonce and partial signature |
| `round_abort` | `round`, `attempt`, `reason` | `detail` (free text from the peer; `messages.md` says "for logs only", and here it is not logged either: it could carry anything) |
| channel updates (Slice 2) | `commitment_number`, `htlc_id`, `amount_msat`, `cltv_expiry`, `fee_sat` | `payment_hash`, `payment_preimage`, `per_commitment_secret`, `per_commitment_point`, every signature and nonce |

`payment_hash` is never written although it is not a secret: it identifies a payment across nodes, and the preimage scan (DG-T2) is simpler and stronger if no 32-byte payment value appears at all. [UNCLEAR DG-D9]

### 5.4 Signer (`signer`): at the signer's call boundary

The boundary is every call into `signer/include/gazpacho/signer.h` (`gz_sg_*`, lines 200 to 260 and the rest), wrapped once in the program.

| Type | Fields |
|---|---|
| `signer.request` | ids; `call` (u64); `op` (enum by function: `host_pub`, `slot_add`, `slot_drop`, `gate_open`, `gate_close`, `seat_key`, `sign_envelope`, `sign_terms`, `sign_binding`, `round_open`, `nonce`, `partial`, `sweep`, …); `key_role` (`gz_sg_key_t` name, never the key); `kind` (the message kind for envelope signatures); `tag` (the registered tag name, `PROTOCOL.md` 8.2, for tagged signatures); `round`, `item` |
| `signer.answer` | `call`; `outcome` (`approved`, `refused`); `why` (the `gz_sg_err_t` name, for example the policy refusal); `duration_us` |

**Never the signature, the nonce, the message digest signed, or any key, public or private** (DG-R4). The kind, role and tag say what was asked; the outcome says what the signer decided.

### 5.5 Journal (`journal`): at the storage port

The boundary is the program's store (`program/store_journal.c`) and the runner's confirmation (`gz_runner_confirm`, `runner.h:189`).

| Type | Fields |
|---|---|
| `journal.batch` | `batch`; `seq_first`, `seq_last` (the journal's sequence numbers); `records` (count); `record_types` (list of u32 record types, `journal.md` 9.1); `bytes`; `anchored` (bool); `outcome` (`stored`, `failed`); `append_us`, `sync_us`, `mark_us` |
| `journal.confirm` | `batch`; `released` (how many held actions the confirmation released) |
| `journal.start` | `incarnation`; `entries`; `torn_tail_cut_bytes`; `restore_marker` (bool); `start_rule` (the outcome of `storage-encryption.md` 6.3, by name) |
| `journal.failure` | `stage` (enum: `append`, `sync`, `mark`, `guard`, `bundle`, `penalty`); `why` |

Never a record's contents (DG-R4): the types and numbers say what was saved, the activity record says why it mattered to the person.

### 5.6 Timers (`timer`)

| Type | Fields |
|---|---|
| `timer.set` | ids; `timer` (u64); `area`; `delay_ms`; `due_ms` |
| `timer.cancel` | ids; `timer`; `area` |
| `timer.fire` | ids; `timer`; `area`; `late_ms` (how late it fired) |

### 5.7 Program, API and watcher (`program`, `api`, `watcher`)

| Type | Fields |
|---|---|
| `program.start` | `version`; `commit` (build-time constant); `build_type`; `test_build` (bool); `sanitizer` (enum); `diag_default_on` (bool); `network`; `options` (the **names** of the command-line options given, never their values); `data_folder_id` (first 8 bytes of SHA-256 over the data folder's absolute path, as the socket folder's name, `storage-encryption.md` 12.2; never the path) |
| `program.previous_run` | `ended` (enum: `clean`, `no_stop_entry`, `never_unlocked_unwritten`), `run` (that run's id) (7.6) |
| `program.stop` | `why` (enum: `signal`, `api`, `fatal`, `storage_failed`, `node_stopped`); `uptime_ms` |
| `program.lock` | `outcome` (`locked`, `held`, `refused`); `why` (`local-api.md` 4.7's reasons) |
| `program.unlock` | `outcome` (`unlocked`, `wrong_passphrase`, `passphrase_not_checked`, `files_behind`, `node_stopped`); `step` (the unlock order's step, `storage-encryption.md` 8.2); `derive_ms`. Never the passphrase or anything derived from it |
| `program.settings` | `scope`; `field`; `old`, `new` (only for fields declared with a kind; every settings field of `local-api.md` 20 is declared, none is secret); `source` (`api`, `command_line`) |
| `program.recovery` | `found` (enum: `torn_tail`, `restore_marker`, `bundle_newer`, `penalty_file_short`, `setup_marker`, `node_rebuilt`); `why` |
| `api.request` | `method`; `route` (the route **template**, for example `/api/v1/lobbies/{id}/ready`, and the local ids of the path as `lobby`, `factory`); `status` (HTTP); `code` (`local-api.md` 8); `duration_ms`; `session` (the session's local number in this run, never the token or its digest); `fresh_sign_in` (bool); `via` (`http`, `socket`). Never a body, a header value or a query value |
| `watcher.check` | `height`; `watched` (count); `due` (the next action's kind); `why` |
| `watcher.publish` | `kind` (enum: `tree_step`, `anchor_child`, `fee_rung`, `penalty`); `txid`; `outcome` |

### 5.8 The trace itself (`diag`)

| Type | Fields |
|---|---|
| `diag.mode` | `on` (bool); `source`; `until_ms`; `why` (`person`, `time_limit`, `restart`, `writer_failed`) |
| `diag.segment` | `segment` (u64); `event` (`opened`, `closed`, `deleted`); `why` (`size`, `lock`, `unlock`, `stop`, `cap`, `age`, `erase`) |
| `diag.dropped` | `count`; `seq_first`; `seq_last` |
| `diag.key` | `event` (`derived`, `file_written`, `file_refused`, `file_replaced`); `why` |
| `diag.export` | `level`; `entries`; `from_ms`, `to_ms`; `filters` (names and local ids only) |

### 5.9 Appendix A: the field registry

Phase 2 adds the full registry (every type, every field, its kind, and every enumeration's values) as a machine-readable table in this section. It is written by hand here first, and the code's table is then checked against it both ways (DG-T10); neither is generated from the other. Until then sections 5.1 to 5.8 are the registry. A new field or type is a change to this document, reviewed like any rule change, and raises `v` only when an existing field changes meaning.

---

## 6. Secrets cannot leak: the allow-list

### 6.1 Never, at any level (DG-R4)

| Never written | Why it is listed even where harmless |
|---|---|
| Private keys of every kind; BIP 32 extended keys; the seed; the 24 words or any three of them in order; the passphrase; every storage key and subkey (`storage-encryption.md` 4.4), KB, the diagnostic key `dsk` | Secrets |
| Secret nonces, **and public nonces** | Owner's list says "nonces"; fail closed |
| Partial signatures **and final signatures**, of every kind (MuSig2, envelope, terms, binding, transport) | The owner's "never the signature" |
| Payment preimages, payment secrets, revocation secrets, per-commitment secrets and points, the shachain seed, the "scalars" the designer says a client retains (Delving t/1242 post 1) | Secrets, or one step from them |
| **Public keys** (host key, member keys, factory keys) | The owner's "keys"; peers are named by `peer` (5.3) |
| Raw transactions, PSBTs, message payload bytes | They carry signatures and nonces |
| Journal record contents, bundle and penalty file contents | "Journal contents", owner's list |
| Request and response bodies, header values, query values, session and socket tokens and their digests | `local-api.md` 1, 5.5 |
| Free text from peers (`round_abort.detail`, error strings, names in listings) | Cannot be allow-listed |

### 6.2 The mechanism

- **One table in the code** (`program/diag_types.h`, phase 2) declares every entry type and, for each, its fields in order with one **kind** each. The writer formats an entry only through that table; a field not in it cannot be written because there is no call that takes a field name at run time.
- **The kinds are closed**: `u8` to `u64`, `i64`, `bool`, `enum` (a named enumeration of the table), `code` (a registered reason-code table), `sat`, `msat`, `height`, `ms`, `us`, `txid`, `outpoint`, `block_hash`, `script` (at most 80 bytes, written as hex), `local_id`, `peer_id` (u64), `digest8` (8 bytes), `list_u32` (at most 64), `counters` (a declared set of named u64s), `const_str` (a string from a compile-time table: versions, names). **There is no kind for arbitrary bytes or arbitrary text.** A string in an entry is always from a compile-time table.
- **Size**: an entry is at most 4 KiB; a longer one is cut at a field boundary and marked `"cut": true`.
- **What the mechanism does not stop**: code passing a secret into a field of a 32-byte kind (a secret nonce handed over as a `txid`). That is a bug the table cannot see. It is what the secret scan (DG-T2) catches, on every PR that touches a boundary, and the reason the scan is a required CI check.

### 6.3 The secret scan

DG-T2, required in CI. A full regtest scenario of the program (host and three members, as `tools/slice1-run.py`: create, fund, sign, live factory; from Slice 2 a payment, a revocation and a force close) runs with diagnostic mode on. The test build's `--test-secrets-out FD` (test build only, like `--test-log-sends`) writes every secret the run handled: the seed, the words, the passphrase, MSK and every subkey, KB, `dsk`, every private key derived, every secret and public nonce, every partial and final signature, every preimage, payment secret and per-commitment secret, the session and socket tokens. The scan then reads, for **each** process:
- the decrypted trace (through the API, as a person would), every segment;
- both export levels (10);
- the ordinary log (stdout and stderr);
- every API answer of section 9.

It looks for each secret as raw bytes, lowercase and uppercase hex, byte-reversed hex, standard and URL-safe base64, and, for the words, every window of three consecutive words. **Any hit fails the test** and prints the entry's `type` and field, never the secret. A **planted control** (one entry written with a known fake secret in a test-only type) must be found, so a scan that finds nothing because it read nothing fails too.

---

## 7. Storage: sealed segments, written while locked

### 7.1 Files

In the data folder, a folder `diag/`, owner-only:

| File | What |
|---|---|
| `diag/NNNNNNNNNNNNNNNN.gzt` | Segments: append-only, sealed (7.2, 7.5). The name is the segment number, 16 hex digits, rising |
| `diag/diag.gzk` | The tagged public key and the mode (7.4). 1.0.0, only where KB exists |
| `diag/run` | The run marker (7.6): plain, owner-only, holds the run id and start time, nothing else |

### 7.2 The construction

The reader must be the unlocked wallet; the writer must also be the locked program and the watcher, which hold no storage key (`storage-encryption.md` 8.1). A symmetric key from MSK cannot be used while locked. So each segment is sealed to a **public key** whose secret key is derived from MSK, with the primitives `storage-encryption.md` already uses (4.4 `derive` and `keys`, 5.1 XChaCha20-Poly1305, 5.2 `seal`) and X25519 (RFC 7748) from the same library (libsodium `crypto_scalarmult`, `crypto_scalarmult_base`; `storage-encryption.md` 13).

```
dsk  = derive(MSK, "diagnostics key", chain || vault_id)                 X25519 secret (clamped by X25519)
dpk  = X25519(dsk, 9)                                                    its public key

per segment, by the writer:
  e    = 32 bytes from the storage random source (storage 5.2)
  E    = X25519(e, 9)
  ss   = X25519(e, dpk)        refused if all zero
  (KT, KTN) = keys(ss || E || dpk, "diagnostics segment", chain || segment_id)
  wipe e and ss at once; keep KT, KTN while the segment is open

by the reader (unlocked):
  ss   = X25519(dsk, E); the same keys(...)
```

This is ECIES with X25519 and HKDF-SHA256, as libsodium's `crypto_box_seal` is in spirit, but with the storage layer's own key derivation, AEAD and hedged nonces, so one set of reviewed primitives covers every file. The labels `diagnostics key` and `diagnostics segment` are added to `storage-encryption.md` 4.4's table, with `diagnostics public key` (7.4).

**Properties.**
- Whoever holds MSK (the passphrase, or the 24 words through the journal header's recovery wrap) reads every segment; nobody else does.
- The writer cannot read what earlier segments hold: it never has `dsk`, and each segment's `e` is wiped at once. A process that is taken over while locked learns at most the entries of the **open** segment, which it is writing anyway.
- **The segment is closed at every lock and every unlock** (7.3), so the `KT` that sits in memory while locked covers only entries written while locked.
- `ss || E || dpk` binds the key to both public values, so a segment cannot be re-targeted to another key without failing.

### 7.3 Segments

- **Header** (big-endian), 171 bytes: `magic` ASCII `GZDIAGT1` (8); `format` 1 (1); `chain` (32); `vault_id` (16, the key file's); `segment_id` (16, random); `segment_number` (`u64`); `run` (16); `schema` (`u16`, 1); `E` (32); then `seal((KT, KTN), empty, ad = these 131 bytes)` (24 + 16). The reader checks magic, format, chain and `vault_id` before deriving, then the header tag.
- **A new segment** at: the program's start (or the mode turned on); every lock and every unlock; the watcher's start and stop; a segment reaching **16 MiB** (proposed).
- **Rotation.** The total size of `diag/` is held under `cap_bytes`, default **500 MiB** (DG-O4; settable from 64 MiB to 4 GiB in `local-api.md` 20.5), and segments older than `keep_days`, default **30** (proposed), are deleted. The oldest segment goes first; the open segment is never deleted. Each deletion is a `diag.segment` entry.
- Deletion is an ordinary unlink. The contents were sealed; a copy kept elsewhere (a file backup of the whole disk) stays readable by whoever holds MSK, exactly like a copy of the journal.

### 7.4 Which public key the writer trusts (DG-R6)

`dpk` is not secret, but a writer that took it from an unauthenticated file would seal to whoever planted that file: anyone with write access to the folder (a sync service, a restored "previous version") could then read the trace. So the writer uses `dpk` only from:

1. **Memory, from an unlock in this run.** At every unlock the program derives `dsk` and `dpk`, keeps `dpk` (public) for the rest of the run, and wipes `dsk` with MSK at lock. A program that has been unlocked once in this run writes while locked from then on.
2. **`diag.gzk`, tagged under KB** (1.0.0, where KB exists, `storage-encryption.md` 8.7.3): `magic` ASCII `GZDIAGK1` (8); `format` 1 (1); `chain` (32); `vault_id` (16); `counter` (`u64`); `dpk` (32); `mode` (`u8`: 0 off, 1 on); `until_ms` (`u64`); then `HMAC-SHA256(KDG, the 106 bytes before)`, with `KDG = derive(KB, "diagnostics public key", chain)`. Written by the unlocked program by atomic replace (`storage-encryption.md` 7.3) whenever `dpk` or the mode changes; read by the program at start and by the watcher. A file whose tag fails, whose `vault_id` differs or whose `counter` is below the highest the program has seen in this run is refused (`diag.key`, `file_refused`) and treated as absent.
3. **Otherwise, nothing.** Before the first unlock of a run with no trusted `dpk` (Slice 1 and Slice 2, which make no KB; any system with no key store), entries are held **in memory**, at most 4 MiB (proposed), and written as the first segment at the first unlock, with their original `seq` and times. If the buffer fills, later entries are counted as dropped (8.2). If the run stops without an unlock, they are lost; the next run says so (7.6).

At each unlock the program compares the derived `dpk` with `diag.gzk`'s, and rewrites the file if they differ (`diag.key`, `file_replaced`).

[CONFLICT, internal, DG-D1: "every run fully traced" and "encrypted at rest" with rule DG-R6 cannot both hold for a run that is never unlocked and has no KB.]

### 7.5 Entries in a segment

`storage-encryption.md` 5.4's framing, sealed with `seal((KT, KTN), …)` of 5.2: `length`, `kind` 2 (a frame), `incarnation` 0, `sequence` (the frame's number in the segment, from 1), nonce, ciphertext, tag; associated data `segment_id ‖ u64 offset ‖ bytes 0 to 20 of the frame`. A frame's plaintext is one or more entry lines, each ending in a line feed, at most 64 KiB. Kind 3 (sync marks) is not used: there is no reader that must stop at a confirmed point, only the rule "every whole frame is good".

**Crash safety.** A frame is sealed whole in memory and written with one `write`, appended at the end; a reader takes every frame whose tag verifies and stops at the first that does not, which can only be a torn tail (cut on the next open for writing, as the journal's appends, `storage-encryption.md` 7.3). So **the last complete frame is always valid**. A process crash loses nothing that was written (the data is in the kernel); a power cut loses at most what was written since the last sync. The writer calls `fdatasync` at most once a second, and at every segment close, lock, unlock and stop. The trace is never synced in the journal's order and never delays it (DG-R7).

### 7.6 The run marker

At start the program writes `diag/run` (atomic replace) with this run's id and start time; at a clean stop it removes it. A start that finds one writes `program.previous_run` with `ended = no_stop_entry`, or `never_unlocked_unwritten` when the previous run's marker says it was never unlocked and had no trusted `dpk` (a byte in the marker, set at first unlock). The marker holds no secret and nothing a copy of the folder's timestamps does not already show.

### 7.7 Not in any backup or export of the wallet

`diag/` is never part of a profile 1 or profile 2 export (`storage-encryption.md` 11), never offered to the host's copy, never sent in peer storage, and a restore never brings a trace back (DG-R9). `storage-encryption.md` 11 says so (its change of 2026-12-08).

---

## 8. The writer: never blocks, never stops the wallet

### 8.1 Shape

- Boundaries **make** entries: each hook copies its fields into a fixed-size binary record (type number, scope ids, `cause`, up to 24 typed values) and puts it in a **bounded ring** with a single atomic reservation. No formatting, allocation, lock wait, or I/O on the boundary's thread. `seq` and `t_ms` are taken here.
- **One writer thread** takes records from the ring, formats them as JSON through the table (6.2), packs frames, seals and writes them. It is the only thread that touches `diag/`.
- **The ring**: 65,536 records, about 16 MiB (proposed).

### 8.2 Behind, and failing

- **Ring full**: the record is not stored; an atomic counter of dropped entries rises. The writer, when it next has room, writes `diag.dropped` with the count and the first and last `seq` lost. The boundary never waits (DG-R7).
- **Writer failure** (a write or sync error, a full disk, the random source failing, a sealing error): the writer turns tracing **off for the rest of the run**, makes one ordinary log line (`gazpacho: diagnostic trace stopped: <code>`), shows `diagnostics.state = failed` in status (`local-api.md` 20.5) and the banner says so. It never retries in a loop, and it is never a storage failure of the wallet (`storage-encryption.md` 7.5 is the journal's, not this file's).
- **Overhead budget**: with the mode on, the engines' time per step (`engine.event.step_us` plus the hooks) is within **5 %** of the same run with the mode off (DG-T6).

### 8.3 In the watcher

The locked watcher (`storage-encryption.md` 8.7, 1.0.0) runs the same writer with its own segments, sealed to `dpk` from `diag.gzk`. At unlock it closes its segment before the node starts (`storage-encryption.md` 8.2 step 2); the node's next segment continues the numbering. The watcher's trace is never input, the same as `watch.gzl` is only a hint (`storage-encryption.md` 8.7.4 rule 6) and more so: it is not even merged.

---

## 9. Reading it: the screen, the API, the command line

### 9.1 The Diagnostics screen (Settings, Application)

- **On or off**, with the source and the end: "On until 15:40", "On until Gazpacho restarts", "On: this is a development build" (build default), "Off". Turn on for 1 hour, 24 hours or until restart; turn off.
- **Space**: used of the cap, oldest entry, entries dropped in this run, the writer's state.
- **View**: newest first, a page at a time; filters by factory, lobby, channel, component, type, time; a search by txid or outpoint. Each entry shows its time, component, type, `why` and fields, and links to its chain.
- **Follow a chain**: from any entry, every entry of its `corr`, as a tree by `cause`, in order of `seq`: for example a `net.recv` of `round_propose`, the `engine.event`, the `engine.state` change, the `signer.request` and `signer.answer`, the `journal.batch`, its `journal.confirm` and the `net.send` it released.
- **Export** (10) and **Erase** (fresh sign-in).
- Only while unlocked. Locked, the screen says "Unlock to read the diagnostic record"; the on/off switch and the banner still work.

### 9.2 The API

`local-api.md` 20.5 specifies the calls: `GET`/`PATCH /api/v1/settings/diagnostics`; `GET /api/v1/diagnostics/entries`; `GET /api/v1/diagnostics/chains/{corr}`; `POST /api/v1/diagnostics/exports` and `GET` its download; `POST /api/v1/diagnostics/erase`. Reading answers `423 wallet_locked` while locked.

### 9.3 The command line

Section 3.3. Same calls, over the local socket.

---

## 10. Export

### 10.1 Only by the person's choice

An export is made only when the person asks (the screen, the API, the command line), is handed to the person's browser as a download or written to the file the command line names, and is **never sent anywhere by the program** (DG-R9). There is no upload, no "send to developers" button, no crash reporter. The screen says what the file contains before it is made.

### 10.2 Two levels

| | `redacted` (default) | `full` |
|---|---|---|
| For | Sharing with a developer or in an issue | The person's own records |
| Needs | A signed-in session | A **fresh sign-in** (`local-api.md` 4.8) and `confirm_level: "full"` |
| Identifiers that can be looked up on the chain or the network (`txid`, `outpoint`, `block_hash`, `script`, `spent_by`, `child_txid`, `address`, `peer`, `msg_digest`, `data_folder_id`) | Replaced by **pseudonyms**: `kind:` and 16 hex digits of HMAC-SHA256(an export key of 32 random bytes, kind ‖ value), the same value always giving the same pseudonym within one export; the export key is wiped when the export is made | As recorded |
| Amounts, heights, times, counts, codes, rules, states | Kept [OPTIONS DG-D6] | Kept |
| Local ids (`fac_…`, `lob_…`, `chn_…`) | Kept: random and local (`local-api.md` 7.3) | Kept |

### 10.3 The file

`gazpacho-diagnostics-<UTC time>-<level>.jsonl.gz`: gzip of JSON Lines. **The first line is the manifest**:

```json
{"manifest":1,"schema":1,"level":"redacted","made_ms":1794434400000,"program":{"version":"0.5.0","commit":"927dde6","build_type":"Release","test_build":false,"diag_default_on":true},"os":"linux","network":"signet","from_ms":1794430000000,"to_ms":1794434400000,"filters":{"factory":"fac_7k2q"},"entries":18234,"dropped":0,"segments_unreadable":0,"settings":{"wallet":{"fee_rate":{"mode":"fixed","sat_per_kvb":100}},"watching":{"who_watches":"this_app"},"connections":{"chain_mode":"public","servers":2,"operators":2,"hosts":1,"nostr":false},"application":{"units":"sat"},"diagnostics":{"cap_bytes":524288000,"keep_days":30}}}
```

The settings summary carries counts and modes, never server addresses or host keys; `full` adds nothing to it. The file is **not encrypted**: it is for the person to hand on, and the screen says so ("Anyone who gets this file can read it"). [OPTIONS DG-D7]

---

## 11. Threat analysis

| Who | Gains from the trace | Cannot |
|---|---|---|
| A copy of the data folder, any age, without the passphrase or words | Segment sizes and times: when the program ran and roughly how busy it was. `diag/run` shows the last run's start | Read any entry |
| The same plus KB (the OS key store) | Nothing more: KB tags `diag.gzk`, it opens nothing | Read any entry |
| Write access to the folder | Delete or roll back segments (lost diagnostics; DG-R1 means no decision changes); plant a `diag.gzk` (refused without KB, 7.4); fill the disk only up to the cap the program itself enforces | Redirect the trace to its own key (DG-R6); change what the wallet does |
| Whoever holds the passphrase or the words | Everything in the trace: amounts, txids, factories, peers' ids, timings, who did what when. More detail than the journal shows at a glance, but nothing that moves money (DG-R4) | Sign or spend from it: no key, nonce or signature is in it |
| The host | Nothing it does not already see. The trace never crosses the wire (DG-R10), is never in its copy (7.7), and the designer already notes "The LSP can monitor the uptime of clients" (Delving t/1143 post 1) | Ask for it, or learn that it exists |
| A recipient of a redacted export | The shape of the run: amounts, heights, times, rules, states; pseudonyms it cannot reverse without the wiped export key. On a test network that is close to nothing; **on mainnet amounts and heights can identify transactions**: revisit at launch (DG-D6) | Find the txids, addresses or peers |
| A process on the same OS account while unlocked | Already everything (`storage-encryption.md` 8.3, not defended) | — |

---

## 12. Comparison with the designer, the docs and our specifications

Sources read first-hand on 2026-12-08: Delving t/1143 posts 1, 16, 26 and t/1242 post 1 (`delvingbitcoin.org/raw/…`); superscalar.win (a copy taken on 2026-12-06); our `spec/` and code on `main` at `927dde6`.

**The designer's posts say nothing about logging, diagnostics, debugging or record keeping**, in any of the four. Neither does superscalar.win, except the two pages below. The points below are where the trace touches something they do say.

| # | Source and position (route or post, quote ≤ 15 words) | Ours | Class |
|---|---|---|---|
| D1 | superscalar.win `#deep-dives/lsp-misbehavior`: on forgery, "Log loudly, refuse the bad message, keep the channel open" (mode `continue`) | Every refusal is an `engine.refused` entry with its rule (5.1), when the mode is on. The person-facing record of a host fault is the activity record (`host_fault_evidence`, `local-api.md` 19), always kept. The trace adds detail, never replaces it | MATCH |
| D2 | Same page: a "persistent 'poisoned' marker for that LSP" survives a restart | Out of this spec's scope. DG-R1 forbids using the trace as that marker: a rotating, erasable file cannot carry a safety state | MATCH (by DG-R1); the marker itself is a GAP for the exit and lobby specs, not this one |
| D3 | superscalar.win `#extensions/cooperative-factories`: "Members can audit routing through their own channel activity" | The member's own records decide (`local-api.md` 1); the audit source is the activity record and the journal. The trace helps a developer, never stands as the audit | MATCH |
| D4 | superscalar.win `#deep-dives/watchtower`: the tower "holds no spending keys and no secrets" | The trace never goes to a tower or a host (DG-R9, 7.7); the locked watcher writes but cannot read it (7.2) | MATCH |
| D5 | Delving t/1242 post 1: key handling at risk from "attempts to recover from old backups" | The trace is never restored and never read by recovery (DG-R1, 7.7) | MATCH |
| D6 | Delving t/1242 post 1: "the client has to persistently retain the scalars" | Those scalars are on DG-R4's never list (6.1) | MATCH |
| D7 | Delving t/1143 post 1: "The LSP can monitor the uptime of clients" | The trace gives the host nothing more (DG-R10, 11) | MATCH |
| D8 | superscalar.win `#deep-dives/offchain-and-scale`: off-chain figures "come from the LSP's own logs, not from Bitcoin" | Our trace is likewise no proof to anyone (2); we never present it as evidence | MATCH |
| S1 | `storage-encryption.md` 12.1, the log: "Nothing is written before unlock" | The trace is written while locked (DG-O3), under a separate public-key construction (7.2), so 12.1's rule stays true of `log.gzl` and does not bind the trace | DEVIATION, deliberate (DG-O3; DG-D2) |
| S2 | `storage-encryption.md` 8.1: keys in memory while locked are "Only KWB, KWP, KWL and KA" | Adds the open segment's `KT`, `KTN` and the public `dpk` (7.2). Neither opens anything but the open segment | DEVIATION, deliberate (DG-D2); `storage-encryption.md` 8.1 amended |
| S3 | `storage-encryption.md` 12.1 and `local-api.md` 20.4: the program's log is `log.gzl`, sealed under KL, "one entry per line", served by `GET /api/v1/logs` | The code prints log lines to standard output (`gzp_log`, `program/options.c:26`), with peer ids and message kinds; there is no `log.gzl` in the code. Not caused by this spec; DG-O1's "today's ordinary program log lines" are these | DEVIATION, by accident (pre-existing; DG-D3) |
| S4 | `local-api.md` 1: "No private key, seed, nonce, channel state, signed transaction or journal record crosses this API" | The trace's view shows state **names**, counters, amounts and txids, which the API already shows elsewhere (16, 17, 19); no signed transaction, nonce or record crosses (DG-R4) | MATCH, with the reading recorded (DG-D4) |
| S5 | `local-api.md` 20: "Nothing in any scope switches off a safety check" | Diagnostic mode changes no rule | MATCH |
| S6 | `storage-encryption.md` 8.7.1: the watcher answers "no API call but status and sign-in" | Reading the trace answers `423` while locked; status carries only the banner fields | MATCH |
| S7 | `storage-encryption.md` 11: what exports hold | `diag/` is in neither profile (7.7) | MATCH, made explicit |
| S8 | `executor.c:311` `log_hex_payload`: the test build prints up to 64 payload bytes; `--test-log-sends` prints key indexes (`executor.c:161`) | Test build only, never in a release build ("Output lines never carry message bytes in the release build", `executor.c:305`). The trace writes no payload in any build (DG-R4). The secret scan (DG-T2) scans the ordinary log of a test build with these flags **off** | MATCH (test-only; noted) |
| O1 | Owner DG-O2 "every run is fully traced" with DG-O3 "encrypted at rest" | A run never unlocked, with no KB, cannot write durably without trusting an unauthenticated key (7.4) | CONFLICT, internal (DG-D1) |

Counts: MATCH 13 (D1 to D8, S4 to S8), DEVIATION 3 (S1, S2 deliberate; S3 by accident), GAP 1 (the poisoned marker, D2, for other specs), CONFLICT 1 (O1, internal between owner choices). No CONFLICT with the designer or the docs.

**Trustlessness.** Nothing here makes a member rely on the host: the host never receives, requests or learns of the trace (DG-R9, DG-R10), and no decision reads it (DG-R1). The one new trust is in the person's own OS account, which already holds everything (11).

---

## 13. Build plan (phase 2)

Delivered as one PR with one commit per piece (owner, 2026-12-08), SAFE lane. Every piece's tests assert outcomes (counts, fields, what a reader can open), not only that a hook ran.

### 13.1 The five boundaries (each action captured once, in one place)

| Boundary | Where | Types |
|---|---|---|
| The node's step | `program/executor.c` `deliver()` (line 687) and the start; the core's step explanation | `engine.*`, `timer.*` (from SET_TIMER, CANCEL_TIMER and TIMER_FIRED) |
| The chain client | `program/pchain.c` `ask`, `submit`, `refused`, `taken`; the chain view's reports | `chain.*` |
| The transport | `program/net.c` send and receive paths, link events | `net.*` |
| The signer | One wrapper around every `gz_sg_*` call the program makes | `signer.*` |
| The store | `program/store_journal.c` and `gz_runner_confirm` | `journal.*` |
| (Program and API) | `program/main.c` start and stop, the unlock and lock paths, the API server's request completion | `program.*`, `api.*` |

`tools/check-diag-hooks.sh` (phase 2) fails if `gzp_diag_emit` is called outside these files, so a second capture point cannot creep in.

### 13.2 Pieces

| Piece | What | Tests |
|---|---|---|
| DG-1 | The writer: ring, thread, table, JSON formatting, frames, segments, X25519 construction, rotation, drops, failure; the reader; `diag.gzk`; the run marker; `GZ_DIAG_DEFAULT_ON` | DG-T3, DG-T4, DG-T5, DG-T7, DG-T8, DG-T9, DG-T11; vectors DG-V1 to DG-V3 |
| DG-2 | The core's step explanation: per step, per engine, state before and after, the rule id of each action and refusal. Pure data in the action list's arena; no I/O; rule ids registered | Unit tests per engine: a known event gives the known rule ids; `check-core-isolation.sh` unchanged |
| DG-3 | The hooks at the five boundaries, with correlation | DG-T1, DG-T2 |
| DG-4 | Diagnostic mode: settings, time limit, command-line flag, status and banner fields, activity entries | DG-T5 |
| DG-5 | API, command line, screen, export | DG-T2 (exports), DG-T13 |
| DG-6 | `tools/check-diag-schema.py` (code table against appendix A), `tools/check-diag-hooks.sh`, `tools/diag-join.py` (joins processes by `msg_digest`) | DG-T10 |

---

## 14. Tests

| # | Test | Asserts |
|---|---|---|
| DG-T1 | **Completeness**, regtest, multi-process (host and three members, as `tools/slice1-run.py`) | The test build's audit counters (one per boundary, counted at the call site independently of the trace) equal the trace's counts per type **exactly**, per process; no `seq` repeats; every `cause` names an entry of the same run; every `corr` names a root; every `net.send` matches exactly one `net.recv` in the peer's trace by `msg_digest`, or a `net.link closed` before it; zero `diag.dropped` |
| DG-T2 | **Secret scan** (6.3), regtest, required in CI | No secret found in any trace, export, log or API answer, in any encoding; the planted control is found |
| DG-T3 | **Crash safety** | A writer killed (SIGKILL) at 200 random points, and a file cut at every byte of its last two frames: the reader returns every complete frame and nothing else; the next open cuts the torn tail and appends after it |
| DG-T4 | **Sealing** | A segment opens with `dsk` from the right MSK, and fails with another MSK, another `chain`, another `vault_id`, a moved or swapped frame, a changed header byte; the locked writer, given only `dpk`, cannot open the segment it just closed |
| DG-T5 | **Time limit and mode** | On for 1 h: on at 59 min, off at 60 min with `diag.mode why=time_limit` the last entry; wall clock set back 2 h does not extend it; set forward ends it; off means zero entries written (file sizes unchanged) during a full lobby run; with the build default on, off lasts until restart |
| DG-T6 | **Overhead** (labelled slow, nightly on GitHub) | The simulator's engine time per step with the mode on is within 5 % of off |
| DG-T7 | **Never blocks** | With the writer stalled, a lobby round completes with the same journal and messages as with tracing off; `diag.dropped` counts exactly the records the ring refused |
| DG-T8 | **Writer failure** | A full disk (a size-limited folder) turns tracing off for the run, status `failed`, one log line; the wallet's own run is identical to one with the mode off |
| DG-T9 | **Key trust** | A planted `diag.gzk` (wrong tag, older counter, other `vault_id`) is refused; before the first unlock without KB, nothing reaches `diag/`; after the unlock, the held entries are written with their original `seq` |
| DG-T10 | **Schema** | `check-diag-schema.py`: the code's table and appendix A agree both ways; no type has a field of a kind outside 6.2's list |
| DG-T11 | **`diag_default_report`** | Prints `GZ_DIAG_DEFAULT_ON=<value>` and passes; the value appears in every CI log |
| DG-T12 | **Launch check** | Configuring a build that accepts mainnet with `GZ_DIAG_DEFAULT_ON=ON` fails. Added when mainnet acceptance first exists |
| DG-T13 | **Export redaction** | In a redacted export no txid, outpoint, script, block hash, peer id or address of the run appears (scanned like DG-T2); the same txid gives the same pseudonym throughout; two exports give different pseudonyms |
| DG-T14 | **Not input** | Deleting, truncating or replacing `diag/` between two runs gives the same journal, messages and actions on the second run |

Vectors (phase 2, in `spec-vectors.py`'s style): DG-V1 the key derivation (`dsk`, `dpk` from a fixed MSK); DG-V2 a segment header and one frame from fixed `e`, `r` and plaintext; DG-V3 `diag.gzk` with a fixed KB.

---

## 15. Decisions

- `[CONFLICT] Every run traced vs encrypted at rest (DG-D1) — owner: "every run is fully traced" (DG-O2) and "encrypted at rest" (DG-O3) — ours: a run with no KB and no unlock has no authenticated key to seal to (7.4) — options: (a) hold entries in memory, write them at the first unlock, lose them if the run stops locked (said at the next start); (b) trust a plain dpk file before the first unlock, which a folder writer could replace to read the pre-unlock entries; (c) write pre-unlock entries in the clear — choice (a): fail closed; before the first unlock Slices 1 and 2 run nothing but the start and sign-in, so little is lost, and 1.0.0's KB closes the gap — revisit if a headless host must be traced before its unattended unlock, or when KB exists everywhere.`
- `[DEVIATION] The trace is written while locked, unlike the log (DG-D2) — storage-encryption.md 12.1: the log writes "Nothing … before unlock"; 8.1 lists the keys held while locked — ours: a separate file with a public-key construction (7.2); 8.1 and 4.4 amended (2026-12-08) — options: reuse KL (cannot write while locked); a KB-derived symmetric key (KB holders, the OS store, could read it, and Slice 1 has no KB) — choice: X25519 to a key from MSK, so only the unlocked wallet reads — revisit if the storage reviewers want libsodium's crypto_box_seal byte for byte instead of the storage primitives.`
- `[DEVIATION] The ordinary log is not yet log.gzl (DG-D3) — storage-encryption.md 12.1 and local-api.md 20.4 specify a sealed log — ours: the code prints to standard output (program/options.c:26) — options: fix now; leave it — choice: leave it in this spec (the owner's "today's ordinary program log lines"); record it for the storage track — revisit when GET /api/v1/logs is built (1.0.0). Code: later, not in this job.`
- `[UNCLEAR] "Channel state never enters the browser" and the trace view (DG-D4) — local-api.md 1 — ours: state names, counters, amounts and txids cross; no signed transaction, nonce or record does — options: read "channel state" as signing material (ours); keep the trace off the browser and show it only on the command line — choice: the browser, under DG-R4; the API already shows balances and states — revisit if a reviewer reads the rule more widely.`
- `[OPTIONS] Joining processes by a message digest (DG-D5) — no designer position — ours: msg_digest, 8 bytes of SHA-256 over the message — options: a digest (links one message across two people's traces, pseudonymised in redacted exports); no digest (the multi-process test joins by kind, size and time, ambiguous under load); a keyed digest (cannot join across processes) — choice: the plain truncated digest — revisit if a reviewer finds a low-entropy message whose digest reveals more than its declared fields.`
- `[OPTIONS] What a redacted export keeps (DG-D6) — no designer position — ours: identifiers pseudonymised, amounts, heights and times kept — options: also bucket amounts and make heights relative; a third level — choice: keep them on test networks, where they reveal next to nothing and a developer needs them — revisit at launch with the LAUNCH NOTE: on mainnet amounts plus heights identify transactions.`
- `[OPTIONS] The export file is plain (DG-D7) — ours: gzip JSON Lines, not encrypted — options: encrypt to a recipient key the person enters; a passphrase — choice: plain, said on the screen; the person chooses the recipient and the channel — revisit if exports are attached to public issues by habit.`
- `[OPTIONS] Off with the build default on lasts until restart (DG-D8) — owner: every run traced during development — options: a persistent off; off until restart — choice: until restart, so the owner's rule holds per run while the person can still stop it now — revisit at launch, when the default is off and the question disappears.`
- `[UNCLEAR] payment_hash not recorded (DG-D9) — not a secret — choice: never written, so no 32-byte payment value appears and the scan for preimages stays simple — revisit if Slice 2 debugging needs it; a pseudonym (HMAC under a per-run key) would serve.`
- `[OPTIONS] Proposed sizes (DG-D10) — owner: "e.g. 500 MB" — ours: cap 500 MiB (64 MiB to 4 GiB), segments 16 MiB, keep 30 days, ring 65,536 records, pre-unlock buffer 4 MiB — revisit for phones, and after DG-T6's measurements.`

---

## 16. Open points

1. **Two independent reviews of this draft**, before any code (privacy-relevant). Points for them: 7.2's construction; 7.4's trust rule; 6.1's never-list against every message of `messages.md` and `channel.md`; 10.2's redaction.
2. **Appendix A** (5.9), with the full per-message field table (5.3.1), is written with DG-2 and DG-3 and reviewed with them.
3. **The engines' rule registry** (5.1 `rule`): one table of rule ids, shared by the step explanation and the documents (`safety-rule.md`, `exit.md`, `signing-round.md`, the composite). Its form is DG-2's.
4. **Phones** (later): the cap, the writer thread and the sync policy on a phone.
5. **The poisoned-host marker** (12, D2) belongs to the lobby and exit specs; listed here so it is not lost.
