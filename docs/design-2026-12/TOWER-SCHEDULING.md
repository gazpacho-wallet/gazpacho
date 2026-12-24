# The tower's scheduling and admission under hostile load (design)

Design note, 2026-12-24, job `towersched`. **SAFE lane, documents only.** It changes no spec, code or test. It proposes rule changes for the owner and for review (D-towersched-1 to D-towersched-9). **Built on tentative owner decisions (2026-12-07), to be compared with the owner's final answers.**

**Why this note exists.** PR #381 ("Tower: tests that kill the surviving mutants") began as tests. Its first review found a real hole on main: a stranger could make a tower hold blobs for ever. Four fix rounds followed, each in code, and each review broke the last round's fix: a time bound; a per-block quadratic; a cap of 4,096 sends a block that let 16 coinless prefixes starve a member; then "one place per network prefix per round", which round 4's reviews broke again. Patching is not converging. The project rule is that a design touching money is written and reviewed before it is built. This is that design.

**Read with:** `spec/watchtower.md` (sections 2.2, 2.5, 4, 11), `spec/exit.md` 4.4 and 5.4, `spec/channel.md` 7.5 and 10.3a, `PRESIGN-MAP.md` section 4 (the tower's procedure), `CLAIM-SAFETY.md` (claim ladders), `THREAT-MODEL-2.md`, the open drafts #370 (`GRIEFING-AUDIT.md`), #374 (LH-1, late blobs, `spec/watchtower.md` 2.7 on its branch) and #348 (`TOWER-FEE.md`), PR #381's body at head `7dd67ccf` and the review file of its rounds 0 to 2 (reviewer b).

**Marks.** [S] the designer's posts, as quoted in the specs cited. [C] spec or code on main at `37c028c1`. [PR] a pull request's text or head, not merged. [R] reasoning here. [U] a price or figure not checked at a primary source. [P] proposed here.

**Words used once and kept.**
- **Ladder:** a list of pre-signed transactions (rungs) that each spend the same one outpoint at rising fees. Rung k carries a BIP 68 relative lock, so nobody can send it early (`exit.md` CH-17).
- **Trigger:** the transaction whose appearance makes a ladder needed: the revoked commitment T for targets 0 and 1, the host's HTLC transaction for target 2 (`watchtower.md` 4.2).
- **Backing outpoint:** the one outpoint a ladder's rungs spend.
- **Send:** one submission of one rung to the tower's own node. A **first send** is a ladder's rung 0; a **step** is the first send of a higher rung once its lock opens; a **re-announce** is a send of a rung already in the node's mempool.
- **Valid spend:** a transaction that the node's consensus rules accept as spending its input (scripts and signatures), apart from a time lock not yet reached.
- **Slot:** one send within a block's work budget.

---

## 0. The answer in plain words

**What makes a ladder worth a slot is that it is a valid spend of a real coin.** A network identity (an address, a /24, a /48, a Tor circuit, a session) is free or cheap, so no fairness rule built on it can hold. A valid spend of an outpoint that exists on chain can be made only by whoever holds that outpoint's key. A coinless stranger can upload as many ladders as the storage quotas allow, but none of them is valid, so none ever reaches the schedule.

**The recommended design** (section 4) has four rules:
1. **Admission to the schedule:** a ladder is scheduled only after its rung 0 is checked as a valid spend, now, of an unspent P2TR outpoint the tower's node can see. Every other ladder is stored but never sent and never pinned.
2. **One turn per backing outpoint, not per session or prefix.** Only one spend of an outpoint can be in a mempool at a time (`PRESIGN-MAP.md` 4.6, TR-6), so the outpoint is the natural unit. Outpoints cost coins and block space.
3. **Work comes from chain events only:** a trigger confirms, a lock opens, a rung leaves the mempool, an outpoint is spent. First sends of confirmed triggers go first, then steps (the outpoint served least recently first), then re-announces. No fixed cap: a time budget per block, sized so that every first send a block can create fits.
4. **Checks in their own queue:** blobs stored before their trigger was seen are checked before blobs stored after it. A member always stores at revocation, long before any breach.

**The invariant** (section 4, testable): *at a running tower whose node is synced, an honest member's rung 0 for a confirmed trigger is sent within K = 1 block of the trigger's confirmation, and each higher rung within K = 1 block of its lock opening, whatever any number of parties do who hold no confirmed P2TR outpoint, with any number of network identities.* Parties with coins can delay a step only by holding more than the per-block budget of valid, unconfirmed ladders at once; section 3 prices that.

**For PR #381:** keep the tests, the bound on pins, the canonical order of second stages, the close at 601 requests and the indexed, linear work. Take out the 4,096 cap and the prefix rounds (D-muttower-8, -12, -13), which this design replaces. Section 5 says which commits.

---

## 1. The duty: what a tower must send, and by when

### The constants (signet, `exit.md` 4.4) [C]

B = 3, A = 6, M = 14, W = 144. So `send_by_delta` = W − B − A − M = **121**, `rush` = ⌈A/2⌉ = **3**, and the climb length L = 121 − 3 = **118**. The 1.0.0 ladder profile (`channel.md` 10.3a) gives a `to_local` ladder and each second-stage ladder **4 rungs**, and each payment-output ladder **1 rung**. Rung k's lock is ⌊k · L / (R − 1)⌋, so a 4-rung ladder's rungs open at **0, 39, 78 and 118** blocks after its trigger's confirmation.

The host's own path on `to_local` (and on each HTLC transaction's output) opens W blocks after that transaction confirms [R: the host's `to_self_delay` is the member's revocation window W, CH-4]. So the last block in which a penalty can confirm without a race is h + W − 1 = **h + 143**.

### Each kind of ladder

| Kind (who holds it) | Trigger, at height h | What must be sent, and when | The latest useful moment | If missed |
|---|---|---|---|---|
| `to_local` penalty, target 0 (`watchtower.md` 2.2) | revoked host commitment T confirms at c | rung 0 at c (MAY from T's mempool sighting, MUST by c); rung k at c + lock_k: c, c + 39, c + 78, c + 118 | top rung in the mempool by c + 121 (the send-by date, margin kept); by **c + 137** with all margin spent (one allowance A left to confirm); nothing helps after c + 142 | the host takes `to_local` from c + 144: up to the whole channel |
| payment-output penalty, target 1 | T confirms at c | its one rung at c (or with T) | before the host's HTLC transaction confirms, which may be the next block: **best effort** (`watchtower.md` 4.3) | only the second stage's fee; target 2 is the guarantee (`exit.md` P5) |
| second-stage penalty, target 2 | the host's HTLC transaction confirms at s | as target 0, from s: s, s + 39, s + 78, s + 118 | top rung by s + 121; by **s + 137** with margin spent; nothing after s + 142 | the host takes that payment's value from s + 144 |
| claim ladder (`CLAIM-SAFETY.md` 5.1, proposed, merged study) | the host's unrevoked commitment carrying a released payment confirms at c | rung 0 at c + 1; each rung as its lock opens; 13 to 34 rungs (`PRESIGN-MAP.md`) | confirmed before c + D, when the host's HTLC-timeout opens (D = 144 by default, signet proposal 36; CE-1) | the payment, up to its value |
| payout blob (`watchtower.md` 2.6; on by default under #374 [PR], owner A15 tentative) | the tip reaches E | each payout from block E + 1, while its outpoint is unspent | before a late host's commitment confirms; LH-1's late blobs cover the rest | the member's capacity less its balance (B-28), not the balance |
| late blob, LH-1 (#374, `watchtower.md` 2.7 [PR]) | a host commitment confirms after the hard deadline | each of up to 5 ladders' rungs (R = 12) from its absolute lock L + 1 (L_h + 1 for a payment output) | before the host's own paths open | the host's share the late leaf was meant to take |
| unilateral exit, tree steps, HTLC transactions | — | **none:** a free 1.0.0 tower does not publish them (`watchtower.md` 12) | — | — (a fee-paying tower, #348, would) |

**The real window is about 20 blocks, not 121** (round-4 finding, confirmed here). A ladder whose sends are all held back can still make the member whole if its top rung reaches the mempool soon enough. The top rung opens at h + 118. With the margin M spent, it must be in by h + 137. That is **19 blocks** after it opens (25 with no margin at all). The send-by date h + 121 leaves only `rush` = 3. So "delayed by fewer than 121 blocks" is not the safety bound. The bound is **"each step sent within a few blocks of its lock opening"**, and the scheduling invariant must be stated per step.

### How many sends one honest member can need

The tower parses at most 1 + 2 · 24 = 49 ladders in a blob, at most 24 of them target 2 (`watchtower.md` 11, from the 12-each-way limit of before 2026-12-17). The channel now allows **4 pending payments each way, so 8 payment outputs** (`channel.md` 7.5). The table gives both.

| | 1.0.0 profile (8 payment outputs) | the tower's parse bound (24) |
|---|---|---|
| ladders stored per state blob | 1 + 8 + 8 = **17** | **49** |
| ladders in flight at once (each payment output runs target 1 or target 2) | **9** (17 for a moment, while HTLC transactions sit in the mempool) | **25** (49 for a moment) |
| first sends in the breach block c | **9** | **25** |
| first sends in one block s, if the host confirms every HTLC transaction together | 8 (+1 step of `to_local` if it falls there) = **9** | **25** |
| distinct sends over the whole incident (no re-announces) | 4 + 8 + 8 · 4 = **44** | 4 + 24 + 24 · 4 = **124** |
| sends a block with 4.3's "rebroadcast every block" | **9** a block for up to about 140 blocks | **25** a block |

**State the number: one member needs at most 25 sends in one block** at the tower's parse bound, and 9 under the 1.0.0 profile.

**A mass breach is honest load, and it is the sizing case.** A host that breaches every member at once makes each member's ladders due in one block. A factory of 64 members (`SIGNING-64.md`) gives 64 × 9 = 576 first sends. A host running 33 such factories (the laddering example, `LADDERING.md`) gives 2,112 × 9 = **19,008 first sends in one block** [R]. Every one of them is backed by a real confirmed commitment that the host pays for and loses. Any fixed cap below that number would make the tower itself delay honest members during the very attack it exists for. Round 3's cap of 4,096 did exactly that.

---

## 2. The adversaries, and what each can do today

### How a stranger gets a ladder scheduled today

On main and on #381's head, a stranger needs no transaction of its own:
1. It picks any transaction T in the tower's rescan window or mempool. T is public.
2. It stores a blob under T's locator, encrypted with SHA256(T), which anyone can compute. A store after T was seen arms at once (`watchtower.md` 4.1, rev2nd196 F3), and there is no cap per locator (11).
3. The ladders pass the structural checks: they name T's real outputs, their locks do not decrease, their fees rise. **Nobody checks the signatures.** 4.2 relies on the node's acceptance when the rung is due, and 11 forbids an up-front `testmempoolaccept`.
4. Each such ladder stays "in flight" until its outpoint is spent B deep. Most outputs stay unspent for months, so it is in flight for months. A target-2 ladder can name any txid at all.

So "due" is never paid for by the uploader. It picks a trigger someone else paid for.

### What network identities cost [U]

| Identity | Realistic cost | Notes |
|---|---|---|
| A session | free | a session keeps its prefix after its connection closes (round-4 finding) |
| Tor | free | every onion peer reaches the tower from one local address, so all Tor members share one prefix; split them and Tor identities are free |
| IPv4 /24 | about $100 to $200 a month to lease; far less through residential proxy services, which spread over many /24s | on a dual-stack listener every IPv4 peer showed as one prefix (round-4 finding) |
| IPv6 /48 | free from tunnel brokers (one per account); a /32 from a regional registry holds 65,536 /48s for an annual membership fee of a few thousand dollars | about 80,000 /48s cost less than one such allocation |

**So prefixes cannot carry fairness.** At #381's head, about 80,000 prefixes (4,096 × the 19-block window) push an honest member past its real deadline. That costs a few thousand dollars a year in IPv6 space, or nothing over residential proxies [U].

### The adversaries

| Adversary | On main (`37c028c1`) | On #381's head (`7dd67ccf`) | Under the recommended design |
|---|---|---|---|
| **A stranger with no coins** | pins blobs for ever (H1); every due ladder is sent every block, invalid rungs included, so the work per block grows with its blobs; three quadratic paths and an unfreed plaintext per armed blob (rev381b M-4) can stall a tick past a block; `extend` holds storage for ever | pins bounded (about 3.1 years passive, for ever by `extend`, D-muttower-9, -10); work linear; starves an honest member with about 80,000 prefixes (one place per prefix per round over 4,096) | **cannot reach the schedule**: no valid spend, no slot, no pin. It costs one check per armed blob, behind the honest blob's check (rule 4). It can still fill storage (section 4, storage) |
| **A stranger with coins** | as above; coins add nothing | as above | each scheduled ladder needs a confirmed P2TR outpoint it holds and a valid, unconfirmed rung; to delay one honest step by d blocks it needs more than d × (the step budget) such ladders stepping together; about 507,000 outpoints to cover the 19-block window (section 3) |
| **The host** | knows every T of its own commitments; can store decoys under the member's locator before the breach (no cap per locator, by design); a mass breach is real load | as on main; the 4,096 cap delays honest members in a mass breach of more than 4,096 ladders | its decoys are invalid (only the member can sign a revocation spend; the host's delayed path is not valid before h + W), so they are never scheduled; they cost one check each, at worst K ≤ 3 when decoys fill the whole default budget under one T (section 4); a mass breach fits the budget (section 1) |
| **A member of the same factory** | a stranger with coins; can also push failed payments into other members' channels to fill their sessions (#370 V8a) | as on main | a stranger with coins; storage filling is #370's V8 and unchanged |
| **Many Tor identities** | free; quotas per address count Tor once | starves every Tor member together, or if split, identities are free | irrelevant to the schedule |
| **Many IPv4 or IPv6 addresses** | free or cheap | about 80,000 prefixes starve a member | irrelevant to the schedule; still bound only the storage quotas |

---

## 3. The principle: what makes a ladder worth a slot

The scarce things are (i) the tower's work per block (sends, checks), (ii) the node's mempool, (iii) storage. Block space is never the attacker's to take: it pays for what it uses. A fairness rule must rest on something an attacker cannot make for free. Each candidate below is judged on the attack cost, the cost to honest members, privacy, what it needs from the rest of the system, and whether it keeps the product promise: **"needs one working tower of two"**.

### (a) On-chain anchoring: a ladder is scheduled only if it validly spends a confirmed outpoint

**Rule.** At arm time the tower checks rung 0 as a valid spend, now, of an outpoint that exists (confirmed, or in its node's mempool) and is unspent. Rung 0 of every honest ladder has no lock (`watchtower.md` 2.2, E5), so it is checkable at once. Later rungs are checked by the node when each opens.

**Is it really costly? Two gaps to close.**
- **Keyless outputs.** A coinless stranger can validly spend outputs that need no signature: pay-to-anchor (P2A) outputs, and Lightning anchor outputs after 16 blocks (P2WSH). Every honest target (`to_local`, payment outputs, second-stage outputs, late-leaf outputs, the leaf outputs payouts spend) is a 34-byte P2TR (`channel.md` 0 and 4). So the rule takes **P2TR backing outpoints only**. A P2TR whose script path needs no signature can exist only as the creator's own coin. [P]
- **Many ladders on one outpoint.** Only one spend of an outpoint can sit in a mempool. With one turn per outpoint (rule 2), extra ladders on the same outpoint cost nothing.

**Attack cost.** Each scheduled ladder needs a confirmed P2TR outpoint the attacker holds: at least 330 sat (P2TR dust, returned later) plus about 43 vB of block space to create and about 150 vB to spend in the end. **A block can create at most about 23,000 P2TR outputs** (4,000,000 weight units / 172 per output) [R]. So the first sends any block can make due are bounded by the chain itself, for honest members and attackers together.

To delay an honest **step**, an attacker must hold, at once, more valid unconfirmed ladders stepping in the same block than the step budget left after first sends. With the budget of section 4 (C ≥ 50,000 sends a block, at most about 23,300 of them first sends), about 26,700 a block. Covering the 19-block window takes about **507,000 outpoints**: about 22 million vB, some 22 full blocks of block space just to create. At 2 sat/vB that is about 0.44 BTC in fees, plus 1.67 BTC tied up in 330-sat outputs [R]. It must also keep every rung unconfirmed (below the market) yet in the mempool. **So with coins the attack is not impossible, but it costs roughly half a bitcoin in fees and is visible on chain. Without coins it is impossible.**

**Cost to honest members:** none. Their rungs are valid spends by construction.
**Privacy:** none lost. The tower learns nothing before a breach that it does not learn today; the check runs after decryption.
**Needs:** a validity check at arm time (the node's `testmempoolaccept` for rung 0, which has no lock; or a local verifier, D-towersched-2), and a P2TR test on the spent script. For transactions with an absolute lock (payouts at E, LH-1's late rungs), the node refuses them as not final, so a local verifier is needed to decide before their lock (T-2).
**One tower of two:** kept. The property holds at each tower alone.

### (b) Payment: the tower is paid, so its bound is economic

A paid tier (BOLT 13's paid slots [C: `watchtower.md` 11]; the fee-paying tower of #348, which spends its own coins on P2A children).
- **Attack cost:** the price times the work. It makes starvation linear in money, but it prices **storage and work**, not validity. An attacker who pays can still buy slots for invalid ladders unless (a) is applied too.
- **Honest cost:** a payment per session or update (small: about 20 MB per 1,000 payments per tower).
- **Privacy:** a payment links a payer to a session, unless it is blinded (AF-35).
- **Needs:** Lightning payments at the tower, an owner decision to leave the free tower (`watchtower.md` 14 chose free in 1.0.0; AF-38 holds the paid tier).
- **One tower of two:** kept, but a member whose payment fails loses that tower.
- #348's tower pays fees with its own coins. That adds a coin that can be drained and does nothing for scheduling by itself.

### (c) Membership: the tower serves only members it agreed to serve

An invitation per factory, or the host's attestation, with quotas per member.
- **Attack cost:** a seat. Seats can be free (#370 table 4.8: "0 sat (free seat)"), so the bound is the number of seats an attacker can hold.
- **Privacy:** the tower learns which factory a member is in before any breach. That loses BOLT 13's property that a tower learns nothing until a breach (`watchtower.md` 9).
- **Needs:** a host attestation makes the host the gatekeeper of the member's **independent** tower. The host could refuse to attest, or attest its own Sybils. That breaks "needs one working tower of two" in spirit: the second tower would depend on the host.
- An anonymous proof of holding one of a large set of on-chain outputs (curve-tree style tokens) would avoid the privacy loss [U, not studied here]. It is research, not a 1.0 build.
- **Verdict:** not as the basis. It is useful only for a private, self-hosted tower.

### (d) Deadline-first scheduling with per-trigger reservations

Work is done only when a watched outpoint's trigger appears, and the order is by deadline.
- **Alone, it does not hold:** the uploader picks the trigger (any public T) and the deadline (its own `send_by_delta`), so a coinless stranger can make its ladders look the most urgent. Round 3's nearest-date cap failed this way.
- **With (a),** it is the right engine. Idle uploads cost storage only, and "due" comes from chain events whose backing coin the uploader must hold.

### Summary

| Candidate | Coinless starvation | With coins | Honest cost | Privacy | One tower of two |
|---|---|---|---|---|---|
| prefix rounds (#381's head) | about 80,000 prefixes, cheap | same | shared prefixes served once in 256 blocks | none lost | kept, but broken by cheap identities |
| (a) anchoring | **impossible** | about 507,000 outpoints for the window (about 0.44 BTC fees) | none | none lost | kept |
| (b) payment | linear in money, unless with (a) | linear in money | a fee | a payment link | kept |
| (c) membership | a seat each (can be free) | a seat each | an invitation step | the tower learns the factory | weakened (host as gatekeeper) |
| (d) deadline-first | the attacker picks its own deadline | same | none | none | kept |
| **(a) + (d), recommended** | **impossible** | as (a) | none | none lost | kept |

---

## 4. The recommended design: (a) with (d), outpoints as the unit

### The rules [P]

**R1. Admission to the schedule.** A ladder is **scheduled** only when all of these hold:
- its backing outpoint exists in the active chain or in the tower's node's mempool, is unspent, and its script is a 34-byte P2TR;
- its rung 0 carries no time lock and is a valid spend of that outpoint now (checked by the node for a confirmed or mempool parent, or by the local verifier of T-2);
- for a transaction with an absolute lock (a payout from E, a late rung): it is a valid spend apart from that lock (local verifier), and it is scheduled from its lock height.

A ladder that fails is **stored but never sent and never pinned**. It is logged `invalid_spend` against its session. A higher rung that the node refuses for a consensus reason (`mandatory-script-verify-flag-failed`, missing or spent inputs) stops its ladder. A refusal for policy (fee too low, not final, conflict) does not stop it. Only a valid ladder may hold its blob past `retain_until` (a pin).

**R2. The unit is the backing outpoint.** At most one rung per outpoint is submitted in a block. Among several scheduled ladders on one outpoint (the member's own resends, several towers' copies in one tower), the highest-fee current rung goes first, and the turn ends at the first rung the node accepts or already holds. Ladder state stays per (session, blob, record), as 11 requires, so nobody's record stops another's.

**R3. Work comes from chain events, in this order, inside a time budget per block:**
1. **First sends** of ladders whose trigger confirmed (rung 0 at c or s). Within this class, a random order.
2. **Steps** (a rung whose lock has opened and is not yet sent), the outpoint whose last step is oldest first.
3. **Resends** of a current rung that has left the node's mempool (eviction, reorganisation, a conflict that confirmed and was reorganised out).
4. **Mempool triggers'** early rung 0 (4.2's MAY).
5. **Re-announces** of rungs already in the mempool (4.3's "rebroadcast every block"), with what is left.

There is **no fixed cap**. The budget is time: half the target block interval (300 seconds), so a tick never runs into the next block. What does not fit carries over and keeps its place. The tower's **capacity C** is the sends that fit in that budget on the operator's hardware. **A public tower MUST have C ≥ 50,000** [P]: that covers every first send one block can create (about 23,300) with 26,700 left for steps, and it covers the largest honest burst of section 1 (19,008) about 2.6 times. At about 1 ms a send that is 50 seconds of the 300 [R, to be measured in T-7].

**R4. Checks in their own queue.** Decrypting a blob and checking its ladders is work too, and strangers can drive it. Checks run in a queue apart from sends, with their own budget, in this order:
1. blobs stored **before** their trigger was first seen. A member stores at revocation, long before a breach. Only someone who knew T in advance (the host) can put blobs here;
2. blobs stored after it (anyone, once T is public), in arrival order across sessions at random.

A check is one decryption, the structural checks of 4.2 and one signature check for rung 0. With a local verifier that is about 100 µs a blob [R]. A ladder becomes schedulable the moment its check passes; its first send then joins R3's first class.

### The invariant, and K

> **TS-1.** At a running tower whose node is synced and whose capacity is at least C: for every honest member's scheduled ladder, rung 0 is sent within **K = 1** block of its trigger's confirmation, and every higher rung within **K = 1** block of its lock opening, **whatever any number of parties do who hold no confirmed P2TR outpoint, over any number of network identities.**

Why K = 1:
- Coinless parties' ladders never pass R1, so they take no send. They take only checks in R4's second class, behind the member's blob, which is in the first.
- First sends a block can make due are at most the P2TR outputs it creates, about 23,300, below C.
- Steps follow first sends in the same budget. Without valid ladders of others, the member's steps all fit.

**Against parties with coins** (TS-2): an honest step is late by d blocks only if more than d × (C − 23,300) valid, unconfirmed ladders of others step in the same block and were served longer ago. To cover the 19-block window that is about 507,000 confirmed P2TR outpoints (section 3). First sends are never delayed by them.

**Against the host's decoys** (TS-3): decoys stored before the breach under the member's own T are invalid, so they cost checks only. The member's blob sits at a random place among them. With about 100 µs a check and 300 seconds a block, K = 1 holds up to about 3 million decoys under that one T. At the whole default budget (8 GiB of 1 KiB blobs, about 8.4 million) K ≤ 3. That is inside the 19-block window, and the host loses the breach anyway.

**What TS-1 does not promise:**
- target 1 is still a race against the host's HTLC transaction, as today (best effort);
- a blob stored after its trigger was seen is checked in R4's second class, so K is not guaranteed for it (D-towersched-5);
- a tower that is down promises nothing. That is what the second tower is for.

### The storage rules that go with it

The schedule no longer depends on storage, so storage becomes a capacity question: a stranger can make a tower refuse **new** sessions (`quota_full`, 11), never lose or delay an accepted member's blob.

- **Lifetime per blob:** unchanged, `retain_until` ≤ tip + `max_retention` (52,560) at each store or `extend`.
- **Pins only for valid ladders.** A blob is held past `retain_until` only while a ladder of it passed R1 and its outpoint is unspent, and never past #381's bound, c + 2 · (sbd' + 2,016) from T. A coinless stranger's blob is never pinned, so its passive hold is at most `max_retention` (one year).
- **Quota per backing outpoint:** at most one pin per (session, outpoint). The pins a party can hold are bounded by the confirmed P2TR outpoints it controls.
- **Late blobs (LH-1, #374):** a late blob's rungs are checked as valid apart from their absolute lock when T confirms (T-2). Only such a blob gets #374's hold "until its claims are settled" (2.7 (ii)) past `retain_until`. A stranger cannot make one: it needs the member's signature on a host commitment's output.
- **`extend`:** unchanged for members (2.5 needs it: a member offline past E who opted out of payout publishing, and late blobs, which have no fixed end). Strangers can still hold storage for ever by `extend`. That is a capacity cost, answered by the storage budget, two default towers (#370 M14), and the paid tier (AF-38). D-towersched-3 puts the choice to the owner.

**Answers to the open rows:**
- **D-muttower-9** (`extend` lets anyone hold data for ever at no cost): true, and it stays true for storage. It no longer touches the schedule or the pins. The remaining cost is capacity (D-towersched-3).
- **D-muttower-10** (a stranger's free 3.1-year hold breaks #370's one-year assumption): the passive hold of a coinless stranger is back to one year, because only valid ladders are pinned. The active hold by `extend` is for ever and costs no fee, on main as on #381. #370's V8b should say so: "for ever, by `extend`, at no fee", not "one year".
- **D-muttower-11** (the bound can release a blob before the late-host rungs of #374 open): verified late blobs follow #374's own rule and are not under #381's bound. Unverified late blobs are never pinned. Whichever of #374 and the build pieces lands second applies this.

### The per-block work bound

- The scheduler's work per tick is linear in the ladders with an event this block, plus a hash lookup per scheduled ladder to see whether its rung is still in the mempool (#381's indexed lookups).
- Sends: at most C per block by the time budget.
- Checks: their own budget; the first class first.
- Memory: a released or never-scheduled armed blob frees its plaintext at once (rev381b M-4).
- Nothing in the tick grows with the number of stored blobs that have no event.

### What it needs from the rest of the system

- `spec/watchtower.md` 4.2, 4.3, 11 and 14 change (T-0). 11's "no up-front `testmempoolaccept` of every rung" becomes "rung 0 is checked at arm time; higher rungs when they open".
- The member's wallet changes nothing: its rungs are valid, its targets are P2TR, rung 0 has no lock.
- The node: Bitcoin Core 28 or later (already the floor for TRUC), `testmempoolaccept` with a parent in the mempool (package acceptance).
- The operator: hardware for C ≥ 50,000 sends a block, measured (T-7).

---

## 5. What this means for PR #381

PR #381's head `7dd67ccf` holds twelve commits. Their content splits cleanly by purpose, but two commits mix sound and replaced work, so the split must recut them rather than revert whole commits.

**Sound, to land as they are (with their tests):**

| Commit | What | Why it stays |
|---|---|---|
| `e9ec952d` | the tests that kill the original survivors (m10, m11, m17, m29, m30, r02, r04, r05) | outcome tests; reviewed clean in round 0 |
| `39e7b904`, `98a4a284` | red tests, then the fix for blobs pinned for ever; the canonical order of second stages (target 2 right after its target 1); the close at request 601 | closes H1 and M1; the order rule costs members nothing |
| `b02873b6`, `30ad0097` | the blob's bound from T (c + 2 · (sbd' + 2,016)); a mempool trigger counts as unconfirmed | the backstop for valid pins under section 4 |
| `34d1cab1` | red tests for a tick's work and for second stages only (r16) | outcome tests; the perf budgets stay |
| `1a8b2e86`, **without the cap** | the index from blob to armed blob, `holds` and `already` in constant time, the per-blob record range, the running list and stop log, `drop_blob` in O(1), the expiry heaps | the linear work section 4 needs |
| `7218eea2` | no sort of an empty selection; perf untimed under sanitizers | small, sound |
| `b7af7d37`, **only the chain view** | `program/tower/twview.c`, indexed `gz_twv_tx` and `gz_twv_spender`, `test_tower_view` | rev381e H-2, independent of the cap |
| `7dd67ccf` | the view's budget times the lookups only | test fix for the above |

**To take out (replaced by this design):**

| Commit | What | Why |
|---|---|---|
| `1a8b2e86`, the cap part | `GZ_TW_TICK_CAP` (4,096) and the rounds per session, nearest date first | a cap below the honest mass-breach burst; replaced by R3's time budget and R1's admission |
| `f735e6aa` (the cap tests), `b7af7d37` (the prefix rounds and the per-block cap) | rounds by network prefix, then session, least recently served first | prefixes are cheap (section 2); replaced by R2's outpoint turns |
| `79ad3922` | AF-38's mention of D-muttower-12 (c) | goes with D-muttower-12 |
| decision rows | D-muttower-8 (amended), D-muttower-12, D-muttower-13 | superseded by D-towersched-1 and -4 |

**Keep as outcome tests, with new expected numbers:** the scenario of `hostile_tower_overdue` and `hostile_tower_blobs`: 100,000 strangers' overdue ladders over 16 prefixes, and the member's rung due at each of 130 blocks. Under section 4 the strangers' ladders fail R1, so **no stranger's rung is sent at all**, and the member's rung goes out at every block. Drop the assertions that count "exactly the cap" each block.

**The interim.** Without the cap, a tower built from the sound part sends every due ladder each block, as main does, but in linear time. A coinless stranger can still make a tick long by the number of invalid rungs the node refuses, until T-1 lands. So the gate line below must hold until T-1 to T-5 are merged (D-towersched-6).

---

## 6. The gate, and the build pieces

### Gate line for `docs/MILESTONE-PLAN.md` [P]

> **No balance above `UNPROTECTED_MAX` relies on a tower until** T-0 to T-5 of `TOWER-SCHEDULING.md` are merged with their outcome tests green: TS-1 (K = 1) on regtest against 10⁶ coinless strangers' blobs over any number of prefixes and Tor; TS-2's bound against a party holding valid ladders; TS-3 against the host's decoys under the member's T; and a mass breach of 2,112 members served with K = 1.

The text is written here for the coordinator to place. This note does not edit the milestone plan.

### Build pieces, in order (one commit each; SAFE lane)

| Piece | What | Outcome tests (each asserts what is sent, when, and what is never sent) |
|---|---|---|
| **T-0** | Spec: `watchtower.md` 4.2, 4.3, 11, 14 carry R1 to R4, TS-1 to TS-3 and the storage rules; THREAT-MODEL-2 rows; #370's V8b and Q6 corrected (for ever by `extend`) | docs checks |
| **T-1** | R1 at arm time: P2TR test; rung 0 with no lock; the node's acceptance of rung 0 (package with a mempool parent); `invalid_spend`; no pin without a valid ladder; a consensus refusal of a higher rung stops it | coinless stranger's blobs (bad signatures; foreign outpoints; P2A and P2WSH anchor outpoints; a lone target 2 on any txid): **0 sends, 0 pins**, the blob expires at `retain_until` + 1; the honest blob's rung 0 sent at c |
| **T-2** | Local verifier for the spends Gazpacho builds (key path; the revocation, late and claim leaves), for absolute-lock transactions and for fast checks | vectors from the channel, payout and late builders verify; each with one flipped signature byte fails; a payout checked before E is scheduled at E + 1 exactly |
| **T-3** | R4: the check queue; first class before second; its own budget | 10⁶ blobs stored under the member's T after T was seen: the member's rung 0 sent at c; 3 × 10⁶ host decoys stored before: sent by c + 1 |
| **T-4** | R2 and R3: outpoint turns; the class order; the time budget; resend only when missing from the mempool; re-announce last | a breach at the parse bound (24 payment outputs): every ladder's rung k sent at exactly c + lock_k (or s + lock_k), each of the 49 ladders on its own turn; a mass breach of 2,112 members: all first sends in block c; V valid stepping ladders of an attacker: the member's step late by at most ⌈V / (C − 23,300)⌉ − 1 blocks |
| **T-5** | Storage: pins per (session, outpoint); verified late blobs under #374's rule; plaintext freed on release | D-muttower-10's 3.1-year shape: released at `retain_until` + 1; a verified late blob kept past `retain_until` until its claims are buried; an unverified one released |
| **T-6** | Regtest under each adversary: the coinless flood, the coin-holding stepper, the host's decoys, the mass breach, Tor and many prefixes | each asserts the member's `payout_script` receives every swept amount less the rung's fee, to the satoshi |
| **T-7** | Measure C on the reference hardware and on CI; the per-block budget enforced by `alarm()` as #381 does | C ≥ 50,000 sends in 300 s with the node; fails if a tick exceeds its budget |

Heavy runs (full mutation of the changed lines, long fuzzing of the blob parser and the verifier, full valgrind) run on GitHub's runners.

---

## 7. Questions for the owner

- **D-towersched-1 [CRITICAL] What makes a ladder worth a slot.** — Position: network identity is free or cheap; four fix rounds built on it failed. — Options: (a) a valid spend of a confirmed P2TR outpoint, with deadline-first order by outpoint (this note); prefix rounds with more caps (#381's head); payment first (b); membership (c). — **Recommendation: (a) with (d)**: coinless starvation becomes impossible, not just costly; no honest cost; no privacy loss; one tower of two kept. — Revisit if a cheap way to make valid P2TR spends without coins is found, or if C cannot reach 50,000 on affordable hardware.
- **D-towersched-2 [OPTIONS] How validity is checked.** — Options: (i) the node only (`testmempoolaccept` for rung 0; transactions with an absolute lock not checkable before their lock, so never pinned before it); (ii) a local verifier for Gazpacho's own spend shapes, with the node at send time; (iii) Bitcoin Core's kernel library. — **Recommendation: (ii)**: it covers payouts and late rungs before their lock, and checks in about 100 µs, which TS-3 needs; (iii) is not yet a stable interface [U]. — Revisit if a stable kernel interface for script checks ships.
- **D-towersched-3 [OPTIONS] Storage held by coinless strangers (answers D-muttower-9 and -10).** — Position: after this design storage is capacity, not safety. — Options: (i) keep free quotas and `extend`, pins only for valid ladders, two default towers (#370 M14), an operator alarm; (ii) a hard lifetime per blob with no `extend` (breaks members offline past E who opted out of payout publishing, and LH-1's late blobs); (iii) a paid tier for storage (AF-38). — **Recommendation: (i) for 1.0**; (iii) stays AF-38. — Revisit when the public tower's real load is known.
- **D-towersched-4 [OPTIONS] The unit of fairness when the budget runs out.** — Options: per backing outpoint (this note); per session; per prefix (#381). — **Recommendation: per outpoint**: only one spend of an outpoint can be in a mempool, outpoints cost coins and block space, and each of a member's ladders gets its own turn (round 4 found a member's 25 ladders sharing one place). — Revisit never, unless valid spends become free.
- **D-towersched-5 [UNCLEAR] A member's blob stored after its trigger was seen.** — Position: it is checked in the second class, so TS-1 does not cover it. — Options: accept (the member stores at revocation, before any breach); give sessions older than the trigger the first class too (a host can open sessions in advance, so this helps the host as much). — **Recommendation: accept, and say so in 4.1.** — Revisit if signet shows late stores.
- **D-towersched-6 [OPTIONS] Splitting #381 now.** — Options: (i) land the sound part without the cap now, with the gate line holding until T-5; (ii) keep the cap until T-4 lands. — **Recommendation: (i)**: the cap is a known hole and delays honest members in a mass breach; the gate line keeps every balance above the cap off towers meanwhile. — Revisit if a balance above the cap must rely on a tower before T-5.
- **D-towersched-7 [OPTIONS] Only P2TR backing outpoints are scheduled.** — Position: every honest target is P2TR (`channel.md` 0 and 4); P2A and old Lightning anchors are spendable without a key. — Options: P2TR only; any script with a signature check (hard to decide from the output). — **Recommendation: P2TR only.** — Revisit if a ladder kind ever spends another output type.
- **D-towersched-8 [UNCLEAR] The capacity C a public tower must have.** — Options: C ≥ 50,000 sends a block (covers one block's P2TR outputs and 2.6 times the largest honest burst); a figure stated in `tower_terms`; none. — **Recommendation: C ≥ 50,000 for the project's tower, measured (T-7), and stated in `tower_terms` for others.** — Revisit with T-7's measurement.
- **D-towersched-9 [OPTIONS] "Rebroadcast every block" (`watchtower.md` 4.3).** — Options: keep it at full priority; keep it as the last class (re-announce with what is left); drop it. — **Recommendation: the last class**: a rung already in the node's mempool needs no new check, and a rung that has left it is resent in class 3. — Revisit if relay measurements show rungs missing from miners' mempools.

**Register rows** (the coordinator adds them):
- `| see text | [CRITICAL] D-towersched-1 A ladder is scheduled only as a valid spend of a confirmed P2TR outpoint; fairness by outpoint; replaces the cap and prefix rounds of #381 | PROPOSED | this PR |`
- `| see text | [OPTIONS] D-towersched-2 to -9 as listed in TOWER-SCHEDULING.md section 7 | PROPOSED | this PR |`
- D-muttower-8, -12 and -13: superseded by D-towersched-1 and -4 if adopted. D-muttower-9, -10 and -11: answered in section 4.

---

## 8. The designer's posts: what they say about towers

- **Covered:** towers should run apart from the host's node: "watchtowers with uptime uncorrelated with their actual LN node" (topic 1242 post 2 [S], as quoted in `watchtower.md`). The member's promise is to "come online at least once in the lifetime of the factory" (topic 1143 post 3 [S], as quoted in `exit.md` open point 43); only a tower meets it for a member that is rarely online.
- **Not covered:** admission, scheduling, quotas, fairness between a tower's clients, and paying a tower. Every rule in this note is ours [R]. Nothing here is attributed to the designer.
