# The channel inside the leaf

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Specification draft 1.2, 2026-12-07.** Draft 1 was reviewed once (reviews rev152a and rev152b of pull request #152, both NACK); draft 1.1 answered every High and Medium finding and the Lows; draft 1.2 answers round 2 (rev152b R2-M1: BOLT 2's send order restored and the irrevocably-committed rule made explicit; R2-L1, R2-L2, R2-N1). Each change names its finding. It is not itself reviewed. It is the first piece of Slice 2 ("a payment", `docs/SLICES.md`) and it drives the money rules, so it is SAFE-lane work. Nothing should be built from it before a further review round. It builds on the watchtower specification (pull request #145, merged) and the exit-fees note (pull request #150, merged).

This document specifies the Lightning channel between the host and the one member of a 1.0.0 leaf (pseudo-Spilman in name only: one member, no shared stock, no chaining, D22): its funding output, its commitment and HTLC transactions and their keys, revocation and the penalty record, fees, the in-flight limits, the update protocol, reconnection and restore, what the watchtower receives at each update, and the zero-balance gate. It records every departure from BOLT 2, 3 and 5, from the simple taproot channels extension, from upstream SuperScalar and from the designer.

It rests on these decisions, all tentative as of 2026-12-07 unless marked otherwise:

- **Option C of the chain re-check** (`exit.md` 10.1.2): two-stage payment outputs, **fixed second-stage txids** (HTLC transactions signed by both sides over the whole transaction, one per payment output per commitment number, `exit.md` CH-24), one penalty per output, no anchor on penalties (CH-17), and an anchor on the HTLC transactions (CH-25: 330 sat, keyed to the broadcaster, funded by the host).
- **CH-20 option C**, with a tower as the default independent copy of the penalty data (`watchtower.md`).
- **The host pays every fee and every anchor** of the channel's pre-signed transactions (the owner's fee position, `exit.md` 5.1 and 5.9; tentative owner decision 2026-12-07 for the HTLC transactions).
- **Owner decision 1 (2026-12-03): design 2 before any member holds a balance**, which is the zero-balance gate of `safety-rule.md` 12 (section 14 here).
- **Owner decision 9 (2026-11-12): advanceless trees** and one member per leaf (K = 1), so in 1.0.0 the channel's funding output never moves (`exit.md` CH-22).

Companion documents: `exit.md` (sections 3 to 7 and 10.1: CH-1 to CH-25, CH-OP-1 to CH-OP-5, O-1, H14, H19), `watchtower.md`, `safety-rule.md` (C3, C6, C8, C9, C12, C13, R6, R8, 4.1, 4.3, 12), `signing-round.md` (section 6 step 6, section 8), `messages.md`, `journal.md`, `storage-encryption.md` (8.7), `transport.md`, `terms.md`, `PROTOCOL.md`. The groundwork note `docs/research/channel-groundwork.md` (2026-11-11) holds the verified facts this draft builds on; its Part 3 outline is followed where the decisions above allow.

**Sources.** The designer's posts on Delving Bitcoin are the authority on the design: topic 1143 posts 1, 16 and 26, and topic 1242 posts 1 and 2, read first-hand on 2026-12-07 [S]. Draft 1 missed 1242/1's sentence on 0-fee commitments; both reviews quote it, and 6.2 and CN-D5 now do (rev152a M4, rev152b M1). The Lightning specification: BOLT 2, 3 and 5, and the extension document `bolt-simple-taproot.md` ("Extension BOLT XX: Simple Taproot Channels"), which arrived through `lightning/bolts` pull request 995, merged 2026-05-04 [S, read 2026-12-07], and was corrected by pull request 1352 on 2026-10-19 (groundwork 1.1 [S]). Upstream SuperScalar (`src/channel.c`, `src/tapscript.c` at the pinned `50f7fa13`, not imported) is evidence only, as are LND and Eclair.

**Marks.** As `exit.md`: **[S]** checked in a primary source; **[C]** read in code; **[R]** reasoning, not checked by a source or a test; **[U]** taken from a source but not re-verified against its final text or test vectors (each listed in 17).

**Requirement words.** MUST, MUST NOT, SHOULD, SHOULD NOT and MAY as in BOLT 0 (RFC 2119). "The member" is the member's wallet; "the host" is the host's program. Where a rule binds only one side it says "the member (reader)" or "the host (writer)" as `exit.md` does. Every section ends with its **rationale**.

## Changes, 2026-12-08: one key on two outputs, and the host reserve (DESIGN-2-BUILD S4)

**A marked, dated exception to the frozen proto specs (2026-12-08):** the owner keeps `spec/` as the proto specs while a new set is written; whether design 2's edits go here or only into the new set is open (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19), and this pass follows the note's recommendation to edit `spec/` and carry each edit into the new set. Built on tentative owner decisions (2026-12-07). Not itself reviewed.

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| CN-3a: under design 2 the channel output and the leaf kickoff's output into the leaf transaction share one key; the channel engine takes the outpoint only from the held tree and signs no other spend under that key (D2B-18) | 2 | CH-1 |
| The member-imposed host reserve: balance + pending incoming ≤ `channel_sat` − `host_reserve`, `host_reserve` ≥ C_E; proposed (D2B-21, owner question 6) | 7.2, 7.3 L2a | CH-2 |
| Fix round 1 (revd2sa L2, revd2sb L7): `host_reserve` is a channel term, fixed at open and sent to the host, never changed for the channel | 7.2 | CH-2 |

## Contents

0. The design in brief
1. Scope and terms
2. The funding output
3. Keys, per-commitment secrets and nonces
4. The commitment transactions
5. The HTLC transactions (second stage)
6. Fees: who pays what
7. Limits: reserve, the in-flight cap and the number of payments
8. Opening, inside the creation round
9. The update protocol
10. Revocation, the penalty record and penalties
11. What the watchtower gets at each update
12. Reconnection and restore
13. Ending
14. The zero-balance gate
15. Departures, recorded
16. Design decisions
17. Open points
18. Test vectors to produce
19. Simulator tests
20. Review checklist

## 0. The design in brief

- **One channel per leaf**, between the host and the leaf's one member, funded by the leaf transaction's output 0 (`exit.md` CH-3). The funding output is the 2-of-2 MuSig2 key of the host's and the member's factory keys, key path only under design 2. It never moves in 1.0.0.
- **A Lightning channel in Lightning's message flow** (BOLT 2: `update_add_htlc`, `commitment_signed`, `revoke_and_ack`, `update_fulfill_htlc`, `update_fail_htlc`, `update_fee`, `channel_reestablish`) with the nonce fields of simple taproot channels, carried inside Gazpacho's custom message type.
- **Taproot outputs as in simple taproot channels** for `to_local`, the payment (HTLC) outputs and the second-stage outputs; departures where the factory or the safety rules need them (15): version 3 (TRUC) on every channel transaction, no obscured commitment number, the member's output on the host's commitment fixed to its receive-chain script (CH-16), a member-keyed anchor on the member's commitment (CH-2), a keyless P2A on the host's commitment, and the input nSequence 1 on the host's commitment (`safety-rule.md` C8).
- **Option C's HTLC transactions:** both sides sign each HTLC transaction over all of it (`SIGHASH_ALL`, as `exit.md` CH-24), exactly one per payment output per commitment number, at zero fee, with a 330-sat anchor keyed to the one who broadcasts it. Their txids are fixed when the state is signed, so every penalty of a revoked host state, second stages included, is pre-signed at revocation and can sit with a key-less tower.
- **The host pays:** the commitment fee at the agreed rate, every anchor, and the HTLC transactions' anchors all come out of the host's side. Nothing pre-signed takes a fee from the member's balance. A penalty takes its fee from what it sweeps.
- **The member holds no reserve** and its balance never exceeds its capacity (CH-14). Before a host-independent copy of its penalty data has acknowledged, it holds at most `UNPROTECTED_MAX` (CH-20).
- **Revocation:** the member's own per-commitment secrets come from BOLT 3's shachain; the host's are random, as upstream, and the member stores each one (CH-OP-3). At every host revocation the member builds the penalty ladders, writes the penalty record, and sends a state blob and a backup blob to its towers; above `UNPROTECTED_MAX` it releases no payment secret until a copy has acknowledged (CH-12, CH-19, CH-20).
- **No balance before design 2.** A channel in a factory that fails the design-2 checks holds no balance, whatever the slice (14). Slice 2 therefore needs the design-2 tree and payouts (upstream #508) imported first.

## 1. Scope and terms

### 1.1 Scope

In: the 1.0.0 channel (one member per leaf, advanceless tree, no liquidity sales), from the first commitment inside the creation round to the spend of its funding output. Both sides' rules, because both sides are Gazpacho programs (everyone can host and join, `docs/SLICES.md` Slice 1).

Out, and where it lives:
- the payment engine (invoices, the onion, the host's link to its Lightning node, BOLT 4 final-hop checks): the payment specification, not written (open point CN-OP-10);
- the tree, the payouts and the exit paths: `exit.md`;
- message numbers and TLV encodings: `messages.md` (open point CN-OP-1);
- moving the funding output (1.1.0 sales, timed layers): groundwork 2.3; `safety-rule.md` 4.1 and 4.2;
- PTLCs, splicing, gossip, announced channels, dual funding: not used.

### 1.2 Terms

| Term | Meaning |
|---|---|
| Channel output, funding output | The leaf transaction's output 0, which the channel's commitments spend (`exit.md` CH-3) |
| Capacity, `channel_sat` | The member's capacity: the channel output less the payout reserve P(r) (`exit.md` 5.9, CH-14) |
| Host's commitment, member's commitment | The commitment the host or the member can broadcast. Each side holds the other's partial signature on its own commitment and completes it itself (3.4) |
| Number n | The commitment number. Each side's commitments are numbered from 0, separately, as BOLT 2 |
| Payment output | An HTLC output of a commitment. "Payment" is the project's word; the BOLTs say HTLC |
| HTLC transaction | The second-stage transaction spending a payment output on its broadcaster's own commitment: HTLC-success or HTLC-timeout (5) |
| Payment secret | The preimage of a payment hash. Lightning's `payment_secret` invoice field is a different thing and is the payment specification's |
| W | The member's `to_self_delay` on the host's commitments: the member's revocation window (`exit.md` CH-4, CH-15) |
| `W_host` | The host's `to_self_delay` on the member's commitments (`exit.md` H14, open point 37) |
| `commit_feerate` | The rate, in sat/kvB, at which each commitment pays its own fee (6.2) |
| `UNPROTECTED_MAX` | 1% of the channel, at most 10,000 sat (`exit.md` 5.8, 7.6, CH-20) |
| `htlc_min` | The smallest amount for which a payment output is built (`exit.md` CH-25 (i); 4.6) |
| `htlc_safe` | The smallest amount whose payment output is protected: both its ladders keep a rung at `htlc_protect_rate` (CH-25 (iii); 4.6) |
| Counting copy | A host-independent copy of the penalty data that counts for CH-20: a tower that acknowledged, or a folder the person chose (`watchtower.md` 7.2) |
| Design-2 factory | A factory whose held tree and payouts pass every design-2 check of `exit.md` 3.3 (`safety-rule.md` 12) |

**Rationale.** Both sides are Gazpacho, so this document can fix both sides' rules; the payment engine and the exit engine have their own documents, and the boundary is drawn where the channel's own transactions end.

## 2. The funding output

**CN-1. Which output.** The channel's funding outpoint is `(leaf transaction txid, 0)`, and its amount is the leaf transaction's output 0, which is `channel_sat + P(r)` (`exit.md` 5.9, `safety-rule.md` C8 channel row). Both sides compute it from the tree they hold; neither sends it.

**CN-2. The script under design 2.** `OP_1 <Q>`, where `P = KeyAgg(host factory key, member factory key)` in the tree's signer order (MuSig2, BIP 327 v1.0.0) and `Q = P + TapTweak(x(P))·G` (BIP 86 form: the key commits to no script). There is no script path: the INTERIM host timeout leaf is gone under design 2 (`exit.md` 3.1, CH-3). The member (reader) MUST rebuild the script from the two keys and MUST refuse a tree whose channel output differs from it (`safety-rule.md` C8).

**CN-3. INTERIM.** Under the current import the channel output also commits to the host-alone timeout leaf [C: upstream `src/factory.c` `add_node`; groundwork 1.10], so a commitment must sign under that tweak. That factory never passes the zero-balance gate (14), so its channel is opened at zero balance and never updated except by `update_fee`, which moves only the host's side (8.4, CN-17; rev152a L-3).

**CN-3a. One key on two outputs (design 2)** (S4, 2026-12-08; `docs/design-2026-12/DESIGN-2-BUILD.md` CH-1, D2B-18). Under design 2 the channel output is CN-2's BIP 86 key with no tweak (the pin built with end height 0 gives exactly that, DESIGN-2-BUILD 2.3), and the leaf kickoff's output into the leaf transaction carries **the same key** (`exit.md` 3.1). The commitments sign under that key. The member's channel engine (reader) MUST take the channel outpoint only from CN-1, from its held tree, and MUST NOT sign any spend of any other outpoint under that key; the signing round signs the leaf transaction and the channel's payout under it (CN-4), and nothing else does. A signature commits to its outpoint (BIP 341), so the only risk is a member signing what it did not build, which `safety-rule.md` C1 forbids.

**CN-4. Signing with it.** Every commitment spends the funding output on its key path, with a MuSig2 signature of both sides (3.4). The same key also signs the leaf's payout at E (`exit.md` 3.3) through the signing round, which keeps its own nonces (`signing-round.md` 8); the channel engine never shares a nonce with the round, and the round never signs a commitment (`safety-rule.md` 4.3).

**CN-5. Never on chain by the channel engine.** The channel engine never broadcasts the leaf transaction or any tree transaction; the exit engine does (`exit.md` 6). A commitment is broadcast only after the leaf transaction that creates its funding output has confirmed (TRUC needs it in any case: 4.2).

**CN-6. No real short channel id.** The channel is never announced; peers name it by `channel_id` (BOLT 2: the funding txid XOR the output index, here 0) and an alias if the payment engine needs one.

**Rationale.** Simple taproot channels sort the two keys (`KeySort`) and use a separate `funding_pubkey` [S: `bolt-simple-taproot.md`, "Funding Transactions"]. In 1.0.0 the funding output is built by the imported tree from each party's one factory key in signer order [C: upstream `channel_init` tries both orders to match it]. With one member per leaf it is still a two-party MuSig2 key, so the channel fits; separate funding keys would need a tree change for no gain while the output never moves (CH-22). This is departure D1 (15). The groundwork's recommendation of a standard funding output (groundwork 2.2, decision 1) is kept as the 1.1.0 direction, when outputs move (CN-OP-4).

## 3. Keys, per-commitment secrets and nonces

### 3.1 Basepoints

Each side has the BOLT 3 basepoints: `revocation_basepoint`, `payment_basepoint`, `delayed_payment_basepoint`, `htlc_basepoint`, plus an anchor key (3.2). The per-commitment keys are derived as BOLT 3 "Key Derivation" [S]:

```
pubkey            = basepoint + SHA256(per_commitment_point || basepoint)·G
revocation_pubkey = revocation_basepoint · SHA256(revocation_basepoint || per_commitment_point)
                  + per_commitment_point · SHA256(per_commitment_point || revocation_basepoint)
```

`local_delayedpubkey`, `local_htlcpubkey` and `remote_htlcpubkey` are derived with the broadcaster's per-commitment point; the revocation key combines the *other* side's revocation basepoint with the broadcaster's per-commitment point. Keys in scripts are x-only (BIP 340).

**The member's keys** are derived from its seed, never drawn at random:
- `revocation_basepoint`: CH-18's own hardened family, under (restore epoch, channel index), journaled; C12's one exception applies to it alone;
- `delayed_payment_basepoint`, `htlc_basepoint`, the anchor key and the per-commitment seed (3.3): a channel family under the same (restore epoch, channel index), apart from every factory, contribution and CH-18 key;
- its output on the host's commitment is not a basepoint: it is the `to_remote` key of CH-16, a BIP 86 receive-chain key (4.3).

The branches are fixed in `docs/notes/keys.md` before any code (CN-OP-2). **The host's** basepoints are the host's business; it sends them at opening (8.2) and MUST NOT change them.

### 3.2 Anchor keys

The member's commitment anchor (4.4) and the member's HTLC-transaction anchors (5.3) pay to a key-path-only P2TR of the member's anchor key `A_m` (BIP 86 form, one key per channel). The host's HTLC-transaction anchors pay to its own anchor key `A_h`, sent at opening.

### 3.3 Per-commitment secrets

- **The member's own** per-commitment secrets are generated by BOLT 3's algorithm ("Per-commitment Secret Requirements"), from a 32-byte per-commitment seed derived as 3.1 says, starting at index 2^48 − 1 and counting down [S: BOLT 3]. So the host can store them compactly and check each against the earlier ones.
- **The host's** per-commitment secrets are random, as upstream [C: upstream `channel_generate_local_pcs`], under CH-OP-3 (decided 2026-12-03). The member (reader) MUST check every secret it receives against the per-commitment point the host committed to (CH-23), and stores each, one 40-byte `(commitment number, secret)` entry per revocation, in the penalty record (CH-19). There is no cap on the number of updates.
- **The host's per-commitment points** reach the member as in BOLT 2: the first two at opening, then one in each `revoke_and_ack` (`next_per_commitment_point`).

### 3.4 MuSig2 nonces for the commitments

Only the commitment's signature on the funding input is MuSig2. Every other channel signature (HTLC transactions, anchors' children, penalties, sweeps) is an ordinary BIP 340 signature by one key. Cooperative closes are factory operations in 1.0.0 (13).

Each commitment needs two nonces per side, as simple taproot channels [S: "Nonce Terminology"]:
- the holder's **verification nonce**, which it will use to complete its own commitment, sent in advance (in `revoke_and_ack`, `channel_reestablish`, or at opening);
- the signer's **signing nonce**, drawn fresh when it signs the other side's commitment and sent with the partial signature (`partial_signature_with_nonce`).

**CN-7. Verification nonces are random and live in memory only** (review rev152a H1, rev152b L3). Each side draws the secret nonce behind every verification nonce it sends as `signing-round.md` 8 forms every secret nonce (rev152b R2-L1): `session_id32 = TH("gazpacho/session-id", s ‖ incarnation ‖ counter)`, with `s` from a **secret**-tagged request to the randomness port, and, for the channel engine, `extra_input32 = TH("gazpacho/chan-nonce", funding_txid ‖ u64(n) ‖ side)` (`side` one byte: 0 the host's commitment, 1 the member's); it keeps the secret nonce in memory only, and never derives, stores, journals or recreates it (`signing-round.md` 8: "must not be derived deterministically", "No recreation"; `safety-rule.md` C12). Simple taproot channels' counter scheme (a verification nonce derived from the shachain) is **not** used: it would make the secret nonce for (O, n) reproducible from the seed, on the member's **factory key** (CN-2), so a journal rolled back without a restore (a copied data directory, an app-data backup put back) could complete commitment n a second time under a different aggregate nonce and reveal that key. The designer warns of exactly this: "client bugs or attempts to recover from old backups (e.g. automated cloud backups of mobile phone data) may cause the client to reuse `R`, which can leak a private key" (topic 1242 post 1 [S]). This is departure D19 (15), decision CN-D13. A snapshot of a running machine, which restores process memory, is outside what random nonces defend (`signing-round.md` 8 lists it among its limits); the defence there is CN-9's fresh nonce at every `channel_reestablish` (rev152b R2-L2).

**CN-8. Complete at once, once, then erase** (H1, rev152a M2). When a `commitment_signed` for its commitment n arrives and passes every check (its partial signature verifies against the commitment the receiver built itself, and 7.3's checks pass), the receiver at once produces its own partial signature with the secret nonce of the verification nonce that the sender used, combines the two, erases the secret nonce, and journals the **fully signed** commitment n (S2, 9.4) before it revokes n − 1. Each secret nonce therefore signs exactly one message, once, and is gone before any reply is sent. Then:
- a later `commitment_signed` for an n already completed is a resend: if it carries the same commitment and HTLC transactions it is ignored (the member keeps the commitment it completed); otherwise it is refused and the channel fails (13.3);
- a `commitment_signed` that fails a check, or that contains an update the member refuses (7.4), is never completed, uses up no secret nonce, and leaves n uncompleted; the host's next `commitment_signed` for the same n, without the refused update and with a new signing nonce, is completed as above. CN-8's "once" is per completed commitment, and a refused one is never completed;
- the member never produces a partial signature for any commitment it has not just verified, and never for a number at or below one it has completed.

**CN-9. At every reconnection, fresh nonces; after a restore, no old commitment.** Every `channel_reestablish`, after a restart or not, carries a freshly drawn verification nonce, and before sending it the sender erases every secret nonce it held for that channel (rev152b R2-L2). A restart (or a lock, which wipes keys and nonces from memory) loses every secret nonce held for the next commitment. The member then sends fresh verification nonces in `channel_reestablish` (12.1), as the extension requires ("fresh, unique"), and the host re-signs under them; any half-received update is retransmitted under BOLT 2's rules. Nothing is lost: the latest completed commitment is already in the journal, fully signed. A **restored** wallet never broadcasts or completes a commitment of a pre-restore channel (`exit.md` 6.7, S20). A wallet that detects a rollback of its journal by the means of `journal.md` and `storage-encryption.md` (the sync mark and the counters in the OS key store; the device guard's `revoked_high`, `safety-rule.md` R6) treats every channel as restored. A rollback it does not detect cannot leak a key, since no nonce is ever recreated; it can at worst make the member broadcast a revoked commitment, the ordinary Lightning risk of an old backup, which the member never does unasked (`exit.md` 6.3: leaving alone is the person's choice or the exit engine's, never automatic on a restart).

**CN-10. Signing nonces** are drawn the same way (the same `session_id32` and `extra_input32`), held in memory only, used for one partial signature on the other side's commitment, and erased (`signing-round.md` 8, applied here by the channel engine). A crash loses them; the next `commitment_signed` uses new ones.

**CN-11. The completed own commitment** (both partial signatures combined) is written only to the encrypted journal, never to a file a watcher or a copy can read (CH-1). The host keeps the same rules for its own commitments.

**Rationale.** MuSig2 leaks the key if one secret nonce signs under two aggregate nonces. Simple taproot channels avoid storing secret nonces by deriving them, and complete the commitment only at broadcast; that needs a nonce reproducible weeks later. Gazpacho instead completes each commitment the moment it arrives and keeps the finished signature, which is not secret beyond what the commitment already is (an own commitment that only its holder broadcasts). So no secret nonce outlives one signature, a rolled-back journal can never bring one back, and `signing-round.md` 8 holds without an exception. The cost: a fully signed commitment for every number sits in the journal (CH-1 already allows that), and after a restart the member needs the host to re-sign the next update under fresh nonces, which BOLT 2's reestablish already does. CH-1's "complete its own commitment at any later time" is met by the completed commitment in the journal. The member's secrets follow BOLT 3 because they cost nothing and give the host a compact store; the host's follow CH-OP-3 (16, decision CN-D3).

## 4. The commitment transactions

### 4.1 Shape

| Field | Host's commitment | Member's commitment |
|---|---|---|
| version | 3 (TRUC) | 3 (TRUC) |
| input | the funding outpoint (CN-1), empty scriptSig | the same |
| input nSequence | **0x00000001** (`safety-rule.md` C8, owner decision 3) | 0xFFFFFFFE |
| lock time | 0 | 0 |
| witness | one 64-byte MuSig2 signature, `SIGHASH_DEFAULT` | the same |
| outputs | 4.2 | 4.2 |

No commitment number is obscured in the lock time or nSequence (CH-23; `safety-rule.md` 4.3). A commitment is identified by its txid, and after a restore by its `to_local` output (CH-23). Without an obscured number, two commitments can be byte-identical: at a zero member balance with no payments, the member's commitments of different numbers have the same outputs and fee, so a current one can share its txid with a revoked one. That is harmless, since such a state has no output of the member's to penalise; the host's watcher MUST NOT treat a commitment whose txid equals that of the current one as a breach (rev152b N4).

### 4.2 Outputs and their order

On the commitment broadcast by X ("local") toward the other side Y ("remote"), in this order:

1. `to_local`: X's main output (4.5). The host's is never omitted: its floor keeps it at 330 sat or more (7.1; CH-23 relies on it after a restore). The member's is omitted only at a zero balance;
2. `to_remote`: Y's main output, by the same rule;
3. the payment outputs, sorted as BOLT 3 sorts outputs (amount, then scriptPubKey, then `cltv_expiry`), each untrimmed payment carrying its amount plus 330 sat (5.3);
4. the anchor (4.4): on the member's commitment the member-keyed anchor; on the host's commitment the P2A.

Both sides build the same bytes from their own state and check the other's signature against them; no output value or position is a party's choice.

### 4.3 Scripts

`NUMS` is simple taproot channels' `simple_taproot_nums` point, x-only `dca094751109d0bd055d03565874e8276dd53e926b44e3bd1bb6bf4bc130a279` [S]. Leaf version 0xc0. For two leaves the tree is the BIP 341 two-leaf tree.

| Output | Internal key | Leaves |
|---|---|---|
| `to_local` (both commitments) | `NUMS` | delay: `<local_delayedpubkey> OP_CHECKSIGVERIFY <to_self_delay> OP_CHECKSEQUENCEVERIFY`, with `to_self_delay` = W on the host's commitment and `W_host` on the member's (rev152a N-3); revoke: `<local_delayedpubkey> OP_DROP <revocation_pubkey> OP_CHECKSIG` [S] |
| `to_remote` on the member's commitment (the host's output) | `NUMS` | `<host payment_basepoint> OP_CHECKSIGVERIFY 1 OP_CHECKSEQUENCEVERIFY` [S]. The key is the host's static payment basepoint, not tweaked per state |
| `to_remote` on the host's commitment (the member's output) | — | **Key path only:** `OP_1 <K + TapTweak(x(K))·G>`, K the member's receive-chain key named at opening (CH-16): the factory's `payout_script` key or the next unused index of its BIP 86 receive chain. The same script in every state |
| Offered payment (X offered it) | `revocation_pubkey` | timeout: `<local_htlcpubkey> OP_CHECKSIGVERIFY <remote_htlcpubkey> OP_CHECKSIG`; success: `OP_SIZE 32 OP_EQUALVERIFY OP_HASH160 <RIPEMD160(payment_hash)> OP_EQUALVERIFY <remote_htlcpubkey> OP_CHECKSIGVERIFY 1 OP_CHECKSEQUENCEVERIFY` [S: groundwork 1.1; checked byte for byte against the extension's merged text by both reviews of #152] |
| Received payment (X received it) | `revocation_pubkey` | success: `OP_SIZE 32 OP_EQUALVERIFY OP_HASH160 <RIPEMD160(payment_hash)> OP_EQUALVERIFY <local_htlcpubkey> OP_CHECKSIGVERIFY <remote_htlcpubkey> OP_CHECKSIG`; timeout: `<remote_htlcpubkey> OP_CHECKSIGVERIFY 1 OP_CHECKSEQUENCEVERIFY OP_VERIFY <cltv_expiry> OP_CHECKLOCKTIMEVERIFY` [S: groundwork 1.1; checked byte for byte against the extension's merged text by both reviews of #152] |
| Member's anchor (member's commitment only) | — | Key path only: BIP 86 form of `A_m` (3.2). 330 sat |
| Host's anchor (host's commitment only) | — | P2A, `OP_1 <0x4e73>`. 240 sat |

So on X's own commitment, X's claims of a payment output go through an HTLC transaction signed by both (the 2-of-2 leaves); Y's claims spend the output directly after one block (the `1 OP_CHECKSEQUENCEVERIFY` leaves); and a revoked state is answered on the key path with the revocation key (payment outputs) or the revoke leaf (`to_local`).

### 4.4 Anchors

- **The member's commitment** carries exactly one anchor, keyed to the member, 330 sat, present in every state, whatever the balances (CH-2). No other output of the member's commitment is spendable by anyone at once: the host's `to_remote` and the host's direct payment claims all carry `1 OP_CHECKSEQUENCEVERIFY`, and the revocation paths need a secret the member never reveals for its current state. So nobody but the member can attach a child to it, and the TRUC child slot cannot be pinned (`exit.md` 5.5).
- **The anchor-only child.** At every update, in the batch that stores the new commitment (9.4), the member signs and journals a child spending its anchor alone: version 3, the anchor outpoint, nSequence 0xFFFFFFFD, one 0-sat output with script `6a 03 00 00 00` (`OP_RETURN` pushing three zero bytes), lock time 0, `SIGHASH_DEFAULT`: 65 non-witness bytes, Core's minimum, as `exit.md` 5.2 (rev152b N2). It pays the whole 330 sat as fee, so a coinless member can confirm its commitment at about 330 / (V_commit + V_child) sat/vB (vector V-CH-6). Above that the member needs a coin (`exit.md` 5.3).
- **The host's commitment** carries a keyless P2A of 240 sat (`exit.md` P2). A stranger may take its child slot; that delays only the host's forced exit, whose cost the host bears (`exit.md` 5.8; H-1 pays the member its capacity at E if the host is late).

### 4.5 Values

Let `B_h`, `B_m` be the host's and the member's balances, each already less the payments it has offered that are still pending (as BOLT 3), and `H` the set of payment outputs not trimmed (4.6). Then, on both commitments:

```
member's main output  = 0 (no output) if B_m = 0; max(B_m, 330) otherwise   (never reduced by any fee)
host's main output    = B_h − fee_commit − anchor − 330·|H| − topup,     topup = 330 − B_m when 0 < B_m < 330, else 0
payment output (h∈H)  = amount(h) + 330
```

where `anchor` is 330 on the member's commitment and 240 on the host's, and `fee_commit = ⌈commit_feerate · V / 1000⌉` with V the virtual size of the signed commitment (its witness is one 64-byte signature, so V is exact before signing). A trimmed payment has no output: its amount, already out of its offerer's balance, goes to the fee (4.6). The outputs and the fee (`fee_commit` plus the trimmed amounts) sum to the funding amount. A member balance below 330 sat is raised to 330 at the host's cost (`topup`), so it is never burned as dust: the host pays (rev152b L2 option (b), rev152a L-7).

### 4.6 Trimming

- **No main output is trimmed.** `dust_limit` = **330 sat** (Bitcoin Core's P2TR dust threshold). The host's main output stays at or above it by the host's floor (7.1, L10); the member's is raised to it (4.5). This departs from BOLT 3's trimming of main outputs (D23).
- A payment is trimmed (no output, its amount added to the fee) when its amount is below `htlc_min = 330 + max(F(1, r_min), F(2, r_min))`, where F(k, r) = ⌈r · V(k)⌉, V(1) and V(2) are the virtual sizes of the payment-output penalty and the second-stage penalty, and r_min is the channel's minimum rate, rung 0 of CH-5: about 346 sat at 0.1 sat/vB (`exit.md` CH-25 (i)). So every untrimmed payment gets rung 0 of both ladders.
- **Shorter ladders for small payments** (CH-25 (ii)): a rung that would leave the member less than 330 sat, or whose fee would exceed half the swept value, is dropped, and CH-17's relative locks are computed over the rungs that remain.
- A payment output is **protected** when its amount is at least `htlc_safe` (CH-25 (iii)): both its ladders keep a rung at `htlc_protect_rate` (proposed 10 sat/vB, owner to confirm), about 3,000 sat. Between `htlc_min` and `htlc_safe` it is untrimmed but unprotected, and counts toward the budget of 7.3 L6.
- Both sides compute `htlc_min` and `htlc_safe` from fixed reference rates and the penalties' sizes, never from a value-dependent cut, so they are the same for both directions and both commitments, fixed at opening (8.2).

**Rationale for section 4.** The output scripts are simple taproot channels' wherever the factory allows it, so the HTLC and revocation logic, the scripts and the test vectors are standard and the 2-of-2 leaves give option C its signed HTLC transactions. The departures (15) are the ones the factory needs: TRUC, so the anchors work with one-parent-one-child packages and the free pin of a pre-signed child is impossible; nSequence 1 on the host's commitment, so no pre-signed transaction can sit as the child of an unconfirmed tree transaction (`exit.md` 5.5); the member's output fixed to a receive-chain script, so a restored wallet finds it (CH-16); a member-keyed anchor, because a coinless member's commitment must be confirmable without a stranger taking its child slot (CH-2). Upstream's `to_local` uses the revocation key as internal key with an optional revocation leaf, and pays `to_remote` to a tweaked key path [C: upstream `channel_build_commitment_tx_impl`]; this draft follows the extension instead (departure from CH-23, decision CN-D1).

## 5. The HTLC transactions (second stage)

### 5.1 Shape

For each untrimmed payment output of X's commitment that X can claim through the 2-of-2 leaf (a payment X offered: HTLC-timeout; a payment X received: HTLC-success), there is exactly one HTLC transaction per commitment number (CH-24):

| Field | HTLC-success | HTLC-timeout |
|---|---|---|
| version | 3 | 3 |
| input | the payment output, nSequence 1 | the same |
| lock time | 0 | `cltv_expiry` |
| output 0 | the payment's amount, to the second-stage script below | the same |
| output 1 | X's HTLC anchor, 330 sat (5.3) | the same |
| fee | 0 | 0 |
| witness | `<Y's sig> <X's sig> <preimage> <leaf> <control block>` | `<Y's sig> <X's sig> <leaf> <control block>` |

Second-stage output: internal key `revocation_pubkey` (Y's revocation basepoint with X's per-commitment point), one leaf `<local_delayedpubkey> OP_CHECKSIGVERIFY <to_self_delay> OP_CHECKSEQUENCEVERIFY`, with `to_self_delay` = W on the host's HTLC transactions and `W_host` on the member's [S: groundwork 1.1, "HTLC Second Level Transactions"].

### 5.2 Signatures

**CN-12.** Both sides sign each HTLC transaction with BIP 340 signatures under **`SIGHASH_ALL` (0x01)**, as merged `exit.md` CH-24 and CH-19 require (review rev152a M1): the whole transaction, a 65-byte witness signature. On the wire the signature travels as 64 bytes and the receiver appends 0x01, as simple taproot channels do with their own sighash byte. A party MUST refuse an HTLC signature that does not verify under 0x01, and MUST NOT produce one under any other type: not `SIGHASH_DEFAULT` (0x00), not `SIGHASH_SINGLE|SIGHASH_ANYONECANPAY` (0x83, which the extension uses), not `SIGHASH_SINGLE` (0x03). A refused signature leaves the channel state unchanged and fails the channel (13.3; SIM-CH-19).

**CN-13.** Each side MUST sign exactly one HTLC transaction per payment output of the other side's commitment per commitment number, and MUST journal its txid with the commitment's signatures before sending them (CH-24). A re-sent `commitment_signed` for a number already signed MUST carry byte-identical HTLC transactions (their signatures may differ; their txids may not); otherwise the receiver refuses it and the channel fails (13.3).

**CN-14.** The member (reader) MUST verify every host HTLC signature it receives against the HTLC transaction it built itself before it revokes its previous commitment (9.4).

### 5.3 The HTLC transaction's anchor

As `exit.md` CH-25: one P2TR output of **330 sat**, keyed to the broadcaster (`A_m` for the member's HTLC transactions, `A_h` for the host's), never a keyless P2A. It is funded by the host: the payment output carries its amount plus 330, taken from the host's main output (4.5), on both commitments. At every update the broadcaster pre-signs and journals an anchor-only child of each of its own HTLC transactions, as 4.4 for the commitment. Bitcoin Core 28.0 or later is needed to relay them (TRUC, one-parent-one-child, a zero-fee parent).

### 5.4 Topology

An HTLC transaction is version 3, pays no fee and spends a version-3 commitment: under BIP 431 it can enter a mempool only after its commitment confirms, with its anchor's child as its one descendant. The broadcaster sends it as a package with that child (`exit.md` 10.5, `gz_chain_broadcast_package`).

**Rationale for section 5.** Signing over the whole transaction fixes the HTLC transaction's txid when the state is signed, so the member can pre-sign the second-stage penalty against it at revocation and a key-less tower can hold every penalty of the state (`exit.md` P6, `watchtower.md` 2.2). The cost is BOLT's batching of HTLC claims with fee inputs; the anchor replaces it, keyed so that the host cannot pin the member's HTLC-success until the payment's expiry and then take it by the timeout path (CH-25). This is departure D8 (15). The input's nSequence 1 is the extension's; under TRUC the commitment must confirm first anyway [R].

## 6. Fees: who pays what

### 6.1 The rule

**The host pays every fee and every anchor on every pre-signed channel transaction**; the member's balance never pays one. One bounded exception: a payment the member offers below `htlc_min` is trimmed and, if the channel goes on chain while it is pending, its amount goes to the fee as BOLT 3; it counts toward L6's `UNPROTECTED_MAX` budget (rev152a L-7, rev152b L2). A penalty pays its fee from what it sweeps, and a sweep of one's own output pays from that output. A party that wants a transaction confirmed faster than its pre-signed fee allows pays the difference itself, with a child (`exit.md` 5.1, 5.3).

| Transaction | Pre-signed fee | Anchor | Who pays the real fee at exit |
|---|---|---|---|
| Host's commitment | `commit_feerate`, from the host's output | P2A 240, host's | The host (H-1) |
| Member's commitment | `commit_feerate`, from the host's output | member-keyed 330, host-funded | The member: the anchor-only child, then its own coin |
| HTLC transactions | 0 | broadcaster-keyed 330, host-funded | The broadcaster: the anchor-only child, then its own coin |
| Penalties (the member's against the host) | from the swept value, the ladder (CH-5, CH-17) | none | The member, from the swept value |
| Sweeps of `to_local` and second-stage outputs | from the output | none | Its owner |
| The member's claim on the host's commitment (direct leaf) | from the payment's value | none | The member, from the value |

### 6.2 The commitment fee rate

**CN-15.** `commit_feerate` is set by the host and is at least the factory's tree fee rate R (term 32; `exit.md` 5.1; default 100 sat/kvB, 0.1 sat/vB). It starts at the value in the host's terms and changes only by `update_fee`, which only the host sends (BOLT 2). The member (reader) MUST refuse (fail the channel, 13.3) an `update_fee` below R, above its own ceiling (`exit.md` open point 18), or one that would leave the host's side below CH-14's floor (7.1). The fee never comes from the member's output, whatever the rate.

**CN-15a. The rate check on every host commitment** (`docs/design-2026-12/EXIT-FEES.md` check C1, option I's mechanism). Before it co-signs a host commitment, the member (reader) MUST check that the commitment's own fee rate (its fee over its own virtual size, without any child) is at least R, and that its anchor is present (4.4); otherwise it does not sign (the update is refused, 7.4). Its own commitment is checked the same way. With R at the market rate, the host's latest commitment is mined once the market falls to R, so it cannot be held in mempools to stall the channel's payout at E at no cost (EXIT-FEES B-28). Which R the host must pay is the owner's choice (EXIT-FEES `[CRITICAL]`); the check works at any R.

**CN-16.** A commitment fee of zero is not used: a commitment that pays the 0.1 sat/vB minimum relays alone on Bitcoin Core 29.1 and later, so in calm conditions neither side needs package relay, which only one public server offers today (`exit.md` 5.8). **This departs from the designer** (D7, CN-D5).

### 6.3 The exit-fees design

The exit-fees design note (`docs/design-2026-12/EXIT-FEES.md` draft 2, merged with pull request #150 on 2026-12-07) asks one thing of this document: the member's rate check on every host commitment it co-signs (its C1), here CN-15a, with CH-14's host floor including that fee (7.1). Its other points (the host pays before E by forcing; P2A payouts and the own-output bump from E; option I's rate R left to the owner; no payout ladder) concern the tree and the payouts and are consistent with 6.1. If the owner sets R above 0.1 sat/vB, `commit_feerate`'s floor rises with it (CN-15).

**Rationale.** The designer puts the burden of unilateral close on the host: "the burden of unilateral close is placed on LSPs" (topic 1242 post 1 [S]); "force the LSP to handle unilateral closes and pay for them" (topic 1143 post 26 [S]); and "If clients do not have an existing onchain UTXO with which to pay fees, …" (topic 1143 post 16 [S], quoted verbatim; rev152b N3). BOLT 3 already makes the opener pay the commitment fee and the anchors [S: groundwork 1.2]; the host is always the opener here. **The designer's channels have 0-fee commitments**: "With 0-fee commitment transactions, *which* participant pretends to be the initiator and which one pretends to be the acceptor becomes irrelevant" (topic 1242 post 1, "Necessary BOLT Extensions", under `channel_factory_identifier` [S]; draft 1 wrongly said this was not found, rev152a M4, rev152b M1). So a fixed, host-paid `commit_feerate` is a [DEVIATION] from the designer (CN-D5), as well as from BOLT 3's `zero_fee_commitments` ("`shared_anchor` Output").

## 7. Limits: reserve, the in-flight cap and the number of payments

### 7.1 Reserves

- **The member has no reserve.** `channel_reserve_satoshis` toward the member is 0 (topic 1242 post 2 [S]: "The LSP does not impose channel reserves on the client (i.e. 0% reserve on the client side, but non-0 on the LSP side)").
- **The host's side has a floor** (CH-14 as merged, plus the commitment fee that EXIT-FEES section 9 asks for, proposed as an amendment of CH-14 in `exit.md` 10.1's note; rev152a N-4): the host (writer) MUST keep `B_h` at or above max(P(r), 330) + the commitment fee at `commit_feerate` + the anchor + 330·|H| + `topup` (4.5) on both commitments, so it never offers a payment, or sends an `update_fee`, that breaks it. The member (reader) refuses an update after which the host's output on either commitment cannot fund those (L10; `watchtower.md` WT-T27).

### 7.2 The member's balance cap (CH-14)

The member's wallet MUST NOT let its balance plus its pending incoming payments exceed its capacity `channel_sat`. The reserve P(r) stays on the host's side and is never paid to the member over the channel.

**The member-imposed host reserve** (S4, 2026-12-08; **proposed**, `docs/design-2026-12/DESIGN-2-BUILD.md` CH-2, D2B-21, owner question 6 unanswered). The designer's incentive rests on "the clients do impose a minimum reserve on the LSP" (Delving topic 1242 post 1 [S]), and his nodes carry "any channel reserve imposed by clients on the LSP" (topic 1143 post 26 [S]). The member (reader) MUST NOT accept an update that leaves its balance plus its pending incoming payments above `channel_sat − host_reserve`, with `host_reserve` at least C_E at its `planning_feerate` (`exit.md` 5.10; 5,100 sat in T1-4 at 10 sat/vB), or the owner's floor if one is set. So a host that publishes the member's path to the leaf kickoff and leaves (`exit.md` 5.10's C_E case) still stands to lose `host_reserve` at E, and the fees above R it leaves to the member are bounded by what the member receives above its balance. It costs the member `host_reserve` of receiving room. Check L2a below. **It is a channel term** (fix round 1, revd2sa L2, revd2sb L7): the member fixes `host_reserve` once, at channel open, from its conditions then, and sends it in its opening message (8.2; the field is added with the channel engine); it never changes for that channel, whatever the member later does to `planning_feerate`. The host either refuses the open or routes by it, offering no payment that L2a would refuse. Still proposed, pending owner question 6 (open point: the field's encoding, with the channel engine).

### 7.3 The in-flight cap

Before it **commits** an incoming payment (signs a commitment that contains it) and again before it **releases its secret**, the member checks, in this order:

| # | Check | Source | Fails how |
|---|---|---|---|
| L1 | The factory is a design-2 factory (the zero-balance gate) | 14 | **Refuse** at commit (CN-17: no incoming payment is ever committed in a non-design-2 factory); fail back at release, when the gate failed after the commit (CN-18) (rev152a M3) |
| L2 | Balance + pending incoming ≤ `channel_sat` | CH-14 | Refuse |
| L2a | Balance + pending incoming ≤ `channel_sat` − `host_reserve` (7.2; proposed, S4, 2026-12-08) | CH-14, D2B-21 | Refuse |
| L3 | Number of payment outputs on either commitment ≤ `max_accepted_htlcs` (7.5) | BOLT 2 | Refuse |
| L4 | Value of pending incoming ≤ the member's `max_htlc_value_in_flight` toward the host; default the capacity (CH-OP-4) | BOLT 2 | Refuse |
| L5 | Until a counting copy has acknowledged a write for this channel, balance + pending incoming ≤ `UNPROTECTED_MAX` | CH-20 (a) | Fail back |
| L6 | **One budget for unprotected value**, on each commitment: (a) trimmed pending payments, incoming and outgoing, (b) untrimmed pending payments below `htlc_safe`, and (c) L7's payments, together ≤ `UNPROTECTED_MAX`. The member also MUST NOT send an `update_add_htlc` that would exceed it | CH-25 (iv); BOLT's dust exposure | Refuse |
| L7 | A coinless member: incoming payments whose claim needs its own HTLC-success, while the fee estimate for the blocks before their date is above the anchor-only package rate (5.3), count toward L6 and are shown "not protected on chain" | CH-6, CH-25, P-1 | Refuse (at commit); fail back (at release, when the estimate has risen since) |
| L8 | The expiry rule: `h ≥ tip + (n + 1)·A + (B − 1) + M`, and the tip before `host_stop_credit` (`exit.md` 4.4; INTERIM's `payments_stop_at` never applies, since no INTERIM factory commits a payment, rev152a L-3); invoices carry `min_final_cltv_expiry_delta` at least `(n + 1)·A + (B − 1) + M` | `exit.md` 4.4, CH-9 | Fail back |
| L10 | After the update the host's output on both commitments still holds its whole floor: max(P(r), 330), the commitment fee at `commit_feerate`, the anchor, 330 sat per untrimmed payment and any `topup` (7.1; rev152a L-1) | CH-14 (B-L8); `EXIT-FEES.md` C1 | Refuse |
| L9 | Before release only: the payment is **irrevocably committed** (9.1, BOLT 2): present in the host's latest commitment, which the member co-signed, and in the member's latest, with every earlier commitment of either side that lacks it revoked (BOLT 2: "until the corresponding HTLC is irrevocably committed in both sides' commitment transactions: MUST NOT send an `update_fulfill_htlc`"; rev152b R2-M1); no host commitment below the current number unrevoked; and, when the member's balance plus pending incoming payments after the update would exceed `UNPROTECTED_MAX` (the quantity of CH-20 (a); rev152a L-4), every penalty-record entry up to this update acknowledged by a counting copy | CH-12, CH-20 (b) | Wait; fail back if L8's date passes |

The member's outgoing payments are bounded by its balance and by the host's limits toward it (BOLT 2); they need no cap of the member's own, since an outgoing payment risks only what the member chose to pay.

### 7.4 Refusing

- **Fail back** means: the payment is committed as BOLT 2 requires, and the member never fulfils it and fails it with `update_fail_htlc` at once. It credits nothing.
- **Refuse** means: the member MUST NOT sign a commitment that contains the update. It answers with `update_refused` (the update's id and a reason; a Gazpacho message, CN-OP-1), and the host removes the update from both commitments before its next `commitment_signed`, which carries the **same** commitment number n, since no commitment n was completed (CN-8: a refused commitment uses up no nonce and produces no partial; rev152a M2; SIM-CH-20), as upstream's `channel_rollback_htlc` does [C: upstream `channel.h`]. A host that limits itself correctly (CH-14, CH-25 (iv): "the host (writer) MUST NOT offer one") never meets a refusal. This is departure D18 (15).
- **The channel fails** (13.3) when the host signs or keeps an update the member refused, sends a `commitment_signed` that does not verify, or sends an `update_fee` out of 6.2's bounds. The member raises an attention code, sends `close_request` (CH-21), and MUST NOT fulfil anything after that.

### 7.5 The number of payment outputs

`max_accepted_htlcs` is a channel term each side sets toward the other at opening; **1.0.0 default and maximum: 12 in each direction** (so at most 24 payment outputs per commitment). The member (reader) refuses a host that asks for more. It sizes the tower's fixed `state_blob_size` (`watchtower.md` 2.2, 11.2 here) and keeps a commitment well inside TRUC's 10,000 vbytes.

**Rationale for section 7.** Each cap answers one named loss: L2 the payout at E paying less than the balance; L5 a host returning an old backup (T3) before any copy exists; L6 and L7 payments the member could not claim on chain; L8 the deadlines; L9 the host closing with an older commitment that lacks the payment. Members only send and receive, so the incoming direction carries the rules. The cap on the number of payments is low because every payment output costs two ladders in every tower blob, padded to the largest state (decision CN-D6).

## 8. Opening, inside the creation round

### 8.1 When

The first channel exchange happens inside the creation round, by the channel engine's messages, after the host has verified every member's partial signatures and before it releases the creation tier's results (`safety-rule.md` 4.3, `signing-round.md` section 6 step 6). The host releases the results only after every channel reports "commitment stored for the new outpoint"; a member acknowledges a creation only after its own channel engine reports it (CH-7, CH-13).

### 8.2 The opening messages

As BOLT 2 `open_channel` / `accept_channel` / `funding_created` / `funding_signed` with the simple taproot channel fields, carried in Gazpacho's message type (CN-OP-1), with these differences:

- The funding outpoint and amount are not sent: each side computes them from the tree (CN-1); `funding_created` carries the leaf txid only as a check.
- The host's `open_channel` carries: its basepoints and first two per-commitment points, `A_h`, its verification nonce for its commitment 0 (`next_local_nonce`), `W_host`, `commit_feerate`, `max_accepted_htlcs`, and its own penalty ladder's terms (for its penalties against the member's commitments).
- The member's `accept_channel` carries: its basepoints and first two per-commitment points, `A_m`, its verification nonce, W (at least its own minimum, CH-15), its `max_accepted_htlcs` and `max_htlc_value_in_flight`, the CH-16 key K (4.3), and **its own penalty ladder's terms**: the rates of CH-5 and the rung count `R_rungs` (rev152a M5). These are the member's protection, so the member sets them, never the host. `htlc_min` is computed from the member's rung 0 (4.6); `htlc_protect_rate` is a fixed protocol value (CH-25 (iii)), not a term either side sends.
- `funding_created` (host) and `funding_signed` (member) carry the partial signatures on the other side's commitment 0 with the signing nonce (`partial_signature_with_nonce`). Commitment 0 has no payment, so no HTLC signature.
- `channel_ready` is sent when the factory's funding output is buried to the terms' depth and the member holds every transaction on its path and its payouts (`safety-rule.md` C11; groundwork 2.1). It carries the verification nonce for commitment 1. Payments start after both have sent it.

### 8.3 The member's checks at opening

The member (reader) MUST refuse the opening, and so the creation, unless: the funding output matches CN-2; W is at least its own minimum and `W_host` at most its own maximum (open point 37); `commit_feerate` is within 6.2's bounds; `max_accepted_htlcs` ≤ 12; the host accepted the member's ladder terms unchanged (a host that sends ladder terms for the member, or answers with other values, is refused; rev152a M5); the host's balance on commitment 0 is the whole channel output and the member's is 0; and the host's partial signature verifies against the member's own commitment 0.

### 8.4 The opening split

The member starts at zero. Commitment 0 pays everything to the host, with the member's anchor present (4.4). A member balance comes only from payments (or, later, a fee credit or a rotation), each an update subject to the zero-balance gate (14).

**Rationale.** The opening has to sit inside the round so that no member acknowledges a factory in which the host could not be closed on (CH-7, CH-13); the round's own nonce rules cannot sign commitments (`safety-rule.md` 4.3). BOLT's opening messages are kept, with the factory's facts replacing the funding transaction's, because one opening path serves later ordinary channels too (groundwork decision 9).

## 9. The update protocol

### 9.1 Messages

BOLT 2 "Normal Operation" as written, with simple taproot channels' fields [S: groundwork 1.1, 1.2]:

| Message | Sent by | Carries, in addition to BOLT 2 |
|---|---|---|
| `update_add_htlc` | either | — (the onion is the payment specification's) |
| `update_fulfill_htlc`, `update_fail_htlc`, `update_fail_malformed_htlc` | either | — |
| `update_fee` | host only | — |
| `commitment_signed` | either | `partial_signature_with_nonce` (98 bytes); the 64-byte `signature` field all zero; `htlc_signatures` as 64-byte BIP 340 signatures under `SIGHASH_ALL` (the receiver appends 0x01, CN-12), one per HTLC transaction of the receiver's commitment in output order |
| `revoke_and_ack` | either | `next_local_nonces`: one entry, (funding txid, verification nonce for the sender's next commitment) |

An update is "irrevocably committed" as BOLT 2: both commitments contain it and both previous commitments are revoked. Update accounting is BOLT 2's, unchanged: a node "only adds those updates to its own commitment transaction when the remote node acknowledges it has applied them via `revoke_and_ack`" ("Normal Operation" [S]). So a host commitment includes a host update only if the member's `revoke_and_ack` acknowledging it precedes the member's `commitment_signed` for that commitment (9.3).

### 9.2 CH-11 and CH-12 in the flow

- **CH-11:** the member co-signs the host's commitment in every update. In BOLT 2's order (9.3) the member signs and journals its `commitment_signed` for the new host commitment in the same batch as its `revoke_and_ack` (S1, S2), and sends the one right after the other; so the member revokes nothing without having co-signed the host's new commitment, and the host revokes its own only after receiving that co-signature. Should the `commitment_signed` be lost, the host's previous commitment, which the member co-signed, stays valid until the host itself revokes it, so H19 holds throughout; BOLT 2's retransmission resends it (12.1). The member refuses an update otherwise. This is BOLT 2's ordinary flow; it is stated because H19 rests on it.
- **CH-12:** the member sends no `update_fulfill_htlc` until the payment is **irrevocably committed** (9.1, BOLT 2): present in the host's latest commitment, which the member co-signed, and in the member's latest, with every earlier commitment of either side that lacks it revoked (rev152b R2-M1); nor while any host commitment below the host's current number is unrevoked; and, when its balance plus pending incoming payments after the update would exceed `UNPROTECTED_MAX`, until a counting copy has acknowledged every penalty-record entry up to the update that committed the payment (L9).

### 9.3 A payment to the member, step by step

1. Host: `update_add_htlc`, then `commitment_signed` for the member's commitment `n_m + 1`, with its partial signature and its signatures on the member's HTLC transactions.
2. Member: runs L1 to L8 and L10 (7.3), rebuilds commitment `n_m + 1` and its HTLC transactions, verifies everything, completes commitment `n_m + 1` (CN-8), signs the anchor-only children (4.4, 5.3), builds the host's commitment `n_h + 1` **including the host's `update_add_htlc`** (which the `revoke_and_ack` below acknowledges, 9.1) and signs it and its HTLC transactions, and journals S1 and S2 in one batch (9.4). It then sends, in **BOLT 2's order**, **first** `revoke_and_ack` for `n_m` with its next verification nonce, **then** `commitment_signed` for the host's commitment `n_h + 1` (rev152b R2-M1, which reverses fix round 1's order; CH-11 holds as 9.2 says). The nonce rules are unchanged: `n_m + 1` was completed and its secret nonce erased before either message was sent (CN-8).
3. Host: verifies the member's signatures on `n_h + 1` and sends `revoke_and_ack` for `n_h`. The payment is now in both latest commitments, and both previous ones are revoked once the member has checked that secret.
4. Member: checks the secret, appends it to the penalty record, signs the ladders, writes the penalty-file entry, journals the tower blobs, all in one batch (9.4 S3); sends the blobs (11). Only now is the payment irrevocably committed (9.1).
5. Member: once L9 holds, including that the payment is irrevocably committed, sends `update_fulfill_htlc` (9.4 S4), and the removal runs as another round of steps 1 to 4 in the other direction. **Never earlier**: before step 4 the host's latest valid commitment may lack the payment (it is `n_h`, or under any other accounting a `n_h + 1` without it), and a host that closes on it after learning the secret would take the payment upstream while the member's output for it does not exist (SIM-CH-25).

A payment from the member is the mirror image; the member checks nothing beyond its balance, and its release rule does not apply (it releases no secret).

### 9.4 What is saved before what is sent

| # | Before | The member journals, in one batch | Why |
|---|---|---|---|
| S1 | sending `commitment_signed` | the update set it covers, `n_h + 1`, the funding outpoint, and the txid of every host HTLC transaction it signs | CH-24: the second-stage penalty names that txid; a resend must be byte-identical |
| S2 | sending `revoke_and_ack` for its own `n_m` | the fully signed commitment `n_m + 1` (CN-8; the secret nonce already erased); commitment `n_m` marked revoked, its signed form erased and only its txid kept for identification (rev152b R2-N1, defence in depth against a bug that would broadcast it); every host HTLC signature, the payment details of every output (hash, amount, expiry, direction), its signed anchor-only children | It must be able to broadcast and claim from `n_m + 1` once `n_m` is revoked, after any restart |
| S3 | anything that depends on the host's revocation of `n_h` (a fulfil, a credit) | the `(n_h, secret)` entry of the penalty record (CH-19), the penalty ladders of host commitment `n_h` and the penalty-file entry, the backup counter and the ciphertexts of the tower blobs (`watchtower.md` 2.4) | CH-12, CH-19, CH-20 |
| S4 | sending `update_fulfill_htlc` | the release record of the payment secret (CH-10) | A released secret not on record loses the payment |
| S5 | its first partial signature in the creation round | its commitment 0 complete (8.2) | CH-7 |

The host keeps the mirror rules for its own commitments and penalties. Never journaled, never derived: secret nonces of either kind (CN-7, CN-10). BOLT 2's persistence guidance ("a single persistent write to disk for each `commitment_signed` sent or received") is met by S1 and S2 [S: groundwork 1.2].

**Rationale.** BOLT 2 states no "save before send" rules; these are the ones Gazpacho's journal needs so that a crash at any point leaves the member able to close on its latest commitment and to answer every revoked host commitment (simulator test SIM-CH-4).

## 10. Revocation, the penalty record and penalties

### 10.1 Receiving a revocation

At every `revoke_and_ack` from the host for number n, the member (reader) MUST:
1. check the secret against the host's per-commitment point for n (CH-23) and refuse it otherwise (13.3);
2. derive the revocation private key for n from its revocation basepoint secret (CH-18) and the secret;
3. build and sign the ladders of 10.3 for host commitment n;
4. journal S3 (9.4) in one batch, then send the blobs (11).

### 10.2 The penalty record (CH-19)

Per channel, as `exit.md` CH-19 lists: the `(n, secret)` entries, one per revocation, appended; the revocation basepoint index and restore epoch (CH-18); the host's delayed-payment and payment basepoints; `to_self_delay` (W); the channel output; the `payout_script`; the highest number revoked. CH-19's `use_revocation_leaf` field is fixed at 1 under this draft's `to_local` (4.3; the revoke leaf always exists), so it is kept in the format for upstream's sake and checked equal to 1. The record alone rebuilds only the `to_local` penalty; payment-output penalties need that state's payment details, which the ladders (penalty file, tower blob, folder copy) carry (CH-OP-4).

### 10.3 Penalties: one per output, as ladders

For a revoked host commitment n, the member signs (O-1, P4):

| Target (`watchtower.md` 2.2) | Spends | Path | Rungs |
|---|---|---|---|
| 0 | `to_local` of host commitment n | script path, the revoke leaf, with its control block | CH-5's ladder |
| 1 | each payment output of host commitment n | key path, `revocation_pubkey` tweaked by that output's two-leaf tree | CH-5's ladder; best effort (`exit.md` P5) |
| 2 | output 0 of each host HTLC transaction of number n (its txid from S1) | key path, `revocation_pubkey` tweaked by the second-stage leaf | CH-5's ladder; the guarantee |

Each rung: version 3; one input, nSequence the relative lock `lock_k = ⌊k · L / (R_rungs − 1)⌋` (rung 0 none; `R_rungs` is the rung count, called R in `exit.md` 5.4; rev152a L-8), L = `send_by_delta` − ⌈A/2⌉ (`exit.md` 5.4); one output, the factory's `payout_script` (CH-OP-1, recommendation adopted: decision CN-D7); lock time 0; `SIGHASH_DEFAULT`; no anchor and no output anyone else can spend (CH-17); its fee from the swept value, each rung's fee above the rung below by at least the incremental relay fee times its size, and a higher rate. The unlocked member MAY also re-sign live and bump by a child from the penalty's own output (P1).

### 10.4 The host's penalties against the member

The host answers a revoked member commitment the same way, with its own ladders paying its own script; it may use towers (`watchtower.md` 7.3). The member never publishes a revoked commitment: it broadcasts only its latest completed one (CN-8), and a restored wallet broadcasts none of a pre-restore channel (CN-9).

**Rationale.** These are `exit.md`'s rules (CH-5, CH-17, CH-18, CH-19, O-1, P1 to P6) applied to this draft's scripts. Version 3 lets rung 0 go out while the revoked commitment is still unconfirmed, as its one TRUC child (`watchtower.md` 4.2); that is the "version of penalties" `watchtower.md` leaves to this document.

## 11. What the watchtower gets at each update

### 11.1 By event

| Event | The member sends each tower it uses | The folder copy |
|---|---|---|
| Opening (once per factory and tower) | `session_open` with `state_blob_size` (11.2) | — |
| `commitment_signed` either way, the member's own revocations, `update_fee` | nothing: no host state has been revoked | nothing |
| Host `revoke_and_ack` for n | a **state blob** for host commitment n: locator from its txid T_n, the header, and the target 0, 1 and 2 ladders in `watchtower.md` 2.2's canonical order; and a **backup blob** with every record entry this tower has not acknowledged (`watchtower.md` 2.4) | the record entries not yet acknowledged and the state's penalty-file entry (every ladder of that state, CH-19) |
| Every run while the channel output is unspent | `extend` of `retain_until` where due (`watchtower.md` 2.5) | — |
| The channel output spent by a payout or a current commitment | nothing more; blobs expire | — |
| After a restore | reads only (`backup_read`); no write for a pre-restore channel (`watchtower.md` 2.4) | reads only |

The update counts for L9 (CH-20 (b)) when one counting copy has acknowledged both blobs of that state (`watchtower.md` 5, 7.2). The member resends every blob a tower has not acknowledged, so a lost write is repaired by the next (CH-19).

### 11.2 `state_blob_size`

The size of the largest state the channel allows: the header, one `to_local` ladder, and two ladders for each of the at most 24 payment outputs (7.5), each of at most `R_rungs` rungs (small payments have fewer, 4.6), rounded up to a multiple of 1,024 bytes (`watchtower.md` 2.2). Each record has 5 bytes of kind and length; the header body is 7 bytes; a ladder's body is 38 bytes before its rungs, and each rung adds 4 bytes of length. With `V_0` the size of a `to_local` rung (its witness holds the revoke leaf and a 65-byte control block, about 297 bytes) and `V_1` that of a key-path rung (about 162 bytes):

```
state_blob_size = 1,024 · ⌈(12 + (43 + R_rungs·(4 + V_0)) + 48·(43 + R_rungs·(4 + V_1))) / 1,024⌉
```

about 67 KiB at `R_rungs` = 8 [R; vector V-CH-11 owed]. A tower whose `max_blob` is below it cannot be used for this channel.

**Rationale.** A tower acts only on revoked host states, so it gets nothing until the host revokes, and then everything it needs at once, keyed by the revoked state's txid as BOLT 13's draft does. The tower learns nothing from the member's own updates.

## 12. Reconnection and restore

### 12.1 Ordinary reconnection

`channel_reestablish` as BOLT 2 "Message Retransmission", with `next_local_nonces` (one entry: the funding txid and a **freshly drawn** verification nonce for the sender's next commitment; every secret nonce held before is erased first, CN-9) [S: groundwork 1.1]. Retransmission as BOLT 2: `revoke_and_ack` and `commitment_signed` in their original order; a resent `commitment_signed` carries a new partial signature under the nonces just received and byte-identical HTLC transactions (CN-13); a member that already completed that number ignores it (CN-8).

### 12.2 When one side is behind

- **The host proves the member is behind** (BOLT 2: a `your_last_per_commitment_secret` valid for a number above what the member holds): the member MUST NOT complete or broadcast any commitment of that channel, MUST stop the channel, sends `close_request` (CH-21), and shows `restored_channel_at_risk` (`exit.md` 10.2). It is in the position of a restored wallet (12.3).
- **The member finds the host behind** (the host's numbers below the member's records): the member keeps its penalty ladders ready, sends `close_request`, and stops the channel. A host behind may publish a revoked commitment, which the ladders answer.
- Any other mismatch: the channel fails (13.3).

### 12.3 After a restore

As `exit.md` 6.7, CH-20 (c) and CH-21, with nothing added: every channel that existed before the restore is assumed stale; the wallet MUST NOT send `channel_reestablish` for it, MUST NOT complete its own commitment (CN-9), and MUST NOT write tower blobs for it; it sends `close_request`, reads its towers' and folders' backup blobs, merges them, and counts the penalty record complete only as `watchtower.md` 2.4 says. A channel with a complete record is `restored_channel_closing`; otherwise `restored_channel_at_risk`. The towers' state blobs still answer a breach. At E the payouts pay the member its capacity if the channel output is still unspent (`exit.md` S20).

**Rationale.** BOLT 2's data-loss protection tells the host that the member is behind before the host has to commit to anything; a host that cheats would then publish a commitment revoked after the backup. CH-21 removes that signal. A restored wallet holds fully signed old commitments in its journal; CN-9 forbids broadcasting them, because the restored copy may hold a revoked state. No nonce is ever recreated, so a restore cannot leak a key (CN-7).

## 13. Ending

### 13.1 The ways a channel ends

- **Payouts at E** spend the channel output (`exit.md` 3, 4): the member receives at least its capacity, so at least its balance (CH-14).
- **The host's forced exit** (H-1, H6): the host publishes the path and its latest commitment, which the member co-signed (H19); the member's balance is its `to_remote` on it, at its receive-chain script (CH-16).
- **The member leaves alone** (`exit.md` 6.3): it publishes its path and then its latest commitment with the anchor-only child; it claims its payments through its HTLC transactions and sweeps after `W_host`.
- **A cooperative close** is a factory operation in 1.0.0 (friendly close, rotation; `exit.md` 7.2), because a channel-level close spends the channel output, which exists on chain only once the path is published. The channel engine has no `shutdown` or `closing_complete` in 1.0.0.
- **`close_request`** (CH-21): the host answers within `close_answer_blocks` with a cooperative close the member co-signs (after the path is out) or by publishing its current commitment.

### 13.2 Freezing

The channel engine stops at `exit_started` (CH-8): it decides no new signature or revocation and never fails a payment back after it. A channel never continues on chain after its path is published (groundwork decision 12).

### 13.3 Failing the channel

"The channel fails" means: no further update is signed; the member sends `close_request` and treats the channel as leaving (13.1); it fulfils nothing it has not already released, and claims what it has released on chain by `go_on_chain_by` (`exit.md` 4.4). It never broadcasts a commitment other than its latest.

## 14. The zero-balance gate

**CN-17.** A member's wallet credits nothing in a channel unless its factory is a design-2 factory, derived from the held set and the saved `tree_profile` record as `safety-rule.md` 12 says, never from a slice flag. In a factory that is not (every INTERIM factory, including every factory built by the current import):
- the member signs no commitment in which its main output or any payment output it would receive is above zero: no incoming payment is committed, so none is failed back either; the host offering one is refused (7.4, L1);
- the channel exists at commitment 0 only (8.4), with both commitments signed, so the creation's CH-7 and CH-13 hold;
- `update_fee` is accepted within bounds, since it changes only the host's side.

**CN-18. When the gate fails on a channel that already holds a balance** (a builder change, a damaged record, a restore): `safety-rule.md` 12's fail-closed rules: no new credit, no lowered owed amount, `gate_failed`, and leaving by the held path. The channel engine freezes as at `exit_started` (13.2).

**CN-19. Slice 2 needs design 2.** Slice 2's payment needs a member balance, so it needs a design-2 factory: the design-2 tree and payouts (upstream #508) imported and passing every check of `exit.md` 3.3. Until then, a Slice 2 build on signet can run the channel's messages at zero member balance only; the payment tests run in the simulator (19), on design-2 trees as `exit.md` 11.1's tests do.

**Rationale.** Owner decision 1 (2026-12-03): design 2 before any member holds a balance. Under the INTERIM tree the host's timeout takes the channel output at the end height, so a member balance there would be the host's to take (`exit.md` 1.2).

## 15. Departures, recorded

Each row is a [DEVIATION] in the tagged form of section 16 where it is new in this draft; rows taken from `exit.md` cite their row.

| # | From | Departure | Why | Where decided |
|---|---|---|---|---|
| D1 | Simple taproot channels, funding | Funding key = tree's MuSig2 of the two factory keys in signer order, not `KeySort` of separate `funding_pubkey`s | The leaf's output is built by the tree; it never moves in 1.0.0 | CN-2; decision CN-D2 |
| D2 | Simple taproot channels (version 2) | Commitments and HTLC transactions are version 3 (TRUC) | Anchors and one-parent-one-child packages; no pin on the member's child slot | CH-2, CH-23, CH-25 |
| D3 | BOLT 3 | No obscured commitment number; lock time 0; nSequence 0xFFFFFFFE, and 1 on the host's commitment | C8 nSequence rule; the number is found by txid or by `to_local` | CH-23; C8 |
| D4 | BOLT 3 (BIP 69 order of all outputs) | `to_local` first, `to_remote` second, payments sorted as BOLT 3, anchor last | CH-23's fixed positions | CH-23 |
| D5 | Simple taproot channels, `to_remote` | On the host's commitment, the member's output is a key-path-only BIP 86 receive-chain script, the same in every state, with no `1 OP_CHECKSEQUENCEVERIFY` | A restored wallet finds it by its gap-limit scan; closes `exit.md` open point 33 | CH-16; decision CN-D4 |
| D6 | Simple taproot channels, anchors | Member's commitment: one member-keyed 330-sat anchor, key path only (no `OP_16 OP_CHECKSEQUENCEVERIFY` leaf), present in every state; host's commitment: a keyless 240-sat P2A; no anchor for the other side | A coinless member's commitment cannot be pinned; the host's is the host's risk | CH-2; `exit.md` P2 |
| D7 | The designer's 0-fee commitments (1242/1: "With 0-fee commitment transactions, …"), BOLT 3's `zero_fee_commitments`, and BOLT 2/3's fee model | Commitments pay `commit_feerate` (at least the tree rate R), from the host's side; every anchor is host-funded; `update_fee` kept, host only | A coinless member's commitment relays and confirms alone at R or above without a package, while only one public server takes packages; the host still pays all of it | 6.2; decision CN-D5 |
| D8 | BOLT 3 / simple taproot channels, HTLC transactions | `SIGHASH_ALL` by both sides (not `SINGLE|ANYONECANPAY`), exactly one per payment output per number, zero fee with a 330-sat broadcaster-keyed anchor; payment output = amount + 330 | Fixed second-stage txids (option C) | CH-24, CH-25; `exit.md` 10.1.2 |
| D9 | BOLT 3 trimming | Payments trimmed below `htlc_min` (rung 0 of both penalties plus 330), with shorter ladders for small payments and one `UNPROTECTED_MAX` budget for what no output enforces | Every untrimmed payment has rung 0 of both ladders | CH-25 |
| D10 | BOLT 3 secrets | The host's per-commitment secrets are random, stored one by one; the member's follow BOLT 3 | CH-OP-3 | CH-OP-3; decision CN-D3 |
| D11 | BOLT 2 reserves | No reserve on the member; the host's floor is P(r) plus anchors and fee | The designer's 0% client reserve; CH-14 | 7.1 |
| D12 | BOLT 2 data-loss protection | A restored wallet sends `close_request`, never `channel_reestablish` | CH-21 | CH-21 |
| D13 | BOLT 2 `max_accepted_htlcs` (up to 483) | At most 12 each way | Tower blob size; TRUC size | 7.5; decision CN-D6 |
| D14 | BOLT 5 penalties | One penalty per output, as time-locked ladders without anchors, version 3, paying the member's `payout_script` | Key-less towers; pinning | CH-5, CH-17, CH-OP-1 |
| D15 | Upstream SuperScalar and `exit.md` CH-23's "upstream format" | `to_local` and payment outputs use simple taproot channels' scripts (NUMS internal key and a revoke leaf on `to_local`; 2-of-2 second-stage leaves), not upstream's (revocation key as internal key, single-key claim leaves with CSV) | Option C needs 2-of-2 second-stage leaves; the standard scripts have vectors | Decision CN-D1 |
| D16 | The designer (topic 1242 post 2: "watchtowers with uptime uncorrelated with their actual LN node", for the LSP) | The member's penalty data, every ladder of every revoked host state, goes to a key-less tower it chooses, by default the Gazpacho public tower. Co-signing the host's commitment at every update (H19) is ordinary Poon-Dryja and not a departure (rev152b N5) | Design 2 leaves a revoked host state valid for ever; a member that is offline needs an independent answer | CH-19, CH-20; `watchtower.md` |
| D17 | Upstream (random revocation basepoints) | The member's revocation basepoint is derived in its own family (CH-18) | Restore can sign a penalty | CH-18 |
| D18 | BOLT 2 (an invalid update fails the channel; limits are enforced by failing back) | `update_refused`: the member declines to sign an update that breaks a limit the host should have kept, and the host rolls it back | CH-14 and CH-25 (iv) say "refuse"; failing the channel for a host-side rounding slip would cost every member a close | 7.4; decision CN-D12 |
| D19 | Simple taproot channels' nonces (counter-derived verification nonces; completion at broadcast) | Random, memory-only verification nonces; each commitment completed on receipt and journaled fully signed; fresh nonces after every restart | No secret nonce is ever recreated, so a rolled-back journal cannot leak the factory key (`signing-round.md` 8; the designer's warning in 1242/1) | CN-7 to CN-9; decision CN-D13 (rev152a H1, L-5; rev152b L3) |
| D20 | The designer's BOLT 2 extension profile (topic 1242 post 1, "Necessary BOLT Extensions"): an even `channel_factory_identifier` TLV in `open_channel` (`protocol_id`, `factory_id`, `csv_delta`); `option_zeroconf` set by the initiator; `push_msat` for a starting balance; a deterministic initiator; a base node and extender split; a hand-over-hand outpoint change signing old and new outpoints on each `commitment_signed` | BOLT 2 messages inside Gazpacho's own message type with no factory TLV (the factory is known from the round); `csv_delta` replaced by L8's expiry rule; no `option_zeroconf` flag, `channel_ready` at the factory funding's burial depth (8.2); no `push_msat` (the member starts at 0, 8.4); the host is always the initiator; no extender split; no outpoint change in 1.0.0 (CN-OP-4) | One program on both sides, opening inside the creation round; advanceless trees | 8; rev152b L1, rev152a L-5 |
| D21 | BOLT 2 closing (`shutdown`, `closing_complete`, `closing_sig`) and the extension's closing nonces | Not used in 1.0.0: a cooperative close is a factory operation | The channel output exists on chain only after the path is published | 13.1; rev152a L-5 |
| D22 | The designer's pseudo-Spilman leaf (topic 1242 post 1: several clients, `A&B&L` with a liquidity stock, new state chained on old) | One member per leaf, no shared stock, no chaining: in 1.0.0 the leaf is pseudo-Spilman in name only | Owner decision 9 (advanceless trees, K = 1); `refdocs` TEMP row 125 | 0; rev152b L1 |
| D23 | BOLT 3 trimming of main outputs below dust | No main output is trimmed: the host's floor keeps its own at 330 or more; a member balance below 330 is raised to 330 at the host's cost | The member's balance never pays a fee; CH-23's restore identification needs the host's `to_local` | 4.5, 4.6; rev152a L-1, L-7; rev152b L2 |

## 16. Design decisions

In the project's tagged form: `[TAG] title — position — options — choice and reasoning — revisit`.

- **CN-D1. [DEVIATION] Commitment output scripts: simple taproot channels, not upstream.** — `exit.md` CH-23 says commitments follow upstream's format with three departures; `docs/SLICES.md` says Slice 2 needs "Lightning's standard taproot format"; option C needs 2-of-2 second-stage leaves, which upstream's single-key leaves lack. — (a) upstream's scripts with 2-of-2 leaves grafted on; (b) the extension's scripts throughout, keeping CH-23's three departures and its txid identification; (c) the extension byte for byte. — **(b)**: one standard set of scripts with published vectors, and only the departures safety needs; (c) is impossible with C8's nSequence 1 and CH-16. CH-23's first sentence must be amended to say so (CN-OP-3). — Revisit if the host must run upstream's channel code, or if the coordinator keeps CH-23 as written.
- **CN-D2. [DEVIATION] Funding key from the tree.** — The extension sorts two fresh funding keys; the import aggregates the factory keys in signer order. — (a) the tree's output; (b) ask upstream for a leaf builder taking a standard funding script. — **(a)** for 1.0.0: the output never moves (CH-22) and one member per leaf keeps it a two-party key. — Revisit for 1.1.0 moves (groundwork decision 1).
- **CN-D3. [UNCLEAR] Shachain or flat secrets.** — The job brief says "revocation (shachain)"; `exit.md` CH-OP-3 decided flat random secrets for the host on 2026-12-03, as upstream; the designer suggested dropping shachain (topic 1143 post 34, groundwork 1.6). — (a) shachain both ways; (b) flat both ways; (c) member shachain, host flat. — **(c)**: CH-OP-3 stands for the host (no record format change), and the member's own secrets cost nothing to generate by BOLT 3. The record grows 40 bytes per update; a factory's life bounds it. — Revisit if the owner wants shachain for the host: the member then adds BOLT 3's insert check and the record and backup blobs become constant-size.
- **CN-D4. [DEVIATION] The member's output on the host's commitment: key path, no CSV.** — The extension has `<key> CHECKSIGVERIFY 1 CSV` under NUMS; open point 33 asked for the script. — (a) BIP 86 key path; (b) the extension's script with a receive-chain key, and a scan that knows it. — **(a)**: a standard wallet scan finds it; the one-block delay protects the carve-out, which TRUC replaces; the member could take the host commitment's child slot, which hurts only the host, which can evict it. — Revisit if pinning the host's forced exit becomes a practical attack.
- **CN-D5. [DEVIATION] Commitment fee: a fixed, host-paid rate, not zero** (retagged from [OPTIONS]; rev152a M4, rev152b M1). — The designer: "With 0-fee commitment transactions, *which* participant pretends to be the initiator and which one pretends to be the acceptor becomes irrelevant" (topic 1242 post 1, "Necessary BOLT Extensions" [S]): zero-fee commitments with exogenous bumping, and no opener role, so no `update_fee`. `exit.md` CH-2 asks for "a fee fixed in advance". — (a) zero fee, as the designer; (b) `commit_feerate` ≥ R, paid from the host's side. — **(b)**, owner to confirm: a coinless member's commitment then relays and confirms alone at R or above without a package, which matters while only one public server accepts packages; the host still pays every satoshi of it. **What (a) would remove:** `update_fee` and CN-15's bounds on it, the opener role, the fee term in the host's floor (7.1, L10), CN-15a's rate check (EXIT-FEES C1 would then fall on the anchor child instead), SIM-CH-10 and SIM-CH-18, and `fee_commit` in 4.5; every commitment would then need its anchor's child to confirm. — Revisit when package relay is common on public servers, or if the owner chooses the designer's zero.
- **CN-D6. [OPTIONS] `max_accepted_htlcs` = 12 each way.** — BOLT allows 483; `zero_fee_commitments` 114. — 12, 30, 114. — **12**: members only send and receive; every payment output doubles a ladder in every padded tower blob. — Revisit with measured blob sizes (V-CH-11) and payment patterns.
- **CN-D7. [OPTIONS] Penalties pay `payout_script`.** — CH-OP-1 recommends it. — (a) `payout_script`; (b) a fresh receive index per revocation. — **(a)**: a restored wallet finds it, no message needed. — Revisit if address reuse across penalties is judged a privacy problem.
- **CN-D8. [OPTIONS] HTLC signature sighash, resolved.** — Merged CH-24 and CH-19 say `SIGHASH_ALL`; draft 1 chose `SIGHASH_DEFAULT` and so contradicted them (rev152a M1). — `SIGHASH_ALL` (0x01) or `SIGHASH_DEFAULT` (0x00); both commit to the whole transaction. — **`SIGHASH_ALL`**, aligned with `exit.md`; no change to `exit.md` is proposed. — Revisit only if the coordinator prefers 0x00, which would then amend CH-24 and CH-19 together.
- **CN-D9. [CRITICAL] Slice 2 is blocked on design 2.** — The zero-balance gate forbids any member balance in an INTERIM factory; every factory the current import builds is INTERIM. — (a) import #508 first; (b) relax the gate for signet. — **(a)**, fail closed; (b) would break owner decision 1. — Revisit when #508 lands.
- **CN-D10. [OPTIONS] The exit-fees note's commitment check.** — `EXIT-FEES.md` (merged #150) recommends the member refuse any host commitment whose own rate is below R, and leaves R to the owner. — (a) check against R; (b) no check, accept the B-28 stall. — **(a)**, CN-15a, at whatever R the owner sets; `commit_feerate` ≥ R already. — Revisit with the owner's choice of R.
- **CN-D11. [UNCLEAR] Unverified details, mostly cleared.** — The extension changed materially on 2026-10-19 (pull request 1352). — Both reviews of #152 checked 4.3's and 5.1's scripts, the NUMS point and the HTLC inputs' nSequence byte for byte against the merged text: cleared. The verification-nonce derivation is no longer used (CN-7). — What remains is V-CH-13: reproduce the extension's own vectors for the parts kept unchanged. — Revisit at the next review round.
- **CN-D12. [DEVIATION] Refusing an update.** — BOLT 2 fails the channel on an invalid update; CH-14 and CH-25 (iv) say the member "refuses". — (a) fail the channel; (b) a Gazpacho `update_refused` and a rollback, failing the channel only if the host persists. — **(b)**: upstream already rolls back refused offers, and a close costs the host a forced exit. Safe either way: nothing refused is ever signed, and the re-sent commitment n is completed once under a fresh nonce (CN-8, SIM-CH-20). — Revisit if the rollback adds a state the update protocol cannot recover from (simulator SIM-CH-9).
- **CN-D13. [DEVIATION] Nonces: random, memory-only, and the commitment completed on receipt** (rev152a H1, rev152b L3). — `signing-round.md` 8: secret nonces are random, never derived deterministically and never recreated; the extension's counter scheme derives the verification nonce from the shachain and completes the commitment only at broadcast; the designer warns that old backups "may cause the client to reuse `R`, which can leak a private key" (1242/1). The MuSig2 key here is the member's factory key (CN-2), which also signs the payout. — (a) the extension's derived nonces, recorded as an exception to `signing-round.md` 8; (b) random nonces persisted to disk, as the extension also allows; (c) random, memory-only nonces, each used for one completion made on receipt, the finished commitment journaled. — **(c)**. **Why it is safe:** each secret nonce is drawn from the operating system's random source, used for exactly one partial signature, on a commitment the member has just verified, and erased before any reply; it is never written, derived or recreated, so no journal state, restore or rollback can bring it back, and no second aggregate nonce can ever meet it. A restart only loses nonces not yet used, and BOLT 2's reestablish already sends fresh ones. The finished commitment in the journal is a transaction, not a key secret. No amendment to `signing-round.md` 8 is needed. Rollback detection (CN-9) is best effort and the key's safety does not depend on it; an undetected rollback can at worst lead the member to broadcast a revoked commitment, which it never does unasked. — Revisit if a commitment must ever be completed later than its receipt (for example to re-sign at a new rate), or if a journal could be read by someone other than the member.
- **CN-D14. [OPTIONS] Who sets the member's penalty ladder** (rev152a M5). — Draft 1 had the host send the ladder terms. — (a) the host proposes and the member checks bounds; (b) the member sends its own terms in `accept_channel`. — **(b)**: the ladder is the member's protection, so the member alone chooses it; `htlc_protect_rate` is fixed. — Revisit if `htlc_min` must be agreed differently for the two directions.

## 17. Open points

| # | Point | Owner | Recommendation |
|---|---|---|---|
| CN-OP-1 | Message numbers, TLV types and encodings for the channel messages and `close_request` inside Gazpacho's message type | `messages.md` | With the next messages pass (`exit.md` open point 39) |
| CN-OP-2 | Derivation branches of the member's channel keys, CH-18's family, the anchor key and the per-commitment seed | `docs/notes/keys.md` | Fix before any code (CH-18) |
| CN-OP-3 | Amend `exit.md` CH-23 to name this document's scripts (CN-D1), close open point 33 (CN-D4), and add the commitment fee to CH-14's host floor (EXIT-FEES section 9; 7.1) | Coordinator | After this draft's review |
| CN-OP-4 | 1.1.0: moving the funding output; standard funding keys | 1.1.0 specification | Groundwork 2.3, decisions 1 to 3 |
| CN-OP-5 | `close_answer_blocks` | `exit.md`; owner | 144 on signet |
| CN-OP-6 | The member's own maximum for `W_host` and its minimum W | Owner; `terms.md` | W ≥ 144 signet, ≥ 2,016 mainnet (CH-15); `W_host` ≤ 144 |
| CN-OP-7 | The member's default ladder rates and `R_rungs`, which fix `htlc_min` and `state_blob_size` | Owner; `exit.md` CH-5 | CH-5's rates; `R_rungs` = 8 |
| CN-OP-8 | The rate R on the host's commitments (EXIT-FEES `[CRITICAL]`) | Owner | CN-15a works at any R |
| CN-OP-9 | Which servers accept the HTLC transaction's package (Core 28+) | Chain port | `exit.md` open point 14 |
| CN-OP-10 | The payment specification: onion, invoices, the host's node | Owner; new spec | Groundwork 2.8 |
| CN-OP-11 | V-CH-13: the extension's own vectors for the parts kept unchanged (CN-D11) | This spec | Next review round |

## 18. Test vectors to produce

Each in `tools/spec-vectors.py`, section CH, with expected bytes, txids and amounts, built by an independent reference (Python), and checked by the C engine's unit tests:

| # | Vector |
|---|---|
| V-CH-1 | The funding script from two factory keys in signer order with the BIP 86 tweak, against the import's leaf output 0 |
| V-CH-2 | Key derivation (BOLT 3 appendix E, reused unchanged) |
| V-CH-3 | The member's per-commitment secrets (BOLT 3 appendix D, reused), and the host's flat secrets checked against their points |
| V-CH-4 | Commitment transactions, host's and member's: commitment 0 (member at zero), balances both sides, 1, 2 and 24 payments, a payment at `htlc_min` − 1 (trimmed) and at `htlc_min`, a member balance of 1, 329 and 330 sat (raised to 330 by `topup`), the host exactly at its floor; every output value and the fee, checked against 4.5 |
| V-CH-5 | HTLC-success and HTLC-timeout for each payment of V-CH-4, their txids, both signatures under `SIGHASH_ALL`, and their anchor-only children |
| V-CH-6 | The member's anchor-only child for a commitment and its package rate |
| V-CH-7 | Penalty ladders for a revoked host commitment with two payments: targets 0, 1 and 2, every rung's lock, fee and output |
| V-CH-8 | The state blob plaintext and ciphertext for V-CH-7, and a backup blob (`watchtower.md` 2.1, 2.4) |
| V-CH-9 | `htlc_min`, `htlc_safe`, the dropped rungs of a small payment's ladders, and the host's floor (7.1), at `commit_feerate` 0.1, 1 and 10 sat/vB |
| V-CH-10 | No nonce vector: nonces are random (CN-7). Instead, a transcript check over V-CH-4's states: every member partial signature uses a distinct nonce, and none is produced twice |
| V-CH-11 | `state_blob_size` at 12 + 12 payments and `R_rungs` = 8 |
| V-CH-12 | Restore identification: a host commitment's number found by matching `to_local` from the record, including a state with the host exactly at its floor (its `to_local` present, rev152a L-1) |
| V-CH-13 | The extension's own vectors for the parts kept unchanged (`to_local`, payment outputs, second-stage outputs), reproduced |

## 19. Simulator tests

Each asserts outcomes: amounts at the right scripts, txids, and who can spend what, from the confirmed transactions alone (`exit.md` X-I6). Each rule's test is also run with the rule switched off and must then show the loss.

| # | Scenario | Pass when |
|---|---|---|
| SIM-CH-1 | Payments both ways, many rounds | Both balances change by the amounts; every commitment pair verifies; the host's output equals 4.5's formula |
| SIM-CH-2 | The member leaves alone with two payments in flight (one incoming with secret, one outgoing expired), coinless | Its HTLC transactions confirm with the anchor-only children at the anchor-only rate; it receives balance + incoming at its scripts after `W_host` |
| SIM-CH-3 | H-1: the host forces out a member with a balance and a payment | The member's `to_remote` at its receive-chain script equals its balance; the payment resolves by its leaf |
| SIM-CH-4 | Crash at every journal point S1 to S5, both sides, then restart | No loss: the member can close on its latest commitment and answer every revoked host commitment |
| SIM-CH-5 | Host publishes a revoked commitment with two payments while the member is locked; only a tower runs | Every output reaches the member's `payout_script` less ladder fees; with the host's HTLC transaction winning the race on a payment output, the second-stage ladder takes its output |
| SIM-CH-6 | A re-sent `commitment_signed` with a different HTLC transaction | Refused; channel fails; the journaled txid is the one in the tower blob |
| SIM-CH-7 | (a) A re-sent `commitment_signed` for a completed n with a new host signing nonce; (b) the member's journal rolled back to before n's completion, with no restore, and the host re-sending n with a new nonce (rev152a H1); (c) a reconnection without a restart while commitment n is pending (rev152b R2-L2) | (a) ignored, no partial produced; (b) the member signs only under a freshly drawn nonce; across the whole transcript no member nonce appears twice, and the factory key cannot be computed from the transcript; (c) the `channel_reestablish` carries a new verification nonce, the old secret nonce is erased, and n is completed under the new one only |
| SIM-CH-8 | CH-12 / L9: a payment above `UNPROTECTED_MAX`, tower slow to acknowledge | No secret released until the acknowledgement; below the cap no wait |
| SIM-CH-9 | Each cap L2 to L8 exceeded by one sat or one block | Refused or failed back as 7.4; nothing credited |
| SIM-CH-10 | `update_fee` below the tree rate, above the ceiling, or breaking the host floor | Refused; channel fails; the member's output unchanged at every rate accepted |
| SIM-CH-11 | Restore from a stale backup, the host publishing a commitment revoked after it | `close_request` only; no `channel_reestablish`; with a tower, the penalty takes it; without, the loss is recorded and shown `at_risk` |
| SIM-CH-12 | Restore with two towers, one answering "none" for its newest blobs | Merge gives the full record; completeness judged against the guard |
| SIM-CH-13 | An INTERIM factory: the host offers a payment | Refused; the member's balance stays 0 on every commitment signed |
| SIM-CH-14 | The gate fails after a balance exists | `gate_failed`; the channel freezes; the member leaves by its held path and receives its balance |
| SIM-CH-15 | Payments at `htlc_min` − 1, `htlc_min`, `htlc_safe` − 1 and `htlc_safe`, with the budget L6 one sat from full | Trimmed or unprotected ones counted toward L6 and the one that overflows it refused; every rung kept leaves ≥ 330 sat; a revoked state then costs the member at most `UNPROTECTED_MAX` (`watchtower.md` WT-T25, WT-T26) |
| SIM-CH-16 | The host behind on reconnect; the member behind on reconnect | 12.2's actions; no commitment completed by a member proven behind |
| SIM-CH-17 | Payouts at E with a payment in flight and the channel output unspent | The member receives at least its capacity |
| SIM-CH-18 | A host commitment at own rate R − 1 sat/kvB, at R, and without its anchor | The first and third are refused and not co-signed; R is co-signed (EXIT-FEES C1) |
| SIM-CH-19 | HTLC signatures under 0x00, 0x03 and 0x83, and one that does not verify (CN-12, CN-14) | Each refused; no commitment completed, the state unchanged, the channel failed; under 0x01 accepted |
| SIM-CH-20 | Refuse, roll back, re-sign: the host offers a payment breaking L6, the member refuses it, the host re-sends `commitment_signed` for the same n without it under a new nonce (rev152a M2) | One completed commitment n, one member partial signature for n; the refused version never completed |
| SIM-CH-21 | Opening refusals (8.3): a funding script mismatch, W below the member's minimum, `W_host` above its maximum, `commit_feerate` out of bounds, `max_accepted_htlcs` 13, a non-zero member balance at commitment 0, host-supplied ladder terms (rev152a M5, L-6) | Each refused; no creation acknowledged; the member's own ladder terms used whenever it is accepted |
| SIM-CH-22 | A 13th payment toward the member (7.5); an INTERIM factory's incoming payment (L1) | Refused, never committed |
| SIM-CH-23 | A restored wallet, and a wallet that detects a journal rollback, each holding fully signed old commitments (CN-9) | Neither broadcasts nor completes a pre-restore commitment; the completed commitments exist only in the encrypted journal, never in the penalty file, a copy or a tower blob (CN-11) |
| SIM-CH-24 | A member balance of 1 sat and of 329 sat; the host exactly at its floor (4.5, L10) | The member's output is 330 sat on both commitments, the host's output carries the `topup`; one sat more for the host is refused |
| SIM-CH-25 | Early release (rev152b R2-M1): a payment of 50,000 sat to the member; the member's code is driven to release the secret (a) after step 2, before the host's `revoke_and_ack` for `n_h`; (b) with a host commitment `n_h + 1` that lacks the payment (built as if `commitment_signed` preceded `revoke_and_ack`), the host's `revoke_and_ack` for `n_h` received; (c) after step 4 in BOLT 2's order. In (a) and (b) the host then closes on its latest valid commitment | (a) and (b): no `update_fulfill_htlc` sent and no S4 record (L9, CH-12); the forced close on `n_h` or the payment-less `n_h + 1` leaves the member's balance unchanged and the host cannot claim upstream with a secret it never received; in (b) the member's `commitment_signed` check fails, since it builds `n_h + 1` with the payment. (c): released; on a forced close the member's payment output of 50,000 sat exists on the host's commitment and is claimable by the member with the preimage |

## 20. Review checklist

1. Section 4.3: are the scripts exactly the extension's final text (CN-D11)? Can any output of the member's commitment be spent by the host before the commitment confirms?
2. Section 4.5: does any fee or anchor ever come out of the member's output, at any rate or HTLC count, apart from 6.1's one bounded exception?
3. Section 5: is each HTLC transaction's txid fixed by the signatures exchanged? Can the host obtain a second signed variant?
4. 9.3 and L9: can the member release a payment secret before the payment is irrevocably committed (BOLT 2 order, R2-M1)?
5. CN-7 to CN-9: is there any path on which one secret nonce signs twice, or a secret nonce is stored, derived or recreated?
6. Section 7.3: is every loss named in `exit.md` covered by a cap, and is any cap checked only at commit and not at release where it must be both?
7. Section 9.4: at each crash point, can the member close and answer every revoked state?
8. Section 10: can the record and ladders rebuild and sign every penalty of every revoked state, and does any copy let a thief do anything but pay the member?
9. Section 12: does any reconnection path tell the host that the member is behind before the host has committed?
10. Section 14: can any message credit a member in an INTERIM factory?
11. Section 15: is any departure missing?
