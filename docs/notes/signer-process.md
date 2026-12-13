# The separate signer process (Track S, S1)

Design note, draft 2, 2026-12-13: fix round 1 after reviews revsp1a and revsp1b (both NACK on draft 1; section 13). **Not yet accepted: plan draft 5 asks for two reviews by 2027-01-10.** It is Track S part S1 of plan draft 5 (G34, RG7), which the owner adopted on 2026-12-12. The note changes no code. Paths and names refer to `main` at `ac7f794b` (Merge #237), and to the open drafts #184 (`tower-code`, `1a6b869a`), #196 (`tower-code-2`, `83f4563f`), #235 (`idle-lock`, `fab4a151`), #241 (`lobby-keys`, `f1f89d27`), #243 (`sl2b9-spec`, `b165cd01`) and #246 (`slice2b-spec`, `4a8db094`).

**What plan draft 5 asks of this file:**

- **Track S, S1:**
  - the IPC message set (sections 4 and 5);
  - every existing signing operation listed: funding adopt, MuSig2 rounds, channel signing and penalties, the tower (#184, #196 `signer_tower`), sweeps, and the idle lock's key wipe (section 2);
  - an estimate for the reviews to check (section 11);
  - row 170, the libsecp256k1 illegal callback, decided with its options (section 9).
- **Row 229:** state option (a) and its limits (section 6.5).
- **Slice 4a:** BIP 327 `DeterministicSign` and the pre-shared nonces "written to the S1 message set" (section 5.4).

**The tower-signing message is fixed first, by 2026-12-20**, so that B0-6 is not left waiting (section 5.9). Section 5.9 stands on its own: nothing else in this note has to be accepted before it, and this fix round changes it only by stating one limit (L-6). Code starts in January. The "S1 lands" checkpoint is 2027-04-10 at the latest. Slices 4b and 6a wait for it.

This note builds on `docs/notes/signer.md` (the boundary: decisions D1 to D9, the typed operations of 2.3, the key table of 3.1, the CI checks of 7, the migration steps S0 to S6 of 9). Its section 10 sketched a 1.0.0 process, including "Checks that move in". This note replaces that sketch with a design that **keeps every one of those checks** (section 5.10). Where the two differ, this note says so and records the difference as a decision (section 12).

**Lane.** SAFE: keys, signer/, signing. It is a docs-only change: its gates are the spec checks (no addresses, tags, spec vectors, the handbook).

## 0. The rule, in one paragraph

After S1, the `gazpacho` program process never holds or sees:

- the seed, the passphrase or the storage master key;
- any key that signs or does static-key ECDH;
- any storage key from which those can be reached (section 8).

All of these live in a second process, `gazpacho --gz-signer`, which the program starts from its own executable. The signer process is the `signer/` library of `signer.md` behind a socket, with one request per library operation. **It also runs the checks `signer.md` 10 moved to the process step** (section 5.10). These checks mean a compromised program cannot obtain a signature that moves money to a destination the signer did not derive itself, or that pays out a tree or channel state the member did not agree to:

- the member's rebuild of the tree (C1);
- decoding of the records that commit a party;
- funding bound to a round the signer took part in;
- every penalty, sweep and claim paying only scripts the signer derives and pins itself.

The program links a client library, `gazpacho_signer_client`. It implements `signer/include/gazpacho/signer*.h` over the socket, so the engines and ports keep their shape. A refusal stays a refusal. A signer that has gone away is a new refusal, `GZ_SG_E_SIGNER_GONE`, and the program then behaves as a locked wallet, so it fails closed.

## 1. What it protects, and what it does not

### 1.1 The designer and SuperScalar

- **The designer, first-hand** (delvingbitcoin.org topic 1242 post 1, raw text read 2026-12-12 and again 2026-12-13; line numbers are of the raw text):
  - Line 12: "We must ensure that the LSP cannot steal funds … unless every end-user can be their own single honest member (i.e. 'your keys, your coins')". Each member's keys, and the checks made before they sign, are the member's last line of defence. That is why the C1 rebuild must sit where the keys sit (5.10).
  - Line 406: a client that reuses `R` through "client bugs or attempts to recover from old backups (e.g. automated cloud backups of mobile phone data)" leaks "a private key that can be reversed to the root private key". Lines 410-412, on private key handover: the client "must use hardened hierarchical derivation, and must select new keys at each timeout tree". (Line 409 is the cooperative-signing case, where "the client can use standard simple hierarchical derivation".)
  - What we take from this:
    - secret nonces are never written anywhere, the signer's own state included (6.1);
    - every derivation stays hardened inside the signer (`keys.md` 1);
    - the signer, not the program, allocates every lobby key index, so a rolled-back journal cannot make it reuse a key (5.3, 6.1);
    - a crash loses the nonces rather than risking their reuse.
  - Lines 404-407 also describe cooperative signing at rotation with retained `R` scalars, or "some form of hashing of the private key and the transaction data", so the client need not retain `R`. BIP 327 allows exactly one deterministic signer, the last, through `DeterministicSign`. Plan draft 5 adopts it for the host as last signer at rotation (LADDERING-DESIGN 8.3) and for the member's stateless release (`docs/full-scope/01-early-leave.md` (b′), EL-C3). Section 5.4 reserves that request with the last-signer check. Every other MuSig2 nonce stays random and lives only in the signer's memory (`signing-round.md` 8). **This is not a departure:** it is the designer's own option, within BIP 327's bound.
  - Lines 410-415, and 1143/16: private key handover, with pay-for-scalar. It would release a factory secret, which section 8 otherwise forbids. Section 5.4 reserves it as a typed operation, out of S1's scope. The first milestone's "no key handover yet" stands [MILESTONE-ONLY].
  - Lines 17-18: members are woken by phone notifications, and "the mechanism should be resilient against a few users being offline". A signer that dies makes its member offline (locked), which the mechanism already tolerates (7.4).
  - **Process separation is not discussed by the designer** (1242/1, 1143/1, /16, /26). This note adds nothing to the protocol and departs from nothing he says.
- **SuperScalar, the reference implementation** (the import at upstream `50f7fa13`, `core/superscalar/IMPORT.md`): the factory keeps every participant's `secp256k1_keypair` in its own struct, in the same process (`core/superscalar/include/superscalar/factory.h:356`, `channel.h:72`). Gazpacho already departs from this, in the stricter direction, with `signer/` (`signer.md` D1). S1 goes one step further. Wire behaviour is the same, so this departure needs nothing from the SuperScalar team (D-s1design-1).
- **Prior art.**
  - Core Lightning's `hsmd`: one process, with a capability mask per client.
  - VLS: the signer keeps its own state and its own policy (destination allowlists, no unbalanced transfers) and does not trust the node's.

### 1.2 What it protects

**The attacker:** a bug or a compromise in the program process. That covers:

- a parser for the wire, HTTP, JSON, Electrum or onion data;
- the local API;
- a memory disclosure: an over-read, a core file, swap;
- a confused deputy, where one engine asks for a signature another engine should have asked for;
- an attacker running code in the program, up to and including across restarts and unlocks, within the limits of 1.3.

After S1:

- **No key or passphrase is ever in the program.** Reading all of the program's memory, at any time, gives no seed, no passphrase, no master key, no key that reaches them, no signing key and no secret nonce (section 8). The passphrase goes from the browser to the signer's own unlock page, never through the program (7.1). Killing the signer to provoke an unlock therefore gives the program nothing it did not have (1.3).
- **No money moves to a destination the signer did not derive.** Each money-moving request is checked against the signer's own state (5.10):
  - a funding pays only the funding output of a round the signer opened;
  - a spend-back, sweep, claim or penalty pays only scripts the signer derives and pins;
  - a member signs a tree only after rebuilding it itself (C1) from host-signed terms and a proposal it checked.

  A compromised program can ask, but it cannot have a raw digest signed. Within one signer life it also cannot get a second commitment for one number (CN-13), a second tree on one outpoint (C10), a sweep to another index, a reused lobby key index, or a channel state whose member balance falls other than by the HTLC rule.
- **Signing stops with the program's lock.** The idle lock and the manual lock end the signer process (section 7.3). A program left running with a hostile thread in it then has nothing to ask.

### 1.3 What it does not protect

These limits are stated, not hidden. Each is a decision in section 12.

- **Root, or a debugger with `CAP_SYS_PTRACE`.** Nothing in one user's account protects against that.
- **Phishing.** A compromised program can draw its own password field in the main interface instead of the signer's frame, and a person who types there gives it the passphrase. The signer's frame is a different origin, which the program can neither read nor fake as the same origin. The interface tells the person, once at set-up and in the help, that the passphrase is typed only into the frame marked "Gazpacho signer" (D-s1design-6). The command line has the same split: `gazpacho unlock` is a short-lived process that talks to the signer's unlock socket, never to the running program.
- **The program can kill the signer and cause an unlock prompt.** It runs as the same user. What that gives it:
  - no passphrase (7.1);
  - no raised ceiling: `config` may only lower one, and raising needs the signer's own page (6.4);
  - one rollback window per signer start (next item).

  The signer counts unexpected deaths, meaning any death not preceded by `lock` or `shutdown`, against the three-in-ten-minutes stop (7.4). Its unlock page says "the signer stopped unexpectedly" whenever the previous signer did not exit through `lock`. That page is the signer's, but the marker it reads is in a file the program can write, so the warning is a hint, not a guarantee.
- **Rollback of the signer's file across a restart.** The program can replace `signer.gzs`, and every other file of the data folder, with older copies. While a signer runs, its high-water marks are in its own memory and cannot be moved. Across a restart the cross-check of 6.3 catches accidents (a restored or copied file) but **not a deliberate rollback by a compromised program**, which can roll back its own journal to match. Without an anchor outside the user's files (a separate OS user, or the OS key store at 1.0.0), the guards of 1.2 (CN-13, C10, the key index allocator, pins) hold **within one signer life**. Every unlock starts a new one (6.3, D-s1design-7).
- **Payments the program starts.** A Lightning payment is the program's to start, and the signer cannot tell a payment the person wanted from one an attacker sends. The HTLC rule (5.10 P-5) stops a channel state that moves balance to the host without an HTLC. It does not stop an HTLC to an attacker's invoice. A spending cap that only the signer's page can raise is the revisit (D-s1design-18).
- **The ECDH requests are oracles** (0x0301, 0x0702), as in `hsmd`. While unlocked, a compromised program can act as this node's transport and onion endpoint for the sessions it runs. It cannot sign with them.
- **The words at set-up and at "show words".** They reach the browser through the signer's own page, not through the program (7.1). The person still writes them down outside any software.

## 2. Where signing happens today: every operation

This is the inventory the plan asks for. "Library" means the operation exists in `signer/` on `main`: **built**, or declared and answering `GZ_SG_E_NOT_YET` (`signer/signer.c:482-579`, with four more `void` stubs that do nothing). "Today" is the code that actually signs, or holds the key, in the shipped program. The `#` column is the request number of section 5.

| Area | Operation | Library on `main` | Today (shipped program) | Request | Notes |
|---|---|---|---|---|---|
| Identity | host public key | built (`gz_sg_host_pub`) | `program/keys.c` `gzp_keys_host` | 0x0101 | |
| Identity | BIP 86 account public key (xpub) for the program's addresses and payout scripts; the member's process public key | — | `program/wport.c:742` (`gzw_bip86_account_xpub` over `master_now`), `program/keys.c:216,246` | 0x010B, 0x010C | public derivations the program needs; new library functions `gz_sg_account_xpub`, `gz_sg_process_pub` |
| Lobby | slot add, drop | built | `core/node` slot records; `program/keys.c` note/drop slot | 0x0102, 0x0103 | the node chooses `key_index` today; in the process the signer allocates it (5.3, D-s1design-19) |
| Lobby | AT_JOIN gate open, close, close all; seat key | NOT_YET | `core/node/lobbyslot.c` `gate_secret` and the key port's `secret()` (`program/executor.c` `port_secret`), `program/keys.c`'s scoped table | 0x0104 to 0x0107 | the S3 block of `tools/signer-boundary-allowed.txt` |
| Lobby | envelope signature (record 240) | built (`gz_sg_sign_envelope`) but no program caller | `program/net.c` `gzp_net_sign` through `port_sign` (`program/executor.c:105`) and `gz_node_crypto_t.sign` (`node.h:280`), `gz_lobby_crypto_t.sign` (`lobby.h:135`) | 0x0108 | K20: fresh aux, already so in `gzp_net_sign` |
| Lobby | terms signature (outer, current) | NOT_YET | `core/lobby/host.c` `crypto.sign` | 0x0109 | |
| Lobby | seat binding (`gazpacho/bind`) | NOT_YET | `core/lobby/member.c` `crypto.sign` (K1: once per seat) | 0x010A | |
| Rounds | MuSig2 round: open, nonce (with its `gazpacho/nonce` attestation), partial, close | NOT_YET | `core/signing/signing.c` (`secp256k1_musig_nonce_gen`, `secp256k1_musig_partial_sign`, `secp256k1_keypair_sec`) with key pairs from `core/node/signslot.c` (`gz_sg_keys`, `secp256k1_keypair_create` from `host_secret` or `gate_secret`) | 0x0201 to 0x0204 | covers every item of a round: the funding tree, design-2 kickoffs and payouts (`core/tree/payout.c`), the close basis (`closeslot.c`), all signed as round items |
| Rounds | **specified, not built**: BIP 327 `DeterministicSign` (the host as last signer at rotation, LADDERING-DESIGN 8.3; the member's stateless release, 01 (b′)); pre-shared nonces bound to a check-in window (LADDERING-DESIGN 8.2); the design-2 tree hold for both roles (#243 TH-1); private key handover (designer 1242/1:410-415) | — | — | 0x0205 to 0x0208 | reserved with their checks, 5.4 |
| Rounds | the host's `round_tier_result` and `round_abort` | (in `sign_envelope`) | `core/signing/signing.c` `sign_digest`, deterministic | 0x0108 | K20: signed once, saved and resent (`signer.md` 2.3); moves with S4 |
| Transport | BOLT 8 static-key ECDH | NOT_YET | `ports/net/noise.c` `secp256k1_ecdh` with `gzp_net_cfg_t.static_key` (`ports/net/peers.c`, `program/net.c`) | 0x0301 | needs a fifth key kind, the member's process key (D-s1design-11) |
| Funding (host) | plan, sign, spend back, **adopt**, release | NOT_YET (shape fixed; `gz_sg_spend_back_fee_cap` built) | `program/wport.c` over `gzt_funding_build`, `gzt_funding_release`, `gzt_funding_spend_back`, `gzt_funding_adopt`, with a master key per call (`master_now`) | 0x0401 to 0x0403, 0x0405; adopt 0x0906 | adopt re-checks a plan from the journal after a restart (`signer.md` 2.3 `fund_adopt` checks 1-5). In the process the held plan is in the signer's own state (6.1), so adopt becomes a migration-only CONTROL request (5.10 P-3). Funding is bound to a round the signer opened (P-3) |
| Sweeps | the host's timeout sweep: hold, pin, sweep, preview | built (`signer/sweep.c`) | `program/exitport.c`, `program/api_recover.c` | 0x0501 to 0x0504 | **[MILESTONE-ONLY]** INTERIM trees only (MT-09, MT-29; the D38 fallback; the `sweep_hold` stand-in, `signer.md` 2.3). Replaced in the real 1.0 by the design-2 host recovery (`exit.md` 7.4, open point 40), a new typed operation in range 0x0Bxx |
| Sweeps | test-only host sweep and the signet recovery's one-coin spend | — | `program/sweep.c`, **test build only** (`GZP_TEST_BUILD`; the release object is empty, `program_release_build`) | none | stays test-only. Never shipped, never a request |
| Channel | basepoints, member point, host per-commitment secret, check secret | built (`signer/channel.c`) | `program/chan_signer.c`, **test build only**; the production port is SL2-B9's B9-4 (`program/chan_port.c`, `reviews/sl2b9plan.md`) | 0x0601 to 0x0604 | |
| Channel | bind, unbind, verification nonce, drop nonces, sign the other's commitment, complete our own, roll back, member secret, point | built (`signer/chan_sign.c`) | as above | 0x0605 to 0x0610 | CN-7 to CN-13, CH-1 |
| Channel | **penalties** (the member's, against a revoked host commitment) | built (`gz_sg_ch_penalties`) | as above | 0x060B | the host's penalties against members (`exit.md` H14) are not built: reserved, 0x0611 |
| Channel | the member's own claim: anchor-only child, HTLC-success and its child | built (`gz_sg_ch_sign_own`) | as above | 0x060C | the exit engine (`core/exit`) signs nothing itself today: tree and payout transactions are round items, claims are `sign_own`, the host's sweeps are `host_sweep` |
| Channel | **specified, not built** (`keys.md` 12.1, 12.2): the member's `to_local` and second-stage sweeps (delayed-payment basepoint); HTLC-timeout and direct claims (HTLC basepoint); the wallet-funded anchor child (anchor key and BIP 86 wallet inputs); C12's two post-restore exceptions, the earlier epoch's `5'` penalty and the sweep of a confirmed commitment; the host's mirror of each | — (`signer_channel.h:23-27`: "come with the penalties (SL2-B6) and the restore (SL2-B8)") | — | 0x0612 to 0x0618 | reserved, 5.8: each pays only the signer's own receive chain or the pinned `payout_script`; the two C12 exceptions only under the `C12` mask |
| Payment | node id, onion ECDH (peel), invoice | built (`signer/chan_pay.c`) | as above | 0x0701 to 0x0703 | |
| Payment | onion build (the payer's one-time session key) | — | `core/onion/onion.c`, `core/payment/pay_onion.c` | none | **stays in the program**, as a named exception (section 8; D-s1design-10) |
| Tower | member session key: public key, sign the five session kinds | on #184/#196 only (`signer/tower.c`, `gazpacho/signer_tower.h`: `gz_sg_tw_key_import`, `_pubkeys`, `_sign`) | not on `main`. #196's `core/tower/member.c` keeps the session key in the journal and imports it | 0x0801, 0x0802 | fixed first, section 5.9 (B0-6) |
| Tower | the tower's static key (the `gazpacho-tower` service) | on #184/#196 only | `program/tower/main.c` on #196, in the tower's own process | none | outside S1 (D-s1design-9) |
| Tower | `backup_root` (symmetric; signs nothing) | — | #196: derived at `m/254315617'/net'/8'/0'` (`keys.md` 13 on that branch) | 0x0803 | D-s1design-8 |
| Lock | the idle lock's and the manual lock's key wipe | `gz_signer_wipe`, `gz_sg_gate_close_all` (a stub), `gz_sg_ch_drop_nonces` | the drop of `storage-encryption.md` 8.1 (#54); the idle timer is on #235 (`local-api.md` 4.10 IL-5) | 0x0004 | section 7.3 |
| Unlock | the seed source and the derivation layer | `gz_sg_seed_source_t` (an input) | `program/store_unlock.c` (`gzw_phrase_to_seed`), `program/keys.c` (`gzw_bip32_master`, `gzw_bip32_child_priv`) | 0x0003 | section 7.1 |

**Three findings from this inventory:**

1. **The library is not finished.** Twelve operations still answer `GZ_SG_E_NOT_YET`, and four more are empty `void` stubs. The shipped program signs rounds, envelopes, terms, bindings, ECDH and fundings outside `signer/`; the S3, S4/S5 and S4 blocks of `tools/signer-boundary-allowed.txt` list each use. A process can only hold what the library holds, so `signer.md`'s steps S4 (rounds, envelopes, ECDH, derivation) and S5 (funding) are part of S1's cost (section 11).
2. **Name clash.** In `core/node`, `gz_sg_*` is the *signing slot* (`signslot.c`: `gz_sg_init`, `gz_sg_keys`, `gz_sg_ops`, …), not the signer. The process work renames the slot's prefix to `gz_ss_*` in the commit that removes `gz_sg_keys`. Otherwise the boundary check's report and the client stub's symbols are ambiguous (D-s1design-12).
3. **The library's checks are Slice 1's, not 1.0's.** `round_open` checks structure but not that the member's leaf pays the member. `fund_plan` accepts any `OP_1` funding script. `ch_bind` takes `payout_script` from the caller. `slot_add` accepts any unused `key_index`. Moving the library unchanged into a process would leave a compromised program able to move money, as both reviews of draft 1 showed (revsp1a H-1, revsp1b H1, H2). Section 5.10 adds the checks `signer.md` 10 promised, and section 11 costs them.

## 3. Shape

### 3.1 Processes

```
 browser ── program origin (local API) ──┐       ┌── signer origin (unlock frame, words)
                                         │       │
 gazpacho (program)                      │       │    gazpacho --gz-signer
 ┌───────────────────────────────┐   CONTROL (fd 3)   ┌──────────────────────────────┐
 │ local API, node, engines,     │<──────────────────>│ signer/ library, policy 5.10  │
 │ transport, chain, journal     │   WORK (fd 4)      │ unlock: Argon2id, keys.gzk    │
 │ gazpacho_signer_client        │<──────────────────>│ own sealed state (fd 5)       │
 │ per-file storage keys (8)     │                    │ own unlock listener (7.1)     │
 └───────────────────────────────┘                    │ seccomp, no dumps, flock      │
                                                      └──────────────────────────────┘
```

- **Start.** The program does the following, then the child runs `execve(own path, "--gz-signer")`, exactly as the KDF helper runs today (`ports/storage/crypto/sc_kdf.c:207-241`: `socketpair`, `fork`, `execl(path, path, "--gz-kdf-helper")`). Using the program's own executable means one binary to ship and no path to plant.
  - It makes two `socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC)`.
  - It opens (or creates) the signer's state file `signer.gzs` in the data folder (`O_RDWR | O_APPEND | O_CLOEXEC`, mode 0600).
  - When compaction is due, it opens a new empty file `signer.gzs.new` (6.2).
  - It forks. The child places the descriptors at 3 (CONTROL), 4 (WORK), 5 (state) and, only when compaction is due, 7 (the new generation), then closes every other descriptor (`close_range`). The signer then creates its own unlock listener before seccomp (7.1 step 1), so the program never holds that descriptor.
- **One signer at a time.** Before the program starts a signer it kills any earlier one it started (`SIGKILL`) and reaps it with `waitpid`, whatever the reason the earlier one is gone (7.4). As a second guard, the signer takes `flock(5, LOCK_EX | LOCK_NB)` before installing seccomp. If the lock is held, it exits 2. Two signers can therefore never append to one `signer.gzs` with different high-water marks (revsp1a M-3).
- **`SOCK_SEQPACKET`** keeps message boundaries in the kernel, so there is no stream reassembly code to fuzz. A message is one `sendmsg` and one `recvmsg` of at most `GZ_SGP_MAX_FRAME` bytes (4.1). The server uses only those two calls on descriptors 3 and 4.
- **Two sockets, not one per engine.** `signer.md` 10 sketched one socket per client part, each with a capability mask. Inside one program process every socket is reachable by any thread, so per-engine masks stop confused-deputy bugs but not an attacker. The note keeps the mask *table* (5.1) as code, checked on each request, and uses two sockets:
  - CONTROL carries unlock, lock, status, shutdown and the storage requests, and is the only socket served while locked;
  - WORK carries every operation.

  A later split, such as a transport in its own process, gets its own socket and mask without a protocol change (D-s1design-3).
- **Single-threaded signer.** One `ppoll` loop over descriptors 3, 4 and its own unlock listener (and the one accepted unlock connection), one request at a time. CONTROL is served first. The client allows one outstanding request per socket and serialises callers with a mutex, so ordering is the program's. **The signer exits** on EOF of either socket.
- **Platforms: Linux only for S1.** The design needs `prctl` (`PR_SET_DUMPABLE`, `PR_SET_NO_NEW_PRIVS`), seccomp, `close_range` and AF_UNIX `SOCK_SEQPACKET` with `SOCK_CLOEXEC`. macOS has none of these, and CI has no macOS job. A macOS port is a later design (D-s1design-20). Windows: the program does not build there today (`fork` in `sc_kdf.c`).

### 3.2 The client library

`gazpacho_signer_client` (in `signer/client/`, linked by `program/` only) defines every function of `signer.h`, `signer_channel.h` and, after B0-6, `signer_tower.h`. Each one encodes its arguments (section 4), sends, waits, decodes, and returns the signer's code. Output buffers are zeroed first and filled only on `GZ_SG_OK`, the library's own rule (`signer.h:31-33`). The requests that 5.10 changes (fewer caller inputs: `payout_script`, the journal-supplied channel numbers, `key_index`) change the header too. Both implementations follow the new header.

- **One header, two implementations.** A CMake option `GZ_SIGNER_PROCESS` (ON by default from the S1-8 piece on) chooses which one `gazpacho` links: `gazpacho_signer` (in the process) or `gazpacho_signer_client` (out of it). Every test that drives the signer through its header runs against both (section 10.2), so the two cannot drift apart.
- **[MILESTONE-ONLY]** The in-process link in the release build, until "S1 lands" (2027-04-10 latest). In the real 1.0 the release build links only the client, `program_release_build` asserts it, and the in-process link stays for unit tests only.
- **What the client can still check without trusting the signer**, and does: reply lengths, and that a signature verifies under the public key the program already holds. A partial signature, for example, is verified by the engine as today (`signer.md` 2.3 `partial`).

### 3.3 Hardening of the signer process

At start, before it reads a byte from a socket, the signer:

1. sets `RLIMIT_CORE` to 0, `PR_SET_DUMPABLE` to 0 (no ptrace or `/proc/pid/mem` from the same user without `CAP_SYS_PTRACE`) and `PR_SET_NO_NEW_PRIVS`;
2. checks the descriptors, and exits 2 otherwise:
   - 3 and 4 are seqpacket sockets;
   - 5 is a regular file;
   - 7, if present, is an empty regular file;
   - no other descriptor is open;
3. takes `flock(5, LOCK_EX | LOCK_NB)`, exiting 2 if it fails (3.1), then creates its unlock listener (`socket`, `bind` to `127.0.0.1` port 0, `listen` with backlog 1; 7.1);
4. keeps every secret in `sodium_malloc` memory: locked, guard pages, `MADV_DONTDUMP`, as `signer_tower.h` on #196 already does. **No `mlockall`.** The unlock's Argon2id fills 256 MiB (`storage-encryption.md` 4.2), and `mlockall(MCL_FUTURE)` would make that fail on the default `RLIMIT_MEMLOCK` of 8 MiB. This is a departure from `signer.md` 10 (D-s1design-4);
5. installs a seccomp filter that allows only these calls. Any other call kills the process (`SECCOMP_RET_KILL_PROCESS`):
   - `recvmsg` and `sendmsg` (descriptors 3 and 4);
   - `accept4` (the unlock listener only), and `recvfrom`/`sendto` with a null address, `shutdown` and `close` (the accepted unlock connection only);
   - `read`, `write`, `pread64`, `lseek`, `fstat`, `fsync` and `fdatasync` (descriptors 5 and 7 only);
   - `ppoll`, `getrandom`, `clock_gettime`, `futex`;
   - `mmap`, `munmap` and `mprotect`, never with `PROT_EXEC`; `mremap` without `MREMAP_FIXED` (large `realloc`); `madvise`, `mlock`, `munlock`, `brk`;
   - `exit_group`, `rt_sigreturn`.

   After the filter there is no `open`, `socket`, `connect`, `bind` or `execve`: the listener was made before it. Compared with `signer.md` 10's list, the additions are: the state file's calls, `mlock`/`munlock` for `sodium_malloc`, `mremap`, and the unlock listener's calls.

The filter is tested both ways (10.1, SP-7):

- a test build request makes the signer call `openat`, and the process must die with `SIGSYS`;
- process mode installs the same filter in test builds, so the both-ways CI of 10.2 runs every request type under it.

## 4. The wire format

### 4.1 Frames

One frame is one seqpacket message:

| Offset | Field | Size | Meaning |
|---|---|---|---|
| 0 | `version` | u8 | 1. A frame of another version: the signer answers `GZ_SG_E_ARG` and closes the socket |
| 1 | `flags` | u8 | bit 0: a reply. Other bits must be 0 |
| 2 | `type` | u16 BE | the request number (section 5); a reply carries the same number |
| 4 | `id` | u32 BE | chosen by the client, strictly increasing per socket. **The signer refuses a frame whose id is not above the last one it served on that socket** (`GZ_SG_E_ARG`, and the socket is closed), so a duplicated frame is caught. The reply carries the same id |
| 8 | `status` | u16 BE | 0 in a request; in a reply, the `gz_sg_err_t` value |
| 10 | `length` | u32 BE | the body's length; the frame is exactly 14 + `length` bytes |
| 14 | body | `length` | the fields of section 5, in order |

- **The body is a fixed sequence of fields, not free TLV.**
  - Integers are big-endian, and byte strings of fixed size are written raw.
  - A variable byte string is a u32 BE length, then the bytes, with a per-field maximum.
  - An array is a u16 BE count, then the elements, with a per-field maximum.
  - A request whose body has bytes left over after its last field is refused.
  - Every field's maximum is the library's own constant: `GZ_SIGN_MAX_*` (after Slice 2b: 65 participants and 512 items, `SIGNING-64.md` on #246), `GZ_TREE_MAX_*`, `GZT_MAX_COINS`, `GZ_CH_MAX_HTLC`, `GZ_LOBBY_MAX_ENV` and `GZ_SG_TW_PRE_MAX`.
  - The codec is generated from one table (`signer/client/sgp_table.h`) used by both the client and the server, so one table defines each message.
- **`GZ_SGP_MAX_FRAME`** is computed from that table: the largest encoded request or reply, rounded up to a power of two. A `_Static_assert` over every entry checks that it fits. The candidates for the largest message:
  - `sweep_hold`'s full tree (`GZ_TREE_MAX_NODES` 800 × `GZ_TREE_MAX_TX` 720);
  - `fund_plan` with `GZT_MAX_COINS` (4,096) coins;
  - `round_open` (`GZ_SIGN_MAX_ITEMS` × `GZ_SIGN_MAX_TX`, with the proposal and terms bytes of 5.10).

  They come to about 1 MiB, so the constant is expected to be 1 MiB or 2 MiB, and the table decides. A frame above the limit, or one whose `length` does not match, is refused unread (`GZ_SG_E_ARG`) and the socket is closed.
- **Why not the project's TLV record writer**, as `signer.md` 10 proposed: the record writer allows unknown odd records and any order. That is right for the wire between parties and wrong for a private interface where every byte is the signer's to check. A fixed layout gives one valid encoding per request (D-s1design-5).

### 4.2 Reply rules

- A reply has the request's `type`, `id` and `flags` bit 0 set.
- On `status` 0 the body is the operation's outputs, in order. On any other status the body is empty. That matches the library, where every output is zeroed on refusal.
- The client refuses a reply with the wrong id, type or length, and treats it as the signer gone (7.4).
- **Repeatable results** (revsp1b M5). Each money-moving request whose guard record is saved before its reply also saves the request's non-secret result in that record, and an identical repeat returns it again instead of being refused:
  - `ch_complete`: the 64-byte signature and the txid;
  - `ch_sign_other`: the `gz_sg_ch_signed_t`;
  - `fund_sign`: the signed transaction;
  - the first pinned `host_sweep`: the signed transaction.

  "Identical" means the same handle or scope, the same number or txid, and the same request body hash. So a reply lost after the guard record's sync (a deadline, or a kill between the sync and the send) never strands a channel's latest commitment. A secret is never saved: the results are signatures and transactions that the counterparty or the chain sees anyway.
- **Logging.** The signer logs nothing that the program does not already know. It sends a log line as a reply field only in test builds (`status` line). It never writes to standard error after start: descriptor 2 is closed.

### 4.3 Time limits

Every request has a deadline in the client: `GZ_SGP_DEADLINE_MS`, 30,000 by default and 120,000 for `round_open` (C1's rebuild of a 65-participant, 512-item round after Slice 2b) and for `unlock_result` while a submitted passphrase is being checked (the 256 MiB Argon2id). The S1-5 piece measures both on the build server and on a 4-core laptop, and sets the constants to at least four times the slowest measurement.

- **A missed deadline is "signer gone"** (7.4): the client kills and reaps the signer before anything else.
- The client never retries a request. A lost reply is recovered only through 4.2's repeatable results, after the next unlock, by the engine's own retry of the same step.

## 5. The message set

### 5.1 Numbers and masks

Request numbers are a new namespace, used only on these two sockets. They are not journal record codes, rule ids or wire kinds, so they collide with none. Checked against `main`, every open branch and the local job clones on 2026-12-13: no `GZ_SGP_` or signer-request number exists anywhere. The ranges:

| Range | Area | Socket | Mask |
|---|---|---|---|
| 0x0001-0x00FF | life cycle | CONTROL | `LIFE` |
| 0x0101-0x01FF | identity and lobby | WORK | `LOBBY` |
| 0x0201-0x02FF | signing rounds | WORK | `ROUND` |
| 0x0301-0x03FF | transport | WORK | `ECDH` |
| 0x0401-0x04FF | host funding | WORK | `FUND` |
| 0x0501-0x05FF | the host's INTERIM sweep **[MILESTONE-ONLY]** (replaced by 0x0Bxx, below) | WORK | `SWEEP` |
| 0x0601-0x06FF | channel, except the two C12 exceptions | WORK | `CHANNEL` |
| 0x0616, 0x0617 | C12's post-restore exceptions (5.8) | WORK | `C12` (its own bit, which the WORK socket gets only after a restore start: 7.1) |
| 0x0701-0x07FF | payment | WORK | `PAY` |
| 0x0801-0x08FF | tower | WORK | `TOWER` |
| 0x0901-0x09FF | storage requests that need the seed or MSK (7.1) | CONTROL | `LIFE` |
| 0x0A01-0x0AFF | reserved: the on-chain wallet's own sends (`signer.md` 2.3, "later typed wallet operations"); each needs a destination the person approved **on the signer's own page** (D-s1design-18) | WORK | `WALLET` |
| 0x0B01-0x0BFF | reserved: exits and the design-2 host recovery (`exit.md` 7.4) | WORK | `EXIT` |
| 0x7F00-0x7FFF | test builds only; refused by a release signer (`GZ_SG_E_KIND`) | either | `TEST` |

- **Masks.** The WORK socket's mask is every WORK mask except `C12`, which it gets only after a restore start (7.1). The CONTROL socket's mask is `LIFE`.
- **The order of checks.** The signer checks the mask against the type **before decoding the body**. A request outside the mask is refused with `GZ_SG_E_KIND`, and a counter of refusals by type is kept (in the `status` reply).
- **While locked,** every WORK request is refused with `GZ_SG_E_NO_SEED`, and on CONTROL only `hello`, `status`, `unlock_begin`, `setup_begin`, `restore_begin` and `shutdown` are served.

### 5.2 Life cycle (CONTROL)

| # | Name | Request | Reply | Notes |
|---|---|---|---|---|
| 0x0001 | `hello` | `version` u8 (1) | `version` u8; `state` u8 (0 locked, 1 unlocked); `clean_exit` u8 (whether the previous signer left through `lock` or `shutdown`, from the cleartext head of `signer.gzs`, a hint only: 1.3); `unlock_port` u16 (7.1) | The first request on CONTROL. It checks nothing sealed, because nothing sealed can be read while locked (revsp1a L-1). The role, network and incarnation checks are in `unlock_result` |
| 0x0002 | `status` | — | `state` u8; `seed_held` u8; counts: gates, rounds, secret nonces, bound channels, held trees, held plans, tower sessions (u16 each); `refused_by_mask` u32; `illegal_callbacks` u32 (section 9); `unexpected_deaths` u16 | Never returns a secret. Used by the tests of 10.1 |
| 0x0003 | `unlock_begin` | `keyfile` (the bytes of `keys.gzk`, at most 4,096); `guard` (the bytes of `guard.gzg`, at most 65,536); `role` u8; `network` u8 (`gzw_network`); `restore` u8 (1 when the program starts from a restore marker) | `token` [16] | 7.1. Mainnet is refused before anything else. The signer keeps the two files' bytes and returns a one-time token that names the unlock page `http://127.0.0.1:<port>/u/<token hex>` for the program's frame. **No passphrase crosses this socket** |
| 0x0004 | `lock` | `reason` u8 (1 manual, 2 idle, 3 shutdown) | `wiped`: the counts of `status` before the wipe | 7.3. The signer then writes the clean-exit mark and exits 0 |
| 0x0005 | `config` | `max_feerate` u64; `sweep_ceiling` u64; `sweep_index_cap` u32 | `max_feerate`, `sweep_ceiling`, `sweep_index_cap` in force | 6.4. **May only lower** each value below what is sealed in `signer.gzs`. A higher value is ignored, never refused, so a stale program setting cannot stop the wallet. Raising a value is done only on the signer's own page, after the passphrase (7.1) |
| 0x0006 | `shutdown` | — | — | As `lock` with reason 3, when the program stops |
| 0x0007 | `unlock_result` | — | `outcome` u8 (0 pending, 1 unlocked, 2 wrong passphrase, 3 refused); then, on 1: `role` u8, `network` u8, `epoch` u32, `frozen` u8, `incarnation` u64, `compact_due` u8, `compacted` u8, `host_pub` [33] (host) or zeroes, `account_xpub` [78], `dpk` [32], and `keys`: KC, KM and KN with their nonce keys (section 8) | 7.1. The program polls it (and is told by the page's redirect). A role or network other than the one sealed in `signer.gzs` gives outcome 3 and wipes the seed. A wrong passphrase gives outcome 2, which the program counts in `attempts.gza` (`storage-encryption.md` 12.3) |

### 5.3 Identity and lobby (WORK, `LOBBY`)

Each row is the library function of the same name. Its checks and refusals are those of `signer.md` 2.3 and the header comments, plus 5.10's. Fields are the C parameters in order: `slot` is `scope` [32], `epoch` u32, `key_index` u32; `key` is u8 (`gz_sg_key_t`).

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0101 | `gz_sg_host_pub` | — | `pub` [33] |
| 0x0102 | `gz_sg_slot_add` | `scope` [32]; `role` u8 (the member's `0'` or the host's own pairs at `2'`) | `epoch` u32; `key_index` u32; `contribution_pub` [33]; `factory_pub` [33] |
| 0x0103 | `gz_sg_slot_drop` | `scope` [32] | — |
| 0x0104 | `gz_sg_gate_open` | `scope` [32]; `digest` [32] | `factory_pub` [33] |
| 0x0105 | `gz_sg_gate_close` | `scope` [32] | — |
| 0x0106 | `gz_sg_gate_close_all` | — | — |
| 0x0107 | `gz_sg_seat_key` | `scope` [32]; `seat_key` [33] | — (a seat key the signer already holds in its own state wins; a different one is refused, `GZ_SG_E_SEAT_KEY`, 6.1) |
| 0x0108 | `gz_sg_sign_envelope` | `key` u8; `scope` [32]; `kind` u16; `records` (bytes, at most `GZ_LOBBY_MAX_ENV`) | `sig` [64]. `fresh` is always 1 on the wire. The test-only `fresh` = 0 exists only in `gazpacho_signer_vectors`, which has no server. The records of the kinds that commit a party are decoded and checked first (5.10 P-2) |
| 0x0109 | `gz_sg_sign_terms` | `outer` (bytes); `current` (bytes) | `outer_sig` [64]; `current_sig` [64] |
| 0x010A | `gz_sg_sign_binding` | `scope` [32]; `key` u8 | `sig` [64] |
| 0x010B | `gz_sg_account_xpub` | — | `xpub` [78] (BIP 86 account 0 of this network; public) |
| 0x010C | `gz_sg_process_pub` | — | `pub` [33] (the member's process key, `keys.md` 1, `3'/k'`; public) |

**`slot_add` allocates the key index** (revsp1a M-2; D-s1design-19).

- The signer, not the program, chooses `key_index`. It takes the highest index of the current epoch under that branch in its own state, plus 2 (the pair (i, i + 1)), skipping BIP 32's invalid children as `GZP_KEYS_JOIN_TRIES` does today.
- It saves the new high-water mark in `signer.gzs` before it returns any public key.
- The node saves the returned `key_index` in its batch with the guard, as `journal.md` 8.3 already requires.
- A request can never name an index, so neither a rolled-back journal nor a compromised program can make the signer reuse a contribution or factory key in one signer life. This follows the designer's "must select new keys at each timeout tree" (1242/1:412).
- The epoch is the signer's own (7.1 step 3), not a request field.

### 5.4 Rounds (WORK, `ROUND`)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0201 | `gz_sg_round_open` | `scope` [32]; `propose` (the host-signed `round_propose` envelope bytes); `outer` and `current` (the scope's terms records, host-signed); `def`: `gz_sign_def_t` in the canonical encoding of `signer/client/sgp_def.c`; `round_id` [32]; `host_random` [32] | `handle` u32 |
| 0x0202 | `gz_sg_nonce` | `handle` u32; `item` u16 | `pubnonce` [66]; `attest_sig` [64] |
| 0x0203 | `gz_sg_partial` | `handle` u32; `item` u16; `nonces` (array of [66], at most `GZ_SIGN_MAX_PARTICIPANTS`) | `psig` [32] |
| 0x0204 | `gz_sg_round_close` | `handle` u32 | — |
| 0x0205 | reserved: `gz_sg_partial_last`, BIP 327 `DeterministicSign` | `handle` u32; `item` u16; `nonces` of every other signer | `pubnonce` [66]; `psig` [32] |
| 0x0206 | reserved: `gz_sg_preshare` | `scope` [32]; `window_id` [32]; `checkin_no` u32; `slots` u16 | `pubnonces` (array of [66]) |
| 0x0207 | reserved: `gz_sg_tree_hold`, #243 TH-1 | `scope` [32]; `propose`; `outer`; `current`; `role` u8 | `n_txids` u16 |
| 0x0208 | reserved: private key handover (designer 1242/1:410-415) | — | — |

- **The canonical `def` encoding is new.** The library takes a C struct, but the wire must not carry padding or pointers. `sgp_def.c` encodes and decodes it, with a round-trip test over every round the signing tests build, and fuzzing (10.3).
- **In the process,** C10 and C7 come from the signer's own state (6.1), and the member's C1 rebuild runs before anything is held (5.10 P-1).
- **0x0205, the last signer's deterministic partial** (plan draft 5, 4a: "written to the S1 message set", reversing K20 for this one request). It is the BIP 327 `DeterministicSign` algorithm, refused unless:
  - this party is the last signer of the item in the round's order;
  - `nonces` holds every other signer's public nonce for the item;
  - the round is one of the kinds the plan names (a rotation round with the host last, LADDERING-DESIGN 8.3; a two-party release with the member last, 01 (b′)).

  Every other item uses 0x0202 and 0x0203. Whether `rand` is omitted (LADDERING-DESIGN 8.3: "Kept [I] until BIP 327 is quoted first-hand") is 4a's to decide. The request carries no `rand` field, and the signer draws none until 4a's spec says otherwise. The algorithm needs its own implementation and vectors (01's note: the pinned secp256k1-zkp has no `DeterministicSign`). It stays out of S1's estimate, as the plan counts it in 4a.
- **0x0206, pre-shared nonces** (LADDERING-DESIGN 8.2). They are bound to (`scope`, `window_id`, `checkin_no`) before any round exists. They live only in the signer's memory, never in `signer.gzs` (6.1), and are consumed by a later `round_open` of that window. **The idle lock and pre-shared nonces:** a check-in counts as hold H1 of `local-api.md` 4.10 until its window closes. Otherwise IL-5's drop, which ends the signer (7.3), would destroy them mid-window. Specified with 4a; recorded here as D-s1design-21.
- **0x0207, the design-2 tree hold** (#243 TH-1) is built in the signer from the proposal and terms bytes, with TH-1's checks (scope recomputed, host signatures checked, `round_id` the signer partially signed). In the process the hold, once built, is kept in `signer.gzs` (6.5, row 229).
- **0x0208, key handover** is out of S1. A handover would release a factory scalar, which section 8 forbids. When the 1.0 design adopts it, it becomes a typed operation that releases the scalar only under 01 (b)'s conditions: the member's balance has left the tree by a completed atomic step the signer itself checked, and the scope's tree is never signed again. [MILESTONE-ONLY] The first milestone has no key handover. The real 1.0 adds this request if the owner adopts handover.

### 5.5 Transport (WORK, `ECDH`)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0301 | `gz_sg_ecdh` | `key` u8 (HOST, CONTRIBUTION, or PROCESS: D-s1design-11); `has_slot` u8; `slot` (if `has_slot`); `point` [33] | `shared` [32] |

The BOLT 8 handshake makes one static-key ECDH per connection (act two for the responder, act three for the initiator), so the per-connection cost of the socket (tens of microseconds) does not matter. Like `hsmd`'s, this request is an oracle while unlocked (1.3).

### 5.6 Host funding (WORK, `FUND`)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0401 | `gz_sg_fund_plan` | `scope` [32]; `participants` (array of factory keys [33], in tree order); `req` (`gzt_funding_request`, canonical, with `funding_script` and amount); `coins` (array, at most `GZT_MAX_COINS`) | `info`; `unsigned_tx` (bytes); `prevouts` (array) |
| 0x0402 | `gz_sg_fund_sign` | `txid` [32] | `tx` (bytes) |
| 0x0403 | `gz_sg_fund_spend_back` | `txid` [32]; `input` u32; `fee` u64 | `tx` (bytes) |
| 0x0405 | `gz_sg_fund_release` | `txid` [32] | — |

`fund_adopt` moves to CONTROL as the migration request 0x0906 (5.10 P-3, 7.5). 0x0404 is not used.

The `max_feerate` ceiling is the signer's own (5.2 `config`, 6.4), never a request field (review A of #71, M3). Plans live in the signer's own state (6.1) and come back at its next start without the program. 5.10 P-3 binds a plan to a round.

### 5.7 The host's INTERIM sweep (WORK, `SWEEP`) [MILESTONE-ONLY]

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0501 | `gz_sg_sweep_hold` | `slot`; `terms` (the build input, canonical); `tree` (canonical); `pin` u32 | — |
| 0x0502 | `gz_sg_sweep_pin` | `scope` [32]; `index` u32 | — |
| 0x0503 | `gz_sg_host_sweep` | `slot`; `inputs` (array of outpoint [36] and sequence u32, at most `GZ_SG_SWEEP_MAX_IN`); `locktime` u32; `wallet_index` u32; `reported_mark` u32; `fee` u64 | `tx` (bytes) |
| 0x0504 | `gz_sg_host_sweep_preview` | as 0x0503 | `txid` [32]; `vsize` u32 |

**[MILESTONE-ONLY]** The whole range exists for INTERIM trees and is replaced in the real 1.0 by the design-2 host recovery's own typed operations (0x0Bxx; `exit.md` 7.4, open point 40; MT-09, MT-29). **In the process:**

- the held tree and the per-scope pin live in the signer's own state (6.1). That closes `signer.md` 2.3's reported departure, "the pin's durability still rests on the program's journal", within one signer life (1.3);
- the pin passed in `sweep_hold` or `sweep_pin` is accepted only for a scope with no pin in the signer's state. A different one is refused (`GZ_SG_E_SWEEP_DEST`);
- **D38's fallback** (`reported_mark`) stays while the signer cannot read `receive.gzm`. It is removed if the receive mark moves into the signer's state (D-s1design-13).

### 5.8 Channel and payment (WORK, `CHANNEL`, `PAY`)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0601 | `gz_sg_ch_basepoints` | `c` u32 | `basepoints` (`gz_ch_basepoints_t`: five [33]) |
| 0x0602 | `gz_sg_ch_member_point` | `c` u32; `funding_txid` [32]; `vout` u32; `n` u64 | `point` [33] |
| 0x0603 | `gz_sg_ch_host_secret` | — | `secret` [32]; `point` [33] (the host's random per-commitment secret, which the host journals, CH-OP-3: a named exception, section 8, D-s1design-22) |
| 0x0604 | `gz_sg_ch_check_secret` | `point` [33]; `secret` [32] | — |
| 0x0605 | `gz_sg_ch_bind` | `slot`; `c` u32; `other_factory` [33]; `kickoff` (bytes); `leaf` (bytes); `payout_index` u32 (member: the receive index of its `payout_script`, `keys.md` 5; host: 0) | `handle` u32; `funding_txid` [32]; `amount` u64; `payout_script` [34] (the script the signer derived and pinned) |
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
| 0x0612 | reserved: the member's `to_local` sweep and second-stage sweeps (delayed-payment basepoint, `keys.md` 12.1) | — | — |
| 0x0613 | reserved: HTLC-timeout and direct claims (HTLC basepoint) | — | — |
| 0x0614 | reserved: the wallet-funded anchor child (anchor key `A_m` and BIP 86 wallet inputs) | — | — |
| 0x0615 | reserved: the host's mirror of 0x0612 to 0x0614 (its own scripts) | — | — |
| 0x0616 | reserved: C12 exception 1, the earlier epoch's `5'` penalty (`keys.md` 12.2), mask `C12` | — | — |
| 0x0617 | reserved: C12 exception 2, the sweep of a confirmed commitment after a restore (`keys.md` 12.2), mask `C12` | — | — |
| 0x0618 | reserved: the host's mirror of 0x0617 (`keys.md` 12.2, an [UNCLEAR] there) | — | — |
| 0x0701 | `gz_sg_ch_node_id` | `c` u32 | `id` [33] |
| 0x0702 | `gz_sg_ch_onion_ecdh` | `c` u32; `point` [33] | `ss` [32] |
| 0x0703 | `gz_sg_ch_invoice` | `c` u32; `inv` (`bolt11_invoice_t` fields, canonical) | `invoice` (bytes, at most 2,048) |

**What moves out of `gz_sg_ch_bind_t` in the process** (6.1):

- `incarnation`, `own_completed`, `other_signed` and `other_txid` stop being inputs. The program's journal supplies them today (`signer_channel.h`: "From the journal, after a restart"). In the process the signer keeps them in its own state, so a rolled-back program journal cannot make the signer sign a second commitment for one number (CN-13) within one signer life. This is what VLS does and what `signer.md` 10 asked for.
- `payout_script` is no longer a caller's script (revsp1a H-1 failure 2, revsp1b M4). It comes from 5.10 P-4: derived by the signer from the receive index, pinned per scope at the first bind, and required to equal the member's payout script in the held tree.
- The kickoff and leaf are checked against the signer's own held tree (TH-1, 0x0207; MT-54). A bind with no hold is refused.

**What every reserved channel request must check when it is specified** (revsp1b M2):

- it pays only the signer's own receive chain (an index below `sweep_index_cap`) or the scope's pinned `payout_script` (5.10 P-4);
- its fee stays inside the signer's sweep ceiling;
- it spends only an output of a commitment the signer completed or signed under the channel's handle.

**C12's boundary is a signer check.** Only 0x0616 and 0x0617 may derive a key of an earlier epoch, and only within `keys.md` 12.2's branches. Each comes with its own mask bit (5.1), which the WORK socket holds only after a restore start. Every other request at an earlier epoch is refused (`GZ_SG_E_EPOCH`). Test SP-9 (10.1) asserts it.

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

- with a derived key the program's journal holds no secret, the library and the process have the same interface, and no signer state is needed before S1's state piece (S1-7);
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

**One limit until S1-7** (revsp1a L-6).

- Until the signer's own state exists, the program allocates `t` and journals it.
- A rolled-back journal can therefore hand out a `t` already used, and one session key then speaks to two towers, which links them.
- That costs privacy, not money: the key signs only tower requests.
- From S1-7 the signer allocates `t` and keeps its high-water mark in `signer.gzs` (6.1), and `gz_sg_tw_session_pub` refuses a `t` at or below it unless it is the one in use for that tower.
- This changes nothing in the message above.

### 5.10 The checks that move into the signer (`signer.md` 10, kept)

`signer.md` 10 promised three groups of checks at the process step, and D9 (`signer.md:25`) deferred the member's C1 rebuild to it. Draft 1 of this note dropped them, and both reviews found that a compromised program could then move money (revsp1a H-1; revsp1b H1, H2). **They are part of S1.** Each check below runs in the signer, on bytes the signer checks itself and state it keeps itself, before any signature. Each has a test asserting the refused destination, the absence of any signature, and the amounts that stay where they were (10.1).

**P-1. The member's C1 rebuild, before any round signature** (`signer.md` D9, 10; `safety-rule.md` C1).

`round_open` on a member takes, besides the `def`:

- the host-signed `round_propose` bytes;
- the scope's host-signed outer and current terms records.

Before it holds anything, the signer:

1. recomputes `scope` as the outer digest of the terms bytes, as TH-1 does (#243). It must be the slot's scope.
2. takes the host key from those terms, never from the program, and verifies the terms' signatures and the proposal's record-240 signature under it.
3. checks that the terms are the ones the member accepted: under AT_JOIN, the gate's digest (`gate_open`) equals the current terms' digest; under AUTO and WHEN_UNLOCKED, the current values are within the outer ranges the member's seat binding committed to.
4. rebuilds the round's whole tree and payouts with core/tree's own builders (`gz_tree_build`, and for design 2 `gz_tree_d2_propose`'s rules), linked into the signer as `gz_sg_sweep_hold`'s builder is today, from those terms, the proposal's fields and its own keys.
5. runs core/tree's member check (`gz_tree_member_check`) against the accepted terms. That checks the member's leaf, its channel output (2-of-2 of its own factory key and the host's), its payout to the member's pinned `payout_script` (P-4) and its amounts.
6. compares every item of the program's `def` with the rebuild, byte for byte: transactions, signers, merkle roots and spent outputs. Any difference refuses with `GZ_SG_E_ROUND`.

Only then does it record the round (C10) and the `round_id`, and allow nonces. The host's `round_open` runs steps 1, 2, 4 and 6 against its own terms (the host built the proposal, so step 5's member check does not apply to it). That way a host signer also signs only the tree its terms give.

- Test SP-10: a fault-injected program hands `round_open` a `def` whose member leaf pays the host. The signer refuses, no nonce or `psig` leaves, and in the regtest run the member's balance output is unchanged to the satoshi.
- Mutant `sg-c1-skip`.

**P-2. Decoding the records that commit a party** (`signer.md` 10, "Record decoding").

Before `sign_envelope` signs one of these kinds, the signer decodes its records with the lobby's and the signing engine's own decoders and checks them against its state. Any mismatch refuses with `GZ_SG_E_KIND`:

| Kind (sender) | What the signer checks |
|---|---|
| 22 `ready` (member) | the scope is a held slot; the binding is the one the signer made for that seat (BD3); the factory key is the seat key |
| 70 `round_partial_sigs` (member) | the round is open in the signer; every partial in it is one the signer made, for that round's items, with the nonces the signer gave |
| 76 `round_ack` (member) | the round is one whose partials the signer made, and the commitment-0 txids it acknowledges are the ones the signer completed (`channel.md` 8.1) |
| 78 `round_abort` (either) | the round id is one the signer knows; the reason code is in `signing-round.md`'s table |
| 30, 32, 34, 36 (host) | the scope is a lobby whose terms the signer signed; `start` names the terms digest it signed |
| 64 `round_propose`, 72, 74 (host) | the proposal's tree is the one the host signer rebuilt from its own terms (P-1, host steps); 72 and 74 name a round it opened |

`join` and `terms_offer` carry no record 240 (`signer.md` 3.2) and are covered by `sign_binding` and `sign_terms`.

- Test SP-11: a `round_partial_sigs` whose partial is not the signer's is refused, with no signature.
- Mutant `sg-env-decode-skip`.

**P-3. Host funding goes only to a round the signer took part in** (revsp1a H-1 failure 1, revsp1b H2).

- `fund_plan` takes the scope and the participants' factory keys. It recomputes the funding script as core/tree does: KeyAgg of those keys with its own slot factory key at position 0, then the TapTweak. It requires `req->funding_script` to equal that script, and the amount to equal the terms' funding amount. Otherwise `GZ_SG_E_PLAN`.
- `fund_sign` signs a held plan only when **every** one of these holds:
  - the signer opened, with `round_open`, the round of that scope whose `def` spends output 0 of this plan's txid with exactly that script and amount;
  - it has made the host's partial signature for every item of that round that the host signs;
  - no other plan of the scope was signed.

  That puts "the host funds last" (`safety-rule.md` 4.3, H1) inside the signer as far as the signer can see it. It cannot see the members' acks, which stay the engine's check.
- Spend-backs pay only the signer's own next receive script, as `signer.md` 2.3 already says.
- `fund_adopt` becomes the CONTROL request **0x0906**. It is allowed only while `signer.gzs` holds no plan and no C10 record, so only at the one-time migration of 7.5, and is refused afterwards. It keeps `signer.md` 2.3's checks 1-5, and a plan it adopts still needs a held round for `fund_sign`.
- Test SP-12: `fund_plan` to a script of no held round is refused; `fund_sign` before the host's partials is refused; `fund_adopt` after the first sealed record is refused. In each case no transaction leaves and the wallet's coins are unspent (regtest: `listunspent` unchanged).
- Mutant `sg-fund-any-script`.

**P-4. Every penalty, sweep and claim pays only a script the signer derived and pinned** (revsp1a H-1 failure 2; revsp1b M4).

- The member's `payout_script` (`exit.md` 3.4, CH-OP-1) is the BIP 86 key-path script of the receive chain at the index the program names (`keys.md` 5). The signer derives the script itself.
- The index must be below `sweep_index_cap`. The script is **pinned per scope** in `signer.gzs` at its first use: the first `ch_bind`, or the C1 rebuild's payout check in P-1, whichever comes first. A later request for the scope with another index is refused (`GZ_SG_E_SWEEP_DEST`).
- The pinned script must equal the member's payout script in the held tree (P-1, TH-1).
- `ch_penalties`, `ch_sign_own`'s children and every reserved channel request of 5.8 pay only that script or the signer's own receive chain.
- Test SP-13: a bind naming another index after the first is refused; a penalty's output script equals the pinned script; the regtest penalty pays it the swept amount less the fee, to the satoshi.
- Mutant `sg-payout-from-caller`.

**P-5. The HTLC rule for channel states** (VLS's "no unbalanced transfer"; revsp1b M4). The signer keeps, per bound channel in `signer.gzs`, the member's balance and HTLC set of the last state it signed or completed. A new state `n + 1` is refused (`GZ_SG_E_KIND`, nothing signed) if the member's balance falls by anything other than:

- a new HTLC the member offers;
- an HTLC the host offered being failed back, or one the member offered being fulfilled, where the fulfilment carries the preimage, which the signer checks against the payment hash;
- the fee change of `channel.md`'s fee rule, within its bounds.

The host's balance is checked the same way on the host. This stops a program from simply signing balance over to the other side. It does not stop an HTLC to an attacker's invoice (1.3).

- Test SP-14: a state that moves 10,000 sat from the member's balance to the host's with no HTLC is refused, and the last completed state's balances stay as they were.
- Mutant `sg-htlc-rule-skip`.

**P-6. The epoch, the freeze and the guard file are the signer's** (revsp1a M-2).

- The signer reads `guard.gzg` itself at unlock (7.1). It also holds KG, the guard file's key: the program never gets it (section 8).
- Every guard write goes through the CONTROL request `guard_seal` (0x0907): the program sends the new guard contents and the signer returns the sealed bytes, refusing (`GZ_SG_E_EPOCH`) if any of these holds:
  - the counter is not above the last sealed one;
  - the epoch list drops an epoch;
  - an epoch's highest index falls;
  - the freeze is lifted outside a restore start.
- The restore merge of `journal.md` 8.3 ("no less than the file did") is checked here too.
- The signer also records the guard's counter in `signer.gzs` and refuses an unlock whose guard is below it (an accident check, 6.3).
- Test SP-15: a guard rolled back one epoch, and a guard with a lower index, are each refused, and no key is derived.

## 6. The signer's own state

### 6.1 What it keeps

`signer.gzs`, on descriptor 5, is an append-only file of sealed records. It holds what the signer must not take from the program, because each item is a guard against signing twice or signing the wrong thing:

| Item | Today kept by | Why the signer keeps it |
|---|---|---|
| role, network | the program's options | a program restarted with another role cannot make a host signer act as a member (5.2 `unlock_result`) |
| the signer's settings (`max_feerate`, `sweep_ceiling`, `sweep_index_cap`) | `gz_sg_config_t`, from the program | 6.4: only the signer's own page raises them |
| `incarnation` (a count of starts) | the node's journal (`gz_sg_ch_bind_t.incarnation`; `signing-round.md` 8) | session ids; never lower within one signer life |
| the guard's counter, epoch list and highest index per epoch | `guard.gzg`, written by the program | 5.10 P-6 |
| the lobby key index high-water mark per epoch and branch (`0'`, `2'`) | the node's journal and the guard | 5.3: the signer allocates `key_index` |
| `seat_key` per scope | the node's journal (`seat_key` field 10) | BD5 across restarts |
| the pinned `payout_script` index per scope | the program's `payout_index` record | 5.10 P-4 |
| held trees, per-scope sweep pin **[MILESTONE-ONLY]** (INTERIM; replaced in the real 1.0 by the design-2 recovery's pins) | program journal (`exit_destination`, `exit_hold`), passed back in `sweep_hold` | `signer.md` 2.3 check 8: "MUST be kept in the same durable store as the held tree"; row 229 (6.5) |
| the design-2 tree hold, both roles (#243 TH-1, 0x0207) | — (TH-1: rebuilt at every start from the proposals the node hands back) | MT-54, C569 (b); row 229 (6.5) |
| per channel: `c`, own completed, other signed and its txid, the last signed state's balances and HTLC set | the program journal, passed in `ch_bind` | CN-13; 5.10 P-5; the reason VLS keeps state |
| the channel index allocator (#241's P-1) | node journal | a `c` never reused in one signer life (D-lobbykeys-4 (b)) |
| C10 and C7: each funding outpoint and the tree digest signed on it; exposure | the node's journal and the signing engine | `signer.md` 2.3 `round_open` check 6, from the signer's own record |
| held funding plans, and the round each is bound to | `wport.c` memory and the funding engine's journal | 5.10 P-3 |
| tower session numbers used | #196 journal | 5.9's limit, from S1-7 |
| the non-secret results of 4.2 | — | repeatable results |

**What it never keeps:**

- a secret nonce, pre-shared ones included (designer 1242/1 line 406; `RULE:RESTART_ANSWERS_ABORT`);
- the seed, MSK, or any derived secret key;
- any record of a round's progress beyond C10's "outpoint signed under digest" and 4.2's results.

**Not in backups.** `signer.gzs` belongs to one device, like `starts.gzs`, and is in no export or bundle. A restore starts a new epoch (`safety-rule.md` R2) and a new `signer.gzs` filled by 7.5's migration from the restored journal.

### 6.2 Format

- **The key.**
  - `KSS = TH("gazpacho/signer-state", the BIP 32 secret key at m/254315617'/net'/10'/0')`, derived after each unlock.
  - It is named KSS, not KS, because KS is already the node-seed key of `storage-encryption.md` 4.4.
  - Branch `10'` is unused on `main`, on every open branch and in the local job clones (checked 2026-12-13).
  - The tag is registered in `PROTOCOL.md` 8.2 in the S1-7 piece, before use (`tools/check-tags.py`).
- **The cleartext head.** The file starts with a 64-byte head that is not sealed: magic, format, chain, `file_id`, the clean-exit mark, and the count of unclean starts. The program can rewrite it, so it is used only for the hints of 1.3 and 5.2 `hello`.
- **Records.**
  - Each record is `length` u32, `seq` u64, then `seal(KSS, nonce, plaintext, ad = file_id ‖ seq)`, using the journal's entry sealing (`storage-encryption.md` 5.1, 5.2, 5.4).
  - `seq` increases by one. A gap or a repeat stops the signer (`GZ_SG_E_INTERNAL` on every request), and the program shows "the signer's file is damaged".
  - Each record carries the running hash chain head: SHA-256 of the previous head and the record.
- **The order of a guard record and the signature.** A guard record is written and `fdatasync`ed **before** the signature it guards leaves the signer. This is the signer's own copy of the journal's "save before send" rule (`journal.md` 4).
- **Compaction** (revsp1a L-2, revsp1b L3).
  1. At 1 MiB the signer sets `compact_due` in `unlock_result`.
  2. At the next start the program passes a new, empty file on descriptor 7.
  3. The signer writes the live set there. The first record names the old file's `file_id`, its last `seq` and its chain head, so the new generation proves what it continues.
  4. It `fsync`s, and replies `compacted` in `unlock_result`. The program then renames `signer.gzs.new` over `signer.gzs` and syncs the folder.
  5. At the next start the signer accepts the new generation only if its first record names a head it can check against the old file, while the old file exists, or the chain head recorded in the program's journal.

  A crash before the rename keeps the old file, and the `.new` file is deleted at the next start.
- **Locked.** While locked the signer cannot read its state (KSS needs the seed), so it does nothing but answer CONTROL's locked requests (5.1).

### 6.3 Rollback across a restart

The program runs as the same user and can put an older `signer.gzs` in place before a restart. The signer then forgets a completed commitment number, a pin, a C10 record or a key index. **Options** (D-s1design-7):

- (a) **Same user, cross-check.** The program's journal records the chain head the signer last reported, at every anchored batch. At unlock the signer compares its replayed head with that journal head, and its guard counter with the guard file's. A mismatch stops with "the signer's file is older than the journal", or newer. **This catches accidents only:** a copied, restored or partly synced file. A compromised program rolls back its own journal (it holds KJ) and the guard file together, and the check passes. So the guards of 1.2 hold within one signer life, and every unlock starts a new one (1.3).
- (b) **A separate OS user for the signer.** On a server host, `systemd` `User=` with a dedicated account and the state file in a folder only that account can write. The program can then neither replace the file nor kill the signer. Not possible for a desktop install without root.
- (c) **A monotonic counter outside the user's files:** the OS key store record of `storage-encryption.md` 8.7.3 (1.0.0), or a TPM NV counter. It does not exist yet.

**Recommendation:** (a) for 1.0, stated as an accident check. (b) is documented, with a deployment example, as the hardening for server hosts, which hold the most money. Revisit when the 8.7.3 store record lands, which allows (c).

### 6.4 The signer's settings

`max_feerate`, `sweep_ceiling` and `sweep_index_cap` are "set by the program from its own policy, never by a request" (`signer.h`). In the process:

- they are sealed in `signer.gzs` at set-up, at the library's defaults;
- the program's `config` (0x0005) may only lower them, and only for the current signer life;
- raising one is done only on the signer's own settings page (7.1), after the passphrase is typed there;
- a compromised program, even one that kills the signer and provokes an unlock, therefore cannot raise a ceiling (revsp1a M-1).

### 6.5 Row 229: the signer re-holding the tree after a restart

Row 229 ([CRITICAL]; owner, 2026-12-08: "go with (a) for now", tentative; "revisited when S4 exists") asks this file to state option (a) and its limits.

- **(a) as built** (#181; `exit.md` 30, 911; `journal.md` 16-18):
  - The `exit_hold` journal record keeps the factory's build inputs (terms, funding outpoint). It is written when the check before funding passes.
  - At every start the program hands it back, and the signer rebuilds the INTERIM tree itself with its own key aggregation (`gz_sg_sweep_hold`).
  - It holds the tree only if the program's copy equals the rebuild byte for byte and participant 0 is its own factory key.
  - #243's TH-3 does the same for design-2 holds, from the saved proposals.
- **(a)'s limits:**
  - A program that withholds the record leaves the signer holding nothing: `host_sweep` and every bind answer `GZ_SG_E_NOT_YET` or `GZ_SG_E_SWEEP_TREE`. That fails closed and costs liveness only.
  - A program that hands a forged record gets either a tree whose transactions are not on chain, or a refusal. It cannot make the signer hold part of a real tree (`signer.md` 2.3).
  - The pin comes back from the journal (`exit_destination`), so a rolled-back journal can move it within `reported_mark + 20` and `sweep_index_cap` (`signer.md` 2.3's reported departure).
- **What S1-7 changes: option (b), a signer-side store.** Once built, each hold and its pin are sealed in `signer.gzs`, and the signer no longer needs the program at a start. The `exit_hold` record and the saved proposals stay in the journal for two jobs only: 7.5's migration and a restore. On a conflict between a sealed hold and a record the program hands back, the sealed hold wins and the signer reports the conflict.
- **This is the revisit row 229 asked for.** It is the owner's to confirm (D-s1design-23). Until S1-7 lands, (a) stays exactly as built.

## 7. Unlock, lock, restart

### 7.1 The unlock, and the signer's own page

The passphrase and the words never pass through the program (revsp1a M-1; the coordinator's fix-round instruction). The signer serves its own small page.

1. **Its listener.** Before installing seccomp, the signer itself creates a TCP socket bound to `127.0.0.1`, port 0, and listens with a backlog of 1. The program never holds a copy of that descriptor, so it cannot accept the browser's connection in the signer's place. The signer reports the port in `hello`'s reply (field `unlock_port` u16, after `clean_exit`).
2. **The token.** The program sends `unlock_begin` (0x0003) with the bytes of `keys.gzk` and `guard.gzg`, the role, the network and the restore flag. The signer returns a one-time 16-byte token.
3. **The frame.** The program's interface shows an iframe of `http://127.0.0.1:<port>/u/<token>`.
   - The page is the signer's: fixed bytes compiled in, a password field, and the label "Gazpacho signer".
   - Its headers: `Content-Security-Policy: default-src 'none'; style-src 'self'; form-action 'self'; frame-ancestors <the program's origin>`, `Cache-Control: no-store`, `Referrer-Policy: no-referrer`.
   - Being another origin, it cannot be read by the program's scripts.
4. **The request the signer accepts**, and nothing else (a fixed parser, fuzzed: `fuzz_sgp_page`):
   - one connection at a time; at most 4 KiB per request; read with a 10 s limit;
   - `GET` or `POST` of exactly `/u/<token>` with the current token, which is one-time and expires after 10 minutes;
   - `Host` exactly `127.0.0.1:<port>` (the DNS rebinding guard);
   - for `POST`, `Origin` exactly the signer's own origin and `Content-Type: application/x-www-form-urlencoded`, with the field `p` only.

   Anything else gets `400` and the connection is closed. The page is served only while an `unlock_begin` (or a 0x09xx page request) is open.
5. **The unlock.**
   - The signer runs Argon2id at the key file's parameters **in its own process**. Under seccomp it cannot `execve` the KDF helper; the helper's measures (no dumps, no ptrace) are the signer's own.
   - It derives MSK, opens `keys.gzk`, and keeps the seed and MSK in `sodium_malloc` memory while unlocked. MSK is needed for the per-file keys below.
   - It wipes the passphrase and the request buffer.
6. **The guard and the epoch.** It derives KG, opens `guard.gzg`, and reads the epoch list, the freeze and the counter **itself** (5.10 P-6). It checks that the role and network equal those sealed in `signer.gzs`.
7. **Its state.** It opens `signer.gzs`, replays it, and makes 6.3's checks. On a restore start, it grants the `C12` mask only once the program's restore batch has sealed a new epoch through `guard_seal`.
8. **The result.** The page answers "Unlocked; you can close this". `unlock_result` (0x0007) gives the program the public items and the keys that section 8 allows.

A wrong passphrase: the page says so, and `unlock_result` gives outcome 2. The program counts it in `attempts.gza`, whose delays stay the program's (`storage-encryption.md` 12.3). It refuses a new `unlock_begin` during a delay. A compromised program can skip the delays, but a same-user attacker can already test passphrases offline against `keys.gzk` (`storage-encryption.md` 3.3), so the delays guard against a local API caller, not against the program.

**The command line** (host servers): `gazpacho unlock` is a separate, short-lived process. It asks the running program's local API for a token, reads the passphrase from its own terminal, and posts it to the signer's port itself. The running program never sees it.

**Storage requests that need the seed or MSK** (CONTROL, 0x09xx). Their checks are `storage-encryption.md`'s, unchanged. The page-driven ones return a token for the signer's page, and their sealed results come back through 0x090B.

| # | Name | Request | Reply | Notes |
|---|---|---|---|---|
| 0x0901 | `file_keys` | `kind` u8 (1 journal KJ, 2 log KL, 3 mark file KH); `file_id` [16] | the key and its nonce key, [32] each | per-file keys from MSK (`storage-encryption.md` 4.4); any other kind is refused (revsp1b M1) |
| 0x0902 | `journal_header` | `file_id` [16] | the 185-byte journal header (5.3), with the recovery wrap made under KR and the header tag under KJ | KR never leaves (revsp1b H3); every new journal header comes from here |
| 0x0903 | `setup_begin` | — | `token` | the page shows the words and takes the new passphrase twice |
| 0x0904 | `restore_begin` | — | `token` | the page takes the words and a new passphrase |
| 0x0905 | `passphrase_change_begin` | — | `token` | the page takes the old and the new passphrase |
| 0x0906 | `fund_adopt` | as `signer.md` 2.3 | — | migration only (5.10 P-3, 7.5) |
| 0x0907 | `guard_seal` | the new guard contents | the sealed `guard.gzg` bytes | 5.10 P-6 |
| 0x0908 | `program_key` | `label` (bytes, at most 64) | [32] | `derive(KP, label, chain)` for a label on the signer's list. **The list is empty at S1:** no shipped code uses KP on `main`. Each label added later amends this note and section 8 |
| 0x0909 | `export` | `profile` u8; `export_id` [16] | the sealed export | BK, XR and EK stay in the signer |
| 0x090A | `show_words_begin` | — | `token` | behind the local API's fresh sign-in and confirmation; the words appear only on the signer's page |
| 0x090B | `storage_result` | — | `outcome` u8; the sealed files to write (`keys.gzk`, `guard.gzg`, `starts.gzs`, the first journal header) | after a page-driven request |
| 0x090C | `migrate` | the records of 7.5 | `counts` | once, while `signer.gzs` is empty (7.5) |

### 7.2 The program's states

| Program state | Signer process | The program holds |
|---|---|---|
| No wallet | running, locked; `setup_begin` and `restore_begin` allowed | nothing |
| Locked | running, locked | the KB subkeys only (the watcher, `exit.md` W1) |
| Unlocked | running, unlocked | the keys section 8 allows; public keys |
| Signer gone (7.4) | a new one, locked (or none after three deaths) | as Locked |

### 7.3 The lock and the idle lock's key wipe

Both locks fire only through `local-api.md` 4.10 IL-5: freeze, check, then drop or wait (#233, merged; the timer is on #235). A check-in holding pre-shared nonces counts as hold H1 (5.4, D-s1design-21). In the process, IL-5's "drop" step is:

1. The program finishes 8.7.4 rule 3 (the bundle, B10, the penalty file and the store record are current) and saves the activity entry, as IL-5 orders.
2. It sends `lock` (0x0004) on CONTROL, with reason 2 (idle) or 1 (manual).
3. The signer:
   - closes every gate and every round, wiping every secret nonce, the pre-shared ones included;
   - drops every channel's nonces (CN-9) and unbinds;
   - wipes the seed, MSK and every derived key;
   - `fdatasync`s its state, writes the clean-exit mark, and replies with the counts it wiped;
   - **exits**. Explicit wiping removes the secrets from memory, and exiting returns every page to the kernel, so a missed buffer does not outlive the lock (D-s1design-14).
4. The program wipes every key from section 8 except the KB subkeys, starts the watcher, and starts a fresh, locked signer process for the next unlock.

**IL-5's "nothing may release a secret between the last check and the drop"** holds: the program's freeze stops every caller before step 2, and the signer serves CONTROL first. A WORK request that arrives after `lock` gets `GZ_SG_E_NO_SEED`, or no answer at all if the process has exited, which is "signer gone" (7.4).

**Test (10.1 SP-4):** after `lock`:

- the old signer's pid no longer exists;
- `status` on the new signer says `seed_held = 0`;
- a memory scan of the program finds none of the test seed's secrets (SP-1).

### 7.4 When the signer goes away

Any of these means **"signer gone"**: EOF on either socket, a missed deadline (4.3), a malformed reply, or `SIGCHLD` for the signer's pid. Then, in order:

1. **Kill and reap.** The client sends `SIGKILL` to the signer's pid and calls `waitpid` on it, whatever the reason (revsp1a M-3, revsp1b L6). Only then may a new signer start, and the new one's `flock` (3.1) is the second guard.
2. Every client call returns `GZ_SG_E_SIGNER_GONE` (101, new; `GZ_SG_E_NOT_YET` is 100, and no branch or local clone uses 101, checked 2026-12-13), with outputs zeroed. An engine treats it as any refusal (`signer.md` 2.1: "A refusal is an outcome, never a node error").
3. The program enters the Locked state (7.2): the node stops and the watcher starts.
   - A death that followed `lock` or `shutdown` is a lock.
   - Any other death is **unexpected**. The person is told "Gazpacho's signer stopped unexpectedly. This can be a fault or a sign of a problem on this computer. Unlock only if you expect it", and the activity log gets the reason `signer_gone`.
   - The signer's page repeats that warning from the clean-exit mark (a hint, 1.3).
4. A round in progress ends as a restart ends it (`RULE:RESTART_ANSWERS_ABORT`). The secret nonces died with the process, which is the designer's line-406 point made safe.
5. A payment with a deadline (`local-api.md` 4.10 H3) is the restart case of IL-7: the person must unlock before the deadline, and the B10 deadline list already says so.
6. The program starts a fresh, locked signer. It never retries the failed request (4.3).

**Three unexpected deaths in ten minutes:** no more restarts until the person asks. That stops a loop where a hostile input kills the signer on every unlock.

### 7.5 Migration from a pre-S1 wallet, and restores

The first start under S1 finds an empty `signer.gzs` (revsp1a M-5).

1. The program sends `migrate` (0x090C) once, with the records the signer will keep from then on, read from its journal and guard:
   - seat keys;
   - per channel: `c`, own completed, other signed and txid, the last state's balances and HTLC set;
   - C10 records;
   - `exit_hold` records and the TH-1 proposals;
   - the pins and `payout_index` records;
   - the highest key index per epoch and branch;
   - the tower session numbers used.

   Held plans come through `fund_adopt` (0x0906).
2. The signer checks what it can check itself:
   - holds are rebuilt with all their checks;
   - payout scripts are derived from their indexes;
   - each key-index high-water mark is the larger of the record's and the guard's.

   It seals everything, writes a `migrated` record with the counts, and logs them.
3. `migrate` and `fund_adopt` are refused once `signer.gzs` holds any record but the head.

**Trust at migration.** That one start trusts the program's journal, exactly as today's library does at every start. It is the start of a program the person has just installed or upgraded. Test SP-16: a wallet with one open channel at commitment 5 and one hosted factory migrates; after it, `sign_other` for 5 with another txid is refused, and a second `migrate` is refused.

**Restores.** A restore starts a new epoch and a new `signer.gzs`. `migrate` runs once from the restored journal, and the `C12` mask is granted (7.1 step 7). The restored signer's guards cover the new epoch from then on. The old epoch's channels are reached only through 0x0616 and 0x0617, under `keys.md` 12.2's rules.

## 8. What may remain in the program process

The process-separation test (10.1 SP-1) scans the program for every **forbidden** item and allows only these, each with its reason (the full key list of revsp1b M1):

| Item | Why it may stay | Rule |
|---|---|---|
| KJ, KL, KH and their nonce keys, per `file_id` (0x0901) | symmetric file keys derived one way from MSK; none seals MSK, the seed or the words | `storage-encryption.md` 4.4 |
| KC, KM, KN and their nonce keys (`unlock_result`) | the start counter and the change and receive marks; symmetric, derived one way from the seed; none seals a secret. The receive mark stays the program's word for the INTERIM sweep's D38 fallback [MILESTONE-ONLY] (D-s1design-13) | 4.4, 10.3 to 10.5 |
| The KB subkeys: KWB, KWP, KWL, KA, KDG, KDS | KB is the OS store's key, not the seed's, and the locked watcher needs them | 4.4, 8.1 |
| `dpk`, the diagnostics public key (`unlock_result`) | public; `dsk` stays in the signer | `diagnostics.md` 9.2 |
| `program_key` outputs (0x0908) | none at S1 (the label list is empty) | 7.1 |
| BOLT 8 ephemeral keys, transport cipher keys | session secrets, one connection each | `signer.md` 2.1 |
| The payer's onion session key and its blinded keys | one payment, drawn fresh from the random port, never journalled; it signs nothing and identifies nobody | named exception (D-s1design-10), closing the "fate at S4" note of the SL2 onion block in `tools/signer-boundary-allowed.txt` |
| The host's random per-commitment secrets (CH-OP-3) | the host journals them and reveals each at revocation. Before revocation, a leaked secret lets the member, who holds its own revocation basepoint secret, take the host's `to_local` of that state if the host publishes it: the host's own money, at risk only from the host's own program | `signer_channel.h`; D-s1design-22 |
| The member's per-commitment secret n after `member_secret` | sent to the host at once; it revokes, it does not sign | CN-13, B4a2 |
| Payment preimages and payment secrets | payment data, not keys | `payment.md` |
| `backup_root` (D-s1design-8 (a)) | a symmetric read capability; "never a signing key" (`keys.md` 13 on #196) | D-s1design-8 |
| Test builds: `program/sweep.c`, `program/chan_signer.c`, `program/keys_standin.c` | never shipped (`program_release_build`) | test only |

**Never in the program,** each on SP-1's scan list:

- the passphrase and the words (they go to the signer's page only, 7.1);
- the seed, PK, KW, KD, KS, KBK, MSK, KR, KG, KP (and every label not on 0x0908's list), BK, XR, EK, KX, `dsk` and KSS;
- any BIP 32 master or intermediate node;
- the host long-term key; any contribution, factory, process, channel basepoint, revocation basepoint, node, wallet BIP 86 or tower session key;
- any secret nonce.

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
  - In the program process, (b) as now. After S1 the program holds no long-term secret key, but it still does secret-key arithmetic: the BOLT 8 ephemeral ECDH and the onion's session-key steps (`core/onion/onion.c`, `secp256k1_ec_seckey_tweak_mul`). For each of these, 0 is a refusal its caller already handles, and its key is one-time. (b) is therefore safe there too (revsp1a N-1, revsp1b L5).
  - **The library owns its context in both link modes.** `gz_signer_init` makes, randomises and installs its own context with the counted callback, instead of taking `gz_sg_config_t.secp` from the program. That way R170-2's flag holds in the in-process release build until "S1 lands" as well as in the process.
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

The tests assert outcomes (amounts, txids, who can spend), not only that a defence fired.

- **SP-1, the process-separation test** (the plan's "the program's memory holds no key after any round").
  - **The run:** regtest, end to end, with the test words, on one host and two members: lobby, ready, the signing round, funding, a channel open, payments both ways, a revocation, a forced penalty, the host's INTERIM sweep, then the idle lock.
  - **The scan:** at six points (after the round, after commitment 0, after a payment, after the penalty, after the sweep, after the lock), the harness reads the whole memory of each **program** process. It searches for every item of section 8's "never" list, raw, byte-reversed and in hex.
  - **The secret list** comes from two independent sources that must agree:
    - the signer's test-build `--test-secrets-out` stream (`diagnostics.md` 9's writer, extended to the signer process);
    - `tools/keys-vectors.py` from the test words: the seed, MSK, KR, KG, KP and every secret key the run derived (host, contribution, factory, process, channel basepoints, revocation basepoints, node, wallet, tower session).
  - **The passphrase** is also searched for, after the unlock and after each point.
  - **Test-build differences:** the program runs with `PR_SET_DUMPABLE` left at 1 (the only difference), and the scanner runs as the same user.
  - **Positive control:** the same scan of the signer process (test build, dumpable) finds the factory key during the round. Without it, a scanner that finds nothing proves nothing.
  - **Outcomes asserted alongside:**
    - the funding txid;
    - every member's channel balance to the satoshi after the payments;
    - the penalty paying the member's pinned `payout_script` the swept amount less its fee;
    - the sweep paying the host's receive index.
- **SP-2, masks.**
  - A WORK request on CONTROL and a CONTROL request on WORK: `GZ_SG_E_KIND`, the body not decoded (a body that would crash the decoder is used), and `refused_by_mask` incremented.
  - 0x0616 before a restore start: `GZ_SG_E_KIND`.
- **SP-3, signer gone.**
  - **The seven points:** the signer killed with `SIGKILL`
    - mid-round, after nonces;
    - mid-channel update, after `sign_other`;
    - after `ch_complete`'s guard record is synced and before its reply (revsp1b M5);
    - mid-funding, after `fund_plan`;
    - mid-unlock;
    - mid-lock;
    - and, through a test hook, stalled past its deadline (revsp1a M-3).
  - **Each time:**
    - the program is Locked within 1 s;
    - exactly one signer process exists afterwards (the stalled one is reaped);
    - every call answers `GZ_SG_E_SIGNER_GONE`;
    - the round ends with `round_abort` (reason restart);
    - no commitment number is signed twice after the next unlock;
    - after the unlock the channel balances are the same to the satoshi.
  - **At the `ch_complete` point:** the repeat after the unlock returns the same signature and txid (4.2), and the latest commitment is broadcast and confirms in the regtest run.
- **SP-4, lock.** As 7.3's test.
- **SP-5, rollback (an accident check, 6.3).** `signer.gzs` is replaced by an older copy between two runs while the journal is current. The start refuses with "the signer's file is older than the journal", and no signature is made. A comment in the test states that a deliberate rollback of both files passes, which is the limit of 1.3.
- **SP-6, no second commitment after a journal rollback.** The program's journal is rolled back by one update (test fault) while `signer.gzs` is current. The program asks for `sign_other` of an `n` the signer has already signed with another txid. The signer refuses with `GZ_SG_E_NUMBER`, and no signature leaves.
- **SP-7, seccomp.** As 3.3's test (`SIGSYS`), and every request type runs under the filter in process mode.
- **SP-8, tower (with B0-6).**
  - The session key never appears in the program's memory or journal (an SP-1 style scan).
  - A tower kind (6 to 8) under a session number is refused with `GZ_SG_E_KIND`.
  - Two signatures of one preimage differ and both verify (K20).
  - After a restore with a new epoch, `t` = 0 gives a different public key.
  - WT-T11 still passes.
- **SP-9, C12's boundary.** Every channel request at an earlier epoch is refused (`GZ_SG_E_EPOCH`), except 0x0616 and 0x0617 under the `C12` mask. Run with the check removed, the same test shows an old-epoch key derived (`keys.md` 12.5).
- **SP-10 to SP-15,** the checks of 5.10:
  - SP-10: the C1 rebuild;
  - SP-11: record decoding;
  - SP-12: funding bound to a round, and `fund_adopt` limited;
  - SP-13: the payout pin;
  - SP-14: the HTLC rule;
  - SP-15: the guard and the key index. A reused `key_index` cannot even be asked for, and the allocator's high-water mark survives a journal rollback within one signer life.
- **SP-16, migration** (7.5).
- **SP-17, the unlock page.** The page's parser refuses each of these with `400`, no Argon2id run and the token unchanged:
  - a wrong `Host`;
  - a wrong `Origin`;
  - a used or expired token;
  - a body over 4 KiB;
  - a second field.

  A correct `POST` unlocks. The program's memory (SP-1's scan) never holds the passphrase. A program that tries to `accept` on the listener has no descriptor to accept on.
- **R170-1 to R170-3,** section 9.

### 10.2 Existing tests, both ways

- **The unit tests.** Every test that drives `signer.h` (`signer/tests/test_signer*.c`, `tests/channel`, `tests/signing`, `tests/program/test_exitport.c`, `test_wport.c`) is built twice in CI: against `gazpacho_signer` and against `gazpacho_signer_client` with a signer process.
- **The regtest suites** (`tests/regtest/*`, `signer/tests/sweep_regtest.py`) run in process mode in the merge queue. Their asserted amounts and txids must be identical in both modes.
- **Changed interfaces.** Where 5.10 changes an interface (`payout_index` for `payout_script`, `slot_add` without `key_index`), both modes take the new shape.

### 10.3 Fuzzing and the boundary check

- **Fuzz targets,** run nightly in `deep-checks.yml`, not per PR:
  - `fuzz_sgp_server`: the frame and body decoder of every request type, seeded from the round-trip corpus (`fuzz/corpus/sgp/`);
  - `fuzz_sgp_client`: the reply decoder;
  - `fuzz_sgp_page`: the unlock page's request parser.
- **`tools/check-signer-boundary.sh --fail`** at S1-8: the allow list holds only the test targets, by name, and section 8's onion exception, written in the script with its reason.
- **A link check.** The S1-8 piece splits the binary into a `--gz-signer` translation unit set (`program/signer_main.c` plus the `gazpacho_signer` library) and the rest. In the release build, a symbol check on the object files of the rest finds none of `tools/signer-only-symbols.txt`. That check is the boundary.

### 10.4 Mutants (the changed lines' kind, listed in `signer/tests/mutants.txt`)

| Mutant | The test that must fail |
|---|---|
| `sgp-mask-skip` | SP-2 |
| `sgp-len-trust` | `fuzz_sgp_server`, and a unit test with a short body |
| `sgp-id-not-checked` | a duplicated frame, 4.1 |
| `sg-state-before-sign` (the guard record written after the signature) | SP-6, with a kill between |
| `sg-result-not-saved` | SP-3's `ch_complete` point |
| `sg-incarnation-from-caller` | SP-6 |
| `sg-lock-no-exit` | SP-4 |
| `client-no-reap` | SP-3's stalled point |
| `sg-no-flock` | SP-3's stalled point |
| `sg-illegal-flag-ignored` | R170-2 |
| `tw-session-tower-kind`, `tw-fixed-aux` | SP-8 |
| `client-retry` (a client that retries after a deadline) | SP-3 |
| `sg-c1-skip` | SP-10 |
| `sg-env-decode-skip` | SP-11 |
| `sg-fund-any-script` | SP-12 |
| `sg-adopt-any-time` | SP-12 |
| `sg-payout-from-caller` | SP-13 |
| `sg-htlc-rule-skip` | SP-14 |
| `sg-guard-rollback` | SP-15 |
| `sg-key-index-from-caller` | SP-15 |
| `sg-old-epoch-any` | SP-9 |
| `sg-migrate-twice` | SP-16 |
| `page-host-unchecked` | SP-17 |
| `page-token-reuse` | SP-17 |

## 11. The pieces and the estimate (for review)

Plan draft 5 gives 22-33 days for S1, of which 2-3 are this file, "re-estimated at the review". Draft 1 re-estimated 27-38 days, because the library is not finished (section 2, finding 1). **This draft re-estimates 45-63 days.** It adds work both reviews found missing:

- the checks of 5.10 (revsp1a H-1, M-5; revsp1b H1, H2, M4, M6);
- the storage split and the per-file key requests (revsp1b M1, H3);
- the signer's own unlock page (the coordinator's fix-round instruction);
- repeatable results (revsp1b M5);
- migration (revsp1a M-5).

Days are build-server working days of one builder, gates included, reviews not.

| Piece | What | Days | Depends on |
|---|---|---|---|
| S1-0 | Row 170: R170-1 on `main`; the library's own context and flag in both link modes; R170-2, R170-3 | 0.5-1 | — |
| (B0-6) | The tower message of 5.9 on #196 | (3-5, B0-6's own) | 5.9, reviewed |
| S1-1 | Library, part 1 (`signer.md` S4): <ul><li>the derivation layer (`program/keys.c` into `signer/`);</li><li>gates and seat keys; `slot_add` allocating `key_index`;</li><li>envelopes, terms, binding;</li><li>ECDH with the PROCESS key kind;</li><li>`account_xpub`, `process_pub`;</li><li>`port_sign`, `port_secret`, `gzp_net_sign` and `noise.c`'s static key gone;</li><li>the slot prefix renamed (D-s1design-12)</li></ul> | 4-6 | — |
| S1-2 | Library, part 2 (S4): <ul><li>`round_open`, `nonce`, `partial`, `round_close`;</li><li>K20's save and resend of the host's `round_tier_result` and `round_abort`;</li><li>`core/signing`'s key hook and `signslot.c`'s key pairs gone;</li><li>`signing-allowed-calls.txt` shrinks</li></ul> | 5-7 | S1-1; ordered before Slice 2b's engine rewrite (D-s1design-24) |
| S1-3 | Library, part 3 (S5): the funding wallet over `gz_sg_fund_*`, with 5.10 P-3's binding to a round; `program/wport.c` becomes a thin port | 3-5 | S1-1, S1-2 |
| S1-4 | The codec: <ul><li>`sgp_table.h`, frames, ids;</li><li>every request and reply;</li><li>`sgp_def.c` and the other canonical encodings, the computed frame limit;</li><li>round-trip tests and the fuzz targets</li></ul> | 4-5 | — (the header exists) |
| S1-5 | The process: <ul><li>spawn, `flock`, kill and reap;</li><li>hardening and seccomp;</li><li>the server loop and the client library;</li><li>deadlines and "signer gone";</li><li>the 4.3 measurement</li></ul> | 4-5 | S1-4 |
| S1-6 | Storage in the signer: <ul><li>split `gz_sc_vault_t`, which today holds the seed and MSK in the program (`ports/storage/crypto/sc_journal.c:27-35`);</li><li>`file_keys`, `journal_header`, `guard_seal`, `program_key`, `export`;</li><li>set-up, restore, passphrase change and show words driven by tokens;</li><li>`lock` and IL-5's drop over CONTROL (with #235)</li></ul> | 6-8 | S1-5 |
| S1-7 | The signer's state: <ul><li>`signer.gzs`, KSS, the head, records and chain;</li><li>the save-before-sign order and repeatable results;</li><li>compaction on descriptor 7;</li><li>the cross-check;</li><li>held trees, pins, channel numbers and states, incarnation, `c`, key index, C10, plans and `t` moved in;</li><li>row 229's (b)</li></ul> | 4-6 | S1-5, S1-2 |
| S1-8 | SP-1 to SP-17, both-ways CI, `--fail`, the link check, the mutants of 10.4; the release build switched to the client | 3-4 | all |
| S1-9 | 5.10 P-1 and P-2: the C1 rebuild in `round_open` for both roles, with the TH-1 builder; record decoding for the kinds that commit a party | 5-7 | S1-2; #243's TH-1 code (SL2-B9 B9-3) |
| S1-10 | 5.10 P-4 and P-5: the payout pin and the HTLC rule; P-6's key index and guard checks | 2-3 | S1-7 |
| S1-11 | The signer's unlock page: the listener, the fixed parser and page, tokens, the command-line `gazpacho unlock`, `fuzz_sgp_page`, SP-17 | 3-4 | S1-5, S1-6 |
| S1-12 | Migration (7.5): `migrate`, `fund_adopt` limited, SP-16 | 1-2 | S1-7 |
| **Total** | | **45-63** | |

- **Calendar.**
  - **With three builders from 2027-01-11:**
    - track A, the library and its policy (S1-0, S1-1, S1-2, S1-3, S1-9): 17.5-26 days;
    - track B, the process, storage and page (S1-4, S1-5, S1-6, S1-11): 17-22 days;
    - track C, state, policy and migration (S1-7, S1-10, S1-12): 7-11 days, after S1-5.

    The critical path is track A, then S1-8: 21-30 days. "S1 lands" falls around 2027-02-09 to 2027-02-22, plus review rounds, inside the 2027-04-10 checkpoint.
  - **With two builders:** about 23-32 days each, with stalls on the dependencies. That is about 2027-02-22 to 2027-03-26 with review rounds, which keeps two to six weeks of margin.
  - **With one builder:** 45-63 days, about 2027-03-15 to 2027-04-07, with no margin. **At least two builders are needed** to hold the checkpoint.
- **What would move it:**
  - Slice 2b (#246, `SIGNING-64.md`; 2027-01-31 → 02-23) rewrites `core/signing` (a sparse slot pool, 65 participants, 512 items), the code S1-2 changes. The order chosen is S1-2 first (D-s1design-24); if 2b starts first, S1-2 moves after 02-23 and the critical path grows by about three weeks.
  - #243's TH-1 code, which S1-9 builds on.
  - #241 and #215, if they change the round items.
  - Seccomp surprises from OpenSSL or libsodium inside the signer (the S1-5 measurement).
  - The storage edge cases in S1-6: the start rule, restore markers, guard merges.
- **Delivery.** Plan rule: one PR with one commit per piece. At 45-63 days that PR would be too large to review. **Recommendation:** four PRs, with the coordinator's agreement, each SAFE with two reviews (D-s1design-16):
  1. S1-0 to S1-3 and S1-9;
  2. S1-4, S1-5, S1-6 and S1-11;
  3. S1-7, S1-10 and S1-12;
  4. S1-8.

## 12. Decisions

Each line is in the register's form. IDs are D-s1design-n. Lines changed in fix round 1 say so.

- `[DEVIATION] D-s1design-1 A signer process, unlike SuperScalar's in-process key pairs — designer: silent on process separation (1242/1, 1143/1, /16, /26); SuperScalar: participants' secp256k1_keypair in the factory struct (factory.h:356) — options: keep keys in-process (as upstream); a separate process — choice: a separate process, as the owner decided (PLAN.md "Idle lock" row: "a separate signer process, before 1.0.0") and plan draft 5 Track S S1 require; it changes nothing on the wire — revisit never.`
- `[OPTIONS] D-s1design-2 The tower session key: derived, not imported — #196: a random session key kept in the journal and imported (gz_sg_tw_key_import); signer.md D1: no other code holds a key — options: (a) import as on #196; (b) derived at m/254315617'/net'/9'/epoch'/t', the program journals t and the public key; (c) random, kept in the signer's own state — choice: (b), because the journal holds no secret, the library and process interfaces are the same, it needs no signer state before S1-7, and the epoch keeps watchtower.md's "a restore cannot extend old blobs"; t's reuse after a journal rollback before S1-7 costs privacy only (5.9) — revisit if a tower must accept a session across a restore.`
- `[DEVIATION] D-s1design-3 Two sockets, not one per client part — signer.md 10: a socketpair per client part, each with a capability mask — options: one per engine; one; two (CONTROL, WORK) — choice: two, with the mask table kept in code, because inside one program process every socket is reachable and per-engine masks stop only confused-deputy bugs, which the table still stops — revisit when any part (the transport) moves to its own process.`
- `[DEVIATION] D-s1design-4 No mlockall in the signer — signer.md 10: mlockall(MCL_CURRENT | MCL_FUTURE) — options: mlockall and a raised RLIMIT_MEMLOCK; sodium_malloc for secrets only — choice: sodium_malloc only, because the unlock's 256 MiB Argon2id cannot be locked under the default 8 MiB limit, and the secrets are what must not reach swap — revisit if the KDF moves out of the signer.`
- `[DEVIATION] D-s1design-5 A fixed-layout codec, not the TLV record writer — signer.md 10: "typed TLV messages written with the project's own record writer" — options: TLV; fixed layout from one table — choice: fixed layout, one valid encoding per request and nothing unknown to skip — revisit never.`
- `[OPTIONS] D-s1design-6 (changed in fix round 1) The passphrase and the words go to the signer's own page, never through the program — signer.md 10: "To be confirmed when the program's unlock path is final"; draft 1 sent them through the program (revsp1a M-1) — options: (a) through the program, wiped after; (b) a page served by the signer on a loopback listener it makes itself before seccomp, framed by the program's interface, another origin, with a one-time token and Host and Origin checks; (c) a native password prompt — choice: (b), so neither a memory disclosure nor a compromised program sees the passphrase, and killing the signer gains the program no passphrase; the residual is phishing (a fake field in the program's own page), stated in 1.3; the cost is a small fixed HTTP parser in the signer, fuzzed — revisit with a native desktop shell, which allows (c).`
- `[OPTIONS] D-s1design-7 (changed in fix round 1) Rollback of the signer's own file across a restart — VLS: the signer keeps state the node cannot roll back — options: (a) same user, a hash chain head and guard counter cross-checked with the program's journal; (b) a separate OS user on server hosts; (c) a monotonic counter in the OS key store or a TPM — choice: (a), stated as an accident check only (a compromised program rolls back its journal and the guard with it), so 1.2's guards hold within one signer life; (b) documented for server hosts — revisit when the storage 8.7.3 store record lands.`
- `[OPTIONS] D-s1design-8 backup_root leaves the signer — #196 keys.md 13: never a signing key, derived when needed — options: (a) the signer returns backup_root (0x0803) and the program derives locators and blob keys; (b) the signer derives each locator and key itself (one request per blob) — choice: (a), a symmetric read capability that signs nothing and cannot move coins (invariant T); (b) costs many requests for no money protected — revisit if reading backups becomes a privacy concern the owner ranks above this.`
- `[OPTIONS] D-s1design-9 The tower service's own key stays in its process — WT-8: the member's key must sign through signer/ — options: the tower service runs a signer process too; it keeps its key in sodium_malloc memory in its own process — choice: the latter; the service holds no seed and no coins, and its key's theft is caught by the member's random check challenge (watchtower.md 6) unless the thief also stores the blobs, which makes it a tower — revisit if the tower service gains a wallet.`
- `[OPTIONS] D-s1design-10 The payer's onion session key stays in the program — tools/signer-boundary-allowed.txt, SL2 onion block: "S4's design writes a named exception … or moves it into signer/" — options: move the three key steps into the signer; a named exception — choice: the exception; a one-time key from the random port, never journalled, that identifies nobody and signs nothing — revisit if onions become reusable (route blinding with a long-term key).`
- `[UNCLEAR] D-s1design-11 The member's process key has no key kind for ECDH — signer.md 2.3: ECDH with HOST or CONTRIBUTION; keys.md 1: the member's transport key is the process key at 3'/k' — options: map it to CONTRIBUTION; add GZ_SG_KEY_PROCESS (5) — choice: add it, ECDH only, in S1-1 — revisit never.`
- `[UNCLEAR] D-s1design-12 gz_sg_ is both the signer and core/node's signing slot — options: keep both; rename the slot to gz_ss_ — choice: rename in S1-1, with the removal of gz_sg_keys — revisit never.`
- `[OPTIONS] D-s1design-13 D38's reported mark under S1 — signer.md 2.3: the fallback goes "when the signer stage reads storage" — options: the signer keeps the receive mark in its own state; keep D38 — choice: keep D38 for the INTERIM sweep [MILESTONE-ONLY], which goes with INTERIM trees, bounded by the signer's sweep_index_cap and the pin; the design-2 recovery's operations (0x0Bxx) take their destination from the signer's own state — revisit at the design-2 recovery's design.`
- `[OPTIONS] D-s1design-14 The signer exits at every lock — options: wipe and stay up; wipe and exit — choice: wipe and exit, so that a missed buffer does not outlive the lock; the cost is one process start per unlock, and pre-shared nonces are protected by the H1 hold (D-s1design-21) — revisit never.`
- `[OPTIONS] D-s1design-15 Row 170, the illegal callback — designer: silent; SuperScalar: the caller's context — options: (a) abort everywhere; (b) log and return 0 everywhere; (c) in the signer library (both link modes), a counted callback with a per-request flag that refuses and wipes the request's nonces; in the program, (b); in the tools, (a) — choice: (c), fail closed for the request without a denial of service that locks the wallet — revisit at each secp256k1-zkp pin change.`
- `[OPTIONS] D-s1design-16 (changed in fix round 1) Delivery as four PRs, not one — plan: one PR with one commit per piece — options: one PR of thirteen pieces; four PRs by track — choice: four, on the coordinator's agreement, because a 45-63-day PR cannot get a 30-45-minute quick read — revisit if the coordinator prefers otherwise.`
- `[OPTIONS] D-s1design-17 (changed in fix round 1) The estimate includes signer.md S4, S5 and the checks of signer.md 10 — plan draft 5: 22-33 days — options: count them inside S1 (45-63); count S4/S5 separately (S1 itself about 34-47) — choice: inside, because S1's outcome ("the program never holds signing keys", and no money-moving signature for a compromised program) cannot be reached without them — revisit at the two reviews.`
- `[OPTIONS] D-s1design-18 (new) Payments and sends the program starts — VLS: velocity limits and approved destinations — options: no limit (the signer cannot tell a wanted payment); a spending cap the signer enforces, raised only on its own page; a per-payment approval on the signer's page — choice: for S1, no limit on Lightning payments, stated in 1.3, with P-5's HTLC rule stopping unbalanced transfers; every future on-chain send (0x0Axx) needs a destination approved on the signer's page — revisit at the balance gate, before any member balance above UNPROTECTED_MAX relies on S1, with the cap as the first option.`
- `[DEVIATION] D-s1design-19 (new) The signer allocates lobby key indexes — contract-v2.md 13 and journal.md 8.3: the node allocates the pair and saves it with the guard; designer 1242/1:412: new keys at each timeout tree — options: the node allocates and the signer refuses an index at or below its mark; the signer allocates — choice: the signer allocates, and the node saves what it returns in the same batch as before, so no request can name an index — revisit never.`
- `[UNCLEAR] D-s1design-20 (new) Linux only for S1 — signer.md 10: "On platforms without seccomp it runs with the other measures" — options: a reduced macOS mode; Linux only — choice: Linux only, because macOS lacks prctl, seccomp and AF_UNIX SOCK_SEQPACKET and CI has no macOS job — revisit when macOS becomes a target.`
- `[UNCLEAR] D-s1design-21 (new) Pre-shared nonces and the idle lock — LADDERING-DESIGN 8.2: secret nonces in memory through a check-in window; local-api.md 4.10: H1 holds the lock for a signing round — options: a check-in counts as H1 until its window closes; the lock wipes them and the member is removed from the window — choice: count it as H1 (recommended); 4a's spec decides — revisit at 4a's spec.`
- `[OPTIONS] D-s1design-22 (new) The host's per-commitment secrets stay in the program — CH-OP-3: random, journalled by the host; keys.md 12.2: the host's mirror needs them after a restore — options: keep them in the program; keep them in signer.gzs and reveal each only once n + 1 is completed — choice: keep them in the program; a leaked secret risks only the host's own to_local, signer.gzs is not in backups, and the restore mirror reads the journal — revisit if a host asks for it.`
- `[CRITICAL] D-s1design-23 (new) Row 229 under S1 — owner 2026-12-08: "go with (a) for now" (tentative), "revisited when S4 exists" — options: (a) the journal's exit_hold and proposals handed back at every start; (b) holds sealed in signer.gzs; (c) refuse after restart — choice: (a) exactly as built until S1-7, then (b), with (a)'s records kept for migration and restores; the sealed hold wins on a conflict — revisit: the owner's answer to this line.`
- `[OPTIONS] D-s1design-24 (new) S1-2 against Slice 2b's engine rewrite — #246 SIGNING-64.md: core/signing rewritten 2027-01-31 → 02-23 — options: S1-2 first, 2b builds on the signer's round operations; 2b first, S1-2 after; one combined change — choice: S1-2 first (about 01-11 → 01-22), with the round operations' bounds taken from the constants 2b raises — revisit if 2b starts before S1-2 lands.`
- `[OPTIONS] D-s1design-25 (new) The checks of signer.md 10 kept and widened — signer.md 10: the member's C1 rebuild, record decoding, destination allowlists for exits and penalties; draft 1 dropped them (revsp1a H-1, revsp1b H1) — options: defer them with a [DEVIATION]; keep them in S1; keep them and add funding bound to a round (P-3), the HTLC rule (P-5) and the host's own rebuild — choice: the last, because each closes a path by which a compromised program moves money — revisit never.`
- `[UNCLEAR] D-s1design-26 (new) DeterministicSign's rand — LADDERING-DESIGN 8.3: rand omitted, "Kept [I] until BIP 327 is quoted first-hand"; K20: fresh randomness — options: omitted; fresh — choice: none here; 0x0205 is reserved with its last-signer check and no rand field, and 4a's spec decides — revisit at 4a's spec.`

## 13. Changes

- Draft 1 (2026-12-12): first draft, for plan draft 5 Track S S1. The tower message (5.9) is fixed for B0-6.
- **Draft 2 (2026-12-13), fix round 1** after revsp1a and revsp1b (both NACK):
  - **The checks of `signer.md` 10 are kept** (new 5.10; revsp1a H-1, revsp1b H1, H2):
    - P-1, the C1 rebuild for members (and the host's own rebuild);
    - P-2, record decoding;
    - P-3, host funding only to a round the signer opened, and `fund_adopt` limited to migration;
    - P-4, penalties, sweeps and claims only to the pinned `payout_script` or the signer's receive chain;
    - P-5, the HTLC rule;
    - P-6, the guard and the epoch.
    - Tests SP-10 to SP-15, with their mutants.
  - **The threat model (1.2, 1.3):**
    - the passphrase and the words go to the signer's own unlock page, never through the program (7.1; D-s1design-6);
    - killing the signer gains the program no passphrase and no raised ceiling (`config` may only lower, 6.4);
    - the rollback check is stated as an accident check only, so the guards hold within one signer life (6.3; D-s1design-7);
    - payments and the ECDH oracles are listed as limits (revsp1a M-1, revsp1b M4, L1, L7).
  - **Storage keys:**
    - KR never leaves the signer, and journal headers come from `journal_header` (revsp1b H3);
    - the full key list is in section 8: per-file KJ, KL, KH; KC, KM, KN; the KB subkeys; `dpk`; no KG, KP, `dsk` or MSK (revsp1b M1);
    - `account_xpub` and `process_pub` are added.
  - **The guard and the indexes:** guard writes go through `guard_seal` with KG kept in the signer, and the signer allocates lobby key indexes (5.3, 5.10 P-6; revsp1a M-2; D-s1design-19).
  - **One signer at a time:** kill and reap on any "signer gone", plus `flock` on the state file (revsp1a M-3, revsp1b L6).
  - **Plan items:**
    - row 229 (6.5; D-s1design-23);
    - `DeterministicSign`, pre-shared nonces, #243's tree hold and key handover, reserved with their checks (5.4; D-s1design-21, D-s1design-26);
    - the specified channel operations and C12's two exceptions, reserved with a `C12` mask (5.8, SP-9) (revsp1a M-4, revsp1b M2, M3).
  - **Repeatable results** for a reply lost after its guard record (4.2; revsp1b M5).
  - **Migration and restores** (7.5, SP-16).
  - **The estimate** is now 45-63 days, and Slice 2b is ordered against S1-2 (section 11; revsp1a M-5, revsp1b M6; D-s1design-17, D-s1design-24).
  - **Lows and nits:**
    - `hello` checks nothing sealed, and `compact_due` is in `unlock_result`;
    - compaction uses descriptor 7;
    - the seccomp list adds `sendto`, `recvfrom` and `mremap`, with a positive test;
    - the frame limit is computed from the table;
    - the signer refuses a non-increasing id;
    - `t`'s reuse before S1-7 is stated in 5.9;
    - piece numbers are consistent;
    - the platform is Linux only;
    - section 9's reason is corrected, and the library owns its context in both link modes;
    - KS is renamed KSS;
    - the 5.1 contradiction is removed;
    - the 1242/1 citation is lines 410-412.
  - **5.9 (the tower message) is unchanged** except for that one limit, and can be fixed for B0-6 on its own.
