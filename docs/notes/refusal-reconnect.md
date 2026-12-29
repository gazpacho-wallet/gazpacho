# Refusals that cross a signature or a reconnection: payment ids and held versions

**Design note, draft 2, 2026-12-17; built 2026-12-28, see "As built". SAFE lane (channel engine: signing and the member's checks).** The draft below was written as a document only, before the code. Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Under the project rule for designs that touch signatures or money, it is reviewed before code is built on it.

**As built, 2026-12-28 (rule 38, `REFUSE_OPEN`; `channel.md` 7.4, 12.1, D28, D29, CN-D19, CN-D20).** The rule built is smaller than this draft and saves nothing new. What differs:

| This draft | Built | Why |
|---|---|---|
| H-1, the member's count | the same, in the byte `crossed` that is saved already | |
| H-2, a list of four held versions, of several numbers, saved | versions of **one** number only: their payments keep their marks (`held_var`), and the first version's transaction id and state are saved as before | With H-3 and H-4 as built, an honest member can refuse nothing in a second number; at most 4 versions of one number, since each refusal removes one of at most 4 payments and none is added |
| H-3, sign again at once, then a flush | the same: while a version is held the host has something to sign, at most twice | |
| H-4, no new offer until n is completed | no new offer until n is **revoked** | An offer in n + 1 could be refused while n is live: a second number |
| R-1, a saved floor in a new field | the floor, kept in the member's `their_next_id` | No saved field, so a channel saved before the rule loads as it is; its next id is taken back to the lowest one in no completed commitment at the next connection. A rewind from the log alone was tried first and is not enough: after a gap and a restart of the host it lies above the host's id (random histories, seed 1979) |
| R-2, a gap taken | the same | |
| R-3, no record of a refused payment | the same | |
| not seen here | an update that a version of n may lack or still hold is **not irrevocable for the host** until n is revoked | Found while building: a member that pays while its refusal crosses is paid twice if the host forwards on n + 1 (it publishes the first version of n, which lacks its payment); the mirror, a payment the member failed, is failed upstream while the first version still pays it. Both exist without rule 38 |

The tests: `tests/channel/test_channel_refusals.c` (the four paths, each also broken at every message and every action; the off build shows each loss), `signer/tests/test_refusal_histories.c` (random histories), `tests/node/mutants.d/channel-refusals.txt`. The sections below are the design as reviewed on 2026-12-17.

**What each side holds, path by path.** H is the host, M the member, n the member's next commitment, R(k) a payment M refuses, A(k) one it takes. "Before" is the code without rule 38.

| Path | At the fault | Before | With the rule |
|---|---|---|---|
| (a) a second refused version before the first is revoked | H holds n v1 with R(k), took it back, signed n v2 or n + 1 with R(k + 1); M holds n − 1, unrevoked, and has refused both | `recv_refused` finds a held version live and fails | In n: v2 is taken back like v1. In n + 1: not reachable, H offered nothing before n was revoked |
| (b) a refusal lost, the id offered again | H forgets R(k) and offers id k again; M kept k as used and expects k + 1 | `recv_add` fails on the id | M's floor is still k or below |
| (c) H takes a version back, then the connection drops | H had offered A(k), R(k + 1) and got the refusal; its next id is k + 2; M rewinds to k or k + 1 | `recv_add` fails on the gap | A gap is taken |
| (d) the commitment sent again no longer verifies | M refuses again, or for the first time, a payment in the version sent again; its one allowance is spent or cleared | `crossed_or_fail` fails | One allowance for each refusal since the last completed commitment |
| (d), overtaken | H signed n v1, then took M's own commitment and revoked; M refused v1 but took the revocation, and the refusal is lost. M's n now holds M's own updates, v1 does not | H sends v1 again; it can never verify, and M fails, also when M would now take the payment | `channel_reestablish` shows it: M holds H's later revocation and lacks the earlier commitment. H takes v1 back as at a refusal, sends its updates again and signs n as the log stands (found by the random histories, seed 458) |

BOLT 2 has no refusal: a receiver that will not carry an update fails it back after committing it, or fails the channel. Its rules used here: updates no `commitment_signed` covered are reversed at a reconnection; `commitment_signed` and `revoke_and_ack` are sent again in their first order; a commitment may be published until it is revoked.

**Source of the problem.** Review rev287a M-1 (pre-existing on main), review rev287b N-1 and N-2 (introduced by #287's fix round 1, which was then reverted), and D-287-2 in #287's body: the reconnection fault, answered by option F. Reviews rev291a M-1 and rev291b M-1, M-2 of draft 1: a second refusal of a signed version fails an honest channel, and draft 1 claimed more than F gives. Draft 2 adds the fix for that fault (part B) and scopes every claim.

**What changed from draft 1** (rev291a ACK with M-1, L-1 to L-4; rev291b NACK on M-2, with M-1 and L-1 to L-4):
- the claim "F keeps every honest channel open" is withdrawn. F alone fixes the ids across a reconnection; with two refusals of one signed batch, or two refused payments one after the other, the channel still fails, on main and under F (sections 1, 4, 12; rev291b M-2);
- part B, the fix for that fault as rev291b gives it: the member's `crossed` becomes a count, and the host keeps several held versions up to a small limit, failing the channel beyond it. Draft 2 attacks it (section 9) and adds three host rules the attack shows it needs: re-sign at once after a rollback, a flush that revokes the held number, and no new offer while a rollback is unanswered (rev291a M-1, rev291b M-1);
- the premise of `channel.md` 7.4, "a host that limits itself correctly never meets a refusal", is corrected (rev291b L-1);
- the departures go into `channel.md` 15 and 16 (rev291a L-1);
- the migration floor is main's own rewind on the snapshot, never below an honest floor (rev291a L-2);
- the test plan puts the failing traces first and adds X2, X3, the two-refusal reconnection, the host restart with a delivered refusal and the member crash at S2 (rev291a L-3, rev291b section 2);
- citations moved to `origin/main` `9d67a820` (rev291b L-3; `chan_engine.c` is unchanged since `e0c39c5e`, the payment lines moved); the T3 cap caveat (rev291a L-4); the `count_way` argument (rev291b L-4);
- section 14 is the build plan: one PR, part B and F as two commits.

**Marks.** [S]: a primary source read for this draft (BOLT 2 and the designer's posts, fetched on 2026-12-17). [C]: code read, on `origin/main` `9d67a820` unless another commit is named (file:line, or a function in an upstream file). [M]: measured, on a scratch test not committed: by the author of draft 1 on `e0c39c5e`, with and without #287's engine change (33d67716) and with a prototype of F; by rev291a on `e0c39c5e` + #287 + F; by rev291b on `9d67a820`. The measurer is named where it matters. [R]: reasoning, not yet checked by a test; each [R] has a test in section 11.

## Contents

1. Summary and recommendation
2. The problem, from the code
3. What BOLT 2, the other implementations and the designer say
4. The traces, measured
5. The options compared
6. The recommended rules
7. Worked message traces under the rules
8. No nonce signs two messages
9. Attacking the fix
10. The spec text
11. Test plan and mutant plan
12. Decisions
13. Observations outside this note's scope
14. The build plan
15. Appendix: the prototype of F, as a sketch

## 1. Summary and recommendation

A refusal (`update_refused`, `channel.md` 7.4) is Gazpacho's own message (D18): the member declines a host add, and the host takes it back outside BOLT 2's commit and revoke flow. Two faults follow from that, in the same code. Both are fail-closed: the honest member's channel fails and it is forced on chain; no key or coin is lost.

**Fault A: payment ids across a reconnection.** At a reconnection each side rewinds its view of the host's next payment id from what it alone knows: the host knows whether the refusal arrived; only the member knows it refused. When the views differ, the member meets an id it does not expect and fails the channel (13.3). Six shapes fail on main (section 4): a refusal lost; a refused add below an accepted one; a gap in the resent updates; the host restarting; the connection dropping between the host's rollback and its new signature; 64 refusals on one connection.

**Fault B: one held version** (rev291a M-1, rev291b M-1; pre-existing). Almost every refusal crosses the host's `commitment_signed`, because the host commits right after each add (`chanpart.c` calls `pay_commit_all` after every message). The host then rolls that version back and holds it until the member revokes its number (qr197 H1). `channel.md` 7.4 allows **one** held version: a refusal of another signed version before that number is revoked fails the channel (`recv_refused`, `chan_engine.c:1205-1207`). Revoking needs two more completed rounds. So the channel fails when:
- **X2:** two adds of one signed batch are refused (the host rolls back at the first refusal and signs again with the second add still in), measured failing on both sides on `9d67a820` by rev291b and on the host on `e0c39c5e` + #287 by rev291a, and under F;
- **X3:** two payments are refused one after the other, with no completed round between, measured by rev291b; main's own `sim_ch_20c` asserts this failure as intended.

Refusals are reachable with an honest host: ENV (the member has no chain view yet), L5 (no counting copy yet), L6 and L7 (the member's budget and fee estimate) follow the member's local state, which the host cannot see. So X3 is a likely shape right after a member starts. The spec's premise that a correct host never meets a refusal (7.4) is false, and both faults were designed under it.

**Recommendation: part B, then F, built together.**
- **Part B, the hold** (section 6.1; rev291b's fix, with three rules section 9's attack needs):
  - **H-1.** The member's `crossed` becomes a count of its refusals since its last completed commitment. A `commitment_signed` that does not verify is ignored while the count is above zero, and uses it up; any other fails the channel.
  - **H-2.** The host keeps up to four held versions (number, txid, state), and the refused payments of every one of them, until each version's number is revoked. A refusal that would need a fifth fails the channel, everything kept (today's rule at one, raised to four).
  - **H-3.** After a rollback the host signs the number again at once, even with nothing else pending. While a held version is live and nothing is pending, it also signs the next number, so that the member revokes the held one (the flush).
  - **H-4.** After a rollback the host offers no new add until the member has completed that number.
  - **H-5** (the node; liveness only). The node commits after reading every waiting message, not after each one.
- **F, the floor** (section 6.2; draft 1's rule, R-3 changed by H-1):
  - **R-1.** At the reconnection the member forgets every host add that no commitment it completed holds, refused ones included, and expects the host's next id at its floor: one above the highest host id in a commitment it completed, saved with S2.
  - **R-2.** It takes a host add whose id is at or above the id it expects next and at most 2^48 − 1, then expects one above that id.
  - **R-3.** It keeps no record of a refused add once its `update_refused` is out, and never resends a refusal.
  - **R-4.** The host's id rules are unchanged.

**What is claimed, and what is not.**
- **F alone** [M]: every trace of section 4 with **one** refused signed version per number passes (T1 to T9, X3' the host restart). Rev291a measured 1 failure in 578 checks on F, and that one is X2. With two refused adds in one resent batch (X2r: T6 with R(k), A(k+1), R(k+2)), F fails like main (rev291b M-2).
- **F with part B** [R, tests in section 11]: every traced honest shape keeps both channels open, X2, X3, X2r and a run of refused payments included, **unless more than four versions are held at once**. Under H-3 and H-4 an honest pair reaches five only when at least five adds of one batch are refused and their refusals reach the host one by one, each after another re-sign (section 9.3). Then the channel fails closed, as one refused version too many does on main today.
- **Nothing here is a loss of money or keys on main.** Both faults cost a forced exit. Part B and F change no signing input (section 8).

**Why this shape:**
- no new message (rev291b weighed a message telling the host the member has sent every refusal for a version, and chose against it: the host cannot know how many refusals are in flight without one, and X3 fails with a single refusal per batch anyway);
- no record that outlives the connection on the member's side; on the host's, at most four versions;
- F is CLN's reconnect rule, widened from "equal" to "at or above" for the refusal gap;
- a held version uses no nonce of the member's (H-1 ignores; CN-8), and every host version has its own signing nonce (I-5).

**What it depends on.** #287's nonce fix: without it, a refused resent add still fails the channel through a stale nonce (T8).

## 2. The problem, from the code

All references are [C], `origin/main` `9d67a820`.

### 2.1 Fault A: ids

- **The member takes a host add only at the exact id.** `recv_add`, `chan_engine.c:926`: `m->id != e->p.their_next_id` fails the channel. A refused add takes its id: `their_next_id++` (`:946`). It stays in the log with `refused = 1` until the next completed commitment (`drop_refused`, `:389`, called from `recv_commit`, `:995`). The refusal is not journaled: `recv_add` saves nothing.
- **The host removes a refused add at once, or holds it.**
  - In `recv_refused` (`:1193`), an add no `commitment_signed` covered leaves the host's log at once.
  - An add in the member commitment n that the host signed is rolled back, held (`held_var`, qr197 H1) and kept as refused until n is revoked.
  - A refusal for an add the host does not hold fails the channel (`:1200`).
- **At the reconnection** (`gz_che_reconnect`, `:1353`), each side forgets the updates no `commitment_signed` covered and rewinds its next id to the lowest id it forgot (`:1370-1396`):
  - **the host** forgets its own adds that it never signed. Adds it removed at a refusal are no longer in its log, so they do not lower its rewind.
  - **the member** forgets the host adds it never completed. It leaves refused ones out of its rewind, on the assumption that "the host took it out of its log at the refusal" (`:1387`).
- **The resend.** When the member lacks commitment n, the host resends, in order, its updates first signed in n, then the `commitment_signed` (`recv_reestablish`). Adds the host removed before signing n are not resent. **They leave a gap.**

The member's assumption fails in four ways:
1. **The refusal was lost.** The host then forgot the add and offers its id again.
2. **The host restarted** after taking the refusal but before saving (nothing is saved for an unsigned add). It comes back holding the add, then forgets it.
3. **The resent updates have a gap** where a refused add sat between two accepted ones.
4. **The connection dropped between the host's rollback and its new signature.** The host then keeps the held version's accepted adds as refused and does not lower its id. The member forgets them and does lower its id.

### 2.2 Fault B: one held version

- **The member ignores one crossing signature.** A refusal sets `crossed = 1` (`:952`). A `commitment_signed` that does not verify is ignored when `crossed && any_refused` (`crossed_or_fail`, `:965-974`), which clears `crossed`; a second one fails the channel. A completed commitment and a reconnection clear it (`:994`, `:1397`).
- **The host holds one version.** In `recv_refused`, a refused add that is `o_sig` in the latest unanswered member commitment n makes the host roll back its signer (`gz_sg_ch_rollback`), keep that version as `held_n`, `held_state`, `held_txid` (saved with S1), mark that version's adds `held_var`, after clearing every earlier mark (`:1214-1220`), and return to n − 1. **"One version held at a time"**: while `held_live` (n not yet revoked), a refusal of another signed version fails the channel (`:1205-1207`).
- **Nothing re-signs n after a rollback by itself.** `gz_che_commit` signs only when `gz_che_pending` finds an update not yet signed (`:547-553`, `:696-697`). So after a rollback with nothing else pending, n stays unsigned until the next update, and the held number stays unrevoked: the held payment stays held (not failed upstream) until two more rounds complete (`sim_ch_20d` needs one more payment for it).
- **The node commits after every message** (`chanpart.c`, `pay_commit_all` at `:2144`, `:2365`, `:2522`). After the first refusal of a batch, the host signs n again before the next refusal of the same batch is read: that is X2.
- **Nothing outside the engine reads `held_txid` or `held_state`** (rev291b L-2). What protects money today is only that a held payment is not failed upstream until its number is revoked.

## 3. What BOLT 2, the other implementations and the designer say

**BOLT 2** [S: `02-peer-protocol.md`, lightning/bolts master, fetched 2026-12-17]:
- **The sender's ids:** "MUST increase the value of `id` by 1 for each successive offer". `id` "MUST NOT be reset to 0 after the update is complete".
- **The receiver:** "if the sender did not previously acknowledge the commitment of that HTLC: MUST ignore a repeated `id` value after a reconnection". "if other `id` violations occur: MAY send a `warning` and close the connection, or send an `error` and fail the channel." **A gap is therefore a violation the receiver MAY tolerate.**
- **Upon disconnection:** "MUST reverse any uncommitted updates sent by the other side (i.e. all messages beginning with `update_` for which no `commitment_signed` has been received)".
- **The rationale for retransmission:** if the commit is not acknowledged "the updates are re-sent. However, it's not insisted they be identical: they could be in a different order, involve different fees, or even be missing HTLCs which are now too old to be added."
- **The 64-bit counter:** "it's assumed a 64-bit counter never wraps".
- **`commitment_signed` without updates** (for H-3): a sending node "MUST NOT send a `commitment_signed` message that does not include any updates", and "MAY send a `commitment_signed` message that doesn't change the commitment transaction aside from the new revocation number". The re-sign after a rollback follows an `update_refused`, an update; the flush round after it has none (D27, section 10).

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

**No implementation has a refusal of one HTLC that keeps the channel,** and so none holds several signed versions of one number. In CLN a bad add fails the connection (`peer_failed_warn`). Upstream SuperScalar's `channel_rollback_htlc` takes back one offer [C, cited in 7.4]. The refusal is Gazpacho's departure D18 (`channel.md` 15), so no upstream rule covers ids or held versions after a refusal. **That gap is the whole problem.**

**The designer** [S: delvingbitcoin.org/raw/1143/1, /1143/16, /1143/26, /1242/1]:
- None of the four posts specifies the leaf channel's update messages, HTLC ids, `channel_reestablish`, or a client's refusal of an HTLC.
- The only text on nonces is 1242/1's warning that reusing `R` "can leak a private key", which CN-7 already answers.

**Nothing here departs from the designer.** The departures are from BOLT 2 (D26, D27).

## 4. The traces, measured

**Setup** [M]:
- The scratch test is added to `test_channel_reconnect` (rev291b: `test_channel_updates`).
- In draft 1's runs the member's in-flight cap (L4) is 15,000 sat: an add of 20,000 is refused (R), and one of 5,000 is accepted (A). In rev291b's, L4 is 60,000 with 50,000 committed. k is the host's next id before the trace.
- "Lost" means that the message stays in the old connection's queue and is dropped at the reconnection.
- Every trace then has the host offer one more payment of 5,000, which the member fulfils. **PASS** means both channels stay open, the member's balance equals the base plus 5,000 on both sides, and both sides agree on the txids and numbers.

### 4.1 Fault A

| # | Trace | Main | F alone | The failure on main |
|---|---|---|---|---|
| T1 | R(k), never signed; the refusal lost | **FAIL** | PASS | The host forgets R and offers k again. The member expects k+1 |
| T2a | R(k), A(k+1), never signed; the refusal lost | **FAIL** | PASS | As T1: the host is at k, the member at k+1 |
| T2b | The same; the refusal arrives | PASS | PASS | Both sides at k+1 |
| T3 | A(k); R(k+1) refused, and the refusal arrives before the host signs; A(k+2); `commitment_signed` n (A(k), A(k+2)) lost | **FAIL** | PASS (the reconnection; see the note below) | The resend is k, k+2. The member expects k+1 after k |
| T4 | R(k) never signed; the refusal arrives; the host restarts (nothing saved) | **FAIL** | PASS | The host comes back holding R, forgets it and offers k. The member expects k+1 |
| T5 | A(k), R(k+1), n signed; the member refuses and ignores n; the host rolls back; the connection drops before it signs n again | **FAIL** | PASS | The host keeps A and R as held, next id k+2. The member forgets A and expects k |
| T6 | R(k), A(k+1), n signed; the refusal lost (rev287a's mode 4) | **FAIL** | PASS | The resend starts at k. The member expects k+1 |
| T7a, T7b | A(k), R(k+1), never signed; the refusal lost (a) or arriving (b) (rev287b N-1's shape) | PASS, PASS | PASS, PASS | Both sides at k |
| T8 | As T6, and the member restarts before the reconnection | **FAIL** (without #287) | PASS (with #287) | The ids agree, since the restart loses the refusal, but the host's new signature after the member refuses again uses a stale nonce. This is #287's own bug |
| T9 | 70 refused adds on one connection, with no commitment between them, then a reconnection | FAIL at the 64th | PASS | `recv_add` refuses a full log (`GZ_CHE_MAX_UPD` = 64) |
| X3' | T6, then the host restarts before the reconnection (rev291a's X3) | **FAIL** | PASS | As T6 |
| X4 | The member crashes at its S2 batch for n, restarts at n − 1, and the host resends (rev291a) | PASS | PASS | — |
| X5 | A refused add, then a new add on the same connection, then a reconnection (rev291a) | PASS | PASS | — |

**T3 and the cap** (rev291a L-4). T3 "PASS" means the reconnection with the gap is taken and n completes. In rev291a's run the extra payment afterwards was refused by its own 60,000 cap, not by F; in draft 1's run, with the 15,000 cap and nothing else in flight, it was paid. The implementing test sets the cap so that the extra payment fits, and asserts it paid.

### 4.2 Fault B

| # | Trace | Main | F alone | The failure |
|---|---|---|---|---|
| X2 | R(k), A(k+1), R(k+2), then `cs(n)` v1 {k, k+1, k+2}; both refusals arrive | **FAIL**, both sides (rev291b on `9d67a820`; the host side by rev291a on `e0c39c5e` + #287) | **FAIL** (rev291a) | The host gets `ref(k)`, rolls back and signs n again (v2 {k+1, k+2}) before it reads `ref(k+2)`. Then k+2 is `o_sig` in v2 while v1 is held: "one version held at a time" fails the host. The member, its `crossed` used up by v1, fails at v2 |
| X3 | add(k), `cs(n)`, refused; then add(k+1), `cs(n)`, refused; no completed round between | **FAIL**, the host (rev291b) | FAIL [R]: F changes no host rule | The second refused version of n while the first is held. Main's `sim_ch_20c` asserts this outcome |
| X2r | T6 with R(k), A(k+1), R(k+2) in the resent batch (rev291b M-2) | **FAIL** [R] | **FAIL** [R] | After the reconnection the resend is X2 |

**What this means for draft 1's claim.** Draft 1 said F keeps both channels open "in every trace in section 4". That holds for section 4.1 only. Every shape of 4.2 fails under F too. Part B is what 4.2 needs.

## 5. The options compared

### 5.1 Fault A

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

**No row of this table passes X2 or X3.** They are fault B, which no id rule touches.

**Why not keep the exact check and fix the views.** The exact check would need the member to know the host's id sequence with its gaps. Only the host knows those gaps, and only after the member's `channel_reestablish` tells it which commitment the member holds. Both `channel_reestablish` messages are sent at once (BOLT 2: "MUST wait to receive the other node's `channel_reestablish` message before sending any other messages for that channel"). So the exact check needs a second round trip or a new message, and buys nothing for safety (section 8).

### 5.2 Fault B

| Option | What | X2 | X3 | A run of refused payments | New state | Weakness |
|---|---|---|---|---|---|---|
| Main | one held version; a second fails the channel | ✗ | ✗ | ✗ | — | 7.4's premise |
| (h1) rev291a (a) | the host signs again after a refusal only once the member's queue has drained | ✗ when the refusals arrive apart | ✗ | ✗ | — | timing only; X3 has one refusal per batch |
| (h2) rev291a (b), rev291b (b) | a new member message: "every refusal for this version is sent" | ✓ | ✗ alone | ✗ alone | a message | a new message, and X3 still needs several holds |
| (h3) rev291a (c) | a refusal of an add first signed in the held version is a second hold of the same n | ✓ | ✗ | ✗ | — | covers only X2 |
| (h4) rev291b (a) | the member's count, and several held versions up to a limit | ✓ | ✓ up to the limit | ✗ at the 5th refused payment in a row (section 9.3) | a hold list | the limit is reached by an honest run |
| **B (recommended)** | (h4), plus H-3 (re-sign and flush), H-4 (no new offer while a rollback is unanswered) and H-5 | ✓ | ✓ | ✓ (at most two holds) | a hold list of four | five refusals of one batch arriving one by one (9.3) |

All of fault B's rows are [R] except Main's X2 and X3 columns [M].

## 6. The recommended rules

### 6.1 Part B: the hold

- **H-1. The member's count** (rev291b fix 1).
  - The member keeps `crossed` as a count: one more for each `update_refused` it sends, saturating at 255. It is cleared at a completed commitment and at a reconnection, as the flag is today.
  - A `commitment_signed` that does not verify is ignored while `crossed > 0`, and lowers it by one; no nonce is used (CN-8, I-2). With `crossed = 0`, one that does not verify fails the channel (13.3).
  - Under F, `any_refused` is no longer part of the test on the member (R-3 keeps no refused record).
- **H-2. Several held versions** (rev291b fix 2).
  - The host keeps a **hold list** of up to `GZ_CHE_MAX_HELD` = 4 entries, each the number, txid and state of a member commitment it signed and took back. It replaces `held_n`, `held_state` and `held_txid`. It is saved with the rollback's S1, as `held_n` is today.
  - A refusal of an add that is `o_sig` in the latest unanswered member commitment n rolls that version back (as today) and adds it to the list. Its adds are marked `held_var` **without clearing earlier marks**: the payments of every held version stay held.
  - An entry is live until the member revokes its number (`other_revoked ≥ n`; revocations are sequential, so a revocation of the highest held number frees every entry). A held payment stays in the log, in no new commitment, and is not failed upstream while any entry holding it is live.
  - A rollback that would need a fifth live entry fails the channel, with everything kept (fail closed): today's "one version held at a time", raised from one to four.
  - Several entries may share a number n (X2: v1 and v2 of n). The member can complete at most one version of a number with its one verification nonce (I-2), and each version is in the list until n is revoked.
- **H-3. Re-sign and flush.**
  - After a rollback of n the host signs n again at once, even when nothing else is pending. The commitment then differs from n − 1 only by its number when the refused add was the only change. This is BOLT 2's "MAY send a `commitment_signed` message that doesn't change the commitment transaction aside from the new revocation number", after the update `update_refused`.
  - While an entry of the hold list is live, the host is not waiting for a revocation and nothing is pending, it signs the member's next commitment anyway (the flush). At most two flush rounds revoke every live entry. BOLT 2 says a sender "MUST NOT send a `commitment_signed` message that does not include any updates": this is departure D27.
  - Without H-3, a held payment on an idle channel stays held, not failed upstream, until two more payments complete, and X3 repeated accumulates versions of one number without end.
- **H-4. No new offer while a rollback is unanswered.**
  - After a rollback of n the host sends no new `update_add_htlc` until the member's `revoke_and_ack` for n − 1 (n completed). `gz_che_add` returns a new `GZ_CHE_E_BUSY`; the payment layer keeps the payment and offers it at its next step (it is neither failed upstream nor lost).
  - The versions of n are then bounded by the host adds already offered before the first rollback, at most `GZ_CHE_MAX_EACH_WAY` = 12 (`count_way` counts every non-refused host add not yet removed).
  - Without H-4, a stream of payments the member refuses (ENV) can put each new add into the next re-sign of n, so that each refusal makes another version of n (section 9.3).
- **H-5. The node reads before it commits** (liveness only).
  - `chanpart.c` runs `pay_commit_all` once it has passed every message waiting from that peer to the engine, not after each message. The refusals of one batch are sent back to back, so they normally reach the host's engine before its re-sign, and X2 then makes one held version instead of two.
  - It is not a safety rule: H-2's limit holds whatever the timing.
- **What does not change.** The host's strict `recv_refused` (a refusal for an add it does not hold, or one acknowledged, fails the channel); the rollback in the signer (I-6); the member's CN-13; the hold's purpose (qr197 H1).

### 6.2 F: the floor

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
  - The count of H-1 alone decides whether a `commitment_signed` that does not verify is ignored (draft 1's "ignored once" becomes "ignored while the count lasts").
  - At a reconnection the count is cleared, as today.
- **R-4. The host's id rules.** Unchanged:
  - BOLT 2's forgetting and its rewind to the lowest forgotten id;
  - the strict `recv_refused`;
  - the payment layer's single re-add of a forward that was forgotten at a reconnection (`pay_back_step`).

**Why R-2's rule is safe.** Two facts carry it; each depends on a single side.

**The floor never exceeds the next id an honest host sends after a reconnection** [R]. The host's adds in a commitment are every non-refused add it held when it signed. So any add signed later, or never signed, has a higher id than every add in that commitment (call this the prefix property). An honest host's first id after a reconnection is one of two kinds, and both are at or above the floor:
- an add first signed in the commitment the member lacks, which it resends;
- or a new id at or above its rewound `next_id`, which is above every id it ever signed.

Part B keeps the prefix property: a held add is in no new commitment, and its id is below every later one.

**Within a connection, an honest host's ids rise strictly.** The gaps come only from adds the host removed at a refusal.

**What the member's safety rests on.** It never rested on ids:
- it signs only a commitment it built itself from its own log and verified (CN-8);
- an add's id names the add for a later `update_fulfill_htlc` or `update_fail_htlc`.

R-2 keeps ids unique among the adds the member holds:
- the adds it keeps across a reconnection are below the floor;
- the adds it takes after are at or above it, and rise strictly.

**The bound 2^48 − 1** keeps `id + 1` from wrapping (BOLT 2 "assumed a 64-bit counter never wraps"; a malicious host could send 2^64 − 1). It is far beyond any honest count.

## 7. Worked message traces under the rules

Notation: H the host, M the member. `add(i, a)` is an `update_add_htlc` with id i and amount a; `cs(n)` a `commitment_signed` for M's commitment n, `v1`, `v2` its versions; `rr` a `revoke_and_ack`; `ref(i)` an `update_refused`; `re(nc)` a `channel_reestablish` with next commitment number nc and a fresh verification nonce. M's state is shown as expected id / floor / count. "Before" is k / k / 0. H's hold list is shown as `held{...}`.

### 7.1 X2: two refusals in one signed batch

```
H → M  add(k, 20000), add(k+1, 5000), add(k+2, 20000), cs(n) v1 {k, k+1, k+2}
M: refuses k (count 1), takes k+1, refuses k+2 (count 2); v1 does not verify → ignored (count 1)
M → H  ref(k), ref(k+2)
H ← ref(k): k o_sig in v1 → rollback; held{n:v1}; k+1, k+2 marked held_var; H-3: re-sign
            (H-5: the node reads ref(k+2) first when both are waiting; then v2 = {k+1} and the
             next line does not happen)
H → M  cs(n) v2 {k+1, k+2}                      (when ref(k+2) was not yet read)
H ← ref(k+2): k+2 o_sig in v2 → rollback; held{n:v1, n:v2}; marks kept; H-3: re-sign
H → M  cs(n) v3 {k+1}
M: v2 does not verify → ignored (count 0); v3 verifies → completes n (one S2), rr(n−1)
H ← rr(n−1): H-4 lifted; H-3 flush: nothing pending, entries live → sign n+1 (no update)
M: completes n+1, rr(n) → H: every entry of n freed; k and k+2 failed upstream once
```

**Outcome** [R]: both channels open; n and n+1 completed once each; k+1 paid when fulfilled; k and k+2 failed upstream exactly once, after n is revoked. On main the host fails at `ref(k+2)` and the member at v2 [M].

### 7.2 X3 repeated: every payment refused (ENV at a member start)

```
H → M  add(a), cs(n) v1 {a}        M: refuses (count 1); ignores v1 (count 0)
H ← ref(a): rollback; held{n:v1}; H-3: re-sign n
H → M  cs(n) v2 {}                  M: completes n (equal to n−1 but for its number); rr(n−1)
H: H-4 lifted. A new payment b:
H → M  add(b), cs(n+1) v1 {b}      M: refuses, ignores
H ← ref(b): rollback; held{n:v1, n+1:v1}; re-sign n+1 {}
M: completes n+1; rr(n) → held{n+1:v1}; a failed upstream once
H: flush n+2 {} → M completes; rr(n+1) → held{}; b failed upstream once
```

**Outcome** [R]: the list never holds more than two entries, however long the run. Each refused payment is failed upstream once, within two rounds. On main the host fails at `ref(b)` [M, `sim_ch_20c`].

### 7.3 X2r: two refusals in the resent batch (F with part B)

```
H → M  add(k, 20000), add(k+1, 5000), add(k+2, 20000), cs(n) v1      M: refuses k, k+2 (count 2); ignores v1 (1)
M → H  ref(k), ref(k+2)      lost with the connection
-- reconnection --
H: keeps k, k+1, k+2 (signed in v1); next_id k+3
M: forgets k+1 (R-1), count 0; expects the floor k; draws N_r (CN-9)
H → M  add(k), add(k+1), add(k+2), cs(n) v1 under N_r (#287)
M: refuses k and k+2 again (count 2), takes k+1; v1 ignored (count 1)
H ← ref(k), ref(k+2): as 7.1
```

**Outcome** [R]: as 7.1. Under F alone the host fails at the second refusal (rev291b M-2).

### 7.4 T6: the refused add below the accepted one, signed, the refusal lost

```
H → M  add(k, 20000)        M: refuses (L4), sends ref(k); expects k+1; keeps no record (R-3); count 1
H → M  add(k+1, 5000)       M: takes it; expects k+2
H → M  cs(n){k, k+1}        M: does not verify (k is in it); count 1 → ignored (count 0), no nonce used (CN-8)
M → H  ref(k)               lost with the connection
-- reconnection --
H: keeps k and k+1 (signed in n); next_id k+2
M: forgets k+1 (not completed); expects the floor k (R-1); draws N_r (CN-9)
H ↔ M  re(nc = n) / re(...)
H → M  add(k, 20000), add(k+1, 5000), cs(n){k, k+1} under N_r (#287)
M: k ≥ k → refuses again, ref(k), count 1; k+1 → takes it; cs(n) ignored (count 0)
H ← ref(k): k is in n, n is the latest and not revoked → rollback, held{n}, sign n again
            {k+1} under N_r with a fresh signing nonce
M: completes n with N_r's secret; floor k+2; S2; rr; ...
```

**Outcome** [M, prototype of F]: both channels open; n completed once (one S2); the next payment is paid. Without the floor (main), M expects k+1 and `add(k)` fails the channel.

### 7.5 T7: the accepted add below the refused one, never signed (rev287b N-1)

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

**Outcome** [M]: PASS in both cases. Unlike FR1, no refusal is resent: the host's strict `recv_refused` never sees an id it forgot, so N-1 cannot arise.

### 7.6 T3: a gap in the resend

```
H → M  add(k, 5000), add(k+1, 20000)     M: takes k, refuses k+1
H ← ref(k+1)                             k+1 never signed: removed
H → M  add(k+2, 5000), cs(n){k, k+2}     cs(n) lost
-- reconnection --  M: expects the floor k
H → M  add(k, 5000), add(k+2, 5000), cs(n){k, k+2}
M: k ≥ k → takes it, expects k+1; k+2 ≥ k+1 → takes it (the gap is allowed); completes n
```

**Outcome** [M]: PASS. On main this fails at `k+2 != k+1`.

### 7.7 T5: a rollback, then the connection drops

```
H → M  add(k, 5000), add(k+1, 20000), cs(n){k, k+1}
M: takes k, refuses k+1 (count 1); cs(n) ignored (count 0)
H ← ref(k+1): rollback of n; k and k+1 held (held_var); the connection drops before H signs n again
-- reconnection --
H: k and k+1 kept as refused while n can still be completed by M (H1); next_id k+2
M: forgets k; expects the floor k
H: H-3 signs n again (nothing pending); M completes it; the flush revokes n
H → M  (a new payment) add(k+2, 5000)    k+2 ≥ k → taken
```

**Outcome** [M for F; the flush R]: PASS. The payment at k is failed upstream once n is revoked: a payment not delivered, nothing lost. See O-2 in section 13.

### 7.8 Restarts

- **The host restarts (T4).** The host comes back from its last save, which does not hold R and is at `next_id = k`. It reconnects and offers k. M forgets nothing and expects the floor k. **PASS** [M].
  - A host restart can only lower the host's next id to the value at its last save.
  - That save is at or above every id it signed (the prefix property), so at or above M's floor.
- **The host restarts between two rollbacks of X2** [R]. Every version the host sent was saved before it was sent (S1, rule 11 SAVE_FIRST), and each rollback's entry is saved with the rollback's S1 (H-2). So the host comes back with every version the member may hold, either as its latest signed version or in the list. If it comes back before the second rollback was saved, v2 is its latest signed version; the member refuses k+2 again after the reconnection, and the rollback is made again.
- **The member restarts (T8).** M comes back from its last S2, with no record of the refusal, the floor of that S2 and a count of zero. The host resends add(k), add(k+1) and cs(n). M refuses k again and the rollback follows as in 7.4, under N_r. **PASS** [M] with #287; it fails without #287.
  - A member restart only lowers M's expected id, to its saved floor.
- **The member crashes between completing n and saving S2** (X4) [M, rev291a]. It comes back at n − 1 with the floor of n − 1's S2: the floor goes back with the snapshot, and the host's resend is taken.

### 7.9 A malicious host

- **An id at or below one the member completed** (T10a, reuse): below the floor → the channel fails [M]. This is unchanged from main.
- **An id at or above 2^48** → the channel fails [M].
- **A gap** (T10c): taken [M]. A gap gains the host nothing:
  - the member checks each add on its merits (7.3: L1 to L10);
  - L3 counts outputs, not ids;
  - fulfils and fails name ids the member holds.
- **The same id twice within a connection:** the second is below `their_next_id` → the channel fails [R] (test T12).
- **An add the member refused, offered again after the reconnection:**
  - it is a new offer, checked again;
  - a refusal sends a new `update_refused`, and nothing is signed;
  - if the host keeps offering refused payments, it pays for its own forwards. That is a liveness cost, not a loss to the member.
- **Signatures that do not verify:** ignored while the count lasts, each using nothing; the next one fails the channel (H-1). The count only grows with the member's own refusals, so a host cannot buy more ignored signatures than it provoked refusals (section 9.4).

### 7.10 A malicious member

The host stays strict, so a member gains nothing from refusals:
- **A refusal for an id the host does not hold, or for an acknowledged add** → the host fails the channel, as on main. The member gives up liveness only.
- **Refusing to make the host hold versions:** section 9.4.
- **A false `channel_reestablish`** (claiming it lacks n after completing it, then refusing the resent add):
  - the host rolls back n and holds that version until n is revoked (qr197 H1). It signs n again under the nonce of that `channel_reestablish`, with a fresh signing nonce.
  - the member may then hold two completed versions of n. Both are revoked by the same secret, and the host keeps the held version's state (H-2).
  - This is the existing H1 case. Part B and F change nothing in it.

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
- **The host's signing nonces.** Each partial the host sends comes from its own `sign_other` call with its own nonce (I-5). Several versions of the same n (X2's v1, v2, v3; the flush) therefore use as many host nonces.
- **The member's verification nonces.** A member secret nonce signs only inside `complete` (I-2). After one success, its number is at or below `own_done`, the nonce is wiped (I-3), and no second completion of that number is possible (I-2). Several host versions of n are all offered against the one public nonce the member holds for n; the member's signer completes at most one of them.
- **Ignoring uses nothing.** H-1 ignores a signature only after `complete` has failed its check, before any partial is made (I-2). A larger count therefore ignores more signatures and signs nothing more.
- **Across a reconnection.** Every nonce is wiped before the new one is drawn (I-4). A nonce drawn after the reconnection therefore has signed nothing.
- **What part B and F change.** Which ids the member's engine accepts; that it forgets refused records; how many non-verifying signatures it ignores; how many versions the host keeps; when the host calls `commit`. The host's re-sign and flush are ordinary `sign_other` calls (I-5) after a `rollback` (I-6) or after a revocation; the member's completion of them is an ordinary `complete` (I-2). None changes an argument of a signer call.
- **Conclusion.** The invariants hold for any sequence the engine produces, and in particular under part B and F.

**What depends on the engine.** Only liveness: whether the host's new signature after a refusal targets the public nonce the member holds. After a reconnection that nonce is N_r, the one from `channel_reestablish` (#287). Without #287 the member fails to verify and fails the channel (T8): it fails closed, with no nonce used.

**A rollback of the journal.** A journal rolled back without a restore cannot bring back a secret nonce, since none is ever persisted (CN-7). R-1's floor is a number in S2. A floor rolled back to an older value only lowers the member's expected id: it accepts more host ids, never fewer. Those adds are still checked on their merits, and no commitment is signed without the full check, so nothing is signed on the strength of an id. A host hold list rolled back to an older S1 is section 7.8's host restart.

**Measured** [M, F]. In every prototype trace, no member commitment number appears in two S2 saves (one completion per number). In T6 and T8, the lost first version of n never completes afterwards. Part B's traces carry the same assertion (section 11).

## 9. Attacking the fix

### 9.1 The bound on kept refusals at the member (F)

**Across a reconnection: zero.** R-1 forgets every refused add; this is already true on main. No refusal is resent (R-3), so nothing has to survive the connection. N-2 (more than 40 kept refusals overflowing the resend batch) cannot arise: there is no resend batch of refusals.

**Within a connection: zero after the refusal.** R-3 drops the refused add's record in the same call that sends `update_refused`. On main, the record stays until the next completed commitment. A host that keeps offering adds the member refuses, with nothing accepted in between, fills the 64-entry log and fails the channel at the 64th (T9, [M]). That is reachable with an honest host: the refusals for ENV (no chain view), L5 and L6 depend on the member's local state.

**What reads the record today, and why dropping it is equivalent** [C]:
- **`build_state` and `incl`:** a refused add is in no commitment, and neither is an absent one.
- **`count_way`** (L3, and the host's 12-each-way limit): it skips refused adds through `refused()` (`chan_engine.c:125-129`), so a refused record adds nothing to the count during the batch; an absent one adds nothing either. The member's L3 check of the next add in the same batch therefore sees the same count with or without the record (rev291b L-4).
- **`pending_from`, `tally` and `unprotected`:** a refused add is skipped, and an absent one is not there.
- **`crossed_or_fail`:** on main it needs `crossed && any_refused`. Under H-1 and R-3 the member checks its count alone; the host keeps `any_refused` for its held adds.
- **The member's payment layer:** `on_add` (`pay_engine.c:302-309`), `orphans` (`:262-273`) and `pay_payee_step` (`pay_payee.c:195`) all treat "not found" and `info.refused` in the same branch.
- **Measured** [M]: the eight payment tests that involve refusals (payer, lock, ext, forward, hnode, guard, payee, reuse) pass unchanged on the prototype of F.

### 9.2 Nonces

- **The count cannot make the member sign more.** Section 8: ignoring happens after a failed check, and a failed check uses no nonce (I-2). Rev291b: "an ignored `commitment_signed` uses no nonce (I-2); the count is bounded by the refusals the host provoked; ignoring is liveness only."
- **Several versions against one member nonce.** Each version is the host's own partial on a different message, each under a fresh host nonce (I-5). The member holds one secret nonce for n and completes at most one version (I-2, I-3). A member whose own signer was changed to complete two versions with one nonce leaks its own key share, and only its own: a risk it takes on itself, as with any nonce reuse it makes.
- **The flush.** Each flush round is an ordinary commitment: a fresh member nonce from the previous `revoke_and_ack`, a fresh host nonce, one completion.
- **Reconnection during a hold.** The list is kept (it is in S1); every member nonce is wiped and redrawn (I-4); the host's re-sign after the reconnection goes to N_r (#287).

### 9.3 Limits: how many versions an honest pair holds

**The count.** It counts the member's refusals since its last completion; the non-verifying signatures it can meet are at most that many (each non-verifying version is rolled back by a distinct refusal, since a rollback clears `o_sig` from the refused version's adds and a later refusal of one of them makes no second rollback of it) [R]. Saturating at 255 can only shorten the ignoring, which then fails closed; the non-verifying signatures an honest host sends before a completion are at most its versions of one number (12 under H-4), far below it.

**The hold list, without H-3 and H-4** (rev291b's fix as given) [R]:
- **X3 repeated** (every payment refused, no accepted payment between, as at a member start without a chain view): after a rollback nothing is pending, so n is not signed again; the next payment's version is another version of the same n; the held number is never revoked. **The fifth refused payment in a row fails the channel.** That is an honest and likely shape, so the limit as given is not enough.
- **A stream of refused payments while a re-sign is outstanding:** each new add enters the next re-sign of n and, refused, makes another version of n, with no bound but the limit.
- **An idle channel after one refusal:** the held payment stays held until two more payments complete. A forward held that way is not failed upstream; if no payment comes, it is failed upstream only when the upstream channel's own deadline forces the host to act (O-4).

**With H-3 and H-4** [R]:
- H-3 completes each number at once after its rollbacks, and the flush revokes it at the next round. So entries of at most two numbers are live at once: the number being re-signed and the one before it, whose revocation waits for that completion.
- H-4 stops new adds from entering the versions of n after the first rollback. So the versions of n are at most the host adds offered before that rollback which the member refuses, each arriving after another re-sign: at most `GZ_CHE_MAX_EACH_WAY` = 12.
- **X3 repeated** holds at most two entries (7.2). **X2** holds two at most when its refusals arrive apart, one with H-5 when they arrive together.
- **What still reaches five:** a batch of at least five host adds, at least five of them refused, with their refusals reaching the host's engine one at a time, each after another re-sign. H-5 makes that rare (the member sends its refusals of one batch back to back, before it reads the batch's `commitment_signed`), but it is timing, not a rule. The channel then fails closed with every held payment kept, as one held version too many does on main.
- **Why not a limit that no honest timing reaches** (24: 12 versions of n while 12 of n − 1 wait): each entry carries a commitment state (`gz_ch_state_t`, about 1.9 kB with 24 payment slots), saved with every S1 and S2 snapshot of the channel. Four entries add about 8 kB; 24 would add about 46 kB per snapshot. D-refusal-reconnect-8 records the choice and when to revisit it.

**The member's log.** Held adds stay in the host's log only; the member keeps none (R-3). The host's log is 64 entries; four versions of at most 12 adds each fit.

### 9.4 A hostile peer holding versions

- **A hostile member** can make the host hold versions on purpose: it refuses one add of each re-sign, or sends `update_refused` for an add it took, in the latest version.
  - **What it gains:** a choice of which held version to complete and publish before the held number is revoked. Every version is a commitment the host signed, each pays the host its correct balance, and each payment in any of them stays held, not failed upstream, until the number is revoked (H-2 keeps every mark). If the member claims a held payment on chain with its secret, the host claims upstream with the same secret, which it can, since the upstream payment was not failed. No version pays the member a payment the host has failed upstream.
  - **What it costs the host:** at most four versions in its snapshot; at the fifth, a channel failure, which this member could cause anyway with any invalid message. A forced exit costs the host a fee (D18's reason), so this is the same griefing a member has today, not a new one.
  - **The bound per batch:** with H-4, the versions of n are bounded by the adds the host offered before the first rollback (12); the member cannot add more versions of n than the host offered adds.
- **A hostile host** cannot use the count: the count grows only with the member's own refusals, and each ignored signature uses no nonce. A host that sends signatures that do not verify gets them ignored until the count is used up, then fails its own channel. A host that never flushes or never re-signs only keeps its own payments held; the member loses nothing, since an incoming payment that is never completed is never credited.
- **A hostile member holding the flush:** a member that never completes the flush round keeps the held number live. The held payments stay held; the host acts on the upstream deadline as for any payment the member does not settle (O-4).

### 9.5 Restarts

- **The member restarts.** The count is zero after S2 and in every snapshot (it is cleared at a completion). After the restart the member forgets every refusal (R-1), the host resends, the member refuses again and builds the count again from those refusals (7.8).
- **The host restarts.** Section 7.8. The list is in the same S1 batch as the rollback, saved before the re-sign is sent (rule 11). A restart before that save loses the rollback, not a version: the host's latest signed version is then the one the member refused, and the refusal comes again after the reconnection.
- **Old snapshots** (the migration): section 12, D-refusal-reconnect-3. A snapshot from before part B has one held version; it becomes the list's first entry.

## 10. The spec text

These are the exact edits for the implementing PR (section 14). **Bold** marks new text; struck text is removed. They are not made in this documents-only PR: the spec should describe the code, and these rules are not yet built (D-refusal-reconnect-9).

**`spec/channel.md` 7.4, first bullet ("Refuse"), the sentence "A host that limits itself correctly (CH-14, CH-25 (iv): "the host (writer) MUST NOT offer one") never meets a refusal." is replaced by:**
- **The host limits itself as CH-14 and CH-25 (iv) say ("the host (writer) MUST NOT offer one"), but it MUST expect refusals: ENV, L5, L6 and L7 follow the member's local state (its chain view, its counting copies, its budget and fee estimate), which the host cannot see. A refusal is therefore an ordinary event, often several in a row while a member starts, and the rules below keep the channel open through them (rev291b L-1).**

**`spec/channel.md` 7.4, second bullet ("A refusal after the host signed"), from "One such version at a time" to the end, is replaced by:**
- ~~One such version at a time: a refusal of another signed commitment before n is revoked fails the channel, with everything kept. A refused payment's id is never offered again, on either side, also across a reconnection (SIM-CH-20b to 20d).~~
- **The host keeps up to four such versions at once (`GZ_CHE_MAX_HELD`), several of them possibly of the same n, and the refused payments of every one of them, each until its number is revoked; a refusal that would need a fifth fails the channel, with everything kept (D-refusal-reconnect-7, -8). After taking a version back the host signs n again at once, even with nothing else pending; while a held version is live and nothing is pending it signs the member's next commitment anyway, so that the member revokes the held number (departure D27); and it offers no new payment until the member has completed n. (SIM-CH-20b to 20d, 20f.) A refusal binds the offer, not its id: across a reconnection the add is reversed as BOLT 2 reverses every update no `commitment_signed` covered, and the host may offer the id again, for the same payment or another (12.1).**

**`spec/channel.md` 7.4, a new third bullet:**

> - **The member's count, and a refusal across the reconnection** (D-refusal-reconnect-1, -7; rev287a M-1, rev287b N-1, N-2, rev291a M-1, rev291b M-1; tentative). The member counts the refusals it sent since its last completed commitment. A `commitment_signed` that does not verify is ignored while the count is above zero and uses one; with a count of zero it fails the channel (13.3). The count is cleared at a completed commitment and at a reconnection. The member keeps no record of a refused add once its `update_refused` is sent, and never sends a refusal again. A refusal lost with the connection needs nothing more: the host either forgot the add (BOLT 2) and offers again, or resends it with its `commitment_signed`, and the member checks it as a new offer (7.3) and refuses it again or takes it.

**`spec/channel.md` 12.1, a new paragraph after the first:**

> **Payment ids across a reconnection** (D-refusal-reconnect-1, -2; tentative). At `channel_reestablish` the member forgets every host update that no commitment it completed holds, refused ones included (BOLT 2: "reverse any uncommitted updates sent by the other side"), and expects the host's next id at its **floor**: one above the highest host payment id in a commitment it completed, saved with S2 (9.4) and never lowered. It takes a host `update_add_htlc` whose id is at or above the id it expects next and at most 2^48 − 1, and then expects one above that id; any other id fails the channel (13.3). The gaps a refusal leaves in the host's ids are not violations (departure D26). The host offers ids as BOLT 2 says (one more for each offer; after a reconnection from the lowest id it forgot). The member's own ids toward the host are unchanged: the host expects each next id exactly.

**`spec/channel.md` 9.4:**
- row S1, "The host journals" column, appended: **; the hold list (7.4), with the rollback that adds to it**
- row S2, "The member journals" column, appended: **; the floor of the host's payment ids (12.1)**

**`spec/channel.md` 15, two new rows after D25** (rev291a L-1; the numbers are the next free ones on main `9d67a820` and every open branch today, and are checked again at implementation):

> | D26 | BOLT 2 `update_add_htlc` ids: the sender "MUST increase the value of `id` by 1 for each successive offer"; on "other `id` violations" the receiver "MAY" fail the channel; CLN and LDK fail on a gap | The member takes a host id at or above the one it expects and at most 2^48 − 1, and expects its floor after a reconnection; the host still offers each next id, and the gaps are offers it took back at a refusal (D18) | The member's safety never rested on ids; the exact check fails an honest host after a refusal (T3) and across a reconnection (T1 to T6) | 12.1; decision CN-D19 |
> | D27 | BOLT 2 `commitment_signed`: a sender "MUST NOT send a `commitment_signed` message that does not include any updates" | After a refusal takes back a signed version, the host signs the member's next commitment with no update while that version is held, so that the member revokes its number | A held payment is failed upstream only after the revocation; without the flush it stays held on an idle channel, and the versions of one number accumulate until the channel fails (X3) | 7.4; decision CN-D20 |

**`spec/channel.md` 16, two new decisions after CN-D18:**

> - **CN-D19. [DEVIATION] Gaps in the host's payment ids** (D-refusal-reconnect-2, -6; draft 2 of `docs/notes/refusal-reconnect.md`; tentative). — BOLT 2: "MUST increase the value of `id` by 1 for each successive offer"; on "other `id` violations" the receiver "MAY send a `warning` and close the connection, or send an `error` and fail the channel"; "it's assumed a 64-bit counter never wraps". — (a) the exact check; (b) at or above the expected id, at most 2^48 − 1, the floor after a reconnection. — **(b)**: the member checks no money by id, a refusal leaves gaps an honest host cannot avoid, and 2^48 − 1 cannot wrap. — Revisit if the host's channels must interoperate with another implementation (bLIP-56), whose receiver may fail on a gap, or if ids are carried in a narrower field.
> - **CN-D20. [DEVIATION] Several held versions and the flush** (D-refusal-reconnect-7, -8; rev291a M-1, rev291b M-1; tentative). — 7.4 held one version; BOLT 2 forbids a `commitment_signed` without updates. — (a) one held version, fail on a second (main); (b) a member message announcing that every refusal of a version is sent; (c) a count at the member, up to four held versions at the host, the re-sign, the flush and no new offer while a rollback is unanswered. — **(c)**: no new message, no nonce used by an ignored signature, at most two live numbers, bounded state; fail closed at a fifth version. — Revisit when the watcher reads the hold list (rev291b L-2), or if a test or a signet run ever holds a fourth version.

**`spec/channel.md` 19, two new rows after SIM-CH-20:**

> | SIM-CH-20e | A refusal and a reconnection (7.4, 12.1): the refusal lost or arriving; the refused add below or above an accepted one; never signed, signed, or in a version the host rolled back; a gap in the resent updates; either side restarting; 70 refusals on one connection; a host add reusing a completed id, above 2^48 − 1, or repeated | Both channels open and the next payment paid on both sides with its id and amount; one completed commitment per number; the refused version never completed; each malformed id fails the channel |
> | SIM-CH-20f | Several refusals of signed versions (7.4): two refusals in one signed batch, arriving together or apart; two and six refused payments in a row; the same across a reconnection; five refused versions held at once | Both channels open, each refused payment failed upstream exactly once and only after its number is revoked, the accepted ones paid, one completed commitment per number and never a held version; at most two live entries in a run of refusals; at a fifth version the host's channel fails with every held payment kept |

**`spec/messages.md` 14.8, after "It is informational for the host":**
- **It is not sent again after a reconnection (`channel.md` 7.4, 12.1): the refused add is reversed with the connection.**

## 11. Test plan and mutant plan

### 11.1 The failing traces first

Each trace is written before its fix and fails on main (with #287) as stated. Each then passes with its commit. The rule switch's off build keeps asserting the loss (11.4).

**Part B** (`tests/channel/test_channel_updates.c`, SIM-CH-20f):

| Test | Shape | On main + #287 | With part B |
|---|---|---|---|
| `x2_together` | X2, both refusals delivered before the host commits (H-5) | FAIL [M, rev291b] | one entry; n completed once with {k+1}; k and k+2 failed upstream once after n is revoked |
| `x2_apart` | X2, the host's engine given `ref(k)`, then commit, then `ref(k+2)` (the sim delivers one message at a time) | FAIL, both sides [M] | two entries of n; the member ignores v1 and v2, completes v3; as above |
| `x3` (main's `sim_ch_20c`, turned) | two refused payments in a row | FAIL, the host [M, `sim_ch_20c`] | both open; at most two entries; both payments failed upstream once; balances unchanged |
| `x3_run` | six refused payments in a row, then an accepted one | FAIL at the second [R] | at most two entries at any time; the seventh payment paid |
| `x3_stream` | refused payments offered while a re-sign is outstanding | FAIL [R] | `gz_che_add` returns `GZ_CHE_E_BUSY` until n completes; the payment is offered after, not lost |
| `idle_flush` | one refusal of a signed version, then nothing | PASS, but the payment stays held [M, `sim_ch_20d` needs one more payment] | the held payment failed upstream once within two flush rounds, with no other payment |
| `hold_limit` | a batch of six adds; the member refuses five, the sim delivering each refusal after the host's re-sign | FAIL at the second [R] | four entries kept; the fifth rollback fails the host's channel; every held payment still in the log and not failed upstream; the four txids are the versions the member's signer can complete (as `sim_ch_20b`) |
| `count_spent` | two refusals, then three signatures that do not verify | FAIL at the second [R] | the first two ignored, the third fails the member's channel |
| `hold_restart` | X2 apart, the host restarting from the snapshot saved with the first rollback | FAIL [R] | after the reconnection: as `x2_apart` |
| `held_versions_valid` | after `x2_apart`, each listed version | — | the member's signer completes it under the nonce for n (in a copy), its txid equals the listed txid, and it pays every held payment of that version |

**F** (`tests/channel/test_channel_reconnect.c`, SIM-CH-20e): section 4.1's traces as outcome tests, `refusal_reconnect(mode)`:
- T1, T2a, T3, T4, T5, T6, X3' fail on main [M]; T8 fails on main without #287 [M]; T9 at 70 fails on main [M]; T2b, T7a, T7b, X4 and X5 pass on main and must keep passing.
- **X2r**: T6 with two refused adds in the resent batch: fails on main and under F alone [R]; passes with part B and F. This is the test that fails if F lands without part B.
- **Payment level** (`tests/payment/test_payment_forward.c`):
  - a forward whose refusal is lost is failed upstream exactly once, with `temporary_channel_failure`, and is never paid downstream;
  - **the host restarts after a delivered refusal** (rev291a L-3): the forward is failed upstream exactly once and not re-added.
- **The member crash at S2** (X4, rev291a L-3): the member's floor after the restart equals the floor of its last S2, and the resend is taken.

**What each trace asserts** (both parts):
- no failure or stop on either side unless the test expects one, and `agree()`;
- the member completes each number exactly once (one S2 per number); no held or refused version ever completes;
- the next payment's id is the same on both sides, and its 5,000 sat credits the member;
- the exact balances on both sides;
- each refused payment failed upstream exactly once, and only after its number is revoked;
- both sides can close (`can_close`).

### 11.2 New tests for the rules' limits (F)

- **T10a:** reuse of a completed id → the member fails the channel.
- **T10b:** an id of 2^48 → the member fails the channel.
- **T10c:** a gap → the add is taken.
- **T11:** the member first pays the host three times, then T1 runs. The floor must not move with the member's own ids.
- **T12:** a gap, then the same id again within the connection → the member fails the channel.
- **T13:** the host receives a member add with a gap → the host fails the channel (the exact check is kept one way).

### 11.3 Tests to keep or change

- **`sim_ch_20b`**: kept; it reads the list's first entry instead of `held_n`, `held_txid`, `held_state`.
- **`sim_ch_20c`**: today it asserts the failure. It becomes `x3`, asserting the pass. The failure it asserted moves to `hold_limit` at the fifth version.
- **`sim_ch_20d`**: kept; with the flush, the held payment leaves without the extra payment, and the test asserts that.
- **`refusal_bogus`** (from #287's reverted fix round 1): the host fails the channel on a refusal for an id it never offered or already acknowledged. Unchanged by part B and F; kept.
- **`refusal_lost` and `refusal_lost_unsigned`:** they become T6, T1 and T2a above.
- **rev287b's `rxb_two_unsigned` and `rxb_many_refused`:** they become T7 and T9.

### 11.4 Rule switches

Two new channel rules in `channel_rules.h`, one per commit. Take the next numbers nobody uses on main and on every open branch at implementation time; today they are **35 and 36** (main `9d67a820` ends at 34, `GATE_FAILED`; no open branch uses 35 or 36).
- **HOLD_MANY** (part B): off, the host holds one version and the member's count is a flag. The off build asserts the loss: `x2_apart` fails both channels.
- **FLOOR** (F): off, main's exact id and rewind. The off build asserts the loss: T1 fails the member's channel.

### 11.5 Mutants

**Part B**, `tests/node/mutants.d/chan-refusal-hold.txt`:

| Mutant | Edit | Killed by |
|---|---|---|
| H1 | the count back to a flag (`+= 1` → `= 1`) | `x2_apart` |
| H2 | the count not lowered when a signature is ignored | `count_spent` |
| H3 | the count not cleared at a completed commitment | `count_spent` (after a completion) |
| H4 | earlier `held_var` marks cleared at a new rollback (today's loop) | `x2_apart` (k failed upstream before n is revoked) |
| H5 | the limit `>` → `>=` | `hold_limit` (four kept) |
| H6 | the limit removed | `hold_limit` (the fifth must fail) |
| H7 | the entry freed at the revocation of the first held number instead of its own | `x3` (n + 1's payment failed upstream early) |
| H8 | no re-sign after a rollback with nothing pending | `x3_run` |
| H9 | no flush | `idle_flush` |
| H10 | H-4 removed (`gz_che_add` allowed during a rollback) | `x3_stream` |
| H11 | the entry left out of the rollback's S1 | `hold_restart` |

**F**, `tests/node/mutants.d/chan-refusal-floor.txt`:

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
| F10 | the member's ignore test needs `any_refused` again | T6, T8, `x2_apart` |
| F11 | `their_next_id = id + 1` → `their_next_id++` | T12 |
| F12 | the gap rule applied on the host's side too | T13 |
| F13 | the floor not saved (left out of S2's snapshot) | X4, T8 |

Run `tools/deep-checks.py lists` to check that every listed mutant, in every list, still applies, and run the kill check locally on the two new lists.

## 12. Decisions

- D-refusal-reconnect-1 [CRITICAL] **A refusal lost with the connection fails an honest member's channel** (D-287-2; rev287a M-1; rev287b N-1, N-2; T1 to T6 measured on main).
  - **Position:** `channel.md` 7.4 says a refused id is never offered again. But BOLT 2 reverses uncommitted updates, and the host's rewind (LND's) offers forgotten ids again. Only the member knows it refused, and only the host knows whether the refusal arrived.
  - **Options:** (a) resend refusals; (b) refuse a re-offered id again; (c) count refused ids in an exact rewind; FR1; (d) FR1 with a high-water mark; (e) the host states its next id in `channel_reestablish`; (g) refuse by disconnecting; F, a floor with gaps allowed.
  - **Choice:** F (R-1 to R-4). It passes every trace of section 4.1 [M]; no other option passes T3 and T5. It needs no new message and keeps no refusal, is CLN's reconnect rule with "at or above", and changes no signing input (section 8). **Scope (corrected, rev291b M-2):** F fixes the ids only. With two refused versions before a revocation (X2, X3, X2r) the channel still fails under F; that is D-refusal-reconnect-7.
  - **Revisit if:** the member ever needs ids to be exact (for example an id-keyed record that outlives a reconnection), or the host ever stops rewinding.
- D-refusal-reconnect-2 [DEVIATION] **The member tolerates gaps in the host's payment ids** (D26, CN-D19).
  - **Position:** BOLT 2: the sender "MUST increase the value of `id` by 1 for each successive offer". On "other `id` violations" the receiver "MAY" fail the channel. CLN and LDK fail on a gap.
  - **Options:** (a) the exact check; (b) at or above the expected id, below 2^48.
  - **Choice:** (b). The host still increments by 1 for each offer, and the gaps are the offers it removed at a refusal (D18). The member's safety does not rest on ids (section 6.2), and the exact check fails T3 for an honest host.
  - **Revisit if:** the host's channels must interoperate with another implementation (bLIP-56), whose receiver may fail on a gap.
- D-refusal-reconnect-3 [UNCLEAR] **New saved fields (the floor, the hold list) change the engine's saved state.**
  - **Position:** `core/node/chanpart.c` checks the saved `gz_che_persist_t` by size, magic and role at load.
  - **Options:**
    - (a) bump `CHE_MAGIC` with each commit, and refuse older snapshots at load (fail closed: existing signet channels must exit);
    - (b) as (a), with a one-time migration at load. **The floor** is main's own rewind applied to the snapshot (rev291a L-2): `min(their_next_id, the lowest id of a host add in the saved log without m_sig, refused ones included)`. It is never below the true floor (every host add without `m_sig` was offered after every add the member completed, by the prefix property, and `their_next_id` is above them all), and never above the id an honest host sends next (any such add the member received is in the log without `m_sig`, refused ones included, since main keeps refused records until the next completion; any it did not receive has an id at or above `their_next_id`). **The hold list** gets the snapshot's `held_n`, `held_txid` and `held_state` as its first entry when `held_n` is set;
    - (c) derive the floor at the reconnection from the held adds only.
  - **Choice:** (a), or (b) if the coordinator wants existing signet channels kept. Draft 1's (b) ("one above the highest host add id held with `m_sig`, or 0") is withdrawn: it ignores payments already resolved and pruned, and with an empty log gives 0, the hazard that rules out (c).
  - **Revisit if:** the snapshot format gets a version or a spare field.
- D-refusal-reconnect-4 [OPTIONS] **The bound on kept refusals at the member.**
  - **Position:** rev287b N-2. On main, 64 refusals on one connection fail the channel (T9).
  - **Options:** (a) cap the kept refusals; (b) drop them at the next completed commitment (main); (c) keep no record past the refusal.
  - **Choice:** (c). Every reader treats "absent" and "refused" alike (section 9.1), so the bound is zero with no information lost.
  - **Revisit if:** the UI or the payment layer ever needs the refusal's reason after the message.
- D-refusal-reconnect-5 [OPTIONS] **The host's id rules.**
  - **Options:** (a) unchanged (the BOLT 2 rewind, the exact check on the member's ids, the strict `recv_refused`); (b) the host never rewinds its ids, so each id is used once per channel.
  - **Choice:** (a). It is the smallest change; the strict `recv_refused` is what made N-1 visible; and (b) is not needed under R-2.
  - **Revisit if:** the payment layer's (channel, id) keys meet a collision between a forgotten add and a new one. (b) is then a host-only change that R-2 already accepts.
- D-refusal-reconnect-6 [UNCLEAR] **The id bound 2^48 − 1.**
  - **Position:** BOLT 2 assumes a 64-bit counter never wraps. It gives no bound for a malicious sender.
  - **Options:** (a) 2^64 − 2; (b) 2^48 − 1; (c) a bound on each gap.
  - **Choice:** (b). It cannot wrap, it is far above any honest count, and it is simple to test. (c) would fail an honest host after many refusals in one resend.
  - **Revisit if:** ids are ever carried in a narrower field.
- D-refusal-reconnect-7 [CRITICAL] **A second refused version before the first is revoked fails an honest channel** (rev291a M-1, rev291b M-1; X2 and X3 measured; main's `sim_ch_20c` asserts it). New in draft 2.
  - **Position:** 7.4: "One such version at a time", on the premise that a correct host never meets a refusal, which ENV, L5, L6 and L7 contradict.
  - **Options:** (h1) re-sign only after the queue drains; (h2) a new member message; (h3) a second refusal of the same n as a second hold; (h4) rev291b's count and bounded list; B: (h4) with H-3, H-4 and H-5.
  - **Choice:** B. (h4) as given still fails X3 repeated at the fifth refused payment (section 9.3), an honest shape at a member start; H-3 and H-4 bound the live entries to two numbers and the versions of a number to the adds already offered. No new message; an ignored signature uses no nonce.
  - **Revisit if:** the watcher starts reading the hold list (rev291b L-2), or a member message for "every refusal sent" is added for another reason, which would make (h2) free.
- D-refusal-reconnect-8 [OPTIONS] **The hold limit.** New in draft 2.
  - **Position:** main allows one; rev291b proposes "say 4".
  - **Options:** (a) 4, a full state per entry; (b) 24 (12 versions of each of two numbers), no honest timing reaches it, about 46 kB more per snapshot; (c) txids only, with a mask on each held update to rebuild a version's state, 24 entries in about 1 kB.
  - **Choice:** (a). Under H-3 and H-4, reaching five needs five refusals of one batch to reach the host one by one between re-signs (section 9.3), and it fails closed with everything kept. (c) needs a state rebuild no code has today, for a watcher that does not read the list yet.
  - **Revisit if:** a test or a signet run ever holds a fourth entry, or the watcher reads the list (then (c) is worth its code).
- D-refusal-reconnect-9 [OPTIONS] **Where the spec edits go.** New in draft 2.
  - **Position:** rev291a L-1 asks for the rows in `channel.md` 15; the project keeps the spec describing the code.
  - **Options:** (a) edit `channel.md` now, in this documents-only PR; (b) give the exact text here and make the edits in the implementing PR's commits.
  - **Choice:** (b). The rows D26, D27 and CN-D19, CN-D20 are written out in section 10, ready to paste; a spec that already states rules the engine does not follow would mislead the next reader.
  - **Revisit if:** the coordinator wants the departures registered before the build.
- D-refusal-reconnect-10 [OPTIONS] **One PR, part B first.** New in draft 2.
  - **Position:** rev291b D-rev291b-2: F, #287 and the M-1 fix as one PR; the brief: F and M-1 as separate commits after #287 merges.
  - **Options:** (a) F first, then part B; (b) part B first, then F; (c) two PRs.
  - **Choice:** (b), in one PR. Part B fixes a fault on main today that does not need F; F's claimed outcome (X2r) needs part B; both rewrite the member's ignore test, and B's count is its final form, so F's commit only drops `any_refused` from it (mutant F10).
  - **Revisit if:** the coordinator wants part B alone first, to land sooner.

## 13. Observations outside this note's scope

- **O-1 (#287).** T8 shows that the member's restart path depends on #287's nonce fix. The implementing PR waits for #287.
- **O-2 (pre-existing, Low, fail-safe).** When the connection drops between the host's rollback and its new signature (T5), `gz_che_reconnect` keeps every add of the held version as refused (`chan_engine.c:1378-1381`), the accepted ones included. Those payments are then failed upstream once n is revoked, although the member had accepted them. No coin is lost, and the member never completed them. It could be narrowed so that only adds actually refused are held. Left as is.
- **O-3.** The spec's "never offered again" sentence was already false on main: T7b, which passes, offers the refused id again for a new payment. Section 10 replaces the sentence.
- **O-4 (pre-existing, Low; rev291b L-2).** Nothing outside the engine reads `held_txid` or `held_state`: no code recognises a published held version on chain to claim or punish it. The money-safe part of H1 today is only that a held payment is not failed upstream until its number is revoked. A held forward's upstream deadline is then met only by the host's general rule for payments the member does not settle. The hold list keeps the data for the watcher; reading it is a register row for later, with the watcher. The implementing PR checks [R] that a held forward near its upstream deadline is handled by the existing deadline rule and not left to expire.

## 14. The build plan

**When.** After #287 merges (T8 and every resend after a reconnection need its nonce fix), and when no other SAFE PR touching the channel engine is open. Today (2026-12-17) #287 is open, and #306 (penalty ladders, SL2-B6c) changes `channel_engine.h`, the header that holds `gz_che_persist_t`: start after #306 merges too, or merge main after it before the first build (a new member in the persist struct shifts positional initializers merged from main).

**One PR, two commits** (the project's rule for dependent pieces), SAFE lane, `provisional` after a quick read:

1. **Part B: several held versions** (H-1 to H-5).
   - Tests first: section 11.1's part B rows, `sim_ch_20c` turned into `x3`; the off build asserting `x2_apart`'s loss.
   - `core/channel/chan_engine.c`: `recv_add` (the count), `crossed_or_fail` (the count, still with `any_refused` until F), `recv_refused` (the list, marks kept, the limit), `drop_refused` and `held()` (each entry's own number), `gz_che_commit` (the re-sign and the flush), `gz_che_add` (`GZ_CHE_E_BUSY`), `gz_che_reconnect` (the list kept).
   - `core/channel/include/gazpacho/channel_engine.h`: the list in `gz_che_persist_t`, `GZ_CHE_MAX_HELD`, `GZ_CHE_E_BUSY`; `channel_rules.h`: HOLD_MANY.
   - `core/node/chanpart.c`: H-5 (commit after the peer's waiting messages are read), the load check and D-refusal-reconnect-3's migration.
   - `core/payment`: a payment met by `GZ_CHE_E_BUSY` is offered at the next step, never failed upstream for it.
   - `spec/channel.md` 7.4 (the first two edits of section 10), 9.4 S1, 15 D27, 16 CN-D20, 19 SIM-CH-20f.
   - `tests/node/mutants.d/chan-refusal-hold.txt` (H1 to H11).
2. **F: the floor** (R-1 to R-4).
   - Tests first: section 11.1's F traces, X2r, 11.2; the off build asserting T1's loss.
   - `chan_engine.c`: `take_own` (the floor), `recv_add` (R-2, and R-3's drop), `crossed_or_fail` (the member's count alone), `gz_che_reconnect` (R-1); the floor in `gz_che_persist_t`; `channel_rules.h`: FLOOR.
   - `spec/channel.md` 7.4 (the third bullet), 9.4 S2, 12.1, 15 D26, 16 CN-D19, 19 SIM-CH-20e; `spec/messages.md` 14.8.
   - `tests/payment/test_payment_forward.c`: the two payment-level traces.
   - `tests/node/mutants.d/chan-refusal-floor.txt` (F1 to F13).

**Numbers to take at build time** (fetch, then grep main and every remote branch): the two channel rules (35 and 36 today), the departure rows (D26, D27), the decisions (CN-D19, CN-D20), the simulator rows (SIM-CH-20e, 20f). The PR body states which were taken.

**Gates** (SAFE lane, per the project's targeted rules):
- Release WERROR with gcc-13 and gcc-15, ccache, through `bin/heavy`;
- targeted ctest: `test_channel_updates`, `test_channel_reconnect`, `test_channel_limits`, `test_channel_engine`, the payment tests that involve refusals (payer, lock, ext, forward, hnode, guard, payee, reuse), the node's channel part, and the isolation tests;
- one sanitizer build (gcc-13 ASan+UBSan, Release) with the same targeted set; clang-18 runs in CI;
- valgrind on `test_channel_updates` and `test_channel_reconnect` only;
- both new mutant lists kill-checked locally; `tools/deep-checks.py lists` passes for every list;
- the persisted-state change checked against `chanpart.c`'s size check at load, with an old snapshot (the migration or the refusal, as decided).

**Out of the PR:** O-2's narrowing; the watcher reading the hold list (O-4); a member message for "every refusal sent" (D-refusal-reconnect-7's revisit).

## 15. Appendix: the prototype of F, as a sketch

This is the scratch change measured above, on main plus #287's engine change. It is shown for review of the design, not as the implementation: the rule switch, its comments and the spec references come with the implementing PR. Part B was not prototyped; its outcomes in this note are [R].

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

/* crossed_or_fail (the prototype kept a flag; part B makes it the count) */
if (e->p.crossed && (me(e) == GZ_CH_SIDE_MEMBER || any_refused(e))) { ... ignored ... }

/* gz_che_reconnect: the member's expected id is its floor */
if (me(e) == GZ_CH_SIDE_MEMBER) e->p.their_next_id = e->p.their_floor;
else if (theirs != GZ_CHE_NONE) e->p.their_next_id = theirs;
```
