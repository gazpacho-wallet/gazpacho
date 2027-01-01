# The separate signer process (Track S, S1)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Design note, **draft 5 with fix rounds 1 and 2, 2026-12-17: ready to build, creation checks first.** Section 13 lists the changes.

**Status.**
- Draft 4 (`3aaaa930`) was ACKed by both reviews in their round 4, revsp1a and revsp1b. Every High and Medium of rounds 1 to 3 is fixed or reduced to a stated limit. The two reviews left eight Lows and a nit, none blocking.
- Draft 5 fixes all of them (section 13). It brings the note up to date with `main` and adds the work the owner's ten-step plan of 2026-12-17 asks for in step P-6:
  - the creation checks first, in a real separate process, before any signet member holds a balance (section 11.1);
  - a per-check account of C1 to C11 (5.11);
  - both tree shapes (5.12);
  - crash, restart, upgrade, the locked wallet and the other platforms (7.7);
  - an attack by a fully compromised program while the signer is alive (1.4).
- **Fix round 1** answers revsgna (NACK: M1 to M4, Lows) and revsgnb (NACK: H1 to H3, Mediums, Lows): the claims say only what is true (1.2 to 1.4); the separated mode runs the program as its own OS user with `keys.gzk` kept by the signer service (3.4); forwarding exposure clears only on the signer's page, and from S1-14 only out of a factory with a burial proof (P-7); penalties no longer depend on the program asking (P-4b, S1-15); P-6 closes only when A3 and A4 have merged; the estimate adds up (11.2); and D-signerspec-10 is one neutral question to the owner.
- **Fix round 2** answers both re-checks (revsgna R1-M1, Lows; revsgnb R1-H1, R1-M1, Lows): the signer's page (S1-11) comes first in S1-B; the host's exposure clears only on the page until the host's own penalties and receipt gate (new S1-16); the owner question states each option's true content and days; A1b leaves S1-A, with cooperative closes refused until it merges; the slice without A4 is withdrawn; 1.4 gains its missing rows; and 1.5 gives the owner a plain table, slice by slice.
- It needs verify-only re-checks of the changes by the same two reviews, and then the coordinator's record that it is accepted.

It is Track S part S1 of plan draft 5 (G34, RG7), which the owner adopted on 2026-12-12, and step P-6 and gate (a) of `docs/ROADMAP-1.0.md` 4.2 and 6.1 (PR #294, open). The note changes no code. Paths and names refer to `main` at `9d67a820` (Merge #285). The pull requests that draft 4 cited as open have since merged: #184 and #196 (the tower), #235 (the idle lock), #241 (lobby keys), #243 (the SL2-B9 spec), #246 (Slice 2b's spec), #259 and #282 (the signer's tree hold, `signer/hold.c`), and #267 (B0-6, the tower message of 5.9). Still open: #295 (`docs/notes/solo-leaf.md`, the solo leaf) and #301 (spare rule 1 in code). Section 5.12 covers both.

**What plan draft 5 asks of this file:**

- **Track S, S1:**
  - the IPC message set (sections 4 and 5);
  - every existing signing operation listed: funding adopt, MuSig2 rounds, channel signing and penalties, the tower (#184, #196 `signer_tower`), sweeps, and the idle lock's key wipe (section 2);
  - an estimate for the reviews to check (section 11);
  - row 170, the libsecp256k1 illegal callback, decided with its options (section 9).
- **Row 229:** state option (a) and its limits (section 6.5).
- **Slice 4a:** BIP 327 `DeterministicSign` and the pre-shared nonces "written to the S1 message set" (section 5.4).

- **Step P-6 (owner, 2026-12-17):** the separate signer repeats the factory-creation checks itself before any signet member holds a balance. Slice S1-A removes MT-69 and MT-70, and P-6 is met only when its A3 and A4 have merged (section 11.1).

**The tower-signing message** (section 5.9) was fixed first and is built: B0-6 merged as #267. 5.9 is unchanged since draft 1 apart from one stated limit (L-6). The tower identity that S1-7 needs comes as a separate request, 0x0804, outside 5.9 (section 5.1). The "S1 lands" checkpoint is 2027-04-10 at the latest. Slices 4b and 6a wait for it. **The creation slice S1-A comes before it, ahead of any signet balance (11.1).**

This note builds on `docs/notes/signer.md` (the boundary: decisions D1 to D9, the typed operations of 2.3, the key table of 3.1, the CI checks of 7, the migration steps S0 to S6 of 9). Its section 10 sketched a first-milestone process, including "Checks that move in". This note replaces that sketch with a design that **keeps every one of those checks** (section 5.10). Where the two differ, this note says so and records the difference as a decision (section 12).

**Lane.** SAFE: keys, signer/, signing. It is a docs-only change: its gates are the spec checks (no addresses, tags, spec vectors, the handbook).

## 0. The rule, in one paragraph

After S1, the `gazpacho` program process never holds:

- the seed or the storage master key;
- any key that signs or does static-key ECDH;
- any storage key from which those can be reached (section 8).

**The passphrase and the words are never sent to the program**, in any request or file. They are typed only on the signer's own page or in the signer's own terminal (7.1, 7.6). A compromised program that is live at the moment the person types can still phish them by drawing a look-alike page. 1.3 states exactly when, and the signer service of 3.4 removes that for host servers.

All of these live in a second process, `gazpacho --gz-signer`. On a desktop the program starts it from its own executable. On a host server it can run as its own service under its own OS user (3.4). The signer process is the `signer/` library of `signer.md` behind a socket, with one request per library operation. **It also runs the checks `signer.md` 10 moved to the process step** (section 5.10). After S1, these checks mean a compromised program cannot obtain a *signature* that moves money to a destination the signer did not derive itself, or that pays out a tree, a close or a channel state the member did not agree to. **That is a claim about signatures only** (fix round 1, revsgnb H3). A program can also lose money by doing nothing: it can stay silent while the host broadcasts a revoked commitment, or credit a factory that was never funded. Those paths need no signature, and 1.3 and 1.4 list each one with the piece that closes it. The checks are:

- the member's rebuild of the tree (C1), and its check of every other round purpose: the cooperative close (C40), with the move to the next factory refused until its check exists;
- decoding of the records that commit a party;
- funding bound to a round the signer took part in;
- every penalty, sweep and claim paying only scripts the signer derives and pins itself;
- **the person's own approvals**: an AT_JOIN ready, a payment, a host's funding and every spend need a confirmation typed on the signer's page, bound to what the signer will sign (5.10 P-8). A host's outgoing HTLC needs either that confirmation or a matching incoming HTLC (P-7).

**In the child mode (desktops), every guard rests on the person not typing the passphrase while the program is compromised.** A compromised program reaches that moment at the next lock, idle or manual (1.3). The guards hold across that moment only in the separated mode of 3.4, where the program runs as its own OS user and the signer service keeps `keys.gzk` (fix round 1, revsgnb H2, M1).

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
  - Lines 410-415, and 1143/16: private key handover, with pay-for-scalar. It would release a factory secret, which section 8 otherwise forbids. Section 5.4 reserves it as a typed operation, out of S1's scope. The first milestone's "no key handover yet" stands (milestone-only: MT-65, marked at 0x0208 in section 5.4).
  - Lines 17-18: members are woken by phone notifications, and "the mechanism should be resilient against a few users being offline". A signer that dies makes its member offline (locked), which the mechanism already tolerates (7.4).
  - **Process separation is not discussed by the designer** (1242/1, 1143/1, /16, /26). This note adds nothing to the protocol and departs from nothing he says.
- **SuperScalar, the reference implementation** (the import at upstream `50f7fa13`, `core/superscalar/IMPORT.md`): the factory keeps every participant's `secp256k1_keypair` in its own struct, in the same process (`core/superscalar/include/superscalar/factory.h:356`, `channel.h:72`). Gazpacho already departs from this, in the stricter direction, with `signer/` (`signer.md` D1). S1 goes one step further. Wire behaviour is the same, so this departure needs nothing from the SuperScalar team (D-s1design-1).
- **Prior art** (fix round 1, revsgna M2). The table was read from each project's own documents on 2026-12-17:
  - CLN: `doc/lightningd-config.5.md` and `doc/lightning-hsmtool.8.md` on github.com/ElementsProject/lightning;
  - VLS: vls.tech/docs/v0.14.0 (system overview, policy controls, oracle, heartbeat, setup);
  - LND: `docs/remote-signing.md` on github.com/lightningnetwork/lnd.

  "Not documented" means the pages read do not say. It does not mean the feature is absent.

  | | Core Lightning `hsmd` | Validating Lightning Signer (VLS) | LND remote signing | Gazpacho S1 (this note) |
  |---|---|---|---|---|
  | Where the secret lives | `hsm_secret`, used by the `lightning_hsmd` subdaemon; whether `lightningd` itself holds it is not documented | off the node ("keys remain strictly off-node"), on a separate signer device or service | the signer `lnd` holds the seed; the watch-only node holds public keys only | the signer process; the program never holds the seed, MSK or a signing key (section 8; from A3) |
  | What the signer checks before signing | no policy documented | a policy engine: fee and delay ranges, no unknown on-chain outputs, allowlisted close and sweep destinations, the HTLC routing balance; velocity limits and the payment allowlist are listed as still to implement | **nothing**: "The signer does not inspect or validate what it is asked to sign" | 5.10 and 5.11: the creation rebuild (C1 to C11), the close (C40), funding bound to a round, pinned payout scripts, the HTLC rule, the forward rule, confirmations on the signer's page |
  | Chain facts | the node polls `bitcoind`; the signer is not documented to see the chain | the signer has no network; it takes UTXO inclusion proofs from a UTXO oracle (`ConnectBlock`), and the longest chain from the oracles or the node's hash power | none: the signer runs with `nochainbackend` and "will not look at the chain at all" | the program's word until S1-14; then header and merkle proofs checked by the signer (D-signerspec-5) |
  | Unlock | the **node** prompts for the `hsm_secret` passphrase (`hsm-passphrase`) | not documented | the signer unlocks its own wallet on its own side | S1-A: relayed by the program (MT-76); S1-B: the signer's own page or terminal; separated mode: a verifiable channel (3.4) |
  | Signer state and rollback | not documented | its own state; the Lightning Storage Server (LSS) since v0.12.0, details not documented in the pages read | not documented | `signer.gzs`, sealed; rollback is caught in the separated mode only (6.3) |
  | Process and transport | a subdaemon of `lightningd`; `subdaemon=hsmd:remote_signer` swaps in a remote proxy | its own service (a `vls` systemd user); `vls-hsmd` for CLN, `vls-proxy` for LDK | a second `lnd`, over gRPC with TLS; macaroons limit which calls the watch-only node may make | a child process over two seqpacket sockets with a mask table (child mode), or a service under its own OS user (separated mode, 3.4) |
  | Breaches without the node | not documented | a watchtower "can be used" (optional) | not documented | S1-15: signer-built tower blobs and a signed tower receipt before the channel moves on |

  **What we take from it:**
  - **LND** is the precedent for "seed out of the program", and the warning against it alone. A signer that validates nothing stops key theft, not a hacked node asking for bad signatures. That is option (b) of D-signerspec-1, which this note rejects.
  - **VLS** is the precedent for the checks themselves, kept in the signer and not trusting the node. It also shows that chain facts can be given to the signer as proofs, which is why S1-14 sits in S1-B rather than waiting for gate (a) (revsgna M2, revsgnb H1).
  - **`hsmd`** is the precedent for the per-client capability mask (D-s1design-3), and for an unlock that the node prompts for, which is what MT-76 does for one slice and what S1-11 removes.

### 1.2 What it protects

**The attacker:** a bug or a compromise in the program process. That covers:

- a parser for the wire, HTTP, JSON, Electrum or onion data;
- the local API;
- a memory disclosure: an over-read, a core file, swap;
- a confused deputy, where one engine asks for a signature another engine should have asked for;
- an attacker running code in the program, up to and including across restarts and unlocks, within the limits of 1.3.

After S1:

- **No key is ever in the program, and the passphrase is never sent to it.** Reading all of the program's memory, at any time, gives no seed, no passphrase, no master key, no key that reaches them, no signing key and no secret nonce (section 8). Every place where the person types the passphrase is the signer's page or terminal, never a program request: the unlock, sign-in and fresh sign-in, every confirmation of a spend, an AT_JOIN ready, the words, passphrase changes, exports and restores (7.6). This defeats memory disclosure, core files, swap and every bug that reads memory. It does **not** defeat a compromise that is live while the person types on a desktop: that is phishing, 1.3. In slice S1-A the passphrase still passes through the program (MT-76, 11.1), so this item is S1-B's.
- **No signature moves money to a destination the signer did not derive, or without the person's own approval where the signer cannot check the destination.** This covers signatures only. Losses that need no signature are in 1.3: silence at a breach, an unfunded factory, and a rolled-back file in the child mode. Each money-moving request is checked against the signer's own state (5.10):
  - a funding pays only the funding output of a round the signer opened, and the host's person approved that funding on the signer's page, or it fits an allowance set there (P-3, P-8);
  - a spend-back, sweep, claim or penalty pays only scripts the signer derives and pins;
  - a member signs a tree only after rebuilding it itself (C1) from host-signed terms and a proposal it checked, and terms the person approved on the signer's page under AT_JOIN (P-1, P-8);
  - a member signs a cooperative close only if its own output pays its own balance, from the signer's own channel state, to its pinned script (P-1, C40); a host signs one only if its own output pays the rest, after the members' balances from its own channel states and the fee, to a receive script the signer allocated and pinned for that scope (P-1b, host side; revsp1b R3-H1);
  - every host destination inside a creation or design-2 round is derived by the host signer from its own keys or its pinned host receive script, never named by terms or the proposal (P-1a, host steps);
  - a payment's HTLC leaves only after the person confirms, on the signer's page, an invoice the person entered there (P-8; fix round 1, revsgnb M2). A host's outgoing HTLC also leaves when it forwards an incoming HTLC of the same hash and at least that amount. Once the outgoing one is fulfilled, the signer lets the incoming one go only by fulfilment with that preimage. The open exposure clears only on the host person's page until S1-16 gives the host its own penalties and receipts, and an incoming HTLC backs a forward only from a factory whose funding the signer has seen buried (S1-14), or within the exposure limit until then (P-7; revsgnb H1, R1-H1). Until S1-16, a cleared forward can still be undone by a member's breach, so this bounds the host's loss per clearing, not in total.

  A compromised program can ask, but it cannot have a raw digest signed. Within one signer life it also cannot get a second commitment for one number (CN-13), a second tree on one outpoint (C10), a sweep to another index, a reused lobby key index, or a channel state whose balance falls other than by the HTLC rule.
- **What this gives the host.** Without P-7 and P-8, a compromised host program could sign terms that give a member key of its own the wallet's balance, fund them, and then drain its own side by HTLCs (revsp1a R2-M1). With them, the funding and every unmatched outgoing HTLC need the host person's confirmation or fall within the allowance they set, and a matched one is backed by an incoming HTLC that the signer will not let be released unpaid. **What the program can still lose through forwards is at most the forwarding exposure limit,** set and cleared only on the host person's page. That covers a program that never claims the incoming HTLC on chain, and one whose incoming HTLCs sit in a factory that was never funded (P-7, 1.3; revsgnb H1).
- **Signing stops with the program's lock.** The idle lock and the manual lock end the signer process (section 7.3). A program left running with a hostile thread in it then has nothing to ask.

### 1.3 What it does not protect

These limits are stated, not hidden. Each is a decision in section 12.

- **Root, or a debugger with `CAP_SYS_PTRACE`.** Nothing in one user's account protects against that.
- **Phishing by a live compromised program, in the child mode** (revsp1b R2-M1, R3-M2, the coordinator's R2-M1). In the child mode of 3.1 the program writes the interface, so it chooses the address of the frame it shows. It can frame a look-alike page from a listener of its own, on another loopback port. A browser shows nothing that tells two loopback frames apart, and a label is text the attacker copies. It can also kill the signer first, which causes the unlock prompt. A person who types the passphrase into the look-alike gives it the passphrase, and with `keys.gzk` the seed. With the passphrase it can then also post to the real signer's page: raise a ceiling (6.4), confirm a payment (P-8), show the words. What stands against this:
  - **nothing on the page itself.** Draft 3's signer phrase is withdrawn (revsp1b R3-M2; D-s1design-28): the program obtains page tokens itself (0x090D, 0x0911, 0x090A) and can fetch any signer page with a plain HTTP client, so any mark shown before the passphrase is typed is readable by it, and a mark shown only after a correct passphrase can be relayed by a look-alike that posts the phished passphrase to the real page. **In the child mode a live compromised program can therefore phish at every passphrase entry, not only at the unlock;**
  - **not the unexpected-death warning or the three-deaths stop, in the child mode** (fix round 1, revsgnb M1). The program can send `lock` (0x0004) whenever it likes, so the signer exits cleanly, no warning appears, and no death is counted. The program also frames the signer's page, so its own page elements can cover the frame and hide any notice, or show a fake summary over a real one. In the child mode these are hints for an honest program's faults, never a defence;
  - **only the separated mode of 3.4.** There the program runs as **its own OS user**, not the person's login user. The signer service runs as a third user and keeps `keys.gzk` in its own folder. The person's shell, browser, bookmarks and `gazpacho-unlock` belong to the login user, which the program's user cannot write to. `gazpacho unlock` is a root-owned binary. It connects to the service's unlock socket and checks the peer's user id against the one pinned at set-up. The browser's signer pages are a top-level tab at a privileged port pinned at set-up, held by `systemd` itself through socket activation across every restart and lock (revsp1a R3-M1, revsp1b R3-M3). The program can then neither replace the command nor edit the bookmark, and it cannot read `keys.gzk` to try passphrases offline.

    Draft 4's separated mode, with the program running as the person's own login user, did **not** do this. That program could define `gazpacho` in the login user's shell files, put a fake earlier on `PATH`, or edit the bookmark (revsgnb H2). 3.4 now requires the separated users.

  The command line in the child mode does no better than the browser: `gazpacho unlock` cannot authenticate a same-user signer, because a non-dumpable process's `/proc/<pid>/exe` and `fd` are closed to its own user (D-s1design-29). It therefore learns the port from the program, and that is a stated limit, not a defence.

  [MILESTONE-ONLY] MT-66, The child mode on host servers. Here: a host server may run the signer in the child mode, with this limit. Real 1.0: a host server runs the signer service; the child mode stays for desktops, with this limit (D-s1design-29). Designed: `docs/notes/signer-process.md` 3.4.
- **The program can end the signer and cause an unlock prompt** (child mode only; the service cannot be ended by the program). It can kill the signer, or send it a clean `lock`, which no warning follows (revsgnb M1). **So in the child mode, a compromise that persists reaches the passphrase at the next unlock**, which is at the latest the next idle lock. What that gives it:
  - the unlock prompt to phish at (previous item). With slice S1-A it needs no look-alike page at all, because the passphrase passes through the program (MT-76);
  - one rollback window per signer start (next item);
  - no raised ceiling and no confirmation, unless it phished the passphrase (6.4).

  The signer counts deaths not preceded by `lock` or `shutdown` against the three-in-ten-minutes stop (7.4), and its unlock page says "the signer stopped unexpectedly" after one. That catches an honest program's crash loops, not an attacker, which uses `lock`.
- **A program that can read the browser's memory** sees what the person types into any page, the signer's tab included. That needs `ptrace` of the browser: `kernel.yama.ptrace_scope` 0, or a browser the program started itself (the first run opens one, `local-api.md` 4.3). The help tells the person to use a browser they started themselves after the first run. In the separated mode, `gazpacho-unlock` (3.4) avoids the browser altogether.
- **A host's forwards that the program never settles upstream, or that come in through a factory never funded** (revsp1a R3-M2, revsp1b R3-M1, revsgnb H1). After a paired outgoing HTLC is fulfilled, the signer refuses any state that drops the incoming HTLC without its preimage (P-7). Two losses remain that the signer cannot see:
  - a program that never claims the incoming HTLC, and lets it time out on chain, loses it, because the member's HTLC-timeout uses a signature the host gave with the commitment;
  - an incoming HTLC in a factory whose funding was never broadcast, or was spent back, is worth nothing however it settles.

  - a member the host program works with can fulfil an incoming HTLC, let the exposure clear, and then broadcast a **revoked** commitment of the incoming channel from before that HTLC. The host has no penalty against a member at all today: 0x0611 is only reserved (`exit.md` H14), so nothing punishes the breach and the incoming amount comes back to the member (fix round 2; revsgnb R1-H1).

  P-7 therefore counts every forward as open exposure **until the host person clears it on the signer's page**, refuses new forwards above the forwarding exposure limit (default 0, set only on that page), and from S1-14 refuses any forward backed by a factory whose funding the signer has not seen buried. **Clearing stays on the page until S1-16** builds the host's own penalties (0x0611) and the host-side receipt gate (P-4b's mirror); only then does a forward clear without the page, and only when its incoming factory has a burial proof and every revoked state of its incoming channel is covered by a pinned tower's receipt (P-7). The limit is the most a compromised host program can lose through forwards **between two clearings**; each clearing the host person makes can later be undone by a member's breach until S1-16, so the total over many clearings is not bounded by the limit. The page says so beside the clear button. **Until 0x0615 is built**, an honest host cannot claim on chain either, so the same bound applies to an honest host whose member force-closes mid-forward (revsp1b R4-L4).
- **"Restore" and an empty `signer.gzs` are visible to the program** (revsp1a R2-L2, revsp1b R2-L1). The program can delete `signer.gzs` at any start. The signer then migrates from the program's journal (7.5), trusting it once. The `C12` mask and the freeze's lift are granted only after a restore the person started on the signer's page (`restore_begin` or `restore_start_begin`), never on a program flag. Whenever the signer starts from an empty file, its unlock page says "Gazpacho's signer is rebuilding its records from the wallet's files", so the person sees it before typing. The C12 requests pay only the signer's own scripts in any case.
- **Another local process can hold the unlock page's connection** and delay the unlock (revsp1a R2-L1, revsp1b R2-L5). The signer cannot check the peer's OS user after seccomp. It allows a backlog of 4, and drops a connection that sends no byte within 2 s, so this denies nothing for long. The service of 3.4 limits its socket to the pinned users through the folder's mode.
- **Rollback of the signer's file across a restart.** The program can replace `signer.gzs`, and every other file of the data folder, with older copies. While a signer runs, its high-water marks are in its own memory and cannot be moved. Across a restart the cross-check of 6.3 catches accidents (a restored or copied file) but **not a deliberate rollback by a compromised program**, which can roll back its own journal to match. Without an anchor outside the user's files (a separate OS user, or the OS key store at the first milestone), the guards of 1.2 (CN-13, C10, the key index allocator, pins) hold **within each signer life the person unlocks**, not across lives. The program can also start a **second signer** from a copy of `signer.gzs` with a lock file of its own, because `flock` guards one file only (fix round 1, revsgnb L3). The person must type the passphrase into that second signer, which is the phishing case above. Every unlock starts a new life (6.3, D-s1design-7). The separated mode removes all of this.
- **Payments the person confirms without reading.** Each payment's HTLC needs a confirmation on the signer's page. **The person enters the invoice on that page** (paste or scan), never the program. The page shows the amount, the fee cap, the payee's node id and the payee's name from the signer's own address book where there is one, and the description, all decoded by the signer (P-8). Draft 5 let the program supply the invoice, so an invoice with the same amount and description but another payee passed (revsgnb M2). The person who enters and confirms an attacker's invoice pays it. An allowance set on the signer's page lets payments below it leave without a confirmation (P-8, D-s1design-18). Within that allowance, an attacker's invoice is paid.
- **Silence at a breach** (fix round 1, revsgnb H3). The signer cannot broadcast. A compromised member program can stay silent while the host broadcasts a revoked commitment from a state in which the member held less. It never asks for the penalty, and it uploads useless tower blobs. Once the channel output is spent, design 2's payout at E no longer covers it. The member loses its balance growth since that state, up to its capacity. **No signature is involved, so no check in 5.10 sees it.** S1-15 closes it:
  - the signer builds and encrypts the tower's state blob itself, from the penalty ladders it signs at the revocation;
  - it refuses to sign the channel's next state until it holds the `stored` answer, signed by a tower whose key is pinned on the signer's page, for exactly that blob.

  Until S1-15, the loss is bounded by the balance cap the signer enforces (A5, 11.1).
- **Crediting a factory that was never funded** (5.11 C11). The program can treat an unfunded factory as live and accept payments in it, which are then worth nothing. The member's existing funds are untouched. What is at risk is what the member is paid there, up to the signer's balance cap (A5). S1-14 closes it: a burial proof the signer checks before it signs any state that raises the member's balance in that factory.
- **A poisoned export** (fix round 1, revsgnb M5). The export streams journal plaintext from the program (0x090E). A forged old channel state could become a sealed backup. S1-11 closes it: the signer seals its own per-channel heads (the latest completed commitment number and txid, from P-5's state) into the export. An import or `migrate` refuses any channel record older than those heads.
- **The host's identity and AUTO joins** (fix round 1, revsgnb L2, revsgna L5). The scope is the digest of the host-signed terms, which name the host's key, so the signer cannot be moved to another host after `slot_add`. But which host the person meant to join is the program's word: under AUTO and WHEN_UNLOCKED always, and under AT_JOIN until S1-11 shows the host's fingerprint on the signer's page. The join mode itself is the program's choice until S1-11 seals the person's choice in the signer. A creation takes no coin from the member. A wrong host matters only once balances arrive, and then the member's exits (S1-14, S1-15) do not depend on that host.
- **The ECDH requests are oracles** (0x0301, 0x0702), as in `hsmd`. While unlocked, a compromised program can act as this node's transport and onion endpoint for the sessions it runs. It cannot sign with them.
- **The words at set-up and at "show words".** They reach the browser through the signer's own page, not through the program (7.1). The person still writes them down outside any software.

### 1.4 Attack: a fully compromised program, with the signer alive (draft 5; rewritten in fix round 1)

**The attacker** runs any code it likes in the program process, from some moment on, and works with the host (or, on a host, with members it controls). It holds everything section 8 lets the program hold:
- the journal key and the journal;
- the KB subkeys;
- the transport;
- the local API;
- the browser's view of the program's origin.

In the child mode it runs as the person's login user. In the separated mode (3.4) it runs as its own OS user. The owner's position (2026-12-17) is "why would we trust the host at all", so the host is always assumed hostile here.

**Columns:**
- **S1-A done:** A1a, A5, A2, A3a, A3b and A4 merged (11.1; A1b follows in S1-B, fix round 2), child mode, with MT-70, MT-76 and MT-77 in force and cooperative closes refused by both signers until A1b. Before A3 merges the program still holds the seed, and **no row is protected at all**: the checks then stop bugs, not this attacker (D-signerspec-1).
- **S1 done, child mode:** desktops.
- **Separated mode:** host servers, 3.4.

"Refused" means the signer refuses and no signature leaves. It is never claimed for a loss that needs no signature.

| # | The attacker's move | S1-A done | S1 done, child mode | Separated mode | Closed by |
|---|---|---|---|---|---|
| 1 | Have the member sign a tree paying the host, or anyone, part of the member's leaf, payouts or distribution | refused (P-1a, 5.11; SP-10b) | refused | refused | A1a, binding from A3 |
| 2 | Forged terms, a proposal of another scope, or a real proposal of another attempt | refused (scope, host signatures, `round_id`, C10 record) | refused | refused | A1a, A4 |
| 3 | A second tree on an outpoint the member signed, or a second commitment for one number | refused within each life the person unlocks; **not refused** after a rollback of `signer.gzs` or a second signer from a copy, which needs a new unlock (row 13) | same | refused across lives | separated mode only |
| 4 | Make the signer reuse a contribution or factory key | refused within each life (same caveat as row 3) | same | refused | A2; separated mode |
| 5 | Have payouts, penalties or the host's pinned receipts pay another script | refused for signatures (5.3, P-4). On chain the pinned scripts are safe too: the host's pins sit under account `1'`, which the signer never releases, and a member gets no account key (MT-77; revsgnb M4). The key a channel's balance pays, `member_K`, is the signer's own, never the program's word (A5, D-a5-7) | refused | refused | A2, A5 |
| 6 | Host: get the host signer to sign a `round_propose` of member keys it chose, or one paying outside its pins | **not stopped** until A1b (MT-70): the host's own money; every member's signer still checks the tree itself (row 1) | refused (SP-10d) | refused | A1b |
| 6b | Have a cooperative close pay the host part of the member's balance | refused: purpose 4 is refused by both signers until A1b (5.10 P-1's purpose table, fail closed); a member leaves by its unilateral exit or at E | refused by C40 (P-1b) | refused | A1b |
| 7 | Lie about the tip, so a tree with E too near is signed | **bounded**: the tip floor and its plausibility check (5.11 C5); an early E ends the factory and pays at least the capacity | bounded until S1-14 | same | S1-14 |
| 8 | Credit a factory that was never funded, and accept payments in it | **not stopped**; what is lost is what the member is paid there, up to the signer's balance cap (A5) | stopped from S1-14 | same | S1-14 |
| 9 | Join a host, or ready terms, the person never chose | **not stopped**; no coin moves at creation | AT_JOIN: refused without the page (P-8); AUTO: the person delegated the choice | same | S1-11 |
| 10 | Sign a channel state that moves the member's balance to the host with no HTLC, or above the capacity or the cap | refused within each life the person unlocks, a second bind in that life included (A5: P-5, CH-14, the sealed cap; the key the balance pays, `member_K`, is derived here). **Until A4 merges** every restart of the signer starts from the program's journal, and an empty one is enough: each time the member can lose its whole balance in the channel, up to the cap (MT-85). From A4, only after a deleted or rolled-back `signer.gzs` and a new unlock: `migrate` takes the baseline from the journal once (row 3; fix round 2, revsgna R1-L3) | same | refused across lives | A5, A4; separated mode |
| 11 | Pay an invoice of the host's (or anyone's) from the member's balance | **not stopped**, up to the signer's balance cap (A5) | refused without a confirmation of an invoice the person entered on the page, or within the allowance (P-8) | same | S1-11 |
| 12 | Host: offer HTLCs to members it controls with nothing coming in, or forward out of a factory never funded | **not stopped**: the host's channel balances | bounded by the exposure limit between two clearings on the page; from S1-14 no forward out of an unproven factory (P-7) | same | S1-10, S1-14 |
| 12b | Host: forward, let a member it controls fulfil, then have that member broadcast a revoked commitment of the incoming channel (revsgnb R1-H1) | **not stopped**: the host's channel balances | bounded by the limit between two clearings; **not bounded in total** until S1-16, because the host has no penalty | same | S1-16 |
| 12c | Host: stay silent at a member's breach (the host's own penalty never asked for) | **not stopped**: the host's balance growth since the revoked state; the host has no penalty request at all (0x0611 reserved) | same until S1-16 | same | S1-16 |
| 13 | Host: spend the host's on-chain wallet | **not stopped**: account `0'` is in the program (MT-77) | refused without the host person's confirmation (P-3, P-8) | same | S1-3 |
| 13b | (Not an attack: a cost.) The host's pinned outputs, its payouts and close outputs, land under account `1'` | no spend path for them until S1-3: the host's coins there are **locked, not lost** (fix round 2; revsgnb R1-L1) | S1-3's funding wallet spends `1'` coins, to the host's own scripts, after the host person's confirmation | same | S1-3 |
| 14 | **Stay silent at a breach** while the host broadcasts a revoked commitment | **not stopped**: the member loses its balance growth since that state, up to the cap (A5) and its capacity | refused from S1-15: the channel does not move on without a pinned tower's receipt for the signer-built blob | same | S1-15 |
| 15 | **End the signer (a kill, or a clean `lock`) and take the passphrase at the next unlock** | **not stopped**: the passphrase passes through the program (MT-76). No warning follows a clean `lock` | **not stopped**: a look-alike page; no warning is reliable (1.3) | **stopped**, if the person types it only into the pinned tab or the root-owned `gazpacho-unlock` | separated mode only |
| 16 | With that passphrase, or by guessing offline, open `keys.gzk` and take the seed | everything | everything | **closed**: `keys.gzk` is in the service's folder, which the program's user cannot read | separated mode only |
| 17 | Poison an export so that a restore brings back an old channel state | **not stopped** (no page export in S1-A) | refused: the signer's sealed heads (1.3) | same | S1-11 |
| 18 | Use the ECDH oracles (0x0301, 0x0702) as this node | allowed, as in `hsmd`; it signs nothing | same | same | — (stated) |
| 19 | Deny service: withhold inputs, malformed frames, flood the page, set the tip floor high | liveness only: "signer gone" and Locked; a held page connection is dropped after 2 s; the tip floor's plausibility check (5.11) | same | same | — |
| 20 | Read the signer's memory | needs `ptrace` rights; `PR_SET_DUMPABLE` 0 stops the same user (3.3) | same | another OS user: stopped | — |

**Where a hacked program and the host can still take a balance, said plainly** (the owner, 2026-12-17: "why would we trust the host at all"):

| Case | How much | Closed by | Never closed where |
|---|---|---|---|
| A3 not yet merged: the program holds the seed | everything | A3 | — |
| Payment to an invoice of the host's (row 11) | the member's balance, up to the signer's cap | S1-11 | — |
| Silence at a breach (row 14) | the balance growth since the revoked state, up to the cap and the capacity | S1-15 | — |
| An unfunded factory credited (row 8) | what the member is paid there, up to the cap | S1-14 | — |
| A poisoned export restored (row 17) | the channel's balance growth since the forged state | S1-11 | — |
| Host side: unmatched HTLCs or unfunded forwards (row 12) | the host's channel balances (S1-A); the exposure limit between two clearings (S1-10 on) | S1-10, S1-14 | — |
| Host side: a forward undone by a member's breach (row 12b) | the limit per clearing, with no total bound | S1-16 | — |
| Host side: silent at a member's breach (row 12c) | the host's balance growth since the revoked state | S1-16 | — |
| Host side: proposals of member keys it chose (row 6) | the host's own funding | A1b | — |
| Host side: the on-chain wallet (row 13) | the host's on-chain coins | S1-3 | — |
| **The passphrase at the next unlock (rows 15, 16)** | **everything** | separated mode (S1-13) | **every desktop in the child mode** |
| **A rolled-back `signer.gzs` or a second signer (row 3)** | a second commitment or tree, after a new unlock | separated mode (S1-13) | **every desktop in the child mode** |

**What this means for step P-6.** "A hacked wallet program cannot get a bad factory signed" is true for **members** **once A3 and A4 have merged**, and for the host's own proposals once A1b has (row 6) (D-signerspec-1, revsgna M1), within each signer life the person unlocks. On a desktop it lasts until the person next unlocks while the compromise is live, which can be as soon as the next idle lock. It does **not** mean that a hacked program and the host cannot take a member's balance. The cases above say how, by how much, and which slice closes each. D-signerspec-10 puts the resulting choice to the owner.

### 1.5 For the owner: what a hacked wallet program can still do, slice by slice (fix round 2)

Each row is the state once that slice and every row above it have merged. "Alone" is a hacked program with an honest host. "With the host" is a hacked program working with a hostile host, or, for the host's own wallet, a hacked host program working with members it controls. "The cap" is `UNPROTECTED_MAX`, sealed in the signer from A5. The child mode is every desktop; the separated mode is Linux host servers from S1-13.

| After | A hacked member program, alone | A hacked member program, with the host | A hacked host program (the host's own money) |
|---|---|---|---|
| Today, and until A3b and A4 merge | everything: it holds the seed | everything | everything |
| **S1-A** (A1a, A5, A2, A3a, A3b, A4) | pay an invoice of its choice, up to the cap; take the passphrase at the next unlock (relayed, MT-76), then everything | also: stay silent while the host breaches, credit a factory never funded, poison an export, each up to the cap; join a host the person never chose. It **cannot** get a bad tree signed or sign the balance over without an HTLC, nor name another key for it (with A4; A5 alone holds within one life of the signer, MT-85) | spend the on-chain wallet; sign proposals of member keys it chose (MT-70); drain its channel balances through forwards (no limit yet); be silent at a member's breach. Cooperative closes are refused |
| **+ S1-11** (the page) | pay only invoices the person enters and confirms on the page, or within the allowance; on a desktop, take the passphrase at the next unlock through a look-alike page, then everything | as above, less the poisoned export and the unchosen host under AT_JOIN | as above; settings and confirmations now need the page |
| **+ A1b** | same | same | its proposals are checked; cooperative closes are back, checked by C40 |
| **+ S1-14, S1-10's rest, S1-15** | on a desktop, the passphrase at the next unlock, and a rollback of `signer.gzs` after a new unlock | on a desktop, the same; otherwise at most the cap, or one state's change, while a pinned tower stores the blob | forwards limited to the exposure limit **between two page clearings**, but a member's breach can undo a cleared forward, so the total is not bounded; still silent at a member's breach; on-chain wallet still open |
| **+ S1-16** | same | same | forwards limited by the limit, cleared without the page only when covered by its own tower receipts; a member's breach is penalized |
| **+ S1-3** | same | same | the on-chain wallet needs the host person's confirmation; the account `1'` coins can be spent |
| **+ S1-13** (separated mode) | on Linux host servers: nothing above; on desktops: unchanged | same | on Linux host servers: no passphrase phishing, no rollback |

What no slice closes: on a desktop in the child mode, the passphrase typed while a compromise is live (and so the seed), and a rollback after a new unlock (1.3). Payments the person confirms, or allows, are paid.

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
| Sweeps | the host's timeout sweep: hold, pin, sweep, preview | built (`signer/sweep.c`) | `program/exitport.c`, `program/api_recover.c` | 0x0501 to 0x0504 | Milestone-only (MT-68): INTERIM trees only (MT-09, MT-29; the D38 fallback; the `sweep_hold` stand-in, `signer.md` 2.3). Replaced in the real 1.0 by the design-2 host recovery (`exit.md` 7.4, open point 40), a new typed operation in range 0x0Bxx |
| Sweeps | test-only host sweep and the signet recovery's one-coin spend | — | `program/sweep.c`, **test build only** (`GZP_TEST_BUILD`; the release object is empty, `program_release_build`) | none | stays test-only. Never shipped, never a request |
| Channel | basepoints, member point, host per-commitment secret, check secret | built (`signer/channel.c`) | `program/chan_port.c`, the production port, release and test builds (SL2-B9 B9-4: the channel-index register `gz_sg_ch_index`, no K or payout stand-in); the test builds' stand-ins over it in `program/chan_signer.c`, **test build only** | 0x0601 to 0x0604 | |
| Channel | bind, unbind, verification nonce, drop nonces, sign the other's commitment, complete our own, roll back, member secret, point | built (`signer/chan_sign.c`) | as above | 0x0605 to 0x0610 | CN-7 to CN-13, CH-1 |
| Channel | **penalties** (the member's, against a revoked host commitment) | built (`gz_sg_ch_penalties`) | as above | 0x060B | the host's penalties against members (`exit.md` H14) are not built: 0x0611, specified for S1-16 (5.10 P-4c) |
| Channel | the member's own claim: anchor-only child, HTLC-success and its child | built (`gz_sg_ch_sign_own`) | as above | 0x060C | the exit engine (`core/exit`) signs nothing itself today: tree and payout transactions are round items, claims are `sign_own`, the host's sweeps are `host_sweep` |
| Channel | **specified, not built** (`keys.md` 12.1, 12.2): the member's `to_local` and second-stage sweeps (delayed-payment basepoint); HTLC-timeout and direct claims (HTLC basepoint); the wallet-funded anchor child (anchor key and BIP 86 wallet inputs); C12's two post-restore exceptions, the earlier epoch's `5'` penalty and the sweep of a confirmed commitment; the host's mirror of each | — (`signer_channel.h:23-27`: "come with the penalties (SL2-B6) and the restore (SL2-B8)") | — | 0x0612 to 0x0618 | reserved, 5.8: each pays only the signer's own receive chain or the pinned `payout_script`; the two C12 exceptions only under the `C12` mask |
| Payment | node id, onion ECDH (peel), invoice | built (`signer/chan_pay.c`) | as above | 0x0701 to 0x0703 | |
| Payment | onion build (the payer's one-time session key) | — | `core/onion/onion.c`, `core/payment/pay_onion.c` | none | **stays in the program**, as a named exception (section 8; D-s1design-10) |
| Tower | member session key: public key, sign the five session kinds | built: `signer/tower_session.c` (B0-6, #267, to 5.9's message) | the program holds `t` and the public key only | 0x0801, 0x0802 | section 5.9, built |
| Tower | the tower's static key (the `gazpacho-tower` service) | built (`signer/tower.c`, #184, #196) | `program/tower/main.c`, in the tower's own process | none | outside S1 (D-s1design-9) |
| Rounds | the design-2 tree hold, both roles (TH-1 to TH-6) | built: `gz_sg_tree_hold` (`signer/hold.c`; #259, #282) rebuilds the tree and payouts from the terms and proposal bytes, but **only to guard a channel bind**; it takes the signed `round_id` from the node (MT-69) | — | 0x0207 | S1-A's round checks reuse this rebuild (11.1, 5.11) |
| Lobby | the host's `round_propose` signature | built (`gz_sg_sign_envelope`, kind 64 allowed by `signer/policy.c`) with no rebuild (MT-70) | `program/net.c` | 0x0108 | S1-A: signed only after the host signer's own rebuild (P-2, P-1a host steps) |
| Tower | `backup_root` (symmetric; signs nothing) | — | #196: derived at `m/254315617'/net'/8'/0'` (`keys.md` 13 on that branch) | 0x0803 | D-s1design-8 |
| Lock | the idle lock's and the manual lock's key wipe | `gz_signer_wipe`, `gz_sg_gate_close_all` (a stub), `gz_sg_ch_drop_nonces` | the drop of `storage-encryption.md` 8.1 (#54); the idle timer (#235, merged; `local-api.md` 4.10 IL-5) | 0x0004 | section 7.3 |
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

- **Start.** The program does the following, then the child runs `fexecve` on the descriptor of its own executable that the program opened once at its start (`O_RDONLY | O_CLOEXEC`; draft 5, 7.7: the upgrade case), with the argument `--gz-signer`, much as the KDF helper runs `execl` on its own path today (`ports/storage/crypto/sc_kdf.c:207-241`: `socketpair`, `fork`, `execl(path, path, "--gz-kdf-helper")`). Using the program's own executable means one binary to ship and no path to plant.
  - It makes two `socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC)`.
  - It opens (or creates) the signer's state file `signer.gzs` in the data folder (`O_RDWR | O_APPEND | O_CLOEXEC`, mode 0600).
  - It opens (or creates) the fixed lock file `signer.lck` in the data folder (mode 0600). It is never renamed or replaced.
  - When compaction is due, it opens a new empty file `signer.gzs.new` (6.2).
  - It forks. The child places the descriptors at 3 (CONTROL), 4 (WORK), 5 (state), 6 (the lock file) and, only when compaction is due, 7 (the new generation), then closes every other descriptor (`close_range`).
- **The signer's own descriptors** (revsp1b R2-L4). Before seccomp, the signer:
  - opens `/dev/null` on 0, 1 and 2, and on 7 when no new generation was passed;
  - creates its unlock listener (7.1 step 1), `dup2`s it to **9** and closes the original.

  So the listener is always 9 and an accepted connection always lands on **8**, the lowest free number. The seccomp filter names these fixed numbers (3.3). The program never holds the listener. A stray write to 0-2 is not allowed by the filter and kills the signer. That is a bug, never a leak to the browser.
- **One signer at a time.** Before the program starts a signer it kills any earlier one it started (`SIGKILL`) and reaps it with `waitpid`, whatever the reason the earlier one is gone (7.4). As a second guard, the signer takes `flock(6, LOCK_EX | LOCK_NB)` on the fixed lock file before installing seccomp, and exits 2 if the lock is held. The lock is on `signer.lck`, not on `signer.gzs`, because compaction renames `signer.gzs.new` over `signer.gzs`: a lock on the old inode would not stop a new signer from locking the new file (revsp1a R2-L3). Two signers can therefore never append to one `signer.gzs` with different high-water marks (revsp1a M-3).
- **`SOCK_SEQPACKET`** keeps message boundaries in the kernel, so there is no stream reassembly code to fuzz. A message is one `sendmsg` and one `recvmsg` of at most `GZ_SGP_MAX_FRAME` bytes (4.1). The server uses only those two calls on descriptors 3 and 4.
- **Two sockets, not one per engine.** `signer.md` 10 sketched one socket per client part, each with a capability mask. Inside one program process every socket is reachable by any thread, so per-engine masks stop confused-deputy bugs but not an attacker. The note keeps the mask *table* (5.1) as code, checked on each request, and uses two sockets:
  - CONTROL carries unlock, lock, status, shutdown and the storage requests, and is the only socket served while locked;
  - WORK carries every operation.

  A later split, such as a transport in its own process, gets its own socket and mask without a protocol change (D-s1design-3).
- **Single-threaded signer.** One `ppoll` loop over descriptors 3, 4 and its own unlock listener (and the one accepted unlock connection), one request at a time. CONTROL is served first. The client allows one outstanding request per socket and serialises callers with a mutex, so ordering is the program's. **The signer exits** on EOF of either socket.
- **Platforms: Linux only for S1.** The design needs `prctl` (`PR_SET_DUMPABLE`, `PR_SET_NO_NEW_PRIVS`), seccomp, `close_range` and AF_UNIX `SOCK_SEQPACKET` with `SOCK_CLOEXEC`. macOS has none of these, and CI has no macOS job. A macOS port is a later design (D-s1design-20). Windows: the program does not build there today (`fork` in `sc_kdf.c`).

### 3.2 The client library

`gazpacho_signer_client` (in `signer/client/`, linked by `program/` only) defines every function of `signer.h`, `signer_channel.h` and, after B0-6, `signer_tower.h`. Each one encodes its arguments (section 4), sends, waits, decodes, and returns the signer's code. Output buffers are zeroed first and filled only on `GZ_SG_OK`, the library's own rule (`signer.h:31-33`). The requests that 5.10 changes (fewer caller inputs: `payout_script`, the journal-supplied channel numbers, `key_index`) change the header too. Both implementations follow the new header.

- **One header, two implementations.** A CMake option `GZ_SIGNER_PROCESS` (ON by default in every build from S1-A's A3b on, 11.1; draft 4 said S1-8) chooses which one `gazpacho` links: `gazpacho_signer` (in the process) or `gazpacho_signer_client` (out of it). Every test that drives the signer through its header runs against both (section 10.2), so the two cannot drift apart.

[MILESTONE-ONLY] MT-67, The in-process signer link in the release build. Here: the release build may link `gazpacho_signer` in the process, until S1-A's A3b (11.1), and "S1 lands" (2027-04-10) at the latest. Real 1.0: the release build links only the client, `program_release_build` asserts it, and the in-process link stays for unit tests only. Designed: `docs/notes/signer-process.md` 3.2.
- **What the client can still check without trusting the signer**, and does: reply lengths, and that a signature verifies under the public key the program already holds. A partial signature, for example, is verified by the engine as today (`signer.md` 2.3 `partial`).

### 3.3 Hardening of the signer process

At start, before it reads a byte from a socket, the signer:

1. sets `RLIMIT_CORE` to 0, `PR_SET_DUMPABLE` to 0 (no ptrace or `/proc/pid/mem` from the same user without `CAP_SYS_PTRACE`) and `PR_SET_NO_NEW_PRIVS`;
2. checks the descriptors, and exits 2 otherwise:
   - 3 and 4 are seqpacket sockets;
   - 5 and 6 are regular files;
   - 7, if present, is an empty regular file;
   - no other descriptor is open. 0 to 2 **may arrive open or closed**. 3.1's `close_range` closes them, so they normally arrive closed, but a builder's spawn code or a debugger may leave them open. They are not trusted either way: step 3 puts `/dev/null` on all three before anything else is read or written (draft 5; revsp1a R4-L3);
   - and it checks that it is not traced (`TracerPid` 0 in `/proc/self/status`, read after `PR_SET_DUMPABLE` 0, so no tracer can attach later) and that `LD_PRELOAD`, `LD_LIBRARY_PATH` and `LD_AUDIT` are unset;
3. takes `flock(6, LOCK_EX | LOCK_NB)`, exiting 2 if it fails (3.1). It then puts `/dev/null` on 0-2 (and on 7 if absent), creates its unlock listener (`socket`, `bind` to `127.0.0.1` port 0, then `listen` with a backlog of 4; 7.1) and `dup2`s it to 9. (The separated mode of 3.4 has its own descriptor table and filter.)
4. keeps every secret in `sodium_malloc` memory: locked, guard pages, `MADV_DONTDUMP`, as `signer_tower.h` on #196 already does. **No `mlockall`.** The unlock's Argon2id fills 256 MiB (`storage-encryption.md` 4.2), and `mlockall(MCL_FUTURE)` would make that fail on the default `RLIMIT_MEMLOCK` of 8 MiB. This is a departure from `signer.md` 10 (D-s1design-4);
5. installs a seccomp filter that allows only these calls. Any other call kills the process (`SECCOMP_RET_KILL_PROCESS`):
   - `recvmsg` and `sendmsg` (descriptors 3 and 4);
   - `accept4` (descriptor 9 only), and `recvfrom`/`sendto` with a null address, `shutdown` and `close` (descriptor 8 only, the accepted connection);
   - `read`, `write`, `pread64`, `lseek`, `fstat`, `fsync` and `fdatasync` (descriptors 5 and 7 only);
   - `ppoll`, `getrandom`, `clock_gettime`, `futex`;
   - `mmap`, `munmap` and `mprotect`, never with `PROT_EXEC`; `mremap` without `MREMAP_FIXED` (large `realloc`); `madvise`, `mlock`, `munlock`, `brk`;
   - `exit_group`, `rt_sigreturn`.

   After the filter there is no `open`, `socket`, `connect`, `bind` or `execve`: the listener was made before it. Compared with `signer.md` 10's list, the additions are: the state file's calls, `mlock`/`munlock` for `sodium_malloc`, `mremap`, and the unlock listener's calls.

The filter is tested both ways (10.1, SP-7):

- a test build request makes the signer call `openat`, and the process must die with `SIGSYS`;
- process mode installs the same filter in test builds, so the both-ways CI of 10.2 runs every request type under it.

### 3.4 The separated mode: the program and the signer each under their own OS user (the coordinator's R2-M1; D-s1design-29; rewritten in fix round 1, revsgnb H2)

The child mode of 3.1 runs the signer as the program's own user. That user can kill it, replace its files and draw a look-alike of its page, so neither the person nor `gazpacho unlock` can tell the real signer from a fake one.

Draft 5's "separated mode" ran the signer as its own user but **left the program running as the person's login user**. That program could still define `gazpacho` in the login user's shell files, put a fake earlier on `PATH`, edit the bookmark, or read `keys.gzk` and guess offline, so its "verifiable channel" was not one (revsgnb H2).

The separated mode uses **three OS users**:

| User | Runs | Owns | Cannot |
|---|---|---|---|
| `gazpacho-signer` | the signer service | `signer.gzs`, `signer.lck`, **`keys.gzk`** (in its state folder, mode 0700) | — |
| `gazpacho` | the program, as a service | the data folder (journal, `guard.gzg`, logs) | read or write the signer's folder or the login user's home; kill the signer; bind the page port or the socket paths |
| the person's login user | the browser, the shell, `gazpacho-unlock` | its home, its browser profile and bookmarks | — (it is the person) |

**Set-up (as root, once):** `gazpacho separated install`.
- **It creates the system users and groups.**
  - The users `gazpacho-signer` and `gazpacho`.
  - The group `gazpacho`, whose only member is the user `gazpacho`, for the program's sockets.
  - The group `gazpacho-unlock`, whose only member is the login user the person names, for the unlock socket.
  - It refuses to continue if the login user is in group `gazpacho`, or if the user `gazpacho` could write the login user's home.
- **It creates the folders.**
  - The signer's state folder: `systemd` `StateDirectory=gazpacho-signer`, one subfolder per wallet, owner `gazpacho-signer`, mode 0700.
  - The signer's socket folder: `RuntimeDirectory=gazpacho-signer`, `RuntimeDirectoryPreserve=yes`, mode 0755. The modes of the sockets themselves limit their use.
  - The program's data folder: `StateDirectory=gazpacho`, owner `gazpacho`, mode 0700.
- **It moves `keys.gzk` into the signer's folder.** At a fresh set-up it is written there directly. On a wallet that already exists, the installer moves it there and deletes the program's copy; the program never needs it again.
- **It installs four units, all started by `systemd`:**
  - **`gazpacho-signer.socket`**: `ListenSequentialPacket=` for `control` and `work`, with `SocketUser=gazpacho-signer`, `SocketGroup=gazpacho` and `SocketMode=0660`.
  - **`gazpacho-signer-unlock.socket`**: `ListenSequentialPacket=` for `unlock`, with `SocketGroup=gazpacho-unlock` and `SocketMode=0660`; and `ListenStream=127.0.0.1:<page port>` for the page.
  - Both socket units use `Accept=no` and `WantedBy=sockets.target`, and name their descriptors (`FileDescriptorName=`). `systemd` (pid 1) binds and holds all four listeners from early boot and across every restart, so no user process can bind them at any moment (revsp1a R3-M1, revsp1b R3-M3).
  - **`gazpacho-signer.service`**: `User=gazpacho-signer`, `Sockets=` both socket units, `ProtectSystem=strict`, `ProtectHome=yes`, `NoNewPrivileges=yes`, `MemoryDenyWriteExecute=yes` and `Restart=always`.
  - **`gazpacho.service`**, the program: `User=gazpacho`, `ProtectHome=yes`, `ProtectSystem=strict`, `NoNewPrivileges=yes`, `Restart=on-failure`.
- **The page port is privileged:** a free port below 1024, which the installer proposes and the person confirms. The installer refuses if `net.ipv4.ip_unprivileged_port_start` is at or below the chosen port.
- **It installs `gazpacho-unlock`** as a separate root-owned executable (mode 0755) built from the same tree.
- **It writes the root-owned `signer.conf`** in the system's configuration folder for Gazpacho, with the pinned values: the signer's user id, the socket paths and the page port.

**At run time:**
- The program connects to `control` and `work`. The service checks with `SO_PEERCRED` that the peer's user id is that of `gazpacho`, and serves one program connection at a time.
- **`unlock_begin` carries no `keyfile` in this mode.** The service reads `keys.gzk` itself, before seccomp, from its own folder. The program therefore cannot try passphrases offline.
- Set-up, restore and passphrase change write `keys.gzk` in the service's folder: through a `.new` file on a descriptor it holds, renamed at its next start, as compaction does (6.2).
- A service not handed its four named listeners refuses to start (exit 2) and never binds anything itself.
- `lock` wipes and exits, and `systemd` starts a fresh process on the still-held listeners, so 7.3 holds and no window opens.
- Frames, requests and checks are those of sections 4 and 5. The client library differs only in how it gets the two sockets.

**Its descriptors and filter** (revsp1a R3-L1, revsp1b R3-L1). Before seccomp:

| Descriptor | What |
|---|---|
| 0-2 | `/dev/null` (`StandardInput=null`, `StandardOutput=null`, `StandardError=null`) |
| 3, 4 | the `control` and `work` listeners (named, from `systemd`) |
| 5 | the `unlock` listener |
| 6 | the page listener |
| 7 | `signer.gzs` |
| 8 | `signer.lck`, locked with `flock` |
| 9 | `signer.gzs.new` when compaction is due, else `/dev/null` |
| 10 | `keys.gzk`, read at start; `keys.gzk.new` replaces it at the next start after a change |
| 11-14 | accepted connections: the program's CONTROL and WORK, and one unlock or page connection; a fourth is accepted on 14 and closed at once |

The filter is 3.3's, with these differences:
- `accept4` on 3 to 6 only;
- `recvmsg`, `sendmsg`, `recvfrom`, `sendto`, `shutdown`, `close`, and `getsockopt` for `SO_PEERCRED` only, on 11 to 14;
- file calls on 7, 9 and 10.

SP-7 runs against both modes.

**The verifiable channels:**
- **`gazpacho-unlock`**, run by the login user:
  - it reads `signer.conf`, which is root-owned, so the program cannot change it;
  - it connects to the `unlock` socket, which only group `gazpacho-unlock` can open;
  - it checks with `SO_PEERCRED` that the peer's user id is the pinned one;
  - only then does it read the passphrase from its own terminal and send it.

  The program's user cannot edit the login user's shell files, `PATH` or the root-owned binary. A fake listener cannot have the pinned user id.
- **The browser's signer pages** are a top-level tab at `http://127.0.0.1:<pinned port>/`, which the login user bookmarks in its own browser profile at set-up. The program's user cannot reach that profile. The interface links to the tab but never frames it in this mode. The page paths (7.1): `GET /` shows the request open now, with its token in a hidden form field; `POST /` carries the token and the passphrase. Both are in `fuzz_sgp_page`.
- The help says: "Type your passphrase only in the bookmarked Gazpacho signer tab, or in `gazpacho-unlock`." Any field elsewhere, in the main interface included, is not the signer.

**What it fixes** (1.4 rows 3, 4, 15, 16):
- the rollback and the second signer: the program cannot read, copy or replace `signer.gzs`;
- the kill and the clean `lock` as a way to the passphrase: a new unlock goes only through the verifiable channels;
- phishing at every entry;
- the offline guess at `keys.gzk`.

**What it does not fix:**
- a compromise of the login user itself, or of root;
- the person typing the passphrase into a field outside the pinned tab;
- everything in 1.3 that needs no passphrase (silence at a breach, an unfunded factory, the host's own breach losses), which S1-14, S1-15 and S1-16 close in both modes.

**What it costs, platform by platform:**

| | Linux | Windows | macOS |
|---|---|---|---|
| Built in S1 | yes (S1-13) | no: the program does not build on Windows (`fork` in `sc_kdf.c`) | no: no CI job, no port (7.7) |
| The users | two system users and two groups, made by root at install | two service accounts, virtual accounts `NT SERVICE\GazpachoSigner` and `NT SERVICE\Gazpacho`, made by an elevated installer | two hidden daemon users (`_gazpacho-signer`, `_gazpacho`), made by an administrator's package installer |
| Starting and holding listeners | `systemd` socket activation holds every listener across restarts | the Service Control Manager has no socket activation: the signer service must hold its own pipe and port, so a restart opens a short window, closed only by named pipes whose ACL names the service SID | `launchd` sockets (`Sockets` in the daemon's plist) hold the listeners like `systemd` |
| Who can read the signer's memory | not the program's user (another user, and `PR_SET_DUMPABLE` 0) | not the program's account; **but any elevated administrator can** (`SeDebugPrivilege`), and many home users run as administrators | not another user, under the hardened runtime without `get-task-allow`; root can |
| The unlock tool and the tab | a root-owned `gazpacho-unlock`; a privileged page port | an unlock tool installed under Program Files (writable by administrators only); ports below 1024 are not privileged on Windows, so the page is pinned by a URL ACL (`netsh http add urlacl`) for the service account instead | a root-owned unlock tool; a page port below 1024, which needs root to bind |
| What the person loses | the program is no longer a desktop app in their session: it runs as a service, and is reached only through the browser; root is needed to install, upgrade and remove it | the same, with an elevated installer; antivirus and SmartScreen prompts for two services | the same, with an administrator password, notarisation and a pkg installer |
| Our cost | S1-13 grows from 4-6 to 7-11 days (11.2): the second user, the program's unit, moving `keys.gzk`, the separate unlock binary and SP-23's new cases | a port of the whole program first, then about the same again | a port of the whole program first, then about the same again |

**Desktops without root keep the child mode**, with every limit of 1.3 and 1.4 rows 3, 15 and 16. The separated mode is offered to desktops on Linux too, and recommended for any wallet holding more than test coins.

[MILESTONE-ONLY] MT-80, The separated mode on Linux only. Here: the separated mode (the program and the signer each under their own OS user, `keys.gzk` kept by the signer service) is built for Linux with `systemd` only, and every other platform runs the child mode with its stated limits. Real 1.0: the separated mode on every platform Gazpacho ships for, or the child mode's limits accepted by the owner for that platform. Designed: `docs/notes/signer-process.md` 3.4.

- **Its piece:** S1-13 (section 11).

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
  - `round_open` (the definition's transaction pool, `GZ_SIGN_MAX_TX_BYTES`, 259,728 bytes at 64 members since D-s2b-3-1, with the proposal and terms bytes of 5.10).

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

  "Identical" means the same channel (its `c` and funding outpoint) or the same scope, the same number or txid, and the same hash of the request body **with the handle field left out** (revsp1b R2-L2). A handle lives for one signer life, and SP-3's repeat comes after an unlock, in a new life with new handles. So a reply lost after the guard record's sync (a deadline, or a kill between the sync and the send) never strands a channel's latest commitment. A secret is never saved: the results are signatures and transactions that the counterparty or the chain sees anyway.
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
| 0x0501-0x05FF | the host's INTERIM sweep, milestone-only (MT-68; replaced by 0x0Bxx, below) | WORK | `SWEEP` |
| 0x0601-0x06FF | channel, except the two C12 exceptions | WORK | `CHANNEL` |
| 0x0616, 0x0617 | C12's post-restore exceptions (5.8) | WORK | `C12` (its own bit, which the WORK socket gets only after a restore start: 7.1) |
| 0x0701-0x07FF | payment | WORK | `PAY` |
| 0x0801-0x08FF | tower; 0x0801 to 0x0803 are 5.9's, and **0x0804 is reserved** for `gz_sg_tw_session_new` (`tower_id` [32] → `t` u32), the request by which the signer allocates `t` per tower from S1-7 (revsp1a R2-L6). It is a new request, so 5.9's three requests stay as fixed | WORK | `TOWER` |
| 0x0901-0x09FF | storage requests that need the seed or MSK, and the signer's page flows: sign-in, confirmations, export, import (7.1, 7.6) | CONTROL | `LIFE` |
| 0x0A01-0x0AFF | reserved: the on-chain wallet's own sends (`signer.md` 2.3, "later typed wallet operations"); each needs a destination the person approved **on the signer's own page** (D-s1design-18) | WORK | `WALLET` |
| 0x0B01-0x0BFF | reserved: exits and the design-2 host recovery (`exit.md` 7.4) | WORK | `EXIT` |
| 0x7F00-0x7FFF | test builds only; refused by a release signer (`GZ_SG_E_KIND`) | either | `TEST` |

- **Masks.** The WORK socket's mask is every WORK mask except `C12`, which it gets only after a restore start (7.1). The CONTROL socket's mask is `LIFE`.
- **The order of checks.** The signer checks the mask against the type **before decoding the body**. A request outside the mask is refused with `GZ_SG_E_KIND`, and a counter of refusals by type is kept (in the `status` reply).
- **While locked,** every WORK request is refused with `GZ_SG_E_NO_SEED`, and on CONTROL only `hello`, `status`, `unlock_begin`, `unlock_result`, `setup_begin`, `restore_begin`, `restore_start_begin`, `import_begin` and `shutdown` are served.
- **A new refusal, `GZ_SG_E_CONFIRM` (102):** the request needs a confirmation the person typed on the signer's page (5.10 P-8), and none matching it is held. 102 is unused on `main`, on every open branch and in the local job clones (checked 2026-12-13).
- **A new refusal, `GZ_SG_E_LIMIT` (103; draft 5; first used by A5, for a channel state above the capacity or the balance cap):** a limit sealed in the signer would be exceeded, and only a settlement or a higher limit set on the signer's page lifts it (P-7's forwarding exposure limit). 103 is unused everywhere (checked 2026-12-17).

### 5.2 Life cycle (CONTROL)

| # | Name | Request | Reply | Notes |
|---|---|---|---|---|
| 0x0001 | `hello` | `version` u8 (1); `build_id` [32] (7.7) | `version` u8; `build_id` [32], the signer's own, which the client compares with its own; `state` u8 (0 locked, 1 unlocked); `clean_exit` u8 (whether the previous signer left through `lock` or `shutdown`, from the cleartext head of `signer.gzs`, a hint only: 1.3); `unlock_port` u16 (7.1) | The first request on CONTROL. It checks nothing sealed, because nothing sealed can be read while locked (revsp1a L-1). The role, network and incarnation checks are in `unlock_result` |
| 0x0002 | `status` | — | `state` u8; `seed_held` u8; counts: gates, rounds, secret nonces, bound channels, held trees, held plans, tower sessions (u16 each); `refused_by_mask` u32; `illegal_callbacks` u32 (section 9); `unexpected_deaths` u16 | Never returns a secret. Used by the tests of 10.1 |
| 0x0003 | `unlock_begin` | `keyfile` (the bytes of `keys.gzk`, at most 4,096; child mode only: in the separated mode the field is empty and the service reads its own copy, 3.4); `guard` (the bytes of `guard.gzg`, at most 65,536); `role` u8; `network` u8 (`gzw_network`) | `token` [16] | 7.1. Mainnet is refused before anything else. The signer keeps the two files' bytes and returns a one-time token that names the unlock page `http://127.0.0.1:<port>/u/<token hex>` for the program's frame. **No passphrase crosses this socket.** There is no restore flag (revsp1a R2-L2): a restore starts only on the signer's page (0x0904, 0x0912) |
| 0x0004 | `lock` | `reason` u8 (1 manual, 2 idle, 3 shutdown) | `wiped`: the counts of `status` before the wipe | 7.3. The signer then writes the clean-exit mark and exits 0 |
| 0x0005 | `config` | `max_feerate` u64; `sweep_ceiling` u64; `sweep_index_cap` u32 | `max_feerate`, `sweep_ceiling`, `sweep_index_cap` in force | 6.4. **May only lower** each value below what is sealed in `signer.gzs`. A higher value is ignored, never refused, so a stale program setting cannot stop the wallet. Raising a value is done only on the signer's own page, after the passphrase (7.1) |
| 0x0006 | `shutdown` | — | — | As `lock` with reason 3, when the program stops |
| 0x0007 | `unlock_result` | — | `outcome` u8 (0 pending, 1 unlocked, 2 wrong passphrase, 3 refused); then, on 1: `role` u8, `network` u8, `epoch` u32, `frozen` u8, `incarnation` u64, `compact_due` u8, `compacted` u8, `host_pub` [33] (host) or zeroes, `account_xpub` [78], `dpk` [32], and `keys`: KC, KM and KN with their nonce keys (section 8) | 7.1. The program polls it (and is told by the page's redirect). A role or network other than the one sealed in `signer.gzs` gives outcome 3 and wipes the seed. A wrong passphrase gives outcome 2, which the program counts in `attempts.gza` (`storage-encryption.md` 12.3) |

### 5.3 Identity and lobby (WORK, `LOBBY`)

Each row is the library function of the same name. Its checks and refusals are those of `signer.md` 2.3 and the header comments, plus 5.10's. Fields are the C parameters in order: `slot` is `scope` [32], `epoch` u32, `key_index` u32; `key` is u8 (`gz_sg_key_t`).

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0101 | `gz_sg_host_pub` | — | `pub` [33] |
| 0x0102 | `gz_sg_slot_add` | `scope` [32]; `role` u8 (the member's `0'` or the host's own pairs at `2'`) | `epoch` u32; `key_index` u32; `contribution_pub` [33]; `factory_pub` [33]; `receive_script` [34]: on the host, the scope's **host receive script** (P-1a, P-4), allocated and pinned in this same request; on a member, the scope's pinned `payout_script` (P-4), allocated by the signer in this same request (5.11 C2) |
| 0x0103 | `gz_sg_slot_drop` | `scope` [32] | — |
| 0x0104 | `gz_sg_gate_open` | `scope` [32]; `digest` [32]; `outer` and `current` (the host-signed terms records whose digest this is) | `factory_pub` [33]. **Refused with `GZ_SG_E_CONFIRM` unless the person confirmed this scope and digest on the signer's page** (5.10 P-8, the AT_JOIN ready; revsp1a R2-H1). The signer recomputes the digest from the terms bytes itself |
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

**`slot_add` also allocates the scope's receive script** (draft 5; revsp1a R4-L1, revsp1b R4-L2; D-signerspec-7).
- On the host, the signer takes the next unused index of its own BIP 86 receive chain below `sweep_index_cap`, pins it to the scope, and returns the script. Every host payout, spare and `close_host_script` of the scope must equal it (P-1a, P-1b, P-4).
- On a member, it does the same and returns the scope's `payout_script`: the member's payout index is the signer's, not the program's (5.11 C2).
- The pin is saved before the reply (6.2), in the same record as the key-index high-water mark.
- An honest program puts the returned script into record 64 (member) or into its proposal and record 92 (host). There is nothing it can name.
- A second `slot_add` for a held scope is refused, as today (`GZ_SG_E_SLOT`). After a restart, the pins come back from `signer.gzs` (6.1), or from the migrated `payout_index` records (7.5).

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
- **In the process,** C10 and C7 come from the signer's own state (6.1), and the check for the round's purpose runs before anything is held (5.10 P-1): the C1 rebuild for creation, C40 for the cooperative close, and a refusal for every purpose the signer has no check for.
- **0x0205, the last signer's deterministic partial** (plan draft 5, 4a: "written to the S1 message set", reversing K20 for this one request). It is the BIP 327 `DeterministicSign` algorithm, refused unless:
  - this party is the last signer of the item in the round's order;
  - `nonces` holds every other signer's public nonce for the item;
  - the round is one of the kinds the plan names (a rotation round with the host last, LADDERING-DESIGN 8.3; a two-party release with the member last, 01 (b′)).

  Every other item uses 0x0202 and 0x0203. Whether `rand` is omitted (LADDERING-DESIGN 8.3: "Kept [I] until BIP 327 is quoted first-hand") is 4a's to decide. The request carries no `rand` field, and the signer draws none until 4a's spec says otherwise. The algorithm needs its own implementation and vectors (01's note: the pinned secp256k1-zkp has no `DeterministicSign`). It stays out of S1's estimate, as the plan counts it in 4a.
- **0x0206, pre-shared nonces** (LADDERING-DESIGN 8.2). They are bound to (`scope`, `window_id`, `checkin_no`) before any round exists. They live only in the signer's memory, never in `signer.gzs` (6.1), and are consumed by a later `round_open` of that window. **The idle lock and pre-shared nonces:** a check-in counts as hold H1 of `local-api.md` 4.10 until its window closes. Otherwise IL-5's drop, which ends the signer (7.3), would destroy them mid-window. Specified with 4a; recorded here as D-s1design-21.
- **0x0207, the design-2 tree hold** (#243 TH-1) is built in the signer from the proposal and terms bytes, with TH-1's checks (scope recomputed, host signatures checked, `round_id` the signer partially signed). In the process the hold, once built, is kept in `signer.gzs` (6.5, row 229).
- **0x0208, key handover** is out of S1. A handover would release a factory scalar, which section 8 forbids. When the 1.0 design adopts it, it becomes a typed operation that releases the scalar only under 01 (b)'s conditions: the member's balance has left the tree by a completed atomic step the signer itself checked, and the scope's tree is never signed again.

  [MILESTONE-ONLY] MT-65, No key handover. Here: the first milestone has no key handover, so 0x0208 is not built. Real 1.0: this request is added if the owner adopts handover, under the conditions above. Designed: `docs/full-scope/01-early-leave.md` 4.3; `docs/notes/signer-process.md` 5.4.

### 5.5 Transport (WORK, `ECDH`)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0301 | `gz_sg_ecdh` | `key` u8 (HOST, CONTRIBUTION, or PROCESS: D-s1design-11); `has_slot` u8; `slot` (if `has_slot`); `point` [33] | `shared` [32] |

The BOLT 8 handshake makes one static-key ECDH per connection (act two for the responder, act three for the initiator), so the per-connection cost of the socket (tens of microseconds) does not matter. Like `hsmd`'s, this request is an oracle while unlocked (1.3).

### 5.6 Host funding (WORK, `FUND`)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0401 | `gz_sg_fund_plan` | `scope` [32]; `participants` (array of factory keys [33], in tree order); `req` (`gzt_funding_request`, canonical, with `funding_script` and amount); `coins` (array, at most `GZT_MAX_COINS`) | `info`; `unsigned_tx` (bytes); `prevouts` (array) |
| 0x0402 | `gz_sg_fund_sign` | `txid` [32] | `tx` (bytes). Needs the host person's confirmation of this plan, or the plan's amount within the funding allowance (5.10 P-8) |
| 0x0403 | `gz_sg_fund_spend_back` | `txid` [32]; `input` u32; `fee` u64 | `tx` (bytes) |
| 0x0405 | `gz_sg_fund_release` | `txid` [32] | — |

`fund_adopt` moves to CONTROL as the migration request 0x0906 (5.10 P-3, 7.5). 0x0404 is not used.

The `max_feerate` ceiling is the signer's own (5.2 `config`, 6.4), never a request field (review A of #71, M3). Plans live in the signer's own state (6.1) and come back at its next start without the program. 5.10 P-3 binds a plan to a round.

### 5.7 The host's INTERIM sweep (WORK, `SWEEP`), milestone-only (MT-68)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0501 | `gz_sg_sweep_hold` | `slot`; `terms` (the build input, canonical); `tree` (canonical); `pin` u32 | — |
| 0x0502 | `gz_sg_sweep_pin` | `scope` [32]; `index` u32 | — |
| 0x0503 | `gz_sg_host_sweep` | `slot`; `inputs` (array of outpoint [36] and sequence u32, at most `GZ_SG_SWEEP_MAX_IN`); `locktime` u32; `wallet_index` u32; `reported_mark` u32; `fee` u64 | `tx` (bytes) |
| 0x0504 | `gz_sg_host_sweep_preview` | as 0x0503 | `txid` [32]; `vsize` u32 |

[MILESTONE-ONLY] MT-68, The host's INTERIM recovery (P5) by host-only timeout. Here: the whole range 0x0501 to 0x05FF, which exists for INTERIM trees (with MT-09, MT-29). Real 1.0: the design-2 host recovery's own typed operations (0x0Bxx; `exit.md` 7.4, open point 40). Designed: `spec/exit.md` 7.4.

**In the process:**

- the held tree and the per-scope pin live in the signer's own state (6.1). That closes `signer.md` 2.3's reported departure, "the pin's durability still rests on the program's journal", within one signer life (1.3);
- the pin passed in `sweep_hold` or `sweep_pin` is accepted only for a scope with no pin in the signer's state. A different one is refused (`GZ_SG_E_SWEEP_DEST`);
- **D38's fallback** (`reported_mark`) stays while the signer cannot read `receive.gzm`. It is removed if the receive mark moves into the signer's state (D-s1design-13).

### 5.8 Channel and payment (WORK, `CHANNEL`, `PAY`)

| # | Function | Request | Reply |
|---|---|---|---|
| 0x0601 | `gz_sg_ch_basepoints` | `scope` [32]; `c` u32 | `basepoints` (`gz_ch_basepoints_t`: five [33]) |
| 0x0602 | `gz_sg_ch_member_point` | `scope` [32]; `c` u32; `funding_txid` [32]; `vout` u32; `n` u64 | `point` [33] |
| 0x0603 | `gz_sg_ch_host_secret` | — | `secret` [32]; `point` [33] (the host's random per-commitment secret, which the host journals, CH-OP-3: a named exception, section 8, D-s1design-22) |
| 0x0604 | `gz_sg_ch_check_secret` | `point` [33]; `secret` [32] | — |
| 0x0605 | `gz_sg_ch_bind` | `slot`; `c` u32; `other_factory` [33]; `kickoff` (bytes); `leaf` (bytes); `payout_index` u32 (draft 5: must equal the index the signer pinned at `slot_add`, 5.3, or 0xFFFFFFFF for "the pinned one"; a named index is kept only for scopes migrated from before S1, 7.5). Until A4 also the last states, the completed signature and `paid`, proved as P-5 "As built" says (MT-85) | `handle` u32; `funding_txid` [32]; `amount` u64; `payout_script` [34] (the script the signer derived and pinned) |
| 0x0606 | `gz_sg_ch_unbind` | `handle` u32 | — |
| 0x0607 | `gz_sg_ch_vnonce` | `handle` u32; `n` u64 | `pubnonce` [66] |
| 0x0608 | `gz_sg_ch_drop_nonces` | `handle` u32 | — |
| 0x0609 | `gz_sg_ch_sign_other` | `handle` u32; `st` (`gz_ch_state_t`, canonical); `n` u64; `paid` (A5: for each payment that goes as fulfilled, its secret [32], amount u64 and expiry u32; P-5); `their_vnonce` [66]; `pay` (for each HTLC this side newly offers: its payment hash and the invoice bytes, or the forwarded channel and HTLC id on a host; 5.10 P-7, P-8) | `signed` (`gz_sg_ch_signed_t`: `psig` [98], `txid` [32], `n_htlc` u32, HTLC txids and signatures) |
| 0x060A | `gz_sg_ch_complete` | `handle` u32; `st`; `n` u64; `paid` (as 0x0609); `their_psig` [98] | `sig` [64]; `txid` [32] |
| 0x060B | `gz_sg_ch_penalties` | `handle` u32; `st`; `secret` [32] | `penalties` (array of `gz_ch_penalty_signed_t`, at most `GZ_CH_MAX_PENALTY`) |
| 0x060C | `gz_sg_ch_sign_own` | `handle` u32; `st`; `n` u64; `preimages` (array of [32], at most `GZ_CH_MAX_HTLC`) | `own` (`gz_sg_ch_own_t`) |
| 0x060D | `gz_sg_ch_rollback` | `handle` u32; `n` u64; `prev_txid` [32] | — |
| 0x060E | `gz_sg_ch_member_secret` | `handle` u32; `n` u64 | `secret` [32] (a per-commitment secret for `revoke_and_ack`, sent to the host at once; section 8) |
| 0x060F | `gz_sg_ch_point` | `handle` u32; `n` u64 | `point` [33] |
| 0x0610 | reserved | — | — |
| 0x0611 | `gz_sg_ch_host_penalties` (S1-16; fix round 2): the host's penalties against a member's revoked commitment (`exit.md` H14) | `handle` u32; `n` u64; the member's per-commitment secret [32] | the penalty ladder, paying only the host's pinned script (5.10 P-4c) |
| 0x0612 | reserved: the member's `to_local` sweep and second-stage sweeps (delayed-payment basepoint, `keys.md` 12.1). **Proposed, not allowed** (job sweeps, 2026-12-24, D-sweeps-1 [OPTIONS][CRITICAL]; the allow list does not grow without the owner's yes). **Narrowed in fix round 1 of #410: nothing the check judges by comes from the request.** The signer signs a sweep only when: (1) **the channel state is its own**: `handle` names a bound channel for which the signer itself completed own commitment `n` (the `own_done` it keeps), and it rebuilds that commitment and its HTLC-success and HTLC-timeout transactions from the state it recorded at that completion, never from a state in the request; a request for another `n` or an unknown `handle` is refused; (2) every input is one of those outputs (`to_local`, or a second-stage output 0), named once, with nSequence exactly its delay; (3) version 2, locktime 0, empty scriptSigs, exactly one output, of at least 330 sat; (4) **the destination is its own and bounded**: the output pays the BIP 86 key-path script of m/86'/coin'/0'/0/`index` that the signer derives itself from its seed, with `index` below 1,000 (compiled in, `GZ_SG_MSWEEP_INDEX_MAX`: job sweeps3; the signer's index cap setting can only lower it, where before a signer started with the cap at 2^31 paid index 0x7ffffff0), below **the signer's own receive mark** + 20 (the wallet's gap window), and equal to the index pinned for the channel once a sweep of it was signed (the first signature pins it: one destination per channel, `exit.md` 3.4 "One allocator", register row 89). **The mark is never a request field** (job sweeps2, D-sweeps2-1): it is one past the highest receive index the signer has itself pinned, a slot's payout index (5.10 P-4c) or a channel's sweep index, so with nothing pinned the window is indexes 0 to 19. **This refuses honest sweeps** (job sweeps3, D-sweeps3-2; reviews of #410): the wallet's own mark also counts every ordinary receive address, which the signer never sees, and in today's program the rounds' payout pins are in another signer than the channels', so a wallet that gave out 20 addresses or more is refused at every try and after every restart; the window is not widened for it, the cure is A2 (the signer hands out the receive indexes) with A4 (its mark and pins sealed), and until then the engine tells the member (`exit.md` 6.3 step 7, Signing); (5) **the fee is bounded by the signer's own policy**: at least 1, at most ⌈`max_feerate` × vsize / 1000⌉ AND at most `max_fee`, both signer settings fixed at its start (`msweep_ceiling`, default 50,000 sat/kvB, and `msweep_fee_max`, default 10,000 sat; a start with either above its compiled bound, 1,000,000 sat/kvB and 100,000 sat, is refused: D-sweeps2-3), never request fields (a request ceiling once let 59,670 sat through); **and by limits compiled into the check, whatever those settings** (job sweeps3, D-sweeps3-1): at most 7,000 sat for each input, at most a quarter of the swept value, and a recorded state of at most 9 swept outputs, so all the sweeps of one channel together pay at most 63,000 sat, however many are asked and across any restart (each output is spent once; no record is needed for it). **The worst case for one member:** this signer binds at most 16 channels at once (`GZ_SG_CH_MAX`) and a hacked program can leave them all, so at most 16 x 63,000 = 1,008,000 sat, and in each channel never more than a quarter of the coins swept. That fee need not be wasted: it goes to whoever mines the sweep, so a miner who helps the hacked program receives it. And "returned" is final after 144 blocks: chain sources that lie about it for that whole time make the wallet stop sending a sweep that never confirmed, with the coins still in the old output and still the member's alone. A recorded state with more than 9 swept outputs is refused with `GZ_SG_E_LIMIT`; (6) **the key is its own**: it signs with the delayed-payment key it derives itself for that commitment, and only an input whose script carries exactly that key; (7) **one exit a channel, kept in its own record**: the first signature records the funding outpoint, `n` and the index, and every later request for that channel must name the same `n` and index; the record also counts the signatures and keeps the highest fee signed (neither is a limit: the total fee is bounded by (5) without a record). Within one run only: after a restart the signer takes its last commitment from the program's journal (MT-85), so it can be shown an older, revoked one and would sign its sweep; that adds no loss to MT-85's own gap (the revoked commitment itself can already be published). Anything wider is refused and nothing is signed, recorded or pinned. **After a restart** the record and the mark are gone, as the last channel states are (MT-85): until A4 seals them in the signer's file, a restarted signer bounds the index by the cap and by the pins made since the restart, and a compromised program could then have the sweep signed to another of the wallet's own first indexes (never to a script that is not the wallet's own); MT-69's `round_id` is the same kind of gap. **Built (job sweeps2) as `signer/chan_sweep.c`, and off:** the shipped entry `gz_sg_ch_sweep` refuses every request with `GZ_SG_E_KIND` and its object holds no signing call (`signer_msweep_off`, `signer_msweep_off_guard`); the operation itself is compiled only where `GZ_SWEEP_TEST_HOOK` is defined, on test targets (`test_signer_msweep`, `test_signer_hold_solo`, and the drivers' library `gazpacho_signer_sweep_test_hook`). Refusals proven by `signer_msweep`, `hostile_signer_msweep` and `hostile_sweep_signer`; the check's own mutants (`swp-*`, `wallet/sweep/src/sweep.c`) run with the signer's (`signer/tests/mutants.d/msweep.txt`, job sweeps3) | `handle` u32; `n` u64; the sweep's unsigned bytes; the receive index | `sigs` (one [64] per input), the txid, the fee |
| 0x0613 | reserved: HTLC-timeout and direct claims (HTLC basepoint) | — | — |
| 0x0614 | reserved: the wallet-funded anchor child (anchor key `A_m` and BIP 86 wallet inputs) | — | — |
| 0x0615 | reserved: the host's mirror of 0x0612 to 0x0614 (its own scripts) | — | — |
| 0x0616 | reserved: C12 exception 1, the earlier epoch's `5'` penalty (`keys.md` 12.2), mask `C12` | — | — |
| 0x0617 | reserved: C12 exception 2, the sweep of a confirmed commitment after a restore (`keys.md` 12.2), mask `C12` | — | — |
| 0x0618 | reserved: the host's mirror of 0x0617 (`keys.md` 12.2, an [UNCLEAR] there) | — | — |
| 0x0619 | `gz_sg_ch_index` | `slot`; `c` u32 (`d2-open.md` 4.1: the signer records c for the slot's scope; every per-c request above names the caller's `scope` and is refused for a c recorded for another) | — |
| 0x061A | `gz_sg_ch_state_blob` (fix round 1, S1-15) | `handle` u32; `n` u64 | `locator` [16]; `encrypted_blob` (bytes, the session's `state_blob_size`); `store_sig` [64] (5.10 P-4b) |
| 0x061B | `gz_sg_ch_tower_receipt` (fix round 1, S1-15) | `handle` u32; `n` u64; `stored` (record 26, canonical) | — (5.10 P-4b; refused unless the tower key is pinned on the page and the blob hash is the signer's own) |
| 0x0701 | `gz_sg_ch_node_id` | `scope` [32]; `c` u32 | `id` [33] |
| 0x0702 | `gz_sg_ch_onion_ecdh` | `scope` [32]; `c` u32; `point` [33] | `ss` [32] |
| 0x0703 | `gz_sg_ch_invoice` | `scope` [32]; `c` u32; `inv` (`bolt11_invoice_t` fields, canonical) | `invoice` (bytes, at most 2,048) |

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

**P-1. A check for every round purpose, before any round signature** (`signer.md` D9, 10; `safety-rule.md` C1, C40; revsp1a R2-H2).

`round_open` reads the purpose from the `def` (`gz_sign_def_t.purpose`, inside the round identifier, `PROTOCOL.md` 10.5) and runs that purpose's check. **A purpose with no check in the signer is refused** (`GZ_SG_E_ROUND`, nothing held), so a new purpose is closed until its check is written into the signer. That is fail closed:

| Purpose (`PROTOCOL.md` 10.5) | The signer's check | Status at S1 |
|---|---|---|
| 1 creation | P-1a below: the C1 rebuild | checked |
| 4 cooperative close (`close.md`) | P-1b below: C40 on the signer's own channel state (member), and the host's own output to its pinned receive script (host) | checked, both roles, from A1b; **refused, both roles, before A1b** (fix round 2: S1-A ships without A1b, 11.1) |
| 2 leaf change and sale (1.0's receiving-room phase) | none yet | **refused** |
| 3 layer update (M4) | none yet | **refused** |
| 5 move to the next factory: rotation and close-into-next (LADDERING-DESIGN 8; `move.md`, M4) | P-1c below: specified here, built by 4a | **refused** until 4a builds P-1c into the signer |
| any other | — | **refused** |

**P-1a. Creation: the member's C1 rebuild.**

`round_open` on a member takes, besides the `def`:

- the host-signed `round_propose` bytes;
- the scope's host-signed outer and current terms records.

Before it holds anything, the signer:

1. recomputes `scope` as the outer digest of the terms bytes, as TH-1 does (#243). It must be the slot's scope.
2. takes the host key from those terms, never from the program, and verifies the terms' signatures and the proposal's record-240 signature under it.
3. checks that the terms are the ones the member accepted: the outer and current digests equal those of the member's own `ready`, which the signer itself signed and recorded (P-2, kind 22; C8a in 5.11); under AT_JOIN, the gate's digest equals the current terms' digest, and the gate was opened only after the person confirmed that digest on the signer's page (P-8), so a compromised program cannot open it on terms the person never saw (revsp1a R2-H1); under AUTO and WHEN_UNLOCKED, the current values are within the outer ranges the member's seat binding committed to. **Until S1-11** the person's AT_JOIN confirmation is the program's word (MT-76, 11.1).
4. rebuilds the round's whole tree and payouts with core/tree's own builders, linked into the signer as `gz_sg_sweep_hold`'s builder is today, from those terms, the proposal's fields and its own keys. For INTERIM that is `gz_tree_build`. For design 2 it is the rebuild `signer/hold.c` already runs for the tree hold (`hold_build`: `gz_tree_params_profile`, `gz_tree_build`, `gz_tree_d2_tree_check`, `gz_tree_payouts`, `gz_tree_d2_round_id`), made one function that both `gz_sg_tree_hold` and `round_open` call, and widened with the checks `hold_build` does not run today: `gz_tree_d2_amounts`, `gz_tree_d2_payout_check`, `gz_tree_d2_end_height`, and the tree form's own checks, taken from the records as `docs/design-2026-12/SOLO-TREE.md` 2 tells the forms apart (5.11, 5.12). In a new design-2 creation proposal (`round_open`) it accepts only what the member's own check accepts in the same build: from solo-6 (SOLO-TREE 6, the order rule), record 54 `leaf_form` = 1 with records 52 and 56 absent (record 56 refused even with every entry 0, MT-79), builder version 3 and C8's solo rows (`safety-rule.md` 3a); before solo-6, record 52 = 1 with `gz_tree_r1_amounts` and `gz_tree_r1_spare_payouts`. The leaf-pair checks (record 52 = 1, or rule 0 with neither record) stay for the hold of a factory saved under them (MT-78); records that match no row of SOLO-TREE 2 are refused. The import's second rebuild stays in the program (D-signerspec-4).
5. runs core/tree's member rules against the accepted terms: those of `gz_tree_member_check` that need no chain view and no import, check by check as 5.11 lists them. That checks the member's leaf, its channel output (2-of-2 of its own factory key and the host's), its payout to the member's pinned `payout_script` (P-4) and its amounts. Where `gz_tree_member_check` needs the import (`import_build`, `import_distribution`), the signer passes nothing and the call refuses unless core/tree gains a mode without them. S1-A adds that mode, `GZ_TREE_CHECK_NO_IMPORT`, used only by the signer; the program keeps calling with the import (D-signerspec-4).
6. compares every item of the program's `def` with the rebuild, byte for byte: transactions, signers, merkle roots and spent outputs. Any difference refuses with `GZ_SG_E_ROUND`.

Only then does it record the round (C10) and the `round_id`, and allow nonces. The host's `round_open` runs steps 1, 2, 4 and 6 against its own terms (the host built the proposal, so step 5's member check does not apply to it). That way a host signer also signs only the tree its terms give.

**The host's own destinations in a creation round** (revsp1b R3-H1, last point). In its rebuild (step 4) the host signer derives every output that pays the host from its own keys: the host-only timeout leaves and the stock outputs from its slot keys at `2'`, and any key-path payout to the host (a design-2 payout item, a spare) from **the host's receive script for that scope**. That script is the BIP 86 script of the signer's own receive chain, at an index below `sweep_index_cap` that the signer allocates itself and pins per scope in `signer.gzs` at the scope's `slot_add`, which returns it (5.3; P-4, host side). If the terms or the proposal carry a host script field, it must equal the pinned script; there is nothing the program can name. A change to `current` terms changes amounts, never a host destination. Its money effect reaches the chain only through `fund_sign`, which needs the host person's confirmation of the total and every member's opening balance (P-3, P-8 kind 3).

- Test SP-10: a fault-injected program hands `round_open` a `def` whose member leaf pays the host. The signer refuses, no nonce or `psig` leaves, and in the regtest run the member's balance output is unchanged to the satoshi.
- Mutant `sg-c1-skip`.

**P-1b. The cooperative close (purpose 4): C40 in the signer** (`close.md` 5; `core/node/closeslot.c:797-861`, `close_def` at `:1094`).

The member's `round_open` for a close takes the `def`, the host-signed `round_propose` of the close profile (records 90 to 96, `close.md` 6.3) and the scope. Before it holds anything, the signer runs the checks of C40 that rest on money, on its own state, never on the program's:

- **CCL-2 and CCL-5, CCL-6:** the participants, funding outpoint, amount and script equal those of the scope's held tree (6.1), and the signer rebuilds the close itself (`close.md` 3) from the proposal's amounts, `close_host_script` and `close_feerate`, the held tree's payout scripts and its held funding data. Every item of the `def` must equal the rebuild byte for byte.
- **CCL-7, its own amount:** the proposal's amount at the member's position equals exactly **b**, the main output of the last commitment pair the signer itself completed for that channel, from **its own channel state** in `signer.gzs` (P-5), not from the program's journal.
- **CCL-8, its own output:** if b > 0, exactly one output pays the scope's pinned `payout_script` (P-4), with value b. If b = 0, no output pays it.
- **CCL-9 to CCL-11:** every non-anchor output is `OP_1 0x20 <32 bytes>` and at least 330 sat; the member outputs' scripts are the held tree's, pairwise distinct; the fee is exactly C40's formula, within the signer's `max_feerate`; V ≤ 10,000 vbytes.
- **CCL-4 (the money part):** the signer's own channel state has no HTLC pending in either direction, and both commitments are at the same number.
- **CCL-14:** every member's `close_answer` in record 96 verifies under its contribution key from the held tree, and the member's own states its b.

The chain and time checks (CCL-3), the approval and gate (CCL-13) and the one-attempt rule (CCL-12) stay the engine's: they protect liveness, not the member's amount.

**The host side of a close** (revsp1b R3-H1). `close.md` lets the host choose `close_host_script` (record 92, any `OP_1 0x20 <32 bytes>`, `close.md:253`), and the close pays the host "the rest" (`close.md:5`); in the Slice 1.5 form it pays the host alone (`close.md:84`). No member checks the host's output. So the host's `round_open` for purpose 4 runs, before it holds anything:

- the same rebuild as the member (CCL-2, CCL-5, CCL-6), from the scope's held tree and the proposal, compared byte for byte with the `def`;
- **`close_host_script`** must equal the host's receive script pinned for that scope (P-1a, the host's own destinations; P-4). The host engine has it from `slot_add`'s `receive_script` reply (5.3), so an honest program always proposes it;
- **every member output** pays that member's held `payout_script` with exactly that member's main balance from the last commitment pair **the host signer** completed on that channel (its own P-5 state), and no HTLC is pending on any channel of the scope;
- **the host's amount** equals the funding amount, less the members' amounts, less C40's fee (CCL-10); in the Slice 1.5 form, the funding amount less the fee. The fee rate is within the signer's `max_feerate`;
- no other output except the P2A anchor.

Any difference refuses with `GZ_SG_E_ROUND`, and nothing is held.

- Test SP-18:
  - a close `def` paying the member 10,000 sat less than b, and one paying its output to the host's script, are each refused on the member;
  - a host close whose `close_host_script` is an outside key, and one whose host amount is 10,000 sat short with an extra output, are each refused on the host (SP-18b).

  In every case no nonce or `psig` leaves, the channel is not paused, and the factory's funding output stays unspent on regtest. A correct close then confirms paying exactly b to each member's pinned script and the rest to the host's pinned receive script, to the satoshi.
- Mutants `sg-close-unchecked`, `sg-host-close-unchecked`, `sg-host-dest-from-terms`.

**P-1c. The move to the next factory (purpose 5), to be built into the signer by 4a** (LADDERING-DESIGN 8, `move.md`).

Rotation, and close-into-next with its carried balance (4b), are signed through 0x0201 to 0x0205. The signer refuses purpose 5 until 4a builds this check into it, in the same piece that first signs a purpose-5 round:

- the signer rebuilds every purpose-5 item from the transactions it holds (LADDERING-DESIGN 8: C2, C3, C7, C8 and C13 applied to purpose 5);
- the member's opening balance in the next factory equals its carried balance, taken from **its own** last completed channel state in `signer.gzs`, less only the fee share the terms state;
- that balance is paid to a leaf whose channel output is 2-of-2 of the member's new factory key (allocated by `slot_add`, 5.3) and the host's;
- the old factory's outputs that the move spends pay nothing to any script but the next factory's funding and the anchors.

Test SP-19: a purpose-2, -3 or -5 round, and one of purpose 9, is refused at S1, with no nonce. Mutant `sg-purpose-default-allow`. When 4a builds P-1c, it adds a test in which the next factory's leaf carries 10,000 sat less than the carried balance and is refused.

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
  - it has made the host's partial signature for every item of that round that the host signs. The signer seals a **"partials complete" record** (the round id and the tree digest) before the last of those partials leaves, so the evidence survives a lock or a restart. The secret nonces do not survive (D-s1design-14), so without the record such a round could never be funded (revsp1b R2-L3);
  - no other plan of the scope was signed;
  - the host person confirmed this plan on the signer's page, or its amount fits the funding allowance they set there (P-8).

  That puts "the host funds last" (`safety-rule.md` 4.3, H1) inside the signer as far as the signer can see it. It cannot see the members' acks, which stay the engine's check.
- Spend-backs pay only the signer's own next receive script, as `signer.md` 2.3 already says. **Fix round 1 (revsgnb H1, step 2):** once the host has made any partial signature for a round bound to the plan, `fund_spend_back` for that plan needs the host person's confirmation on the signer's page (P-8 kind 3, with the summary "spend back the funding of round R, after the members' trees were signed"), and the signer then marks every channel of that scope **unfunded**: no HTLC on those channels backs a forward or clears exposure (P-7). Before any partial, a spend-back stays automatic, as now: no member holds anything yet.
- `fund_adopt` becomes the CONTROL request **0x0906**. It is allowed only while `signer.gzs` holds no plan and no C10 record, so only at the one-time migration of 7.5, and is refused afterwards. It keeps `signer.md` 2.3's checks 1-5, and a plan it adopts still needs a held round for `fund_sign`.
- Test SP-12:
  - `fund_plan` to a script of no held round is refused;
  - `fund_sign` before the host's partials is refused;
  - `fund_sign` without a confirmation and above the allowance is refused;
  - `fund_adopt` after the first sealed record is refused;
  - `fund_spend_back` after the host's first partial and without a confirmation is refused, no transaction leaves, and the funding outpoint stays as it was; with a confirmation it is signed, and a forward backed by an HTLC on that scope's channels is then refused (fix round 1).

  In each case no transaction leaves and the wallet's coins are unspent (regtest: `listunspent` unchanged). A restart between the last partial and `fund_sign` still funds the round, and the funding txid confirms.
- Mutants `sg-fund-any-script`, `sg-spend-back-after-partials` (fix round 1).

**P-4. Every penalty, sweep and claim pays only a script the signer derived and pinned** (revsp1a H-1 failure 2; revsp1b M4).

- The member's `payout_script` (`exit.md` 3.4, CH-OP-1) is the BIP 86 key-path script of the receive chain (`keys.md` 5). Draft 5: **the signer chooses the index** at `slot_add` (5.3), below `sweep_index_cap`, and derives the script itself.
- The script is **pinned per scope** in `signer.gzs` at that `slot_add`. A later request for the scope that names another index (`ch_bind`'s `payout_index`, kept only for migrated scopes, 7.5) is refused (`GZ_SG_E_SWEEP_DEST`).
- The pinned script must equal the member's payout script in the held tree (P-1, TH-1).
- **Host side** (revsp1b R3-H1): the host's receive script per scope is allocated by the signer from its own receive chain, below `sweep_index_cap`, and pinned at the scope's `slot_add`, which returns it (5.3). It is the only host destination a creation, design-2 or close item may pay, besides outputs to the host's own slot keys (P-1a, P-1b).
- `ch_penalties`, `ch_sign_own`'s children and every reserved channel request of 5.8 pay only that script or the signer's own receive chain.
- Test SP-13: a bind naming another index after the first is refused; a penalty's output script equals the pinned script; the regtest penalty pays it the swept amount less the fee, to the satoshi.
- Mutant `sg-payout-from-caller`.

**P-4b. Penalties that do not depend on the program asking** (fix round 1; revsgnb H3; slice S1-15). P-4 makes every penalty pay the pinned script, but only if someone broadcasts it. The signer cannot broadcast, and a compromised member program can stay silent, so the penalty must already sit at a tower the program cannot fake before the member's balance grows further.

1. **The signer builds the state blob.** At each revocation (the member receives the host's per-commitment secret for commitment `n`, and the signer checks it against the point it holds in P-5's state), the signer builds the penalty ladders for the host's commitment `n` itself (P-4's pinned script), builds `watchtower.md` 2.2's plaintext, pads it to the session's `state_blob_size`, and encrypts it as 2.1 says: key `SHA256(T)`, locator `T[0..16]`, where `T` is that commitment's txid, which the signer computed. Nothing in it needs `backup_root`, so D-s1design-8 is unchanged for backup blobs; for state blobs the program now only carries bytes. The new WORK request **0x061A `ch_state_blob`** (`handle`; `n`) returns `locator`, `encrypted_blob` and the 0x0802 STORE signature over them; 0x061A and 0x061B are unused on `main`, on every open branch and in the local clones (checked 2026-12-17). The plaintext never leaves the signer.
2. **The receipt gate.** For a channel whose member balance, in the next state, would be above `UNPROTECTED_MAX`, the signer refuses `ch_sign_other` and `ch_complete` for state `n + 2` or later (`GZ_SG_E_LIMIT`) until it holds a `stored` answer (`watchtower.md` 5, record 26) for the blob of commitment `n` that:
   - verifies under a tower static key **pinned on the signer's page** (P-8 kind 17), not one the program names;
   - names the session key the signer derived (0x0801), the signer's own locator and kind 1, and `SHA256(encrypted_blob)` equal to the blob the signer built;
   - comes from a tower the person did not mark as the host's (the counting copy of `watchtower.md` 7.2). The signer cannot tell who runs a tower. The page and the help say, where the tower key is pinned, that **the tower must be run independently of the host**: a host-run tower under another name gives receipts and never penalizes (fix round 2; revsgnb R1-L2).

   The program delivers the answer with the new request **0x061B `ch_tower_receipt`**. This moves `exit.md` CH-20 (b) from the program into the signer. At or below `UNPROTECTED_MAX`, no receipt is needed, as in CH-20 (b).
3. **What is left.** A silent program can still stall the channel (liveness), and the tower must be live and honest. The newest state is never revoked, so it needs no blob. The member's loss at a breach is therefore at most what CH-20 already accepts: `UNPROTECTED_MAX`, or the change of one state while the tower stores it.

Until S1-15 merges, the sealed balance cap of A5 bounds the loss (1.3, 11.1).

- Test SP-24 (regtest): the program stays silent and uploads garbage blobs; the signer refuses state `n + 2` above `UNPROTECTED_MAX` without a receipt (the member's balance is unchanged to the satoshi); with the real blob stored, the host broadcasts revoked commitment `n`, the tower's penalty confirms, and it pays the member's pinned script the channel's capacity less the fee, to the satoshi. A receipt signed by an unpinned key, or over another blob hash, is refused.
- Mutants `sg-receipt-skip`, `sg-receipt-any-tower`, `sg-blob-hash-unchecked`.

**P-4c. The host's own penalties, and the host-side receipt gate** (fix round 2; revsgnb R1-H1, D-revsgnb-4; slice **S1-16**). The host has no penalty against a member's revoked commitment today: 0x0611 is reserved (5.8, `exit.md` H14). So a member can broadcast any revoked state at no risk, and the host's channel balance (and every forward that it backed) can be taken back. S1-16 builds:

1. **0x0611 `ch_host_penalties`**, the mirror of the member's 0x060B: the host signer signs, at each revocation of a member commitment `n`, the penalty ladder for that commitment, paying only the host's receive script pinned for the scope under account `1'` (P-4). It checks the member's per-commitment secret against the point it holds in P-5's state.
2. **The host-side receipt gate,** the mirror of P-4b: the host signer builds the state blob for the member's revoked commitment `n` itself (0x061A on the host role) and refuses to sign the channel's state `n + 2` or later while the host's balance in it is above `UNPROTECTED_MAX`, until it holds a `stored` receipt (0x061B) from a tower pinned on the **host person's** page and not marked as the host's own. The same independence note as P-4b applies, here with the operator independent of the host's server.
3. **P-7's automatic clearing** uses these receipts (P-7 above).

What is left: the tower must be live and honest; the host's loss at a breach is then at most what CH-20 accepts on the host's side.

- Test SP-25 (regtest): a member the host program controls broadcasts revoked commitment `n`; with S1-16 the host's tower penalty confirms and pays the host's pinned script the capacity less the fee, to the satoshi; without a receipt the host signer refuses state `n + 2` above the cap, and the host's balance is unchanged to the satoshi.
- Mutants `sg-host-penalty-dest`, `sg-host-receipt-skip`.

**P-5. The HTLC rule for channel states** (VLS's "no unbalanced transfer"; revsp1b M4). The signer keeps, per bound channel in `signer.gzs`, the member's balance and HTLC set of the last state it signed or completed. A new state `n + 1` is refused (`GZ_SG_E_KIND`, nothing signed) if the member's balance falls by anything other than:

- a new HTLC the member offers;
- an HTLC the host offered being failed back, or one the member offered being fulfilled, where the fulfilment carries the preimage, which the signer checks against the payment hash;
- the fee change of `channel.md`'s fee rule, within its bounds.

The host's balance is checked the same way on the host. This stops a program from simply signing balance over to the other side. A new HTLC this side offers must also pass P-7 (host) or P-8 (a payment), so an HTLC to an attacker's invoice needs the person's confirmation.

- Test SP-14: a state that moves 10,000 sat from the member's balance to the host's with no HTLC is refused, and the last completed state's balances stay as they were.
- Mutant `sg-htlc-rule-skip`.

**As built (A5, `signer/chan_balance.c`; tentative; D-a5-1 to D-a5-16).**

- **Two last states, not one.** The two commitments of a channel move apart: a payment is on one side before the other. The signer keeps the whole last state of its own commitment (completed) and of the other side's (signed), and on a host the other side's one before it, for a rollback. Each next state is judged against the last one on its own side.
- **The derived balance.** The next balance must be exactly: the last one, less each new payment the member offers, plus each payment the member offered that is gone without its secret (failed), plus each payment the host offered that is gone with its secret (fulfilled). One sat more or less is `GZ_SG_E_KIND`, on both roles, before any nonce is used. A change of fee moves nothing of the member's.
- **The secrets.** `ch_sign_other` and `ch_complete` carry `paid`: for each payment that goes as fulfilled, its secret, amount and expiry (the last two because two payments may share one hash). The signer hashes the secret itself; one entry proves one payment. No new request and no new signing purpose.
- **Order.** The next number is the last one plus one, and the first is 0. The other side's latest commitment again, with the same txid, is a resend and moves nothing.
- **What the balance is paid to** never changes: both sides' basepoints, `member_K`, `W`, `W_host`. The member's signer does not take `member_K` from the program even at commitment 0: it must be the key of the member's own payout script, which the signer derived for the tree hold (`channel.md` CH-16 allows that key), else `GZ_SG_E_KIND`. No new purpose.
- **The penalty rate** of every state is the profile's (`channel.md` 10.3a). Another rate would trim a payment of any size to the miner's fee, and no penalty is built at it: `GZ_SG_E_KIND`.
- **Commitment 0** credits nothing and holds no payment (C3).
- **The cap (C3) and CH-14.** The balance and every pending payment of either side together stay within the capacity (the output less P(R), at the tree fee rate of the signer's own hold; both roles) and, **in the member's signer only**, within `UNPROTECTED_MAX` (1% of the capacity, at most 10,000 sat): `GZ_SG_E_LIMIT`. The member's own pending payments count because they come back if they fail. A sum above the cap that is not above the last one on that side is signed, so a channel above its cap can still go down. Nothing in the shipped library raises the cap; the page will (S1-11).
- **What the member can still lose because the host's signer does not check the cap: nothing.** The cap bounds the member's loss, and the member's signer checks it on both commitments: it completes none of its own and signs none of the host's above it. A commitment needs both signatures, so none above the cap is ever complete on either side, whatever the host's signer signed.
- **A refusal at a limit never closes the channel** (`channel.md` 7.4). The host's engine asks L5 before it offers, with every payment still on a commitment, one failed back included; the member refuses by the same sum; and should a signer still answer `GZ_SG_E_LIMIT`, the member refuses the host's new payments (`update_refused`) or, for the host's commitment, leaves it owed. In 10,000 random histories of two honest programs at the cap, with restarts and lost connections (`test_signer_balance race`), no channel failed and no signer refused.
- **A rollback (7.4)** returns to the state the signer kept, once, and only when the caller names that state's txid.
- **A second bind in one life.** An unbind or a dropped slot forgets the channel but not where it stood: for each funding outpoint the signer keeps, until it ends, both numbers and a digest of each last state (balance, every payment, keys, points, delays, rates). A bind of that outpoint at any other numbers, none included, is `GZ_SG_E_NUMBER`, and with another state `GZ_SG_E_KIND`; the same journal binds again as before. At most 1,024 outpoints in one life (as many as the channel-index register holds); the next is refused (`GZ_SG_E_SLOT`) until the signer restarts, and none is dropped to make room.
- **A completed commitment with nothing signed for the other side** never binds: no honest journal has it.
- **A restart.** Until A4 the last states come back from the program's journal, and none is taken at its word:
  - the own state must rebuild to a commitment that the completed signature signs under the channel's 2-of-2 key, which nobody makes without this signer; a member's must carry its own point for that number;
  - the other side's state must rebuild to the txid signed, and show the balance that follows from the own state and the payments between the two, each only in the direction the update protocol allows;
  - with nothing completed, only a host's signature of the member's commitment 0 stands alone, as it opens.

[MILESTONE-ONLY] MT-85, The signer takes a channel's last states from the program's journal at a restart. Here: `gz_sg_ch_bind` proves the states it is given and that they agree, but after a restart of the signer the whole journal of an earlier moment, every part true, still binds, and so does an EMPTY one, because the signer keeps nothing of its own across a restart: each time, a hacked program working with the host can take the member's whole balance in the channel and its pending payments, up to the cap (not within one life of the signer, whatever is unbound and bound again); allowed only while the zero-balance gate keeps every member at zero. Real 1.0: the signer's own sealed file holds the last completed pair and the cap (S1-A piece A4), and the bind takes no state from the program. Designed: `docs/notes/signer-process.md` 11.1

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

**P-7. A host's outgoing HTLC forwards or is the person's** (revsp1a R2-M1; VLS's forward rule; D-s1design-32).

On a host, `ch_sign_other` for a state in which the host newly offers an HTLC to a member is allowed only when one of these holds for that HTLC:

- **a forward:** the `pay` field names an incoming HTLC on another channel bound in this signer with the same payment hash, an amount at least the outgoing one (the difference is the host's fee), and an expiry at least the outgoing expiry plus the host's `cltv_expiry_delta`. That incoming HTLC must be in a commitment the signer itself completed (P-5's state). **Fix round 1 (revsgnb H1):** once S1-14 is built, the incoming channel's factory must also be **known funded**: the signer holds a burial proof of its funding (block headers from its sealed checkpoint, the merkle path, the block's signet signature; S1-14), and the scope is not marked unfunded (P-3). Until S1-14, a factory's funding is the program's word, and the only bound is the exposure limit with page-only clearing below. Each incoming HTLC backs at most one outgoing HTLC, and the signer records the pairing in `signer.gzs`. **The pairing lives until the incoming HTLC is settled**, not until either side is (revsp1a R3-M2, revsp1b R3-M1). Once the outgoing HTLC is failed, the incoming one is free to be failed back or to back another outgoing HTLC;
- **the host's own payment,** confirmed on the signer's page or within the allowance (P-8).

**After the outgoing HTLC is fulfilled** (P-5 saw its preimage, which the signer keeps with the pairing):

- the host signer refuses any state on the incoming channel that removes the paired incoming HTLC other than by fulfilment with that preimage. On the host that adds a rule to P-5: a member-offered HTLC may be failed back only if it is not the incoming side of a pairing whose outgoing side was fulfilled;
- the pairing counts as **open exposure** until **the host person clears it on the signer's page** (fix round 1; revsgnb H1). The signer marks a pairing **ready to clear**, never cleared, when either:
  - the incoming HTLC's fulfilment is in a commitment the signer completed; or
  - the signer has signed the host's HTLC-success claim for that incoming HTLC with that preimage (0x0615). This is the honest on-chain path after a member's force-close, where no such commitment ever exists (draft 5; revsp1a R4-L2).

  The page lists the ready pairings with their amounts and incoming factories, and one passphrase entry clears them all (P-8 kind 16, "clear forwarding exposure"; kind 16 is the first number after draft 5's reserved 5-15). Why the page: an off-chain fulfilment on a factory never funded is no money, and the signer cannot tell until S1-14. **Clearing stays on the page after S1-14** (fix round 2; revsgnb R1-H1, D-revsgnb-4). A burial proof shows the incoming factory is funded, not that the member cannot take the incoming HTLC back by broadcasting a revoked commitment of the incoming channel, and the host has no penalty against a member until 0x0611 exists. **Once S1-14 and S1-16 have both merged,** a ready pairing clears without the page only when its incoming factory holds a burial proof **and** the host signer holds a pinned tower's receipt (P-4c) for the host's penalty against every revoked member commitment of the incoming channel up to and including the one the fulfilment revoked; any other ready pairing waits for the page. Until then, the host's loss is at most the limit between two clearings, and the page says that a clearing can still be undone by a breach.

  The sum of open exposure must stay at or below the **forwarding exposure limit**, sealed in `signer.gzs` and raised only on the signer's page (6.4). **Its default is 0**, at set-up and at migration (7.5): no forward is signed until the host person sets a limit, which fails closed (draft 5; revsp1b R4-L3). A new forward that could raise the open exposure above the limit, counting the new outgoing amount as if fulfilled, is refused with the new code **`GZ_SG_E_LIMIT` (103)**, not `GZ_SG_E_CONFIRM`, because no confirmation lifts it: only a settlement, or a higher limit set on the page. 103 is unused on `main`, on every open branch and in the local job clones (checked 2026-12-17);
- the signer will also sign the host's HTLC-success claim for the incoming HTLC with that preimage (the host's mirror, 0x0615, under P-4's rules) whenever asked. **0x0615 is still reserved** (5.8). Until it is built, an honest host whose member force-closes after the outgoing HTLC was fulfilled cannot claim the incoming one on chain, and loses up to the exposure limit. So P-7's on-chain claim depends on 0x0615, and S1-10 builds 0x0615's HTLC-success part with P-7 (draft 5; revsp1b R4-L4).

**What is left** (1.3). A compromised host program that never claims the incoming HTLC, on or off chain, lets it time out to the member, who takes it with the HTLC-timeout signature the host gave with the commitment. A compromised host program that forwards out of a factory it never funded (revsgnb H1) gets fulfilments that are worth nothing. The signer cannot stop either. Each loses at most the forwarding exposure limit, because no exposure clears without the host person (or, after S1-14 and S1-16, a burial proof and the host's own tower receipts), and no new forward is signed above the limit. A member that breaches the incoming channel after a clearing takes the forward back, because the host has no penalty until S1-16 (fix round 2; revsgnb R1-H1).

A compromised host program can therefore move the host's own channel balance out by forwarding only up to that limit between two visits of the host person to the page; until S1-16, the clearings themselves can be undone by a member's breach, so the total is not bounded. Together with P-8's funding confirmation, the route of revsp1a R2-M1 (self-made terms, fund, drain by HTLCs) needs the host person twice.

**The wider network** (revsp1a R3-L2). An incoming HTLC from the host's own outside node (Slice 5, `payment.md` PM-OP-3) is on no channel bound in this signer, so P-7 treats a forward from outside to a member as unmatched: it needs the host person's confirmation or the payment allowance. Slice 5 must add a typed proof for the outside channel (its own bound channel in this signer, or a signed state from the outside node's signer) before such forwards are automatic (D-s1design-32).

- Test SP-21:
  - an unmatched host-offered HTLC of 10,000 sat is refused, no signature leaves, and the host's balance is unchanged to the satoshi;
  - a matched forward is signed, and the regtest payment settles with the host earning exactly its fee;
  - a second outgoing HTLC against the same incoming one is refused;
  - **the drain:** the outgoing HTLC is fulfilled downstream, then the program asks for a state that fails the incoming one back. It is refused, no signature leaves, and **the incoming HTLC is still pending in the next signed state** (draft 5; revsp1b's round 4 nit). The incoming HTLC is then fulfilled with the preimage, and the host ends exactly its fee up, summed across both channels to the satoshi;
  - a forward that would take the open exposure above the limit is refused with `GZ_SG_E_LIMIT`, and the host's balances are unchanged;
  - with the default limit 0, the first forward is refused with `GZ_SG_E_LIMIT`;
  - after a member's force-close, the host's signed HTLC-success claim marks the exposure ready to clear; the page clears it, and a new forward of the same amount is then signed;
  - **the unfunded factory (fix round 1; revsgnb H1):** the host program creates factory F with a member it controls, the person confirms the funding, the program never broadcasts it, and the member "fulfils" forwards in F while the outgoing side pays a second member in a real factory. With a limit of 20,000 sat, the total paid out of the host's real channels is at most 20,000 sat plus the fees, summed across the real factory to the satoshi; every further forward is refused with `GZ_SG_E_LIMIT`; the regtest chain never sees F's funding;
  - without the page, an off-chain fulfilment never lowers the open exposure;
  - after S1-14 and before S1-16: a fulfilment in a factory with a burial proof stays open until the page clears it (fix round 2);
  - **the breach after clearing** (fix round 2; revsgnb R1-H1), with S1-16: a member the host program controls fulfils, then broadcasts a revoked commitment of the incoming channel; the host's tower penalty confirms and pays the host's pinned script the channel's capacity less the fee, to the satoshi; and without a host receipt for that revoked commitment the pairing never clears without the page;
  - after S1-14 and S1-16 (their own case): a fulfilment with a burial proof and the host receipts clears without the page; one missing either stays open.
- Mutants `sg-forward-unmatched`, `sg-forward-release-early`, `sg-forward-exposure-skip`, `sg-exposure-auto-clear` (fix round 1), with S1-14 `sg-forward-unproven-factory`, and with S1-16 `sg-clear-without-host-receipt` (fix round 2).

**P-8. The person's confirmations are the signer's** (revsp1a R2-H1; D-s1design-27).

Under `local-api.md` (N5 at `:324`; the `at_join` row at `:220`), every spend and every AT_JOIN ready carries the person's passphrase. In the process, the passphrase goes to the signer's page instead (7.6), and the signer turns it into a confirmation bound to exactly what it will sign:

1. The program sends `confirm_begin` (0x090D) on CONTROL with a `kind` and the **request body the signer will later serve**:
   - kind 1, an AT_JOIN ready: the scope and the host-signed terms records;
   - kind 2, a payment: **no body from the program** (fix round 1; revsgnb M2). The person pastes or scans the invoice into the signer's page itself, and types the amount if the invoice has none. A payee the person has named before is shown with that name, from an address book sealed in `signer.gzs` and edited only on the page; a payee not in it is shown as "new payee" with its full node id. The program learns the payment hash and amount from the signer's reply, after the confirmation;
   - kind 3, a host's funding: the plan's txid;
   - kind 4, opening a hosted lobby: the terms the host will sign;
   - kinds 5 to 15: reserved for the wallet's sends (0x0Axx) and the exits (0x0Bxx), and for leave alone, force-path and force-close, which come with those ranges;
   - kind 16, clearing the host's forwarding exposure (P-7); kind 17, the setting changes of 6.4 (limits, allowances, tower keys, the tip floor reset) (fix round 1).
2. The signer decodes the body itself and renders the summary from bytes it checked, never from program text:
   - for a ready: the host's key fingerprint, the member's funding and balance, fees, expiry;
   - for a payment: the amount, the fee cap, the payee (its address-book name, or "new payee" and the node id) and the description, after it checks the invoice's signature. The invoice came from the page, never from the program;
   - for a funding: the total and each member's opening balance from the held plan and round.

   It returns a one-time token for its page.
3. The page shows that summary and takes the passphrase. The signer checks the passphrase by re-running the KDF on the `keys.gzk` bytes it kept at unlock, at `storage-encryption.md`'s parameters, the cost `local-api.md` 4.3 pays today. A wrong passphrase counts as in 7.1.
4. On success the signer holds, **in memory only**, a single-use confirmation: (kind, the body's hash, ten minutes).
5. The signing request of that kind needs it, and consumes it:
   - `gate_open` (0x0104), for that scope and digest;
   - an HTLC this side newly offers in `ch_sign_other` (0x0609), for that payment hash, up to the amount plus the fee cap, summed over the HTLCs of that hash that are **in flight or fulfilled**. A failed HTLC frees its amount for a retry under the same confirmation (revsp1b R3-L2);
   - `fund_sign` (0x0402), for that plan;
   - `sign_terms` (0x0109) for a hosted lobby's first terms.

   Without a confirmation the request is refused with `GZ_SG_E_CONFIRM` and nothing is signed.

**The allowance** (D-s1design-18). The signer keeps, sealed in `signer.gzs`, a payment allowance and, on a host, a funding allowance: amounts per 24 hours that may leave without a confirmation. Both are **0 by default**, which is what `local-api.md` N5 requires. Only the signer's settings page, after the passphrase, raises them. The program's `config` may lower them. Forwards (P-7) do not count against either.

**What a confirmation proves.** The passphrase was typed on the signer's page, and the person saw the summary the signer rendered from the bytes it will sign. The program cannot forge it **unless it has phished the passphrase**: possible at any passphrase entry in the child mode, and not through the pinned tab or `gazpacho-unlock` of the separated mode (1.3). In the child mode the program also frames the page and can cover it (revsgnb M1), so there a confirmation proves nothing against a live compromise.

- Test SP-20:
  - `gate_open` with no confirmation is refused, and the member's round is then refused at P-1a step 3;
  - a payment's HTLC with no confirmation is refused, and the member's balance is unchanged to the satoshi;
  - a confirmation for 1,000 sat does not cover an HTLC of 1,001 sat plus the fee cap;
  - a confirmation is consumed once;
  - **the substituted invoice (fix round 1; revsgnb M2):** the program offers the HTLC for a payment hash other than that of the invoice pasted on the page, with the same amount; it is refused with `GZ_SG_E_CONFIRM`, and the member's balance is unchanged to the satoshi. A `confirm_begin` of kind 2 that carries a body is refused;
  - under a confirmation for 1,000 sat, a failed part of 600 sat frees its amount, and the retry of 1,000 sat is signed; the fulfilled total never exceeds the amount plus the fee cap;
  - with confirmations the regtest payment settles, and SP-1's scan never finds the passphrase in the program, after an unlock, a sign-in, a ready or a payment confirmation.
- Mutants `sg-confirm-skip`, `sg-confirm-reuse`, `sg-confirm-body-unbound`, `sg-invoice-from-program` (fix round 1).

### 5.11 The creation checks C1 to C11 in the signer, one by one (draft 5)

P-1a says *that* the signer repeats the member's creation check. This section says, for each check of `spec/safety-rule.md` 3, what the signer has to be given, what it can verify alone, what it cannot, and how a lying program is caught or bounded. "Alone" means from bytes it checks itself (host-signed terms, the host-signed proposal, the funding transaction's bytes), its own keys and its own state (6.1). The signer has **no chain view, no trusted clock and no channel to other members**. Every fact of those three kinds reaches it only as the program's word.

**What `round_open` carries for a creation round (purpose 1)**, besides draft 4's fields (5.4):
- `funding_tx`: the funding transaction's bytes, which the member receives before it contributes (`signing-round.md` 4.1). The signer recomputes its txid and reads the named output.
- `tip` u32: the member's counted tip (C5, C8).
- `cond`: the member's conditions (`gz_tree_conditions_t`), which the signer **narrows only**. It starts from its own sealed values, the library's defaults at set-up, and takes the stricter of each value it is sent (as `config`, 6.4; D-signerspec-6).

The signer records, sealed before the first partial signature leaves (6.2):
- the funding outpoint;
- the tree digest;
- the `round_id`;
- the funding transaction's input 0 outpoint.

**Legend for the "lying program" column:**
- *caught*: the signer refuses, and nothing is signed;
- *bounded*: the signer signs, and the harm has a stated ceiling;
- *program's*: the check protects liveness or bookkeeping, not what the member signs, and stays in the program.

| Check | The signer needs to see | It verifies alone | It cannot verify | A lying program |
|---|---|---|---|---|
| **C1** rebuilt, not received | terms (outer, current) with the host's signatures; `round_propose`; `funding_tx`; its own keys | the scope; the host key from the terms; every signature; the whole rebuild (tree, payouts, distribution, `round_id`); every item byte for byte against `def`; fixed sighash and mode; no duplicate key; the funding script is the BIP 86 key of the participants' aggregate, read from the output `funding_tx` names, and `funding_tx`'s txid is the outpoint's | whether `funding_tx` will ever confirm (C11); whether this host is the one the person meant to join (the terms at `slot_add` are the program's choice; fix round 1, revsgna L5) | **caught** for any changed byte. The host key is pinned by the scope from `slot_add` on, so a later request cannot switch hosts; the choice of host is shown on the page only from S1-11 (1.3). A withheld input means no signature: liveness only. The import's second rebuild is the program's (D-signerspec-4): it guards against a Gazpacho builder bug, not against a hacked program |
| **C2** own outputs by own keys | its own payout index (allocated at `slot_add`, 5.3); record 64 | its own script at its own position, derived by itself; the scripts pairwise distinct; every payout and the distribution pay its script; no output pays its factory key; on the host, every host destination is its pinned receive script or its slot keys (P-1a) | that a payout index was never used by another of its seats: the signer allocates indexes, so it holds within its own records (sealed from S1-A's A4) | **caught** |
| **C3** value | the rebuild; `cond`; the opening credit (0 while the zero-balance gate holds) | under design 2, the structure that makes the value hold: every payout on its path pays at least its payout capacity (`gz_tree_d2_payout_check`), and its channel output is at least max(`channel_sat`, its minimum) + P(R) | the member's on-chain fee coins; its maximum safe absence; what it will later be owed | **bounded**: design 2's payout at E pays the member at least its capacity without a coin, so the bound is the member's balance above its capacity. The signer enforces CH-14 (balance ≤ capacity) and a **sealed balance cap** (`UNPROTECTED_MAX` until the owner decides otherwise, D-signerspec-10) on every channel state it signs, with P-5, in A5 (fix round 1; revsgnb M3: the zero-balance gate and `UNPROTECTED_MAX` in the program bound nothing against a hacked program) |
| **C4** every exposed transaction accounted for | its own C10/C7 records | class (a) for every design-2 tree item and payout, from the rebuild's structure; (b) for channel states, from its own completed pairs (P-5) | (d) Dead: a buried spend of a funding input; (c) the event height | **bounded**: a Dead claim never releases a record in the signer (C10 row), so a lie about (d) gains nothing there. (c) needs a chain fact, bounded as C5 |
| **C5** time, from the scripts | the rebuild; `tip` | every spending way of every output on its path, from the scripts it built: no host-only path on a shared output, the channel output key-path only (in a saved leaf-pair tree, the leaf kickoff's output), nSequence 1 where C8 requires it | the tip; the real height of E against the chain | **bounded**. The signer keeps a tip floor: the highest `tip` it accepted, never lowered within a life and sealed from A4. **Fix round 1 (revsgna L1):** it accepts a `tip` down to 6 blocks below the floor (an honest reorganisation) and refuses a lower one. It refuses a `tip` above a plausibility ceiling, the height of a checkpoint compiled into the signer plus the blocks that can have passed since the checkpoint's time by the signer's clock, at one per minute (signet and testnet; regtest has no ceiling), so one false `tip` = 0xFFFFFFFF cannot block every later creation. The host person can also reset the floor on the signer's page (P-8 kind 17). A program that reports a tip **below** the real one can get a tree signed whose E is nearer than the member's margin. Under design 2 that costs no money while the balance is at most the capacity, because the payout at E pays the capacity (C5, design-2 bullets): it ends the factory early. A tip **above** the real one only makes the signer refuse. D-signerspec-5 |
| **C6** children before parents | the round's tiers (in `def`); the final signatures, for the ack | that creation is one tier (any other tier count refused); for `round_ack` (kind 76), that it holds and has verified every final signature of its own path under the aggregate key and sighash it computed, before it signs the ack (P-2) | — | **caught**: the signer signs no ack for a tree whose final signatures it lacks |
| **C7** exposure recorded first | its own keys; `seat_key` | its own pair exactly once (BD4); its factory key equal to its `seat_key` (BD5); fresh key under its current epoch; **its own exposure record (outpoint, tree digest, `round_id`, input 0) sealed and synced before the first partial signature leaves** (6.2) | that the program also wrote *its* journal record before sending | **caught** for the signer's own record. A program that skips its journal record loses only its own bookkeeping. The watch budget (6/24 lobbies, 16 attempts) is the **program's**: it decides what the member follows, not what it signs |
| **C8** parameters inside its own limits | the rebuild; terms; `cond`; `tip` | every row of C8's table that the bytes decide: shape and leaf kind, fixed levels, K = 1, fee rate between its floor and ceiling, nSequence, anchors, the tree form's exact amounts (the solo tree's c and R_S, or a saved factory's rule-1 split; 5.12), channel amounts, script paths, payouts, the distribution's capacity branch, builder end height 0, funding amount R1(root); the terms against `gz_lobby_policy()` compiled into the signer | the end-height row's tip (as C5); whether `cond` is what the person chose (they can only be narrowed) | **caught** for the bytes; **bounded** as C5 for the tip. A program can only narrow `cond`, so it can make the member refuse, never accept more |
| **C8a** frozen terms | terms; its own `ready` | the proposal's outer and current digests equal those of the `ready` the signer itself signed for that seat (P-2 kind 22 records them) | under AT_JOIN, that the person saw the terms: the page confirmation is S1-11's (P-8) | **caught** for the digests. Under AT_JOIN, **bounded until S1-11** (MT-76): a hacked program can ready terms the person never approved, but within the member's own `cond` and the host's signed terms, and a creation takes no coin from the member |
| **C9** nothing stranded, channel quiet | its own channel state (P-5) | no HTLC pending on the channels a close or replacement touches (P-1b, CCL-4) | — | **caught** for closes (S1-A A1b). A creation has no channel yet |
| **C10** one open round per output | its own records | a second tree on an outpoint it signed, with another tree digest, is refused (reason 11 in the program's words; `GZ_SG_E_ROUND`); one close attempt per output unless its own output is identical (CCL-12) | when a record stops being "in progress" (Aborted, Live, Abandoned, Dead): chain and time facts | **caught**, and fail closed: the signer **never releases** a record on the program's word (D-signerspec-13). H11 (the same input 0 across a lobby's attempts) stays the **program's**: skipping it can at worst let two attempts of a lobby both be funded, which is the host's money and the C11 `lobby_two_live` alarm, not the member's |
| **C11** live only when buried | — | nothing: burial is a chain fact | burial, its depth, the counted tip, reorganisations | **program's, bounded**. A hacked program can treat an unfunded factory as live and accept payments in it. Those payments are then worth nothing, and the member's existing funds are untouched: what is at risk is what the member is paid in that factory, bounded by the signer's sealed balance cap (A5; the program's `UNPROTECTED_MAX` and invoice cap bind nothing against a hacked program, revsgnb M3). The signer adds one guard: it binds a channel and signs commitment 0 only through a hold of the exact tree it rebuilt (TH-4), so a channel in a factory the member did not sign cannot exist. Closed by S1-14's burial proof, below |

**The host's creation steps** (P-1a, host side; MT-70). The host signer runs C1, C2 (host destinations) and C8's byte rows against its own terms. It refuses to sign `round_propose` (kind 64, P-2) or open the round for any proposal whose tree it did not rebuild from those terms. C3, C5, C8a and C11 are member checks and do not apply to it. P-3 binds the host's funding to that round (S1-3).

**The role is the signer's** (fix round 1; revsgnb L1). `slot_add`'s `role` must equal the role sealed in `signer.gzs` (`GZ_SG_E_ARG` otherwise), so a program cannot skip the member checks by calling a member's slot a host's. With an empty `signer.gzs` the role comes from `unlock_begin`, which is the program's word once; from then on it is sealed (A4), and changing it needs a restore started on the page (7.5). The host's `round_open` also requires the terms' host key to equal the signer's own host key (`derive_host`), so a host signer never acts as host for terms it did not sign.

**What makes chain facts the signer's own: S1-14** (D-signerspec-5; fix round 1 moves it from gate (a) into S1-B, revsgnb H1, revsgna M4). The program sends, with `tip` and with every burial claim, the block headers from a checkpoint compiled into the signer and a merkle proof of the funding transaction. The signer would check them:
- the proof of work;
- on signet, the block signature against the network's challenge script, which needs the coinbase transaction and its merkle branch;
- the funding transaction's merkle proof, at a depth of at least C11's burial depth.

It is not in S1-A: until S1-14 the sealed cap of A5 bounds C11 and C5. With it, the signer signs no channel state that raises the member's balance in a factory without a burial proof (C11), P-7 lets no forward out of such a factory (host), and the tip floor follows proven headers (C5). Signet's block signature makes the header chain cheap to fake for nobody but the signet's signers; on testnet the proof of work alone is weak, so testnet stays under the cap. Cost: 5-7 days (11.2).

**Tests first** (S1-A, A1a unless stated; SP-10d is A1b's):
- **SP-10**, as in P-1a.
- **SP-10b:** the program's member check replaced by one that accepts everything (test fault). Then:
  - a `def` whose leaf pays the host;
  - one with a channel output 1 sat short;
  - in a new design-2 creation proposal, one with record 52 present, one with record 54 missing, and one with record 56 present with every entry 0 (from solo-6, `terms.md` 4.2b, MT-79; before solo-6, one with record 52 missing);
  - one whose funding script is not the participants' aggregate;
  - one whose `funding_tx` txid is not the outpoint's.

  Each is refused by the signer, no nonce or `psig` leaves, and on regtest the funding output stays unspent and the member's later balance output is unchanged to the satoshi. This is the outcome test of P-6: **the program's checks removed, the signer's still hold.**
- **SP-10c (MT-69):** after the member signer partially signs attempt 1 of a scope, a hold or a `round_open` of attempt 2 on the same outpoint is refused, with no `signed_round_id` field in the request. A4 adds the case across a signer restart.
- **SP-10d (MT-70):** a host program asks its signer to sign a `round_propose` whose tree swaps one member key for an outside key, and one whose member payout pays a host script. Both are refused, and no record-240 signature leaves.
- **SP-10e (C5, C8):** a `tip` more than 6 blocks below the signer's floor is refused, and one 6 below is accepted; a `tip` above the plausibility ceiling is refused, and an honest `tip` is then still accepted (fix round 1). A `cond` raising the member's fee ceiling above the sealed one is ignored, and a proposal at the raised ceiling is refused.
- **SP-10f (C6):** `round_ack` before the final signatures of the member's path are held and verified is refused.
- **SP-10h (purpose 4 before A1b, fix round 2):** in S1-A, a cooperative close's round is refused by the member's and the host's signer with `GZ_SG_E_KIND`; no nonce or partial signature leaves; the member's unilateral exit then pays it its channel balance, to the satoshi, on regtest.
- **SP-10g (the role, fix round 1):** on a member signer, `slot_add` with the host role is refused; on a host signer, `round_open` for terms naming another host key is refused. No key is derived and no signature leaves.
- **Mutants:**
  - `sg-c1-skip`;
  - `sg-funding-tx-unchecked`;
  - `sg-r1-amounts-skip`;
  - `sg-tip-floor-skip`;
  - `sg-tip-ceiling-skip` and `sg-role-from-request` (fix round 1);
  - `sg-cond-widen`;
  - `sg-ack-before-final`;
  - `sg-host-propose-unchecked` (MT-70);
  - `sg-round-id-from-node` (MT-69).

### 5.12 The tree shape: the solo tree, and the leaf pair for saved factories (draft 5; changed after #309)

The tree's shape is settled on main (owner, 2026-12-17; `spec/terms.md` 4.2b, `docs/design-2026-12/SOLO-TREE.md`, #309): solo leaves first, each slot's kind fixed at creation.
- **A, the leaf pair (spare rule 0 or 1):** the leaf kickoff, the leaf transaction (channel, spare, anchor) and the kickoff payout. Kept only for design-2 factories saved under rule 0 or 1, whose builder, checks, exit and signer code stay (MT-78); a new proposal with record 52 is refused from solo-6.
- **B, the solo tree:** every new design-2 factory. The member's channel output sits on its last tree transaction, with no leaf kickoff, no leaf transaction, no spare and no kickoff or spare payout.

**How the checks are written so that both hold.** The signer never decides the shape itself. It signs only the bytes its own builder produces for the **tree form that the signed proposal's records name** (`SOLO-TREE.md` 2's table: records 52, 54 and 56 and the builder version), under the profile that the signed outer terms name (term 40), and for a held factory the byte profile of the held tree must agree with the records (fail closed). Every rule that depends on the shape is a row of that form's own check in `core/tree`, which the signer links. So:
- C1, C2, C6, C7, C8a, C9, C10 and C11 do not change between A and B. Each is about the round, the keys, the records or the chain, never the leaf's form;
- C3, C5 and C8 keep their meaning, and only their shape rows differ (below);
- **a form or builder version the signer does not have is refused** (fail closed), and so are records that match no row. A signer built before B's code cannot be made to sign a B tree by a proposal that names it. That is the purpose table's rule (P-1) applied to the builder version.

**What differs between A and B**, from `terms.md` 4.2b, `safety-rule.md` 3a, `exit.md` 3.1a and `SOLO-TREE.md` 2 and 6:

| Row | A (leaf pair, saved factories only, MT-78) | B (solo tree, every new design-2 factory) | In the signer |
|---|---|---|---|
| Gate on the proposal | a saved proposal with record 52 = 1 (rule 1, builder version 2) or with neither record 52 nor 54 (rule 0, builder version 1); in a new proposal record 52 is refused from solo-6 | record 54 `leaf_form` = 1, records 52 and 56 absent; record 56 present is refused even with every entry 0 (MT-79); builder version 3 | the record-54 and version-3 checks are new; record 52's rule is A's, for holds of saved factories |
| C8 split and amounts | leaf: exactly c to the channel, S_min(R) to the spare, 240 to the anchor; fixed nodes exactly R1(child) (`gz_tree_r1_amounts`) | every channel output exactly c; every output into a node exactly that node's R_S; then the anchor; no spare | a new amounts check for B: `gz_tree_r1_amounts` refuses B's last node as an unknown path, so B needs its own function |
| C8 leaf kind | one-member pseudo-Spilman leaf | no leaf kickoff; a leaf kickoff is refused | B's builder check |
| C5 and C8 script paths | none on a shared output, except the spare's 144-block relative delay; the leaf kickoff's output key-path only | none at all; the channel output key-path only (`KeyAgg(host, member)`, CN-2) | B drops the one exception |
| C8 payouts | tree payouts, the kickoff payout, the spare payout, the distribution | a tree payout on every output into a node, one channel payout per member, the distribution; no kickoff or spare payout, and either one present is refused | B's payout set |
| C8 nSequence | 1 on tree transactions, payouts and the host's commitment; the member's own commitment 0xFFFFFFFE | 1 on every pre-signed spend of a last-node output, the member's own commitment included | the channel signer (`chan_sign.c`) derives the value from the held factory's saved record 54, never from the program (`channel.md` CN-1b, test RS-6) |
| TH-4, the bind | a kickoff → leaf pair of the hold | the last tree transaction and the output index of the member's channel | `ch_bind`'s `kickoff` and `leaf` fields become "the node holding the channel output, and its index" under B; S1-A keeps A's fields for saved factories and adds B's under the form check |
| The import's second rebuild (program) | capacity mode | the prefix build (`signing-round.md` 13a) | not in the signer either way |

**What main's rules fix here.** B is every new design-2 factory, switched on last, by solo-6 (`SOLO-TREE.md` 6, the order rule); A's rows stay in the signer, like the rest of the leaf-pair code, while any factory saved under rule 0 or 1 may be live (MT-78), and go with it. A slot's kind is fixed at creation (`docs/notes/solo-leaf.md` 7.4 (a)); shared slots (#297) are a later builder version that the signer refuses until its rows exist, as record 56 is refused today (MT-79). **What stays fixed:** the signer rebuilds, compares byte for byte, and refuses what it cannot rebuild.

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
| the pinned `payout_script` index per scope (allocated by the signer itself since draft 5: the row below) | the program's `payout_index` record | 5.10 P-4 |
| held trees, per-scope sweep pin, milestone-only (MT-68; INTERIM; replaced in the real 1.0 by the design-2 recovery's pins) | program journal (`exit_destination`, `exit_hold`), passed back in `sweep_hold` | `signer.md` 2.3 check 8: "MUST be kept in the same durable store as the held tree"; row 229 (6.5) |
| the design-2 tree hold, both roles (#243 TH-1, 0x0207) | — (TH-1: rebuilt at every start from the proposals the node hands back) | MT-54, C569 (b); row 229 (6.5) |
| per channel: `c`, own completed, other signed and its txid, the last signed state's balances and HTLC set | the program journal, passed in `ch_bind` | CN-13; 5.10 P-5; the reason VLS keeps state |
| the channel index allocator (#241's P-1) | node journal | a `c` never reused in one signer life (D-lobbykeys-4 (b)) |
| C10 and C7: each funding outpoint and the tree digest signed on it; exposure | the node's journal and the signing engine | `signer.md` 2.3 `round_open` check 6, from the signer's own record |
| held funding plans, and the round each is bound to | `wport.c` memory and the funding engine's journal | 5.10 P-3 |
| tower session numbers used, per tower (0x0804) | #196 journal | 5.9's limit, from S1-7 |
| the non-secret results of 4.2, keyed by channel or scope (not handle) | — | repeatable results |
| "partials complete" per funded round | — | 5.10 P-3, across a restart |
| the host's forward pairings (incoming HTLC → outgoing HTLC) | — | 5.10 P-7 |
| the payment and funding allowances and what each has spent in the last 24 hours; the host's forwarding exposure limit and its open exposure | — | 5.10 P-7, P-8 |
| the host's receive script index per scope, and the member's payout index per scope, both allocated at `slot_add` (5.3) | the program's `payout_index` record (member) | 5.10 P-1a, P-1b, P-4; 5.11 C2 |
| per creation round it partially signed: the funding outpoint, the tree digest, the `round_id` and input 0's outpoint; never released on the program's word | the node's journal (`exposure`), and `gz_sg_hold_in_t.signed_round_id` (MT-69) | 5.11 C7, C10; removes MT-69 |
| the tip floor | — | 5.11 C5, C8 |
| the member's conditions, narrowed only | the program's settings | 5.11 C8 |
| the outer and current digests of each `ready` it signed, per seat | the node's journal | 5.11 C8a |
| a restore marker, sealed only by a restore the person started on the signer's page | the program's restore marker | 1.3; the `C12` mask and the freeze (P-6) |
| the balance cap per channel (`UNPROTECTED_MAX` by default; fix round 1) | the program's `UNPROTECTED_MAX` check | A5; 5.11 C3, C11; D-signerspec-18 |
| per forward pairing, "ready to clear" and the page's clearings (fix round 1) | — | 5.10 P-7 |
| per scope, "unfunded" after a confirmed spend-back (fix round 1) | — | 5.10 P-3, P-7 |
| the sealed header checkpoint and, per factory, its burial proof's block hash and depth (S1-14) | — | 5.11 C5, C11; P-7 |
| the pinned tower static keys and which are marked as the host's; per channel, the last revoked commitment whose `stored` receipt it holds (S1-15 for the member; S1-16 for the host, fix round 2) | the program's tower list and journal | 5.10 P-4b |
| the payee address book (S1-11) | — | 5.10 P-8 |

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
- (c) **A monotonic counter outside the user's files:** the OS key store record of `storage-encryption.md` 8.7.3 (the first milestone), or a TPM NV counter. It does not exist yet.

**Recommendation:** (a) for 1.0, stated as an accident check. (b) is documented, with a deployment example, as the hardening for server hosts, which hold the most money. Revisit when the 8.7.3 store record lands, which allows (c).

### 6.4 The signer's settings

`max_feerate`, `sweep_ceiling` and `sweep_index_cap` are "set by the program from its own policy, never by a request" (`signer.h`). In the process:

- they are sealed in `signer.gzs` at set-up, at the library's defaults;
- the program's `config` (0x0005) may only lower them, and only for the current signer life;
- raising one is done only on the signer's own settings page (7.1), after the passphrase is typed there;
- the same holds for the allowances of 5.10 P-8 and the host's forwarding exposure limit (P-7).

So a compromised program cannot raise a ceiling or an allowance **unless it has phished the passphrase** (1.3). On a desktop it can try that at the next unlock, which it can cause by killing the signer. The signer service of 3.4 removes that path on host servers (revsp1b R2-M1).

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

The passphrase and the words are never sent to the program (revsp1a M-1, R2-H1; the coordinator's fix-round instructions). The signer serves its own small page. In the child mode (3.1) the program's interface frames it. In the separated mode (3.4) it is a top-level tab at the pinned port. Every place the person types the passphrase uses this page or the signer's terminal (7.6).

1. **Its listener.** The two modes differ (draft 5; revsp1b R4-L1):
   - **Child mode:** before installing seccomp, the signer itself creates a TCP socket bound to `127.0.0.1` port 0, listening with a backlog of 4, on descriptor 9 (3.1). It reports the port in `hello`'s reply (field `unlock_port` u16, after `clean_exit`).
   - **Separated mode:** the signer **never binds a port**. It uses the page listener `systemd` hands it on descriptor 6 (3.4), and refuses to start without it.

   In both modes the program never holds a copy of the listener, so it cannot accept the browser's connection in the signer's place.
2. **The token.** The program sends `unlock_begin` (0x0003) with the bytes of `keys.gzk` and `guard.gzg`, the role and the network. The signer returns a one-time 16-byte token.
3. **The page.** Child mode: the program's interface shows an iframe of `http://127.0.0.1:<port>/u/<token>`. Separated mode: the interface tells the person to open their bookmarked signer tab, and the page there shows the unlock while one is open.
   - The page is the signer's: fixed bytes compiled in, a password field, and the label "Gazpacho signer".
   - Its headers: `Content-Security-Policy: default-src 'none'; style-src 'sha256-<hash of its one inline style>'; form-action 'self'; frame-ancestors <the program's origin>` (`'none'` in the separated mode), `Cache-Control: no-store`, `Referrer-Policy: no-referrer`. It loads no stylesheet, so its parser needs no second path (revsp1a R2-L4).
   - Being another origin, it cannot be read by the program's scripts.
4. **The request the signer accepts**, and nothing else (a fixed parser, fuzzed: `fuzz_sgp_page`):
   - one connection at a time, on descriptor 8; at most 4 KiB per request; the first byte within 2 s and the whole request within 10 s, or the connection is dropped (1.3);
   - `GET` or `POST` of exactly `/u/<token>` with the current token (child mode). In the separated mode the paths are `GET /`, which shows the request open now with its token in a hidden form field, and `POST /` with that token field (3.4);
   - `Host` exactly `127.0.0.1:<port>` (the DNS rebinding guard);
   - for `POST`, `Origin` exactly the signer's own origin and `Content-Type: application/x-www-form-urlencoded`, with the field `p` only (and `p2` where a new passphrase is typed twice).

   Anything else gets `400` and the connection is closed. The page is served only while an `unlock_begin` or a 0x09xx page request is open.
   - **The token's life** (revsp1a R2-L4): it is valid for one `GET`, then for `POST`s until one succeeds, five are wrong, or ten minutes pass, whichever comes first. A second `GET` spends it.
   - **The token is in the path,** against `local-api.md`'s "no secrets in URLs" (`:439`). It is a one-time capability that opens a page asking for the passphrase and grants nothing without it. The signer logs nothing, and the page sends `no-referrer` and `no-store` (D-s1design-30).
5. **The unlock.**
   - The signer runs Argon2id at the key file's parameters **in its own process**. Under seccomp it cannot `execve` the KDF helper; the helper's measures (no dumps, no ptrace) are the signer's own.
   - It derives MSK, opens `keys.gzk`, and keeps the seed and MSK in `sodium_malloc` memory while unlocked. MSK is needed for the per-file keys below. It keeps the `keys.gzk` bytes, so that it can check the passphrase again for 7.6's sign-ins and P-8's confirmations.
   - It wipes the passphrase and the request buffer.
6. **The guard and the epoch.** It derives KG, opens `guard.gzg`, and reads the epoch list, the freeze and the counter **itself** (5.10 P-6). It checks that the role and network equal those sealed in `signer.gzs`.
7. **Its state.** It opens `signer.gzs`, replays it, and makes 6.3's checks. It grants the `C12` mask only after a restore the person started on this page (`restore_begin` 0x0904 or `restore_start_begin` 0x0912), once the program's restore batch has sealed the new epoch through `guard_seal`. It seals a restore marker then (6.1). **The program cannot ask for a restore** (revsp1a R2-L2, revsp1b R2-L1).
8. **The result.** The page answers "Unlocked; you can close this". `unlock_result` (0x0007) gives the program the public items and the keys that section 8 allows.

**Empty state.** If `signer.gzs` is empty (only the head, or no file) while `keys.gzk` exists, the unlock page says, before the person types: "Gazpacho's signer is rebuilding its records from the wallet's files. Expected only after installing or upgrading Gazpacho, or after a restore." Emptiness is visible without KSS, so this needs no unlock (revsp1b R2-L1).

**The signer phrase is withdrawn** (revsp1b R3-M2; D-s1design-28). Draft 3 showed a phrase the person chose on every signer page after the unlock. The program obtains page tokens itself and can fetch those pages with a plain HTTP client, so it could read the phrase, and a phrase shown only after a correct passphrase can be relayed. It protected nothing, so it is gone. The defence against a look-alike is the separated mode's pinned tab and `gazpacho-unlock` (3.4); in the child mode there is none (1.3).

A wrong passphrase: the page says so, and `unlock_result` gives outcome 2. The program counts it in `attempts.gza`, whose delays stay the program's (`storage-encryption.md` 12.3). It refuses a new `unlock_begin` during a delay. A compromised program can skip the delays, but a same-user attacker can already test passphrases offline against `keys.gzk` (`storage-encryption.md` 3.3), so the delays guard against a local API caller, not against the program. The signer also refuses more than five wrong passphrases per token.

**The command line.**
- **Separated mode:** the login user runs the root-owned `gazpacho-unlock`, never a program command. It connects to the service's unlock socket at the path pinned in `signer.conf` (3.4), checks the peer's user id with `SO_PEERCRED` against the pinned one, reads the passphrase from its own terminal, and sends it there. It never asks the program anything (3.4). A fake listener cannot pass the check.
- **Child mode:** `gazpacho unlock` asks the running program's local API for the port and a token, reads the passphrase from its own terminal, and posts it to that port. The running program never receives it **if it is honest**. A compromised program can name a listener of its own, and the CLI cannot tell, so this is the limit of 1.3, not a defence (D-s1design-29).

**The tunnel port** (`local-api.md:384`, the first milestone). A browser that reaches the program through the tunnel cannot reach the signer's loopback page. So a remote unlock is done with `gazpacho unlock` over the person's own SSH session, and the interface says so when the tunnel is in use (revsp1a R2-L1).

**Storage requests that need the seed or MSK** (CONTROL, 0x09xx). Their checks are `storage-encryption.md`'s, unchanged. The page-driven ones return a token for the signer's page, and their results come back through 0x090B.

| # | Name | Request | Reply | Notes |
|---|---|---|---|---|
| 0x0901 | `file_keys` | `kind` u8 (1 journal KJ, 2 log KL, 3 mark file KH); `file_id` [16] | the key and its nonce key, [32] each | per-file keys from MSK (`storage-encryption.md` 4.4); any other kind is refused (revsp1b M1) |
| 0x0902 | `journal_header` | `file_id` [16] | the 185-byte journal header (5.3), with the recovery wrap made under KR and the header tag under KJ | KR never leaves (revsp1b H3); every new journal header comes from here |
| 0x0903 | `setup_begin` | — | `token` | the page shows the words and takes the new passphrase twice |
| 0x0904 | `restore_begin` | — | `token` | the page takes the words and a new passphrase; a restore start (step 7) |
| 0x0905 | `passphrase_change_begin` | — | `token` | the page takes the old and the new passphrase |
| 0x0906 | `fund_adopt` | as `signer.md` 2.3 | — | migration only (5.10 P-3, 7.5) |
| 0x0907 | `guard_seal` | the new guard contents | the sealed `guard.gzg` bytes | 5.10 P-6 |
| 0x0908 | `program_key` | `label` (bytes, at most 64) | [32] | `derive(KP, label, chain)` for a label on the signer's list. **The list is empty at S1:** no shipped code uses KP on `main`. Each label added later amends this note and section 8 |
| 0x0909 | `export_begin` | `profile` u8 (1 or 2, `storage-encryption.md` 11); `export_id` [16] | `token` (profile 1) or none (profile 2) | revsp1a R2-M2, revsp1b R2-M2. Profile 1: the page takes the **export passphrase** twice and the choice whether the words go in. Neither comes from the program. Profile 2 opens only with the words, so it needs no page. The content then comes through 0x090E |
| 0x090A | `show_words_begin` | — | `token` | the words appear only on the signer's page, after the passphrase typed there (7.6) |
| 0x090B | `storage_result` | — | `outcome` u8; the sealed files to write (`keys.gzk`, `guard.gzg`, `starts.gzs`, the first journal header); for 0x0911, the sign-in outcome; for 0x0910, the opened entries | after a page-driven request |
| 0x090C | `migrate` | the records of 7.5 | `counts`; each held scope with its pinned receive script [34] | once, while `signer.gzs` is empty (7.5) |
| 0x090D | `confirm_begin` | `kind` u8; `body` (bytes, at most the largest request it confirms) | `token` | 5.10 P-8. The page shows the summary the signer rendered and takes the passphrase |
| 0x090E | `export_feed` | `export_id` [16]; `chunk` (bytes, at most 64 KiB); `last` u8 | on `last`: `export` (the sealed export, streamed back in 64 KiB chunks with 0x090F) | the program streams the guard contents and every journal entry in plaintext, which it already holds under KJ. The signer appends the words' entropy only if the page chose it, and seals with EK under XR, wrapped by PKx from the export passphrase (`storage-encryption.md` 11). BK, XR, EK and PKx stay in the signer |
| 0x090F | `export_take` | `export_id` [16]; `offset` u32 | `chunk`; `last` u8 | the sealed export, in pieces |
| 0x0910 | `import_begin` | `file` (the export's bytes, streamed as 0x090E does) | `token` | importing a profile 1 export that holds the words: the page takes its export passphrase and a new wallet passphrase. The signer takes the seed from it, and returns the guard and the entries through 0x090B. A profile 1 export without the words, or a profile 2 export, needs the words: `restore_begin` |
| 0x0911 | `signin_begin` | `fresh` u8 | `token` | 7.6: sign-in, fresh sign-in, and storage's **check**. The page takes the passphrase, and the signer checks it against the `keys.gzk` bytes it kept. The program starts a session only on a success from 0x090B |
| 0x0912 | `restore_start_begin` | — | `token` | `local-api.md`'s start-as-restore (files behind): the page shows "these files are older than this wallet's last saved state; start a restore with a new epoch?" and takes the passphrase; a restore start (step 7) |

### 7.2 The program's states

| Program state | Signer process | The program holds |
|---|---|---|
| No wallet | running, locked; `setup_begin`, `restore_begin` and `import_begin` allowed | nothing |
| Locked | running, locked | the KB subkeys only (the watcher, `exit.md` W1) |
| Unlocked | running, unlocked | the keys section 8 allows; public keys |
| Signer gone (7.4) | a new one, locked (or none after three deaths) | as Locked |

### 7.3 The lock and the idle lock's key wipe

Both locks fire only through `local-api.md` 4.10 IL-5: freeze, check, then drop or wait (#233, merged; the timer is on #235). A check-in holding pre-shared nonces counts as hold H1 (5.4, D-s1design-21). In the process, IL-5's "drop" step is:

1. The program finishes 8.7.4 rule 3 (the bundle, B10, the penalty file and the store record are current) and saves the activity entry, as IL-5 orders.
2. It sends `lock` (0x0004) on CONTROL, with reason 2 (idle) or 1 (manual).
3. The signer:
   - closes every gate and every round, wiping every secret nonce, the pre-shared ones included, and every confirmation it holds (5.10 P-8);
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
   - the pins and `payout_index` records. A pre-S1 host has no pinned receive script, because design-2 creation items carry no host script (`exit.md` 3.3) and `close_host_script` is chosen only at a close. So the migration allocates one per held scope, as `slot_add` would (5.3), and `migrate`'s reply lists each scope with its script;
   - the highest key index per epoch and branch;
   - the tower session numbers used.

   Held plans come through `fund_adopt` (0x0906).
2. The signer checks what it can check itself:
   - holds are rebuilt with all their checks;
   - payout scripts are derived from their indexes;
   - each key-index high-water mark is the larger of the record's and the guard's.

   It seals everything, writes a `migrated` record with the counts, and logs them.
3. `migrate` and `fund_adopt` are refused once `signer.gzs` holds any record but the head.

**Trust at migration.** That one start trusts the program's journal, exactly as today's library does at every start. It is meant for the start of a program the person has just installed or upgraded. **The signer cannot tell that start from one where a compromised program deleted `signer.gzs`** (revsp1b R2-L1). So the unlock page shows the rebuilding notice of 7.1 whenever the file is empty, and the limit is stated in 1.3. Test SP-16:
- a wallet with one open channel at commitment 5 and one hosted factory migrates; after it, `sign_other` for 5 with another txid is refused, and a second `migrate` is refused;
- after `signer.gzs` is deleted, the next start's unlock page carries the rebuilding notice, `migrate` succeeds, and no `C12` mask is granted.

**Restores.** A restore starts a new epoch and a new `signer.gzs`. It begins only on the signer's page (`restore_begin`, `restore_start_begin` or `import_begin`), never on a program flag. `migrate` runs once from the restored journal, and the `C12` mask is granted (7.1 step 7). The restored signer's guards cover the new epoch from then on. The old epoch's channels are reached only through 0x0616 and 0x0617, under `keys.md` 12.2's rules.

### 7.6 Every passphrase entry goes to the signer (revsp1a R2-H1; D-s1design-27)

`local-api.md` on `main` sends the passphrase to the program in many requests (owner decision 14 at `:383`, `:554`; N5 at `:324`; the `at_join` row at `:220`). Under S1 each of them becomes a signer page flow. The program receives an outcome, never the passphrase:

| `local-api.md` call or operation | Under S1 | The program receives |
|---|---|---|
| Sign-in `POST /api/v1/session`, while locked | the unlock, 7.1 | `unlock_result` |
| Sign-in while unlocked, fresh sign-in `POST /api/v1/session/fresh`, storage's **check** | `signin_begin` 0x0911 | success or "wrong passphrase" |
| `POST /api/v1/wallet/unlock` (command line) | `gazpacho unlock`, 7.1 | `unlock_result` |
| `create`, `restore`, `finish-setup` | `setup_begin` 0x0903, `restore_begin` 0x0904 | the sealed files |
| `start-as-restore` | `restore_start_begin` 0x0912 | the sealed files |
| The words calls: reveal, check-start, check | `show_words_begin` 0x090A; the backup check's three words are typed on the signer's page too, and the signer answers right or wrong | right or wrong |
| Passphrase change | `passphrase_change_begin` 0x0905 | the sealed files |
| An AT_JOIN ready, including `POST /api/v1/lobbies/ready` for several lobbies (one confirmation listing each) | `confirm_begin` kind 1, then `gate_open` | the gate opened |
| Opening a hosted lobby | `confirm_begin` kind 4 | the terms signed |
| Every payment | `confirm_begin` kind 2 | the HTLC signed |
| A host's funding | `confirm_begin` kind 3 | the funding signed |
| Send, speed-up, leave alone, force-path, force-close, replace, remove (the first milestone) | `confirm_begin` kinds 5 to 15, with their ranges 0x0Axx and 0x0Bxx | the transaction signed |
| Export | `export_begin` 0x0909 | the sealed export |

**Owner decision 14 stands.** Sign-in is still the wallet passphrase, checked against the storage. It is typed on the signer's page instead of the program's.

**What `local-api.md` must change** before S1-11 ships, in a rule-changing spec PR of its own (SAFE, two reviews). This note changes no spec:
- N5 and 4.8: "passphrase in the request" becomes "a confirmation on the signer's page, bound to the request"; the program's request carries the signer's confirmation outcome, and the echo rule is kept;
- 4.3: the shared attempt counter also counts the signer's wrong passphrases (from `storage_result`);
- 12.7: the passphrase field is the signer's, and where to type it is explained (the pinned tab or `gazpacho-unlock` in the separated mode);
- the CSP: `frame-src http://127.0.0.1:<signer port>` in the child mode;
- the tunnel port: the unlock is not reachable through it (7.1).

That PR is costed in S1-11.

### 7.7 Crash, restart, upgrade, the locked wallet and other platforms (draft 5)

| Event | What happens | What differs from today's in-process signer |
|---|---|---|
| **The signer crashes** (a fault, `SIGSYS` from the filter, the OOM killer) | "Signer gone" (7.4): kill and reap, every call refused, the program Locked, rounds end as a restart ends them (`RULE:RESTART_ANSWERS_ABORT`), secret nonces lost. A record whose sync finished stays. A signature whose guard record was not synced never left (6.2) | Today a crash takes the whole program down. Now the program stays up, Locked, with the watcher running. An unexpected death is counted and shown (7.4) |
| **The program crashes** | The signer sees EOF on a socket and exits, without the clean-exit mark, so the next start shows "the signer stopped unexpectedly". **That is a false alarm**: the signer cannot tell a crash from a hostile close. The program's own crash marker (`starts.gzs`) lets the program word the notice as "Gazpacho stopped unexpectedly". The signer's page keeps its own hint (1.3) | Today both die together. Now only the cause of the warning differs |
| **Restart** (of either, or of the machine; the server's daily reboot included) | A new signer life. The signer replays `signer.gzs` and runs 6.3's cross-check (an accident check in the child mode). The guards of 1.2 hold from the sealed state. Holds come back from `signer.gzs` from S1-7; before that, from the journal (row 229 (a), 6.5). The C10 records, pins, tip floor and `round_id`s come back from `signer.gzs` from S1-A's A4 | Within one life, unchanged. Across a restart, in the child mode, a deliberate rollback by a hacked program still passes (1.3). In the separated mode (3.4) it cannot |
| **Upgrade** | The program opens its own executable once at start, keeps that descriptor, and starts every signer from it with `fexecve`. So a binary replaced on disk mid-run is never paired with the running program. `hello` carries a **build id** compiled into both halves, and the client refuses a signer whose id differs (`GZ_SG_E_SIGNER_GONE`, then a restart of the program). `signer.gzs` has a format number in its head, and a newer signer migrates older records forward at unlock. The first S1 start migrates from the journal once (7.5). **A downgrade** below S1 brings back the in-process signer, which ignores `signer.gzs` and holds the seed in the program: nothing in one user's files can stop the same user from installing an old binary. The help says so, and the separated mode is the answer on host servers. D-signerspec-9 | Today an upgrade replaces one binary. Now the two halves must match, and they do because both come from one file descriptor |
| **The locked wallet** | The signer runs, locked, and serves only CONTROL's locked requests (5.1). The program holds only the KB subkeys and runs the watcher (`exit.md` W1). Nothing is signed: a member is offline for rounds, which the designer's mechanism tolerates (1242/1:17-18). A lock ends the signer process (7.3). With S1-A before S1-11, the unlock passes the passphrase through the program (MT-76, 11.1) | Unchanged for the person. The difference is that no key stays in any process while locked |
| **Windows** | Not supported by S1. The program does not build there today (`fork` in `sc_kdf.c`). A port would use `CreateProcess` with inherited handles, message-mode named pipes in place of `SOCK_SEQPACKET`, and the process mitigation policies (no dynamic code, no child processes) in place of seccomp. **But a process of the same user can read the signer's memory** (`OpenProcess` with `PROCESS_VM_READ`); normal applications cannot become protected processes. On Windows the separation would therefore stop program bugs and memory disclosure, not a same-user attacker. D-s1design-20 | — |
| **macOS** | Not supported by S1 (D-s1design-20). A port would use a `SOCK_DGRAM` socketpair, which keeps message boundaries on AF_UNIX, in place of `SOCK_SEQPACKET`. It would use the sandbox and the hardened runtime in place of seccomp, and `PT_DENY_ATTACH` and the absence of the `get-task-allow` entitlement in place of `PR_SET_DUMPABLE`: under the hardened runtime, `task_for_pid` on another process of the same user needs root or a debugging entitlement. No `systemd`, so the separated mode would be a `launchd` daemon under its own user. CI has no macOS job | — |

## 8. What may remain in the program process

The process-separation test (10.1 SP-1) scans the program for every **forbidden** item and allows only these, each with its reason (the full key list of revsp1b M1):

| Item | Why it may stay | Rule |
|---|---|---|
| KJ, KL, KH and their nonce keys, per `file_id` (0x0901) | symmetric file keys derived one way from MSK; none seals MSK, the seed or the words | `storage-encryption.md` 4.4 |
| KC, KM, KN and their nonce keys (`unlock_result`) | the start counter and the change and receive marks; symmetric, derived one way from the seed; none seals a secret. The receive mark stays the program's word for the INTERIM sweep's D38 fallback, milestone-only (MT-68; D-s1design-13) | 4.4, 10.3 to 10.5 |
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

- the passphrase, the words and an export passphrase (they are typed or shown only on the signer's page or terminal, 7.1, 7.6);
- the seed, PK, KW, KD, KS, KBK, MSK, KR, KG, KP (and every label not on 0x0908's list), BK, XR, EK, PKx, KX, `dsk` and KSS;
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
  - **At the `ch_complete` point:** the repeat after the unlock, in a new signer life with a new handle, returns the same signature and txid (4.2, keyed by channel and not by handle), and the latest commitment is broadcast and confirms in the regtest run.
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
  - SP-10: the C1 rebuild; SP-10b to SP-10f, the creation checks of 5.11 with the program's own checks faked to accept (draft 5);
  - SP-11: record decoding;
  - SP-12: funding bound to a round, and `fund_adopt` limited;
  - SP-13: the payout pin;
  - SP-14: the HTLC rule;
  - SP-15: the guard and the key index. A reused `key_index` cannot even be asked for, and the allocator's high-water mark survives a journal rollback within one signer life.
- **SP-16, migration** (7.5), with the deleted-file case.
- **SP-18 to SP-21,** the new checks of 5.10:
  - SP-18: the cooperative close (P-1b);
  - SP-19: purposes without a check are refused (P-1c);
  - SP-20: confirmations (P-8);
  - SP-21: the host's forward rule (P-7).
- **SP-17, the unlock page.** The page's parser refuses each of these with `400`, no Argon2id run and the token unchanged:
  - a wrong `Host`;
  - a wrong `Origin`;
  - a used or expired token;
  - a body over 4 KiB;
  - a second field;
  - a second `GET` with the same token (the token is then spent);
  - a sixth wrong passphrase on one token.

  A connection that sends no byte for 2 s is dropped, and a second connection is then served. A correct `POST` unlocks. The program's memory (SP-1's scan) never holds the passphrase. A program that tries to `accept` on the listener has no descriptor to accept on. The listener is descriptor 9 and the accepted connection 8, and writing to descriptor 2 kills the signer with `SIGSYS`. With `signer.gzs` empty, the page carries the rebuilding notice. **A raw HTTP client** in the program's process, holding a program-obtained token, fetches the page with a correct `Host`: it gets the page, which holds nothing the program does not already know (no words, no secret, no mark), as revsp1b R3-M2 requires the design to claim.
- **SP-22, export and import** (revsp1a R2-M2, revsp1b R2-M2). A profile 1 export with the words chosen on the page opens with the export passphrase and holds the words' entropy. One without that choice holds no entropy, whatever the program sends: no request field can add the words. SP-1's scan after the export finds neither the export passphrase nor the entropy in the program. An import of the first export restores the same host key, and its funding txid list equals the original's.
- **SP-23, the separated mode** (3.4). A fake listener at another path, or one run as the person's own user or as the program's user, gets no passphrase from `gazpacho-unlock` (the peer user id check fails, and the passphrase prompt never appears). **Fix round 1 (revsgnb H2):**
  - the program's user tries to write the login user's shell files, a `PATH` entry, the browser profile and `/usr/bin/gazpacho-unlock`, and each write fails with `EACCES`;
  - the program's user tries to read `keys.gzk` and `signer.gzs`, and each read fails with `EACCES`;
  - the program's user sends a clean `lock`, then serves a look-alike page on an unprivileged port; the person's flow, driven by the test through `gazpacho-unlock`, sends the passphrase only to the pinned service;
  - the installer refuses a login user in group `gazpacho`.

  The rest of SP-23 is unchanged. The program's user cannot kill the service (`kill` gives `EPERM`) or write `signer.gzs`. A rollback of `signer.gzs` is impossible for the program's user, and the guards hold across a program restart: `sign_other` for an `n` already signed with another txid is refused after a restart with a rolled-back journal. **During the restart after `lock`** (and with the service stopped), a `bind` by the program's user on the pinned page port fails with `EADDRINUSE` or `EACCES`, and on a socket path with `EACCES`; the bookmark then reaches the new service process. A service started without its four listeners exits 2 and binds nothing. SP-7's seccomp cases run against the service's descriptor table (revsp1a R3-M1, R3-L1; revsp1b R3-M3, R3-L1).
- **SP-24, silence at a breach** (5.10 P-4b; fix round 1, revsgnb H3; S1-15).
- **SP-25, the host's penalties** (5.10 P-4c; fix round 2, revsgnb R1-H1; S1-16).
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
| `page-token-get-twice` | SP-17 |
| `sg-close-unchecked` | SP-18 |
| `sg-purpose-default-allow` | SP-19 |
| `sg-confirm-skip`, `sg-confirm-reuse`, `sg-confirm-body-unbound` | SP-20 |
| `sg-forward-unmatched` | SP-21 |
| `export-words-from-caller` | SP-22 |
| `cli-peer-uid-unchecked` | SP-23 |
| `sg-result-key-handle` (a repeatable result keyed by handle) | SP-3's `ch_complete` point |
| `sg-partials-not-sealed` | SP-12's restart case |
| `sg-restore-from-program` (the `C12` mask on a program request) | SP-16's deleted-file case |
| `sg-funding-tx-unchecked`, `sg-r1-amounts-skip` (draft 5) | SP-10b |
| `sg-round-id-from-node` (MT-69) | SP-10c |
| `sg-host-propose-unchecked` (MT-70) | SP-10d |
| `sg-tip-floor-skip`, `sg-cond-widen` | SP-10e |
| `sg-ack-before-final` | SP-10f |
| `sg-limit-default-open` (the exposure limit not 0 at set-up) | SP-21's default case |
| `sg-exposure-claim-not-cleared` | SP-21's force-close case |
| `client-build-id-unchecked` | a test: a signer of another build id is refused at `hello` |
| `sg-spend-back-after-partials` (fix round 1) | SP-12's spend-back case |
| `sg-exposure-auto-clear` (fix round 1) | SP-21's unfunded-factory and no-page cases |
| `sg-forward-unproven-factory` (S1-14) | SP-21's S1-14 case |
| `sg-receipt-skip`, `sg-receipt-any-tower`, `sg-blob-hash-unchecked` (S1-15) | SP-24 |
| `sg-invoice-from-program` (fix round 1) | SP-20's substituted-invoice case |
| `sg-tip-ceiling-skip`, `sg-role-from-request` (fix round 1) | SP-10e, SP-10g |
| `sg-cap-skip` (A5) | A5's above-the-cap test |
| `unlock-program-user-reads-keyfile` (S1-13) | SP-23's `keys.gzk` case |
| `sg-host-penalty-dest`, `sg-host-receipt-skip` (S1-16) | SP-25 |
| `sg-clear-without-host-receipt` (S1-16) | SP-21's breach-after-clearing case |
| `sg-close-before-a1b` (purpose 4 allowed before A1b) | SP-10h |

## 11. The pieces and the estimate (for review)

### 11.1 Creation first: slice S1-A, before any signet balance (draft 5)

**What the owner asked** (ten-step plan, 2026-12-17, step P-6; `docs/ROADMAP-1.0.md` 6.1): the separate signing process repeats the factory-creation checks itself, so a hacked wallet program cannot get a bad factory signed, before any signet member holds a balance. MT-69 and MT-70 go with it.

**Why S1-A is not just S1-9.** Draft 4 put the creation checks (S1-9) in the library, delivered in-process in its PR 1, with the process in a later PR. While the program can derive the factory key, a hacked program simply signs the tree itself, and a check in the library binds nothing. So **the smallest slice that meets P-6 must also take the seed, the master key and every factory, contribution and host key out of the program** (D-signerspec-1). That means the derivation layer (S1-1), the round operations (S1-2), the codec and the process (S1-4, S1-5), and the unlock and storage keys (part of S1-6). Two things that are not about creation wait for S1-B, each marked:

[MILESTONE-ONLY] MT-76, The passphrase and the words pass through the program until S1-11. Here: in slice S1-A the program relays the passphrase in `unlock_begin`, and the words and new passphrase of set-up, restore and passphrase change in the matching CONTROL requests, to the signer, and wipes them at once; the person's AT_JOIN confirmation and every spend confirmation stay the program's word; a program that is compromised while the person types gets the passphrase, which in the child mode a look-alike page could get anyway (1.3). Real 1.0: every passphrase entry and confirmation is on the signer's own page or terminal (7.1, 7.6, P-8), and no request carries a passphrase. Designed: `docs/notes/signer-process.md` 7.6.

[MILESTONE-ONLY] MT-77, The host's on-chain wallet account key in the program until S1-3. Here: in slice S1-A the signer gives a **host** program, in `unlock_result`, the BIP 86 account key at `m/86'/coin'/0'` and nothing above it; a member program gets no account key at all, and the host's pinned receive scripts are allocated under account `1'` (`m/86'/coin'/1'`), which the signer never releases, so the account key reaches no pinned script (fix round 1; revsgnb M4); the host's funding wallet (`program/wport.c`) signs with it as it signs with the master key today; a hardened account node reaches no key under `m/254315617'`, so no factory, contribution or host key; a compromised program can still spend the on-chain wallet, as it can today. Real 1.0: the funding wallet runs over `gz_sg_fund_*` in the signer, bound to a round and confirmed by the host person (P-3, P-8), and the program holds no wallet key. Designed: `docs/notes/signer-process.md` 5.10.

**The pieces of S1-A**, in order (fix round 1: A1 and A3 split, A5 added; revsgna L2, M3; revsgnb M3. Fix round 2: A1b moved to S1-B, with cooperative closes refused until it merges; revsgnb D-revsgnb-5). Each is one PR with one commit per piece, SAFE, with two reviews (D-signerspec-12). The tests in each "tests first" list are written first and fail on `main`, and flipping them is the proof. **Until A3b and A4 have both merged, nothing here protects against a hacked program** (1.4): the earlier PRs stop bugs, and each is honest only about that.

| PR | Pieces | Files | Tests first | What it proves | Days |
|---|---|---|---|---|---|
| **A1a** the member's creation checks, in the library | S1-0 (row 170), 0.5-1; S1-2's round operations, 5-7; S1-9's member part (the purpose table, P-1a member side for both profiles, P-2 kinds 22 and 76), 2-3; 5.11's new inputs (`funding_tx`, `tip` with its floor, reorg allowance and ceiling, `cond`), the role check and the signer's records in memory, 2.5-3.5; `GZ_TREE_CHECK_NO_IMPORT`, 1. The member's round uses the signer's existing `derive_lobby` and `derive_host` (revsgna L3). `round_open` installs the TH-1 hold, whose design-2 rebuild `signer/hold.c` already does (#259, #282), so S1-9's 8-11 days fall to 5-7 across A1a and A1b | new `signer/round.c`, `signer/rebuild.c` (`hold_build` made shared), `signer/decode.c`; `signer/signer.c`, `hold.c`, `internal.h`, `include/gazpacho/signer.h`; `core/tree/checks.c`; `core/signing/signing.c` (the key hook gone); `core/node/signslot.c`; `program/executor.c`; `signer/tests/test_signer_round.c` (new), `signer/tests/mutants.txt`; `tools/signer-boundary-allowed.txt` (shrinks) | SP-10, **SP-10b**, SP-10c (within a life), SP-10e, SP-10f, SP-10g, R170-1 to R170-3; the regtest creation with the program's member check faked to accept | the signer refuses every bad creation itself, with the program's checks switched off, and the member's outputs are unchanged to the satoshi | 11-15.5 |
| **A5** the member's balance in the signer (revsgnb M3) | P-5's HTLC rule with CH-14 and a **sealed balance cap** (`UNPROTECTED_MAX` by default; raised only on the page, from S1-11), moved forward from S1-10. Draft 5 left all three in the program. **Until A4 merges,** A5's baseline (the last completed pair and the cap) lives in the signer's memory, so after a restart it comes from the program's journal; A5 binds across restarts only from A4 (fix round 2; revsgna R1-L1) | `signer/channel.c`, `signer/state.c` (with A4); `core/node/chanslot.c` | SP-14; a state above the cap, refused, and the member's balance unchanged to the satoshi | a hacked program cannot sign the member's balance over to the host, nor let it grow above the cap (across a restart of the signer from A4: MT-85) | 2-3 |
| **A2** every key out of the program's code paths | S1-1, 4-6: the derivation layer into `signer/`; the host, process and contribution keys' signatures; gates and seat keys; `slot_add` allocating `key_index` and the receive script (5.3); ECDH with the PROCESS kind. MT-77 for the **host role only**, with the host's pinned receive scripts under account `1'`, which the signer never releases (revsgnb M4), 1.5-2 | new `signer/keys.c` (from `program/keys.c`); `signer/signer.c`; `program/keys.c`, `net.c`, `executor.c`, `wport.c`; `ports/net/noise.c`, `peers.c`; `core/node/lobbyslot.c`; `core/lobby/host.c`, `member.c`; `tools/signer-boundary-allowed.txt` | SP-15; SP-13's index case; a member's `unlock_result` carries no account key; a host's pinned script is not under account `0'`; the symbol test | no program code path derives or holds a factory, contribution, host or process key; a member program holds no wallet key at all | 5.5-8 |
| **A3a** the codec and the process | S1-4 for every request S1-A uses, 4-5; S1-5, 4-5; the build id and `fexecve`, 0.5 | new `signer/client/` (`sgp_table.h`, `sgp_def.c`, the client), `program/signer_main.c`; `program/CMakeLists.txt`; `fuzz/corpus/sgp/` | SP-2; SP-3's mid-round and stalled points; SP-4; SP-7; the codec round trips; the regtest creation of A1a in process mode, with the same amounts and txids as in-process | the signer runs as its own process, hardened, and serves every S1-A request | 8.5-10.5 |
| **A3b** the keys of storage in the signer | S1-6's split of `gz_sc_vault_t`, `file_keys`, `journal_header`, `guard_seal`, 3-5; the relayed set-up, restore and passphrase change (MT-76), 1.5; `GZ_SIGNER_PROCESS` ON in every build and `program_release_build` asserts the client link: **MT-67 removed** | `ports/storage/crypto/sc_journal.c`, `sc_kdf.c`; `program/store_unlock.c`, `main.c` | **SP-1** (the scan: no seed, MSK or signing key in the program at the six points, with the positive control); SP-3's mid-unlock point | the program's memory holds no seed and no signing key | 4.5-6.5 |
| **A4** the signer's records | S1-7's file with only the creation records, key-index marks, pins, seat keys, `ready` digests, the tip floor, `cond`, the sealed role and cap, and the last completed pair per channel; S1-12's `migrate` for those records; **MT-69 removed** | new `signer/state.c`; `signer/hold.c`; `signer/include/gazpacho/signer.h`; `core/node`; `program/` (the state descriptor) | SP-10c across a restart; a second tree on a signed outpoint after a journal rollback, refused; SP-5; SP-16's creation case | the creation guards survive a restart; the signer no longer takes the `round_id` from the node | 4-6 |
| **S1-A** | | | | | **35.5-49.5** |

The sum, piece by piece: 11 + 2 + 5.5 + 8.5 + 4.5 + 4 = 35.5, and 15.5 + 3 + 8 + 10.5 + 6.5 + 6 = 49.5. The solo tree is adopted (#309) and the leaf pair stays for saved factories (MT-78), so both sets of rows are built: B's rows add 2-3 days inside A1a, added, not swapped (revsgna L4), and S1-A is 37.5-52.5 with them.

- **"A3"** means both A3a and A3b, here and in 1.4.
- **When P-6 closes** (revsgna M1; D-signerspec-1). P-6, "a hacked wallet program cannot get a bad factory signed", is met **only when A3b and A4 have both merged**: A3b because until then the program holds the seed and signs what it likes, A4 because until then a restart forgets the C10 records. MT-69 leaves at A4, but its removal alone does not close P-6. The balance gate's item (`docs/SLICE-2-PLAN.md`) names A3, A4 and A5 (fix round 2; revsgna R1-L1), and the roadmap's P-6 (#294) should cite this item rather than the markers.
- **A1b is not in S1-A** (fix round 2; revsgnb D-revsgnb-5). A1b's host steps (MT-70) protect the host's own funding, not a member: every member's signer rebuilds and checks the tree itself (A1a), and the owner assumes a hostile host anyway. Until A1b merges, both signers refuse purpose 4, the cooperative close, by the purpose table (fail closed; SP-10h), so no close is signed without C40. **The cost:** the merged cooperative close (roadmap B2) is off until A1b, so a member who wants out mid-factory uses its unilateral exit (`exit.md`, member-paid fees) or waits for E, and a hacked host program can still sign proposals of member keys it chose (1.4 row 6). **What it needs:** the balance gate's "B9-3 host proposal condition" (`docs/SLICE-2-PLAN.md`) keeps every member balance at zero until MT-70 is removed, so S1-A alone does not open the gate unless the owner moves that item after the first balances (D-signerspec-23). Until the owner answers, the item stands and the first balance waits for A1b too.
- **The order.** Builder 1: A1a, then A5, then A4 (A4 starts once A1a has merged). Builder 2: A3a from day one (it depends on nothing), then A2, then A3b (it needs A2). A1a uses the signer's existing `derive_lobby` and `derive_host`, so it does not wait for A2, and A2 moves `program/keys.c`'s remaining users (revsgna L3).
- **Estimate:** 35.5-49.5 days for one builder. **With two builders, about 21-27 days**: builder 1's 17-24.5 days, builder 2's 18.5-25, then about two days of integration, plus review rounds. A1b (3-4) then follows on whichever builder is free.
- **No slice without A4** (fix round 2: draft 5 fix round 1's offer is withdrawn; revsgna R1-L2, revsgnb D-revsgnb-5). Every lock ends the signer (D-s1design-14), so every unlock, and the server's daily reboot, is a restart. Without sealed records the signer must either refuse every hold and `ch_bind` after each restart, which strands every channel and forces exits, or take the `round_id` and the channel baselines from the program again, which is MT-69 and undoes A5. Neither is sound for balances (D-signerspec-16).
- **2b.** Slice 2b's first piece (#283, `core/signing`'s per-definition pool) merged on 2026-12-17, so D-s1design-24's revisit is due. A1a builds on the engine as 2b leaves it and touches `core/signing` only to remove the key hook. A1a's builder and 2b's coordinate through the coordinator.
- **The boundary.** No piece adds a line to `tools/signer-boundary-allowed.txt`. A1a and A2 shrink it, and A3b leaves only the test targets, the onion exception and MT-77's `wport.c` lines. If MT-77 cannot be done within the existing lines' counts, S1-3 moves into S1-A instead (+3.5-5.5 days).

**What S1-A does not do, and why that matters for balances.** With A5, the signer refuses a channel state that moves the member's balance to the host with no HTLC, or above the cap. It does not yet stop the cases of 1.4's last table: a payment to the host's invoice, silence at a breach, an unfunded factory, a poisoned export, the host's forwards and on-chain wallet, and in the child mode the passphrase at the next unlock. Each is bounded by A5's cap until its S1-B piece. **So S1-A meets P-6 ("no bad factory") for members, not "no lost balance".** D-signerspec-10 puts the choice of what that means for signet balances to the owner.

**S1-B: the rest of S1, before "S1 lands" and gate (a)**, in this order (fix round 2: the page first; revsgna R1-M1, D-revsgna-3). Nothing is built before the page it depends on:
1. **S1-11 first**, with its `local-api.md` amendment: the signer's page, P-8's confirmations with kinds 16 (clearing) and 17 (limits, allowances, tower keys, the tip floor reset), the invoice entered on the page, the address book and the export heads. It removes MT-76. Beside it, on the other builder, **A1b** (MT-70 removed; closes on again) and **S1-14** (burial proofs), neither of which needs the page;
2. then **S1-10's rest** (P-7 needs the page for the exposure limit and its clearing) and **S1-15** (P-4b needs the tower key pinned on the page). Before S1-11 they cannot be built soundly: with the limit fixed at 0 the host would forward nothing, and with no pinned tower no receipt could be accepted;
3. then **S1-16**, the host's penalties and the host-side receipt gate (P-4c), which needs S1-15's blob and receipt code;
4. then S1-3, which removes MT-77 and gives the host's account `1'` coins a spend path;
5. then S1-7's and S1-6's rests;
6. then S1-13, which removes MT-66 (MT-80 stays until another platform has the separated mode), and S1-8.

A1b keeps draft 5's contents:

| PR | Pieces | Files | Tests first | What it proves | Days |
|---|---|---|---|---|---|
| **A1b** the host's creation steps and the close (S1-B, first wave) | P-1a host side and P-2 kind 64 (**MT-70 removed**); P-1b, the close for both roles, and P-2 kind 70; purpose 4 allowed again | `signer/round.c`, `policy.c`, `decode.c`; `core/node/closeslot.c`; `docs/MILESTONE-TEMPORARY.md` | SP-10d, SP-18, SP-19; SP-10h flipped (a close with C40 is signed); the regtest close | a host signer signs only proposals it rebuilt from its own terms; a close pays each side what its channel state says, to the satoshi | 3-4 |

### 11.2 The whole of S1 (one table that adds up; fix rounds 1 and 2)

| Piece | In | Days | Note |
|---|---|---|---|
| A1a | S1-A | 11-15.5 | S1-0, S1-2, S1-9's member part, 5.11, NO_IMPORT |
| A5 | S1-A | 2-3 | moved from S1-10 |
| A2 | S1-A | 5.5-8 | S1-1, MT-77 host-only |
| A3a | S1-A | 8.5-10.5 | S1-4, S1-5, build id |
| A3b | S1-A | 4.5-6.5 | S1-6's key split, MT-76 |
| A4 | S1-A | 4-6 | S1-7's creation records, S1-12's creation part |
| S1-11 | S1-B, first | 9-11 | the page, P-8 with kinds 16 and 17, the invoice entered on the page and the address book, export heads (revsgnb M2, M5) |
| A1b | S1-B | 3-4 | S1-9's host part and close (MT-70); moved out of S1-A in fix round 2 |
| S1-3 | S1-B | 3.5-5.5 | the funding wallet, P-3 with the spend-back confirmation |
| S1-6, rest | S1-B | 2 | export sealing, page-driven flows' storage side |
| S1-7, rest | S1-B | 1-2 | repeatable results, sealed holds (row 229 (b)), S1-12's rest |
| S1-8 | S1-B | 4-5 | SP-1 to SP-25 both ways, the mutants |
| S1-10, rest | S1-B | 3-5 | P-4, P-7 with page-only clearing, 0x0615's HTLC-success part |
| S1-13 | S1-B | 7-11 | the separated mode (3.4) |
| S1-14 | S1-B | 5-7 | **new:** burial proofs (5.11), P-7's funded-factory rule |
| S1-15 | S1-B | 4-6 | **new:** signer-built state blobs and the receipt gate (P-4b) |
| S1-16 | S1-B | 4-6 | **new in fix round 2:** the host's penalties (0x0611) and the host-side receipt gate (P-4c); P-7's clearing without the page |
| **S1-A** | | **35.5-49.5** | |
| **S1-B** | | **45.5-64.5** | 9 + 3 + 3.5 + 2 + 1 + 4 + 3 + 7 + 5 + 4 + 4; 11 + 4 + 5.5 + 2 + 2 + 5 + 5 + 11 + 7 + 6 + 6 |
| **S1** | | **81-114** | 83-117 with the solo tree's rows (#309, 5.12) |

Draft 5 gave 65-89 for S1 and 32.5-46 for S1-A. Its A1 row (11.5-16) was below the sum of its own parts (16.5-23, revsgna M3): the unstated reason was that `signer/hold.c` already does the design-2 rebuild, which is now shown as S1-9's saving of 3-4 days, and the rest of the gap had been counted in S1-B. The difference from draft 5's total, about 12-19 days, is S1-14 (5-7), S1-15 (4-6), the separated mode's own users and `keys.gzk` (+3-5 in S1-13), the invoice on the page, the address book and export heads (+2 in S1-11), A5's cap and page-only clearing (+0.5-1), MT-77's account `1'` (+0.5) and the spend-back confirmation (+0.5), less S1-9's saving (3-4) and S1-6's split re-counted (-1), with rounding. Fix round 2 adds S1-16 (4-6) and moves A1b (3-4) from S1-A to S1-B.

**The calendar** (the coordinator sets the start). With two builders: S1-A in about 21-27 working days, then S1-B's 45.5-64.5 split across both, about 25-35 (S1-11 on one builder while A1b and S1-14 run on the other, then S1-10's rest beside S1-15, then S1-16 beside S1-3), then S1-8: about 50-67 working days plus review rounds. With three builders S1-B shortens to about 18-24. Whether that meets the 2027-04-10 checkpoint depends on the start date. The owner may defer S1-13 past "S1 lands" (MT-66), which saves 7-11 days, with host servers in the child mode and its stated limits until then.

Draft 4's table follows, kept for each piece's contents. **Its days are superseded by the table above.**

Plan draft 5 gives 22-33 days for S1, of which 2-3 are this file, "re-estimated at the review". Draft 1 re-estimated 27-38 days, because the library is not finished (section 2, finding 1). Draft 2 re-estimated 45-63 days, adding the checks of 5.10, the storage split, the unlock page, repeatable results and migration. Draft 3 re-estimated 58-81 days for fix round 2's work. **This draft re-estimates 60-83 days.** Fix round 3 adds:

- the host side of the cooperative close and the host's pinned receive script (P-1a, P-1b; revsp1b R3-H1): +1 day in S1-9;
- the forward pairing kept until the incoming HTLC settles, and the forwarding exposure limit (P-7; revsp1a R3-M2, revsp1b R3-M1): +1 day in S1-10;
- socket activation, the privileged port and the service's own descriptor table (3.4): inside S1-13's 4-6 days, which already had a unit and a port; the withdrawn signer phrase saves about as much in S1-11.

Fix round 2's work, already in draft 3's estimate:

- the cooperative close's C40 in the signer, and the purpose table (P-1b, P-1c; revsp1a R2-H2): +2-3 days in S1-9;
- every passphrase entry routed to the signer and the confirmations (7.6, P-8; revsp1a R2-H1), the page-driven export and import (revsp1a R2-M2, revsp1b R2-M2), and the `local-api.md` amendment PR: +4-5 days in S1-11;
- the host's forward rule and the allowances (P-7; revsp1a R2-M1): +2-3 days in S1-10;
- the signer service for host servers (3.4; the coordinator's R2-M1): a new piece S1-13, 4-6 days;
- the tests SP-18 to SP-23: +1 day in S1-8.

Days are build-server working days of one builder, gates included, reviews not.

| Piece | What | Days | Depends on |
|---|---|---|---|
| S1-0 | Row 170: R170-1 on `main`; the library's own context and flag in both link modes; R170-2, R170-3 | 0.5-1 | — |
| (B0-6) | The tower message of 5.9 on #196 | (3-5, B0-6's own) | 5.9, reviewed |
| S1-1 | Library, part 1 (`signer.md` S4): <ul><li>the derivation layer (`program/keys.c` into `signer/`);</li><li>gates and seat keys; `slot_add` allocating `key_index`;</li><li>envelopes, terms, binding;</li><li>ECDH with the PROCESS key kind;</li><li>`account_xpub`, `process_pub`;</li><li>`port_sign`, `port_secret`, `gzp_net_sign` and `noise.c`'s static key gone;</li><li>the slot prefix renamed (D-s1design-12)</li></ul> | 4-6 | — |
| S1-2 | Library, part 2 (S4): <ul><li>`round_open`, `nonce`, `partial`, `round_close`;</li><li>K20's save and resend of the host's `round_tier_result` and `round_abort`;</li><li>`core/signing`'s key hook and `signslot.c`'s key pairs gone;</li><li>`signing-allowed-calls.txt` shrinks</li></ul> | 5-7 | S1-1; ordered before Slice 2b's engine rewrite (D-s1design-24) |
| S1-3 | Library, part 3 (S5): the funding wallet over `gz_sg_fund_*`, with 5.10 P-3's binding to a round and its "partials complete" record; `program/wport.c` becomes a thin port | 3-5 | S1-1, S1-2 |
| S1-4 | The codec: <ul><li>`sgp_table.h`, frames, ids;</li><li>every request and reply;</li><li>`sgp_def.c` and the other canonical encodings, the computed frame limit;</li><li>round-trip tests and the fuzz targets</li></ul> | 4-5 | — (the header exists) |
| S1-5 | The process: <ul><li>spawn, the lock file, kill and reap;</li><li>hardening, the fixed descriptors and seccomp;</li><li>the server loop and the client library;</li><li>deadlines and "signer gone";</li><li>the 4.3 measurement</li></ul> | 4-5 | S1-4 |
| S1-6 | Storage in the signer: <ul><li>split `gz_sc_vault_t`, which today holds the seed and MSK in the program (`ports/storage/crypto/sc_journal.c:27-35`);</li><li>`file_keys`, `journal_header`, `guard_seal`, `program_key`, the export's sealing (0x090E, 0x090F);</li><li>set-up, restore, passphrase change and show words driven by tokens;</li><li>`lock` and IL-5's drop over CONTROL (with #235)</li></ul> | 6-8 | S1-5 |
| S1-7 | The signer's state: <ul><li>`signer.gzs`, KSS, the head, records and chain;</li><li>the save-before-sign order and repeatable results keyed by channel;</li><li>compaction on descriptor 7;</li><li>the cross-check;</li><li>held trees, pins, channel numbers and states, incarnation, `c`, key index, C10, plans, "partials complete", `t` per tower (0x0804) moved in;</li><li>row 229's (b)</li></ul> | 4-6 | S1-5, S1-2 |
| S1-8 | SP-1 to SP-23 (SP-24 from S1-15), both-ways CI, `--fail`, the link check, the mutants of 10.4; the release build switched to the client | 4-5 | all |
| S1-9 | 5.10 P-1 and P-2: the purpose table; the C1 rebuild in `round_open` for both roles; C40 for the close, member and host sides, and the host's pinned receive script; record decoding for the kinds that commit a party. **S1-9a** (INTERIM creation, the close, decoding) needs nothing outside S1. **S1-9b** (design-2 creation) uses #243 TH-1's builder (SL2-B9 B9-3) | 8-11 | S1-2; S1-9b also on B9-3 (revsp1a R2-L5) |
| S1-10 | 5.10 P-4, P-5 and P-7: the payout pin, the HTLC rule, the host's forward rule with its pairing until the incoming HTLC settles and the exposure limit; P-6's key index and guard checks | 5-7 | S1-7 |
| S1-11 | The signer's page and every passphrase flow: the listener, the fixed parser and page, tokens and their life, `confirm_begin` and P-8's confirmations and allowances, `signin_begin`, `restore_start_begin`, the export and import pages, the child-mode `gazpacho unlock`, `fuzz_sgp_page`, SP-17, SP-20, SP-22; the `local-api.md` amendment PR of 7.6 | 7-9 | S1-5, S1-6 |
| S1-12 | Migration (7.5): `migrate`, `fund_adopt` limited, the rebuilding notice, SP-16 | 1-2 | S1-7 |
| S1-13 | The separated mode (3.4): `gazpacho separated install`, the three users and two groups, the two socket units and the two service units (socket activation), the privileged pinned port, `keys.gzk` moved into the service's folder, the service's descriptor table and filter, the socket connection in the client, the root-owned `gazpacho-unlock` with its `SO_PEERCRED` check, SP-23 with fix round 1's cases | 7-11 (fix round 1: was 4-6) | S1-5, S1-11 |
| **Total** | | **60-83** (59.5 rounded up) | |

- **Calendar (draft 4's; superseded by 11.2's calendar above, kept for the record).**
  - **With three builders from 2027-01-11:**
    - track A, the library and its policy (S1-0, S1-1, S1-2, S1-3, S1-9): 20.5-30 days;
    - track B, the process, storage and page (S1-4, S1-5, S1-6, S1-11): 21-27 days;
    - track C, state, policy, migration and the service (S1-7, S1-10, S1-12, S1-13): 14-21 days, after S1-5 (from about day 8-10), so ending around day 22-31.

    The critical path is the longest track, then S1-8: 26-36 days. "S1 lands" falls around 2027-02-16 to 2027-03-02, plus review rounds, inside the 2027-04-10 checkpoint.
  - **With two builders:** about 30-42 days each, with stalls on the dependencies. That is about 2027-03-02 to 2027-04-01 with review rounds, which keeps about one to five weeks of margin.
  - **With one builder:** 60-83 days, about 2027-04-05 to 2027-05-06, which **misses the checkpoint**. **At least two builders are needed,** and three give real margin.
  - **What can be cut if the checkpoint is at risk** (the owner's to choose): S1-13 (4-6 days) can follow "S1 lands", with host servers on the child mode and its stated limits until then (milestone-only, MT-66; D-s1design-29).
- **What would move it:**
  - Slice 2b (#246, `SIGNING-64.md`; 2027-01-31 → 02-23) rewrites `core/signing` (a sparse slot pool, 65 participants, 512 items), the code S1-2 changes. The order chosen is S1-2 first, at about 2027-01-17 → 01-26 after S1-1 (D-s1design-24; revsp1b nit). If 2b starts first, S1-2 moves after 02-23 and the critical path grows by about three weeks.
  - #243's TH-1 code (SL2-B9 B9-3), which has no date in plan draft 5 (revsp1a R2-L5). S1-9a does not need it. If B9-3 is not merged when S1-9a ends, S1-9b waits, and "S1 lands" still happens with INTERIM creation rounds checked and design-2 creation rounds **refused** by the purpose table (fail closed), until S1-9b lands.
  - #241 and #215, if they change the round items.
  - Seccomp surprises from OpenSSL or libsodium inside the signer (the S1-5 measurement).
  - The storage edge cases in S1-6: the start rule, guard merges.
  - The `local-api.md` amendment's review (7.6), which S1-11 depends on.
- **Delivery** (changed in draft 5 and fix rounds 1 and 2). Plan rule: one PR with one commit per piece. At 81-114 days that PR would be too large to review. **Recommendation,** with the coordinator's agreement, each SAFE with two reviews (D-s1design-16, D-signerspec-12):
  - S1-A as six PRs, A1a, A5, A2, A3a, A3b, A4 (11.1);
  - S1-B as nine PRs: S1-11 after the `local-api.md` amendment; A1b; S1-14; S1-10's rest; S1-15; S1-16; S1-3; the rests of S1-6 and S1-7; S1-13 with S1-8.

  Draft 4's five-PR split is replaced, because its first PR put the checks in the library while the program still held the seed.

## 12. Decisions

Each line is in the register's form. IDs are D-s1design-n. Lines changed in fix round 1 or 2 say so.

- `[DEVIATION] D-s1design-1 A signer process, unlike SuperScalar's in-process key pairs — designer: silent on process separation (1242/1, 1143/1, /16, /26); SuperScalar: participants' secp256k1_keypair in the factory struct (factory.h:356) — options: keep keys in-process (as upstream); a separate process — choice: a separate process, as the owner decided (PLAN.md "Idle lock" row: "a separate signer process, before 1.0.0") and plan draft 5 Track S S1 require; it changes nothing on the wire — revisit never.`
- `[OPTIONS] D-s1design-2 The tower session key: derived, not imported — #196: a random session key kept in the journal and imported (gz_sg_tw_key_import); signer.md D1: no other code holds a key — options: (a) import as on #196; (b) derived at m/254315617'/net'/9'/epoch'/t', the program journals t and the public key; (c) random, kept in the signer's own state — choice: (b), because the journal holds no secret, the library and process interfaces are the same, it needs no signer state before S1-7, and the epoch keeps watchtower.md's "a restore cannot extend old blobs"; t's reuse after a journal rollback before S1-7 costs privacy only (5.9) — revisit if a tower must accept a session across a restore.`
- `[DEVIATION] D-s1design-3 Two sockets, not one per client part — signer.md 10: a socketpair per client part, each with a capability mask — options: one per engine; one; two (CONTROL, WORK) — choice: two, with the mask table kept in code, because inside one program process every socket is reachable and per-engine masks stop only confused-deputy bugs, which the table still stops — revisit when any part (the transport) moves to its own process.`
- `[DEVIATION] D-s1design-4 No mlockall in the signer — signer.md 10: mlockall(MCL_CURRENT | MCL_FUTURE) — options: mlockall and a raised RLIMIT_MEMLOCK; sodium_malloc for secrets only — choice: sodium_malloc only, because the unlock's 256 MiB Argon2id cannot be locked under the default 8 MiB limit, and the secrets are what must not reach swap — revisit if the KDF moves out of the signer.`
- `[DEVIATION] D-s1design-5 A fixed-layout codec, not the TLV record writer — signer.md 10: "typed TLV messages written with the project's own record writer" — options: TLV; fixed layout from one table — choice: fixed layout, one valid encoding per request and nothing unknown to skip — revisit never.`
- `[OPTIONS] D-s1design-6 (changed in fix rounds 1 to 3) The passphrase and the words go to the signer's own page, never through the program — signer.md 10: "To be confirmed when the program's unlock path is final"; draft 1 sent them through the program (revsp1a M-1) — options: (a) through the program, wiped after; (b) a page served by the signer on a loopback listener it makes itself before seccomp, framed by the program's interface, another origin, with a one-time token and Host and Origin checks; (c) a native password prompt — choice: (b), so no memory disclosure or bug in the program sees the passphrase; residual (revsp1b R2-M1, R3-M2, coordinator R2-M1): in the child mode a live compromised program can draw a look-alike at any passphrase entry, and nothing on the page can prove the signer to the person (the signer phrase is withdrawn, D-s1design-28); on host servers the signer service (D-s1design-29) gives verifiable channels — revisit with a native desktop shell, which allows (c), or an OS facility that lets a browser verify a local page.`
- `[OPTIONS] D-s1design-7 (changed in fix rounds 1 and 2) Rollback of the signer's own file across a restart — VLS: the signer keeps state the node cannot roll back — options: (a) same user, a hash chain head and guard counter cross-checked with the program's journal; (b) a separate OS user; (c) a monotonic counter in the OS key store or a TPM — choice: (a) in the child mode, stated as an accident check only, so 1.2's guards hold within one signer life; (b) is now built for host servers as the signer service (3.4, D-s1design-29), where the guards hold across restarts — revisit when the storage 8.7.3 store record lands, which allows (c) on desktops.`
- `[OPTIONS] D-s1design-8 backup_root leaves the signer — #196 keys.md 13: never a signing key, derived when needed — options: (a) the signer returns backup_root (0x0803) and the program derives locators and blob keys; (b) the signer derives each locator and key itself (one request per blob) — choice: (a), a symmetric read capability that signs nothing and cannot move coins (invariant T); (b) costs many requests for no money protected — revisit if reading backups becomes a privacy concern the owner ranks above this.`
- `[OPTIONS] D-s1design-9 The tower service's own key stays in its process — WT-8: the member's key must sign through signer/ — options: the tower service runs a signer process too; it keeps its key in sodium_malloc memory in its own process — choice: the latter; the service holds no seed and no coins, and its key's theft is caught by the member's random check challenge (watchtower.md 6) unless the thief also stores the blobs, which makes it a tower — revisit if the tower service gains a wallet.`
- `[OPTIONS] D-s1design-10 The payer's onion session key stays in the program — tools/signer-boundary-allowed.txt, SL2 onion block: "S4's design writes a named exception … or moves it into signer/" — options: move the three key steps into the signer; a named exception — choice: the exception; a one-time key from the random port, never journalled, that identifies nobody and signs nothing — revisit if onions become reusable (route blinding with a long-term key).`
- `[UNCLEAR] D-s1design-11 The member's process key has no key kind for ECDH — signer.md 2.3: ECDH with HOST or CONTRIBUTION; keys.md 1: the member's transport key is the process key at 3'/k' — options: map it to CONTRIBUTION; add GZ_SG_KEY_PROCESS (5) — choice: add it, ECDH only, in S1-1 — revisit never.`
- `[UNCLEAR] D-s1design-12 gz_sg_ is both the signer and core/node's signing slot — options: keep both; rename the slot to gz_ss_ — choice: rename in S1-1, with the removal of gz_sg_keys — revisit never.`
- `[OPTIONS] D-s1design-13 D38's reported mark under S1 — signer.md 2.3: the fallback goes "when the signer stage reads storage" — options: the signer keeps the receive mark in its own state; keep D38 — choice: keep D38 for the INTERIM sweep [MILESTONE-ONLY], which goes with INTERIM trees, bounded by the signer's sweep_index_cap and the pin; the design-2 recovery's operations (0x0Bxx) take their destination from the signer's own state — revisit at the design-2 recovery's design.`
- `[OPTIONS] D-s1design-14 The signer exits at every lock — options: wipe and stay up; wipe and exit — choice: wipe and exit, so that a missed buffer does not outlive the lock; the cost is one process start per unlock, and pre-shared nonces are protected by the H1 hold (D-s1design-21) — revisit never.`
- `[OPTIONS] D-s1design-15 Row 170, the illegal callback — designer: silent; SuperScalar: the caller's context — options: (a) abort everywhere; (b) log and return 0 everywhere; (c) in the signer library (both link modes), a counted callback with a per-request flag that refuses and wipes the request's nonces; in the program, (b); in the tools, (a) — choice: (c), fail closed for the request without a denial of service that locks the wallet — revisit at each secp256k1-zkp pin change.`
- `[OPTIONS] D-s1design-16 (changed in fix rounds 1 to 3) Delivery as five PRs, not one — plan: one PR with one commit per piece — options: one PR of fourteen pieces; five PRs by track (the service on its own) — choice: five, on the coordinator's agreement, because a 60-83-day PR cannot get a 30-45-minute quick read — revisit if the coordinator prefers otherwise.`
- `[OPTIONS] D-s1design-17 (changed in fix rounds 1 to 3) The estimate includes signer.md S4, S5, the checks of signer.md 10 and fix rounds 2 and 3 — plan draft 5: 22-33 days — options: count them inside S1 (60-83); count S4/S5 separately (S1 itself about 49-65); defer S1-13 past "S1 lands" (56-77) — choice: inside, because S1's outcome (no signing key and no passphrase in the program, and no money-moving signature without the signer's check or the person's confirmation) cannot be reached without them; S1-13 is the one piece that can follow, the owner's call — revisit at the two reviews.`
- `[OPTIONS] D-s1design-18 (changed in fix round 2) Payments, fundings and sends the program starts — VLS: velocity limits and approved destinations; local-api.md N5: the passphrase in every spend request — options: no limit (draft 2); a confirmation on the signer's page per spend, bound to what it signs; a spending allowance the signer enforces, raised only on its page — choice: a confirmation per payment, host funding and spend (P-8), with a payment allowance and a host funding allowance, both 0 by default (N5's rule) and raised only on the signer's page; a host's forwards need neither (P-7) — revisit when an unattended host needs a funding allowance above 0, or at the balance gate before any balance above UNPROTECTED_MAX relies on S1; this now names the host's on-chain wallet (revsp1a R2-M1).`
- `[DEVIATION] D-s1design-19 (new) The signer allocates lobby key indexes — contract-v2.md 13 and journal.md 8.3: the node allocates the pair and saves it with the guard; designer 1242/1:412: new keys at each timeout tree — options: the node allocates and the signer refuses an index at or below its mark; the signer allocates — choice: the signer allocates, and the node saves what it returns in the same batch as before, so no request can name an index — revisit never.`
- `[UNCLEAR] D-s1design-20 (new) Linux only for S1 — signer.md 10: "On platforms without seccomp it runs with the other measures" — options: a reduced macOS mode; Linux only — choice: Linux only, because macOS lacks prctl, seccomp and AF_UNIX SOCK_SEQPACKET and CI has no macOS job — revisit when macOS becomes a target.`
- `[UNCLEAR] D-s1design-21 (new) Pre-shared nonces and the idle lock — LADDERING-DESIGN 8.2: secret nonces in memory through a check-in window; local-api.md 4.10: H1 holds the lock for a signing round — options: a check-in counts as H1 until its window closes; the lock wipes them and the member is removed from the window — choice: count it as H1 (recommended); 4a's spec decides — revisit at 4a's spec.`
- `[OPTIONS] D-s1design-22 (new) The host's per-commitment secrets stay in the program — CH-OP-3: random, journalled by the host; keys.md 12.2: the host's mirror needs them after a restore — options: keep them in the program; keep them in signer.gzs and reveal each only once n + 1 is completed — choice: keep them in the program; a leaked secret risks only the host's own to_local, signer.gzs is not in backups, and the restore mirror reads the journal — revisit if a host asks for it.`
- `[CRITICAL] D-s1design-23 (new) Row 229 under S1 — owner 2026-12-08: "go with (a) for now" (tentative), "revisited when S4 exists" — options: (a) the journal's exit_hold and proposals handed back at every start; (b) holds sealed in signer.gzs; (c) refuse after restart — choice: (a) exactly as built until S1-7, then (b), with (a)'s records kept for migration and restores; the sealed hold wins on a conflict — revisit: the owner's answer to this line.`
- `[OPTIONS] D-s1design-24 (changed in fix round 2) S1-2 against Slice 2b's engine rewrite — #246 SIGNING-64.md: core/signing rewritten 2027-01-31 → 02-23 — options: S1-2 first, 2b builds on the signer's round operations; 2b first, S1-2 after; one combined change — choice: S1-2 first (about 01-17 → 01-26, after S1-1; revsp1b nit), with the round operations' bounds taken from the constants 2b raises — revisit if 2b starts before S1-2 lands.`
- `[OPTIONS] D-s1design-25 (new) The checks of signer.md 10 kept and widened — signer.md 10: the member's C1 rebuild, record decoding, destination allowlists for exits and penalties; draft 1 dropped them (revsp1a H-1, revsp1b H1) — options: defer them with a [DEVIATION]; keep them in S1; keep them and add funding bound to a round (P-3), the HTLC rule (P-5) and the host's own rebuild — choice: the last, because each closes a path by which a compromised program moves money — revisit never.`
- `[UNCLEAR] D-s1design-26 (new) DeterministicSign's rand — LADDERING-DESIGN 8.3: rand omitted, "Kept [I] until BIP 327 is quoted first-hand"; K20: fresh randomness — options: omitted; fresh — choice: none here; 0x0205 is reserved with its last-signer check and no rand field, and 4a's spec decides — revisit at 4a's spec.`
- `[CRITICAL] D-s1design-27 (new) Every passphrase entry and every consent goes to the signer — local-api.md: sign-in is the passphrase (owner decision 14), the passphrase in every spend and words request (N5), and under at_join the passphrase comes with the ready; revsp1a R2-H1 — options: (a) keep local-api.md and state that the program sees the passphrase at every sign-in and confirmation; (b) move every passphrase entry to the signer's page or terminal, and make each spend and AT_JOIN ready a signer-held confirmation bound to the body the signer will sign (GZ_SG_E_CONFIRM otherwise) — choice: (b); decision 14 stands (sign-in is still the passphrase, typed on the signer's page); local-api.md is amended in its own SAFE spec PR before S1-11 (7.6) — revisit if the owner keeps local-api.md as written, which falls back to (a) and narrows 1.2.`
- `[OPTIONS] D-s1design-28 (changed in fix round 3: withdrawn) The signer phrase — local-api.md 24.2 item 25: an optional sign-in phrase against a squatting page, for 1.0.0; draft 3: a phrase sealed under KSS, shown on every signer page after the unlock; revsp1b R3-M2: the program obtains page tokens and can fetch the pages itself, so it reads the phrase; revsp1a R3-L3: the phrase was chosen on the phishable unlock page — options: keep it; show it only after a correct passphrase (relayable by a look-alike that posts the phished passphrase); withdraw it — choice: withdraw it and state in 1.3 that the child mode is phishable at every passphrase entry; the defence is the separated mode's pinned tab and CLI — revisit if a mark can be shown that no same-user process can fetch (an OS-drawn prompt).`
- `[OPTIONS] D-s1design-29 (changed in fix round 3) A verifiable signer on host servers — coordinator R2-M1: a fixed, user-verifiable channel pinned at set-up, or narrowed claims; revsp1b R2-M1 proposed /proc checks from the CLI; revsp1a R3-M1, revsp1b R3-M3: the pinned port was free during the restart after every lock — options: (a) the CLI checks /proc/<pid>/exe and fd (fails: a non-dumpable process hides both from its own user); (b) state the limit; (c) the signer as a service under its own OS user, with a socket path, user id and page port pinned in a root-owned file at set-up, its four listeners held by systemd socket activation across every restart, and the page port below 1024; (d) the client checks a signer key fingerprint (a browser cannot) — choice: (c) for host servers (S1-13), with a service that refuses to start without its listeners; (b) for desktops in the child mode; [MILESTONE-ONLY] host servers on the child mode until S1-13 lands, if the owner defers it — revisit if desktops can get a root install, or the OS key store offers an anchor.`
- `[DEVIATION] D-s1design-30 (new) The page token in the URL path — local-api.md:439: no secrets in URLs — options: the path; a hidden form field (needs a page served before the token is known); a cookie (refused by local-api.md F1) — choice: the path, as a one-time capability that grants nothing without the passphrase, spent at a second GET, five wrong passphrases or ten minutes, with no-referrer and no-store, and no logging in the signer — revisit if the page gains scripts or any other request.`
- `[OPTIONS] D-s1design-31 (changed in fix round 3) A check per round purpose, both roles, fail closed — close.md C40 and record 92 close_host_script (close.md:253); LADDERING-DESIGN 8 (purpose 5); revsp1a R2-H2, revsp1b R3-H1 — options: creation only (draft 2); member checks only (draft 3); every purpose checked for both roles or refused — choice: the last; creation (C1, and the host's own destinations derived by its signer) and close (C40 for the member; for the host, close_host_script equal to the host receive script the signer pins per scope, and its amount the rest after the members' balances from its own channel states and the fee) are checked at S1; purposes 2, 3 and 5 are refused until their slice builds the check (P-1c gives 4a's) — revisit at 4a's spec, or if close.md lets the host choose a destination the signer cannot derive.`
- `[OPTIONS] D-s1design-32 (changed in fix round 3) The host's outgoing HTLCs — VLS: forwards must be balanced, and an incoming HTLC is not released unpaid once its outgoing one is fulfilled; revsp1a R2-M1, R3-M2, revsp1b R3-M1 — options: no rule (draft 2); forwards paired until either side resolves (draft 3, drainable by fulfil downstream then fail back upstream); paired until the incoming HTLC settles, no fail-back after the outgoing one is fulfilled, and open exposure bounded by a limit set on the signer's page — choice: the last, plus confirmed or allowed own payments; residual: a program that never claims the incoming HTLC loses at most the limit — revisit if the host gains trampoline or multi-part forwarding (one incoming HTLC backing several outgoing ones), and at the wider-network slice (Slice 5, payment.md PM-OP-3), which needs a typed proof for an incoming HTLC from the host's outside node.`
- `[OPTIONS] D-s1design-33 (new) Export and import through the signer's page — storage-encryption.md 11: profile 1 under an export passphrase, the words only if chosen; revsp1a R2-M2, revsp1b R2-M2 — options: a passphrase field and a words flag on the CONTROL request; a page-driven export with the content streamed by the program — choice: the page; the export passphrase and the words choice are typed only there, the program streams the plaintext it already holds, and an import of a profile 1 export with the words is a page flow too — revisit never.`
- `[OPTIONS] D-s1design-34 (new) Who can start a restore — draft 2: the program's restore flag in unlock_begin; revsp1a R2-L2, revsp1b R2-L1 — options: the program's flag; only a page flow the person starts, with a notice on the unlock page whenever signer.gzs is empty — choice: the page; the C12 mask and the freeze's lift follow only a page-started restore, and the empty-state notice makes a deleted file visible; migration itself still trusts the journal once, stated in 1.3 — revisit with the signer service on desktops.`

**Draft 5's decisions** carry the ID of the job that wrote them, D-signerspec-n. D-s1design-16 and D-s1design-24 are also updated by them.

- `[CRITICAL] D-signerspec-1 (changed in fix rounds 1 and 2) The creation slice takes the seed out of the program — owner, 2026-12-17, step P-6: the signing process repeats the creation checks so a hacked wallet program cannot get a bad factory signed; draft 4 11: S1-9 in the library, in-process, in its first PR — options: (a) the checks in the in-process library only; (b) the checks in a process while the program keeps the seed; (c) a slice that also moves the derivation layer, the unlock and the storage keys into the signer (S1-A, 11.1) — choice: (c), because with the seed in the program a hacked program derives the factory key and signs without asking, so (a) and (b) stop bugs, not attackers; P-6 closes only when A3 (A3a and A3b) and A4 have merged, not when MT-69 and MT-70 are removed (revsgna M1, D-revsgna-2); it costs 35.5-49.5 builder-days, with A1b after it (fix round 2) — revisit never.`
- `[OPTIONS] D-signerspec-2 The passphrase relayed by the program until S1-11 (MT-76) — draft 4 7.1, 7.6: the passphrase only on the signer's page — options: build the page inside S1-A (+7-9 days on the critical path); relay it through the program and wipe it — choice: relay, because in the child mode a live compromised program can already phish at every passphrase entry (1.3, D-s1design-28); what the page adds is protection against a memory disclosure at the moment of typing and against forged confirmations, which matter for balances (S1-B) more than for creation — revisit if the owner wants the page in S1-A, or before any balance above UNPROTECTED_MAX.`
- `[OPTIONS] D-signerspec-3 (changed in fix round 1) The host's on-chain wallet account key in the program until S1-3 (MT-77) — signer.md 2.3: funding through typed operations; draft 4 P-3; revsgnb M4: m/86'/coin'/0' is the parent of every pinned script — options: S1-3 inside S1-A (+3.5-5.5 days); the account key to both roles; the account key to the host role only, with the host's pinned receive scripts and every member payout under an account the signer never releases — choice: the last: a member gets no account key, and the host's pins sit under account 1' (m/86'/coin'/1'), so the program can spend only the host's ordinary on-chain wallet, as it can today; if A2 cannot do it without new allow-list lines, S1-3 moves into S1-A — revisit at S1-3.`
- `[OPTIONS] D-signerspec-4 The import's second rebuild stays in the program — safety-rule.md C8 split row: three ways under rule 1 (Gazpacho's rebuild, the import in capacity mode, the amounts on the bytes) — options: link the SuperScalar import into the signer; keep it in the program and run the other two in the signer — choice: the program, because the import is a second opinion against a bug in Gazpacho's builder, not against a hacked program, and linking it would add a large codebase with undefined behaviour on shapes the rules exclude (signing-round.md 12) to the process that holds the keys; core/tree gains GZ_TREE_CHECK_NO_IMPORT for the signer only — revisit if the owner wants all three ways inside the signer.`
- `[UNCLEAR] D-signerspec-5 (changed in fix round 1) Chain and time facts are the program's word — safety-rule.md C5, C8 (the counted tip), C11 (burial), C4(d) (Dead) — options: (a) trust the program; (b) a tip floor in the signer, records never released, burial left to the program and bounded; (c) a header-chain proof from a compiled checkpoint (proof of work, signet's block signature, merkle proofs) — choice: (b) in S1-A, with the tip floor's 6-block reorg allowance, plausibility ceiling and page reset (revsgna L1), bounded by the signer's sealed cap (A5); (c) as the new piece S1-14 in S1-B, not at gate (a), because P-7's forwards and C11's crediting need it (revsgnb H1); testnet stays under the cap even with (c) — revisit at the owner's answer to D-signerspec-10.`
- `[OPTIONS] D-signerspec-6 The member's conditions in the signer — safety-rule.md C8: the member's own limits; today they are the program's settings — options: take them from the program each round; sealed in the signer, narrowed by the program, raised only on the signer's page — choice: the latter, as config (6.4), with the library's defaults until S1-11's settings page — revisit if the owner wants conditions the person can raise without the page.`
- `[OPTIONS] D-signerspec-7 How the host learns its pinned receive script — revsp1a R4-L1, revsp1b R4-L2 — options: a new request; a reply field of ch_bind, round_open or hello; slot_add allocates, pins and returns it — choice: slot_add, for both roles (the member's payout index is the signer's too), so the script exists before the first proposal and no request can name an index — revisit never.`
- `[OPTIONS] D-signerspec-8 (changed in fix rounds 1 and 2) The forwarding exposure limit's default, refusal and clearing — revsp1b R4-L3, revsp1a R4-L2, revsgnb H1, R1-H1, D-revsgnb-4 — options: clearing on an off-chain fulfilment; only on the signer's page; on a burial proof (S1-14); on a burial proof and the host's own tower receipts for the incoming channel's revoked states (S1-16) — choice: 0 by default (fail closed); GZ_SG_E_LIMIT (103); a fulfilment or the signed HTLC-success claim only marks a pairing ready to clear; the host person clears it on the page until S1-16 has merged, and from then on only a pairing with a burial proof and the host receipts clears without the page, because a burial proof alone does not stop a member's breach from undoing the forward — revisit if hosts find the page step too frequent before S1-16.`
- `[OPTIONS] D-signerspec-9 Upgrades and the two halves — draft 4 3.1: execve of the program's own path — options: execve of the path; fexecve of a descriptor opened at the program's start, and a build id compared in hello — choice: the latter, so a binary replaced mid-run is never paired with the running program; a downgrade below S1 cannot be stopped within one user's files and is stated (7.7) — revisit with the Windows or macOS port.`
- `[CRITICAL] D-signerspec-10 (changed in fix rounds 1 and 2) When signet members may hold more than UNPROTECTED_MAX — owner's plan (#294 4.2): the cap lifts when the balance gate closes, then P-10 is the signet run; owner, 2026-12-17: "why would we trust the host at all"; revsgna M4, R1-M1, revsgnb R1-M1 — options, each with what it waits for after S1-A and what stays open (1.4, 1.5): (i) when the balance gate closes, as approved: that needs S1-A and A1b (the B9-3 host proposal condition), about 3-4 builder-days after S1-A; open: payments to an invoice of the program's choice, silence at a breach, a factory never funded, a poisoned export, each up to the member's whole balance once the cap lifts, the passphrase at the next unlock (then everything), the host's forwards and on-chain wallet; (ii) once S1-11, A1b, S1-14, S1-10's rest and S1-15 have merged: 24-33 builder-days after S1-A, about 13-17 working days with two builders; open: on every desktop the passphrase at the next unlock (then everything) and a rollback after a new unlock; payments the person confirms or allows; the host's forwards undone by a member's breach and the host's silence at a member's breach (host money, until S1-16); the host's on-chain wallet (S1-3); (iii) only at gate (a), all of S1 with the separated mode on host servers: 45.5-64.5 builder-days after S1-A, about 25-35 working days with two builders, then S1-8; open: on every desktop the passphrase at the next unlock and a rollback, which no slice closes — effect on step 10 (P-10, the signet run): (i) it can start uncapped once the gate closes; (ii) it starts capped and the cap lifts during the run; (iii) it runs capped from start to end, unless it starts after S1 — choice: none; the owner's question, put neutrally: "May signet members hold more than UNPROTECTED_MAX (i) when the balance gate closes, (ii) once the signer's page, A1b, S1-14, S1-10's rest and S1-15 have merged, or (iii) only at gate (a)?"; until the owner answers, the cap stays (fail closed), the signer's sealed cap (A5) enforces it, and SLICE-2-PLAN carries it as a pending balance-gate item; step 8 (test builds) is not affected — revisit: the owner's answer.`
- `[OPTIONS] D-signerspec-11 Both tree shapes in one rule — ROADMAP-1.0 4.1; the tree shape settled on main after #309 (owner 2026-12-17: solo leaves first, a slot's kind fixed at creation; `terms.md` 4.2b, MT-78, MT-79) — options: write the signer's checks for one form and rewrite them later; write them against the tree form the signed proposal's records name, with each form's rows as that form's checks — choice: the latter; new proposals get only the solo tree's form (record 54 = 1, records 52 and 56 absent, builder version 3) from solo-6, the leaf pair's rows stay only for holds of factories saved under rule 0 or 1 (MT-78), and a form, version or record set the signer does not know is refused; 5.12 lists every row that differs — revisit when shared slots (#297) add a builder version (MT-79), and when the last saved leaf-pair factory ends (MT-78).`
- `[OPTIONS] D-signerspec-12 (changed in fix rounds 1 and 2) Delivery of S1-A — plan: one PR with one commit per piece; D-s1design-16: five PRs; revsgna L2; revsgnb D-revsgnb-5 — options: one PR; four (A1 to A4); seven (A1a, A1b, A5, A2, A3a, A3b, A4); six, with A1b moved to S1-B — choice: six, each mergeable and tested on its own, the coordinator's to confirm; each is SAFE with two reviews — revisit if the coordinator prefers otherwise, or if the owner keeps the B9-3 host proposal condition before the first balance (then A1b is effectively in the first slice, D-signerspec-23).`
- `[OPTIONS] D-signerspec-13 The signer never releases a creation record on the program's word — safety-rule.md C10: a record stops blocking when Aborted, Abandoned, Dead or Live, all chain or time facts — options: release on the program's word; never release — choice: never, because a funding outpoint whose round was abandoned or is Dead is never used again by an honest host (H11 puts each attempt on a new outpoint), so the cost is storage only, and compaction keeps the records; H11's same-input-0 check stays the program's, since skipping it risks the host's money, not the member's — revisit when S1-14's burial proof exists, which could release a record on a proven Dead spend.`
- `[OPTIONS] D-signerspec-14 C6 and C11's "holds the whole signed tree" before the ack — safety-rule.md C6, C11; signing-round.md 7.6, 7.7 — options: the program checks it; the signer signs round_ack (kind 76) only after verifying every final signature of the member's path under keys and sighashes it computed — choice: the signer (P-2, SP-10f), because the ack is what lets the host fund — revisit never.`
- `[CRITICAL] D-signerspec-15 (new, fix round 1) The separated mode: the program under its own OS user — revsgnb H2, D-revsgnb-2: the program ran as the person's login user, which can replace the CLI and the bookmark; owner 2026-12-17: "why would we trust the host at all" — options: state the limit; a dedicated program user, keys.gzk in the signer service's folder, a root-owned gazpacho-unlock — choice: the dedicated user, on Linux, in S1-13 (7-11 days); Windows and macOS stay in the child mode with its stated limits, because their equivalents (a Windows service account and the Credential Manager; a launchd daemon and the keychain) are each a project of their own (3.4's table; milestone-only, MT-80) — revisit when a second platform is a target.`
- `[CRITICAL] D-signerspec-16 (changed in fix round 2: withdrawn) The smaller slice without A4 — revsgna L6, R1-L2; revsgnb D-revsgnb-5 — options: S1-A with A4; without A4 — choice: with A4; the offer is withdrawn, because every lock and the daily reboot restart the signer, and without sealed records it must either strand every channel after each restart or take the round_id and channel baselines from the program again (MT-69, and A5 undone); neither is sound for balances — revisit never.`
- `[CRITICAL] D-signerspec-17 (new, fix round 1) Penalties that do not depend on the program asking — revsgnb H3, D-revsgnb-3; VLS: the watchtower is optional — options: state the loss; signer-built state blobs and a pinned tower's receipt before the channel advances above UNPROTECTED_MAX — choice: both: 1.3 and 1.4 state it, and S1-15 builds P-4b; until then A5's cap bounds the loss; the pinned tower must be run independently of the host, which the signer cannot check, so the page says so (fix round 2, revsgnb R1-L2); D-s1design-8 stays (a) for backup blobs, because state blobs need no backup_root — revisit when the tower design changes.`
- `[OPTIONS] D-signerspec-18 (new, fix round 1) The balance cap in the signer from S1-A — revsgnb M3: UNPROTECTED_MAX, the zero-balance gate and the invoice cap are program checks — options: leave them in the program until S1-10; move P-5, CH-14 and a sealed cap into S1-A as A5 — choice: A5 (2-3 days), so every bound 1.4 states for S1-A is the signer's — revisit never.`
- `[DEVIATION] D-a5-1 Two last states instead of one — P-5 says "the last state it signed or completed", one state — options: one state, judged across the two commitments; one per side — choice: one per side, exact on each; one state cannot be exact, because the two commitments differ while a payment is on its way — revisit with A4's record.`
- `[DEVIATION] D-a5-2 The secrets come with the request — 5.8's rows 0x0609 and 0x060A had no field for the secret P-5 checks — options: a new request; a field — choice: the field "paid" (secret, amount, expiry); no new request, no new purpose — revisit with the codec (A3a).`
- `[DEVIATION] D-a5-3 The exact balance on both roles — P-5 bounds a fall of this side's own balance — options: refuse only a fall; refuse any other balance — choice: any other, on both roles: a rise the payments do not explain is a fall of the other side, and the brief asks never lower or higher — revisit never.`
- `[UNCLEAR] D-a5-4 The member's own pending payments under the cap — CH-20 (a) and L5 count the balance and pending incoming; the note says "above the cap" — options: as L5; count them — choice: count them in the member's signer, in L5 on both sides and at an invoice's issue: a failed payment comes back and would otherwise carry an honest channel above the cap, where the signer would have to refuse the refund — revisit when the designer reads L5.`
- `[UNCLEAR] D-a5-5 The restart before A4 — 11.1 says the baseline "comes from the program's journal" — options: take it; prove as much as the journal can — choice: prove it (the completed signature, the member's own point, the other side derived from it); what is left, after a restart only, is a whole earlier journal or an empty one (MT-85; the member's whole balance in the channel, up to the cap, each time), and amounts the own commitment has no output for (a payment below the trim limit at the profile's fixed penalty rate, a balance below 330 sat), which no signature covers — revisit at A4, which removes it.`
- `[UNCLEAR] D-a5-6 The host's own number is not proved at a bind — a host's points are random, so an older own state of its own under a later number passes when the balances agree — options: refuse host binds; accept until A4 — choice: accept: a changed balance is refused, and the older state is one the host itself signed — revisit at A4.`
- `[UNCLEAR] D-a5-7 member_K at commitment 0 (changed 2026-12-28, fix round) — the program chose the first one, and a hacked one could name the host's key: every later balance, derived correctly, would be paid to it (up to the whole balance) — options: leave it to P-4's pin; derive it — choice: derive it: the member's signer signs only the key of its own payout script, as it derived it for the hold; channel.md 3.1 allows that key; no purpose added — revisit with P-4 (S1-10), if the pin is to be another script.`
- `[UNCLEAR] D-a5-8 A payment paid on one side and failed on the other — a program that gives a payment's secret away and then reports the payment failed is not caught, also when this signer has itself seen the secret on one of the two commitments: within a life each commitment is judged against the last one on its own side, and the two sides are compared only at a bind — options: accept; remember every hash proved on one side; the signer releases every secret itself — choice: accept in A5: the loss of each is that payment. What is held or pending at any one moment is at most the cap; the sum of such payments over time is not bounded, until P-8 — revisit with P-8.`
- `[UNCLEAR] D-a5-9 The fee rule's upper bound — P-5 names "the fee change of channel.md's fee rule, within its bounds"; the fee is the host's money and the signer holds no upper bound (CN-15's ceiling is the program's) — options: a constant in the signer; leave it — choice: leave it: a fee never changes the member's balance here — revisit with the host's slice (S1-16).`
- `[OPTIONS] D-a5-10 The cap above UNPROTECTED_MAX — the engine lifts L5 once a counting copy acknowledges; the signer does not — options: a request that raises it; the page only — choice: the page only (11.1); the engine keeps the signer's cap whatever copy there is (`balance_cap`), so both agree — revisit at S1-11.`
- `[DEVIATION] D-a5-11 The cap in the member's signer only — C3 and 11.1 put UNPROTECTED_MAX in "the signer" — options: both signers; the member's — choice: the member's, on both commitments; the host's keeps CH-14. The cap bounds what the member can lose, a commitment above it is never complete without the member's signer, and a host's signer that refuses what the member may rightly sign fails an honest channel — revisit never.`
- `[DEVIATION] D-a5-12 A signer's limit is a refusal by 7.4 — the engine failed the channel on any refusal of its signer — options: fail; refuse — choice: GZ_SG_E_LIMIT alone is a refusal: the member refuses the host's new payments in the commitment it cannot complete, and a commitment of the other side stays owed until the sum fits; every other refusal still fails the channel — revisit when the designer reads 7.4.`
- `[UNCLEAR] D-a5-13 L5 counts a payment failed back until it leaves both commitments, and the host asks L5 before it offers — channel.md 7.3 says "pending incoming", 7.4 that a host that limits itself never meets a refusal, without naming L5 — options: as before; both — choice: both: a payment failed back is still on a commitment; an honest payment may wait or fail one round trip earlier than strictly needed — revisit when the designer reads L5.`
- `[OPTIONS] D-a5-14 What the signer remembers of an unbound channel — nothing said — options: the whole states; numbers and digests; refuse every second bind — choice: numbers and digests of 1,024 outpoints for one life, and no room means no bind. A program that lost a state it had already asked a signature for cannot bind the channel again before the signer restarts: closed, not open — revisit at A4, whose record replaces it.`
- `[DEVIATION] D-a5-15 A sum above the cap may be signed when it does not rise — C3 says a state above the cap is refused — options: refuse; allow down — choice: allow a sum not above the last one on that side: refusing would hold the member's money in a channel that can no longer move — revisit with the page's cap (S1-11).`
- `[DEVIATION] D-a5-16 The penalty rate is the signer's constant — the state carries it and the note names no check — options: hold it fixed from commitment 0; the profile's only — choice: the profile's only (channel.md 10.3a), since no penalty can be built at another — revisit if a profile gets another rate.`
- `[OPTIONS] D-signerspec-19 (new, fix round 1) The invoice is entered on the signer's page — revsgnb M2 — options: the program supplies the invoice and the page shows its payee; the person pastes or scans it on the page, with a sealed address book — choice: the page, with the address book, in S1-11 — revisit if a native shell lets the program and signer share a verified input.`
- `[OPTIONS] D-signerspec-20 (new, fix round 1) The export carries the signer's channel heads — revsgnb M5 — options: trust the streamed journal; check each channel record against P-5's heads while sealing; seal the heads into the export and refuse an older journal at import and migrate — choice: the last, in S1-11 — revisit never.`
- `[OPTIONS] D-signerspec-21 (new, fix round 1) The role and the host key are the signer's — revsgnb L1 — options: a role per request; the sealed role, and the terms' host key equal to the signer's own in the host's round_open — choice: the latter, in A1a and A4 — revisit never.`
- `[OPTIONS] D-signerspec-22 (new, fix round 1) The spend-back after the host's partials — revsgnb H1 step 2 — options: automatic as now; refused; confirmed on the host's page, with the scope marked unfunded — choice: confirmed, so an honest host can still recover a stuck funding, and the scope's channels can never back a forward — revisit never.`
- `[OPTIONS] D-signerspec-23 (new, fix round 2) A1b after the first slice, with cooperative closes refused until it merges — revsgnb D-revsgnb-5; SLICE-2-PLAN "B9-3 host proposal condition" (no member balance until MT-70 is removed) — options: A1b in S1-A; A1b in S1-B with purpose 4 refused by both signers until it merges — choice: S1-B, because A1b protects only the host's own funding (every member's signer checks the tree itself) and refusing purpose 4 is fail closed; the cost is no cooperative close until A1b and a hacked host program signing proposals of member keys it chose; the B9-3 host item still holds every member at zero until A1b unless the owner moves it after the first balances, so the owner is asked: "may the B9-3 host proposal condition, which protects only the host, follow the first signet balances?"; until answered, it stands — revisit at the owner's answer.`
- `[UNCLEAR] D-signerspec-24 (new, fix round 2) S1-B's order against the signer's page — revsgna R1-M1, D-revsgna-3 — options: S1-10's rest and S1-15 before S1-11, failing closed (no forwards with the limit at 0; no receipt accepted); the page first — choice: S1-11 first, with A1b and S1-14 beside it, because P-7's limit and clearing and P-4b's tower pin need the page, and a pin taken on the program's word binds nothing — revisit if the owner answers D-signerspec-10 with (iii).`
- `[CRITICAL] D-signerspec-25 (new, fix round 2) The host's own penalties and receipt gate — revsgnb R1-H1, D-revsgnb-4; exit.md H14; 0x0611 reserved — options: count all exposure until the incoming channel is closed and buried; page-only clearing until host penalties exist; a new piece S1-16 with 0x0611 and P-4b's mirror on the host — choice: page-only clearing until S1-16, then S1-16 (4-6 days), after S1-15 — revisit when the tower design changes.`

## 13. Changes

- **2026-12-28, A5, wording** (tentative): D-a5-8: the cap bounds such payments at one moment, not over time. `spec/channel.md` 10.3c: `member_K` is checked by the member's signer; the penalty and claim script stays open. No rule changed.
- **2026-12-28, A5, fix round** (tentative; both reviews): the cap binds the member's signer alone and no refusal at it closes a channel; the numbers and last states of a channel outlive an unbind within one life of the signer; `member_K` derived; the penalty rate checked. Texts corrected: the size of MT-85's loss, an empty journal, 1.4 row 10, 1.5, D-a5-5, D-a5-7, D-a5-8. New D-a5-11 to D-a5-16. No new request, no new purpose.
- **2026-12-28, A5 built** (tentative): P-5 "As built", MT-85, D-a5-1 to D-a5-10; the field `paid` of 0x0609 and 0x060A. SP-14, the cap, the restart and the rollback are `test_signer_balance`; the kill at every action is `signer_balance_kill_host` and `signer_balance_kill_member`; the hacked program is HH-28 (`docs/design-2026-12/THREAT-MODEL-2.md` 5.2).
- **Changes after #309 (2026-12-18)**, merging main's solo tree (#309) and #295:
  - 5.10 step 4: the rebuild takes the tree form from the records (`SOLO-TREE.md` 2); a new proposal needs record 54 = 1 with records 52 and 56 absent from solo-6; the leaf-pair checks stay for saved factories (MT-78).
  - 5.11: SP-10b's record case, and C5's and C8's shape words, follow the solo tree.
  - 5.12 rewritten: the solo tree is every new design-2 factory; the leaf pair's rows are kept for saved factories, not removed; record 56 refused even all zeros (MT-79).
  - 11.1 and 11.2: both forms' rows are built.
  - D-signerspec-11 revisited: the shape is no longer an open owner question.
- **Draft 5, fix round 2 (2026-12-17)** after the re-checks of revsgna and revsgnb (both NACK):
  - **revsgnb R1-H1, D-revsgnb-4:** a burial proof alone no longer clears forwarding exposure; new **S1-16** (4-6 days) builds the host's penalties (0x0611) and the host-side receipt gate (P-4c), and only then does a forward clear without the page; SP-21's breach-after-clearing case, SP-25; 1.4 rows 12b and 12c.
  - **revsgna R1-M1, D-revsgna-3:** S1-11 (the page) is first in S1-B; S1-10's rest and S1-15 follow it (D-signerspec-24).
  - **revsgna R1-M1, revsgnb R1-M1:** D-signerspec-10's options state what each waits for (in builder-days after S1-A) and what stays open; SLICE-2-PLAN's pending item matches.
  - **revsgnb D-revsgnb-5:** A1b leaves S1-A; purpose 4 is refused by both signers until A1b (SP-10h); the B9-3 host proposal condition is put to the owner (D-signerspec-23). S1-A is six PRs, 35.5-49.5 days; S1 is 81-114.
  - **revsgna R1-L2:** the slice without A4 is withdrawn (D-signerspec-16).
  - **revsgna R1-L1:** the P-6 gate item names A5, and A5 binds across restarts only from A4.
  - **revsgna R1-L3:** row 10 holds within each life.
  - **revsgnb R1-L1:** row 13b: the host's account `1'` coins are locked, not lost, until S1-3.
  - **revsgnb R1-L2:** the pinned tower must be run independently of the host; the page says so.
  - New 1.5: for the owner, what a hacked wallet program can still do after each slice, alone and with the host.
  - Decisions D-signerspec-1, 8, 10, 12, 16 and 17 changed; D-signerspec-23 to 25 new.
- **Draft 5, fix round 1 (2026-12-17)** after revsgna (NACK) and revsgnb (NACK):
  - **revsgnb H1, unfunded factories:** forwarding exposure is only *ready to clear* after a fulfilment or the HTLC-success claim, and clears on the host person's page (P-8 kind 16); new S1-14 (burial proofs, 5-7 days) lets only proven factories back forwards or clear without the page; `fund_spend_back` after the host's partials needs the page and marks the scope unfunded (P-3); SP-21's unfunded-factory case, SP-12's spend-back case; mutants `sg-exposure-auto-clear`, `sg-forward-unproven-factory`, `sg-spend-back-after-partials`.
  - **revsgnb H2, the separated mode:** 3.4 rewritten: three OS users (`gazpacho-signer`, `gazpacho` for the program, the login user), `keys.gzk` in the signer service's folder, a root-owned `gazpacho-unlock`, an honest Linux/Windows/macOS cost table, MT-80 (Linux only); SP-23's new cases; S1-13 7-11 days. "Service mode" is renamed "separated mode" throughout.
  - **revsgnb H3, silence at a breach:** new P-4b and S1-15 (4-6 days): the signer builds and encrypts the state blob and will not advance a channel above `UNPROTECTED_MAX` without a pinned tower's `stored` receipt; requests 0x061A and 0x061B; SP-24; three mutants. Until S1-15, A5's cap bounds it.
  - **revsgnb M1:** 1.3 and 1.4 no longer count the unexpected-death warning or the notices as a defence in the child mode, and say a clean `lock` hides the attack and the page can be covered.
  - **revsgnb M2:** the invoice is entered on the signer's page; a sealed address book names payees (P-8, S1-11); SP-20's substituted-invoice case.
  - **revsgnb M3:** new piece A5 in S1-A: P-5, CH-14 and a sealed balance cap in the signer.
  - **revsgnb M4:** MT-77 is host-only, and the host's pins are under account `1'`.
  - **revsgnb M5:** the export carries the signer's channel heads (S1-11).
  - **revsgnb L1 to L3, revsgna L5:** the role and host key are the signer's (5.11, SP-10g); AUTO joins and the host's identity stated (1.3); the second signer from a copy stated.
  - **revsgna M1:** P-6 closes only when A3 and A4 have merged; MT-69 and MT-70's register rows and a new SLICE-2-PLAN balance-gate item say so.
  - **revsgna M2:** 1.1 compares Core Lightning's `hsmd`, VLS, LND's remote signer and Gazpacho in one table.
  - **revsgna M3, L2, L4:** A1 split into A1a and A1b, A3 into A3a and A3b; the sums add up piece by piece (S1-A 38.5-53.5; S1 77-108; 11.2), with `hold.c`'s saving shown.
  - **revsgna M4:** D-signerspec-10 is one neutral question to the owner, with its effect on step P-10; D-signerspec-5 now agrees (S1-14 in S1-B); a pending SLICE-2-PLAN item keeps the cap until the answer.
  - **revsgna L1:** the tip floor allows a 6-block reorg, refuses an implausible tip, and can be reset on the page.
  - **revsgna L3, L6:** A1a uses the existing `derive_lobby` and `derive_host`; the smaller slice without A4 is offered to the owner (D-signerspec-16).
  - **The owner's "why would we trust the host at all":** 1.4 ends with a plain table of every case where a hacked program and the host can still take a balance, how much, and which slice closes it.
  - Decisions D-signerspec-1, 3, 5, 8, 10, 12 and 13 changed; D-signerspec-15 to 22 new.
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
- **Draft 3 (2026-12-13), fix round 2** after round 2 of revsp1a and revsp1b (both NACK):
  - **Every passphrase entry goes to the signer** (revsp1a R2-H1; new 7.6, 5.10 P-8; D-s1design-27):
    - sign-in, fresh sign-in, storage's check, the words, passphrase change, start-as-restore, export and import are signer page flows (0x0909 to 0x0912);
    - every spend, host funding, hosted lobby and AT_JOIN ready needs a confirmation typed on the signer's page and bound to the body it will sign, or `GZ_SG_E_CONFIRM` (102);
    - `gate_open` needs that confirmation, so P-1a's AT_JOIN step rests on something the program cannot forge without the passphrase;
    - the `local-api.md` amendments are listed, for their own spec PR.
  - **A check for every round purpose** (revsp1a R2-H2; 5.10 P-1; D-s1design-31): P-1b runs C40 for the cooperative close with b from the signer's own channel state; P-1c specifies the purpose-5 check for 4a; every purpose without a check is refused. Tests SP-18, SP-19.
  - **Phishing and the verifiable channel** (the coordinator's R2-M1, revsp1b R2-M1):
    - 0, 1.2, 1.3 and 6.4 are narrowed: on a desktop, a live compromised program can phish the passphrase at the unlock, and the child-mode CLI cannot authenticate the signer;
    - the signer phrase on every page after the unlock (D-s1design-28);
    - the signer service for host servers (new 3.4, S1-13): its own OS user, with a socket path, user id and page port pinned at set-up, a CLI that checks `SO_PEERCRED`, and a top-level page at the pinned port; it also lifts the rollback limit there (D-s1design-29, D-s1design-7).
  - **The host's wallet** (revsp1a R2-M1): P-7, a host's outgoing HTLC forwards an incoming one or is confirmed; host funding is confirmed or within an allowance (P-3, P-8; D-s1design-18, D-s1design-32). Test SP-21.
  - **Export and import are page-driven,** with their content streamed (revsp1a R2-M2, revsp1b R2-M2; D-s1design-33). Test SP-22.
  - **Lows and nits:**
    - a restore starts only on the signer's page, and the unlock page shows a notice when `signer.gzs` is empty (revsp1a R2-L2, revsp1b R2-L1; D-s1design-34);
    - the lock is on a fixed `signer.lck` (revsp1a R2-L3);
    - fixed descriptors: `/dev/null` on 0-2, the listener at 9, the connection at 8 (revsp1b R2-L4);
    - backlog 4 and a 2 s first-byte limit, with the denial stated (revsp1a R2-L1, revsp1b R2-L5);
    - the token's life defined, and its place in the path recorded (revsp1a R2-L1, R2-L4; D-s1design-30);
    - an inline style hash in place of a stylesheet;
    - the tunnel cannot reach the unlock;
    - repeatable results keyed by channel, not handle (revsp1b R2-L2);
    - a sealed "partials complete" record for funding after a restart (revsp1b R2-L3);
    - S1-9 split around #243's TH-1 code (revsp1a R2-L5);
    - 0x0804 reserved for the tower identity, outside 5.9 (revsp1a R2-L6);
    - S1-2's dates corrected; the design-2 builder named.
  - **The estimate** is 58-81 days in fourteen pieces, with five PRs; one builder misses the checkpoint (section 11).
  - **5.9 (the tower message) is unchanged.**
- **Draft 4 (2026-12-13), fix round 3** after round 3 of revsp1a and revsp1b (both NACK):
  - **The host side of the cooperative close** (revsp1b R3-H1; 5.10 P-1b; D-s1design-31): the host's `round_open` for purpose 4 rebuilds the close, requires `close_host_script` to be the host receive script the signer allocates and pins per scope, each member's amount to be its balance from the host signer's own channel state, and the host's amount the rest after the fee. Every host destination in a creation or design-2 round is derived by the host signer, never named by terms (P-1a). Test SP-18b; mutants `sg-host-close-unchecked`, `sg-host-dest-from-terms`.
  - **The forward rule cannot be drained** (revsp1a R3-M2, revsp1b R3-M1; P-7; D-s1design-32): a pairing lives until the incoming HTLC settles; once the outgoing HTLC is fulfilled, the incoming one may leave only by fulfilment with that preimage; open exposure is bounded by a forwarding exposure limit set on the signer's page, and the residual is stated in 1.3. SP-21's drain and limit cases; mutants `sg-forward-release-early`, `sg-forward-exposure-skip`.
  - **The service's port has no window** (revsp1a R3-M1, revsp1b R3-M3; 3.4; D-s1design-29): `systemd` socket activation holds all four listeners across every restart and lock, the page port is below 1024 (the installer checks `ip_unprivileged_port_start`), and a service not handed its listeners refuses to start. SP-23's restart case.
  - **The signer phrase is withdrawn** (revsp1b R3-M2, revsp1a R3-L3; D-s1design-28): the program can fetch signer pages itself. 1.3 now states that the child mode is phishable at every passphrase entry. SP-17's raw-client case.
  - **Lows and nits:** the service's descriptor table, filter and page paths (revsp1a R3-L1, revsp1b R3-L1); wider-network forwards stated and in D-s1design-32's revisit (revsp1a R3-L2); "in flight or fulfilled" for a payment confirmation, with a retry case in SP-20 (revsp1b R3-L2); the run-together seccomp items; 1.2's forward sentence.
  - **The estimate** is 60-83 days (section 11).
  - **5.9 (the tower message) is unchanged.**
- **Draft 5 (2026-12-17): ready to build, creation checks first.** Draft 4 was ACKed by both reviews in round 4 (revsp1a, revsp1b).
  - **What stopped draft 4 from being accepted:**
    - no acceptance was recorded, and the header still read "not yet accepted";
    - eight Lows and a nit were open. Two of them would have misled a builder: 7.1 had the service bind its own port, which would have reopened R3-M3; and no request returned the host's pinned receive script, so an honest host would have failed P-1a;
    - the note was stale against `main`: B0-6, the tree hold (`signer/hold.c`), the idle lock and lobby keys had merged; MT-69 and MT-70 were missing; P-1a still pointed to "#243's builder";
    - its order would have built the creation checks in-process, before the seed left the program, which binds nothing against a hacked program (D-signerspec-1);
    - it had no check-by-check account of C1 to C11 and assumed one tree shape.
  - **The round 4 Lows, fixed:**
    - revsp1a R4-L1 and revsp1b R4-L2: `slot_add` allocates, pins and returns the scope's receive script, on the host and on a member (5.3, P-1a, P-1b, P-4, 7.5; D-signerspec-7);
    - revsp1a R4-L2: open exposure also clears on the signed HTLC-success claim (P-7);
    - revsp1a R4-L3: descriptors 0 to 2 may arrive open or closed, and get `/dev/null` either way (3.3);
    - revsp1b R4-L1: the service mode never binds (7.1);
    - revsp1b R4-L3: the exposure limit defaults to 0, with a new code `GZ_SG_E_LIMIT` (103) (5.1, P-7; D-signerspec-8);
    - revsp1b R4-L4: P-7's dependency on 0x0615 is stated and built in S1-10 (1.3, P-7);
    - revsp1b's nit: SP-21's drain case asserts the pending incoming HTLC.
  - **New:**
    - 1.4, the attack by a fully compromised program with the signer alive;
    - 5.11, C1 to C11 one by one, with `funding_tx`, `tip` and `cond` added to `round_open`, the tip floor, records never released, the ack after the final signatures, and tests SP-10b to SP-10f;
    - 5.12, the leaf pair and the solo leaf;
    - 7.7, crash, restart, upgrade (`fexecve`, the build id in `hello`), the locked wallet, Windows and macOS;
    - 11.1, slice S1-A (A1 to A4) before any signet balance, with MT-76 and MT-77; and S1-B;
    - decisions D-signerspec-1 to 14.
  - **Updated:** section 2's inventory (the tower, the hold, the host's proposal); P-1a's builder is `signer/hold.c`'s rebuild, widened with the rule-1 and design-2 checks it lacks; the estimate is 65-89 days (11.2).
  - **5.9 (the tower message) is unchanged**, and built (#267).
