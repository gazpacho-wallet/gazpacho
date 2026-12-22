# Griefing and jamming audit: who can hurt whom, at what cost

Study, 2026-12-22 (fix rounds 1 and 2 answer the independent review, section 12). **FAST lane: documents and a read-only model; no rule, spec text or product code changes.** Gaps that need a rule change are named for a SAFE pass in sections 5, 6 and 9. Model: `tools/grief/model.py`; CTest `grief_model` fails if a table here drifts from it.

**Scope.** Gazpacho's current design: main at `6538c18f`, plus the open claim pull requests **#354** (claim safety part 1: the host goes first, window D, the ladder), **#361** (part 2: I-2, receiving from the wider network) and **#359** (no refusals of incoming payments, C2's one release at a time). Costs use **#367** (HOST-ECONOMICS, its model reproduced and checked to the sat) and **#368** (FEE-TIMING, the five-level monitor). **Proposal N of #369** (the host's HTLC-timeout pays an `OP_RETURN` below the cap, COVER-1.0 5.6) **is not in the design**: it was NACKed for griefing. Every vector below says whether it exists **today** or **only under N**.

Marks: **[S]** the designer's posts, as the repo cites them (topic/post:line); **[C]** spec or merged study on main; **[PR n]** an open pull request; **[P]** Lightning practice or literature; **[R]** reasoned or computed here (the model); **[A]** an assumption, named in the model.

Prices: BTC = $100,000, so 1,000 sat = $1. Markets f = 1 / 5 / 20 / 100 sat/vB, R by #363's rule as #367 uses it (R = 2 at f = 1, else 5). The standard factory: the solo tree, `channel_sat` 100,000, 16 members, unless a row says otherwise.

---

## 0. The answer, for the owner

**"Can any user hurt the LSP by sending many small payments, all to different places?"** Not much. **Sending** costs the host nothing on chain: each member has at most 4 payments in flight each way (`channel.md` 7.5, L3), its own small sends are capped by `UNPROTECTED_MAX` (10,000 sat, L6), and an outgoing payment never forces a channel on chain while the host can fail it back. Held by an accomplice downstream, those 4 slots are ordinary Lightning slot jamming: 4 of the host's public-channel slots per seat, with the member's own balance locked as long as the host's (about 192 sat of capital cost to each side for 100,000 sat held two weeks). What does hurt the host is the reverse: **a member that takes an incoming payment's lock and never releases or fails it.** The host must then force that member on chain (PM-13's outgoing rule, PM-D10, on main); I-2 (#361 D-claim2-7) shortens the wait from about 153 blocks to about 15. That costs **2,793 / 7,310 / 38,630 / 194,470 sat** at 1 / 5 / 20 / 100 sat/vB, and **317,980 sat** with all four slots withheld at 100 sat/vB (table 4.1). A payment below `htlc_min` (2,220 sat) is the cheapest weapon: it has no output, so the close recovers nothing and p goes to fees as well, yet PM-13 as written still forces (gap G7). The host's upstream slot and p stay locked for about 208 blocks after an external payment's stall, through window D. The attacker pays **nothing**: seats are free in the first milestone, and the joining fee is taken from the first payment the member receives (`terms.md` term 64), which a griefer never settles. A seat is used up after one such close, but seats are free, so a Sybil with 64 seats in 64 factories costs the host up to 468,000 sat at 5 sat/vB and 12.4 million at 100 (table 4.3; less when its seats share a factory's nodes). A **silent seat** that never renews does nearly as much (5,565 sat at 5 sat/vB, 153,300 at 100), again for free.

**Did the designer address it?** He puts the burden there on purpose: "the burden of unilateral close is placed on LSPs" [S 1242/1:46], and "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation" [S 1143/26:18]. He prices it ("the higher expenses will be passed by the LSP to its client" [S 1143/1:404]), and against DoS he names one tool: "The LSP may require a minimum initial deposit … to prevent trivial DoS attacks where a botnet just spams the LSP" (1242/2, Standard Account Open). He says **nothing about jamming, HTLC limits, upfront fees, reputation or mass exits** (section 2).

**Can it be mitigated?** Yes, and the cheap measures fit 1.0 (section 6): (1) **make seats cost something before they can force a close**: a refundable minimum deposit or an upfront joining payment, or invitation-only lobbies, which the threat model already asks for before balances (THREAT-MODEL-2 HO-5); (2) **a host-side cap on concurrent pending incoming payments to unseasoned seats, tightened at fee level 2 and above** (#368's monitor), so that a stall cannot be timed into a spike; (3) **pricing**: a move fee or monthly fee that covers the expected forced-exit cost [S 1143/1:404]. The host's option to **fail upstream and stay off chain** for small p exists only as a **write-off**: the payee holds the preimage and can still claim p from the host's commitment, or at E from the channel output (`exit.md` 4.4). So it turns griefing into theft of p, and is a host policy at most, below a threshold (table 4.4, D-grief-2). For a trimmed payment the member cannot claim anything, and forcing recovers nothing: there the write-off is strictly cheaper, and PM-13 should not force at all (D-grief-12).

**Which vectors exist today and which only under N.** Every vector of section 3 exists today. **Under N** V1 gets worse: each withheld sub-cap payment makes the host **destroy** it **on top of** its forced close. With L3's four slots and L2's room, one seat destroys up to min(4 × (cap − 1), room) = **98,685 sat per seat per factory** at the 50,000 line (the receiving room; rev369a H1 says the same: "up to the receiving room"), 1.58 million for 16 seats (tables 4.3 and 4.7).

**Top five by cost to the victim, per incident** (16 members, f = 100; table 4.7):

| # | Vector | Victim | Victim's cost | Attacker's cost | Mitigated today? |
|---|---|---|---|---|---|
| 1 | V1 + V9: a stall of four incoming payments, timed into a spike | host | 317,980 | 0 (free seat; its own payments come back) | Partly: one close per seat per factory; nothing prices it (gaps G1, G2) |
| 2 | V7: the host closes at its chosen moment; a released payment's claim burns | member | up to p − 330: 199,670 at the largest payment (CLAIM-SAFETY's worst since 2017, 212,000, capped by `payment_max_sat`) | its own close in that stretch (more than its 153,300 at f = 100) | Bounded, not removed: CLAIM-SAFETY 0 item 5; the host cannot gain |
| 3 | V1: a stall, one payment | host | 194,470 | 0 | As 1 |
| 4 | V2: a silent seat that never renews | host | 153,300 | 0 | By design the host pays [S 1143/26:18]; unpriced for a free seat (G1) |
| 5 | V7: the host censors; the member must leave alone | member | 148,330 (its own fees above R) | the member's custom; leaving the seat to E costs the host its room | Bounded by `exit.md` 4.4; no cheaper exit in a spike |

Under N alone, a sixth would lead the list: four withheld sub-cap payments destroyed plus the close, 416,665 sat.

---

## 1. The baseline: limits that bound griefing today

| Limit | Value | Where | What it bounds |
|---|---|---|---|
| `max_accepted_htlcs` | 4 each way (8 outputs per commitment) | `channel.md` 7.5, L3 [C] | Slots per seat; tower blob size |
| `max_htlc_value_in_flight` / `max_in_flight_sat` | default the capacity; host term 78 | L4; `terms.md` 4.6 [C] | Pending incoming value per seat |
| `payment_min_sat` / `payment_max_sat` | host terms 74 / 76; 200,000 in production builds | `terms.md` 4.6; NO-REFUSALS 2.4 [C, PR 359] | Smallest and largest single payment |
| `UNPROTECTED_MAX` | 1% of the channel, at most 10,000 | `channel.md` 1.2, L6 [C] | The member's own trimmed and uneconomic sends |
| `hold_max_s` | proposed 60 s, never above 600 s | `payment.md` PW-D6 [C] | How long the host holds a public payment before the member commits |
| C2, one release at a time | one released, unsettled payment per channel | CLAIM-SAFETY 6.7; NO-REFUSALS NR-2 [C, PR 359] | What a thieving host can take per incident: one payment |
| I-2's patience | the host forces a stalled payee after 15 blocks from an honest offer (6 at the least expiry); about 153 before I-2 | `payment.md` PM-13 (outgoing side), PM-D10; #361 D-claim2-7 [PR 361] | How long a member can stall before the host forces |
| `htlc_min` | 2,220 sat; below it a payment is trimmed (no output) | `channel.md` 1.2, 4.6 [C] | Whether a withheld payment can be timed out or claimed on chain |
| Window D | the host's HTLC-timeout waits D = 144 blocks after its commitment | CLAIM-SAFETY 1.4; #354 CE-1 [PR 354] | The host goes first; the ladder answers |
| Joining fee | 0 to 2,000 sat (T1), **taken from the first payment the member receives** | `terms.md` term 64, T1 [C] | Nothing, for a seat that never settles a payment |
| Seats | free in the first milestone (OD rec 7); invitation-only from Slice 2 (term 38) | THREAT-MODEL-2 HO-3, HO-5 [C] | Sybil cost: none in a public lobby |
| Lobby limits | per seat 10 saved changes / 10 min; 4 × target seats per lobby ever; 1 creation/s bucket; `hello` limits | `messages.md` 5 (line 372, 413) [C] | Lobby churn |
| Transport | 16 handshakes, 4 per address group, 64 connections, 4 MiB queue, ping flood 10 per window | `transport.md` L9, 16 [C] | Connection floods |
| Discovery | 1 index + 4 listing requests / 10 s per source; Tor and onion totals | `discovery.md` H2 [C] | Directory queries |
| Towers | rate limits per connection and address; public tower `max_blob` 131,072, 20,000 blobs per session, 52,560-block retention | `watchtower.md` 11 [C] | Tower storage and probing |

---

## 2. The designer on griefing, forced closes, who pays, and pricing

Quoted exactly as the repo cites them. The posts do not treat griefing by clients; THREAT-MODEL-2 2.10 says its Lightning-side rows "rest on our own reasoning".

**Who pays for unilateral exits: the LSP.**
- "The assumption is that LSPs are more capable of handling the risk inherent in onchain operation (varying feerates) than typical clients, and so the burden of unilateral close is placed on LSPs." [S 1242/1:46] (COVER-1.0 1.1, #369)
- "What we need is a way to force the LSP to handle unilateral closes and pay for them if the client is so unsatisfied with LSP services that it decides a unilateral close is more palatable." [S 1143/26:9]
- "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds still locked in that part of the sub-tree." [S 1143/26:18]
- "The LSP is thus obligated to publish *and pay for* the unilateral exit of the client." [S 1242/1:393]
- "tree node fees are default-paid by the LSP" [S 1143/13:11]
- "Our goal is that, if the client is unsatisfied with the performance of the LSP, the client can perform a unilateral exit at the expense of the LSP." [S 1143/16:236-238]

**Offline members.** "As the number of users sharing a single UTXO increases, the probability of one or more of them being offline increases. Thus, when scaling to large numbers of end-users, resilience against some of the end-users not being able to come online is a necessity." (1242/1, Introduction). A client that misses the dying period "***MUST*** exit the mechanism, with all the costs implied by the exit" (1143/1). "if `B` cannot come online, the LSP does have to fall back to alternate methods, such as onchain. This can lead to onchain fees needing to be paid, which the LSP would pass on to `A`." (1143/1:263)

**Pricing.**
- "Obviously, the higher expenses will be passed by the LSP to its client." [S 1143/1:404; the same in 1242/1:919]
- "passing on the flatter onchain fee … to the clients in the form of a fixed monthly subscription fee" [S 1242/1:42]
- "Like any checking account, there is a monthly account maintenance fee" [S 1242/2:92-93]
- "The LSP takes on this risk (i.e. the price it quoted remains the same, thus, the LSP has to factor in the risk that other client apps do not come online fast enough)" (1242/2:774-777)

**Deposits and reserves.**
- "The LSP may require a minimum initial deposit, without deducting any amount from it, to prevent trivial DoS attacks where a botnet just spams the LSP." (1242/2, Standard Account Open)
- "The LSP does not impose channel reserves on the client … because the main purpose of the reserve is to prevent theft attempts from being free" [S 1242/2:142-146]

**The host griefing members** (his stalling host). "The LSP waits for a high-fee period" [S 1143/13:15-25]; his answer is retaliation: "The clients can then retaliate by burning the `L` output to miner fees. Thus, the LSP is incentivized to always ensure that the latest version … gets confirmed" [S 1143/13:38], and "If your account balance is below the minimum amount after fees, force closure will not recover any of your funds, but neither will the LSP be able to retain your funds" [S 1242/2:673-676].

**Not in his posts:** jamming, HTLC slot or value limits, upfront fees, reputation, and mass exits. The repo treats those in its own words (THREAT-MODEL-2 LN-1, HO-6, HO-16).

**His position in one line:** the LSP carries every unilateral close by design and passes the cost on in its prices; against spam, a minimum deposit; on jamming, nothing.

---

## 3. The vectors

Each vector: **who attacks**; **attacker's cost**; **victim's cost** (table 4.1 to 4.6); **repeats** (per seat, per factory, per period, Sybil); **detection**; **mitigations today**; **gaps**; **in plain Lightning?**; **today or only under N**.

### V1. Withheld incoming payments force the host on chain (member against host)

- **Attack.** The member, as payee, lets the host commit an incoming payment, then neither releases (`update_fulfill_htlc`) nor fails it. The host's outgoing payment toward the member is unresolved at `go_on_chain_by(h_out)`, so PM-13 starts the host's forced exit of the payee at once (`payment.md` line 251) [C]. Before I-2 that came about 153 blocks after the offer; since I-2 about 15 blocks after an honest offer, 6 at the least expiry (#361 D-claim2-7) [PR 361]. I-2 changes the wait, not the cost.
- **Attacker's cost.** 0 sat. The payment fails back to its payer (no routing fee is paid on a failure); the payee's seat ends; the joining fee was never collected (term 64). Its balance, if any, is paid out on chain **at the host's expense**: a free exit.
- **Victim's cost (host).** The I-2 stall: path, commitment with the payment output, sweep, HTLC-timeout with a child: **2,793 / 7,310 / 38,630 / 194,470** at 1 / 5 / 20 / 100 (16 members; #367 3.2, reproduced). With L3's four slots withheld: **3,177 / 12,545 / 62,540 / 317,980**. Each extra payment adds 128 / 1,745 / 7,970 / 41,170. For a payment at or above `htlc_min` the host recovers p: its HTLC-timeout after D returns it, or the member's on-chain claim reveals the preimage (HH-14a asserts net 0 on the payment). **A trimmed payment (below 2,220) has no output**: nothing is timed out or claimed, p goes to fees, and the close recovers nothing: 4,884 / 7,784 / 30,660 / 153,300 at p = 2,219 (p replaces part of the commitment's child bump above 5 sat/vB, so there the loss is the close alone). PM-13's outgoing rule does not distinguish it, so a 1-sat payment forces the same close (G7).
- **The host's upstream side.** The host fails the payment upstream only after its HTLC-timeout confirms, at its commitment's confirmation + D (CLAIM-SAFETY 1.4, #354). So each withheld payment holds one upstream slot on the host's public channels, and p, until about h_out + D + A: for a payment from the public network about c_m + D + A = 58 + 144 + 6 = 208 blocks, at most c_ext = 228, on #361's worked values (a payment from another member is held under its own forwarding delta), not 15: a stalling seat jams up to 4 of the host's incoming slots for about a day and a half, on top of the close.
- **Small p: the host's option to fail upstream and stay off chain.** Not in the spec (PM-13 says MUST go on chain). It is not free either: the payee knows the preimage, so after the host fails upstream the payee can still claim p, from the host's commitment once it confirms (its direct claim, valid one block after it, against the host's timeout after D), or at E from the channel output, which pays the member everything still in it (`exit.md` 3.1, 4.4). So failing upstream is a **write-off of p**, and the member gains it. It is cheaper than forcing when p is below 2,793 / 7,310 / 38,630 / 194,470, if the member cooperates afterwards. If the member stays hostile and must be forced later anyway, that close still carries the payment's output (the member then claims p), so the threshold falls to 42 / 2,078 / 33,398 / 189,238 (forced later at 1 sat/vB, the factory's R unchanged; table 4.4). For a trimmed payment the member cannot claim, so the write-off costs p and forcing costs the close plus p: forcing never pays (D-grief-12). It **converts griefing into theft**, profitable for a self-routing Sybil, so it can only be a host policy with a per-seat budget, never a member-facing rule (D-grief-2).
- **Repeats.** Once per seat per factory: the host's commitment on chain ends the channel. Across factories the attacker needs a new seat. **Sybil**: n free seats give n closes (table 4.3).
- **Detection.** Immediate and certain: the member's missing fulfil is visible to the host within the hold. Who did it is known by seat key; a fresh key escapes blame (HO-4).
- **Mitigations today.** I-2 makes the stall short (one forced exit after 15 blocks, not 153; the upstream slots still wait out D); PM-14 L8a orders the payee's last move A blocks before the host's date, so **an answering payee never makes the host force** (#361); HH-14a (owed) asserts the host's net 0 on the payment.
- **Gaps.** G1: seats are free and the joining fee is collected only on success, so the attacker's cost is 0. G2: the attacker picks the moment (V9). G7: PM-13 forces for a trimmed payment.
- **Plain Lightning.** The same in kind: a final payee that withholds forces its channel peer to close before the upstream expiry (the "griefing a hop" case of the jamming literature: Mizrahi and Zohar 2021). Lightning's peer opened and funded its own channel, so a Sybil costs an on-chain open each time. **Factory-specific:** the close publishes a tree path (587 vB in the 16-member tree, more than a Lightning commitment), the seat is free, and the host pays the member's exit.
- **Under N.** Worse: the host's timeout **destroys** each withheld payment below the cap, on top of the close. COVER-1.0 5.6 counts one payment (49,999 at the 50,000 line); with L3's four slots a seat withholds up to four, bounded by L2's room, so **up to 98,685 per seat per factory** (the receiving room, as rev369a H1 says), 1.58 million for 16 seats. Today the host gets p back (trimmed payments aside).

### V2. A member goes silent or refuses to renew (member against host)

- **Attack.** The member joins and never comes back, or comes back and never renews or closes.
- **Attacker's cost.** 0 sat (free seat). An honest offline member does the same by accident; 1242/1 calls offline members "a necessity" to tolerate.
- **Victim's cost (host).** A straggler: its path (published anyway to carry its siblings, LADDERING-DESIGN 7.2 item 3) plus the cheaper of its commitment and sweep or leaving its channel output to E: **2,665 / 5,565 / 30,660 / 153,300** (#367 3.2). Leaving the seat untouched to E loses the room and overhead: about 101,765.
- **The 15-block patience.** Does not apply here: a silent seat with no payment in flight is forced at `host_spare_by` / `host_force_by` (`exit.md` 4.4), with up to the wind-down's slack, so the host can pick a calm night (#368 3.4, D-feetime-3). Only a silent seat **with a payment pending** is V1.
- **Repeats.** Per seat per factory life. Sybil: table 4.3 (64 silent seats: 356,160 at 5 sat/vB).
- **Detection.** At renewal (no check-in); not attributable beyond the seat key.
- **Mitigations today.** The design accepts it (HO-11, "accepted; under design 2 the host pays (1143/26)"); HO-5 asks for invitation-only design-2 lobbies before balances; #367 prices 2% stragglers into overhead.
- **Gaps.** G1 (free seats).
- **Plain Lightning.** An LSP's client that disappears costs one commitment close, about 200 vB, from the LSP. **Factory-specific:** the path, and the designer's rule that the LSP pays.
- **Under N.** Unchanged.

### V3. Slot and liquidity jamming of the host by members (outgoing, incoming, across factories)

- **Outgoing.** The member pays a node it controls that holds the payment until near its expiry. The host's outgoing public channel carries one slot and the amount per payment. Per seat at most **4** slots (L3; the wallet refuses a fifth with `too_many_pending`, `channel.md` 7.5). To fill one public channel of 483 slots takes 121 seats; of 30 slots, 8 seats (table 4.5). The amount locked is the member's own balance (at most the capacity), so liquidity jamming locks the attacker's capital as much as the host's: 100,000 sat held 2,016 blocks is about 192 sat at 5% a year to each side. The host never goes on chain for it: it fails the member's payment back once the downstream one resolves, and the downstream holder must fail it before its own expiry.
- **Incoming.** A member cannot hold its own incoming slot for long: past about 15 blocks the host forces it (V1). But the stall **does jam the host's incoming side**: each withheld payment keeps its upstream slot on the host's public channel, and p, until the host's HTLC-timeout confirms after D, about 208 blocks for an external payment (V1). Four slots per stalling seat, for one close each: n Sybil stalls hold 4n of the host's incoming public slots for about a day and a half. An outsider cannot hold a member's incoming slot: the member settles or fails at once. The host holds a public payment at most `hold_max_s` before the member commits.
- **C2.** Releases one at a time; with an honest host a burst of four settles in about 5.6 s on clearnet (NO-REFUSALS 2.3). A fifth payment arriving meanwhile is failed by the host for capacity (D-norefuse-20): a member-visible DoS only an honest burst causes.
- **Across factories.** All of a host's factories share its public channels, so n seats in any of its factories can each hold 4 outgoing slots on them. The member's in-flight limits L2 to L6 protect the member, not the host's public channels.
- **Attacker's cost.** Routing fees: none on a failed payment. Its own capital time. Seats: free.
- **Victim.** Other members' payments over the jammed public channel fail; the host loses forwarding income. No sats on chain.
- **Repeats.** Indefinitely, per period of CLTV (up to about two weeks per hold); Sybil linear.
- **Detection.** Long-held outgoing payments per seat are visible to the host.
- **Mitigations today.** L3's 4 slots per seat; HO-6 (planned, the HTLC cap). **Gaps.** G3: no host-side per-seat bucket on its public channels, outgoing or (for stalls) incoming; members share the host's slots with outsiders.
- **Plain Lightning.** Identical: slot and liquidity jamming (Mizrahi and Zohar 2021), with the same answer in progress there (unconditional fees and reputation: Shikhelman and Tikhomirov, Chaincode 2022; HTLC endorsement, bLIP 4, bolts #1071) [P]. A factory's members are the host's own clients, which makes per-seat budgets easy: the host knows every seat.
- **Under N.** Unchanged.

### V4. Jamming by outsiders through the host's public channels

- **Attack.** Classic slot jamming: an outsider routes payments through the host (or to a member) to a node it controls and holds them; or floods the channels into the host so payments to members cannot arrive.
- **Costs.** Attacker: near 0 (no fee on failure; amounts as small as the channel allows). Victim: every member of every factory of that host loses its route while the jam lasts; the host loses income. Repeats indefinitely.
- **Mitigations today.** None in Gazpacho (THREAT-MODEL-2 **LN-1: NOT PLANNED**, before mainnet). The host node's own implementation limits apply (`host-node.md`).
- **Plain Lightning.** Identical, and as unsolved: an LSP's clients are isolated by jamming its few channels in the same way. **Factory-specific:** one host serves many factories, so the blast radius is every member of that host; members cannot route around it (they have one channel, to the host).
- **Under N.** Unchanged.

### V5. Self-routed payments (sender = member, or the member's other wallet)

- **Attack.** The attacker pays its own seat through the host and withholds the fulfil (V1 with its own money). Variant: pays from seat A to seat B of the same host.
- **Attacker's cost.** 0: its payment fails back. With a claim instead of a withhold, it can take p + 313 sat (the host-funded 330-sat anchor less rung 0's 17; COVER-1.0 3.2, "exactly today's figure"). Burning the top rung only burns its own payment.
- **Victim.** The host: one I-2 stall (table 4.1), plus 313 sat if the member claims at rung 0.
- **Under the write-off option** (V1): the attacker gains p each time, up to the host's threshold. That is why the write-off cannot be a rule (D-grief-2).
- **Under N:** the host's timeout destroys p, and the host then fails the payment back upstream, so the attacker's own money returns and the **host** loses p: up to the cap per seat per factory (rev369a H1).
- **Plain Lightning.** Self-payment circular routes are used for jamming and probing there too [P]. **Factory-specific:** the free seat and the tree path.

### V6. Mass exits and many members forcing tree levels at once (who pays)

- **Attack or accident.** Many members leave alone together, or many go silent before E, or a Sybil holds many seats of one factory.
- **Who pays.** Members leaving alone pay their own fees above R (685 / 25,690 / 148,330 at 5 / 20 / 100; table 4.1); the host loses its prepaid share (2,618 / 4,970). Silent members: the host pays everything ("the burden of unilateral close is placed on LSPs" [S 1242/1:46]). **Together is cheaper per member** than alone, because shared tree nodes are paid once: all 16 silent at once cost 1,248 / 2,810 / 15,048 / 75,238 per member against a lone straggler's 2,665 / 5,565 / 30,660 / 153,300 (table 4.2). Per 16-member factory at 100 sat/vB: about 1.2 million.
- **The real risk is timing and block space.** Forcing concentrates before `host_force_by`; a spike there multiplies it (V9). A host with 10,000 seats all silent publishes on the order of 6 MvB [R]: blocks can carry it, but at the market of that week (HO-16: "the host cannot finish forcing silent members before `host_force_by`"; for each one it misses it loses that seat's room).
- **Mitigations today.** The design's (the host pays); #367's float (148 sat per member a month at 5 sat/vB); #368's level-3 pause on new factories and renewal offered instead of on-chain payouts (D-feetime-6); routine forcing on calm nights with slack (D-feetime-3).
- **Gaps.** G4: no rule caps how many silent seats a host must force in one window; HO-16 is planned, untested.
- **Plain Lightning.** "Forced expiration spam" is named in the Lightning paper (Poon and Dryja 2016, 9.2) [P]; a mass close of an LSP's channels has the same shape. **Factory-specific:** the LSP pays the members' exits, and the paths are longer; sharing nodes softens it.
- **Under N.** Unchanged.

### V7. The host griefing members (delay, freezing, withholding, end-date tricks, LH-1)

- **Withholding a revocation** after the member released (CLAIM-SAFETY 1.6). Cost to the member: **time**, the whole channel balance until the host closes or until E (15 days on average, 30 at most, plus 3 dying days); a payment below its protection level can be lost whole in a fee stretch (10,000 sat in 17% of 30-day lives in 2024–2026, 50,000 in 5.7%; CLAIM-SAFETY 0 item 2); at most one payment per channel per incident, up to 141,993 in the worst stretch since 2017 (C2; NO-REFUSALS 2.4). Host's cost: the customer, the routing fee, and its close when it closes.
- **The burn the host chooses.** Closing at a moment of its choice, the host sets the fee the member's claim pays: up to p − 330, about 115,000 in 2024–2026 and 212,000 since 2017 (CLAIM-SAFETY 0 item 5), which `payment_max_sat` caps at 199,670. It cannot gain (CLAIM-SAFETY 4.3).
- **Freezing / censorship** (refusing to forward, or going silent). The member's way out is leaving alone, at its own fees above R (148,330 at 100 sat/vB), or waiting for E, where the channel output pays it everything (`exit.md` 4.4). A host that freezes to E loses its room (about 101,765), so it must force before E (Z-5).
- **Refusing migration** (HH-5), **lying about fees** (HH-6), **racing the payout** (HH-7, LH-1 B-28: a late host replaces the payout with its commitment and keeps the difference between capacity and balance; #360 recommends LH-1 (b)).
- **Repeats.** Per member, every factory; a host can grief all its members at once (CLAIM-SAFETY 1.3 item 6, "one spike robs every member", answered by window D and the ladder).
- **Detection.** #368 4.4's tagged incidents A1 to A6, counted per stretch against other hosts (D-feetime-7).
- **Plain Lightning.** A Lightning peer can also stall and close at a bad moment; the factory-specific parts are the choice of moment for a coinless member's claim and the time trap to E. Addressed as far as the designs reach (CLAIM-SAFETY, NO-REFUSALS, #360).
- **Under N.** A spiteful host can destroy a withheld member payment below the cap at its own close's cost (COVER-1.0 5.6); today it cannot destroy it.

### V8. Towers and watchers

- **Griefed.** (a) **Update spam**: every channel update gives the member's towers a fixed-size state blob (9,216 bytes; 18.46 MB per 1,000 payments, `watchtower.md` WT-3). Anyone can push updates **for free**: a payment for a hash the member does not know is still committed, then failed (`channel.md` 7.4, "Fail back"), which is two updates and no fee. 10,000 such payments fill a public-tower session (20,000 blobs) at no cost; settled payments at 1 sat would cost about 20,010 (table 4.6). Storage is cheap (about $0.004 a month for 185 MB), so the effect is quota exhaustion: the member must open new sessions, and while no counting tower acknowledges, its releases wait (L9) and incoming payments fail back after 10 minutes (NO-REFUSALS 4.3). (b) **Session floods** against the public tower: bounded by its rate limits per connection and address (`watchtower.md` 11). (c) **Replacement cycling or pinning** against fee-paying towers' P2A children (REPLACEMENT-CYCLING; HH-4).
- **Griefing.** A tower that never acknowledges stops the member's releases (HH-15a); one that acknowledges and drops (HH-15b, HH-15f); a host-run tower never counts (HH-15d); a tower cannot frame the host (HH-14b).
- **Plain Lightning.** The same: towers store one blob per state (BOLT 13 draft: paid slots against storage abuse) [P].
- **Gaps.** G5: no per-seat update rate limit on the host side; `payment_min_sat` is optional.
- **Under N.** Unchanged.

### V9. Fee-market timing used for griefing (the FEE-TIMING monitor)

- **Member against host.** The attacker chooses when to stall (V1). The monitor (#368 4.2, five levels on public data) tells it when a spike has begun, as it tells everyone. Moving a stall from 5 to 100 sat/vB multiplies the host's cost 26-fold (7,310 to 194,470; four payments 317,980). I-2's 15 blocks leave the host no room to wait the spike out (the upstream expiry comes first), except by the write-off.
- **Host against member.** The host picks its close in a stretch already under way (#368 finding 4: "timing cannot defend against a cheating host"), to burn the member's claim (V7).
- **Detection.** #368 A1 to A6 tag incidents with the level (host side); nothing yet tags member stalls by level.
- **Mitigation.** A host-side cap on pending incoming payments to unseasoned seats at level ≥ 2, and none at level ≥ 3 (G2; D-grief-3). The host may already pause new factories at level 3 (D-feetime-6).
- **Plain Lightning.** The same in kind for any forced close; worse here because of the path and the free seat.
- **Under N.** Unchanged in timing; the destroyed p is added.

### V10. Storage and bandwidth denial of service: API, lobby, transport, discovery

- **Transport** (`transport.md` L9). A flood of sockets that each send a valid act one, from at least 5 IPv4 addresses or /64s, keeps a seated member's reconnect out for as long as it lasts (measured, `test_review_b`). Costs the attacker one ECDH per socket, the host two. Liveness only: a round ends at its deadline. `transport.md` names a mitigation for a later pull request (a per-address cap on handshakes in progress); THREAT-MODEL-2 HO-10 marks it NOT PLANNED. Per connection at most 4 MiB queued.
- **Lobby** (`messages.md` 5). Per seat 10 saved changes in 10 minutes; per lobby 4 × target seats ever; creations a bucket of target refilled 1/s; `hello` answered once a second per key, closed after 20 ignored; scope-zero answers 4/s (up to 16 offers of about 5 KB each). A seat flood fills a lobby with free keys (HO-3, HH-8).
- **Discovery** (`discovery.md` H2). 1 index and 4 listing requests per 10 s per address group; Tor 8 and 32 in all; onion 50 queries/s; seen-set at most 10.5 MB.
- **Local API** (`local-api.md`). Loopback only; 32 connection slots; one key derivation at a time; sign-in attempts rate-limited; denial by a local process accepted and stated (4.3, item 46).
- **Towers.** As V8.
- **Plain Lightning.** BOLT 1 and 8 floods are the same; the lobby and discovery are Gazpacho's own and bounded as above.

### V11. Other vectors found

- **V11a. Spoiling signing rounds** (creation and renewal). One member that withholds nonces or partial signatures stops the round for all. Creation: H2, H11, after partials a retry costs a new funding outpoint (HO-1, defended by tests). Renewal: T-7, "sockpuppets fill a day's rung, or check in and never sign": standby seats, removal of non-signers, retry the next rotation day (LADDERING-DESIGN T-7, R17). Fresh keys escape blame (HO-4, not planned). Plain Lightning has no n-party round; **factory-specific**.
- **V11b. Free seats collecting payouts** (HO-5, HH-8): a silent seat receives its capacity at E if the host does not force it; the host forces it (V2).
- **V11c. Pinning and replacement cycling of the host's forced path during a stall** (HO-15; the 2023 disclosure, CVE-2023-40231 to -40234). The payee, with a colluding upstream payer, cycles the host's tree steps, commitment or HTLC-timeout (P2A anchors are anyone's, `exit.md` 5.5) until the upstream expiry, then claims downstream: V1 turned into theft of p. Defence: the router's dated path with the payment in every step's stake (EX 5.4, planned). HO-15's host-side `max_htlc` is at least 5,000,000 sat by default, so no cap binds; the take is bounded per seat only by L2's room and L3's slots. Planned, untested (HH-4 covers pinning of payouts, not this).
- **V11h. Siblings of a forced member.** A forced path puts shared tree nodes on chain. The siblings' money is unchanged (every shared output has its payout at E, `exit.md` 3.1), and their channels go on; their part of the factory can no longer end by a cheap reaping, and the host's prepaid fees on those nodes are spent (CLAIM-SAFETY 1.5). A griefer makes the host pay for the siblings' shared steps too: that is in the straggler and stall figures (the whole path).
- **V11i. The host leaving a member out of renewal** (HH-5, censored migrations): the member's way out is then E or its own exit, possibly in a spike (V7's figures). Covered by HH-5.
- **V11d. Probing** members' balances through the host (LN-3): privacy, not money; as Lightning.
- **V11e. The close request.** A `close_request` makes the host answer with a cooperative close (CH-21), whose fee the host pays at R (`close.md` 3). Cheaper for the host than a forced exit; a member asking for it is not griefing.
- **V11f. Revoked-state bound with trimmed payments.** Up to `UNPROTECTED_MAX` + 4 × (`htlc_min` − 1) = 18,876 sat for a member if the host publishes a revoked state after small incoming payments settle one by one; the host forfeits its whole output (NO-REFUSALS 2.4, D-norefuse-21).
- **V11g. The straggler's free exit.** A member with a balance that wants out on chain does better by going silent than by leaving alone: the host pays its exit (685 sat saved at 5 sat/vB, 148,330 at 100). The designer's rule makes this rational; only pricing answers it (G6).

---

## 4. The numbers (model output)

Every table below is printed by `python3 -I tools/grief/model.py`; CTest `grief_model` fails if one differs. Figures in parentheses are dollars at BTC = $100,000.

### 4.1 What one incident costs, per seat

| Incident | Who pays | f = 1 | f = 5 | f = 20 | f = 100 |
| --- | --- | --- | --- | --- | --- |
| Straggler (silent, no renewal): path + cheaper of force or E | host | 2,665 ($2.67) | 5,565 ($5.57) | 30,660 ($30.66) | 153,300 ($153) |
| I-2 stall, one withheld incoming payment | host | 2,793 ($2.79) | 7,310 ($7.31) | 38,630 ($38.63) | 194,470 ($194) |
| I-2 stall, one trimmed payment (below 2,220): close + p lost, at p = 2,219 | host | 4,884 ($4.88) | 7,784 ($7.78) | 30,660 ($30.66) | 153,300 ($153) |
| I-2 stall, four withheld (L3's maximum) | host | 3,177 ($3.18) | 12,545 ($12.54) | 62,540 ($62.54) | 317,980 ($318) |
| Each further withheld payment in the same close | host | 128 ($0.13) | 1,745 ($1.75) | 7,970 ($7.97) | 41,170 ($41.17) |
| Member leaves alone: the host's prepaid share lost | host | 2,618 ($2.62) | 4,970 ($4.97) | 4,970 ($4.97) | 4,970 ($4.97) |
| Member leaves alone: its own fees above R | member | 137 ($0.14) | 685 ($0.69) | 25,690 ($25.69) | 148,330 ($148) |
| Host left the seat to E: room and overhead lost | host | 100,967 ($101) | 101,765 ($102) | 101,765 ($102) | 101,765 ($102) |

### 4.2 By factory size, and mass straggling

| Members | f | R | Straggler | I-2 stall (1) | I-2 stall (4) | All members silent at once, per member | Whole factory left to E, per member |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 4 | 1 | 2 | 1,919 | 2,047 | 2,431 | 1,202 | 100,920 |
| 4 | 5 | 5 | 4,060 | 5,805 | 11,040 | 2,716 | 101,671 |
| 4 | 20 | 5 | 22,540 | 30,510 | 54,420 | 14,540 | 101,671 |
| 4 | 100 | 5 | 112,700 | 153,870 | 277,380 | 72,700 | 101,671 |
| 16 | 1 | 2 | 2,665 | 2,793 | 3,177 | 1,248 | 100,967 |
| 16 | 5 | 5 | 5,565 | 7,310 | 12,545 | 2,810 | 101,765 |
| 16 | 20 | 5 | 30,660 | 38,630 | 62,540 | 15,048 | 101,765 |
| 16 | 100 | 5 | 153,300 | 194,470 | 317,980 | 75,238 | 101,765 |
| 64 | 1 | 2 | 3,411 | 3,539 | 3,923 | 1,260 | 100,979 |
| 64 | 5 | 5 | 7,070 | 8,815 | 14,050 | 2,834 | 101,789 |
| 64 | 20 | 5 | 38,780 | 46,750 | 70,660 | 15,174 | 101,789 |
| 64 | 100 | 5 | 193,900 | 235,070 | 358,580 | 75,872 | 101,789 |

"All members silent at once" publishes every tree transaction once and forces each member (or leaves its output to E, whichever is cheaper). "Whole factory left to E" is the host's own failure (#367).

### 4.3 Sybil seats

| Seats | Attacker's cost (seats are free; join fee unpaid) | Host, straggling, f = 5 | Host, stalls, f = 5 | Host, stalls, f = 20 | Host, stalls, f = 100 | Extra under N (four slots, at most the room) |
| --- | --- | --- | --- | --- | --- | --- |
| 1, one per factory (upper bound) | 0 sat + capital time | 5,565 ($5.57) | 7,310 ($7.31) | 38,630 ($38.63) | 194,470 ($194) | 98,685 ($98.69) |
| 16, one per factory (upper bound) | 0 sat + capital time | 89,040 ($89.04) | 116,960 ($117) | 618,080 ($618) | 3,111,520 ($3,112) | 1,578,960 ($1,579) |
| 64, one per factory (upper bound) | 0 sat + capital time | 356,160 ($356) | 467,840 ($468) | 2,472,320 ($2,472) | 12,446,080 ($12,446) | 6,315,840 ($6,316) |
| 256, one per factory (upper bound) | 0 sat + capital time | 1,424,640 ($1,425) | 1,871,360 ($1,871) | 9,889,280 ($9,889) | 49,784,320 ($49,784) | 25,263,360 ($25,263) |
| 16, one whole factory (shared nodes) | 0 sat + capital time | 44,965 ($44.97) | 72,885 ($72.89) | 368,280 ($368) | 1,862,520 ($1,863) | 1,578,960 ($1,579) |

Per factory a seat forces one close; the attacker needs as many seats as closes. The rows "one per factory" are upper bounds (each seat pays its whole path); seats sharing one factory share its nodes (last row). "Extra under N" applies only under proposal N: four withheld sub-cap payments per seat, at most the room.

### 4.4 The host's write-off for small p

| f now | Force now (I-2 stall) | Write-off cheaper below p, member cooperates after | Write-off cheaper below p, member stays hostile (forced later at f = 1) | Trimmed p (below 2,220): forcing now costs, p included |
| --- | --- | --- | --- | --- |
| 1 | 2,793 | 2,793 | 42 | 4,884 at p = 2,219 |
| 5 | 7,310 | 7,310 | 2,078 | 7,784 at p = 2,219 |
| 20 | 38,630 | 38,630 | 33,398 | 30,660 at p = 2,219 |
| 100 | 194,470 | 194,470 | 189,238 | 153,300 at p = 2,219 |

A write-off gives the member p (it can claim it on chain or at E). It is the cheaper choice for the host below the thresholds shown; it is never free.

### 4.5 Slot and liquidity jamming

| Quantity | Value |
| --- | --- |
| Slots one seat can hold toward the host, each way (L3) | 4 |
| Seats to fill one public channel of 483 slots with outgoing holds | 121 |
| Seats to fill one public channel of 30 slots with outgoing holds | 8 |
| Capital cost of 10,000 sat held 2016 blocks, to each side (5% a year) | 19 ($0.02) |
| Capital cost of 100,000 sat held 2016 blocks, to each side (5% a year) | 192 ($0.19) |
| Capital cost of 100,000 sat held for I-2's patience (15 blocks) | 1 ($0.00) |
| The member's stall before the host must force (blocks, I-2) | 15 |
| Upstream slot and p held after a stall, external payment (c_m + D + A, blocks) | 208 |
|   at most c_ext (signet worked values, blocks) | 228 |
| Upstream slots one stalling seat holds on the host's public channels | 4 |
| Longest the host holds a public payment before the member commits (s) | 600 |

### 4.6 Update spam against towers

| Payments pushed into one channel | State blobs per tower (MB) | Tower sessions filled (20,000 blobs each) | Attacker's cost, unknown hash (committed, then failed) | Attacker's cost, settled at 1 sat each | Tower storage a month |
| --- | --- | --- | --- | --- | --- |
| 1,000 | 18.5 | 0.1 | 0 (no fee on failure) | 2,001 ($2.00) | $0.0004 |
| 10,000 | 184.6 | 1.0 | 0 (no fee on failure) | 20,010 ($20.01) | $0.0037 |
| 100,000 | 1,846.0 | 10.0 | 0 (no fee on failure) | 200,100 ($200) | $0.0369 |

### 4.7 Ranking

| Rank | Vector | Victim | Victim's cost | Attacker's cost | Exists today |
| --- | --- | --- | --- | --- | --- |
| 1 | V1 under N: four withheld sub-cap payments destroyed, plus the close | host | 416,665 ($417) | 0 sat | only under N |
| 2 | V9+V1: stall timed into a spike, four payments | host | 317,980 ($318) | 0 sat (free seat) | yes |
| 3 | V7: host chooses the moment; a released payment's claim burns up to p - 330 | member | 199,670 ($200) | its own close at that stretch (more than 153,300) | yes (CLAIM-SAFETY 0 item 5) |
| 4 | V1: stall, one withheld payment | host | 194,470 ($194) | 0 sat (free seat) | yes |
| 5 | V2: silent seat, no renewal | host | 153,300 ($153) | 0 sat (free seat) | yes |
| 6 | V7: host censors; the member must leave alone | member | 148,330 ($148) | the member's custom | yes |

The member-side burn is CLAIM-SAFETY's worst since 2017 (212,000), capped at the largest payment less 330 (199,670); it needs a stretch far above 100 sat/vB, where the host's own close costs more than its 153,300 at f = 100. NO-REFUSALS' worst loss of a released payment in a stretch is 141,993 (since 2017).

---

## 5. Gaps

| Gap | Vectors | What is missing |
|---|---|---|
| G1 | V1, V2, V5, V6, V11b | Seats cost nothing before they can force a close; the joining fee is collected only from a settled payment |
| G2 | V1, V9 | The attacker chooses the moment of a stall; the host has 15 blocks and no cheap way to wait a spike out |
| G3 | V3, V4 | No per-seat slot and amount budget on the host's public channels; members and outsiders share them; LN-1 not planned |
| G4 | V6 | No bound on how many seats a host must force in one window (HO-16 untested) |
| G5 | V8 | No per-seat update rate on the host; `payment_min_sat` optional; free public tower quotas only |
| G6 | V2, V11g | Forced exits are unpriced: a member gains by straggling instead of leaving alone |
| G7 | V1 | PM-13 forces the payee's channel for a withheld **trimmed** payment (below `htlc_min`), where forcing recovers nothing |
| G8 | V1, V3, V11c | A stall keeps up to 4 upstream slots and p per seat locked through window D; stalls can be cycled (HO-15) with no binding cap |

---

## 6. Mitigations: options, costs, and what fits 1.0

| # | Option | Gaps | Cost | Fits 1.0? |
|---|---|---|---|---|
| M1 | **Invitation-only design-2 lobbies** until a seat price exists (term 38, valid from Slice 2) | G1 | Fewer joins; public discovery waits | **Yes**: already the threat model's ask (HO-5) |
| M2 | **A refundable minimum deposit** (the designer's [1242/2]): the seat counts only after the member has received at least X, not deducted; or the joining fee paid **upfront** by Lightning before signing | G1 | A coinless newcomer must first receive or pay from another wallet; X ≥ the expected forced-exit cost (table 4.1: 2,665 to 7,310 sat in calm markets) | Yes for the upfront joining payment (a host policy over existing payments); the "counts after X" deposit needs a lobby rule (SAFE pass) |
| M3 | **Host-side cap on concurrent pending incoming payments to unseasoned seats**: at most k (for example 1) pending until the seat has settled N payments or one renewal; at monitor level ≥ 2 at most 1 for every seat; at level ≥ 3 none to unseasoned seats (the payer sees a capacity failure, as above `max_accepted_htlcs`) | G2, G1 | A newcomer's second simultaneous payment waits or fails in a spike; the host's refusal is its own capacity limit, not the member's refusal NO-REFUSALS removes | **Yes**: host policy, disclosed; no member-side rule |
| M4 | **Write-off below a threshold**: the host may fail upstream and stay off chain for p below min(table 4.4, a per-seat budget B per factory) | G2 | Gives the member p each time: theft for a self-routing Sybil, bounded by B per seat | Only as a host policy, **off by default**; not a spec rule (D-grief-2) |
| M5 | **A larger I-2 patience** (D-claim2-7's options: up to 30 blocks at D = 144) or a PM-13 grace | G2 | Each block adds one to every payer's lock and to `c` | Owner's choice already open (D-claim2-7); does not remove the timing choice |
| M6 | **Per-seat buckets on the host's public channels**: members' outgoing payments limited to s slots and v sats per seat across all public channels, with a member share apart from outsiders | G3 | Host-node configuration; a busy member may hit it | **Yes** as host-node guidance (`host-node.md`), no protocol change |
| M7 | **Reputation / HTLC endorsement and upfront fees** as Lightning adopts them (bLIP 4, bolts #1071; unconditional fees) | G3 | Not standard yet; upfront fees cost honest failures | Later: follow the implementations |
| M8 | **Pricing forced exits**: a move fee or monthly fee covering the expected cost [S 1143/1:404; 1242/2:92-93]; #367 D-hostecon-13 warns a large move fee makes stragglers | G6, G1 | Members pay for others' exits | **Yes** (terms exist: joining fee; move fee in LADDERING-DESIGN 9) |
| M9 | **An exit fee inside the host's commitment**: the host's commitment pays the host min(b, X) from the member's side when published unilaterally, X at most the host's prepaid loss so a host never profits by forcing | G6 | A commitment format change; honest members forced by a host outage also pay | No: post-1.0, SAFE |
| M10 | **Per-seat update rate limit** on the host (for example 1 update a second and 3,600 an hour per seat) and a default `payment_min_sat` | G5 | Bursty honest use is slowed | **Yes**: host policy |
| M12 | **No forced close for a trimmed payment**: PM-13's outgoing rule applies only to a payment with an output; a withheld trimmed payment is failed upstream at its date and written off (at most `htlc_min` − 1 per payment, 4 per seat) | G7 | Up to 4 × 2,219 per seat per factory, written off instead of a close plus the same loss | A SAFE spec change to PM-13 (small); fits 1.0 |
| M13 | **Count stalling seats' upstream slots** in M6's per-seat bucket, and fail new incoming payments to a seat that has a stall outstanding | G8 | None for honest seats | Yes: host policy |
| M11 | **Forcing schedule**: force silent seats early in the window, on calm nights (D-feetime-3); keep the float sized for a spike month | G4 | Capital | Yes; HO-16 test owed |

**Recommended for 1.0:** M1 until a seat price exists, then M2's upfront joining payment; M3; M6; M8; M10; M11; M12 (SAFE pass); M13. M4 off by default. M5 is the owner's open D-claim2-7. M7 and M9 later.

---

## 7. Hostile test cases (HH)

Existing cases that already cover a vector: HH-14a (withheld fulfil, V1, owed), HH-8 (free seats, V2, V11b, owed), HH-5, HH-6, HH-7, HH-12 (V7), HH-15 (V8 griefing towers), HH-16 (external timing), HH-4 (pinning), `test_review_b` (transport act-one flood, V10), `messages.md` test 25 (`hello` flood). The manifest (`tests/hostile/ctest-manifest.json`) registers 12 ctests today; none covers V3, V4, V6, V9's timing, V8's update spam, V11a at renewal, or the write-off.

**Proposed cases** (to be added to THREAT-MODEL-2 5.2 and registered as expected-red when their features are built; D-grief-9):

- **HH-G1, a stall timed into a spike** (V1, V9; extends HH-14a). The fee-market driver holds 72 blocks at 100 sat/vB; a hostile member takes four incoming payments and withholds all. Assert: the host forces within its PM-13 date; its net on each payment is 0; its on-chain outlay is recorded and at most table 4.2's I-2 stall (4) for the tree's size plus the measured size difference; with M3 on, the host offers no second pending payment to an unseasoned seat at level ≥ 2 and none at level ≥ 3 (the payer gets a capacity failure). Defence off: M3 off, the host's outlay rises to the four-payment figure. Variant G1t: the four payments are trimmed (1 sat each); with M12 the host does not force and writes off at most 4 sat; without it, a close plus 4 sat.
- **HH-G2, outgoing holds** (V3). A member sends 4 payments to a colluding node that holds each until 1 block before its expiry; a fifth is attempted. Assert: the fifth is refused `too_many_pending` before anything is signed; nothing goes on chain; the host fails each back after the downstream fails; with M6 on, the member's fifth slot on the host's public channels is refused across its seats; other members' payments succeed.
- **HH-G3, outsider slot jam** (V4, LN-1). Regtest Lightning nodes route held payments through the host's public channel until its slots are full. Assert: members' payments via another channel succeed; the host reports the jam; no member channel moves on chain. Reported, not a pass condition, until M6 or M7 exists.
- **HH-G4, mass straggling at a stretch** (V6, HO-16). k of n members silent at renewal while the driver holds 20 sat/vB. Assert: every silent member is forced before `host_force_by`, each paid its exact balance; the host's total outlay at most table 4.2's "all silent" row times k / n plus the measured difference; no seat is left to E unless the host chose it and its loss is recorded.
- **HH-G5, the write-off guard** (V1, V5). A mutant host fails upstream before the outgoing payment to the member is resolved. Assert: with M4 off (default) no such failure happens; with the mutant, the member's on-chain claim takes p and the oracle records the host's loss of p exactly.
- **HH-G6, update spam** (V8). An outsider sends 10,000 payments of 1 sat to one member. Assert: with M10 on, the host refuses updates past the rate; the member opens a new tower session before 20,000 blobs; no release proceeds without a counting acknowledgement (L9); no balance is lost.
- **HH-G7, a renewal spoiler** (V11a, T-7). One seat checks in for every rotation attempt and never signs. Assert: the others are carried on the next attempt or day with exact balances; the spoiler is removed from the rung after one failed attempt.
- **HH-G9, a cycled stall** (V11c, HO-15). The payee and a colluding upstream payer cycle the host's forced path and HTLC-timeout until the upstream expiry. Assert: the host's dated path gets the payment output confirmed before its upstream expiry, or the host's loss is recorded exactly; the upstream slot is held at most c_ext.
- **HH-G8, the frozen host** (V7, Z-5). The host stops answering after a member's balance is non-zero. Assert: either the host forces before E (the member gets its balance) or at E the payout pays the member at least its capacity; the member's own exit is offered with its fee shown.

---

## 8. Lightning comparison and literature

| Vector | In plain Lightning | Factory-specific part |
|---|---|---|
| V1 withheld payment | Yes: a payee or hop that withholds forces its peer's close; Lightning nodes also do not go on chain for dust HTLCs [P: Mizrahi and Zohar, "Congestion Attacks in Payment Channel Networks", FC 2021, arXiv 2002.06564; BOLT 2 dust exposure] | Free seat; the host pays a tree path; I-2 makes the patience short; PM-13 forces even for a trimmed payment (G7) |
| V2 silent | Yes, one commitment close | The path; the designer's rule that the LSP pays [S 1143/26:18] |
| V3, V4 jamming | Yes, unsolved; proposals: unconditional (upfront) fees and local reputation [P: Shikhelman and Tikhomirov, "Unjamming Lightning", Chaincode Labs, 2022], HTLC endorsement [P: bLIP 4; lightning/bolts #1071], BOLT 2's dust exposure limit | The host knows every seat, so per-seat budgets are cheap; members cannot route around their host |
| V5 self-routing | Yes (circular payments) | Free seat |
| V6 mass exits | Yes: "forced expiration spam" [P: Poon and Dryja, The Bitcoin Lightning Network, 2016, 9.2] | The LSP pays; shared nodes; E concentrates forcing |
| V7 host griefing | Partly (a peer's close at a bad moment) | Coinless claims; the host picks the moment; the time trap to E |
| V8 towers | Yes (one blob per state; BOLT 13 draft); failing HTLCs are "fast jamming" there too | 4-slot fixed blobs; release waits on acknowledgements |
| V9 fee timing | Yes for any forced close | Attacker-chosen stall plus the path |
| V10 floods | BOLT 1 and 8: yes | The lobby and discovery |
| V11a round spoiling | No | n-party signing |

---

## 9. Decisions

Each line: [TAG] title — position — options — choice and reasoning — revisit.

- **D-grief-1 [CRITICAL] Free seats make the costliest member attacks free** — the joining fee is taken from the first payment received (term 64) and seats are free in the first milestone, so V1, V2 and V5 cost the attacker 0 and the host up to 194,470 per seat at 100 sat/vB (317,980 with four payments) — invitation-only design-2 lobbies (M1); an upfront joining payment by Lightning before signing (M2); a refundable minimum deposit a seat must receive before it counts (M2, the designer's 1242/2); seasoning (M3); accept — M1 until a seat price exists, then an upfront joining payment of at least the calm-market forced-exit cost, because it uses existing payments and prices exactly what a griefer costs; the deposit form needs a SAFE lobby pass — revisit with the owner and HO-5.
- **D-grief-2 [OPTIONS] The host's write-off (fail upstream, stay off chain) for small p** — not in the spec (PM-13: MUST go on chain); the payee keeps the preimage and can claim an untrimmed p later, so a write-off pays the attacker p — forbid; host policy below min(table 4.4, a per-seat budget); a spec rule — host policy only, off by default, never a member-facing promise, because it turns griefing into theft for a self-routing Sybil — revisit with HH-G5 and signet stall counts.
- **D-grief-3 [OPTIONS] A host-side cap on pending incoming payments to unseasoned seats, by fee level** — the attacker times a stall into a spike (×26 between 5 and 100 sat/vB) — none; k pending per unseasoned seat always; k = 1 at level ≥ 2 and 0 at level ≥ 3 for unseasoned seats (M3); the same for all seats — M3 for unseasoned seats, disclosed as the host's capacity limit; it is not the member's refusal that NO-REFUSALS removes — revisit with #368's monitor in code.
- **D-grief-4 [UNCLEAR] I-2's patience and griefing** — D-claim2-7's 15 blocks (153 before) shorten the stall but leave the host no room to wait a spike out; the upstream slots stay locked through D either way — R = A; up to 30 blocks; a PM-13 grace (D-claim2-7's options) — no choice here; D-grief-3 and M13 are the complements — revisit with D-claim2-7.
- **D-grief-5 [OPTIONS] Pricing forced exits** — the designer passes costs to clients ([S 1143/1:404]); a straggler gains a free exit (V11g) — a move or monthly fee (M8); an exit fee inside the host's commitment (M9) — M8 for 1.0, M9 post-1.0 because it changes the commitment format (SAFE) — revisit with #367 D-hostecon-13.
- **D-grief-6 [OPTIONS] Jamming of the host's public channels (LN-1)** — LN-1 is NOT PLANNED; members and outsiders share the host's slots, and stalls hold its incoming slots through D — per-seat buckets counting stalls (M6, M13); follow endorsement and upfront fees (M7); nothing — M6 and M13 as host-node guidance for 1.0, M7 when the implementations ship it — revisit before mainnet.
- **D-grief-7 [UNCLEAR] Mass straggling in a spike (HO-16)** — cheaper per member together (shared nodes) but concentrated before `host_force_by` — a forcing schedule and float (M11); a cap on silent seats per window; accept — M11 and HH-G4, since a cap cannot stop members from going silent — revisit with signet straggler rates.
- **D-grief-8 [OPTIONS] Update spam against towers** — failed payments for unknown hashes add two updates each at no cost and fill tower sessions — a per-seat update rate on the host (M10); a default `payment_min_sat`; paid tower tiers — M10 for 1.0, since only the host sees every update before the member's towers do — revisit with measured update rates.
- **D-grief-9 [DEVIATION] HH cases proposed here, not registered** — THREAT-MODEL-2 5.2's cases must each be a registered ctest checked by `hostile_cases_listed`, and this is a documents job — add them to 5.2 with red ctests now; list them here — listed here as HH-G1 to HH-G9 for the coordinator to move into 5.2 with their features — revisit when the first feature lands.
- **D-grief-10 [UNCLEAR] rev369a's text is not filed in the repository or the review folder** — its H1, as reported, is that withheld sub-cap payments let a member make the host destroy up to the receiving room; this note derives that bound, min(4 × (cap − 1), room) per seat per factory — cite the review; derive independently — derived here (V1, table 4.3), so nothing rests on the unfiled text — revisit when the review is filed.
- **D-grief-11 [OPTIONS] The model's assumptions** — public-channel slots, cost of capital, hold length, storage price and spam size are not measured — the values chosen (483 and 30 slots, 5% a year, 2,016 blocks, $0.02 per GB-month, 1-sat payments) or others on the command line — named constants in the model, each changeable; none changes a conclusion's direction — revisit with measurements.
- **D-grief-12 [CRITICAL] PM-13 forces a close for a withheld trimmed payment** — below `htlc_min` (2,220) a payment has no output, so the host's close recovers nothing and p goes to fees anyway; PM-13's outgoing rule does not exempt it, so the cheapest stall is a 1-sat payment — keep; exempt trimmed payments (fail upstream at the date, write off p; M12); refuse trimmed incoming payments (rejected: NO-REFUSALS accepts them) — M12, a small SAFE change to PM-13: the write-off costs at most 4 × 2,219 per seat, while forcing costs at least the whole close (p only offsets part of its child bump) — revisit at the SAFE pass of `payment.md`.
- **D-grief-13 [OPTIONS] A stall's upstream slots** — each withheld payment holds its upstream slot and p through window D, about 208 blocks for an external payment (at most c_ext = 228), so stalls also jam the host's incoming side — count them in the per-seat bucket and refuse new incoming payments to a seat with a stall outstanding (M13); accept — M13 as host policy, since the seat's channel is closing anyway — revisit with HH-G1 and HH-G9.

## 10. What this study did not check

- Real sizes of the I-2 stall's transactions on regtest (the model uses #367's vbytes).
- Host-node implementation limits on its public channels (`host-node.md`), and Phoenix-style LSP practice.
- Stage 2 (sales, timed states): new rounds and new spoilers.
- Discovery-level Sybil (fake listings) beyond the budgets cited.
- How often stalls and stragglers happen: unmeasured (#367 D-hostecon-3, -6).

## 11. Reproducing

```
python3 -I tools/grief/model.py            # every table above
python3 -I tools/grief/model.py --check    # #367 3.2 reproduced to the sat, and the property checks
python3 -I tests/tools/test_grief.py       # the CTest: the document's tables equal the model's
```

## 12. Changes, fix round 1 (independent review: NACK, 2 High, 6 Medium, 6 Low)

- H1, trimmed payments: priced (table 4.1, 4.4; round 2: p credited against the commitment's child bump), G7, M12, D-grief-12, HH-G1t.
- H2, upstream slots held through D (round 2: about 208 blocks, c_m + D + A, at most c_ext = 228, not Δ_ext): V1, V3, table 4.5, G8, M13, D-grief-13.
- M1, update spam is free with failed payments: V8, table 4.6, D-grief-8.
- M2, the burn capped at 199,670, both sides at the same stretch: section 0, table 4.7.
- M3, N per seat derived (four slots, at most the room: 98,685), consistent with rev369a H1: section 0, V1, tables 4.3 and 4.7, D-grief-10.
- M4, Sybil table labelled an upper bound, with a whole-factory row: table 4.3.
- M5, new vectors V11c (cycled stall), V11h (siblings), V11i (left out of renewal); HH-G9.
- M6, the write-off's later close carries the payment output, at the factory's own R: table 4.4.
- Round 2 Lows: internal references dropped (line 3, D-grief-10); `channel.md` 7.4 cited for "Fail back".
- Low: PM-13 forced before I-2 (L1); HO-10 NOT PLANNED (L2); an uncited quote dropped (L3); decision lines reformatted (L4); section references (L5); both sides lock in jamming (L6); nits in the model.
