# The tower's scheduling and admission under hostile load (design)

Design note, draft 2, 2026-12-24, job `towersched2`. **SAFE lane, documents only.** It changes no spec, code or test, except that it places one gate line in `docs/MILESTONE-PLAN.md` and its row in `docs/MILESTONE-TEMPORARY.md` (section 10). It proposes rule changes for the owner and for review (D-towersched-1 to D-towersched-17). **Built on tentative owner decisions (2026-12-07), to be compared with the owner's final answers.**

**Why draft 2.** Draft 1 (head `42686d92`) was rejected by two independent reviews, each with four Highs (`rev406a`, `rev406b`; appendix A maps every finding). Draft 1's invariant was false as stated: a ladder got priority when it was armed, not when its trigger confirmed; a rung refused for its fee kept its slot for ever; the rule never scheduled target-2 ladders, claims or payouts; and a check cost about 30 times what it said. This draft starts again from the duty. Nothing of draft 1 is kept because it was there.

**Read with:** `spec/watchtower.md` (2.2, 2.5, 2.6, 4, 11, 12), `PRESIGN-MAP.md` sections 1 and 4 (the inventory and the tower's procedure, with TR-1 to TR-8), `CLAIM-SAFETY.md` 5.1 and 6, `spec/exit.md` 3.1 and 4.4, `spec/channel.md` 7.5 and 10.3a, and the open drafts #370 (`GRIEFING-AUDIT.md` V8), #374 (LH-1, late blobs) and #348 (`TOWER-FEE.md`).

**Marks.** [S] the designer's posts. [C] spec or code on main at `37c028c1`. [PR] an open pull request. [R] reasoning or arithmetic here. [U] a figure not measured or checked at a primary source. [A] an assumption stated in section 6.3 or where it is used. [P] proposed here. Prices in dollars assume $100,000 a bitcoin [U].

**Words used once and kept.**
- **Outpoint X:** the one output a ladder's rungs spend.
- **Birth of X:** the block that confirms the transaction creating X. **First seen:** the first time the tower saw that transaction, in its node's mempool or in a block.
- **On time:** a ladder stored before its X was first seen; or a payout blob (one plaintext transaction with an absolute lock, `watchtower.md` 2.6) stored before its lock height.
- **Scheduled set of X:** the ladders on X the tower will ever send, at most Q = 4, fixed as section 3 says.
- **Feerate of a rung:** its fee divided by its virtual size, the fee computed from the confirmed amount of X (a package's feerate for a rung sent with its anchor-only child). Nobody can claim a feerate: the tower computes it.
- **Path:** the tower's own node, or one counted server (`PRESIGN-MAP.md` 4.1). **Send:** one rung to one path.
- **Placed:** accepted by the own node or by two counted servers (TR-4).
- **K:** a rung due while block h is the tip is sent with K = 1 if it reaches every path before block h + 1 arrives; K = k if before block h + k arrives.
- **W_blk:** a block's room, 1,000,000 vB (4,000,000 weight units, consensus).

---

## 0. The answer in plain words

**The new rule in three sentences.**
1. A ladder earns strict priority only once, in the block that confirms the creation of the outpoint it spends, and only if it was stored before that transaction was first seen; a block can create at most 23,255 P2TR outputs, so this class is bounded by the chain and the tower serves all of it at once.
2. Every other send (later rungs, rungs that open by lock time, rebroadcasts) waits in one queue ordered by the rung's own feerate, so anything served ahead of an honest rung pays at least that rung's feerate and is ahead of it in every miner's block as well.
3. Nothing else earns work: a mempool sighting, a store after the trigger was seen, a re-store, a copied spend and a rung below the relay floor take no slot and cost the tower at most a bounded check.

**The invariant as now stated** (section 6, with its assumptions):
- **TS-1, first sends.** An honest member's rung 0 is sent to every path within T_A seconds of its trigger's block reaching the tower, whatever any other party does with any coins and identities. At the required rate T_A ≤ 58 seconds, so K = 1 for about 91% of blocks and K = 2 otherwise. One party can slow it: the creator of the trigger (the host), by decoys under the same txid; that costs it nothing and the member nothing: rung 0 is still sent within 14 minutes (K ≤ 4 with probability 0.95, K ≤ 7 with probability 0.999), while a penalty's rung 0 stays the right rung until block c + 39.
- **TS-2, every later send.** An honest rung of feerate f due at h is held past block h + d only if each of those d blocks was filled with transactions paying at least f: someone paid at least W_blk × f in each, and the rung could not have entered any of them. So K = 1 + d.

**What a paying attacker pays.** A full block at the honest rung's feerate, for each block of delay, consumed (mined): 100,000 sat ($100) at 0.1 sat/vB, 1,000,000 sat ($1,000) at 1 sat/vB, 10,000,000 sat ($10,000) at 10 sat/vB. Penalty steps sit at 20, 50 and 200 sat/vB, so a delay there costs $20,000 to $200,000 a block. To make a tower miss a penalty's top rung takes at least 19 such blocks at the top rung's feerate: at least 47,500 times what the penalty is worth, and at most 38 BTC (section 5). The same payment delays every tower at once, so the second tower adds nothing against it; the price is what makes it hold.

**What cannot be promised.** K = 1 for first sends against the host's own decoys; anything on signet or testnet, where coins are free (section 6.4); and anything if no tower is up.

**The interim** (section 10): **do not split #381.** It stays a draft. Main keeps its present scheduler. The gate line, now placed in `docs/MILESTONE-PLAN.md` M2a and registered as MT-83: no balance above `UNPROTECTED_MAX` relies on a tower until pieces T-1 to T-7 of section 11 are merged with every hostile outcome test green.

---

## 1. The duty: what a tower must broadcast, and by when

### 1a. The constants (signet, `exit.md` 4.4) [C]

B = 3, A = 6, M = 14, W = 144, so `send_by_delta` = W − B − A − M = **121** and `rush` = ⌈A/2⌉ = **3**. The penalty profile (`channel.md` 10.3a; PRESIGN-MAP's PP) gives `to_local` and each second stage 4 rungs at 10, 20, 50 and 200 sat/vB, opening at **0, 39, 78 and 118** blocks after the trigger confirms; a payment output's ladder is 1 rung at 10 sat/vB. Claims (CLAIM-SAFETY 5.1) have 13 to 34 rungs, rung j at nSequence 1 + 2j, from 0.11 sat/vB up to p − 330. The host's own path on `to_local` and on a second stage opens W blocks after its transaction confirms.

### 1b. Every ladder kind

"Trigger" is either a confirmed spend that creates X (a birth) or a lock height on an X already confirmed. "Latest" is the last block in which the tower's send still does the job.

| Kind (PRESIGN-MAP row) | Trigger | Latest block for the send | Most per honest member, worst case | Who else can make the same kind of trigger cheaply |
|---|---|---|---|---|
| Penalty, target 0: `to_local` of a revoked host commitment T (row 12) | birth: T confirms at c | rung 0 at c; rung k from c + lock_k; the top rung (c + 118) must be in mempools by **c + 137**; nothing helps after c + 142 | 1 ladder, 4 rungs | nobody: only the host can publish a revoked T (it loses the penalty); a stranger cannot make a revoked commitment |
| Penalty, target 1: a payment output of T (row 12) | birth at c | rung 0 at c; **best effort**: the host's HTLC transaction may confirm first (`watchtower.md` 4.3) | 8 ladders, 1 rung each (4 pending each way, `channel.md` 7.5) | as target 0 |
| Penalty, target 2: the output of the host's HTLC transaction (row 12) | birth: the HTLC transaction confirms at s | as target 0, from s: top rung in by **s + 137** | 8 ladders, 4 rungs each | nobody: it needs the member's signature on the HTLC transaction (CH-24) |
| Claim ladder: the member's success spend on the host's current commitment (row 14; rows 15 and 16 continue it) | birth: that commitment confirms at c | rung 0 at c + 1 (nSequence 1); confirmed before **c + D** (D = 144), the top matures by c + 67 | 1 ladder (one released payment per channel, C2), up to 34 rungs, plus at most 4 backed rungs | nobody: only the host can publish its commitment |
| Cover rungs (row 18, if adopted) | as the claim | as the claim | 1 ladder, about 19 rungs | as the claim |
| Late ladders, LH-1 (row 20, #374 [PR]) | birth: a host commitment confirms at c after L; each rung also has nLockTime L + 12j | from L + 1 (or c); the last rung only from c + 132; before the host's own path opens at **c + 144** | 5 ladders (`to_local` and 4 host-offered outputs), 12 rungs | nobody: only the host |
| Payouts at E and the distribution transaction (rows 2 and 5; on by default, ruling 36) | lock height E on an X already confirmed; or the birth of X after E (a tree output published late) | from E + 1 while X is unspent; no fixed deadline (`PRESIGN-MAP.md` 4.1 item 4), B-28's race with a late host aside, which LH-1 covers | 2 at once (its channel payout and its spare payout once its path is out); a factory's whole set is 170 at 64 members (`exit.md` 3.1) | **anyone with confirmed coins** can make a transaction with lock time E (or any height) on its own outpoints |
| Tree transactions, the host's or member's commitments, the host's second stages, HTLC transactions (rows 1, 7 to 11) | — | **none**: a free tower never publishes them (`watchtower.md` 12; `PRESIGN-MAP.md` 4.2) | 0 | — |
| Hooked TRUC twin (row 17), P2A children (row 23) | — | named helpers or a fee-paying tower (#348) only; section 7 | 0 for a free tower | — |
| Sale steps and timed-layer poisons (rows 27, 28) | — | the real 1.0's receiving room; not in today's tower. When added they follow section 3 unchanged (births) | — | — |

Nothing a member relies on a tower for is left out: every row with a duty has a birth or a lock height that section 3 schedules.

### 1c. Honest loads, which size the tower

- **One member, one block:** at most **9** first sends (the breach block c: `to_local` and 8 payment outputs; one send per outpoint per block). Over a whole breach: 4 + 8 + 8 × 4 = 44 distinct rungs.
- **The tower's parse bound** is 49 ladders a blob, from the old 12-each-way limit. The channel now allows 8 payment outputs, so 1 + 2 × 8 = **17** is enough. T-0 lowers it (D-towersched-13); every per-blob bound below uses 17.
- **A mass breach** (the sizing case): a host with 33 factories of 64 members (`LADDERING.md`) breaches all 2,112 at once. That is 2,112 × 9 = **19,008** first sends, 2,112 × 8 = **16,896** target-2 steps in one block if every HTLC transaction confirms together, and 19,008 rebroadcasts a block while the ladders run (TR-4). Their commitments do not even fit one block (each is several hundred vB), so the first sends spread over two or more blocks; the chain bound of section 3 covers them anyway.
- **A shared end date:** a factory's payouts are at most its 170 transactions, and in fact at most one per unspent shared output; with the tree unpublished it is the distribution transaction alone. 1,000 factories ending at one height: at most 170,000 payouts, usually 1,000.

---

## 2. The core question: which events cost an attacker real money that it cannot reuse

A slot must be earned by something consumed. Each candidate, judged on that:

| Event | Can it be reused? | What it costs | Verdict |
|---|---|---|---|
| A store of a blob (any trigger) | yes: `delete` and store again | nothing; storage quotas per cheap identity | earns nothing |
| A mempool sighting of a trigger | yes: replace or let it drop | the incremental relay fee, about 11 sat at 0.1 sat/vB for 110 vB | earns nothing (best effort only) |
| A ladder on an old outpoint (other than a payout blob stored before its lock), or a re-store on a seen trigger | yes | nothing | earns nothing |
| A copied spend: a third party's mempool transaction stored as rung 0 | yes | nothing | earns nothing: it cannot be on time (its X was seen before the copy existed) |
| A rung below the relay floor, or refused as a weaker conflict | yes, for ever, if it held a slot (draft 1's H-b) | nothing | holds no slot (section 3, R5) |
| **The birth of an outpoint**: a confirmed transaction creating X | **no**: each outpoint is created once | 43 vB of block space for a P2TR output, plus 330 sat held (returned when spent, about 58 vB more) | **earns one first send, once** |
| **A mined transaction at feerate f** | **no**: its fee is paid and its input spent | its size × f | **what the queue's order rests on** |

**Why births work.** A P2TR output is 8 + 1 + 34 = 43 bytes, 172 weight units. A block holds 4,000,000, so **at most 23,255 P2TR outputs are born in one block**, for honest members and attackers together [R]. If first-send priority goes only to outpoints born in the block just found, the class is bounded by the chain, and the tower can serve all of it.

**How the tower tells the rightful ladder for X from a stranger's.** Validity is the proof: the rightful rung 0 is a valid spend of X, checked against X's confirmed amount and script, with no secret learned. Before X is first seen, only the signers of X's creating transaction know its txid: for a revoked commitment, the host and the member; for a tree output, the factory's members and host; for a stranger's own coin, that stranger. So on-time candidates on X can come only from those parties. After X is seen anyone can store under it, but such a store is not on time and earns nothing.

**First-stored wins, or member-authenticated wins?**
- *First-stored among all candidates, with a cap per outpoint:* the host knows its commitment's txid before the member stores its blob (it holds T from signing, the member stores at revocation), so it fills the cap with junk and locks the member out. Rejected; this is `watchtower.md` 11's reason for no cap per locator.
- *Member-authenticated:* the tower would have to learn who the member is (its channel or factory) before any breach, which loses BOLT 13's privacy, or take the host's word for it, which makes the host the gatekeeper of the member's own tower. Rejected.
- *First Q valid, deduplicated by rung-0 txid* (chosen): every honest outpoint has at most 4 distinct valid spends in total. A revoked commitment's payment output has the member's penalty and the host's two second stages, each a fixed txid because the member signed them with SIGHASH_ALL. A claim output has the member's claim and late ladders (and a cover ladder). A shared tree output has its tree transaction and its payout; the funding output has at most the root, the distribution and two closes. A stranger cannot make a valid spend of an outpoint it cannot sign for, and a copy of someone's valid spend has the same txid. So a cap of Q = 4 **valid** ladders, by store order among valid ones, can never push out an honest ladder. Junk costs only checks (section 4).

**Lock-time triggers.** A payout or a late rung falls due at a height. Anyone with confirmed coins can add items due at any height: one per outpoint per block. What exists on chain bounds the honest burst (section 1c); for the attacker the bound is the queue's order: to be served ahead of an honest rung it must pay that rung's feerate (below).

**Why the queue's order is feerate, and what that buys.** Every honest send after the first is a rung of known feerate. Order the queue by that feerate, highest first. Then a transaction served ahead of an honest rung r of feerate f pays at least f, has been checked as valid, and is accepted by the node. Two cases:
- the market clears below f: miners include every transaction paying f or more that fits, so the transactions ahead of r are mined, their fees paid and their outpoints spent. A block holds 1,000,000 / 111 = 9,009 rungs of the smallest size (one P2TR key-path input, one P2TR output: 444 weight units, 111 vB [R]); if more than a block's worth wait at f or more, the market is not below f;
- the market clears at f or above: r could not be mined in that block whatever the tower did.

So, provided the tower can send more than 9,009 items a block beyond its first sends, **each block of delay costs someone at least W_blk × f in mined fees**. Ordering by outpoint (draft 1) or by birth block fails this test: about 50,000 reusable outpoints win every round for nothing. Ordering by deadline fails too: the uploader writes its own locks, so it writes the earliest deadline.

**Conclusion.** Two consumed resources carry the design: births for first sends (bounded by the chain), and mined fees for everything else (priced by the honest rung's own feerate).

---

## 3. The rules [P]

**R1. On time, or best effort.** A ladder is on time if it was stored before its X was first seen. A payout blob (one plaintext transaction with an absolute lock, `watchtower.md` 2.6) is also on time if stored before its lock height; it has no higher rungs. No other ladder gets the second clause, so an encrypted blob stored under an old trigger is never on time. Every honest ladder is on time: penalties are stored at revocation, claims at release, late blobs at the update, target-2 ladders at revocation, payouts at join or at least before E. A ladder that is not on time goes to class D (R7). **A store whose trigger the tower has already seen is acknowledged with the flag `trigger_seen`** [P]: that tower does not count for that state or release (CH-20, G3), and the member's wallet sends the ladder itself. This closes the one honest late case: a host that publishes its current commitment, then revokes it or lets a payment be released on it.

**R2. The scheduled set of X, fixed once.**
- When X is born, the tower checks the on-time candidates stored under X's creating transaction (section 4's order) and admits the first Q = 4 whose rung 0 is a **valid spend of X apart from its time locks** (absolute and relative), in store order among valid ones, deduplicated by rung-0 txid.
- For a payout blob on an X already confirmed (stored after X's birth but before E), the check runs at upload, and it joins X's set while the set has room.
- Every admitted rung must also be standard by the node's relay rules (checked locally by T-1), so a node refuses it only for its fee, a conflict, finality or a full mempool.
- X must be a 34-byte P2TR (D-towersched-7): keyless outputs (P2A, anchors) would let strangers make valid spends, and the P2TR count is what bounds births.
- The set is fixed: apart from payout blobs stored before their lock, nothing joins it after X's birth while X is unspent; a re-store, a store after X was seen or a new session never adds to it. A reorganisation keeps it: X reappearing with the same txid has the same amount and script.
- A target-2 ladder is admitted only if the HTLC transaction it names spends an output of its blob's trigger T (a cheap structural check at s).
- A blob with two records on one outpoint is a `bad_record` as a whole.

**R3. Class A: births, at once.** When block b arrives, every X born in b with a scheduled ladder whose rung 0 is final in block b + 1 gets that rung 0 sent to every path, before anything else. Blocks are served first in, first out; within a block, highest feerate first. At most one rung per X per block: the highest-feerate scheduled rung among X's ladders (TR-6's "the one that pays more"). Class A is at most 23,255 items a block.

**R4. The queue: everything else, by feerate.** Every other due item waits in one queue, highest feerate first. An item is the current rung of a scheduled ladder: a step whose BIP 68 lock has opened; a rung whose absolute lock has opened (payouts from E, late rungs, a late rung 0 when c ≤ L); and the rebroadcast of a placed rung, every block, to every path (TR-4, kept). At most one item per X per block. At equal feerate a new rung goes before a rebroadcast, then a tower-specific random order. A step is never sent above its height schedule (TR-2, TR-3, TR-8 unchanged).

**R5. Refusals hold no slot.**
- Below the floor: a rung whose feerate is below the lowest current floor reading among the counted paths is not sent at all. It is compared again at the next block, locally, with no send. One source reporting a high floor holds nothing back; a source reporting a low one costs sends of rungs that rank last.
- A refusal as a weaker conflict (another spend of X pays more): the rung stays scheduled and is re-sent by R4 at its feerate. The transaction ahead of it pays more, so it too is ahead in miners' order.
- A non-final refusal steps that path down only (TR-4).
- A refusal because the node's mempool is full is treated as below the floor.
- A script or signature failure (`mandatory-script-verify-flag-failed`) on a rung whose inputs are all confirmed B deep marks **that rung** invalid for good; the ladder goes on (rev406a M1).
- Missing or spent inputs stop nothing. A ladder stops only by `watchtower.md` 4.3: its outpoint spent B deep, on two counted sources (`PRESIGN-MAP.md` 4.1 item 1).

**R6. Checks, in this order** (section 4 bounds each):
1. class A, round 1: one candidate per X born in the block just found;
2. background: every higher rung of every scheduled ladder, first in by birth, so each rung is checked long before it falls due;
3. class A, further rounds: X's remaining on-time candidates, one per X per round, at random within X;
4. upload checks of plaintext lock-time blobs (payouts), round robin by session;
5. class D.

**R7. Class D: best effort.** Stores after the trigger was seen, early rung 0 on a mempool trigger (4.2's MAY), and their checks run with what is left, round robin by session. No promise covers them.

**R8. The tick.** A new block starts work at once and does not wait for the last tick to end. The unfinished class A of earlier blocks goes first; the queue keeps its order across blocks. There is no fixed cap: capacity is what the hardware does (section 6.2).

**R9. Pins.** A blob is held past `retain_until` only while it holds a scheduled ladder whose X is unspent, and at most until its last rung's lock has passed by 2,016 blocks (a payout: E + `max_retention`). Pinned blobs count against the session's quota (section 8).

---

## 4. The verification cost: every check paid for or bounded

Figures: a check (sighash plus one Schnorr verification, the blob decrypted once) is taken as **at most 100 µs** [U, about twice the usual libsecp256k1 figure; T-1 measures it]. The tower gives checks **two cores** [P]. The storage budget is 8 GiB (`watchtower.md` 11), and a state blob is at least 1,024 bytes, so at most 8,388,608 blobs [R].

| Check class | What bounds it | Worst case [R] | Who can fill it |
|---|---|---|---|
| Class A, round 1 | one candidate per X born in the block | 23,255 × 100 µs = **2.3 s** a block | births only (consumed) |
| Background (higher rungs) | births × Q × the most rungs a ladder has (34) | 23,255 × 4 × 34 = 3,162,680 checks = 316 s a block, under one core's 600-second mean interval, so it never falls behind; a member's next rung falls due 2 blocks (claims) to 39 blocks (penalties) after birth | births only (consumed); a full block of births at that size costs 1,000,000 vB × the market |
| Class A, further rounds | candidates stored on time under one trigger: only its signers | the host's decoys under the member's T: at most one candidate per outpoint per blob, so at most 8,388,608 on the member's X, 839 s on one core | **the host** (free); see below |
| Upload checks | per-session rate limits | its own budget; it cannot take time from classes A or background | anyone; liveness of payout uploads only |
| Class D | what is left | none promised | anyone |

**The host's decoys** (the one free delay). The host stores blobs under its own commitment T before the breach, each with an invalid candidate on the member's X. The member's candidate sits at a random place among them. In the worst case it is checked after 839 s on one core: about 1.4 mean block intervals. Block arrivals are Poisson [A], so the number of blocks in 839 s is at most 3 with probability 0.946 and at most 6 with probability 0.999: **K ≤ 4 with probability 0.95, K ≤ 7 with probability 0.999** [R]. A penalty's rung 0 stays the scheduled rung until c + 39, so this delay changes no rung and loses nothing; target 1 (best effort) races the host's HTLC transaction for that much longer; a claim starts that much later and still matures by c + 67, far inside c + 144.

**A colluder in the breach block.** A party that gets 23,255 P2TR outputs of its own into block c, each with a pile of on-time decoys, adds one check per pile per round. Round robin per outpoint means the member's X is still checked after at most its own D_X rounds; the work before it is at most the whole store, 8,388,608 blobs × 4 candidates (a 1,024-byte blob holds at most 4 ladder records of the smallest size, 209 bytes [R]) = 33,554,432 checks = 3,355 s on one core. Then K ≤ 16 with probability 0.9998, and the chance of 39 blocks in that time is about 10⁻¹⁶. Still no rung changes. The colluder pays a full block of outputs (consumed); the host pays nothing.

**Invalid higher rungs.** A scheduled ladder can carry an invalid rung k. It fails its background check once and is marked (R5). Each X yields at most Q × 34 such checks, and only born outpoints carry ladders with higher rungs (a payout blob is one transaction, checked at upload), so each check uses up part of a birth. Background checks are bounded by births, as the table shows, so a member's rung is checked before it falls due.

**Strangers' piles under their own triggers.** Mempool-only triggers earn no check (class D). Confirmed ones cost a transaction each, and their piles run in further rounds, after background, one candidate per outpoint per round. A member whose X has no host decoys is checked in round 1: **K = 1 against every party but the host** for the check.

**An option against the host's decoys** (D-towersched-12): at most 2 blobs per (session, locator), which is all an honest member needs (a claim blob and a late blob on one host commitment). Decoys then need sessions, which per-prefix caps limit; but prefixes are cheap (draft 1, section 2), so it narrows the bound without closing it. Recommended as cheap hardening, not as the bound.

---

## 5. The attacker with coins, recomputed

**First sends cannot be delayed by coins.** Class A is at most 23,255 items a block and the tower serves all of it. Filling it costs a full block of P2TR outputs at the market rate (1,000,000 vB × the market, consumed) and delays no honest first send. It only takes capacity from the queue, which the required capacity covers (section 6.2).

**Every later send costs W_blk × f a block of delay, consumed.** f is the honest rung's own feerate:

| Honest rung's feerate | Cost of one block of delay (mined fees) | In dollars [U] | Typical honest rung there |
|---|---|---|---|
| 0.1 sat/vB | 100,000 sat | $100 | a payout at R on signet; delaying it loses nothing while LH-1 covers B-28 |
| 1 sat/vB | 1,000,000 sat | $1,000 | a low claim rung |
| 10 sat/vB | 10,000,000 sat | $10,000 | penalty rung 0 (but rung 0 is class A); late rung 0 |
| 20, 50, 200 sat/vB | 0.2, 0.5, 2 BTC | $20,000, $50,000, $200,000 | penalty steps |

- **Consumed or reusable?** Consumed each block: the transactions ahead of the honest rung are mined, their fees paid and their outpoints spent. A transaction that is never mined (the market stays above it for two weeks, then it expires) did not delay a minable rung. Two exceptions: a miner recovers the fees in the blocks it mines itself (a share α of them), so its cost is about (1 − α) times the table; and on signet and testnet coins are free (section 6.4).
- **Defeating a penalty.** The top rung opens at c + 118 and must be in by c + 137, so the attacker must hold it back 19 blocks. Its feerate is min(200 sat/vB, V / (2 × size)) under the half-value cut; with a rung of at most 200 vB [R] that is at least min(200, V/400). The cost is at least 19 × 1,000,000 × min(200, V/400) sat, which is **at least 47,500 × V**, and at most 38 BTC, the cap reached at V ≥ 80,000 sat. Keeping the market above rungs 0 to 2 for the 117 blocks before costs more again.
- **Defeating a claim.** The top matures by c + 67 and must confirm before c + 144: 77 blocks at (p − 330)/152 sat/vB. For p = 10,000 sat that is 77 × 1,000,000 × 63.6 sat, about 49 BTC.
- **These costs are shared, not per member.** One flood delays every rung at or below f, at every tower. It is the price of a fee market at f, which every Bitcoin user faces and which the ladders were built to climb.

**The host, and members of the same factory.**
- They own no outpoint in the tree alone: every shared output needs every signer under it, so its valid spends are a fixed handful (R2). They can publish tree transactions at their own cost; that creates births whose payouts are honest work, at most 170 a factory.
- Only the host knows a member's trigger before it is seen, so only the host can plant decoys (section 4). That is free and bounded: K ≤ 4 with probability 0.95, and no rung changes.
- A member knows its own channel's host commitments and can plant decoys there, which only slows its own ladders.
- The host's coin attacks are priced as above. It gains at most what the member's ladder would recover, against a cost of at least 47,500 times that.
- **Against #370's assumptions.** `GRIEFING-AUDIT.md` V8 treats griefing through towers as storage (V8a, V8b) and probing (V8d). Decoys are a new row of the same kind: free, no loss, a bounded delay. It should be added as V8f: "host decoys under the member's own trigger: rung 0 within 14 minutes, K ≤ 4 with probability 0.95; target 1's race longer by as much; nothing lost". The storage rows are answered in section 8.

---

## 6. The invariant

### 6.1 Statement

> **TS-1 (first sends).** At a running tower that meets assumptions A1 to A10: for every on-time ladder of an honest member whose outpoint X is born in block c, with rung 0 final in block c + 1, rung 0 reaches every path within T_A = 23,255 / r seconds of block c reaching the tower, where r is the tower's send rate per path. With r ≥ 400 sends a second, T_A ≤ 58 s: **K = 1 unless block c + 1 arrives within T_A (about 9% of blocks), and K = 2 otherwise** (K = 1 + the blocks found in T_A). This holds whatever any number of parties do, with any coins and any network identities, with one exception: the signers of X's creating transaction (the host, for a commitment or an HTLC transaction) can delay the check by decoys, by at most 839 s of one core's checks (section 4).
>
> **TS-2 (every later send).** For every scheduled rung r of feerate f due while block h is the tip, and every rebroadcast of a placed rung: r is sent to every path while h is the tip unless the items ranked ahead of it exceed the capacity left after class A. That capacity is more than a block's worth of the smallest rungs (9,009), so in every such case the next block is filled with transactions paying at least f: a block r could not have entered, whose fees, at least W_blk × f, someone paid and lost. **K = 1 + d, where d is the number of such blocks.** A real fee spike counts the same way: then the public paid.

So K = 1 cannot be promised against a party who pays; what can be promised is the price, consumed every block, and that the tower never holds an honest rung behind a transaction that pays less.

### 6.2 Capacity, and how it will be measured

- **Required** [P]: C_req = 23,255 (class A) + 16,896 (the mass breach's steps) + 19,008 (its rebroadcasts) = **59,159 sends per path per block**, and a rate of **r ≥ 400 sends a second per path**, so class A takes at most 58 s and the whole honest peak about 148 s.
- **The cost bound also needs** the capacity beyond class A to exceed one block of the smallest rungs, 9,009. It does: 59,159 − 23,255 = 35,904.
- **Not measured** [U]: whether Bitcoin Core's `sendrawtransaction` takes 400 a second, and what public servers allow (they may cap broadcasts far below that). **T-7 measures both**, on the reference hardware and on CI. If the measured rate r is lower, T_A = 23,255 / r and TS-1's K follows that formula. If public servers cap broadcasts, the operator runs its own second node or a server it controls (D-towersched-15).
- **The checks:** t_check ≤ 100 µs on two cores [U, P]; T-1 and T-4 measure it.

### 6.3 Proof sketch and assumptions

**Assumptions.**
- **A1.** The tower's node is synced, and at least two counted servers answer (`PRESIGN-MAP.md` 4.1).
- **A2.** Capacity as in 6.2, measured (T-7).
- **A3.** A check takes at most 100 µs, with two cores for checks (T-1, T-4).
- **A4.** The storage budget is 8 GiB and a blob is at least 1,024 bytes.
- **A5.** Consensus: a block holds at most 4,000,000 weight units; a P2TR output is 172 of them.
- **A6.** Miners take the transactions of highest feerate (ancestor or cluster feerate) that fit.
- **A7.** Core's mempool keeps an accepted transaction until it is mined, replaced by one paying more, conflicted by a block, expired (two weeks) or evicted from a full mempool, lowest feerate first.
- **A8.** The member stores on time (R1), and its wallet acts itself on `trigger_seen`.
- **A9.** Every feerate is computed by the tower from confirmed amounts.
- **A10.** No honest outpoint has more than 4 distinct valid spends (R2's list).

**Sketch of TS-1.**
1. Class A holds only outpoints born in one block, so it has at most 23,255 items (A5).
2. Their round-1 checks take at most 2.3 s (A3).
3. The member's ladder is on time (A8) and valid, so R2 admits it: nothing can push it out (A10).
4. Its sends take at most T_A (A2).
5. Strangers' stores under T are not on time, so they never enter class A. Their own triggers add at most one round-1 check per outpoint born.
6. Only the signers of T can add on-time candidates on X, so further rounds involve only the host, bounded by A4.

**Sketch of TS-2.**
1. Items ahead of r in the queue are class A (bounded as above) or items of feerate at least f (R4).
2. Each such item is valid (background check, R6), standard and final, and is either accepted by the node or held back by an accepted spend of the same outpoint that pays more (R5); anything else holds no slot. At most one item per outpoint, so each stands for a distinct accepted transaction paying at least f.
3. If they exceed the capacity left, more than 9,009 such transactions wait, more than a block's worth. By A6 the next block is filled with transactions paying at least f, so it carries at least W_blk × f of fees and has no room for r.
4. By A7 they leave only by being mined, replaced by one paying more (which then counts in their place), expired after two weeks of fuller blocks, or evicted from a mempool full at that feerate; none of these makes room for r.

### 6.4 What is not promised

- **The host's decoys:** K for the first check is not 1 (section 4); nothing is lost.
- **Target 1** stays a race with the host's HTLC transaction, as `watchtower.md` 4.3 says.
- **Class D**: stores after the trigger was seen, and early sends on a mempool trigger.
- **Signet and testnet.** Gazpacho runs only there (`watchtower.md` 3.2). Faucet coins are free and testnet4 coins can be mined at minimum difficulty, so the prices of section 5 are paid in coins of no value. What still holds there: class A's chain bound (TS-1 entire), the queue's order (no honest rung behind a cheaper transaction), and the block-room bound on how fast a flood drains. What does not: the economic floor of TS-2. No balance of value exists there.
- **Short block intervals:** K counts blocks, which arrive at random. The probabilities above use exponential intervals [A] (`PRESIGN-MAP.md` TR-7's model).
- **A tower that is down** promises nothing. That is what the second tower and the member's own watcher are for.

---

## 7. Fees: a rung that will not relay at its fee

- **Penalty, claim, late and cover rungs** carry their fee inside and have no anchor (CH-17, CS, LL). A rung below every path's floor is held with no slot and compared again each block (R5). The tower can do no more: in a spike above the top rung, the member's protection is its top rung, as each ladder's design already states.
- **Payouts and the distribution transaction** (R + P2A): the free tower sends each with its pre-built anchor-only child as a 1p1c package, ranked by the package's feerate. Above R it cannot add a paid child. **Consequence:** in a spike an away member's payout waits for the market to fall; B-28's race with a late host is LH-1's to close.
- **Fee-paying towers (#348, M8b), in scope only at the edges:**
  - a paid child goes in R4's queue at its package's feerate and counts against capacity like any send;
  - a bump order is honoured only within the member's allotment (PSM-4) and #348's per-member and per-incident caps, never from a pool strangers can draw on. A ladder admitted under R2 is not a bump order, so a stranger's "valid" ladders cannot spend the tower's coins;
  - the rest of #348 (its float, its signer, its roles) is unchanged by this note.

---

## 8. Storage: strangers' blobs, lifetime, quotas, `extend`

The schedule no longer depends on storage, except for the decoy bound (section 4). What remains is capacity: who can make a tower refuse.

- **The liveness hole** (rev406a M5, rev406b M6). Under `watchtower.md` 11, existing sessions may store until the whole budget is used. So a stranger who opens sessions early and then fills the budget makes every member's next state blob be refused. CH-20 then holds payments above `UNPROTECTED_MAX`: no money is lost, but payments wait, a refusal in effect (D-norefuse-0). One free set of identities does this to both default towers.
- **Fix: a reservation per session** [P]. Each session reserves a fixed share of the budget at `session_open`, and `session_open` is refused once no reservation can be made. A session's growth up to its reservation can never be refused, so strangers can stop a tower taking **new** members, never an existing member's updates. The share is the operator's sizing: about 20 MB per 1,000 payments per tower (the owner's limit) gives about 429 full reservations per 8 GiB (8,589,934,592 / 20,000,000). A public tower needs a budget sized to its members (D-towersched-3).
- **Lifetime per blob:** unchanged, `retain_until` ≤ tip + `max_retention` (52,560) at each store or `extend`.
- **`extend`:** kept. Members need it (2.5); a lifetime cap without `extend` is the same as re-storing for a stranger with free quotas.
- **Pins:** R9. A coinless stranger's blob is never pinned, because it holds no scheduled ladder.

**The open rows, answered.**
- **D-muttower-9** (`extend` holds data for ever at no cost): true, and it stays true. It no longer reaches the schedule, the pins or an existing member's growth (the reservation). What is left is new-member capacity, answered by the budget's size, the reservation and the paid tier (AF-38).
- **D-muttower-10** (a stranger's 3.1-year passive hold breaks #370's one-year assumption): only scheduled ladders are pinned, so a coinless stranger's passive hold is back to one year. Its active hold by `extend` is for ever, free. #370's V8b should say "for ever, by `extend`, at no fee".
- **D-muttower-11** (#381's bound can release a blob before #374's late rungs open): a late blob is pinned from the birth of its outpoints until its last rung's lock plus 2,016 (R9). Before that birth it is an ordinary blob the member keeps alive by `extend`. Whichever of #374 and T-5 lands second applies it.

---

## 9. "Needs one working tower of two"

| Attack | Hits both towers at once? | Is the promise kept? |
|---|---|---|
| Coinless floods, copied spends, old-trigger stores, re-stores | they reach no schedule at either | kept |
| A feerate flood (section 5) | yes: the same transactions delay both, for one price | kept only as a price: at least W_blk × f a block, consumed once for both; the second tower adds nothing against it |
| A class A flood | yes | kept: chain-bounded, served at both |
| The host's decoys | yes (it can store at both, free) | kept: no loss at either (K ≤ 4 at 0.95) |
| Storage filling | yes (one set of free identities) | kept for existing members (reservation); new members refused at both |
| Equal-feerate ties | — | broken by a tower-specific random order (R4), so one tie does not rank the same at both (rev406a M7) |

The member's own watcher (`exit.md` 6.6) holds the same ladders and stands outside both towers' queues.

---

## 10. The interim, and the gate

**What a stranger can do in each state.**

| State | Per-block work | What a coinless stranger can do |
|---|---|---|
| **Main today** (`core/tower/sched.c` at `37c028c1`) | every running ladder, every tick; no cap, no validity check, no time budget; `program/tower/main.c` sends each in turn | store ladders under any public T naming its real outputs; they run until those outputs are spent B deep, often months. At about 1 ms a send [U], about 600,000 such ladders (one session's 20,000-blob quota holds them) make one tick last a block. Pins hold blobs for ever. |
| **#381 as it stands** (`7dd67ccf`) | a cap of 4,096 sends a block, in rounds by network prefix | about 80,000 prefixes starve a member past its window; prefixes are free or cheap |
| **The split draft 1 proposed** (#381 without the cap) | linear in what is due, but no cap and no budget | about 11.4 million ladders (about 2.1 GiB, 12 sessions) make one tick outlast the 19-block window |

**Recommendation** (D-towersched-14):
- **Do not split #381.** It stays a draft, not merged; its sound parts are inputs to T-2 to T-5.
- **Main keeps its present scheduler**, which is best effort.
- **The gate**, now placed in `docs/MILESTONE-PLAN.md` M2a's DONE-WHEN with its `[MILESTONE-ONLY]` marker MT-83, and its rows in `docs/MILESTONE-TEMPORARY.md`. Until T-1 to T-7 below are merged with every hostile outcome test of section 11 green, no tower acknowledgement counts toward any balance above `UNPROTECTED_MAX`: not for CH-20, not for G3's release, not for row 151's payout backup.
- **Nothing relies on a tower today.** The balance gate is shut and balances are off, so the interim risk is to test runs only.
- **An option for the coordinator:** commit `e9ec952d` alone (tests that kill the original survivors). It changes no behaviour and helps M5's deep checks. It touches `tests/hostile/ctest-manifest.json`, so it needs its own CI-change review.

---

## 11. The build pieces, in order

One commit each, SAFE lane, T-0 (the spec) first. Each outcome test checks what is sent, when, and what is never sent.

| Piece | What | Outcome tests, under each adversary |
|---|---|---|
| **T-0** | Spec: `watchtower.md` 4, 11, 14 carry R1 to R9, TS-1 and TS-2, the reservation and `trigger_seen`; the parse bound 17; THREAT-MODEL-2 rows; #370's V8b and a V8f row | docs checks |
| **T-1** | A local verifier: BIP 341 sighash and Schnorr checks, valid apart from time locks, for every spend shape a tower holds; cross-checked against the node's `testmempoolaccept` on final transactions (checklist 30) | builders' vectors verify; each with one flipped byte fails; agreement with the node on 10,000 random final spends; t_check measured |
| **T-2** | Births: first-seen per txid; on time; the scheduled set (Q = 4, valid, store order, rung-0 txid); class A first in, first out; `trigger_seen`; P2TR only; target 2 spends an output of T | coinless: copied mempool spends, old-trigger stores, re-stores, stores after seen, P2A and anchor outpoints, target 2 naming any txid: **0 class A sends, 0 pins**, and the member's rung 0 at c. Coins: a block of 23,255 born outpoints with valid on-time ladders: every honest rung 0 still at c. Host: 8,388,608 decoys under T: rung 0 within 839 s of checks |
| **T-3** | The queue: feerate from confirmed amounts; one item per outpoint per block; new before rebroadcast; TR-4 to every path; R5's refusals | an attacker with V accepted items at feerate ≥ f each block: the member's step at f late only in blocks where V exceeds the capacity left; items below f: never late; zero-fee and below-floor rungs: 0 sends; a lock-time burst of 10⁶ payouts at 0.1 sat/vB on old outpoints against a penalty step at 20: the step at its height; a reorg keeps the set |
| **T-4** | The check order and budgets of R6; background checks; an invalid rung marked, the ladder kept | 10⁶ invalid high-feerate rungs: none sent, the member's due rung checked before due; strangers' piles under their own confirmed triggers: the member's rung 0 in round 1 |
| **T-5** | Storage: the reservation per session; pins by R9; late blobs pinned from birth; plaintext freed on release | strangers fill the budget: an existing member's session still stores, a new session is refused `quota_full`; D-muttower-10's shape released at `retain_until` + 1; a late blob kept past `retain_until` until last lock + 2,016 |
| **T-6** | Regtest under each adversary end to end: coinless floods, the feerate flood, a class A flood, the host's decoys, a mass breach of 2,112 members, Tor and many prefixes | each asserts the member's payout script receives every swept amount less the rung's fee, to the satoshi, and every first send made while c is the tip |
| **T-7** | Measure the rate r per path (own node, each server) and t_check; the tick of R8 (a new block preempts; class A first in, first out); the required capacity checked | fails if class A of 23,255 takes more than T_A at the measured r, or if the measured r is below 400 a second without the terms saying so |

Heavy runs (full mutation of the changed lines, long fuzzing of the blob parser and the verifier, full valgrind) run on GitHub's runners.

---

## 12. Questions for the owner

Draft 1's questions keep their numbers; superseded ones say so.

- **D-towersched-1 [CRITICAL] What earns a slot** (amended). — Position: network identity is cheap; draft 1's "a valid spend of a confirmed P2TR outpoint" was false as stated (armed time, refused rungs). — Options: (a) births for first sends and feerate for the rest (this draft); (b) draft 1's outpoint turns; (c) payment first; (d) membership. — **Recommendation: (a)**: first sends become chain-bounded, every other delay costs a mined full block at the honest rung's feerate, no honest cost, no privacy loss. — Revisit if T-7 measures a rate far below 400 a second.
- **D-towersched-2 [OPTIONS] How validity is checked** (amended). — Options: (i) the node only; (ii) a local verifier (T-1) for admission and background checks, the node at send time; (iii) Bitcoin Core's kernel library. — **Recommendation: (ii)**, built before T-2 goes live: the node refuses non-final rungs, so it cannot check payouts, claims or late rungs before their locks (rev406a M4). — Revisit if a stable kernel interface for script checks ships.
- **D-towersched-3 [OPTIONS] Storage held by strangers** (amended; answers D-muttower-9 and -10). — Position: storage no longer reaches the schedule; it can stop new members, and without a fix existing members' growth. — Options: (i) a reservation per session plus quotas and `extend`; (ii) a hard lifetime with no `extend` (the same as re-storing for a stranger); (iii) a paid tier (AF-38). — **Recommendation: (i) now; (iii) stays AF-38.** — Revisit when the public tower's real load is known.
- **D-towersched-4 [OPTIONS] The unit of fairness** — **superseded by D-towersched-10.**
- **D-towersched-5 [UNCLEAR] A member's blob stored after its trigger was seen** (amended). — Position: class D, no promise; `trigger_seen` tells the wallet, which acts itself and does not count that tower. — Options: as stated; a grace period after first seen (copies and old-trigger stores would use it). — **Recommendation: as stated.** — Revisit if signet shows honest late stores.
- **D-towersched-6 [OPTIONS] Splitting #381 now** — **superseded by D-towersched-14** (recommendation reversed).
- **D-towersched-7 [OPTIONS] Only P2TR outpoints are scheduled** (kept). — Position: every honest target is P2TR; keyless outputs let strangers make valid spends, and P2TR's 172 weight units are what bound births. — Options: P2TR only; any script. — **Recommendation: P2TR only.** — Revisit if a ladder kind ever spends another output type.
- **D-towersched-8 [UNCLEAR] The capacity a public tower must have** (amended). — Options: C_req = 59,159 sends per path per block at r ≥ 400 a second (section 6.2); a figure stated in `tower_terms`; none. — **Recommendation: the derived figure for the project's tower, measured by T-7, and stated in `tower_terms` by others.** — Revisit with T-7's measurement.
- **D-towersched-9 [OPTIONS] "Rebroadcast every block"** — **superseded by R4**: TR-4 is kept (every path, every block) inside the feerate queue (rev406a M2, rev406b M2).
- **D-towersched-10 [CRITICAL] The order after class A.** — Options: (a) by the rung's feerate; (b) by the outpoint served least recently (draft 1); (c) by birth block; (d) by deadline. — **Recommendation: (a)**: anything ahead of an honest rung pays at least its feerate and is ahead in miners' order too, so a delay costs a mined block at that feerate; (b) and (c) are won by reusable outpoints, (d) by self-written locks. — Revisit if miners stop ordering by feerate.
- **D-towersched-11 [OPTIONS] Candidates per outpoint.** — Options: the first Q = 4 valid, by store order, deduplicated by rung-0 txid; first-stored with a cap (the host locks the member out); member-authenticated (privacy loss or a host gatekeeper); Q = 1. — **Recommendation: Q = 4 valid**: every honest outpoint has at most 4 valid spends. — Revisit if a ladder kind adds a fifth valid spend of one outpoint.
- **D-towersched-12 [OPTIONS] The host's decoys under its own trigger.** — Position: free, no loss, a bounded delay. — Options: accept the bound; add at most 2 blobs per (session, locator); paid sessions (AF-38). — **Recommendation: accept, and add the 2-blob cap as cheap hardening.** — Revisit if T-4 measures checks above 100 µs.
- **D-towersched-13 [OPTIONS] The parse bound.** — Options: keep 49 ladders a blob; lower it to 17 (8 payment outputs, `channel.md` 7.5). — **Recommendation: 17, in T-0** (rev406a L4): it shrinks every per-blob bound about 3 times. — Revisit if the channel's limit rises.
- **D-towersched-14 [OPTIONS] The interim.** — Options: (i) no split; #381 stays a draft; main keeps its scheduler; the gate placed now; (ii) draft 1's split with the gate; (iii) keep #381's cap and merge it. — **Recommendation: (i)**, with the coordinator free to land the test-only commit `e9ec952d` alone. (ii) leaves per-block sends unbounded; (iii) is starved by cheap prefixes. — Revisit when T-7 merges.
- **D-towersched-15 [UNCLEAR] Public servers' broadcast limits.** — Position: TR-4 sends every rung to every path; at 400 a second public servers may refuse [U]. — Options: measure them (T-7); the operator's own second node or a server it controls; send to servers in feerate order at their own limit. — **Recommendation: measure; meanwhile the operator's own second path, and servers in feerate order at their limit.** — Revisit with T-7.
- **D-towersched-16 [OPTIONS] Fee-paying towers (#348).** — Options: paid children in the same queue at their package feerate, bump orders only within member allotments (section 7); a separate budget. — **Recommendation: the same queue**, so the ordering argument covers them. — Revisit with #348's FT pieces.
- **D-towersched-17 [UNCLEAR] Test networks.** — Position: coins are free on signet and testnet, so TS-2's price is paid in coins of no value; class A's bound and the queue's order still hold. — Options: state it (this note); add an identity cost on test networks (cheap identities make it hollow). — **Recommendation: state it.** — Revisit before any network where coins have value.

**Register rows** (the coordinator adds them):
- `| see text | [CRITICAL] D-towersched-1 (amended) First sends earned by births (chain-bounded, 23,255 a block); everything else by the rung's feerate; replaces draft 1's admission and #381's cap and prefix rounds | PROPOSED | PR #406 |`
- `| see text | [CRITICAL] D-towersched-10 The queue's order is the rung's feerate | PROPOSED | PR #406 |`
- `| see text | [OPTIONS] D-towersched-2, -3, -5, -7, -8, -11 to -17 as listed in TOWER-SCHEDULING.md section 12 | PROPOSED | PR #406 |`
- D-towersched-4, -6 and -9: superseded. D-muttower-8, -12 and -13: superseded by D-towersched-1 and -10 if adopted. D-muttower-9, -10 and -11: answered in section 8.

---

## 13. The designer's posts

- **Covered.** The member's promise is to "come online at least once in the lifetime of the factory" (topic 1143 post 3 [S], as `exit.md` quotes it); only a tower or an always-on watcher meets it for a member that is rarely online. In topic 1242 post 2 the designer says "the LSP is assumed to have very high uptime, and to have watchtowers with uptime uncorrelated with their actual LN node" [S]: that is about **the host's** towers. Applying the same idea to members' towers is our reasoning [R], not the designer's (rev406a L3, rev406b L5).
- **Not covered.** Admission, scheduling, quotas, fairness between a tower's clients, and paying a tower. Every rule here is ours [R].

---

## Appendix A. Review round 1: each finding and what changed

Reviews `rev406a` (a) and `rev406b` (b) of head `42686d92`.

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
