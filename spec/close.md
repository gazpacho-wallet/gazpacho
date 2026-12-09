# The cooperative close: every signer signs one close

**Specification draft 1, 2026-12-09. Not itself reviewed. No code is built from it before its review.** SAFE lane (signing, transaction building, the safety rule). Built on tentative owner decisions (2026-12-07) and on decision register row 252 (the gap: `ended_how = all_signed_close` exists, nothing else does), to be compared with the owner's final answers. A marked, dated exception to the frozen proto specs, as `exit.md`'s S1 (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19): it adds a document to `spec/`, which governs the code, and is to be carried into the new set.

It specifies the **cooperative close** of a 1.0.0 factory: one transaction, signed by the host and every member together, that spends the factory's funding output and pays each member exactly its channel balance on chain and the host the rest. It replaces `exit.md` 7.2 E-1 ("the friendly close"), which named the path without messages, checks, records or tests. `PROTOCOL.md` 5 lists `close.md` among the portable documents each operation needs: a format, a state machine, acceptance rules and vectors. This is that document.

Companion changes in the same pull request: `exit.md` (E-1, 6.1, 8, open point 12), `safety-rule.md` (C7, C10, C13, the new C14, section 5, H23), `signing-round.md` (5, 10), `messages.md` (kinds 512 to 516, `round_propose`'s close profile, reasons 131 to 136), `journal.md` (the close records), `local-api.md` (the factory's `close`, its calls, attention codes and activity), `PROTOCOL.md` (the numbers).

**Marks**, as `exit.md`: **[S]** a primary source (a design post, a BIP, Bitcoin Core), **[C]** read in the imported code at the pin `50f7fa13`, **[R]** reasoning, not checked by a source or a test, **[V]** a vector owed to `tools/spec-vectors.py` section CL (computed by hand here, 11). **Requirement words** as BOLT 0 (RFC 2119). Each section ends with its rationale.

## Contents

0. The close in brief
1. Sources, and where we depart from them
2. Terms
3. The close transaction
4. Who proposes, and when
5. The member's checks (C14)
6. The messages and the signing round
7. States, restart and crash
8. After the close confirms
9. The host's side
10. Requirements on other specifications
11. Test vectors
12. Tests
13. Design decisions
14. Open points

---

## 0. The close in brief

- **One transaction, every signer.** The close spends the funding output by its key path, the MuSig2 aggregate of the host and every member, so it needs every one of them. One silent or refusing member means no close, and nothing changes: every transaction each member holds stays valid, and every unilateral path stays open (`exit.md` U-1, H-1, E-6, E-7).
- **What it pays.** Each member exactly its balance, the main output of its current commitment pair (`channel.md` 4.5: 0, or the balance raised to 330 sat), to its own `payout_script` (`exit.md` 3.4). The host the rest, less the fee and a 240-sat pay-to-anchor (P2A) output. No HTLC may be in flight.
- **Who pays the fee.** The host, from its share, at a rate it chooses at or above the factory's exit-fee rate R (term 32, default 0.1 sat/vB, register row 193). Above that, whoever wants it confirmed sooner bumps through the P2A anchor (the host also through its own output).
- **Who proposes, when.** The host only, while the factory is Live and before the end height E. A member's wallet signs on its own from the start of the move window (E_life); before that only with the person's approval, because an early close ends the service the member joined for.
- **The member's checks.** Its own rebuild; its own output exactly its balance, to its own payout script, once; no output it cannot account for; the shape, fee and size inside fixed bounds; the channel quiet; the funding unspent; the tip before E. Section 5, `safety-rule.md` C14.
- **The round.** A pause check (`close_check`, `close_answer`), then a one-tier, one-item signing round, purpose 4, on the messages of `messages.md` 7. From a member's first partial signature until the funding output is spent and buried, its channel takes no payment (C13).
- **The end.** Buried at the member's depth B, the close kills everything pre-signed on the funding output: tree, payouts, distribution transaction, commitments. The wallet records `exit_ended`, `ended_how` 6 `all_signed_close`, with the amount, and drops the factory's watches only then.
- **Under INTERIM rules** (Slice 1.5) nobody holds a balance (the zero-balance gate), so the close pays the host alone. That is the zero-balance close of Slice 1.5's S14 (section 12.2).

## 1. Sources, and where we depart from them

**The designer** (order of authority: `docs/design-2026-12/SOURCES.md` 1). Topic 1242 post 1, "Inversion of Timeout Default" [S]: an exiting client "may cooperately exit with the LSP", by **cooperative signing** ("provide a signature for transactions that puts the transaction outputs along the path to its channel to an output controlled solely by the LSP `L`, without any `nLockTime`. … Once all clients of the timeout tree have cooperatively exited, the LSP can recover the funds directly from the confirmed funding outpoint") or by **private key handover**. The client first drains its channel ("the cooperative signing or private key handover can be done as a separate step after the client has drained its funds"), and the LSP "is very incentivized to provide assisted exit" (topic 1143 post 26 [S]). For cooperative signing he warns that "the client has to persistently retain the scalars behind the `R` shares … client bugs or attempts to recover from old backups … may cause the client to reuse `R`" (1242/1 [S]). Topic 1143 posts 12 and 15 [S]: once the LSP holds every client's key, it can close "with just a simple 1-input 1-output tx with a single signature".

**The implementations, as evidence only.** The imported upstream code builds a cooperative close: `factory_build_cooperative_close` and `factory_build_cooperative_close_unsigned` [C: `src/factory.c:5003-5089`; `factory.h:1285-1304`] spend the funding output by the funding aggregate's key path, version 2, nSequence 0xFFFFFFFE, lock time the current tip (anti-fee-sniping), to outputs the caller gives, with no anchor and no check of any amount; `factory_verify_close_sig` skips its check when the funding carries a script tree [C: `src/factory.c:2928-2943`]. Upstream's ladder closes with keys it extracted from departed clients [C: `src/ladder.c:180-217`], that is by key handover. superscalar.win's exhibition shows a live 127-client close (one input, 128 outputs, one aggregate signature) and an 8-client close by rotation (its signet exhibition, Exhibits 5 and 6, as read on 2026-12-06).

**Where we depart** (each also in section 13):
- **One transaction paying balances, not drain-then-sign.** We fold the designer's two steps (drain the channel, then sign the funds to the LSP) into one transaction that pays each member its balance on chain and the host the rest, signed by all at once. It is atomic without a PTLC, the member's check is local (its own output, exactly its balance), and it needs no key handover, which Gazpacho never does (`exit.md` 1.1). The designer's per-node cooperative signing (a subtree's members sign that node's output to the host) is partial cooperation, not specified here (open point 1).
- **The nonce warning is met by not persisting nonces.** Secret nonces live in memory only and are never recreated (`signing-round.md` 8); a restart answers the round with `round_abort` reason 3 and the host starts a new attempt. A member that restored from a backup signs no close at all (C12; 5, CC-2).
- **The transaction's shape follows our tree rules, not upstream's:** version 3 (TRUC), nSequence 1, lock time 0, a P2A anchor (3).

**Rationale.** The designer's goal for the cooperative exit is that the LSP recovers its funds early and cheaply, and that a client never loses by cooperating. A single close paid at each member's balance meets both with one transaction and one check per member, and it is the shape every implementation already uses.

## 2. Terms

| Term | Meaning |
|---|---|
| **Close** | The transaction of section 3: one key-path input, the funding output; one output per member owed something; the host's output; a P2A anchor last |
| **Close check** | The host's question to every member before a close round: pause, and say whether you can sign (`close_check`, 6.1). Named by `check_id` |
| **Close round** | A signing round of purpose 4 (`messages.md` 7; `PROTOCOL.md` 10.5): one tier, one item, every participant a signer |
| **Attempt** | One close round. Attempts of one close check share its `check_id`; each has its own `host_random`, so its own `round_id` |
| **b** | The member's balance for the close: the member's main output on its current commitment pair, `channel.md` 4.5: 0 when B_m = 0, otherwise max(B_m, 330). With no HTLC pending, both commitments of the pair carry the same value |
| **Owed** | As `safety-rule.md` 5: from the member's own records. For a close, owed is b. Under the zero-balance gate (`safety-rule.md` 12) nothing is credited, so b = 0 in an INTERIM factory |
| **Paused** | The channel takes no update: no HTLC added, no fee change. Entered at `close_answer` ready (in memory) and, durably, at the member's first partial signature for a close (C13) |
| **R** | The exit-fee rate, term 32, the proposal's record 30 of the factory's creation (`terms.md` 4.4) |
| **E, E_life, E_wd, T_dl, B** | As `exit.md` 2 and 4.3 |

## 3. The close transaction

Built by every party from the same inputs, never received (C1):

| Field | Value |
|---|---|
| Version | 3 (TRUC, BIP 431) |
| Lock time | 0 |
| Input | Exactly one: the factory's funding outpoint, nSequence 0x00000001, key path of the funding output (the BIP 86 key of the MuSig2 aggregate of the participant keys in order, `safety-rule.md` C1), one 64-byte signature, the default hash type, no annex |
| Member outputs | In participant order (participant 1 first), one for each member whose amount in the proposal is above 0: that amount, to that member's `payout_script` from the factory's creation proposal (`messages.md` 7.2 record 64). A member whose amount is 0 has no output |
| Host output | At most one, after the member outputs: the host's share, to the 34-byte P2TR script the proposal names (record 68 of the close profile, 6.3). Omitted when the share is below 330 sat; the share then goes to the fee |
| Anchor | Last: a P2A output (`OP_1 0x02 0x4e73`) of 240 sat |
| Fee | ⌈rate × V / 1000⌉ sat, rate the proposal's `close_feerate` (sat/kvB), V the close's signed virtual size, exact before signing (one key-path input) |
| Host's share | funding amount − Σ member amounts − 240 − fee |

**Size.** With k pay-to-taproot outputs (members with a balance, plus the host's), V = 68 + 43·k + 13 vbytes: 51 bytes of transaction and input, 43 per P2TR output, 13 for the anchor, 17 for the witness [R; V-CL-3]. TRUC allows at most 10,000 vbytes (BIP 431 [S]), so **k ≤ 230**: at most 229 members with a balance beside the host's output, or 230 with none. A close above 10,000 vbytes MUST NOT be proposed and is refused (CC-11). A design-2 factory has at most 230 members (`safety-rule.md` C8), so the one case with no close is a 230-member factory where every member holds a balance (13, D8).

**Lock time and sequence.** Lock time 0 makes the close final at once and gives one encoding (upstream's anti-fee-sniping tip would add a field to agree on). nSequence 1 is `safety-rule.md` C8's rule for every pre-signed transaction someone other than the member can complete ("every cooperative close"); it costs nothing, since the funding output is buried before any close (CC-3).

**Who can spend what.** Every member output is the member's own key-path-only P2TR script (`exit.md` 3.4): no other key, no script path, no time lock. The close creates no shared output and nothing the host can take from a member, early or late. The anchor is anyone's, for its 240 sat only.

**Rationale.** Paying the payout script keeps one destination per factory: either the close or the end-date payouts pay it, never both, since both spend from the funding output (a payout's input exists only if the root kickoff confirmed, which the close's confirmation rules out). A restored wallet finds it by its ordinary gap-limit scan (`exit.md` 3.4). The 330-sat raise is the commitment's own (`channel.md` 4.5): the member is never paid less on the close than on its commitment. TRUC and a P2A keep the fee rules of the tree (`exit.md` 5): a fee child of at most 1,000 vbytes, one package, pinning bounded.

## 4. Who proposes, and when

**The host proposes; a member does not.** A member that wants out alone leaves alone (`exit.md` U-1) or moves (`exit.md` E-2); it has no message asking for a close of the whole factory, which would bind every other member (13, D2).

**When the host may propose** (writer). Only while all of these hold: the factory is Live (C11) and its funding output is unspent, with no tree transaction of the factory in its view or its mempools; its counted tip is below E − 6; every member's channel is quiet (no HTLC pending, every revocation exchanged, no update outstanding); and no other round touching the funding output is in progress, except an earlier close attempt of the same close check (6.5). Typically this is in the move window, from E_life, for the members that do not move, or when every member is leaving.

**When the member's wallet signs** (reader). It answers a close check, and signs, only while its own counted tip T_dl is below E (CC-3). Then:
- from E_life on, on its own, without asking the person, subject to its signing gate (below);
- before E_life, only if the person has approved a close of this factory (`local-api.md` 16.5, `POST …/close/approve`); otherwise it answers `close_answer` not ready, reason 3, and raises `close_offered`.

**The signing gate.** The close is signed with the member's factory key, so it needs the key port to hand that key to the close round (`local-api.md` 14.3). Under `member_signing = auto` the gate is always open. Under `at_join` or `when_unlocked` it is closed after the creation round; the member then answers not ready, reason 2 ("locked"), and raises `close_offered`. The person's approval with the passphrase (`POST …/close/approve`, kind A) opens a **close gate** scoped to this factory and its close rounds only, until the factory ends, the person withdraws, or the program stops.

**Honest wallets co-sign.** Under design 2 a member gives up nothing of value by co-signing a close that passes C14: it is paid b now; waiting for E would pay at least its capacity, but only because the host failed. The design relies on cooperation here (topic 1143 posts 12 and 15, topic 1242 post 1 [S]). A member wallet MUST NOT refuse a close that passes C14 from E_life on with its gate open, except at the person's explicit `close/decline`.

**Rationale.** The host carries the end date (`exit.md` 0) and the cost of not closing (H20), so it decides when; a close it never offers costs a member nothing. Signing before E_life ends the service early, which the member's terms did not promise, so that needs the person. From E the payouts are the member's exit (`exit.md` 6.1 `payout`): a close signed after E would race the member's own payouts for no gain to it.

## 5. The member's checks (C14)

These are `safety-rule.md` C14. The member (reader) runs them on `close_check` (CC-1 to CC-4, as far as no proposal is needed), on `round_propose` (all), and again on `round_all_nonces`, before it saves its exposure record and releases its partial signature (`signing-round.md` 6, step 5). Any failure: it sends nothing that signs, answers `round_abort` with the reason, and keeps its sets unchanged. Every value is computed from the member's own records and its own rebuild, never from the request.

| # | The member MUST refuse unless | Reason (`messages.md` 7.9) |
|---|---|---|
| CC-1 | The factory is Live for it (C11), its seat's factory key is of its current restore epoch (C12), and it re-derives the factory's profile from its held set (design 2 or INTERIM, `safety-rule.md` 12) and finds the one recorded at C11 (`journal.md` `tree_profile`) | 9 |
| CC-2 | The proposal's `purpose` is 4; its participants (factory and contribution keys, in order), funding outpoint, amount and script equal those of the factory's held tree exactly | 9 |
| CC-3 | Its counted tip T_dl < E; the funding output is unspent in its trusted view and buried; no transaction spending the funding output is seen in any mempool except an earlier close attempt of 6.5; no tree transaction of the factory is seen; before E_life, the person's approval is recorded | 133 (approval), 134 (time or chain) |
| CC-4 | Its channel is quiet: no HTLC pending in either direction, both commitments at the same number with every revocation exchanged, no update outstanding, the channel not failed; and it answered `close_answer` ready to this `check_id` | 132 |
| CC-5 | It rebuilt the close itself (section 3) from the proposal's amounts, `close_host_script` and `close_feerate`, the factory's held `payout_scripts`, and its held funding data; the round identifier it computes over that one item (key path, BIP 86 tweak, every participant a signer) equals the proposal's | 2 |
| CC-6 | Version 3; lock time 0; exactly one input, the funding outpoint, nSequence 1; outputs exactly as section 3, in that order, the P2A of 240 sat last | 131 |
| CC-7 | **Its own amount**: the proposal's amount at its own position equals exactly **b**, the main output of its current commitment pair (`channel.md` 4.5), read from its journal; under the zero-balance gate b = 0 (in a factory that failed the gate while holding a balance, b is the owed amount it never lowers, `safety-rule.md` 12) | 131 |
| CC-8 | **Its own output**: if b > 0, exactly one output pays its `payout_script`, with value b; if b = 0, no output pays it. No output pays any script it derives as its own except that one | 131 |
| CC-9 | **No output it cannot account for**: every non-anchor output is exactly `OP_1 0x20 <32 bytes>` and at least 330 sat; the member outputs' scripts are the held `payout_scripts` of their members, pairwise distinct; the host's script is none of them; in an INTERIM factory every member amount is 0 | 131 |
| CC-10 | **The fee**: the outputs plus the fee equal the funding amount; the fee is exactly ⌈`close_feerate` × V / 1000⌉, plus a host share below 330 when the host output is omitted; `close_feerate` is at least max(R, 100, its `min_tree_feerate`) and at most its rate ceiling (`safety-rule.md` C8 tree fee rate row) | 131 |
| CC-11 | V ≤ 10,000 vbytes | 131 |
| CC-12 | No other round touching the funding output is in progress for it (C10), except attempts of 6.5 whose member output (script and amount) is identical to this one's | 6 |
| CC-13 | Its signing gate or close gate is open for this factory | 133 |

**What it does not check.** The other members' amounts: it cannot know them, and they cannot harm it, since it is paid exactly b. The host's script and fee rate within the bounds above: the host's money. The host's share being "fair": the host's business.

**Why this is safe** (C3 to C5 with the close in the exposed set). The close pays the member exactly what it is owed, to a key only it controls: class C4(a), harmless, if it confirms. Signing it changes nothing in the held set: the tree, the payouts, the distribution transaction and the commitments stay valid while the funding output is unspent, so every exit the member had before signing, it still has (C3). While the close is unresolved the member's balance must not change, or the close would pay the old b: C13 keeps the channel paused (6.5). Once the close is buried, everything else on the funding output is dead (C4(d)). If it never confirms, the member is where it was, paused (section 7).

**Rationale.** Exactness both ways (not "at least b") catches a disagreement about the balance at once, and a host paying a member more than its balance is a host bug, which a member should not sign over. Checking every output's form and the size, though only its own output is the member's money, is what lets the member trust that the close it signs can relay: a non-standard output would leave it paused with a close that never confirms.

## 6. The messages and the signing round

### 6.1 `close_check` (512), host → member

Kind 512 of `PROTOCOL.md` 10.1's cooperative-close range. Scope: the factory's lobby scope, as the round messages.

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `funding` | 36 | Yes. The factory's funding outpoint |
| 4 | `check_id` | 32 | Yes. Fresh, random |
| 6 | `answer_due_ms` | `u32` | Yes. At most the terms' step timeout |
| 8 | `pause_ms` | `u32` | Yes. The longest the host asks the channel to stay paused before a proposal: at most 10 × the terms' step timeout |
| 240 | `sig` | 64 | Yes. Host's long-term key |

Member: verifies the signature and that `funding` is a factory it is Live in; runs CC-1, CC-3, CC-4 (except the `close_answer` it is about to send), CC-13 and the approval part of CC-3; computes b. If they pass, it stops sending and accepting channel updates on that channel (paused, in memory), then answers ready. Otherwise it answers not ready with the first failing reason. A second `close_check` with a new `check_id` replaces the first while no close round of the first has a partial signature of this member out (otherwise 6.5 rules).

### 6.2 `close_answer` (514), member → host

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `check_id` | 32 | Yes |
| 4 | `ready` | `u8` | Yes. 1 ready (paused), 0 not ready |
| 6 | `reason` | `u16` | When not ready: 1 a payment in flight or an update outstanding; 2 locked (signing gate closed); 3 not approved before E_life, or declined by the person; 4 restored (no current-epoch key, C12); 5 a tree transaction or a spend of the funding seen; 6 too late (T_dl ≥ E); 7 another round in progress |
| 8 | `balance_sat` | `u64` | When ready: b as the member computes it. Not binding: it lets the host see a disagreement before the round; the member's check is CC-7 |
| 240 | `sig` | 64 | Yes. Contribution key |

Not ready ends nothing: the member stays unpaused and nothing is saved. The host learns who blocks the close.

### 6.3 `round_propose` (64) with purpose 4: the close profile

`messages.md` 7.2's records, with these rules for purpose 4:

| Type | Field | Purpose 4 |
|---|---|---|
| 2 | `round_id` | Required: `messages.md` 7.1 over one item (index 0, `spent` the funding outpoint, the close's sighash, mode 0, `mode_data` the BIP 86 tweak, every participant a signer), `purpose` 4, `n_tiers` 1, `tier_sizes` [1] |
| 4 | `check_id` | Required: the close check the member answered ready to |
| 6 | `purpose` | 4 |
| 8, 10 | `terms_version`, `terms_digest` | Required: the factory's frozen values, unchanged since creation |
| 12, 14, 16 | `funding`, `funding_amount`, `funding_script` | Required: equal to the held tree's (CC-2) |
| 20 | `participants` | Required: equal to the held tree's list (CC-2). Bindings verify as at creation |
| 22 | `tier_sizes` | Required: [1] |
| 46, 48, 50 | `host_random`, `nonces_due_ms`, `sigs_due_ms` | Required, as 7.2 |
| 66 | `close_amounts` | Required: `u64` per member, participant order, the host excluded: exactly participants − 1 values |
| 68 | `close_host_script` | Required: 34 bytes, `OP_1 0x20 <32 bytes>`. Present also when the host's output is omitted (then unused) |
| 70 | `close_feerate` | Required: `u64`, sat/kvB |
| 240 | `sig` | Required: host's long-term key |

Every other record of 7.2 (18 `funding_tx`, 24 to 44, 64 `payout_scripts`) MUST be absent under purpose 4; a member refuses a purpose-4 proposal carrying one (reason 9). The payout scripts are the factory's, held since creation; they are not sent again. Records 66, 68 and 70 are even: a member that does not understand them refuses.

### 6.4 The round

`signing-round.md` 6 and 7, with one tier and one item:
1. **Pause.** The host sends `close_check` to every member and waits for every `close_answer` ready, up to `answer_due_ms`. Any not ready, or silent: it sends `close_cancel` (6.6) and stops; no proposal.
2. **Propose.** The host saves its close plan (`journal.md` `close_plan`) and sends each member `round_propose` with purpose 4.
3. **Check, nonces.** Each member runs C14, saves `round_started` and `round_proposal` (rule S1), makes one fresh secret nonce in memory (`signing-round.md` 8), sends `round_nonces`.
4. **Distribute, sign.** On `round_all_nonces` the member runs C14 again, then saves in one batch its exposure record (purpose 4, `journal.md`) and the `round_partial_sigs` bytes, and only then sends them. **From this batch on, its channel is paused durably** (C13).
5. **Result.** The host verifies each partial signature, combines, verifies the final signature against the close's bytes, saves it, and sends `round_tier_result` (one final) and then `round_complete` to every member. It broadcasts the close at once; it does not wait for any member.
6. **Hold.** Each member verifies the final signature against the close it built, saves it (`round_signed`, and `close_status` held), and broadcasts the close itself (section 8). No `round_ack` is sent for purpose 4: nothing waits on it.

### 6.5 A failed attempt, and the next

Before any partial signature was released: the attempt fails as any round (`round_abort` reason 4 or the step's own); members Aborted; the host either proposes a new attempt under the same `check_id` (members still paused) or sends `close_cancel`.

After some partial signature was released: a member that released its own is **Unfinished** (`signing-round.md` 7), and the close of that attempt stays in its exposed set: the host, or anyone holding every partial signature, may still complete it. The member stays paused (C13). The host MAY propose a new attempt under the same `check_id`; the member signs it only if its own output, script and amount, is identical to the Unfinished attempt's (CC-12): then whichever attempt confirms pays it b. The host's output, fee rate and anchor may differ (for example a higher fee), and so may other members' amounts only if theirs are identical too, which each of them checks for itself. A member whose b would differ (it cannot, while paused) refuses with reason 6.

**Rationale.** This is creation's H11 rule turned around: a creation retry must move to a new outpoint, because an old tree on the same outpoint could pay differently; a close retry must stay on the same outpoint and pay the member the same, because an old close on that outpoint may still confirm.

### 6.6 `close_cancel` (516), host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `check_id` | 32 | Yes |
| 4 | `reason` | `u16` | Yes. 1 a member not ready or silent; 2 a member refused the proposal; 3 the host withdrew; 4 a deadline passed |
| 240 | `sig` | 64 | Yes. Host's long-term key |

A member with no partial signature out under that `check_id` unpauses and resumes payments. A member with one out stays paused (C13): a cancel is the host's word, not a proof that the attempt can never complete. A member also unpauses by itself when `pause_ms` passes with no proposal, or the round ends Aborted.

### 6.7 Reasons

New `round_abort` reasons, operation-specific (`PROTOCOL.md` 10.6), the close's: **131** the close's shape, amounts or fee fail C14 (CC-6 to CC-11); **132** the channel is not quiet (CC-4); **133** not approved, or the gate is closed (CC-3, CC-13); **134** too late, or the funding is spent or a tree transaction is seen (CC-3); **135** reserved; **136** reserved. Reasons 2, 6 and 9 keep their meanings.

## 7. States, restart and crash

**Member, per close attempt** (the round's states of `signing-round.md` 7, then the close's own):

| State | Meaning | Leaves on |
|---|---|---|
| Paused (in memory) | Answered ready | Proposal → Checking; `close_cancel`, `pause_ms` passed, a restart → unpaused |
| Checking, Nonces sent | As `signing-round.md` 7 | Partial signature saved and sent → Signed; any failure → Aborted (unpaused) |
| Signed | Partial signature out; exposure saved; durably paused | Valid result → Held; step timeout, `round_abort` → Unfinished |
| Unfinished | Result missing | Valid result → Held; another attempt's close buried → Closed; the funding spent otherwise and buried → Dead; the unfinished deadline → 7.1 |
| Held | Holds the fully signed close | Broadcast at once and at every tip; buried → Closed; the funding spent otherwise and buried → Dead |
| Closed | The close is buried at depth B | Terminal: `exit_ended`, `ended_how` 6 `all_signed_close` |
| Dead | Something else spent the funding output and is buried (the root kickoff, another attempt) | Records kept, not consulted; the pause on this close ends; the factory continues by whatever spent the funding (`exit.md` U-2, or another attempt's Closed) |

### 7.1 A close left Unfinished

The unfinished deadline (the member's condition, `safety-rule.md` 4.1 rule 5) raises `round_unfinished` (`exit.md` 6.1). **Under design 2 the wallet does not leave alone automatically for it** (a change to `exit.md` 6.1's row, 13, D9): it raises `close_unfinished` and offers the person a choice, as for `host_silent`: leave now at a fee (`exit.md` U-1), or wait. Waiting costs nothing: the close, if it ever confirms, pays b; the payouts from E pay at least the capacity; the channel stays paused, so b cannot grow. It keeps asking for the result (`round_status_request`) at every reconnect, and a later result is accepted. Under INTERIM rules (nothing owed) it waits.

### 7.2 Restart and crash, member

Every step's durable effect comes from the journal batch named; nothing else is assumed to survive.

| Crash after | On restart |
|---|---|
| `close_answer` ready, before a proposal | Unpaused (the pause was in memory); answers the host's next check afresh. A proposal arriving later is checked against the then-current b: a change makes CC-7 fail, nothing is signed |
| `round_started` saved, nonce sent or not | Secret nonce gone: the attempt is answered only with `round_abort` reason 3 (`messages.md` 7.2); Aborted; unpaused |
| The exposure-and-partials batch confirmed, before or after the send | Signed: durably paused; resends the saved `round_partial_sigs` bytes after `hello`, then `round_status_request` (rule S3) |
| The result received, before `round_signed` confirmed | Signed or Unfinished: asks again; the host's saved result comes back |
| `round_signed` and `close_status` held saved | Held: broadcasts the close at start, rearms the watches of section 8 |
| A broadcast, before confirmation | Held: rebroadcasts at every tip |
| Burial, before `exit_ended` saved | The watch engine finds the funding output spent by the held close, buried: writes `exit_ended` (8) |

### 7.3 Restart and crash, host

| Crash after | On restart |
|---|---|
| `close_check` sent, before `close_plan` | Nothing saved: sends `close_cancel` for that `check_id` to every member, or a new check |
| `close_plan` saved, before any partial signature collected | Its own secret nonce is gone (memory only), so that attempt can never complete: a new attempt under the same `check_id`, with the same member amounts (H23) |
| Some partial signatures collected | The same: a new attempt with identical member outputs, so each member's CC-12 passes; members with partial signatures out sign it |
| The final signature saved | Sends the saved `round_tier_result` and `round_complete` to every member again, and broadcasts the close |
| A broadcast | Rebroadcasts at every tip; bumps by its own output or the anchor as it chooses |

**Rationale.** Secret nonces are never saved, by `signing-round.md` 8 and in answer to the designer's warning about reused `R` after a backup (1242/1 [S]). So a crash before the partial signature always ends that attempt; the identical-output rule of 6.5 lets the next attempt finish the job without any member risking two different closes.

## 8. After the close confirms

**Broadcasting and fees.** The host broadcasts first (6.4 step 5); every member that holds the close broadcasts it too, at once and at every new tip until it is buried, to every right-network server (`exit.md` 6.2). The fee is the host's, already in the close at `close_feerate` ≥ R. A server that refuses the close alone at that rate gets it as a one-parent-one-child package with the anchor-only child (`exit.md` 5.2), which a member sends; a member pays a further fee from its own coins only at the person's request (`local-api.md` 16.4, speed-up). The host, which benefits most, bumps by its own output or the anchor.

**What is watched, and until when.** From its first partial signature, the member watches the funding output for its spender (already armed since Live, `exit.md` 8), the close's txid (every attempt it signed), and, unchanged, everything it watched before: its path, the channel output, its penalty duty (at least once per watch interval, `exit.md` O-1), and from E the payouts (`exit.md` 6.4). Seen spending the funding output, the close is class S6 (`exit.md` 8): recorded, nothing to sweep.

**At burial** (the close at depth B in the trusted view, `exit.md` 4.6): no transaction pre-signed on the funding output can confirm any more. The root kickoff, every tree transaction, every payout, the distribution transaction and every commitment of the factory spend the funding output or descend from it [R]. The member, in one batch:
- writes `close_status` buried and `exit_ended` with `ended_how` 6 `all_signed_close` and its amount (b, or 0 when it had no output);
- marks the channel closed (no further commitment, no revocation, no update);
- drops every watch of the factory but the payout script's own output, which the on-chain wallet now owns;
- removes the factory's records from the bundle (`storage-encryption.md` 8.7), so the watcher stops;
- tells the tower nothing new; the factory's blobs simply never match again (`watchtower.md`).
The penalty records and the held tree stay in the journal, not consulted.

**Not before burial.** Until then every duty stays, including after a reorganisation removed the close. A close not buried by E is overtaken by the member's own 6.4 at E (the distribution transaction or the payouts), unchanged: whichever confirms, the member receives at least b (13, D12).

**Rationale.** Burial is the one point at which the funding output's spend is treated as final everywhere else in Gazpacho (`exit.md` 4.6); a watcher that stopped at the first confirmation would drop the penalty duty while a reorganisation could still bring the tree back.

## 9. The host's side

**H23. The cooperative close** (proposed, a host rule; `safety-rule.md` 10). The host's software:
1. proposes only as section 4 allows, and only after every member answered ready to the same `check_id`;
2. takes each member's amount from its own record of that member's current commitment pair, `channel.md` 4.5, saved in `close_plan` before the proposal; every attempt of one close check uses the same member amounts;
3. stops forwarding to and from every paused channel from its `close_check` until `close_cancel` or the close's end;
4. chooses `close_feerate` ≥ R (default R, the owner's 0.1 sat/vB rule) and a fresh host script from its wallet's receive chain through the single allocator (`exit.md` 3.4, as `exit_destination`);
5. broadcasts the close as soon as it holds the final signature, sends the result to every member, and keeps the close confirming (H7's fee reserve covers its anchor child);
6. after a failure with partial signatures out, retries only with identical member outputs (6.5), or stops; it MUST NOT resume payments on a channel whose member has a partial signature out on an unresolved close;
7. treats a close not buried by E as lost to the payouts (H20): it starts its close checks early enough to bury the close before E, and starts H6's forcing for any member that would not sign.

**Rationale.** H6 says the host forces "if m has not moved, left or co-signed a close": this is the close it means. A host that fails H23 hurts its own liveness, never a member's money: C14 is the member's protection.

## 10. Requirements on other specifications

Made in this pull request:

| Document | Change |
|---|---|
| `exit.md` | E-1 points here; 6.1's `round_unfinished` row under design 2 for a close (7.1); S6 names the close; open point 12 points here and to open point 1 below |
| `safety-rule.md` | C14 (section 5); C7's one-tree rule bound to creation rounds; C10's exception for close attempts (6.5); C13 restated (the pause); section 5's close row; H23 (9) |
| `signing-round.md` | 5 and 10: the close's tier and completion point here |
| `messages.md` | Kinds 512, 514, 516; `round_propose`'s close profile (6.3); reasons 131 to 136 |
| `journal.md` | `close_plan`, `close_status`, `close_approval`; `exposure` and `round_signed` for purpose 4 |
| `local-api.md` | The factory's `close` object and `closing` state; `GET …/close`, `POST …/close/approve`, `…/close/decline`; the host's `POST …/close/preview` and `POST …/close`; attention `close_offered`, `close_unfinished`; activity `close_signed`, `close_confirmed` |
| `PROTOCOL.md` | 10.1 kinds 512 to 516; 10.5 purpose 4 specified (draft); 10.6 reasons 131 to 136; 5's row |

Not made here, owed: the vectors of section 11 in `tools/spec-vectors.py` section CL; the program switches of 12.2.

## 11. Test vectors

Computed by hand [R]; owed to `tools/spec-vectors.py` section CL [V], which wins over this text when it disagrees.

**V-CL-1. A design-2 close, T1-4, R = 100 sat/kvB.** Funding 804,835 (`exit.md` X13). Balances: m1 B_m = 30,000; m2 12,345; m3 0; m4 200. So b = 30,000, 12,345, 0, 330 (raised). `close_amounts` = [30,000, 12,345, 0, 330]; `close_feerate` 100.
- Outputs: m1 30,000; m2 12,345; m4 330; host 761,894; P2A 240. k = 4, V = 68 + 172 + 13 = 253 vbytes; fee ⌈25.3⌉ = 26.
- Sum: 30,000 + 12,345 + 330 + 761,894 + 240 + 26 = 804,835.
- Unsigned bytes, txid and sighash: owed (they need the vector's keys and scripts).

**V-CL-2. The zero-balance close (INTERIM, Slice 1.5's S14).** Every b = 0. Outputs: host F − 253, P2A 240. k = 1, V = 124, fee 13 at 100 sat/kvB. With Slice 1.5's run-1 funding of 82,811: host 82,558.

**V-CL-3. Size.** V = 68 + 43·k + 13. k = 230: 9,971 vbytes, accepted. k = 231: 10,014, refused (CC-11). So 229 members with a balance and the host's output, or 230 members and no host output, fit; 230 members with a balance and a host share above 330 do not.

**V-CL-4. Refusals**, each on V-CL-1 with one change, as m1 (except where named), each refused with the reason shown and nothing signed:
| Change | Reason |
|---|---|
| m1's amount 29,999, or 30,001 | 131 |
| m4's amount 200 (not raised), as m4 | 131 |
| m1's output to another script; a second output to m1's script; the host's script equal to m2's payout script | 131 |
| No anchor; anchor 330; anchor not last | 131 |
| Version 2; lock time E; lock time 1; nSequence 0xFFFFFFFE; a second input | 131 |
| `close_feerate` 99 with R = 100; or above the member's ceiling | 131 |
| A fee one satoshi off its rule (with the host output adjusted to keep the sum) | 131 |
| 230 member outputs and a host output | 131 |
| An HTLC pending on m1's channel | 132 |
| T_dl = E; the root kickoff in a mempool | 134 |
| Before E_life with no approval; gate closed | 133 |
| Record 18 `funding_tx` present | 9 |
| A second attempt with m1's amount changed while m1's first is Unfinished | 6 |

**V-CL-5. The raise.** m4 at B_m = 200 is paid 330; the host's output is 130 sat less than with m4 at 200, as on m4's commitment (`channel.md` 4.5's `topup`).

## 12. Tests

Every test asserts outcomes: amounts to the satoshi in each payout script and in the host's output, txids, who can spend what; and an independent chain ledger (`tools/chain-ledger.py`) accounts every satoshi of the funding.

### 12.1 Unit and simulator

| # | Test | Passes when |
|---|---|---|
| T-CL-1 | The honest close, V-CL-1 | Each member's payout script holds exactly b (30,000; 12,345; none; 330); the host 761,894; fee 26; anchor 240; the members' `exit_ended` is 6 with those amounts; the root kickoff, a payout and the distribution transaction are each refused by the node as spending a spent output |
| T-CL-2 | Every row of V-CL-4 | The reason shown; no partial signature; the exposure set unchanged; after `close_cancel` the channel pays again and the balance is unchanged |
| T-CL-3 | A member silent at `close_check` | No proposal; `close_cancel`; every channel unpaused; balances unchanged; that member leaves alone afterwards (U-1) and gets its balance |
| T-CL-4 | A member silent after the nonces (no partial out) | Others Aborted and unpaused; nothing exposed |
| T-CL-5 | A member silent after others' partial signatures | Those members Unfinished and paused; a payment to them is refused; the host's second attempt with identical member outputs is signed by them and confirms: each paid exactly b; a second attempt with one of their amounts changed is refused (reason 6) |
| T-CL-6 | The host withholds the result, all partials collected, then broadcasts late | The members' outcome is exactly b; if one left alone in between, the root kickoff and the close race and the member ends with at least b either way |
| T-CL-7 | The host never broadcasts a close the members hold | A member broadcasts it; buried; each paid exactly b |
| T-CL-8 | Crash at every row of 7.2 and 7.3 | Each restart as the table says; at the end every member paid exactly b, or nothing signed and nothing changed |
| T-CL-9 | The close unconfirmed at E (design 2) | Members publish the distribution transaction at E; whichever confirms, each member ends with at least b (exactly b by the close; 201,142 or 201,143 by the distribution, `exit.md` X12) |
| T-CL-10 | A reorganisation of depth B − 1 removing the close | Watches still armed and the penalty duty kept throughout; the close mined again; at depth B the watches drop and `exit_ended` is written once |
| T-CL-11 | A restored member | Answers not ready, reason 4; no close; the host falls back to H6 |
| T-CL-12 | `at_join` member, gate closed | Not ready, reason 2; `close_offered`; after `close/approve` with the passphrase it signs the next check |
| T-CL-13 | Before E_life | Without approval: not ready, reason 3; with it: signed and paid exactly b |
| T-CL-14 | A revoked host commitment offered after the close is buried | The node refuses it (its tree is dead); the member's ledger is unchanged |
| T-CL-15 | 229 members with balances and the host (k = 230) | Proposed, signed and relayed: V = 9,971 |
| T-CL-16 | INTERIM factory, a member amount 1 | Refused (131); with all amounts 0 the close pays the host F − 253 |

Mutants of the changed lines once code exists: each CC check removed or off by one (amount ±1, 329 for 330, V ≤ 10,001, rate ≥ R − 1, nSequence, lock time, output order), the pause not entered or lifted early, the identical-output rule of 6.5 dropped. Each must make a test above fail.

### 12.2 S14: the zero-balance close on regtest (Slice 1.5)

Register row 252 calls it S14 and recommends it as its own piece after Slice 1.5's graduation, before Slice 2's signet (option (b); owner to choose). Host + 3 on T1, regtest, two nodes as two operators (Slice 1.5 harness), every party its own process:
1. Lobby, round, funding buried; every party Live. Nobody is owed anything (zero-balance gate).
2. The host's `POST …/close/preview` shows each member 0, the host F − 253, fee 13, anchor 240. Members are past E_life (short T1 life), or the person approved (`close/approve`).
3. The host's `POST …/close`: `close_check`, every `close_answer` ready, one attempt. Check: each member's rebuilt round identifier equals the host's; the close's txid is the same at every party.
4. The close is mined. Check: one input, the funding outpoint; outputs the host's F − 253 and the P2A 240; V = 124; fee 13.
5. At depth B: every member shows `ended`, `ended_how = all_signed_close`, amount 0, nothing lost; the host shows the same with F − 253. The node refuses the root kickoff from any member's held tree (input spent).
6. Ledger: F = host + 13 + 240, every satoshi; nothing else spends the funding output.

Variants, each with its switch (P6-style, test builds only): **S14b** a member killed before `close_answer` (no proposal, all unpaused, no transaction); **S14c** a member killed after the others' partial signatures (`--test-close-stop-after-partials`): others Unfinished, the restarted member signs the second attempt with identical outputs, which confirms; **S14d** the host withholds the result (`--test-close-withhold`), then broadcasts after 12 blocks: members record S6 and end as step 5; **S14e** a member's `close_answer` refused for an amount off by one (`--test-close-amount-delta 1`): reason 131, nothing signed. Design-2 counterpart **RD2-14** (`DESIGN-2-BUILD.md` 4.2): T1-4 with m1 at 30,000 after one payment: m1's payout script exactly 30,000, the host's output exactly as V-CL-1's rule.

Regtest: about 2 minutes. 

### 12.3 Signet milestone `s14`

For `tools/signet-milestones.py` and `docs/runbooks/slice-1.5-signet.md`: host + 3 on T1, the steps of S14, one run, after S12 has shown which servers take a 0.1 sat/vB TRUC transaction alone (else the close goes as a package with the anchor-only child, which a member sends). Cost: the funding's own fee plus 13 + 240 ≈ 270 sat, every other satoshi back to the host's wallet in the close; capital ≈ 100,000 sat for about one hour (funding buried, then the close and B). Logged in the funds record like every signet run, with every coin recovered by the close itself. Passes when the close's txid, outputs and amounts equal the preview's and every member ends `all_signed_close`.

## 13. Design decisions

- `[DEVIATION] D1 One close paying balances, not drain-then-sign — designer 1242/1: the client drains its channel, then signs the path's outputs "to an output controlled solely by the LSP", or hands over its key; 1143/26: assisted exit by PTLC and key handover — options: (a) one all-signed close paying each member its balance on chain; (b) drain over Lightning, then sign everything to the host; (c) key handover — (a): atomic without a PTLC, a local exact check per member, no key handover (exit.md 1.1), and the shape upstream and superscalar.win already run — revisit with rotation (M4) and partial cooperation (open point 1).`
- `[OPTIONS] D2 Who proposes — designer: the LSP offers, the client initiates its own assisted exit — options: host only; a member's request message — host only: the close binds every member, a member already has leave-alone and moving — revisit if the interface needs "close this factory now" for a host's whole group.`
- `[OPTIONS] D3 When a member signs — exit.md E-1 said "before host_force_by", no member rule — options: any time Live; only in the move window; from E_life on its own, before only with the person's approval — the last: an early close ends promised service, a late one races the member's own payouts; refuse from E — revisit with the owner's view of early closes.`
- `[OPTIONS] D4 The amount — safety-rule.md 5: "the balance" — options: exactly b; at least b — exactly b, with channel.md 4.5's raise to 330: catches every disagreement; the member never gets less than on its commitment — revisit never.`
- `[OPTIONS] D5 The member's destination — exit.md E-1: "a script its own software derived" — options: the factory's payout_script; a fresh script named in the close — the payout script: one destination per factory, already scanned for after a restore, never paid twice — revisit with an outside address (ux-decisions).`
- `[OPTIONS] D6 Fees and the anchor — register row 115 recommended the host's own output as the bump handle and a P2A only when the host has no share; row 193: R is the floor, above it whoever has an interest pays through the anchor — options: P2A always; host output only — P2A always (240 sat of the host's): one shape, and a member can push a close it holds without the host — revisit if the 240 sat or the P2A's fingerprint matters.`
- `[DEVIATION] D7 The close's shape against upstream — upstream: version 2, nSequence 0xFFFFFFFE, lock time the tip, no anchor, any outputs — options: as upstream; version 3, nSequence 1, lock time 0, P2A — ours: safety-rule.md C8's nSequence rule names every cooperative close; TRUC and P2A as the tree; lock time 0 is one encoding — revisit never.`
- `[UNCLEAR] D8 TRUC's 10,000-vbyte limit at 230 members — C8 allows 230 members; the close then fits only if at most 229 hold a balance — options: refuse that close (fail closed); lower the design-2 member limit to 229; a version-2 close above the limit — refuse, and keep 230: rare, and the host's fallbacks (forcing, E) stay — revisit if hosts run 230-member factories.`
- `[DEVIATION] D9 An Unfinished close under design 2 — exit.md 6.1: round_unfinished means leave alone — options: leave alone; offer leave-or-wait — offer: waiting costs nothing (the close pays b, the payouts at least the capacity, the channel is paused so b cannot grow), leaving costs fees — revisit never.`
- `[OPTIONS] D10 Payments in flight — safety-rule.md C9 allows a close with a payment that stays claimable — options: allow; none in flight — none: no HTLC output in the close, nothing to claim afterwards, the check is one line — revisit if closes stall on busy channels.`
- `[UNCLEAR] D11 A restored member blocks every close — C12: a restored node never derives an old epoch's key — options: accept; a recovery close (purpose 6) — accept (fail closed): the host forces that member out (CH-21, H6) and the rest wait for E or move — revisit with the recovery procedure (C12).`
- `[OPTIONS] D12 A signed close unconfirmed at E — exit.md 6.1: the payout trigger fires whatever the balance — options: keep it; hold the payouts while a signed close is in a mempool — keep it: both pay at least b, and the payouts are what makes a late host lose (H20) — revisit never.`
- `[OPTIONS] D13 The signing gate — local-api.md 14.3: under at_join the factory key is out of reach after creation — options: sign closes only under auto; a per-factory close gate opened by the person's approval with the passphrase — the close gate — revisit with the owner's signing-mode decision.`
- `[OPTIONS] D14 A failed close keeps the member paused — signing-round.md 10: the channel stays paused until the funding output is spent or the round resolved — options: resume after the host's cancel; stay paused while the member's partial signature is out — stay paused (fail closed): the host may hold every partial signature; a retry with identical outputs (6.5) or E releases it — revisit if a proof that an attempt cannot complete is ever designed.`

## 14. Open points

| # | Point | Owner | Recommendation |
|---|---|---|---|
| 1 | Partial cooperation: a close of a subtree's output when some members are absent (designer 1242/1's per-node cooperative signing; register row 134; `exit.md` open point 12) | Owner; M4 | Specify with rotation (M4): on our key-path subtree outputs it needs the root kickoff on chain first |
| 2 | Which slice: S14 in Slice 1.5, its own piece after Slice 1.5, or Slice 3 (register row 252) | Owner | Its own piece after Slice 1.5, before Slice 2's signet (row 252 option (b)) |
| 3 | The vectors of section 11 in `tools/spec-vectors.py` section CL, with keys, bytes, txids and sighashes | This spec | With the code |
| 4 | Combined close-and-fund (the old funding output into a new factory's): `exit.md` E-3 | M4 | With rotation |
| 5 | The member's own deadline for answering `close_check` while the app is closed: today a close happens only with the app running | Owner | Accept for 1.0.0; the host's fallback is H6 |
