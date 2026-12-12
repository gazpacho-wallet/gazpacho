# The separate signer process (Track S, S1)

Design note, draft 1, 2026-12-12. **Not yet reviewed: plan draft 5 asks for two reviews by 2027-01-10.** It is Track S part S1 of plan draft 5 (G34, RG7), which the owner adopted on 2026-12-12. The note changes no code. Paths and names refer to `main` at `ac7f794b` (Merge #237), and to the open drafts #184 (`tower-code`, `1a6b869a`), #196 (`tower-code-2`, `83f4563f`), #235 (`idle-lock`, `fab4a151`) and #241 (`lobby-keys`, `f1f89d27`).

**What plan draft 5 asks of this file (Track S, S1):**

- the IPC message set (sections 4 and 5);
- every existing signing operation listed: funding adopt, MuSig2 rounds, channel signing and penalties, the tower (#184, #196 `signer_tower`), sweeps, and the idle lock's key wipe (section 2);
- an estimate for the reviews to check (section 11);
- row 170, the libsecp256k1 illegal callback, decided with its options (section 9).

**The tower-signing message is fixed first, by 2026-12-20**, so that B0-6 is not left waiting (section 5.9). Code starts in January. The "S1 lands" checkpoint is 2027-04-10 at the latest. Slices 4b and 6a wait for it.

This note builds on `docs/notes/signer.md` (the boundary: decisions D1 to D9, the typed operations of 2.3, the key table of 3.1, the CI checks of 7, the migration steps S0 to S6 of 9). Its section 10 sketched a 1.0.0 process. This note replaces that sketch with a design. Where the two differ, this note says so and records the difference as a decision (section 12).

**Lane.** SAFE: keys, signer/, signing. It is a docs-only change: its gates are the spec checks (no addresses, tags, spec vectors, the handbook).

## 0. The rule, in one paragraph

After S1, the `gazpacho` program process never holds the seed, the storage master key, or any key that signs or does static-key ECDH. All of these live in a second process, `gazpacho --gz-signer`, which the program starts from its own executable. The signer process is the `signer/` library of `signer.md` behind a socket. It offers **one request per library operation, with the same name, the same checks and the same refusals**. The library is unchanged in meaning; the process adds a transport, its own sealed state, the unlock, and hardening. The program links a client library, `gazpacho_signer_client`. That library implements `signer/include/gazpacho/signer*.h` over the socket, so the engines and ports do not change when the signer moves out of the process. A refusal stays a refusal, and a signer that has gone away is a new refusal, `GZ_SG_E_SIGNER_GONE`. The program then behaves as a locked wallet, so it fails closed.

## 1. What it protects, and what it does not

### 1.1 The designer and SuperScalar

- **The designer, first-hand** (delvingbitcoin.org topic 1242 post 1, raw text read 2026-12-12; line numbers are of the raw text):
  - Line 12: "We must ensure that the LSP cannot steal funds … unless every end-user can be their own single honest member (i.e. 'your keys, your coins')". Each member's keys are the member's last line of defence, and that is what this note narrows.
  - Line 406: a client that reuses `R` through "client bugs or attempts to recover from old backups (e.g. automated cloud backups of mobile phone data)" leaks "a private key that can be reversed to the root private key". Lines 409-412: with key handover the client "must use hardened hierarchical derivation, and must select new keys at each timeout tree".
  - What we take from this:
    - secret nonces are never written anywhere, the signer's own state included (6.2);
    - every derivation stays hardened inside the signer (`keys.md` 1);
    - a crash loses the nonces rather than risking their reuse.
  - Line 407 suggests that "some form of hashing of the private key and the transaction data" could spare the client from retaining `R`. We do not take that path for MuSig2: BIP 327 forbids a deterministic secret nonce for any signer but the last. We keep random nonces that live only in the signer's memory (`signing-round.md` 8). **This is not a departure.** The designer offers hashing as one possibility, not a requirement.
  - Lines 17-18: members are woken by phone notifications, and "the mechanism should be resilient against a few users being offline". A signer that dies makes its member offline (locked), which the mechanism already tolerates. Section 7.4 makes that the failure mode.
  - **Process separation is not discussed by the designer.** This note adds nothing to the protocol and departs from nothing he says.
- **SuperScalar, the reference implementation** (the import at upstream `50f7fa13`, `core/superscalar/IMPORT.md`): the factory keeps every participant's `secp256k1_keypair` in its own struct, in the same process (`core/superscalar/include/superscalar/factory.h:356`, `channel.h:72`). Gazpacho already departs from this, in the stricter direction, with `signer/` (`signer.md` D1). S1 goes one step further. Wire behaviour is the same, so this departure needs nothing from the SuperScalar team (D-s1design-1).
- **Prior art.** Core Lightning's `hsmd` (one process; a capability mask per client) and VLS (the signer keeps its own state and does not trust the node's), as `signer.md` 10 already cites.

### 1.2 What it protects

The attacker is a bug or a compromise in the program process: a parser for the wire, HTTP, JSON, Electrum or onion data; the local API; a memory disclosure (an over-read, a core file, swap); or a confused deputy, meaning one engine asking for a signature another engine should have asked for. After S1:

- **No key leaves.** Reading all of the program's memory, at any time, gives no seed, no master key, no signing key and no secret nonce (section 8 lists what remains there, and why).
- **Every signature goes through the signer's own checks** (`signer.md` 2.3), run on state the signer holds itself (section 6). That covers the tree it signed, the channel numbers it completed, the sweep pins and the channel indexes it allocated. A compromised program can ask, but it cannot make the signer sign a second commitment for one number (CN-13), a second tree on one outpoint (C10), a sweep to another index, or a raw digest.
- **Signing stops with the program's lock.** The idle lock and the manual lock end the signer process (section 7.3). A program left running with a hostile thread in it then has nothing to ask.

### 1.3 What it does not protect

These limits are stated, not hidden. Each is a decision in section 12.

- **Root, or a debugger with `CAP_SYS_PTRACE`.** Nothing in one user's account protects against that.
- **The passphrase at unlock.** It passes through the program, from the local API to the signer (7.1). An attacker who is inside the program at the moment of an unlock gets the passphrase, and with `keys.gzk` (readable by the same user) everything. S1 closes leaks and bugs. It does not close a live compromise present at unlock (D-s1design-6).
- **The signer's file, across a restart.** The program runs as the same user and can replace the signer's sealed state file with an older copy. While the signer runs, its high-water marks are in its own memory and cannot be moved. Across a restart a rollback is possible unless an anchor outside the user's files exists (6.3, D-s1design-7).
- **The words at set-up and at "show words".** They reach the browser through the program (8). That happens rarely, the person starts it, and it is unavoidable with a browser interface.

## 2. Where signing happens today: every operation

This is the inventory the plan asks for. "Library" means the operation exists in `signer/` on `main`: **built**, or declared and answering `GZ_SG_E_NOT_YET` (`signer/signer.c:482-579`, with four more `void` stubs that do nothing). "Today" is the code that actually signs, or holds the key, in the shipped program. The `#` column is the request number of section 5.

| Area | Operation | Library on `main` | Today (shipped program) | Request | Notes |
|---|---|---|---|---|---|
| Identity | host public key | built (`gz_sg_host_pub`) | `program/keys.c` `gzp_keys_host` | 0x0101 | |
| Lobby | slot add, drop | built | `core/node` slot records; `program/keys.c` note/drop slot | 0x0102, 0x0103 | |
| Lobby | AT_JOIN gate open, close, close all; seat key | NOT_YET | `core/node/lobbyslot.c` `gate_secret` and the key port's `secret()` (`program/executor.c` `port_secret`), `program/keys.c`'s scoped table | 0x0104 to 0x0107 | the S3 block of `tools/signer-boundary-allowed.txt` |
| Lobby | envelope signature (record 240) | built (`gz_sg_sign_envelope`) but no program caller | `program/net.c` `gzp_net_sign` through `port_sign` (`program/executor.c:105`) and `gz_node_crypto_t.sign` (`node.h:280`), `gz_lobby_crypto_t.sign` (`lobby.h:135`) | 0x0108 | K20: fresh aux, already so in `gzp_net_sign` |
| Lobby | terms signature (outer, current) | NOT_YET | `core/lobby/host.c` `crypto.sign` | 0x0109 | |
| Lobby | seat binding (`gazpacho/bind`) | NOT_YET | `core/lobby/member.c` `crypto.sign` (K1: once per seat) | 0x010A | |
| Rounds | MuSig2 round: open, nonce (with its `gazpacho/nonce` attestation), partial, close | NOT_YET | `core/signing/signing.c` (`secp256k1_musig_nonce_gen`, `secp256k1_musig_partial_sign`, `secp256k1_keypair_sec`) with key pairs from `core/node/signslot.c` (`gz_sg_keys`, `secp256k1_keypair_create` from `host_secret` or `gate_secret`) | 0x0201 to 0x0204 | covers every item of a round: the funding tree, design-2 kickoffs and payouts (`core/tree/payout.c`), the close basis (`closeslot.c`), all signed as round items |
| Rounds | the host's `round_tier_result` and `round_abort` | (in `sign_envelope`) | `core/signing/signing.c` `sign_digest`, deterministic | 0x0108 | K20: signed once, saved and resent (`signer.md` 2.3); moves with S4 |
| Transport | BOLT 8 static-key ECDH | NOT_YET | `ports/net/noise.c` `secp256k1_ecdh` with `gzp_net_cfg_t.static_key` (`ports/net/peers.c`, `program/net.c`) | 0x0301 | needs a fifth key kind, the member's process key (D-s1design-11) |
| Funding (host) | plan, sign, spend back, **adopt**, release | NOT_YET (shape fixed; `gz_sg_spend_back_fee_cap` built) | `program/wport.c` over `gzt_funding_build`, `gzt_funding_release`, `gzt_funding_spend_back`, `gzt_funding_adopt`, with a master key per call (`master_now`) | 0x0401 to 0x0405 | adopt re-checks a plan from the journal after a restart (`signer.md` 2.3 `fund_adopt` checks 1-5). In the process the held plan is in the signer's own state (6.1), so adopt is needed only to migrate a pre-S1 journal |
| Sweeps | the host's timeout sweep: hold, pin, sweep, preview | built (`signer/sweep.c`) | `program/exitport.c`, `program/api_recover.c` | 0x0501 to 0x0504 | **[MILESTONE-ONLY]** INTERIM trees only (MT-09, MT-29; the D38 fallback; the `sweep_hold` stand-in, `signer.md` 2.3). Replaced in the real 1.0 by the design-2 host recovery (`exit.md` 7.4, open point 40), a new typed operation in range 0x0Bxx |
| Sweeps | test-only host sweep and the signet recovery's one-coin spend | — | `program/sweep.c`, **test build only** (`GZP_TEST_BUILD`; the release object is empty, `program_release_build`) | none | stays test-only. Never shipped, never a request |
| Channel | basepoints, member point, host per-commitment secret, check secret | built (`signer/channel.c`) | `program/chan_signer.c`, **test build only**; the production port is SL2-B9's B9-4 (`program/chan_port.c`, `reviews/sl2b9plan.md`) | 0x0601 to 0x0604 | |
| Channel | bind, unbind, verification nonce, drop nonces, sign the other's commitment, complete our own, roll back, member secret, point | built (`signer/chan_sign.c`) | as above | 0x0605 to 0x0610 | CN-7 to CN-13, CH-1 |
| Channel | **penalties** (the member's, against a revoked host commitment) | built (`gz_sg_ch_penalties`) | as above | 0x060B | the host's penalties against members (`exit.md` H14) are not built: reserved, 0x0611 |
| Channel | the member's own claim: anchor-only child, HTLC-success and its child | built (`gz_sg_ch_sign_own`) | as above | 0x060C | the exit engine (`core/exit`) signs nothing itself: tree and payout transactions are round items, claims are `sign_own`, the host's sweeps are `host_sweep` |
| Payment | node id, onion ECDH (peel), invoice | built (`signer/chan_pay.c`) | as above | 0x0701 to 0x0703 | |
| Payment | onion build (the payer's one-time session key) | — | `core/onion/onion.c`, `core/payment/pay_onion.c` | none | **stays in the program**, as a named exception (section 8; D-s1design-10) |
| Tower | member session key: public key, sign the five session kinds | on #184/#196 only (`signer/tower.c`, `gazpacho/signer_tower.h`: `gz_sg_tw_key_import`, `_pubkeys`, `_sign`) | not on `main`. #196's `core/tower/member.c` keeps the session key in the journal and imports it | 0x0801, 0x0802 | fixed first, section 5.9 (B0-6) |
| Tower | the tower's static key (the `gazpacho-tower` service) | on #184/#196 only | `program/tower/main.c` on #196, in the tower's own process | none | outside S1 (D-s1design-9) |
| Tower | `backup_root` (symmetric; signs nothing) | — | #196: derived at `m/254315617'/net'/8'/0'` (`keys.md` 13 on that branch) | 0x0803 | D-s1design-8 |
| Lock | the idle lock's and the manual lock's key wipe | `gz_signer_wipe`, `gz_sg_gate_close_all` (a stub), `gz_sg_ch_drop_nonces` | the drop of `storage-encryption.md` 8.1 (#54); the idle timer is on #235 (`local-api.md` 4.10 IL-5) | 0x0004 | section 7.3 |
| Unlock | the seed source and the derivation layer | `gz_sg_seed_source_t` (an input) | `program/store_unlock.c` (`gzw_phrase_to_seed`), `program/keys.c` (`gzw_bip32_master`, `gzw_bip32_child_priv`) | 0x0003 | section 7.1 |

**Two findings from this inventory:**

1. **The library is not finished.** Twelve operations still answer `GZ_SG_E_NOT_YET`, and four more are empty `void` stubs. The shipped program signs rounds, envelopes, terms, bindings, ECDH and fundings outside `signer/`; the S3, S4/S5 and S4 blocks of `tools/signer-boundary-allowed.txt` list each use. A process can only hold what the library holds, so `signer.md`'s steps S4 (rounds, envelopes, ECDH, derivation) and S5 (funding) are part of S1's cost (section 11).
2. **Name clash.** In `core/node`, `gz_sg_*` is the *signing slot* (`signslot.c`: `gz_sg_init`, `gz_sg_keys`, `gz_sg_ops`, …), not the signer. The process work renames the slot's prefix to `gz_ss_*` in the commit that removes `gz_sg_keys`. Otherwise the boundary check's report and the client stub's symbols are ambiguous (D-s1design-12).

## 3. Shape

### 3.1 Processes

```
 gazpacho (program)                                   gazpacho --gz-signer
 ┌───────────────────────────────┐   CONTROL socket   ┌─────────────────────────┐
 │ local API, node, engines,     │<──────────────────>│ signer/ library          │
 │ transport, chain, journal     │   WORK socket      │ unlock (Argon2id, keys.gzk)│
 │ gazpacho_signer_client        │<──────────────────>│ own sealed state (fd 5)  │
 │ storage subkeys (KJ, KL, …)   │                    │ seccomp, no dumps, mlock │
 └───────────────────────────────┘                    └─────────────────────────┘
```

- **Start.** The program makes two `socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC)` and opens (or creates) the signer's state file `signer.gzs` in the data folder (`O_RDWR | O_APPEND | O_CLOEXEC`, mode 0600). It forks, and the child sets the three descriptors at 3 (CONTROL), 4 (WORK) and 5 (state), closes every other descriptor (`close_range`), and runs `execve(own path, "--gz-signer")`, exactly as the KDF helper runs today (`ports/storage/crypto/sc_kdf.c:207-241`: `socketpair`, `fork`, `execl(path, path, "--gz-kdf-helper")`). Using the program's own executable means one binary to ship and no path to plant.
- **`SOCK_SEQPACKET`** keeps message boundaries in the kernel, so there is no stream reassembly code to fuzz. A message is one `send` and one `recv` of at most `GZ_SGP_MAX_FRAME` bytes (4.1).
- **Two sockets, not one per engine.** `signer.md` 10 sketched one socket per client part with a capability mask each. Inside one program process every socket is reachable by any thread, so per-engine masks stop confused-deputy bugs but not an attacker. The note keeps the mask *table* (5.1) as code, checked on each request, and uses two sockets:
  - CONTROL carries unlock, lock, status and shutdown: the only socket that carries the passphrase, and the only one served while locked;
  - WORK carries every operation.

  A later split, such as a transport in its own process, gets its own socket and mask without a protocol change (D-s1design-3).
- **Single-threaded signer.** One `ppoll` loop over the two sockets, one request at a time. CONTROL is served first. The client allows one outstanding request per socket and serialises callers with a mutex, so ordering is the program's.
- **Platforms.** Linux has the full measures. macOS has everything but seccomp: no `close_range` (it loops on `close`), and no seccomp (`PT_DENY_ATTACH` and the sandbox profile are a later hardening). It says so in the log at start, as `signer.md` 10 says. Windows: the program does not build there today (`fork` in `sc_kdf.c`), so nothing changes.

### 3.2 The client library

`gazpacho_signer_client` (in `signer/client/`, linked by `program/` only) defines every function of `signer.h`, `signer_channel.h` and, after B0-6, `signer_tower.h`. Each one encodes its arguments (section 4), sends, waits, decodes, and returns the signer's code. Output buffers are zeroed first and filled only on `GZ_SG_OK`, the library's own rule (`signer.h:31-33`).

- **One header, two implementations.** A CMake option `GZ_SIGNER_PROCESS` (ON by default from the S1-9 piece on) chooses which one `gazpacho` links: `gazpacho_signer` (in the process) or `gazpacho_signer_client` (out of it). Every test that drives the signer through its header runs against both (section 10.2), so the two cannot drift apart.
- **[MILESTONE-ONLY]** The in-process link in the release build, until "S1 lands" (2027-04-10 latest). In the real 1.0 the release build links only the client, `program_release_build` asserts it, and the in-process link stays for unit tests only.
- **What the client can still check without trusting the signer**, and does: reply lengths, and that a signature verifies under the public key the program already holds. A partial signature, for example, is verified by the engine as today (`signer.md` 2.3 `partial`).

### 3.3 Hardening of the signer process

At start, before it reads a byte from a socket, the signer:

1. sets `RLIMIT_CORE` to 0, `PR_SET_DUMPABLE` to 0 (no ptrace or `/proc/pid/mem` from the same user without `CAP_SYS_PTRACE`) and `PR_SET_NO_NEW_PRIVS`;
2. checks that descriptors 3, 4 and 5 are what it expects (two seqpacket sockets, one regular file) and that no other descriptor is open, otherwise it exits 2;
3. keeps every secret in `sodium_malloc` memory: locked, guard pages, `MADV_DONTDUMP`, as `signer_tower.h` on #196 already does. **No `mlockall`.** The unlock's Argon2id fills 256 MiB (`storage-encryption.md` 4.2), and `mlockall(MCL_FUTURE)` would make that fail on the default `RLIMIT_MEMLOCK` of 8 MiB. This is a departure from `signer.md` 10 (D-s1design-4);
4. installs a seccomp filter that allows only these calls; any other call kills the process (`SECCOMP_RET_KILL_PROCESS`):
   - `read`, `write`, `recvmsg`, `sendmsg`, `ppoll`, `pread64`, `fsync`, `fdatasync`, `lseek` (on descriptor 5 only), `fstat`;
   - `getrandom`, `clock_gettime`, `futex`;
   - `mmap`, `munmap` and `mprotect`, never with `PROT_EXEC`; `madvise`, `mlock`, `munlock`, `brk`;
   - `exit_group`, `rt_sigreturn`.

   There is no `open`, `socket`, `connect` or `execve`. `pread64`, `fsync`, `fdatasync`, `lseek` and `fstat` are added to `signer.md` 10's list for the state file (6). `mlock` and `munlock` are added for `sodium_malloc`.

The filter is tested (10.1, test SP-7): a test build request makes the signer call `openat`, and the process must die with `SIGSYS`.

## 4. The wire format

### 4.1 Frames

One frame is one seqpacket message:

| Offset | Field | Size | Meaning |
|---|---|---|---|
| 0 | `version` | u8 | 1. A frame of another version: the signer answers `GZ_SG_E_ARG` and closes the socket |
| 1 | `flags` | u8 | bit 0: a reply. Other bits must be 0 |
| 2 | `type` | u16 BE | the request number (section 5); a reply carries the same number |
| 4 | `id` | u32 BE | chosen by the client, increasing per socket; the reply carries the same id |
| 8 | `status` | u16 BE | 0 in a request; in a reply, the `gz_sg_err_t` value |
| 10 | `length` | u32 BE | the body's length; the frame is exactly 14 + `length` bytes |
| 14 | body | `length` | the fields of section 5, in order |

- `GZ_SGP_MAX_FRAME` = 1,048,576 bytes. The largest request is `round_open` of the biggest tree: `GZ_TREE_MAX_NODES` (800) × `GZ_TREE_MAX_TX` (720) is 576,000 bytes of unsigned transactions, plus the definition's other fields. A frame above the limit, or one whose `length` does not match, is refused unread (`GZ_SG_E_ARG`) and the socket is closed.
- **The body is a fixed sequence of fields, not free TLV.** Integers are big-endian. Byte strings of fixed size are written raw. A variable byte string is a u32 BE length then the bytes, with a per-field maximum. An array is a u16 BE count then the elements, with a per-field maximum. A request whose body has bytes left over after its last field is refused. Every field's maximum is the library's own constant (`GZ_SIGN_MAX_*`, `GZ_TREE_MAX_*`, `GZ_CH_MAX_HTLC`, `GZ_LOBBY_MAX_ENV`, `GZ_SG_TW_PRE_MAX`). The codec is generated from one table (`signer/client/sgp_table.h`) used by both the client and the server, so one table defines each message.
- **Why not the project's TLV record writer**, as `signer.md` 10 proposed: the record writer allows unknown odd records and any order, which is right for the wire between parties and wrong for a private interface where every byte is the signer's to check. A fixed layout gives one valid encoding per request (D-s1design-5).

### 4.2 Reply rules

- A reply has the request's `type`, `id` and `flags` bit 0 set.
- On `status` 0 the body is the operation's outputs, in order. On any other status the body is empty. That matches the library, where every output is zeroed on refusal.
- The client refuses a reply with the wrong id, type or length, and treats it as the signer gone (7.4).
- **Logging.** The signer logs nothing that the program does not already know. It sends a log line as a reply field only in test builds (`status` line). It never writes to standard error after start: descriptor 2 is closed.

### 4.3 Time limits

Every request has a deadline in the client: `GZ_SGP_DEADLINE_MS`, 30,000 by default and 120,000 for `round_open` and `unlock` (the 256 MiB Argon2id and a 64-member tree's key aggregation). The S1-5 piece measures both on the build server and on a 4-core laptop, and sets the constants to at least four times the slowest measurement. **A missed deadline is "signer gone"** (7.4). The client never retries a request, so a retry cannot double a signature (CN-13), and the signer's own checks refuse a duplicate anyway.

## 5. The message set

### 5.1 Numbers and masks

Request numbers are a new namespace, used only on these two sockets. They are not journal record codes, rule ids or wire kinds, so they collide with none (checked against `main` and every open branch on 2026-12-12: no `GZ_SGP_` or signer-request number exists anywhere). Ranges:

| Range | Area | Socket | Mask |
|---|---|---|---|
| 0x0001-0x00FF | life cycle | CONTROL | `LIFE` |
| 0x0101-0x01FF | identity and lobby | WORK | `LOBBY` |
| 0x0201-0x02FF | signing rounds | WORK | `ROUND` |
| 0x0301-0x03FF | transport | WORK | `ECDH` |
| 0x0401-0x04FF | host funding | WORK | `FUND` |
| 0x0501-0x05FF | the host's INTERIM sweep **[MILESTONE-ONLY]** (replaced by 0x0Bxx, below) | WORK | `SWEEP` |
| 0x0601-0x06FF | channel | WORK | `CHANNEL` |
| 0x0701-0x07FF | payment | WORK | `PAY` |
| 0x0801-0x08FF | tower | WORK | `TOWER` |
| 0x0901-0x09FF | storage operations that touch the seed | CONTROL | `LIFE` |
| 0x0A01-0x0AFF | reserved: the on-chain wallet's own sends (`signer.md` 2.3, "later typed wallet operations") | WORK | `WALLET` |
| 0x0B01-0x0BFF | reserved: exits and the design-2 host recovery (`exit.md` 7.4), the host's penalties | WORK | `EXIT` |
| 0x7F00-0x7FFF | test builds only; refused by a release signer (`GZ_SG_E_KIND`) | either | `TEST` |

The WORK socket's mask is every WORK mask. The CONTROL socket's mask is `LIFE`. The signer checks the mask against the type **before decoding the body**. A request outside the mask is refused with `GZ_SG_E_KIND`, and a counter of refusals by type is kept (in the `status` reply). Every WORK request is refused with `GZ_SG_E_NO_SEED` while the signer is locked, except 0x0101 (`host_pub`), which needs the seed too and is therefore also refused.

### 5.2 Life cycle (CONTROL)

| # | Name | Request | Reply | Notes |
|---|---|---|---|---|
| 0x0001 | `hello` | `version` u8 (1); `role` u8 (1 host, 2 member); `network` u8 (`gzw_network`) | `version` u8; `state` u8 (0 locked, 1 unlocked); `incarnation` u64 | The first request on CONTROL. A `role` or `network` other than the one sealed in the signer's state is refused (`GZ_SG_E_ARG`). Mainnet is refused before anything else |
| 0x0002 | `status` | — | `state` u8; `seed_held` u8; counts: gates, rounds, secret nonces, bound channels, held trees, held plans, tower sessions (u16 each); `refused_by_mask` u32; `illegal_callbacks` u32 (section 9) | Never returns a secret. Used by tests 10.1 |
| 0x0003 | `unlock` | `passphrase` (bytes, at most 1,024); `keyfile` (the bytes of `keys.gzk`, at most 4,096); `guard` (the bytes of `guard.gzg`, at most 65,536) | `subkeys`: the storage keys of 7.1 (fixed list); `host_pub` [33] (host) or zeroes; `epoch` u32; `frozen` u8 | 7.1. A wrong passphrase: `GZ_SG_E_NO_SEED`, with no other output. The attempt delays of `storage-encryption.md` 12.3 stay the program's (it keeps `attempts.gza`) |
| 0x0004 | `lock` | `reason` u8 (1 manual, 2 idle, 3 shutdown) | `wiped`: the counts of `status` before the wipe | 7.3. The signer then exits 0 |
| 0x0005 | `config` | `max_feerate` u64; `sweep_ceiling` u64; `sweep_index_cap` u32 | — | 6.4. Accepted only within 60 s after an `unlock` and before any WORK request (the person's fresh unlock is the authority), and only within the library's own bounds (`GZ_SG_FEERATE_HARD_MAX`, `GZ_SG_INDEX_LIMIT`) |
| 0x0006 | `shutdown` | — | — | As `lock` with reason 3, when the program stops |

### 5.3 Identity and lobby (WORK, `LOBBY`)

Each row is the library function of the same name. Its checks and refusals are those of `signer.md` 2.3 and the header comments. Fields are the C parameters in order: `slot` is `scope` [32], `epoch` u32, `key_index` u32; `key` is u8 (`gz_sg_key_t`).

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0101 | `gz_sg_host_pub` | — | `pub` [33] |
| 0x0102 | `gz_sg_slot_add` | `slot` | `contribution_pub` [33]; `factory_pub` [33] |
| 0x0103 | `gz_sg_slot_drop` | `scope` [32] | — |
| 0x0104 | `gz_sg_gate_open` | `scope` [32]; `digest` [32] | `factory_pub` [33] |
| 0x0105 | `gz_sg_gate_close` | `scope` [32] | — |
| 0x0106 | `gz_sg_gate_close_all` | — | — |
| 0x0107 | `gz_sg_seat_key` | `scope` [32]; `seat_key` [33] | — (in the process, a seat key the signer already holds in its own state wins. A different one is refused, `GZ_SG_E_SEAT_KEY`, 6.1) |
| 0x0108 | `gz_sg_sign_envelope` | `key` u8; `scope` [32]; `kind` u16; `records` (bytes, at most `GZ_LOBBY_MAX_ENV`) | `sig` [64] (`fresh` is always 1 on the wire. The test-only `fresh` = 0 exists only in `gazpacho_signer_vectors`, which has no server) |
| 0x0109 | `gz_sg_sign_terms` | `outer` (bytes); `current` (bytes) | `outer_sig` [64]; `current_sig` [64] |
| 0x010A | `gz_sg_sign_binding` | `scope` [32]; `key` u8 | `sig` [64] |

### 5.4 Rounds (WORK, `ROUND`)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0201 | `gz_sg_round_open` | `scope` [32]; `def`: `gz_sign_def_t` in the canonical encoding of `signer/client/sgp_def.c` (participants, items with their unsigned transaction, signers, merkle root and spent-output reference, the funding amount and script, `terms_digest`); `round_id` [32]; `host_random` [32] | `handle` u32 |
| 0x0202 | `gz_sg_nonce` | `handle` u32; `item` u16 | `pubnonce` [66]; `attest_sig` [64] |
| 0x0203 | `gz_sg_partial` | `handle` u32; `item` u16; `nonces` (array of [66], at most `GZ_SIGN_MAX_PARTICIPANTS`) | `psig` [32] |
| 0x0204 | `gz_sg_round_close` | `handle` u32 | — |

The canonical `def` encoding is new. The library takes a C struct, but the wire must not carry padding or pointers. `sgp_def.c` encodes and decodes it, with a round-trip test over every round the signing tests build, and fuzzing (10.3). **In the process, C10 and C7 come from the signer's own state** (6.1): an outpoint signed under one tree digest is refused under another, even after the program's journal is rolled back.

### 5.5 Transport (WORK, `ECDH`)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0301 | `gz_sg_ecdh` | `key` u8 (HOST, CONTRIBUTION, or PROCESS: D-s1design-11); `has_slot` u8; `slot` (if `has_slot`); `point` [33] | `shared` [32] |

The BOLT 8 handshake makes one static-key ECDH per connection (act two for the responder, act three for the initiator), so the per-connection cost of the socket (tens of microseconds) does not matter.

### 5.6 Host funding (WORK, `FUND`)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0401 | `gz_sg_fund_plan` | `req` (`gzt_funding_request`, canonical); `coins` (array, at most `GZT_MAX_COINS`) | `info`; `unsigned_tx` (bytes); `prevouts` (array) |
| 0x0402 | `gz_sg_fund_sign` | `txid` [32] | `tx` (bytes) |
| 0x0403 | `gz_sg_fund_spend_back` | `txid` [32]; `input` u32; `fee` u64 | `tx` (bytes) |
| 0x0404 | `gz_sg_fund_adopt` | `unsigned_tx` (bytes); `txid` [32]; `funding_script` [34]; `amount` u64 | — |
| 0x0405 | `gz_sg_fund_release` | `txid` [32] | — |

The `max_feerate` ceiling is the signer's own (5.2 `config`, 6.4), never a request field (review A of #71, M3). **Adopt in the process.** Plans the signer built are in its own state (6.1) and come back at its next start without the program. `fund_adopt` remains for one job: taking over a plan from a journal written before S1, with every check of `signer.md` 2.3. A plan in both places must agree byte for byte, otherwise `GZ_SG_E_PLAN`.

### 5.7 The host's INTERIM sweep (WORK, `SWEEP`) [MILESTONE-ONLY]

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0501 | `gz_sg_sweep_hold` | `slot`; `terms` (the build input, canonical); `tree` (canonical); `pin` u32 | — |
| 0x0502 | `gz_sg_sweep_pin` | `scope` [32]; `index` u32 | — |
| 0x0503 | `gz_sg_host_sweep` | `slot`; `inputs` (array of outpoint [36] and sequence u32, at most `GZ_SG_SWEEP_MAX_IN`); `locktime` u32; `wallet_index` u32; `reported_mark` u32; `fee` u64 | `tx` (bytes) |
| 0x0504 | `gz_sg_host_sweep_preview` | as 0x0503 | `txid` [32]; `vsize` u32 |

**[MILESTONE-ONLY]** The whole range exists for INTERIM trees and is replaced in the real 1.0 by the design-2 host recovery's own typed operations (0x0Bxx; `exit.md` 7.4, open point 40; MT-09, MT-29). **In the process:**

- the held tree and the per-scope pin live in the signer's own state (6.1). That closes `signer.md` 2.3's reported departure: "the pin's durability still rests on the program's journal". The pin passed in `sweep_hold` or `sweep_pin` is accepted only for a scope with no pin in the signer's state. A different one is refused (`GZ_SG_E_SWEEP_DEST`);
- **D38's fallback** (`reported_mark`) stays while the signer cannot read `receive.gzm`. It is removed if the receive mark moves into the signer's state (D-s1design-13).

### 5.8 Channel and payment (WORK, `CHANNEL`, `PAY`)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0601 | `gz_sg_ch_basepoints` | `c` u32 | `basepoints` (`gz_ch_basepoints_t`: five [33]) |
| 0x0602 | `gz_sg_ch_member_point` | `c` u32; `funding_txid` [32]; `vout` u32; `n` u64 | `point` [33] |
| 0x0603 | `gz_sg_ch_host_secret` | — | `secret` [32]; `point` [33] (the host's random per-commitment secret, which the host journals, CH-OP-3: a named exception, section 8) |
| 0x0604 | `gz_sg_ch_check_secret` | `point` [33]; `secret` [32] | — |
| 0x0605 | `gz_sg_ch_bind` | `slot`; `c` u32; `other_factory` [33]; `kickoff` (bytes); `leaf` (bytes); `payout_script` (bytes, at most 34) | `handle` u32; `funding_txid` [32]; `amount` u64 |
| 0x0606 | `gz_sg_ch_unbind` | `handle` u32 | — |
| 0x0607 | `gz_sg_ch_vnonce` | `handle` u32; `n` u64 | `pubnonce` [66] |
| 0x0608 | `gz_sg_ch_drop_nonces` | `handle` u32 | — |
| 0x0609 | `gz_sg_ch_sign_other` | `handle` u32; `st` (`gz_ch_state_t`, canonical); `n` u64; `their_vnonce` [66] | `signed` (`gz_sg_ch_signed_t`: `psig` [98], `txid` [32], `n_htlc` u32, HTLC txids and signatures) |
| 0x060A | `gz_sg_ch_complete` | `handle` u32; `st`; `n` u64; `their_psig` [98] | `sig` [64]; `txid` [32] |
| 0x060B | `gz_sg_ch_penalties` | `handle` u32; `st`; `secret` [32] | `penalties` (array of `gz_ch_penalty_signed_t`, at most `GZ_CH_MAX_PENALTY`) |
| 0x060C | `gz_sg_ch_sign_own` | `handle` u32; `st`; `n` u64; `preimages` (array of [32], at most `GZ_CH_MAX_HTLC`) | `own` (`gz_sg_ch_own_t`) |
| 0x060D | `gz_sg_ch_rollback` | `handle` u32; `n` u64; `prev_txid` [32] | — |
| 0x060E | `gz_sg_ch_member_secret` | `handle` u32; `n` u64 | `secret` [32] (a per-commitment secret for `revoke_and_ack`, sent to the host at once; section 8) |
| 0x060F | `gz_sg_ch_point` | `handle` u32; `n` u64 | `point` [33] |
| 0x0610 | reserved | — | — |
| 0x0611 | reserved: the host's penalties against a member's revoked commitment (`exit.md` H14) | — | — |
| 0x0701 | `gz_sg_ch_node_id` | `c` u32 | `id` [33] |
| 0x0702 | `gz_sg_ch_onion_ecdh` | `c` u32; `point` [33] | `ss` [32] |
| 0x0703 | `gz_sg_ch_invoice` | `c` u32; `inv` (`bolt11_invoice_t` fields, canonical) | `invoice` (bytes, at most 2,048) |

**What moves out of `gz_sg_ch_bind_t` in the process** (6.1):

- `incarnation`, `own_completed`, `other_signed` and `other_txid` stop being inputs. The program's journal supplies them today (`signer_channel.h`: "From the journal, after a restart"). In the process the signer keeps them in its own state, so a rolled-back program journal cannot make the signer sign a second commitment for one number (CN-13). This is what VLS does and what `signer.md` 10 asked for.
- `payout_script` stays an input until the signer reads it from the held set's terms (B9-3's hold, `reviews/sl2b9plan.md` S-7), as the header already says.
- The kickoff and leaf are checked against the signer's own held tree once B9-3 lands (MT-54).

### 5.9 The tower (WORK, `TOWER`): fixed first, for B0-6, by 2026-12-20

B0-6 (plan draft 5 section 3; gate status row B0-6): **the tower key signs only through `signer/`** (WT-8, G18, G25), written against this message, or under an owner-signed scoped exemption. #196 does not merge before then. #184 and #196 already move signing into `signer/tower.c` behind `gazpacho/signer_tower.h`. They have two gaps against `signer.md`:

1. **The member's session key is a secret the program holds.** `gz_sg_tw_key_import(role, secret)` takes it from #196's journal ("The journal keeps every factory blob's ciphertext, and the session key that stored it", `watchtower.md` on #196). In S1 the program must never hold it.
2. **Deterministic signatures.** `gz_sg_tw_sign` signs "deterministic (no auxiliary data)", against decision K20 (every signature draws fresh `aux_rand` from the random port). `signer/tower.c` also makes its own secp256k1 context with libsecp256k1's default (aborting) illegal callback, not randomised. That conflicts with section 9.

**The fixed message.** The session key becomes **a key the signer derives**, so the program holds only a session number `t` (public) and the public key:

```
session key (member, toward one tower) = the BIP 32 secret key at
    m / 254315617' / net' / 9' / epoch' / t'          (every step hardened)
t: the session number, 0 to 2^31 - 1, allocated by the program, journalled before first use, never reused in an epoch
```

| # | Function (library, replaces `gz_sg_tw_key_import` for the session role) | Request | Reply |
|---|---|---|---|
| 0x0801 | `gz_sg_tw_session_pub(sg, uint32_t t, uint8_t xonly[32], uint8_t compressed[33])` | `t` u32 | `xonly` [32]; `compressed` [33] |
| 0x0802 | `gz_sg_tw_session_sign(sg, uint32_t t, gz_sg_tw_kind kind, const uint8_t *pre, size_t len, uint8_t sig[64])` | `t` u32; `kind` u8; `pre` (bytes, exactly `gz_sg_tw_kind_len(kind)`) | `sig` [64] |
| 0x0803 | `gz_sg_tw_backup_root(sg, uint8_t root[32])` | — | `root` [32] (D-s1design-8) |

Checks for 0x0802, in order, before signing:

1. a live, unlocked signer, the current epoch, not frozen: `GZ_SG_E_NO_SEED` or `GZ_SG_E_EPOCH`;
2. `t` below 2^31: `GZ_SG_E_ARG`;
3. `kind` is one of the five session kinds, 1 to 5 (`GZ_SG_TW_SESSION`, `STORE`, `EXTEND`, `DELETE`, `QUERY`). The three tower kinds, 6 to 8, are refused under every session key (`GZ_SG_E_KIND`), so a member's signer can never sign a tower's answer;
4. `len` equals the kind's fixed preimage length (69, 53, 85, 81, 113): `GZ_SG_E_ARG`.

It computes `TH(tag(kind), pre)` itself with the tags of `PROTOCOL.md` 8.2 (`gazpacho/tower-session` … `gazpacho/tower-query`, as on #196) and signs with BIP 340 and **32 fresh bytes of `aux_rand` from the random port** (K20). It verifies the signature before returning it. On any refusal `sig` is zeroed.

**Why derive and not keep a random key** (D-s1design-2):

- with a derived key the program's journal holds no secret, the library and the process have the same interface, and no signer state is needed before S1's state piece (S1-8);
- the epoch in the path keeps `watchtower.md`'s rule that "after a restore … no session key can `extend` the old blobs": a restore starts a new epoch (`safety-rule.md` R2), so it derives new session keys;
- branch `9'` is new and apart from every other family. `8'` is the tower's `backup_root`, which on #196 says "nothing else is ever derived under `8'`". `9'` is unused on `main` and on every open branch (checked 2026-12-12);
- `9'` and its path go into `docs/notes/keys.md` 1 and 13 and `spec/watchtower.md` 3.1 in the B0-6 change, with a vector in `tools/keys-vectors.py`.

**The tower's static key** (the `gazpacho-tower` service, `program/tower/main.c` on #196) keeps `gz_sg_tw_key_import` with `GZ_SG_TW_ROLE_TOWER`. The service has no seed and no wallet, and its key is in `sodium_malloc` memory in its own process. It is outside S1 (D-s1design-9). Its signatures also take fresh `aux_rand` (K20), and its context is made as section 9 says.

**What B0-6 changes on #196** (3-5 days, in B0-6's own estimate, not S1's):

- `signer_tower.h` gains 0x0801 to 0x0803 as library functions on `gz_signer_t`;
- `gz_sg_tw_key_import` keeps only the tower role, refusing `GZ_SG_TW_ROLE_SESSION`;
- `core/tower/member.c` journals `t` and the public key, not the secret;
- `signer/tower.c` signs with the signer's random port and context;
- `check-signer-boundary.sh --no-growth` passes with no new allow line.

## 6. The signer's own state

### 6.1 What it keeps

`signer.gzs`, on descriptor 5, is an append-only file of sealed records. It holds what the signer must not take from the program, because each item is a guard against signing twice or signing the wrong thing:

| Item | Today kept by | Why the signer keeps it |
|---|---|---|
| role, network | the program's options | a program restarted with another role cannot make a host signer act as a member (5.2 `hello`) |
| the signer's settings (`max_feerate`, `sweep_ceiling`, `sweep_index_cap`) | `gz_sg_config_t`, from the program | 6.4 |
| `incarnation` (a count of starts) | the node's journal (`gz_sg_ch_bind_t.incarnation`; `signing-round.md` 8) | session ids; never lower after a rollback |
| `seat_key` per scope | the node's journal (`seat_key` field 10) | BD5 across restarts |
| held trees, per-scope sweep pin **[MILESTONE-ONLY]** (INTERIM; design-2 holds stay) | program journal (`exit_destination`), passed back in `sweep_hold` | `signer.md` 2.3, check 8: "MUST be kept in the same durable store as the held tree" |
| B9-3's held design-2 tree, both roles | — (S-7, not built) | MT-54, C569 (b) |
| per channel: `c`, own completed, other signed and its txid | the program journal, passed in `ch_bind` | CN-13; the reason VLS keeps state |
| the channel index allocator (#241's P-1) | node journal | a `c` never reused, even after a rollback (D-lobbykeys-4 (b)) |
| C10 and C7: each funding outpoint and the tree digest signed on it; exposure | the node's journal and the signing engine | `signer.md` 2.3 `round_open` check 6, from the signer's own record |
| held funding plans | `wport.c` memory and the funding engine's journal | 5.6 |
| tower session numbers used | #196 journal | a `t` never reused |

**What it never keeps:**

- a secret nonce (designer 1242/1 line 406; `RULE:RESTART_ANSWERS_ABORT`);
- the seed, the master key, or any derived secret key;
- any record of a round's progress beyond C10's "outpoint signed under digest".

### 6.2 Format

- **The key.** `KS = TH("gazpacho/signer-state", the BIP 32 secret key at m/254315617'/net'/10'/0')`, derived after each unlock. Branch `10'` is unused on `main` and on every open branch (checked 2026-12-12). The tag is registered in `PROTOCOL.md` 8.2 in the S1-8 piece, before use (`tools/check-tags.py`).
- **Records.** Each record is `length` u32, `seq` u64, then `seal(KS, nonce, plaintext, ad = file_id ‖ seq)`, using the journal's entry sealing (`storage-encryption.md` 5.1, 5.2, 5.4). `seq` increases by one; a gap or a repeat stops the signer (`GZ_SG_E_INTERNAL` on every request), and the program shows "the signer's file is damaged".
- **The order of a guard record and the signature.** A guard record is written and `fdatasync`ed **before** the signature it guards leaves the signer. This is the signer's own copy of the journal's "save before send" rule (`journal.md` 4).
- **Compaction.** At 1 MiB the signer writes the live set as a new generation. The program provides the new file on descriptor 5 at the next start (`hello` reports `compact_due`), and the swap is a rename the program does. A crash before the rename keeps the old file.
- **Locked.** While locked the signer cannot read its state (KS needs the seed), so it does nothing but answer CONTROL.

### 6.3 Rollback across a restart

The program runs as the same user and can put an older `signer.gzs` in place before a restart. The signer then forgets a completed commitment number, a pin, or a C10 record. **Options** (D-s1design-7):

- (a) **Same user, accept and detect.** The signer also records a hash chain head, and the program's journal records the head the signer last reported (`status`), so each side checks the other at start. A rollback of one file is caught, as the journal's own high-water mark catches a rolled-back journal (`storage-encryption.md` 6.2). A rollback of both together (the whole data folder from a backup) is the restore case that `safety-rule.md` R2 already handles with a new epoch.
- (b) **A separate OS user for the signer** (`systemd` `DynamicUser=` on a server host; not possible for a desktop install without root). Its file is then not writable by the program.
- (c) **A counter in the OS key store** (the KB store record of `storage-encryption.md` 8.7.3, 1.0.0). It does not exist yet.

**Recommendation: (a) for 1.0, with (b) documented as a hardening for server hosts.** Revisit when the KB store record lands, which allows (c).

### 6.4 The signer's settings

`max_feerate`, `sweep_ceiling` and `sweep_index_cap` are "set by the program from its own policy, never by a request" (`signer.h`). In the process they come in the `config` request, which is accepted only right after a fresh unlock (5.2), and they are sealed in 6.1. A compromised running program therefore cannot raise a ceiling. It must wait for the person's next unlock.

## 7. Unlock, lock, restart

### 7.1 The unlock

1. The local API takes the passphrase, as today (`local-api.md`'s unlock). The program reads `keys.gzk` and `guard.gzg` from the data folder and sends `unlock` (0x0003) on CONTROL, then wipes its copy of the passphrase.
2. The signer runs Argon2id at the key file's parameters **in its own process**. Under seccomp it cannot `execve` the KDF helper. The helper's measures (no dumps, no ptrace) are the signer's own. It derives MSK, opens `keys.gzk`, and keeps the seed in `sodium_malloc` memory. MSK is wiped once the subkeys are derived.
3. It opens `guard.gzg` (sealed under a key from the seed), reads the epoch and the freeze **itself**, and from then on refuses any other epoch, as the library does today with `cfg->epoch` (which today the program supplies).
4. It replies with the storage subkeys the program needs to run: KJ, KL, KG, KH, the KB subkeys (`storage-encryption.md` 4.4 and 8.1), the guard file's key, and the journal's recovery wrap. These are **symmetric file keys derived one way from MSK or the seed**. None of them signs, and none of them opens `keys.gzk` (8). MSK and the seed are never sent.
5. It opens `signer.gzs`, replays it, and checks the chain head against the program's (6.3).

**Storage operations that need the seed or MSK** move into the signer, in range 0x09xx on CONTROL:

- `setup` (0x0901): entropy, words, seed, MSK and the sealed `keys.gzk` bytes, returned to the program to write;
- `restore_words` (0x0902);
- `change_passphrase` (0x0903): returns the new `keys.gzk` bytes;
- `export` (0x0904): profile 1, sealed;
- `show_words` (0x0905): the one request that returns the words, behind the local API's fresh sign-in and confirmation.

Their checks are `storage-encryption.md`'s, unchanged. The words transit the program at set-up and at `show_words` only (8).

### 7.2 The program's states

| Program state | Signer process | The program holds |
|---|---|---|
| No wallet | running, locked; `setup` and `restore_words` allowed | nothing |
| Locked | running, locked | the KB subkeys only (the watcher, `exit.md` W1) |
| Unlocked | running, unlocked | the storage subkeys of 7.1 step 4; public keys |
| Signer gone (7.4) | none, or a new one, locked | as Locked |

### 7.3 The lock and the idle lock's key wipe

Both locks fire only through `local-api.md` 4.10 IL-5: freeze, check, then drop or wait (#233, merged; the timer is on #235). In the process, IL-5's "drop" step is:

1. The program finishes 8.7.4 rule 3 (the bundle, B10, the penalty file and the store record are current) and saves the activity entry, as IL-5 orders.
2. It sends `lock` (0x0004) with reason 2 (idle) or 1 (manual) on CONTROL.
3. The signer closes every gate, closes every round (wiping every secret nonce), drops every channel's nonces (CN-9) and unbinds, wipes the seed and every derived key, and `fdatasync`s its state. It replies with the counts it wiped, then **exits**. Explicit wiping removes the secrets from memory. Exiting returns every page to the kernel, so a missed buffer does not outlive the lock (D-s1design-14).
4. The program wipes every storage subkey except the KB subkeys, starts the watcher, and starts a fresh, locked signer process for the next unlock.

**IL-5's "nothing may release a secret between the last check and the drop"** holds, because the program's freeze stops every caller before step 2, and the signer serves CONTROL first. A WORK request that arrives after `lock` gets `GZ_SG_E_NO_SEED`, or no answer at all if the process has exited, which is "signer gone" (7.4).

**Test (10.1 SP-4):** after `lock`, `status` on the new signer says `seed_held = 0`. A memory scan of the program finds none of the test seed's secrets (section 10.1 SP-1), and the old signer's pid no longer exists.

### 7.4 When the signer goes away

EOF on either socket, a missed deadline (4.3), a malformed reply, or `SIGCHLD` for the signer's pid means **"signer gone"**. Then:

- every client call returns `GZ_SG_E_SIGNER_GONE` (101, new; `GZ_SG_E_NOT_YET` is 100 and no branch uses 101, checked 2026-12-12), with outputs zeroed. An engine treats it as it treats any refusal today (`signer.md` 2.1: "A refusal is an outcome, never a node error");
- the program enters the Locked state (7.2): the node stops, the watcher starts, and the person is told "Gazpacho's signer stopped; unlock again", with reason `signer_gone` in the activity log;
- a round in progress ends as a restart ends it (`RULE:RESTART_ANSWERS_ABORT`). The secret nonces died with the process, which is the designer's line 406 point made safe;
- a payment with a deadline (`local-api.md` 4.10 H3) is the restart case of IL-7: the person must unlock before the deadline, and the B10 deadline list already says so;
- the program starts a fresh, locked signer. It never retries the failed request (4.3).

A signer that keeps dying (three times in ten minutes) is not restarted again until the person asks. That stops a loop where a hostile input kills it on every unlock.

## 8. What may remain in the program process

The process-separation test (10.1) scans the program for every **forbidden** item and allows only these, each with its reason:

| Item | Why it may stay | Rule |
|---|---|---|
| BOLT 8 ephemeral keys, transport cipher keys | session secrets, one connection each | `signer.md` 2.1 |
| The payer's onion session key and its blinded keys | one payment, drawn fresh from the random port, never journalled; it signs nothing and identifies nobody | named exception (D-s1design-10), closing the "fate at S4" note of the SL2 onion block in `tools/signer-boundary-allowed.txt` |
| The host's random per-commitment secrets (CH-OP-3) | the host journals them and reveals each one at revocation; alone they sign nothing (BOLT 3 needs the member's revocation basepoint secret) | `signer_channel.h` |
| The member's per-commitment secret n after `member_secret` | it is sent to the host at once; it revokes, it does not sign | CN-13, B4a2 |
| Payment preimages and payment secrets | payment data, not keys | `payment.md` |
| Storage subkeys KJ, KL, KG, KH, KB subkeys, the guard key, the recovery wrap | symmetric file keys derived one way; none opens `keys.gzk` or signs | 7.1 |
| `backup_root` (if D-s1design-8 (a)) | a symmetric read capability; "never a signing key" (`keys.md` 13 on #196) | D-s1design-8 |
| The passphrase, during `unlock` only; the words, during `setup` and `show_words` only | transit; wiped after the request | 1.3 |
| Test builds: `program/sweep.c`, `program/chan_signer.c`, `program/keys_standin.c` | never shipped (`program_release_build`) | test only |

**Never in the program:** the seed; MSK; any BIP 32 master or intermediate node; the host long-term key; any contribution, factory, process, channel basepoint, revocation basepoint, node, wallet BIP 86 or tower session key; any secret nonce.

## 9. Row 170: the libsecp256k1 illegal callback (decided here)

**The question** (register row 170, from the trust audit of 2026-12-07, item 17 and Q-4):

- Today the program installs a callback that logs `secp-illegal-argument` and returns, so the failing call returns 0 (`program/main.c:241-245`, `:830`). That is what `core/signing/include/gazpacho/signing.h:55-58` requires.
- The tools keep the default, which aborts.
- In the pinned secp256k1-zkp (`6152622`), every MuSig2 load function checks a 4-byte magic with `ARG_CHECK`, so an all-zero or reused structure reaches the callback (the trust audit's Q-4, answered from source).
- `signer/` takes the program's context through `gz_sg_config_t.secp`. #196's `signer/tower.c` makes its own context with the default (aborting) callback.

**Designer and SuperScalar.** The designer says nothing on this. The SuperScalar import takes the caller's context and installs no callback (`core/superscalar/src`: no `set_illegal_callback`), so it inherits whatever the caller chose.

**Options:**

- **(a) Abort everywhere**, the library default. It fails closed. In the process, one bad value kills the signer, which locks the wallet (7.4). A host that can reach a validation gap with crafted input can then lock a member on every unlock, making it offline at will. A member's signer that dies cannot complete commitments or sign penalties while it is down.
- **(b) Log and return 0 everywhere** (row 170's proposal, today's program). The caller must treat 0 as a refusal. It does today, because every library operation zeroes its outputs and refuses on any 0 (`signer.h:31-33`). The weakness is that a callback that fired can go unnoticed when a later call succeeds.
- **(c) Split by process, with a sticky flag in the signer.** **Recommended.**
  - In the signer process, one context, made by the signer, randomised at start, with a callback that increments a counter in the signer's state and sets a per-request flag.
  - Every operation checks the flag after its last library call. If it is set, the operation refuses with `GZ_SG_E_INTERNAL` **even if every call returned 1**, zeroes every output, and wipes the secret nonce or nonces the request touched (a round item's nonce, a channel's verification nonce), so a half-used nonce never survives.
  - The signer stays up. `status` reports `illegal_callbacks`.
  - In the program process, (b) as now. The program holds no secret keys after S1, so its libsecp256k1 calls are verify and parse calls, for which 0 is "invalid".
  - The tools keep (a).
  - The tower service makes its context as the signer does.

**Choice: (c).** It keeps (a)'s fail-closed outcome for the one request: nothing is signed and its nonce is gone. It avoids (a)'s denial of service, where one value locks the wallet. And it is stricter than (b), because the refusal does not depend on the failing call's return value being checked. Row 170 moves from PROPOSED to decided by this note once it is reviewed (D-s1design-15).

**Tests** (S1-0 piece, before any process code):

- **R170-1**, on the program's context:
  - an all-zero `secp256k1_musig_session`, key-aggregation cache and secret nonce passed to `secp256k1_musig_partial_sign`;
  - assert return 0, exactly one callback call, no abort, and the output signature zeroed.

  This is the trust audit's open test.
- **R170-2**, in the signer:
  - a test hook (test builds only, 0x7F01) makes the next library call inside `gz_sg_partial` fail its `ARG_CHECK`;
  - assert `GZ_SG_E_INTERNAL`, `psig` zeroed, the item's secret nonce wiped (a second `gz_sg_partial` gives `GZ_SG_E_NONCE`), `illegal_callbacks` = 1, and the signer still answers `status`.
- **R170-3**: the existing counts that the callback never fires in the signing tests and fuzzers (`tests/signing/test_signing.c`, `tests/signing/fuzz_signing.c`) also run against the client.
- **Mutant** `sg-illegal-flag-ignored`: the flag check removed. R170-2 must fail.

**Revisit** at each secp256k1-zkp pin change, as row 170 says.

## 10. Tests

### 10.1 New tests

The tests assert outcomes, not only that a defence fired.

- **SP-1, the process-separation test (the plan's "the program's memory holds no key after any round").** A regtest end to end run with the test words, on one host and two members:
  - lobby, ready, the signing round, funding, a channel open, payments both ways, a revocation, a forced penalty, the host's INTERIM sweep, then the idle lock.
  - At each of six points (after the round, after commitment 0, after a payment, after a penalty, after the sweep, after the lock) the harness reads the whole memory of each **program** process and searches it for every forbidden item of section 8, computed independently from the test words by `tools/keys-vectors.py`: the seed, the master key, and every secret key the run derived (host, contribution, factory, channel basepoints, revocation basepoints, node, wallet, tower session). It searches raw, byte-reversed and hex.
  - The program runs in a test build with `PR_SET_DUMPABLE` left at 1 (the only difference). The scanner runs as the same user.
  - **Positive control:** the same scan of the signer process (test build, dumpable) finds the factory key during the round. Without it, a scanner that finds nothing proves nothing.
  - **Outcomes asserted alongside:** the funding txid, every member's channel balance to the satoshi after the payments, the penalty paying the member's `payout_script` the swept amount less its fee, and the sweep paying the host's receive index.
- **SP-2, masks.** A WORK request on CONTROL, and a CONTROL request on WORK: `GZ_SG_E_KIND`, the body not decoded (a body that would crash the decoder is used), and `refused_by_mask` incremented.
- **SP-3, signer gone.**
  - The signer killed with `SIGKILL` at five points: mid-round after nonces, mid-channel update after `sign_other`, mid-funding after `fund_plan`, mid-unlock, and mid-lock.
  - Each time: the program is Locked within 1 s, every call answers `GZ_SG_E_SIGNER_GONE`, the round ends with `round_abort` (reason restart), no commitment number is signed twice after the next unlock (the signer's state, 6.1), and after the unlock the channel balances are the same to the satoshi.
- **SP-4, lock.** As 7.3's test.
- **SP-5, rollback.** `signer.gzs` replaced by an older copy between two runs: the start refuses with "the signer's file is older than the journal" (6.3 (a)), and no signature is made.
- **SP-6, no second commitment after a journal rollback.** The program's journal is rolled back by one update (test fault) while `signer.gzs` is current. The program asks for `sign_other` of an `n` the signer has already signed with another txid. The signer refuses with `GZ_SG_E_NUMBER`, and no signature leaves.
- **SP-7, seccomp.** As 3.3's test (`SIGSYS`).
- **SP-8, tower (with B0-6).**
  - The session key never appears in the program's memory or journal (an SP-1 style scan).
  - A tower kind (6 to 8) under a session number is refused with `GZ_SG_E_KIND`.
  - Two signatures of one preimage differ and both verify (K20).
  - After a restore with a new epoch, `t` = 0 gives a different public key.
  - WT-T11 still passes.
- **R170-1 to R170-3**, section 9.

### 10.2 Existing tests, both ways

Every test that drives `signer.h` (`signer/tests/test_signer*.c`, `tests/channel`, `tests/signing`, `tests/program/test_exitport.c`, `test_wport.c`) is built twice in CI, against `gazpacho_signer` and against `gazpacho_signer_client` with a signer process. The regtest suites (`tests/regtest/*`, `signer/tests/sweep_regtest.py`) run in process mode in the merge queue. Their asserted amounts and txids must be identical in both modes.

### 10.3 Fuzzing and the boundary check

- **`fuzz_sgp_server`**: the frame and body decoder of every request type, seeded from the round-trip corpus (`fuzz/corpus/sgp/`). **`fuzz_sgp_client`**: the reply decoder. Both run nightly in `deep-checks.yml`, not per PR.
- **`tools/check-signer-boundary.sh --fail`** at S1-9: the allow list holds only the test targets, by name, and section 8's onion exception, written in the script with its reason.
- **A link check**: in the release build, `nm -u gazpacho` lists none of `tools/signer-only-symbols.txt` except through the signer's own entry point. The S1-9 piece splits the binary into a `--gz-signer` translation unit set (`program/signer_main.c` plus the `gazpacho_signer` library) and the rest. A symbol check on the object files of the rest is the boundary.

### 10.4 Mutants (the changed lines' kind, listed in `signer/tests/mutants.txt`)

`sgp-mask-skip` (SP-2), `sgp-len-trust` (`fuzz_sgp_server`, and a unit test with a short body), `sg-state-before-sign` (the guard record written after the signature; SP-6 with a kill between), `sg-incarnation-from-caller` (SP-6), `sg-lock-no-exit` (SP-4), `sg-illegal-flag-ignored` (R170-2), `tw-session-tower-kind` and `tw-fixed-aux` (SP-8), `client-retry` (a client that retries after a deadline; SP-3).

## 11. The pieces and the estimate (for review)

Plan draft 5 gives 22-33 days for S1, of which 2-3 are this file, "re-estimated at the review". **The re-estimate here is 27-38 days**, because the library is not finished (section 2, finding 1). `signer.md` S4 and S5 are part of the work, and the plan's figure does not appear to include them. Days are build-server working days of one builder, gates included, reviews not.

| Piece | What | Days | Depends on |
|---|---|---|---|
| S1-0 | Row 170: R170-1 on `main`; the signer's own context and flag; R170-2, R170-3 | 0.5-1 | — |
| (B0-6) | The tower message of 5.9 on #196 | (3-5, B0-6's own) | this note's 5.9, reviewed |
| S1-1 | Library, part 1 (`signer.md` S4): the derivation layer (`program/keys.c` into `signer/`), gates and seat keys, envelopes, terms, binding, ECDH with the PROCESS key kind; `port_sign`, `port_secret`, `gzp_net_sign` and `noise.c`'s static key gone; the slot prefix renamed (D-s1design-12) | 4-6 | — |
| S1-2 | Library, part 2 (S4): `round_open`, `nonce`, `partial`, `round_close`; K20's save and resend of the host's `round_tier_result` and `round_abort`; `core/signing`'s key hook and `signslot.c`'s key pairs gone; `signing-allowed-calls.txt` shrinks | 5-7 | S1-1 |
| S1-3 | Library, part 3 (S5): the funding wallet over `gz_sg_fund_*`; `program/wport.c` becomes a thin port | 2-3 | S1-1 |
| S1-4 | The codec: `sgp_table.h`, frames, every request and reply, `sgp_def.c` and the other canonical encodings, round-trip tests, the two fuzz targets | 4-5 | — (the header exists) |
| S1-5 | The process: spawn, descriptors, hardening, seccomp, server loop, client library, deadlines, "signer gone", measurement of 4.3 | 3-4 | S1-4 |
| S1-6 | Unlock, lock and storage in the signer: 0x0003 to 0x0006, 0x0901 to 0x0905; the program's unlock path and IL-5's drop over CONTROL (with #235) | 3-4 | S1-5 |
| S1-7 | The signer's state: `signer.gzs`, KS, records, the save-before-sign order, compaction, rollback detection; held trees, pins, channel numbers, incarnation, `c`, C10, plans and `t` moved in | 3-5 | S1-5, S1-2 |
| S1-8 | SP-1 to SP-8, both-ways CI, `--fail`, the link check, mutants; release build switched to the client | 2-3 | all |
| **Total** | | **27-38** | |

- **Calendar.** S1-1 to S1-3 (the library, 11-16 days) and S1-4 to S1-5 (the process skeleton, 7-9 days) are independent: the client implements a header that already exists. With two builders from 2027-01-11, the critical path is S1-1 → S1-2 → S1-7 → S1-8, which is 14-21 days. That puts "S1 lands" around 2027-02-15 to 2027-03-15, inside the 2027-04-10 checkpoint, with about four weeks of margin. With one builder it is 27-38 days in sequence, about 2027-02-22 to 2027-03-10 at full throughput. That is still inside the checkpoint, but with no margin for review rounds.
- **What would move it.** A larger S1-2 if #241 or #215 change the round items. Seccomp surprises from OpenSSL or libsodium, if the signer links them (the S1-5 measurement). And `config` and storage edge cases in S1-6.
- **Delivery.** Plan rule: one PR with one commit per piece. At 27-38 days that PR would be too large to review. **Recommendation:** three PRs, with the coordinator's agreement: (S1-0, S1-1, S1-2, S1-3), (S1-4, S1-5, S1-6), (S1-7, S1-8). Each is SAFE with two reviews (D-s1design-16).

## 12. Decisions

Each line is in the register's form. IDs are D-s1design-n.

- `[DEVIATION] D-s1design-1 A signer process, unlike SuperScalar's in-process key pairs — designer: silent on process separation (1242/1); SuperScalar: participants' secp256k1_keypair in the factory struct (factory.h:356) — options: keep keys in-process (as upstream); a separate process — choice: a separate process, as the owner decided (PLAN.md "Idle lock" row: "a separate signer process, before 1.0.0") and plan draft 5 Track S S1 require; it changes nothing on the wire — revisit never.`
- `[OPTIONS] D-s1design-2 The tower session key: derived, not imported — #196: a random session key kept in the journal and imported (gz_sg_tw_key_import); signer.md D1: no other code holds a key — options: (a) import as on #196; (b) derived at m/254315617'/net'/9'/epoch'/t', the program journals t and the public key; (c) random, kept in the signer's own state — choice: (b), because the journal holds no secret, the library and process interfaces are the same, it needs no signer state before S1-7, and the epoch keeps watchtower.md's "a restore cannot extend old blobs" — revisit if a tower must accept a session across a restore.`
- `[DEVIATION] D-s1design-3 Two sockets, not one per client part — signer.md 10: a socketpair per client part, each with a capability mask — options: one per engine; one; two (CONTROL, WORK) — choice: two, with the mask table kept in code, because inside one program process every socket is reachable and per-engine masks stop only confused-deputy bugs, which the table still stops — revisit when any part (the transport) moves to its own process.`
- `[DEVIATION] D-s1design-4 No mlockall in the signer — signer.md 10: mlockall(MCL_CURRENT | MCL_FUTURE) — options: mlockall and a raised RLIMIT_MEMLOCK; sodium_malloc for secrets only — choice: sodium_malloc only, because the unlock's 256 MiB Argon2id cannot be locked under the default 8 MiB limit, and the secrets are what must not reach swap — revisit if the KDF moves out of the signer.`
- `[DEVIATION] D-s1design-5 A fixed-layout codec, not the TLV record writer — signer.md 10: "typed TLV messages written with the project's own record writer" — options: TLV; fixed layout from one table — choice: fixed layout, one valid encoding per request and nothing unknown to skip — revisit never.`
- `[UNCLEAR] D-s1design-6 The passphrase passes through the program at unlock — signer.md 10: "To be confirmed when the program's unlock path is final" — options: (a) through the program, wiped after; (b) the signer reads it on its own channel (pinentry, a tty) — choice: (a), because the interface is a browser and (b) has no channel there; S1 protects against leaks and bugs, not against a compromise present at an unlock, and 1.3 says so — revisit with a native desktop shell.`
- `[OPTIONS] D-s1design-7 Rollback of the signer's own file across a restart — VLS: the signer keeps state the node cannot roll back — options: (a) same user, a hash chain head cross-checked with the program's journal; (b) a separate OS user on server hosts; (c) a counter in the OS key store — choice: (a), with (b) documented for servers — revisit when the KB store record (storage 8.7.3) lands.`
- `[OPTIONS] D-s1design-8 backup_root leaves the signer — #196 keys.md 13: never a signing key, derived when needed — options: (a) the signer returns backup_root (0x0803) and the program derives locators and blob keys; (b) the signer derives each locator and key itself (one request per blob) — choice: (a), a symmetric read capability that signs nothing and cannot move coins (invariant T); (b) costs many requests for no money protected — revisit if reading backups becomes a privacy concern the owner ranks above this.`
- `[OPTIONS] D-s1design-9 The tower service's own key stays in its process — WT-8: the member's key must sign through signer/ — options: the tower service runs a signer process too; it keeps its key in sodium_malloc memory in its own process — choice: the latter; the service holds no seed and no coins, and its key's theft is caught by the member's random check challenge (watchtower.md 6) unless the thief also stores the blobs, which makes it a tower — revisit if the tower service gains a wallet.`
- `[OPTIONS] D-s1design-10 The payer's onion session key stays in the program — tools/signer-boundary-allowed.txt, SL2 onion block: "S4's design writes a named exception … or moves it into signer/" — options: move the three key steps into the signer; a named exception — choice: the exception; a one-time key from the random port, never journalled, that identifies nobody and signs nothing — revisit if onions become reusable (route blinding with a long-term key).`
- `[UNCLEAR] D-s1design-11 The member's process key has no key kind for ECDH — signer.md 2.3: ECDH with HOST or CONTRIBUTION; keys.md 1: the member's transport key is the process key at 3'/k' — options: map it to CONTRIBUTION; add GZ_SG_KEY_PROCESS (5) — choice: add it, ECDH only, in S1-1 — revisit never.`
- `[UNCLEAR] D-s1design-12 gz_sg_ is both the signer and core/node's signing slot — options: keep both; rename the slot to gz_ss_ — choice: rename in S1-1, with the removal of gz_sg_keys — revisit never.`
- `[OPTIONS] D-s1design-13 D38's reported mark under S1 — signer.md 2.3: the fallback goes "when the signer stage reads storage" — options: the signer keeps the receive mark in its own state; keep D38 — choice: keep D38 for the INTERIM sweep [MILESTONE-ONLY], which goes with INTERIM trees; the design-2 recovery's operations (0x0Bxx) take their destination from the signer's own state — revisit at the design-2 recovery's design.`
- `[OPTIONS] D-s1design-14 The signer exits at every lock — options: wipe and stay up; wipe and exit — choice: wipe and exit, so that a missed buffer does not outlive the lock; the cost is one process start per unlock — revisit never.`
- `[OPTIONS] D-s1design-15 Row 170, the illegal callback — designer: silent; SuperScalar: the caller's context — options: (a) abort everywhere; (b) log and return 0 everywhere; (c) in the signer, a counted callback with a per-request flag that refuses and wipes the request's nonces; in the program, (b); in the tools, (a) — choice: (c), fail closed for the request without a denial of service that locks the wallet — revisit at each secp256k1-zkp pin change.`
- `[OPTIONS] D-s1design-16 Delivery as three PRs, not one — plan: one PR with one commit per piece — options: one PR of nine pieces; three PRs — choice: three, on the coordinator's agreement, because a 27-38-day PR cannot get a 30-45-minute quick read — revisit if the coordinator prefers one.`
- `[OPTIONS] D-s1design-17 The estimate includes signer.md S4 and S5 — plan draft 5: 22-33 days — options: count S4/S5 inside S1 (27-38); count them separately (S1 itself 16-22) — choice: inside, because S1's outcome ("the program never holds signing keys") cannot be reached without them — revisit at the two reviews.`

## 13. Changes

- Draft 1 (2026-12-12): first draft, for plan draft 5 Track S S1. The tower message (5.9) is fixed for B0-6.
