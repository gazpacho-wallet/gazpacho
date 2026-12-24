# The tower's scheduling and admission under hostile load (design)

Design note, draft 3, 2026-12-24, job `towersched3`. **SAFE lane, documents only.** It changes no spec, code or test. It edits the tower gate's wording in `docs/MILESTONE-PLAN.md` M2a and its rows in `docs/MILESTONE-TEMPORARY.md` (MT-83, section 13). It proposes rule changes for the owner and for review (D-towersched-1 to D-towersched-28). **Built on tentative owner decisions (2026-12-07), to be compared with the owner's final answers.**

**Why draft 3.** Draft 2 (head `d8becce6`) was reviewed by two reviewers (`rev406c`, `rev406d`), both NACK, with four Highs between them (appendix B maps every finding). Since then the two figures the design assumed were measured (draft PR #408, `TOWER-MEASUREMENTS.md`). This draft closes the four Highs or states them as limits, and uses only measured figures. Anything still assumed is marked [A] and listed in section 9.3.

**Read with:** `spec/watchtower.md` (2.2, 2.5, 2.6, 4, 11, 12), `spec/channel.md` (4.3, 5, 9.3, 9.4, 10.3a), `PRESIGN-MAP.md` sections 1 and 4, `CLAIM-SAFETY.md` 5.1 and 6, `spec/exit.md` 3.1 and 4.4, `TOWER-MEASUREMENTS.md` (#408), and the open drafts #370 (`GRIEFING-AUDIT.md` V8), #374 (LH-1, late blobs) and #348 (`TOWER-FEE.md`).

**Marks.** [S] the designer's posts. [C] spec or code on main at `37c028c1`. [PR] an open pull request. [M] measured in #408 (one core of an AMD EPYC 7571, a 2017 Zen 1 server core, Bitcoin Core 29.2.0, regtest with debug checks off). [R] arithmetic here. [A] an assumption, listed in 9.3. [P] proposed here. Dollar figures assume $100,000 a bitcoin [A].

**The measured figures used everywhere** [M]:

| What | Median | 95th percentile |
|---|---|---|
| Cheapest rejection: wrong outpoint, before any parse | 0.004 µs | 0.006 µs |
| Rejection after the parse (wrong outpoint, amount, shape, lock class) | 1.6 µs | 2.1 µs |
| One signature (BIP 340) | 76 to 91 µs | 100 to 117 µs |
| A full rung by key path (penalty targets 1 and 2, payouts) | 78 µs | 106 µs |
| A full rung by script path (`to_local`, claims, late rungs) | 160 to 193 µs | 214 to 231 µs |
| A decoy (right outpoint and shape, bad signature) on `to_local`, blob opened | 166 to 200 µs | about 238 µs |
| Batch verification | none in the pinned library | |
| Sends to the tower's own node, sustained | 510 a second (one thread); 1,079 (four threads, quota-bound) | |
| Packages (parent and child) to the own node | 696 a second (one thread); 1,011 (four) | |
| Memory per stored blob beyond its bytes | 160 to 250 bytes | |

**Words used once and kept.**
- **Outpoint X:** the one output a ladder's rung 0 spends.
- **Birth of X:** the block that confirms the transaction creating X. Its height is **c**.
- **Stored:** the tower has written the blob to its store, durably, and answered `stored` with its tip height **h_s** and tip hash. h_s is kept with the blob (R1).
- **On time:** stored with h_s < c, that is, at least one block before the confirming block reached the tower (R1).
- **Path of a rung:** the key path, or the one tapleaf (by leaf hash) its witness reveals.
- **d0:** the BIP 68 relative lock of rung 0's input, in blocks (0 if the disable flag is set). It is read from the bytes. The script's CSV forces it: a rung through a leaf with `<n> OP_CHECKSEQUENCEVERIFY` is valid only with d0 ≥ n.
- **Lock class:** *prompt* (d0 = 0), *next-block* (d0 = 1), *delayed* (d0 ≥ 2, or a time-based lock).
- **Slot:** (X, path, lock class), for prompt and next-block only.
- **Feerate of a rung:** its fee divided by its virtual size, the fee computed by the tower from the confirmed amounts of its inputs (a package's feerate for a rung sent with its anchor-only child).
- **Mining score:** the feerate at which the own node would mine a transaction (its chunk or ancestor feerate, from `getmempoolentry`).
- **Path (for sends):** the tower's own node, or one counted server (`PRESIGN-MAP.md` 4.1).
- **K:** a rung due while block h is the tip is sent with K = k if it reaches the own node before block h + k arrives.
- **W_blk:** a block's room, 1,000,000 vB (consensus).

---

## 0. The answer in plain words

**The rules in four sentences.**
1. A ladder earns its first send once, in the block that confirms the outpoint it spends, and only if it was stored at least one block before that block; mempool sightings never matter.
2. Among the ladders on one outpoint, the tower admits only those valid through a path with no delay or a one-block delay, and keeps a separate place for each path and delay; so a party that can sign only a delayed path (the host's `to_local` delay leaf) can never take the penalty's place.
3. Every later send waits in one queue ordered by feerate, and a place in that queue is held only by a send the tower's own node accepted at that feerate or more, and only until it is mined, evicted, replaced or stale for 3 blocks.
4. Nothing else earns work.

**The four Highs of round 2:**
- **The host filling the candidate set: closed.** Section 4 proves, per output kind, who can make an admitted spend. The host's delay leaf is filtered out by its own CSV (structural, 1.6 µs). No party but the member can make a prompt spend of a penalty's outpoint.
- **A revoked state with no tower promise: closed.** On time is measured against the confirming block. Section 5 walks `channel.md` 9.3 to show the member never relies on a tower for a state unless its ladder was stored before that state confirmed.
- **Low-feerate pins: closed.** A refused rung holds no place. A pin now buys no delay. Delay costs W_blk × f a block, mined (section 6). The one residual needs an eclipse of the tower's own node (assumption A12).
- **Deadlines: stated as a limit.** The tower bounds when it sends, not when a rung confirms. A rung pre-signed at fee f confirms only while the market is at or below f. That is the member's disclosed risk. The fee-paying tower (#348) is not needed for the invariant; it is piece T-8, outside the gate (section 7).
- **Capacity: written down as a requirement** (R11): two cores for checks, at least 400 sends a second to the own node, and memory of 1.25 times the storage budget (section 8).

**The invariant** (section 9):
- **TS-1, first sends.** At a working tower, an honest member's rung 0 reaches the tower's own node within **T_A ≤ 52 s** of its outpoint's confirming block: 5.6 s of checks plus 23,255 / 510 s of sends. So **K = 1 for 92% of blocks** (96% at 1,079 sends a second) and **K ≤ 2 for 99.7%**, whatever any party does with any coins. The host's invalid decoys add at most 3 × S_max checks (0.14 s at S_max = 227).
- **TS-2, every later send.** An honest rung of feerate f due at h is held past block h + d only if, in each of those d blocks, more valid transactions at f or more were waiting than one block holds (so someone mined at least W_blk × f of fees), or a birth flood filled the tower's time (paid in block space). **K = 1 + d.** TS-2 bounds the send, not the confirmation.

**What a tower cannot promise against a hostile host** (section 11): confirmation in a market above the rung's fee, at a moment the host picks; tower places for new members (free identities can fill the reservations at both towers); target 1's race; a breach confirmed in the same minutes as the revocation (the member is online then and acts itself); anything if the tower's node is eclipsed; and the fee floor on signet and testnet, where coins are free. None of these lets the host take money it could not take with no tower at all, or without paying more than it gains. "One working tower of two" stays true, with "working" defined in 11b.

**The interim** (section 13): unchanged. #381 stays a draft. Main keeps its scheduler. MT-83 now names T-0 to T-7 and round 2's outcome tests.

---

## 1. The duty: what a tower must broadcast, and by when

### 1a. The constants (signet, `exit.md` 4.4) [C]

B = 3, A = 6, M = 14, W = 144, so `send_by_delta` = W − B − A − M = **121**, and `rush` = ⌈A/2⌉ = **3**. The penalty profile (`channel.md` 10.3a, on main) gives `to_local` and each second stage 4 rungs at 10, 20, 50 and 200 sat/vB, opening at **0, 39, 78 and 118** blocks after the trigger confirms. A rung whose fee would pass half the swept value is dropped with those above it, and the locks spread over what remains. A payment output's penalty is 1 rung at 10 sat/vB. Claims (CLAIM-SAFETY 5.1) have 13 to 34 rungs, rung j at nSequence 1 + 2j. The host's own path on `to_local` and on a second stage opens W blocks after its transaction confirms.

### 1b. Every ladder kind

| Kind (PRESIGN-MAP row) | Trigger | Deadline for the send | Most per honest member | Who else can make a trigger of this kind |
|---|---|---|---|---|
| Penalty, target 0: `to_local` of a revoked host commitment T (row 12) | birth at c | rung k from c + lock_k; the top (c + 118) in mempools by **c + 137** | 1 ladder, 4 rungs | nobody: only the host can publish a revoked T |
| Penalty, target 1: a payment output of T (row 12) | birth at c | rung 0 at c; **best effort**: a race with the host's HTLC transaction (`watchtower.md` 4.3) | 8 ladders, 1 rung each | as target 0 |
| Penalty, target 2: output 0 of the host's HTLC transaction (row 12) | birth at s | as target 0, from s: top in by **s + 137** | 8 ladders, 4 rungs each | nobody: it needs the member's signature (CH-24) |
| Claim ladder, with backed, coin-reserve and cover rungs (rows 14 to 16, 18) | birth at c (the host's current commitment) | confirmed before **c + 144** (D); the top matures by c + 67 | 1 claim ladder, up to 34 rungs, plus up to 4 backed or coin rungs and about 19 cover rungs | nobody: only the host |
| Late ladders, LH-1 (row 20, #374 [PR]) | birth at c after L; absolute locks L + 12j | before the host's own path opens at **c + 144** | 5 ladders, 12 rungs | nobody: only the host |
| Payouts and the distribution transaction (rows 2, 3, 5; ruling 36) | lock height E on X, X born before or after E | none fixed; B-28's race with a late host is LH-1's | 2 at once; 170 for a whole factory | anyone with coins can write a lock height on its own outpoints |
| Tree transactions, commitments, the host's second stages, HTLC transactions (rows 1, 7 to 11) | — | **none**: a free tower never publishes them (`watchtower.md` 12) | 0 | — |
| Hooked TRUC twin (row 17), P2A children (row 23) | — | a fee-paying tower only (#348; section 7) | 0 | — |
| Timed-layer versions and poisons (rows 4, 28) | — | not in today's tower; they need their own row in section 4 first (D-towersched-24) | — | — |

### 1c. Honest loads, which size the tower

- **One member, one block:** at most **9** first sends (`to_local` and 8 payment outputs). Over a breach, 4 + 8 + 8 × 4 = 44 rungs.
- **The parse bound:** 17 ladders a blob (1 + 2 × 8, `channel.md` 7.5), and at most **40 rungs a ladder** [P] (the largest honest ladder is 34 claim rungs plus 4 backed or coin rungs, so 38). Both go into T-0 (D-towersched-13, D-towersched-27).
- **A mass breach** (the sizing case): 33 factories of 64 members (`LADDERING.md`) breached at once is 2,112 × 9 = **19,008** first sends, **16,896** target-2 steps and 19,008 rebroadcasts a block while the ladders run.
- **A shared end date:** a factory's payouts are at most 170 packages; 1,000 factories at one height are at most **170,000**, usually 1,000.

---

## 2. Which events cost an attacker money it cannot reuse

| Event | Reusable? | What it costs | Verdict |
|---|---|---|---|
| A store (any trigger), an `extend`, a re-store | yes | nothing | earns nothing |
| A mempool sighting | yes | about 11 sat of relay fee | earns nothing, ever (R1) |
| A copied spend stored as rung 0 | yes | nothing | earns nothing: a copy has the same txid as the original |
| A rung refused (floor, conflict, full mempool) | yes | nothing | holds no place (R5) |
| A transaction accepted by the own node but never mined | yes, unless it is mined | nothing while unmined | holds a place for at most 3 blocks, twice per outpoint, for ever (R4) |
| **The birth of an outpoint** | **no**: each outpoint is created once | 43 vB of block space for a P2TR output, plus 330 sat held | **earns one first send** |
| **A mined transaction at feerate f** | **no**: its fee is paid, its input spent | its size × f | **what the queue's order rests on** |

**Births are bounded by the chain.** A P2TR output is 43 bytes, 172 weight units. A block holds 4,000,000. So **at most 23,255 P2TR outputs are born in one block**, for everyone together [R]. Both round-2 reviewers re-derived it.

**Validity is the proof of the rightful ladder, but only per path.** Draft 2 took "a valid spend of X" to mean "the rightful party". That is false when several parties each hold a valid path: the owner of the delay path and the cheated party on the revocation path. Section 4 replaces it. The rule is that candidates are not equal. A spend through a path with no delay can confirm at once. A spend through a delayed path cannot confirm before its delay. So it never needs to beat the penalty, and it is never admitted.

**The queue's order is feerate.** Every honest send after the first is a rung of known feerate. Anything served ahead of an honest rung at f pays at least f and was accepted by the own node. So it is ahead of the rung in miners' order too (A6). The smallest standard item is about 82 vB (one key-path input, a small OP_RETURN output), so **one block holds at most 12,195 items** [R]. The tower sends about 282,745 items a mean block beyond class A (section 8). So if the tower cannot reach an honest rung, more than a block's worth of valid transactions at f or more were waiting: the next block is mined at f or more, and someone paid at least W_blk × f.

---

## 3. The rules [P]

**R1. On time.**
- A ladder is on time if it was stored with h_s < c, where c is the height of the block that confirms X's creating transaction in the tower's best chain. A payout blob (one plaintext transaction with an absolute lock, `watchtower.md` 2.6) on an X already confirmed is on time if stored before its lock height (a member who replaces a tower needs it).
- **Mempool sightings play no part.** A transaction seen in the mempool, evicted, seen again or replaced changes nothing.
- **Kept across restarts.** h_s is written with the blob before `stored` is answered. Class A is granted once per X for ever, and that fact is kept too, so a reorganisation does not grant it again.
- **A tower that is behind answers `tower_behind`** (its node's block tip below its best header, or still in initial download). Such a store is never on time, and the member does not count that tower for that state.
- **A store whose trigger is already confirmed** is class D. If the tower can tell (T-2 chooses how), it answers `trigger_confirmed`. The member's wallet watches the chain itself and does not count a tower whose h_s ≥ c (section 5).

**R2. Admission: the scheduled set of X.**
1. At X's birth (or at upload, for a payout blob on an X already confirmed), the candidates are the ladders of on-time blobs whose rung 0 spends X. For target 2 they come from the blobs under the T whose output the named HTLC transaction spends (rev406c L1, rev406d M3).
2. **Structural filter first** (0.004 to 1.6 µs): X is a 34-byte P2TR (D-towersched-7); rung 0's shape and amount fit; and **d0 ≤ 1**, so the lock class is prompt or next-block. A delayed candidate is dropped here, with no signature check.
3. **Full check:** valid apart from absolute locks. Results are cached by wtxid. A txid is never marked invalid, so a copy with a junk witness cannot shadow the member's valid ladder (rev406d M2).
4. **Placed in its slot** (X, path, lock class), deduplicated by txid among valid ladders. At most **4 ladders a slot**, in store order within the slot; at most **8 slots and 128 rungs per X**, filled prompt slots first, then next-block, store order within each.
5. The set is fixed at birth. A reorganisation keeps it.
6. Every admitted rung must be standard by relay rules (checked locally by T-1).
7. A blob with two records on one outpoint is a `bad_record` as a whole.

**R3. Class A: births, at once.** When block b arrives, each X born in b with an admitted ladder whose rung 0 is final in block b + 1 gets one rung 0 sent to every path, before anything else. That is the rung 0 of X's **top ladder**: a prompt slot before a next-block slot, then the highest feerate. Blocks are served first in, first out. At most one rung per X per block. Class A is at most 23,255 items a block. A class A rung below the floor becomes a queue item at its feerate (rev406c L6).

**R4. The queue: everything else, by feerate.**
- Every other due item waits in one queue, highest feerate first: the next rung of X's top ladder whose lock has opened; payouts from E; late rungs; and the rebroadcast of placed rungs to every path (TR-4). At most one item per X per block.
- **A place is held only by:** (a) a new, checked, final item, tried once; or (b) a rung the own node **accepted** and still holds, ranked by its current mining score.
- **A held place is released** when the own node evicts it, a transaction paying more replaces it, a block conflicts it, a counted server refuses it as a conflict, or it is **stale**. Stale means 3 blocks have been connected since it was accepted, each mining something below its score, and none mining it.
- **Each X may go stale at most twice, for ever** (kept across restarts). After that, X's items rank after every other item. No honest outpoint goes stale unless the tower's node is eclipsed (section 6).
- Ties go to new items before rebroadcasts, then to a random order that differs per tower. A step is never sent above its height schedule (TR-2, TR-3, TR-8).
- Payouts are rebroadcast round robin among themselves (rev406c L5).

**R5. Refusals hold no place.**
- **Below the floor** (the lowest floor among counted paths), or the node's mempool full: not sent. It is compared again at the next block, locally. The tower logs `held_below_floor` at h in its evidence record, which the member sees at its next contact (rev406c M4, rev406d M8).
- **A weaker conflict:** no place, and no re-send while the conflict stays in the own node's mempool. The tower notes the conflicting txid (`gettxspendingprevout`) and looks it up once a block. It sends X's item again, once, only when the conflict has left (mined, evicted or replaced).
- **A non-final refusal** steps that path down only (TR-4).
- **An invalid rung:** if the local verifier rejects a rung, its ladder stops being checked or sent. When that rung becomes final, the node is asked once (`testmempoolaccept`). Only the node's script refusal, with inputs B deep, ends the ladder for good. Otherwise the ladder resumes (rev406b M7).
- Missing or spent inputs stop nothing. A ladder stops only by `watchtower.md` 4.3.

**R6. Checks, in this order:**
1. class A, round 1: one candidate per X born in the block just found, in slot priority;
2. background: the next unchecked rung of every admitted ladder, earliest opening height first, within each X's budget of 128 rungs;
3. class A, further rounds: X's remaining candidates, one per X per round, round robin by session within X;
4. upload checks of payout blobs, round robin by session;
5. class D.

**R7. Class D: best effort.** Stores that are not on time and their checks, with what is left. No promise covers them.

**R8. The tick.** A new block starts work at once. The unfinished class A of earlier blocks goes first. The queue keeps its order across blocks.

**R9. Pins.** A blob is held past `retain_until` only while it holds an admitted ladder whose X is unspent, and at most until its last rung's lock plus 2,016 blocks (a payout: E + `max_retention`). Pinned blobs count against the session's reservation.

**R10. At most 3 blobs per (session, locator)** [P]. That is all an honest member needs under one host commitment: a state blob, a claim blob and a late blob, all three only across a crash between the late blob's deletion and the state blob's store. With a reservation per session (section 12), the tower admits at most S_max = budget / reservation sessions, so **at most 3 × S_max candidates on any X** (681 at S_max = 227) (rev406d H3 fix 2).

**R11. What a counted tower must have** [P]: at least **two cores** for checks; a measured send rate to its own node of at least **400 a second**; memory of at least **1.25 times its storage budget** (main holds every blob in memory: 160 to 250 bytes over each blob's bytes [M]); and its node with `-checkmempool=0` (D-towermeas-4). A tower below this states its figures in `tower_terms`, and TS-1 holds there with its own T_A (D-towersched-23).

---

## 4. Who can make an admitted spend: the proof per output kind (High 1)

**The claim.** On every outpoint an honest member relies on a tower for, no other party can make an admitted candidate in the member's slot. So nobody can fill it. A party's own duplicates are its own loss.

**Why the filter works.** An admitted candidate has d0 ≤ 1. A leaf with `<n> OP_CHECKSEQUENCEVERIFY` is valid only with nSequence ≥ n, so every candidate through a leaf with n ≥ 2 is delayed and dropped. A candidate through a leaf with n ≤ 1, or through the key path, keeps its own slot.

Per output kind, from `channel.md` 4.3 and 5 [C] and `PRESIGN-MAP.md` section 1:

| Output | Paths (who can sign) | Admitted slots | Other parties' admitted spends |
|---|---|---|---|
| `to_local` of a host commitment (targets 0 and late) | internal key NUMS (nobody); delay leaf (host, CSV W = 144); revoke leaf (the member, once T is revoked); late leaf (the member's `late_key`, absolute lock L) | revoke leaf, prompt; late leaf | **none**: the host's delay sweeps have d0 ≥ 144 and are dropped |
| A host-offered payment output (a payment to the member; target 1, claims, late) | key path `revocation_pubkey` (the member, once revoked); success leaf (the member's key and the secret, CSV 1); timeout leaf (2-of-2: the host's one HTLC-timeout, nSequence D = 144 by CE-1); late leaf (the member) | key path, prompt; success leaf, next-block; late leaf | **none**: the host's only spend has d0 = 144 |
| A host-received payment output (a payment from the member; target 1) | key path (the member, once revoked); success leaf (2-of-2: the host's one HTLC-success, nSequence 1, one txid by CN-13 and SIGHASH_ALL); timeout leaf (the member, CSV 1) | key path, prompt; each leaf, next-block | **1**, with a fixed txid, in its own slot, ranked after the prompt penalty (R3) |
| Output 0 of the host's HTLC transaction (target 2) | key path `revocation_pubkey` (the member); delay leaf (host, CSV W) | key path, prompt | **none** |
| The funding output (the distribution at E) | key path, all signers: the root, the distribution (relative lock disabled, so prompt), the co-signed closes (rows 21, 29; nSequence 1) | prompt: the distribution; next-block: the others | only spends **the member co-signed**. The distribution's prompt slot is shared only with a co-signed spend whose relative lock is disabled, a close the member agreed to |
| A shared tree output (a payout at E) | key path, all signers: today's single child tree transaction and the member's one payout (row 5: never re-signed) | next-block | **1**, co-signed (the tree transaction): 2 in the slot, under its cap of 4 |
| The member's own outputs (`to_remote`, kickoff payouts' outputs) | the member's key | — | not tower duties |

**What follows.**
- **Penalties (targets 0, 1, 2), claims and late ladders:** every admitted candidate in the member's slot is the member's. The host's four pre-stored delay-leaf sweeps (rev406c H1) are dropped by the filter at 1.6 µs each. They take no slot and no signature check.
- **The host's HTLC transactions:** at most one admitted spend per output, in its own next-block slot, after the member's prompt penalty. A free tower should never send it. The host has no reason to store it, since it can only rank below the penalty.
- **Shared outputs:** every admitted candidate was co-signed by the member, and the count is the protocol's (at most 2 per slot today). A co-signed tree transaction stored under a payout label can be admitted and sent at its own feerate. That publishes nothing any signer could not publish itself (D-towersched-26).
- **Strangers:** they cannot sign any path of an honest X. Their valid candidates exist only on their own outputs, where the per-X caps (8 slots, 4 ladders a slot, 128 rungs) bound their work (section 8).
- **Real 1.0:** timed-layer versions (row 4) and poisons (row 28) add spends of shared outputs. They need their own row here before any tower holds them (D-towersched-24).

**Why not "schedule all with a cap" or "first Q valid".** Draft 2's store-order cap per outpoint could be filled by anyone holding any valid path. A cap per slot can be filled only by someone who can sign that path with that delay. The table shows that, on an honest outpoint, that is the member, or one fixed co-signed transaction.

---

## 5. On time, measured against confirmation: the channel walk (High 2)

**The rule** (R1): a ladder stored at least one block before the block that confirms its trigger, as the tower's own chain sees it, has full priority. Sightings in the mempool never demote a stored ladder.

**What "stored" means.**
- **One tower:** the store is durable and the reply carries h_s and the tip hash. A restart keeps h_s with the blob. A tower that was down when T confirmed processes the missed blocks in order on restart, and its first sends are late by its downtime (a working tower is up; 11b).
- **Two towers:** each judges by its own h_s and its own chain. They can differ only when a store and block c race, a matter of seconds. The member counts each tower by its own reply.
- **The member's view:** the wallet counts a tower for state n only if that tower's reply carries no `tower_behind` or `trigger_confirmed`, and the wallet's own chain shows T_n unconfirmed at a height at or below h_s.

**The update order** (`channel.md` 9.3 and 9.4) [C], for host commitment n (T_n):
1. **T_n is co-signed** (an earlier update, step 2; S1 journals its txid). The host can broadcast T_n from now on. While T_n is current, its confirmation is an honest close, not a breach. No penalty is owed.
2. **T_n is revoked** (the next update, step 3: the host's `revoke_and_ack` for n). From here a confirmation of T_n is a breach.
3. **The penalty is built and stored** (step 4, S3): the member checks the secret, signs the ladders, journals them, and sends the blobs. Each tower replies with h_s.
4. **Only then does anything rely on a tower** (step 5): CH-12 and CH-20 hold the fulfil and every credit above `UNPROTECTED_MAX` until a counting copy has acknowledged the blob.

**Every case of T_n confirming at c:**
- **Before step 2** (while current): an honest close. Nothing is owed.
- **Between steps 2 and 3**, or between the blob's sending and its reply (seconds): no tower is on time for T_n. **The member is online by construction**: it is in the middle of the update. It holds the fulfil (CH-12), and its own watcher sends the ladder from S3. The member's own money in T_n is its `to_remote`, a key-path output only it can spend. What the member loses is the tower's help with the penalty, not its funds.
- **After a reply with h_s:** c > h_s, so the ladder is on time at that tower and class A sends rung 0 when T_n confirms, however long after. **This is the only case in which the member relies on a tower, and it is always on time.**
- **The host broadcasts T_n into mempools before revoking it** (rev406c H2): nothing changes. The mempool plays no part, so the blob is on time, and an eviction and a later confirmation keep it so.

**Reorganisations.** A store made after T confirmed can become on time if a reorganisation removes T and T confirms again later. That is harmless. Only the parties of section 4 can make valid candidates, and R10 bounds invalid ones from anyone at 3 × S_max.

---

## 6. Queue places and pins, and what a delay costs (High 3)

**The rule** (R4, R5): a place ahead of an honest rung at f is held only by a send the own node accepted at a mining score of f or more. It is released when evicted, replaced, conflicted, refused as a conflict by a counted server, or stale for 3 blocks. A refused rung holds nothing.

**Round 2's attack, redone.** The attacker's 35,904 rungs at 201 sat/vB, pinned by 21 conflicts at 4 sat/vB, are all refused as weaker conflicts. **They hold no place.** The tower looks the 21 conflicts up once a block, with no send. The honest step at 20 is sent at its height. The attacker has spent its births for nothing.

**What each means costs per block of delay**, against an honest rung at f:

| The attacker's means | Places held | Consumed per block of delay | Reusable? |
|---|---|---|---|
| Pins: more absolute fee at a lower feerate | none | nothing, and no delay | — |
| Rungs below the floor, or refused | none | nothing, and no delay | — |
| Accepted rungs at f or more that miners can take, beyond the capacity left (282,745 a mean block at 510 sends a second) | yes | **at least W_blk × f in mined fees**: 0.1 BTC at 10 sat/vB, 0.2 at 20, 0.5 at 50, 2 BTC at 200 | **no**: the fees are paid and the outpoints spent; new items need new births or other outpoints |
| Accepted by the own node but kept from miners (needs an eclipse of the own node; A12) | each outpoint at most 3 blocks per stale event, 2 events, for ever | each block of delay needs 282,745 outpoints in places, and each gives at most 6 blocks: **47,124 outpoints a block of delay, more than two blocks of births**. Holding back a penalty's top rung for 19 blocks needs about 895,000 outpoints, about **38.5 full blocks of P2TR births** (0.04 BTC at 0.1 sat/vB, 0.39 at 1), each holding at least f × 111 vB (199 BTC at 200 sat/vB), all lost as fees if any rebroadcast reaches a miner | **no**: each outpoint's stale budget is used up for ever |
| A birth flood (class A full) | served at once | W_blk × the market a block, consumed. It delays no first send. When the block comes within 69.5 s (11% of blocks) it also takes the queue's time, and that block counts in d | no |

**Defeating a penalty** (the top rung opens at c + 118 and must be in by c + 137, 19 blocks), with blocks filled at the top rung's feerate f_top:

| `to_local` value V | Top rung kept | Consumed |
|---|---|---|
| 58,000 sat or more | 200 sat/vB | 19 × 2 BTC = **38 BTC** |
| 14,500 to 58,000 | 50 | 9.5 BTC |
| 5,800 to 14,500 | 20 | 3.8 BTC |
| 2,900 to 5,800 | rung 0 alone, 10 sat/vB, over the whole window of 137 blocks | 13.7 BTC |
| below 2,900 | rung 0 alone, at half the value, 0.1 sat/vB or more | 0.137 BTC or more |

The gain is at most V. A miner recovers the fees it mines itself (a share α), so its cost is about (1 − α) times these figures. **One payment delays every tower at once**, so the second tower adds nothing against it. The price is what makes it hold. On signet and testnet coins are free (section 11).

**Defeating a claim.** The top matures by c + 67 and must confirm before c + 144: 77 blocks at (p − 330)/152 sat/vB. For p = 10,000 sat that is about 49 BTC.

---

## 7. Deadlines and fixed fees (High 4)

**The order stays feerate, not deadline.** A rung behind more than a block's worth of valid transactions at its feerate or above could not have been mined that block whatever the tower did. Ordering by deadline would buy nothing, and the uploader writes its own locks (both round-2 reviewers agree).

**A rung below the floor, or behind higher-fee traffic, near its deadline.** The tower holds it, compares it each block, logs `held_below_floor` and sends it the moment it clears. That is all a free tower can do. It cannot add fee: penalty, claim and late rungs have no anchor (CH-17), and above R a payout's anchor needs a paid child.

**The limit, stated.** **A rung pre-signed at fee f confirms only when the market is at or below f before its deadline.** That is the member's risk, disclosed where each ladder is designed (`channel.md` 10.3a, "the plain risk"; CLAIM-SAFETY 4.3; payouts above R wait). The host chooses when to breach, so it can choose a spike. In that case the protection is the top rung, the member's own live re-signing when it is online (P1), or a fee-paying tower.

**Is the fee-paying tower (#348) required?** **Not for TS-1 or TS-2**: they bound sends, and a paid child does not change who is served first. **It is required for any promise of confirmation in a market above the top rung**, which this design does not make. It is piece **T-8**, outside the gate (section 14). When built, a paid child joins the queue at its package's feerate, and a bump is paid only within the member's allotment, never from a pool strangers can draw on (D-towersched-16, D-towersched-22).

**Deadlines per kind:** penalty top rung in mempools by c + 137 (s + 137 for target 2); claim confirmed before c + 144; late rungs before c + 144; payouts none fixed; target 1 a race.

---

## 8. Capacity: what a tower must have, and the bursts (High 5)

**Checks** [M, R]:
- **Class A, round 1:** 23,255 × 126 to 241 µs = **2.9 to 5.6 s** on one core.
- **Background, worst block of births:** 23,255 outpoints × 128 rungs × 193 µs = **574 s** of one core (688 s at the 95th percentile), against 600 s a mean block. **One core does not keep up. Two cores do**, at 48% to 57% use. So **two cores for checks is a requirement** (R11), not a margin. A current core is said to be 1.5 to 2 times faster [A], which would leave this margin, not remove the need.
- **Steady state:** each block adds at most 287 s of work to two cores (344 s at the 95th percentile), against 1,200 s of capacity. No backlog builds, and a member's next rung (2 blocks after birth at the earliest) is checked before it opens.
- **The host's invalid decoys:** at most 3 × S_max = 681 on one X (R10): **0.14 s** (0.16 at the 95th percentile). Without R10, the measured figure for 8,388,608 decoys on `to_local` is 23 to 28 minutes on one core [M], and four records a blob make it about 63 minutes (rev406d M1). Nothing is lost either way: rung 0 stays the right rung until c + 39, and 39 blocks in an hour has probability below 10⁻¹⁰. But R10 brings it to seconds.
- **An invalid rung** costs one check and stops its ladder (R5), so invalid piles cost less than valid ones. The background bound uses all-valid rungs.

**Sends** [M, R]:
- **Class A:** 23,255 / 510 = **45.6 s** (21.6 s at 1,079). With checks, T_A ≤ 52 s.
- **Per mean block:** 306,000 sends to the own node at 510 a second, so **282,745 beyond a full class A**. The price argument needs more than 12,195 (one block of the smallest items). That holds whenever the block takes more than 69.5 s, which is 89% of blocks. In the rest, a full class A has taken the time, and that was paid in births.
- **A mass breach:** 59,159 sends a block (class A, steps, rebroadcasts) = **116 s** at 510 a second.

**Bursts at an end date** [M, R]:
- **One maximum-size factory:** 170 packages = 0.24 s at 696 packages a second; checks 15 ms.
- **1,000 factories at one height:** up to 170,000 packages = **244 s**; checks 15 s on one core. Together with a mass breach in the same block, 360 s. With probability 45%, a block arrives first. Payouts rank last by feerate (they pay about R) and are rebroadcast round robin among themselves, so they starve no step. Each is first sent within about two blocks, and they have no deadline (B-28 aside).
- **Packages need a fix:** the tower's JSON reader stops at depth 6, and `submitpackage`'s answer is 7 deep (D-towermeas-7). T-3 fixes it.

**Not measured** [A]: the counted public servers' broadcast limits (D-towersched-15); a node with peers or a full mempool; real two- and four-core figures (the measuring container had 1.5 CPUs). K is counted on the own node. The servers are extra paths.

---

## 9. The invariant

### 9.1 Statement

> **TS-1 (first sends).** At a working tower (11b): for every on-time ladder of an honest member that is the top ladder of its outpoint X (R3), with X born in block c and rung 0 final in block c + 1, rung 0 reaches the tower's own node within T_A = t_A + 23,255 / r + 3 × S_max × t_d of block c reaching the tower. Here t_A ≤ 5.6 s is class A's round-1 checks, r ≥ 400 a second is the send rate (510 measured), and t_d ≤ 238 µs is one decoy check. At the measured figures, **T_A ≤ 52 s: K = 1 for 92% of blocks (96% at 1,079 sends a second), K ≤ 2 for 99.7%**. This holds whatever any number of parties do, with any coins and identities.
>
> **TS-2 (every later send).** For every admitted rung of feerate f due while block h is the tip: it reaches the own node while h is the tip unless, in that block interval, (a) a full class A took the tower's time (at most 23,255 births, paid in block space), or (b) more than the capacity left was ranked ahead of it. In (b), everything ahead is either a new valid final item at f or more, or a rung the own node holds at a mining score of f or more that is not stale. Then more than a block's worth of transactions at f or more were waiting, so the next block was mined at f or more: someone paid at least W_blk × f, and the rung could not have entered that block. **K = 1 + d, where d counts such blocks.** TS-2 bounds the send. Confirmation also needs the market at or below f before the deadline (section 7).

### 9.2 Proof sketch

**TS-1.**
1. Class A holds only outpoints born in one block: at most 23,255 (A5).
2. Their round-1 checks take at most t_A (A3, two cores).
3. The member's ladder is on time (R1; section 5: the member relies on a tower only if h_s < c) and valid (A13).
4. In the member's slot, every admitted candidate is the member's own, or one fixed co-signed transaction (section 4, A10). The host's delayed spends are dropped by the filter. So the member's ladder is admitted, and its prompt slot is the top ladder (R3).
5. Invalid candidates on X come only from blobs stored before c, at most 3 per session (R10): at most 3 × S_max checks.
6. The sends take at most 23,255 / r (A2).

**TS-2.**
1. Items ahead of the rung are class A (bounded in step 1 above) or items at f or more (R4).
2. Each is checked valid and final, and either untried or held by the own node at a mining score of f or more. Refusals hold nothing (R5). At most one item per X, so each is a distinct transaction.
3. If they exceed the capacity left, more than 12,195 such transactions wait. By A6 and A12 the next block is mined at f or more.
4. By A7 they leave the own node only by being mined, replaced by one paying a higher feerate (which counts in their place), conflicted, evicted, or released as stale. None of these makes a cheaper transaction rank ahead.
5. A stale release returns the place. Each X can be stale only twice, so an eclipse buys at most 6 blocks of places per outpoint (section 6).

### 9.3 Assumptions

| | Assumption | Status |
|---|---|---|
| A1 | The tower's node is synced, and at least two counted servers answer. A store made while behind is not on time | rule (R1) |
| A2 | The send rate to the own node is at least 400 a second | **measured** 510 (one thread), 1,079 (four threads, quota-bound), on a 2017 server core; public servers **assumed** |
| A3 | A check is at most 106 µs by key path and 231 µs by script path (95th percentiles), with two cores for checks | **measured**; two cores is R11 |
| A4 | The storage budget is 8 GiB, a blob is at least 1,024 bytes, and memory is 1.25 times the budget | budget [C]; overhead **measured** |
| A5 | A block holds at most 4,000,000 weight units; a P2TR output is 172 | consensus |
| A6 | Miners take the transactions of highest mining score that fit | **assumption** |
| A7 | Core's mempool keeps an accepted transaction until it is mined, replaced (higher absolute fee and higher feerate), conflicted, expired or evicted, lowest score first | Core 29 policy, **assumption** for other versions |
| A8 | The member stores at revocation, release and update, and does not count a tower that replies `tower_behind` or `trigger_confirmed`, or whose h_s ≥ c | rule (R1, section 5) |
| A9 | Every feerate is computed by the tower from confirmed amounts | rule |
| A10 | Section 4's table: no party but the member can make an admitted spend in the member's slot; at most one fixed co-signed spend shares a next-block slot | from `channel.md` 4.3 and 5 [C]; rows 4 and 28 open |
| A11 | Block intervals are exponential, with a mean of 600 s | **assumption** (signet's signer aims at 10 minutes) |
| A12 | The tower's node is not eclipsed: a transaction it accepts reaches miners within a block | **assumption**; under an eclipse no tower helps, and R4's stale rule bounds the places held |
| A13 | The local verifier agrees with consensus | T-1's cross-check against the node |
| A14 | $100,000 a bitcoin, for dollar figures only | **assumption** |

---

## 10. The adversaries, and the worst each can do

| Adversary | The worst it can do | What it costs | Money lost by the member |
|---|---|---|---|
| **A stranger without coins** | Fill the free storage and the reservations, so that **new members are refused at both towers**. Its stores, copies, re-stores and old triggers reach no schedule. On main today, about 306,000 ladders make one tick last a block (the gate stays shut) | identities, free | none: CH-20 holds a new member's payments above `UNPROTECTED_MAX` (a refusal in effect, D-norefuse-0) |
| **A stranger with coins** | Delay every honest later rung at f or below, at every tower, while it keeps paying. Fill class A (no first send delayed). Pile valid ladders on its own outputs (bounded by births × 128 rungs, inside two cores) | W_blk × f a block, mined: 2 BTC a block at 200 sat/vB; 38 BTC to defeat a large penalty's top rung; class A costs a block of outputs at the market | none unless it pays for the whole window; then up to V, against a cost of 0.137 BTC to 38 BTC (section 6) |
| **A co-member** | Store invalid decoys on tree outputs whose txids it knows (at most 3 per session, R10: seconds). Publish tree transactions at its own cost (births of honest work). It cannot make an admitted spend of the member's penalty, claim or late outpoints. Its co-signed spends are spends the member signed | its own fees | none |
| **The host** | Pick the moment of a breach, so a fee spike above the member's top rung (section 7). Store decoys under its own commitment (0.14 s). Store delay-leaf sweeps (dropped at 1.6 µs each). Store its HTLC transactions (own slot, ranked after the penalty). Broadcast a commitment before revoking it (no effect, section 5). Confirm a commitment in the minutes of its revocation (the member is online and acts). Fill storage like a stranger. Flood fees like a stranger with coins. Choose the claim's moment, and so its burn (row 14) | nothing for most; the fee floods as above | **only in a market above the rung's fee for the rung's whole window**: the disclosed fixed-fee risk. Otherwise none, or a cost far above V |

---

## 11. Against a hostile host

### 11a What a tower cannot promise, and why that is acceptable

1. **Confirmation in a market above the rung's fee.** Rungs are pre-signed. The host picks the moment. Only the top rung, the member's own live re-signing, or a fee-paying tower (T-8) answer it. Acceptable: it is the ladders' disclosed risk, and no scheduler can change it.
2. **A place for new members.** Free identities can fill the reservations at both towers. Acceptable: no money is lost. CH-20 holds payments, and the paid tier (AF-38) is the answer at scale.
3. **Target 1.** It stays a race with the host's HTLC transaction (`watchtower.md` 4.3). The second stage is the guarantee.
4. **A breach confirmed between the revocation and the tower's reply.** The member is online, holds the fulfil, and its own watcher acts (section 5).
5. **An eclipse of the tower's node.** Acceptable only because the member has a second tower and its own watcher on other networks. A12 is stated, not proved.
6. **A paid delay.** It is a price, not a prevention. It is the same at both towers.
7. **Signet and testnet.** Coins are free, so the price in 6 is paid in coins of no value. What still holds there: class A's chain bound (TS-1 entire), the queue's order, the admission proof of section 4, and the on-time rule. Gazpacho runs only there (`watchtower.md` 3.2), and no balance of value exists there (D-towersched-17).
8. **A tower the host runs.** It can stay silent. It is not "working" in 11b's sense.

None of these lets the host take money that it could not take with no tower at all, or without paying more than it gains. Items 1, 5 and 7 are where that line rests on the market, on the network and on test coins. The appendix asks the designer whether that is what a member's tower is meant to guarantee.

### 11b "Needs one working tower of two"

**A tower is working for a member's state when:**
- it replied `stored` for that state's blob with h_s below the confirming block, and with no `tower_behind` or `trigger_confirmed`;
- it is up and synced from that block until the ladder's last deadline;
- its node is not eclipsed (A12);
- it meets R11 (two cores for checks, 400 sends a second to its own node, the memory);
- it runs R1 to R11;
- it is not run by the host.

**Then the sentence is true:**

| Attack | Hits both towers? | With one working tower |
|---|---|---|
| Coinless floods, copies, old triggers, re-stores, mempool tricks | they reach neither schedule | kept |
| The host's delay-leaf sweeps, pre-stored (round-2 H1) | dropped at both | kept |
| A revoked state broadcast early (round-2 H2) | no effect at either | kept |
| Pins (round-2 H3) | no place at either | kept |
| Background backlog (round-2 H4) | bounded at both by births × 128 rungs on two cores | kept |
| A feerate flood | yes, one price | kept as a price: W_blk × f a block, consumed once for both; a second tower adds nothing, and nothing could |
| A market above the top rung | yes | not kept by any number of towers (11a item 1) |
| Storage filling | yes | kept for existing members (the reservation); new members refused at both |
| Ties | broken by a per-tower random order | kept |

So one working tower does everything two would, for every attack a tower can answer. The member's own watcher (`exit.md` 6.6) holds the same ladders, outside both towers' queues.

---

## 12. Storage: reservations, lifetime, `extend`

- **A reservation per session** [P]. Each session reserves its share at `session_open`. `session_open` is refused once no reservation can be made. Strangers can stop a tower taking new members, never an existing member's updates.
- **Its size** (D-towersched-21): the channel's own bound on revocations. `channel.md` 10.3a freezes a channel at 4,096 penalty-file entries, so a channel's state blobs never pass 4,096 × 9,232 bytes = **37.8 MB**. That answers rev406d M6: an active member never grows past its reservation. It also means **8 GiB holds about 227 members**. A tower sized for the mass breach's 2,112 members needs about 80 GB of budget, and 100 GB of memory under R11. If the freeze bound rises, the reservation follows it.
- **Lifetime per blob:** `retain_until` ≤ tip + `max_retention` (52,560), at each store or `extend`.
- **`extend`:** kept. Members need it. A stranger can hold space for ever, free (D-muttower-9 stands as a capacity limit, 11a item 2).
- **Pins:** R9. A coinless stranger's blob is never pinned. Its passive hold is one year (D-muttower-10).
- **Late blobs** are pinned from their outpoints' birth until the last lock plus 2,016 (D-muttower-11).

---

## 13. The interim, and the gate

**What a stranger can do now** [M, R]:

| State | Per-block work | What a coinless stranger can do |
|---|---|---|
| **Main today** (`core/tower/sched.c` at `37c028c1`) | every armed ladder, every tick, at 1.96 ms a send | one session's quota (20,000 blobs of 17 ladders) makes a tick last a block or longer (306,000 ladders are enough); pins hold blobs for ever |
| **#381 as it stands** | a cap of 4,096 sends a block, in rounds by network prefix | about 80,000 cheap prefixes starve a member past its window |

**Recommendation** (D-towersched-14, unchanged):
- **Do not split #381.** It stays a draft. Its sound parts feed T-2 to T-5.
- **Main keeps its present scheduler**, best effort.
- **The gate, MT-83** (`docs/MILESTONE-PLAN.md` M2a, `docs/MILESTONE-TEMPORARY.md`), now reworded: until T-0 to T-7 of section 14 are merged with every hostile outcome test there green, including round 2's, no tower acknowledgement counts toward any balance above `UNPROTECTED_MAX`. That covers CH-20, G3's release and row 151's payout backup. T-8 is not in the gate.
- **Nothing relies on a tower today.** Balances are off, so the interim risk is to test runs only.

---

## 14. The build pieces, in order

One commit each, SAFE lane, T-0 first. Each outcome test checks what is sent, when, and what is never sent.

| Piece | What | Outcome tests, under each adversary |
|---|---|---|
| **T-0** | Spec: `watchtower.md` 4, 11, 14 carry R1 to R11, TS-1, TS-2, section 4's table, `stored` with h_s, `tower_behind`, `trigger_confirmed`, `held_below_floor`; the parse bounds (17 ladders, 40 rungs); THREAT-MODEL-2 rows; #370's V8b and a V8f row (decoys: at most 3 × S_max, nothing lost) | docs checks |
| **T-1** | The local verifier: BIP 341 sighash and BIP 340 checks for every spend shape a tower holds, valid apart from absolute locks; d0 and the lock class read from the bytes; results by wtxid; cross-checked with `testmempoolaccept` on final spends (checklist 30) | builders' vectors verify; one flipped byte fails; 10,000 random final spends agree with the node; a rung through a CSV-144 leaf with nSequence 144 is classed delayed |
| **T-2** | Admission and births: on time by h_s < c, kept across restarts; class A once per X for ever; the structural filter; slots (X, path, lock class), 4 a slot, 8 slots and 128 rungs per X; target 2 from T's blobs; R10; `tower_behind` | **Host:** 10 delay-leaf sweeps of `to_local` and of each HTLC output stored before the member: the member's rung 0 at c and its target-2 rung 0 at s, with 0 signature checks spent on the sweeps. **Host:** T broadcast, then revoked, then evicted, then confirmed 2,000 blocks later: rung 0 at c. **Host:** a junk-witness copy of the member's penalty txid stored first: the penalty is still sent. **Host:** 4 sessions × 3 blobs of decoys: rung 0 within T_A. **Coinless:** copies, old triggers, re-stores, stores after confirmation, P2A outpoints: 0 class A sends, 0 pins. **Coins:** 23,255 born outpoints with valid ladders: every honest rung 0 still while c is the tip. A restart while T sits in other mempools: nothing changes |
| **T-3** | The queue: feerate from confirmed amounts; places only for untried items and rungs the own node holds; release on eviction, replacement, conflict or 3 stale blocks; 2 stale events per X for ever; conflicts looked up, never re-sent while present; `held_below_floor`; payouts round robin; `submitpackage`'s answer read (D-towermeas-7) | **Pins:** 35,904 attacker rungs at 201 pinned by 21 conflicts at 4 sat/vB: the member's step at 20 sent at its height. **Eclipse stand-in:** rungs accepted by the own node and never mined: each released after 3 blocks, twice per outpoint, then ranked last. Items below f: never ahead. Zero-fee and below-floor rungs: 0 sends, the log written. 10⁶ payouts at 0.1 sat/vB against a step at 20: the step at its height. A reorganisation keeps the set |
| **T-4** | The check order of R6; background within the per-X budget; an invalid rung stops its ladder, the node decides when final | 10⁶ invalid high-feerate rungs on born outpoints: none sent, the member's due rung checked before it opens; a full block of births × 128 valid rungs: background finishes inside a block on two cores |
| **T-5** | Storage: the reservation sized to the channel's revocation bound; pins by R9; late blobs pinned from birth | strangers fill the budget: an existing member stores to its 4,096th state; a new session is refused `quota_full`; D-muttower-10's shape released at `retain_until` + 1 |
| **T-6** | Regtest end to end under each adversary: coinless floods, a feerate flood, pins, a class A flood, the host's decoys and delay-leaf sweeps, an early broadcast, a mass breach of 2,112 members, 1,000 factories ending at one height | the member's payout script receives every swept amount less the rung's fee, to the satoshi; every first send while c is the tip, at the measured T_A |
| **T-7** | R11 checked at start; the tick of R8; the send path reuses one connection (a third of a send today goes to reconnecting, #408); the rate test with `-checkmempool=0` | fails if class A of 23,255 takes longer than T_A at the measured r, or if the tower starts as counted below R11 |
| **T-8** (outside the gate) | #348's fee-paying tower: paid children in R4's queue at their package feerate; bumps only within allotments | as #348's FT pieces |

The measuring half of T-7 is done (#408). Heavy runs (full mutation of the changed lines, long fuzzing of the blob parser and the verifier, full valgrind) run on GitHub's runners.

---

## 15. Questions for the owner

Earlier questions keep their numbers. New ones start at 18.

- **D-towersched-1 [CRITICAL] What earns a slot** (amended again). — Position: births for first sends, mined feerate for the rest; validity counts per path and lock class, not per outpoint. — Options: (a) as now; (b) draft 1's outpoint turns; (c) payment first; (d) membership. — **Recommendation: (a).** — Revisit if a ladder kind needs a delayed rung 0.
- **D-towersched-2 [OPTIONS] How validity is checked** (amended). — **Recommendation: a local verifier (T-1)**, results by wtxid, d0 read from the bytes; the node at send time and as the last word on an invalid rung. — Revisit if a stable kernel interface for script checks ships.
- **D-towersched-3 [OPTIONS] Storage held by strangers** — amended by D-towersched-21.
- **D-towersched-4, -6 and -9** — superseded (draft 2).
- **D-towersched-5 [UNCLEAR] A blob stored after its trigger confirmed** (amended). — Position: class D; the member does not count that tower and acts itself; mempool sightings never matter. — Options: as stated; a grace period after confirmation (strangers would use it for decoys). — **Recommendation: as stated.** — Revisit if signet shows honest late stores.
- **D-towersched-7 [OPTIONS] Only P2TR outpoints** — kept.
- **D-towersched-8 [UNCLEAR] The capacity a public tower must have** — amended by D-towersched-23.
- **D-towersched-10 [CRITICAL] The order after class A** — kept: feerate; places as D-towersched-20 says.
- **D-towersched-11 [OPTIONS] Candidates per outpoint** — superseded by D-towersched-18.
- **D-towersched-12 [OPTIONS] The host's decoys** — superseded by D-towersched-25.
- **D-towersched-13 [OPTIONS] The parse bound** — kept: 17 ladders a blob, in T-0.
- **D-towersched-14 [OPTIONS] The interim** — kept: no split; MT-83 reworded to name T-0 to T-7 and round 2's tests.
- **D-towersched-15 [UNCLEAR] Public servers' broadcast limits** — kept open: still not measured. K is counted on the own node.
- **D-towersched-16 [OPTIONS] Fee-paying towers** — kept: the same queue; see D-towersched-22.
- **D-towersched-17 [UNCLEAR] Test networks** — kept: stated.
- **D-towersched-18 [CRITICAL] Admission by path and lock class.** — Position: "the first 4 valid spends of X, by store order" let the host fill X with its own delay-leaf sweeps (rev406c H1, rev406d H1). — Options: (a) slots per (X, path, lock class), d0 ≤ 1 only, 4 a slot, per-X caps of 8 slots and 128 rungs; (b) every valid and final candidate, with no cap (a stranger's own outputs then cost unbounded checks); (c) rank by earliest finality with store order as the tie-break. — **Choice: (a)**, proved per output kind in section 4. — Revisit when rows 4 and 28 reach towers.
- **D-towersched-19 [CRITICAL] On time against the confirming block.** — Position: mempool "first seen" let the host strip tower cover from any revoked state (rev406c H2). — Options: (a) h_s < c in the tower's chain, kept with the blob, class A once per X for ever; (b) draft 2's first sighting; (c) a grace period. — **Choice: (a)**, with section 5's walk. — Revisit if a ladder kind is stored after its trigger can confirm.
- **D-towersched-20 [CRITICAL] Queue places only for own-node-accepted sends.** — Position: weaker-conflict refusals held places, so pins were nearly free (rev406c H3, rev406d H2). — Options: (a) places only for untried items and rungs the own node holds, by mining score; released on eviction, replacement, conflict or 3 stale blocks; 2 stale events per X; (b) rank by min(own feerate, the conflict's score) and keep re-sending; (c) need two sources to count as placed. — **Choice: (a)**, with a counted server's conflict refusal also releasing. N = 3 avoids false staleness from relay lag. — Revisit with T-3's regtest numbers.
- **D-towersched-21 [OPTIONS] The reservation's size.** — Options: (a) the channel's revocation bound, 37.8 MB today (227 members per 8 GiB); (b) 20 MB per 1,000 payments, with active members past it refused again (rev406d M6); (c) growth tied to AF-38. — **Recommendation: (a)** for counted towers, with the budget sized to members. — Revisit when `channel.md`'s freeze bound changes or AF-38 lands.
- **D-towersched-22 [OPTIONS] Fee bumping and the invariant.** — Position: TS-1 and TS-2 bound sends; fixed-fee rungs confirm only at or below their fee. — Options: (a) state the limit and put #348 as T-8, outside the gate; (b) make #348 part of the gate; (c) drop the limit. — **Recommendation: (a)**: a free tower cannot add fee, and the gate should not wait on a paid service. — Revisit if the owner wants confirmation promises above the top rung.
- **D-towersched-23 [DEVIATION] R11 as a requirement of a counted tower.** — Position: measured script-path checks need two cores; sends need 400 a second. — Options: (a) a requirement, checked at start (T-7); (b) a recommendation in `tower_terms`; (c) lazy checks only (rev406c H4's fix), which would drop the core count but slow the first check of each rung. — **Choice: (a)**, with towers below it stating their figures. — Revisit with figures from the reference hardware.
- **D-towersched-24 [UNCLEAR] Timed-layer versions and poisons (rows 4, 28).** — Position: they add spends of shared outputs, so section 4's count must be redone before towers hold them. — Options: their own row then; a slot keyed also by absolute lock. — **Choice: their own row, when they are designed for towers.** — Revisit with the receiving room's design.
- **D-towersched-25 [OPTIONS] At most 3 blobs per (session, locator)** (was hardening, now R10). — **Choice: a rule**: it brings the host's decoys from about an hour to 0.14 s. — Revisit if an honest member ever needs a fourth blob under one host commitment.
- **D-towersched-26 [UNCLEAR] A co-signed tree transaction under a payout label.** — Position: the tower cannot tell a payout from a tree transaction both spending a shared output, so it may send the tree transaction. — Options: accept (any signer can publish it; it ranks by its own low feerate); a kind check in the plaintext (the uploader writes the label). — **Choice: accept and state it.** — Revisit if publishing a tree transaction ever costs a member.
- **D-towersched-27 [OPTIONS] An invalid rung stops its ladder; at most 40 rungs a ladder.** — Options: stop at the local verifier's word, the node deciding when final; mark the rung only (draft 2: invalid piles then cost a check per rung). — **Choice: stop, the node deciding.** — Revisit if an honest ladder ever carries a rung that is invalid until final.
- **D-towersched-28 [UNCLEAR] What a member's tower must guarantee against the host.** — The appendix's question for the designer. — Choice meanwhile: this note's line (section 11). — Revisit with the designer's answer.

**Register rows** (the coordinator adds them):
- `| see text | [CRITICAL] D-towersched-18 Admission per (outpoint, path, lock class), delayed rung 0 never admitted; replaces the first-4-valid rule | PROPOSED | PR #406 |`
- `| see text | [CRITICAL] D-towersched-19 On time means stored at least one block before the confirming block; mempool sightings never count | PROPOSED | PR #406 |`
- `| see text | [CRITICAL] D-towersched-20 Queue places only for sends the own node accepted; refusals and pins hold none; stale after 3 blocks | PROPOSED | PR #406 |`
- `| see text | [OPTIONS] D-towersched-21 to -27 as listed in TOWER-SCHEDULING.md section 15 | PROPOSED | PR #406 |`
- `| see text | [UNCLEAR] D-towersched-28 The tower's guarantee against the host: a question for the designer (appendix C) | OPEN | PR #406 |`
- D-towersched-11 and -12 are superseded by -18 and -25.

---

## 16. The designer's posts

- **Covered.** The member's promise is to "come online at least once in the lifetime of the factory" (topic 1143 post 3 [S], as `exit.md` quotes it). Only a tower or an always-on watcher meets it for a member that is rarely online. In topic 1242 post 2 the designer says "the LSP is assumed to have very high uptime, and to have watchtowers with uptime uncorrelated with their actual LN node" [S]. That is about **the host's** towers. Applying the idea to members' towers is our reasoning [R].
- **Not covered.** Admission, scheduling, quotas, fairness between a tower's clients, paying a tower, and what a member's tower must guarantee against the host itself (appendix C). Every rule here is ours [R].

---

## Appendix A. Review round 1: each finding and what changed

Reviews `rev406a` (a) and `rev406b` (b) of head `42686d92`. Section numbers in this table are draft 2's.

| Finding | What it found | What changed |
|---|---|---|
| a H1, b H1 | class 1 entered at arm time; old triggers, re-stores and copied mempool spends took first-send priority; about 50,000 reusable outpoints starve steps | priority only at birth, once (R2, R3); stores after first seen are class D (R1); copies cannot be on time (section 2); test in T-2 |
| a H2, b M3 | a rung refused for policy kept its slot; 507,300 outpoints were a one-time, reusable outlay | refusals hold no slot (R5); the queue's order is feerate, so each block of delay costs a mined block at the honest feerate (sections 2, 5); the 507,300 figure is withdrawn |
| a H3, b H3 | R1 never scheduled target 2, claims or payouts | the check is "valid apart from time locks" at birth or upload (R2); every duty row has a birth or a lock height (section 1b); a rung not yet final enters the queue at its lock (R4) |
| a H4, b H2 | the first check class was open to anyone; checks cost about 3 ms a blob, not 100 µs | checks per outpoint, not per blob; round 1 covers every outpoint born in the block; mempool sightings earn nothing; only the trigger's signers add on-time candidates; bounds recomputed per candidate, with storage as the limit (section 4) |
| a M6, b H4 | the split leaves per-block sends unbounded; the gate was unplaced and omitted T-7 | no split; the gate placed in MILESTONE-PLAN M2a and MILESTONE-TEMPORARY as MT-83, covering T-1 to T-7 (section 10) |
| a M1 | "missing or spent inputs stops the ladder" contradicts the B-deep stop | R5: only a script failure with inputs B deep marks one rung; nothing else stops a ladder |
| a M2, b M2 | one rung per outpoint and "re-announce last" contradicted TR-4; one turn could try every ladder | one item per outpoint per block; TR-4 kept for every placed rung (R4); capacity counted per path (6.2) |
| a M3, b M4 | lock-height sends unclassified; payout bursts; reorgs; C unmeasured | lock-time items in the queue by feerate (R4); bursts bounded (1c); reorgs keep the set (R2) and class A runs first in, first out (R3); C derived and measured (6.2, T-7) |
| a M4 | `testmempoolaccept` is not a validity oracle | the local verifier is the admission check (T-1); the node is used at send time, with its refusal codes mapped in R5 |
| a M5, b M6 | storage deferred; both default towers fill; existing members' growth refused | the reservation per session (section 8); D-muttower-9, -10 and -11 answered |
| a M7 | "one tower of two" not shown; signet coins are free; known-key P2TR | section 9; signet stated in 6.4; known-key outputs cannot be on time for a stranger (section 2) |
| b M1 | mempool parents admitted; pins and eviction mismatched | only confirmed births and confirmed lock-time parents are scheduled or pinned (R2, R9); mempool triggers are class D |
| b M5 | the fee-paying tower waved away | section 7: paid children in the queue at their package feerate; bumps only within member allotments |
| b M7 | a local verifier stricter than consensus fails both towers together | T-1 is cross-checked against the node on final spends; an invalid mark needs the node's script refusal with inputs B deep (R5) |
| a L1 | a 300-second budget does not keep a tick out of the next block | no fixed budget: a new block preempts, class A first in, first out (R8); K stated with block-arrival probabilities (6.1) |
| a L2 | the host's own HTLC-timeout as a decoy rung 0 | it is one of X's at most 4 valid spends, with a fixed txid and zero fee: it ranks last and is refused alone (R2, R5) |
| a L3, b L5 | the 1242/2 quote is about the host's towers | section 13 says so |
| a L4 | the parse bound of 49 | D-towersched-13: 17 |
| b L1 | multi-input rungs undefined | X is the ladder's own outpoint (its first input); a backing input must be confirmed and unspent; a refusal on the backing falls back as TR-6 (iii) says |
| b L2 | reorgs; package limits | R2 keeps the set across reorgs; ancestor and package refusals are policy refusals (R5) |
| b L3 | anyone-can-spend P2TR exists | a stranger's ladder on such an output cannot be on time unless it created it (section 2) |
| b L4 | payout posting is decided ON | section 1b says ruling 36, on by default |
| a nit | 23,000 and 23,300 for one bound | one figure, 23,255, derived in section 2 |

---

## Appendix B. Review round 2: each finding and what changed

Reviews `rev406c` (c) and `rev406d` (d) of head `d8becce6`. Section numbers in this table are draft 3's.

| Finding | What it found | What changed |
|---|---|---|
| c H1, d H1 | the host fills Q = 4 with valid delay-leaf spends of `to_local` and second stages; the member's penalty is never admitted at either tower; the funding output has more than 4 co-signed spends | **Closed.** Slots per (X, path, lock class); a delayed rung 0 (d0 ≥ 2, forced by the leaf's CSV) is dropped before any signature check; section 4 proves per output kind that no other party can make an admitted spend in the member's slot; the distribution has a prompt slot of its own (R2, D-towersched-18; T-2 tests) |
| c H2 | "first seen" counted mempool sightings, so the host could strip tower cover from any revoked state | **Closed.** On time is h_s < c in the tower's chain; mempool sightings never count; section 5 walks `channel.md` 9.3 (R1, D-towersched-19; T-2 test: broadcast, revoke, evict, confirm 2,000 blocks later) |
| c H3, d H2 | a rung refused as a weaker conflict kept a place; 21 low-feerate pins (0.08 BTC once) held the queue | **Closed.** Refusals hold no place; conflicts are looked up, not re-sent; places only for untried items and rungs the own node holds, released on eviction, replacement, conflict or 3 stale blocks; cost recomputed per means (section 6, R4, R5, D-towersched-20; T-3 test) |
| c H4, d H3 | at 3 ms a check, background checks fall far behind; the decoy bound fails; no rung cap | **Closed with measured figures.** Checks measured at 78 µs (key path) and 160 to 193 µs (script path) [M]; 40 rungs a ladder, 128 per X; an invalid rung stops its ladder; two cores required (R11); decoys bounded by R10 to 3 × S_max (section 8; D-towersched-23, -25, -27) |
| c M1 | reservations are free to exhaust; 429 per 8 GiB contradicts 2,112 members | stated as a limit (11a item 2); the budget is sized to members: about 80 GB for 2,112 (section 12) |
| c M2, d M5 | MT-83's tests miss round 2's attacks; T-0 not named | MT-83 reworded: T-0 to T-7, with round 2's outcome tests named in T-2 and T-3 (section 13, section 14) |
| c M3, d L1 | "91%, else K = 2" leaves out check time and the tail | T_A includes checks and decoys; K = 1 for 92% to 96%, K ≤ 2 for 99.7% (section 9) |
| c M4, d M8 | K bounds the send, not the confirmation; a held rung is invisible; the 9,009 condition per path | TS-2 says so; `held_below_floor` logged; the price argument uses 12,195 items and the own node's measured rate; K counted on the own node (sections 7, 8, 9) |
| d M1 | the host's decoys miscounted by four times (four records a blob) | the uncapped figure corrected (about 63 minutes on one core); R10 makes it 0.14 s (section 8) |
| d M2 | the host predicts the penalty's txid and stores a junk-witness copy first | checks cached by wtxid; a txid is never marked invalid (R2; T-2 test) |
| d M3, c L1 | target-2 candidates live under T, not under the HTLC transaction | R2 step 1 says so |
| d M4, c L2 | "first seen" not persisted; restarts | h_s kept with the blob; class A once per X, kept; mempool plays no part (R1) |
| d M6 | a fixed reservation does not cover an active member's growth | the reservation is sized to the channel's revocation bound, 37.8 MB (section 12, D-towersched-21) |
| d M7 | penalties are one rung at 10 sat/vB under 10.3a | checked: `channel.md` 10.3a on main (`37c028c1`) has 4 rungs on targets 0 and 2 at 10, 20, 50 and 200 sat/vB, and 1 on target 1; the prices of section 6 use it, including the cases where rungs are dropped |
| c L3 | co-members can plant decoys on tree outputs | section 10 says so; bounded by R10 |
| c L4 | the smallest standard item is about 82 vB | 12,195 items a block (section 2) |
| c L5 | payout bursts and every-block rebroadcast | payouts rebroadcast round robin among themselves; the package rate measured (section 8) |
| c L6 | does the floor rule apply to class A? | yes: a class A rung below the floor becomes a queue item (R3) |
| d L2 | a reorganisation grants class A again | class A once per X for ever, kept (R1) |
| d L3 | the feerate of a multi-input rung | the fee from the confirmed amounts of all its inputs (definitions) |
| d L4 | row 3 unnamed; row 4 breaks the count | row 3 named in 1b; rows 4 and 28 open (D-towersched-24) |
| d L5 | the honest late-store bound | section 5: the member is online and holds the fulfil; its funds in T are its own key-path output |
| d L6 | two towers seeing at different times | section 5: each judged by its own h_s; the member counts each by its reply |
| c nit | "47,500 times V" mixes units | replaced by a table of costs per value band (section 6) |

---

## Appendix C. Question for the designer

This stays in the repository. Nothing is posted anywhere.

**Context.** In a SuperScalar factory the LSP (the host) co-signs every member's channel state and can publish any revoked state of its own. A member who is rarely online gives its pre-signed penalty and claim transactions to watchtowers. Our design (this note) makes a tower serve those transactions in a way no stranger can delay for free. It also proves that the host cannot crowd them out by storing spends of its own. What the host can still do is three things. It can breach during a fee spike above the member's highest pre-signed fee. It can pay to fill blocks at the member's fee for the whole window. And it can fill the towers' storage with free identities so that new members cannot get a tower. The first loses the member money unless the member is online or a tower pays fees. The second costs the host more than it gains. The third loses no money but refuses new members service.

**Question.** Is a member's watchtower meant to guarantee only that the member's pre-signed transactions are broadcast on time against anyone who does not pay more than they gain, with fee spikes chosen by the LSP left as the member's disclosed risk and tower capacity left to the market? Or must it also hold against the LSP itself in those cases: confirmation at any fee (which needs towers that pay fees from a member-funded allotment), and admission the LSP cannot exhaust (which needs paid or member-authenticated tower sessions)?
