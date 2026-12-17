# A refusal lost across a reconnection: payment ids after `channel_reestablish`

**Design note, draft 1, 2026-12-17. SAFE lane (channel engine: signing and the member's checks). Documents only; no product code.** Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed: under the project rule for designs that touch signatures or money, it is reviewed before code is built on it.

**Source of the problem.** Review rev287a M-1 (pre-existing on main), review rev287b N-1 and N-2 (introduced by #287's fix round 1, which was then reverted), and D-287-2 in #287's body. This note answers D-287-2.

**Marks.** [S]: a primary source read for this draft (BOLT 2 and the designer's posts, fetched on 2026-12-17). [C]: code read, on `origin/main` `e0c39c5e` unless another commit is named (file:line, or a function in an upstream file). [M]: measured. A scratch test was run on `e0c39c5e`, and with #287's engine change (33d67716) added. A scratch prototype of the recommended rule was run as well. Neither was committed. [R]: reasoning, not yet checked by a test.

## Contents

1. Summary and recommendation
2. The problem, from the code
3. What BOLT 2, the other implementations and the designer say
4. The traces, measured on main
5. The options compared
6. The recommended rule
7. Worked message traces under the rule
8. No nonce signs two messages
9. The bound on kept refusals
10. The spec text
11. Test plan and mutant plan
12. Decisions
13. Observations outside this note's scope
14. Appendix: the prototype, as a sketch

## 1. Summary and recommendation

**The fault.** A refusal (`update_refused`, `channel.md` 7.4) takes a host add out of the update accounting outside BOLT 2's commit and revoke flow. At a reconnection, each side rewinds its view of the host's next payment id from what it alone knows:
- the host knows whether the refusal arrived;
- only the member knows that it refused.

When their views differ, the member receives an id it does not expect and fails the channel (13.3). The honest member is forced on chain. No key or coin is lost: the failure is fail-closed. Section 4 measures six shapes that fail on main, and four of them are new: a single refused add whose refusal is lost; a refused add below an accepted one; a gap in the resent updates; and the host restarting. Fix round 1 of #287 covered two shapes and broke two others (N-1, N-2).

**The cause.** The member's receive rule is exact: the id must equal `their_next_id` (`chan_engine.c:926`). Its rewind leaves refused ids out (`chan_engine.c:1387-1396`). But a refusal leaves a gap in the host's id sequence, and whether that gap survives the host's own rewind depends on a fact the member cannot see.

**Recommendation: option F, "the floor".** It changes only the member's side.
1. **R-1.** At the reconnection the member forgets every host add that no commitment it completed holds, refused ones included, as BOLT 2 says. It then expects the host's next id at its **floor**: one above the highest host id in a commitment it completed. The floor is saved with S2.
2. **R-2.** The member takes a host add whose id is at or above the id it expects next, and at most 2^48 − 1. It then expects one above that id. A lower id fails the channel, as today. The gaps a refusal leaves are allowed.
3. **R-3.** A refusal is never retransmitted, and the member keeps no record of a refused add once its `update_refused` is out. One non-verifying `commitment_signed` after a refusal is still ignored once, as crossing it (CN-8).
4. **R-4.** The host's rules are unchanged: it keeps its BOLT 2 rewind, the exact check on the member's ids, and its strict `recv_refused`.

**What the prototype showed** [M]. With R-1 to R-3 on top of #287's nonce fix, every trace in section 4 keeps both channels open and pays the next payment, with balances agreed and one completed commitment per number. The 70-refusal trace passes too. The checks hold: an add that reuses a completed id fails the channel, an add with an id of 2^48 or more fails it, and a gap is taken. The existing tests still pass: `test_channel_updates`, `test_channel_limits` and `test_channel_engine`, and the eight payment tests that involve refusals.

**Why F:**
- No new message, and no record that outlives the connection. Kept refusals are bounded at zero (section 9).
- It is CLN's own reconnect rule (the expected id is saved only when a `commitment_signed` is received), widened from "equal" to "at or above" for the one thing Gazpacho adds, the refusal gap.
- It signs nothing new and changes no signing input. Section 8 gives the proof that no nonce signs two messages.

**What it depends on.** #287's nonce fix. Without it, a refused resent add still fails the channel through a stale nonce (trace T8, section 4).

## 2. The problem, from the code

All references are [C].

- **The member takes a host add only at the exact id.** `recv_add`, `chan_engine.c:926`: `m->id != e->p.their_next_id` fails the channel. A refused add takes its id: `their_next_id++` (`:946`). It stays in the log with `refused = 1` until the next completed commitment (`drop_refused`, `:389`, called from `recv_commit`, `:995`). The refusal is not journaled: `recv_add` saves nothing.
- **The host removes a refused add at once, or holds it.**
  - In `recv_refused` (`:1193`), an add no `commitment_signed` covered leaves the host's log at once.
  - An add in the member commitment n that the host signed is rolled back, held (`held_var`, qr197 H1) and kept as refused until n is revoked.
  - A refusal for an add the host does not hold fails the channel (`:1200`).
- **At the reconnection** (`gz_che_reconnect`, `:1353`), each side forgets the updates no `commitment_signed` covered and rewinds its next id to the lowest id it forgot (`:1370-1396`):
  - **the host** forgets its own adds that it never signed. Adds it removed at a refusal are no longer in its log, so they do not lower its rewind.
  - **the member** forgets the host adds it never completed. It leaves refused ones out of its rewind, on the assumption that "the host took it out of its log at the refusal" (`:1387`).
- **The resend.** When the member lacks commitment n, the host resends, in order, its updates first signed in n, then the `commitment_signed` (`recv_reestablish`, `:1522-1543`). Adds the host removed before signing n are not resent. **They leave a gap.**

The member's assumption fails in four ways:
1. **The refusal was lost.** The host then forgot the add and offers its id again.
2. **The host restarted** after taking the refusal but before saving (nothing is saved for an unsigned add). It comes back holding the add, then forgets it.
3. **The resent updates have a gap** where a refused add sat between two accepted ones.
4. **The connection dropped between the host's rollback and its new signature.** The host then keeps the held version's accepted adds as refused and does not lower its id. The member forgets them and does lower its id.

## 3. What BOLT 2, the other implementations and the designer say

**BOLT 2** [S: `02-peer-protocol.md`, lightning/bolts master]:
- **The sender's ids:** "MUST increase the value of `id` by 1 for each successive offer". `id` "MUST NOT be reset to 0 after the update is complete".
- **The receiver:** "if the sender did not previously acknowledge the commitment of that HTLC: MUST ignore a repeated `id` value after a reconnection". "if other `id` violations occur: MAY send a `warning` and close the connection, or send an `error` and fail the channel." **A gap is therefore a violation the receiver MAY tolerate.**
- **Upon disconnection:** "MUST reverse any uncommitted updates sent by the other side (i.e. all messages beginning with `update_` for which no `commitment_signed` has been received)".
- **The rationale for retransmission:** if the commit is not acknowledged "the updates are re-sent. However, it's not insisted they be identical: they could be in a different order, involve different fees, or even be missing HTLCs which are now too old to be added."
  - So BOLT 2 already expects re-sent updates that differ from the first ones.
- **The 64-bit counter:** "it's assumed a 64-bit counter never wraps".

**Core Lightning** [C: `channeld/channeld.c`, `handle_peer_add_htlc`, master, 2026-12-17]:
- It checks `id != peer->next_their_htlc_id` and fails with `peer_failed_warn`.
- How it meets the repeated-id rule: "we only save the HTLC to the db once we have received commitment_signed ... So if we disconnect, we restart channeld which doesn't know about the HTLC, thus rexmits are fine." **The receiver's expected id after a reconnection is the one saved at the last received `commitment_signed`: R-1's floor.**
- The resend (`resend_commitment`) re-sends `SENT_ADD_COMMIT` adds with their ids.

**LDK** [C: `lightning/src/ln/channel.rs`, `remove_uncommitted_htlcs_and_mark_paused`, main]:
- `RemoteAnnounced` inbound adds ("They sent us an update_add_htlc but we never got the commitment_signed") are dropped, and `next_counterparty_htlc_id -= inbound_drop_count`. The receiver rewinds to the last committed id.
- Outbound adds are given an id only when they are sent with a `commitment_signed` (`LocalAnnounced`: "Added by us and included in a commitment_signed").

**LND** [C: `lnwallet/channel.go`, master]:
- Both update logs start their counters from the persisted commitments (`newUpdateLog(remoteCommit.LocalLogIndex, remoteCommit.LocalHtlcIndex)`, and the mirror for the remote log).
- **So an unsigned local add is forgotten and its id used again:** the host's rewind here is LND's.
- `ProcessChanSyncMsg` retransmits the signed updates from the persisted commit diff.

**No implementation has a refusal of one HTLC that keeps the channel.** In CLN a bad add fails the connection (`peer_failed_warn`). The refusal is Gazpacho's departure D18 (`channel.md` 15), so no upstream rule covers ids after a refusal. **That gap is the whole problem.**

**The designer** [S: delvingbitcoin.org/raw/1143/1, /1143/16, /1143/26, /1242/1]:
- None of the four posts specifies the leaf channel's update messages, HTLC ids, `channel_reestablish`, or a client's refusal of an HTLC.
- The only text on nonces is 1242/1's warning that reusing `R` "can leak a private key", which CN-7 already answers.

**Nothing here departs from the designer.**

## 4. The traces, measured on main

**Setup** [M]:
- The scratch test is added to `test_channel_reconnect` and runs on `e0c39c5e` alone.
- The member's in-flight cap (L4) is 15,000 sat: an add of 20,000 is refused (R), and one of 5,000 is accepted (A). k is the host's next id before the trace.
- "Lost" means that the message stays in the old connection's queue and is dropped at the reconnection.
- Every trace then has the host offer one more payment of 5,000, which the member fulfils. **PASS** means both channels stay open, the member's balance equals the base plus 5,000 on both sides, and both sides agree on the txids and numbers.

| # | Trace | Main | The failure |
|---|---|---|---|
| T1 | R(k), never signed; the refusal lost | **FAIL** | The host forgets R and offers k again. The member expects k+1 |
| T2a | R(k), A(k+1), never signed; the refusal lost | **FAIL** | As T1: the host is at k, the member at k+1 |
| T2b | The same; the refusal arrives | PASS | Both sides at k+1 |
| T3 | A(k); R(k+1) refused, and the refusal arrives before the host signs; A(k+2); `commitment_signed` n (A(k), A(k+2)) lost | **FAIL** | The resend is k, k+2. The member expects k+1 after k |
| T4 | R(k) never signed; the refusal arrives; the host restarts (nothing saved) | **FAIL** | The host comes back holding R, forgets it and offers k. The member expects k+1 |
| T5 | A(k), R(k+1), n signed; the member refuses and ignores n; the host rolls back; the connection drops before it signs n again | **FAIL** | The host keeps A and R as held, next id k+2. The member forgets A and expects k |
| T6 | R(k), A(k+1), n signed; the refusal lost (rev287a's mode 4) | **FAIL** | The resend starts at k. The member expects k+1 |
| T7a, T7b | A(k), R(k+1), never signed; the refusal lost (a) or arriving (b) (rev287b N-1's shape) | PASS, PASS | Both sides at k |
| T8 | As T6, and the member restarts before the reconnection | **FAIL** (without #287) | The ids agree, since the restart loses the refusal, but the host's new signature after the member refuses again uses a stale nonce. This is #287's own bug |
| T9 | 70 refused adds on one connection, with no commitment between them, then a reconnection | FAIL at the 64th | `recv_add` refuses a full log (`GZ_CHE_MAX_UPD` = 64). Measured on the prototype with records kept, which is main's code on this path |

**Restarts.** T4 (the host) and T8 (the member) are the restarts.

**Both orderings.** T6 and T7 are the two orderings of a refused add and an accepted one:
- the refused add above the accepted one (T7) passes on main;
- the refused add below it (T2a, T6) fails.

**Forgotten lower adds** are T7 (rev287b N-1). Fix round 1 broke it by resending refusals; main passes.

## 5. The options compared

| Option | What | T1 | T2a | T3 | T4 | T5 | T6 | T7 | T9 | New state |
|---|---|---|---|---|---|---|---|---|---|---|
| Main | exact id; refused ids left out of the rewind | ✗ | ✗ | ✗ | ✗ | ✗ | ✗ | ✓ | ✗ | — |
| (a) rev287a | the member resends kept refusals after `channel_reestablish`; the host takes one it already has as nothing | ✗ | ✗ | ✗ | ✗ | ✗ | ✓ | ✗ | ✗ | refusals kept across the reconnection |
| (b) rev287a | the member refuses a re-offer of a refused id again | ✗ | ✗ | ✗ | ✗ | ✗ | ✓ | ✓ | ✗ | refusals kept; a **different** payment at that id is refused (rev287b L-1) |
| (c) rev287a | exact id; refused ids counted in the rewind | ✓ | ✓ | ✗ | ✓ | ✗ | ✓ | ✓ | ✗ | — ; but T2b fails (the host is at k+1, the member at k) |
| FR1 (fix round 1, reverted) | (a) + (b) + the host retires the id it would offer next | ✓ | ✓ | ✗ | ✓ | ✗ | ✓ | ✗ (N-1) | ✗ (N-2: over 40 kept) | refusals kept until a later add completes |
| (d) rev287b | FR1, plus: the member forgets kept refusals at or above its new expected id, and the host keeps a high-water mark and takes a refusal in [next, high) as nothing | ✓ | ✓ | ✗ | ✓ | ✗ | ✓ | ✓ | ✗ unless capped | refusals kept; a high-water mark |
| (e) | the host states its next id in `channel_reestablish` (a new field) | ✓ | ✓ | ✗ unless gaps are allowed | ✓ | ✓ | ✓ | ✓ | ✗ | a new message field |
| (g) | refuse by disconnecting (CLN's warning), so that BOLT 2 reverses the add | ✓ | ✓ | ✗ | ✓ | ✗ | ✗ (the signed add is resent at every reconnection: a livelock) | ✓ | ✓ | — ; and the host never learns of the refusal (H1's hold is lost) |
| **F (recommended)** | R-1 to R-4 | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | one saved number, the floor |

**How the table was filled.** The Main and F columns are [M]. The other rows are [R], each derived as follows:
- **(a):** resending a refusal cannot fix T1, T2a or T4 unless the host also retires the id, which is FR1.
- **(a) and (b) on T3:** they fail it, because the gap is independent of a lost refusal.
- **T5:** fails in every row but F, because the host's id stays above the member's whatever is resent.
- **(c):** fails T2b, which main passes.
- **(e):** still meets T3's gap. Once gaps are allowed it adds nothing that the floor lacks: the member checks no money by id, and every add is checked again on its merits (7.3).

**Why not keep the exact check and fix the views.** The exact check would need the member to know the host's id sequence with its gaps. Only the host knows those gaps, and only after the member's `channel_reestablish` tells it which commitment the member holds. Both `channel_reestablish` messages are sent at once (BOLT 2: "MUST wait to receive the other node's `channel_reestablish` message before sending any other messages for that channel"). So the exact check needs a second round trip or a new message, and buys nothing for safety (section 8).

## 6. The recommended rule

These rules govern the member receiving the **host's** adds. The host receiving the member's adds keeps the exact check, since no refusal runs that way.

- **R-1. The floor and the rewind.**
  - The member keeps `their_floor`: one above the highest host add id in a commitment it completed.
  - The value is raised when the commitment is completed and saved with S2 (9.4). It never falls.
  - At `channel_reestablish` the member forgets every host update that no commitment it completed holds, refused ones included (BOLT 2: "reverse any uncommitted updates sent by the other side").
  - It then sets its expected id to `their_floor`.
- **R-2. Taking a host add.**
  - The member takes a host `update_add_htlc` when `their_next_id ≤ id ≤ 2^48 − 1`, and then sets `their_next_id = id + 1`. Any other id fails the channel (13.3).
  - Between reconnections, the host's ids therefore rise strictly. After a reconnection they start at the floor or above.
- **R-3. Refusals are not kept and not resent.**
  - The member sends `update_refused` and keeps no record of the refused add.
  - `crossed` alone marks that one `commitment_signed` which does not verify, before the next completed commitment, is the host's crossing one: it is ignored once, and no nonce is used (CN-8).
  - At a reconnection `crossed` is cleared, as today.
- **R-4. The host.** The host's rules are unchanged:
  - BOLT 2's forgetting and its rewind to the lowest forgotten id;
  - the strict `recv_refused`: a refusal for an add it does not hold fails the channel;
  - the hold of a refused version (qr197 H1);
  - the payment layer's single re-add of a forward that was forgotten at a reconnection (`pay_back_step`).

**Why R-2's rule is safe.** Two facts carry it; each depends on a single side.

**The floor never exceeds the next id an honest host sends after a reconnection** [R]. The host's adds in a commitment are every non-refused add it held when it signed. So any add signed later, or never signed, has a higher id than every add in that commitment (call this the prefix property). An honest host's first id after a reconnection is one of two kinds, and both are at or above the floor:
- an add first signed in the commitment the member lacks, which it resends;
- or a new id at or above its rewound `next_id`, which is above every id it ever signed.

**Within a connection, an honest host's ids rise strictly.** The gaps come only from adds the host removed at a refusal.

**What the member's safety rests on.** It never rested on ids:
- it signs only a commitment it built itself from its own log and verified (CN-8);
- an add's id names the add for a later `update_fulfill_htlc` or `update_fail_htlc`.

R-2 keeps ids unique among the adds the member holds:
- the adds it keeps across a reconnection are below the floor;
- the adds it takes after are at or above it, and rise strictly.

**The bound 2^48 − 1** keeps `id + 1` from wrapping (BOLT 2 "assumed a 64-bit counter never wraps"; a malicious host could send 2^64 − 1). It is far beyond any honest count.

## 7. Worked message traces under the rule

Notation: H the host, M the member. `add(i, a)` is an `update_add_htlc` with id i and amount a; `cs(n)` a `commitment_signed` for M's commitment n; `rr` a `revoke_and_ack`; `ref(i)` an `update_refused`; `re(nc)` a `channel_reestablish` with next commitment number nc and a fresh verification nonce. M's state is shown as expected id / floor. "Before" is k / k.

### 7.1 T6: the refused add below the accepted one, signed, the refusal lost

```
H → M  add(k, 20000)        M: refuses (L4), sends ref(k); expects k+1; keeps no record (R-3); crossed = 1
H → M  add(k+1, 5000)       M: takes it; expects k+2
H → M  cs(n){k, k+1}        M: does not verify (k is in it); crossed → ignored once, no nonce used (CN-8)
M → H  ref(k)               lost with the connection
-- reconnection --
H: keeps k and k+1 (signed in n); next_id k+2
M: forgets k+1 (not completed); expects the floor k (R-1); draws N_r (CN-9)
H ↔ M  re(nc = n) / re(...)
H → M  add(k, 20000), add(k+1, 5000), cs(n){k, k+1} under N_r (#287)
M: k ≥ k → refuses again, ref(k), crossed = 1; k+1 → takes it; cs(n) ignored once
H ← ref(k): k is in n, n is the latest and not revoked → rollback, hold k (H1), sign n again
            {k+1} under N_r with a fresh signing nonce
M: completes n with N_r's secret; floor k+2; S2; rr; ...
```

**Outcome** [M, prototype]: both channels open; n completed once (one S2); the next payment is paid.

**Without the floor** (main), M expects k+1 and `add(k)` fails the channel.

### 7.2 T7: the accepted add below the refused one, never signed (rev287b N-1)

```
H → M  add(k, 5000), add(k+1, 20000)     M: takes k; refuses k+1; expects k+2
M → H  ref(k+1)                          arrives (T7b) or is lost (T7a)
-- reconnection --
H: T7b: k+1 was removed at the refusal and k is forgotten → next_id k
   T7a: both are forgotten → next_id k
M: forgets k; expects the floor k
H → M  (its payment layer offers again) add(k, 5000) ...; and in T7a, the lost forward is re-added once,
       for example at k+1, and M refuses it again on its merits
```

**Outcome** [M]: PASS in both cases.

**Unlike FR1, no refusal is resent.** The host's strict `recv_refused` never sees an id it forgot, so N-1 cannot arise.

### 7.3 T3: a gap in the resend

```
H → M  add(k, 5000), add(k+1, 20000)     M: takes k, refuses k+1
H ← ref(k+1)                             k+1 never signed: removed
H → M  add(k+2, 5000), cs(n){k, k+2}     cs(n) lost
-- reconnection --  M: expects the floor k
H → M  add(k, 5000), add(k+2, 5000), cs(n){k, k+2}
M: k ≥ k → takes it, expects k+1; k+2 ≥ k+1 → takes it (the gap is allowed); completes n
```

**Outcome** [M]: PASS. On main this fails at `k+2 != k+1`.

### 7.4 T5: a rollback, then the connection drops

```
H → M  add(k, 5000), add(k+1, 20000), cs(n){k, k+1}
M: takes k, refuses k+1 (crossed); cs(n) ignored
H ← ref(k+1): rollback of n; k and k+1 held (held_var); the connection drops before H signs n again
-- reconnection --
H: k and k+1 kept as refused while n can still be completed by M (H1); next_id k+2
M: forgets k; expects the floor k
H → M  (a new payment) add(k+2, 5000)    k+2 ≥ k → taken
```

**Outcome** [M]: PASS. The payment at k is failed upstream once n is revoked: a payment not delivered, nothing lost. See O-2 in section 13.

### 7.5 Restarts

- **The host restarts (T4).** The host comes back from its last save, which does not hold R and is at `next_id = k`. It reconnects and offers k. M forgets nothing and expects the floor k. **PASS** [M].
  - A host restart can only lower the host's next id to the value at its last save.
  - That save is at or above every id it signed (the prefix property), so at or above M's floor.
- **The member restarts (T8).** M comes back from its last S2, with no record of the refusal and the floor of that S2. The host resends add(k), add(k+1) and cs(n). M refuses k again and the rollback follows as in 7.1, under N_r. **PASS** [M] with #287; it fails without #287.
  - A member restart only lowers M's expected id, to its saved floor.

### 7.6 A malicious host

- **An id at or below one the member completed** (T10, reuse): below the floor → the channel fails [M]. This is unchanged from main.
- **An id at or above 2^48** → the channel fails [M].
- **A gap** (T10, gap): taken [M]. A gap gains the host nothing:
  - the member checks each add on its merits (7.3: L1 to L10);
  - L3 counts outputs, not ids;
  - fulfils and fails name ids the member holds.
- **The same id twice within a connection:** the second is below `their_next_id` → the channel fails [R] (test T12).
- **An add the member refused, offered again after the reconnection:**
  - it is a new offer, checked again;
  - a refusal sends a new `update_refused`, and nothing is signed;
  - if the host keeps offering refused payments, it pays for its own forwards. That is a liveness cost, not a loss to the member.
- **A resent `cs(n)` that still holds an add the member refused on this connection:** ignored once. A second one fails the channel. This is unchanged from main (7.4, CN-8).

### 7.7 A malicious member

R-4 keeps the host strict, so a member gains nothing from refusals:
- **A refusal for an id the host does not hold, or for an acknowledged add** → the host fails the channel, as on main. The member gives up liveness only.
- **A false `channel_reestablish`** (claiming it lacks n after completing it, then refusing the resent add):
  - the host rolls back n and holds the first version until n is revoked (qr197 H1). It signs n again under the nonce of that `channel_reestablish`, with a fresh signing nonce.
  - the member may then hold two completed versions of n. Both are revoked by the same secret, and the host keeps the held version's state for its penalties (H1).
  - This is the existing H1 case. R-1 to R-3 change nothing in it.

## 8. No nonce signs two messages

**Claim.** In every trace above, and in any sequence of engine calls:
- every member secret verification nonce produces at most one partial signature;
- every host secret signing nonce produces exactly one.

The same holds with the roles swapped for the member's signatures on the host's commitments.

**The signer's invariants** [C: `signer/chan_sign.c`]. The engine cannot bypass them.
- **I-1.** A secret verification nonce is drawn only in `gz_sg_ch_vnonce(n)` (32 secret random bytes, the incarnation and a counter; CN-7). A new one for n replaces the slot for n. No nonce is drawn for a number at or below `own_done` (`:247`).
- **I-2.** `gz_sg_ch_complete(n)` checks that n is above `own_done` (`:426`). It then verifies the other side's partial signature against the commitment the signer builds itself, **before** `musig_partial_sign` (`:460`, then `:470`). A failed check uses no nonce.
- **I-3.** On success the signer sets `own_done = n` and wipes every nonce at or below n (`:479-484`). After a library fault past signing, the nonce is wiped as well (`:492`).
- **I-4.** `gz_sg_ch_drop_nonces` wipes every secret nonce (`:185-189`). `gz_che_reconnect` calls it before drawing the nonce for `channel_reestablish` (CN-9).
- **I-5.** `gz_sg_ch_sign_other` draws a fresh signing nonce on every call (`ch_nonce`), uses it for one partial signature and wipes it.
- **I-6.** `gz_sg_ch_rollback` is host-only (`:531`). It lowers the host signer's own count of signed member commitments so that n can be signed again. It touches no nonce. The member's CN-13 is absolute.

**Proof.**
- **The host's signing nonces.** Each partial the host sends comes from its own `sign_other` call with its own nonce (I-5). Two partials for the same n (the first version and the one after the rollback) therefore use two host nonces.
- **The member's verification nonces.** A member secret nonce signs only inside `complete` (I-2). After one success, its number is at or below `own_done`, the nonce is wiped (I-3), and no second completion of that number is possible (I-2).
- **Across a reconnection.** Every nonce is wiped before the new one is drawn (I-4). A nonce drawn after the reconnection therefore has signed nothing.
- **What R-1 to R-3 change.** They change which ids the member's engine accepts, and that it forgets refused records. Neither is a signer call. They add no call to `vnonce`, `complete`, `sign_other` or `rollback`, and change no argument to them.
- **Conclusion.** The invariants hold for any sequence the engine produces, and in particular under F.

**What depends on the engine.** Only liveness: whether the host's new signature after a refusal targets the public nonce the member holds. After a reconnection that nonce is N_r, the one from `channel_reestablish` (#287). Without #287 the member fails to verify and fails the channel (T8): it fails closed, with no nonce used.

**A rollback of the journal.** A journal rolled back without a restore cannot bring back a secret nonce, since none is ever persisted (CN-7). R-1's floor is a number in S2. A floor rolled back to an older value only lowers the member's expected id: it accepts more host ids, never fewer. Those adds are still checked on their merits, and no commitment is signed without the full check, so nothing is signed on the strength of an id.

**Measured** [M]. In every prototype trace, no member commitment number appears in two S2 saves (one completion per number). In T6 and T8, the lost first version of n never completes afterwards.

## 9. The bound on kept refusals

**Across a reconnection: zero.** R-1 forgets every refused add; this is already true on main. No refusal is resent (R-3), so nothing has to survive the connection. N-2 (more than 40 kept refusals overflowing the resend batch) cannot arise: there is no resend batch of refusals.

**Within a connection: zero after the refusal.** R-3 drops the refused add's record in the same call that sends `update_refused`. On main, the record stays until the next completed commitment. A host that keeps offering adds the member refuses, with nothing accepted in between, fills the 64-entry log and fails the channel at the 64th (T9, [M]). That is reachable with an honest host: the refusals for ENV (no chain view), L5 and L6 depend on the member's local state, which the host cannot see.

**What reads the record today, and why dropping it is equivalent** [C]:
- **`build_state` and `incl`:** a refused add is in no commitment, and neither is an absent one.
- **`count_way`, `pending_from`, `tally` and `unprotected`:** a refused add is skipped, and an absent one is not there.
- **`crossed_or_fail`:** it needs `crossed && any_refused`. On the member, `any_refused` is true exactly from a refusal until the next completed commitment, which is the window in which `crossed` is set. R-3 checks `crossed` alone on the member. The host keeps `any_refused` for its held adds.
- **The member's payment layer:** `on_add` (`pay_engine.c:281-288`), `orphans` (`:253`) and `pay_payee_step` (`pay_payee.c:195`) all treat "not found" and `info.refused` in the same branch.
- **Measured** [M]: the eight payment tests that involve refusals (payer, lock, ext, forward, hnode, guard, payee, reuse) pass unchanged on the prototype.

**The member's own ids toward the host** are unaffected: no refusal runs that way.

## 10. The spec text

These are the exact edits for the implementing PR. **Bold** marks new text; struck text is removed.

**`spec/channel.md` 7.4, third bullet ("A refusal after the host signed"), last sentence:**
- ~~A refused payment's id is never offered again, on either side, also across a reconnection (SIM-CH-20b to 20d).~~
- **(SIM-CH-20b to 20d.) A refusal binds the offer, not its id: across a reconnection the add is reversed as BOLT 2 reverses every update no `commitment_signed` covered, and the host may offer the id again, for the same payment or another (12.1).**

**`spec/channel.md` 7.4, a new fourth bullet:**

> - **A refusal and the reconnection** (D-refusal-reconnect-1; rev287a M-1, rev287b N-1, N-2; tentative). The member keeps no record of a refused add once its `update_refused` is sent, and never sends a refusal again. One `commitment_signed` that does not verify, after a refusal and before the member's next completed commitment on the same connection, is taken as crossing the refusal and ignored once (CN-8); any other fails the channel. A refusal lost with the connection needs nothing more: the host either forgot the add (BOLT 2) and offers again, or resends it with its `commitment_signed`, and the member checks it as a new offer (7.3) and refuses it again or takes it.

**`spec/channel.md` 12.1, a new paragraph after the first:**

> **Payment ids across a reconnection** (D-refusal-reconnect-1; tentative). At `channel_reestablish` the member forgets every host update that no commitment it completed holds, refused ones included (BOLT 2: "reverse any uncommitted updates sent by the other side"), and expects the host's next id at its **floor**: one above the highest host payment id in a commitment it completed, saved with S2 (9.4) and never lowered. It takes a host `update_add_htlc` whose id is at or above the id it expects next and at most 2^48 − 1, and then expects one above that id; any other id fails the channel (13.3). The gaps a refusal leaves in the host's ids are not violations (BOLT 2: on "other `id` violations" the receiver MAY fail the channel; here it does not). The host offers ids as BOLT 2 says (one more for each offer; after a reconnection from the lowest id it forgot). The member's own ids toward the host are unchanged: the host expects each next id exactly.

**`spec/channel.md` 9.4, row S2, "The member journals" column, appended:**
- **; the floor of the host's payment ids (12.1)**

**`spec/channel.md` 19, a new row after SIM-CH-20:**

> | SIM-CH-20e | A refusal and a reconnection (7.4, 12.1): the refusal lost or arriving; the refused add below or above an accepted one; never signed, signed, or in a version the host rolled back; a gap in the resent updates; either side restarting; 70 refusals on one connection; a host add reusing a completed id, above 2^48 − 1, or repeated | Both channels open and the next payment paid on both sides with its id and amount; one completed commitment per number; the refused version never completed; each malformed id fails the channel |

**`spec/messages.md` 14.8, after "It is informational for the host":**
- **It is not sent again after a reconnection (`channel.md` 7.4, 12.1): the refused add is reversed with the connection.**

## 11. Test plan and mutant plan

**Failing tests first.** Implement section 4's traces as outcome tests in `tests/channel/test_channel_reconnect.c` (`refusal_reconnect(mode)`). T1, T2a, T3, T4, T5 and T6 fail on main [M]. T8 fails on main without #287 [M]. T9 at 70 fails on main [M]. T2b and T7 pass on main and must keep passing.

**What each trace asserts:**
- no failure or stop on either side, and `agree()`;
- the member completes n exactly once (one S2 per number; in T6 and T8, the lost first version's partial does not complete);
- the next payment's id is the same on both sides, and its 5,000 sat credits the member;
- the exact balances;
- both sides can close (`can_close`);
- **T5:** the held payment stays held until n is revoked, then leaves the host's log.
- **Payment level** (`tests/payment/test_payment_forward.c`): a forward whose refusal is lost is failed upstream exactly once, with `temporary_channel_failure`, and is never paid downstream.

**New tests for the rule's limits:**
- **T10a:** reuse of a completed id → the member fails the channel.
- **T10b:** an id of 2^48 → the member fails the channel.
- **T10c:** a gap → the add is taken.
- **T11:** the member first pays the host three times, then T1 runs. The floor must not move with the member's own ids.
- **T12:** a gap, then the same id again within the connection → the member fails the channel.
- **T13:** the host receives a member add with a gap → the host fails the channel (the exact check is kept one way).

**Tests to keep.** These come from #287's reverted fix round 1 and the reviews:
- **`refusal_bogus`:** the host fails the channel on a refusal for an id it never offered or already acknowledged. It is unchanged by R-4 and should be kept.
- **`refusal_lost` and `refusal_lost_unsigned`:** they become T6, T1 and T2a above.
- **rev287b's `rxb_two_unsigned` and `rxb_many_refused`:** they become T7 and T9.

**A rule switch.** Put R-1 to R-3 behind a new channel rule (`channel_rules.h`). Take the next number nobody uses on main and on every open branch at implementation time; it is 35 on `e0c39c5e`. The off build asserts the loss: T1 fails the member's channel.

**Mutants** for `tests/node/mutants.d/chan-refusal-floor.txt`, each with the test that kills it:

| Mutant | Edit | Killed by |
|---|---|---|
| F1 | `id < their_next_id` → `<=` | every trace |
| F2 | `id < their_next_id` → `!=` (main's exact check) | T3, T2b |
| F3 | the 2^48 bound removed | T10b |
| F4 | the rewind to the floor removed (keeps `their_next_id`) | T1 |
| F5 | the rewind uses main's lowest non-refused forgotten id | T1, T2a, T6 |
| F6 | the floor raised by the member's own adds as well (the `from == them` test removed) | T11 |
| F7 | the floor not raised at completion | T10a |
| F8 | the floor set to `id` rather than `id + 1` | T10a |
| F9 | the refused record kept (R-3's drop removed) | T9 |
| F10 | `crossed_or_fail` on the member needs `any_refused` again | T6, T8, SIM-CH-20 |
| F11 | `their_next_id = id + 1` → `their_next_id++` | T12 |
| F12 | the gap rule applied on the host's side too | T13 |
| F13 | the floor not saved (left out of S2's snapshot) | T8 (the member restart) |

Run `tools/deep-checks.py lists` to check that every listed mutant still applies, and run the kill check locally on the new list. See the project memory on new mutant lists.

**Gates for the implementing PR (SAFE lane):**
- Release WERROR with gcc-13, and gcc-15;
- targeted ctest: channel, node and payment;
- gcc-13 and clang-18 ASan+UBSan builds;
- valgrind on `test_channel_reconnect`;
- the mutants above;
- the persisted-state change (D-refusal-reconnect-3) checked against `core/node/chanpart.c`'s size check at load.

## 12. Decisions

- D-refusal-reconnect-1 [CRITICAL] **A refusal lost with the connection fails an honest member's channel** (D-287-2; rev287a M-1; rev287b N-1, N-2; T1 to T6 measured on main).
  - **Position:** `channel.md` 7.4 says a refused id is never offered again. But BOLT 2 reverses uncommitted updates, and the host's rewind (LND's) offers forgotten ids again. Only the member knows it refused, and only the host knows whether the refusal arrived.
  - **Options:** (a) resend refusals; (b) refuse a re-offered id again; (c) count refused ids in an exact rewind; FR1; (d) FR1 with a high-water mark; (e) the host states its next id in `channel_reestablish`; (g) refuse by disconnecting; F, a floor with gaps allowed.
  - **Choice:** F (R-1 to R-4).
    - It is the only option that passes all ten traces [M for Main and F].
    - It needs no new message and keeps no refusal.
    - It is CLN's reconnect rule, with "at or above" for Gazpacho's refusal gaps.
    - It changes no signing input (section 8).
  - **Revisit if:** the member ever needs ids to be exact (for example an id-keyed record that outlives a reconnection), or the host ever stops rewinding.
- D-refusal-reconnect-2 [DEVIATION] **The member tolerates gaps in the host's payment ids.**
  - **Position:** BOLT 2: the sender "MUST increase the value of `id` by 1 for each successive offer". On "other `id` violations" the receiver "MAY" fail the channel. CLN and LDK fail on a gap.
  - **Options:** (a) the exact check; (b) at or above the expected id, below 2^48.
  - **Choice:** (b). The host still increments by 1 for each offer, and the gaps are the offers it removed at a refusal (D18). The member's safety does not rest on ids (section 6), and the exact check fails T3 for an honest host.
  - **Revisit if:** the host's channels must interoperate with another implementation (bLIP-56), whose receiver may fail on a gap. Gazpacho's host then must not leave gaps toward it, which it cannot meet without refusals anyway.
- D-refusal-reconnect-3 [UNCLEAR] **A new saved field (the floor) changes the engine's saved state.**
  - **Position:** `core/node/chanpart.c` checks the saved `gz_che_persist_t` by size, magic and role at load.
  - **Options:**
    - (a) a new field, with `CHE_MAGIC` bumped, and the snapshots of existing signet channels refused at load (fail closed);
    - (b) as (a), with a one-time migration at load that sets the floor to one above the highest host add id held in the saved log with `m_sig`, or 0;
    - (c) derive the floor at the reconnection from the held adds only.
  - **Choice:** (a), or (b) if the coordinator wants existing signet channels kept. (c) is not chosen: a host could reuse the id of a payment already resolved and pruned, which the member's payment layer may still hold.
  - **Revisit if:** the snapshot format gets a version or a spare field.
- D-refusal-reconnect-4 [OPTIONS] **The bound on kept refusals.**
  - **Position:** rev287b N-2. On main, 64 refusals on one connection fail the channel (T9).
  - **Options:** (a) cap the kept refusals; (b) drop them at the next completed commitment (main); (c) keep no record past the refusal.
  - **Choice:** (c). Every reader treats "absent" and "refused" alike (section 9), so the bound is zero with no information lost.
  - **Revisit if:** the UI or the payment layer ever needs the refusal's reason after the message.
- D-refusal-reconnect-5 [OPTIONS] **The host's side.**
  - **Options:** (a) unchanged (the BOLT 2 rewind, the exact check on the member's ids, the strict `recv_refused`); (b) the host never rewinds its ids, so each id is used once per channel.
  - **Choice:** (a). It is the smallest change; the strict `recv_refused` is what made N-1 visible; and (b) is not needed under R-2.
  - **Revisit if:** the payment layer's (channel, id) keys meet a collision between a forgotten add and a new one. (b) is then a host-only change that R-2 already accepts.
- D-refusal-reconnect-6 [UNCLEAR] **The id bound 2^48 − 1.**
  - **Position:** BOLT 2 assumes a 64-bit counter never wraps. It gives no bound for a malicious sender.
  - **Options:** (a) 2^64 − 2; (b) 2^48 − 1; (c) a bound on each gap.
  - **Choice:** (b). It cannot wrap, it is far above any honest count, and it is simple to test. (c) would fail an honest host after many refusals in one resend.
  - **Revisit if:** ids are ever carried in a narrower field.

## 13. Observations outside this note's scope

- **O-1 (#287).** T8 shows that the member's restart path depends on #287's nonce fix. F should land after #287, or in the same PR.
- **O-2 (pre-existing, Low, fail-safe).** When the connection drops between the host's rollback and its new signature (T5), `gz_che_reconnect` keeps every add of the held version as refused (`chan_engine.c:1378-1381`), the accepted ones included. Those payments are then failed upstream once n is revoked, although the member had accepted them. No coin is lost, and the member never completed them. It could be narrowed so that only adds actually refused are held. Left as is.
- **O-3.** The spec's "never offered again" sentence was already false on main: T7b, which passes, offers the refused id again for a new payment. Section 10 replaces the sentence.

## 14. Appendix: the prototype, as a sketch

This is the scratch change measured above, on main plus #287's engine change. It is shown for review of the design, not as the implementation: the rule switch, its comments and the spec references come with the implementing PR.

```c
/* gz_che_persist_t: one new field */
uint64_t their_floor;   /* member: one above the highest host id in a completed own commitment */

/* take_own: when commitment n is completed */
if (incl(e, u, me(e))) {
    u->m_sig = 1;
    if (u->kind == GZ_CHE_ADD && u->from == them(e) && u->id + 1 > e->p.their_floor) e->p.their_floor = u->id + 1;
}

/* recv_add: the id check, at the member at or above, below 2^48 */
if ((me(e) == GZ_CH_SIDE_MEMBER ? (m->id < e->p.their_next_id || m->id > ID_MAX) : m->id != e->p.their_next_id) || ...)
    return fail(e, out);
...
e->p.their_next_id = m->id + 1;
...
if (why) {   /* refused: sent, and no record kept */
    ... out_send(out, GZ_CHE_MSG_REFUSED) ...
    e->p.n_upd--; memset(u, 0, sizeof *u);
}

/* crossed_or_fail */
if (e->p.crossed && (me(e) == GZ_CH_SIDE_MEMBER || any_refused(e))) { ... ignored once ... }

/* gz_che_reconnect: the member's expected id is its floor */
if (me(e) == GZ_CH_SIDE_MEMBER) e->p.their_next_id = e->p.their_floor;
else if (theirs != GZ_CHE_NONE) e->p.their_next_id = theirs;
```
