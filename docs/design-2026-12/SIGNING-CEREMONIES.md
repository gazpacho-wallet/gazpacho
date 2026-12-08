# Signing ceremonies

**Proposed, for review. Nothing here is built yet.** Extends [`spec/signing-round.md`](../../spec/signing-round.md) sections 8 and 11 with proposals only. The current rules S1, S2, "memory only" and "no recreation" stand unchanged. Marks: [V] verified, [U] unverified, [I] inference, [P] proposed (see `README.md`).

## 1. Terms

- **MuSig2** (BIP 327): a way for many keys to make one joint Schnorr signature. Every SuperScalar tree transaction is signed this way by the host and the members under it.
- **Nonce**: a one-time random value each signer picks for one signature. It has a **secret** half, kept by the signer, and a **public** half, sent to the others. If a signer ever uses the same secret nonce for two different messages, its private key can be computed from the two signatures.
- **Partial signature**: each signer's share. Once all shares are in, anyone can combine them.
- **Ceremony**: one sitting in which a group signs something, such as forming a factory or moving into the next one. Today a ceremony is one **signing round** of `spec/signing-round.md`.

## 2. Our current rules

From `spec/signing-round.md` [V, at commit `2a46ec7`]:

- **S1.** "Before a party sends its nonces for a tier, it saves durably: the round identifier, the proposal's bytes, and the tier and item indices it is about to send nonces for" (section 3).
- **S2.** "One nonce and one partial signature per (round, item), ever." "After a restart, an item whose nonce was sent before the restart can never be signed, because its secret nonce is gone. For such an item the party answers only `round_abort`. It never generates a new nonce for it" (section 3).
- **Memory only.** "A secret nonce lives in memory only, and is erased as soon as it has signed or the round ends for any reason" (section 8).
- **No recreation** (line 273). "Rebuilding a node from its journal never recreates a secret nonce. Any item found with a nonce sent and no partial signature can never be signed" (section 8).
- **Bound to the message.** Each nonce is made with the item's signature digest as `msg32` and the round identifier and item as `extra_input32` (section 8, nonce table).
- **No nonces before the proposal.** Sending nonces at the ready check "is **incompatible with this specification**": there is no round identifier yet, so S1 has nothing to save and the binding inputs are missing (section 11, "Nonces at the ready check").

The designer gives a reason to keep these rules. Clients that retain nonce secrets risk that "client bugs or attempts to recover from old backups (e.g. automated cloud backups of mobile phone data) may cause the client to reuse `R`, which can leak a private key" [V: Delving topic 1242 post 1, 2024-11-04]. Since our secret nonces never leave memory, no backup can bring one back.

## 3. What BIP 327 says

Quotes from BIP 327 [V: `bip-0327.mediawiki`, read 2026-12-07; last changed in the BIPs repository 2026-12-04]:

- **Early nonces are allowed.** "In some applications, it is beneficial to generate and send a *pubnonce* before the other signers, their individual public keys, or the message to sign is known." This is "preprocessing".
- **With more care.** "However, applications that use this method presumably store the nonces for a longer time and must therefore be even more careful not to reuse them."
- **And without the defence in depth.** "Moreover, this method is not compatible with the defense-in-depth mechanism described in the previous paragraph." That mechanism is passing the message and keys into nonce generation, which "may prevent secret key exposure if *rand'* is accidentally not drawn uniformly at random", and "should only be viewed as a last resort".
- **One signer may hold no nonce state.** "it is possible for one of the signers to be stateless. This signer waits until it receives the *pubnonce* of all the other signers and until session parameters such as a message to sign, individual public keys, and tweaks are determined. Then, the signer can run *NonceGen*, *NonceAgg* and *Sign* in sequence and send out its *pubnonce* along with its partial signature."
- **Deterministic signing is for that last signer only.** *DeterministicSign* "is only possible for the last signer to generate a nonce and makes the signer stateless".
- **Otherwise nonces are random.** The values "**must not be derived deterministically** from the session parameters because otherwise active adversaries can trick the victim into reusing a nonce".

## 4. Proposals [P]

### 4.1 Pre-shared next-round nonces, in memory only, for repeated ceremonies

**What.** When the same group signs again soon (the next tier of one round, or a rotation step minutes later), each signer may send the public nonces for the next round at the end of the current one. The secret halves stay in memory only.

**Rules it must keep.**
- An S1-style record is saved first: "nonces pre-shared for pre-round identifier X, items 0 to n". The pre-round identifier is fixed by the current round, which is what section 11 says early nonces would need.
- After a restart the secret halves are gone, and every pre-shared item is answered only with `round_abort` (S2 unchanged).
- A pre-shared nonce signs only a message whose round binds that pre-round identifier. It is erased when the next round ends, or after a short time limit, whichever comes first.

**Cost.** BIP 327's defence in depth is lost for those items, since the message is not known when the nonce is made. The protection stays the fresh random `session_id32`, as today.

**Where it helps.** Only where the app stays running between the two rounds. A phone that sleeps between monthly migrations gains nothing, since its nonces would be gone [I]. So this is for multi-tier rounds and back-to-back ceremonies, not for the monthly move.

### 4.2 The host as BIP 327's stateless last signer

**What.** The members send their public nonces first, as today. The host waits until it has every member's nonce and the full message. It then makes its own nonce, aggregates, signs and sends its public nonce together with its partial signature, in one message. The members then sign.

**Why.**
- The host keeps no secret nonce between messages, so a host restart never aborts a round on the host's side.
- The host may use BIP 327's *DeterministicSign*, which removes its reliance on the random number generator (§3).
- The members' rules do not change: they still hold their secret nonces in memory until the host's nonce arrives, and still sign only after "the complete nonce set" (section 8).

**Cost.** The host's partial signature goes out before the members' ones. That reveals nothing new: a partial signature is useless without the others [I]. It needs a message-order change in `spec/messages.md` and a review of section 9 ("Who broke the round") for the new order.

### 4.3 Migration as a window, not a meeting

**What.** Moving into the next factory should not need every member online at one moment. The designer splits monthly maintenance in two [V: topic 1242 post 2]:
- a **common phase**, where "For several seconds or minutes, up to an hour or two, the LSP repeatedly attempts to create a set of online clients";
- a **per-client phase**, where each client completes its own move "while still able to send and receive funds normally".

A client who misses the common phase is invited "on the succeeding day(s)" [V: same].

**For Gazpacho.** Only forming the new factory is a meeting. It is an ordinary lobby that fills over a window and signs when its start rule fires (`docs/LOBBY.md`). Each member's move is then a payment across, done whenever that member is online within the window (`docs/MULTI-FACTORY.md` 4.2) [V]. The successor lobby should open well before the old factory's move window (`MULTI-FACTORY.md` 6.1 proposes "at least a week") [V].

### 4.4 Keep message-bound nonces at formation

Formation signs many items once, often with people who have never signed together. Keep today's rules there: nonces made only after the proposal, bound to the item's digest and the round identifier, never pre-shared [P]. Section 11's refusal of nonces at the ready check stands.

## 5. Simple taproot channels (bolts #995)

Lightning's taproot channel format arrived as pull request 995, "extension-bolt: simple taproot channels (feature 80/81)", merged on 2026-05-04 [V: GitHub lightning/bolts#995]. Its author's description says: "This document takes a very conservative stance, and simply proposes that all nonces be 100% ephemeral, and forgotten, even after a connection has been dropped" [V: the pull request's description].

**The merged text says something narrower.** The job brief for this document expected the spec text to be unverified. It was read first-hand on 2026-12-07 (`bolt-simple-taproot.md` on master at `1914628`), and it differs from that description:

- Nonces sent with a signature "can be generated Just-In-Time (JIT), thus requiring no additional state" [V].
- **Verification nonces**, the ones a party later needs to sign its own commitment when it force-closes, are recommended to be derived from a counter, from a second shachain: "With this scheme, signing can remain stateless, as given the commitment height/number of the state to sign, and the original shachain root, the verification nonce sent by that state can be deterministically reproduced" [V].
- "if nonces for commitment updates are not generated using the counter based scheme described above, then the nonces MUST be persisted to disk" [V].

So the merged format is not "100% ephemeral": its verification nonces are either re-derivable or saved. Our own reading of the format agrees (`docs/research/channel-groundwork.md` 1.1) [V]. Channel commitments are therefore signed under the channel format's own nonce rules, outside the round rules of this document (`spec/signing-round.md` 14.2) [V]. A restored wallet that could re-derive a verification nonce must still never sign its own commitment, since the restored copy may hold a revoked state (`docs/research/channel-groundwork.md` 2.7, "Nonces"; `spec/exit.md` 6.7) [V].

## 6. Design decisions raised here

- `[OPTIONS] Pre-shared next-round nonces — BIP 327: allowed, "even more careful", no defence in depth; signing-round.md 11: off as written — options: (a) keep off, (b) allow in memory only for back-to-back rounds with a pre-round identifier — choice: (b) proposed, only for multi-tier and back-to-back rounds, never for formation — revisit if a nonce-reuse bug or a restart race is found in tests.`
- `[OPTIONS] Host as stateless last signer — BIP 327 allows one stateless signer; today the host is stateful — options: (a) keep, (b) host last with DeterministicSign — choice: (b) proposed; it removes host-side nonce state — revisit if the changed message order complicates blame (section 9).`
- `[UNCLEAR] "100% ephemeral" versus the merged taproot channel text — PR #995's description: all nonces ephemeral; merged text: verification nonces counter-derived or persisted — choice: follow the merged text, as channel-groundwork.md already does; the PR description is history — revisit only if the format changes again.`
- `[OPTIONS] Migration window length — designer: common phase up to "an hour or two", retries on following days — options: one fixed daily slot, a multi-day window — choice: a multi-day window with daily retries, the successor lobby open a week ahead — revisit after signet runs with real phones.`
