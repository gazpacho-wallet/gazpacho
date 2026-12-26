# Diagnostics: the diagnostic trace and diagnostic mode

Specification draft 4, 2026-12-08 (fix round 3). **Status: draft 1 was reviewed twice, both NACK (rev183a, rev183b); drafts 2 and 3 answered rounds 1 and 2; round 3 of both reviews confirmed those fixes and found one Medium, the same in both (the journal library's untraced default table on the restore path); draft 4 answers it ("Changes in draft 4"). Draft 4 is not itself reviewed.** Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. The owner approved this plan on 2026-12-08; it is privacy-relevant, so **two independent reviews come before any code** (phase 2 builds it, section 15).

**Changes, 2026-12-20 (owner).** The trace's cost: 10.4's two rules (OFF costs nothing, against a compiled-out build; on measured on end-to-end work) replace the 5 % per-step budget; DG-T6 becomes DG-T6a and DG-T6b (16); D-208-13 is decided.

**A dated addition under the proto-spec freeze.** `spec/` is kept as the proto specs while a new set is written (owner, 2026-12-07); edits follow D2B-19's recommendation (`docs/design-2026-12/DESIGN-2-BUILD.md`): `spec/` governs today's code, and each edit is carried into the new set. This document and its companions (`local-api.md` 20.5, `storage-encryption.md` "Changes, 2026-12-08") are such an addition, dated 2026-12-08.

**Not part of the shared protocol.** Nothing here changes a message, a number or a byte on the wire. The trace is Gazpacho's local record, like the journal.

**Lane:** SAFE (storage, keys, the key and wallet ports, the journal's boundary).

**Code references** name functions, not line numbers (line numbers drift), at `main` `927dde6`.

> **LAUNCH NOTE (read before any mainnet release build).**
> 1. During development diagnostic mode is **on by default in every build, on every network** (owner, 2026-12-08). The default is ONE build setting, **`GZ_DIAG_DEFAULT_ON`** (3.2). **At launch it flips to OFF for mainnet release builds.** `diag_default_report` (DG-T11) prints the default in every CI run; DG-T12 fails a configure that accepts mainnet with the default on.
> 2. Independently of the build setting, **the build default never applies on mainnet** at run time (3.2, DG-T20, built now).
> 3. **Redacted exports on mainnet** (DG-D6): amounts and heights, even bucketed and relative, narrow down transactions on a public chain. Re-decide the redacted level before launch.
> Do not ship until this note is answered and removed.

## Changes in draft 4 (fix round 3)

Round 3 of both reviews (verify-only, head `0883618`): one Medium, raised by both as R3-M1.

| Finding | What changed | Section |
|---|---|---|
| A R3-M1, B R3-M1 (the journal library falls back to its private, untraced `POSIX_OS` when it is given no table, and the program uses that today on the restore path) | (a) B18 names **every** journal-library call that takes a table, `gz_journal_open`, `gz_journal_open_sealed` (`cfg.os`), `gz_journal_import`, `gz_journal_import_sealed`, `gz_journal_mark_restored`, `gz_journal_mark_restored_sealed` (`os`), and requires every program caller to pass the tracing table, naming today's two `NULL` callers: `gzp_journal_store_import()` (`gz_journal_import_sealed(dir, …, NULL, …)`) and `gzp_journal_store_mark_restored()` (`gz_journal_mark_restored_sealed(dir, …, NULL, …)`). (b) **The fallback is removed**: the three defaults in `ports/storage/journal.c` (`cfg->os ? *cfg->os : POSIX_OS` in the open; `if (!os) os = &POSIX_OS` in `gz_journal_mark_restored_sealed` and `gz_journal_import_sealed`) become `GZ_JOURNAL_ERR_ARGUMENT`; the library's own tests pass `gz_journal_os_posix()` explicitly. (c) `check-diag-hooks.sh` also fails on any `gz_journal_*` call outside `ports/storage` and `tests/journal` whose table argument is `NULL` or `0`, and on a `gz_journal_config_t` passed to an open without `.os` assigned. (d) DG-T22 adds a restore (import, then mark-restored); DG-T15 and 6.5's mutants add a `NULL`-table call | 5.2, 5.8, 6.2, 6.5, 16 |
| Found while fixing R3-M1 (not in either review) | `program/store_journal.c` also does raw file I/O beside the table on the same restore path: `copy_file()` stages the backup with `open`, `write`, `fsync`; `read_file()` (`fopen`, `fread`) reads the old journal and the backup for `gzp_journal_store_import()`, `gzp_journal_walk()` and `gzp_journal_dump()`; the import reads the staged header with `fopen`. Phase 2 moves all of them onto the tracing journal table; `check-diag-io.sh` lists them until then | 5.2, 6.3 |

## Changes in draft 3 (fix round 2)

Round 2 of both reviews (verify-only, head `b3d6c32`). A: rev183a round 2; B: rev183b round 2.

| Finding | What changed | Section |
|---|---|---|
| A R2-M1 (the transport's own frames; the digest not defined over what the frame log sees) | The transport `ports/net/peers.c` is a boundary of its own, **B15b**: every plaintext Lightning message goes out through `q_msg()` and comes in through `unit_done()` → `on_message()`. Its own frames (`init` in `start_open`, `ping` in `send_ping`, `pong` in `on_message`, `warning` in `refuse()` and the ignored-message limit, and every `init`, `ping`, `pong`, `warning`, `error` and unknown message received) are `net.frame_own`. **`msg_digest` is defined over the plaintext Lightning message exactly as passed to `q_msg()` or returned by `gz_noise_decrypt_body()`**; a factory message split into parts carries one digest per part. The frame log of DG-T1 is at the same two points, so the join is exact. Draft 2's frame log in `conn.c` is withdrawn: `gz_conn_send`/`gz_conn_recv` serve only `tools/gz-net` | 4.3, 5.2, 5.6, 6.5, 16 |
| B R2-M1 (storage I/O through the OS tables neither traced nor checked) | B18 wraps **the two OS tables themselves**: the `gz_journal_os_t` that `store_journal.c` builds in `os_table()` (`o_open` … `o_random`), and a `gz_sc_os_t` installed in `gzp_wallet_open()` in every build (today the test build installs `TEST_OS` and the release build `&gz_sc_os_posix` directly). Every call through either is traced; the logical operations only add the file class. `check-diag-hooks.sh` fails on any reference to `gz_sc_os_posix` or `gz_journal_os_posix()` outside those two tracing tables (and the tables' own definitions); `check-diag-io.sh` lists both as symbols; DG-T15 plants a write through `gz_sc_os_posix`. The same rule restricts the `ports/net` API to `program/net.c` | 5.2, 5.8, 6.2, 6.3, 16 |
| A R2-L1, B R2-L1 (inventory and symbols) | Symbols added (`getaddrinfo`, `link`, `linkat`, `symlink`, `truncate`, `pwritev`, `sendfile`, `copy_file_range`, `splice`, `dup2`, `mkdirat`, `fwrite`, `mmap`, and the two OS tables); rows added for `ports/api/peer.c` (category `peer_check`, its outcome in `api.request`), the wake pipes (`wake_pipe`, not a boundary), the API's and chain worker's clocks (counted in `program.counters`), `sc_misc.c` (B18), `fake_backend.c` (test-only) | 6.3, 5.9 |
| A R2-L2 (held actions after the list is reset) | The executor keeps a FIFO of the held actions' `engine.action` seqs, in the runner's release order; DG-T1(5) checks it across a held send | 5.3, 16 |
| B R2-L2 (absolute times in redacted exports) | Every wall-clock field is made relative; the manifest gives a duration and a UTC date only | 12.2, 12.3 |
| B R2-L3 (the scan would find the secrets file) | `--test-secrets-out` takes a pipe only (`fstat`, `S_ISFIFO`); no file of secrets ever exists | 8.3 |
| B N | `tests/program/release_build.py` named by its path | 6.3, 8.3 |

## Changes in draft 2 (fix round 1)

Every finding of `rev183a` (A) and `rev183b` (B), and where it is answered.

| Finding | What changed | Section |
|---|---|---|
| A-H1, B-M1 (every port wrapped; the port model was wrong) | The program's I/O is described as built: the core calls **eight synchronous port tables inside a step** (random, clock, keys, crypto, tree crypto, tree import, wallet, storage reader); the runner releases actions to the executor's `execute()`; the adapters (transport, chain HTTP, journal, other files, API server, KDF helper) do the asynchronous I/O. Every one is a numbered boundary B1 to B20 with its wrapper and entry types. The "signer" group is now the **key, crypto and tree ports** plus `gz_sg_*` | 5 |
| A-H2, B-M2 (no bypass) | `tools/check-diag-io.sh`: undefined raw-I/O symbols per object file, against an allow-list naming each object's boundary; required CI job with a planted-violation self-test (DG-T15). The raw calls that sit outside any wrapper today are listed, with the phase 2 change for each | 6.3, 15 |
| A-H3, B-M3 (no silent new types) | `tools/check-diag-coverage.py`: generates every enumerator and port function from the headers and fails on any without a trace mapping, both ways; the mapping switches are `-Wswitch-enum` with no `default`, under WERROR. The open "…" lists are closed: the generated lists are the lists | 6.4 |
| A-H4, B-M4 (proved on real runs) | DG-T1 rewritten: ground truth from outside the program (the journal file read by `tools/gz-journal`, bitcoind's RPC, the peer's socket-level frame log below the traced boundary), exact-once both ways, the correlation chain checked from root to effect, over every multi-process regtest scenario and the hostile cases, with a planted-bypass mutant | 6.5, 16 |
| A-M1 (actions recorded when returned, not when carried out) | `runner.submit`, `runner.carry` (made in `execute()`), `runner.drop` (every place the executor does not carry out an action) | 5.3 |
| A-M2 (port calls before their step's entry exists) | `engine.step_begin` reserves the step's `seq` before `keys_command_gate` and `gz_node_handle`; every port entry inside the step has it as `cause` | 4.3, 5.2 |
| A-M3, B-M5 (limits) | Section 7, "What the trace cannot see" | 7 |
| A-M4 (partial and numeric encodings) | The scan also checks every 8-byte window as hex, big- and little-endian decimal and reversed, as the simulator's own check does (`ports.h`, GZ_RANDOM_SECRET); the planted control includes a decimal case | 8.3 |
| A-M5, B-M7 (runtime text and public keys) | `net.link.address` removed (the host is named by its peer id); `program.settings` writes values only for number, enumeration and boolean fields, otherwise `changed: true`; `chain.call.subject` split into three typed fields | 5, 8.2 |
| B-M6 (forgery by whoever knows `dpk`) | Sections 2 and 13 corrected; **the reader validates every entry** against the table before serving it (DG-R11, DG-T17); where KB exists, segment headers carry a KB tag | 2, 9.3, 9.7, 13 |
| B-M8 (redaction reversible) | Redacted exports drop sizes, fees and rates, bucket amounts, make heights and times relative; the remaining linkability is said on the screen and in section 13; DG-D6 is in the LAUNCH NOTE | 12.2, 13 |
| B-M9 (`--test-secrets-out` on signet) | Test build only, **regtest only**, refused before anything is derived on any other network; release break-check and a signet refusal test (DG-T18) | 8.3 |
| B-M10 (export staging, unbounded exports) | Exports are built in memory only, bounded, one in progress and one ready per session; never staged on disk (DG-T19) | 12.4 |
| A-L1 | "Never waits on, and never orders before" the journal; DG-T6a checks the journal's sync time with the mode OFF against the trace compiled out, DG-T6b records `journal.batch.sync_us` with the mode on | 10.2, 16 |
| A-L2 | `record_types` cite `journal.md` 9; `journal.batch` carries the runner's batch id | 5.4 |
| B-L1 | Entries are served redacted by default; full detail needs a fresh sign-in | 11.2; `local-api.md` 20.5 |
| B-L2 | The stored mode fails toward off; the highest `diag.gzk` counter is kept in the KB store record; DG-D8's rule is in one place (3.1) | 3.1, 9.4 |
| B-L3 | The KB row of the threat table corrected; at unlock, segments written under another `dpk` are deleted | 9.4, 13 |
| B-L4 | The Erase screen says copies elsewhere stay readable; `dsk` stays derived (DG-D15) | 11.1, 17 |
| B-L5 | A segment is never reopened; the reader stops at the first bad frame | 9.5 |
| B-L6 | `data_folder_id` is keyed | 5.9 |
| B-L7 | The scan also reads the raw bytes of the data folder and runtime folder | 8.3 |
| B-L8 | The build default never applies on mainnet, built now (DG-T20) | 3.2 |
| N (both) | "Five boundaries" gone; function names instead of line numbers; the t/1242 quote put in its context; frame padding against size patterns | throughout; 2; 9.5 |

## Contents

1. Owner decisions and the rules in one table
2. What the trace is, and what it is not
3. Diagnostic mode
4. Entries: the schema
5. Where every action is captured: the program's I/O as built
6. Completeness: the six requirements
7. What the trace cannot see
8. Secrets cannot leak: the allow-list
9. Storage: sealed segments, written while locked
10. The writer: never blocks, never stops the wallet
11. Reading it: the screen, the API, the command line
12. Export
13. Threat analysis
14. Comparison with the designer, the docs and our specifications
15. Build plan (phase 2)
16. Tests
17. Decisions
18. Open points

---

## 1. Owner decisions and the rules in one table

| # | Owner choice (recorded) | Date |
|---|---|---|
| DG-O1 | Everything is under diagnostic mode. There is **no always-on trace**: with the mode off nothing is recorded beyond today's ordinary program log lines | 2026-12-08, revised |
| DG-O2 | During development the mode is **on by default in every build and on every network**, so every run is fully traced; one named build setting; a prominent launch note; a test that reports the default; at launch the default flips to off for mainnet release builds | 2026-12-08 |
| DG-O3 | **Encrypted at rest**: written while the wallet is locked (the watcher keeps running), read only when it is unlocked | 2026-12-08 |
| DG-O4 | Full detail when on, amounts, txids, message fields and timings included; bounded and rotating (for example 500 MB); on the device only; exported only by the person's choice, never sent automatically | 2026-12-08 (plan) |
| DG-O5 | **Completeness** (`diag-completeness.md`, "can we ensure it catches everything?"): one choke point; every port wrapped; no bypass, enforced in CI; no silent new types, enforced at build time; proved on real runs against ground truth; known limits stated | 2026-12-08 |

| # | Rule | Section |
|---|---|---|
| DG-R1 | **Write-only for the wallet.** No engine, rule, start or recovery ever reads the trace. Its loss, damage or forgery changes no decision | 2 |
| DG-R2 | **Off means off.** With the mode off, no entry is made, buffered or written; only the ordinary log lines are | 3 |
| DG-R3 | **An allow-list per entry type**, with closed field kinds; undeclared means never written; no byte-string kind and no free-text kind | 8 |
| DG-R4 | **Never, at any level:** private keys, public keys, seed, words, passphrase, storage keys, nonces (secret or public), preimages, payment hashes and secrets, revocation and per-commitment secrets, partial or final signatures, raw transactions, message payload bytes, request or response bodies, session or socket tokens, journal record contents, file paths | 8.1 |
| DG-R5 | **Sealed to a key only the unlocked wallet can derive**, by a public-key construction | 9 |
| DG-R6 | **A public key is trusted only if authenticated** (derived in this run after an unlock, or KB-tagged); otherwise entries wait in memory | 9.4 |
| DG-R7 | **Never blocks and never fails the wallet**; never waits on the journal and never orders before it | 10 |
| DG-R8 | **Each action is captured once, at its boundary** (5, B1 to B20), never inside an engine | 5 |
| DG-R9 | **Never leaves the device by itself**; not in any export of `storage-encryption.md` 11 | 12 |
| DG-R10 | **Nothing on the wire** | 4.3 |
| DG-R11 | **The reader trusts no entry.** Every entry is validated against the table before it is shown, served or exported; one that fails is dropped and counted | 9.7 |
| DG-R12 | **No raw I/O outside a traced boundary**, enforced in CI | 6.3 |
| DG-R13 | **No event, action, port function, record type or message kind without a trace mapping**, enforced at build time | 6.4 |

---

## 2. What the trace is, and what it is not

The trace is one entry per internal action of one program: what came in, what the engines decided and by which rule, what they asked of the ports and what the ports answered, what the runner released and what the executor carried out, what the chain servers, the peers, the journal and the files answered, and how long each took.

| It is | It is not |
|---|---|
| A diagnostic record on the person's device | The journal: never backed up, restored or read by the wallet (DG-R1) |
| Full detail while diagnostic mode is on | The activity record (`local-api.md` 19), the person's durable account, always kept |
| Write-only for the program | Evidence for anyone else. **Anyone who can read and write the data folder can forge whole segments**, because sealing is to a public key (9.2): `dpk` is not secret, and before KB exists nothing authenticates a segment's writer. A trace is therefore not evidence even to its owner, and the reader treats every entry as untrusted input (DG-R11) |
| Bounded, rotating, erasable | The ordinary log (the program's log lines today), unchanged and kept when the mode is off |

**Why the trace must never be an input** (DG-R1). It can be deleted, rolled back or forged by anyone with folder access. The designer, discussing the client's per-state signing secrets, warns that their safe handling is at risk from "attempts to recover from old backups" (Delving t/1242 post 1, on reusing a nonce after a restore). Our records are kept the other way round: the wallet decides from its journal, its anchored batches and the chain (`storage-encryption.md` 6); the trace has no read path into the core. Its only reader is the diagnostics API (11).

---

## 3. Diagnostic mode

### 3.1 States, and the one rule for what is in force

| State | Recorded | Banner |
|---|---|---|
| `off` | Nothing beyond the ordinary log lines (DG-R2) | None, unless the writer failed |
| `on` | Every entry of section 5 | Shown on every screen while on (3.4) |

| Source of `on` | How | Ends |
|---|---|---|
| `build_default` | `GZ_DIAG_DEFAULT_ON` and nothing below turned it off; **never on mainnet** (3.2) | At stop |
| `person` | Settings, or `gazpacho diag on` | At `until` (1 h or 24 h), or at stop for "until restart" |
| `command_line` | `--diagnostics=on\|1h\|24h` at start | As `person`; `on` means until restart |

**What is in force, in one place** (answers B-L2 and settles DG-D8):

1. A command-line flag given at start decides for its run, `off` included.
2. Otherwise, a **timed** choice (`1h` or `24h`) whose `until` has not passed, from the journal (once unlocked) or from a valid `diag.gzk` (before unlock), decides.
3. Otherwise the build default decides: on if `GZ_DIAG_DEFAULT_ON` and the network is not mainnet, else off.

So **every off lasts until the next start**, and so does "on until restart"; only a timed on survives a restart, and only until its `until`. A `diag.gzk` that says "on until restart" (an older file put back) means nothing at start: it is never a source of `on` (fail toward off). With the build default on, turning off therefore lasts until restart (DG-O2: every run is traced); with it off, the next start is off anyway.

**The time limit, fail toward off.** A timed `on` ends at the earlier of `until` on the wall clock and the chosen duration of monotonic time since it was turned on in this run; checked at least every 60 s. At the end: `diag.mode` (to `off`, `time_limit`) is the last entry, the segment is closed, the banner goes, a `settings_changed` activity entry is made.

**Where the choice is kept.** The journal (`local-api.md` 7.5, scope `diagnostics`), and, where KB exists, `diag.gzk` (9.4) for the locked program and the watcher. At unlock the journal's choice replaces the file's under the rule above; if the result is `off`, entries held in memory are discarded unwritten.

### 3.2 The build setting `GZ_DIAG_DEFAULT_ON`

- One CMake option, **`ON` during development** for every build type and every network. It sets one constant read by one function, `gzp_diag_default_on(network)`, which **returns 0 for mainnet whatever the option** (B-L8; DG-T20 is a unit test built now, before mainnet exists).
- `gazpacho --version` and `GET /api/v1/about` say `diagnostics_default`; `program.start` records it.
- DG-T11 prints the value in every CI run; DG-T12 fails a configure that accepts mainnet with the option on, once mainnet acceptance exists.

### 3.3 The command line

| Use | Form |
|---|---|
| At start | `--diagnostics=off\|on\|1h\|24h` |
| While running (local socket) | `gazpacho diag status`, `gazpacho diag on 1h\|24h\|restart`, `gazpacho diag off` |
| Reading (unlocked) | `gazpacho diag show [--level full] [filters] [--follow]`, `gazpacho diag chain <corr>`; `full` asks for the passphrase (echo off or `--passphrase-fd`) |
| Export | `gazpacho diag export --level redacted\|full [filters] --out FILE`; streamed to the file by the command-line process (12.4) |
| Erase | `gazpacho diag erase` (passphrase as above) |

These are the calls of `local-api.md` 20.5; nothing reads the trace files directly.

### 3.4 The banner

While on, `GET /api/v1/status` carries `diagnostics: { "on", "source", "until", "state" }`, and every screen shows above the strip: "Diagnostic mode is on. Gazpacho is keeping a detailed record on this device, until {time | it restarts}. [Turn off]" (proposed wording). Not hideable; shown while locked too (it holds no amount, factory date or identifier, `storage-encryption.md` 8.6 item 3). The terminal prints one fixed line at start when on.

---

## 4. Entries: the schema

### 4.1 Encoding

- One JSON object per line (UTF-8, I-JSON), no line breaks inside. Exports are JSON Lines.
- `"v": 1` in every entry; a reader refuses an unknown version.
- Fields in a fixed order: the common fields, then the type's fields in their declared order. Absent optional fields are omitted, except the scope ids, which are `null` when unset.
- Values: integers as JSON numbers (a 64-bit value that may pass 2^53 is a decimal string); amounts `_sat` or `_msat`; times `_ms` since 1970 UTC; durations `_ms` or `_us`; txids and block hashes as 64 lowercase hex digits in display order (reversed from the order the core keeps, `action.h`); outpoints `txid:index`; enumerations as the names the generated lists give (6.4).

### 4.2 Common fields

| Field | Kind | Meaning |
|---|---|---|
| `v` | u8 | 1 |
| `run` | hex | The run id, as the event stream's (`local-api.md` 10.3) |
| `seq` | u64 | Rises by one per entry in this run, assigned when the entry is made (a gap means a drop, 10.2) |
| `t_ms`, `mono_ms` | u64 | Wall clock; monotonic since the run started |
| `c` | enum | `engine`, `runner`, `port`, `signer`, `wallet`, `chain`, `net`, `journal`, `file`, `timer`, `program`, `api`, `watcher`, `diag` |
| `type` | enum | `<component>.<name>` |
| `corr` | u64 | The `seq` of the root of this chain of cause and effect |
| `cause` | u64 | The `seq` of the direct cause; omitted on a root |
| `factory`, `lobby`, `channel` | local id or `null` | `local-api.md` 7.3's local ids, never a fingerprint, outpoint or key |
| `why` | code | A registered reason code, when the type has one |

### 4.3 Correlation

- **Roots** (`corr` = own `seq`): a message received (`net.recv`), a link event (`net.link`), a chain report taken for the node (`chain.report`), a timer firing (`timer.fire`), an API request (`api.request`), a start, lock or unlock (`program.*`), a watcher check, a periodic summary (`program.counters`).
- **The step.** For every event the executor delivers, `engine.step_begin` is made **before** `keys_command_gate` and `gz_node_handle` (or before each `gz_node_start` call), with `cause` = the root that brought the event. Every port entry made while the step runs (B5 to B12) has `cause` = that `step_begin`. `engine.step_end`, after the node returns, has the same `cause` and carries the outcome; each `engine.action` has `cause` = `step_end`.
- **Carrying out.** `runner.carry` has `cause` = its `engine.action`. An action passed through at once is handed to `execute()` while the step's list is still there. **A held action is handed over later, from inside `gz_runner_confirm`, after the list has been reset** (A R2-L2): so at `submit()` the executor appends the `engine.action` seq of every held action to a FIFO, in list order, and `execute()` takes the next one for each action handed over that was not passed through at once. The runner releases held actions in submission order (`runner.h`), so the FIFO matches; a mismatch of kind between the FIFO's head and the action is itself written (`runner.carry` with `why: fifo_mismatch`) and fails DG-T1; the adapter's own entries (`net.send`, `chain.broadcast`, `journal.batch`, `timer.set`, …) have `cause` = the `runner.carry`. An action held behind a save names, in `runner.carry.after`, the `journal.confirm` that released it.
- **Answers.** An adapter's later answer (a chain HTTP answer, a send's completion) has `cause` = the call's entry.
- **Across processes**, never on the wire (DG-R10): joined after the fact by `msg_digest` (5.6), defined over the plaintext Lightning message at the transport's queue and decrypt points, and in tests by the transport's frame log at the same points (6.5). [OPTIONS DG-D5]

---

## 5. Where every action is captured: the program's I/O as built

### 5.1 The model

The core (`core/`) is pure: `tools/check-core-isolation.sh` proves the compiled core calls nothing outside itself but four memory routines and keeps no mutable state. **But it is not free of calls out.** Inside a step (`gz_node_handle`, `gz_node_start`) it calls, synchronously, the function tables the program hands it in `gz_ports_t` and `gz_node_config_t` (`ports.h`, `node.h`, `funding.h`, `tree.h`). Everything else, saving, sending, broadcasting, watching, timers and notices, the core asks for as **actions**, which the runner (`runner.h`) releases in order, holding outward ones behind earlier saves, to the executor's callback `execute()` (`program/executor.c`), which hands them to the program's adapters. Events come back through the executor's one delivery function, `deliver()`.

So there are three layers of boundary, and every one is traced:

| Layer | What crosses | Boundaries |
|---|---|---|
| The step | Events in; actions out; the outcome | B1 to B4 |
| The synchronous ports | Every call the core makes during a step | B5 to B12 |
| The adapters | Every action carried out, and every answer from the outside world | B13 to B20 |

### 5.2 The boundary table

Each row is one wrapper in one place. "Wrapper" is where the phase 2 hook goes; the entry types are in 5.3 to 5.9.

| # | Boundary | Where, today | Wrapper | Entries |
|---|---|---|---|---|
| B1 | Event delivery | `deliver()`: the only caller of `gz_node_handle`; every event source reaches it (`on_message`, `on_connected`, `on_disconnected`, the chain adapter's `gzp_chain_take`, timers fired in `turn()`, `deliver_command` from the API, `confirm_one`) | In `deliver()` | `engine.step_begin`, `engine.step_end`, `engine.state`, `engine.action`, `engine.refused`, `engine.error` |
| B2 | Start | `start_node()`: the only caller of `gz_node_start`, step by step | In `start_node()` | The same, with `event = start` |
| B3 | Submission | `submit()` → `gz_runner_submit` | In `submit()` | `runner.submit` |
| B4 | Confirmation | `confirm_one()` → `gz_runner_confirm`, then a STORAGE_CONFIRMED event to `deliver()` | In `confirm_one()` | `journal.confirm` |
| B5 | Random port | `gz_random_port_t.fill` = `port_random` | Wrapping `port_random` | `port.random` |
| B6 | Clock port | `gz_clock_port_t.now_ms`, `.mono_ms` = `port_clock`, `port_mono` | Wrapping both | `port.clock` (per step, 5.5) |
| B7 | Key port | `gz_key_port_t.pub`, `.secret`, `.host_pub`, `.host_secret`, `.epoch_ok` = `port_pub`, `port_secret`, `port_host_pub`, `port_host_secret` (`epoch_ok` NULL today); and the round signer's uses of the keys it derives (`program/rsigner.c`, main's a901460f: a slot registered, an envelope signed, a host's round opened, each nonce and partial signature), the same `op=secret` and `op=host_secret` entries, `op=secret` counted with the key port's own | Wrapping each | `signer.key` |
| B8 | Crypto port | `gz_node_crypto_t.verify`, `.point_ok`, `.sign`, `.sign_env`, `.forget` = `port_verify`, `port_point_ok`, `port_sign`, `port_sign_env` (a member's ready through the round signer, main's #329; the same `signer.crypto` `op=sign` entry as `port_sign`), `port_forget` | Wrapping each | `signer.crypto`, `signer.verify` (per step) |
| B9 | Tree crypto | `gz_tree_crypto_t.point_valid`, `.verify`, `.agg_tweak` (the program's provider, `cfg.tree_crypto`) | Wrapping the provider | `signer.tree` (per step) |
| B10 | Tree import | `cfg.tree_import` = `port_tree_import` | Wrapping it | `signer.tree_import` |
| B11 | Wallet port | `gz_wallet_port_t.plan`, `.sign_plan`, `.adopt`, `.release`, `.spend_back`, `.can_plan`, `.note_tx`, `.adopt_plan`, `.forget` (`program/wport.c`, `gzp_wport_*`; under `gzp_fault_port` in test builds) | A tracing `gz_wallet_port_t` around the program's | `wallet.call` |
| B12 | Storage reader | `gz_storage_reader_t.next`, `.rewind` = `rd_next`, `rd_rewind` | Wrapping both | `journal.replay` |
| B13 | Carrying out | The runner's callback `execute()`: every action the runner hands over, of every kind | At the top of `execute()`, and at each place it does not carry one out | `runner.carry`, `runner.drop` |
| B14 | Journal append | `do_save()` → `ex->store.ops->append` (`store_journal.c` over `ports/storage/journal.c` and its `gz_journal_os_t`) | In `do_save()` | `journal.batch`, `journal.failure` |
| B15a | Factory messages | `program/net.c`: `gzp_net_send` (→ `gz_peers_send`), `gzp_net_connect`, `gzp_net_disconnect`, `gzp_net_set_seated`, and the executor's callbacks `on_message`, `on_connected`, `on_disconnected`. The test build's `gzp_net_test_raw` (→ `gz_peers_send_raw`) is a send of its own, traced there as `net.send` with `raw: true` | In those functions | `net.send`, `net.recv`, `net.link` |
| B15b | The transport itself | `ports/net/peers.c`: **every** plaintext message out passes `q_msg()` (factory envelopes and their parts from `gz_peers_send`, and the transport's own frames: `init` in `start_open`, `ping` in `send_ping`, `pong` in `on_message`, `warning` in `refuse()` and where the ignored-message limit warns); **every** plaintext message in leaves `gz_noise_decrypt_body()` in `unit_done()` for `on_message()` (`init`, `ping`, `pong`, `warning`, `error`, envelopes, unknown types) | At those five sending sites and in `on_message()`'s cases; `q_msg()` and `unit_done()` compute `msg_digest` | `net.frame_own`; the digests that `net.send` and `net.recv` carry |
| B16 | Chain HTTP | The one HTTP interface `gz_http` (`chain_http.h`: `request`, `now_ms`, `sleep_ms`), made by `gz_http_curl_create` in exactly two program places: `pchain.c` (the chain adapter) and `wport.c` (the wallet's own chain view) | A tracing `gz_http` around the curl one, at both | `chain.http` |
| B17 | Chain adapter | `pchain.c`: `gzp_chain_watch_tx`, `_watch_outpoint`, `_unwatch`, `_broadcast`, `_broadcast_package`, `gzp_chain_take` | In those functions | `chain.watch`, `chain.broadcast`, `chain.report`, `chain.tip`, `chain.reorg` |
| B18 | Files: the two OS tables | (a) The journal's `gz_journal_os_t` (`ports/storage/journal.h`: `open`, `close`, `pread`, `pwrite`, `sync`, `sync_dir`, `truncate`, `size`, `lock`, `link`, `rename`, `unlink`, `pread_device`, `random`), which the program builds in `store_journal.c` `os_table()` as its `o_*` functions over `gz_journal_os_posix()`. (b) The storage layer's `gz_sc_os_t` (`gz_storage_files.h`: `open`, `write`, `read`, `fsync`, `ftruncate`, `close`, `rename`, `unlink`), which `gzp_wallet_open()` installs as `w->sc.os`: `TEST_OS` (the `t_*` functions) in the test build, `&gz_sc_os_posix` directly in the release build; every `gz_sc_fs_*` operation and direct calls such as `setup_marker_clear()`'s `os->unlink`, `os->open`, `os->fsync` go through it | **The tables themselves**: `os_table()`'s functions become tracing functions, and `gzp_wallet_open()` installs one tracing `gz_sc_os_t` in every build, forwarding to `TEST_OS` or `gz_sc_os_posix`. The logical operations (`gz_sc_fs_read`, `_replace`, `_append`, the journal's `replace_file`, `write_marker`, `load_scan`) only set the file class for the calls they make. **Every journal-library call that takes a table is given the tracing table** (R3-M1): `gz_journal_open` and `gz_journal_open_sealed` through `cfg.os` (today `gzp_journal_store`'s open sets `cfg.os = &s->os`, `os_table()`'s), and `gz_journal_import`, `gz_journal_import_sealed`, `gz_journal_mark_restored`, `gz_journal_mark_restored_sealed` through `os`. Today `gzp_journal_store_import()` and `gzp_journal_store_mark_restored()` pass `NULL`: phase 2 passes the tracing table. **The library has no default table**: its `NULL` fallbacks to `POSIX_OS` are removed and a missing table is `GZ_JOURNAL_ERR_ARGUMENT`. The program's own file calls beside the library in `store_journal.c` (`copy_file()`, `read_file()`, the staged header's `fopen`) go through the same tracing table | `file.op`, `file.summary` |
| B19 | API server | `ports/api`: every response goes out through `gz_respond` (`http.c`), with the route from `gz_route_pattern` | In `gz_respond` | `api.request` |
| B20 | Program | `main.c` start and stop; the unlock and lock paths (`store_unlock.c`); the KDF helper (`sc_kdf.c`: `fork`, `execl`); the timer table (`timer_set`, `timer_cancel`, firing in `turn()`); `gzp_os_random` and the clock helpers (`options.c`) for the program's own draws and reads; the signer library `gz_sg_*` (today only `program/sweep.c`) | In each | `program.*`, `timer.*`, `signer.request`, `signer.answer`, `program.counters`, `clock.jump` |

**Not boundaries, by decision:** the ordinary log (`gzp_log`, stdout) is the log itself; `poll()` in `turn()` waits and moves nothing; the **wake pipes** (the self-pipe reads and writes in `ports/api/derive.c`, `events.c`, `route.c`, `ports/chain/chainw.c` and `program/main.c`) only wake a thread and carry no data out of the process; the diagnostic writer is the trace itself. Test-only code (`journal_standin.c`, `store_powercut.c`, `faults.c`, the test passphrase file in `main.c`) is listed in the no-bypass allow-list as test-only (6.3) and traced only where it acts for the program.

**Where signing happens today** (A-H1). The MuSig2 signing engine runs **inside the core**, with libsecp256k1 on the context the program gives (`cfg.secp`); it gets secret keys through the key port (B7) and envelope and terms signatures through the crypto port's `sign` (B8). The signer library (`gz_sg_*`) is called only by the sweep (`program/sweep.c`). So the "signer" group is B7 to B10 plus `gz_sg_*` (B20), and the outcome test (DG-T1 item 6) asserts that a signing round produces `signer.key op=secret` entries, more than zero, equal in number to the key port's own count. When the signer migration replaces the key port with `gz_sg_*`, the same entry types cover it.

### 5.3 Engine and runner (B1 to B4, B13)

| Type | Fields |
|---|---|
| `engine.step_begin` | ids; `event` (the `GZ_EVENT_*` name, or `start`); `sub` (the event's own kind: message kind, chain report kind, command code, timer id) |
| `engine.step_end` | `step` (the `step_begin`'s `seq`); `status` (`gz_status_t` name); `actions` (u16); `step_us`; `gate` (`none`, `ready`, `join`: what `keys_command_gate` opened) |
| `engine.state` | ids; `area` (the engine); `before`, `after` (names from the engine's declared state enumeration); `counters` (declared public counters only) |
| `engine.action` | ids; `index` (its place in the list); `area`; `action` (`GZ_ACTION_*` name); `rule` (rule id, 18 item 3); `why`; and by kind: SAVE `batch_incarnation`, `batch_sequence`, `records`, `record_types`; SEND `peer`, `kind`, `size`; BROADCAST `txid`; BROADCAST_PACKAGE `txid`, `child_txid`, `parent_size`, `child_size`; SET_TIMER `timer`, `delay_ms`; CANCEL_TIMER `timer`; WATCH_TX `txid`, `depth`, `gen`; WATCH_OUTPOINT `outpoint`, `depth`, `gen`; UNWATCH `is_tx`, `txid` or `outpoint`; NOTIFY `code` (never its bytes); CONNECT `peer`, `key_epoch`, `key_index`; DISCONNECT `peer`, `why`; SET_SEATED `peer`, `seated` |
| `engine.refused` | ids; `area`; `what` (`message`, `command`, `chain_report`); `kind`; `rule`; `why` |
| `engine.error` | `area` (`gz_node_error_area`); `status`; `fatal` |
| `runner.submit` | `step`; `outcome` (`ok`, `refused`, `failed`, `storage_broken`); `passed` (handed to `execute()` at once); `held` (waiting for saves) |
| `runner.carry` | `action` (the `engine.action`'s `seq`); `kind`; `after` (the `journal.confirm`'s `seq`, when it was held); `outcome` (the adapter's immediate result: `ok`, `failed`, `backlog_full`, …, from the generated list) |
| `runner.drop` | `action`; `kind`; `why`: `storage_broken` (`do_save` skips after a failure), `fatal` (nothing reaches a failed incarnation), `unknown_action`, `start_resend_counted` (a send during a start, counted not sent), `test_fault` (a test build's fault switch took it), `test_drop_view` |

**Reading it.** An `engine.action` with a `runner.carry` was carried out; with a `runner.drop`, it was not, and why; with neither, it was never handed over (the list was refused, or the incarnation ended first), which `runner.submit` and `engine.error` say.

### 5.4 Journal (B4, B12, B14)

| Type | Fields |
|---|---|
| `journal.replay` | `pass` (u32, per start); `event` (`rewind`, `batch`, `end`); on `batch`: `batch_incarnation`, `batch_sequence`, `records`, `record_types`; on `end`: `batches`, `records` |
| `journal.batch` | `batch_incarnation`, `batch_sequence` (the runner's id, `runner.h`); `records`; `record_types` (u32 types, `journal.md` 9); `bytes`; `anchored`; `outcome` (`stored`, `failed`); `append_us`, `sync_us`, `mark_us`; `random_draws` (the storage layer's nonce draws for it) |
| `journal.confirm` | `batch_incarnation`, `batch_sequence`; `released` |
| `journal.start` | `incarnation`; `torn_tail_cut_bytes`; `restore_marker`; `start_rule` |
| `journal.failure` | `stage` (`append`, `sync`, `mark`, `guard`, `bundle`, `penalty`, `cut`); `why`; `poisoned` |

`journal.replay` makes one entry per batch read: a start reads every batch at least once, so a long journal makes many entries; they are cheap and the cap rotates them (DG-D12).

### 5.5 Synchronous ports (B5 to B12): per call, or per step

Ports the core calls many times a step are **summarised per step**: every call passes the wrapper, which counts, and one entry is made at `step_end` (DG-D12). The rest are one entry per call.

| Type | Per | Fields |
|---|---|---|
| `port.random` | call | `purpose` (`ordinary`, `secret`); `len`. **Never the bytes** |
| `port.clock` | step | `now_calls`, `mono_calls`; `now_first_ms`, `now_last_ms`; `mono_first_ms`, `mono_last_ms` |
| `signer.key` | call | ids; `op` (`pub`, `secret`, `host_pub`, `host_secret`, `epoch_ok`); `epoch`; `index`; `path` (`scoped`, `derived`, `host`: which branch of `port_secret` answered); `outcome` (`given`, `none`). **Never the key** |
| `signer.crypto` | call | ids; `op` (`sign`, `forget`); `key_role` (`host`, `lobby`); `epoch`; `index`; `outcome` |
| `signer.verify` | step | `verify_ok`, `verify_failed`, `point_ok`, `point_bad`; and **one `signer.crypto` entry per failure** (`op` `verify` or `point_ok`, `outcome` `failed`) |
| `signer.tree` | step | `point_valid_calls`, `verify_ok`, `verify_failed`, `agg_tweak_calls`, `agg_tweak_failed` |
| `signer.tree_import` | call | `outcome` (`ok`, `refused`, with the import's code) |
| `wallet.call` | call | `op` (the nine `gz_wallet_port_t` functions); `amount_sat`; `feerate_sat_per_kvb`; `txid` (for `sign_plan`, `spend_back`); `index`; `fee_sat`; `must_spend` (outpoint); `n_inputs`; `outcome` (`1`, `0`, `-1`); `have_sat`, `n_coins` (for `can_plan`); `us`. **Never transaction bytes**, never the script (it is the factory's or the wallet's own) |

The wallet port's own chain traffic goes through B16 and its files through B18, each with `cause` = the `wallet.call` when made inside one.

### 5.6 Network (B15)

| Type | Fields |
|---|---|
| `net.send` | ids; `peer`; `kind`, `kind_name`; `size`; `outcome` (`queued`, `sent`, `no_link`, `too_large`, `reserved_kind`, `failed`); `raw` (test build's `gzp_net_test_raw` only); `frame_digests` (one `msg_digest` per Lightning message queued: one, or one per part, at most 64); the declared fields (5.6.1) |
| `net.recv` | ids; `peer`; `kind`, `kind_name`; `size`; `outcome` (`delivered`, `refused`, `duplicate`, `unknown_kind`, `too_large`, `bad_envelope`); `why`; `frame_digests` (the digests of the Lightning messages it came in, one or one per part); the declared fields |
| `net.frame_own` | The transport's own messages (B15b): `peer`; `dir` (`out`, `in`); `type` (`init`, `ping`, `pong`, `warning`, `error`, `unknown`, and the BOLT 1 type number); `size`; `msg_digest`; `outcome` (`queued`, `queue_full`, `accepted`, `refused`, `ignored`, `counted_only`); `why` (the transport's `gz_peer_why_t` name). **Never the text** of a warning or an error, never the init's features beyond their count, never ping or pong padding |
| `net.link` | `peer`; `event` (`connect_asked`, `connecting`, `handshake_ok`, `handshake_failed`, `init_ok`, `init_refused`, `ping_late`, `closed`, `seated`, `unseated`); `outbound`; `key_epoch`, `key_index`; `why`; `latency_ms`. **No address**: the host is named by `peer` (A-M5, B-M7) |

`peer` is `gzp_peer_id`: the first 8 bytes of SHA-256 over the peer's 33-byte key, as today's log prints.

**`msg_digest`** (A R2-M1) is the first 8 bytes of SHA-256 over **one plaintext Lightning message, type included, exactly as passed to `q_msg()` on the sending side and exactly as returned by `gz_noise_decrypt_body()` on the receiving side**: the same bytes on both sides of a link, before encryption and after decryption. A factory message the transport splits into envelope parts (`messages.md` 5) is several Lightning messages with one digest each. `q_msg()` and `unit_done()` compute it; `gz_peers_send` returns the digests of what it queued to `program/net.c` for `net.send`, and the receive event carries the digests of what was delivered for `net.recv`.

#### 5.6.1 Declared message fields

Counts, numbers, stages, reasons, amounts, heights, txids and outpoints may be declared; keys, nonces, signatures, signed digests, payment hashes and free text may not. The full table is appendix A (5.10), one row per kind of `messages.md` and `channel.md`, generated against the kind list (6.4). Examples:

| Message | Declared | Never |
|---|---|---|
| `lobby_status` | `stage`, `seats`, `ready`, `terms_version`, `reason` | — |
| `ready` | `seat`, `terms_version`, `payout_script` (kind `script`) | factory key, contribution key, binding signature |
| `round_propose` | `round`, `attempt`, `items`, `payout_scripts` (count) | every digest and key |
| nonce and partial-signature messages | `round`, `attempt`, `items` | every nonce and partial signature |
| `round_abort` | `round`, `attempt`, `reason` | `detail` (peer's free text) |
| channel updates (Slice 2) | `commitment_number`, `htlc_id`, `amount_msat`, `cltv_expiry`, `fee_sat` | `payment_hash`, preimage, per-commitment secret and point, signatures, nonces |

### 5.7 Chain (B16, B17)

| Type | Fields |
|---|---|
| `chain.http` | `server` (the server's id, `local-api.md` 20.3; for the wallet's view, `wallet`); `call` (u64); `op` (the request's endpoint **template** from the Esplora adapter's closed list: `tip_height`, `tip_hash`, `block_header`, `block_txids`, `tx_status`, `tx_hex`, `outspend`, `post_tx`, `post_package`, `fee_estimates`, `address_utxo`, `scripthash_txs`; generated from `esplora.c`, 6.4); `subject_txid`, `subject_outpoint`, `subject_height` (at most one); `result` (`gz_http_result` name); `http` (status); `latency_ms`; `size` |
| `chain.watch` | `op` (`watch_tx`, `watch_outpoint`, `unwatch`); `txid` or `outpoint`; `depth`; `gen`; `outcome` |
| `chain.broadcast` | `txid`, `child_txid`; `vsize`; `fee_sat`; `rate_sat_per_kvb`; `outcome` (`gz_broadcast_outcome_t` name); `why`; `server`. Never the bytes |
| `chain.report` | The event the node gets: `report` (the chain event kinds, generated); `txid` or `outpoint`; `confirmations`; `spent_by`; `height`; `hash` |
| `chain.tip` | `height`; `hash`; `servers_agreeing`; `operators`; `state` |
| `chain.reorg` | `from_height`, `from_hash`, `to_height`, `to_hash`, `depth` |

### 5.8 Files (B18)

| Type | Fields |
|---|---|
| `file.op` | `table` (`journal`, `storage`); `call` (the table function: `open`, `close`, `read`, `pread`, `write`, `pwrite`, `sync`, `fsync`, `sync_dir`, `truncate`, `ftruncate`, `size`, `lock`, `link`, `rename`, `unlink`, `pread_device`, `random`; generated, 6.4); `file` (the **class**, from a closed table: `key_file`, `journal`, `journal_tmp`, `journal_lock`, `mark`, `guard`, `starts`, `attempts`, `setup_marker`, `change_mark`, `receive_mark`, `watch_bundle`, `watch_penalties`, `watch_log`, `socket_token`, `folder_lock`, `folder`, `device`, `backup`, `backup_staged`, `restore_marker`, `diag_key`, `diag_run`, `other`); `bytes`; `outcome`; `errno_name`; `us`. **Never a path** (DG-R4): the tracing table maps the path's last name to a class at `open`, `link`, `rename` and `unlink`, keeps a descriptor-to-class map for the other calls, and writes `other` for a name it does not know |
| `file.summary` | The calls made **inside one journal append or one start's scan**, counted instead of listed (DG-D18): `within` (`journal.batch`'s or `journal.start`'s `seq`); per `call`, the count, the bytes and the total `us`; every **failed** call is still a `file.op` of its own |

**Every call through either table is traced** (B R2-M1): a `file.op` per call, except the calls made inside a journal append (from `do_save()` until it returns) and inside a start's scan (from `begin()` until it returns), which are counted into one `file.summary` with `cause` = the `journal.batch` or `journal.start`. The tracing table knows which by a flag the store sets around those two operations, on the one thread that runs them. **A restore's calls** (staging the backup, `gz_journal_import_sealed`, `gz_journal_mark_restored_sealed`) are rare and among the most safety-relevant, so they are **never summarised**: each is a `file.op`, with `cause` = the `api.request` or `program.*` entry that started the restore. `random` calls are counted the same way (`journal.batch.random_draws`).

### 5.9 Program, timers, API, watcher (B19, B20)

| Type | Fields |
|---|---|
| `program.start` | `version`; `commit`; `build_type`; `test_build`; `sanitizer`; `diag_default_on`; `network`; `options` (names only); `data_folder_id` (keyed, below; B-L6) |
| `program.previous_run` | `ended` (`clean`, `no_stop_entry`, `never_unlocked_unwritten`); `run` |
| `program.stop` | `why`; `uptime_ms` |
| `program.lock` / `program.unlock` | `outcome`; `step`; `derive_ms`; `why`. Never the passphrase |
| `program.kdf` | `outcome` (`ok`, `crashed`, `no_memory`, `no_answer`); `ms`. The helper process (`sc_kdf.c`) |
| `program.settings` | `scope`; `field`; `old`, `new` **only for fields whose kind is a number, an enumeration or a boolean**; for every other field (server lists, relay URLs, host entries, keys) only `changed: true` and, for lists, `count_before`, `count_after` |
| `program.recovery` | `found` (`torn_tail`, `restore_marker`, `bundle_newer`, `penalty_file_short`, `setup_marker`, `node_rebuilt`); `why` |
| `program.counters` | Every 60 s and at stop: draws of the program's own random source by purpose (`session_token`, `socket_token`, `run_id`, `storage_nonce`, `other`) and count; clock reads outside the core by caller (`options.c`'s helpers, `ports/api/util.c`, `ports/chain/chainw.c`, `program/main.c`); ring drops so far |
| `clock.jump` | `wall_delta_ms` against the monotonic clock, when the two disagree by more than 2 s between two reads in `gzp_wall_ms` |
| `timer.set`, `timer.cancel`, `timer.fire` | ids; `timer`; `area`; `delay_ms`; `due_mono_ms`; `late_ms` (fire); `replaced` (set) |
| `signer.request` / `signer.answer` | The `gz_sg_*` call (`op`, from the generated prototype list), `key_role`, `kind`, `tag`, `round`, `item`; `outcome`, `why` (`gz_sg_err_t` name), `duration_us`. Never a signature, nonce, digest or key |
| `api.request` | `method`; `route` (the template, `gz_route_pattern`); the path's local ids; `status`; `code`; `duration_ms`; `session` (local number); `fresh_sign_in`; `via` (`http`, `socket`); `peer_check` (`same_user`, `other_user`, `unavailable`: the outcome of `ports/api/peer.c`'s check, `local-api.md` 3.4). Never a body, header value or query value |
| `watcher.check`, `watcher.publish` | 1.0.0, as draft 1 |

`data_folder_id`: the first 8 bytes of HMAC-SHA256(`folder_key`, absolute path), where `folder_key` is 32 random bytes made once and kept in `diag/run.key` (owner-only, plain). It tells two data folders apart within one person's exports and reveals nothing about the path or the account name.

### 5.10 Appendix A: the field registry

Written with phase 2 (DG-2, DG-3) and reviewed with it: every type, every field, its kind, and every enumeration. The enumerations that mirror code (`GZ_EVENT_*`, `GZ_ACTION_*`, record types, message kinds, chain report kinds, `gz_status_t`, `gz_sg_err_t`, `gz_broadcast_outcome_t`, `gz_http_result`, the Esplora endpoints, the port functions, the file classes) are **generated from the headers**, and the check of 6.4 compares the hand-written registry with them both ways.

---

## 6. Completeness: the six requirements

### 6.1 The requirements and where each is met

| # | Requirement (`diag-completeness.md`) | How | Enforced by |
|---|---|---|---|
| C1 | One choke point at the runner/executor boundary | Events at `deliver()` and `start_node()`, the only callers of `gz_node_handle` and `gz_node_start`; actions at their return (`engine.action`), their submission (`runner.submit`) and their carrying out or not (`runner.carry`, `runner.drop`, at `execute()`) | `check-diag-hooks.sh` (6.2); DG-T1 |
| C2 | Every port wrapped | B1 to B20, one wrapper each (5.2) | `check-diag-coverage.py` lists every port function and fails on one with no wrapper (6.4); `check-diag-io.sh` (6.3) |
| C3 | No bypass | No raw-I/O symbol in any object but the boundary objects allowed for it | `check-diag-io.sh`, required CI; DG-T15 |
| C4 | No silent new types | Every enumerator and port function has a mapping | `check-diag-coverage.py`, `-Wswitch-enum` under WERROR; DG-T16 |
| C5 | Proved on real runs | DG-T1 against the journal file, bitcoind and the peer's frame log, exact-once both ways, with the cause chain | DG-T1, DG-T2 on every multi-process scenario and hostile case (6.5) |
| C6 | Limits stated | Section 7 | Review |

### 6.2 `tools/check-diag-hooks.sh`: one place per boundary

Fails if `gz_node_handle` is called anywhere but `deliver()`, `gz_node_start` anywhere but `start_node()`, `gz_runner_submit` anywhere but `submit()`, `gz_runner_confirm` anywhere but `confirm_one()`; if a port table field of `gz_ports_t`, `gz_node_config_t` (`keys`, `crypto`, `tree_crypto`, `tree_import`, `wallet`) or `gz_storage_reader_t` is assigned anything but its tracing wrapper; if `gz_http_curl_create`'s result reaches `gz_esplora_create` without the tracing `gz_http`; **if `gz_sc_os_posix` or `gz_journal_os_posix` is referenced anywhere but the two tracing tables of B18, their own definitions in `ports/storage`, and objects listed `test-only`** (B R2-M1); **if any `gz_journal_open`, `_open_sealed`, `_import`, `_import_sealed`, `_mark_restored` or `_mark_restored_sealed` call outside `ports/storage` and `tests/journal` passes `NULL` or `0` as its table, or passes a `gz_journal_config_t` whose `.os` is not assigned before the call in the same function** (R3-M1; a reference check alone cannot see a `NULL`); **if `ports/storage/journal.c` contains a fallback from a missing table to `POSIX_OS`** (the pattern `if (!os)` or `->os ?` followed by `POSIX_OS`); **if any function of the `ports/net` public API (`gz_peers_*`, `gz_conn_*`) is called outside `ports/net` itself (`peers.c` uses `gz_conn_listen`), `program/net.c`, `tools/gz-net` and the transport's own tests**, and `gz_peers_send_raw` anywhere but the test build's `gzp_net_test_raw`; if a `net.frame_own` hook is missing at any of B15b's five sending sites or `on_message()`'s cases (the check lists the `q_msg(` calls in `peers.c` and requires each to be one of the named sites); if `gzp_diag_emit` is called outside the boundary files. Source-level, comments and strings blanked first (as `check-signer-boundary.sh` does).

### 6.3 `tools/check-diag-io.sh`: no raw I/O outside a boundary (DG-R12)

Modelled on `check-signer-boundary.sh`, on **object files** (`nm -u`), so a macro cannot hide a call:

- **Symbols:** `socket`, `connect`, `accept`, `accept4`, `bind`, `listen`, `getaddrinfo`, `send`, `sendto`, `sendmsg`, `sendfile`, `recv`, `recvfrom`, `recvmsg`, `read`, `pread`, `write`, `pwrite`, `writev`, `pwritev`, `fwrite`, `splice`, `copy_file_range`, `open`, `open64`, `openat`, `creat`, `fopen`, `fdopen`, `dup2`, `mmap`, `rename`, `renameat`, `link`, `linkat`, `symlink`, `unlink`, `unlinkat`, `mkdir`, `mkdirat`, `truncate`, `ftruncate`, `fsync`, `fdatasync`, `sync_file_range`, `fork`, `vfork`, `execve`, `execv`, `execl`, `execvp`, `posix_spawn`, `posix_spawnp`, `popen`, `system`, `syscall`, `getrandom`, `getentropy`, `clock_gettime`, `time`, `gettimeofday`, every `curl_*` entry point, **and the two OS tables `gz_sc_os_posix` (undefined data) and `gz_journal_os_posix` (undefined function)**, so that an object reaching the posix tables is held to the same allow-list as one calling libc.
- **Objects scanned:** every object of the program's own libraries and executables (`program/`, `ports/`, `wallet/`, `signer/`). `core/` is already held to more by `check-core-isolation.sh`. Third-party libraries (libcurl, libsodium, OpenSSL, libsecp256k1, llhttp) are not scanned: they are reached only through boundaries (7).
- **The allow-list** `tools/diag-io-allowed.txt`: `OBJECT<TAB>SYMBOL<TAB>BOUNDARY`, each line naming the boundary of 5.2 that wraps it, or `test-only` (an object linked only into `gazpacho-test`, which the release break-check `tests/program/release_build.py` already separates), or `log` (`options.c`'s stdout), or `diag` (the writer), or `wake_pipe` (a self-pipe; not a boundary, 5.2), or `peer_check` (the local API's same-user check, B19), or `anon_memory` (an anonymous mapping, `MAP_ANONYMOUS` with no file: memory, never I/O; not a boundary). A use not on the list fails (growth); a line with no use fails (stale).
- **Required in CI**, with a self-test (DG-T15) that links a planted object calling `send` and expects failure.

**Raw I/O today that sits outside the wrappers of 5.2** (from `main`, read 2026-12-08), and the phase 2 change for each:

| Where | Calls | Phase 2 |
|---|---|---|
| `program/datadir.c` (folder lock, role and network marker, folder sync) | `open`, `write`, `fsync`, `mkdir`, `unlink` | Moved onto `gz_sc_os_t` (B18), file classes `folder_lock`, `other` |
| `ports/api/session.c` (the socket token file) | `open`, `write`, `fsync`, `rename`, `unlink` | Moved onto `gz_sc_os_t` (B18), class `socket_token` |
| `ports/storage/journal.c` (its default OS table, and a read of `/dev/urandom`) | `open`, `fsync`, `read` | The OS table is B18's; the `/dev/urandom` read goes through the storage random source (`sc_core.c`), counted in `program.counters` |
| `program/api_calls.c` (`time(NULL)` for a deadline) | `time` | `gzp_wall_ms()` (B20) |
| `program/store_unlock.c` (the release build installs `&gz_sc_os_posix`; `setup_marker_clear()` calls the table directly) | the posix table | The tracing `gz_sc_os_t` in every build (B18) |
| `program/store_journal.c` (`os_table()` over `gz_journal_os_posix()`) | the posix table | Its `o_*` functions become the tracing table (B18) |
| `program/store_journal.c`: `copy_file()` (stages the backup), `read_file()` (used by `gzp_journal_store_import()`, `gzp_journal_walk()`, `gzp_journal_dump()`), the staged header's `fopen` in `gzp_journal_store_import()` | `open`, `write`, `fsync`, `close`, `fopen`, `fread` | Moved onto the tracing journal table (B18), file classes `journal`, `backup_staged`, `backup` |
| `ports/storage/journal.c`: its private `POSIX_OS` and the `NULL` fallbacks to it in the open, `gz_journal_import_sealed` and `gz_journal_mark_restored_sealed` | the posix table | The fallbacks removed (B18, R3-M1); `POSIX_OS` reached only through `gz_journal_os_posix()`, held by 6.2 |
| `ports/api/peer.c` (the same-user check: a netlink socket, `sendto`, reads of `/proc/net/tcp`) | `socket`, `sendto`, `recv`, `open`, `fopen`, `read` | `peer_check`: read-only, moves no data out; its outcome is `api.request.peer_check` (5.9) |
| Self-pipes in `ports/api/derive.c`, `events.c`, `route.c`, `ports/chain/chainw.c`, `program/main.c` | `read`, `write` on a pipe | `wake_pipe` |
| `program/executor.c`: `zero_block()` (the engines' signing, exit and close blocks, zeroed pages made once per process; main's #352) | `mmap` (`MAP_ANONYMOUS`, no file) | `anon_memory`: memory, never I/O [DEVIATION D-208-19] |
| `ports/api/util.c`, `ports/chain/chainw.c`, `program/main.c` | `clock_gettime` | B20 clocks: counted by caller in `program.counters` |
| `ports/storage/crypto/sc_misc.c` | `mkdir` | B18 (through the storage table in phase 2; until then its own row) |
| `ports/api/fake/fake_backend.c` | `time` | `test-only` |
| `program/main.c` (the test passphrase file) | `open` | `test-only` |
| `ports/net/conn.c`, `peers.c` (B15b; `getaddrinfo` included, which names hosts but writes no entry of its own: the host is the `peer` of `net.link`); `ports/chain/http_curl.c`; `ports/api/server.c`; `sc_files.c`, `sc_core.c`, `sc_kdf.c`; `options.c`; `executor.c` (`poll`) | as their role | Allowed, as B15, B16, B19, B18, B20; `poll` as "not a boundary" |
| `journal_standin.c`, `store_powercut.c` | file calls | `test-only` |

### 6.4 `tools/check-diag-coverage.py`: no silent new types (DG-R13)

Generates, from the headers on every build:
- every `GZ_EVENT_*` (`event.h`), `GZ_ACTION_*` (`action.h`), chain event kind (`event.h`), `gz_status_t`, `gz_broadcast_outcome_t`, `gz_http_result`;
- every record type (`journal.md` 9 and the record headers) for `record_types` names;
- every message kind of `messages.md` and `channel.md` (from the code's kind table);
- every function-pointer field of `gz_random_port_t`, `gz_clock_port_t`, `gz_key_port_t`, `gz_node_crypto_t`, `gz_tree_crypto_t`, `gz_wallet_port_t`, `gz_storage_reader_t`, `gz_http`, `gz_sc_os_t`, `gz_journal_os_t`, the `cfg.tree_import` hook, and every `gz_sg_*` prototype of `signer.h`; the BOLT 1 message types the transport handles (`GZ_LN_*`) and its `gz_peer_why_t` reasons;
- the Esplora endpoint list (`esplora.c`).

It fails if any generated value has no entry in the code's mapping table (`program/diag_types.h`) or in appendix A, if either names a value that no longer exists, or if a port function has no wrapper (with 6.2). In the C mapping, every `switch` over these enumerations lists every value and has no `default`, built with `-Wswitch-enum` under `GZ_WERROR`, so the compiler fails first. DG-T16 adds a planted enumerator and expects failure.

### 6.5 Proved on real runs

DG-T1 (16) is the proof. Its ground truth comes from **outside the traced path**:

| What | Ground truth | Join |
|---|---|---|
| Journal batches | The journal file, read back after the run by `tools/gz-journal dump` (its own reader, not the program's store code; phase 2 lets it open the sealed format with the test passphrase on a file descriptor) | Every kept batch appears exactly once as `journal.batch` (`stored`), with the same (incarnation, sequence), record count and types; every `journal.batch stored` is in the file |
| Broadcasts | bitcoind's RPC (`getrawmempool`, `getblock` verbosity 1 over the run's blocks), filtered to transactions spending the run's coins or paying its scripts | Every such txid appears as `chain.broadcast` (or `watcher.publish`) in some process's trace, or is accounted for as a third party's (the hostile cases' "anyone" script, which logs its own); every `chain.broadcast accepted` is in the mempool or a block |
| Messages | Each process's **transport frame log**: a test-build log, written when the test asks for it (`--test-frame-log 1`), by `ports/net/peers.c` itself in `q_msg()` and in `unit_done()` after `gz_noise_decrypt_body()`, the only two places a plaintext Lightning message enters or leaves the encryption, giving direction, peer, type, length and `msg_digest`. It is written by the transport, not by the trace's hooks, and it is the same byte string the digest is defined over (5.6) | Every frame out is exactly one digest of one `net.send` (factory messages and their parts) **or** one `net.frame_own` (`dir: out`) in the sender's trace; every frame in is exactly one digest of one `net.recv` or one `net.frame_own` (`dir: in`) in the receiver's; every frame out of one process is a frame in of its peer unless a `net.link closed` comes first. A frame with neither entry is a bypass: an own frame is recognised by its **site** (`net.frame_own` is made only at B15b's named sites), never by its type, so a message sent under a transport type from elsewhere is still caught |
| Cause chains | The entries themselves | Each `chain.broadcast` and `net.send` reaches, by `cause`, an `engine.action`, its `engine.step_end`, its `engine.step_begin` and a root |

A **planted-bypass mutant** (a test-build switch that queues one message by calling `gz_peers_send_raw` from outside `gzp_net_test_raw`, one that queues a `ping` from a site other than `send_ping`, one that appends a batch without `do_save`, and one that runs a restore with `gz_journal_import_sealed(…, NULL, …)` as the code does today) must fail DG-T1 or DG-T22. Because the frame log and the journal file are below the hooks, a bypass shows as a frame or a batch with no entry: the test can fail for the failure it exists to find.

**Where it runs:** every multi-process regtest scenario (`tests/program/slice1.py`, `two_process.py`, `slice15.py` with S1 to S13 as they land, the cases of `docs/design-2026-12/THREAT-MODEL-2.md` 5 on `main` today: `never_fund.py`, `fund_late.py`, `funding_package.py`, `replace_funding.py`, `withhold_ack.py`, `replay_propose.py`, `abort_partials.py`, and the hostile suite `tests/hostile/` when it exists). Long scenarios run nightly on GitHub (`deep-checks.yml`); each PR that touches a boundary runs `two_process.py` and `slice1.py` (labelled, not `slow`).

---

## 7. What the trace cannot see

1. **Inside third-party code**: libsecp256k1 (MuSig2 and BIP 340 inside the core's signing engine and the ports), libsodium, OpenSSL, libcurl, llhttp. Only their calls and answers at our boundaries.
2. **Inside bitcoind and the chain servers**: only their HTTP answers (B16) and, in tests, bitcoind's RPC.
3. **The browser side of the interface**: what the person clicked is seen only as the `api.request` it caused; a click that sends no request is not seen.
4. **The kernel and the OS**: scheduling, the page cache, a process of the same account.
5. **A crash mid-write**: the last complete frame stands (9.5); what was in the ring and not yet written is lost.
6. **A power cut**: up to the last `fdatasync`, at most about 1 s (9.5).
7. **Ring drops**: counted (`diag.dropped`), not recovered (10.2).
8. **Before the first unlock with no KB**: held in memory, lost if the run stops locked (9.4, DG-D1).
9. **The core's internal computation**: only what the step explanation reports (state names, rule ids, counters), not the engine's full state.
10. **Summarised calls** (DG-D12): individual clock reads, verifications and the program's own random draws are counted, not listed.
11. **Test-only code** listed `test-only` in 6.3.
12. **A writer that has failed** (10.2): nothing after the failure, said in status.
13. **The transport's handshake** (the three Noise acts) and its byte-level queue: only `net.link` events and the plaintext messages of B15b, not the ciphertext or its partial writes.

---

## 8. Secrets cannot leak: the allow-list

### 8.1 Never, at any level (DG-R4)

| Never written | Note |
|---|---|
| Private keys of every kind; BIP 32 extended keys; the seed; the 24 words or any three in order; the passphrase; every storage key and subkey, KB, `dsk`, `folder_key` | Secrets |
| Secret **and public** nonces | Owner's list; fail closed |
| Partial **and final** signatures, every kind | Owner's "never the signature" |
| Preimages, payment secrets, **payment hashes**, revocation and per-commitment secrets and points, the shachain seed | Secrets or one step from them; the hash identifies a payment across nodes |
| **Public keys** | Peers by `peer` id |
| Raw transactions, PSBTs, message payload bytes, random bytes | They carry signatures, nonces or secrets |
| Journal record contents; bundle, penalty and key file contents | Owner's "journal contents" |
| Request and response bodies, header and query values, session and socket tokens and their digests | `local-api.md` 1, 5.5 |
| **Free text**: peers' text, error strings, names, server URLs and addresses, host addresses, **file paths** | Cannot be allow-listed |

### 8.2 The mechanism

- **One table in the code** (`program/diag_types.h`): every entry type, its fields in order, one kind each. The writer formats only through it; there is no call that takes a field name at run time.
- **Closed kinds**: `u8` to `u64`, `i64`, `bool`, `enum` (generated or declared), `code`, `sat`, `msat`, `height`, `ms`, `us`, `txid`, `outpoint`, `block_hash`, `script` (at most 80 bytes, hex), `local_id`, `peer_id`, `digest8`, `list_digest8` (at most 64), `list_u32` (at most 64), `counters`, `const_str` (compile-time table). **No kind for arbitrary bytes or text; no `endpoint` kind** (addresses are not written at all).
- **Size**: at most 4 KiB per entry; longer is cut at a field boundary with `"cut": true`.
- **What it does not stop**: a secret passed into a field of a 32- or 8-byte kind by a coding error. The secret scan catches that (8.3).

### 8.3 The secret scan (DG-T2)

Required in CI, on the scenarios of 6.5. The test build's `--test-secrets-out FD` writes every secret the run handled (the seed, the words, the passphrase, MSK and every subkey, KB, `dsk`, `folder_key`, every private key derived, every secret draw of the random port, every secret and public nonce, every partial and final signature, every preimage and payment secret, the session and socket tokens).

**The flag is guarded** (B-M9):
- compiled only into `gazpacho-test`; `tests/program/release_build.py` checks the release binary has neither the option string nor its code, as for the other test switches (DG-T18);
- accepted **only on regtest**: on any other network the program refuses to start, with an error, **before** reading a key file, deriving anything or opening the data folder (DG-T18 runs it on signet and expects the refusal and no output on the descriptor);
- **the descriptor must be a pipe** (B R2-L3): the program checks it with `fstat` and `S_ISFIFO` before anything is derived and refuses to start otherwise, so no file holding the secrets ever exists and the raw-folder scan cannot find one.

**What is scanned**, per process:
- the decrypted trace through the API, every segment, both levels;
- every export (both levels) and every API answer of section 11;
- the ordinary log (stdout, stderr);
- **the raw bytes** of the whole data folder, the runtime folder and the work folder (B-L7): a bug that writes plaintext anywhere is seen.

**The runs** (`tests/program/diag_secrets.py`): the ping run of a host and a member; a **channel leg** (a host, a payer and a payee open stand-in channels and pay one invoice, so that per-commitment secrets are revealed both ways, a payment secret is made and an onion is peeled: `channel_secret_host`, `channel_secret_member`, `channel_secret_received`, `channel_secret_penalty`, `payment_secret`, `onion_shared_secret`, and from the node core's test-build note (`gz_node_config_t` `test_secret`, handed to the payment engine as `gz_pay_note_t`) `pay_secret` (every secret the channel part derives for a payment: preimages, payment secrets, onion session keys), `preimage` (the payee's, as drawn) and `preimage_received` (the payer's and the host's, from the fulfil), each required of the process that handles it; `preimage_external`, `preimage_restored` and `channel_preimage_restored` are reported where the host's Lightning node answers or records are loaded); a **planted preimage leak** (the same channel leg with `--test-diag-leak preimage` on the payee, a test-build switch, regtest only with the pipe, that prints the first secret of that kind it notes: the scan must fail on it, in the payee's output); and an **exit leg** on a regtest node (a host's factory goes Live and its exit signer signs the sweep: `exit_random_secret`), run wherever `GZ_BITCOIN_BIN` is given (the nightly regtest job); blocks are mined one at a time, each once the host has reported the last, never against a fixed wall-time window). Each leg checks that every kind it must handle was reported, that every secret draw reported is counted in the trace (B5), and that a planted copy of each kind, in every form below, is found. One exemption, by line and never by kind [DEVIATION D-208-7]: the test build's `pay-test-invoice decoded=` line, the invoice as the API decodes its string for the payer, is cut out before the scan, because BOLT 11 gives the payment secret to the payer in that string.

**How:** for each secret, as raw bytes, lowercase and uppercase hex, byte-reversed hex, standard and URL-safe base64; and **every 8-byte window of each secret** (A-M4) as raw bytes, hex, reversed, XORed with one repeated byte, and as a big-endian and a little-endian unsigned 64-bit **decimal** number, as the simulator's own check does for secret draws (`ports.h`, GZ_RANDOM_SECRET); for the words, every window of three consecutive words. Any hit fails, printing the entry's `type` and field, never the secret. **Planted controls**: one test-only entry type writes a known fake secret as hex and one writes 8 bytes of it as a decimal `u64`; both must be found.

### 8.4 Validation by the reader

See 9.7: the reader applies the same table, so a forged segment cannot make the screen, the API or an export carry anything the table does not allow.

---

## 9. Storage: sealed segments, written while locked

### 9.1 Files

In the data folder, `diag/`, owner-only:

| File | What |
|---|---|
| `diag/NNNNNNNNNNNNNNNN.gzt` | Segments, append-only, sealed; name = segment number |
| `diag/diag.gzk` | The KB-tagged public key and the mode (9.4). 1.0.0, only where KB exists |
| `diag/run` | The run marker (9.6) |
| `diag/run.key` | `folder_key` (5.9), 32 random bytes, plain |

### 9.2 The construction

```
dsk  = derive(MSK, "diagnostics key", chain || vault_id)                 X25519 secret (clamped by X25519)
dpk  = X25519(dsk, 9)

per segment, by the writer:
  e    = 32 bytes from the storage random source (storage 5.2)
  E    = X25519(e, 9)
  ss   = X25519(e, dpk)        refused if all zero
  (KT, KTN) = keys(ss || E || dpk, "diagnostics segment", chain || segment_id)
  wipe e and ss at once; keep KT, KTN while the segment is open

by the reader (unlocked):
  ss   = X25519(dsk, E); the same keys(...)
```

ECIES with X25519 and HKDF-SHA256 over the storage layer's own `derive`, `keys`, XChaCha20-Poly1305 and hedged `seal` (`storage-encryption.md` 4.4, 5.1, 5.2). **It gives confidentiality, not authenticity**: whoever knows `dpk` can make a segment that opens (B-M6); 9.3 and 9.7 answer that.

- Whoever holds MSK (the passphrase, or the words through the journal's recovery wrap) reads every segment.
- The writer cannot read earlier segments; a process taken over while locked learns at most the open segment.
- The segment is closed at every lock and unlock, so the `KT` held while locked covers only entries written while locked.

### 9.3 Segments

- **Header**, big-endian: `magic` `GZDIAGT1` (8); `format` 1 (1); `chain` (32); `vault_id` (16); `segment_id` (16); `segment_number` (`u64`); `run` (16); `schema` (`u16`); `E` (32): 131 bytes; then `seal((KT, KTN), empty, ad = those 131 bytes)` (40); then, **where KB exists**, `writer_tag` (32) = HMAC-SHA256(`KDS`, the 171 bytes before), `KDS = derive(KB, "diagnostics segment tag", chain)`, with `format` 2 for a tagged header. 171 bytes, or 203 tagged.
- The reader checks magic, format, chain and `vault_id`, then the header seal; where KB exists it **requires** format 2 and the tag, and counts an untagged or badly tagged segment as unreadable (`segments_unreadable`). Without KB (Slices 1 and 2), segments are untagged and the reader's validation (9.7) is the defence.
- **A new segment** at: start (or the mode turned on), every lock and unlock, the watcher's start and stop, 16 MiB (proposed).
- **Rotation**: total under `cap_bytes` (default 500 MiB, 64 MiB to 4 GiB), segments older than `keep_days` (default 30) deleted; oldest first; never the open one.
- Deletion is an unlink; a copy elsewhere stays readable with MSK (11.1 says so on the Erase screen; DG-D15).

### 9.4 Which public key the writer trusts (DG-R6)

The writer seals only to `dpk` from:
1. **Memory, from an unlock in this run** (derived from MSK; kept, public, for the rest of the run).
2. **`diag/diag.gzk`, KB-tagged** (1.0.0): `magic` `GZDIAGK1` (8); `format` 1 (1); `chain` (32); `vault_id` (16); `counter` (`u64`); `dpk` (32); `mode` (`u8`: 0 off, 1 timed on); `until_ms` (`u64`); `HMAC-SHA256(KDG, the 106 bytes before)`, `KDG = derive(KB, "diagnostics public key", chain)`. Refused if the tag fails, the `vault_id` differs, or **`counter` is below `diag_counter_seen` in the KB store record** (`storage-encryption.md` 8.7.3; B-L2), which the program raises at each write. A `mode` of on with `until_ms` passed is off (3.1).
3. **Otherwise nothing**: entries wait in memory (at most 4 MiB) and are written at the first unlock with their original `seq`; lost if the run stops locked (DG-D1).

**At each unlock** (B-L3) the program derives `dpk`, compares it with `diag.gzk`'s and rewrites the file if they differ; and every segment written in this run or since the last unlock whose header `E` does not open under `dsk` (sealed to another key: a planted `diag.gzk` with a stolen KB) is **deleted**, with `diag.key` (`foreign_segment_deleted`, count). It cannot be re-sealed, since the program cannot read it.

### 9.5 Frames

`storage-encryption.md` 5.4's framing under `seal((KT, KTN), …)`: `length`, `kind` 2, `incarnation` 0, `sequence` (frame number from 1), nonce, ciphertext, tag; associated data `segment_id ‖ u64 offset ‖ bytes 0 to 20`. A frame's plaintext is one or more entry lines, **padded with spaces to a multiple of 1 KiB** (N3: sizes show activity, not entry sizes), at most 64 KiB.

**Crash safety** (B-L5). A frame is sealed whole in memory and written with one `write` at the end of the open segment. **A segment is never reopened for writing**: after any stop or crash the next writer starts a new segment. The reader takes every frame whose tag verifies and stops at the first that does not (a torn tail); the rest of that segment is ignored, and rotation removes it. The last complete frame always stands. A process crash loses nothing written; a power cut loses at most what came after the last `fdatasync` (at most once a second, and at every segment close, lock, unlock and stop).

### 9.6 The run marker

`diag/run` (atomic replace at start, removed at a clean stop) holds the run id, its start time and one byte "unlocked with a trusted key in this run". A start that finds it writes `program.previous_run` (`no_stop_entry`, or `never_unlocked_unwritten`). It holds no secret.

### 9.7 The reader validates every entry (DG-R11, B-M6)

Before an entry is shown, served or exported, the reader checks it against the same table as the writer: a known `v` and `type`; exactly the declared fields, in order, no others; each value of its kind (lengths, hex form, ranges, enumeration and code values from the tables, `const_str` from the compile-time table); at most 4 KiB; `seq` rising within a segment. An entry that fails is **dropped and counted** (`entries_invalid` in `GET /api/v1/settings/diagnostics` and in an export's manifest); a frame of invalid JSON counts every line in it. So a forged segment can carry false values of allowed kinds, never text, keys or fields the table does not allow, and the interface escapes everything it shows (`local-api.md` 5.6) in any case.

### 9.8 Not in any backup or export of the wallet

`diag/` is never in a profile 1 or 2 export, never offered to the host's copy, never in peer storage, never restored (DG-R9; `storage-encryption.md` 11).

---

## 10. The writer: never blocks, never stops the wallet

### 10.1 Shape

- Boundaries **make** entries: each hook copies its fields into a fixed-size binary record (type, scope ids, `cause`, up to 24 typed values) in a bounded ring with one atomic reservation; `seq` and `t_ms` are taken there. No formatting, allocation, lock wait or I/O on the boundary's thread.
- One writer thread formats, frames, seals and writes. It is the only thread touching `diag/`.
- The ring: 65,536 records, about 16 MiB (proposed).

### 10.2 Behind, failing, and the journal

- **Ring full**: the record is dropped and counted; the writer later writes `diag.dropped` (count, first and last `seq`).
- **Writer failure** (write or sync error, full disk, random source failure, sealing error): tracing stops for the run, one log line, `state = failed` in status, banner says so; never retried in a loop; never a storage failure of the wallet.
- **The journal** (A-L1): the writer **never waits on, and never orders before**, the journal; the two share a disk, so the trace's syncs can lengthen the journal's at the device. The journal's sync time is checked by DG-T6a (mode OFF) and recorded by DG-T6b (mode on), below.

### 10.3 In the watcher

The locked watcher (1.0.0) writes its own segments to `dpk` from `diag.gzk`, closes them at unlock before the node starts; its trace is never input.

### 10.4 What the trace may cost (owner, 2026-12-20; D-208-13)

Two rules replace the earlier single budget ("the engines' time per step within 5 % with the mode on"). Every entry, every field and the per-entry timestamps (4.2, 10.1) stay as they are; neither rule is met by tracing less.

1. **OFF costs nothing** (strict; DG-T6a, required tests that block a merge). A build with the trace compiled in and the mode OFF matches a build with the trace compiled out in two quantities: the engine time per step (the step with its hooks, B1) and the journal's sync time (the quantity `journal.batch.sync_us` reports: the journal table's file and folder syncs). The append with its syncs and hooks (B14) is checked the same way. **How it is checked (since 2026-12-25, D-chat-38):** the merge gate is deterministic: the step's executed instructions, counted exactly, at most 1 % over compiled out, with nothing new run (`program_diag_off_icount`, below); no counted work in any hook (the guard, `program_diag_off_cost`); every hook's OFF path read from the machine code (`program_diag_offpath`). The journal's syncs are system calls, which the guard holds at none in a hook. The wall clock is no longer a merge gate: a nightly report, which fails only on a gross effect (below). What that gives up: a slowdown that adds no instructions (a cache or branch effect of where code sits) is seen only in the nightly report. What it gains: no false failures from code placement, and exact detection of added work. [CRITICAL D-offreg-5]
   - **The compiled-out build** (`gazpacho-test-diagout`, CMake `GZ_DIAG_COMPILED_OUT_VARIANT`, on by default; `GZP_DIAG_OUT` in `program/diag.h`): the same sources and node as the test build, with every hook's entry point returning before its first statement, `gzd_begin` and `gzd_on` the constant 0, no clock read for the trace, and the B9, B11 and B16 wrappers handing the inner port over as it is. The B18 storage tables stay, as plain forwarders. The mode cannot be turned on in it; it is never shipped. [DEVIATION D-208-15]
   - **The work, counted** (exact; no timing): every hook opens a counting scope at its first statement (`GZD_HOOK_OUT`, compiled out; `GZD_HOOK_SCOPE`, a hook the compiled-out build runs too: the ports' forwarders, the trace's clock, the mode's own run control; test builds only, `program/test_work.h`), in the compiled-out build too. The two test executables count, per thread, the log and format calls, hashes and other crypto, heap allocations and system calls their own code makes (link-time wrappers, `tests/program/test_wrap.c`); a forwarder's call to the port it wraps is not counted as the hook's (`GZD_INNER`). In every process of every run, the work counted inside compiled-out hooks while the mode is off must be none, as compiled out, the work counted in the other hooks must equal the compiled-out build's, kind by kind, and the scopes must be live. Its negative tests, `program_off_work` and `program_off_work_step` (and `_diagout`), hold wrong hooks that each do one kind of work, and a log call and a system call placed in the inline step hook `gzpd_step_end`. A call made inside a counted call is that call's own work, not counted again (a library linked statically is wrapped too). [DEVIATION D-offcost-1, D-offcost-24]
   - **Every hook covered** (`program_diag_hooks`, `tests/program/diag_hooks.py`): the hook surface is enumerated, not listed: every function a diagnostics object defines and the program's other objects call (the symbol table), every static inline function of the hook headers, every diagnostics function whose address is taken (a wrapped port's entry), every macro of the other sources that calls a hook. Each must open the scope at its first statement (a macro must call hooks only); the diagnostics API (read, export, erase, status), called from `api.c` alone, and the test build's helpers, absent from the release library, are the only exemptions, each checked. A hook added without a scope fails, named; `program_diag_hooks_selftest` plants each kind of omission and requires it named. [DEVIATION D-offcost-8]
   - **Pure computation, bounded** (`program_diag_offpath`): no counter sees a loop or a long run of arithmetic in a hook. The hook sources are compiled again with the mode OFF a constant (`GZP_DIAG_OFFPATH`, `program/diag.h`: `gzd_on` is 0, so the compiler removes exactly the code that runs only with the mode on; `gzd_begin` is a call left visible, since a real OFF build makes that call), at -O2 with no sanitizer, no jump tables and the same flags in every build, with a probe making each inline hook a function of its own; what is left of each hook is its OFF path, read from the machine code (`tests/program/diag_offpath.py`). Every call on it is followed: the real `gzd_begin` (diag.c as every build compiles it) and the real `gzd_on` (a probe) are read whole (no loop, no call, no system call, at most 24 and 4 instructions); a function of the objects is read and charged to the hook, however the compiler inlined it; another hook is charged too, and one with an exception may be called only where the caller lists the call with its reason; a function the objects do not hold (libc and the like) only where the hook's exception lists it and a table gives its reason and bound; anything else fails (closed), and so does a line the parser cannot read. Each hook's OFF path, its callees included: no cycle in its control flow and no repeated string instruction (no loop), no system call or cycle-counter instruction, no clock read (`gzpd_us`, `clock_gettime`), no indirect call or jump but a forwarder's port, no recursion, at most 40 instructions. A hook the compiled-out build runs too (`GZD_HOOK_SCOPE`, reachable from the compiled-out program) is measured against itself compiled out: what OFF adds meets those rules. State known once the run's mode is decided is used where named (`t_request`: the early buffer sealed, so its OFF path is a handful of instructions and its start-up path is checked apart). The hooks that need more by design are named with their reason and their own bounds (instructions, loops, calls). `program_diag_offpath_neg` places the reviewer's CPU loop on one step in 64, straight-line work of about 2 % of a step, a clock read, a call to an unlisted function and a loop in an out-of-line helper in `gzpd_step_end`, and the reviewers' loop and a system call in the real `gzd_begin` and a loop in the real `gzd_on` (copies of the real sources with the work planted, `tests/program/offpath_plant.cmake`), and requires each named for its own reason. The bounds are instruction counts of one compiler: they are kept per compiler and major version (`OFF_COMPILERS`, `OFF_EXCEPT_BY_COMPILER` in `diag_offpath.py`; the compiler read from the objects' `.comment`), with rows for CI's gcc 13 and clang 18 and for gcc 15 and clang 21; objects made by any other compiler fail the check, naming the table to extend, so a new compiler on CI is a gating change of its own, never a flaky failure. [DEVIATION D-offcost-9, UNCLEAR D-offcost-10, UNCLEAR D-offcost-16, DEVIATION D-offcost-17, D-offcost-18, UNCLEAR D-offcost-23, DEVIATION D-offreg-9, CRITICAL D-offm1-6, DEVIATION D-offm1-7]
   - **The merge gate, counted** (`program_diag_off_icount`, `tests/program/diag_off_icount.py`, `tests/program/test_off_icount.c`; exact, no timing): a host and a member node in one process and one thread run the ping workload (200 pings each way; 2,003 steps) on the core's node test harness, nothing taken from the machine (a fixed random sequence, a clock the program steps, storage in memory), built once against the test build (the mode OFF) and once against the compiled-out build: the same events on the same bytes. Every step runs `deliver()`'s own step sites (`gzp_exec_step_open` and `gzp_exec_step_close`, defined once, inline, in `program/executor_step.h`, the step hooks inlined into them as in the program), around `gz_node_handle` (the one call repeated in the driver, since `executor.c` stays the one caller of `gz_node_handle` in the program: D-offreg-10), with the ports' notes inside it; the test reads the sources to check that `executor.c` and the driver both take the sites from that header and neither defines its own, that the sites make the step hooks, that `deliver()` makes no other call of the trace between them, and that the driver's port notes are `executor.c`'s (L1, D-offm1-3). The hooks the executor calls around a step (B3, B4, B13, the timers) are called as `executor.c` calls them, and a journal append as `do_save` makes it (B14, its file calls through the program's traced table, B18) on the journal tests' file system in memory, so no system call is made. Under callgrind with collection on only inside those functions, the count is the same in every run; three regions are counted: the step, the hooks around it, and the append. It fails when the step's instructions with the mode OFF are more than 1 % over compiled out (the guard's own counting, test builds only and compiled differently in the two test libraries, left out and printed: D-offreg-7), when a function runs in any region with the mode OFF that compiled out never runs there, when the append's instructions with the mode OFF are more than 1 % over compiled out (B14), or when a group of hooks around the step goes over its ceiling: OFF's instructions over compiled out's per unit (submit, per submit; carry, per action carried; confirm; timer; other, per step; summary, batch and the journal table's hooks, per append), an absolute count kept per compiler and major version (`CEILINGS`, `diag_off_icount.py`: each the compiler's measured figure rounded up, plus 2; any other compiler fails and prints its measured row; CRITICAL D-offm1-2). With the mode OFF these hooks test the mode and keep only the held-action FIFO (D-offm1-1). Every figure, the per cent and the per-group table, is printed whatever the outcome, and CI prints these lines from the test log after the tests (L2). Measured with gcc 13 and 15 and clang 18 and 21: the step OFF +0.659 %, +0.673 %, +0.368 % and +0.366 % (16.4, 16.4, 18.6 and 18.6 instructions a step; a count moves by a few tenths of a per cent as unrelated data move, libc's string functions counting differently with their operands' alignment); the hooks around the step +79.8, +78.2, +84.6 and +86.0 a step (+645.2 and +3,265 with gcc 15 and clang 21 before D-offm1-1); the append +0.545 %, +0.270 %, +0.712 % and +0.738 % (123, 62, 170 and 170 instructions an append); per unit, gcc 13: submit 37.0, carry 34, confirm 5, timer 3, summary 10, batch 9, the journal table's hooks 104; gcc 15: 35.4, 34, 5, 3, 9, 9, 44; clang 18: 39.0, 36, 6, 4, 12, 10, 148; clang 21: 40.4, 36, 6, 4, 12, 10, 148. Its controls: a loop of 1.5 % of a step in the step hook's OFF path fails the 1 %; a call to a helper before the step hook's test of the mode, on one step in 64, fails as a function compiled out never runs (both planted in the driver, where `executor_step.h` inlines the step sites as it does in `executor.c`); `gzpd_submit_begin`'s memset of `passed[]` planted back in its OFF path fails the submit ceiling and as a function compiled out never runs; a loop at `gzd_begin`'s entry (a link-time wrapper, shown live by a boundary hook called outside the count) counts exactly as OFF does (no counted hook reaches `gzd_begin` with the mode off); the cost control is calibrated on its own program; the OFF build with 1040 bytes of code linked first counts exactly the same, function by function. Under a sanitizer the count would count its instrumentation: the build decides (`--count=skip:sanitizer` when its flags have `-fsanitize`), and the two programs run natively, their workload's own checks only; a plain build without valgrind fails. [CRITICAL D-offreg-5, D-offreg-6, DEVIATION D-offreg-7, D-offreg-10, D-offm1-1, CRITICAL D-offm1-2, DEVIATION D-offm1-3]
   - **The wall clock, a nightly report** (`program_diag_off_cost_wallclock`, labels `slow` and `nightly`; `deep-checks.yml`, job `diag OFF wall clock`): the ping workload of a host and a member (`tests/program/diag_bench.py`, 100 pings a run), the two builds run at the same time in each round, 32 rounds, each on one of eight placement pairs drawn per round, every pair once in each block of eight rounds in an order drawn from a printed seed (`program/layout_pad.c.in`: all code after `main.c` moved by 0, 1040, 2080 or 3120 bytes; OFF's pad against compiled out's (0,0) (1,0) (2,0) (3,0) (1,1) (0,1) (0,2) (0,3), so the offset between the two builds' shared code takes seven values and the larger pad falls on each build in three pairs of eight; one symmetric scheme, D-offm1-5). Five quantities, per process: the median step; the mean of the steps under 40 times that median; the process's CPU time; the median journal sync; the median append with its syncs and hooks; a round's excess the mean over host and member of ln(OFF / compiled out). A sixth, the **rare expensive steps** (PR 417): the steps of 40 medians and more whose thread used CPU for at least half their wall time (each process notes, per step, the CPU its stepping thread used since the previous step ended, read outside the timed window, the same in both builds), so a preempted step is left out and a step a hook made dearer, however rarely, is kept; pooled over all rounds per build, since run at the same time a step the machine made long falls on either build alike, the chance that a random half-split of them gives OFF's side as much time as OFF has (exact, by their generating function) bounds a split this lopsided. The report gives, per quantity, the median excess at each placement pair, the spread across pairs, the median and the sign test's 99.9 % bound, as the job summary and an artifact; it fails only when both step quantities are above +5 % at every placement pair, or on the rare steps' own strong signal: that chance at most 0.1 % (one look, after all rounds) and OFF's excess time above 1 % of compiled out's step time. In pull requests and the merge queue the same program runs the guard and the placement check on one round per pair, the wall clock skipped. [DEVIATION D-offcost-2, D-offcost-3, D-offcost-11; CRITICAL D-offreg-5; DEVIATION D-offreg-8; DEVIATION D-offcost-19, UNCLEAR D-offcost-20, D-offcost-21, UNCLEAR D-offcost-25, DEVIATION D-offm1-4, D-offm1-5]

2. **On is measured on real work** (nightly; DG-T6b, a report and never a required check). End-to-end workloads, each run with the mode off and on, interleaved: a full payment through the host (the payments harness, `tests/program/payments_harness.py`, as `slice2.py` drives it) and a full factory signing round (`tests/program/signing.py`). The mode on should cost under about 5 % of end-to-end time; the nightly job flags a workload whose overhead grew by more than about 10 % against the last stored baseline. The per-entry cost (ns per entry) and the microbenchmark's per-step overhead (`tests/program/diag_overhead.py`, the ping workload) are recorded as trends, not pass or fail. [OPTIONS D-208-17]

---

## 11. Reading it: the screen, the API, the command line

### 11.1 The Diagnostics screen (Settings)

- On or off with source and end; turn on for 1 h, 24 h or until restart; turn off.
- Space used, oldest entry, drops, unreadable segments and invalid entries, the writer's state.
- **View**, newest first, filters by factory, lobby, channel, component, type, time; **redacted by default** (12.2's rules); "Show full detail" asks for a fresh sign-in (B-L1).
- **Follow a chain**: every entry of a `corr` as a tree by `cause`.
- **Export** (12) and **Erase** (fresh sign-in). The Erase screen says: "This deletes the record on this device. Copies of this device's files made elsewhere, such as a disk backup, can still be read with your passphrase or your 24 words." (B-L4)
- Only while unlocked; locked, the switch and banner work and reading says "Unlock to read".

### 11.2 The API

`local-api.md` 20.5: `GET`/`PATCH /api/v1/settings/diagnostics`; `GET /api/v1/diagnostics/entries` (`?level=redacted` by default; `level=full` needs a fresh sign-in, B-L1); `GET /api/v1/diagnostics/chains/{corr}` (the same); exports; erase. Reading answers `423 wallet_locked` while locked. Every entry served has passed 9.7.

---

## 12. Export

### 12.1 Only by the person's choice

Made only when asked; handed to the browser as a download or streamed to the command line's file; **never sent anywhere by the program** (DG-R9). No upload, no crash reporter.

### 12.2 Two levels

| | `redacted` (default) | `full` |
|---|---|---|
| Needs | A signed-in session | A fresh sign-in and `confirm_level: "full"` |
| `txid`, `outpoint`, `block_hash`, `script`, `spent_by`, `child_txid`, `subject_*`, `peer`, `msg_digest`, `data_folder_id`, `server` | Pseudonyms: `kind:` and 16 hex digits of HMAC-SHA256(a 32-byte export key, kind ‖ value), consistent within one export; the key wiped when the export is made | As recorded |
| `vsize`, `size`, `bytes`, `fee_sat`, `rate_sat_per_kvb`, `feerate_sat_per_kvb`, `fee_estimate` values | **Dropped** (B-M8: with heights they recover txids) | Kept |
| Amounts (`_sat`, `_msat`, `have_sat`) | **Bucketed** to two significant digits, rounded down (182,400 → 180,000) | Kept |
| Heights | **Relative** to the first height in the export (`h+0`, `h+3`) | Kept |
| Times: `t_ms` and **every other wall-clock field** (`port.clock.now_first_ms`, `now_last_ms`, `diag.mode.until_ms`, `diag.export.from_ms`, `to_ms`, `timer` `due` values on the wall clock, any `_ms` field the registry marks `wall`) | **Relative** to the first entry's `t_ms`, rounded to 1 s (B R2-L2); `mono_ms` and durations kept | Kept |
| Counts, codes, rules, states, local ids, durations | Kept | Kept |

**The remaining linkability, said** (B-M8). Even redacted, the pattern of a run (how many transactions, roughly how large the amounts, how many blocks apart) can narrow down transactions on a public chain, signet included. The export screen says: "Identifiers are replaced, but someone who studies the chain may still link this record to your transactions." On mainnet this is re-decided before launch (LAUNCH NOTE item 3, DG-D6).

### 12.3 The file

`gazpacho-diagnostics-<UTC time>-<level>.jsonl.gz`, gzip of JSON Lines; first line the manifest (schema, level, program version and commit, build type, `diag_default_on`, OS family, network, the range as a **duration** and, at `redacted`, a **UTC date** only (at `full`, the exact start and end), filters, entry count, dropped, `segments_unreadable`, `entries_invalid`, a settings summary of counts and modes only, never addresses or keys). Not encrypted; the screen says "Anyone who gets this file can read it" (DG-D7).

### 12.4 Building it: in memory, bounded (B-M10)

- An export is built **in memory only**, never staged on disk: in `sodium_malloc` memory (locked where allowed), at most **64 MiB compressed** (proposed); a range that would exceed it is refused with `export_too_large` before work starts, by an estimate from segment sizes, or stopped when it passes the cap.
- At most **one export being made and one ready per session**, and at most two in the program; another is refused `429 export_busy`.
- A ready export is kept for 10 minutes or until downloaded once, then wiped (`sodium_memzero`) and freed. A stop or a lock wipes it.
- The command line streams the export over the local socket and writes it to the named file itself; the program holds no copy beyond the streaming buffer.
- Nothing about an export touches `diag/` or the data folder; DG-T19 checks that no file appears during an export and DG-T2 scans the folders after one.

---

## 13. Threat analysis

| Who | Gains | Cannot |
|---|---|---|
| A copy of the data folder, without passphrase or words | Segment count, sizes in 1 KiB steps and times: when the program ran and how busy it was in 1 KiB steps (N3) | Read an entry |
| The same plus KB | Nothing more to read. Can make a validly tagged `diag.gzk` with its own `dpk` if it can also write the folder (next row) | Read an entry |
| **Read and write access to the folder** (a sync service, a malicious sync peer) | **Forge whole segments** that open and verify, untagged before KB exists (B-M6); fill the trace with false values of allowed kinds; delete or roll back segments | Make the reader show text, keys or fields outside the table (9.7); change any decision (DG-R1); forge a **tagged** segment without KB |
| **That plus KB** (B-L3) | Plant a tagged `diag.gzk` with its own `dpk`: **the locked watcher's segments, and pre-unlock entries of 1.0.0 runs, are sealed to the attacker until the next unlock**, and readable by it | Keep it past the next unlock (9.4: rewritten, its segments deleted); read anything written while unlocked |
| Whoever holds the passphrase or words | Everything in the trace (amounts, txids, timings, peers' ids) | Sign or spend from it: no key, nonce or signature is in it |
| The host | Nothing (DG-R9, DG-R10) | Ask for it or learn that it exists |
| A recipient of a **redacted** export (B-M8) | Relative heights, relative times, bucketed amounts, counts, rules, states; **enough to narrow down the run's transactions on a public chain with effort** | Read the identifiers directly |
| A recipient of a **full** export | Everything the person had | Keys, nonces, signatures (never in it) |
| A process on the same OS account while unlocked | Everything (`storage-encryption.md` 8.3) | — |

---

## 14. Comparison with the designer, the docs and our specifications

Sources read first-hand on 2026-12-08: Delving t/1143 posts 1, 16, 26 and t/1242 post 1; superscalar.win (a copy taken on 2026-12-06); our `spec/` and code on `main` at `927dde6`. **The designer's posts say nothing about logging, diagnostics, debugging or record keeping.**

| # | Source and position (≤ 15 words) | Ours | Class |
|---|---|---|---|
| D1 | superscalar.win `#deep-dives/lsp-misbehavior`: "Log loudly, refuse the bad message, keep the channel open" | Every refusal is an `engine.refused` with its rule; the person's record is the activity record | MATCH |
| D2 | Same page: a "persistent 'poisoned' marker for that LSP" | Not this spec's; DG-R1 forbids the trace as that marker | MATCH (DG-R1); the marker is a GAP for other specs |
| D3 | `#extensions/cooperative-factories`: "Members can audit routing through their own channel activity" | The audit source is the activity record and journal | MATCH |
| D4 | `#deep-dives/watchtower`: the tower "holds no spending keys and no secrets" | The trace never goes to a tower or host | MATCH |
| D5 | Delving t/1242 post 1: nonce safety at risk from "attempts to recover from old backups" | The trace is never restored or read (DG-R1) | MATCH |
| D6 | t/1242 post 1: "the client has to persistently retain the scalars" | Never written (8.1) | MATCH |
| D7 | t/1143 post 1: "The LSP can monitor the uptime of clients" | The trace gives the host nothing more | MATCH |
| D8 | `#deep-dives/offchain-and-scale`: off-chain figures "come from the LSP's own logs, not from Bitcoin" | The trace is no proof to anyone; now said more strongly (2) | MATCH |
| S1 | `storage-encryption.md` 12.1: "Nothing is written before unlock" | The trace is written while locked, separately sealed | DEVIATION, deliberate (DG-D2) |
| S2 | `storage-encryption.md` 8.1: keys held while locked | Adds `KT`, `KTN`, `dpk`, and `KDS` where KB exists | DEVIATION, deliberate (DG-D2) |
| S3 | `storage-encryption.md` 12.1, `local-api.md` 20.4: the log is `log.gzl` | The code prints to stdout (`gzp_log`) | DEVIATION, by accident (pre-existing; DG-D3) |
| S4 | `local-api.md` 1: no "channel state" crosses the API | Names, counters, amounts, txids; redacted by default | MATCH (DG-D4) |
| S5 | `local-api.md` 20: nothing switches off a safety check | Changes no rule | MATCH |
| S6 | `storage-encryption.md` 8.7.1: the watcher answers only status and sign-in | Reading answers 423 while locked | MATCH |
| S7 | `storage-encryption.md` 11: exports | `diag/` in neither | MATCH |
| S8 | `executor.c` `log_hex_payload`, `--test-log-sends`: test build only | The trace writes no payload in any build | MATCH |
| S9 | `ports.h` header: "Only what the core has to call synchronously is here" | Draft 1 said the core does no I/O; draft 2 traces every synchronous port (B5 to B12) | MATCH (corrected) |
| O1 | DG-O2 "every run fully traced" with DG-O3 "encrypted at rest" | A run never unlocked, with no KB, cannot write durably | CONFLICT, internal (DG-D1) |

Counts: MATCH 14, DEVIATION 3 (two deliberate, one by accident), GAP 1, CONFLICT 1 (internal). None with the designer or the docs. **Trustlessness**: the host never receives, requests or learns of the trace, and no decision reads it.

---

## 15. Build plan (phase 2)

One PR, one commit per piece, SAFE lane. Every piece's tests assert outcomes.

| Piece | What | Tests |
|---|---|---|
| DG-1 | Writer: ring, thread, table, JSON, frames with padding, segments, the X25519 construction, the KB tag where KB exists, rotation, drops, failure; the reader with validation; `diag.gzk`; the run marker and `run.key`; `GZ_DIAG_DEFAULT_ON` and `gzp_diag_default_on(network)` | DG-T3, T4, T5, T7, T8, T9, T11, T17, T20, T21; vectors DG-V1 to V3 |
| DG-2 | The core's step explanation: per step, state before and after, rule ids of actions and refusals, as data in the action list's arena; no I/O; rule ids registered | Per-engine unit tests; `check-core-isolation.sh` unchanged |
| DG-3 | The wrappers B1 to B20 with correlation; the step reservation; `runner.carry` and `runner.drop` in `execute()` with the held-action FIFO; the tracing `gz_http`, `gz_wallet_port_t`, key, crypto, tree and reader wrappers; the two tracing OS tables of B18 (`os_table()`'s functions; one `gz_sc_os_t` installed by `gzp_wallet_open()` in every build), passed to every journal-library call, the restore's two included; the `NULL` fallbacks in `journal.c` removed; `copy_file()`, `read_file()` and the staged header read moved onto the tracing table; the B15b hooks and `msg_digest` in `peers.c`, with `gz_peers_send` returning its digests; and the moves of 6.3's table (`datadir.c`, `session.c`, `journal.c`'s random read, `api_calls.c`'s `time`) | DG-T1, DG-T2, DG-T22 |
| DG-4 | Mode: settings, the one rule of 3.1, time limit, command-line flag, status and banner, activity entries | DG-T5, DG-T20 |
| DG-5 | API, command line, screen, export in memory with its limits, redaction | DG-T13, DG-T19 |
| DG-6 | `check-diag-hooks.sh`, `check-diag-io.sh` with `diag-io-allowed.txt`, `check-diag-coverage.py` with the generated lists, `-Wswitch-enum`; the test-build transport frame log in `ports/net/peers.c` (`q_msg()`, `unit_done()`); the test-build call counters inside the posix OS tables; `tools/diag-join.py`; `gz-journal` opening the sealed format; `--test-secrets-out` with its guards | DG-T10, T15, T16, T18 |

---

## 16. Tests

| # | Test | Asserts |
|---|---|---|
| DG-T1 | **Completeness against ground truth**, on 6.5's scenarios | (1) every journal batch in the file appears exactly once as `journal.batch stored`, and back; (2) every chain transaction of the run is a `chain.broadcast` or `watcher.publish`, or a logged third party's, and every accepted broadcast is on chain; (3) every frame in each transport frame log is exactly one digest of a `net.send` or one `net.frame_own` on the sender, and one digest of a `net.recv` or one `net.frame_own` on the receiver (6.5); (4) every `chain.broadcast` and `net.send` has an unbroken `cause` chain to a root through `runner.carry`, `engine.action`, `step_end`, `step_begin`; (5) every `engine.action` has exactly one `runner.carry` or `runner.drop`, or its step's `runner.submit` says it was never handed over, **including a send held behind a save and released by a later confirmation** (the FIFO of 4.3; no `fifo_mismatch`); (6) in a signing round, `signer.key op=secret` entries are more than zero and equal the key port's own count (a test-build counter inside `gzp_keys_*`, below the wrapper); (7) no `seq` repeats, every `cause` and `corr` resolves; zero drops. **The planted-bypass mutants** (a send below `gzp_net_send`, a batch appended without `do_save`) must make it fail |
| DG-T2 | **Secret scan** (8.3) on the same scenarios | No secret in any encoding or 8-byte window, in traces, exports, API answers, logs or raw folders; both planted controls found |
| DG-T3 | **Crash safety** | SIGKILL at 200 random points and a cut at every byte of the last two frames: the reader returns every complete frame and nothing else; the next run writes a new segment and never reopens the old |
| DG-T4 | **Sealing** | Opens with the right MSK; fails with another MSK, chain, `vault_id`, a moved frame, a changed header; the locked writer cannot open what it closed |
| DG-T5 | **Mode and time limit** | 3.1's rule in every combination: flag, timed choice, build default; a timed on ends at 60 min whatever the wall clock does; off writes nothing (file sizes unchanged) through a lobby run; an older `diag.gzk` with "on" is not a source of on |
| DG-T6a | **OFF costs nothing** (required: `program_diag_off_icount` and its controls `program_diag_off_icount_control_cost`, `_helper`, `_submit`, `_begin`, `_pad`; `program_diag_offon`; `program_diag_off_cost` (the guard and the placement check); `program_diag_hooks`, `program_diag_offpath` and their negative tests; the guard's negative tests `program_off_work`, `program_off_work_step`; nightly, a report: `program_diag_off_cost_wallclock`) | The test build with the mode OFF against the trace compiled out (10.4, rule 1): the step's executed instructions in one deterministic single-process run of the ping workload (callgrind, collection on inside executor.c's step sites, the hooks around a step and a journal append only), at most 1 % over compiled out, the same count in every run, the step sites run once each a step; the append at most 1 % over compiled out; no function in any of the three regions that compiled out never runs there; each group of hooks around a step within its per-compiler ceiling (gcc 13, clang 18, gcc 15, clang 21; any other compiler fails); every figure printed and copied into CI's log; the mode turned on, off and on in one run: the held actions released in order, nothing stale; the count skipped under a sanitizer, by the build (the workload still runs); every hook of the enumerated surface opens the guard's scope; no counted work (log or format calls, hashes, allocations, system calls) in a compiled-out hook with the mode off, in any process of any run, and the same counts as compiled out in the others; each hook's OFF path, every callee read (the real `gzd_begin` and `gzd_on` included), loop-free, with no system call or clock read, calling only hooks and listed functions, at most 40 instructions, or within its named bound, the bounds kept per compiler (gcc 13, clang 18, gcc 15, clang 21; any other compiler fails, naming the table); the eight placement pairs move the two builds' shared code against each other (checked from each process's diag-layout); no trace record made with the mode OFF. Nightly, not gating: engine time per step (median and total), process CPU time, the journal's sync time and the append with its syncs, the two builds at the same time per round, each round on one of the eight pairs drawn from a printed seed: per pair the median excess, the spread and the sign-test bound reported; failed only when both step quantities exceed +5 % at every pair; the rare expensive steps pooled over all rounds, by an exact permutation bound, failed only at 0.1 % (one look) with the 1 % floor |
| DG-T6b | **On, on real work** (nightly report, `diag_overhead.py`; never a required check) | A full payment through the host and a full factory signing round, mode off and on, interleaved: end-to-end overhead reported against about 5 %, a growth of more than about 10 % over the stored baseline flagged; ns per entry, entries per step and the ping workload's per-step and sync overhead recorded as trends |
| DG-T7 | **Never blocks** | With the writer stalled, a lobby round gives the same journal and messages as with the mode off; `diag.dropped` counts exactly the refused records |
| DG-T8 | **Writer failure** | A full, size-limited folder: tracing off for the run, `failed`, one log line; the wallet's run identical to mode off |
| DG-T9 | **Key trust** | A `diag.gzk` with a bad tag, another `vault_id`, or a counter below the store record's is refused; before the first unlock without KB nothing reaches `diag/`; after it, held entries keep their `seq` |
| DG-T10 | **Schema** | The code's table and appendix A agree both ways; no field of a kind outside 8.2 |
| DG-T11 | **`diag_default_report`** | Prints `GZ_DIAG_DEFAULT_ON=<value>` in every CI run |
| DG-T12 | **Launch check** | A configure accepting mainnet with the option on fails (when mainnet acceptance exists) |
| DG-T13 | **Export redaction** | No identifier, size, fee or rate of the run in a redacted export; amounts bucketed; heights and every wall-clock field relative, and no absolute time anywhere in the file but the manifest's UTC date; one value one pseudonym within an export, different across two |
| DG-T14 | **Not input** | Deleting, cutting or replacing `diag/` between two runs gives the same journal, messages and actions |
| DG-T15 | **No bypass** | `check-diag-io.sh` passes on the tree and fails on a planted object calling `send`, one calling `fsync`, and one writing through `gz_sc_os_posix.write` (B R2-M1); `check-diag-hooks.sh` fails on a planted reference to `gz_journal_os_posix()` outside B18, a planted `gz_journal_import_sealed(…, NULL, …)` in `program/`, a planted `gz_journal_config_t` opened without `.os`, a planted `if (!os) os = &POSIX_OS;` in `journal.c`, and a planted `gz_peers_send` outside `program/net.c`; a stale allow-list line fails |
| DG-T16 | **No silent new types** | `check-diag-coverage.py` and the build fail on a planted `GZ_ACTION_*`, a planted port function and a planted message kind with no mapping |
| DG-T17 | **Forged segments** | A segment sealed to `dpk` with an unknown type, an extra field, a string outside its table, a 5 KiB entry, and bad JSON: every bad entry dropped and counted, the good ones served; with KB, an untagged segment is unreadable |
| DG-T18 | **The secrets flag** | The release binary has no `--test-secrets-out`; the test build on signet and testnet4 refuses to start with it and writes nothing to the descriptor; on regtest it refuses a regular file and accepts only a pipe |
| DG-T19 | **Export limits** | A second export in a session is `429 export_busy`; an oversize range is `export_too_large`; no file appears anywhere during an export; a lock wipes a ready export |
| DG-T20 | **Mainnet never default** | `gzp_diag_default_on(mainnet)` is 0 with the option on (built now) |
| DG-T21 | **Foreign segments** | A `diag.gzk` planted with another key (with KB): at unlock the file is rewritten and every segment sealed to the other key is deleted and counted |
| DG-T22 | **Storage tables traced** | A start, a lock and an unlock, a set-up and a set-up marker clear, **a restore from a backup (`gzp_journal_store_import()`: staging, `gz_journal_import_sealed`) followed by `gzp_journal_store_mark_restored()`**, and a `gzp_journal_dump()`: every call the posix tables receive (counted by a test-build counter **inside** `gz_sc_os_posix` and `gz_journal_os_posix()`, below the tracing tables) equals the `file.op` entries plus the counts in `file.summary`, per table and call. A unit test in `tests/journal` also checks that each of the six table-taking calls answers `GZ_JOURNAL_ERR_ARGUMENT` to a `NULL` table and touches no file |

Vectors: DG-V1 `dsk`, `dpk` from a fixed MSK; DG-V2 a header (untagged and tagged) and one frame from fixed inputs; DG-V3 `diag.gzk`.

---

## 17. Decisions

- `[CONFLICT] Every run traced vs encrypted at rest (DG-D1) — owner: "every run is fully traced" and "encrypted at rest" — ours: a run with no KB and no unlock has no authenticated key — options: (a) hold in memory, write at first unlock, report loss; (b) trust a plain dpk file; (c) write in the clear — choice (a), fail closed; little runs before unlock in Slices 1 and 2; KB closes it in 1.0.0 — revisit if a headless host must be traced before its unattended unlock.`
- `[DEVIATION] Written while locked, unlike the log (DG-D2) — storage-encryption.md 12.1, 8.1 — ours: a separate public-key construction; 4.4, 8.1 amended — options: KL (cannot write while locked); a KB-derived symmetric key (KB holders read it; no KB in Slice 1) — choice: X25519 to a key from MSK — revisit if the storage reviewers prefer crypto_box_seal byte for byte.`
- `[DEVIATION] The log is not yet log.gzl (DG-D3) — storage 12.1, local-api 20.4 — ours: stdout (gzp_log) — choice: leave it, record for the storage track — revisit when GET /api/v1/logs is built. Code: later.`
- `[UNCLEAR] "Channel state never enters the browser" (DG-D4) — local-api.md 1 — ours: names, counters, amounts, txids cross; entries redacted by default — revisit if a reviewer reads the rule wider.`
- `[OPTIONS] Joining processes by a message digest (DG-D5) — ours: 8 bytes of SHA-256, pseudonymised in redacted exports; the tests join by the socket frame log too — revisit if a low-entropy message's digest reveals more than its declared fields.`
- `[OPTIONS] What a redacted export keeps (DG-D6, revised in fix round 1) — ours: identifiers pseudonymised, sizes and fees dropped, amounts bucketed, heights and times relative; the remaining linkability said on the screen — options: drop amounts too; a third level — choice: as above for test networks — revisit before launch (LAUNCH NOTE item 3).`
- `[OPTIONS] The export file is plain (DG-D7) — revisit if exports are attached to public issues by habit.`
- `[OPTIONS] Every off lasts until restart; only a timed on survives one (DG-D8, settled in fix round 1, 3.1) — owner: every run traced during development — choice: fail toward off for stored state, the build default at each start — revisit at launch.`
- `[UNCLEAR] payment_hash never written (DG-D9) — revisit if Slice 2 debugging needs it; a per-run pseudonym would serve.`
- `[OPTIONS] Proposed sizes (DG-D10) — cap 500 MiB, segments 16 MiB, 30 days, ring 65,536, pre-unlock 4 MiB, export 64 MiB compressed — revisit for phones and after DG-T6b.`
- `[OPTIONS] Where the port tracing sits (DG-D11; rev183a's report) — ports.h makes the core call its ports synchronously — options: (a) wrap each port in the program, entries caused by the open step; (b) the core reports port use in its step explanation — choice (a): the core stays unchanged and isolated, and the generated port list checks it — revisit when the signer migration replaces the key port (then gz_sg_* through the same wrapper).`
- `[OPTIONS] Summarising high-volume calls per step (DG-D12) — options: one entry per clock read, verification and random draw; counts per step — choice: counts per step (and per 60 s outside the core), every failure listed singly, every secret-key and signing call listed singly — revisit if a diagnosis needs the order of verifications within a step.`
- `[OPTIONS] A KB tag on segment headers (DG-D13) — options: none (reader validation only); a KB tag where KB exists — choice: the tag where KB exists, required by the reader there — revisit if a signature by a key only the unlocked wallet holds is wanted for segments written unlocked.`
- `[OPTIONS] Exports in memory only (DG-D14) — options: staged on disk sealed; in memory, bounded — choice: in memory, 64 MiB compressed, one per session — revisit if large exports are needed (then sealed on disk under a per-export key, deleted at start).`
- `[OPTIONS] dsk stays derived from MSK (DG-D15; rev183b L4) — options: a random dsk kept in the journal and replaced at erase, so an erase destroys old copies' key — choice: derived, with the Erase screen saying copies stay readable; a random key would need the journal to be read to write, and a journal backup would carry it anyway — revisit if erasing must defeat disk backups.`
- `[OPTIONS] The message digest over the transport's plaintext (DG-D17, fix round 2) — options: over what program/net.c hands the transport (kind, scope, records; not what the frame log sees); over the plaintext Lightning message at q_msg() and gz_noise_decrypt_body() — choice: the latter, the same bytes on both sides of a link, one digest per part — revisit if the transport gains a message layer between q_msg() and encryption.`
- `[OPTIONS] Calls inside a journal append or a start's scan are counted, not listed (DG-D18, fix round 2) — options: one file.op per table call everywhere (dozens per batch, duplicating journal.batch); counts per operation with failures listed — choice: counts in file.summary, every failure and every call outside those two operations listed singly; DG-T22 proves the counts match the calls — revisit if a diagnosis needs the order of a batch's writes and syncs.`
- `[OPTIONS] No default OS table in the journal library (DG-D19, fix round 3) — options: keep the NULL fallback and forbid NULL callers by a source check only; remove the fallback so a NULL table is an argument error, and keep the source check — choice: both (fail closed: a caller the check misses gets an error, not untraced I/O); the library's own tests pass gz_journal_os_posix() explicitly — revisit never; a new table-taking call is added to the check and to DG-T22.`
- `[DECIDED] What the trace may cost (D-208-13; owner, 2026-12-20) — the single budget (engine time per step within 5 % with the mode on) is replaced by two rules (10.4): OFF costs nothing, against a compiled-out build, a required test (DG-T6a); on is measured on end-to-end work, nightly, under about 5 %, a growth over about 10 % flagged (DG-T6b); per-entry cost and the per-step microbenchmark are trends — every trace field and the per-entry timestamps kept.`
- `[DEVIATION] What "compiled out" means (D-208-15) — options: (a) every hook's entry point returns at once, gzd_begin and gzd_on constant 0, the wrappers hand the inner port over, the B18 tables stay as forwarders; (b) the diag sources and every call site removed by the preprocessor — choice (a): the same sources and binary layout but for the hooks, so the comparison sees exactly what the hooks cost with the mode OFF; (b) would touch every boundary and differ in more than the trace — revisit if a reviewer finds OFF-mode work outside a hook.`
- `[DEVIATION] The noise band (D-208-16) — owner's example: the larger of 1 % and 3 standard deviations — options: 3 σ of single runs (on this machine about 10 to 30 % per step, which would let a 15 % OFF cost through); 3 standard errors of the median of the paired per-round ratios — choice: the latter, with the 1 % floor; pairing within a round cancels the machine's load — revisit if the test is flaky on CI's runners (then more rounds, never a wider band). Superseded by D-offcost-4 (the test was flaky on CI's runners).`
- `[DEVIATION] DG-T6a's deterministic guard (D-offcost-1) — the timing check alone is at the edge of what a shared runner resolves (0.17 us a step on CI), and with per-process medians it does not see PR 208's frame log at all (that work ran outside the timed steps, about 810 messages a process) — options: an instruction counter (perf events: absent on CI's virtual machines); counting the work of the whole process (depends on the run's timing, never exact); counting the work done inside hooks while the mode is off, through a scope every hook opens and link-time wrappers in the two test executables — choice: the last; exact, timing-free, zero in both builds; it counts log and format calls, hashes and other crypto, allocations and system calls; not counted: pure computation and clock reads (the timing check's part; gzpf_us reads the clock with the mode off, a known residual, see D-offcost-5) — revisit if a hook needs a counted call with the mode off, or if perf events become available on CI.`
- `[DEVIATION] The two builds at the same time (D-offcost-2) — measured: run in turn, a round's two runs differ by 10 to 40 % on a busy machine (host and member drift together: the machine's speed of the moment); run at the same time the per-round spread fell from about 8.5 % to about 1.9 % — options: in turn, A/B/B/A; at the same time — choice: at the same time, the side started first alternating; also halves the time — revisit if a runner has fewer than two cores.`
- `[DEVIATION] Rotating code placements (D-offcost-3) — measured: the same compiled-out build moved by 2,576 bytes changed OFF over compiled out from -1.9 % to +0.6 % (12 rounds each), so a fixed pair carries a placement bias of either sign (D-208-18's +10.8 % after an unrelated merge, PR 393's +7.0 % from a chain backend change, no program or diagnostics code); a precise test of one pair fails every time on an unlucky placement — options: accept it (a test that fails on unrelated changes); a wider floor; pin the layout (link order, alignment: the program's own code still differs); rotate four placements, the same for both builds in a round — choice: rotate; placement becomes noise of mean about zero that the sign test absorbs; six more links per build — revisit with more placements if a CI run shows a placement-driven failure.`
- `[DEVIATION] The decision (D-offcost-4) — D-208-16's band (the larger of 1 % and three standard errors of the median of 11 ratios) under-estimated its noise (a standard deviation from 11 heavy-tailed ratios) and had no allowance for placement: on CI it failed unrelated pull requests (PR 393: +7.00 % against a 6.54 % band), and on a busy machine it reached 77 %, too wide to see a 16 % cost — options: more rounds with the same band; the sign test's lower bound of the median per-round excess, at 99.9 %, against the same 1 % floor — choice: the sign test; its false-failure rate is stated and holds whatever the noise; the floor is not widened — revisit if CI's figures show the step quantity's per-round spread above about 3 % (then more rounds).`
- `[UNCLEAR] A clock read on the OFF path (D-offcost-5) — gzpf_us (diag_file.c), the B18 forwarders' t0, reads the clock with the mode off (it returns 0 only compiled out): one vDSO call per journal file call, outside the timed steps; not counted by the guard (clock reads are not counted) — options: leave it; return 0 with the mode off (a product change, SAFE lane, with gzpf_op's t0 handling) — choice: leave it in this test-only change and report it — revisit in the diagnostics owner's next change. Resolved in fix round 1: gzpf_us returns 0 with the mode off (gzpf_op reports 0 for a call begun off), and so do the wallet forwarders' and chain.broadcast's (gzpc_vsize) OFF paths.`
- `[OPTIONS] Wall time or CPU time (D-offcost-6) — the quantity is CPU cost, so CPU time was considered — options: the thread's CPU clock per step (CLOCK_THREAD_CPUTIME_ID); getrusage; wall time per step with per-process medians, the two builds at the same time — choice: wall time; the thread CPU clock has no vDSO path, so each read is a system call of a few hundred ns inside a step of about 2.6 to 5 us (it would dominate what it measures), and getrusage is per process and too coarse; preemption, the reason to want CPU time, is what the per-process median removes — revisit if a runner shows a per-round spread above about 3 % with medians.`
- `[OPTIONS] The timing check's power, and the signed-rank alternative (D-offcost-7) — measured on the build server: a fixed 400 ns a step on the OFF path (+9 %) fails every run; 150 ns (+3.5 %) fails in about three runs of four; the timing check sees about +5 % for certain (a bootstrap from the 112 runs' own per-round residuals: +5 % caught in 89 % of runs, +3.5 % in 31 %); the earlier band could see nothing under about 6.5 % on CI and nothing under about 200 % on this server; work a hook does (log, hash, allocation, system call) is the guard's, caught whatever its size — options: keep the sign test (its rate holds exactly, whatever the noise); the Wilcoxon signed-rank bound on the same rounds (about twice the power at +3.5 %, 60 % of runs; but its rate assumes symmetric noise: the same bootstrap gives 0.15 % at the floor against the stated 0.1 %); more rounds (power, at the cost of CI time) — choice: the sign test, 24 rounds — revisit if a small pure-computation cost on the OFF path must be caught for certain (then 48 rounds, or the signed-rank bound with a smaller alpha).`
- `[DEVIATION] Every hook covered, enforced (D-offcost-8; review of PR 407) — the guard's scopes were placed by hand and missed the inline step hooks and the wallet, tree and chain wrappers (a log call and a system call in gzpd_step_end counted 0) — options: a list of hooks kept by hand; the surface enumerated from the symbol table (diagnostics functions the other objects call), the hook headers (static inline functions), the diagnostics sources (functions whose address is taken) and the other sources' macros, each required to open the scope, with the API and test helpers exempt and checked — choice: the enumeration (tests/program/diag_hooks.py); a GZD_HOOK_SCOPE scope for the hooks that are not compiled out, its count required equal to the compiled-out build's; GZD_INNER keeps a wrapped port's own work out of its forwarder's count — revisit if a hook reaches the program another way (a callback registered through a table the enumeration does not see).`
- `[DEVIATION] Pure computation, bounded by reading the machine code (D-offcost-9) — timing on a shared runner resolves a few per cent; an instruction counter (perf events) is absent on CI's virtual machines and valgrind's is 50 times slower — options: compare the text size of the hooked translation units (inlining moves code between functions: noisy); single-step or count instructions at run time (not on CI); compile the hook sources with the mode OFF a constant and read what is left of each hook: loops, calls, instructions — choice: the last; deterministic, a second in any job, every build type and sanitizer (the objects are compiled at -O2 without instrumentation); a hook's OFF path of at most 40 straight-line instructions bounds its cost to some 15 ns a call; x86-64 objdump (CI's runners) — revisit on another architecture (the bound and the parser are x86-64's).`
- `[UNCLEAR] Work the trace does with the mode off by design (D-offcost-10) — the OFF-path check names it: the held-action FIFO kept per submit and per action (gzpd_submit_begin clears passed[] of GZPD_LIST_MAX bytes, gzpd_submit_end and gzpd_carry pass over the step's list), the append's file.summary cleared per journal append (gzpf_summary_begin), the file class looked up per open (gzpf_class_of), a held API call's step per answer, the early chain buffer before the mode is decided, and the unlock's diagnostics key (in both builds) — options: keep it, named, each with its bound (a mode turned on later in the run then attributes held actions, open files and the run's key correctly); skip it with the mode off (a product change: a mode turned on mid-run would misattribute what was held or open before) — choice: keep and name it, bounded, in this test round; the step's own OFF path (gzpd_step_begin, gzpd_step_end) is within the 40-instruction bound — for the owner: whether OFF may keep this bookkeeping.`
- `[DEVIATION] The timing statistics (D-offcost-11; review of PR 407) — the median step alone let a cost on one step in 64 through (mean +25.7 %, passed) — options: the process's total CPU time alone (measured: about 250 ms a run against about 3 ms of steps, so the reviewer's case moved it by +0.1 %: blind to step costs); the thread CPU clock per step (a system call of 1.2 us on the build server, a quarter of a step); the mean step time (a preempted step adds milliseconds: per-round spread 13 to 18 %); the mean of the steps under 40 times the median, besides the median — choice: five quantities, each failing on its own at the same sign-test bound: the median step, the step total (mean under 40 medians: 6 % per-round spread, the reviewer's case +23 % in 20 of 20 rounds), the process CPU time (the whole run's cost, as the review asked), sync and append — revisit with CI's figures.`
- `[DEVIATION] Run time and the early stop (D-offcost-12) — the test took 400 to 607 s on the review server against a 41 to 48 s shard weight and a 900 s timeout — options: fewer rounds (less power); fewer pings per run; a group-sequential test with spent alpha; stop when the 24-round outcome is already fixed — choice: 100 pings a run (half) and the exact early stop (the outcome identical to 24 rounds, checked on 20,000 sequences in program_diag_off_cost_stats); about 13 rounds on a clean run; timeout 300 s; the shard weights measured — revisit if CI's runs exceed the shard weight.`
- `[DEVIATION] Timing under sanitizers and valgrind (D-offcost-13) — a timing comparison under a sanitizer is meaningless (main's test failed a MemorySanitizer shard at +3.85 %) — options: an environment variable (a Release job could set it); the build's own flags (CMake) and the processes' compile-time macros (ASan, MSan, TSan; UBSan has none, so CMake's -fsanitize) and valgrind's client request — choice: the latter; skipped, the guard still runs on 4 rounds; under --timing=required a checker fails the test, so a plain build cannot skip, and the log says "dg-t6a timing check ran" — revisit never.`
- `[UNCLEAR] What timing cannot resolve (D-offcost-14; for the owner) — measured on the build server (fix round 1's table, 20 runs a row, quiet and loaded): a cost of about 7 % or more of the steps' total is caught for certain, on 1 step in 64 or on every step; between about 5 and 7 % 55 to 100 % of the time, at about 3.5 % about half; a cost on 1 step in 1,000 never (such a step costs about 50 times the median, and the step total leaves out steps over 40 medians as it does a preempted one); work a hook does is the guard's whatever its size, and a loop, a call or more than 40 instructions on a hook's OFF path is the OFF-path check's, so these classes are caught deterministically when they sit in a hook; what neither sees: OFF work outside every hook (argument evaluation at a call site, the same in both builds by D-208-15's definition) and work in the named exceptions of D-offcost-10 within their bounds — revisit if perf events reach CI's runners.`
- `[UNCLEAR] The boundary hooks' mode check is a call (D-offcost-16; for the owner) — 35 hooks (33 boundary, 2 internal: per batch, per submit, per message, per chain event and the like; gcc 13, clang 18 inlines more: 32) check the mode only through gzd_begin, an out-of-line function that answers 0 at its first load: one call per hook with the mode off, and the append's file.summary scan (emit, a pass over the call counts, all 0) runs before it; the first OFF-path check modelled gzd_begin as a constant and did not see these calls — options: allow the call in boundary hooks, named, and forbid it in forwarders and inline hooks (they check gzd_on inline first); add `if (!gzd_on()) return;` to each (a product change in 35 hooks) — choice: the first in this round, with the exceptions' bounds measured on the faithful model (gcc 13 and clang 18) — revisit when the diagnostics owner next changes the hooks.`
- `[CRITICAL] DG-T6a's merge gate counts instructions; the wall clock becomes a nightly report (D-offreg-5; D-chat-38, for the owner) — three versions of the wall-clock comparison of two executables failed on code placement, a bias of several per cent larger than the 1 % it tested (PR 407 on CI's clang +6.4 %, PR 416 on CI's gcc +3.5 %, both with byte-identical shared code) — options: more rounds or placements (a bias does not average away); pin the layout (toolchain-specific); count executed instructions exactly — choice: the count gates (the step at most 1 % over compiled out, nothing new run; with the guard and the machine-code check, unchanged), the wall clock runs nightly and fails only on a gross effect (both step quantities above +5 % at every placement pair). Given up: a slowdown that adds no instructions (cache or branch effects) is seen only nightly. Gained: no false failures; exact detection of added work — revisit if the nightly report flags a gross effect, or if hardware instruction counters become available on CI.`
- `[CRITICAL] The hooks around a step do work with the mode off (D-offreg-6; for the owner) — the count shows it, function by function: per journal append gzpf_summary_begin clears its file summary (about 7.5 KB, a memset callgrind counts as about 7,500 instructions, one per byte of rep stos) and gzpf_summary_end runs emit over it; per action gzpd_carry, per submit gzpd_submit_begin and _end keep the held-action FIFO (D-offcost-10); the runner and journal hooks call gzd_begin to test the mode (D-offcost-16). About 645 instructions a step with gcc 15 and 3,265 with clang 21 in this workload, nearly all the memset. None of it is in a step (B1), the quantity rule 1 holds to 1 %; its denominator (the journal's append, the network's send) is not run in the counted program — options: hold it to 1 % of the step (fails today: the promise's quantities do not include it); a per-compiler instruction budget (a ratchet, compiler- and C-library-dependent); report it and fail on any function beyond what it calls today (emit, gzd_begin, memset) — choice: the last; a loop added inside one of those functions is reported, not failed (the gzd_begin control fails because its wrapper is a new function) — revisit: make those hooks test the mode first (a product change to the trace's FIFO and file summary, D-offcost-10), then hold them to 1 % of the event. Corrected and resolved (D-offm1-1, D-offm1-2): the memset that dominated was `gzpd_submit_begin`'s, clearing `passed[]` on every submit (a rep stos), not the file summary's: with gcc 15 +777,164 of the +1,292,249 instructions (about 60 %, +388 a step), the file summary's +41,600 (about 3 %); on CI's gcc 13 the review of PR 416 found the same function. Both are now cleared lazily, and the hooks are held to per-group ceilings.`
- `[DEVIATION] The guard's own counting left out of the count (D-offreg-7) — the scope every hook opens in a test build (test_work.c, gzp_test_scope_enter and _exit and what they call) is test-only code, compiled into each test library separately (with and without GZP_DIAG_OUT), so it is not the same code in the two builds: with it the step measured +1.011 % with gcc 15 (+0.557 % with clang 21), without it +0.729 % (+0.409 %) — options: count it (measures the test's instrumentation, not the product); build the counted programs without it (a third library variant, a full program library build more in every CI job) — choice: left out of both totals with what it calls, both figures printed — revisit if the instrumentation changes what a hook does.`
- `[DEVIATION] The wall clock's placement pairs (D-offreg-8; rev416a M2) — PR 416 moved the compiled-out build twice as far as OFF, so the larger pad was always the compiled-out build's — choice: both builds take the same four pads (0, 1040, 2080, 3120 bytes) and the report pairs them eight ways, (0,0) (1,0) (2,0) (3,0) (1,1) (0,1) (0,2) (0,3): the offset between the two builds' shared code takes seven values and the larger pad falls on each build in three pairs — revisit with the nightly report's per-pair spread.`
- `[DEVIATION] The machine-code check's bounds per compiler (D-offreg-9; PR 407's review M3, rev416a M3) — program_diag_offpath's bounds held for gcc 13 and clang 18 only (gcc 15: t_request 373 against 340; clang 21: gzpd_step_end_on 77 against 74) — options: raise them (loosening: refused); key them by compiler and major version, failing on any other — choice: keyed (OFF_COMPILERS, OFF_EXCEPT_BY_COMPILER in diag_hooks.py, read from the objects' .comment), unchanged values for gcc 13 and clang 18; another compiler fails, naming the table, so a runner image or compiler change is a gating change of its own — revisit when CI's compilers change.`
- `[DEVIATION] The counted step repeats deliver()'s calls (D-offreg-10) — the counted program cannot call executor.c's deliver() (it needs the whole executor: store, network, wallet), and moving deliver()'s step into a shared header trips tools/check-diag-hooks.py H1 (executor.c's deliver() the one caller of gz_node_handle) and check-diag-coverage (the port wrappers' trace calls in executor.c) — options: loosen those two checks; repeat the three step lines and the ports' notes in tests/program/test_off_icount.c — choice: repeat them, executor.c unchanged; the hooks are shared code, so any work added to a hook is counted; work added to deliver() itself between the hooks is not (the guard and the machine-code check do not see it either) — revisit if deliver()'s step changes, or with a check that compares the two.`
- `[DEVIATION] Every callee read, from the disassembly (D-offcost-17; reviews of PR 407) — the first OFF-path check modelled gzd_begin as a constant and gzd_on as 0 and read no callee, so a loop or a system call in either, or in a helper a hook calls, passed — options: a hand list of trusted callees; the call graph from the machine code, every callee read — choice: the latter (tests/program/diag_offpath.py): the real gzd_begin (diag.c, compiled as every build compiles it) and gzd_on (a probe) are read whole (no loop, no call, no system call, at most 24 and 4 instructions); a function of the objects is followed and charged to the hook that reached it; a function the objects do not hold is allowed only where the hook's exception lists it and a table (EXTERNAL) gives its reason and bound (str* and mem* functions, the two pthread mutex calls, the export wipe at stop); an indirect call or jump only as a forwarder's port; anything else, or a line the parser cannot read, fails; program_diag_offpath_neg plants a loop and a system call in gzd_begin, a loop in gzd_on, a call to getpid and a looping helper, and each fails for its own reason (gcc 15, clang 21) — revisit if a listed library function is replaced by the program's own.`
- `[DEVIATION] The bounds and the compiler (D-offcost-18; gcc 15 failure, t_request 373 > 340) — the old bound covered all of t_request, start-up path included, and how much the compiler inlines there (subject_of, gzpc_http_op, the string functions) differs by compiler and version — options: raise the bound (a loosening, refused); split the hook — choice: state the run knows once its mode is decided is named (FACTS: t_request with the early buffer sealed), so a branch on it takes its known side: the steady OFF path is held to the plain 40 (gcc 15: 28 instructions, clang 21: 23) and the start-up path, run until the mode is decided, has its own bound (910 instructions, 11 loops; gcc 15: 727 and 11, clang 21: 317 and 8); objects compiled with -fno-jump-tables (clang made one in gzpc_http_op); every named exception's bound now covers its callees too (PR 407's covered the hook's own code), set by one rule: 1.25 times the larger of gcc 15's and clang 21's count, rounded up to 5, loops the larger of PR 407's and the count measured (gzpd_submit_end 170 for clang 21's 134; gzpf_class_of, run in both builds, 0 beyond compiled out); measured here on gcc 15.2 and clang 21, the only compilers on the build server; CI builds with gcc 13 and clang 18 (ubuntu-24.04), not measured here — revisit when CI's compilers change, or if CI fails a bound.`
- `[DEVIATION] A rare expensive step cannot hide (D-offcost-19; reviews of PR 407) — a cost on 1 step in 1,000 makes a step of about 50 medians, which the step total leaves out as it does a preempted step, and the medians never see — options: a count of long steps (exact binomial: 63 % power at 1 in 1,000 in simulation); the long steps' time pooled over the rounds — choice: a sixth quantity, the steps of 40 medians or more whose thread used CPU for at least half their wall time (a preempted step uses little), pooled over the rounds and decided by an exact permutation bound on their time (each step rounded to 50 us the same way on both sides), at round 12 (0.01 %) and round 24 (0.09 %), with the 1 % floor on the excess time and a pass from round 12 when OFF has at most one such step more; simulated false failures 0 to 0.12 % per 10,000 runs (0.095 % in 100,000 at the noisiest), power 88 % at 1 in 1,000; measured catch table on the build server (quiet, this rule): 1 step in 64 with 2.5 ms caught 3 of 3 (the rare quantity, at round 12), 1 in 1,000 with 2.5 ms 7 of 8 (the rare quantity, at round 24), the reviewer's 1 in 64 (about 0.12 ms, under 40 medians) 3 of 3 (the step total, rounds 20 and 21); PR 407's never at 1 in 1,000 was partly the injector: each process counted calls from 0 and makes a few hundred, so a period of 1,000 never fired (now a random phase per process) — revisit with CI's figures.`
- `[UNCLEAR] Per-step CPU time in program/test_work.c (D-offcost-20) — the rare quantity needs each step's thread CPU time; the step timer lives in program/test_work.c, compiled only into the test executables (gazpacho-test and its placements) — options: a second timer in the harness (cannot see a step); read CLOCK_THREAD_CPUTIME_ID per step in test_work.c, after the step's timed window closes, the same in both builds — choice: the latter; a test-only file under program/, no product code; the read is a system call per step outside the timed window, in both builds alike — revisit if test_work.c moves to tests/.`
- `[DEVIATION] Placements drawn per round, and the layout offsets measured (D-offcost-21; review of PR 407) — with the same placement for both builds in a round, a fixed pair of layouts carries a bias that a commit can move — options: rotate more placements; draw each build's placement independently per round, balanced, in a random order — choice: the latter (seed printed); measured (the step median's mean per-round excess by placement, OFF's four then compiled out's): at this commit -2.2, -2.4, +1.6, +3.5 and +0.5, +2.5, -0.7, -1.8 % (50 quiet runs); with main's #393 merged +2.0, -0.5, -0.5, +5.1 and -0.1, +2.4, +2.5, +1.2 %; with #413 merged +0.8, +4.4, +5.2, +3.4 and +6.5, +5.1, +1.1, +1.5 % (10 runs each; later commits, not earlier: the test exists only on this branch): the offsets are real and move with each commit by up to about 5 %; false failures 0 of 50 quiet and 0 of 50 with two CPU burners at this commit, 0 of 10 at each of the others (see D-offcost-25) — revisit if one placement pair's offset exceeds the floor's reach.`
- `[UNCLEAR] Run time (D-offcost-22) — the rare quantity runs at least 12 rounds (its first look) and at most 24; on the build server, whose steps are bound by its disk's syncs (about 180 a second), a round takes 5 to 9 s: median 76 s and max 186 s over 50 quiet runs, 89 s and 163 s over 50 loaded ones, over 120 s when all 24 rounds are needed; on CI's runners a round takes about 1.2 s (PR 407's runs: 6 to 15 s), so 12 to 24 rounds are about 15 to 30 s — options: fewer pings (less power for the rare quantity); fewer rounds (likewise); accept — choice: accept, measured; the shard weights (30 s) are unchanged — revisit with CI's times after merge.`
- `[UNCLEAR] Not checked mechanically (D-offcost-23) — the calls a hook makes only with the mode on (NOT_OFF: writer_start, gzd_start, gzd_set_key, gzd_stop, printf, fflush in the program-start hooks) are named, not proved unreachable with the mode off; work outside every hook (argument evaluation at a call site) and work inside the named exceptions within their bounds remain unseen by the OFF-path check (D-offcost-14) — options: model the mode's decision in the CFG; leave them named — choice: named, each with its reason — revisit when the program-start hooks change.`
- `[UNCLEAR] DG-T6a under MemorySanitizer and ThreadSanitizer (D-offcost-24) — the merge queue's MemorySanitizer shard failed program_off_work (SHA256's own allocations counted as the caller's, OpenSSL being linked statically; MemorySanitizer's signal() returning its own handler), fixed in the PR 407 branch (only the outermost wrapped call counted; signal()'s previous handler read with sigaction) — options: skip the off-work tests under the sanitizers; build and run them — choice: built and run here (clang 21 MemorySanitizer with OpenSSL 3.0.22 static, as CI builds it; clang 21 ThreadSanitizer; gcc 15 ASan+UBSan): the 9 DG-T6a tests pass, the timing skipped by the build, the guard on 4 rounds, no ThreadSanitizer report; CI runs ThreadSanitizer on the chain worker and adapter only, so these tests are checked under it here only — revisit if CI runs the program tests under ThreadSanitizer.`
- `[UNCLEAR] A layout shift that placements do not remove (D-offcost-25; for the owner) — the placements move all code by one amount, so they average over each function's alignment but not over where the two builds' functions sit relative to each other; that part moves with each commit and is shared by all 16 pairs: the step median's mean over the pairs was +0.1 % at this commit, +1.5 % with #393 merged and +3.4 % with #413 merged; the rounds over 1 % (step median) were 44 % quiet and 50 % loaded here, 52 % and 63 % at the two merged commits (those runs met other jobs' load), which puts a run of 24 rounds at about 0.008 %, 0.08 %, 0.16 % and 2.6 % to fail; the other quantities stay at or under 0.06 % — options: more placements of the same kind (no help: the shift is common to every pair); shuffle the function order per placement (lld's --shuffle-sections with -ffunction-sections: needs lld on CI's runners); raise the floor (a loosening, refused); accept and watch — choice: accept and watch, labelled; no false failure was seen in 120 runs — revisit if CI reports a DG-T6a failure on a pull request with no diagnostics change, or when lld is on the runners.`
- `[DEVIATION] What the hooks around a step still do with the mode off (D-offm1-1; review of PR 416, M1) — gzpd_submit_begin cleared passed[] (GZPD_LIST_MAX, 3,008 bytes, a memset) on every submit and gzpf_summary_begin its file summary on every append, the carry, drop, batch, confirm and timer hooks built their entries' frames before testing the mode — options: drop the held-action FIFO with the mode off (breaks D-offcost-10: actions held while off would be released uncaused or out of order after the mode is turned on); keep everything; keep only the FIFO — choice: the last: with the mode off the hooks test the mode and keep the FIFO (a held action's passed[] mark and its queue slot, one store and one index each), because turning the mode on in the middle of a run must still release the actions held while off, in order and with the right cause; passed[] is cleared lazily as gzpd_submit_end reads it, the file summary on its first counted operation after the mode is turned on (on = 2: begun off, not cleared), the entries made out of line (noinline helpers) so the OFF path has no large frame or stack protector; the confirm's cause is still reset. Entries with the mode on are unchanged; program_diag_offon turns the mode on, off, on in the middle of an append and off, holds and releases actions with the mode off, refuses a submit with the mode off and on, wraps the FIFO, fails a step through deliver()'s step sites, and checks every entry; 18 mutants of the changed lines, 17 killed, one equivalent (the submit entry's mode test: its step's sequence is 0 with the mode off) — revisit if the FIFO itself shows in the count.`
- `[CRITICAL] Absolute ceilings per hook group, per compiler (D-offm1-2; for the owner) — the hooks around a step have no denominator of their own in the counted program but the append (B14), and an instruction count is the compiler's — options: 1 % of the step (they are not in the step); a ratchet against main; absolute ceilings per compiler and major version — choice: the last, each the measured figure rounded up plus 2, with the 1 % rule on the append besides; each row measured on the final code with its own compiler (gcc 13.4 and clang 18.1.8 for CI's 13.3 and 18.1.3, whose first CI run printed the same figures on every group the later change to gzpd_submit_end left alone); the first push's rows for gcc 13 and clang 18 were the newer compiler's, provisionally, and CI's gcc 13 went over them (append 104 against 46): those rows are now measured by the same rule, and the submit rows of all four moved with D-offm1-7's code — revisit if CI prints other figures.`
- `[DEVIATION] The counted step is executor.c's own (D-offm1-3; review of PR 416, L1) — the driver repeated deliver()'s hook calls (D-offreg-10), so a change to deliver() could leave the count measuring something else — options: call deliver() (needs the whole executor); export deliver()'s two step sites as functions (the first push: on CI's gcc 13 the calls cost a stack protector and spilled arguments, the step +1.025 %, over the 1 %); define them once, inline, in a shared header — choice: the last: program/executor_step.h defines gzp_exec_step_open and gzp_exec_step_close, deliver() calls them around gz_node_handle and so does the driver, compiled as the program compiles them; the gate reads the sources to check that both take the sites from the header and neither defines its own, that the sites make the step hooks, that deliver() makes no other call of the trace between them and that the driver's port notes are executor.c's (the hook and coverage checks pass with the header) — revisit if deliver() gains a second path.`
- `[DEVIATION] PR 417's rare costly steps, in the nightly report (D-offm1-4; review of PR 416) — PR 417 made the sixth quantity (D-offcost-19) a merge gate on the wall clock; PR 416 took the wall clock out of the merge gate because placement biases it by several per cent (D-offreg-5) — options: keep it gating with its two looks; drop it; move it to the nightly report — choice: the nightly report, with one look after all 32 rounds (no early stop to spend alpha on), failing the nightly only on its own strong signal: the exact permutation bound at most 0.1 % and OFF's excess above 1 % of compiled out's step time; the step's instruction count gates instead, and a cost on rare steps adds instructions it sees — revisit if the nightly flags it.`
- `[DEVIATION] One symmetric placement scheme (D-offm1-5; review of PR 416) — PR 416 rotates eight symmetric relative-placement pairs in a fixed order; PR 417 draws each build's placement per round independently (D-offcost-21) — options: either alone; both, alternating — choice: PR 416's eight pairs, each round's pair drawn from a printed seed, every pair once in each block of eight rounds: the offset between the builds' shared code still takes seven values and the larger pad falls on each build alike, and no pair recurs in step with the rounds (PR 417's aim) — revisit if a pair's bias moves with the round order.`
- `[CRITICAL] The machine-code check's bounds for CI's compilers (D-offm1-6; for the owner) — PR 417's check follows every callee and its bounds were measured with gcc 15 and clang 21 only (no gcc 13 or clang 18 on the build server); PR 416 keys bounds by compiler — options: gate gcc 13 and clang 18 on the gcc 15 / clang 21 bounds; skip those compilers until measured; key them and confirm from CI — choice: keyed (OFF_COMPILERS lists all four; OFF_EXCEPT holds for each; a compiler whose figures differ gets OFF_EXCEPT_BY_COMPILER rows), any other compiler fails; the first CI run on gcc 13 and clang 18 confirms or splits the rows. That run: clang 18 within every bound; gcc 13's gzpd_submit_end four loop cycles against 1, fixed in the code (D-offm1-7), not the bound — revisit if a compiler's figures split from its family's.`
- `[DEVIATION] A refused submit undone after the loop (D-offm1-7; CI's first run) — gcc 13 compiled gzpd_submit_end's loop, with the refusal tested inside it, into four loop cycles on the OFF path, over the machine-code check's bound of one — options: raise gcc 13's loop bound or give it an exception (loosens a check); write the loop so every compiler makes one — choice: the last: the loop holds every action not handed over, and after it a refused list or broken storage puts the FIFO's count back and holds nothing (the slots written lie past the FIFO's end and are never read); entries with the mode on unchanged; one loop with gcc 13 and 15 and clang 18 and 21, at about 4 more instructions a submit (gcc 15 30.8 to 35.4, clang 21 36.6 to 40.4), within the submit rows of D-offm1-2 — revisit if gcc 13 leaves CI.`
- `[OPTIONS] The nightly baseline (D-208-17) — options: a file in the repository updated by hand; the last nightly's report kept by the workflow (GitHub's cache) — choice: the workflow's cache, the newest report under one key; a missing baseline is reported, never a failure — revisit when the project keeps benchmark history elsewhere.`
- `[UNCLEAR] DG-T6a's residual difference (D-208-18) — on the build server the mode OFF measured +1.3 % per step over the compiled-out build before main's #329 was merged and +10.8 % after it (band 13.5 %), with the same trace code, then +0.3 % (band 11.3 %) after one more line in executor.c; in the machine code the OFF path of a step is one load of gzd_live and two compares, no call; the node's code sits at other addresses in the two binaries — options: accept the band as the measure of what the test can see (about 13 % on that shared machine, narrower on a quiet runner); pin the layout (function alignment, the same link order); measure instructions instead of time — choice: the first, labelled; the test is never loosened — revisit with CI's runner figures and if the excess stays above a few per cent.`
- `[DEVIATION] Anonymous memory on the I/O allow-list (D-208-19) — main's #352 makes the engines' blocks with `mmap` (`MAP_ANONYMOUS`, no file) in `program/executor.c`, which 6.3's symbol scan reports as raw I/O, and no category of the allow-list fits it (it is no boundary, no log, no writer) — options: a new category `anon_memory` (memory, never I/O); list it under `diag` or `pending-6.3` (both untrue); drop `mmap` from the scanned symbols (would also hide a file mapping) — choice: the first, the only true label, and the scan still sees every new `mmap` — revisit if a file is ever mapped, or if the check learns to tell the two apart.`
- `[OPTIONS] Frame padding to 1 KiB (DG-D16) — options: none; 1 KiB; 4 KiB — choice: 1 KiB — revisit with DG-T6b's measurements.`

---

## 18. Open points

1. **Two independent reviews of draft 2**, before any code.
2. **Appendix A** (5.10) with the per-message table, written and reviewed with DG-2 and DG-3.
3. **The engines' rule registry** for `engine.action.rule`, shared by the step explanation and the documents; its form is DG-2's.
4. **`gz-journal` and the sealed format** (6.5): whether the tool opens it today; if not, DG-6 adds it.
5. **Phones** (later): cap, writer thread, sync policy.
6. **The poisoned-host marker** belongs to the lobby and exit specs.
